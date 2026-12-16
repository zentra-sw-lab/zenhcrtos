#ifndef __HCCAST_DLNA_SERVICE_H__
#define __HCCAST_DLNA_SERVICE_H__

#include <stdint.h>

#define DLNA_SERVICE_NAME_LEN   (64)
#define DLNA_IFNAME_LEN         (64)
#define DLNA_UPNP_PORT          (49595)
#define DLNA_BIND_IFNAME        ("wlan0")

//  dlna_api.h playback_medium_e
#define HCCAST_PLAYBACK_MEDIUM_NONE         0
#define HCCAST_PLAYBACK_MEDIUM_THIRD_DLNA   1
#define HCCAST_PLAYBACK_MEDIUM_DIAL         2
#define HCCAST_PLAYBACK_MEDIUM_QPLAY        3
#define HCCAST_PLAYBACK_MEDIUM_AIRCAST      4

/**
 * @brief DLNA playback status
 */
typedef enum
{
    HCCAST_DLNA_STATUS_STOPPED = 0,
    HCCAST_DLNA_STATUS_PLAYING = 1,
    HCCAST_DLNA_STATUS_PAUSED = 2,
    HCCAST_DLNA_STATUS_ERROR = 3,
    HCCAST_DLNA_STATUS_BUFFERING = 64,
    HCCAST_DLNA_STATUS_INVALID = -1
} hccast_dlna_state_e;

/**
 * @brief DLNA service event types
 */
typedef enum
{
    HCCAST_DLNA_NONE = 0,
    HCCAST_DLNA_INVALID_CERT,
    // Add more event types as needed
    HCCAST_DLNA_MAX = 0xFFFFFFFF
} hccast_dlna_event_e;

/**
 * @brief Media output callback interface for DLNA
 */
struct dlna_output
{
    const char *shortname;
    const char *description;

    // Initialization and deinitialization
    int (*init)(void);
    void (*deinit)(void);

    // URI and playback control
    void (*set_uri)(const char *uri, void* meta_info, const char *meta);
    void (*set_next_uri)(const char *uri, const char *meta);
    int (*play)(void*);
    int (*play_next)(void);
    int (*stop)(void);
    int (*pause)(void);
    int (*loop)(void);
    int (*seek)(uint64_t position_nanos);
    int (*seek_nr)(char *track_nr);

    // Media information retrieval
    int (*get_position)(uint64_t *duration, uint64_t *pos);

    // Volume and mute control
    int (*get_volume)(int *);
    int (*set_volume)(int);
    int (*get_mute)(int *);
    int (*set_mute)(int);

    // Playback status
    int (*get_status)(int *);
};

/**
 * @brief QPlay output callback interface
 */
struct output_qplay_t
{
    const char *shortname;
    const char *description;

    int (*init)(void);
    int (*deinit)(void);
    int (*set_network)(const char *ssid, const char *key, const char *auth_algo, const char *cipher_algo);
    int (*auth)(const char *seed, char **code, char **mid, char **did);
    int (*insert_tracks)(const char *queue_id, const char *starting_index, const char *track_metadata);
    int (*remove_tracks)(const char *queue_id, const char *starting_index, const char *number_of_tracks);
    int (*remove_all_tracks)(const char *queue_id);
    int (*get_tracks_info)(const char *starting_index, const char *number_of_tracks, char **tracks_info);
    int (*set_tracks_info)(const char *queue_id, const char *starting_index, const char *next_index, const char *track_metadata);
    int (*get_tracks_count)(void);
    int (*get_max_tracks)(void);
    int (*get_media_duration)(uint64_t *duration);
    int (*get_current_track_info)(char **tracks_info);
    int (*get_uri)(char **uri);
    int (*get_queue)(char **queue);
};

/**
 * @brief DLNA service configuration parameters
 */
typedef struct
{
    char ifname[DLNA_IFNAME_LEN];             ///< UPnP/DLNA server listen interface, default "wlan0"
    char svcname[DLNA_SERVICE_NAME_LEN];      ///< UPnP/DLNA server name (required)
    int svcport;                                    ///< UPnP/DLNA server listen port, default 49595
    int log_level;                                  ///< Log level (optional)
    struct dlna_output output;                      ///< Media output callbacks (required)
    struct output_qplay_t output_qplay;        ///< QPlay output callbacks (optional)
} hccast_dlna_param_t;

/**
 * @brief DLNA event callback function type
 * @param event Event type from hccast_dlna_event_e
 * @param in Input parameter (context-dependent)
 * @param out Output parameter (context-dependent)
 * @return Status of event handling
 */
typedef int (*hccast_dlna_event_callback)(hccast_dlna_event_e event, void *in, void *out);

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Initialize DLNA service with event callback
 * @param func Event callback function
 * @return 0 on success, negative on failure
 */
int hccast_dlna_service_init(hccast_dlna_event_callback func);

/**
 * @brief Uninitialize DLNA service
 * @return 0 on success, negative on failure
 */
int hccast_dlna_service_uninit(void);

/**
 * @brief Initialize DLNA service media mine list,
 * @return 0 on success, negative on failure
 */
int hccast_dlna_mime_init(int minenum, const char list[][64]);

/**
 * @brief Set DLNA service parameters
 * @param param Configuration parameters
 * @return 0 on success, negative on failure
 * @note This function must be called before hccast_dlna_service_start()
 */
int hccast_dlna_service_set_param(const hccast_dlna_param_t *param);

/**
 * @brief Start DLNA service
 * @return 0 on success, negative on failure
 */
int hccast_dlna_service_start(void);

/**
 * @brief Stop DLNA service
 * @return 0 on success, negative on failure
 */
int hccast_dlna_service_stop(void);

/**
 * @brief Check if DLNA service is started
 * @return 1 if started, 0 if not started
 */
int hccast_dlna_service_is_started(void);

int hccast_dlna_sfaddr_set(unsigned int addr);
int hccast_dlna_sftype_set(unsigned int type);

int hccast_dlna_service_set_playback_medium(int medium);
#ifdef __cplusplus
}
#endif

#endif /* __HCCAST_DLNA_SERVICE_H__ */