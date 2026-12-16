/******************************************************************************
 *
 *  Copyright 2024 RTOS SCO Audio Integration for API Tests
 *
 *  Licensed under the Apache License, Version 2.0 (the "License");
 *  you may not use this file except in compliance with the License.
 *  You may obtain a copy of the License at:
 *
 *  http://www.apache.org/licenses/LICENSE-2.0
 *
 *  Unless required by applicable law or agreed to in writing, software
 *  distributed under the License is distributed on an "AS IS" BASIS,
 *  WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 *  See the License for the specific language governing permissions and
 *  limitations under the License.
 *
 ******************************************************************************
 *
 *  Reimplemented with reference to btif_sco_rtos_audio.cc.
 *  Uses I2S devices (/dev/i2sitx, /dev/sndC0i2si) and hcuapi/snd, no hcar API.
 */

#include <stdio.h>
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include <errno.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <stdlib.h>
#include <unistd.h>

#include <hcuapi/snd.h>
#include <hcuapi/avsync.h>

#include "bt_test_sco_audio_rtos.h"

/* Resampler API (provided by auddriver, weak symbols) */
extern void *audio_resample_init(struct snd_pcm_params *params);
extern void audio_resample_deinit(void *rescale);
extern int audio_resample(void *handle, snd_pcm_uframes_t frames, void *in,
                          void **out, int *out_format, int *out_access,
                          int pts_in, int *pts_out);

/* Constants */
#define SCO_SAMPLE_RATE_8K  8000
#define SCO_SAMPLE_RATE_16K 16000
#define SOURCE_SAMPLE_RATE  48000
#define BYTES_PER_SAMPLE    2  /* 16-bit */
#define CHANNELS            1  /* Mono for SCO */
#define RECORD_BUFFER_SIZE  4096

/* Device file descriptors */
static int sco_i2sitx_fd = -1;  /* Playback: /dev/i2sitx */
static int sco_i2si_fd = -1;    /* Recording: /dev/sndC0i2si */
static int sco_sample_rate = SCO_SAMPLE_RATE_8K;

static void *resample_handle = NULL;
static uint8_t *record_source_buffer = NULL;
static uint32_t record_source_buffer_len = 0;

static int s_log_cnt = 0;
static int s_consecutive_feed_failures = 0;
static const int MAX_CONSECUTIVE_FAILURES = 3;

/*
 * snd_pcm_params.period_size is BYTE size of one period (hcuapi/snd.h), 32-byte aligned.
 * SCO downlink chunks are typically mono S16 LE:
 *   16 kHz -> 1920 bytes/period (= 960 frames)
 *   8 kHz  ->  960 bytes/period (= 480 frames)
 * snd_core snd_xfer() fails if get_avail() < xfer->frames a€? each XFER must match
 * one full period, and SND_IOCTL_START is required before DMA has free space.
 */
static unsigned int sco_i2sitx_period_bytes(void)
{
    //return 4096;
	if (sco_sample_rate == SCO_SAMPLE_RATE_16K) {
		return 1920u;
	}
	return 960u;
}

#define SCO_TX_PENDING_CAP 4096*2
static uint8_t sco_tx_pending[SCO_TX_PENDING_CAP];
static size_t sco_tx_pending_len;

static void sco_tx_pending_reset(void)
{
	sco_tx_pending_len = 0;
}

/** One-time open + HW_PARAMS + START for /dev/i2sitx */
static int sco_open_i2sitx(void)
{
	if (sco_i2sitx_fd >= 0) {
		return 0;
	}

	sco_i2sitx_fd = open("/dev/i2sitx", O_WRONLY);
	if (sco_i2sitx_fd < 0) {
		printf("[bt_test_sco_audio] ERROR: %s: Failed to open /dev/i2sitx: %s\n",
		       __func__, strerror(errno));
		return -1;
	}

	struct snd_pcm_params params;
	memset(&params, 0, sizeof(params));
	params.access = SND_PCM_ACCESS_RW_INTERLEAVED;
	params.format = SND_PCM_FORMAT_S16_LE;
	params.align = SND_PCM_ALIGN_LEFT;
	params.rate = (unsigned int)sco_sample_rate;
	params.channels = CHANNELS;
	params.bitdepth = 16;
	params.period_size = sco_i2sitx_period_bytes();
	params.periods = 8;
	params.start_threshold = (params.periods > 1) ? (params.periods / 2) : 1;
	params.sync_mode = AVSYNC_TYPE_FREERUN;

	if (ioctl(sco_i2sitx_fd, SND_IOCTL_HW_PARAMS, &params) != 0) {
		printf("[bt_test_sco_audio] ERROR: %s: Failed to set i2sitx hw params: %s\n",
		       __func__, strerror(errno));
		close(sco_i2sitx_fd);
		sco_i2sitx_fd = -1;
		return -1;
	}
     
    #if 1
	if (ioctl(sco_i2sitx_fd, SND_IOCTL_START, 0) != 0) {
		printf("[bt_test_sco_audio] WARNING: %s: SND_IOCTL_START i2sitx: %s (driver may not need it)\n",
		       __func__, strerror(errno));
	}
    #endif
	{
		uint8_t volume = 50;

		(void)ioctl(sco_i2sitx_fd, SND_IOCTL_SET_VOLUME, &volume);
	}

	printf("[bt_test_sco_audio] INFO: %s: I2S TX opened (%d Hz, 16bit, 1ch, period_size=%u bytes)\n",
	       __func__, sco_sample_rate, (unsigned)params.period_size);
	return 0;
}

