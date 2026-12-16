#include <unistd.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <kernel/lib/console.h>
#include <hcuapi/snd.h>
#include <hcuapi/avsync.h>
#include "wavreader.h"
#include "wav_header.h"

static FILE *record_file = NULL;
static FILE *play_file = NULL;

static int i2si_fd = -1;
static uint8_t *buf = NULL;
static int stop_i2s_record = 0;
static int record_play_rate = 44100;
static int spo_fd = -1;

static int i2si_open(int rate, int channels, int bitdepth, int format, int poll_size)
{
	struct snd_pcm_params params = {0};
	int i2si_fd;

	i2si_fd = open("/dev/sndC0i2si", O_WRONLY);
	printf ("i2si fd %d\n", i2si_fd);

	params.access = SND_PCM_ACCESS_RW_INTERLEAVED;
	params.format = format;
	params.sync_mode = AVSYNC_TYPE_FREERUN;
	params.align = SND_PCM_ALIGN_RIGHT;
	params.rate = rate;
	params.channels = channels;
	params.period_size = 2048;
	params.periods = 16;
	params.bitdepth = bitdepth;
	params.start_threshold = 1;
	params.pcm_source = SND_PCM_SOURCE_AUDPAD;

	params.pcm_dest = SND_PCM_DEST_DMA;//SND_PCM_DEST_BYPASS

	ioctl(i2si_fd, SND_IOCTL_HW_PARAMS, &params);
	ioctl(i2si_fd, SND_IOCTL_AVAIL_MIN, &poll_size);
	printf ("i2si SND_IOCTL_AVAIL_MIN\n");
	ioctl(i2si_fd, SND_IOCTL_START, 0);
	printf ("i2si SND_IOCTL_START\n");
	return i2si_fd;
}

static int spdif_open(int rate, int channels, int bitdepth, int format, int poll_size)
{
	struct snd_pcm_params params = {0};
	int spo_fd = open("/dev/sndC0spo", O_WRONLY);
	if (spo_fd < 0) {
		printf("open spo failed\n");
		return spo_fd;
	}

	params.access = SND_PCM_ACCESS_RW_INTERLEAVED;
	params.rate = rate;//i2si 多少就填多少
	params.channels = channels;//i2si 多少就填多少
	params.bitdepth = bitdepth;//i2si 多少就填多少
	params.format = format;//i2si 多少就填多少
	params.sync_mode = AVSYNC_TYPE_FREERUN;
	params.align = SND_PCM_ALIGN_RIGHT;
	params.period_size = 1536;
	params.periods = 8;
	params.start_threshold = 1;
	params.pcm_source = SND_SPO_SOURCE_SPODMA;
	params.hdmi_audio_source = HDMI_AUDIO_SOURCE_SPDIF;
	ioctl(spo_fd, SND_IOCTL_HW_PARAMS, &params);
	ioctl(spo_fd, SND_IOCTL_AVAIL_MIN, &poll_size);
	ioctl(spo_fd, SND_IOCTL_START, 0);

	return spo_fd;
} 

