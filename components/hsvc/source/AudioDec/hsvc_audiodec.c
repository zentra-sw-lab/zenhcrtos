#include <stdbool.h>
#include <log_inner.h>
#include <hsvc_audiodec.h>
#include <kernel/elog.h>
#include <stdio.h>
#include <stdint.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <hcuapi/common.h>
#include <hcuapi/kshm.h>
#include <hcuapi/auddec.h>
#include <hcuapi/viddec.h>
#include <hcuapi/vidmp.h>
#include <hcuapi/codec_id.h>
#include <sys/ioctl.h>
#include <hcuapi/snd.h>
#include <hcuapi/dis.h>
#include <errno.h>
#include <kernel/delay.h>
#include <pthread.h>
#include <poll.h>
#include <kernel/lib/console.h>
#include <hcuapi/avsync.h>
#include <hcuapi/audsink.h>
#include <sys/time.h>


static pthread_t wav_i2so_thread_id  = 0; 
static int period_size = 2048;
static int sync_mode = AVSYNC_TYPE_FREERUN;
static int i2sitx_dev_format = 1;
static int i2sitx_dev_fd = -1;
static int i2sitx_debug_flag = 0;
static uint8_t g_volume = 100;
#define S16TOS24R(in) ((int32_t)(in) << 8)
#define TAG(a, b, c, d) (((a) << 24) | ((b) << 16) | ((c) << 8) | (d))
static volatile int stop_wav_all = 0;
struct wav_play_ctx {
	FILE *wav_file;
	char wav_path[256];
	int i2sitx_dev_format;
	int sync_mode;
};
struct wav_reader {
    FILE *wav;
    uint32_t data_length;
    int data_length_valid;
    long data_pos;

    int format;
    int sample_rate;
    int bits_per_sample;
    int channels;
    int byte_rate;
    int block_align;
};

static uint32_t read_tag(struct wav_reader* wr) {
    uint32_t tag = 0;
    tag = (tag << 8) | fgetc(wr->wav);
    tag = (tag << 8) | fgetc(wr->wav);
    tag = (tag << 8) | fgetc(wr->wav);
    tag = (tag << 8) | fgetc(wr->wav);
    return tag;
}

static uint32_t read_int32(struct wav_reader* wr) {
    uint32_t value = 0;
    value |= fgetc(wr->wav) <<  0;
    value |= fgetc(wr->wav) <<  8;
    value |= fgetc(wr->wav) << 16;
    value |= fgetc(wr->wav) << 24;
    return value;
}

static uint16_t read_int16(struct wav_reader* wr) {
    uint16_t value = 0;
    value |= fgetc(wr->wav) << 0;
    value |= fgetc(wr->wav) << 8;
    return value;
}

static void* wav_read_open(const char *filename) {
    struct wav_reader* wr = (struct wav_reader*) malloc(sizeof(*wr));
    long data_pos = 0;
    memset(wr, 0, sizeof(*wr));

    wr->wav = fopen(filename, "rb");
    if (wr->wav == NULL) {
        free(wr);
        return NULL;
    }

    while (1) {
        uint32_t tag, tag2, length;
        tag = read_tag(wr);
        if (feof(wr->wav))
            break;
        length = read_int32(wr);
        if (tag != TAG('R', 'I', 'F', 'F') || length < 4) {
            fseek(wr->wav, length, SEEK_CUR);
            continue;
        }
        tag2 = read_tag(wr);
        length -= 4;
        if (tag2 != TAG('W', 'A', 'V', 'E')) {
            fseek(wr->wav, length, SEEK_CUR);
            continue;
        }
        // RIFF chunk found, iterate through it
        while (length >= 8) {
            uint32_t subtag, sublength;
            subtag = read_tag(wr);
            if (feof(wr->wav))
                break;
            sublength = read_int32(wr);
            length -= 8;
            if (length < sublength)
                break;
            if (subtag == TAG('f', 'm', 't', ' ')) {
                if (sublength < 16) {
                    break;
                }
                wr->format          = read_int16(wr);
                wr->channels        = read_int16(wr);
                wr->sample_rate     = read_int32(wr);
                wr->byte_rate       = read_int32(wr);
                wr->block_align     = read_int16(wr);
                wr->bits_per_sample = read_int16(wr);
            } else if (subtag == TAG('d', 'a', 't', 'a')) {
                data_pos = ftell(wr->wav);
                wr->data_length = sublength;
                wr->data_pos = data_pos; // 保存数据区起始位置
                fseek(wr->wav, sublength, SEEK_CUR);
            } else {
                fseek(wr->wav, sublength, SEEK_CUR);
            }
            length -= sublength;
        }
        if (length > 0) {
            fseek(wr->wav, length, SEEK_CUR);
        }
    }
    wr->data_pos = data_pos;
    if (data_pos > 0) {
        long file_len = 0;
        long remaining = 0;
        long cur_pos = ftell(wr->wav);

        fseek(wr->wav, 0, SEEK_END);
        file_len = ftell(wr->wav);
        if (file_len > data_pos) {
            remaining = file_len - data_pos;
        }

        if (wr->data_length == 0 || wr->data_length > (uint32_t)remaining) {
            wr->data_length = (uint32_t)remaining;
        }
        wr->data_length_valid = 1;
        fseek(wr->wav, cur_pos, SEEK_SET);
    }

    fseek(wr->wav, data_pos, SEEK_SET);
    return wr;
}

