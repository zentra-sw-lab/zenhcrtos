/**
 * @file bt_classic_hfp_client.h
 * @brief Classic Bluetooth HFP Client (Hands-Free Profile Client) interface
 */

#ifndef BT_CLASSIC_HFP_CLIENT_H
#define BT_CLASSIC_HFP_CLIENT_H

// Include bt_api_types.h for type definitions
// Note: Do not include hardware/bluetooth.h here - it should only be included in .cc files
#include "bt_api_types.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief HFP Client connection state
 */
typedef enum {
    BT_HFP_CLIENT_CONNECTION_STATE_DISCONNECTED = 0,
    BT_HFP_CLIENT_CONNECTION_STATE_CONNECTING,
    BT_HFP_CLIENT_CONNECTION_STATE_CONNECTED,
    BT_HFP_CLIENT_CONNECTION_STATE_SLC_CONNECTED,
    BT_HFP_CLIENT_CONNECTION_STATE_DISCONNECTING,
} bt_hfp_client_connection_state_t;

/**
 * @brief HFP Client audio state
 */
typedef enum {
    BT_HFP_CLIENT_AUDIO_STATE_DISCONNECTED = 0,
    BT_HFP_CLIENT_AUDIO_STATE_CONNECTING,
    BT_HFP_CLIENT_AUDIO_STATE_CONNECTED,
    BT_HFP_CLIENT_AUDIO_STATE_CONNECTED_MSBC,
} bt_hfp_client_audio_state_t;

/**
 * @brief HFP Client VR state
 */
typedef enum {
    BT_HFP_CLIENT_VR_STATE_STOPPED = 0,
    BT_HFP_CLIENT_VR_STATE_STARTED,
} bt_hfp_client_vr_state_t;

/**
 * @brief HFP Client volume type
 */
typedef enum {
    BT_HFP_CLIENT_VOLUME_TYPE_SPK = 0,
    BT_HFP_CLIENT_VOLUME_TYPE_MIC,
} bt_hfp_client_volume_type_t;

/**
 * @brief HFP Client network state
 */
typedef enum {
    BT_HFP_CLIENT_NETWORK_STATE_NOT_AVAILABLE = 0,
    BT_HFP_CLIENT_NETWORK_STATE_AVAILABLE,
} bt_hfp_client_network_state_t;

/**
 * @brief HFP Client service type
 */
typedef enum {
    BT_HFP_CLIENT_SERVICE_TYPE_HOME = 0,
    BT_HFP_CLIENT_SERVICE_TYPE_ROAMING,
} bt_hfp_client_service_type_t;

/**
 * @brief HFP Client call state
 */
typedef enum {
    BT_HFP_CLIENT_CALL_STATE_ACTIVE = 0,
    BT_HFP_CLIENT_CALL_STATE_HELD,
    BT_HFP_CLIENT_CALL_STATE_DIALING,
    BT_HFP_CLIENT_CALL_STATE_ALERTING,
    BT_HFP_CLIENT_CALL_STATE_INCOMING,
    BT_HFP_CLIENT_CALL_STATE_WAITING,
    BT_HFP_CLIENT_CALL_STATE_HELD_BY_RESP_HOLD,
} bt_hfp_client_call_state_t;

/**
 * @brief HFP Client call indicator
 */
typedef enum {
    BT_HFP_CLIENT_CALL_NO_CALLS_IN_PROGRESS = 0,
    BT_HFP_CLIENT_CALL_CALLS_IN_PROGRESS,
} bt_hfp_client_call_t;

/**
 * @brief HFP Client callsetup indicator
 */
typedef enum {
    BT_HFP_CLIENT_CALLSETUP_NONE = 0,
    BT_HFP_CLIENT_CALLSETUP_INCOMING,
    BT_HFP_CLIENT_CALLSETUP_OUTGOING,
    BT_HFP_CLIENT_CALLSETUP_ALERTING,
} bt_hfp_client_callsetup_t;

/**
 * @brief HFP Client callheld indicator
 */
