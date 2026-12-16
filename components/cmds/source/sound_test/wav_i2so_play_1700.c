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
#include <hcuapi/pinmux.h>

#define REG32_SET_BIT(_r, _b)  ({                                                                                        \
				(*(volatile uint32_t*)(_r) |= (_b)); \
			})

#define REG32_CLR_BIT(_r, _b)  ({                                                                                        \
				(*(volatile uint32_t*)(_r) &= ~(_b)); \
			})

#define BIT(nr)				(1 << (nr))

static FILE *wav_file = NULL;
static int stop_wav = 0;
static pthread_t wav_i2so_thread_id  = 0; 
static int period_size = 1536;
static int i2so_sync_mode = AVSYNC_TYPE_FREERUN;
static int i2so_format = 0;
static int i2s_justified = 0;
static int i2so_slave_mode = 0;
static int i2so_b = 0;
static int i2sitx = 0;
static int wav_i2so_init(int channels, int bitdepth, int rate)
{
	if ((bitdepth == 0) || (channels == 0) || (rate == 0)) {
		printf("wav_i2so_init fail: bitdepth %d, channels %d, rate %d\n",bitdepth,channels,rate);
		return -1;
	}
	struct snd_pcm_params params = { 0 };

	params.access = SND_PCM_ACCESS_RW_INTERLEAVED;
	if (i2so_format == 0)
		params.format = SND_PCM_FORMAT_U8;
	else if (i2so_format == 1)
		params.format = SND_PCM_FORMAT_S16;
	else if (i2so_format == 2)
		params.format = SND_PCM_FORMAT_S24;
	else if (i2so_format == 3)
		params.format = SND_PCM_FORMAT_S32;

	params.sync_mode = i2so_sync_mode;//AVSYNC_TYPE_UPDATESTC;
	params.align = SND_PCM_ALIGN_RIGHT;
	params.rate = rate;
	params.channels = channels;
	params.period_size = period_size;
	params.periods = 8;
	if (i2so_format == 2) {
		params.bitdepth = 32;
	} else {
		params.bitdepth = bitdepth;
	}
	params.start_threshold = 2;
	//params.justified = i2s_justified;
	params.slave_mode = i2so_slave_mode;

	int fd = -1;
	if (i2sitx == 0) {
		if (i2so_b == 0) {
			fd = open ("/dev/sndC0i2so", O_WRONLY);
			if (fd < 0) {
				printf("Open /dev/sndC0i2so fail.\n");
				return -1;
			}
		} else if(i2so_b == 1) {
			fd = open ("/dev/sndC2i2sob", O_WRONLY);
			if (fd < 0) {
				printf("Open /dev/sndC2i2sob fail.\n");
				return -1;
			}
		}
	} else if (i2sitx == 1) {
		if (i2so_b == 0) {
			fd = open ("/dev/sndC0i2sitx", O_WRONLY);
			if (fd < 0) {
				printf("Open /dev/sndC0i2sitx fail.\n");
				return -1;
			}
		} else if(i2so_b == 1) {
			fd = open ("/dev/sndC2i2sitxb", O_WRONLY);
			if (fd < 0) {
				printf("Open /dev/sndC2i2sitxb fail.\n");
				return -1;
			}
		}
	}

	if (ioctl(fd, SND_IOCTL_HW_PARAMS, &params) != 0) {
		printf("sndC0i2so hw param error\n");
		close(fd); 
		return -1;
	}
	
	if (ioctl(fd, SND_IOCTL_START, 0) != 0) {
		printf("sndC0i2so start error\n");
		close(fd);  
		return -1;
	}

	if (i2so_slave_mode) {
		if (i2so_b) {
			pinmux_configure(PINPAD_T14, 0x0); 
		} else {
			pinmux_configure(PINPAD_L16, 0x0); 
		}
	} else if (i2sitx) {
		if(!i2so_b) {
			pinmux_configure(PINPAD_L16, 0x2); 
			pinmux_configure(PINPAD_L17, 0x2); 
			pinmux_configure(PINPAD_L18, 0x2); 
			pinmux_configure(PINPAD_L19, 0x2); 
		} else {
			pinmux_configure(PINPAD_T14, 0x6); 
			pinmux_configure(PINPAD_T15, 0x6); 
			pinmux_configure(PINPAD_T16, 0x6); 
			pinmux_configure(PINPAD_T17, 0x6); 
		}
	}
	return fd;
}