static void wav_read_close(void* obj) {
    struct wav_reader* wr = (struct wav_reader*) obj;
    fclose(wr->wav);
    free(wr);
}

static int wav_get_header(void* obj, int* format, int* channels, int* sample_rate, int* bits_per_sample, unsigned int* data_length) {
    struct wav_reader* wr = (struct wav_reader*) obj;
    if (format)
        *format = wr->format;
    if (channels)
        *channels = wr->channels;
    if (sample_rate)
        *sample_rate = wr->sample_rate;
    if (bits_per_sample)
        *bits_per_sample = wr->bits_per_sample;
    if (data_length)
        *data_length = wr->data_length;
    return wr->format && wr->sample_rate;
}

static int wav_read_data(void* obj, unsigned char* data, unsigned int length) {
    struct wav_reader* wr = (struct wav_reader*) obj;
    int n;
    if (wr->wav == NULL)
        return -1;
    if (wr->data_length_valid) {
        if (wr->data_length == 0)
            return 0;
        if (length > wr->data_length)
            length = wr->data_length;
        n = fread(data, 1, length, wr->wav);
        wr->data_length -= n; // 修复：减去实际读取的长度，而非请求长度
    } else {
        n = fread(data, 1, length, wr->wav);
    }
    return n;
}

static int wav_i2sitx_init(int channels, int bitdepth, int rate, int dev_format, int dev_sync_mode)
{
	if ((bitdepth == 0) || (channels == 0) || (rate == 0)) {
		printf("wav_i2so_init fail: bitdepth %d, channels %d, rate %d\n",bitdepth,channels,rate);
		return -1;
	}
	struct snd_pcm_params params = { 0 };
	int volume = 60;

	params.access = SND_PCM_ACCESS_RW_INTERLEAVED;

	if (i2sitx_dev_format == 1)
		params.format = SND_PCM_FORMAT_S16;
	else if (i2sitx_dev_format == 2)
		params.format = SND_PCM_FORMAT_S24;


	params.sync_mode = dev_sync_mode;//AVSYNC_TYPE_UPDATESTC;
	params.align = SND_PCM_ALIGN_RIGHT;
	params.rate = rate;
	params.channels = channels;
	params.period_size = period_size;
	params.periods = 5;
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

	ioctl(fd, SND_IOCTL_SET_VOLUME, &volume);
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
	uint32_t ts = 0;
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

static int i2sitx_start()
{

	int ret = 0;
	const char *wav_path = NULL;
	struct wav_play_ctx *ctx = NULL;
	pthread_t thread_id = 0;
	wav_path = "/hcdemo_files/resource/keystone/keystone.wav";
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

static const char *GetName(Service *service)
{
    (void)service;
    return HSVC_AUDIODEC_SERVICE;
}


static BOOL Initialize(Service *service, Identity identity)
{
    (void)service;
    (void)identity;
    
    return true;
}

static BOOL MessageHandle(Service *service, Request *msg)
{
    switch (msg->msgId) {
    case HSVC_AUDIODEC_MSG_OPEN_SESSION: {
        int ret = 0;
        Response response = { .data = (void*)ret, .len = 0, };
        SAMGR_SendResponse(msg, &response);
        break; 
    }
    case HSVC_AUDIODEC_MSG_PLAY_WAV: {
        int ret = 0;
        i2sitx_start();
        Response response = { .data = (void*)ret, .len = 0, };
        SAMGR_SendResponse(msg, &response);
        break; 
    }
    default:
        break;
    }
    return TRUE;
}

static TaskConfig GetTaskConfig(Service *service)
{
    TaskConfig config = { LEVEL_HIGH, PRI_NORMAL, 0x800, 20, SHARED_TASK };
    (void)service;
    return config;
}

static Service g_audioDecService = { GetName, Initialize, MessageHandle, GetTaskConfig };

static void Init(void)
{
    SAMGR_GetInstance()->RegisterService(&g_audioDecService);
    hsvc_log(HSVC_LL_INFO, "Register AudioDec Service with WAV playback support");
}

SYSEX_SERVICE_INIT(Init);