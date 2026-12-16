#ifndef __HCCAST_MIRA_SERVICE_H__
#define __HCCAST_MIRA_SERVICE_H__

#define MIRA_NAME_LEN (64)

/**
 * @brief Enumeration of supported Miracast display resolutions.
 *
 * Defines various resolution options for Miracast screen mirroring.
 */
typedef enum
{
    HCCAST_MIRA_RES_720P30,     ///< 720p30
    HCCAST_MIRA_RES_1080P30,    ///< 1080p30
    HCCAST_MIRA_RES_480P60,     ///< 480p60
    HCCAST_MIRA_RES_VESA1400,   ///< VESA 1400x1050
    HCCAST_MIRA_RES_1080P60,    ///< 1080p60
    HCCAST_MIRA_RES_1080F30,    ///< 1080p30 force
    HCCAST_MIRA_RES_2160P30,    ///< 2160p30
} hccast_mira_res_e;

/**
 * @brief Enumeration of screen rotation types.
 *
 * Defines possible screen rotation angles for Miracast display.
 */
typedef enum
{
    HCCAST_MIRA_SCREEN_ROTATE_0,     ///< No rotation (0 degrees)
    HCCAST_MIRA_SCREEN_ROTATE_90,   ///< 90 degrees rotation
    HCCAST_MIRA_SCREEN_ROTATE_180,    ///< 180 degrees rotation
    HCCAST_MIRA_SCREEN_ROTATE_270,   ///< 270 degrees rotation
} hccast_mira_rotate_e;

typedef enum
{
    HCCAST_MIRA_SCREEN_FLIP_NONE = 0,
    HCCAST_MIRA_SCREEN_FLIP_LEFTRIGHT,
    HCCAST_MIRA_SCREEN_FLIP_UPDOWN,
} hccast_mira_flip_e;

typedef enum
{
    HCCAST_MIRA_VIDEO_PBP_OFF,
    HCCAST_MIRA_VIDEO_PBP_2P_ON,	//!< Two pictures
    HCCAST_MIRA_VIDEO_PBP_MULTI_SCREEN_ON,
} hccast_mira_video_pbp_mode_e;

typedef enum
{
    HCCAST_MIRA_VIDEO_PBP_SCREEN_ALL,
    HCCAST_MIRA_VIDEO_PBP_SCREEN_PRIMARY,
    HCCAST_MIRA_VIDEO_PBP_SCREEN_SECONDARY,
} hccast_mira_video_pbp_screen_e;

typedef enum
{
    HCCAST_MIRA_VIDEO_DIS_TYPE_HD,
    HCCAST_MIRA_VIDEO_DIS_TYPE_UHD,
}hccast_mira_video_dis_type_e;

typedef enum
{
    HCCAST_MIRA_VIDEO_DIS_LAYER_MAIN,
    HCCAST_MIRA_VIDEO_DIS_LAYER_AUXP,
} hccast_mira_video_dis_layer_e;

/**
 * @brief Enumeration of Miracast events and parameters.
 *
 * Defines various events and parameter types for Miracast service.
 */
typedef enum
{
    /* Parameters get */
    HCCAST_MIRA_GET_MIRROR_ROTATION_INFO,
    HCCAST_MIRA_GET_DEVIEW_INFO,

    /* Event notify or parameters set */
    HCCAST_MIRA_SSID_DONE = 100,
    HCCAST_MIRA_CONNECT,
    HCCAST_MIRA_CONNECTED,
    HCCAST_MIRA_START_DISP,
    HCCAST_MIRA_DISCONNECT,
    HCCAST_MIRA_STOP_DISP,
    HCCAST_MIRA_START_FIRST_FRAME_DISP,
    HCCAST_MIRA_RESET,
    HCCAST_MIRA_MIRROR_SCREEN_DETECT_NOTIFY,
    HCCAST_MIRA_GOT_IP,
    HCCAST_MIRA_UIBC_ENABLE,
    HCCAST_MIRA_UIBC_DISABLE,
} hccast_mira_event_e;

/**
 * @brief Enumeration of Miracast P2P connection states.
 *
 * Defines the various states of a Peer-to-Peer (P2P) connection.
 */
typedef enum
{
    HCCAST_MIRA_STATE_LISTEN = 1,        ///< Listening for connections
    HCCAST_MIRA_STATE_CONNECTING,        ///< Connecting to a device
    HCCAST_MIRA_STATE_CONNECT_FAILED,    ///< Connection attempt failed
    HCCAST_MIRA_STATE_CONNECT_SUCCESS,   ///< Connected and IP obtained
    HCCAST_MIRA_STATE_DISCONNECT,        ///< Disconnected
} hccast_mira_p2p_state_e;

