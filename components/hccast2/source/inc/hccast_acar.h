#ifndef __HCCAST_ACAR_H__
#define __HCCAST_ACAR_H__

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum
{
    HCCAST_ACAR_EVT_INVALID_CERT_WIRED  = 1,        // arg: null
    HCCAST_ACAR_EVT_INVALID_CERT_WIRELESS,          // arg: null
    HCCAST_ACAR_EVT_USB_DEVICE_ADD,                 // arg: null
    HCCAST_ACAR_EVT_USB_DEVICE_REMOVE,              // arg: null
    HCCAST_ACAR_EVT_USB_CONNECT_FAIL,               // arg: null
    HCCAST_ACAR_EVT_BT_RFCOMM_ERROR,                // arg: null
    HCCAST_ACAR_EVT_WPP_START_SENT,                 // arg: null
    HCCAST_ACAR_EVT_WPP_START_ACCEPTED,             // arg: null
    HCCAST_ACAR_EVT_WPP_WIFI_CONNECTED,             // arg: null
    HCCAST_ACAR_EVT_REPROJECT_TCP_CANDIDATE,        // arg: null
    HCCAST_ACAR_EVT_REPROJECT_SESSION_ESTABLISHING, // arg: null
    HCCAST_ACAR_EVT_REPROJECT_SESSION_ESTABLISHED,  // arg: null
    HCCAST_ACAR_EVT_RECONFIGURE_FAILED,             // arg: acar_reconfigure_error_e (intptr_t)
    HCCAST_ACAR_EVT_WPP_FAILED,                     // arg: null
    HCCAST_ACAR_EVT_TCP_CONNECT_FAIL,               // arg: null
    HCCAST_ACAR_EVT_TCP_DISCONNECT,                 // arg: null
    HCCAST_ACAR_EVT_USB_SESSION_START,              // arg: null
    HCCAST_ACAR_EVT_TCP_SESSION_START,              // arg: hccast_acar_event_args_u.client_ip
    HCCAST_ACAR_EVT_MIRROR_START,                   // arg: null
    HCCAST_ACAR_EVT_MIRROR_STOP,                    // arg: null
    HCCAST_ACAR_EVT_BACK_TO_HOME_MENU,              // arg: null
    HCCAST_ACAR_EVT_PLAY_MODE_STATE_CHANGED,        // arg: hccast_acar_event_args_u.play_mode_state
    HCCAST_ACAR_EVT_GET_ROTATION_INFO,              // arg: hccast_acar_event_args_u.rotation
    HCCAST_ACAR_EVT_TIME_UPDATE,                    // arg: hccast_acar_event_args_u.time_info
    HCCAST_ACAR_EVT_START_FIRST_FRAME_DISP,         // arg: null
} hccast_acar_event_e;

typedef enum
{
    HCCAST_ACAR_SCREEN_FLIP_NONE    = 0,
    HCCAST_ACAR_SCREEN_FLIP_LEFTRIGHT,
    HCCAST_ACAR_SCREEN_FLIP_UPDOWN,
} hccast_acar_flip_e;

typedef enum
{
    HCCAST_ACAR_SCREEN_ROTATE_0,
    HCCAST_ACAR_SCREEN_ROTATE_270,
    HCCAST_ACAR_SCREEN_ROTATE_90,
    HCCAST_ACAR_SCREEN_ROTATE_180,
} hccast_acar_rotate_e;

typedef enum
{
    HCCAST_ACAR_FEATURE_WIRELESS_ONLY   = 1,
    HCCAST_ACAR_FEATURE_WIRED_ONLY,
    HCCAST_ACAR_FEATURE_WIRELESS_AND_WIRED,
} hccast_acar_feature_e;

/* Video Resolution (aligned with AA protocol) */
typedef enum
{
    HCCAST_ACAR_VIDEO_RES_800x480   = 1,    /**< WVGA landscape */
    HCCAST_ACAR_VIDEO_RES_1280x720  = 2,    /**< 720p landscape (default) */
    HCCAST_ACAR_VIDEO_RES_1920x1080 = 3,    /**< 1080p landscape */
    HCCAST_ACAR_VIDEO_RES_2560x1440 = 4,    /**< 2K landscape */
    HCCAST_ACAR_VIDEO_RES_3840x2160 = 5,    /**< 4K landscape */
    HCCAST_ACAR_VIDEO_RES_720x1280 = 6,     /**< 720p portrait */
    HCCAST_ACAR_VIDEO_RES_1080x1920 = 7,    /**< 1080p portrait */
    HCCAST_ACAR_VIDEO_RES_1440x2560 = 8,    /**< 2K portrait */
    HCCAST_ACAR_VIDEO_RES_2160x3840 = 9,    /**< 4K portrait */
} hccast_acar_video_res_e;

/* Video Frame Rate */
typedef enum
{
    HCCAST_ACAR_VIDEO_FPS_30    = 30,       /**< 30 frames per second */
    HCCAST_ACAR_VIDEO_FPS_60    = 60,       /**< 60 frames per second */
} hccast_acar_video_fps_e;

