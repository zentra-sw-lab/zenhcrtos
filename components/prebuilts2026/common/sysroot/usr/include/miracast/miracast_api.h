#ifndef _MIRACAST_API_H_
#define _MIRACAST_API_H_

#include <stdint.h>

typedef enum
{
    WFD_DEFAULT = 0,
    WFD_DISCONNECTED,                       //+
    WFD_DISCOVERY,                          //+
    WFD_TRIGGERING,                         //+
    WFD_SECURITY_CHECK,                     //+
    WFD_SECURITY_SUCCESSFUL,                //+
    WFD_SMOOTH_HANDOFF,
    WFD_CONNECTED,                          //+
    WFD_START_PLAYER,                       //+
    WFD_STOP_PLAYER,                        //+
    WFD_SCAN_START,                         //10

    WFD_START_TO_DISPLAY,                   //+
    WFD_SHUTDOWN,
    WFD_DHCP_ERROR,
    WFD_WIFI_LOAD,
    WFD_INIT_DONE,
    WFD_NO_WIFI,
    WFD_SET_SSID_DONE,
    WFD_DLNA_SUPPORT,
    WFD_MIRACAST_SUPPORT,
    WFD_HDCP_PORT, //report HDCP port

    WFD_WIFI_FREQUENCY24,
    WFD_WIFI_FREQUENCY5,
    WFD_EVENT_P2P_RECV_PROV_REQ,            // RECV_PROV_REQ
    WFD_EVENT_P2P_RECV_PROV_RSP,            //RT_P2P_RECV_PROV_RSP
    WFD_EVENT_P2P_RECV_GO_NEGO_REQ,         //RT_P2P_RECV_GO_NEGO_REQ
    WFD_EVENT_P2P_CONNECT_FAIL,             //RT_P2P_CONNECT_FAIL
    WFD_EVENT_WPS_COMPLETED,                // WPS_COMPLETED
    WFD_EVENT_P2P_CONNECTED,                // RT_P2P_AP_STA_CONNECTED
    WFD_EVENT_P2P_GET_IPADDR,               // GET_IPADDR
    WFD_EVENT_P2P_GET_IPADDR_DONE,          // GET_IPADDR

    WFD_EVENT_RTSP_PAUSE,
    WFD_EVENT_RTSP_PLAY,
    WFD_EVENT_P2P_DEV_PLUGOUT, //detect p2p plug-out
    WFD_EVENT_UIBC_ENABLE,
    WFD_EVENT_UIBC_DISABLE,
    WFD_EVENT_VIDEO_FORMATS_NEGOTIATED, // wfd_video_formats negotiated
} wfd_status_t;

typedef enum _E_P2P_STATE {
    P2P_STATE_NONE = 0,                     // P2P disable
    P2P_STATE_IDLE = 1,                     // P2P had enabled and do nothing
    P2P_STATE_LISTEN = 2,                   // In pure listen state
    P2P_STATE_SCAN = 3,                     // In scan phase
    P2P_STATE_FIND_PHASE_LISTEN = 4,        // In the listen state of find phase
    P2P_STATE_FIND_PHASE_SEARCH = 5,        // In the search state of find phase
    P2P_STATE_TX_PROVISION_DIS_REQ = 6,     // In P2P provisioning discovery
    P2P_STATE_RX_PROVISION_DIS_RSP = 7,
    P2P_STATE_RX_PROVISION_DIS_REQ = 8,
    P2P_STATE_GONEGO_ING = 9,               // Doing the group owner negoitation handshake
    P2P_STATE_GONEGO_OK = 10,               // finish the group negoitation handshake with success
    P2P_STATE_GONEGO_FAIL = 11,             // finish the group negoitation handshake with failure
    P2P_STATE_RECV_INVITE_REQ_MATCH = 12,   // receiving the P2P Inviation request and match with the profile.
    P2P_STATE_PROVISIONING_ING = 13,        // Doing the P2P WPS
    P2P_STATE_PROVISIONING_DONE = 14,       // Finish the P2P WPS
    P2P_STATE_TX_INVITE_REQ = 15,           // Transmit the P2P Invitation request
    P2P_STATE_RX_INVITE_RESP_OK = 16,       // Receiving the P2P Invitation response
    P2P_STATE_RECV_INVITE_REQ_DISMATCH = 17, //receiving the P2P Inviation request and dismatch with the profile.
    P2P_STATE_RECV_INVITE_REQ_GO = 18,      // receiving the P2P Inviation request and this wifi is GO.
    P2P_STATE_RECV_INVITE_REQ_JOIN = 19,    // receiving the P2P Inviation request to join an existing P2P Group.
    P2P_STATE_RX_INVITE_RESP_FAIL = 20,     // recveing the P2P Inviation response with failure
    P2P_STATE_RX_INFOR_NOREADY = 21,        // receiving p2p negoitation response with information is not available
    P2P_STATE_TX_INFOR_NOREADY = 22,        // sending p2p negoitation response with information is not available
    P2P_STATE_RECV_INVITE_CONNECT_FAIL = 23,
} E_P2P_STATE;

