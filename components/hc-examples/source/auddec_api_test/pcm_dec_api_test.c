#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <termios.h>
#include <sys/select.h>
#include <sys/ioctl.h>

#include <hcuapi/snd.h>

#include "pcm_dec.h"
#include "avparam.h"

/* pcm_dec.c 里定义了该函数，但头文件未声明 */
extern void pcm_decode_eos(void *phandle);

/*
 * 测试工程里给一个弱符号，避免链接找不到 get_avparam_volume。
 * 如果系统里已有强符号实现，会覆盖这个弱实现。
 */
__attribute__((weak))
int get_avparam_volume(uint8_t *volume)
{
	if (volume)
		*volume = 100;
	return -1;
}

static uint16_t rd_le16(const uint8_t *p)
{
	return (uint16_t)p[0] | ((uint16_t)p[1] << 8);
}

static uint32_t rd_le32(const uint8_t *p)
{
	return (uint32_t)p[0] |
	       ((uint32_t)p[1] << 8) |
	       ((uint32_t)p[2] << 16) |
	       ((uint32_t)p[3] << 24);
}

static int parse_wav(FILE *fp, int *rate, int *channels, int *bits,
		     long *data_off, uint32_t *data_size)
{
	uint8_t riff[12];
	int got_fmt = 0;
	int got_data = 0;

	if (fread(riff, 1, sizeof(riff), fp) != sizeof(riff))
		return -1;

	if (memcmp(riff, "RIFF", 4) != 0 || memcmp(riff + 8, "WAVE", 4) != 0)
		return -1;

	while (!got_fmt || !got_data) {
		uint8_t chdr[8];
		uint32_t csize;
		long cdata_pos;

		if (fread(chdr, 1, sizeof(chdr), fp) != sizeof(chdr))
			return -1;

		csize = rd_le32(chdr + 4);
		cdata_pos = ftell(fp);
		if (cdata_pos < 0)
			return -1;

		if (memcmp(chdr, "fmt ", 4) == 0) {
			uint8_t fmtbuf[40];
			uint16_t audio_format;

			if (csize < 16 || csize > sizeof(fmtbuf))
				return -1;
			if (fread(fmtbuf, 1, csize, fp) != csize)
				return -1;

			audio_format = rd_le16(fmtbuf + 0);
			*channels = (int)rd_le16(fmtbuf + 2);
			*rate = (int)rd_le32(fmtbuf + 4);
			*bits = (int)rd_le16(fmtbuf + 14);

			/* PCM only */
			if (audio_format != 1)
				return -1;

			got_fmt = 1;
		} else if (memcmp(chdr, "data", 4) == 0) {
			*data_off = cdata_pos;
			*data_size = csize;
			if (fseek(fp, csize, SEEK_CUR) != 0)
				return -1;
			got_data = 1;
		} else {
			if (fseek(fp, csize, SEEK_CUR) != 0)
				return -1;
		}

		/* WAV chunks are 2-byte aligned */
		if (csize & 1) {
			if (fseek(fp, 1, SEEK_CUR) != 0)
				return -1;
		}
	}

	return 0;
}

static void usage(const char *prog)
{
	printf("Usage: %s <wav_file> [chunk_bytes]\n", prog);
	printf("Example: %s /tmp/test.wav 4096\n", prog);
}

static struct termios g_old_term;
static int g_old_flags = -1;
static int g_term_ready = 0;

static int term_enter_raw(void)
{
	struct termios t;

	if (tcgetattr(STDIN_FILENO, &g_old_term) != 0)
		return -1;

	g_old_flags = fcntl(STDIN_FILENO, F_GETFL, 0);
	if (g_old_flags < 0)
		return -1;

	t = g_old_term;
	t.c_lflag &= (tcflag_t)~(ICANON | ECHO);
	t.c_cc[VMIN] = 0;
	t.c_cc[VTIME] = 0;
	if (tcsetattr(STDIN_FILENO, TCSANOW, &t) != 0)
		return -1;
	if (fcntl(STDIN_FILENO, F_SETFL, g_old_flags | O_NONBLOCK) != 0)
		return -1;

	g_term_ready = 1;
	return 0;
}

static void term_leave_raw(void)
{
	if (!g_term_ready)
		return;
	tcsetattr(STDIN_FILENO, TCSANOW, &g_old_term);
	if (g_old_flags >= 0)
		fcntl(STDIN_FILENO, F_SETFL, g_old_flags);
	g_term_ready = 0;
}

static int poll_key(char *ch)
{
	fd_set rfds;
	struct timeval tv;
	int ret;

	if (!ch)
		return 0;

	FD_ZERO(&rfds);
	FD_SET(STDIN_FILENO, &rfds);
	tv.tv_sec = 0;
	tv.tv_usec = 0;
	ret = select(STDIN_FILENO + 1, &rfds, NULL, NULL, &tv);
	if (ret <= 0 || !FD_ISSET(STDIN_FILENO, &rfds))
		return 0;

	if (read(STDIN_FILENO, ch, 1) == 1)
		return 1;
	return 0;
}