typedef enum {
    BT_HFP_CLIENT_CALLHELD_NONE = 0,
    BT_HFP_CLIENT_CALLHELD_HOLD_AND_ACTIVE,
    BT_HFP_CLIENT_CALLHELD_HOLD,
} bt_hfp_client_callheld_t;

/**
 * @brief HFP Client response and hold
 */
typedef enum {
    BT_HFP_CLIENT_RESP_AND_HOLD_HELD = 0,
    BT_HFP_CLIENT_RESP_AND_HOLD_ACCEPT,
    BT_HFP_CLIENT_RESP_AND_HOLD_REJECT,
} bt_hfp_client_resp_and_hold_t;

/**
 * @brief HFP Client call direction
 */
typedef enum {
    BT_HFP_CLIENT_CALL_DIRECTION_OUTGOING = 0,
    BT_HFP_CLIENT_CALL_DIRECTION_INCOMING,
} bt_hfp_client_call_direction_t;

/**
 * @brief HFP Client call mpty type
 */
typedef enum {
    BT_HFP_CLIENT_CALL_MPTY_TYPE_SINGLE = 0,
    BT_HFP_CLIENT_CALL_MPTY_TYPE_MULTI,
} bt_hfp_client_call_mpty_type_t;

/**
 * @brief HFP Client command complete
 */
typedef enum {
    BT_HFP_CLIENT_CMD_COMPLETE_OK = 0,
    BT_HFP_CLIENT_CMD_COMPLETE_ERROR,
    BT_HFP_CLIENT_CMD_COMPLETE_ERROR_NO_CARRIER,
    BT_HFP_CLIENT_CMD_COMPLETE_ERROR_BUSY,
    BT_HFP_CLIENT_CMD_COMPLETE_ERROR_NO_ANSWER,
    BT_HFP_CLIENT_CMD_COMPLETE_ERROR_DELAYED,
    BT_HFP_CLIENT_CMD_COMPLETE_ERROR_BLACKLISTED,
    BT_HFP_CLIENT_CMD_COMPLETE_ERROR_CME,
} bt_hfp_client_cmd_complete_t;

/**
 * @brief HFP Client subscriber service type
 */
typedef enum {
    BT_HFP_CLIENT_SERVICE_UNKNOWN = 0,
    BT_HFP_CLIENT_SERVICE_VOICE,
    BT_HFP_CLIENT_SERVICE_FAX,
} bt_hfp_client_subscriber_service_type_t;

/**
 * @brief HFP Client in-band ring state
 */
typedef enum {
    BT_HFP_CLIENT_IN_BAND_RINGTONE_NOT_PROVIDED = 0,
    BT_HFP_CLIENT_IN_BAND_RINGTONE_PROVIDED,
} bt_hfp_client_in_band_ring_state_t;

/**
 * @brief HFP Client callback function structure
 */
