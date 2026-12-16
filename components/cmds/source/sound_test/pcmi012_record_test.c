#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>
#include <hcuapi/pinmux.h>
#include <hcuapi/snd.h>
#include <hcuapi/avsync.h>
#include <kernel/lib/console.h>
#include "wav_header.h"
#include <pthread.h>

static bool stop_pcmi012 = 0;
static FILE *record_file = NULL;
static pthread_t pcmi_thread_id = 0;
static int format = 0;
static int i2si0 = 0;

static void *pcmi_test_thread(void *arg)
{

	struct snd_pcm_params params = {0};
	int period_size = 1536;
	int channels = 2;//use 1 channel
	int rate = 48000;
	int periods = 16;
	int bitdepth = 16;
	if (format == 1)
		bitdepth = 32;
	else if (format == 0)
		bitdepth = 16;

	char *buf = NULL;
	int ret = 0;
	int i;
	snd_pcm_uframes_t poll_size = period_size;

	struct pollfd pfd;
	int snd_in_fd = 0;
	struct snd_xfer xfer = {0};

	buf = malloc (period_size);
	memset(buf, 0, period_size);
/*
	struct wave_header header = { 0 };
	snd_generate_wave_header(&header , rate , bitdepth , channels);
	if (record_file) {
		fwrite(&header , sizeof(struct wave_header) , 1 , record_file);
	}
*/
	//if use pcmi0,need check below pins not use by other function!!!
	if (i2si0 == 0) {
		pinmux_configure(PINPAD_L02, 0x5); //pcmi0 FS(lrclk)
		pinmux_configure(PINPAD_L05, 0x5); //pcmi0 bclk
		pinmux_configure(PINPAD_L04, 0x5); //pcmi0 mclk
		pinmux_configure(PINPAD_L01, 0x5); //pcmi0 datai

		snd_in_fd = open("/dev/sndC0pcmi0", O_WRONLY);
	} else if (i2si0 == 1) {
		pinmux_configure(PINPAD_R09, 0x7); //pcmi0 FS(lrclk)
		pinmux_configure(PINPAD_R10, 0x7); //pcmi0 bclk
		pinmux_configure(PINPAD_R07, 0x7); //pcmi0 mclk
		pinmux_configure(PINPAD_R08, 0x7); //pcmi0 datai

		snd_in_fd = open("/dev/sndC0i2si0", O_WRONLY);
	}

	if (snd_in_fd < 0) {
		printf ("open %s error\n", (i2si0 == 1) ? "i2si0" : "pcmi0");
	} else {
		printf ("open %s ok\n", (i2si0 == 1) ? "i2si0" : "pcmi0");
	}

	memset(&pfd, 0, sizeof(struct pollfd));
	pfd.fd = snd_in_fd;
	pfd.events = POLLIN | POLLRDNORM;

	params.access = SND_PCM_ACCESS_RW_NONINTERLEAVED;//use noninterleaved
	if (format == 0) {
		params.format = SND_PCM_FORMAT_S16_LE;
	} else if (format == 1) {
		params.format = SND_PCM_FORMAT_S24_LE;
	}
	params.sync_mode = AVSYNC_TYPE_FREERUN;
	params.align = SND_PCM_ALIGN_RIGHT;
	params.rate = rate;
	params.channels = channels;
	params.period_size = period_size;
	params.periods = periods;
	params.bitdepth = bitdepth;
	params.start_threshold = 1;
	xfer.data = buf;
	xfer.frames = period_size / (channels * params.bitdepth / 8);
	ioctl(snd_in_fd, SND_IOCTL_HW_PARAMS, &params);
	ioctl(snd_in_fd, SND_IOCTL_START, 0);
	printf("start recoder \n");
	usleep(50*1000);


	do {
		ret = ioctl(snd_in_fd, SND_IOCTL_XFER, &xfer);
		if (ret < 0) {
			usleep(1000);
			continue;
		}
		//if (record_file) {
			//fwrite (xfer.data, period_size, 1, record_file);
		//}


	} while (!stop_pcmi012);
	printf ("record done, dump data to check\n");

	if (record_file) {
		printf ("fwrite ok\n");
		fclose(record_file);
		printf ("fclose ok\n");
	}

	printf ("snd hw free\n");
	ioctl(snd_in_fd, SND_IOCTL_DROP, 0);
	ioctl(snd_in_fd, SND_IOCTL_HW_FREE, 0);
	close(snd_in_fd);

	free(buf);
	return NULL;
}

