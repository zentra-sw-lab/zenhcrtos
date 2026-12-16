/**
 * @file bt_classic_a2dp_source.h
 * @brief Classic Bluetooth A2DP Source (TX) — PCM supplied via read callbacks
 */

#ifndef BT_CLASSIC_A2DP_SOURCE_H
#define BT_CLASSIC_A2DP_SOURCE_H

#include "bt_api_types.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
	BT_A2DP_SRC_CONNECTION_STATE_DISCONNECTED = 0,
	BT_A2DP_SRC_CONNECTION_STATE_CONNECTING,
	BT_A2DP_SRC_CONNECTION_STATE_CONNECTED,
	BT_A2DP_SRC_CONNECTION_STATE_DISCONNECTING,
} bt_a2dp_src_connection_state_t;

typedef enum {
	BT_A2DP_SRC_AUDIO_STATE_STOPPED = 0,
	BT_A2DP_SRC_AUDIO_STATE_STARTED,
	BT_A2DP_SRC_AUDIO_STATE_REMOTE_SUSPEND,
} bt_a2dp_src_audio_state_t;

typedef struct {
	void (*on_connection_state_changed)(const bt_addr_t *addr, bt_a2dp_src_connection_state_t state);
	void (*on_audio_state_changed)(const bt_addr_t *addr, bt_a2dp_src_audio_state_t state);
	void (*on_audio_config_changed)(const bt_addr_t *addr, uint32_t sample_rate_hz,
					uint8_t channel_count);
} bt_a2dp_src_callbacks_t;

typedef struct {
	int (*audio_record_open)(int sample_rate, int channel, int bitdepth, int period_size);
	void (*audio_record_close)(void);
	int (*audio_record_read)(uint8_t *output_buf, uint32_t output_buf_len);
} bt_a2dp_src_pcm_callbacks_t;

/**
 * @param max_connected_audio_devices Forwarded to HAL init (same as Android A2DP Source).
 */
int bt_a2dp_src_register_callbacks(const bt_a2dp_src_callbacks_t *callbacks,
				   int max_connected_audio_devices);

int bt_a2dp_src_register_pcm_callbacks(const bt_a2dp_src_pcm_callbacks_t *callbacks);

int bt_a2dp_src_connect(const bt_addr_t *addr);
int bt_a2dp_src_disconnect(const bt_addr_t *addr);
int bt_a2dp_src_set_active_device(const bt_addr_t *addr);

int bt_a2dp_src_start_stream(void);
int bt_a2dp_src_stop_stream(void);
int bt_a2dp_src_suspend_stream(void);

/* Set Source codec preference to SBC 48kHz/16bit/stereo for a peer. */
int bt_a2dp_src_set_codec_prefer_48k(const bt_addr_t *addr);

/* Cleanup A2DP Source profile interface state. */
int bt_a2dp_src_cleanup(void);

#ifdef __cplusplus
}
#endif

#endif /* BT_CLASSIC_A2DP_SOURCE_H */