typedef struct
{
    uint32_t  native;
    uint32_t  cea_resolution;
    uint32_t  vesa_resolution;
    uint32_t  hh_resolution;
    uint64_t  s3d_resolution;
} hccast_mira_res_t;

/**
 * @brief Callback function type for Miracast events.
 *
 * Function pointer type for handling various Miracast service events.
 *
 * @param event Event type from hccast_mira_event_e
 * @param in Input parameter
 * @param out Output parameter
 * @return Integer status code
 */
typedef int (*hccast_mira_event_callback)(hccast_mira_event_e event, void* in, void* out);

/**
 * @brief Rectangle structure for screen coordinates.
 *
 * Represents a rectangular area with position and size.
 */
typedef struct
{
    unsigned short x;       ///< Horizontal start point
    unsigned short y;       ///< Vertical start point
    unsigned short w;       ///< Horizontal size
    unsigned short h;       ///< Vertical size
} hccast_mira_rect_t;

typedef struct
{
    hccast_mira_video_pbp_mode_e video_pbp_mode;
    hccast_mira_video_pbp_screen_e video_pbp_screen;
    hccast_mira_video_dis_type_e video_dis_type;
    hccast_mira_video_dis_layer_e video_dis_layer;
} hccast_mira_video_config_t;

/**
 * @brief Picture size structure.
 *
 * Represents the dimensions of an image or display.
 */
typedef struct
{
    unsigned short w;       ///< Horizontal size
    unsigned short h;       ///< Vertical size
} hccast_mira_pic_t;

/**
 * @brief Rotation information structure.
 *
 * Contains rotation angle and flip mode.
 */
typedef struct
{
    hccast_mira_rotate_e rotate_angle;   ///< Rotation angle
    hccast_mira_flip_e flip_mode;      ///< Flip mode
} hccast_mira_rotation_t;

/**
 * @brief Preview information structure.
 *
 * Contains source and destination rectangles and preview enable flag.
 */
typedef struct
{
    hccast_mira_rect_t src_rect;     ///< Source rectangle
    hccast_mira_rect_t dst_rect;     ///< Destination rectangle
    int deview_en;                  ///< Preview enable flag
} hccast_mira_deview_t;

/**
 * @brief Enumeration of UIBC (User Interface/Back Channel) device categories.
 *
 * Defines the categories of UIBC devices.
 */
typedef enum
{
    HCCAST_MIRA_CAT_NONE    = 0,    ///< No category
    HCCAST_MIRA_CAT_GENERIC = 1,    ///< Generic device (bitmap 0)
    HCCAST_MIRA_CAT_HID     = 2,    ///< HID device (bitmap 1)
} hccast_mira_cat_t;

/**
 * @brief UIBC device information structure.
 *
 * Represents details of a UIBC (User Interface/Back Channel) device.
 */
typedef struct
{
    int valid;      ///< Device validity (0=not valid, 1=valid)
    int cat;        ///< Device category (0=Generic, 1=HIDC)
    int type;       ///< Device type (0=keyboard, 1=mouse, 2=SingleTouch, etc.)
    int path;       ///< Device connection path
} hccast_mira_dev_t;

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Initializes the Miracast service.
 *
 * Initializes the Miracast service with the provided event callback function.
 *
 * @param func Event callback function to handle Miracast events
 * @return 0 on successful initialization
 */
int hccast_mira_service_init(hccast_mira_event_callback func);

/**
 * @brief Uninitializes the Miracast service.
 *
 * Cleans up and releases resources used by the Miracast service.
 *
 * @return 0
 */
int hccast_mira_service_uninit(void);

/**
 * @brief Starts the Miracast service.
 *
 * Attempts to start the Miracast service if it is not already running.
 *
 * @return 0 on success, negative value on failure
 */
int hccast_mira_service_start(void);

/**
 * @brief Stops the Miracast service.
 *
 * Stops the currently running Miracast service.
 *
 * @return 0
 */
int hccast_mira_service_stop(void);

/**
 * @brief Disconnects the Miracast connection.
 *
 * Disconnects an active Miracast connection.
 *
 * @return 0
 */
int hccast_mira_service_disconnect(void);

/**
 * @brief Checks if the Miracast service is started.
 *
 * Determines whether the Miracast service is currently running.
 *
 * @return 1 if started, 0 if not started
 */
int hccast_mira_service_is_started(void);

/**
 * @brief Sets the default resolution for Miracast.
 *
 * Sets the display resolution for the Miracast service.
 *
 * @param res Resolution to set (from hccast_mira_res_e)
 * @return 0
 */
int hccast_mira_service_set_resolution(hccast_mira_res_e res);

