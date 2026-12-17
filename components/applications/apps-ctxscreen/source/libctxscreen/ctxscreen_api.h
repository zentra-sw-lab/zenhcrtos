#ifndef CTXSCREEN_API_H
#define CTXSCREEN_API_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct ctxscreen_context ctxscreen_context_t;

#define CTXSCREEN_MEDIA_TRANSPORT_TCP 0u
#define CTXSCREEN_MEDIA_TRANSPORT_UDP 1u
#define CTXSCREEN_AUDIO_CODEC_PCM_S16LE 0u
#define CTXSCREEN_AUDIO_CODEC_IMA_ADPCM 1u

#ifndef CTXSCREEN_APP_MEDIA_TRANSPORT
#define CTXSCREEN_APP_MEDIA_TRANSPORT CTXSCREEN_MEDIA_TRANSPORT_UDP
#endif
#ifndef CTXSCREEN_APP_AUDIO_CODEC
#define CTXSCREEN_APP_AUDIO_CODEC CTXSCREEN_AUDIO_CODEC_PCM_S16LE
#endif
typedef enum {
    CTXSCREEN_STOPPED, CTXSCREEN_WAIT_WIFI, CTXSCREEN_LISTENING, CTXSCREEN_IP_READY,
    CTXSCREEN_AUTHENTICATING, CTXSCREEN_MEDIA_CONNECTING, CTXSCREEN_RECEIVING
} ctxscreen_phase_t;

typedef enum {
    CTXSCREEN_EVENT_AUTH_FAILED = 1,   /* value is a positive errno */
    CTXSCREEN_EVENT_PHASE_CHANGED,    /* value is a ctxscreen_phase_t */
    CTXSCREEN_EVENT_VIDEO_STATE,      /* value is 1 when frames start, 0 when playback stops */
    CTXSCREEN_EVENT_AUDIO_STATE       /* value is 1 when packets start, 0 when playback stops */
} ctxscreen_event_type_t;

typedef struct {
    ctxscreen_event_type_t type;
    uint64_t session_id;             /* 0 for receiver-wide events */
    int value;
} ctxscreen_event_t;

/* The event is borrowed until return. Audio, video and service threads can notify
 * concurrently. Return promptly. */
typedef void (*ctxscreen_event_notify_fn)(void *user, const ctxscreen_event_t *event);

typedef struct {
    uint16_t width, height;
    uint32_t fps;
} ctxscreen_video_format_t;

typedef struct {
    uint32_t sample_rate;
    uint16_t channels, bits_per_sample;
} ctxscreen_audio_format_t;

enum {
    CTXSCREEN_AV_DISCONTINUITY = 1, CTXSCREEN_AV_SILENT = 2,
    CTXSCREEN_AV_END = 4, CTXSCREEN_AV_PTS_VALID = 8
};

typedef struct {
    const uint8_t *data;
    uint32_t bytes, sequence, flags;
    uint64_t pts_ms;
    uint16_t frame_type;             /* H.264: 1 = I, 2 = P */
    uint32_t samples_per_channel;    /* PCM only */
    uint32_t stream_id;              /* wire media stream identifier */
} ctxscreen_frame_t;

enum { CTXSCREEN_AV_RETRY = -4096 };

/* Audio/video may run concurrently. Each lane serializes open, feed and close.
 * Data is borrowed until feed returns. Return CTXSCREEN_AV_RETRY on a local
 * playback fault to drop the current frame and reopen that lane after a delay.
 * The receiver continues reading both media sockets and keeps the session.
 * Other nonzero open/feed results end the session.
 * A successful open always receives exactly one close. Do not wait for stop
 * from a callback; send a request to the application's control thread. */
typedef struct {
    int (*video_open)(void *, uint64_t, const ctxscreen_video_format_t *);
    int (*video_feed)(void *, uint64_t, const ctxscreen_frame_t *);
    void (*video_close)(void *, uint64_t);
    int (*audio_open)(void *, uint64_t, const ctxscreen_audio_format_t *);
    int (*audio_feed)(void *, uint64_t, const ctxscreen_frame_t *);
    void (*audio_close)(void *, uint64_t);
} ctxscreen_av_callbacks_t;

enum {
    CTXSCREEN_DISPLAY_800X600 = 1,
    CTXSCREEN_DISPLAY_1024X768 = 2,
    CTXSCREEN_DISPLAY_1280X720 = 3,
    CTXSCREEN_DISPLAY_1366X768 = 4,
    CTXSCREEN_DISPLAY_1920X1080 = 5
};

typedef struct {
    uint32_t resolution;            /* CTXSCREEN_DISPLAY_*; maximum and preferred mode */
    uint32_t fps;                   /* 30 or 60 */
    uint32_t bitrate_bps;           /* 1000000 to 50000000 */
} ctxscreen_display_config_t;

typedef struct {
    uint8_t device_id[16];           /* stable, used verbatim for discovery */
    char display_name[32];           /* NUL-terminated P2P friendly name */
    ctxscreen_display_config_t display;
    /* Optional. Runs on SDK threads and may run before create returns.
     * Post UI work to the UI thread and lifecycle calls to the control thread.
     * Keep event_user valid until destroy returns. */
    ctxscreen_event_notify_fn event_notify;
    void *event_user;
    /* 0 selects TCP, 1 selects UDP media for this device build. */
    uint32_t media_transport;
    /* 0 selects PCM, 1 selects IMA ADPCM for this device build. */
    uint32_t audio_codec;
} ctxscreen_config_t;

typedef struct {
    ctxscreen_phase_t phase;
    uint64_t session_id, video_frames, audio_packets;
    int last_error;                  /* errno value */
} ctxscreen_status_t;

int ctxscreen_create(const ctxscreen_config_t *config, ctxscreen_context_t **out);
int ctxscreen_set_av_callbacks(ctxscreen_context_t *ctx,
                              const ctxscreen_av_callbacks_t *callbacks, void *user);
/* The background receiver starts listening once Flash authorization succeeds. */
int ctxscreen_start(ctxscreen_context_t *ctx);
int ctxscreen_get_status(ctxscreen_context_t *ctx, ctxscreen_status_t *status);
int ctxscreen_disconnect(ctxscreen_context_t *ctx, uint64_t session_id);
/* On timeout the context and user pointer must stay alive; stop may be retried.
 * Start/stop/destroy are serialized by the application's control thread. */
int ctxscreen_stop(ctxscreen_context_t *ctx, uint32_t timeout_ms);
int ctxscreen_destroy(ctxscreen_context_t *ctx);

typedef struct {
    int (*create)(const ctxscreen_config_t *, ctxscreen_context_t **);
    int (*set_av_callbacks)(ctxscreen_context_t *, const ctxscreen_av_callbacks_t *, void *);
    int (*start)(ctxscreen_context_t *);
    int (*get_status)(ctxscreen_context_t *, ctxscreen_status_t *);
    int (*disconnect)(ctxscreen_context_t *, uint64_t session_id);
    int (*stop)(ctxscreen_context_t *, uint32_t timeout_ms);
    int (*destroy)(ctxscreen_context_t *);
} ctxscreen_module_api_t;

typedef const ctxscreen_module_api_t *(*ctxscreen_get_module_api_fn)(void);
const ctxscreen_module_api_t *ctxscreen_get_module_api(void);

#ifdef __cplusplus
}
#endif
#endif
