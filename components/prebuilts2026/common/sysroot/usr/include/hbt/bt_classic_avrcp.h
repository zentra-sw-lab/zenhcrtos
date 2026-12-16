/**
 * @file bt_classic_avrcp.h
 * @brief Classic Bluetooth AVRCP (Audio/Video Remote Control Profile) interface
 */

#ifndef BT_CLASSIC_AVRCP_H
#define BT_CLASSIC_AVRCP_H

// Include bt_api_types.h for type definitions
// Note: Do not include hardware/bluetooth.h here - it should only be included in .cc files
#include "bt_api_types.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief AVRCP connection state
 */
typedef enum {
	BT_AVRCP_CONNECTION_STATE_DISCONNECTED = 0,
	BT_AVRCP_CONNECTION_STATE_CONNECTED,
} bt_avrcp_connection_state_t;

/**
 * @brief AVRCP play state
 */
typedef enum {
	BT_AVRCP_PLAY_STATE_STOPPED = 0,
	BT_AVRCP_PLAY_STATE_PLAYING,
	BT_AVRCP_PLAY_STATE_PAUSED,
	BT_AVRCP_PLAY_STATE_FWD_SEEK,
	BT_AVRCP_PLAY_STATE_REV_SEEK,
} bt_avrcp_play_state_t;

/**
 * @brief AVRCP player attribute
 */
typedef enum {
	BT_AVRCP_PLAYER_ATTR_EQUALIZER = 0x01,
	BT_AVRCP_PLAYER_ATTR_REPEAT = 0x02,
	BT_AVRCP_PLAYER_ATTR_SHUFFLE = 0x03,
	BT_AVRCP_PLAYER_ATTR_SCAN = 0x04,
} bt_avrcp_player_attr_t;

/**
 * @brief AVRCP now playing info structure
 */
typedef struct {
	char title[256];
	char artist[256];
	char album[256];
	char art_handle[256]; /* Cover artwork handle */
} bt_avrcp_now_playing_info_t;

/**
 * @brief Cached AVRCP playback position
 */
typedef struct {
	uint32_t song_len_ms;
	uint32_t song_pos_ms;
	bt_avrcp_play_state_t play_state;
} bt_avrcp_play_position_t;

/**
 * @brief Cached lyrics supplied by upper/private phone-side channel
 */
typedef struct {
	char title[256];
	char artist[256];
	char album[256];
	char lyric[512];
	uint32_t timestamp_ms;
} bt_avrcp_lyrics_info_t;

/**
 * @brief AVRCP callback function structure
 */
typedef struct {
	/**
     * @brief AVRCP connection state changed callback
     * @param addr Device address
     * @param state Connection state
     */
	void (*on_connection_state_changed)(const bt_addr_t *addr, bt_avrcp_connection_state_t state);

	/**
     * @brief Play state changed callback
     * @param addr Device address
     * @param state Play state
     */
	void (*on_play_state_changed)(const bt_addr_t *addr, bt_avrcp_play_state_t state);

	/**
     * @brief Track changed callback
     * @param addr Device address
     * @param title Track title
     * @param artist Artist name
     * @param album Album name
     * @param art_handle Cover artwork handle (can be NULL)
     */
	void (*on_track_changed)(const bt_addr_t *addr, const char *title, const char *artist, const char *album, const char *art_handle);
	/**
     * @brief Playback position changed callback
     * @param addr Device address
     * @param song_len_ms Song duration in milliseconds if reported, 0 if unknown
     * @param song_pos_ms Current position in milliseconds if reported, 0 if unknown
     */
	void (*on_play_position_changed)(const bt_addr_t *addr, uint32_t song_len_ms, uint32_t song_pos_ms);

	/**
     * @brief Lyrics changed callback
     * @param addr Device address
     * @param lyric Current lyric line/text supplied by upper/private channel
     * @param timestamp_ms Lyric timestamp/progress in milliseconds, 0 if unknown
     */
	void (*on_lyrics_changed)(const bt_addr_t *addr, const char *lyric, uint32_t timestamp_ms);

	/**
     * @brief Cover art PSM callback
     * @param addr Device address
     * @param psm BIP PSM for cover art
     */
	void (*on_cover_art_psm)(const bt_addr_t *addr, uint16_t psm);

	/**
     * @brief Cover art image data callback
     * @param addr Device address
     * @param status Status code
     * @param image_data Pointer to image data (NULL on error)
     * @param image_len Length of image data in bytes
     */
	void (*on_cover_art_image)(const bt_addr_t *addr, int status, const uint8_t *image_data, size_t image_len);
} bt_avrcp_callbacks_t;

