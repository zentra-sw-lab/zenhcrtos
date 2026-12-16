/******************************************************************************
 *
 *  Copyright 2024 RTOS A2DP Audio Integration for API Tests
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
 *  Uses I2S devices (/dev/i2sitx or /dev/sndC0i2so, /dev/sndC0i2si)
 *  and hcuapi/snd, no hcar API.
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

#include "bt_test_audio_rtos.h"

/* Constants (A2DP: 16-bit typical) */
#define BYTES_PER_SAMPLE  2

/* Playback preferred: /dev/i2sitx; fallback: /dev/sndC0i2so */
static const char *const k_playback_devs[] = {
	"/dev/i2sitx",
	"/dev/sndC0i2so",
};
static int i2sitx_fd = -1;
static const char *i2sitx_dev_path = NULL;
/* Recording: /dev/sndC0i2si */
static int i2si_fd = -1;

static struct {
	bool is_open;
	int sample_rate;
	int channel;
	int bitdepth;
	int period_size;
} s_audio_state = { false, 0, 0, 0, 0 };

static bool s_record_open = false;
static int s_record_sample_rate = 0;
static int s_record_channel = 0;
static int s_record_bitdepth = 0;
static int s_record_period_size = 0;
static int s_record_pcm_source = SND_PCM_SOURCE_AUDPAD;

static int s_log_cnt = 0;
static int s_consecutive_feed_failures = 0;
static const int MAX_CONSECUTIVE_FAILURES = 50;

/* ============================================================================
 * A2DP Sink Audio Playback - I2S TX (aligned with btif_sco_rtos_audio style)
 * ============================================================================ */

int bt_test_audio_rtos_open(int sample_rate, int channel, int bitdepth, int period_size)
{
	printf("[bt_test_audio] %s: sample_rate=%d Hz, channel=%d, bitdepth=%d, period_size=%d\n",
	       __func__, sample_rate, channel, bitdepth, period_size);

	if (i2sitx_fd >= 0) {
		close(i2sitx_fd);
		i2sitx_fd = -1;
	}
	i2sitx_dev_path = NULL;

	{
		size_t i;
		int last_errno = 0;

		for (i = 0; i < sizeof(k_playback_devs) / sizeof(k_playback_devs[0]); i++) {
			i2sitx_fd = open(k_playback_devs[i], O_WRONLY);
			if (i2sitx_fd >= 0) {
				i2sitx_dev_path = k_playback_devs[i];
				printf("[bt_test_audio] INFO: %s: opened %s\n",
				       __func__, i2sitx_dev_path);
				break;
			}
			last_errno = errno;
			printf("[bt_test_audio] WARNING: %s: Failed to open %s: %s\n",
			       __func__, k_playback_devs[i], strerror(errno));
		}
		if (i2sitx_fd < 0) {
			printf("[bt_test_audio] ERROR: %s: No playback device "
			       "(/dev/i2sitx, /dev/sndC0i2so), last errno: %s\n",
			       __func__, strerror(last_errno));
			return -1;
		}
	}

	struct snd_pcm_params params;
	memset(&params, 0, sizeof(params));
	params.access = SND_PCM_ACCESS_RW_INTERLEAVED;
	params.format = SND_PCM_FORMAT_S16_LE;
	params.align = SND_PCM_ALIGN_LEFT;
	params.rate = sample_rate;
	params.channels = (channel > 0) ? (unsigned int)channel : 1;
	params.bitdepth = (bitdepth > 0) ? (unsigned int)bitdepth : 16;
	params.period_size = (period_size > 0) ? (unsigned int)period_size : 2048;
	params.periods = 8;
	params.start_threshold = params.period_size / 2;
	params.sync_mode = AVSYNC_TYPE_FREERUN;

	if (ioctl(i2sitx_fd, SND_IOCTL_HW_PARAMS, &params) != 0) {
		printf("[bt_test_audio] ERROR: %s: Failed to set %s hw params: %s\n",
		       __func__, i2sitx_dev_path ? i2sitx_dev_path : "playback",
		       strerror(errno));
		close(i2sitx_fd);
		i2sitx_fd = -1;
		i2sitx_dev_path = NULL;
		return -1;
	}
   // uint8_t volume = 60;
   // ioctl(i2sitx_fd, SND_IOCTL_SET_VOLUME, &volume);
	s_audio_state.is_open = true;
	s_audio_state.sample_rate = sample_rate;
	s_audio_state.channel = (channel > 0) ? channel : 1;
	s_audio_state.bitdepth = (bitdepth > 0) ? bitdepth : 16;
	s_audio_state.period_size = (int)params.period_size;

	printf("[bt_test_audio] INFO: %s: playback opened on %s (%d Hz, %dch, %dbit)\n",
	       __func__, i2sitx_dev_path ? i2sitx_dev_path : "?",
	       sample_rate, s_audio_state.channel, s_audio_state.bitdepth);
	return 0;
}

