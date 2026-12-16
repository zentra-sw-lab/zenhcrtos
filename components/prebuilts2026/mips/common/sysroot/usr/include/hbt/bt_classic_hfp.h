/**
 * @file bt_classic_hfp.h
 * @brief Classic Bluetooth HFP (Hands-Free Profile) interface
 */

#ifndef BT_CLASSIC_HFP_H
#define BT_CLASSIC_HFP_H

// Include bt_api_types.h for type definitions
// Note: Do not include hardware/bluetooth.h here - it should only be included in .cc files
#include "bt_api_types.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief HFP connection state
 */
typedef enum {
    BT_HFP_CONNECTION_STATE_DISCONNECTED = 0,
    BT_HFP_CONNECTION_STATE_CONNECTING,
    BT_HFP_CONNECTION_STATE_CONNECTED,
    BT_HFP_CONNECTION_STATE_DISCONNECTING,
} bt_hfp_connection_state_t;

/**
 * @brief HFP call state
 */
typedef enum {
    BT_HFP_CALL_STATE_IDLE = 0,
    BT_HFP_CALL_STATE_ACTIVE,
    BT_HFP_CALL_STATE_HELD,
    BT_HFP_CALL_STATE_DIALING,
    BT_HFP_CALL_STATE_ALERTING,
    BT_HFP_CALL_STATE_INCOMING,
    BT_HFP_CALL_STATE_WAITING,
} bt_hfp_call_state_t;

/**
 * @brief HFP callback function structure
 */
typedef struct {
    /**
     * @brief HFP connection state changed callback
     * @param addr Device address
     * @param state Connection state
     */
    void (*on_connection_state_changed)(const bt_addr_t* addr, bt_hfp_connection_state_t state);
    
    /**
     * @brief Call state changed callback
     * @param addr Device address
     * @param state Call state
     */
    void (*on_call_state_changed)(const bt_addr_t* addr, bt_hfp_call_state_t state);
    
    /**
     * @brief Volume changed callback
     * @param addr Device address
     * @param volume Volume (0-15)
     */
    void (*on_volume_changed)(const bt_addr_t* addr, int volume);
} bt_hfp_callbacks_t;

/**
 * @brief SCO audio callback function structure (for phone call audio)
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
} bt_hfp_sco_audio_callbacks_t;

/**
 * @brief Register HFP callbacks
 * @param callbacks Callback function structure, can be NULL
 * @return 0 on success, negative on failure
 */
int bt_hfp_register_callbacks(const bt_hfp_callbacks_t* callbacks);

/**
 * @brief Register HFP SCO audio callbacks (for phone call audio)
 * @param callbacks Callback function structure, can be NULL
 * @return 0 on success, negative on failure
 */
int bt_hfp_register_sco_audio_callbacks(const bt_hfp_sco_audio_callbacks_t* callbacks);

/**
 * @brief Connect HFP to device
 * @param addr Device address
 * @return 0 on success, negative on failure
 */
int bt_hfp_connect(const bt_addr_t* addr);

/**
 * @brief Disconnect HFP from device
 * @param addr Device address
 * @return 0 on success, negative on failure
 */
int bt_hfp_disconnect(const bt_addr_t* addr);

/**
 * @brief Dial phone number
 * @param number Phone number string
 * @return 0 on success, negative on failure
 */
int bt_hfp_dial(const char* number);

/**
 * @brief Hang up call
 * @return 0 on success, negative on failure
 */
int bt_hfp_hangup(void);

/**
 * @brief Answer incoming call
 * @return 0 on success, negative on failure
 */
int bt_hfp_answer(void);

/**
 * @brief Reject incoming call
 * @return 0 on success, negative on failure
 */
int bt_hfp_reject(void);

/**
 * @brief Set volume
 * @param volume Volume (0-15)
 * @return 0 on success, negative on failure
 */
int bt_hfp_set_volume(int volume);

/**
 * @brief Get volume
 * @param volume Output volume (0-15)
 * @return 0 on success, negative on failure
 */
int bt_hfp_get_volume(int* volume);

/**
 * @brief Get HFP connection state for a device
 * @param addr Device address (can be NULL to get any connected device state)
 * @param state Output connection state
 * @return 0 on success, negative on failure (e.g. not found)
 */
int bt_hfp_get_connection_state(const bt_addr_t* addr, bt_hfp_connection_state_t* state);

/**
 * @brief Re-register HFP service (refresh SDP records)
 * @return 0 on success, negative on failure
 * 
 * This function is useful when COD is changed and SDP records need to be updated
 * to reflect the new device class.
 */
int bt_hfp_reregister_service(void);

#ifdef __cplusplus
}
#endif

#endif // BT_CLASSIC_HFP_H
