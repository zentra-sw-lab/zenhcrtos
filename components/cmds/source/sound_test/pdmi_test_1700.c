#include <unistd.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <hcuapi/pinmux.h>
#include <hcuapi/snd.h>
#include <hcuapi/avsync.h>
#include <kernel/lib/console.h>
#include "wav_header.h"
#include <pthread.h>

static bool stop_i2si0 = 0;
static FILE *record_file1 = NULL;

static int pdmi_ch = 2;
static int pdmi_rate = 44100;
static pthread_t i2si0_thread_id = 0;


static void *i2si0_test_thread(void *arg)
{
	struct snd_pcm_params params = {0};
	int period_size = 2048;
	int channels = pdmi_ch;
	int rate = pdmi_rate;
	int periods = 16;
	int bitdepth = 16;

	char *buf = NULL;
	int ret = 0;
	snd_pcm_uframes_t poll_size = period_size;

	struct pollfd pfd;
	int snd_in_fd = 0;
	struct snd_xfer xfer = {0};
	int buf_size = period_size;

	buf = malloc (buf_size);
	memset(buf, 0, buf_size);
	char *temp_buffer = malloc (buf_size);

	snd_in_fd = open("/dev/sndC0pdmi0", O_WRONLY);
	if(snd_in_fd < 0){
		printf("open sndC0pdmi0 error \n");
		return NULL;
	}
	printf("open sndC0pdmi0 ok \n");

	memset(&pfd, 0, sizeof(struct pollfd));
	pfd.fd = snd_in_fd;
	pfd.events = POLLIN | POLLRDNORM;

	params.access = SND_PCM_ACCESS_RW_INTERLEAVED;
	params.format = SND_PCM_FORMAT_S16_LE;
	params.sync_mode = AVSYNC_TYPE_FREERUN;
	params.align = SND_PCM_ALIGN_RIGHT;
	params.rate = rate;
	params.channels = channels;
	params.period_size = period_size;
	params.periods = periods;
	params.bitdepth = bitdepth;
	params.start_threshold = 1;
	ioctl(snd_in_fd, SND_IOCTL_HW_PARAMS, &params);
	ioctl(snd_in_fd, SND_IOCTL_START, 0);

	printf ("start record\n");
	usleep(50*1000);
	xfer.data = buf;
	xfer.frames = buf_size / (channels * params.bitdepth / 8);
	do {
		ret = ioctl(snd_in_fd, SND_IOCTL_XFER, &xfer);
		if (ret < 0) {
			usleep(1000);
			continue;
		}
		if (record_file1) {
        	fwrite(xfer.data, buf_size, 1, record_file1);
		}
	} while (!stop_i2si0);

	if(record_file1) {
		fclose(record_file1);
		record_file1 = NULL;
	}
	printf ("record done, dump data to check\n");
	ioctl(snd_in_fd, SND_IOCTL_DROP, 0);
	ioctl(snd_in_fd, SND_IOCTL_HW_FREE, 0);
	close(snd_in_fd);
	free(buf);
	free(temp_buffer);
	return NULL;
}

static int pdmi_record_start(int argc, char *argv[])
{
    int ret;
	stop_i2si0 = 0;
	record_file1 = fopen(argv[1], "w+");
	if (record_file1) {
		printf("fopen1 ok\n");
	}
	if (argc > 2)
		pdmi_ch = (atoi(argv[2]) >= 2) ? 2 : 1;
	if (argc > 3)
		pdmi_rate = atoi(argv[3]);
	ret = pthread_create(&i2si0_thread_id, NULL, i2si0_test_thread, NULL);
    if(ret) {
        return -1;
    }

	return 0;
}

static int pdmi_record_stop(int argc, char *argv[])
{
	stop_i2si0 = 1;
	if(i2si0_thread_id)
		pthread_join(i2si0_thread_id, NULL);
	i2si0_thread_id = 0;
	return 0;
}

CONSOLE_CMD(pdmi_record, "snd", pdmi_record_start, CONSOLE_CMD_MODE_SELF, "pdmi_record filepath [channels] [rate]")
CONSOLE_CMD(pdmi_record_stop, "snd", pdmi_record_stop, CONSOLE_CMD_MODE_SELF, "pdmi_record_stop")
