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
 ******************************************************************************/

#ifndef BT_TEST_AUDIO_RTOS_H
#define BT_TEST_AUDIO_RTOS_H

#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
	BT_TEST_PCM_SOURCE_AUDPAD = 0,
	BT_TEST_PCM_SOURCE_HDMIRX = 1,
	BT_TEST_PCM_SOURCE_AUDPADB = 2,
} bt_test_pcm_source_t;

// ============================================================================
// A2DP Sink Audio Playback - Real Hardware Implementation
// ============================================================================

/**
 * @brief Open audio playback device
 * @param sample_rate Sample rate in Hz (e.g., 44100, 48000)
 * @param channel Channel count (1=mono, 2=stereo)
 * @param bitdepth Bits per sample (e.g., 16, 24, 32)
 * @param period_size Period size in frames
 * @return 0 on success, negative on error
 */
int bt_test_audio_rtos_open(int sample_rate, int channel, int bitdepth, int period_size);

/**
 * @brief Close audio playback device
 */
void bt_test_audio_rtos_close(void);

/**
 * @brief Feed PCM audio data to hardware for playback
 * @param data Audio data buffer
 * @param length Data length in bytes
 * @param pts Presentation timestamp
 * @return 0 on success, negative on error
 */
int bt_test_audio_rtos_feed(uint8_t* data, uint32_t length, uint32_t pts);

/**
 * @brief Get audio delay in frames for AV synchronization
 * @return Delay in frames
 */
int bt_test_audio_rtos_delay_get(void);

/**
 * @brief Check if audio device is open
 * @return true if open, false otherwise
 */
bool bt_test_audio_rtos_is_open(void);

/**
 * @brief Get current audio state
 * @param sample_rate Output parameter for sample rate
 * @param channel Output parameter for channel count
 * @param bitdepth Output parameter for bit depth
 * @param period_size Output parameter for period size
 */
void bt_test_audio_rtos_get_state(int *sample_rate, int *channel, int *bitdepth, int *period_size);

// ============================================================================
// A2DP Source Audio Recording - Real Hardware Implementation
// ============================================================================

/**
 * @brief Open audio recording device (microphone)
 * @param sample_rate Sample rate in Hz
 * @param channel Channel count
 * @param bitdepth Bits per sample
 * @param period_size Period size in frames
 * @return 0 on success, negative on error
 */
int bt_test_audio_rtos_record_open(int sample_rate, int channel, int bitdepth, int period_size);

/**
 * @brief Close audio recording device
 */
void bt_test_audio_rtos_record_close(void);

/**
 * @brief Read PCM audio data from microphone
 * @param output_buf Output buffer for audio data
 * @param output_buf_len Buffer length in bytes
 * @return Number of bytes read, or negative on error
 */
int bt_test_audio_rtos_record_data(uint8_t* output_buf, int output_buf_len);

/**
 * @brief Get current recording state after open
 * @param sample_rate Output parameter for sample rate
 * @param channel Output parameter for channel count
 * @param bitdepth Output parameter for bit depth
 * @param period_size Output parameter for period size
 */
void bt_test_audio_rtos_record_get_state(int *sample_rate, int *channel, int *bitdepth, int *period_size);

/**
 * @brief Set PCM record source for /dev/sndC0i2si
 * @param source One of bt_test_pcm_source_t
 */
void bt_test_audio_rtos_record_set_source(int source);

#ifdef __cplusplus
}
#endif

#endif /* BT_TEST_AUDIO_RTOS_H */