/* Video Frame Rate */
typedef enum
{
    HCCAST_ACAR_VIDEO_FOCUS_NATIV = 0,
    HCCAST_ACAR_VIDEO_FOCUS_PROJECTED,
} hccast_acar_video_focus_mode_e;

/* Audio Focus Mode */
typedef enum
{
    HCCAST_ACAR_AUDIO_FOCUS_NATIVE = 0,     /* LOSS_TRANSIENT: HU briefly takes audio */
    HCCAST_ACAR_AUDIO_FOCUS_PROJECTED = 1,  /* GAIN: media projected to HU */
} hccast_acar_audio_focus_mode_e;

/* Audio Focus Type - which audio channel(s) to control */
typedef enum
{
    HCCAST_ACAR_AUDIO_FOCUS_TYPE_MEDIA = 0,      /* Media audio (music, video audio) */
    HCCAST_ACAR_AUDIO_FOCUS_TYPE_GUIDANCE = 1,   /* Guidance audio (navigation voice) */
    HCCAST_ACAR_AUDIO_FOCUS_TYPE_SYSTEM = 2,     /* System audio (notifications) */
    HCCAST_ACAR_AUDIO_FOCUS_TYPE_ALL = 3,        /* All audio channels */
} hccast_acar_audio_focus_type_e;

/* Steady-state media output ownership; sticky across re-projection. */
typedef enum
{
    HCCAST_ACAR_AUDIO_OUTPUT_HU = 0,             /* Media on HU via AA */
    HCCAST_ACAR_AUDIO_OUTPUT_MD = 1,             /* Media on MD via AA */
} hccast_acar_audio_output_e;

typedef enum
{
    HCCAST_ACAR_BYEBYE_REASON_USER_SELECTION = 1,
    HCCAST_ACAR_BYEBYE_REASON_DEVICE_SWITCH = 2,
    HCCAST_ACAR_BYEBYE_REASON_NOT_SUPPORTED = 3,
    HCCAST_ACAR_BYEBYE_REASON_NOT_CURRENTLY_SUPPORTED = 4,
    HCCAST_ACAR_BYEBYE_REASON_PROBE_SUPPORTED = 5,
} hccast_acar_byebye_reason_e;

typedef enum
{
    HCCAST_ACAR_DRIVER_POSITION_LEFT = 0,
    HCCAST_ACAR_DRIVER_POSITION_RIGHT,
    HCCAST_ACAR_DRIVER_POSITION_CENTER,
    HCCAST_ACAR_DRIVER_POSITION_UNKNOWN,
} hccast_acar_driver_postion_e;

typedef struct
{
    bool is_dst;
    int time_zone_offset_sec;
    unsigned long long utc_time;
} hccast_acar_time_t;

typedef struct
{
    unsigned char netif_name[16];           // For Wireless AA
    unsigned char bt_mac[6];                // For Wireless AA
    unsigned char wifi_ssid[64];            // For Wireless AA
    unsigned char wifi_passwd[64];          // For Wireless AA
    unsigned char wifi_bssid[18];           // For Wireless AA - BSSID (MAC address of AP)
    unsigned int wifi_ch;                   // For Wireless AA
    unsigned char wifi_ip_address[64];      // For Wireless AA - IP address of WiFi interface
    hccast_acar_video_res_e video_resolution;
    hccast_acar_video_fps_e video_fps;
    hccast_acar_driver_postion_e driver_postion;
    int video_density;
} hccast_acar_args_t;

typedef union
{
    struct
    {
        int video_src_w;
        int video_src_h;
        hccast_acar_rotate_e rotate_angle;
        hccast_acar_flip_e flip_mode;
    } rotation;
    hccast_acar_time_t time_info;
    struct
    {
        char ip[16];                                // MD IPv4 from TCP accept
    } client_ip;
} hccast_acar_event_args_u;

// Callback interface definition
typedef int (*hccast_acar_bt_write_f)(const char *data, unsigned int length);
typedef int (*hccast_acar_evt_notifer)(hccast_acar_event_e evt, hccast_acar_event_args_u *arg);

// ACar API: common
int hccast_acar_init(hccast_acar_evt_notifer notifier, hccast_acar_feature_e feature);
int hccast_acar_deinit();

// ACar API: wired connect
int hccast_acar_usb_start(hccast_acar_args_t *config);
int hccast_acar_usb_stop();

// ACar API: wireless connect
int hccast_acar_bt_start(hccast_acar_args_t *config, hccast_acar_bt_write_f write_func);
int hccast_acar_bt_stop();
int hccast_acar_bt_is_started(void);
int hccast_acar_wireless_session_active(void);
int hccast_acar_wireless_connect(hccast_acar_args_t *config, hccast_acar_bt_write_f write_func);
int hccast_acar_bt_feed(unsigned char *data, unsigned int len);

int hccast_acar_projected_stop();

/*
 * Car-side (HU) button codes for Android Auto.
 * Values MUST stay 1:1 with libhcar-aa aa_button_code_t (the value is passed
 * through verbatim to the input service, which maps it to an Android keycode).
 */
