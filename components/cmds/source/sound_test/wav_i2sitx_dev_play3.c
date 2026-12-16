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
static pthread_t wav_i2so_thread_id  = 0; 
static int period_size = 1536;
static int sync_mode = AVSYNC_TYPE_FREERUN;
static int i2sitx_dev_format = 0;
static int i2sitx_dev_fd = -1;

static int wav_i2sitx_init3(int channels, int bitdepth, int rate)
{
	if ((bitdepth == 0) || (channels == 0) || (rate == 0)) {
		printf("wav_i2so_init fail: bitdepth %d, channels %d, rate %d\n",bitdepth,channels,rate);
		return -1;
	}
	struct snd_pcm_params params = { 0 };

	params.access = SND_PCM_ACCESS_RW_INTERLEAVED;

	if (i2sitx_dev_format == 1)
		params.format = SND_PCM_FORMAT_S16;
	else if (i2sitx_dev_format == 2)
		params.format = SND_PCM_FORMAT_S24;


	params.sync_mode = sync_mode;
	params.align = SND_PCM_ALIGN_RIGHT;
	params.rate = rate;
	params.channels = channels;
	params.period_size = 1536;//period_size;
	params.periods = 8;//20;
	if (i2sitx_dev_format == 2) {
		params.bitdepth = 32;
	} else {
		params.bitdepth = bitdepth;
	}
	params.start_threshold = 768;

	int fd = open ("/dev/i2sitx", O_WRONLY);
	if (fd < 0) {
		printf("Open /dev/sndC0i2sitx fail.\n");
		return -1;
	}
	i2sitx_dev_fd = fd;
	if (ioctl(fd, SND_IOCTL_HW_PARAMS, &params) != 0) {
		printf("i2sitx hw param error\n");
		close(fd); 
		return -1;
	}
	return fd;
}


#define S16TOS24R(in) ((int32_t)(in) << 8)

static void i2so_copy_s16_to_s24_2(void *dst, void *src, snd_pcm_uframes_t frames,
		      snd_pcm_uframes_t pitch, uint8_t channels_in,
		      snd_pcm_access_t access, int dup)
{
	int16_t *in, *in2;
	int32_t *out;
	uint8_t ch;
	int istep;
	int ostep;
	snd_pcm_uframes_t i;

	if (access == SND_PCM_ACCESS_RW_INTERLEAVED) {
		istep = channels_in;
	} else {
		istep = 1;
	}

	if (channels_in == 1) {
		ostep = 2;
	} else {
		ostep = channels_in;
	}

	for (ch = 0; ch < channels_in; ch++) {
		in2 = NULL;
		if (access == SND_PCM_ACCESS_RW_INTERLEAVED) {
			if (channels_in == 2) {
				switch (dup) {
				case AUDSINK_PCM_DUPLICATE_STEREO:
					in = (int16_t *)src + ch;
					break;
				case AUDSINK_PCM_DUPLICATE_LEFT:
					in = (int16_t *)src;
					break;
				case AUDSINK_PCM_DUPLICATE_RIGHT:
					in = (int16_t *)src + 1;
					break;
				case AUDSINK_PCM_DUPLICATE_MONO:
				default:
					in = (int16_t *)src;
					in2 = (int16_t *)src + 1;
					break;
				}
			} else {
				in = (int16_t *)src + ch;
			}
		} else {
			if (channels_in == 2) {
				switch (dup) {
				case AUDSINK_PCM_DUPLICATE_STEREO:
					in = (int16_t *)src + ch * pitch;
					break;
				case AUDSINK_PCM_DUPLICATE_LEFT:
					in = (int16_t *)src;
					break;
				case AUDSINK_PCM_DUPLICATE_RIGHT:
					in = (int16_t *)src + pitch;
					break;
				case AUDSINK_PCM_DUPLICATE_MONO:
				default:
					in = (int16_t *)src;
					in2 = (int16_t *)src + pitch;
					break;
				}
			} else {
				in = (int16_t *)src + ch * pitch;
			}
		}

		out = (int32_t *)dst + ch;

		if (in2) {
			for (i = 0; i < frames; i++) {
				*out = (S16TOS24R(*in) + S16TOS24R(*in2)) >> 1;
				*(out + 1) = *out;
				out += ostep;
				in += istep;
				in2 += istep;
			}
			break;
		} else {
			for (i = 0; i < frames; i++) {
				*out = S16TOS24R(*in);
				out += ostep;
				in += istep;
			}
		}
	}

	if (channels_in == 1) {
		in = (int16_t *)src;
		out = (int32_t *)dst + 1;

		for (i = 0; i < frames; i++) {
			*out = S16TOS24R(*in);
			out += ostep;
			in++;
		}
	}

	return;
}

