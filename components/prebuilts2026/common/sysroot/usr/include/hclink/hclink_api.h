#ifndef __HCLINK_API_H__
#define __HCLINK_API_H__

typedef enum
{
    HCLINK_EVT_INVALID_CERT = 1,
    HCLINK_EVT_MIRROR_START,
    HCLINK_EVT_MIRROR_STOP,
    HCLINK_EVT_PEER_CONNECTED,
    HCLINK_EVT_PEER_DISCONNECTED,
    HCLINK_EVT_SCREEN_LOCK,
    HCLINK_EVT_SET_SCREEN_ROTATE,
    HCLINK_EVT_SET_AUTO_ROTATE,
    HCLINK_EVT_SET_FULL_SCREEN,
    HCLINK_EVT_SET_SCREEN_MODE,
    HCLINK_EVT_GET_UPGRADE_BUF,
    HCLINK_EVT_UPG_DOWNLOAD_PROGRESS,
    HCLINK_EVT_GET_UPGRADE_DATA,
} hclink_event_e;

typedef enum
{
    HCLINK_MIRROR_RES_AUTO = 0,
    HCLINK_MIRROR_RES_1080P,
    HCLINK_MIRROR_RES_720P,
    HCLINK_MIRROR_RES_480P,
    HCLINK_MIRROR_RES_854X480,
    HCLINK_MIRROR_RES_960X540,
    HCLINK_MIRROR_RES_1024X768,
} hclink_mirror_res_e;

typedef enum
{
    HCLINK_VIDEO_FORMAT_H264 = 0,
    HCLINK_VIDEO_FORMAT_JPEG,
} hclink_video_format_e;

typedef enum
{
    HCLINK_MODE_AP = 0,
    HCLINK_MODE_P2P
} hclink_mode_e;

typedef struct
{
    unsigned char *buf;
    unsigned int len;
} hclink_upg_buf_t;

typedef struct
{
    int (*_video_open)(int format);
    void (*_video_close)();
    int (*_video_feed)(unsigned char *data, unsigned int len,
                       unsigned long long pts, int last_slice,
                       unsigned int width, unsigned int height);
    int (*_audio_open)();
    void (*_audio_close)();
    int (*_audio_feed)(unsigned char *buf, int length, unsigned long long pts);
} hclink_av_func_t;

typedef struct
{
    unsigned int resolution;
    unsigned int support_audio;
    unsigned int sw_version;
    char product_id[32];
    char fw_url[256];
    char ifname[32];
    char service_name[64];
    unsigned int screen_rotate;
    unsigned int auto_rotate;
    unsigned int full_screen;
    unsigned int video_format;    // hclink_video_format_e
    unsigned int mode;            // hclink_mode_e
    unsigned int ipv6_en;         // enable IPv6 listen socket
    unsigned int fps;
    unsigned int baudrate;
    hclink_av_func_t av_func;
} hclink_args_t;

typedef struct
{
    unsigned int mode;  // 0 - Vertical; 1 - Horizontal
    unsigned int video_width;
    unsigned int video_height;
    unsigned int screen_width;
    unsigned int screen_height;
} hclink_screen_mode_t;

typedef struct
{
    unsigned int screen_rotate;
    unsigned int auto_rotate;
    unsigned int full_screen;
} hclink_setting_t;

typedef int (*hclink_evt_notifer)(hclink_event_e evt, void *arg);

int hclink_init(hclink_evt_notifer notifier);
int hclink_start(hclink_args_t *args);
int hclink_stop(void);
int hclink_mc_restart(void);
int hclink_disconnect(void);
int hclink_setting_change(hclink_setting_t *setting);
int hclink_video_format_set(hclink_video_format_e fmt);
int hclink_sfaddr_set(unsigned int addr);
int hclink_sfnand_set(unsigned int enable);

#endif
