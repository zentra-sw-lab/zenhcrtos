#ifndef __ICAR_API_H__
#define __ICAR_API_H__

#ifdef __cplusplus
extern "C" {
#endif

#define ICAR_FEATURE_WIRED          (1 << 1)
#define ICAR_FEATURE_WIRELESS       (1 << 2)

typedef enum
{
    ICAR_EVT_INVALID_CERT_WIRED = 1,
    ICAR_EVT_INVALID_CERT_WIRELESS,
    ICAR_EVT_IDENT_FAIL,
    ICAR_EVT_AUTH_FAIL,
    ICAR_EVT_AUTH_PASS,
    ICAR_EVT_CONNECT_FAIL,
    ICAR_EVT_CONNECT_PASS,
    ICAR_EVT_MIRROR_START,
    ICAR_EVT_MIRROR_STOP,
    ICAR_EVT_DEVICE_ADD,
    ICAR_EVT_DEVICE_REMOVE,
    ICAR_EVT_PLAY_MODE_STATE_CHANGED,
    ICAR_EVT_BACK_TO_HOME,
    ICAR_EVT_DISABLE_BLUETOOTH,
    ICAR_EVT_TIME_UPDATE,
} icar_event_e;

typedef enum
{
    ICAR_PLAY_OWNERSHIP_NA = 0,
    ICAR_PLAY_OWNERSHIP_PHONE,
    ICAR_PLAY_OWNERSHIP_CAR,
} icar_play_ownership_e;

typedef enum
{
    ICAR_SPEECH_MODE_NA = 0,
    ICAR_SPEECH_MODE_NONE,
    ICAR_SPEECH_MODE_SPEAKING,
    ICAR_SPEECH_MODE_RECOGNIZING,
} icar_speech_mode_e;

typedef enum
{
    ICAR_CTRL_CONSTRAINT_NOTAPPLICABLE,
    ICAR_CTRL_CONSTRAINT_ANYTIME,
    ICAR_CTRL_CONSTRAINT_USER_INITIATED,
    ICAR_CTRL_CONSTRAINT_NEVER,
} icar_ctrl_constraint_e;

typedef enum
{
    ICAR_HID_MEDIA_PLAY,
    ICAR_HID_MEDIA_PAUSE,
    ICAR_HID_MEDIA_NEXT_TRACK,
    ICAR_HID_MEDIA_PREV_TRACK,
} icar_hid_media_e;

typedef enum
{
    ICAR_HID_TELEPHONY_HOOK_SWICH,
    ICAR_HID_TELEPHONY_DROP,
} icar_hid_telephony_e;

typedef struct
{
    int (*_video_open)(int id);
    int (*_video_close)(int id);
    int (*_video_feed)(int id, unsigned char *data, unsigned int len,
                       unsigned int pts, int last_slice,
                       unsigned int width, unsigned int height);
    int (*_audio_open)(int id, int sample_rate, int channel, int bitdepth, int period_size);
    int (*_audio_close)(int id);
    int (*_audio_feed)(int id);
    int (*_audio_delay_get)(int id);
    int (*_audio_record_open)(int sample_rate, int channel, int bitdepth, int period_size);
    int (*_audio_record_close)();
    int (*_audio_record_data)(unsigned char *output_buf, int output_buf_len);
} icar_av_func_t;

typedef struct
{
    int (*_aac_dec_init)(void **handle, void *extradata, int extradata_size);
    int (*_aac_dec_deinit)(void *handle);
    int (*_aac_dec_buf)(void *handle, void *input, int input_len, void *output, int output_len);
    int (*_opus_dec_init)(void **handle, int sample_rate, int channels);
    int (*_opus_dec_deinit)(void *handle);
    int (*_opus_dec_buf)(void *handle, void *input, int input_len, void *output, int output_len);
    int (*_opus_enc_init)(void **handle, int sample_rate, int channels);
    int (*_opus_enc_deinit)(void *handle);
    int (*_opus_enc_buf)(void *handle, void *input, int input_len, void *output, int output_len);
} icar_dec_func_t;

typedef struct
{
    int (*_cp_dev_open)(char *dev);
    int (*_cp_dev_close)(int fd);
    int (*_cp_dev_info_get)(int fd, char *buf, int read_size);
    int (*_cp_certificate_get)(int fd, char **cert_data, int *cert_size);
    int (*_cp_signature_get)(int fd, char *challenge_data, int challenge_len, char **sign_data, int *sign_size);
} icar_cp_func_t;

typedef struct
{
    int (*_keychain_read)(unsigned char **data, unsigned int *len);
    int (*_keychain_write)(unsigned char *data, unsigned int len);
} icar_keychain_func_t;

typedef struct
{
    const unsigned char *cert_data;
    unsigned int cert_len;
    const unsigned char *key_data;
    unsigned int key_len;
    unsigned int flag;                   // 0: plain cert_data/key_data, 1: encrypted
} icar_auth_inside_t;

typedef struct
{
    icar_play_ownership_e ownership;
    icar_speech_mode_e mode;
} icar_speech_state_t;

typedef struct
{
    icar_play_ownership_e screen;
    icar_play_ownership_e audio;
    icar_play_ownership_e phone_call;
    icar_speech_state_t speech;
    icar_play_ownership_e navigation;
} icar_play_mode_state_t;

typedef struct
{
    icar_ctrl_constraint_e screen;
    icar_ctrl_constraint_e audio;
    icar_speech_mode_e speech;
    bool phone_call_state;
    bool navigating_state;
} icar_initial_modes_t;

typedef struct
{
    int oem_icon_visible;
    char oem_icon_path[64]; //120x120png.
    char oem_icon_label[32];
} icar_oem_icon_t;

typedef struct
{
    bool is_dst;
    int time_zone_offset_sec;
    unsigned long long utc_time;
} icar_time_t;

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
    icar_initial_modes_t modes;
    icar_oem_icon_t oem_icon;
    icar_av_func_t av_func;
    icar_dec_func_t dec_func;
    icar_cp_func_t cp_func;
    icar_keychain_func_t keychain_func;
    icar_auth_inside_t auth_inside;
} icar_args_t;