typedef struct {
    /**
     * @brief HFP Client connection state changed callback
     * @param addr Device address
     * @param state Connection state
     * @param peer_feat Peer features
     * @param chld_feat CHLD features
     */
    void (*on_connection_state_changed)(const bt_addr_t* addr, bt_hfp_client_connection_state_t state, unsigned int peer_feat, unsigned int chld_feat);
    
    /**
     * @brief Audio state changed callback
     * @param addr Device address
     * @param state Audio state
     */
    void (*on_audio_state_changed)(const bt_addr_t* addr, bt_hfp_client_audio_state_t state);
    
    /**
     * @brief VR command callback
     * @param addr Device address
     * @param state VR state
     */
    void (*on_vr_cmd_changed)(const bt_addr_t* addr, bt_hfp_client_vr_state_t state);
    
    /**
     * @brief Network state callback
     * @param addr Device address
     * @param state Network state
     */
    void (*on_network_state_changed)(const bt_addr_t* addr, bt_hfp_client_network_state_t state);
    
    /**
     * @brief Network roaming callback
     * @param addr Device address
     * @param type Service type
     */
    void (*on_network_roaming_changed)(const bt_addr_t* addr, bt_hfp_client_service_type_t type);
    
    /**
     * @brief Network signal callback
     * @param addr Device address
     * @param signal_strength Signal strength
     */
    void (*on_network_signal_changed)(const bt_addr_t* addr, int signal_strength);
    
    /**
     * @brief Battery level callback
     * @param addr Device address
     * @param battery_level Battery level
     */
    void (*on_battery_level_changed)(const bt_addr_t* addr, int battery_level);
    
    /**
     * @brief Current operator callback
     * @param addr Device address
     * @param name Operator name
     */
    void (*on_current_operator_changed)(const bt_addr_t* addr, const char* name);
    
    /**
     * @brief Call callback
     * @param addr Device address
     * @param call Call indicator
     */
    void (*on_call_changed)(const bt_addr_t* addr, bt_hfp_client_call_t call);
    
    /**
     * @brief Callsetup callback
     * @param addr Device address
     * @param callsetup Callsetup indicator
     */
    void (*on_callsetup_changed)(const bt_addr_t* addr, bt_hfp_client_callsetup_t callsetup);
    
    /**
     * @brief Callheld callback
     * @param addr Device address
     * @param callheld Callheld indicator
     */
    void (*on_callheld_changed)(const bt_addr_t* addr, bt_hfp_client_callheld_t callheld);
    
    /**
     * @brief Response and hold callback
     * @param addr Device address
     * @param resp_and_hold Response and hold state
     */
    void (*on_resp_and_hold_changed)(const bt_addr_t* addr, bt_hfp_client_resp_and_hold_t resp_and_hold);
    
    /**
     * @brief CLIP callback
     * @param addr Device address
     * @param number Phone number
     */
    void (*on_clip_changed)(const bt_addr_t* addr, const char* number);
    
    /**
     * @brief Call waiting callback
     * @param addr Device address
     * @param number Phone number
     */
    void (*on_call_waiting_changed)(const bt_addr_t* addr, const char* number);
    
    /**
     * @brief Current calls callback
     * @param addr Device address
     * @param index Call index
     * @param dir Call direction
     * @param state Call state
     * @param mpty Multiparty type
     * @param number Phone number
     */
    void (*on_current_calls_changed)(const bt_addr_t* addr, int index, bt_hfp_client_call_direction_t dir,
                                      bt_hfp_client_call_state_t state, bt_hfp_client_call_mpty_type_t mpty, const char* number);
    
    /**
     * @brief Volume change callback
     * @param addr Device address
     * @param type Volume type
     * @param volume Volume (0-15)
     */
    void (*on_volume_changed)(const bt_addr_t* addr, bt_hfp_client_volume_type_t type, int volume);
    
    /**
     * @brief Command complete callback
     * @param addr Device address
     * @param type Command complete type
     * @param cme CME error code (valid only for ERROR_CME type)
     */
    void (*on_cmd_complete_changed)(const bt_addr_t* addr, bt_hfp_client_cmd_complete_t type, int cme);
    
    /**
     * @brief Subscriber info callback
     * @param addr Device address
     * @param name Subscriber name
     * @param type Service type
     */
    void (*on_subscriber_info_changed)(const bt_addr_t* addr, const char* name, bt_hfp_client_subscriber_service_type_t type);
    
    /**
     * @brief In-band ring tone callback
     * @param addr Device address
     * @param state In-band ring state
     */
    void (*on_in_band_ring_tone_changed)(const bt_addr_t* addr, bt_hfp_client_in_band_ring_state_t state);
    
    /**
     * @brief Last voice tag number callback
     * @param addr Device address
     * @param number Phone number
     */
    void (*on_last_voice_tag_number_changed)(const bt_addr_t* addr, const char* number);
    
    /**
     * @brief Ring indication callback
     * @param addr Device address
     */
    void (*on_ring_indication_changed)(const bt_addr_t* addr);
} bt_hfp_client_callbacks_t;