/* ============================================================================
 * SCO Audio Init / Close (aligned with btif_sco_rtos_audio)
 * ============================================================================ */

int bt_test_sco_audio_rtos_init(int sample_rate)
{
	if (sample_rate != SCO_SAMPLE_RATE_8K && sample_rate != SCO_SAMPLE_RATE_16K) {
		printf("[bt_test_sco_audio] ERROR: %s: Invalid sample rate %d (only %d or %d supported)\n",
		       __func__, sample_rate, SCO_SAMPLE_RATE_8K, SCO_SAMPLE_RATE_16K);
		return -1;
	}

	/* If devices are already open, close them to apply new sample rate */
	if (sco_i2sitx_fd >= 0) {
		close(sco_i2sitx_fd);
		sco_i2sitx_fd = -1;
	}
	if (sco_i2si_fd >= 0) {
		ioctl(sco_i2si_fd, SND_IOCTL_DROP, 0);
		ioctl(sco_i2si_fd, SND_IOCTL_HW_FREE, 0);
		close(sco_i2si_fd);
		sco_i2si_fd = -1;
	}

	sco_sample_rate = sample_rate;
	sco_tx_pending_reset();
	printf("[bt_test_sco_audio] INFO: %s: SCO audio initialized with sample rate %d Hz (I2S)\n",
	       __func__, sco_sample_rate);

	return 0;
}

void bt_test_sco_audio_rtos_close(void)
{
	sco_tx_pending_reset();

	if (sco_i2sitx_fd >= 0) {
		close(sco_i2sitx_fd);
		sco_i2sitx_fd = -1;
	}

	if (sco_i2si_fd >= 0) {
		ioctl(sco_i2si_fd, SND_IOCTL_DROP, 0);
		ioctl(sco_i2si_fd, SND_IOCTL_HW_FREE, 0);
		close(sco_i2si_fd);
		sco_i2si_fd = -1;
	}

	if (record_source_buffer) {
		free(record_source_buffer);
		record_source_buffer = NULL;
		record_source_buffer_len = 0;
	}

	if (resample_handle) {
		audio_resample_deinit(resample_handle);
		resample_handle = NULL;
	}

	printf("[bt_test_sco_audio] %s: SCO audio devices closed\n", __func__);
}

//#define FEED_DISABLE
/* ============================================================================
 * SCO Audio Playback - I2S TX (aligned with btif_sco_rtos_audio_feed)
 * ============================================================================ */

