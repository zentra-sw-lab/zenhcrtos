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

__attribute__((weak)) void *audio_resample_init(struct snd_pcm_params *params)
{
	return NULL;
}
__attribute__((weak)) void audio_resample_deinit(void *rescale)
{
	return;
}
__attribute__((weak)) int audio_resample(void * handle, snd_pcm_uframes_t frames, void *in,
	void **out, int *out_format, int *out_access, int pts_in, int *pts_out)
{
	return 0;
}

static int i2sitx_fd = -1;
static void *resample_handle = NULL;
static int record_fd = -1;
static void *record_buff = NULL;
static int m_record_run = 0;
static int m_channel = 0;
static int m_bit = 0;
static int m_sample = 0;
static pthread_t g_pid = 0;

static int hccast_hcar_avplayer_audio_i2sitx_open(int sample_rate, int channel, int bitdepth, int period_size)
{
	struct snd_pcm_params params;
	int fd = -1;

	memset(&params, 0, sizeof(params));
	params.format = SND_PCM_FORMAT_S16_LE;
	params.sync_mode = 0;
	params.align = SND_PCM_ALIGN_LEFT;
	params.rate = sample_rate;
	params.channels = m_channel;
	params.period_size = period_size;
	params.periods = 10;
	params.bitdepth = 16;
	params.start_threshold = period_size / 2;

	fd = open ("/dev/i2sitx", O_WRONLY);

	if (fd < 0)
	{
		printf("Open /dev/sndC0i2sitx fail.\n");
		return -1;
	}

	if (ioctl(fd, SND_IOCTL_HW_PARAMS, &params) != 0)
	{
		printf("i2sitx set hw param error\n");
		close(fd);
		fd = -1;
		return -1;
	}


	return fd;
}

static int hccast_hcar_avplayer_audio_close(int id)
{
	if (i2sitx_fd > 0)
	{
		printf("close i2sitxfd\n");
		close(i2sitx_fd);
		i2sitx_fd = -1;
	}
	return 0;
}

static int hccast_hcar_avplayer_audio_delay_get(int id)
{
	snd_pcm_uframes_t delay = 0;

	if (i2sitx_fd > 0)
	{
		ioctl(i2sitx_fd, SND_IOCTL_DELAY, &delay);
	}

	printf("delay: %ld\n", delay);

	return delay;
}

static int record_size = 0;

static int hccast_hcar_avplayer_audio_record_open(int sample_rate, int channel, int bitdepth, int period_size)
{
	struct snd_pcm_params params = {0};
	unsigned int record_period_size = (int64_t)48000 * period_size / sample_rate;
	record_size = record_period_size;
	printf("record param:samplerate %d channels %d bitdepth %d period_size %d,record_size %d\n",sample_rate, channel, bitdepth, period_size,record_size);

	params.access = SND_PCM_ACCESS_RW_INTERLEAVED;
	params.format = SND_PCM_FORMAT_S16_LE;
	params.bitdepth = bitdepth;
	params.channels = 2;
	params.align = SND_PCM_ALIGN_LEFT;
	params.src_rate = 48000;
	params.rate = m_sample;
	printf("i2si resample init\n");
	resample_handle = audio_resample_init(&params);
   

	params.period_size = record_period_size;
	params.periods = 10;
	params.sync_mode = AVSYNC_TYPE_FREERUN;
	params.pcm_source = SND_PCM_SOURCE_AUDPAD;
	params.src_rate = 0;
	params.rate = 48000;

	record_fd = open("/dev/sndC0i2si", O_WRONLY);
	if(record_fd < 0)
	{
		printf("Open /dev/sndC0i2si fail\n");
		goto error;
	}

	if (ioctl(record_fd, SND_IOCTL_HW_PARAMS, &params) < 0)
	{
		printf("SND_IOCTL_HW_PARAMS failed \n");
		goto error;
	}

	if (ioctl(record_fd, SND_IOCTL_START, 0) < 0)
	{
		printf("SND_IOCTL_START failed \n");
		goto error;
	}

	record_buff = malloc(record_period_size * bitdepth / 8 * params.channels );
	if (!record_buff)
	{
		goto error;
	}

	printf("Audio Record open done.\n");

	return 0;

error:
	printf("goto record error\n");
	if (resample_handle)
	{
		audio_resample_deinit(resample_handle);
		resample_handle = NULL;
	}

	if (record_fd > 0)
	{
		close(record_fd);
		record_fd = -1;
	}

	if (record_buff)
	{
		free(record_buff);
		record_buff = NULL;
	}

	return -1;
}