/**
 * @brief Register AVRCP callbacks
 * @param callbacks Callback function structure, can be NULL
 * @return 0 on success, negative on failure
 */
int bt_avrcp_register_callbacks(const bt_avrcp_callbacks_t *callbacks);

/**
 * @brief Connect AVRCP to device
 * @param addr Device address
 * @return 0 on success, negative on failure
 */
int bt_avrcp_connect(const bt_addr_t *addr);

/**
 * @brief Disconnect AVRCP from device
 * @param addr Device address
 * @return 0 on success, negative on failure
 */
int bt_avrcp_disconnect(const bt_addr_t *addr);

/**
 * @brief Get AVRCP connection state for a device
 * @param addr Device address
 * @param state Output connection state
 * @return 0 on success, negative on failure (e.g. not found)
 */
int bt_avrcp_get_connection_state(const bt_addr_t *addr, bt_avrcp_connection_state_t *state);

/**
 * @brief Play
 * @return 0 on success, negative on failure
 */
int bt_avrcp_play(void);

/**
 * @brief Pause
 * @return 0 on success, negative on failure
 */
int bt_avrcp_pause(void);

/**
 * @brief Stop
 * @return 0 on success, negative on failure
 */
int bt_avrcp_stop(void);

/**
 * @brief Next track
 * @return 0 on success, negative on failure
 */
int bt_avrcp_next(void);

/**
 * @brief Previous track
 * @return 0 on success, negative on failure
 */
int bt_avrcp_previous(void);
/**
 * @brief Fast forward
 * @return 0 on success, negative on failure
 */
int bt_avrcp_fast_forward(void);

/**
 * @brief Rewind
 * @return 0 on success, negative on failure
 */
int bt_avrcp_rewind(void);

/**
 * @brief Set volume
 * @param volume Volume (0-127)
 * @return 0 on success, negative on failure
 */
int bt_avrcp_set_volume(int volume);

/**
 * @brief Initialize AVRCP Controller
 * @return 0 on success, negative on failure
 */
int bt_avrcp_controller_init(void);

/**
 * @brief Get playback state
 * @param state Pointer to store playback state
 * @return 0 on success, negative on failure
 */
int bt_avrcp_get_playback_state(bt_avrcp_play_state_t *state);

/**
 * @brief Get now playing info
 * @param info Pointer to store now playing info
 * @return 0 on success, negative on failure
 */
int bt_avrcp_get_now_playing_info(bt_avrcp_now_playing_info_t *info);
/**
 * @brief Get cached playback position and request a fresh AVRCP play status update
 * @param position Pointer to store playback position
 * @return 0 on success, negative on failure
 */
int bt_avrcp_get_play_position(bt_avrcp_play_position_t *position);

/**
 * @brief Update lyrics from a private/upper phone-side channel
 * @param addr Optional remote address; NULL uses current AVRCP peer when available
 * @param lyric Current lyric line/text, empty string clears cached lyric
 * @param timestamp_ms Lyric timestamp/progress in milliseconds, 0 if unknown
 * @return 0 on success, negative on failure
 */
int bt_avrcp_update_lyrics(const bt_addr_t *addr, const char *lyric, uint32_t timestamp_ms);

/**
 * @brief Get cached lyrics information
 * @param info Pointer to store lyrics info
 * @return 0 on success, negative on failure
 */
int bt_avrcp_get_lyrics(bt_avrcp_lyrics_info_t *info);

/**
 * @brief Set player setting
 * @param num_attr Number of attributes to set
 * @param attr_ids Array of attribute IDs
 * @param attr_values Array of attribute values
 * @return 0 on success, negative on failure
 */
int bt_avrcp_set_player_setting(uint8_t num_attr, const uint8_t *attr_ids, const uint8_t *attr_values);

/**
 * @brief Get cover artwork image data
 * @param addr Device address
 * @param art_handle Cover artwork handle (from track changed callback)
 * @return 0 on success, negative on failure
 * @note The image data will be delivered via on_cover_art_image callback
 */
int bt_avrcp_get_cover_art_image(const bt_addr_t *addr, const char *art_handle);

/**
 * @brief Cleanup AVRCP Controller profile interface state
 * @return 0 on success, negative on failure
 */
int bt_avrcp_cleanup(void);

#ifdef __cplusplus
}
#endif

#endif // BT_CLASSIC_AVRCP_H
