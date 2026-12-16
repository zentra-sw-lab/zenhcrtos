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
static int g_write = 0;
static int g_slave_mode = 0;
static int g_bypass = 0;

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
		snd_in_fd = open("/dev/sndC0i2si", O_WRONLY);
		printf("open i2si-a\n");
	} else if (g_i2s_b == 1) {
		printf("open i2si-b\n");
		snd_in_fd = open("/dev/sndC2i2sib", O_WRONLY);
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
	params.slave_mode = g_slave_mode;

	if (g_format == 0) {
		params.bitdepth = 16;
	} else if (g_format == 1) {
		params.bitdepth = 32;
	}
	params.start_threshold = 1;
	params.pcm_source = SND_PCM_SOURCE_AUDPAD;
	params.pcm_dest = g_bypass;// 0:dma; 1: bypass
	params.ch_mode = record_ch_mode;

	ret = ioctl(snd_in_fd, SND_IOCTL_HW_PARAMS, &params);
	if (ret < 0) {
		printf("SND_IOCTL_HW_PARAMS error \n");
	}
	printf ("start record %d\n", ret);
	ret = ioctl(snd_in_fd, SND_IOCTL_START, 0);
	if (arg != NULL) {
		char *wav_name = (char *)arg;
		if (strstr(wav_name, "wav") != NULL) {
			struct wave_header header = { 0 };
			snd_generate_wave_header(&header , record_samplerate , params.bitdepth , record_channel);
			if (record_file) {
				fwrite(&header , sizeof(struct wave_header) , 1 , record_file);
			}
		}
	}
	if (g_slave_mode) {
		if (g_i2s_b) {
			pinmux_configure(PINPAD_T14, 0x0); 
		} else {
			pinmux_configure(PINPAD_L16, 0x0); 
		}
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
		if (g_write == 1) {
			printf ("fwrite period_size %d\n", read_size);
			g_write =0;
		}
	} while (!stop_i2s_record);
	printf ("i2s record done\n");
	ioctl(snd_in_fd, SND_IOCTL_DROP, 0);
	ioctl(snd_in_fd, SND_IOCTL_HW_FREE, 0);
	close(snd_in_fd);
	if (record_file) {
		fclose(record_file);
		record_file = NULL;
		printf("fclose file \n");
	}
	if (buf)
		free(buf);
	if (arg)
		free(arg);

	return NULL;
}