static int stop_pcmi_test(int argc, char *argv[])
{
	stop_pcmi012 = 1;
	format = 0;
	i2si0 = 0;
	if(pcmi_thread_id)
		pthread_join(pcmi_thread_id, NULL);
	pcmi_thread_id = 0;
	return 0;
}

static int pcmi_test(int argc, char *argv[])
{
    int ret;
	stop_pcmi012 = 0;
	i2si0 = 0;
	format = 0;
	record_file = fopen(argv[1], "w+");
	if (record_file) {
		printf("fopen ok\n");
	}
	ret = pthread_create(&pcmi_thread_id, NULL, pcmi_test_thread, NULL);
    if(ret) {
        return -1;
    }

	return 0;
}

static int pcmi24bit_test(int argc, char *argv[])
{
	int ret;
	stop_pcmi012 = 0;
	i2si0 = 0;
	format = 1;
	record_file = fopen(argv[1], "w+");
	if (record_file) {
		printf("fopen ok\n");
	}
	ret = pthread_create(&pcmi_thread_id, NULL, pcmi_test_thread, NULL);
	if(ret) {
		return -1;
	}

	return 0;
}

static int i2si0_16bit_test(int argc, char *argv[])
{
    int ret;
	stop_pcmi012 = 0;
	format = 0;
	i2si0 = 1;
	record_file = fopen(argv[1], "w+");
	if (record_file) {
		printf("fopen ok\n");
	}
	ret = pthread_create(&pcmi_thread_id, NULL, pcmi_test_thread, NULL);
    if(ret) {
        return -1;
    }

	return 0;
}

static int i2si0_24bit_test(int argc, char *argv[])
{
	int ret;
	stop_pcmi012 = 0;
	format = 1;
	i2si0 = 1;
	record_file = fopen(argv[1], "w+");
	if (record_file) {
		printf("fopen ok\n");
	}
	ret = pthread_create(&pcmi_thread_id, NULL, pcmi_test_thread, NULL);
	if(ret) {
		return -1;
	}

	return 0;
}

CONSOLE_CMD(pcmi0_test, "snd", pcmi_test, CONSOLE_CMD_MODE_SELF, "pcmi0_test a.wav")
CONSOLE_CMD(stop_pcmi0_test, "snd", stop_pcmi_test, CONSOLE_CMD_MODE_SELF, "stop_pcmi0_test")

CONSOLE_CMD(pcmi24bit_test, "snd", pcmi24bit_test, CONSOLE_CMD_MODE_SELF, "pcmi24bit_test a.wav")
CONSOLE_CMD(stop_pcmi24bit_test, "snd", stop_pcmi_test, CONSOLE_CMD_MODE_SELF, "stop_pcmi24bit_test")

CONSOLE_CMD(i2si0_16bit_test, "snd", i2si0_16bit_test, CONSOLE_CMD_MODE_SELF, "i2si0_16bit_test a.wav")
CONSOLE_CMD(stop_i2si0_16bit_test, "snd", stop_pcmi_test, CONSOLE_CMD_MODE_SELF, "stop_i2si0_16bit_test")

CONSOLE_CMD(i2si0_24bit_test, "snd", pcmi24bit_test, CONSOLE_CMD_MODE_SELF, "i2si0_24bit_test a.wav")
CONSOLE_CMD(stop_i2si0_24bit_test, "snd", stop_pcmi_test, CONSOLE_CMD_MODE_SELF, "stop_i2si0_24bit_test")