/**
 * @brief Sets the log level for the Miracast service.
 *
 * This function wraps the call to the underlying Miracast log level setter,
 * allowing for a consistent interface within the HCCAST service layer.
 *
 * @param level The desired log level to set.
 *              This should be a value between (0 - 7), from LL_FATAL to LL_FLOOD.
 *
 * @return Returns the result of the call.
 */
int hccast_mira_service_set_log_level(int level);

/**
 * @brief Updates the WIFI P2P (Peer-to-Peer) state changed to Miracast.
 *
 * This function takes the current MiraCast P2P state as input and updates the
 * internal P2P status accordingly.
 *
 * @param state The current MiraCast P2P state to be updated.
 *              - HCCAST_P2P_STATE_LISTEN: Start listening for P2P connections.
 *              - HCCAST_P2P_STATE_CONNECT: Initiate P2P connection.
 *              - HCCAST_P2P_STATE_CONNECTED: P2P connection established.
 *              - HCCAST_P2P_STATE_DISCONNECT: Disconnect the P2P connection.
 *              - HCCAST_P2P_STATE_CONNECT_FAILED: P2P connection attempt failed.
 *
 * @return An integer representing the result of the status update.
 */
int hccast_mira_update_p2p_state(hccast_mira_p2p_state_e state);

/**
 * @brief Checks UIBC support.
 *
 * Determines if UIBC (User Interface/Back Channel) is supported.
 *
 * @param cat Pointer to store UIBC category information
 * @return 0 if unsupported, otherwise supported
 */
int hccast_mira_uibc_get_supported(hccast_mira_cat_t *cat);

/**
 * @brief Gets the UIBC port.
 *
 * Retrieves the port number used for UIBC communication.
 *
 * @return Port number
 */
int hccast_mira_uibc_get_port(void);

/**
 * @brief Adds a UIBC device.
 *
 * Adds a device to the UIBC system.
 *
 * @param dev Pointer to UIBC device information
 * @return Result of device addition
 */
int hccast_mira_uibc_add_device(hccast_mira_dev_t *dev);

/**
 * @brief Gets the UIBC disable status.
 *
 * Retrieves the current UIBC disable setting.
 *
 * @param en Pointer to store the disable status
 * @return 0 on success
 */
int hccast_mira_uibc_disable_get(int *en);

/**
 * @brief Sets the UIBC disable status.
 *
 * Enables or disables the UIBC feature.
 *
 * @param en Pointer to disable status
 * @return 0
 */
int hccast_mira_uibc_disable_set(int *en);

/**
 * @brief Checks if a device supports UIBC.
 *
 * Determines if a specific device supports UIBC.
 *
 * @param cat Device category
 * @param dev Device identifier
 * @return 1 if supported, 0 if not supported
 */
int hccast_mira_uibc_is_supported_device(int cat, int dev);

/**
 * @brief Gets the UIBC device category.
 *
 * Retrieves the category of a UIBC device.
 *
 * @param dev Device identifier
 * @return Device category or -1 if not found
 */
int hccast_mira_uibc_get_device_cat(int dev);

/**
 * @brief Set the ip to mira rtsp.
 *
 * Retrieves the category of a UIBC device.
 *
 * @param ip
 * @return Device category or -1 if not found
 */
int hccast_mira_set_ipaddr(uint32_t ip);

int hccast_mira_get_ipaddr(void);
/**
 * @brief Set the port to mira rtsp.
 *
 * Retrieves the category of a UIBC device.
 *
 * @param port
 * @return Device category or -1 if not found
 */
int hccast_mira_set_rtsp_port(uint16_t port);

/**
 * @brief Starts ES (Elementary Stream) dump for debugging.
 *
 * Initiates ES dump to the specified folder for debugging purposes.
 *
 * @param folder Path to the folder for ES dump
 * @return 0 on success
 */

int hccast_mira_video_config_set(hccast_mira_video_config_t *video_config);
int hccast_mira_quick_mode_set(int quick_mode);

int hccast_mira_continue_on_error_set(int v);

int hccast_mira_get_useragent(char *buf, int len);

int hccast_mira_service_get_resolution_bitmap(hccast_mira_res_t *res);
int hccast_mira_service_set_resolution_bitmap(hccast_mira_res_t *res);

int hccast_mira_idr_request(void);
int hccast_mira_audio_take(void);
int hccast_mira_audio_untake(void);
int hccast_mira_video_take(void);
int hccast_mira_video_untake(void);
int hccast_mira_av_take_reset(void);

int hccast_mira_es_dump_start(char *folder);

/**
 * @brief Stops ES (Elementary Stream) dump.
 *
 * Halts the ongoing ES dump process.
 *
 * @return 0
 */
int hccast_mira_es_dump_stop(void);

#ifdef __cplusplus
}
#endif

#endif /* __HCCAST_MIRACAST_SERVICE_H__ */