typedef enum
{
    HCCAST_ACAR_KEY_NONE = 0,
    HCCAST_ACAR_KEY_PLAY_PAUSE = 1,     /* AA_BUTTON_PLAY_PAUSE, KEYCODE_MEDIA_PLAY_PAUSE (85) */
    HCCAST_ACAR_KEY_MEDIA_STOP = 2,     /* AA_BUTTON_MEDIA_STOP, KEYCODE_MEDIA_STOP (86) */
    HCCAST_ACAR_KEY_MEDIA_FAST_FORWARD = 3, /* AA_BUTTON_MEDIA_FAST_FORWARD, KEYCODE_MEDIA_FAST_FORWARD (90) */
    HCCAST_ACAR_KEY_PREV = 4,           /* AA_BUTTON_PREV,       KEYCODE_MEDIA_PREVIOUS (88) */
    HCCAST_ACAR_KEY_NEXT = 5,           /* AA_BUTTON_NEXT,       KEYCODE_MEDIA_NEXT (87) */
    HCCAST_ACAR_KEY_VOLUME_UP = 6,      /* AA_BUTTON_VOLUME_UP,  KEYCODE_VOLUME_UP (24) */
    HCCAST_ACAR_KEY_VOLUME_DOWN = 7,    /* AA_BUTTON_VOLUME_DOWN, KEYCODE_VOLUME_DOWN (25) */
    HCCAST_ACAR_KEY_HOME = 8,           /* AA_BUTTON_HOME,       KEYCODE_HOME (3) */
    HCCAST_ACAR_KEY_PHONE = 9,          /* AA_BUTTON_PHONE,      KEYCODE_CALL (5) */
    HCCAST_ACAR_KEY_CALL_END = 10,       /* AA_BUTTON_CALL_END,   KEYCODE_ENDCALL (6) */
    HCCAST_ACAR_KEY_UP = 11,            /* AA_BUTTON_UP,         KEYCODE_DPAD_UP (19) */
    HCCAST_ACAR_KEY_DOWN = 12,          /* AA_BUTTON_DOWN,       KEYCODE_DPAD_DOWN (20) */
    HCCAST_ACAR_KEY_LEFT = 13,          /* AA_BUTTON_LEFT,       KEYCODE_DPAD_LEFT (21) */
    HCCAST_ACAR_KEY_RIGHT = 14,         /* AA_BUTTON_RIGHT,      KEYCODE_DPAD_RIGHT (22) */
    HCCAST_ACAR_KEY_ENTER = 15,         /* AA_BUTTON_ENTER,      KEYCODE_DPAD_CENTER (23) */
    HCCAST_ACAR_KEY_BACK = 16,          /* AA_BUTTON_BACK,       KEYCODE_BACK (4) */
    HCCAST_ACAR_KEY_SEARCH = 17,        /* AA_BUTTON_SEARCH,     KEYCODE_SEARCH (84) */
    HCCAST_ACAR_KEY_MEDIA = 18,         /* AA_BUTTON_MEDIA,       AA KEYCODE_MEDIA (65537) */
    HCCAST_ACAR_KEY_NAVIGATION = 19,    /* AA_BUTTON_NAVIGATION,  AA KEYCODE_NAVIGATION (65538) */
    HCCAST_ACAR_KEY_RADIO = 20,         /* AA_BUTTON_RADIO,       AA KEYCODE_RADIO (65539) */
    HCCAST_ACAR_KEY_TEL = 21,           /* AA_BUTTON_TEL,         AA KEYCODE_TEL (65540) */
    HCCAST_ACAR_KEY_MAX = 21,           /* keep range check working */
} hccast_acar_key_e;

// ACar API: function control
int hccast_acar_hid_touch_send(unsigned short x, unsigned short y, int type);
int hccast_acar_hid_button_send(hccast_acar_key_e key, bool pressed); /* short press; equals _ex(..., false) */
int hccast_acar_hid_button_send_ex(hccast_acar_key_e key, bool pressed, bool longpress);

hccast_acar_video_focus_mode_e hccast_acar_avplayer_take_video_get(void);
int hccast_acar_avplayer_take_video_set(hccast_acar_video_focus_mode_e mode);
int hccast_acar_video_focus_request(hccast_acar_video_focus_mode_e mode);

/* Audio Focus Control API */
int hccast_acar_audio_focus_request(hccast_acar_audio_focus_mode_e mode, hccast_acar_audio_focus_type_e type);

/* Audio Output Route API (sticky policy for re-projection bootstrap) */
int hccast_acar_audio_output_set(hccast_acar_audio_output_e output);
int hccast_acar_audio_output_get(hccast_acar_audio_output_e *output);

int hccast_acar_send_byebye(hccast_acar_byebye_reason_e reason);
int hccast_acar_update_display_config(hccast_acar_args_t *config);
int hccast_acar_wireless_projection_reconfigure(void);
int hccast_acar_bt_request_projection_start(void);

// debug
int hccast_acar_log_set(int level);
int hccast_acar_log_get(void);

#endif
