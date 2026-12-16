#ifndef __HCP2P_API_H__
#define __HCP2P_API_H__

typedef enum
{
    HCP2P_EVT_MIRROR_START = 1,
    HCP2P_EVT_MIRROR_STOP,
    HCP2P_EVT_STREAM_DONE,
    HCP2P_EVT_SCREEN_LOCK,
    HCP2P_EVT_SET_SCREEN_ROTATE,
    HCP2P_EVT_SET_AUTO_ROTATE,
    HCP2P_EVT_SET_FULL_SCREEN,
    HCP2P_EVT_SET_SCREEN_MODE,
    HCP2P_EVT_GET_UPGRADE_BUF,
    HCP2P_EVT_UPG_DOWNLOAD_PROGRESS,
    HCP2P_EVT_GET_UPGRADE_DATA,
} hcp2p_event_e;

typedef enum
{
    HCP2P_MIRROR_RESAUTO = 0,
    HCP2P_MIRROR_1080P60,
    HCP2P_MIRROR_720P60,
    HCP2P_MIRROR_480P60,
} hcp2p_mirror_mode_e;

typedef struct
{
    unsigned char *buf;
    unsigned int len;
} hcp2p_upg_buf_t;

typedef struct
{
    int (*_video_open)();
    void (*_video_close)();
    int (*_video_feed)(unsigned char *data, unsigned int len,
                       unsigned long long pts, int last_slice,
                       unsigned int width, unsigned int height);
    int (*_audio_open)();
    void (*_audio_close)();
    int (*_audio_feed)(unsigned char *buf, int length, unsigned long long pts);
} hcp2p_av_func_t;

typedef struct
{
    unsigned int resolution;
    unsigned int tvsys;
    unsigned int support_audio;
    unsigned int sw_version;
    char product_id[32];
    char fw_url[256];
    unsigned int screen_rotate;
    unsigned int auto_rotate;
    unsigned int full_screen;
    unsigned int connect_ip;
    hcp2p_av_func_t av_func;
} hcp2p_args_t;

typedef struct
{
    unsigned int mode;  // 0 - Vertical; 1 - Horizontal
    unsigned int video_width;
    unsigned int video_height;
    unsigned int screen_width;
    unsigned int screen_height;
} hcp2p_screen_mode_t;

typedef struct
{
    unsigned int screen_rotate;
    unsigned int auto_rotate;
    unsigned int full_screen;
} hcp2p_setting_t;

typedef int (*hcp2p_evt_notifer)(hcp2p_event_e evt, void *arg);

int hcp2p_init(hcp2p_evt_notifer notifier);
int hcp2p_start(hcp2p_args_t *args);
int hcp2p_stop(void);
int hcp2p_setting_change(hcp2p_setting_t *setting);

#endif
