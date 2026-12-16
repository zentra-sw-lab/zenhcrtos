/******************************************************************************
 *
 *  Copyright 2024 RTOS SCO over HCI Integration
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

#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief SCO audio callback structure for phone call audio
 * 
 * Applications can register these callbacks to handle SCO audio playback and recording.
 * If no callbacks are registered, the default I2S implementation will be used.
 */
typedef struct {
    /**
     * @brief Initialize SCO audio with sample rate
     * @param sample_rate Sample rate in Hz (8000 for CVSD, 16000 for mSBC)
     * @return 0 on success, negative on error
     */
    int (*sco_audio_init)(int sample_rate);
    
    /**
     * @brief Feed PCM audio data to hardware for playback (phone call audio from remote)
     * @param data Audio data buffer (PCM, 8kHz or 16kHz, 16bit, 1ch)
     * @param length Data length in bytes
     * @return 0 on success, negative on error
     */
    int (*sco_audio_feed)(uint8_t* data, uint32_t length);
    
    /**
     * @brief Read PCM audio data from microphone for phone call (audio to remote)
     * @param output_buf Output buffer for audio data
     * @param output_buf_len Buffer length in bytes
     * @return Number of bytes read, or negative on error, 0 if no data available
     */
    int (*sco_audio_record_data)(uint8_t* output_buf, int output_buf_len);
    
    /**
     * @brief Close SCO audio device
     */
    void (*sco_audio_close)(void);
} bt_sco_audio_callbacks_t;

/**
 * @brief Register SCO audio callbacks
 * @param callbacks Callback function structure, can be NULL to unregister
 * @return 0 on success, negative on error
 * 
 * When callbacks are registered, they will be called instead of the default I2S implementation.
 * If NULL is passed, callbacks are unregistered and default I2S implementation will be used.
 */
int bt_sco_register_audio_callbacks(const bt_sco_audio_callbacks_t* callbacks);

#ifdef __cplusplus
}
#endif