void bt_test_audio_rtos_close(void)
{
	printf("[bt_test_audio] %s\n", __func__);

	if (i2sitx_fd >= 0) {
		close(i2sitx_fd);
		i2sitx_fd = -1;
	}
	i2sitx_dev_path = NULL;

	s_audio_state.is_open = false;
	s_audio_state.sample_rate = 0;
	s_audio_state.channel = 0;
	s_audio_state.bitdepth = 0;
	s_audio_state.period_size = 0;

	printf("[bt_test_audio] INFO: %s: Audio device closed\n", __func__);
}

int bt_test_audio_rtos_feed(uint8_t *data, uint32_t length, uint32_t pts)
{
	if (!data || length == 0) {
		printf("[bt_test_audio] ERROR: %s: Invalid parameters\n", __func__);
		return -1;
	}

	if (i2sitx_fd < 0) {
		printf("[bt_test_audio] ERROR: %s: Audio device not open\n", __func__);
		return -1;
	}

	int ch = s_audio_state.channel > 0 ? s_audio_state.channel : 1;
	snd_pcm_uframes_t frames = (snd_pcm_uframes_t)(length / (BYTES_PER_SAMPLE * ch));

	struct snd_xfer xfer = { 0 };
	xfer.data = data;
	xfer.frames = frames;
	xfer.tstamp_ms = (int)pts;

	if (ioctl(i2sitx_fd, SND_IOCTL_XFER, &xfer) != 0) {
		int saved_errno = errno;
		if (saved_errno == ENODEV || saved_errno == EBADF) {
			printf("[bt_test_audio] ERROR: %s: I2S TX device error, closing fd\n", __func__);
			close(i2sitx_fd);
			i2sitx_fd = -1;
			i2sitx_dev_path = NULL;
			return -1;
		}
		s_consecutive_feed_failures++;
		if (s_consecutive_feed_failures % 10 == 1) {
			// printf("[bt_test_audio] WARNING: %s: Feed failed (consecutive: %d), errno=%d\n",
			//        __func__, s_consecutive_feed_failures, saved_errno);
		}
		if (s_consecutive_feed_failures >= MAX_CONSECUTIVE_FAILURES) {
			s_consecutive_feed_failures = MAX_CONSECUTIVE_FAILURES;
		}
		return 0;
	}

	if (s_consecutive_feed_failures > 0) {
		s_consecutive_feed_failures = 0;
	}
	if ((s_log_cnt++ % 1000) == 0) {
		printf("[bt_test_audio] VERBOSE: %s: feed len=%u, pts=%u\n", __func__, (unsigned)length, (unsigned)pts);
	}
	return 0;
}

int bt_test_audio_rtos_delay_get(void)
{
	/* I2S driver does not expose delay in frames; return 0 for AV sync */
	if (i2sitx_fd < 0) {
		return 0;
	}
	return 0;
}

bool bt_test_audio_rtos_is_open(void)
{
	return (i2sitx_fd >= 0);
}

void bt_test_audio_rtos_get_state(int *sample_rate, int *channel, int *bitdepth, int *period_size)
{
	if (sample_rate) *sample_rate = s_audio_state.sample_rate;
	if (channel)     *channel = s_audio_state.channel;
	if (bitdepth)    *bitdepth = s_audio_state.bitdepth;
	if (period_size) *period_size = s_audio_state.period_size;
}

/* ============================================================================
 * A2DP Source Audio Recording - I2S RX (aligned with btif_sco_rtos_audio style)
 * ============================================================================ */