int bt_test_sco_audio_rtos_feed(uint8_t *data, uint32_t length)
{
   int ret = 0;
	if (!data || length == 0) {
		printf("[bt_test_sco_audio] ERROR: %s: Invalid parameters\n", __func__);
		return -1;
	}

	if ((length % BYTES_PER_SAMPLE) != 0U) {
		printf("[bt_test_sco_audio] ERROR: %s: length %u not sample-aligned\n", __func__,
		       (unsigned)length);
		return -1;
	}

	if (sco_tx_pending_len + length > SCO_TX_PENDING_CAP) {
		printf("[bt_test_sco_audio] WARNING: %s: TX pending overflow (%zu + %u), drop pending\n",
		       __func__, sco_tx_pending_len, (unsigned)length);
		sco_tx_pending_reset();
	}

	memcpy(sco_tx_pending + sco_tx_pending_len, data, length);
	sco_tx_pending_len += length;

	if (sco_open_i2sitx() != 0) {
		return -1;
	}

	const unsigned int period_b = sco_i2sitx_period_bytes();

	while (sco_tx_pending_len >= (size_t)period_b) {
		struct snd_xfer xfer = { 0 };
		xfer.data = sco_tx_pending;
		xfer.frames = (snd_pcm_uframes_t)(period_b / (BYTES_PER_SAMPLE * CHANNELS));
		xfer.tstamp_ms = 0;
        #ifndef FEED_DISABLE
		if ((ret = ioctl(sco_i2sitx_fd, SND_IOCTL_XFER, &xfer)) != 0) {
			int saved_errno = errno;
			if (saved_errno == ENODEV || saved_errno == EBADF) {
				printf("[bt_test_sco_audio] ERROR: %s: I2S TX device error, closing fd\n", __func__);
				close(sco_i2sitx_fd);
				sco_i2sitx_fd = -1;
				return -1;
			}
            #if 1
			s_consecutive_feed_failures++;
			if (s_consecutive_feed_failures % 10 == 1) {
				printf("[bt_test_sco_audio] WARNING: %s: Feed failed (consecutive: %d), errno=%d (%s), xfer_frames=%lu pending=%zu period_b=%u\n",
				       __func__, s_consecutive_feed_failures, saved_errno,
				       strerror(saved_errno),
				       (unsigned long)xfer.frames, sco_tx_pending_len, period_b);
			}
            if (ret < 0 && s_consecutive_feed_failures < MAX_CONSECUTIVE_FAILURES) {
				usleep(1000);
				continue;
			}
			else if (s_consecutive_feed_failures >= MAX_CONSECUTIVE_FAILURES) {
				s_consecutive_feed_failures = MAX_CONSECUTIVE_FAILURES;
                 return 0;
			}
           
            #else
            if (ret < 0) {
				usleep(1000);
				continue;
			}
            #endif
			
		}
        #endif
		sco_tx_pending_len -= (size_t)period_b;
		if (sco_tx_pending_len > 0) {
			memmove(sco_tx_pending, sco_tx_pending + period_b, sco_tx_pending_len);
		}
		if (s_consecutive_feed_failures > 0) {
			s_consecutive_feed_failures = 0;
		}
	}

	if ((s_log_cnt++ % 128) == 0) {
		printf("[bt_test_sco_audio] %s: feed len=%u pending=%zu\n", __func__, (unsigned)length,
		       sco_tx_pending_len);
	}
	return 0;
}

/* ============================================================================
 * SCO Audio Record - I2S RX + resample 48k -> SCO rate
 * (aligned with btif_sco_rtos_audio_record_data)
 * ============================================================================ */

