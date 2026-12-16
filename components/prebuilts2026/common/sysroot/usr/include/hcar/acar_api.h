#ifndef __ACAR_API_H__
#define __ACAR_API_H__

#ifdef __cplusplus
extern "C" {
#endif

#define ACAR_FEATURE_WIRED          (1 << 1)
#define ACAR_FEATURE_WIRELESS       (1 << 2)

/* State Management */
typedef enum
{
    ACAR_STATE_IDLE,
    ACAR_STATE_CONNECTING,
    ACAR_STATE_CONNECTED,
    ACAR_STATE_MIRROR_ACTIVE,
    ACAR_STATE_DISCONNECTING,
} acar_state_e;

typedef enum
{
    ACAR_CONN_NONE,
    ACAR_CONN_USB,
    ACAR_CONN_WIRELESS,
} acar_conn_type_e;

typedef enum
{
    ACAR_REPROJECT_IDLE = 0,
    ACAR_REPROJECT_PREPARING,
    ACAR_REPROJECT_WPP_START_SENT,
    ACAR_REPROJECT_WPP_START_ACCEPTED,
    ACAR_REPROJECT_WPP_WIFI_CONNECTED,
    ACAR_REPROJECT_TCP_CANDIDATE_CONNECTED,
    ACAR_REPROJECT_SESSION_ESTABLISHING,
    ACAR_REPROJECT_SESSION_ESTABLISHED,
    ACAR_REPROJECT_FAILED,
} acar_reproject_state_e;

/* Events */
typedef enum
{
    ACAR_EVT_INVALID_CERT_WIRED = 1,
    ACAR_EVT_INVALID_CERT_WIRELESS,
    ACAR_EVT_USB_SESSION_START,
    ACAR_EVT_USB_SESSION_STOP,
    ACAR_EVT_USB_CONNECT_FAIL,
    ACAR_EVT_USB_TRANSPORT_ERROR,
    ACAR_EVT_BT_RFCOMM_ERROR,
    ACAR_EVT_WPP_START_SENT,
    ACAR_EVT_WPP_START_ACCEPTED,
    ACAR_EVT_WPP_WIFI_CONNECTED,
    ACAR_EVT_REPROJECT_TCP_CANDIDATE,
    ACAR_EVT_REPROJECT_SESSION_ESTABLISHING,
    ACAR_EVT_REPROJECT_SESSION_ESTABLISHED,
    ACAR_EVT_WPP_FAILED,
    ACAR_EVT_TCP_SESSION_START,             /* arg: const char *peer_ip (IPv4), may be NULL */
    ACAR_EVT_TCP_SESSION_STOP,
    ACAR_EVT_TCP_CONNECT_FAIL,
    ACAR_EVT_TCP_TRANSPORT_ERROR,
    ACAR_EVT_PROJECTION_START,
    ACAR_EVT_PROJECTION_STOP,
    ACAR_EVT_PLAY_MODE_STATE_CHANGED,
    ACAR_EVT_BACK_TO_HOME,
    ACAR_EVT_RECONFIGURE_FAILED,
} acar_event_e;

typedef enum
{
    ACAR_RCONF_ERR_NONE = 0,
    ACAR_RCONF_ERR_NOT_WIRELESS,
    ACAR_RCONF_ERR_ROUND_BEGIN_FAILED,
    ACAR_RCONF_ERR_LISTENER_RESTART_FAILED,
    ACAR_RCONF_ERR_WPP_START_FAILED,
    ACAR_RCONF_ERR_OLD_PROJECTION_CLEANUP_FAILED,
    ACAR_RCONF_ERR_ROUND_TIMEOUT,
    ACAR_RCONF_ERR_SESSION_FAILED_DURING_ROUND,
} acar_reconfigure_error_e;

/* Error Handling */
typedef struct
{
    int code;
    const char* message;
} acar_error_t;

/* Media & Playback */
typedef enum
{
    ACAR_PLAY_OWNERSHIP_NA = 0,
    ACAR_PLAY_OWNERSHIP_PHONE,
    ACAR_PLAY_OWNERSHIP_CAR,
} acar_play_ownership_e;

typedef enum
{
    ACAR_SPEECH_MODE_NA = 0,
    ACAR_SPEECH_MODE_NONE,
    ACAR_SPEECH_MODE_SPEAKING,
    ACAR_SPEECH_MODE_RECOGNIZING,
} acar_speech_mode_e;

typedef enum
{
    ACAR_CTRL_CONSTRAINT_NOTAPPLICABLE,
    ACAR_CTRL_CONSTRAINT_ANYTIME,
    ACAR_CTRL_CONSTRAINT_USER_INITIATED,
    ACAR_CTRL_CONSTRAINT_NEVER,
} acar_ctrl_constraint_e;

/* Audio/Video Callbacks */
typedef struct
{
    /* Video Output */
    int (*_video_open)(int id);
    int (*_video_close)(int id);
    int (*_video_feed)(int id, unsigned char *data, unsigned int len,
                       unsigned int pts, int last_slice,
                       unsigned int width, unsigned int height);

    /* Audio Output */
    int (*_audio_open)(int id, int sample_rate, int channel, int bitdepth, int period_size);
    int (*_audio_close)(int id);
    int (*_audio_feed)(int id, unsigned char *data, unsigned int len);
    int (*_audio_pause)(int id);
    int (*_audio_resume)(int id);

    /* Microphone Input */
    int (*_mic_open)(int sample_rate, int channel, int bitdepth);
    int (*_mic_close)(void);
    int (*_mic_read)(unsigned char *buffer, unsigned int max_len);
} acar_av_func_t;

/* WiFi Security Modes (aligned with Android Auto Protocol Buffers) */
typedef enum
{
    ACAR_WIFI_SECURITY_UNKNOWN = 0,
    ACAR_WIFI_SECURITY_OPEN = 1,
    ACAR_WIFI_SECURITY_WEP_64 = 2,
    ACAR_WIFI_SECURITY_WEP_128 = 3,
    ACAR_WIFI_SECURITY_WPA_PERSONAL = 4,
    ACAR_WIFI_SECURITY_WPA2_PERSONAL = 5,
    ACAR_WIFI_SECURITY_WPA_WPA2_PERSONAL = 6,
    ACAR_WIFI_SECURITY_WPA_ENTERPRISE = 7,
    ACAR_WIFI_SECURITY_WPA2_ENTERPRISE = 8,
    ACAR_WIFI_SECURITY_WPA_WPA2_ENTERPRISE = 9
} acar_wifi_security_mode_e;

/* WiFi Access Point Type */
typedef enum
{
    ACAR_WIFI_AP_TYPE_STATIC = 0,
    ACAR_WIFI_AP_TYPE_DYNAMIC = 1,
} acar_wifi_ap_type_e;

/* Video Resolution (aligned with Android Auto protocol) */
typedef enum
{
    ACAR_VIDEO_RESOLUTION_800x480 = 1,     /**< WVGA landscape */
    ACAR_VIDEO_RESOLUTION_1280x720 = 2,    /**< 720p landscape (default) */
    ACAR_VIDEO_RESOLUTION_1920x1080 = 3,   /**< 1080p landscape */
    ACAR_VIDEO_RESOLUTION_2560x1440 = 4,   /**< 2K landscape */
    ACAR_VIDEO_RESOLUTION_3840x2160 = 5,   /**< 4K landscape */
    ACAR_VIDEO_RESOLUTION_720x1280 = 6,    /**< 720p portrait */
    ACAR_VIDEO_RESOLUTION_1080x1920 = 7,    /**< 1080p portrait */
    ACAR_VIDEO_RESOLUTION_1440x2560 = 8,   /**< 2K portrait */
    ACAR_VIDEO_RESOLUTION_2160x3840 = 9,   /**< 4K portrait */
} acar_video_resolution_e;

/* Video Frame Rate */
typedef enum
{
    ACAR_VIDEO_FPS_30 = 30,    /**< 30 frames per second */
    ACAR_VIDEO_FPS_60 = 60,    /**< 60 frames per second */
} acar_video_fps_e;

/* Video Focus Mode */
typedef enum
{
    ACAR_VIDEO_FOCUS_NATIVE = 0,
    ACAR_VIDEO_FOCUS_PROJECTED = 1,
} acar_video_focus_mode_e;

/* Audio Focus Mode */
typedef enum
{
    ACAR_AUDIO_FOCUS_NATIVE = 0,     /* LOSS_TRANSIENT: HU briefly takes audio */
    ACAR_AUDIO_FOCUS_PROJECTED = 1,  /* GAIN: media projected to HU */
} acar_audio_focus_mode_e;

/* Audio Focus Type - which audio channel(s) to control */
typedef enum
{
    ACAR_AUDIO_FOCUS_TYPE_MEDIA = 0,      /* Media audio (music, video audio) */
    ACAR_AUDIO_FOCUS_TYPE_GUIDANCE = 1,   /* Guidance audio (navigation voice) */
    ACAR_AUDIO_FOCUS_TYPE_SYSTEM = 2,     /* System audio (notifications) */
    ACAR_AUDIO_FOCUS_TYPE_ALL = 3,        /* All audio channels */
} acar_audio_focus_type_e;

/* Steady-state media output ownership; sticky across re-projection. */
typedef enum
{
    ACAR_AUDIO_OUTPUT_HU = 0,             /* Media on HU via AA */
    ACAR_AUDIO_OUTPUT_MD = 1,             /* Media on MD via AA */
} acar_audio_output_e;

typedef enum
{
    ACAR_BYEBYE_REASON_USER_SELECTION = 1,
    ACAR_BYEBYE_REASON_DEVICE_SWITCH = 2,
    ACAR_BYEBYE_REASON_NOT_SUPPORTED = 3,
    ACAR_BYEBYE_REASON_NOT_CURRENTLY_SUPPORTED = 4,
    ACAR_BYEBYE_REASON_PROBE_SUPPORTED = 5,
} acar_byebye_reason_e;

typedef enum
{
    ACAR_DRIVER_POSITION_LEFT = 0,
    ACAR_DRIVER_POSITION_RIGHT,
    ACAR_DRIVER_POSITION_CENTER,
    ACAR_DRIVER_POSITION_UNKNOWN,
} acar_driver_postion_e;

typedef struct
{
    unsigned char netif_name[16];
    unsigned char bt_mac[6];                // For Wireless AA
    unsigned char wifi_ssid[64];            // For Wireless AA
    unsigned char wifi_passwd[64];          // For Wireless AA
    unsigned char wifi_bssid[18];           // For Wireless AA - BSSID (MAC address of AP)
    unsigned int wifi_ch;                   // For Wireless AA - WiFi channel
    acar_wifi_security_mode_e wifi_security_mode;   // For Wireless AA - Security mode
    acar_wifi_ap_type_e wifi_ap_type;       // For Wireless AA - AP type (static/dynamic)
    unsigned char wifi_ip_address[64];      // For Wireless AA - IP address of WiFi interface
    acar_video_resolution_e video_resolution;       // Video resolution enum
    acar_video_fps_e video_fps;             // Video frame rate enum
    acar_av_func_t av_func;
    acar_driver_postion_e driver_postion;
    acar_audio_output_e audio_output;
    int video_density;
} acar_args_t;

typedef int (*acar_bt_write_f)(const char *data, unsigned int length);
typedef int (*acar_evt_notifer)(acar_event_e evt, void *arg);

/* Security/Feature Flags */
int acar_sfaddr_set(unsigned int addr);
int acar_sfnand_set(unsigned int enable);

/* Common Lifecycle */
int acar_init(acar_evt_notifer notifier, unsigned int feature);
int acar_deinit(void);

/* Wired connection (USB) */
int acar_usb_aoap_status_get(void *libusb_handle);
int acar_usb_aoap_switch(void *libusb_handle);
int acar_usb_aoap_ep_get(void *libusb_handle, unsigned char *in_endpoint, unsigned char *out_endpoint);
int acar_usb_start(acar_args_t *config, void *libusb_handle, unsigned char in_ep, unsigned char out_ep);
int acar_usb_stop(void);

/* Wireless connection (Bluetooth/WiFi) */
int acar_bt_start(acar_bt_write_f write_func);
int acar_bt_stop(void);
int acar_bt_is_running(void);
int acar_bt_feed(unsigned char *data, unsigned int len);
int acar_bt_request_projection_start(void);

/* TCP connection (WiFi) */
int acar_tcp_start(acar_args_t *config);
int acar_tcp_stop(void);
int acar_wireless_projection_reconfigure(void);

/* Control API */
int acar_ctrl_nightmode_switch(int on);
int acar_ctrl_keyframe_fetch(void);

/* Video Focus Control API */
int acar_video_focus_request(acar_video_focus_mode_e mode);

/* Audio Focus Control API */
int acar_audio_focus_request(acar_audio_focus_mode_e mode, acar_audio_focus_type_e type);

/* Audio Output Route API
 * Sticky policy used by re-projection bootstrap.
 * PHONE: new session omits all AA audio sinks in ServiceDiscovery and does not
 * start audio sink services; GAIN* is answered with LOSS.
 * HU: normal media/guidance/system/telephony sinks.
 */
int acar_audio_output_set(acar_audio_output_e output);
int acar_audio_output_get(acar_audio_output_e *output);


/* ByeBye Control API */
/**
 * @brief Send ByeBye request to phone (HU initiated disconnection)
 *
 * This function sends a ByeBye request to the phone to gracefully disconnect.
 * After sending, the connection will be cleaned up automatically.
 *
 * @param reason acar_byebye_reason_e
 * @return 0 on success, negative on error
 */
int acar_send_byebye(acar_byebye_reason_e reason);

/**
 * @brief Update the display configuration used for the next AA session negotiation.
 *
 * This updates the cached video resolution/FPS in the global ACAR context. The
 * new values are picked up the next time a session is established and service
 * discovery is generated.
 *
 * @param resolution acar_video_resolution_e
 * @param fps acar_video_fps_e
 * @return 0 on success, negative on error
 */
int acar_update_video_config(acar_video_resolution_e resolution, acar_video_fps_e fps);

/* HID Input API */
int acar_hid_touch_send(int x, int y, int action);
int acar_hid_button_send(int code, int pressed, int longpress);

int acar_set_log_level(int level);
int acar_get_log_level(void);

#ifdef __cplusplus
}
#endif

#endif