int bt_test_audio_rtos_record_open(int sample_rate, int channel, int bitdepth, int period_size)
{
	printf("[bt_test_audio] INFO: %s: sample_rate=%d Hz, channel=%d, bitdepth=%d, period_size=%d\n",
	       __func__, sample_rate, channel, bitdepth, period_size);

	if (i2si_fd >= 0) {
		ioctl(i2si_fd, SND_IOCTL_DROP, 0);
		ioctl(i2si_fd, SND_IOCTL_HW_FREE, 0);
		close(i2si_fd);
		i2si_fd = -1;
	}

	/* Open non-blocking to avoid stalling A2DP 20ms media tick. */
	i2si_fd = open("/dev/sndC0i2si", O_RDONLY /*| O_NONBLOCK*/);
	if (i2si_fd < 0) {
		printf("[bt_test_audio] ERROR: %s: Failed to open /dev/sndC0i2si: %s\n",
		       __func__, strerror(errno));
		return -1;
	}

	struct snd_pcm_params params;
	memset(&params, 0, sizeof(params));
	params.access = SND_PCM_ACCESS_RW_INTERLEAVED;
	params.format = SND_PCM_FORMAT_S16_LE;
	params.align = SND_PCM_ALIGN_LEFT;
	params.rate = (sample_rate > 0) ? (unsigned int)sample_rate : 48000;
	params.channels = (channel > 0) ? (unsigned int)channel : 1;
	params.bitdepth = (bitdepth > 0) ? (unsigned int)bitdepth : 16;
	/* A2DP source encoder typically runs in ~20ms ticks.
	 * Keep RX period small to avoid blocking the media task (which causes stutter).
	 * Default to 20ms worth of frames: rate / 50 (e.g. 48k->960, 44.1k->882).
	 */
	if (period_size > 0) {
		params.period_size = (unsigned int)period_size;
	} else {
		unsigned int rate = params.rate ? params.rate : 48000;
		unsigned int frames_20ms = rate / 50;
		if (frames_20ms < 240) frames_20ms = 240; /* clamp: 5ms min */
		/* Some platforms require period_size aligned to 32 frames. */
		params.period_size = (frames_20ms + 31U) & ~31U;
	}
	params.periods = 8;
	params.start_threshold = params.period_size / 2;
	params.sync_mode = AVSYNC_TYPE_FREERUN;
	params.pcm_source = (snd_pcm_source_t)s_record_pcm_source;

	if (ioctl(i2si_fd, SND_IOCTL_HW_PARAMS, &params) != 0) {
		printf("[bt_test_audio] ERROR: %s: Failed to set i2si hw params: %s\n",
		       __func__, strerror(errno));
		close(i2si_fd);
		i2si_fd = -1;
		return -1;
	}

   // uint8_t volume = 60;
   // ioctl(i2si_fd, SND_IOCTL_SET_VOLUME, &volume);

	if (ioctl(i2si_fd, SND_IOCTL_START, 0) != 0) {
		printf("[bt_test_audio] ERROR: %s: Failed to start i2si: %s\n",
		       __func__, strerror(errno));
		close(i2si_fd);
		i2si_fd = -1;
		return -1;
	}

	s_record_open = true;
	s_record_sample_rate = (int)params.rate;
	s_record_channel = (int)params.channels;
	s_record_bitdepth = (int)params.bitdepth;
	s_record_period_size = (int)params.period_size;

	printf("[bt_test_audio] INFO: %s: I2S RX opened (%d Hz, %dch)\n",
	       __func__, s_record_sample_rate, s_record_channel);
	return 0;
}

void bt_test_audio_rtos_record_close(void)
{
	printf("[bt_test_audio] INFO: %s: Closing recording device\n", __func__);

	if (i2si_fd >= 0) {
		ioctl(i2si_fd, SND_IOCTL_DROP, 0);
		ioctl(i2si_fd, SND_IOCTL_HW_FREE, 0);
		close(i2si_fd);
		i2si_fd = -1;
	}

	s_record_open = false;
	s_record_sample_rate = 0;
	s_record_channel = 0;
	s_record_bitdepth = 0;
	s_record_period_size = 0;

	printf("[bt_test_audio] INFO: %s: Recording device closed\n", __func__);
}

int bt_test_audio_rtos_record_data(uint8_t *output_buf, int output_buf_len)
{
    int ret = 0;
    int retry_cnt = 0;
	if (!output_buf || output_buf_len <= 0) {
		printf("[bt_test_audio] ERROR: %s: Invalid parameters\n", __func__);
		return -1;
	}

	if (i2si_fd < 0) {
		printf("[bt_test_audio] ERROR: %s: Recording device not open\n", __func__);
		return -1;
	}

	int ch = s_record_channel > 0 ? s_record_channel : 1;
	snd_pcm_uframes_t frames = (snd_pcm_uframes_t)(output_buf_len / (BYTES_PER_SAMPLE * ch));

	struct snd_xfer xfer = { 0 };
	xfer.data = output_buf;
	xfer.frames = frames;

retry:
        if (ret = ioctl(i2si_fd, SND_IOCTL_XFER, &xfer) != 0) {
		int saved_errno = errno;
		if (saved_errno == EAGAIN || saved_errno == EWOULDBLOCK ||
		    saved_errno == EPERM || saved_errno == EACCES) {
            if (retry_cnt++ < 3) {
                usleep(1000);
                goto retry;
            }
            //printf("[%s][%d]ERROR ret = %d\n",__FUNCTION__,__LINE__,ret);
			return 0;
		}
		if (saved_errno == ENODEV || saved_errno == EBADF) {
			printf("[bt_test_audio] ERROR: %s: I2S RX device error, closing fd\n", __func__);
			close(i2si_fd);
			i2si_fd = -1;
			return -1;
		}
		printf("[bt_test_audio] WARNING: %s: Read failed, errno=%d\n", __func__, saved_errno);
		return -1;
	}
    //printf("[%s][%d]data len:%d \n", __FUNCTION__,__LINE__,(int)(xfer.frames * (BYTES_PER_SAMPLE * ch)));
	return (int)(xfer.frames * (BYTES_PER_SAMPLE * ch));
}

void bt_test_audio_rtos_record_get_state(int *sample_rate, int *channel, int *bitdepth, int *period_size)
{
	if (sample_rate) *sample_rate = s_record_sample_rate;
	if (channel)     *channel = s_record_channel;
	if (bitdepth)    *bitdepth = s_record_bitdepth;
	if (period_size) *period_size = s_record_period_size;
}

void bt_test_audio_rtos_record_set_source(int source)
{
	s_record_pcm_source = source;
	printf("[bt_test_audio] INFO: %s: record pcm_source=%d\n", __func__, source);
}