typedef enum
{
    WFD_720P30,
    WFD_720P60,
    WFD_1080P30,            // maximum to 1080P30
    WFD_1080P60,            // maximum to 1080P60
    WFD_480P60,
    WFD_1080F30,            // 30fps resolution only
    WFD_2160P30     = 0x90, // max 3840 x 2160
    WFD_2160P60,            // unsupported
    WFD_VESA_1400   = 0x100,
} wfd_resolution_t;

typedef struct wfd_video_resolution_t
{
	uint32_t  native;
	uint32_t  cea_resolution;
	uint32_t  vesa_resolution;
	uint32_t  hh_resolution;
	uint64_t  s3d_resolution;
} wfd_video_resolution_t;

// Video formats type enumeration
typedef enum
{
    WFD_VIDEO_FORMATS_V1 = 0,        // Miracast 1.0 (wfd_video_formats, wfd_3d_video_formats)
    WFD_VIDEO_FORMATS_V2 = 1,        // Miracast 2.0 (wfd2_video_formats)
} wfd_video_formats_type_t;

// WFD v1.x video formats info (wfd_video_formats, wfd_3d_video_formats)
typedef struct wfd_v1_video_formats_info_t
{
    uint8_t  native;            // Native video resolution (2*HEXDIG)
    uint8_t  supported;         // Video formats supported flag
    uint8_t  preferred_display_mode_supported; // Preferred display mode supported (2*HEXDIG)
    uint16_t num_profiles;      // Number of H.264 profiles
    uint16_t profile;           // H.264 profile (2*HEXDIG)
    uint16_t level;             // H.264 level (2*HEXDIG)
    uint64_t cea_support;       // CEA resolution support bitmap (32-bit)
    uint64_t vesa_support;      // VESA resolution support bitmap (32-bit)
    uint64_t hh_support;        // HH resolution support bitmap (32-bit)
    uint64_t s3d_support;       // S3D resolution support bitmap (wfd_3d_video_formats only)
    uint16_t max_hres;          // Max horizontal resolution (4*HEXDIG or "none")
    uint16_t max_vres;          // Max vertical resolution (4*HEXDIG or "none")
    char     video_formats_str[256]; // Original video formats string
} wfd_v1_video_formats_info_t;