static int set_volume(int fd, int vol)
{
	uint8_t v;

	if (vol < 0)
		vol = 0;
	if (vol > 100)
		vol = 100;
	v = (uint8_t)vol;
	return ioctl(fd, SND_IOCTL_SET_VOLUME, &v);
}

static int get_volume(int fd, int *vol)
{
	uint8_t v = 100;

	if (ioctl(fd, SND_IOCTL_GET_VOLUME, &v) != 0)
		return -1;
	if (vol)
		*vol = (int)v;
	return 0;
}

int main(int argc, char **argv)
{
	const char *wav_path;
	int rate = 0;
	int channels = 0;
	int bits = 0;
	int chunk_bytes = 4096;
	FILE *fp = NULL;
	void *hdl = NULL;
	uint8_t *buf = NULL;
	long data_off = 0;
	uint32_t data_size = 0;
	uint32_t left = 0;
	int vol_fd = -1;
	int volume = 100;
	int stopped = 0;

	if (argc < 2) {
		usage(argv[0]);
		return -1;
	}

	wav_path = argv[1];
	if (argc > 2)
		chunk_bytes = atoi(argv[2]);

	if (chunk_bytes <= 0) {
		printf("invalid args\n");
		return -1;
	}

	fp = fopen(wav_path, "rb");
	if (!fp) {
		perror("fopen");
		return -1;
	}

	if (parse_wav(fp, &rate, &channels, &bits, &data_off, &data_size) != 0) {
		printf("parse wav failed: %s\n", wav_path);
		fclose(fp);
		return -1;
	}

	if (fseek(fp, data_off, SEEK_SET) != 0) {
		printf("seek wav data failed\n");
		fclose(fp);
		return -1;
	}
	left = data_size;

	hdl = pcm_decoder_init(bits, channels, rate);
	if (!hdl) {
		printf("pcm_decoder_init failed\n");
		fclose(fp);
		return -1;
	}

	buf = (uint8_t *)malloc(chunk_bytes);
	if (!buf) {
		printf("malloc failed\n");
		pcm_decoder_destroy(hdl);
		fclose(fp);
		return -1;
	}

	printf("start play wav: file=%s rate=%d ch=%d bits=%d data=%u chunk=%d\n",
	       wav_path, rate, channels, bits, data_size, chunk_bytes);
	printf("keys: q/s=stop, +=volume up, -=volume down\n");

	vol_fd = open(SOUND_DEV, O_WRONLY);
	if (vol_fd >= 0) {
		if (get_volume(vol_fd, &volume) == 0)
			printf("current volume: %d\n", volume);
		else
			printf("get volume failed, default volume=%d\n", volume);
	} else {
		printf("open %s failed, volume control disabled\n", SOUND_DEV);
	}

	if (term_enter_raw() != 0)
		printf("terminal raw mode failed, key control disabled\n");

	while (left > 0) {
		size_t once = left < (uint32_t)chunk_bytes ? left : (uint32_t)chunk_bytes;
		size_t n = fread(buf, 1, once, fp);
		char key = 0;

		if (poll_key(&key)) {
			if (key == 'q' || key == 'Q' || key == 's' || key == 'S') {
				printf("\nstop by user key '%c'\n", key);
				stopped = 1;
				break;
			} else if (key == '+' || key == '=') {
				if (vol_fd >= 0) {
					volume += 5;
					if (set_volume(vol_fd, volume) == 0) {
						if (volume > 100)
							volume = 100;
						printf("\rvolume: %d   ", volume);
						fflush(stdout);
					}
				}
			} else if (key == '-' || key == '_') {
				if (vol_fd >= 0) {
					volume -= 5;
					if (set_volume(vol_fd, volume) == 0) {
						if (volume < 0)
							volume = 0;
						printf("\rvolume: %d   ", volume);
						fflush(stdout);
					}
				}
			}
		}

		if (n > 0) {
			if (pcm_decode(hdl, buf, n) != 0) {
				printf("pcm_decode failed\n");
				break;
			}
			left -= (uint32_t)n;
		}

		if (n < once) {
			if (ferror(fp)) {
				perror("fread");
				break;
			}
			break;
		}
	}

	term_leave_raw();
	if (!stopped) {
		printf("\nsend eos...\n");
		pcm_decode_eos(hdl);
	} else {
		printf("flush decoder...\n");
		pcm_decoder_flush(hdl);
	}

	pcm_decoder_destroy(hdl);
	if (vol_fd >= 0)
		close(vol_fd);
	free(buf);
	fclose(fp);
	printf("done\n");
	return 0;
}