#define S16TOS24R(in) ((int32_t)(in) << 8)

static void i2so_copy_s16_to_s24(void *dst, void *src, snd_pcm_uframes_t frames,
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

static void *wav_i2so_play_thread(void *arg)
{

	int ret = 0;
	void *wav = NULL;
	int format, sampleRate, channels, bitsPerSample;
	uint32_t data_size = 0;
	uint32_t ts = 0;
	
	char *wav_name = NULL;
	if (arg != NULL) {
		wav_name = (char *)arg;
		wav = wav_read_open(wav_name);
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

	int fd = wav_i2so_init(channels, bitsPerSample, sampleRate);
	struct snd_xfer xfer = {0};
	struct pollfd pfd = { 0 };
	pfd.fd = fd;
	pfd.events = POLLOUT | POLLWRNORM; 
	uint32_t inputSize = period_size;
	uint8_t *inputBuf = (uint8_t*) malloc(inputSize);
	
	uint8_t *outputBuf = (uint8_t*) malloc(2 * inputSize);


	fseek(wav_file, 40, SEEK_SET);
	fread(&data_size, 1, 4, wav_file);

	if (data_size == 0)
		data_size = 0xffffffff;

	while (data_size > 0 && (!stop_wav)) {
		ret = fread(inputBuf, 1, (inputSize > data_size) ? data_size : inputSize, wav_file);
		if (ret <= 0) {
			printf("fread fail ret %d\n", ret);
			break;
		}
		data_size -= ret;
		
		xfer.frames = (ret / (channels * (bitsPerSample / 8))) ;
		xfer.tstamp_ms = ts;
		
		if (i2so_format == 2) {
			i2so_copy_s16_to_s24(outputBuf, inputBuf, xfer.frames, 2 * (channels - 1), channels, 0, 0);
			xfer.data = outputBuf;
		} else {
			xfer.data = inputBuf;
		}
		
		ts += (uint32_t)(xfer.frames * (uint64_t)1000 / sampleRate);
		do {
			//printf("test do xfer\n");
			ret = ioctl(fd, SND_IOCTL_XFER, &xfer);
			if (ret < 0 && !stop_wav) {
				poll(&pfd , 1 , 100);
				//usleep(1000);
				//printf("xfer fail\n");
				continue;
			}
		} while (ret < 0 && !stop_wav);
	} 

	/*do {
		snd_pcm_uframes_t delay = 0;
		ioctl(fd, SND_IOCTL_DELAY, &delay);
		if((int)delay < (period_size / (channels * bitsPerSample / 8))) {
			break;
		} else {
			usleep(30*1000);
		}
	} while(!stop_wav);*/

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

static int wav_i2so_play_stop(int argc, char *argv[])
{
	stop_wav = 1;
	i2so_b = 0;
	i2so_slave_mode = 0;
	i2s_justified = 0;//i2s mode
	i2so_sync_mode = AVSYNC_TYPE_FREERUN;
	i2so_format = 1;
	i2sitx = 0;
	if(wav_i2so_thread_id)
		pthread_join(wav_i2so_thread_id, NULL);
	wav_i2so_thread_id = 0;
	printf("stop\n");
	return 0;
}

static int i2so_8bit_start(int argc, char *argv[])
{

	int ret = 0;
	stop_wav = 0;
	wav_file = fopen(argv[1], "rb");
	i2so_format = 0;
	i2so_sync_mode = AVSYNC_TYPE_FREERUN;
	i2s_justified = 0;//i2s mode
	if (!wav_file)
	{
		printf("fopen file fail,please check the file\n");
		return -1;
	}
	ret = pthread_create(&wav_i2so_thread_id, NULL, wav_i2so_play_thread, strdup(argv[1]));
	if(ret) {
		return -1;
	}
	return 0;
}

static int i2so_8bit_slave_start(int argc, char *argv[])
{

	int ret = 0;
	stop_wav = 0;
	wav_file = fopen(argv[1], "rb");
	i2so_format = 0;
	i2so_sync_mode = AVSYNC_TYPE_FREERUN;
	i2s_justified = 0;//i2s mode
	i2so_slave_mode = 1;
	if (!wav_file)
	{
		printf("fopen file fail,please check the file\n");
		return -1;
	}
	ret = pthread_create(&wav_i2so_thread_id, NULL, wav_i2so_play_thread, strdup(argv[1]));
	if(ret) {
		return -1;
	}
	return 0;
}

static int i2so_16bit_start(int argc, char *argv[])
{

	int ret = 0;
	stop_wav = 0;
	i2so_b = 0;
	wav_file = fopen(argv[1], "rb");
	i2so_format = 1;
	i2so_sync_mode = 0;
	i2s_justified = 0;//i2s 16bit mode
	if (!wav_file)
	{
		printf("fopen file fail,please check the file\n");
		return -1;
	}
	ret = pthread_create(&wav_i2so_thread_id, NULL, wav_i2so_play_thread, strdup(argv[1]));
	if(ret) {
		return -1;
	}
	return 0;
}

static int i2sob_16bit_start(int argc, char *argv[])
{

	int ret = 0;
	stop_wav = 0;
	i2so_b = 1;
	wav_file = fopen(argv[1], "rb");
	i2so_format = 1;
	i2so_sync_mode = 0;
	i2s_justified = 0;//i2s 16bit mode
	if (!wav_file)
	{
		printf("fopen file fail,please check the file\n");
		return -1;
	}
	ret = pthread_create(&wav_i2so_thread_id, NULL, wav_i2so_play_thread, strdup(argv[1]));
	if(ret) {
		return -1;
	}
	return 0;
}

static int i2so_16bit_slave_mode_start(int argc, char *argv[])//I2S 16bit slave mode
{

	int ret = 0;
	stop_wav = 0;
	wav_file = fopen(argv[1], "rb");
	i2so_format = 1;
	i2so_sync_mode = AVSYNC_TYPE_FREERUN;
	i2s_justified = 0;//i2s 16bit mode
	i2so_slave_mode = 1;
	if (!wav_file)
	{
		printf("fopen file fail,please check the file\n");
		return -1;
	}
	ret = pthread_create(&wav_i2so_thread_id, NULL, wav_i2so_play_thread, strdup(argv[1]));
	if(ret) {
		return -1;
	}
	return 0;
}

static int i2sob_16bit_slave_mode_start(int argc, char *argv[])//I2S 16bit slave mode
{

	int ret = 0;
	stop_wav = 0;
	i2so_b = 1;
	wav_file = fopen(argv[1], "rb");
	i2so_format = 1;
	i2so_sync_mode = AVSYNC_TYPE_FREERUN;
	i2s_justified = 0;//i2s 16bit mode
	i2so_slave_mode = 1;
	if (!wav_file)
	{
		printf("fopen file fail,please check the file\n");
		return -1;
	}
	ret = pthread_create(&wav_i2so_thread_id, NULL, wav_i2so_play_thread, strdup(argv[1]));
	if(ret) {
		return -1;
	}
	return 0;
}

static int i2sitxb_16bit_slave_mode_start(int argc, char *argv[])//I2S 16bit slave mode
{

	int ret = 0;
	stop_wav = 0;
	i2so_b = 1;
	wav_file = fopen(argv[1], "rb");
	i2so_format = 1;
	i2so_sync_mode = AVSYNC_TYPE_FREERUN;
	i2s_justified = 0;//i2s 16bit mode
	i2so_slave_mode = 1;
	i2sitx = 1;
	if (!wav_file)
	{
		printf("fopen file fail,please check the file\n");
		return -1;
	}
	ret = pthread_create(&wav_i2so_thread_id, NULL, wav_i2so_play_thread, strdup(argv[1]));
	if(ret) {
		return -1;
	}
	return 0;
}

static int i2sitx_16bit_start(int argc, char *argv[])//I2S 16bit slave mode
{

	int ret = 0;
	stop_wav = 0;
	i2so_b = 0;
	i2sitx = 1;
	wav_file = fopen(argv[1], "rb");
	i2so_format = 1;
	if(argc > 2)
		i2so_format = atoi(argv[2]);
	i2so_sync_mode = AVSYNC_TYPE_FREERUN;
	i2s_justified = 0;//i2s 16bit mode
	i2so_slave_mode = 0;
	if (argc > 3)
		i2so_slave_mode = atoi(argv[3]);
	if (argc > 4)
		i2so_b = atoi(argv[4]);
	

	if (!wav_file)
	{
		printf("fopen file fail,please check the file\n");
		return -1;
	}
	ret = pthread_create(&wav_i2so_thread_id, NULL, wav_i2so_play_thread, strdup(argv[1]));
	if(ret) {
		return -1;
	}
	return 0;
}

static int i2so_16bit_lj_start(int argc, char *argv[])//left justified
{

	int ret = 0;
	stop_wav = 0;
	wav_file = fopen(argv[1], "rb");
	i2so_format = 1;
	i2so_sync_mode = AVSYNC_TYPE_FREERUN;
	i2s_justified = 1;//16bit left justified
	if (!wav_file)
	{
		printf("fopen file fail,please check the file\n");
		return -1;
	}
	ret = pthread_create(&wav_i2so_thread_id, NULL, wav_i2so_play_thread, strdup(argv[1]));
	if(ret) {
		return -1;
	}
	return 0;
}

static int i2so_16bit_rj_start(int argc, char *argv[])//16bit right justified
{

	int ret = 0;
	stop_wav = 0;
	wav_file = fopen(argv[1], "rb");
	i2so_format = 1;//atoi(argv[2]);
	i2so_sync_mode = AVSYNC_TYPE_FREERUN;
	i2s_justified = 3;//16bit right justified
	if (!wav_file)
	{
		printf("fopen file fail,please check the file\n");
		return -1;
	}
	ret = pthread_create(&wav_i2so_thread_id, NULL, wav_i2so_play_thread, strdup(argv[1]));
	if(ret) {
		return -1;
	}
	return 0;
}

static int i2so_24bit_start(int argc, char *argv[])
{

	int ret = 0;
	stop_wav = 0;
	i2so_b = 0;

	wav_file = fopen(argv[1], "rb");
	i2so_format = 2;
	i2so_sync_mode = AVSYNC_TYPE_FREERUN;
	i2s_justified = 0;//i2s 24bit
	if (!wav_file)
	{
		printf("fopen file fail,please check the file\n");
		return -1;
	}
	ret = pthread_create(&wav_i2so_thread_id, NULL, wav_i2so_play_thread, strdup(argv[1]));
	if(ret) {
		return -1;
	}
	return 0;
}

static int i2sob_24bit_start(int argc, char *argv[])
{

	int ret = 0;
	stop_wav = 0;
	i2so_b = 1;
	wav_file = fopen(argv[1], "rb");
	i2so_format = 2;
	i2so_sync_mode = AVSYNC_TYPE_FREERUN;
	i2s_justified = 0;
	if (!wav_file)
	{
		printf("fopen file fail,please check the file\n");
		return -1;
	}
	ret = pthread_create(&wav_i2so_thread_id, NULL, wav_i2so_play_thread, strdup(argv[1]));
	if(ret) {
		return -1;
	}
	return 0;
}

static int i2so_24bit_slave_start(int argc, char *argv[])
{

	int ret = 0;
	stop_wav = 0;
	wav_file = fopen(argv[1], "rb");
	i2so_format = 2;
	i2so_sync_mode = AVSYNC_TYPE_FREERUN;
	i2s_justified = 0;//i2s 24bit
	i2so_slave_mode = 1;
	if (!wav_file)
	{
		printf("fopen file fail,please check the file\n");
		return -1;
	}
	ret = pthread_create(&wav_i2so_thread_id, NULL, wav_i2so_play_thread, strdup(argv[1]));
	if(ret) {
		return -1;
	}
	return 0;
}

static int i2sob_24bit_slave_start(int argc, char *argv[])
{

	int ret = 0;
	stop_wav = 0;
	i2so_b = 1;
	wav_file = fopen(argv[1], "rb");
	i2so_format = 2;
	i2so_sync_mode = AVSYNC_TYPE_FREERUN;
	i2s_justified = 0;//i2s 24bit
	i2so_slave_mode = 1;
	if (!wav_file)
	{
		printf("fopen file fail,please check the file\n");
		return -1;
	}
	ret = pthread_create(&wav_i2so_thread_id, NULL, wav_i2so_play_thread, strdup(argv[1]));
	if(ret) {
		return -1;
	}
	return 0;
}

static int i2sitxb_24bit_slave_start(int argc, char *argv[])
{

	int ret = 0;
	stop_wav = 0;
	i2so_b = 1;
	wav_file = fopen(argv[1], "rb");
	i2so_format = 2;
	i2so_sync_mode = AVSYNC_TYPE_FREERUN;
	i2s_justified = 0;//i2s 24bit
	i2so_slave_mode = 1;
	i2sitx = 1;
	if (!wav_file)
	{
		printf("fopen file fail,please check the file\n");
		return -1;
	}
	ret = pthread_create(&wav_i2so_thread_id, NULL, wav_i2so_play_thread, strdup(argv[1]));
	if(ret) {
		return -1;
	}
	return 0;
}

static int i2sitx_24bit_start(int argc, char *argv[])
{

	int ret = 0;
	stop_wav = 0;
	i2so_b = 0;
	wav_file = fopen(argv[1], "rb");
	i2so_format = 2;
	i2so_sync_mode = AVSYNC_TYPE_FREERUN;
	i2s_justified = 0;//i2s 24bit
	i2so_slave_mode = 0;
	i2sitx = 1;
	if (!wav_file)
	{
		printf("fopen file fail,please check the file\n");
		return -1;
	}
	ret = pthread_create(&wav_i2so_thread_id, NULL, wav_i2so_play_thread, strdup(argv[1]));
	if(ret) {
		return -1;
	}
	return 0;
}

static int i2so_24bit_lj_start(int argc, char *argv[])
{

	int ret = 0;
	stop_wav = 0;
	wav_file = fopen(argv[1], "rb");
	i2so_format = 2;
	i2so_sync_mode = AVSYNC_TYPE_FREERUN;
	i2s_justified = 1;
	if (!wav_file)
	{
		printf("fopen file fail,please check the file\n");
		return -1;
	}
	ret = pthread_create(&wav_i2so_thread_id, NULL, wav_i2so_play_thread, strdup(argv[1]));
	if(ret) {
		return -1;
	}
	return 0;
}


static int i2so_24bit_rj_start(int argc, char *argv[])
{

	int ret = 0;
	stop_wav = 0;
	wav_file = fopen(argv[1], "rb");
	i2so_format = 2;
	i2so_sync_mode = AVSYNC_TYPE_FREERUN;
	i2s_justified = 2;//rj 24bit
	if (!wav_file)
	{
		printf("fopen file fail,please check the file\n");
		return -1;
	}
	ret = pthread_create(&wav_i2so_thread_id, NULL, wav_i2so_play_thread, strdup(argv[1]));
	if(ret) {
		return -1;
	}
	return 0;
}

static int i2so_32bit_start(int argc, char *argv[])
{

	int ret = 0;
	stop_wav = 0;

	wav_file = fopen(argv[1], "rb");
	i2so_format = 3;
	i2so_sync_mode = AVSYNC_TYPE_FREERUN;
	i2s_justified = 0;//i2s 
	if (!wav_file)
	{
		printf("fopen file fail,please check the file\n");
		return -1;
	}
	ret = pthread_create(&wav_i2so_thread_id, NULL, wav_i2so_play_thread, strdup(argv[1]));
	if(ret) {
		return -1;
	}
	return 0;
}

static int i2so_32bit_slave_start(int argc, char *argv[])
{

	int ret = 0;
	stop_wav = 0;
	wav_file = fopen(argv[1], "rb");
	i2so_format = 3;//atoi(argv[2]);
	i2so_sync_mode = AVSYNC_TYPE_FREERUN;
	i2s_justified = 0;//i2s 
	i2so_slave_mode = 1;
	if (!wav_file)
	{
		printf("fopen file fail,please check the file\n");
		return -1;
	}
	ret = pthread_create(&wav_i2so_thread_id, NULL, wav_i2so_play_thread, strdup(argv[1]));
	if(ret) {
		return -1;
	}
	return 0;
}


CONSOLE_CMD(i2so_8bit_start, "snd", i2so_8bit_start, CONSOLE_CMD_MODE_SELF,"i2so_8bit_start")
CONSOLE_CMD(i2so_8bit_stop, "snd", wav_i2so_play_stop, CONSOLE_CMD_MODE_SELF, "i2so_8bit_stop")

CONSOLE_CMD(i2so_8bit_slave_start, "snd", i2so_8bit_slave_start, CONSOLE_CMD_MODE_SELF,"i2so_8bit_slave_start")
CONSOLE_CMD(i2so_8bit_slave_stop, "snd", wav_i2so_play_stop, CONSOLE_CMD_MODE_SELF, "i2so_8bit_slave_stop")

CONSOLE_CMD(i2so_16bit_start, "snd", i2so_16bit_start, CONSOLE_CMD_MODE_SELF,"i2so_16bit_start")
// i2so_stc_check
CONSOLE_CMD(i2so_16bit_stop, "snd", wav_i2so_play_stop, CONSOLE_CMD_MODE_SELF, "i2so_16bit_stop")

CONSOLE_CMD(i2sob_16bit_start, "snd", i2sob_16bit_start, CONSOLE_CMD_MODE_SELF,"i2sob_16bit_start")
// i2so_stc_check
CONSOLE_CMD(i2sob_16bit_stop, "snd", wav_i2so_play_stop, CONSOLE_CMD_MODE_SELF, "i2so_16bit_stop")


CONSOLE_CMD(i2so_24bit_start, "snd", i2so_24bit_start, CONSOLE_CMD_MODE_SELF,"i2so_24bit_start")
CONSOLE_CMD(i2so_24bit_stop, "snd", wav_i2so_play_stop, CONSOLE_CMD_MODE_SELF, "i2so_24bit_stop")

CONSOLE_CMD(i2sob_24bit_start, "snd", i2sob_24bit_start, CONSOLE_CMD_MODE_SELF,"i2sob_24bit_start")
CONSOLE_CMD(i2sob_24bit_stop, "snd", wav_i2so_play_stop, CONSOLE_CMD_MODE_SELF, "i2so_24bit_stop")


CONSOLE_CMD(i2so_24bit_slave_start, "snd", i2so_24bit_slave_start, CONSOLE_CMD_MODE_SELF,"i2so_24bit_slave_start")
CONSOLE_CMD(i2so_24bit_slave_stop, "snd", wav_i2so_play_stop, CONSOLE_CMD_MODE_SELF, "i2so_24bit_slave_stop")

CONSOLE_CMD(i2sob_24bit_slave_start, "snd", i2sob_24bit_slave_start, CONSOLE_CMD_MODE_SELF,"i2sob_24bit_slave_start")
CONSOLE_CMD(i2sob_24bit_slave_stop, "snd", wav_i2so_play_stop, CONSOLE_CMD_MODE_SELF, "i2so_24bit_slave_stop")

CONSOLE_CMD(i2sitxb_24bit_slave_start, "snd", i2sitxb_24bit_slave_start, CONSOLE_CMD_MODE_SELF,"i2sitxb_24bit_slave_start")
CONSOLE_CMD(i2sitxb_24bit_slave_stop, "snd", wav_i2so_play_stop, CONSOLE_CMD_MODE_SELF, "i2sitxb_24bit_slave_stop")


CONSOLE_CMD(i2so_32bit_start, "snd", i2so_32bit_start, CONSOLE_CMD_MODE_SELF,"i2so_32bit_start")
CONSOLE_CMD(i2so_32bit_stop, "snd", wav_i2so_play_stop, CONSOLE_CMD_MODE_SELF, "i2so_32bit_stop")

CONSOLE_CMD(i2so_32bit_slave_start, "snd", i2so_32bit_slave_start, CONSOLE_CMD_MODE_SELF,"i2so_32bit_slave_start")
CONSOLE_CMD(i2so_32bit_slave_stop, "snd", wav_i2so_play_stop, CONSOLE_CMD_MODE_SELF, "i2so_32bit_slave_stop")


CONSOLE_CMD(i2so_16bit_lj_start, "snd", i2so_16bit_lj_start, CONSOLE_CMD_MODE_SELF,"i2so_16bit_lj_start")

CONSOLE_CMD(i2so_16bit_lj_stop, "snd", wav_i2so_play_stop, CONSOLE_CMD_MODE_SELF, "i2so_16bit_stop")

CONSOLE_CMD(i2so_16bit_rj_start, "snd", i2so_16bit_rj_start, CONSOLE_CMD_MODE_SELF,"i2so_16bit_rj_start")

CONSOLE_CMD(i2so_16bit_rj_stop, "snd", wav_i2so_play_stop, CONSOLE_CMD_MODE_SELF, "i2so_16bit_rj_stop")

CONSOLE_CMD(i2so_24bit_lj_start, "snd", i2so_24bit_lj_start, CONSOLE_CMD_MODE_SELF,"i2so_24bit_lj_start")

CONSOLE_CMD(i2so_24bit_lj_stop, "snd", wav_i2so_play_stop, CONSOLE_CMD_MODE_SELF, "i2so_24bit_lj_stop")

CONSOLE_CMD(i2so_24bit_rj_start, "snd", i2so_24bit_rj_start, CONSOLE_CMD_MODE_SELF,"i2so_24bit_rj_start")

CONSOLE_CMD(i2so_24bit_rj_stop, "snd", wav_i2so_play_stop, CONSOLE_CMD_MODE_SELF, "i2so_24bit_rj_stop")

CONSOLE_CMD(i2so_16bit_slave_mode_start, "snd", i2so_16bit_slave_mode_start, CONSOLE_CMD_MODE_SELF,"i2so_16bit_slave_mode_start")
// i2so_stc_check
CONSOLE_CMD(i2so_16bit_slave_mode_stop, "snd", wav_i2so_play_stop, CONSOLE_CMD_MODE_SELF, "i2so_16bit_slave_mode_stop")

CONSOLE_CMD(i2sob_16bit_slave_mode_start, "snd", i2sob_16bit_slave_mode_start, CONSOLE_CMD_MODE_SELF,"i2sob_16bit_slave_mode_start")
// i2so_stc_check
CONSOLE_CMD(i2sob_16bit_slave_mode_stop, "snd", wav_i2so_play_stop, CONSOLE_CMD_MODE_SELF, "i2sob_16bit_slave_mode_stop")

CONSOLE_CMD(i2sitx_16bit_start, "snd", i2sitx_16bit_start, CONSOLE_CMD_MODE_SELF,"i2sitx_16bit_start filepath format(1 16le/2 24le) slave(0/1) i2sb(0/1)")
CONSOLE_CMD(i2sitx_16bit_stop, "snd", wav_i2so_play_stop, CONSOLE_CMD_MODE_SELF,"i2sitx_16bit_stop")

CONSOLE_CMD(i2sitxb_16bit_slave_mode_start, "snd", i2sitxb_16bit_slave_mode_start, CONSOLE_CMD_MODE_SELF,"i2sitxb_16bit_slave_mode_start")
// i2so_stc_check
CONSOLE_CMD(i2sitxb_16bit_slave_mode_stop, "snd", wav_i2so_play_stop, CONSOLE_CMD_MODE_SELF, "i2sitxb_16bit_slave_mode_stop")

////////////////////////////////////////////////////////////////////////////////////////////////
static int i2so_dma_enable(int argc, char *argv[])
{
	int start = atoi(argv[1]);
	if(start) {
		REG32_SET_BIT(0xb880a004,BIT(0));
	}
	else {
		REG32_CLR_BIT(0xb880a004,BIT(0));
	}
	return 0;
}

static int i2so_dma_pause(int argc, char *argv[])
{
	int start = atoi(argv[1]);
	if(start) {
		REG32_SET_BIT(0xb880a034,BIT(28));
	}
	else {
		REG32_CLR_BIT(0xb880a034,BIT(28));
	}
	return 0;
}

CONSOLE_CMD(i2so_dma_enable, "snd", i2so_dma_enable, CONSOLE_CMD_MODE_SELF,"i2so_dma_enable 1/0")
CONSOLE_CMD(i2so_dma_pause, "snd", i2so_dma_pause, CONSOLE_CMD_MODE_SELF,"i2so_dma_pause 1/0")