// WFD v2.0 video formats info (wfd2_video_formats)
typedef struct wfd_v2_video_formats_info_t
{
    uint8_t  native;            // Native video resolution (2*HEXDIG)
    uint8_t  supported;         // Video formats supported flag
    uint16_t num_profiles;      // Number of video codec profiles
    uint16_t codec;             // Video codec type (H.264=0, H.265=1)
    uint16_t profile;           // Video codec profile (2*HEXDIG)
    uint16_t level;             // Video codec level (4*HEXDIG)
    uint64_t cea_support;       // CEA resolution support bitmap (48-bit)
    uint64_t vesa_support;      // VESA resolution support bitmap (48-bit)
    uint64_t hh_support;        // HH resolution support bitmap (48-bit)
    uint8_t  non_transcoding_support; // Non-transcoding mode support (0=not supported, 1=supported)
    char     video_formats_str[256]; // Original video formats string
} wfd_v2_video_formats_info_t;

// Video formats negotiated information
typedef struct wfd_video_formats_info_t
{
    wfd_video_formats_type_t formats_type; // Video formats protocol type

    // Union for format-specific data
    union
    {
        wfd_v1_video_formats_info_t v1; // WFD v1.x (wfd_video_formats, wfd_3d_video_formats)
        wfd_v2_video_formats_info_t v2; // WFD v2.0 (wfd2_video_formats)
    } data;
} wfd_video_formats_info_t;

typedef enum
{
    WFD_CMD_SET_AV_FUNC = 1,
    WFD_CMD_ENABLE_AAC,
    WFD_CMD_SET_DSC_FUNC,
    WFD_CMD_SET_MANAGE_FUNC,
    WFD_CMD_DISABLE_AUDIO,
    WFD_CMD_GET_RTP_ORDER_EN,
    WFD_CMD_SET_RTP_ORDER_EN,
    WFD_CMD_SET_DISABLE_UIBC,
    WFD_CMD_GET_DISABLE_UIBC,
    WFD_CMD_DISABLE_DFS,
    WFD_CMD_GET_BUF,
    WFD_CMD_SET_BUF,
    WFD_CMD_SET_RESOLUTION,     // wfd
    WFD_CMD_GET_RESOLUTION,     // wfd
    WFD_CMD_SET_RESOLUTION2,    // wfd2
    WFD_CMD_GET_RESOLUTION2,    // wfd2
    WFD_CMD_GET_HDCP_EN,        // hdcp
    WFD_CMD_SET_HDCP_EN,        // hdcp
    WFD_CMD_SET_IDR_REQ,        // idr request
} wfd_cmd_e;

typedef struct wfd_configuration
{
    char    edid_file[64];
    char    sta_interface_name[64];
    char    p2p_interface_name[64];
    char    rtp_port[16];
    char    hdcp2_port[16];
    char    wfd_is_go[16];
    char    p2p_go_intent[16];
    char    wps_config_method[16];
    char    listen_channel[16];
    char    operate_channel[16];
    char    ssid[64];
    char    psk[64];
    char    hdmi_dongle_mode[16];
} wfd_config_t;

#define UIBC_DEVICE_NUM_MAX     (8)

#define INPUT_CAT_GENERIC           (0x01 << 0)
#define INPUT_CAT_HIDC              (0x01 << 1)

typedef struct uibc_device
{
    int valid;      // 0=not valid, 1=valid
    int cat;        // 0=Generic, 1=HIDC
    int type;       // reference Specification Table 24. 0=keyboard, 1=mouse, 2=SingleTouch, 3=MultiTouch, 4=Joystick 5=Camera, 6=Gesture, 7=RemoteControl
    int path;       // Generic dont need, HID reference Specification Table 23, 0=interface, 1=USB, 2=BT, 3=Zigbee, 4=WI-FI, 5=No-SP
} uibc_device_t;

typedef struct
{
    unsigned char  ucSupported;
    unsigned short usSupportedGENDev;
    unsigned short usSupportedHIDDev;
    unsigned short usPort;
    unsigned short usCountOfCapPairs;
    uibc_device_t  uibc_devices[UIBC_DEVICE_NUM_MAX];
} uibc_capability_t;

