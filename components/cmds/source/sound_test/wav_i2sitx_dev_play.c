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


static int period_size = 1536;
static int sync_mode = AVSYNC_TYPE_FREERUN;
static int i2sitx_dev_fd = -1;
static int i2sitx_debug_flag = 0;
static volatile int stop_wav_all = 0;

struct wav_play_ctx {
	FILE *wav_file;
	char wav_path[256];
	int i2sitx_dev_format;
	int sync_mode;
};

static int wav_i2sitx_init(int channels, int bitdepth, int rate, int dev_format, int dev_sync_mode)
{
	if ((bitdepth == 0) || (channels == 0) || (rate == 0)) {
		printf("wav_i2so_init fail: bitdepth %d, channels %d, rate %d\n",bitdepth,channels,rate);
		return -1;
	}
	struct snd_pcm_params params = { 0 };

	params.access = SND_PCM_ACCESS_RW_INTERLEAVED;

	if (dev_format == 1)
		params.format = SND_PCM_FORMAT_S16;
	else if (dev_format == 2)
		params.format = SND_PCM_FORMAT_S24;


	params.sync_mode = dev_sync_mode;//AVSYNC_TYPE_UPDATESTC;
	params.align = SND_PCM_ALIGN_RIGHT;
	params.rate = rate;
	params.channels = channels;
	params.period_size = period_size;
	params.periods = 5;
	if (dev_format == 2) {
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

static inline int64_t get_sys_clock_time_ms (void) //get ms
{
	struct timeval time_t;
	gettimeofday(&time_t, NULL);
	return time_t.tv_sec * 1000 + time_t.tv_usec / 1000;
}

static void *wav_i2sitx_dev_play_thread(void *arg)
{
	int ret = -1;
	int fd = -1;
	void *wav = NULL;
	struct wav_play_ctx *ctx = (struct wav_play_ctx *)arg;
	int format, sampleRate, channels, bitsPerSample;
	uint32_t data_size = 0;
	uint32_t frames_write = 0;
	int first_data_printed = 0;
	if (!ctx || !ctx->wav_file) {
		return NULL;
	}

	wav = wav_read_open(ctx->wav_path);

	if (!wav) {
		printf("wav_read_open fail\n");
		goto out;
	}
	if (!wav_get_header(wav, &format, &channels, &sampleRate, &bitsPerSample, NULL)) {
		printf("wav_get_header fail\n");
		goto out;
	}
	if(format !=1) {
		printf("Bad wav file ,format %d\n",format);
	}
	wav_read_close(wav);
	wav = NULL;

	fd = wav_i2sitx_init(channels, bitsPerSample, sampleRate, ctx->i2sitx_dev_format, ctx->sync_mode);
	if (fd < 0) {
		goto out;
	}
	struct snd_xfer xfer = {0};
	struct pollfd pfd = { 0 };
	pfd.fd = fd;
	pfd.events = POLLOUT | POLLWRNORM; 
	uint32_t inputSize = period_size;
	uint8_t *inputBuf = (uint8_t*) malloc(inputSize);
	
	uint8_t *outputBuf = (uint8_t*) malloc(2 * inputSize);

	if (i2sitx_debug_flag)
		printf("samplerate %d\n", sampleRate);

	fseek(ctx->wav_file, 40, SEEK_SET);
	fread(&data_size, 1, 4, ctx->wav_file);

	//if (data_size == 0)
		data_size = 0xffffffff;

	int start = get_sys_clock_time_ms();
	while (data_size > 0 && (!stop_wav_all)) {
		ret = fread(inputBuf, 1, (inputSize > data_size) ? data_size : inputSize, ctx->wav_file);
		if (ret <= 0) {
			printf("fread fail ret %d\n", ret);
			break;
		}
		data_size -= ret;
		
		xfer.frames = (ret / (channels * (bitsPerSample / 8)));
		xfer.tstamp_ms = (uint32_t)(frames_write * (uint64_t)1000 / sampleRate);
		frames_write += xfer.frames;
		
		if (ctx->i2sitx_dev_format == 2) {
			i2so_copy_s16_to_s24_2(outputBuf, inputBuf, xfer.frames, 2 * (channels - 1), channels, 0, 0);
			xfer.data = outputBuf;
		} else {
			xfer.data = inputBuf;
		}

		do {
			ret = ioctl(fd, SND_IOCTL_XFER, &xfer);
			if (ret < 0 && !stop_wav_all) {
				usleep(5000);
				continue;
			}
		} while (ret < 0 && !stop_wav_all);
		if (!first_data_printed && ret >= 0) {
			printf("first i2sitx data written: path=%s, frames=%u, bytes=%d\n",
				ctx->wav_path, (unsigned int)xfer.frames, ret);
			first_data_printed = 1;
		}

		snd_pcm_uframes_t delay;
		ioctl(fd, SND_IOCTL_DELAY, &delay);
		if (i2sitx_debug_flag) {
			printf("frames %d, delay %d(%dms), send time %d, play time %d, sys time %d\n",
				(int)frames_write, (int)delay, (int)delay * 1000 / sampleRate, (int)xfer.tstamp_ms,
				(int)(xfer.tstamp_ms - delay * (uint64_t)1000 / sampleRate),
				(int)(get_sys_clock_time_ms() - start));
		}
	}

	/* Avoid being stuck forever in delay polling after playback ends. */
	do {
		snd_pcm_uframes_t delay = 0;
		ret = ioctl(fd, SND_IOCTL_DELAY, &delay);
		if (ret < 0) {
			break;
		}
		if (i2sitx_debug_flag) {
			printf("frames %d, delay %d(%dms), send time %d, play time %d, sys time %d\n",
				(int)frames_write, (int)delay, (int)delay * 1000 / sampleRate, (int)xfer.tstamp_ms,
				(int)(xfer.tstamp_ms - delay * (uint64_t)1000 / sampleRate),
				(int)(get_sys_clock_time_ms() - start));
		}
		if ((int)delay < (period_size / (channels * (bitsPerSample / 8)))) {
			break;
		}
		usleep(5000);
	} while (!stop_wav_all);

	if (fd >= 0) {
		close(fd);
	}

	if(inputBuf)
		free(inputBuf);

	if(outputBuf)
		free(outputBuf);

out:
	if (wav) {
		wav_read_close(wav);
	}
	if (ctx && ctx->wav_file) {
		if (i2sitx_debug_flag) {
			printf("close file: %s\n", ctx->wav_path);
		}
		fclose(ctx->wav_file);
		ctx->wav_file = NULL;
	}
	if (ctx) {
		free(ctx);
	}
	return NULL;
}

static int wav_i2sitx_dev_stop(int argc, char *argv[])
{
	stop_wav_all = 1;
	sync_mode = AVSYNC_TYPE_FREERUN;
	printf("stop\n");
	return 0;
}

static int i2sitx_start(int argc, char *argv[])
{

	int ret = 0;
	const char *wav_path = NULL;
	struct wav_play_ctx *ctx = NULL;
	pthread_t thread_id = 0;

	if (argc < 2) {
		printf("usage: i2sitx_dev_start <wav_path>\n");
		return -1;
	}

	wav_path = argv[1];
	stop_wav_all = 0;

	ctx = (struct wav_play_ctx *)calloc(1, sizeof(*ctx));
	if (!ctx) {
		return -1;
	}
	snprintf(ctx->wav_path, sizeof(ctx->wav_path), "%s", wav_path);
	ctx->wav_file = fopen(ctx->wav_path, "rb");
	ctx->i2sitx_dev_format = 1;
	ctx->sync_mode = AVSYNC_TYPE_FREERUN;

	if (!ctx->wav_file)
	{
		printf("fopen file fail,please check the file\n");
		free(ctx);
		return -1;
	}

	ret = pthread_create(&thread_id, NULL, wav_i2sitx_dev_play_thread, ctx);
	if(ret) {
		fclose(ctx->wav_file);
		free(ctx);
		return -1;
	}
	pthread_detach(thread_id);

	return 0;
}

static uint8_t g_volume = 100;
static int set_i2sitx_dev_volume(int argc, char *argv[])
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

static int set_i2sitx_dev_lrbalance(int argc, char *argv[])
{
	if (i2sitx_dev_fd < 0) {
		printf ("open i2sitx_dev_fd failed\n");
		return -1;
	}
	struct snd_lr_balance lr= {0};

	lr.lr_balance_index = atoi(argv[1]);
	lr.onoff = 1;
	ioctl(i2sitx_dev_fd, SND_IOCTL_SET_LR_BALANCE, &lr);
	return 0;
}

static int i2sitx_debug(int argc, char *argv[])
{
	if (argc > 1) {
		i2sitx_debug_flag = atoi(argv[1]);
		return 0;
	} else {
		return -1;
	}
}

CONSOLE_CMD(i2sitx_dev_debug, "snd", i2sitx_debug, CONSOLE_CMD_MODE_SELF,"i2sitx_debug enable")
CONSOLE_CMD(i2sitx_dev_start, "snd", i2sitx_start, CONSOLE_CMD_MODE_SELF,"i2sitx_dev_start <wav_path>")
CONSOLE_CMD(i2sitx_dev_stop, "snd", wav_i2sitx_dev_stop, CONSOLE_CMD_MODE_SELF, "i2sitx_dev_stop")
CONSOLE_CMD(i2sitx_dev_set_volume, "snd", set_i2sitx_dev_volume, CONSOLE_CMD_MODE_SELF, "i2sitx_dev_set_volume 100/0")
CONSOLE_CMD(i2sitx_dev_set_lr, "snd", set_i2sitx_dev_lrbalance, CONSOLE_CMD_MODE_SELF, "i2sitx_dev_set_lr -100~100")
