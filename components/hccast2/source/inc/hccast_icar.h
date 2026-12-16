#ifndef __HCCAST_ICAR_H__
#define __HCCAST_ICAR_H__

#ifdef __cplusplus
extern "C" {
#endif

typedef enum
{
    HCCAST_ICAR_EVT_INVALID_CERT_WIRED = 1,         // arg: null
    HCCAST_ICAR_EVT_INVALID_CERT_WIRELESS,          // arg: null
    HCCAST_ICAR_EVT_IDENT_FAIL,                     // arg: null
    HCCAST_ICAR_EVT_AUTH_FAIL,                      // arg: null
    HCCAST_ICAR_EVT_AUTH_PASS,                      // arg: null
    HCCAST_ICAR_EVT_CONNECT_FAIL,                   // arg: null
    HCCAST_ICAR_EVT_CONNECT_PASS,                   // arg: null
    HCCAST_ICAR_EVT_MIRROR_START,                   // arg: null
    HCCAST_ICAR_EVT_MIRROR_STOP,                    // arg: null
    HCCAST_ICAR_EVT_USB_DEVICE_ADD,                 // arg: null
    HCCAST_ICAR_EVT_USB_DEVICE_REMOVE,              // arg: null
    HCCAST_ICAR_EVT_BACK_TO_HOME_MENU,              // arg: null
    HCCAST_ICAR_EVT_DISABLE_BLUETOOTH,              // arg: null
    HCCAST_ICAR_EVT_PHONE_CALL_START,               // arg: null
    HCCAST_ICAR_EVT_FIRST_FRAME_SHOWED,             // arg: null
    HCCAST_ICAR_EVT_PLAY_MODE_STATE_CHANGED,        // arg: hccast_icar_event_args_u.play_mode_state
    HCCAST_ICAR_EVT_KEYCHAIN_READ,                  // arg: hccast_icar_event_args_u.keychain
    HCCAST_ICAR_EVT_KEYCHAIN_WRITE,                 // arg: hccast_icar_event_args_u.keychain
    HCCAST_ICAR_EVT_GET_ROTATION_INFO,              // arg: hccast_icar_event_args_u.rotation
    HCCAST_ICAR_EVT_TIME_UPDATE,                    // arg: hccast_icar_event_args_u.time_info
} hccast_icar_event_e;

typedef enum
{
    HCCAST_ICAR_SCREEN_FLIP_NONE = 0,
    HCCAST_ICAR_SCREEN_FLIP_LEFTRIGHT,
    HCCAST_ICAR_SCREEN_FLIP_UPDOWN,
} hccast_icar_flip_e;

typedef enum
{
    HCCAST_ICAR_SCREEN_ROTATE_0,
    HCCAST_ICAR_SCREEN_ROTATE_270,
    HCCAST_ICAR_SCREEN_ROTATE_90,
    HCCAST_ICAR_SCREEN_ROTATE_180,
} hccast_icar_rotate_e;

typedef enum
{
    HCCAST_ICAR_FEATURE_WIRELESS_ONLY = 1,
    HCCAST_ICAR_FEATURE_WIRED_ONLY,
    HCCAST_ICAR_FEATURE_WIRELESS_AND_WIRED,
} hccast_icar_feature_e;

typedef enum
{
    HCCAST_ICAR_PLAY_OWNERSHIP_NA = 0,
    HCCAST_ICAR_PLAY_OWNERSHIP_PHONE,
    HCCAST_ICAR_PLAY_OWNERSHIP_CAR,
} hccast_icar_play_ownership_e;

typedef enum
{
    HCCAST_ICAR_SPEECH_MODE_NA = 0,
    HCCAST_ICAR_SPEECH_MODE_NONE,
    HCCAST_ICAR_SPEECH_MODE_SPEAKING,
    HCCAST_ICAR_SPEECH_MODE_RECOGNIZING,
} hccast_icar_speech_mode_e;

typedef enum
{
    HCCAST_ICAR_HID_MEDIA_PLAY,
    HCCAST_ICAR_HID_MEDIA_PAUSE,
    HCCAST_ICAR_HID_MEDIA_NEXT_TRACK,
    HCCAST_ICAR_HID_MEDIA_PREV_TRACK,
} hccast_icar_hid_media_e;

typedef enum
{
    HCCAST_ICAR_HID_TELEPHONY_HOOK_SWICH,
    HCCAST_ICAR_HID_TELEPHONY_DROP,
} hccast_icar_hid_telephony_e;

typedef enum
{
    HCCAST_ICAR_CTRL_CONSTRAINT_NOTAPPLICABLE,
    HCCAST_ICAR_CTRL_CONSTRAINT_ANYTIME,
    HCCAST_ICAR_CTRL_CONSTRAINT_USER_INITIATED,
    HCCAST_ICAR_CTRL_CONSTRAINT_NEVER,
} hccast_icar_ctrl_constraint_e;

typedef struct
{
    hccast_icar_play_ownership_e ownership;
    hccast_icar_speech_mode_e mode;
} hccast_icar_speech_state_t;

typedef struct
{
    hccast_icar_play_ownership_e screen;
    hccast_icar_play_ownership_e audio;
    hccast_icar_play_ownership_e phone_call;
    hccast_icar_speech_state_t speech;
    hccast_icar_play_ownership_e navigation;
} hccast_icar_play_mode_state_t;

typedef struct
{
    hccast_icar_ctrl_constraint_e screen;
    hccast_icar_ctrl_constraint_e audio;
    hccast_icar_speech_mode_e speech;
    bool phone_call_state;
    bool navigating_state;
} hccast_icar_initial_modes_t;

typedef struct
{
    int oem_icon_visible;
    char oem_icon_path[64]; //120x120png.
    char oem_icon_label[32];
} hccast_icar_oem_icon_t;

typedef struct
{
    bool is_dst;
    int time_zone_offset_sec;
    unsigned long long utc_time;
} hccast_icar_time_t;

typedef struct
{
    int (*_cp_dev_open)(char *dev);
    int (*_cp_dev_close)(int fd);
    int (*_cp_dev_info_get)(int fd, char *buf, int read_size);
    int (*_cp_certificate_get)(int fd, char **cert_data, int *cert_size);
    int (*_cp_signature_get)(int fd, char *challenge_data, int challenge_len, char **sign_data, int *sign_size);
} hccast_icar_cp_func_t;

typedef struct
{
    const unsigned char *cert_data;
    unsigned int cert_len;
    const unsigned char *key_data;
    unsigned int key_len;
    unsigned int flag;                   // 0: plain cert_data/key_data, 1: encrypted
} hccast_icar_auth_inside_t;

typedef struct
{
    unsigned char icar_ssid[64];
    unsigned char auth_i2c_dev[64];
    unsigned char netif_name[16];
    unsigned char bt_mac[6];
    unsigned char wifi_ssid[64];        // For Wireless CP
    unsigned char wifi_passwd[64];      // For Wireless CP
    unsigned int wifi_ch;               // For Wireless CP
    unsigned int width_pixel;
    unsigned int height_pixel;
    unsigned int max_fps;
    unsigned int right_hand_drive;         // 0: left-hand drive, 1: right-hand drive
    unsigned int disable_audio;
    hccast_icar_initial_modes_t modes;
    hccast_icar_oem_icon_t oem_icon;
    hccast_icar_cp_func_t cp_func;
    hccast_icar_auth_inside_t auth_inside;
} hccast_icar_args_t;

typedef union
{
    struct
    {
        unsigned char *data;
        unsigned int len;
    } keychain;

    struct
    {
        int video_src_w;
        int video_src_h;
        hccast_icar_rotate_e rotate_angle;
        hccast_icar_flip_e flip_mode;
    } rotation;

    hccast_icar_play_mode_state_t play_mode_state;
    hccast_icar_time_t time_info;

    struct
    {
        unsigned char mac[6];
    } client_mac;

} hccast_icar_event_args_u;

// Callback interface definition
typedef int (*hccast_icar_bt_write_f)(const char *data, unsigned int length);
typedef int (*hccast_icar_evt_notifer)(hccast_icar_event_e evt, hccast_icar_event_args_u *arg);

// ICar API: common
int hccast_icar_init(hccast_icar_evt_notifer notifier, hccast_icar_feature_e feature);
int hccast_icar_deinit();
int hccast_icar_resolution_set(int width, int height, int fps);
int hccast_icar_right_hand_drive_set(unsigned int enable);
int hccast_icar_video_disable_clear(void);

// ICar API: wired connect
int hccast_icar_usb_start(hccast_icar_args_t *config);
int hccast_icar_usb_stop();
int hccast_icar_usb_reconnect(hccast_icar_args_t *config);

// ICar API: wireless connect
int hccast_icar_bt_start(hccast_icar_args_t *config, hccast_icar_bt_write_f write_func);
int hccast_icar_bt_stop();
int hccast_icar_bt_feed(unsigned char *data, unsigned int len);
int hccast_icar_bt_reconnect(hccast_icar_args_t *config);
int hccast_icar_iap_start(hccast_icar_args_t *config, hccast_icar_bt_write_f write_func);
int hccast_icar_iap_stop(void);

// ICar API: function control
int hccast_icar_ctrl_nightmode_switch(int on);
int hccast_icar_ctrl_screen_take(hccast_icar_ctrl_constraint_e type);
int hccast_icar_ctrl_screen_untake(void);
int hccast_icar_ctrl_audio_take(hccast_icar_ctrl_constraint_e type);
int hccast_icar_ctrl_audio_untake(void);
int hccast_icar_ctrl_phone_call_change(int on_the_phone);
int hccast_icar_ctrl_speech_mode_change(hccast_icar_speech_mode_e mode);
int hccast_icar_hid_multi_touch_send(int press, unsigned short x, unsigned short y, int press1, unsigned short x1, unsigned short y1);
int hccast_icar_hid_media_button_send(int press, hccast_icar_hid_media_e type);
int hccast_icar_hid_telephony_send(int press, hccast_icar_hid_telephony_e type);

#ifdef __cplusplus
}
#endif

#endif