typedef int (*icar_iap_write_f)(const char *data, unsigned int length);
typedef int (*icar_evt_notifer)(icar_event_e evt, void *arg);

// Common
int icar_sfaddr_set(unsigned int addr);
int icar_sfnand_set(unsigned int enable);
int icar_init(icar_evt_notifer notifier, unsigned int feature);
int icar_deinit();

// Wired-CP
int icar_usb_start(icar_args_t *config, void *libusb_dev, void *libusb_handle);
int icar_usb_stop();
int icar_usb_reconnect(icar_args_t *config);

// Wireless-CP
int icar_bt_start(icar_args_t *config, icar_iap_write_f write_func);
int icar_bt_stop();
int icar_bt_feed(unsigned char *data, unsigned int len);
int icar_bt_reconnect(icar_args_t *config);

// iAP2 service only
int icar_iap_start(icar_args_t *config, icar_iap_write_f write_func);
int icar_iap_stop(void);

// CP control API
int icar_ctrl_nightmode_switch(int on);
int icar_ctrl_keyframe_fetch(void);
int icar_ctrl_screen_take(icar_ctrl_constraint_e type);
int icar_ctrl_screen_untake(void);
int icar_ctrl_audio_take(icar_ctrl_constraint_e type);
int icar_ctrl_audio_untake(void);
int icar_ctrl_phone_call_change(int on_phone);
int icar_ctrl_speech_mode_change(icar_speech_mode_e speech_mode);

// CP HID API
int icar_hid_multi_touch_send(int press, unsigned short x, unsigned short y, int press1, unsigned short x1, unsigned short y1);
int icar_hid_telephony_send(int press, icar_hid_telephony_e type);
int icar_hid_media_button_send(int press, icar_hid_media_e type);

#ifdef __cplusplus
}
#endif

#endif