static int hccast_hcar_avplayer_audio_record_close(void)
{
	printf("enter i2si close\n");
	if (record_buff)
	{
		printf("record close 1\n");
		free(record_buff);
		record_buff = NULL;
	}

	if (resample_handle)
	{
		printf("record close 2\n");
		audio_resample_deinit(resample_handle);
		resample_handle = NULL;
	}

	if (record_fd > 0)
	{
		printf("record close 3\n");
		close(record_fd);
		record_fd = -1;
	}
	return 0;
}

static int tmp_buff_ensure(void **buf, size_t *size, size_t new_size)
{
	if(*size < new_size) {
		if (!*buf) {
			*buf = malloc(new_size);
			if(!*buf) {
				*size = 0;
				printf("i2sitx tmp buff malloc %ld fail\n",new_size);
				return -1;
			}
		} else {
			void *tmp = realloc(*buf, new_size);
			if (tmp) {
				*buf = tmp;
			} else {
				free(*buf);
				*buf = NULL;
				*size = 0;
				printf("i2sitx tmp buff realloc %ld failed\n", new_size);
				return -1;
			}
		}
		*size = new_size;
	}
	return 0;
}
static void extract_left_channel_s16le(const uint8_t* interleaved,
                              size_t num_samples,
                              uint8_t* left_channel) {
    const int16_t* interleaved_16 = (const int16_t*)interleaved;
    int16_t* left_channel_16 = (int16_t*)left_channel;
    
    // 样本数应为偶数(左右声道配对)
    size_t stereo_pairs = num_samples / 2;
    
    for (size_t i = 0; i < stereo_pairs; ++i) {
        left_channel_16[i] = interleaved_16[2 * i];  // 左声道在偶数索引位置
    }
}

static void *icar_record_thread(void *arg)
{

	int frame_size = m_bit / 8 * 2;
	void *tmp_buff = NULL;
	size_t tmp_size = 0;

	struct snd_xfer xfer = {0};
	void *out_tmp_buf = NULL;
	int out_pts;
	int out_frames;
	int out_format, out_access;
	int copy_len;

	printf("enter thread\n");
	hccast_hcar_avplayer_audio_delay_get(0);
	int ret = 0;
	do {
		xfer.data = record_buff;
		xfer.frames = record_size / frame_size;
		ret = ioctl(record_fd, SND_IOCTL_XFER, &xfer);
		if (ret < 0) {
			usleep(1000);
			continue;
		}
		//printf("record frames %ld\n", xfer.frames);
		out_frames = audio_resample(resample_handle, xfer.frames, xfer.data, &out_tmp_buf,
		&out_format, &out_access, xfer.tstamp_ms, &out_pts);
		if (out_frames > 0)
		{ 
			//printf("i2si resample outframes %d\n",out_frames);
			tmp_buff_ensure(&tmp_buff, &tmp_size, out_frames * frame_size / 2);
			extract_left_channel_s16le(out_tmp_buf,out_frames, tmp_buff);
			xfer.data = tmp_buff;
			xfer.frames = out_frames;
			do
			{
				ret = ioctl(i2sitx_fd, SND_IOCTL_XFER, &xfer);
				if (ret < 0)
				{
					usleep(1000);
					continue;
				} else {
					break;
				}
			}while(m_record_run);
		}
	} while (m_record_run);
	printf("break while\n");
	hccast_hcar_avplayer_audio_close(0);
	hccast_hcar_avplayer_audio_record_close();
	if (tmp_buff) {
		 printf("free 1 channel buff\n");
		free(tmp_buff);
	}
	printf("exit.\n");
 
	return NULL;
}

static int icar_record_start(int argc, char *argv[])
{
  
	m_sample = atoi(argv[1]);
	m_bit = 16;
	m_channel = 1;

	m_record_run = 1;

	int period_size = m_sample * 40 / 1000;//period_size= 640,if m_sample=16000;;period_size= 960,if m_sample=24000
	i2sitx_fd = hccast_hcar_avplayer_audio_i2sitx_open(m_sample, m_channel, m_bit, period_size);       
	hccast_hcar_avplayer_audio_record_open(m_sample, m_channel, m_bit, period_size);

	g_pid = 0;
	pthread_attr_t attr;
	pthread_attr_init(&attr);
	pthread_attr_setstacksize(&attr, 0x8000);
	pthread_create(&g_pid, &attr, icar_record_thread, NULL);

	return 0;
}

static int icar_record_stop(int argc, char *argv[])
{
	m_record_run = 0;
	printf("icar_record_stop\n");  
	if (g_pid)
	    pthread_join(g_pid, NULL);
	printf("stop done.\n");    
	return 0;
}

//this cmd :i2si record 2ch then i2sitx use 1ch left recorded data to play

CONSOLE_CMD(icar_record_start, "snd", icar_record_start, CONSOLE_CMD_MODE_SELF, "icar_record_start 16000/24000")
CONSOLE_CMD(icar_record_stop, "snd", icar_record_stop, CONSOLE_CMD_MODE_SELF, "icar_record_stop")
