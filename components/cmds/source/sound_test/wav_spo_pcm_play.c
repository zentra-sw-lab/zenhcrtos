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
#include <hcuapi/audsink.h>
#include <pthread.h>


static FILE *wav_file = NULL;
static int stop_wav = 0;
static pthread_t wav_spo_thread_id  = 0; 
static int period_size = 1536;
static int wav_spo_init(int channels, int bitdepth, int rate)
{
	if ((bitdepth == 0) || (channels == 0) || (rate == 0)) {
		printf("wav_spo_init fail: bitdepth %d, channels %d, rate %d\n",bitdepth,channels,rate);
		return -1;
	}
	struct snd_pcm_params params = { 0 };

	params.access = SND_PCM_ACCESS_RW_INTERLEAVED;
	params.format = SND_PCM_FORMAT_S16_LE;
	params.sync_mode = AVSYNC_TYPE_FREERUN;
	params.align = SND_PCM_ALIGN_LEFT;
	params.rate = rate;
	params.channels = channels;
	params.period_size = period_size;
	params.periods = 8;
	params.bitdepth = bitdepth;
	params.start_threshold = 2;
	params.pcm_source = SND_SPO_SOURCE_SPODMA;
	params.hdmi_audio_source = HDMI_AUDIO_SOURCE_SPDIF;
	//params.use_spo_dma = 1;

	int fd = open("/dev/sndC0spo", O_WRONLY);
	if (fd < 0) {
		printf("Open /dev/sndC0spo error.\n");
		return -1;
	}
	if (ioctl(fd, SND_IOCTL_HW_PARAMS, &params) != 0) {
		printf("spo hw param error\n");
		close(fd); 
		return -1;
	}
	if (ioctl(fd, SND_IOCTL_START, 0) != 0) {
		printf("spo start error\n");
		close(fd); 
		return -1;
	}
	return fd;
}

static void *wav_spo_play_thread(void *arg)
{

	int ret = 0;
	void *wav;
	int format, sampleRate, channels, bitsPerSample;
	uint32_t data_size = 0;
	char *wav_name = (char *)arg;
	wav = wav_read_open(wav_name);

	if (!wav) {
		printf("wav_read_open %s fail\n", wav_name);
		return NULL;
	}
	if (!wav_get_header(wav, &format, &channels, &sampleRate, &bitsPerSample, NULL)) {
		printf("wav_get_header %s fail\n", wav_name);
		return NULL;
	}
	if(format !=1) {
		printf("Bad wav file %s,format %d\n", wav_name,format);
	}
	wav_read_close(wav);

	int fd = wav_spo_init(channels, bitsPerSample, sampleRate);
	struct snd_xfer xfer = {0};
	struct pollfd pfd = { 0 };
	pfd.fd = fd;
	pfd.events = POLLOUT | POLLWRNORM; 
	uint32_t inputSize = period_size;
	uint8_t *inputBuf = (uint8_t*) malloc(inputSize);

	fseek(wav_file, 40, SEEK_SET);
	fread(&data_size, 1, 4, wav_file);

	if (data_size == 0)
		data_size = 0xffffffff;

	while (data_size > 0 && (!stop_wav)) {
		ret = fread(inputBuf, 1, (inputSize > data_size) ? data_size : inputSize, wav_file);
		if (ret <= 0) {
			break;
		}
		data_size -= ret;
		xfer.data = inputBuf;
		xfer.frames = (ret / (channels * (bitsPerSample/8))) ;
		xfer.tstamp_ms = 0;
		do {
			ret = ioctl(fd, SND_IOCTL_XFER, &xfer);
			if (ret < 0 && !stop_wav) {
				poll(&pfd , 1 , 100);
			}
		} while (ret < 0 && !stop_wav);
	} 

	do {
		snd_pcm_uframes_t delay = 0;
		ioctl(fd, SND_IOCTL_DELAY, &delay);
		if((int)delay < (period_size / (channels * bitsPerSample / 8))) {
			break;
		} else {
			usleep(30*1000);
		}
	} while(!stop_wav);

	close(fd);

	if(inputBuf)
		free(inputBuf);

	if (wav_file) {
		printf("close file\n");
		fclose(wav_file);
		wav_file = NULL;
	}
	free(arg);
	return NULL;
}

static int wav_spo_pcm_play_start(int argc, char *argv[])
{

	int ret = 0;
	stop_wav = 0;
	wav_file = fopen(argv[1], "rb");
	if (!wav_file)
	{
		printf("fopen file fail,please check the file\n");
		return -1;
	}
	ret = pthread_create(&wav_spo_thread_id, NULL, wav_spo_play_thread, strdup(argv[1]));
	if(ret) {
		return -1;
	}
	return 0;
}

static int wav_spo_pcm_play_stop(int argc, char *argv[])
{
	stop_wav = 1;
	if(wav_spo_thread_id)
		pthread_join(wav_spo_thread_id, NULL);
	wav_spo_thread_id = 0;
	printf("stop\n");
	return 0;
}

CONSOLE_CMD(wav_spo_pcm_play_start, "snd", wav_spo_pcm_play_start, CONSOLE_CMD_MODE_SELF,"wav_spo_pcm_play_start filepath")
CONSOLE_CMD(wav_spo_pcm_play_stop, "snd", wav_spo_pcm_play_stop, CONSOLE_CMD_MODE_SELF, "wav_spo_pcm_play_stop")
