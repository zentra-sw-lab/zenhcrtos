/**
 * @file bt_classic_a2dp.h
 * @brief Classic Bluetooth A2DP (Advanced Audio Distribution Profile) interface
 */

#ifndef BT_CLASSIC_A2DP_H
#define BT_CLASSIC_A2DP_H

// Include bt_api_types.h for type definitions
// Note: Do not include hardware/bluetooth.h here - it should only be included in .cc files
#include "bt_api_types.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief A2DP connection state
 */
typedef enum {
	BT_A2DP_CONNECTION_STATE_DISCONNECTED = 0,
	BT_A2DP_CONNECTION_STATE_CONNECTING,
	BT_A2DP_CONNECTION_STATE_CONNECTED,
	BT_A2DP_CONNECTION_STATE_DISCONNECTING,
} bt_a2dp_connection_state_t;

/**
 * @brief A2DP audio state
 */
typedef enum {
	BT_A2DP_AUDIO_STATE_STOPPED = 0,
	BT_A2DP_AUDIO_STATE_STARTED,
	BT_A2DP_AUDIO_STATE_REMOTE_SUSPEND,
} bt_a2dp_audio_state_t;

/**
 * @brief A2DP callback function structure
 */
typedef struct {
	/**
     * @brief A2DP connection state changed callback
     * @param addr Device address
     * @param state Connection state
     */
	void (*on_connection_state_changed)(const bt_addr_t *addr, bt_a2dp_connection_state_t state);

	/**
     * @brief Audio state changed callback
     * @param addr Device address
     * @param state Audio state
     */
	void (*on_audio_state_changed)(const bt_addr_t *addr, bt_a2dp_audio_state_t state);

	/**
     * @brief Audio config changed callback
     * @param addr Device address
     * @param sample_rate Sample rate
     * @param channels Channel count
     */
	/**
     * @brief Audio config changed callback
     * @param addr Device address
     * @param sample_rate Sample rate
     * @param channels Channel count
     */
	void (*on_audio_config_changed)(const bt_addr_t *addr, uint32_t sample_rate, uint8_t channels);
} bt_a2dp_callbacks_t;

/**
 * @brief Audio device handle (opaque pointer)
 */
typedef void *bt_a2dp_audio_handle_t;

/**
 * @brief Audio callbacks for A2DP Sink (PCM data reception)
 */
typedef struct {
	/**
     * @brief Create audio playback device
     * @return Audio device handle, or NULL on error
     */
	bt_a2dp_audio_handle_t (*audio_create)(int sample_rate, int bits_per_sample, int channel_type,
					       int channel_count);

	/**
     * @brief Delete audio playback device
     */
	void (*audio_delete)(bt_a2dp_audio_handle_t handle);

	/**
     * @brief Start audio playback
     */
	void (*audio_start)(bt_a2dp_audio_handle_t handle);

	/**
     * @brief Stop audio playback
     */
	void (*audio_stop)(bt_a2dp_audio_handle_t handle);

	/**
     * @brief Pause audio playback
     */
	void (*audio_pause)(bt_a2dp_audio_handle_t handle);

	/**
     * @brief Write PCM audio data
     * @return Number of bytes written, or negative on error
     */
	int (*audio_write_data)(bt_a2dp_audio_handle_t handle, uint8_t *data, uint32_t len);

	/**
     * @brief Set audio gain/volume
     */
	void (*audio_set_gain)(bt_a2dp_audio_handle_t handle, float gain);
} bt_a2dp_audio_callbacks_t;

/**
 * @brief Register A2DP Audio callbacks (for PCM data)
 * @param callbacks Callback function structure, can be NULL
 * @return 0 on success, negative on failure
 */
int bt_a2dp_register_audio_callbacks(const bt_a2dp_audio_callbacks_t *callbacks);

/**
 * @brief Register A2DP callbacks
 * @param callbacks Callback function structure, can be NULL
 * @return 0 on success, negative on failure
 */
int bt_a2dp_register_callbacks(const bt_a2dp_callbacks_t *callbacks);

/**
 * @brief Connect A2DP to device
 * @param addr Device address
 * @return 0 on success, negative on failure
 */
int bt_a2dp_connect(const bt_addr_t *addr);

/**
 * @brief Disconnect A2DP from device
 * @param addr Device address
 * @return 0 on success, negative on failure
 */
int bt_a2dp_disconnect(const bt_addr_t *addr);

/**
 * @brief Start audio stream
 * @return 0 on success, negative on failure
 */
int bt_a2dp_start_stream(void);

/**
 * @brief Suspend audio stream
 * @return 0 on success, negative on failure
 */
int bt_a2dp_suspend_stream(void);

/**
 * @brief Get connection state
 * @param state Output connection state
 * @return 0 on success, negative on failure
 */
int bt_a2dp_get_connection_state(bt_a2dp_connection_state_t *state);

/**
 * @brief Cleanup A2DP Sink profile interface state
 * @return 0 on success, negative on failure
 */
int bt_a2dp_cleanup(void);
#ifdef __cplusplus
}
#endif

#endif // BT_CLASSIC_A2DP_H
