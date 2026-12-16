#ifndef __HCCAST_AIR_SERVICE_H__
#define __HCCAST_AIR_SERVICE_H__

#define HCCAST_AIR_PIN_LEN (5)
#define HCCAST_AIR_IFNAME_LEN (32)
#define HCCAST_AIR_SERVICE_NAME_LEN (32)
#define HCCAST_AIR_COUNTRY_CODE_LEN (5)

typedef enum
{
    /* parameters get */
    HCCAST_AIR_GET_MIRROR_ROTATION_INFO = 1,
    HCCAST_AIR_GET_DEVIEW_INFO,
    HCCAST_AIR_GET_AUDIO_VOL,

    /* event notify or parameters set */
    HCCAST_AIR_MIRROR_START = 100,
    HCCAST_AIR_MIRROR_STOP,
    HCCAST_AIR_AUDIO_START,
    HCCAST_AIR_AUDIO_STOP,
    HCCAST_AIR_INVALID_CERT,
    HCCAST_AIR_BAD_NETWORK,
    HCCAST_AIR_FAKE_LIB,
    HCCAST_AIR_SET_AUDIO_VOL,
    HCCAST_AIR_PHONE_MODEL,
    HCCAST_AIR_PHONE_CONNECT,
    HCCAST_AIR_PHONE_DISCONNECT,
    HCCAST_AIR_P2P_INVALID_CERT,
    HCCAST_AIR_MIRROR_SCREEN_DETECT_NOTIFY,	
    HCCAST_AIR_HID_INVALID_CERT,
    HCCAST_AIR_PIN_AUTH_START,
    HCCAST_AIR_PIN_AUTH_FAIL,
    HCCAST_AIR_PIN_AUTH_SUCCESS,
    HCCAST_AIR_HIDM_INVALID_CERT,
    HCCAST_AIR_DEVICE_ID,
} hccast_air_event_e;

typedef enum
{
    HCCAST_AIR_MODE_MIRROR_ONLY,
    HCCAST_AIR_MODE_MIRROR_STREAM,
} hccast_air_mode_e;

typedef enum
{
    HCCAST_AIR_MP_STATUS_STOP,
    HCCAST_AIR_MP_STATUS_PLAYING,
    HCCAST_AIR_MP_STATUS_PAUSED,
    HCCAST_AIR_MP_STATUS_BUFFERING,
}hccast_air_mp_status_e;

typedef enum
{
    HCCAST_AIR_MP_M3U_VIDEO = 0,
    HCCAST_AIR_MP_M3U_AUDIO,
    HCCAST_AIR_MP_M3U_MAX,
}hccast_air_mp_m3u_media_e;

typedef enum
{
    HCCAST_AIR_MP_URI_SINGLE,
    HCCAST_AIR_MP_URI_M3U,
} hccast_air_mp_uri_type_e;

typedef enum
{
    HCCAST_AIR_SCREEN_ROTATE_0,
    HCCAST_AIR_SCREEN_ROTATE_270,
    HCCAST_AIR_SCREEN_ROTATE_90,
    HCCAST_AIR_SCREEN_ROTATE_180,
} hccast_air_rotate_e;

typedef enum
{
    HCCAST_AIR_SCREEN_FLIP_NONE = 0,
    HCCAST_AIR_SCREEN_FLIP_LEFTRIGHT,
    HCCAST_AIR_SCREEN_FLIP_UPDOWN,
} hccast_air_flip_e;

typedef enum 
{
    HCCAST_AIR_VIDEO_PBP_OFF,
    HCCAST_AIR_VIDEO_PBP_2P_ON,	//!< Two pictures
    HCCAST_AIR_VIDEO_PBP_MULTI_SCREEN_ON,
} hccast_air_video_pbp_mode_e;

typedef enum 
{
    HCCAST_AIR_VIDEO_PBP_SCREEN_ALL,
    HCCAST_AIR_VIDEO_PBP_SCREEN_PRIMARY,
    HCCAST_AIR_VIDEO_PBP_SCREEN_SECONDARY,
} hccast_air_video_pbp_screen_e;

typedef enum
{
    HCCAST_AIR_VIDEO_DIS_TYPE_HD,
    HCCAST_AIR_VIDEO_DIS_TYPE_UHD,
}hccast_air_video_dis_type_e;