static int i2s_record(int argc, char *argv[])
{
	int ret;
	g_write = 1;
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
		g_slave_mode  = atoi(argv[5]);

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

static int stop_i2s_record_test(int argc, char *argv[])
{
	stop_i2s_record = 1;
	g_write = 0;
	g_slave_mode = 0;
	g_i2s_b = 0;
	g_format = 0;
	g_bypass = 0;
	return 0;
}

CONSOLE_CMD(i2s_record_1700, "snd", i2s_record, CONSOLE_CMD_MODE_SELF, "i2s_record_1700 a.bin/a.wav format(0/1) i2s-b(0/1) rate(48000/44100) g_slave_mode(0/1)")
CONSOLE_CMD(stop_i2s_record_1700, "snd", stop_i2s_record_test, CONSOLE_CMD_MODE_SELF, "stop_i2s_record_1700")

static int i2sin_pcm_dest = 0;
static int i2so_fd = -1;
static int i2si_fd = -1;
static int stop_i2s_record_play = 0;

static int i2so_open(int rate, int channels, int bitdepth, int format, int poll_size)
{
	struct snd_pcm_params params = {0};
	int i2so_fd;

	if (g_i2s_b == 0)
		i2so_fd = open("/dev/sndC0i2so", O_WRONLY);
	else 
		i2so_fd = open("/dev/sndC2i2sob", O_WRONLY);

	if (i2so_fd < 0) {
		printf("open i2so failed\n");
		return i2so_fd;
	}
	printf ("i2so_fd fd %d\n", i2so_fd);

	params.access = SND_PCM_ACCESS_RW_INTERLEAVED;
	params.rate = rate;
	params.channels = channels;
	params.bitdepth = bitdepth;
	params.format = format;
	params.sync_mode = AVSYNC_TYPE_FREERUN;
	params.align = SND_PCM_ALIGN_RIGHT;
	params.period_size = 2048;
	params.periods = 16;
	params.start_threshold = 1;
	params.slave_mode = g_slave_mode;
	//params.audio_flush_thres = 50;
	ioctl(i2so_fd, SND_IOCTL_HW_PARAMS, &params);

	ioctl(i2so_fd, SND_IOCTL_AVAIL_MIN, &poll_size);
	printf ("i2so_fd SND_IOCTL_AVAIL_MIN\n");
	ioctl(i2so_fd, SND_IOCTL_START, 0);
	printf ("i2so_fd SND_IOCTL_START\n");
	if (g_slave_mode) {
		if (g_i2s_b) {
			pinmux_configure(PINPAD_T14, 0x0); 
		} else {
			pinmux_configure(PINPAD_L16, 0x0); 
		}
	}
	int volume = 10;
	ioctl(i2so_fd, SND_IOCTL_SET_VOLUME, &volume);

	return i2so_fd;
}

static int i2si_open(int rate, int channels, int bitdepth, int format, int poll_size)
{
	struct snd_pcm_params params = {0};
	int i2si_fd;
	if (g_i2s_b == 0)
		i2si_fd = open("/dev/sndC0i2si", O_WRONLY);
	else 
		i2si_fd = open("/dev/sndC2i2sib", O_WRONLY);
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
	params.slave_mode = g_slave_mode;
	if (i2sin_pcm_dest) {
		params.pcm_dest = SND_PCM_DEST_BYPASS;
	} else {
		params.pcm_dest = SND_PCM_DEST_DMA;
	}

	ioctl(i2si_fd, SND_IOCTL_HW_PARAMS, &params);
	ioctl(i2si_fd, SND_IOCTL_AVAIL_MIN, &poll_size);
	printf ("i2si SND_IOCTL_AVAIL_MIN\n");
	ioctl(i2si_fd, SND_IOCTL_START, 0);
	printf ("i2si SND_IOCTL_START\n");
	if (g_slave_mode) {
		if (g_i2s_b) {
			pinmux_configure(PINPAD_T14, 0x0); 
		} else {
			pinmux_configure(PINPAD_L16, 0x0); 
		}
	}
	return i2si_fd;
}

static void *i2s_record_play_dma_thread(void *arg)
{

	int channels = 2;
	int bitdepth = 32;

	int format = SND_PCM_FORMAT_S24_LE;
	int read_size = 2048;
	char *buf = NULL;
	if (g_format == 1 ) {
		bitdepth = 32;
		format = SND_PCM_FORMAT_S24_LE;
	} else {
		bitdepth = 16;

		format = SND_PCM_FORMAT_S16_LE;
	}

	printf("i2si_rec_play_start: rate 48000\n");
	if (i2so_fd == -1) {
		i2so_fd = i2so_open(48000, channels, bitdepth, format, read_size/(channels * bitdepth / 8));
	}
	if (i2si_fd == -1) {
		i2si_fd = i2si_open(48000, channels, bitdepth, format, read_size/(channels * bitdepth / 8));
	}
	if(!i2sin_pcm_dest) {
		struct snd_xfer xfer = {0};
		buf = malloc(read_size);
		int ret;
		struct pollfd pfdin;
		struct pollfd pfdout;

		memset(&pfdin, 0, sizeof(struct pollfd));
		pfdin.fd = i2si_fd;
		pfdin.events = POLLIN | POLLRDNORM;

		memset(&pfdout, 0, sizeof(struct pollfd));
		pfdout.fd = i2so_fd;
		pfdout.events = POLLOUT | POLLWRNORM;

		xfer.data = buf;
		while(1) {
			if (stop_i2s_record_play) {
				printf("stop i2s record play\n");
				break;
			}
			xfer.frames = read_size / (channels * bitdepth / 8);
			ret = ioctl(i2si_fd, SND_IOCTL_XFER, &xfer);
			if (ret < 0) {
				poll(&pfdin, 1, 50);
				continue;
			}
			//printf("```0x%x, 0x%x, 0x%x, 0x%x```\n", buf[0], buf[1], buf[2], buf[3]);
			ret = ioctl(i2so_fd, SND_IOCTL_XFER, &xfer);
			if (ret < 0) {
				poll(&pfdout, 1, 50);
				continue;
			}
		}
		ioctl(i2so_fd, SND_IOCTL_DROP, 0);
		ioctl(i2so_fd, SND_IOCTL_HW_FREE, 0);
		ioctl(i2si_fd, SND_IOCTL_DROP, 0);
		ioctl(i2si_fd, SND_IOCTL_HW_FREE, 0);
		if (buf) {
			free(buf);
			buf = NULL;
		}

		if (i2so_fd) {
			close(i2so_fd);
			i2so_fd = -1;
		}
		if (i2si_fd) {
			close(i2si_fd);
			i2si_fd = -1;
		}
		if (arg)
			free(arg);
	}
	return NULL;
}

static int new_i2s_record_play_test(int argc, char *argv[])
{
	int ret = 0;
	i2sin_pcm_dest = SND_PCM_DEST_DMA;
	stop_i2s_record_play = 0;
	g_format = 1;//default is 24le
	if (argc > 1)
		g_format = atoi(argv[1]);
	if (argc > 2)
		i2sin_pcm_dest = atoi(argv[2]);
	if (argc > 3)
		g_slave_mode = atoi(argv[3]);
	if (argc > 4)
		g_i2s_b = atoi(argv[4]);
	ret = pthread_create(&wav_i2so_thread_id, NULL, i2s_record_play_dma_thread, NULL);
	if(ret) {
		return -1;
	}
	return 0;
	return 0;
}

static int new_stop_i2s_record_play_bypass(int argc, char *argv[])
{

	printf("stop_i2s_record_play_bypass\n");
	stop_i2s_record_play = 1;
	if (i2sin_pcm_dest) {
		if(i2so_fd > 0) {
			close(i2so_fd);
			i2so_fd = -1;
		}
		if (i2si_fd > 0) {
			close(i2si_fd);
			i2si_fd = -1;
		}
	}
	return 0;
}

CONSOLE_CMD(new_i2s_record_play_test, "snd", new_i2s_record_play_test, CONSOLE_CMD_MODE_SELF, "new_i2s_record_play_test format(0:16le;1:241e) bypass(0/1) slave(0/1) i2sb(0/1)")
CONSOLE_CMD(new_i2s_record_play_test_stop, "snd", new_stop_i2s_record_play_bypass, CONSOLE_CMD_MODE_SELF, "new_i2s_record_play_test_stop")
