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
#include "wav_header.h"
#include <pthread.h>
#include <hcuapi/pinmux.h>

static int stop_i2s_record = 0;
static FILE *record_file = NULL;
static int record_samplerate = 48000;
static int record_channel = 2;
static int record_ch_mode = SND_CH_MODE_STEREO;
static int g_format = 0;//0:16le; 1:24le
static int g_i2s_b = 0;//0:i2s-a; 1: i2s-b
static pthread_t wav_i2so_thread_id  = 0; 
static int pcmi_write = 1;
static int g_slave_mode = 0;


static void *wav_i2si_thread(void *arg)
{
	struct snd_pcm_params params = {0};
	int i,j = 0;
	int total_read_times = 1000;
	int read_size = 1536;

	char *buf = NULL;
	int ret = 0;
	struct pollfd pfd;
	int snd_in_fd = 0;
	struct snd_xfer xfer = {0};

	buf = malloc (read_size);
	memset(buf, 0, read_size);
	if (g_i2s_b == 0) {
		snd_in_fd = open("/dev/sndC0pcmi", O_WRONLY);
		printf("open pcmi-a\n");
	} else if (g_i2s_b == 1) {
		printf("open pcmi-b\n");
		snd_in_fd = open("/dev/sndC2pcmib", O_WRONLY);
	}
	printf ("i2si fd %d\n", snd_in_fd);
	memset(&pfd, 0, sizeof(struct pollfd));
	pfd.fd = snd_in_fd;
	pfd.events = POLLIN | POLLRDNORM;

	params.access = SND_PCM_ACCESS_RW_INTERLEAVED;
	if (g_format == 0) {
		params.format = SND_PCM_FORMAT_S16_LE;
	} else if (g_format == 1) {
		params.format = SND_PCM_FORMAT_S24_LE;
	}
	params.sync_mode = AVSYNC_TYPE_FREERUN;
	params.align = SND_PCM_ALIGN_RIGHT;
	params.rate = record_samplerate;
	params.channels = record_channel;
	params.period_size = read_size;
	params.periods = 16;
	if (g_format == 0) {
		params.bitdepth = 16;
	} else if (g_format == 1) {
		params.bitdepth = 32;
	}
	params.start_threshold = 1;
	params.pcm_source = SND_PCM_SOURCE_AUDPAD;
	params.ch_mode = record_ch_mode;
	params.slave_mode = g_slave_mode;

	ret = ioctl(snd_in_fd, SND_IOCTL_HW_PARAMS, &params);
	if (ret < 0) {
		printf("SND_IOCTL_HW_PARAMS error \n");
	}
	printf ("start record %d\n", ret);
	ret = ioctl(snd_in_fd, SND_IOCTL_START, 0);
	char *wav_name = (char *)arg;
	if (strstr(wav_name, "wav") != NULL) {
		struct wave_header header = { 0 };
		snd_generate_wave_header(&header , record_samplerate , params.bitdepth , record_channel);
		if (record_file) {
			printf ("fwrite wav_header\n");
			fwrite(&header , sizeof(struct wave_header) , 1 , record_file);
		}
	}
	if (g_i2s_b == 1) {
		pinmux_configure(PINPAD_T13, 0xA); //DATA in
		pinmux_configure(PINPAD_T15, 0xA); //LRCLK
		pinmux_configure(PINPAD_T16, 0xA); //BCLK
		printf("pinmux set pcmib\n");
	} else if (g_i2s_b == 0) {
		pinmux_configure(PINPAD_L15, 0x3); //DATA in
		pinmux_configure(PINPAD_L17, 0x3); //LRCLK
		pinmux_configure(PINPAD_L18, 0x3); //BCLK
		printf("pinmux set pcmia\n");
	}
	xfer.data = buf;
	xfer.frames = read_size / ((params.channels) * (params.bitdepth) / 8);
	do {
		ret = ioctl(snd_in_fd, SND_IOCTL_XFER, &xfer);
		if (ret < 0) {
			usleep(5 * 1000);
			continue;
		}
		if (record_file) {
			fwrite (xfer.data, read_size, 1, record_file);
		}
		if(pcmi_write == 1) {
			printf ("fwrite period_size %d\n", read_size);
			pcmi_write = 0;
		}
	} while (!stop_i2s_record);
	printf ("\n*********************\npcmi record done\n");
	ioctl(snd_in_fd, SND_IOCTL_DROP, 0);
	ioctl(snd_in_fd, SND_IOCTL_HW_FREE, 0);
	close(snd_in_fd);
	if (record_file) {
		fclose(record_file);
		record_file = NULL;
		printf("fclose file\n");
	}
	if (buf)
		free(buf);
	vTaskDelete(NULL);
}

static int pcmi_record(int argc, char *argv[])
{
	int ret;
	pcmi_write = 1;
	if (argc < 2) {
		record_file = fopen("/media/sda1/rec.lpcm", "w+");
	} else {
		record_file = fopen(argv[1], "w+");
	}
	if (argc > 2)
		g_format = atoi(argv[2]);

	if (argc > 3)
		g_i2s_b = atoi(argv[3]);

	if (argc > 4)
		record_samplerate  = atoi(argv[4]);
	if (argc > 5)
		g_slave_mode = atoi(argv[5]);

	if (record_samplerate == 0) {
		record_samplerate = 48000;
		printf("record_samplerate is 48000\n");
	}
	stop_i2s_record = 0;
	if (!record_file) {
		printf("i2s_rec_start,fopen fail\n");
		return -1;
	} else {
		printf("i2s_rec_start,fopen %s\n",argv[1]);
	}

	ret = pthread_create(&wav_i2so_thread_id, NULL, wav_i2si_thread, strdup(argv[1]));
	if(ret) {
		return -1;
	}
	return 0;
}

static int stop_pcmi_record(int argc, char *argv[])
{
	stop_i2s_record = 1;
	pcmi_write = 0;
	g_slave_mode = 0;
	g_i2s_b = 0;
	g_format = 0;
	return 0;
}

CONSOLE_CMD(pcmi_record, "snd", pcmi_record, CONSOLE_CMD_MODE_SELF, "pcmi_record a.bin/a.wav format(0/1) i2s-b(0/1) rate(48000/44100) g_slave_mode(0/1)")
CONSOLE_CMD(stop_pcmi_record, "snd", stop_pcmi_record, CONSOLE_CMD_MODE_SELF, "stop_i2s_record")