typedef enum
{
    HCCAST_AIR_VIDEO_DIS_LAYER_MAIN,
    HCCAST_AIR_VIDEO_DIS_LAYER_AUXP,
} hccast_air_video_dis_layer_e;

typedef struct
{
    hccast_air_video_pbp_mode_e video_pbp_mode;
    hccast_air_video_pbp_screen_e video_pbp_screen;
    hccast_air_video_dis_type_e video_dis_type;
    hccast_air_video_dis_layer_e video_dis_layer;
} hccast_air_video_config_t;

typedef struct
{
    int src_w;
    int src_h;
    hccast_air_rotate_e rotate_angle;
    hccast_air_flip_e flip_mode;
} hccast_air_rotation_t;

typedef struct
{
    unsigned short x;
    unsigned short y;
    unsigned short w;
    unsigned short h;
} hccast_air_rect_t;

typedef struct
{
    hccast_air_rect_t src_rect;
    hccast_air_rect_t dst_rect;
    int deview_en;
} hccast_air_deview_t;

typedef struct
{
    int size;
    char *m3u_data;
    hccast_air_mp_m3u_media_e media_type;
}hccast_air_mp_m3u_t;

typedef struct
{
    char *uri;
    hccast_air_mp_uri_type_e uri_type;
    hccast_air_mp_m3u_t m3u_info[HCCAST_AIR_MP_M3U_MAX];
} hccast_air_mp_uri_t;

typedef struct
{
    int (*mp_uri_set)(hccast_air_mp_uri_t *uri_info);
    int (*mp_play)(void);
    int (*mp_pause)(void);
    int (*mp_seek)(unsigned int position_ms);
    int (*mp_stop)(void);
    int (*mp_status_get)(hccast_air_mp_status_e *status);
    int (*mp_position_get)(unsigned int *position_ms);
    int (*mp_duration_get)(unsigned int *duration_ms);
    int (*mp_volume_get)(int *volume);
    int (*mp_volume_set)(int volume);
    int (*mp_m3u_info_update)(hccast_air_mp_m3u_t *m3u_info);
} hccast_air_mp_func_t;

typedef struct
{
    char ifname[HCCAST_AIR_IFNAME_LEN];
    char service_name[HCCAST_AIR_SERVICE_NAME_LEN];
    hccast_air_mode_e aircast_mode;
    hccast_air_mp_func_t *mp_func;
}hccast_air_param_t;

typedef int (*hccast_air_event_callback) (hccast_air_event_e event_type, void *param1, void *param2);

#ifdef __cplusplus
extern "C" {
#endif

int hccast_air_service_init(hccast_air_event_callback aircast_cb);
int hccast_air_param_set(hccast_air_param_t *param);
int hccast_air_service_start(void);
int hccast_air_service_stop(void);
int hccast_air_service_is_started(void);
int hccast_air_p2p_start(char *if_name, int ch, char *pin);
int hccast_air_p2p_stop(void);
int hccast_air_connect_state_get(void);
int hccast_air_audio_state_get(void);
int hccast_air_stop_playing(void);
int hccast_air_set_resolution(unsigned int width, unsigned int height, unsigned int fps);
int hccast_air_p2p_channel_set(int channel);
int hccast_air_preemption_set(int enable);
int hccast_air_h265_enable_set(int enable);
int hccast_air_mirror_mode_set(hccast_air_mode_e mode);
int hccast_air_p2p_pin_set(char *pin, int pk_random);
int hccast_air_mp_status_update(hccast_air_mp_status_e status);
int hccast_air_quick_mode_set(int quick_mode);
int hccast_air_video_config_set(hccast_air_video_config_t *video_config);
int hccast_air_hid_service_init(void);
int hccast_air_hidm_service_init(void);
int hccast_air_sfaddr_set(unsigned int addr);
int hccast_air_sftype_set(unsigned int type);
int hccast_air_p2p_country_code_get(char *ifname, char *code_str, int en_bc_req);
int hccast_air_idr_request(void);
int hccast_air_audio_take(void);
int hccast_air_audio_untake(void);
int hccast_air_video_take(void);
int hccast_air_video_untake(void);

// For debug use.
int hccast_air_es_dump_start(char *folder);
int hccast_air_es_dump_stop(void);

#ifdef __cplusplus
}
#endif

#endif
