#ifndef __HCCAST_DIAL_SERVICE_H__
#define __HCCAST_DIAL_SERVICE_H__

#include <stdint.h>

#define DIAL_DEVICE_STR_LEN     (64)
#define DIAL_SERVICE_NAME_LEN   (64)

/**
 * @brief DIAL service event types
 */
typedef enum
{
    HCCAST_DIAL_NONE = 0,

    // Connection events
    HCCAST_DIAL_CONN_CONNECTING = 0x10,
    HCCAST_DIAL_CONN_CONNECTED,
    HCCAST_DIAL_CONN_CONNECTED_FAILED,
    HCCAST_DIAL_CONN_DISCONNECTED,
    HCCAST_DIAL_CONN_DISCONNECTED_ALL,

    // Authorize events
    HCCAST_DIAL_CTRL_INVALID_CERT = 0x100,

    // User operation events
    HCCAST_DIAL_USER_OP = 0x200,
    HCCAST_DIAL_USER_ADD_VIDEO,
    HCCAST_DIAL_USER_DEL_VIDEO,
    HCCAST_DIAL_USER_ADD_PLAYLIST,
    HCCAST_DIAL_USER_DEL_PLAYLIST,

    HCCAST_DIAL_MAX = 0xFFFFFFFF,
} hccast_dial_event_e;

/**
 * @brief DIAL playback status
 */
typedef enum
{
    HCCAST_DIAL_STATUS_PLAYING = 1,
    HCCAST_DIAL_STATUS_PAUSED,
    HCCAST_DIAL_STATUS_LOADING,
    HCCAST_DIAL_STATUS_STOPPED,
} hccast_dial_state_e;

/**
 * @brief Video quality levels
 */
typedef enum
{
    HCCAST_DIAL_VIDEO_240P = 1,
    HCCAST_DIAL_VIDEO_360P,
    HCCAST_DIAL_VIDEO_480P,
    HCCAST_DIAL_VIDEO_720P,
    HCCAST_DIAL_VIDEO_1080P,
} hccast_dial_video_quality_e;

/**
 * @brief DIAL device connection information
 */
typedef struct _dial_device_st_
{
    char device_name[DIAL_DEVICE_STR_LEN];    ///< Name of the connected device
    char device_id[DIAL_DEVICE_STR_LEN];      ///< Unique identifier of the device
    char *userAvatarUri;                      ///< User's avatar URI (optional)
    char *userName;                           ///< User's name (optional)
    unsigned int res[4];                      ///< Reserved for future use
} hccast_dial_device_conn_st;

/**
 * @brief Media output callback interface
 */
struct dial_output
{
    // Initialization and deinitialization
    int (*init)(void);
    void (*deinit)(void);

    // URI and playback control
    void (*set_uri)(const char *uri, void* meta_info, const void *meta);
    void (*set_next_uri)(const char *uri, const char *meta);
    int (*play)(void*);
    int (*stop)(void);
    int (*pause)(void);
    int (*loop)(void);
    int (*seek)(uint64_t position_nanos);

    // Media information retrieval
    int (*get_position)(uint64_t *duration, uint64_t *pos);

    // Volume and mute control
    int (*get_volume)(int *);
    int (*set_volume)(int);
    int (*get_mute)(int *);
    int (*set_mute)(int);

    // Playback status
    int (*get_status)(hccast_dial_state_e *);
};

/**
 * @brief DIAL service configuration parameters
 */
typedef struct
{
    char svcname[DIAL_SERVICE_NAME_LEN];      ///< UPnP/DLNA server name (required)
    int quality;                                    ///< Video quality (optional)
    int log_level;                                  ///< Log level (optional)
    struct dial_output output;                     ///< Media output callbacks (required)
} hccast_dial_param_t;

/**
 * @brief DIAL event callback function type
 * @param event Event type from hccast_dial_event_e
 * @param in Input parameter (context-dependent)
 * @param out Output parameter (context-dependent)
 * @return Status of event handling
 */
typedef int (*hccast_dial_event_callback)(hccast_dial_event_e event, void *in, void *out);

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Initialize DIAL service with event callback
 * @param func Event callback function
 * @return 0 on success, negative on failure
 */
int hccast_dial_service_init(hccast_dial_event_callback func);

/**
 * @brief Uninitialize DIAL service
 * @return 0 on success, negative on failure
 */
int hccast_dial_service_uninit(void);

/**
 * @brief Set DIAL service parameters
 * @param param Configuration parameters
 * @return 0 on success, negative on failure
 * @note This function must be called before hccast_dial_service_start()
 */
int hccast_dial_service_set_param(const hccast_dial_param_t *param);

/**
 * @brief Start DIAL service
 * @return 0 on success, negative on failure
 */
int hccast_dial_service_start(void);

/**
 * @brief Stop DIAL service
 * @return 0 on success, negative on failure
 */
int hccast_dial_service_stop(void);

/**
 * @brief Check if DIAL service is started
 * @return 1 if started, 0 if not started
 */
int hccast_dial_service_is_started(void);

/**
 * @brief Set video quality for DIAL service
 * @param quality Video quality level
 * @return 0 on success, negative on failure
 */
int hccast_dial_set_video_quality(hccast_dial_video_quality_e quality);

/**
 * @brief Set log level for DIAL service
 * @param level Log level
 * @return 0 on success, negative on failure
 */
int hccast_dial_set_log_level(unsigned char level);

#ifdef __cplusplus
}
#endif

#endif /* __HCCAST_DIAL_SERVICE_H__ */