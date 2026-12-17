#ifndef __HCCAST_HCLINK_SERVICE_H__
#define __HCCAST_HCLINK_SERVICE_H__

#ifdef __cplusplus
extern "C" {
#endif

typedef enum
{
    HCCAST_HCLINK_EVT_MIRROR_START,                    // arg: null
    HCCAST_HCLINK_EVT_MIRROR_STOP,                     // arg: null
    HCCAST_HCLINK_EVT_PEER_CONNECTED,                  // arg: null
    HCCAST_HCLINK_EVT_PEER_DISCONNECTED,               // arg: null
    HCCAST_HCLINK_EVT_SCREEN_LOCK,                     // arg: null
    HCCAST_HCLINK_EVT_UPG_DOWNLOAD_COMPLETED,          // arg: null
    HCCAST_HCLINK_EVT_WIFI_P2P_CONNECTING,             // arg: null
    HCCAST_HCLINK_EVT_WIFI_P2P_CONNECTED,              // arg: null
    HCCAST_HCLINK_EVT_WIFI_P2P_DISCONNECT,             // arg: null
    HCCAST_HCLINK_EVT_WIFI_P2P_GOTIP,                  // arg: null
    HCCAST_HCLINK_EVT_INVALID_CERT,                    // arg: null
    HCCAST_HCLINK_EVT_UPG_DOWNLOAD_PROGRESS,           // arg: hccast_hclink_event_args_u.upg_progress
    HCCAST_HCLINK_EVT_SET_SCREEN_ROTATE,               // arg: hccast_hclink_event_args_u.screen_rotate
    HCCAST_HCLINK_EVT_SET_AUTO_ROTATE,                 // arg: hccast_hclink_event_args_u.auto_rotate
    HCCAST_HCLINK_EVT_SET_FULL_SCREEN,                 // arg: hccast_hclink_event_args_u.full_screen
    HCCAST_HCLINK_EVT_SET_DIS_ASPECT,                  // arg: hccast_hclink_event_args_u.screen_mode
    HCCAST_HCLINK_EVT_GET_ROTATION_INFO,               // arg: hccast_hclink_event_args_u.rotation
    HCCAST_HCLINK_EVT_GET_DEVIEW_INFO,                 // arg: hccast_hclink_event_args_u.deview
    HCCAST_HCLINK_EVT_GET_UPGRADE_BUF,                 // arg: hccast_hclink_event_args_u.upgrade_buf
    HCCAST_HCLINK_EVT_GET_WIFI_P2P_PARAM,              // arg: hccast_hclink_event_args_u.wifi_p2p_param
} hccast_hclink_event_e;

typedef enum
{
    HCCAST_HCLINK_RES_AUTO = 0,
    HCCAST_HCLINK_RES_1080P,
    HCCAST_HCLINK_RES_720P,
    HCCAST_HCLINK_RES_480P,
    HCCAST_HCLINK_RES_854X480,
    HCCAST_HCLINK_RES_960X540,
    HCCAST_HCLINK_RES_1024X768,
} hccast_hclink_res_e;

typedef enum
{
    HCCAST_HCLINK_VIDEO_FORMAT_H264 = 0,
    HCCAST_HCLINK_VIDEO_FORMAT_JPEG,
} hccast_hclink_video_format_e;

typedef enum
{
    HCCAST_HCLINK_MODE_AP = 0,
    HCCAST_HCLINK_MODE_P2P,
} hccast_hclink_mode_e;

typedef enum
{
    HCCAST_HCLINK_SCREEN_ROTATE_0 = 0,
    HCCAST_HCLINK_SCREEN_ROTATE_270,
    HCCAST_HCLINK_SCREEN_ROTATE_90,
    HCCAST_HCLINK_SCREEN_ROTATE_180,
} hccast_hclink_rotate_e;

typedef enum
{
    HCCAST_HCLINK_SCREEN_FLIP_NONE = 0,
    HCCAST_HCLINK_SCREEN_FLIP_LEFTRIGHT,
    HCCAST_HCLINK_SCREEN_FLIP_UPDOWN,
} hccast_hclink_flip_e;

typedef enum 
{
    HCCAST_HCLINK_VIDEO_PBP_OFF,
    HCCAST_HCLINK_VIDEO_PBP_2P_ON,              //!< Two pictures
    HCCAST_HCLINK_VIDEO_PBP_MULTI_SCREEN_ON,
} hccast_hclink_video_pbp_mode_e;

typedef enum 
{
    HCCAST_HCLINK_VIDEO_PBP_SCREEN_ALL,
    HCCAST_HCLINK_VIDEO_PBP_SCREEN_PRIMARY,
    HCCAST_HCLINK_VIDEO_PBP_SCREEN_SECONDARY,
} hccast_hclink_video_pbp_screen_e;

typedef enum
{
    HCCAST_HCLINK_VIDEO_DIS_TYPE_HD,
    HCCAST_HCLINK_VIDEO_DIS_TYPE_UHD,
} hccast_hclink_video_dis_type_e;

typedef enum
{
    HCCAST_HCLINK_VIDEO_DIS_LAYER_MAIN,
    HCCAST_HCLINK_VIDEO_DIS_LAYER_AUXP,
} hccast_hclink_video_dis_layer_e;

typedef struct
{
    hccast_hclink_video_pbp_mode_e video_pbp_mode;
    hccast_hclink_video_pbp_screen_e video_pbp_screen;
    hccast_hclink_video_dis_type_e video_dis_type;
    hccast_hclink_video_dis_layer_e video_dis_layer;
} hccast_hclink_video_config_t;

typedef struct
{
    unsigned int mode;  // 1 - Horizontal; 0 - Vertical
    unsigned int video_width;
    unsigned int video_height;
    unsigned int screen_width;
    unsigned int screen_height;
} hccast_hclink_screen_mode_t;

typedef struct
{
    hccast_hclink_rotate_e rotate_angle;
    hccast_hclink_flip_e flip_mode;
} hccast_hclink_rotate_info_t;

typedef struct
{
    unsigned short x;       //!< Horizontal start point.
    unsigned short y;       //!< Vertical start point.
    unsigned short w;       //!< Horizontal size.
    unsigned short h;       //!< Vertical size.
} hccast_hclink_rect_t;

typedef struct
{
    hccast_hclink_rect_t src_rect;
    hccast_hclink_rect_t dst_rect;
    int deview_en;
} hccast_hclink_deview_t;

typedef union
{
    unsigned int auto_rotate;
    unsigned int full_screen;
    unsigned int upg_progress;
    unsigned int wifi_direct_connect;
    unsigned int screen_lock;
    hccast_hclink_rotate_e screen_rotate;
    hccast_hclink_screen_mode_t screen_mode;

    struct
    {
        hccast_hclink_screen_mode_t screen_mode;
        hccast_hclink_rotate_info_t rotate_info;
    } rotation;

    struct
    {
        hccast_hclink_screen_mode_t screen_mode;
        hccast_hclink_deview_t deview_info;
    } deview;

    struct
    {
        int fw_len;
        char *buf;
    } upgrade_buf;

    struct
    {
        char p2p_ifname[64];
        char device_name[64];
        short listen_channel;
    } wifi_p2p_param;
} hccast_hclink_event_args_u;

typedef struct
{
    hccast_hclink_rotate_e screen_rotate;
    unsigned int screen_rotate_auto;
    unsigned int full_screen_en;
} hccast_hclink_param_t;

typedef struct
{
    char product_id[32];
    char fw_url[256];
    char apk_url[256];
    char ifname[32];
    char service_name[64];
    unsigned int fw_version;
    unsigned int video_format;    // hccast_hclink_video_format_e
    unsigned int mode;            // hccast_hclink_mode_e
    unsigned int ipv6_en;         // enable IPv6 listen
    unsigned int fps;
    unsigned int baudrate;
} hccast_hclink_args_t;

typedef int (*hccast_hclink_evt_notifer)(hccast_hclink_event_e evt, hccast_hclink_event_args_u *arg);

int hccast_hclink_service_init(hccast_hclink_evt_notifer notifier);
int hccast_hclink_service_start(hccast_hclink_args_t *config);
int hccast_hclink_service_stop();
int hccast_hclink_service_mc_restart(void);
int hccast_hclink_service_mc_stop(void);
int hccast_hclink_service_is_started(void);
int hccast_hclink_p2p_enable(void);
int hccast_hclink_p2p_disable(void);
int hccast_hclink_p2p_is_enable(void);
int hccast_hclink_stream_stop(void);
int hccast_hclink_param_set(hccast_hclink_param_t *param);
int hccast_hclink_param_get(hccast_hclink_param_t *param);
int hccast_hclink_resolution_set(hccast_hclink_res_e res);
int hccast_hclink_es_dump_start(char *folder);
int hccast_hclink_es_dump_stop();
int hccast_hclink_reset_video(void);
int hccast_hclink_video_config_set(hccast_hclink_video_config_t *video_config);

#ifdef __cplusplus
}
#endif

#endif
