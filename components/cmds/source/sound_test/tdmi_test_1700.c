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
#include <pthread.h>
#include <hcuapi/pinmux.h>

static pthread_t thread_id = 0;
static int stop_tdmi = 0;

static int tdmi_channels = 0;
static int tdmi_bitdepth = 16;
static int tdmi_rate = 48000;
static int g_write = 0;
static FILE *record_file = NULL;

static void *tdmi_test(void *arg);

static int tdmi_has_valid_data(const void *buf, size_t len)
{
	const unsigned char *p = (const unsigned char *)buf;
	size_t i = 0;

	for (i = 0; i < len; i++) {
		if (p[i] != 0) {
			return 1;
		}
	}
	return 0;
}

static void *tdmi_test(void *arg)
{
	struct snd_pcm_params params;
	int period_size = 4096;
	int channels = tdmi_channels;//4;//8;
	int rate = tdmi_rate;
	int periods = 16;
	int bitdepth = tdmi_bitdepth;
	printf ("start tdmi record\n");

	int read_times = 0;
	char *buf = NULL;
	int ret = 0;
	snd_pcm_uframes_t poll_size = period_size;
	long long detect_frames = 0;
	long long max_detect_frames = 0;
	int write_started = 0;

	struct pollfd pfd;
	int snd_tdmi_fd = 0;
	struct snd_xfer xfer = {0};

	buf = malloc (period_size);
	memset(buf, 0, period_size);

	snd_tdmi_fd = open("/dev/sndC0tdmi", O_WRONLY);
	printf ("tdmi fd %d\n", snd_tdmi_fd);

	memset(&pfd, 0, sizeof(struct pollfd));
	pfd.fd = snd_tdmi_fd;
	pfd.events = POLLOUT | POLLWRNORM;

	params.access = SND_PCM_ACCESS_RW_INTERLEAVED;
	switch (bitdepth) {
	case 24:
		params.format = SND_PCM_FORMAT_S24_LE;
		break;
	case 32:
		params.format = SND_PCM_FORMAT_S32_LE;
		break;
	case 16:
	default:
		params.format = SND_PCM_FORMAT_S16_LE;
		bitdepth = 16;
		break;
	}
	params.sync_mode = AVSYNC_TYPE_FREERUN;
	params.align = SND_PCM_ALIGN_RIGHT;
	params.rate = rate;
	params.channels = channels;
	params.period_size = period_size;
	params.periods = periods;
	params.bitdepth = bitdepth;
	params.start_threshold = 1;
	ioctl(snd_tdmi_fd, SND_IOCTL_HW_PARAMS, &params);
	ioctl(snd_tdmi_fd, SND_IOCTL_START, 0);
	printf ("start record, wait valid data (timeout 3s)\n");

	char *raw_name = (char *)arg;

	xfer.data = buf;
	xfer.frames = period_size / (channels * params.bitdepth / 8);
	max_detect_frames = (long long)rate * 3;
	int cnt = 0;
	do {
		size_t data_bytes = 0;

		ret = ioctl(snd_tdmi_fd, SND_IOCTL_XFER, &xfer);
		if (ret < 0) {
			usleep(1000);
			continue;
		}
		data_bytes = xfer.frames * channels * params.bitdepth / 8;
		if (!write_started) {
			detect_frames += xfer.frames;
			if (tdmi_has_valid_data(xfer.data, data_bytes)) {
				record_file = fopen((const char *)arg, "w+");
				if (!record_file) {
					printf("tdmi open record file failed: %s\n", (char *)arg);
					break;
				}
				write_started = 1;
				printf("valid data detected, start write\n");
			} else if (detect_frames >= max_detect_frames) {
				printf("no valid data within 3s, stop\n");
				break;
			}
		}
		if (write_started) {
		if (write_started && record_file) {
			fwrite (xfer.data, data_bytes, 1, record_file);
		}
		if (write_started && g_write == 1) {
			printf ("fwrite period_size %d\n", period_size);
			g_write =0;
		}
	} while (!stop_tdmi);
	printf ("record done\n");

	ioctl(snd_tdmi_fd, SND_IOCTL_DROP, 0);
	ioctl(snd_tdmi_fd, SND_IOCTL_HW_FREE, 0);
	close(snd_tdmi_fd);
	if (record_file) {
		fclose(record_file);
		record_file = NULL;
		printf("fclose file \n");
	}
	free(buf);
	if (raw_name)
		free(raw_name);
	printf ("stop record\n");
	return NULL;
}

static int tdmi_start(int argc, char *argv[])
{
	int ret;
	const char *file_arg = NULL;
	char *thread_arg = NULL;

	stop_tdmi = 0;
	tdmi_channels = 8;//default 8 channels
	tdmi_bitdepth = 16;
	tdmi_rate = 48000;
	g_write = 1;
	if (argc > 1)
		file_arg = argv[1];
	if (argc > 2)
		tdmi_channels = atoi(argv[2]);
	if (argc > 3)
		tdmi_bitdepth = atoi(argv[3]);
	if (argc > 4)
		tdmi_rate = atoi(argv[4]);
	if (!file_arg) {
		printf("tdmi_start need filepath\n");
		return -1;
	}
	record_file = NULL;
	printf("tdmi target path: %s\n", file_arg);

	thread_arg = strdup(file_arg);

	ret = pthread_create(&thread_id, NULL, tdmi_test, thread_arg);
	if(ret) {
		return -1;
	}
	return 0;
}

static int tdmi_stop(int argc, char *argv[])
{
	stop_tdmi = 1;
	tdmi_channels = 0;
	g_write = 0;
	printf("stop_tdmi\n");
	if(thread_id)
		pthread_join(thread_id, NULL);
	thread_id = 0;
	return 0;
}
//use hichip_hc16xx_db_a3300_v10_projector_cast_defconfig,use es7243i 4 adcs to record 8 channels.
CONSOLE_CMD(tdmi_start, "snd", tdmi_start, CONSOLE_CMD_MODE_SELF, "tdmi_start filepath channels bitdepth samplerate")
CONSOLE_CMD(tdmi_stop, "snd", tdmi_stop, CONSOLE_CMD_MODE_SELF, "tdmi_stop")