int bt_test_sco_audio_rtos_record_data(uint8_t *output_buf, int output_buf_len)
{
	if (!output_buf || output_buf_len <= 0) {
		printf("[bt_test_sco_audio] ERROR: %s: Invalid parameters\n", __func__);
		return -1;
	}

	if (sco_i2si_fd < 0) {
		sco_i2si_fd = open("/dev/sndC0i2si", O_RDONLY);
		if (sco_i2si_fd < 0) {
			printf("[bt_test_sco_audio] ERROR: %s: Failed to open /dev/sndC0i2si: %s\n",
			       __func__, strerror(errno));
			return -1;
		}

		struct snd_pcm_params params;
		memset(&params, 0, sizeof(params));
		params.access = SND_PCM_ACCESS_RW_INTERLEAVED;
		params.format = SND_PCM_FORMAT_S16_LE;
		params.align = SND_PCM_ALIGN_LEFT;
		params.rate = SOURCE_SAMPLE_RATE;
		params.channels = CHANNELS;
		params.bitdepth = 16;
		params.period_size = 1536;
		params.periods = 16;
		params.start_threshold = params.period_size / 2;
		params.sync_mode = AVSYNC_TYPE_FREERUN;
		params.pcm_source = SND_PCM_SOURCE_AUDPAD;

		if (ioctl(sco_i2si_fd, SND_IOCTL_HW_PARAMS, &params) != 0) {
			printf("[bt_test_sco_audio] ERROR: %s: Failed to set i2si hw params: %s\n",
			       __func__, strerror(errno));
			close(sco_i2si_fd);
			sco_i2si_fd = -1;
			return -1;
		}

        uint8_t volume = 50;
        ioctl(sco_i2si_fd, SND_IOCTL_SET_VOLUME, &volume);

		if (ioctl(sco_i2si_fd, SND_IOCTL_START, 0) != 0) {
			printf("[bt_test_sco_audio] ERROR: %s: Failed to start i2si: %s\n",
			       __func__, strerror(errno));
			close(sco_i2si_fd);
			sco_i2si_fd = -1;
			return -1;
		}
     
		if (resample_handle) {
			audio_resample_deinit(resample_handle);
			resample_handle = NULL;
		}

		memset(&params, 0, sizeof(params));
		params.access = SND_PCM_ACCESS_RW_INTERLEAVED;
		params.format = SND_PCM_FORMAT_S16_LE;
		params.bitdepth = 16;
		params.channels = CHANNELS;
		params.align = SND_PCM_ALIGN_LEFT;
		params.src_rate = SOURCE_SAMPLE_RATE;
		params.rate = sco_sample_rate;
		params.ch_mode = SND_CH_MODE_LEFTONLY;
		resample_handle = audio_resample_init(&params);

		if (!resample_handle) {
			printf("[bt_test_sco_audio] ERROR: %s: Failed to init resample\n", __func__);
			close(sco_i2si_fd);
			sco_i2si_fd = -1;
			return -1;
		}

		record_source_buffer_len = RECORD_BUFFER_SIZE;
		record_source_buffer = (uint8_t *)malloc(record_source_buffer_len);
		if (!record_source_buffer) {
			printf("[bt_test_sco_audio] ERROR: %s: Failed to malloc record buffer\n", __func__);
			close(sco_i2si_fd);
			sco_i2si_fd = -1;
			audio_resample_deinit(resample_handle);
			resample_handle = NULL;
			return -1;
		}

		printf("[bt_test_sco_audio] INFO: %s: I2S RX opened (%d Hz -> %d Hz, 16bit, 1ch)\n",
		       __func__, SOURCE_SAMPLE_RATE, sco_sample_rate);
	}

	{
		int len = (SOURCE_SAMPLE_RATE / sco_sample_rate) * output_buf_len;
		int max_frames = (int)(record_source_buffer_len / BYTES_PER_SAMPLE);
		int requested_frames = len / BYTES_PER_SAMPLE;
		snd_pcm_uframes_t frames = (requested_frames > max_frames) ? (snd_pcm_uframes_t)max_frames : (snd_pcm_uframes_t)requested_frames;

		struct snd_xfer xfer = { 0 };
		xfer.data = record_source_buffer;
		xfer.frames = frames;

		if (ioctl(sco_i2si_fd, SND_IOCTL_XFER, &xfer) != 0) {
			int saved_errno = errno;
			if (saved_errno == EAGAIN || saved_errno == EWOULDBLOCK ||
			    saved_errno == EPERM || saved_errno == EACCES) {
				return 0;
			}
			if (saved_errno == ENODEV || saved_errno == EBADF) {
				printf("[bt_test_sco_audio] ERROR: %s: I2S RX device error, closing fd\n", __func__);
				close(sco_i2si_fd);
				sco_i2si_fd = -1;
				return -1;
			}
			return -1;
		}

		int out_pts, out_format, out_access;
		void *out_tmp_buf = NULL;
		int out_frames = audio_resample(resample_handle, xfer.frames, xfer.data,
		                                &out_tmp_buf, &out_format, &out_access,
		                                xfer.tstamp_ms, &out_pts);
		if (out_frames <= 0 || !out_tmp_buf) {
			return 0;
		}

		int output_bytes = out_frames * BYTES_PER_SAMPLE;
		int copy_len = (output_bytes < output_buf_len) ? output_bytes : output_buf_len;
		memcpy(output_buf, out_tmp_buf, (size_t)copy_len);
		return output_bytes;
	}
}

bool bt_test_sco_audio_rtos_is_open(void)
{
	return (sco_i2sitx_fd >= 0);
}

bool bt_test_sco_audio_set_vol(void)
{
	uint8_t volume = 40;

	if (sco_i2si_fd >= 0) {
		(void)ioctl(sco_i2si_fd, SND_IOCTL_SET_VOLUME, &volume);
	}
	return true;
}

void bt_test_sco_audio_rtos_get_state(int *sample_rate, int *channel, int *bitdepth, int *period_size)
{
	if (sample_rate) {
		*sample_rate = sco_sample_rate;
	}
	if (channel) {
		*channel = CHANNELS;
	}
	if (bitdepth) {
		*bitdepth = 16;
	}
	if (period_size) {
		*period_size = (int)sco_i2sitx_period_bytes();
	}
}