static void i2s_record_spdif_play_thread(void *arg)
{

	int channels = 2;
	int bitdepth = 16;
	int format = SND_PCM_FORMAT_S16_LE;
	int read_size = 2048;

	printf("i2si_rec_play_start: rate %d\n",record_play_rate);
	if (spo_fd == -1) {
		spo_fd = spdif_open(record_play_rate, channels, bitdepth, format, read_size/(channels * bitdepth / 8));
	}
	if (i2si_fd == -1) {
		i2si_fd = i2si_open(record_play_rate, channels, bitdepth, format, read_size/(channels * bitdepth / 8));
	}

	struct wave_header header = { 0 };
	snd_generate_wave_header(&header , record_play_rate , bitdepth , channels);
	if (record_file) {
		fwrite(&header , sizeof(struct wave_header) , 1 , record_file);
	}

	if (play_file) {
		fwrite(&header , sizeof(struct wave_header) , 1 , play_file);
	}

	struct snd_xfer xfer = {0};
	buf = malloc(read_size);
	int ret;
	struct pollfd pfdin;
	struct pollfd pfdout;

	memset(&pfdin, 0, sizeof(struct pollfd));
	pfdin.fd = i2si_fd;
	pfdin.events = POLLIN | POLLRDNORM;

	memset(&pfdout, 0, sizeof(struct pollfd));
	pfdout.fd = spo_fd;
	pfdout.events = POLLOUT | POLLWRNORM;

	xfer.data = buf;
	int write = 1, play = 1;
	while(!stop_i2s_record) {
		xfer.frames = read_size / (channels * bitdepth / 8);
		ret = ioctl(i2si_fd, SND_IOCTL_XFER, &xfer);
		if (ret < 0) {
			poll(&pfdin, 1, 50);
			continue;
		}
		if (record_file) {
			fwrite (xfer.data, read_size, 1, record_file);
		}
		if(write) {
			printf ("fwrite period_size %d\n", read_size );
			write = 0;
		}
		xfer.tstamp_ms = 0;
		//printf("```0x%x, 0x%x, 0x%x, 0x%x```\n", buf[0], buf[1], buf[2], buf[3]);
		ret = ioctl(spo_fd, SND_IOCTL_XFER, &xfer);
		if (ret < 0) {
			poll(&pfdout, 1, 50);
			continue;
		}
		if (play_file) {
			fwrite(xfer.data, read_size, 1, play_file);
		}
		if(play) {
			printf ("play fwrite period_size %d\n", read_size );
			play = 0;
		}
	}

	ioctl(spo_fd, SND_IOCTL_DROP, 0);
	ioctl(spo_fd, SND_IOCTL_HW_FREE, 0);
	ioctl(i2si_fd, SND_IOCTL_DROP, 0);
	ioctl(i2si_fd, SND_IOCTL_HW_FREE, 0);

	if (record_file) {
		fclose(record_file);
		record_file = NULL;
		printf("fclose file ok\n");
	}

	if (play_file) {
		fclose(play_file);
		play_file = NULL;
		printf("play fclose file ok\n");
	}

	if (buf) {
		free(buf);
		buf = NULL;
	}

	if (spo_fd) {
		close(spo_fd);
		spo_fd = -1;
	}
	if (i2si_fd) {
		close(i2si_fd);
		i2si_fd = -1;
	}
	vTaskDelete(NULL);
}

static int i2s_record_spdif_play(int argc, char *argv[])
{
	int ret = 0;
	record_play_rate = 48000;
	stop_i2s_record = 0;
	/*record_file = fopen(argv[1], "w+");
	if (record_file) {
		printf("fopen file ok\n");
	}
	play_file = fopen(argv[2], "w+");
	if (play_file) {
		printf("play_file fopen file ok\n");
	}*/
	ret = xTaskCreate(i2s_record_spdif_play_thread, "i2s_record_spdif_play",
		0x2000, NULL, portPRI_TASK_HIGH, NULL);
	if(ret != pdTRUE) {
		return -1;
	}
	return 0;
}

static int stop_i2s_record_play(int argc, char *argv[])
{

	printf("stop_i2s_record_play_dma\n");
	stop_i2s_record = 1;
	return 0;
}

/////////////////////////////////////////////////////////////////////////////////////////////
/* i2s record and play use SND_PCM_DEST_DMA mode */
CONSOLE_CMD(i2s_record_spdif_play, "snd", i2s_record_spdif_play, CONSOLE_CMD_MODE_SELF, "i2s_record_spdif_play")
CONSOLE_CMD(i2s_record_spdif_play_stop, "snd", stop_i2s_record_play, CONSOLE_CMD_MODE_SELF, "i2s_record_spdif_play_stop")
