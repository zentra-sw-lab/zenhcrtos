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
 ******************************************************************************/

#ifndef BT_TEST_SCO_AUDIO_RTOS_H
#define BT_TEST_SCO_AUDIO_RTOS_H

#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

// ============================================================================
// SCO Audio Playback - Real Hardware Implementation using TELEPHONE_AUDIO
// ============================================================================

/**
 * @brief Initialize SCO audio with sample rate
 * @param sample_rate Sample rate in Hz (8000 or 16000)
 * @return 0 on success, negative on error
 */
int bt_test_sco_audio_rtos_init(int sample_rate);

/**
 * @brief Feed PCM audio data to hardware for playback (phone call audio)
 * @param data Audio data buffer
 * @param length Data length in bytes
 * @return 0 on success, negative on error
 */
int bt_test_sco_audio_rtos_feed(uint8_t* data, uint32_t length);

/**
 * @brief Read PCM audio data from microphone for phone call
 * @param output_buf Output buffer for audio data
 * @param output_buf_len Buffer length in bytes
 * @return Number of bytes read, or negative on error
 */
int bt_test_sco_audio_rtos_record_data(uint8_t* output_buf, int output_buf_len);

/**
 * @brief Close SCO audio device
 */
void bt_test_sco_audio_rtos_close(void);

/**
 * @brief Check if SCO audio device is open
 * @return true if open, false otherwise
 */
bool bt_test_sco_audio_rtos_is_open(void);

/**
 * @brief Get current SCO audio state
 * @param sample_rate Output parameter for sample rate
 * @param channel Output parameter for channel count
 * @param bitdepth Output parameter for bit depth
 * @param period_size Output parameter for period size
 */
void bt_test_sco_audio_rtos_get_state(int *sample_rate, int *channel, int *bitdepth, int *period_size);

/**
 * @brief Set playback/capture volume on open I2S devices (best-effort)
 */
bool bt_test_sco_audio_set_vol(void);

#ifdef __cplusplus
}
#endif

#endif /* BT_TEST_SCO_AUDIO_RTOS_H */
