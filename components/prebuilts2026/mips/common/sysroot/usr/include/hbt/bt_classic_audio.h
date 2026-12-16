/**
 * @file bt_classic_audio.h
 * @brief Classic Bluetooth audio PCM interface
 */

#ifndef BT_CLASSIC_AUDIO_H
#define BT_CLASSIC_AUDIO_H

// Include bt_api_types.h for type definitions
// Note: Do not include hardware/bluetooth.h here - it should only be included in .cc files
#include "bt_api_types.h"
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief PCM parameters structure
 */
typedef struct {
    uint32_t sample_rate;    /**< Sample rate (e.g., 44100, 48000, 8000, 16000) */
    uint8_t bits_per_sample; /**< Bit depth (8, 16, 24, 32) */
    uint8_t channels;        /**< Channel count (1=mono, 2=stereo) */
    bool is_signed;          /**< Whether samples are signed */
    bool is_big_endian;      /**< Whether samples are big-endian */
} bt_pcm_params_t;

/**
 * @brief Audio state
 */
typedef enum {
    BT_AUDIO_STATE_STOPPED = 0,
    BT_AUDIO_STATE_PLAYING,
    BT_AUDIO_STATE_PAUSED,
} bt_audio_state_t;

/**
 * @brief Audio callback function structure
 */
typedef struct {
    /**
     * @brief PCM data received callback (downlink: SoC → Application)
     * @param data PCM data buffer
     * @param length Data length in bytes
     * @param params PCM parameters
     */
    void (*on_pcm_data_received)(const uint8_t* data, size_t length, const bt_pcm_params_t* params);
    
    /**
     * @brief Audio state changed callback
     * @param state New audio state
     */
    void (*on_audio_state_changed)(bt_audio_state_t state);
    
    /**
     * @brief Audio error callback
     * @param error_code Error code
     */
    void (*on_audio_error)(int error_code);
} bt_audio_callbacks_t;

/**
 * @brief Register audio callbacks
 * @param callbacks Callback function structure, can be NULL
 * @return 0 on success, negative on failure
 */
int bt_classic_audio_register_callbacks(const bt_audio_callbacks_t* callbacks);

/**
 * @brief Start audio path
 * @param params PCM parameters
 * @param callbacks Audio callbacks
 * @return 0 on success, negative on failure
 */
int bt_classic_audio_start(const bt_pcm_params_t* params, const bt_audio_callbacks_t* callbacks);

/**
 * @brief Stop audio path
 * @return 0 on success, negative on failure
 */
int bt_classic_audio_stop(void);

/**
 * @brief Write PCM data (uplink: Application → SoC)
 * @param data PCM data buffer
 * @param length Data length in bytes
 * @return Number of bytes written, negative on error
 *
 * Note: In typical in-vehicle/car-kit scenarios, uplink PCM (application→SoC, e.g. call
 * microphone) is handled by the HFP/SCO sco_audio_record_data callback (registered via
 * bt_classic_sco_audio / bt_hfp). This API currently returns BT_STATUS_UNSUPPORTED for
 * that use case; use the SCO audio callback for uplink capture instead.
 */
int bt_classic_audio_write_pcm(const uint8_t* data, size_t length);

/**
 * @brief Get current PCM parameters
 * @param params Output PCM parameters
 * @return 0 on success, negative on failure
 */
int bt_classic_audio_get_params(bt_pcm_params_t* params);

#ifdef __cplusplus
}
#endif

#endif // BT_CLASSIC_AUDIO_H
