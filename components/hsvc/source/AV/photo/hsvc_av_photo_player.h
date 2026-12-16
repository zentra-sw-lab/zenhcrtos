#pragma once

#include <stdbool.h>
#include <stdint.h>
#include <pthread.h>

#include "hsvc_av.h"
#include "hsvc_av_photo_effect.h"

#define HSVC_AV_PHOTO_GRID_MAX_SLOTS 9
#define HSVC_AV_PHOTO_CACHE_MAX 3

#ifdef __cplusplus
extern "C" {
#endif

typedef struct HsvcAvPhotoDecodedImage HsvcAvPhotoDecodedImage;

typedef int (*HsvcAvPhotoDecodeStreamRead)(void *stream, HsvcAvPhotoSurface *out, int *ptsMs,
    int *durationMs, bool *eos);
typedef void (*HsvcAvPhotoDecodeStreamClose)(void *stream);
typedef void (*HsvcAvPhotoDecodedSurfaceFree)(void *opaque, HsvcAvPhotoSurface *surface);

struct HsvcAvPhotoDecodedImage {
    HsvcAvPhotoSurface surface;
    void *stream;
    int ptsMs;
    int durationMs;
    HsvcAvPhotoDecodeStreamRead streamRead;
    HsvcAvPhotoDecodeStreamClose streamClose;
    HsvcAvPhotoDecodedSurfaceFree surfaceFree;
    void *surfaceFreeOpaque;
};

typedef int (*HsvcAvPhotoDecodeBgra)(void *opaque, const char *uri, int width, int height,
    HsvcPhotoDisplayMode displayMode, HsvcAvPhotoDecodedImage *out);
typedef int (*HsvcAvPhotoSinkOpen)(void *opaque, int width, int height);
typedef int (*HsvcAvPhotoSinkOpenScaled)(void *opaque, int width, int height, int targetWidth, int targetHeight);
typedef int (*HsvcAvPhotoSinkPresent)(void *opaque, const HsvcAvPhotoSurface *surface);
typedef int (*HsvcAvPhotoSinkClear)(void *opaque);
typedef int (*HsvcAvPhotoSinkClose)(void *opaque);
typedef int (*HsvcAvPhotoSinkAcquire)(void *opaque, HsvcAvPhotoSurface *surface);
typedef int (*HsvcAvPhotoSinkCommit)(void *opaque, const HsvcAvPhotoSurface *surface);
typedef void (*HsvcAvPhotoFirstFrame)(void *opaque);
typedef void (*HsvcAvPhotoPaused)(void *opaque);
typedef bool (*HsvcAvPhotoShouldStop)(void *opaque);

typedef struct HsvcAvPhotoSinkOps {
    HsvcAvPhotoSinkOpen open;
    HsvcAvPhotoSinkPresent present;
    HsvcAvPhotoSinkClear clear;
    HsvcAvPhotoSinkClose close;
    HsvcAvPhotoSinkAcquire acquire;
    HsvcAvPhotoSinkCommit commit;
    void *opaque;
    HsvcAvPhotoSinkOpenScaled openScaled;
} HsvcAvPhotoSinkOps;

typedef struct HsvcAvPhotoCacheEntry {
    char *uri;
    HsvcAvPhotoSurface surface;
} HsvcAvPhotoCacheEntry;

typedef struct HsvcAvPhotoPlayer {
    char uri[HSVC_AV_MAX_URI_LEN];
    int outputWidth;
    int outputHeight;
    int targetWidth;
    int targetHeight;
    int holdMs;
    HsvcPhotoDisplayMode displayMode;
    HsvcPhotoEffectType effectType;
    HsvcPhotoEffectType realEffectType;
    HsvcAvPhotoDecodeBgra decode;
    void *decodeOpaque;
    HsvcAvPhotoFirstFrame firstFrame;
    void *firstFrameOpaque;
    HsvcAvPhotoPaused pausedCallback;
    void *pausedOpaque;
    HsvcAvPhotoShouldStop shouldStop;
    void *shouldStopOpaque;
    HsvcAvPhotoSinkOps sink;
    HsvcAvPhotoEffectContext effectCtx;
    HsvcAvPhotoSurface current;
    HsvcAvPhotoSurface gridCanvas;
    HsvcAvPhotoSurface slots[HSVC_AV_PHOTO_GRID_MAX_SLOTS];
    HsvcPhotoMultiGridMode gridMode;
    HsvcPhotoMultiGridMode pendingGridMode;
    int nextGridSlot;
    pthread_t renderThread;
    bool renderThreadStarted;
    int renderResult;
    bool initialized;
    bool created;
    bool sinkOpened;
    int sinkWidth;
    int sinkHeight;
    int sinkTargetWidth;
    int sinkTargetHeight;
    bool currentOwnedBySink;
    pthread_mutex_t stateLock;
    pthread_cond_t stateCond;
    pthread_mutex_t renderLock;
    bool stateInitialized;
    bool renderLockInitialized;
    bool playing;
    bool pauseRequested;
    bool paused;
    bool pauseNotified;
    bool firstFrameShown;
    bool playFinished;
    bool pendingGridModeValid;
    bool streamPresentActive;
    bool zoomSnapshotActive;
    bool streamNeedsRestart;
    bool pauseAfterStreamRestart;
    bool zoomRefreshRequested;
    bool effectInProgress;
    bool deferredZoomRefresh;
    int baseRotateType;
    int currentRotateType;
    int mirrorType;
    bool rotateOverride;
    int pendingRotateSteps;
    bool refreshRequested;
    bool zoomRectValid;
    int zoomBaseSrcX;
    int zoomBaseSrcY;
    int zoomBaseSrcW;
    int zoomBaseSrcH;
    int zoomSrcX;
    int zoomSrcY;
    int zoomSrcW;
    int zoomSrcH;
    int zoomDstX;
    int zoomDstY;
    int zoomDstW;
    int zoomDstH;
    bool swipeInteractive;
    bool swipeAborting;
    int swipeProgressPercent;
    int swipeFinish;
    bool currentFromCache;
    bool currentHeldForTransition;
    char currentHeldUri[HSVC_AV_MAX_URI_LEN];
    HsvcAvPhotoSurface heldNext;
    char heldNextUri[HSVC_AV_MAX_URI_LEN];
    HsvcAvPhotoCacheEntry cache[HSVC_AV_PHOTO_CACHE_MAX];
    char *neighborPrevUri;
    char *neighborNextUri;
    pthread_mutex_t decodeLock;
    pthread_cond_t decodeCond;
    bool decodeLockInitialized;
    char decodeUri[HSVC_AV_MAX_URI_LEN];
    int decodeForegroundWaiting;
    volatile bool decodeRunning;
    volatile bool decodeIsPreload;
    volatile bool preloadCancel;
    pthread_t preloadThread;
    bool preloadThreadStarted;
    volatile bool preloadStop;
    bool preloadKick;
    int preloadWidth;
    int preloadHeight;
    HsvcPhotoDisplayMode preloadDisplayMode;
} HsvcAvPhotoPlayer;

void hsvc_av_photo_player_init(HsvcAvPhotoPlayer *player);
void hsvc_av_photo_player_deinit(HsvcAvPhotoPlayer *player);
void hsvc_av_photo_player_set_decoder(HsvcAvPhotoPlayer *player, HsvcAvPhotoDecodeBgra decode, void *opaque);
void hsvc_av_photo_player_set_first_frame_callback(HsvcAvPhotoPlayer *player, HsvcAvPhotoFirstFrame callback,
    void *opaque);
void hsvc_av_photo_player_set_paused_callback(HsvcAvPhotoPlayer *player, HsvcAvPhotoPaused callback, void *opaque);
void hsvc_av_photo_player_set_stop_callback(HsvcAvPhotoPlayer *player, HsvcAvPhotoShouldStop callback,
    void *opaque);
void hsvc_av_photo_player_set_sink(HsvcAvPhotoPlayer *player, const HsvcAvPhotoSinkOps *sink);
void hsvc_av_photo_player_set_output(HsvcAvPhotoPlayer *player, int width, int height);
void hsvc_av_photo_player_set_target(HsvcAvPhotoPlayer *player, int width, int height);
void hsvc_av_photo_player_set_zoom_rect(HsvcAvPhotoPlayer *player,
    int baseSrcX, int baseSrcY, int baseSrcW, int baseSrcH,
    int srcX, int srcY, int srcW, int srcH,
    int dstX, int dstY, int dstW, int dstH);
void hsvc_av_photo_player_set_hold_ms(HsvcAvPhotoPlayer *player, int holdMs);
int hsvc_av_photo_player_set_effect(HsvcAvPhotoPlayer *player, HsvcPhotoEffectType effect);
int hsvc_av_photo_player_set_swipe_interactive(HsvcAvPhotoPlayer *player, bool enable);
int hsvc_av_photo_player_set_swipe_progress(HsvcAvPhotoPlayer *player, int percent);
int hsvc_av_photo_player_finish_swipe(HsvcAvPhotoPlayer *player, bool commit);
int hsvc_av_photo_player_set_neighbors(HsvcAvPhotoPlayer *player, const char *prevUri, const char *nextUri);
bool hsvc_av_photo_player_decode_is_preload(HsvcAvPhotoPlayer *player);
bool hsvc_av_photo_player_foreground_decoding(HsvcAvPhotoPlayer *player);
bool hsvc_av_photo_player_swipe_interactive(HsvcAvPhotoPlayer *player);
bool hsvc_av_photo_player_should_interrupt_decode(HsvcAvPhotoPlayer *player);
int hsvc_av_photo_player_set_display_mode(HsvcAvPhotoPlayer *player, HsvcPhotoDisplayMode mode);
int hsvc_av_photo_player_set_multi_grid_mode(HsvcAvPhotoPlayer *player, HsvcPhotoMultiGridMode mode);
void hsvc_av_photo_player_set_rotate_type(HsvcAvPhotoPlayer *player, int rotateType);
void hsvc_av_photo_player_set_mirror_type(HsvcAvPhotoPlayer *player, int mirrorType);
int hsvc_av_photo_player_get_rotate_type(HsvcAvPhotoPlayer *player);
int hsvc_av_photo_player_get_mirror_type(HsvcAvPhotoPlayer *player);
int hsvc_av_photo_player_get_render_rotate_type(HsvcAvPhotoPlayer *player);
int hsvc_av_photo_player_create(HsvcAvPhotoPlayer *player, const char *uri);
int hsvc_av_photo_player_play(HsvcAvPhotoPlayer *player);
int hsvc_av_photo_player_refresh(HsvcAvPhotoPlayer *player);
int hsvc_av_photo_player_refresh_zoom(HsvcAvPhotoPlayer *player);
int hsvc_av_photo_player_pause(HsvcAvPhotoPlayer *player);
int hsvc_av_photo_player_resume(HsvcAvPhotoPlayer *player);
int hsvc_av_photo_player_rotate_clockwise(HsvcAvPhotoPlayer *player);
int hsvc_av_photo_player_rotate_anticlockwise(HsvcAvPhotoPlayer *player);
bool hsvc_av_photo_player_is_paused(HsvcAvPhotoPlayer *player);
bool hsvc_av_photo_player_has_first_frame(HsvcAvPhotoPlayer *player);
int hsvc_av_photo_player_stop(HsvcAvPhotoPlayer *player, bool releaseDisplay);

int hsvc_av_photo_sink_open(void *opaque, int width, int height);
int hsvc_av_photo_sink_open_scaled(void *opaque, int width, int height, int targetWidth, int targetHeight);
int hsvc_av_photo_sink_present(void *opaque, const HsvcAvPhotoSurface *surface);
int hsvc_av_photo_sink_clear(void *opaque);
int hsvc_av_photo_sink_close(void *opaque);
int hsvc_av_photo_sink_acquire(void *opaque, HsvcAvPhotoSurface *surface);
int hsvc_av_photo_sink_commit(void *opaque, const HsvcAvPhotoSurface *surface);

int hsvc_av_photo_test_get_sink(HsvcAvPhotoSinkOps *sink);

#ifdef __cplusplus
}
#endif