static void *wav_i2sitx_dev_play_thread3(void *arg)
{

	int ret = -1;
	void *wav = NULL;
	int format, sampleRate, channels, bitsPerSample;
	uint32_t data_size = 0;
	uint32_t ts = 0;
	if (i2sitx_dev_format == 1) { 
		wav = wav_read_open("/media/sda1/ai.wav");
	} else if (i2sitx_dev_format == 2) {
		wav = wav_read_open("/romfs/houlai.wav");
	}

	if (!wav) {
		printf("wav_read_open fail\n");
		return NULL;
	}
	if (!wav_get_header(wav, &format, &channels, &sampleRate, &bitsPerSample, NULL)) {
		printf("wav_get_header fail\n");
		return NULL;
	}
	if(format !=1) {
		printf("Bad wav file ,format %d\n",format);
	}
	wav_read_close(wav);

	int fd = wav_i2sitx_init3(channels, bitsPerSample, sampleRate);
	struct snd_xfer xfer = {0};
	struct pollfd pfd = { 0 };
	pfd.fd = fd;
	pfd.events = POLLOUT | POLLWRNORM; 
	uint32_t inputSize = 1536;//period_size;
	uint8_t *inputBuf = (uint8_t*) malloc(inputSize);
	
	uint8_t *outputBuf = (uint8_t*) malloc(2 * inputSize);


	fseek(wav_file, 40, SEEK_SET);
	fread(&data_size, 1, 4, wav_file);

	if (data_size == 0)
		data_size = 0xffffffff;
	int xfer_cnt = 0;
	while (data_size > 0 && (!stop_wav)) {
		ret = fread(inputBuf, 1, (inputSize > data_size) ? data_size : inputSize, wav_file);
		if (ret <= 0) {
			printf("fread fail ret %d\n", ret);
			break;
		}
		data_size -= ret;
		
		xfer.frames = (ret / (channels * (bitsPerSample / 8))) ;
		xfer.tstamp_ms = ts;
		
		if (i2sitx_dev_format == 2) {
			i2so_copy_s16_to_s24_2(outputBuf, inputBuf, xfer.frames, 2 * (channels - 1), channels, 0, 0);
			xfer.data = outputBuf;
		} else {
			xfer.data = inputBuf;
		}
		
		ts += (uint32_t)(xfer.frames * (uint64_t)1000 / sampleRate);
		do {
			ret = ioctl(fd, SND_IOCTL_XFER, &xfer);
			if (ret < 0 && !stop_wav) {
				usleep(5000);
				continue;
			}
		} while (ret < 0 && !stop_wav);
		if(ret == 0) {
			xfer_cnt++;
		}
		if(xfer_cnt > 0 && xfer_cnt <= 10) {
			snd_pcm_uframes_t delay_size = 0;
			ioctl(fd, SND_IOCTL_DELAY, &delay_size);
			printf("SND_IOCTL_DELAY %ld\n",delay_size);
		}
	} 

	close(fd);

	if(inputBuf)
		free(inputBuf);

	if(outputBuf)
		free(outputBuf);

	if (wav_file) {
		printf("close file\n");
		fclose(wav_file);
		wav_file = NULL;
	}
	if(arg) {
		free(arg);
	}
	return NULL;
}

static int wav_i2sitx_dev_stop3(int argc, char *argv[])
{
	stop_wav = 1;
	sync_mode = AVSYNC_TYPE_FREERUN;
	i2sitx_dev_format = 1;
	if(wav_i2so_thread_id)
		pthread_join(wav_i2so_thread_id, NULL);
	wav_i2so_thread_id = 0;
	printf("stop\n");
	return 0;
}

static int i2sitx_start3(int argc, char *argv[])
{

	int ret = 0;
	stop_wav = 0;
	wav_file = fopen("/media/sda1/ai.wav", "rb");
	i2sitx_dev_format = 1;
	sync_mode = AVSYNC_TYPE_FREERUN;

	if (!wav_file)
	{
		printf("fopen file fail,please check the file\n");
		return -1;
	}
	ret = pthread_create(&wav_i2so_thread_id, NULL, wav_i2sitx_dev_play_thread3, NULL);
	if(ret) {
		return -1;
	}
	return 0;
}

static uint8_t g_volume = 100;
static int set_i2sitx_dev_volume3(int argc, char *argv[])
{
	if (i2sitx_dev_fd < 0) {
		printf ("open i2sitx_dev_fd failed\n");
		return -1;
	}
	uint8_t volume = 0;
	volume = atoi(argv[1]);
	ioctl(i2sitx_dev_fd, SND_IOCTL_SET_VOLUME, &volume);
	ioctl(i2sitx_dev_fd, SND_IOCTL_GET_VOLUME, &g_volume);
	printf("current i2sitx dev volume is %d\n", g_volume);
	return 0;
}

CONSOLE_CMD(i2sitx_dev_start3, "snd", i2sitx_start3, CONSOLE_CMD_MODE_SELF,"i2sitx_dev_start3")
CONSOLE_CMD(i2sitx_dev_stop3, "snd", wav_i2sitx_dev_stop3, CONSOLE_CMD_MODE_SELF, "i2sitx_dev_stop3")
CONSOLE_CMD(i2sitx_dev_set_volume3, "snd", set_i2sitx_dev_volume3, CONSOLE_CMD_MODE_SELF, "i2sitx_dev_set_volume3 100/0")