/**
 * @brief Initialize HFP Client
 * @param callbacks Callback function structure, can be NULL
 * @return 0 on success, negative on failure
 */
int bt_hfp_client_init(const bt_hfp_client_callbacks_t* callbacks);

/**
 * @brief Connect HFP Client to device
 * @param addr Device address
 * @return 0 on success, negative on failure
 */
int bt_hfp_client_connect(const bt_addr_t* addr);

/**
 * @brief Disconnect HFP Client from device
 * @param addr Device address
 * @return 0 on success, negative on failure
 */
int bt_hfp_client_disconnect(const bt_addr_t* addr);

/**
 * @brief Connect audio
 * @param addr Device address
 * @return 0 on success, negative on failure
 */
int bt_hfp_client_connect_audio(const bt_addr_t* addr);

/**
 * @brief Disconnect audio
 * @param addr Device address
 * @return 0 on success, negative on failure
 */
int bt_hfp_client_disconnect_audio(const bt_addr_t* addr);

/**
 * @brief Start voice recognition
 * @param addr Device address
 * @return 0 on success, negative on failure
 */
int bt_hfp_client_start_voice_recognition(const bt_addr_t* addr);

/**
 * @brief Stop voice recognition
 * @param addr Device address
 * @return 0 on success, negative on failure
 */
int bt_hfp_client_stop_voice_recognition(const bt_addr_t* addr);

/**
 * @brief Set volume
 * @param addr Device address
 * @param type Volume type
 * @param volume Volume (0-15)
 * @return 0 on success, negative on failure
 */
int bt_hfp_client_set_volume(const bt_addr_t* addr, bt_hfp_client_volume_type_t type, int volume);

/**
 * @brief Dial number
 * @param addr Device address
 * @param number Phone number
 * @return 0 on success, negative on failure
 */
int bt_hfp_client_dial(const bt_addr_t* addr, const char* number);

/**
 * @brief Answer incoming call (ATA)
 * @param addr Device address (AG peer)
 * @return 0 on success, negative on failure
 */
int bt_hfp_client_answer(const bt_addr_t* addr);

/**
 * @brief Hang up / terminate call (AT+CHUP).
 *        Also rejects a ringing incoming call when no active call.
 * @param addr Device address (AG peer)
 * @return 0 on success, negative on failure
 */
int bt_hfp_client_hangup(const bt_addr_t* addr);

/**
 * @brief Reject waiting call / UDUB (AT+CHLD=0).
 *        For simple ringing with no active call, prefer bt_hfp_client_hangup().
 * @param addr Device address (AG peer)
 * @return 0 on success, negative on failure
 */
int bt_hfp_client_reject(const bt_addr_t* addr);

/**
 * @brief Query current calls (AT+CLCC). Results via on_current_calls_changed.
 * @param addr Device address (AG peer)
 * @return 0 on success, negative on failure
 */
int bt_hfp_client_query_current_calls(const bt_addr_t* addr);

/**
 * @brief Dial memory
 * @param addr Device address
 * @param location Memory location
 * @return 0 on success, negative on failure
 */
int bt_hfp_client_dial_memory(const bt_addr_t* addr, int location);

/**
 * @brief Send voice tag
 * @param addr Device address
 * @param number Phone number
 * @return 0 on success, negative on failure
 */
int bt_hfp_client_send_voice_tag(const bt_addr_t* addr, const char* number);

/**
 * @brief Get HFP Client connection state for a device
 * @param addr Device address (can be NULL to get any connected device state)
 * @param state Output connection state
 * @return 0 on success, negative on failure (e.g. not found)
 */
int bt_hfp_client_get_connection_state(const bt_addr_t* addr, bt_hfp_client_connection_state_t* state);

/**
 * @brief Cleanup HFP Client profile interface state
 * @return 0 on success, negative on failure
 */
int bt_hfp_client_cleanup(void);

#ifdef __cplusplus
}
#endif

#endif // BT_CLASSIC_HFP_CLIENT_H
