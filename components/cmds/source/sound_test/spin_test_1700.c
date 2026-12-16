#include <stdio.h>
#include <unistd.h>
#include <string.h>
#include <stdlib.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <hcuapi/snd.h>
#include <hcuapi/avsync.h>
#include <kernel/lib/console.h>
#include <pthread.h>

static char *buf = NULL;
static int stop_spin = 0;
static FILE *wav_file = NULL;
static int g_format = 0;
static pthread_t wav_i2so_thread_id  = 0; 
static int g_write = 0;
/***************spin test *****************/
static void *spin_test_thread(void *arg)

{
	struct snd_pcm_params params;
	int channels = 2;
	int rate = 44100;
	int periods = 16;
	int bitdepth = 16;

	if(g_format == 1)
		bitdepth = 32;
	snd_pcm_format_t format = SND_PCM_FORMAT_S16_LE;

	if(g_format == 1)
		format = SND_PCM_FORMAT_S24_LE;

	int align = SND_PCM_ALIGN_RIGHT;
	snd_pcm_access_t access = SND_PCM_ACCESS_RW_INTERLEAVED;
	int period_size = 2048;

	int total_read_times = 600;
	int read_size = period_size;
	int record_size = read_size * total_read_times;

	int read_times = 0;
	int ret = 0;
	snd_pcm_uframes_t poll_size = period_size;

	struct pollfd pfd;
	int snd_in_fd = 0;
	struct snd_xfer xfer = {0};

	char *ch0 = NULL;

	if(!buf)
		buf = malloc (read_size);//memory leak, only for test.
	memset(buf, 0, read_size);

	ch0 = malloc (record_size);
	memset(ch0, 0, record_size);
	printf ("ch0 %p\n", ch0);

	snd_in_fd = open("/dev/sndC1spin", O_WRONLY);
	printf ("spin fd %d\n", snd_in_fd);

	memset(&pfd, 0, sizeof(struct pollfd));
	pfd.fd = snd_in_fd;
	pfd.events = POLLIN | POLLRDNORM;

	params.access = access;
	params.format = format;
	params.sync_mode = AVSYNC_TYPE_FREERUN;
	params.align = align;
	params.rate = rate;
	params.channels = channels;
	params.period_size = period_size;
	params.periods = periods;
	params.bitdepth = bitdepth;
	params.start_threshold = 1;
	ioctl(snd_in_fd, SND_IOCTL_HW_PARAMS, &params);
	ioctl(snd_in_fd, SND_IOCTL_START, 0);
	printf ("start record\n");

	xfer.data = buf;
	xfer.frames = period_size / (channels * params.bitdepth / 8);
	do {
		ret = ioctl(snd_in_fd, SND_IOCTL_XFER, &xfer);
		if (ret < 0) {
			poll(&pfd, 1, 100);
			continue;
		}
		if (wav_file) {
			fwrite(xfer.data, period_size, 1, wav_file);
		}
		if (g_write) {
			printf ("fwrite period_size %d ok\n", period_size);
			g_write = 0;
		}
	} while (!stop_spin);
	printf ("record done, dump data to check\n");
	if (wav_file) {
		fclose(wav_file);
		wav_file = NULL;
	}
	ioctl(snd_in_fd, SND_IOCTL_DROP, 0);
	ioctl(snd_in_fd, SND_IOCTL_HW_FREE, 0);
	close(snd_in_fd);

	free(ch0);

	vTaskDelete(NULL);
}

static int spin_test(int argc, char *argv[])
{
	wav_file = fopen(argv[1], "w+");
	g_format = 0;
	g_write = 1;

	int ret = pthread_create(&wav_i2so_thread_id, NULL, spin_test_thread, strdup(argv[1]));
	if(ret) {
		return -1;
	}
	return 0;
}

static int spin_test_stop(int argc, char *argv[])
{
	stop_spin = 1;
	g_format = 0;
	g_write = 0;

	return 0;
}

static int spin_24le_test(int argc, char *argv[])
{
	wav_file = fopen(argv[1], "w+");
	g_format = 1;
	stop_spin = 0;

	int ret = pthread_create(&wav_i2so_thread_id, NULL, spin_test_thread, strdup(argv[1]));
	if(ret) {
		return -1;
	}
	return 0;
}

CONSOLE_CMD(spin, "snd", spin_test, CONSOLE_CMD_MODE_SELF, "spin filepath")
CONSOLE_CMD(spin_test_stop, "snd", spin_test_stop, CONSOLE_CMD_MODE_SELF, "spin_test_stop")

CONSOLE_CMD(spin_24le, "snd", spin_24le_test, CONSOLE_CMD_MODE_SELF, "spin_24le_test filepath")
CONSOLE_CMD(spin_24le_stop, "snd", spin_test_stop, CONSOLE_CMD_MODE_SELF, "spin_24le_stop")