typedef struct
{
    int (*_video_open)(void);
    void (*_video_close)(void);
    int (*_video_feed)(unsigned char *data, unsigned int len,
                       unsigned int pts, int last_slice,
                       unsigned int width, unsigned int height);
    int (*_audio_open)(int codec_tag);
    void (*_audio_close)(void);
    int (*_audio_feed)(int type, unsigned char *buf, int length, unsigned int pts);
    void (*_av_state)(char *s);
    void (*_av_reset)(void);
} miracast_av_func_t;

typedef struct
{
	void* (*dsc_aes_ctr_open)(int mmap_size);
	void* (*dsc_aes_cbc_open)(int mmap_size);
	void (*dsc_ctx_destroy)(void*ctx);
	int (*dsc_aes_decrypt)(void* ctx, unsigned char *key, unsigned char* iv, unsigned char *input, unsigned char *output, int size);
	int (*dsc_aes_encrypt)(void* ctx, unsigned char *key, unsigned char* iv, unsigned char *input, unsigned char *output, int size);
} miracast_dsc_func_t;

typedef struct
{
    unsigned short v_frame;
    unsigned short a_frame;
    unsigned short vts;
    unsigned short seq_miss;
    unsigned int v_size;
    unsigned int a_size;
}miracast_av_stat_t;

// audio codec
#ifndef CODEC_ID_AAC
#define CODEC_ID_AAC 0x15002
#endif
#ifndef CODEC_ID_PCM_S16BE
#define CODEC_ID_PCM_S16BE 0x10001
#endif

typedef unsigned int (*wfd_fn)(void);
typedef int (*wfd_sock_fn)(void);
typedef unsigned int (*wfd_fn_event)(const wfd_status_t event, const void* data);

typedef struct _wfd_manage_func_t {
    wfd_fn _p2p_device_init;
    wfd_fn _p2p_device_set_enable;
    wfd_fn _p2p_device_get_enable;
    wfd_fn _p2p_device_get_ip;
    wfd_fn _p2p_device_get_rtsp_port;
    wfd_sock_fn _p2p_device_take_rtsp_sock;
    wfd_fn_event _p2p_device_event;
} wfd_manage_func_t;

/**
 * It start the miracast module function
 *
 *
 * @return The return value 0: success; -1: failed.
 */
int miracast_start(void);

/**
 * It stops the Miracast session
 *
 * @return The return value 0: success; -1: failed.
 */
int miracast_stop(void);

/**
 * It's a function reg a av player callback
 *
 * @param cmd WFD_CMD_SET_AV_FUNC WFD_CMD_ENABLE_AAC
 * @param para1 the pointer to the para
 * @param para2
 */
void miracast_ioctl(wfd_cmd_e cmd, unsigned long para1, unsigned long para2);

int miracast_update_keyset(void* data);
void miracast_disconnect(void);
int miracast_is_player_started(void);
void miracast_enable_p2p(int stat, int channel);

void miracast_set_resolution(wfd_resolution_t res);

wfd_resolution_t miracast_get_resolution(void);

void miracast_update_p2p_status(E_P2P_STATE status);

/**
 * It returns the miracast version.
 *
 * @return The version string of miracast
 */
char* miracast_get_version(void);

/**
 *  set miracast log leve
 *
 * @param level, default: LL_NOTICE.
 */
int miracast_set_log_level(int level);

int miracast_get_log_level(void);

void miracast_player_show_state(void);

int miracast_uibc_get_supported(void);
int miracast_uibc_get_port(void);
int miracast_uibc_add_device(uibc_device_t *dev);
int miracast_uibc_get_device(uibc_capability_t *caps);
int miracast_uibc_is_supported_device(int cat, int dev_type);
int miracast_get_av_stat(miracast_av_stat_t *stat);
int miracast_set_edid(unsigned char *edid, int edid_len);
int miracast_get_edid(unsigned char *edid, int edid_len);
int miracast_get_useragent(char *useragent, int size);
#endif
