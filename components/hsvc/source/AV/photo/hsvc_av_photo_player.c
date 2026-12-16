#include "hsvc_av_photo_player.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <pthread.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "../../common/hsvc_mmz_adapter.h"

#ifndef HSVC_AV_ENABLE_PHOTO_PRELOAD
#define HSVC_AV_ENABLE_PHOTO_PRELOAD 0
#endif

#ifndef HSVC_AV_PHOTO_ENABLE_DEFAULT_FB_SINK
#define HSVC_AV_PHOTO_ENABLE_DEFAULT_FB_SINK 1
#endif

#if HSVC_AV_PHOTO_ENABLE_DEFAULT_FB_SINK
#include <fcntl.h>
#include <malloc.h>
#include <sys/ioctl.h>
#include <sys/mman.h>

#if defined(__linux__)
#include <stdint.h>
#include <linux/fb.h>
#include <hcuapi/fb.h>
#include <hcuapi/iocbase.h>
#include "hsvc_av_photo_mmz.h"
#ifndef HCFBIOPUT_FSCREENINFO
#define HCFBIOPUT_FSCREENINFO _IOW(HCFB_IOCBASE, 28, struct fb_fix_screeninfo)
#endif
#define PHY_ADDR(p) ((void *)(uintptr_t)hsvc_mmz_virt_to_phys(p))
#else
#include <cpu_func.h>
#include <kernel/io.h>
#include <kernel/fb.h>
#include <hcuapi/fb.h>
#endif
#endif

#if defined(__GNUC__)
#define HSVC_AV_PHOTO_WEAK __attribute__((weak))
#else
#define HSVC_AV_PHOTO_WEAK
#endif

#ifndef HSVC_AV_PHOTO_FBDEV_PATH
#define HSVC_AV_PHOTO_FBDEV_PATH "/dev/fb1"
#endif

#define HSVC_AV_PHOTO_THREAD_STACK_SIZE 0x8000
#define HSVC_AV_PHOTO_FB_TEMP_PAGES 3
#define HSVC_AV_PHOTO_FB_MAX_PAGES (1 + HSVC_AV_PHOTO_FB_TEMP_PAGES)
#define HSVC_AV_PHOTO_ACQUIRE_WAIT_MS 20
#define HSVC_AV_PHOTO_DECODE_WAIT_MS 20
#define HSVC_AV_PHOTO_PLAY_HOLD_CONSUMED 1
#define HSVC_AV_PHOTO_PLAY_RESTART_REQUESTED 2
#define HSVC_AV_PHOTO_SWIPE_FINISH_NONE 0
#define HSVC_AV_PHOTO_SWIPE_FINISH_COMMIT 1
#define HSVC_AV_PHOTO_SWIPE_FINISH_ABORT 2
#define HSVC_AV_PHOTO_ROTATE_TYPE_NUM 4
#define HSVC_AV_PHOTO_ROTATE_0 0
#define HSVC_AV_PHOTO_ROTATE_90 1
#define HSVC_AV_PHOTO_ROTATE_180 2
#define HSVC_AV_PHOTO_ROTATE_270 3

#ifndef HSVC_AV_PHOTO_FB_TRACE_ENABLE
#define HSVC_AV_PHOTO_FB_TRACE_ENABLE 0
#endif

#if HSVC_AV_PHOTO_FB_TRACE_ENABLE
#define PHOTO_FB_TRACE(fmt, ...) printf("[photo_fb] " fmt "\n", ##__VA_ARGS__)
#else
#define PHOTO_FB_TRACE(fmt, ...) do { } while (0)
#endif

#ifndef HSVC_AV_PHOTO_ANIM_SURFACE_FORMAT
#define HSVC_AV_PHOTO_ANIM_SURFACE_FORMAT HSVC_AV_PHOTO_SURFACE_RGB565
#endif

/* Optional memory saving: store multi-grid history slots as RGB565 at the cost of precision. */
#ifndef HSVC_AV_PHOTO_GRID_SLOT_RGB565_ENABLE
#define HSVC_AV_PHOTO_GRID_SLOT_RGB565_ENABLE 0
#endif

#ifndef HCFBIOPUT_FSCREENINFO
#define HSVC_AV_PHOTO_HAS_HCFB_PUT_FIX 0
#else
#define HSVC_AV_PHOTO_HAS_HCFB_PUT_FIX 1
#endif

typedef enum HsvcAvPhotoFbPageState {
    HSVC_AV_PHOTO_FB_PAGE_FREE = 0,
    HSVC_AV_PHOTO_FB_PAGE_RENDERING,
    HSVC_AV_PHOTO_FB_PAGE_READY,
    HSVC_AV_PHOTO_FB_PAGE_DISPLAYING,
} HsvcAvPhotoFbPageState;

#if HSVC_AV_PHOTO_ENABLE_DEFAULT_FB_SINK

typedef struct HsvcAvPhotoFbSink {
    int fd;
    int width;
    int height;
    int targetWidth;
    int targetHeight;
    int pitch;
    size_t size;
    size_t pageSize;
    uint8_t *pixels;
    uint8_t *pagePixels[HSVC_AV_PHOTO_FB_MAX_PAGES];
    bool ownsPagePixels[HSVC_AV_PHOTO_FB_MAX_PAGES];
    int pagePitches[HSVC_AV_PHOTO_FB_MAX_PAGES];
    size_t pageSizes[HSVC_AV_PHOTO_FB_MAX_PAGES];
    HsvcAvPhotoSurfaceFormat pageFormats[HSVC_AV_PHOTO_FB_MAX_PAGES];
    int pageCount;
    bool bgraTempPages;
    int frontIndex;
    HsvcAvPhotoFbPageState pageStates[HSVC_AV_PHOTO_FB_MAX_PAGES];
    bool pageSkipPreVsync[HSVC_AV_PHOTO_FB_MAX_PAGES];
    uint32_t readySeq[HSVC_AV_PHOTO_FB_MAX_PAGES];
    uint32_t nextReadySeq;
    uint32_t displayGeneration;
    int readyCount;
    bool displayBusy;
    bool displayThreadStarted;
    bool displayThreadStop;
    pthread_t displayThread;
    pthread_mutex_t lock;
    pthread_mutex_t displayIoLock;
    pthread_cond_t cond;
    bool lockInitialized;
    bool displayIoLockInitialized;
    struct fb_var_screeninfo vinfo;
    struct fb_fix_screeninfo finfo;
    HsvcAvPhotoEffectContext copyCtx;
    bool copyCtxInitialized;
} HsvcAvPhotoFbSink;

static HsvcAvPhotoFbSink g_photoFbSink = {
    .fd = -1,
};

static void photo_fb_stop_display_thread(HsvcAvPhotoFbSink *sink);
static int photo_fb_commit_render_surface(const HsvcAvPhotoSurface *surface, bool skipPreVsync);
#endif

HSVC_AV_PHOTO_WEAK int hsvc_av_photo_test_get_sink(HsvcAvPhotoSinkOps *sink)
{
    (void)sink;
    return -ENOSYS;
}

static HsvcAvPhotoSinkOps default_sink(void)
{
    HsvcAvPhotoSinkOps sink = {0};
#if HSVC_AV_PHOTO_ENABLE_DEFAULT_FB_SINK
    sink.open = hsvc_av_photo_sink_open;
    sink.openScaled = hsvc_av_photo_sink_open_scaled;
    sink.present = hsvc_av_photo_sink_present;
    sink.clear = hsvc_av_photo_sink_clear;
    sink.close = hsvc_av_photo_sink_close;
    sink.acquire = hsvc_av_photo_sink_acquire;
    sink.commit = hsvc_av_photo_sink_commit;
#endif
    return sink;
}

static int photo_player_render_once(HsvcAvPhotoPlayer *player, bool ignorePaused, bool suppressFirstFrame,
    bool forceNullEffect, bool skipHold, bool refreshCurrentSlot);
static int photo_player_render_static_locked(HsvcAvPhotoPlayer *player);
static int photo_player_refresh_zoom_locked(HsvcAvPhotoPlayer *player);
static int photo_player_ensure_zoom_snapshot_and_present_locked(HsvcAvPhotoPlayer *player);
static int photo_player_refresh_rotate_steps(HsvcAvPhotoPlayer *player, int steps);
static int photo_player_open_sink_if_needed(HsvcAvPhotoPlayer *player, int width, int height,
    int targetWidth, int targetHeight);
static void photo_player_free_current(HsvcAvPhotoPlayer *player);
static int photo_player_detach_current_from_sink(HsvcAvPhotoPlayer *player);
static void photo_player_free_held_next(HsvcAvPhotoPlayer *player);
static void photo_player_decoded_image_free(HsvcAvPhotoDecodedImage *image);
static void photo_cache_clear_all(HsvcAvPhotoPlayer *player);

typedef struct HsvcAvPhotoZoomRect {
    bool valid;
    int baseSrcX;
    int baseSrcY;
    int baseSrcW;
    int baseSrcH;
    int srcX;
    int srcY;
    int srcW;
    int srcH;
    int dstX;
    int dstY;
    int dstW;
    int dstH;
} HsvcAvPhotoZoomRect;

static bool photo_player_should_stop(const HsvcAvPhotoPlayer *player)
{
    return player && player->shouldStop && player->shouldStop(player->shouldStopOpaque);
}

static int photo_player_normalize_rotate(int rotate)
{
    rotate %= HSVC_AV_PHOTO_ROTATE_TYPE_NUM;
    if (rotate < 0) {
        rotate += HSVC_AV_PHOTO_ROTATE_TYPE_NUM;
    }
    return rotate;
}

static int photo_player_rotate_with_steps(int prev, int steps)
{
    return photo_player_normalize_rotate(prev + steps);
}

static bool photo_player_request_refresh_if_pausing_locked(HsvcAvPhotoPlayer *player)
{
    if ((player->pauseRequested || player->paused) && player->playing && !player->playFinished) {
        player->refreshRequested = true;
        return true;
    }

    return false;
}

static bool photo_player_request_refresh_if_pausing(HsvcAvPhotoPlayer *player)
{
    bool requested = false;

    if (!player || !player->stateInitialized) {
        return false;
    }

    pthread_mutex_lock(&player->stateLock);
    requested = photo_player_request_refresh_if_pausing_locked(player);
    if (requested) {
        pthread_cond_broadcast(&player->stateCond);
    }
    pthread_mutex_unlock(&player->stateLock);
    return requested;
}

static bool photo_player_request_zoom_refresh_if_pausing_locked(HsvcAvPhotoPlayer *player)
{
    if ((player->pauseRequested || player->paused) && player->playing && !player->playFinished) {
        player->zoomRefreshRequested = true;
        return true;
    }

    return false;
}

static void photo_player_request_stream_restart_locked(HsvcAvPhotoPlayer *player, bool pauseAfterFirst)
{
    player->streamNeedsRestart = true;
    if (pauseAfterFirst) {
        player->pauseAfterStreamRestart = true;
    }
}

static bool photo_player_take_pause_after_stream_restart(HsvcAvPhotoPlayer *player)
{
    bool pauseNow = false;

    if (!player || !player->stateInitialized) {
        return false;
    }

    pthread_mutex_lock(&player->stateLock);
    pauseNow = player->pauseAfterStreamRestart;
    player->pauseAfterStreamRestart = false;
    if (pauseNow) {
        player->pauseRequested = true;
        player->paused = false;
        player->pauseNotified = false;
    }
    pthread_mutex_unlock(&player->stateLock);
    return pauseNow;
}

static bool photo_player_request_zoom_refresh_if_pausing(HsvcAvPhotoPlayer *player)
{
    bool requested = false;

    if (!player || !player->stateInitialized) {
        return false;
    }

    pthread_mutex_lock(&player->stateLock);
    requested = photo_player_request_zoom_refresh_if_pausing_locked(player);
    if (requested) {
        pthread_cond_broadcast(&player->stateCond);
    }
    pthread_mutex_unlock(&player->stateLock);
    return requested;
}

static bool photo_player_take_refresh_request_locked(HsvcAvPhotoPlayer *player)
{
    if (!player->refreshRequested) {
        return false;
    }

    player->refreshRequested = false;
    return true;
}

static bool photo_player_take_zoom_refresh_request_locked(HsvcAvPhotoPlayer *player)
{
    if (!player->zoomRefreshRequested) {
        return false;
    }

    player->zoomRefreshRequested = false;
    return true;
}

static void photo_player_set_effect_in_progress(HsvcAvPhotoPlayer *player, bool inProgress)
{
    if (!player || !player->stateInitialized) {
        return;
    }

    pthread_mutex_lock(&player->stateLock);
    player->effectInProgress = inProgress;
    pthread_mutex_unlock(&player->stateLock);
}

static void photo_player_promote_deferred_zoom_refresh(HsvcAvPhotoPlayer *player)
{
    if (!player || !player->stateInitialized) {
        return;
    }

    pthread_mutex_lock(&player->stateLock);
    if (!player->effectInProgress && player->deferredZoomRefresh) {
        player->deferredZoomRefresh = false;
        player->zoomRefreshRequested = true;
        pthread_cond_broadcast(&player->stateCond);
    }
    pthread_mutex_unlock(&player->stateLock);
}

static void photo_player_get_zoom_rect(HsvcAvPhotoPlayer *player, HsvcAvPhotoZoomRect *rect)
{
    if (!rect) {
        return;
    }
    memset(rect, 0, sizeof(*rect));
    if (!player) {
        return;
    }

    if (player->stateInitialized) {
        pthread_mutex_lock(&player->stateLock);
    }
    rect->valid = player->zoomRectValid;
    rect->baseSrcX = player->zoomBaseSrcX;
    rect->baseSrcY = player->zoomBaseSrcY;
    rect->baseSrcW = player->zoomBaseSrcW;
    rect->baseSrcH = player->zoomBaseSrcH;
    rect->srcX = player->zoomSrcX;
    rect->srcY = player->zoomSrcY;
    rect->srcW = player->zoomSrcW;
    rect->srcH = player->zoomSrcH;
    rect->dstX = player->zoomDstX;
    rect->dstY = player->zoomDstY;
    rect->dstW = player->zoomDstW;
    rect->dstH = player->zoomDstH;
    if (player->stateInitialized) {
        pthread_mutex_unlock(&player->stateLock);
    }
}

static int photo_player_take_pending_rotate_steps(HsvcAvPhotoPlayer *player)
{
    int steps = 0;

    pthread_mutex_lock(&player->stateLock);
    steps = player->pendingRotateSteps;
    player->pendingRotateSteps = 0;
    pthread_mutex_unlock(&player->stateLock);
    return steps;
}

static int photo_player_apply_pending_rotate(HsvcAvPhotoPlayer *player)
{
    int ret = 0;

    while (true) {
        int steps = photo_player_take_pending_rotate_steps(player);
        if (steps == 0) {
            break;
        }
        ret = photo_player_refresh_rotate_steps(player, steps);
        if (ret < 0) {
            break;
        }
    }
    return ret;
}

static void photo_player_set_play_state(HsvcAvPhotoPlayer *player, bool playing, bool paused, bool firstFrameShown)
{
    if (!player || !player->stateInitialized) {
        return;
    }

    pthread_mutex_lock(&player->stateLock);
    player->playing = playing;
    player->pauseRequested = paused;
    player->paused = paused;
    player->pauseNotified = paused;
    player->firstFrameShown = firstFrameShown;
    player->playFinished = !playing;
    if (!playing) {
        player->rotateOverride = false;
        player->pendingRotateSteps = 0;
        player->refreshRequested = false;
        player->zoomRefreshRequested = false;
        player->effectInProgress = false;
        player->deferredZoomRefresh = false;
        player->streamNeedsRestart = false;
        player->pauseAfterStreamRestart = false;
        player->streamPresentActive = false;
    }
    pthread_cond_broadcast(&player->stateCond);
    pthread_mutex_unlock(&player->stateLock);
}

static void photo_player_start_play(HsvcAvPhotoPlayer *player)
{
    if (!player || !player->stateInitialized) {
        return;
    }

    pthread_mutex_lock(&player->stateLock);
    player->playing = true;
    player->pauseRequested = false;
    player->paused = false;
    player->pauseNotified = false;
    player->firstFrameShown = false;
    player->playFinished = false;
    player->currentRotateType = player->baseRotateType;
    player->rotateOverride = false;
    player->pendingRotateSteps = 0;
    player->refreshRequested = false;
    player->zoomRefreshRequested = false;
    player->effectInProgress = player->effectType != HSVC_PHOTO_EFFECT_NULL;
    player->deferredZoomRefresh = false;
    player->streamNeedsRestart = false;
    player->pauseAfterStreamRestart = false;
    pthread_cond_broadcast(&player->stateCond);
    pthread_mutex_unlock(&player->stateLock);
}

static void photo_player_mark_first_frame(HsvcAvPhotoPlayer *player)
{
    if (!player || !player->stateInitialized) {
        return;
    }

    pthread_mutex_lock(&player->stateLock);
    player->firstFrameShown = true;
    pthread_mutex_unlock(&player->stateLock);
}

static bool photo_player_first_frame_shown(HsvcAvPhotoPlayer *player)
{
    bool shown = false;

    if (!player || !player->stateInitialized) {
        return false;
    }

    pthread_mutex_lock(&player->stateLock);
    shown = player->firstFrameShown;
    pthread_mutex_unlock(&player->stateLock);
    return shown;
}

static int photo_player_render_static_for_refresh(HsvcAvPhotoPlayer *player, bool renderLockHeld)
{
    if (renderLockHeld) {
        return photo_player_render_static_locked(player);
    }
    if (!player || !player->renderLockInitialized) {
        return -EINVAL;
    }

    pthread_mutex_lock(&player->renderLock);
    int ret = photo_player_render_static_locked(player);
    pthread_mutex_unlock(&player->renderLock);
    return ret;
}

static int photo_player_wait_if_paused_ex(HsvcAvPhotoPlayer *player, bool ignorePaused, bool serviceRefresh,
    bool renderLockHeld, bool *resumedFromPause)
{
    if (!player || !player->stateInitialized) {
        return 0;
    }

    bool notifyPaused = false;
    pthread_mutex_lock(&player->stateLock);
    if (!ignorePaused && player->pauseRequested && !player->paused && !player->pauseNotified) {
        notifyPaused = true;
    }
    pthread_mutex_unlock(&player->stateLock);

    if (notifyPaused) {
        bool callbackReady = false;
        while (true) {
            (void)photo_player_apply_pending_rotate(player);
            pthread_mutex_lock(&player->stateLock);
            if (!player->pauseRequested || player->streamNeedsRestart) {
                pthread_mutex_unlock(&player->stateLock);
                break;
            }
            if (player->pendingRotateSteps == 0) {
                player->paused = true;
                player->pauseNotified = true;
                callbackReady = true;
                pthread_cond_broadcast(&player->stateCond);
                pthread_mutex_unlock(&player->stateLock);
                break;
            }
            pthread_mutex_unlock(&player->stateLock);
        }
        if (callbackReady && player->pausedCallback) {
            player->pausedCallback(player->pausedOpaque);
        }
    }

    bool waitedPaused = false;
    pthread_mutex_lock(&player->stateLock);
    while (!ignorePaused && player->paused && !photo_player_should_stop(player)) {
        waitedPaused = true;
        if (player->streamNeedsRestart) {
            break;
        }
        if (serviceRefresh && photo_player_take_zoom_refresh_request_locked(player)) {
            pthread_mutex_unlock(&player->stateLock);
            int refreshRet;
            if (renderLockHeld) {
                refreshRet = photo_player_ensure_zoom_snapshot_and_present_locked(player);
            } else {
                pthread_mutex_lock(&player->renderLock);
                refreshRet = photo_player_ensure_zoom_snapshot_and_present_locked(player);
                pthread_mutex_unlock(&player->renderLock);
            }
            if (refreshRet < 0) {
                printf("[photo_effect] paused zoom refresh failed ret=%d\n", refreshRet);
            }
            pthread_mutex_lock(&player->stateLock);
            continue;
        }
        if (serviceRefresh && photo_player_take_refresh_request_locked(player)) {
            if (player->streamPresentActive) {
                photo_player_request_stream_restart_locked(player, true);
                break;
            }
            pthread_mutex_unlock(&player->stateLock);
            int refreshRet = photo_player_render_static_for_refresh(player, renderLockHeld);
            if (refreshRet < 0) {
                printf("[photo_effect] paused refresh failed ret=%d\n", refreshRet);
            }
            pthread_mutex_lock(&player->stateLock);
            continue;
        }
        pthread_cond_wait(&player->stateCond, &player->stateLock);
    }
    int ret = photo_player_should_stop(player) ? -ECANCELED : 0;
    if (ret == 0 && waitedPaused && resumedFromPause) {
        *resumedFromPause = true;
    }
    pthread_mutex_unlock(&player->stateLock);
    return ret;
}

static int photo_player_wait_if_paused(HsvcAvPhotoPlayer *player, bool ignorePaused)
{
    return photo_player_wait_if_paused_ex(player, ignorePaused, true, false, NULL);
}

static int photo_player_wait_stream_pause(HsvcAvPhotoPlayer *player, bool ignorePaused)
{
    bool resumedFromPause = false;
    int ret = photo_player_wait_if_paused_ex(player, ignorePaused, true, true, &resumedFromPause);

    if (ret != 0) {
        return ret;
    }

    pthread_mutex_lock(&player->stateLock);
    bool needsRestart = player->streamNeedsRestart;
    if (needsRestart) {
        player->streamNeedsRestart = false;
        player->paused = false;
        player->pauseRequested = false;
        player->pauseNotified = false;
        pthread_cond_broadcast(&player->stateCond);
    }
    pthread_mutex_unlock(&player->stateLock);

    if (needsRestart || resumedFromPause) {
        if (player->zoomSnapshotActive) {
            photo_player_free_current(player);
            player->zoomSnapshotActive = false;
        }
    }
    if (needsRestart) {
        return HSVC_AV_PHOTO_PLAY_RESTART_REQUESTED;
    }
    return 0;
}

static int photo_player_finish_play(HsvcAvPhotoPlayer *player, int ret)
{
    if (!player || !player->stateInitialized) {
        return ret;
    }

    if (ret >= 0) {
        ret = photo_player_wait_if_paused(player, false);
    }
    pthread_mutex_lock(&player->stateLock);
    player->playing = false;
    player->pauseRequested = false;
    player->paused = false;
    player->pauseNotified = false;
    player->playFinished = true;
    player->rotateOverride = false;
    player->pendingRotateSteps = 0;
    player->refreshRequested = false;
    player->zoomRefreshRequested = false;
    player->effectInProgress = false;
    player->deferredZoomRefresh = false;
    player->streamNeedsRestart = false;
    player->pauseAfterStreamRestart = false;
    player->streamPresentActive = false;
    pthread_cond_broadcast(&player->stateCond);
    pthread_mutex_unlock(&player->stateLock);
    return ret;
}

static void photo_make_timeout(struct timespec *ts, int timeoutMs)
{
    clock_gettime(CLOCK_REALTIME, ts);
    ts->tv_sec += timeoutMs / 1000;
    ts->tv_nsec += (long)(timeoutMs % 1000) * 1000000L;
    if (ts->tv_nsec >= 1000000000L) {
        ts->tv_sec++;
        ts->tv_nsec -= 1000000000L;
    }
}

static int64_t photo_trace_now_us(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (int64_t)ts.tv_sec * 1000000LL + (int64_t)(ts.tv_nsec / 1000L);
}

static int sleep_ms_interruptible(HsvcAvPhotoPlayer *player, int ms, bool ignorePaused)
{
    if (ms <= 0) {
        return photo_player_should_stop(player) ? -ECANCELED : 0;
    }
    while (ms > 0) {
        int ret = photo_player_wait_if_paused(player, ignorePaused);
        if (ret < 0) {
            return ret;
        }
        if (photo_player_should_stop(player)) {
            return -ECANCELED;
        }
        int step = ms > 20 ? 20 : ms;
        usleep((useconds_t)step * 1000U);
        ms -= step;
    }
    return photo_player_wait_if_paused(player, ignorePaused);
}

static HsvcAvPhotoSurfaceFormat photo_fb_normalize_format(HsvcAvPhotoSurfaceFormat format)
{
    return format == HSVC_AV_PHOTO_SURFACE_RGB565 ? HSVC_AV_PHOTO_SURFACE_RGB565 :
        HSVC_AV_PHOTO_SURFACE_BGRA8888;
}

static HsvcAvPhotoSurfaceFormat photo_anim_surface_format(void)
{
    return photo_fb_normalize_format((HsvcAvPhotoSurfaceFormat)HSVC_AV_PHOTO_ANIM_SURFACE_FORMAT);
}

#if HSVC_AV_PHOTO_ENABLE_DEFAULT_FB_SINK
static int photo_fb_format_bpp(HsvcAvPhotoSurfaceFormat format)
{
    return photo_fb_normalize_format(format) == HSVC_AV_PHOTO_SURFACE_RGB565 ? 2 : 4;
}

static int photo_fb_format_pitch(int width, HsvcAvPhotoSurfaceFormat format)
{
    return width * photo_fb_format_bpp(format);
}

static size_t photo_fb_format_size(int width, int height, HsvcAvPhotoSurfaceFormat format)
{
    return (size_t)photo_fb_format_pitch(width, format) * (size_t)height;
}

static HsvcAvPhotoSurfaceFormat photo_fb_config_page_format(const HsvcAvPhotoFbSink *sink, int index)
{
    if (index == 0 || (sink && sink->bgraTempPages)) {
        return HSVC_AV_PHOTO_SURFACE_BGRA8888;
    }
    return photo_anim_surface_format();
}

static void photo_fb_configure_page_formats(HsvcAvPhotoFbSink *sink)
{
    if (!sink) {
        return;
    }
    for (int i = 0; i < HSVC_AV_PHOTO_FB_MAX_PAGES; ++i) {
        HsvcAvPhotoSurfaceFormat format = photo_fb_config_page_format(sink, i);
        sink->pageFormats[i] = format;
        sink->pagePitches[i] = photo_fb_format_pitch(sink->width, format);
        sink->pageSizes[i] = photo_fb_format_size(sink->width, sink->height, format);
    }
    sink->pitch = sink->pagePitches[0];
    sink->pageSize = sink->pageSizes[0];
    sink->size = sink->pageSizes[0];
}

static size_t photo_fb_page_size(int pitch, int height)
{
    return (size_t)pitch * (size_t)height;
}

static int photo_fb_alloc_page(HsvcAvPhotoFbSink *sink, int index)
{
    if (!sink || index < 0 || index >= HSVC_AV_PHOTO_FB_MAX_PAGES || sink->pageSizes[index] == 0) {
        return -EINVAL;
    }
    if (sink->pagePixels[index]) {
        return 0;
    }

    void *pixels = mmz_memalign(0, 32, sink->pageSizes[index]);
    if (!pixels) {
        return -ENOMEM;
    }
    memset(pixels, 0, sink->pageSizes[index]);
    sink->pagePixels[index] = (uint8_t *)pixels;
    sink->ownsPagePixels[index] = true;
    PHOTO_FB_TRACE("alloc page=%d ptr=%p size=%zu pitch=%d format=%d", index, pixels, sink->pageSizes[index],
        sink->pagePitches[index], sink->pageFormats[index]);
    if (index == 0) {
        sink->pixels = (uint8_t *)pixels;
        sink->size = sink->pageSizes[index];
    }
    return 0;
}

static void photo_fb_release_temp_pages(HsvcAvPhotoFbSink *sink)
{
    if (!sink) {
        return;
    }
    for (int i = 1; i < HSVC_AV_PHOTO_FB_MAX_PAGES; ++i) {
        if (sink->ownsPagePixels[i] && sink->pagePixels[i]) {
            PHOTO_FB_TRACE("release temp page=%d ptr=%p", i, sink->pagePixels[i]);
            mmz_free(0, sink->pagePixels[i]);
        }
        sink->pagePixels[i] = NULL;
        sink->ownsPagePixels[i] = false;
    }
}

static void photo_fb_release(HsvcAvPhotoFbSink *sink)
{
    if (!sink) {
        return;
    }
    photo_fb_stop_display_thread(sink);
    if (sink->copyCtxInitialized) {
        hsvc_av_photo_effect_context_deinit(&sink->copyCtx);
    }
    if (sink->lockInitialized) {
        pthread_cond_destroy(&sink->cond);
        pthread_mutex_destroy(&sink->lock);
    }
    if (sink->displayIoLockInitialized) {
        pthread_mutex_destroy(&sink->displayIoLock);
    }
    for (int i = 0; i < HSVC_AV_PHOTO_FB_MAX_PAGES; ++i) {
        if (sink->ownsPagePixels[i] && sink->pagePixels[i]) {
            PHOTO_FB_TRACE("release page=%d ptr=%p", i, sink->pagePixels[i]);
            mmz_free(0, sink->pagePixels[i]);
        }
    }
    if (sink->fd >= 0) {
        close(sink->fd);
    }
    memset(sink, 0, sizeof(*sink));
    sink->fd = -1;
}

static void photo_fb_flush(HsvcAvPhotoFbSink *sink)
{
    if (!sink || !sink->pixels || sink->size == 0) {
        return;
    }
#if defined(__HCRTOS__)
    flush_cache(sink->pixels, sink->size);
    cache_invalidate(sink->pixels, sink->size);
#elif defined(__linux__)
    hsvc_mmz_cache_clean(sink->pixels, sink->size);
#else
    (void)sink;
#endif
}

static int photo_fb_set_scale(HsvcAvPhotoFbSink *sink, int width, int height, int targetWidth, int targetHeight)
{
    if (!sink || sink->fd < 0 || width <= 0 || height <= 0 || targetWidth <= 0 || targetHeight <= 0) {
        return -EINVAL;
    }

#ifdef HCFBIOSET_SCALE
    if (width > UINT16_MAX || height > UINT16_MAX ||
        targetWidth > UINT16_MAX || targetHeight > UINT16_MAX) {
        return -EINVAL;
    }
    hcfb_scale_t scale_param = {
        (uint16_t)width,
        (uint16_t)height,
        (uint16_t)targetWidth,
        (uint16_t)targetHeight,
    };
    if (ioctl(sink->fd, HCFBIOSET_SCALE, &scale_param) < 0) {
        return -errno;
    }
#else
    (void)width;
    (void)height;
    (void)targetWidth;
    (void)targetHeight;
#endif
    sink->targetWidth = targetWidth;
    sink->targetHeight = targetHeight;
    return 0;
}

static int photo_fb_set_viewport(HsvcAvPhotoFbSink *sink, int x, int y, int width, int height)
{
    if (!sink || sink->fd < 0 || width <= 0 || height <= 0) {
        return -EINVAL;
    }

#ifdef HCFBIOSET_SET_VIEWPORT
    hcfb_viewport_t viewport = {
        .x = x,
        .y = y,
        .width = (uint16_t)width,
        .height = (uint16_t)height,
        .enable = true,
        .apply_now = true,
    };
    if (ioctl(sink->fd, HCFBIOSET_SET_VIEWPORT, &viewport) < 0) {
        return -errno;
    }
#else
    (void)x;
    (void)y;
    (void)width;
    (void)height;
#endif
    return 0;
}

static int photo_fb_update_display_rect(HsvcAvPhotoFbSink *sink, int renderWidth, int renderHeight,
    int viewportX, int viewportY, int viewportW, int viewportH)
{
    int ret = photo_fb_set_scale(sink, renderWidth, renderHeight, viewportW, viewportH);
    if (ret < 0) {
        return ret;
    }
    return photo_fb_set_viewport(sink, viewportX, viewportY, viewportW, viewportH);
}

static void photo_fb_invalidate_surface(HsvcAvPhotoFbSink *sink, const HsvcAvPhotoSurface *surface)
{
    if (!surface || !surface->pixels || surface->pitch <= 0 || surface->height <= 0) {
        return;
    }
#if defined(__HCRTOS__)
    cache_invalidate(surface->pixels, (uint32_t)photo_fb_page_size(surface->pitch, surface->height));
#elif defined(__linux__)
    (void)sink;
    hsvc_mmz_cache_clean(surface->pixels, photo_fb_page_size(surface->pitch, surface->height));
#else
    (void)sink;
#endif
}

static uint8_t *photo_fb_page_ptr(HsvcAvPhotoFbSink *sink, int index)
{
    if (!sink || index < 0 || index >= sink->pageCount || sink->pageSize == 0) {
        return NULL;
    }
    return sink->pagePixels[index];
}

static int photo_fb_page_index(HsvcAvPhotoFbSink *sink, const HsvcAvPhotoSurface *surface)
{
    if (!sink || !surface || !surface->pixels || sink->pageSize == 0) {
        return -EINVAL;
    }
    for (int i = 0; i < sink->pageCount; ++i) {
        if (surface->pixels == sink->pagePixels[i]) {
            return i;
        }
    }
    return -EINVAL;
}

static int photo_fb_wait_vsync(HsvcAvPhotoFbSink *sink)
{
    if (!sink || sink->fd < 0) {
        return -EINVAL;
    }
#ifdef FBIO_WAITFORVSYNC
    uint32_t vsync = 0;
    if (ioctl(sink->fd, FBIO_WAITFORVSYNC, &vsync) < 0) {
        return -errno;
    }
#endif
    return 0;
}

static void photo_fb_reset_page_states_locked(HsvcAvPhotoFbSink *sink)
{
    sink->readyCount = 0;
    sink->displayBusy = false;
    sink->nextReadySeq = 1;
    sink->frontIndex = 0;
    for (int i = 0; i < HSVC_AV_PHOTO_FB_MAX_PAGES; ++i) {
        sink->pageStates[i] = HSVC_AV_PHOTO_FB_PAGE_FREE;
        sink->pageSkipPreVsync[i] = false;
        sink->readySeq[i] = 0;
    }
    if (sink->pageCount > 0) {
        sink->pageStates[0] = HSVC_AV_PHOTO_FB_PAGE_DISPLAYING;
    }
}

static int photo_fb_oldest_ready_page_locked(HsvcAvPhotoFbSink *sink)
{
    int index = -1;
    uint32_t oldestSeq = 0;
    for (int i = 0; i < sink->pageCount; ++i) {
        if (sink->pageStates[i] != HSVC_AV_PHOTO_FB_PAGE_READY) {
            continue;
        }
        if (index < 0 || sink->readySeq[i] < oldestSeq) {
            index = i;
            oldestSeq = sink->readySeq[i];
        }
    }
    return index;
}

static int photo_fb_free_page_locked(HsvcAvPhotoFbSink *sink)
{
    for (int i = 1; i < sink->pageCount; ++i) {
        if (sink->pagePixels[i] && sink->pageStates[i] == HSVC_AV_PHOTO_FB_PAGE_FREE) {
            return i;
        }
    }
    for (int i = 1; i < sink->pageCount; ++i) {
        if (!sink->pagePixels[i] && sink->pageStates[i] == HSVC_AV_PHOTO_FB_PAGE_FREE) {
            return i;
        }
    }
    return -1;
}

static void photo_fb_set_var_format_fields(struct fb_var_screeninfo *vinfo, HsvcAvPhotoSurfaceFormat format)
{
    if (!vinfo) {
        return;
    }
    if (photo_fb_normalize_format(format) == HSVC_AV_PHOTO_SURFACE_RGB565) {
        vinfo->bits_per_pixel = 16;
        vinfo->red.offset = 11;
        vinfo->red.length = 5;
        vinfo->green.offset = 5;
        vinfo->green.length = 6;
        vinfo->blue.offset = 0;
        vinfo->blue.length = 5;
        vinfo->transp.offset = 0;
        vinfo->transp.length = 0;
    } else {
        vinfo->bits_per_pixel = 32;
        vinfo->red.offset = 16;
        vinfo->red.length = 8;
        vinfo->green.offset = 8;
        vinfo->green.length = 8;
        vinfo->blue.offset = 0;
        vinfo->blue.length = 8;
        vinfo->transp.offset = 24;
        vinfo->transp.length = 8;
    }
    vinfo->red.msb_right = 0;
    vinfo->green.msb_right = 0;
    vinfo->blue.msb_right = 0;
    vinfo->transp.msb_right = 0;
}

static bool photo_fb_var_matches_page_format(const HsvcAvPhotoFbSink *sink, const struct fb_var_screeninfo *vinfo,
    int index)
{
    if (!sink || !vinfo || index < 0 || index >= sink->pageCount) {
        return false;
    }
    struct fb_var_screeninfo expected = *vinfo;
    expected.xres = (uint32_t)sink->width;
    expected.yres = (uint32_t)sink->height;
    expected.xres_virtual = (uint32_t)sink->width;
    expected.yres_virtual = (uint32_t)sink->height;
    expected.xoffset = 0;
    expected.yoffset = 0;
    photo_fb_set_var_format_fields(&expected, sink->pageFormats[index]);

    return vinfo->xres == expected.xres &&
        vinfo->yres == expected.yres &&
        vinfo->xres_virtual == expected.xres_virtual &&
        vinfo->yres_virtual == expected.yres_virtual &&
        vinfo->bits_per_pixel == expected.bits_per_pixel &&
        vinfo->red.offset == expected.red.offset &&
        vinfo->red.length == expected.red.length &&
        vinfo->green.offset == expected.green.offset &&
        vinfo->green.length == expected.green.length &&
        vinfo->blue.offset == expected.blue.offset &&
        vinfo->blue.length == expected.blue.length &&
        vinfo->transp.offset == expected.transp.offset &&
        vinfo->transp.length == expected.transp.length;
}

static int photo_fb_apply_var_format(HsvcAvPhotoFbSink *sink, int index)
{
    if (!sink || sink->fd < 0 || index < 0 || index >= sink->pageCount) {
        return -EINVAL;
    }
    if (photo_fb_var_matches_page_format(sink, &sink->vinfo, index)) {
        return 0;
    }
    struct fb_var_screeninfo vinfo = sink->vinfo;
    vinfo.xres = (uint32_t)sink->width;
    vinfo.yres = (uint32_t)sink->height;
    vinfo.xres_virtual = (uint32_t)sink->width;
    vinfo.yres_virtual = (uint32_t)sink->height;
    vinfo.xoffset = 0;
    vinfo.yoffset = 0;
    photo_fb_set_var_format_fields(&vinfo, sink->pageFormats[index]);
    if (ioctl(sink->fd, FBIOPUT_VSCREENINFO, &vinfo) < 0) {
        return -errno;
    }
    sink->vinfo = vinfo;
    return 0;
}

static int photo_fb_pan_page_ex(HsvcAvPhotoFbSink *sink, int index, bool waitBeforePan)
{
    if (!sink || sink->fd < 0 || index < 0 || index >= sink->pageCount) {
        return -EINVAL;
    }
    uint8_t *pixels = photo_fb_page_ptr(sink, index);
    if (!pixels || sink->pageSizes[index] == 0 || sink->pagePitches[index] <= 0) {
        PHOTO_FB_TRACE("pan invalid page=%d ptr=%p page_size=%zu pitch=%d", index, pixels,
            sink->pageSizes[index], sink->pagePitches[index]);
        return -EINVAL;
    }
    if (waitBeforePan) {
        int ret = photo_fb_wait_vsync(sink);
        if (ret < 0) {
            PHOTO_FB_TRACE("pre pan vsync failed page=%d ret=%d", index, ret);
            return ret;
        }
    }
    int ret = photo_fb_apply_var_format(sink, index);
    if (ret < 0) {
        PHOTO_FB_TRACE("put vinfo failed page=%d format=%d ret=%d", index, sink->pageFormats[index], ret);
        return ret;
    }

#if HSVC_AV_PHOTO_HAS_HCFB_PUT_FIX
    struct fb_fix_screeninfo finfo = sink->finfo;
    unsigned long phys = (unsigned long)PHY_ADDR(pixels);
    finfo.smem_start = phys;
    finfo.smem_len = (uint32_t)sink->pageSizes[index];
    finfo.line_length = (uint32_t)sink->pagePitches[index];
    if (ioctl(sink->fd, HCFBIOPUT_FSCREENINFO, &finfo) < 0) {
        PHOTO_FB_TRACE("put finfo failed page=%d ptr=%p phys=0x%lx size=%zu pitch=%d errno=%d", index, pixels,
            phys, sink->pageSizes[index], sink->pagePitches[index], errno);
        return -errno;
    }
    sink->finfo = finfo;
#else
    PHOTO_FB_TRACE("put finfo unsupported page=%d ptr=%p", index, pixels);
    return -ENOSYS;
#endif
    sink->vinfo.xoffset = 0;
    sink->vinfo.yoffset = 0;
    PHOTO_FB_TRACE("pan page=%d ptr=%p phys=0x%lx", index, pixels, phys);
    return 0;
}

static int photo_fb_pan_page(HsvcAvPhotoFbSink *sink, int index)
{
    return photo_fb_pan_page_ex(sink, index, true);
}

static void *photo_fb_display_thread(void *arg)
{
    HsvcAvPhotoFbSink *sink = (HsvcAvPhotoFbSink *)arg;
    while (true) {
        pthread_mutex_lock(&sink->lock);
        while (!sink->displayThreadStop && sink->readyCount == 0) {
            pthread_cond_wait(&sink->cond, &sink->lock);
        }
        if (sink->displayThreadStop) {
            pthread_mutex_unlock(&sink->lock);
            break;
        }

        int page = photo_fb_oldest_ready_page_locked(sink);
        if (page < 0) {
            PHOTO_FB_TRACE("display wake no ready ready=%d front=%d busy=%d", sink->readyCount,
                sink->frontIndex, sink->displayBusy ? 1 : 0);
            pthread_mutex_unlock(&sink->lock);
            continue;
        }
        int previous = sink->frontIndex;
        uint32_t generation = sink->displayGeneration;
        bool waitBeforePan = !sink->pageSkipPreVsync[page];
        sink->pageSkipPreVsync[page] = false;
        sink->pageStates[page] = HSVC_AV_PHOTO_FB_PAGE_DISPLAYING;
        sink->readySeq[page] = 0;
        sink->readyCount--;
        sink->displayBusy = true;
        pthread_mutex_unlock(&sink->lock);

        pthread_mutex_lock(&sink->displayIoLock);
        int ret = photo_fb_pan_page_ex(sink, page, waitBeforePan);
        if (ret == 0) {
            PHOTO_FB_TRACE("display page=%d wait vsync ready=%d gen=%u", page, sink->readyCount, generation);
            ret = photo_fb_wait_vsync(sink);
        }
        PHOTO_FB_TRACE("display page=%d done ret=%d gen=%u", page, ret, generation);

        pthread_mutex_lock(&sink->lock);
        if (generation != sink->displayGeneration) {
            if (page >= 0 && page < sink->pageCount &&
                sink->pageStates[page] == HSVC_AV_PHOTO_FB_PAGE_DISPLAYING) {
                sink->pageStates[page] = HSVC_AV_PHOTO_FB_PAGE_FREE;
            }
        } else if (ret == 0) {
            if (previous >= 0 && previous < sink->pageCount && previous != page &&
                sink->pageStates[previous] == HSVC_AV_PHOTO_FB_PAGE_DISPLAYING) {
                sink->pageStates[previous] = HSVC_AV_PHOTO_FB_PAGE_FREE;
            }
            sink->frontIndex = page;
        } else {
            sink->pageStates[page] = HSVC_AV_PHOTO_FB_PAGE_FREE;
            if (previous >= 0 && previous < sink->pageCount) {
                sink->frontIndex = previous;
            }
        }
        sink->displayBusy = false;
        PHOTO_FB_TRACE("display state page=%d ret=%d ready=%d front=%d busy=%d gen=%u", page, ret,
            sink->readyCount, sink->frontIndex, sink->displayBusy ? 1 : 0, sink->displayGeneration);
        pthread_cond_broadcast(&sink->cond);
        pthread_mutex_unlock(&sink->lock);
        pthread_mutex_unlock(&sink->displayIoLock);
    }
    return NULL;
}

static int photo_fb_start_display_thread(HsvcAvPhotoFbSink *sink)
{
    if (!sink || sink->displayThreadStarted) {
        return 0;
    }
    sink->displayThreadStop = false;

    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, HSVC_AV_PHOTO_THREAD_STACK_SIZE);
    int ret = pthread_create(&sink->displayThread, &attr, photo_fb_display_thread, sink);
    pthread_attr_destroy(&attr);
    if (ret != 0) {
        return -ret;
    }
    sink->displayThreadStarted = true;
    return 0;
}

static void photo_fb_stop_display_thread(HsvcAvPhotoFbSink *sink)
{
    if (!sink || !sink->displayThreadStarted || !sink->lockInitialized) {
        return;
    }
    PHOTO_FB_TRACE("stop display thread");
    pthread_mutex_lock(&sink->lock);
    sink->displayThreadStop = true;
    pthread_cond_broadcast(&sink->cond);
    pthread_mutex_unlock(&sink->lock);
    pthread_join(sink->displayThread, NULL);
    sink->displayThreadStarted = false;
    PHOTO_FB_TRACE("display thread stopped");
}

static int photo_fb_wait_idle(HsvcAvPhotoFbSink *sink)
{
    if (!sink || !sink->lockInitialized) {
        return -EINVAL;
    }
    pthread_mutex_lock(&sink->lock);
    while (sink->readyCount > 0 || sink->displayBusy) {
        pthread_cond_wait(&sink->cond, &sink->lock);
    }
    pthread_mutex_unlock(&sink->lock);
    return 0;
}

static int photo_fb_cancel_ready_pages(HsvcAvPhotoFbSink *sink)
{
    if (!sink || !sink->lockInitialized) {
        return -EINVAL;
    }

    pthread_mutex_lock(&sink->lock);
    int dropped = 0;
    for (int i = 1; i < sink->pageCount; ++i) {
        if (sink->pageStates[i] == HSVC_AV_PHOTO_FB_PAGE_READY) {
            sink->pageStates[i] = HSVC_AV_PHOTO_FB_PAGE_FREE;
            sink->pageSkipPreVsync[i] = false;
            sink->readySeq[i] = 0;
            dropped++;
        }
    }
    sink->readyCount = 0;
    if (dropped > 0) {
        PHOTO_FB_TRACE("static present drop ready=%d", dropped);
        pthread_cond_broadcast(&sink->cond);
    }
    PHOTO_FB_TRACE("static present display_busy=%d front=%d gen=%u", sink->displayBusy ? 1 : 0,
        sink->frontIndex, sink->displayGeneration);
    pthread_mutex_unlock(&sink->lock);
    return 0;
}

static int photo_fb_reset_pages(HsvcAvPhotoFbSink *sink)
{
    if (!sink || sink->fd < 0 || !sink->pixels || sink->size == 0 || sink->pageCount < 1) {
        return -EINVAL;
    }

    if (sink->lockInitialized) {
        photo_fb_wait_idle(sink);
    }
    memset(sink->pixels, 0, sink->pageSize);
    photo_fb_flush(sink);
    int ret = photo_fb_pan_page(sink, 0);
    if (ret < 0) {
        return ret;
    }
    ret = photo_fb_wait_vsync(sink);
    if (ret < 0) {
        return ret;
    }
    if (sink->lockInitialized) {
        pthread_mutex_lock(&sink->lock);
        photo_fb_reset_page_states_locked(sink);
        pthread_cond_broadcast(&sink->cond);
        pthread_mutex_unlock(&sink->lock);
    }
    photo_fb_release_temp_pages(sink);
    return 0;
}

static void photo_fb_get_front_surface(HsvcAvPhotoFbSink *sink, HsvcAvPhotoSurface *surface)
{
    if (!surface) {
        return;
    }
    memset(surface, 0, sizeof(*surface));
    if (!sink || !sink->pixels) {
        return;
    }
    surface->width = sink->width;
    surface->height = sink->height;
    surface->pitch = sink->pitch;
    surface->format = HSVC_AV_PHOTO_SURFACE_BGRA8888;
    surface->pixels = sink->pixels;
}

static int photo_fb_present_static_surface(HsvcAvPhotoFbSink *sink, const HsvcAvPhotoSurface *surface,
    HsvcAvPhotoSurface *frontOut)
{
    if (!sink || !surface || !surface->pixels || !sink->copyCtxInitialized) {
        PHOTO_FB_TRACE("static present invalid sink=%p surface=%p surface_pixels=%p copy_ctx=%d", sink, surface,
            surface ? surface->pixels : NULL, sink ? (sink->copyCtxInitialized ? 1 : 0) : 0);
        return -EINVAL;
    }
    PHOTO_FB_TRACE("static present begin src=%p front=%p", surface->pixels, sink->pixels);
    int ret = photo_fb_cancel_ready_pages(sink);
    if (ret < 0) {
        PHOTO_FB_TRACE("static present cancel ready ret=%d", ret);
        return ret;
    }

    pthread_mutex_lock(&sink->displayIoLock);

    HsvcAvPhotoSurface front = {0};
    photo_fb_get_front_surface(sink, &front);
    if (!front.pixels || front.width != surface->width || front.height != surface->height) {
        PHOTO_FB_TRACE("static present size mismatch front=%p %dx%d surface=%p %dx%d", front.pixels,
            front.width, front.height, surface->pixels, surface->width, surface->height);
        pthread_mutex_unlock(&sink->displayIoLock);
        return -EINVAL;
    }
    if (front.pixels != surface->pixels) {
        ret = hsvc_av_photo_surface_blit_with_context(&sink->copyCtx, surface, &front, 0, 0);
        if (ret < 0) {
            PHOTO_FB_TRACE("static present blit ret=%d src=%p dst=%p", ret, surface->pixels, front.pixels);
            pthread_mutex_unlock(&sink->displayIoLock);
            return ret;
        }
    }
    photo_fb_invalidate_surface(sink, &front);
    ret = photo_fb_pan_page(sink, 0);
    if (ret == 0) {
        ret = photo_fb_wait_vsync(sink);
    }
    if (ret < 0) {
        PHOTO_FB_TRACE("static present pan front ret=%d", ret);
        pthread_mutex_unlock(&sink->displayIoLock);
        return ret;
    }

    if (sink->lockInitialized) {
        pthread_mutex_lock(&sink->lock);
        sink->displayGeneration++;
        photo_fb_reset_page_states_locked(sink);
        pthread_cond_broadcast(&sink->cond);
        pthread_mutex_unlock(&sink->lock);
    }
    photo_fb_release_temp_pages(sink);
    pthread_mutex_unlock(&sink->displayIoLock);
    if (frontOut) {
        *frontOut = front;
    }
    PHOTO_FB_TRACE("static present front ptr=%p", front.pixels);
    return 0;
}

static int photo_fb_blank(HsvcAvPhotoFbSink *sink, int blank)
{
    if (!sink || sink->fd < 0) {
        return -EINVAL;
    }
#ifdef FBIOBLANK
    if (ioctl(sink->fd, FBIOBLANK, blank) < 0) {
        return -errno;
    }
    return 0;
#else
    (void)blank;
    return 0;
#endif
}
#endif

static int photo_grid_slot_count(HsvcPhotoMultiGridMode mode)
{
    switch (mode) {
    case HSVC_PHOTO_GRID_2:
        return 2;
    case HSVC_PHOTO_GRID_3:
        return 3;
    case HSVC_PHOTO_GRID_4:
        return 4;
    case HSVC_PHOTO_GRID_9:
        return 9;
    case HSVC_PHOTO_GRID_1:
    default:
        return 1;
    }
}

static void photo_grid_dimensions(HsvcPhotoMultiGridMode mode, int width, int height, int *cols, int *rows)
{
    switch (mode) {
    case HSVC_PHOTO_GRID_2:
        *cols = width >= height ? 2 : 1;
        *rows = width >= height ? 1 : 2;
        break;
    case HSVC_PHOTO_GRID_3:
        *cols = width >= height ? 3 : 1;
        *rows = width >= height ? 1 : 3;
        break;
    case HSVC_PHOTO_GRID_4:
        *cols = 2;
        *rows = 2;
        break;
    case HSVC_PHOTO_GRID_9:
        *cols = 3;
        *rows = 3;
        break;
    case HSVC_PHOTO_GRID_1:
    default:
        *cols = 1;
        *rows = 1;
        break;
    }
}

static void photo_grid_cell_rect(HsvcPhotoMultiGridMode mode, int outputWidth, int outputHeight, int slot,
    int *x, int *y, int *w, int *h)
{
    int cols = 1;
    int rows = 1;
    photo_grid_dimensions(mode, outputWidth, outputHeight, &cols, &rows);
    int col = slot % cols;
    int row = slot / cols;
    int x0 = outputWidth * col / cols;
    int x1 = outputWidth * (col + 1) / cols;
    int y0 = outputHeight * row / rows;
    int y1 = outputHeight * (row + 1) / rows;
    *x = x0;
    *y = y0;
    *w = x1 - x0;
    *h = y1 - y0;
}

static int photo_grid_visual_slot_to_storage_slot(HsvcAvPhotoPlayer *player, int visualSlot)
{
    if (!player) {
        return 0;
    }

    int slotCount = photo_grid_slot_count(player->gridMode);
    if (slotCount <= 1) {
        return 0;
    }

    int storageCols = 1;
    int storageRows = 1;
    photo_grid_dimensions(player->gridMode, player->outputWidth, player->outputHeight, &storageCols, &storageRows);
    if (storageCols <= 0 || storageRows <= 0) {
        return visualSlot % slotCount;
    }

    int mirror = hsvc_av_photo_player_get_mirror_type(player);
    int rotate = photo_player_normalize_rotate(hsvc_av_photo_player_get_render_rotate_type(player));
    if (mirror == 1 || mirror == 2) {
        rotate = (4 - rotate) & 3;
    }
    int visualCols = storageCols;
    int visualRows = storageRows;
    if (rotate == HSVC_AV_PHOTO_ROTATE_90 || rotate == HSVC_AV_PHOTO_ROTATE_270) {
        visualCols = storageRows;
        visualRows = storageCols;
    }
    if (visualCols <= 0 || visualRows <= 0) {
        return visualSlot % slotCount;
    }

    visualSlot %= slotCount;
    int visualCol = visualSlot % visualCols;
    int visualRow = visualSlot / visualCols;
    if (mirror == 1 || mirror == 3) {
        visualCol = visualCols - 1 - visualCol;
    }
    if (mirror == 2 || mirror == 3) {
        visualRow = visualRows - 1 - visualRow;
    }
    int storageCol = visualCol;
    int storageRow = visualRow;

    switch (rotate) {
    case HSVC_AV_PHOTO_ROTATE_90:
        storageCol = storageCols - 1 - visualRow;
        storageRow = visualCol;
        break;
    case HSVC_AV_PHOTO_ROTATE_180:
        storageCol = storageCols - 1 - visualCol;
        storageRow = storageRows - 1 - visualRow;
        break;
    case HSVC_AV_PHOTO_ROTATE_270:
        storageCol = visualRow;
        storageRow = storageRows - 1 - visualCol;
        break;
    case HSVC_AV_PHOTO_ROTATE_0:
    default:
        break;
    }

    if (storageCol < 0 || storageCol >= storageCols || storageRow < 0 || storageRow >= storageRows) {
        return visualSlot;
    }
    return storageRow * storageCols + storageCol;
}

static void photo_player_free_grid_slots(HsvcAvPhotoPlayer *player)
{
    for (int i = 0; i < HSVC_AV_PHOTO_GRID_MAX_SLOTS; ++i) {
        hsvc_av_photo_surface_free(&player->slots[i]);
    }
    hsvc_av_photo_surface_free(&player->gridCanvas);
    player->nextGridSlot = 0;
}

static void photo_player_free_current(HsvcAvPhotoPlayer *player)
{
    if (!player) {
        return;
    }
    if (player->currentFromCache) {
        memset(&player->current, 0, sizeof(player->current));
        player->currentFromCache = false;
        player->currentOwnedBySink = false;
        player->currentHeldForTransition = false;
        player->currentHeldUri[0] = '\0';
        player->zoomSnapshotActive = false;
        return;
    }
    if (!player->currentOwnedBySink) {
        hsvc_av_photo_surface_free(&player->current);
    } else {
        memset(&player->current, 0, sizeof(player->current));
    }
    player->currentOwnedBySink = false;
    player->currentHeldForTransition = false;
    player->currentHeldUri[0] = '\0';
    player->zoomSnapshotActive = false;
}

static bool photo_surface_matches_format(const HsvcAvPhotoSurface *surface, int width, int height,
    HsvcAvPhotoSurfaceFormat format)
{
    return surface && surface->pixels && surface->width == width && surface->height == height &&
        photo_fb_normalize_format(surface->format) == photo_fb_normalize_format(format);
}

static bool photo_surface_matches(const HsvcAvPhotoSurface *surface, int width, int height)
{
    return surface && surface->pixels && surface->width == width && surface->height == height;
}

#if HSVC_AV_PHOTO_ENABLE_DEFAULT_FB_SINK
static void photo_fb_discard_render_surface(const HsvcAvPhotoSurface *surface)
{
    HsvcAvPhotoFbSink *sink = &g_photoFbSink;
    if (!surface || !sink->lockInitialized) {
        return;
    }
    pthread_mutex_lock(&sink->lock);
    int pageIndex = photo_fb_page_index(sink, surface);
    if (pageIndex >= 0 && sink->pageStates[pageIndex] == HSVC_AV_PHOTO_FB_PAGE_RENDERING) {
        sink->pageStates[pageIndex] = HSVC_AV_PHOTO_FB_PAGE_FREE;
        sink->pageSkipPreVsync[pageIndex] = false;
        pthread_cond_broadcast(&sink->cond);
    }
    pthread_mutex_unlock(&sink->lock);
}

static int photo_fb_present_render_surface_sync(const HsvcAvPhotoSurface *surface)
{
    HsvcAvPhotoFbSink *sink = &g_photoFbSink;
    if (!surface || !sink->lockInitialized) {
        return -EINVAL;
    }
    int pageIndex = photo_fb_page_index(sink, surface);
    if (pageIndex < 0) {
        return pageIndex;
    }

    photo_fb_invalidate_surface(sink, surface);
    pthread_mutex_lock(&sink->lock);
    if (sink->pageStates[pageIndex] != HSVC_AV_PHOTO_FB_PAGE_RENDERING) {
        pthread_mutex_unlock(&sink->lock);
        return -EINVAL;
    }
    int previous = sink->frontIndex;
    sink->pageStates[pageIndex] = HSVC_AV_PHOTO_FB_PAGE_DISPLAYING;
    sink->displayBusy = true;
    pthread_mutex_unlock(&sink->lock);

    pthread_mutex_lock(&sink->displayIoLock);
    /*
     * The page is not being scanned out yet, so a pre-pan vsync only adds one
     * full display interval to every effect frame. Wait for the flip itself
     * below, as the asynchronous stream path does.
     */
    int ret = photo_fb_pan_page_ex(sink, pageIndex, false);
    if (ret == 0) {
        ret = photo_fb_wait_vsync(sink);
    }

    pthread_mutex_lock(&sink->lock);
    if (ret == 0) {
        if (previous >= 0 && previous < sink->pageCount && previous != pageIndex &&
            sink->pageStates[previous] == HSVC_AV_PHOTO_FB_PAGE_DISPLAYING) {
            sink->pageStates[previous] = HSVC_AV_PHOTO_FB_PAGE_FREE;
        }
        sink->frontIndex = pageIndex;
    } else {
        sink->pageStates[pageIndex] = HSVC_AV_PHOTO_FB_PAGE_FREE;
        if (previous >= 0 && previous < sink->pageCount) {
            sink->frontIndex = previous;
        }
    }
    sink->displayBusy = false;
    pthread_cond_broadcast(&sink->cond);
    pthread_mutex_unlock(&sink->lock);
    pthread_mutex_unlock(&sink->displayIoLock);
    return ret;
}
#endif

static int photo_grid_prepare_canvas(HsvcAvPhotoPlayer *player, HsvcAvPhotoSurfaceFormat format)
{
    if (photo_surface_matches_format(&player->gridCanvas, player->outputWidth, player->outputHeight, format)) {
        return 0;
    }

    if (photo_surface_matches(&player->gridCanvas, player->outputWidth, player->outputHeight)) {
        hsvc_av_photo_surface_free(&player->gridCanvas);
    } else {
        photo_player_free_grid_slots(player);
    }
    int ret = hsvc_av_photo_surface_alloc_format(&player->gridCanvas, player->outputWidth, player->outputHeight,
        format);
    if (ret < 0) {
        return ret;
    }
    return hsvc_av_photo_surface_clear_with_context(&player->effectCtx, &player->gridCanvas);
}

static int photo_grid_update_canvas(HsvcAvPhotoPlayer *player, int activeSlot, const HsvcAvPhotoSurface *activeFrame)
{
    if (!activeFrame || !activeFrame->pixels) {
        return -EINVAL;
    }
    if (!photo_surface_matches(&player->gridCanvas, player->outputWidth, player->outputHeight)) {
        return -EINVAL;
    }

    int x;
    int y;
    int w;
    int h;
    photo_grid_cell_rect(player->gridMode, player->gridCanvas.width, player->gridCanvas.height, activeSlot, &x, &y,
        &w, &h);
    if (!photo_surface_matches(activeFrame, w, h)) {
        return -EINVAL;
    }
    return hsvc_av_photo_surface_blit_with_context(&player->effectCtx, activeFrame, &player->gridCanvas, x, y);
}

static int photo_grid_rebuild_canvas_format(HsvcAvPhotoPlayer *player, HsvcAvPhotoSurfaceFormat format)
{
    int ret = photo_grid_prepare_canvas(player, format);
    if (ret < 0) {
        return ret;
    }

    ret = hsvc_av_photo_surface_clear_with_context(&player->effectCtx, &player->gridCanvas);
    if (ret < 0) {
        return ret;
    }

    int slotCount = photo_grid_slot_count(player->gridMode);
    for (int slot = 0; slot < slotCount; ++slot) {
        const HsvcAvPhotoSurface *src = &player->slots[slot];
        if (!src->pixels) {
            continue;
        }
        int x;
        int y;
        int w;
        int h;
        photo_grid_cell_rect(player->gridMode, player->gridCanvas.width, player->gridCanvas.height, slot, &x, &y,
            &w, &h);
        if (!photo_surface_matches(src, w, h)) {
            continue;
        }
        ret = hsvc_av_photo_surface_blit_with_context(&player->effectCtx, src, &player->gridCanvas, x, y);
        if (ret < 0) {
            return ret;
        }
    }
    return 0;
}

static int photo_grid_rebuild_canvas(HsvcAvPhotoPlayer *player)
{
    return photo_grid_rebuild_canvas_format(player, HSVC_AV_PHOTO_SURFACE_BGRA8888);
}

static void photo_player_apply_multi_grid_mode_now(HsvcAvPhotoPlayer *player, HsvcPhotoMultiGridMode mode)
{
    if (!player) {
        return;
    }
    if (player->gridMode != mode) {
        photo_player_free_current(player);
        photo_player_free_grid_slots(player);
        if (player->decodeLockInitialized) {
            pthread_mutex_lock(&player->decodeLock);
            photo_cache_clear_all(player);
            pthread_mutex_unlock(&player->decodeLock);
        } else {
            photo_cache_clear_all(player);
        }
        photo_player_free_held_next(player);
    }
    player->gridMode = mode;
}

static void photo_player_set_pending_grid_mode(HsvcAvPhotoPlayer *player, HsvcPhotoMultiGridMode mode)
{
    if (!player || !player->stateInitialized) {
        return;
    }
    pthread_mutex_lock(&player->stateLock);
    player->pendingGridMode = mode;
    player->pendingGridModeValid = true;
    pthread_mutex_unlock(&player->stateLock);
}

static bool photo_player_take_pending_grid_mode(HsvcAvPhotoPlayer *player, HsvcPhotoMultiGridMode *mode)
{
    if (!player || !mode || !player->stateInitialized) {
        return false;
    }
    bool valid = false;
    pthread_mutex_lock(&player->stateLock);
    if (player->pendingGridModeValid) {
        *mode = player->pendingGridMode;
        player->pendingGridModeValid = false;
        valid = true;
    }
    pthread_mutex_unlock(&player->stateLock);
    return valid;
}

static void photo_player_clear_pending_grid_mode(HsvcAvPhotoPlayer *player)
{
    if (!player || !player->stateInitialized) {
        return;
    }
    pthread_mutex_lock(&player->stateLock);
    player->pendingGridModeValid = false;
    pthread_mutex_unlock(&player->stateLock);
}

static void photo_player_apply_pending_grid_mode(HsvcAvPhotoPlayer *player)
{
    HsvcPhotoMultiGridMode mode = HSVC_PHOTO_GRID_1;
    if (photo_player_take_pending_grid_mode(player, &mode)) {
        photo_player_apply_multi_grid_mode_now(player, mode);
    }
}

static int photo_grid_blit_cell(HsvcAvPhotoPlayer *player, HsvcAvPhotoSurface *dst, int slot,
    const HsvcAvPhotoSurface *src)
{
    if (!player || !dst || !src || !src->pixels) {
        return -EINVAL;
    }

    int x;
    int y;
    int w;
    int h;
    photo_grid_cell_rect(player->gridMode, dst->width, dst->height, slot, &x, &y, &w, &h);
    if (!photo_surface_matches(src, w, h)) {
        return -EINVAL;
    }
    return hsvc_av_photo_surface_blit_with_context(&player->effectCtx, src, dst, x, y);
}

static int photo_grid_compose_to_surface(HsvcAvPhotoPlayer *player, HsvcAvPhotoSurface *dst, int activeSlot,
    const HsvcAvPhotoSurface *activeFrame, bool clearOnlyWhenNoHistory)
{
    if (!player || !dst || !dst->pixels || !activeFrame || !activeFrame->pixels ||
        !photo_surface_matches(dst, player->outputWidth, player->outputHeight)) {
        return -EINVAL;
    }

    int slotCount = photo_grid_slot_count(player->gridMode);
    bool hasMissingCell = false;
    int validCells = 0;
    for (int slot = 0; slot < slotCount; ++slot) {
        const HsvcAvPhotoSurface *src = slot == activeSlot ? activeFrame : &player->slots[slot];
        int x;
        int y;
        int w;
        int h;
        photo_grid_cell_rect(player->gridMode, dst->width, dst->height, slot, &x, &y, &w, &h);
        (void)x;
        (void)y;
        if (!src->pixels || !photo_surface_matches(src, w, h)) {
            if (slot == activeSlot) {
                return -EINVAL;
            }
            hasMissingCell = true;
        } else {
            validCells++;
        }
    }

    int ret = 0;
    bool needClear = hasMissingCell && (!clearOnlyWhenNoHistory || validCells <= 1);
    if (needClear) {
        ret = hsvc_av_photo_surface_clear_with_context(&player->effectCtx, dst);
        if (ret < 0) {
            return ret;
        }
    }

    for (int slot = 0; slot < slotCount; ++slot) {
        const HsvcAvPhotoSurface *src = slot == activeSlot ? activeFrame : &player->slots[slot];
        if (!src->pixels) {
            continue;
        }
        ret = photo_grid_blit_cell(player, dst, slot, src);
        if (ret == -EINVAL && slot != activeSlot) {
            continue;
        }
        if (ret < 0) {
            return ret;
        }
    }
    return 0;
}

static bool photo_grid_can_direct_present(const HsvcAvPhotoPlayer *player, int slotCount)
{
    if (!player || slotCount <= 1) {
        return false;
    }
#if HSVC_AV_PHOTO_ENABLE_DEFAULT_FB_SINK
    return player->sink.open == hsvc_av_photo_sink_open &&
        player->sink.present == hsvc_av_photo_sink_present &&
        player->sink.acquire == hsvc_av_photo_sink_acquire &&
        player->sink.commit == hsvc_av_photo_sink_commit;
#else
    return false;
#endif
}

static int photo_grid_present_direct(HsvcAvPhotoPlayer *player, int activeSlot, const HsvcAvPhotoSurface *activeFrame)
{
#if HSVC_AV_PHOTO_ENABLE_DEFAULT_FB_SINK
    if (!photo_grid_can_direct_present(player, photo_grid_slot_count(player->gridMode))) {
        return -ENOSYS;
    }

    hsvc_av_photo_surface_free(&player->gridCanvas);

    HsvcAvPhotoSurface back = {0};
    int ret = player->sink.acquire(player->sink.opaque, &back);
    if (ret < 0) {
        return ret;
    }
    ret = photo_grid_compose_to_surface(player, &back, activeSlot, activeFrame, false);
    if (ret < 0) {
        photo_fb_discard_render_surface(&back);
        return ret;
    }
    ret = player->sink.commit(player->sink.opaque, &back);
    if (ret < 0) {
        photo_fb_discard_render_surface(&back);
    }
    return ret;
#else
    (void)player;
    (void)activeSlot;
    (void)activeFrame;
    return -ENOSYS;
#endif
}

static int photo_grid_present_direct_front(HsvcAvPhotoPlayer *player, int activeSlot,
    const HsvcAvPhotoSurface *activeFrame)
{
#if HSVC_AV_PHOTO_ENABLE_DEFAULT_FB_SINK
    if (!photo_grid_can_direct_present(player, photo_grid_slot_count(player->gridMode))) {
        return -ENOSYS;
    }

    HsvcAvPhotoFbSink *sink = &g_photoFbSink;
    int ret = photo_fb_cancel_ready_pages(sink);
    if (ret < 0) {
        return ret;
    }

    HsvcAvPhotoSurface front = {0};
    photo_fb_get_front_surface(sink, &front);
    ret = photo_grid_compose_to_surface(player, &front, activeSlot, activeFrame, true);
    if (ret < 0) {
        return ret;
    }
    photo_fb_invalidate_surface(sink, &front);
    ret = photo_fb_pan_page(sink, 0);
    if (ret == 0) {
        ret = photo_fb_wait_vsync(sink);
    }
    if (ret < 0) {
        return ret;
    }

    if (sink->lockInitialized) {
        pthread_mutex_lock(&sink->lock);
        sink->displayGeneration++;
        photo_fb_reset_page_states_locked(sink);
        pthread_cond_broadcast(&sink->cond);
        pthread_mutex_unlock(&sink->lock);
    }
    photo_fb_release_temp_pages(sink);
    hsvc_av_photo_surface_free(&player->gridCanvas);
    return 0;
#else
    (void)player;
    (void)activeSlot;
    (void)activeFrame;
    return -ENOSYS;
#endif
}

static int photo_grid_store_slot_surface(HsvcAvPhotoPlayer *player, HsvcAvPhotoSurface *slot,
    HsvcAvPhotoSurface *next)
{
    if (!player || !slot || !next || !next->pixels) {
        return -EINVAL;
    }

#if HSVC_AV_PHOTO_GRID_SLOT_RGB565_ENABLE
    if (photo_fb_normalize_format(next->format) != HSVC_AV_PHOTO_SURFACE_RGB565) {
        HsvcAvPhotoSurface stored = {0};
        int ret = hsvc_av_photo_surface_alloc_format(&stored, next->width, next->height,
            HSVC_AV_PHOTO_SURFACE_RGB565);
        if (ret < 0) {
            return ret;
        }
        ret = hsvc_av_photo_surface_blit_with_context(&player->effectCtx, next, &stored, 0, 0);
        if (ret < 0) {
            hsvc_av_photo_surface_free(&stored);
            return ret;
        }
        hsvc_av_photo_surface_free(slot);
        *slot = stored;
        return 0;
    }
#endif

    hsvc_av_photo_surface_free(slot);
    *slot = *next;
    memset(next, 0, sizeof(*next));
    return 0;
}

static void photo_player_adopt_next_as_old(HsvcAvPhotoPlayer *player, HsvcAvPhotoSurface *next,
    int slotCount, int activeSlot)
{
#if !HSVC_AV_ENABLE_PHOTO_PRELOAD
    /*
     * Without neighbour preload, an interrupted decode is discarded the same way
     * as before that feature existed. The caller frees next, and current stays
     * the picture already on screen.
     */
    (void)player;
    (void)next;
    (void)slotCount;
    (void)activeSlot;
    return;
#endif
    if (!player || !next || !next->pixels) {
        return;
    }
    if (slotCount > 1) {
        if (activeSlot < 0 || activeSlot >= HSVC_AV_PHOTO_GRID_MAX_SLOTS) {
            return;
        }
        (void)photo_grid_store_slot_surface(player, &player->slots[activeSlot], next);
        return;
    }
    photo_player_free_current(player);
    player->current = *next;
    memset(next, 0, sizeof(*next));
    player->currentOwnedBySink = false;
#if HSVC_AV_ENABLE_PHOTO_PRELOAD
    player->currentHeldForTransition = true;
    strncpy(player->currentHeldUri, player->uri, sizeof(player->currentHeldUri) - 1);
    player->currentHeldUri[sizeof(player->currentHeldUri) - 1] = '\0';
#endif
}

static void photo_player_free_held_next(HsvcAvPhotoPlayer *player)
{
    if (!player) {
        return;
    }
    hsvc_av_photo_surface_free(&player->heldNext);
    player->heldNextUri[0] = '\0';
}

/* Keep a decoded neighbour after a swipe aborts back to the photo on screen. */
static void photo_player_hold_aborted_next(HsvcAvPhotoPlayer *player, HsvcAvPhotoSurface *next)
{
    if (!player || !next || !next->pixels || player->uri[0] == '\0') {
        return;
    }
    photo_player_free_held_next(player);
    player->heldNext = *next;
    memset(next, 0, sizeof(*next));
    strncpy(player->heldNextUri, player->uri, sizeof(player->heldNextUri) - 1);
    player->heldNextUri[sizeof(player->heldNextUri) - 1] = '\0';
}

static int photo_player_copy_surface(HsvcAvPhotoPlayer *player, HsvcAvPhotoSurface *dst,
    const HsvcAvPhotoSurface *src)
{
    if (!player || !dst || !src || !src->pixels) {
        return -EINVAL;
    }

    int ret = hsvc_av_photo_surface_alloc_format(dst, src->width, src->height, src->format);
    if (ret < 0) {
        return ret;
    }
    ret = hsvc_av_photo_surface_blit_with_context(&player->effectCtx, src, dst, 0, 0);
    if (ret < 0) {
        hsvc_av_photo_surface_free(dst);
    }
    return ret;
}

static int photo_grid_copy_slot_surface(HsvcAvPhotoPlayer *player, HsvcAvPhotoSurface *slot,
    const HsvcAvPhotoSurface *src)
{
    if (!player || !slot || !src || !src->pixels) {
        return -EINVAL;
    }

    HsvcAvPhotoSurface copy = {0};
    int ret = photo_player_copy_surface(player, &copy, src);
    if (ret < 0) {
        return ret;
    }
    ret = photo_grid_store_slot_surface(player, slot, &copy);
    if (copy.pixels) {
        hsvc_av_photo_surface_free(&copy);
    }
    return ret;
}

static int photo_player_cache_stream_frame(HsvcAvPhotoPlayer *player, const HsvcAvPhotoSurface *src)
{
    if (!player || !src || !src->pixels) {
        return -EINVAL;
    }

    HsvcAvPhotoSurface copy = {0};
    int ret = photo_player_copy_surface(player, &copy, src);
    if (ret < 0) {
        return ret;
    }

    photo_player_free_current(player);
    player->current = copy;
    player->currentOwnedBySink = false;
    player->currentFromCache = false;
    return 0;
}

static bool photo_cache_uri_equal(const char *a, const char *b)
{
    return a && b && a[0] && b[0] && strcmp(a, b) == 0;
}

static void photo_cache_entry_clear(HsvcAvPhotoCacheEntry *entry)
{
    if (!entry) {
        return;
    }
    hsvc_av_photo_surface_free(&entry->surface);
    free(entry->uri);
    entry->uri = NULL;
}

static void photo_cache_clear_all(HsvcAvPhotoPlayer *player)
{
    int i;

    if (!player) {
        return;
    }
    if (player->currentFromCache) {
        photo_player_free_current(player);
    }
    for (i = 0; i < HSVC_AV_PHOTO_CACHE_MAX; ++i) {
        photo_cache_entry_clear(&player->cache[i]);
    }
}

static HsvcAvPhotoCacheEntry *photo_cache_find(HsvcAvPhotoPlayer *player, const char *uri)
{
    int i;

    if (!player || !uri || !uri[0]) {
        return NULL;
    }
    for (i = 0; i < HSVC_AV_PHOTO_CACHE_MAX; ++i) {
        if (photo_cache_uri_equal(player->cache[i].uri, uri) && player->cache[i].surface.pixels) {
            return &player->cache[i];
        }
    }
    return NULL;
}

static HsvcAvPhotoCacheEntry *photo_cache_empty(HsvcAvPhotoPlayer *player)
{
    int i;

    if (!player) {
        return NULL;
    }
    for (i = 0; i < HSVC_AV_PHOTO_CACHE_MAX; ++i) {
        if (!player->cache[i].surface.pixels) {
            return &player->cache[i];
        }
    }
    return NULL;
}

static bool photo_cache_keep_uri(HsvcAvPhotoPlayer *player, const char *uri)
{
    int i;

    if (!uri || !uri[0]) {
        return false;
    }
    if (photo_cache_uri_equal(player->uri, uri)) {
        return true;
    }
    if (photo_cache_uri_equal(player->neighborPrevUri, uri)) {
        return true;
    }
    if (photo_cache_uri_equal(player->neighborNextUri, uri)) {
        return true;
    }
    if (player->currentFromCache && player->current.pixels) {
        for (i = 0; i < HSVC_AV_PHOTO_CACHE_MAX; ++i) {
            if (player->cache[i].surface.pixels == player->current.pixels &&
                photo_cache_uri_equal(player->cache[i].uri, uri)) {
                return true;
            }
        }
    }
    return false;
}

static void photo_cache_drop_unneeded(HsvcAvPhotoPlayer *player)
{
    int i;

    if (!player) {
        return;
    }
    for (i = 0; i < HSVC_AV_PHOTO_CACHE_MAX; ++i) {
        if (player->cache[i].surface.pixels && !photo_cache_keep_uri(player, player->cache[i].uri)) {
            if (player->currentFromCache && player->current.pixels == player->cache[i].surface.pixels) {
                photo_player_free_current(player);
            }
            photo_cache_entry_clear(&player->cache[i]);
        }
    }
}

static int photo_cache_store_steal(HsvcAvPhotoPlayer *player, const char *uri, HsvcAvPhotoSurface *src)
{
    HsvcAvPhotoCacheEntry *entry;
    char *copy;

    if (!player || !uri || !uri[0] || !src || !src->pixels) {
        return -EINVAL;
    }
    entry = photo_cache_find(player, uri);
    if (!entry) {
        entry = photo_cache_empty(player);
    }
    if (!entry) {
        photo_cache_drop_unneeded(player);
        entry = photo_cache_empty(player);
    }
    if (!entry) {
        return -ENOMEM;
    }
    copy = strdup(uri);
    if (!copy) {
        return -ENOMEM;
    }
    if (player->currentFromCache && player->current.pixels == entry->surface.pixels) {
        photo_player_free_current(player);
    }
    photo_cache_entry_clear(entry);
    entry->uri = copy;
    entry->surface = *src;
    memset(src, 0, sizeof(*src));
    return 0;
}

static void photo_player_bind_current_from_cache(HsvcAvPhotoPlayer *player, const char *uri)
{
    HsvcAvPhotoCacheEntry *entry = photo_cache_find(player, uri);

    photo_player_free_current(player);
    if (!entry) {
        return;
    }
    player->current = entry->surface;
    player->currentFromCache = true;
    player->currentOwnedBySink = false;
}

static int photo_cache_set_uri(char **dst, const char *src)
{
    char *copy = NULL;

    if (!dst) {
        return -EINVAL;
    }
    if (src && src[0]) {
        copy = strdup(src);
        if (!copy) {
            return -ENOMEM;
        }
    }
    free(*dst);
    *dst = copy;
    return 0;
}

static void photo_player_kick_preload_locked(HsvcAvPhotoPlayer *player, int width, int height,
    HsvcPhotoDisplayMode mode)
{
#if !HSVC_AV_ENABLE_PHOTO_PRELOAD
    (void)player;
    (void)width;
    (void)height;
    (void)mode;
    return;
#else
    if (!player || !player->decodeLockInitialized) {
        return;
    }
    if (width > 0) {
        player->preloadWidth = width;
    }
    if (height > 0) {
        player->preloadHeight = height;
    }
    player->preloadDisplayMode = mode;
    player->preloadKick = true;
    pthread_cond_broadcast(&player->decodeCond);
#endif
}

static bool photo_player_swipe_active(HsvcAvPhotoPlayer *player)
{
    bool active = false;

    if (!player || !player->stateInitialized) {
        return false;
    }
    pthread_mutex_lock(&player->stateLock);
    active = player->swipeInteractive;
    pthread_mutex_unlock(&player->stateLock);
    return active;
}

static void photo_player_wake_decode(HsvcAvPhotoPlayer *player)
{
    if (!player || !player->decodeLockInitialized) {
        return;
    }
    pthread_mutex_lock(&player->decodeLock);
    pthread_cond_broadcast(&player->decodeCond);
    pthread_mutex_unlock(&player->decodeLock);
}

static int photo_player_decode_wait_or_run(HsvcAvPhotoPlayer *player, const char *uri, int width, int height,
    HsvcPhotoDisplayMode displayMode, HsvcAvPhotoDecodedImage *out, bool isPreload)
{
    HsvcAvPhotoCacheEntry *entry;
    struct timespec timeout;
    int ret;

    if (!player || !uri || !uri[0] || !out || !player->decode) {
        return -EINVAL;
    }

    pthread_mutex_lock(&player->decodeLock);
    if (!isPreload) {
        player->decodeForegroundWaiting++;
    }
    for (;;) {
        if (isPreload && player->preloadStop) {
            pthread_mutex_unlock(&player->decodeLock);
            return -ECANCELED;
        }
        if (!isPreload && photo_player_should_stop(player)) {
            player->decodeForegroundWaiting--;
            pthread_cond_broadcast(&player->decodeCond);
            pthread_mutex_unlock(&player->decodeLock);
            return -ECANCELED;
        }
        /* Preload never takes the decoder ahead of the photo being played. */
        if (!player->decodeRunning && !(isPreload && player->decodeForegroundWaiting > 0)) {
            break;
        }
        /*
         * Join an in-flight decode of the same photo; a speculative preload of
         * a different one is cancelled so the swipe does not wait for it.
         */
        if (!isPreload && player->decodeRunning && player->decodeIsPreload &&
            !photo_cache_uri_equal(player->decodeUri, uri)) {
            player->preloadCancel = true;
        }
        /* Bounded so a stalled decode cannot wedge the waiter with no way out. */
        photo_make_timeout(&timeout, HSVC_AV_PHOTO_DECODE_WAIT_MS);
        pthread_cond_timedwait(&player->decodeCond, &player->decodeLock, &timeout);
    }
    if (!isPreload) {
        player->decodeForegroundWaiting--;
    }
    entry = photo_cache_find(player, uri);
    if (entry) {
        pthread_cond_broadcast(&player->decodeCond);
        pthread_mutex_unlock(&player->decodeLock);
        return 1;
    }
    /* Free frames that are no longer current or a neighbour, then decode. */
    photo_cache_drop_unneeded(player);
    strncpy(player->decodeUri, uri, sizeof(player->decodeUri) - 1);
    player->decodeUri[sizeof(player->decodeUri) - 1] = '\0';
    player->decodeRunning = true;
    player->decodeIsPreload = isPreload;
    player->preloadCancel = false;
    pthread_mutex_unlock(&player->decodeLock);

    memset(out, 0, sizeof(*out));
    ret = player->decode(player->decodeOpaque, uri, width, height, displayMode, out);

    pthread_mutex_lock(&player->decodeLock);
    /*
     * A cancelled preload that already finished is still a usable neighbour, so
     * cache it before discarding whatever is left of a half-decoded one.
     */
    if (isPreload && ret >= 0 && !out->stream && out->surface.pixels && !player->preloadStop &&
        photo_cache_keep_uri(player, uri) && !photo_cache_find(player, uri)) {
        (void)photo_cache_store_steal(player, uri, &out->surface);
    }
    if (isPreload && (player->preloadCancel || player->preloadStop)) {
        pthread_mutex_unlock(&player->decodeLock);
        photo_player_decoded_image_free(out);
        pthread_mutex_lock(&player->decodeLock);
        ret = -ECANCELED;
    }
    player->decodeRunning = false;
    player->decodeIsPreload = false;
    player->preloadCancel = false;
    player->decodeUri[0] = '\0';
    pthread_cond_broadcast(&player->decodeCond);
    pthread_mutex_unlock(&player->decodeLock);
    return ret;
}

static int photo_player_preload_one(HsvcAvPhotoPlayer *player, const char *uri, int width, int height,
    HsvcPhotoDisplayMode mode)
{
    HsvcAvPhotoDecodedImage decoded = {0};
    int ret;

    if (!player || !uri || !uri[0] || width <= 0 || height <= 0) {
        return 0;
    }
    pthread_mutex_lock(&player->decodeLock);
    if (photo_cache_find(player, uri) || player->preloadStop) {
        pthread_mutex_unlock(&player->decodeLock);
        return 0;
    }
    pthread_mutex_unlock(&player->decodeLock);

    ret = photo_player_decode_wait_or_run(player, uri, width, height, mode, &decoded, true);
    if (ret == 1) {
        return 0;
    }
    if (ret < 0) {
        return ret;
    }
    if (decoded.stream) {
        photo_player_decoded_image_free(&decoded);
        return 0;
    }

    pthread_mutex_lock(&player->decodeLock);
    if (player->preloadStop || !photo_cache_keep_uri(player, uri) || photo_cache_find(player, uri)) {
        pthread_mutex_unlock(&player->decodeLock);
        photo_player_decoded_image_free(&decoded);
        return 0;
    }
    ret = photo_cache_store_steal(player, uri, &decoded.surface);
    pthread_mutex_unlock(&player->decodeLock);
    photo_player_decoded_image_free(&decoded);
    return ret;
}

static void *photo_player_preload_thread(void *arg)
{
    HsvcAvPhotoPlayer *player = (HsvcAvPhotoPlayer *)arg;

    pthread_mutex_lock(&player->decodeLock);
    while (!player->preloadStop) {
        char nextUri[HSVC_AV_MAX_URI_LEN];
        char prevUri[HSVC_AV_MAX_URI_LEN];
        int width;
        int height;
        HsvcPhotoDisplayMode mode;

        while (!player->preloadKick && !player->preloadStop) {
            pthread_cond_wait(&player->decodeCond, &player->decodeLock);
        }
        player->preloadKick = false;
        if (player->preloadStop) {
            break;
        }
        nextUri[0] = '\0';
        prevUri[0] = '\0';
        if (player->neighborNextUri) {
            strncpy(nextUri, player->neighborNextUri, sizeof(nextUri) - 1);
            nextUri[sizeof(nextUri) - 1] = '\0';
        }
        if (player->neighborPrevUri) {
            strncpy(prevUri, player->neighborPrevUri, sizeof(prevUri) - 1);
            prevUri[sizeof(prevUri) - 1] = '\0';
        }
        width = player->preloadWidth;
        height = player->preloadHeight;
        mode = player->preloadDisplayMode;
        photo_cache_drop_unneeded(player);
        pthread_mutex_unlock(&player->decodeLock);

        photo_player_preload_one(player, nextUri, width, height, mode);
        photo_player_preload_one(player, prevUri, width, height, mode);

        pthread_mutex_lock(&player->decodeLock);
    }
    pthread_mutex_unlock(&player->decodeLock);
    return NULL;
}

static int photo_player_start_preload_thread_locked(HsvcAvPhotoPlayer *player)
{
    pthread_attr_t attr;
    int ret;

    if (!player || player->preloadThreadStarted) {
        return 0;
    }
    player->preloadStop = false;
    player->preloadKick = false;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, HSVC_AV_PHOTO_THREAD_STACK_SIZE);
    ret = pthread_create(&player->preloadThread, &attr, photo_player_preload_thread, player);
    pthread_attr_destroy(&attr);
    if (ret != 0) {
        return -ret;
    }
    player->preloadThreadStarted = true;
    return 0;
}

static void photo_player_stop_preload_thread(HsvcAvPhotoPlayer *player)
{
    if (!player || !player->preloadThreadStarted) {
        return;
    }
    pthread_mutex_lock(&player->decodeLock);
    player->preloadStop = true;
    player->preloadCancel = true;
    pthread_cond_broadcast(&player->decodeCond);
    pthread_mutex_unlock(&player->decodeLock);
    pthread_join(player->preloadThread, NULL);
    player->preloadThreadStarted = false;
    player->preloadStop = false;
    player->preloadCancel = false;
    player->preloadKick = false;
}

static void photo_player_kick_preload(HsvcAvPhotoPlayer *player, int width, int height,
    HsvcPhotoDisplayMode mode)
{
    if (!player || photo_grid_slot_count(player->gridMode) != 1) {
        return;
    }
    pthread_mutex_lock(&player->decodeLock);
    (void)photo_player_start_preload_thread_locked(player);
    photo_player_kick_preload_locked(player, width, height, mode);
    pthread_mutex_unlock(&player->decodeLock);
}

static int photo_player_acquire_decoded(HsvcAvPhotoPlayer *player, const char *uri, int width, int height,
    HsvcPhotoDisplayMode displayMode, HsvcAvPhotoDecodedImage *out, bool *fromCache)
{
    HsvcAvPhotoCacheEntry *entry;
    int ret;

    if (fromCache) {
        *fromCache = false;
    }
    if (!player || !uri || !out) {
        return -EINVAL;
    }

    /* ret == 1 means another thread decoded this URI; take it from the cache. */
    for (;;) {
        pthread_mutex_lock(&player->decodeLock);
        entry = photo_cache_find(player, uri);
        if (entry) {
            out->surface = entry->surface;
            pthread_mutex_unlock(&player->decodeLock);
            if (fromCache) {
                *fromCache = true;
            }
            return 0;
        }
        pthread_mutex_unlock(&player->decodeLock);

        ret = photo_player_decode_wait_or_run(player, uri, width, height, displayMode, out, false);
        if (ret != 1) {
            return ret;
        }
    }
}

static void photo_player_cache_keep_decoded(HsvcAvPhotoPlayer *player, const char *uri,
    HsvcAvPhotoSurface *surface, bool fromCache)
{
    if (!player || !uri || !surface || fromCache || !surface->pixels) {
        return;
    }
    pthread_mutex_lock(&player->decodeLock);
    if (photo_cache_find(player, uri)) {
        pthread_mutex_unlock(&player->decodeLock);
        return;
    }
    (void)photo_cache_store_steal(player, uri, surface);
    pthread_mutex_unlock(&player->decodeLock);
}

static void photo_player_release_decoded(HsvcAvPhotoDecodedImage *decoded, bool fromCache)
{
    if (!decoded) {
        return;
    }
    if (fromCache) {
        memset(&decoded->surface, 0, sizeof(decoded->surface));
        decoded->surfaceFree = NULL;
        decoded->surfaceFreeOpaque = NULL;
    }
    photo_player_decoded_image_free(decoded);
}

int hsvc_av_photo_player_set_neighbors(HsvcAvPhotoPlayer *player, const char *prevUri, const char *nextUri)
{
    int ret;

#if !HSVC_AV_ENABLE_PHOTO_PRELOAD
    (void)player;
    (void)prevUri;
    (void)nextUri;
    return 0;
#endif
    if (!player || !player->decodeLockInitialized) {
        return -EINVAL;
    }
    pthread_mutex_lock(&player->decodeLock);
    ret = photo_cache_set_uri(&player->neighborPrevUri, prevUri);
    if (ret >= 0) {
        ret = photo_cache_set_uri(&player->neighborNextUri, nextUri);
    }
    if (ret >= 0) {
        (void)photo_player_start_preload_thread_locked(player);
    }
    pthread_mutex_unlock(&player->decodeLock);
    return ret;
}

bool hsvc_av_photo_player_decode_is_preload(HsvcAvPhotoPlayer *player)
{
    return player && player->decodeRunning && player->decodeIsPreload;
}

bool hsvc_av_photo_player_foreground_decoding(HsvcAvPhotoPlayer *player)
{
    bool waitingFirstFrame = false;

    if (!player) {
        return false;
    }
    if (player->decodeRunning && !player->decodeIsPreload) {
        return true;
    }
    if (!player->stateInitialized) {
        return false;
    }
    /* Decode has returned, but the first frame is not on screen yet. */
    pthread_mutex_lock(&player->stateLock);
    waitingFirstFrame = player->playing && !player->playFinished && !player->firstFrameShown;
    pthread_mutex_unlock(&player->stateLock);
    return waitingFirstFrame;
}

bool hsvc_av_photo_player_swipe_interactive(HsvcAvPhotoPlayer *player)
{
    bool active = false;

    if (!player || !player->stateInitialized) {
        return false;
    }
    pthread_mutex_lock(&player->stateLock);
    active = player->swipeInteractive;
    pthread_mutex_unlock(&player->stateLock);
    return active;
}

bool hsvc_av_photo_player_should_interrupt_decode(HsvcAvPhotoPlayer *player)
{
    if (!player || hsvc_av_photo_player_swipe_interactive(player)) {
        return false;
    }
    return player->decodeRunning && player->decodeIsPreload && player->preloadCancel;
}

void hsvc_av_photo_player_init(HsvcAvPhotoPlayer *player)
{
    if (!player) {
        return;
    }
    memset(player, 0, sizeof(*player));
    player->outputWidth = 0;
    player->outputHeight = 0;
    player->targetWidth = 0;
    player->targetHeight = 0;
    player->displayMode = HSVC_PHOTO_DIS_MODE_AUTO;
    player->effectType = HSVC_PHOTO_EFFECT_NULL;
    player->realEffectType = HSVC_PHOTO_EFFECT_SHUTTERS;
    player->gridMode = HSVC_PHOTO_GRID_1;
    player->pendingGridMode = HSVC_PHOTO_GRID_1;
    player->nextGridSlot = 0;
    player->sink = default_sink();
    player->sink.opaque = player;
    if (pthread_mutex_init(&player->stateLock, NULL) == 0) {
        if (pthread_cond_init(&player->stateCond, NULL) == 0) {
            player->stateInitialized = true;
        } else {
            pthread_mutex_destroy(&player->stateLock);
        }
    }
    player->renderLockInitialized = pthread_mutex_init(&player->renderLock, NULL) == 0;
    player->decodeLockInitialized = pthread_mutex_init(&player->decodeLock, NULL) == 0;
    if (player->decodeLockInitialized) {
        if (pthread_cond_init(&player->decodeCond, NULL) != 0) {
            pthread_mutex_destroy(&player->decodeLock);
            player->decodeLockInitialized = false;
        }
    }
    player->initialized = player->stateInitialized && player->renderLockInitialized &&
        player->decodeLockInitialized &&
        hsvc_av_photo_effect_context_init(&player->effectCtx) == 0;
}

void hsvc_av_photo_player_deinit(HsvcAvPhotoPlayer *player)
{
    if (!player) {
        return;
    }
    hsvc_av_photo_player_stop(player, true);
    photo_player_stop_preload_thread(player);
    photo_cache_clear_all(player);
    free(player->neighborPrevUri);
    free(player->neighborNextUri);
    player->neighborPrevUri = NULL;
    player->neighborNextUri = NULL;
    hsvc_av_photo_effect_context_deinit(&player->effectCtx);
    if (player->stateInitialized) {
        pthread_cond_destroy(&player->stateCond);
        pthread_mutex_destroy(&player->stateLock);
        player->stateInitialized = false;
    }
    if (player->renderLockInitialized) {
        pthread_mutex_destroy(&player->renderLock);
        player->renderLockInitialized = false;
    }
    if (player->decodeLockInitialized) {
        pthread_cond_destroy(&player->decodeCond);
        pthread_mutex_destroy(&player->decodeLock);
        player->decodeLockInitialized = false;
    }
    player->initialized = false;
}

void hsvc_av_photo_player_set_decoder(HsvcAvPhotoPlayer *player, HsvcAvPhotoDecodeBgra decode, void *opaque)
{
    if (!player) {
        return;
    }
    player->decode = decode;
    player->decodeOpaque = opaque;
}

void hsvc_av_photo_player_set_first_frame_callback(HsvcAvPhotoPlayer *player, HsvcAvPhotoFirstFrame callback,
    void *opaque)
{
    if (!player) {
        return;
    }
    player->firstFrame = callback;
    player->firstFrameOpaque = opaque;
}

void hsvc_av_photo_player_set_paused_callback(HsvcAvPhotoPlayer *player, HsvcAvPhotoPaused callback, void *opaque)
{
    if (!player) {
        return;
    }
    player->pausedCallback = callback;
    player->pausedOpaque = opaque;
}

void hsvc_av_photo_player_set_stop_callback(HsvcAvPhotoPlayer *player, HsvcAvPhotoShouldStop callback,
    void *opaque)
{
    if (!player) {
        return;
    }
    player->shouldStop = callback;
    player->shouldStopOpaque = opaque;
}

void hsvc_av_photo_player_set_sink(HsvcAvPhotoPlayer *player, const HsvcAvPhotoSinkOps *sink)
{
    if (!player) {
        return;
    }
    player->sink = sink ? *sink : default_sink();
    if (!sink) {
        player->sink.opaque = player;
    }
}

void hsvc_av_photo_player_set_output(HsvcAvPhotoPlayer *player, int width, int height)
{
    if (!player) {
        return;
    }
    if (width > 0) {
        player->outputWidth = width;
    }
    if (height > 0) {
        player->outputHeight = height;
    }
}

void hsvc_av_photo_player_set_target(HsvcAvPhotoPlayer *player, int width, int height)
{
    if (!player) {
        return;
    }
    player->targetWidth = width > 0 ? width : 0;
    player->targetHeight = height > 0 ? height : 0;
}

void hsvc_av_photo_player_set_zoom_rect(HsvcAvPhotoPlayer *player,
    int baseSrcX, int baseSrcY, int baseSrcW, int baseSrcH,
    int srcX, int srcY, int srcW, int srcH,
    int dstX, int dstY, int dstW, int dstH)
{
    if (!player) {
        return;
    }
    if (player->stateInitialized) {
        pthread_mutex_lock(&player->stateLock);
    }
    player->zoomRectValid = baseSrcW > 0 && baseSrcH > 0 && srcW > 0 && srcH > 0 && dstW > 0 && dstH > 0;
    player->zoomBaseSrcX = baseSrcX;
    player->zoomBaseSrcY = baseSrcY;
    player->zoomBaseSrcW = baseSrcW;
    player->zoomBaseSrcH = baseSrcH;
    player->zoomSrcX = srcX;
    player->zoomSrcY = srcY;
    player->zoomSrcW = srcW;
    player->zoomSrcH = srcH;
    player->zoomDstX = dstX;
    player->zoomDstY = dstY;
    player->zoomDstW = dstW;
    player->zoomDstH = dstH;
    if (player->stateInitialized) {
        pthread_mutex_unlock(&player->stateLock);
    }
}

static int photo_player_apply_zoom(HsvcAvPhotoPlayer *player)
{
    HsvcAvPhotoZoomRect rect;
    photo_player_get_zoom_rect(player, &rect);
    if (!player || !rect.valid) {
        return -EINVAL;
    }

#if HSVC_AV_PHOTO_ENABLE_DEFAULT_FB_SINK
    HsvcAvPhotoFbSink *sink = &g_photoFbSink;
    if (sink->fd < 0 || !player->sinkOpened || player->sinkWidth <= 0 || player->sinkHeight <= 0) {
        return 0;
    }
    return photo_fb_update_display_rect(sink, player->sinkWidth, player->sinkHeight,
        rect.dstX, rect.dstY, rect.dstW, rect.dstH);
#else
    (void)player;
    return 0;
#endif
}

static bool photo_player_zoom_crop_needed(const HsvcAvPhotoZoomRect *rect)
{
    return rect && rect->valid && (rect->srcW < rect->baseSrcW || rect->srcH < rect->baseSrcH);
}

static int photo_player_prepare_zoom_frame(HsvcAvPhotoPlayer *player, const HsvcAvPhotoSurface *src,
    HsvcAvPhotoSurface *zoomFrame)
{
    if (!player || !src || !src->pixels || !zoomFrame) {
        return -EINVAL;
    }
    HsvcAvPhotoZoomRect rect;
    photo_player_get_zoom_rect(player, &rect);
    if (!photo_player_zoom_crop_needed(&rect)) {
        return 0;
    }
    if (!photo_surface_matches(zoomFrame, src->width, src->height)) {
        hsvc_av_photo_surface_free(zoomFrame);
        int ret = hsvc_av_photo_surface_alloc(zoomFrame, src->width, src->height);
        if (ret < 0) {
            return ret;
        }
    }
    return hsvc_av_photo_surface_apply_viewport_zoom_with_context(&player->effectCtx, src, zoomFrame,
        rect.baseSrcX, rect.baseSrcY, rect.baseSrcW, rect.baseSrcH,
        rect.srcX, rect.srcY, rect.srcW, rect.srcH);
}

#if HSVC_AV_PHOTO_ENABLE_DEFAULT_FB_SINK
static int photo_fb_refresh_front_surface(HsvcAvPhotoFbSink *sink, const HsvcAvPhotoSurface *surface)
{
    if (!sink || !surface || !surface->pixels || !sink->copyCtxInitialized) {
        return -EINVAL;
    }

    HsvcAvPhotoSurface front = {0};
    photo_fb_get_front_surface(sink, &front);
    if (!front.pixels || front.width != surface->width || front.height != surface->height) {
        return -EINVAL;
    }
    if (front.pixels != surface->pixels) {
        int ret = hsvc_av_photo_surface_blit_with_context(&sink->copyCtx, surface, &front, 0, 0);
        if (ret < 0) {
            return ret;
        }
    }
    photo_fb_invalidate_surface(sink, &front);
    int ret = photo_fb_pan_page(sink, 0);
    if (ret == 0) {
        ret = photo_fb_wait_vsync(sink);
    }
    return ret;
}

static int photo_player_detach_current_from_sink(HsvcAvPhotoPlayer *player)
{
    if (!player || !player->currentOwnedBySink || !player->current.pixels) {
        return 0;
    }

    HsvcAvPhotoSurface copy = {0};
    int ret = hsvc_av_photo_surface_alloc(&copy, player->current.width, player->current.height);
    if (ret < 0) {
        return ret;
    }
    ret = hsvc_av_photo_surface_blit_with_context(&player->effectCtx, &player->current, &copy, 0, 0);
    if (ret < 0) {
        hsvc_av_photo_surface_free(&copy);
        return ret;
    }

    player->current = copy;
    player->currentOwnedBySink = false;
    return 0;
}

static int photo_player_present_zoom_from_current(HsvcAvPhotoPlayer *player)
{
    if (!player->sinkOpened) {
        return -EINVAL;
    }
    int ret = photo_player_detach_current_from_sink(player);
    if (ret < 0) {
        return ret;
    }
    HsvcAvPhotoZoomRect rect;
    photo_player_get_zoom_rect(player, &rect);
    if (!photo_player_zoom_crop_needed(&rect)) {
#if HSVC_AV_PHOTO_ENABLE_DEFAULT_FB_SINK
        const HsvcAvPhotoSurface *src = &player->current;
        if (!src->pixels) {
            return -ENOENT;
        }
        return photo_fb_refresh_front_surface(&g_photoFbSink, src);
#else
        return 0;
#endif
    }

    const HsvcAvPhotoSurface *src = &player->current;
    if (!src->pixels) {
        return -ENOENT;
    }

    HsvcAvPhotoSurface zoomFrame = {0};
    ret = photo_player_prepare_zoom_frame(player, src, &zoomFrame);
    if (ret < 0) {
        hsvc_av_photo_surface_free(&zoomFrame);
        return ret;
    }
    const HsvcAvPhotoSurface *present = zoomFrame.pixels ? &zoomFrame : src;
    ret = photo_fb_refresh_front_surface(&g_photoFbSink, present);
    hsvc_av_photo_surface_free(&zoomFrame);
    return ret;
}

/*
 * Animated streams do not keep frames in player->current during playback.
 * On zoom, decode one still frame into current (closing any animation stream
 * from that one-shot decode). Single-frame sources already leave current set.
 */
static int photo_player_decode_zoom_snapshot_locked(HsvcAvPhotoPlayer *player)
{
    if (!player || !player->decode || player->uri[0] == '\0') {
        return -EINVAL;
    }

    int width = player->outputWidth > 0 ? player->outputWidth : player->sinkWidth;
    int height = player->outputHeight > 0 ? player->outputHeight : player->sinkHeight;
    if (width <= 0 || height <= 0) {
        return -EINVAL;
    }

    int targetW = player->targetWidth > 0 ? player->targetWidth : width;
    int targetH = player->targetHeight > 0 ? player->targetHeight : height;
    int ret = photo_player_open_sink_if_needed(player, width, height, targetW, targetH);
    if (ret < 0) {
        return ret;
    }

    HsvcAvPhotoDecodedImage decoded = {0};
    ret = player->decode(player->decodeOpaque, player->uri, width, height, player->displayMode, &decoded);
    if (ret < 0) {
        return ret;
    }

    /* One-shot: only keep the first decoded frame; drop multi-frame stream. */
    if (decoded.stream) {
        if (decoded.streamClose) {
            decoded.streamClose(decoded.stream);
        }
        decoded.stream = NULL;
        decoded.streamRead = NULL;
        decoded.streamClose = NULL;
    }

    photo_player_free_current(player);
    player->current = decoded.surface;
    player->currentOwnedBySink = false;
    player->zoomSnapshotActive = true;
    memset(&decoded, 0, sizeof(decoded));
    return 0;
}

static int photo_player_ensure_zoom_snapshot_and_present_locked(HsvcAvPhotoPlayer *player)
{
    if (!player) {
        return -EINVAL;
    }

    int ret = photo_player_apply_zoom(player);
    if (ret < 0) {
        return ret;
    }

    /*
     * Stream playback keeps an owned copy of its latest decoded frame in
     * current. Reopening the decoder here would invalidate the active stream.
     */
    if (!player->current.pixels) {
        if (player->streamPresentActive) {
            return -ENOENT;
        }
        ret = photo_player_decode_zoom_snapshot_locked(player);
        if (ret < 0) {
            return ret;
        }
    }
    if (player->streamPresentActive) {
        player->zoomSnapshotActive = true;
    }

    return photo_player_present_zoom_from_current(player);
}
#else
static int photo_player_ensure_zoom_snapshot_and_present_locked(HsvcAvPhotoPlayer *player)
{
    (void)player;
    return 0;
}
#endif

void hsvc_av_photo_player_set_hold_ms(HsvcAvPhotoPlayer *player, int holdMs)
{
    if (player) {
        player->holdMs = holdMs;
    }
}

static bool photo_effect_can_present_start_frame(HsvcPhotoEffectType effect)
{
    switch (effect) {
    case HSVC_PHOTO_EFFECT_SHUTTERS:
    case HSVC_PHOTO_EFFECT_BRUSH:
    case HSVC_PHOTO_EFFECT_BRUSH_TOP_TO_BOTTOM:
    case HSVC_PHOTO_EFFECT_BRUSH_RIGHT_TO_LEFT:
    case HSVC_PHOTO_EFFECT_BRUSH_BOTTOM_TO_TOP:
    case HSVC_PHOTO_EFFECT_BOX_TOP_LEFT:
    case HSVC_PHOTO_EFFECT_BOX_TOP_RIGHT:
    case HSVC_PHOTO_EFFECT_BOX_BOTTOM_RIGHT:
    case HSVC_PHOTO_EFFECT_BOX_BOTTOM_LEFT:
    case HSVC_PHOTO_EFFECT_BOX_TOP_CENTER:
    case HSVC_PHOTO_EFFECT_BOX_RIGHT_CENTER:
    case HSVC_PHOTO_EFFECT_BOX_BOTTOM_CENTER:
    case HSVC_PHOTO_EFFECT_BOX_LEFT_CENTER:
    case HSVC_PHOTO_EFFECT_FOUR_BOX_CORNERS_IN:
    case HSVC_PHOTO_EFFECT_FOUR_BOX_CORNERS_OUT:
    case HSVC_PHOTO_EFFECT_RECT_CENTER_OUT:
    case HSVC_PHOTO_EFFECT_RECT_EDGES_IN:
    case HSVC_PHOTO_EFFECT_OLD_ROTATE_OUT_BOTTOM_LEFT_CW:
    case HSVC_PHOTO_EFFECT_OLD_ROTATE_OUT_BOTTOM_LEFT_CCW:
    case HSVC_PHOTO_EFFECT_OLD_ROTATE_OUT_BOTTOM_RIGHT_CW:
    case HSVC_PHOTO_EFFECT_OLD_ROTATE_OUT_BOTTOM_RIGHT_CCW:
    case HSVC_PHOTO_EFFECT_OLD_SPLIT_ROTATE_OUT_BOTTOM_CW_CCW:
    case HSVC_PHOTO_EFFECT_OLD_SPLIT_ROTATE_OUT_BOTTOM_CCW_CW:
    case HSVC_PHOTO_EFFECT_OLD_SPLIT_4_ROTATE_OUT_BOTTOM_CCW_CW:
    case HSVC_PHOTO_EFFECT_OLD_SPIN_SCALE_OUT_CLOCKWISE:
    case HSVC_PHOTO_EFFECT_OLD_SPIN_SCALE_OUT_COUNTERCLOCKWISE:
    case HSVC_PHOTO_EFFECT_2_5D_FLIP_CARD:
    case HSVC_PHOTO_EFFECT_2_5D_PAGE_CURL:
    case HSVC_PHOTO_EFFECT_2_5D_DOOR_OPEN:
    case HSVC_PHOTO_EFFECT_2_5D_GALLERY_STACK:
    case HSVC_PHOTO_EFFECT_2_5D_CUBE_TURN:
        return true;
    default:
        return false;
    }
}

static void photo_player_decoded_image_free(HsvcAvPhotoDecodedImage *image)
{
    if (!image) {
        return;
    }
    if (image->surfaceFree) {
        image->surfaceFree(image->surfaceFreeOpaque, &image->surface);
    } else {
        hsvc_av_photo_surface_free(&image->surface);
    }
    if (image->stream && image->streamClose) {
        image->streamClose(image->stream);
    }
    memset(image, 0, sizeof(*image));
}

static void photo_player_decoded_surface_free(HsvcAvPhotoDecodedImage *image)
{
    if (!image) {
        return;
    }
    if (image->surfaceFree) {
        image->surfaceFree(image->surfaceFreeOpaque, &image->surface);
    } else {
        hsvc_av_photo_surface_free(&image->surface);
    }
    memset(&image->surface, 0, sizeof(image->surface));
    image->surfaceFree = NULL;
    image->surfaceFreeOpaque = NULL;
}

static int photo_player_present_plain_frame(HsvcAvPhotoPlayer *player, const HsvcAvPhotoSurface *frame,
    int slotCount, int activeSlot)
{
    if (!player || !frame || !frame->pixels) {
        return -EINVAL;
    }
    const HsvcAvPhotoSurface *presentFrame = frame;
    if (slotCount > 1) {
        if (photo_grid_can_direct_present(player, slotCount)) {
            return photo_grid_present_direct(player, activeSlot, frame);
        }
        int ret = photo_grid_rebuild_canvas(player);
        if (ret < 0) {
            return ret;
        }
        ret = photo_grid_update_canvas(player, activeSlot, frame);
        if (ret < 0) {
            return ret;
        }
        presentFrame = &player->gridCanvas;
    }
    if (player->sink.present) {
        return player->sink.present(player->sink.opaque, presentFrame);
    }
    return 0;
}

static bool photo_player_can_direct_stream_present(const HsvcAvPhotoPlayer *player, int slotCount)
{
    if (!player || slotCount != 1) {
        return false;
    }
#if HSVC_AV_PHOTO_ENABLE_DEFAULT_FB_SINK
    return g_photoFbSink.pageCount > 1 &&
        photo_fb_normalize_format(g_photoFbSink.pageFormats[1]) == HSVC_AV_PHOTO_SURFACE_BGRA8888 &&
        player->sink.acquire == hsvc_av_photo_sink_acquire &&
        player->sink.commit == hsvc_av_photo_sink_commit;
#else
    return false;
#endif
}

#if HSVC_AV_PHOTO_ENABLE_DEFAULT_FB_SINK
static int photo_player_present_stream_copy_fast(HsvcAvPhotoPlayer *player, const HsvcAvPhotoSurface *surface)
{
    if (!player || !surface || !surface->pixels || !g_photoFbSink.copyCtxInitialized) {
        return -EINVAL;
    }

    HsvcAvPhotoSurface back = {0};
    int ret = player->sink.acquire(player->sink.opaque, &back);
    if (ret < 0) {
        return ret;
    }
    if (!photo_surface_matches(&back, surface->width, surface->height)) {
        photo_fb_discard_render_surface(&back);
        return -EINVAL;
    }
    if (surface->pixels != back.pixels) {
        ret = hsvc_av_photo_surface_blit_with_context(&g_photoFbSink.copyCtx, surface, &back, 0, 0);
        if (ret < 0) {
            photo_fb_discard_render_surface(&back);
            return ret;
        }
    }
    ret = photo_fb_commit_render_surface(&back, true);
    if (ret < 0) {
        photo_fb_discard_render_surface(&back);
    }
    return ret;
}
#endif

static int photo_player_wait_stream_pts(HsvcAvPhotoPlayer *player, int64_t *playStartUs, int ptsMs,
    int maxPlayMs, bool ignorePaused)
{
    if (!playStartUs) {
        return -EINVAL;
    }
    if (ptsMs < 0) {
        ptsMs = 0;
    }
    if (maxPlayMs == 0) {
        ptsMs = 0;
    } else if (maxPlayMs > 0 && ptsMs > maxPlayMs) {
        ptsMs = maxPlayMs;
    }

    while (true) {
        int64_t waitStartUs = photo_trace_now_us();
        int ret = photo_player_wait_stream_pause(player, ignorePaused);
        if (ret != 0) {
            return ret;
        }
        int64_t pausedUs = photo_trace_now_us() - waitStartUs;
        if (pausedUs > 1000LL) {
            *playStartUs += pausedUs;
        }
        if (photo_player_should_stop(player)) {
            return -ECANCELED;
        }

        int64_t targetUs = *playStartUs + (int64_t)ptsMs * 1000LL;
        int64_t nowUs = photo_trace_now_us();
        if (nowUs >= targetUs) {
            return 0;
        }

        int sleepMs = (int)((targetUs - nowUs + 999LL) / 1000LL);
        if (sleepMs > 20) {
            sleepMs = 20;
        }
        usleep((useconds_t)sleepMs * 1000U);
    }
}

static int photo_player_present_stream_inner(HsvcAvPhotoPlayer *player, HsvcAvPhotoDecodedImage *decoded,
    int slotCount, int activeSlot, int maxPlayMs, int *renderedFrames, int64_t *presentUs,
    bool *firstFrameNotified, bool ignorePaused, bool suppressFirstFrame, HsvcAvPhotoSurface *lastFrameSlot)
{
    int64_t playStartUs = photo_trace_now_us();
    int lastPtsMs = decoded->ptsMs;
    int lastDurationMs = decoded->durationMs > 0 ? decoded->durationMs : 100;
    bool directStream = photo_player_can_direct_stream_present(player, slotCount);
    if (slotCount == 1 && photo_player_cache_stream_frame(player, &decoded->surface) < 0) {
        printf("[photo_effect] cache animated frame failed\n");
    }
    photo_player_promote_deferred_zoom_refresh(player);
    int ret = photo_player_wait_stream_pts(player, &playStartUs, decoded->ptsMs, maxPlayMs, ignorePaused);
    if (ret != 0) {
        return ret;
    }
#if HSVC_AV_PHOTO_ENABLE_DEFAULT_FB_SINK
    if (directStream) {
        ret = photo_player_present_stream_copy_fast(player, &decoded->surface);
    } else
#endif
    {
        ret = photo_player_present_plain_frame(player, &decoded->surface, slotCount, activeSlot);
    }
    if (ret < 0) {
        return ret;
    }
    if (renderedFrames) {
        (*renderedFrames)++;
    }
    if (firstFrameNotified && !*firstFrameNotified && player->firstFrame && !suppressFirstFrame) {
        *firstFrameNotified = true;
        photo_player_mark_first_frame(player);
        player->firstFrame(player->firstFrameOpaque);
    }
    if (lastFrameSlot) {
        ret = photo_grid_copy_slot_surface(player, lastFrameSlot, &decoded->surface);
        if (ret < 0) {
            return ret;
        }
    }
    if (!ignorePaused && photo_player_take_pause_after_stream_restart(player)) {
        int64_t pauseStartUs = photo_trace_now_us();
        ret = photo_player_wait_stream_pause(player, ignorePaused);
        playStartUs += photo_trace_now_us() - pauseStartUs;
        if (ret != 0) {
            return ret;
        }
    }
    if (maxPlayMs == 0) {
        return 0;
    }
    photo_player_decoded_surface_free(decoded);

    HsvcAvPhotoSurface frame = {0};
    while (decoded->stream && decoded->streamRead) {
        bool frameOwnedBySink = false;
        if (photo_player_should_stop(player)) {
            hsvc_av_photo_surface_free(&frame);
            return -ECANCELED;
        }
#if HSVC_AV_PHOTO_ENABLE_DEFAULT_FB_SINK
        if (directStream) {
            ret = player->sink.acquire(player->sink.opaque, &frame);
            if (ret < 0) {
                return ret;
            }
            frameOwnedBySink = true;
        }
#endif
        int ptsMs = 0;
        int durationMs = 0;
        bool eos = false;
        ret = decoded->streamRead(decoded->stream, &frame, &ptsMs, &durationMs, &eos);
        if (ret < 0) {
#if HSVC_AV_PHOTO_ENABLE_DEFAULT_FB_SINK
            if (frameOwnedBySink) {
                photo_fb_discard_render_surface(&frame);
                memset(&frame, 0, sizeof(frame));
            } else
#endif
            {
                hsvc_av_photo_surface_free(&frame);
            }
            return ret;
        }
        if (eos) {
#if HSVC_AV_PHOTO_ENABLE_DEFAULT_FB_SINK
            if (frameOwnedBySink) {
                photo_fb_discard_render_surface(&frame);
                memset(&frame, 0, sizeof(frame));
            } else
#endif
            {
                if (lastFrameSlot && frame.pixels) {
                    ret = photo_grid_store_slot_surface(player, lastFrameSlot, &frame);
                    if (ret < 0) {
                        hsvc_av_photo_surface_free(&frame);
                        return ret;
                    }
                } else {
                    hsvc_av_photo_surface_free(&frame);
                }
            }
            break;
        }
        lastPtsMs = ptsMs;
        lastDurationMs = durationMs > 0 ? durationMs : 100;
        if (maxPlayMs > 0 && ptsMs >= maxPlayMs) {
#if HSVC_AV_PHOTO_ENABLE_DEFAULT_FB_SINK
            if (frameOwnedBySink) {
                photo_fb_discard_render_surface(&frame);
                memset(&frame, 0, sizeof(frame));
            } else
#endif
            {
                hsvc_av_photo_surface_free(&frame);
            }
            return 0;
        }
        if (slotCount == 1 && photo_player_cache_stream_frame(player, &frame) < 0) {
            printf("[photo_effect] cache animated frame failed\n");
        }
        photo_player_promote_deferred_zoom_refresh(player);
        ret = photo_player_wait_stream_pause(player, ignorePaused);
        if (ret != 0) {
#if HSVC_AV_PHOTO_ENABLE_DEFAULT_FB_SINK
            if (frameOwnedBySink) {
                photo_fb_discard_render_surface(&frame);
                memset(&frame, 0, sizeof(frame));
            } else
#endif
            {
                hsvc_av_photo_surface_free(&frame);
            }
            return ret;
        }
        ret = photo_player_wait_stream_pts(player, &playStartUs, ptsMs, maxPlayMs, ignorePaused);
        if (ret != 0) {
#if HSVC_AV_PHOTO_ENABLE_DEFAULT_FB_SINK
            if (frameOwnedBySink) {
                photo_fb_discard_render_surface(&frame);
                memset(&frame, 0, sizeof(frame));
            } else
#endif
            {
                hsvc_av_photo_surface_free(&frame);
            }
            return ret;
        }
        int64_t presentStartUs = photo_trace_now_us();
#if HSVC_AV_PHOTO_ENABLE_DEFAULT_FB_SINK
        if (frameOwnedBySink) {
            ret = photo_fb_commit_render_surface(&frame, true);
            if (ret < 0) {
                photo_fb_discard_render_surface(&frame);
            }
            memset(&frame, 0, sizeof(frame));
        } else
#endif
        {
            ret = photo_player_present_plain_frame(player, &frame, slotCount, activeSlot);
        }
        if (presentUs) {
            *presentUs += photo_trace_now_us() - presentStartUs;
        }
        if (ret < 0) {
            if (!frameOwnedBySink) {
                hsvc_av_photo_surface_free(&frame);
            }
            return ret;
        }
        if (renderedFrames) {
            (*renderedFrames)++;
        }
    }
    hsvc_av_photo_surface_free(&frame);
    return photo_player_wait_stream_pts(player, &playStartUs, lastPtsMs + lastDurationMs, maxPlayMs, ignorePaused);
}

static int photo_player_present_stream(HsvcAvPhotoPlayer *player, HsvcAvPhotoDecodedImage *decoded,
    int slotCount, int activeSlot, int maxPlayMs, int *renderedFrames, int64_t *presentUs,
    bool *firstFrameNotified, bool ignorePaused, bool suppressFirstFrame, HsvcAvPhotoSurface *lastFrameSlot)
{
    if (!player) {
        return -EINVAL;
    }

    pthread_mutex_lock(&player->stateLock);
    player->streamPresentActive = true;
    bool restartNow = player->streamNeedsRestart;
    if (restartNow) {
        player->streamNeedsRestart = false;
    }
    pthread_mutex_unlock(&player->stateLock);
    if (restartNow) {
        return HSVC_AV_PHOTO_PLAY_RESTART_REQUESTED;
    }

    int ret = photo_player_present_stream_inner(player, decoded, slotCount, activeSlot, maxPlayMs,
        renderedFrames, presentUs, firstFrameNotified, ignorePaused, suppressFirstFrame, lastFrameSlot);
    pthread_mutex_lock(&player->stateLock);
    if (ret != HSVC_AV_PHOTO_PLAY_RESTART_REQUESTED) {
        player->streamPresentActive = false;
    }
    pthread_mutex_unlock(&player->stateLock);
    return ret;
}

int hsvc_av_photo_player_set_effect(HsvcAvPhotoPlayer *player, HsvcPhotoEffectType effect)
{
    if (!player) {
        return -EINVAL;
    }
    if (player->stateInitialized) {
        pthread_mutex_lock(&player->stateLock);
    }
    player->effectType = effect;
    if (player->stateInitialized) {
        pthread_mutex_unlock(&player->stateLock);
    }
    return 0;
}

int hsvc_av_photo_player_set_swipe_interactive(HsvcAvPhotoPlayer *player, bool enable)
{
    if (!player || !player->stateInitialized) {
        return -EINVAL;
    }

    pthread_mutex_lock(&player->stateLock);
    player->swipeInteractive = enable;
    if (enable) {
        player->swipeAborting = false;
        player->swipeFinish = HSVC_AV_PHOTO_SWIPE_FINISH_NONE;
        player->swipeProgressPercent = 0;
    }
    pthread_cond_broadcast(&player->stateCond);
    pthread_mutex_unlock(&player->stateLock);
    return 0;
}

int hsvc_av_photo_player_set_swipe_progress(HsvcAvPhotoPlayer *player, int percent)
{
    if (!player || !player->stateInitialized) {
        return -EINVAL;
    }
    if (percent < 1) {
        percent = 1;
    } else if (percent > 99) {
        percent = 99;
    }

    pthread_mutex_lock(&player->stateLock);
    player->swipeProgressPercent = percent;
    pthread_cond_broadcast(&player->stateCond);
    pthread_mutex_unlock(&player->stateLock);
    return 0;
}

int hsvc_av_photo_player_finish_swipe(HsvcAvPhotoPlayer *player, bool commit)
{
    if (!player || !player->stateInitialized) {
        return -EINVAL;
    }

    pthread_mutex_lock(&player->stateLock);
    player->swipeFinish = commit ? HSVC_AV_PHOTO_SWIPE_FINISH_COMMIT : HSVC_AV_PHOTO_SWIPE_FINISH_ABORT;
    player->swipeAborting = !commit;
    player->swipeInteractive = false;
    pthread_cond_broadcast(&player->stateCond);
    pthread_mutex_unlock(&player->stateLock);
    return 0;
}

int hsvc_av_photo_player_set_display_mode(HsvcAvPhotoPlayer *player, HsvcPhotoDisplayMode mode)
{
    if (!player) {
        return -EINVAL;
    }
    if (player->displayMode != mode) {
        player->displayMode = mode;
        if (player->decodeLockInitialized) {
            pthread_mutex_lock(&player->decodeLock);
            photo_cache_clear_all(player);
            pthread_mutex_unlock(&player->decodeLock);
        }
        photo_player_free_held_next(player);
    } else {
        player->displayMode = mode;
    }
    return 0;
}

int hsvc_av_photo_player_set_multi_grid_mode(HsvcAvPhotoPlayer *player, HsvcPhotoMultiGridMode mode)
{
    if (!player) {
        return -EINVAL;
    }
    if (mode < HSVC_PHOTO_GRID_1 || mode > HSVC_PHOTO_GRID_9) {
        return -EINVAL;
    }

    bool defer = player->renderThreadStarted;
    bool lockedRender = false;
    if (!defer && player->renderLockInitialized) {
        int lockRet = pthread_mutex_trylock(&player->renderLock);
        if (lockRet == 0) {
            lockedRender = true;
        } else {
            defer = true;
        }
    }
    if (defer) {
        photo_player_set_pending_grid_mode(player, mode);
        return 0;
    }

    photo_player_clear_pending_grid_mode(player);
    photo_player_apply_multi_grid_mode_now(player, mode);
    if (lockedRender) {
        pthread_mutex_unlock(&player->renderLock);
    }
    return 0;
}

void hsvc_av_photo_player_set_rotate_type(HsvcAvPhotoPlayer *player, int rotateType)
{
    if (!player || !player->stateInitialized) {
        return;
    }

    int normalized = photo_player_normalize_rotate(rotateType);
    pthread_mutex_lock(&player->stateLock);
    player->baseRotateType = normalized;
    player->currentRotateType = normalized;
    player->rotateOverride = false;
    player->pendingRotateSteps = 0;
    pthread_cond_broadcast(&player->stateCond);
    pthread_mutex_unlock(&player->stateLock);
}

void hsvc_av_photo_player_set_mirror_type(HsvcAvPhotoPlayer *player, int mirrorType)
{
    if (!player || !player->stateInitialized) {
        return;
    }

    pthread_mutex_lock(&player->stateLock);
    player->mirrorType = mirrorType & 3;
    pthread_mutex_unlock(&player->stateLock);
}

int hsvc_av_photo_player_get_rotate_type(HsvcAvPhotoPlayer *player)
{
    int rotate = 0;
    if (!player || !player->stateInitialized) {
        return 0;
    }

    pthread_mutex_lock(&player->stateLock);
    rotate = photo_player_rotate_with_steps(player->currentRotateType, player->pendingRotateSteps);
    pthread_mutex_unlock(&player->stateLock);
    return rotate;
}

int hsvc_av_photo_player_get_mirror_type(HsvcAvPhotoPlayer *player)
{
    int mirror = 0;
    if (!player || !player->stateInitialized) {
        return 0;
    }

    pthread_mutex_lock(&player->stateLock);
    mirror = player->mirrorType;
    pthread_mutex_unlock(&player->stateLock);
    return mirror;
}

int hsvc_av_photo_player_get_render_rotate_type(HsvcAvPhotoPlayer *player)
{
    int rotate = 0;
    if (!player || !player->stateInitialized) {
        return 0;
    }

    pthread_mutex_lock(&player->stateLock);
    rotate = player->rotateOverride ? player->currentRotateType : player->baseRotateType;
    pthread_mutex_unlock(&player->stateLock);
    return rotate;
}

int hsvc_av_photo_player_create(HsvcAvPhotoPlayer *player, const char *uri)
{
    if (!player || !uri || uri[0] == '\0') {
        return -EINVAL;
    }
    if (player->decodeLockInitialized)
        pthread_mutex_lock(&player->decodeLock);
    strncpy(player->uri, uri, sizeof(player->uri) - 1);
    player->uri[sizeof(player->uri) - 1] = '\0';
    if (player->decodeLockInitialized)
        pthread_mutex_unlock(&player->decodeLock);
    player->created = true;
    if (player->stateInitialized) {
        pthread_mutex_lock(&player->stateLock);
        player->playing = false;
        player->pauseRequested = false;
        player->paused = false;
        player->pauseNotified = false;
        player->firstFrameShown = false;
        player->playFinished = false;
        player->currentRotateType = player->baseRotateType;
        player->rotateOverride = false;
        player->pendingRotateSteps = 0;
        player->refreshRequested = false;
        player->zoomRefreshRequested = false;
        player->effectInProgress = false;
        player->deferredZoomRefresh = false;
        player->streamNeedsRestart = false;
        player->pauseAfterStreamRestart = false;
        player->zoomSnapshotActive = false;
        player->streamPresentActive = false;
        pthread_cond_broadcast(&player->stateCond);
        pthread_mutex_unlock(&player->stateLock);
    }
    return 0;
}

static bool photo_player_swipe_interactive_locked(HsvcAvPhotoPlayer *player)
{
    return player && player->swipeInteractive;
}

static bool photo_player_swipe_discard_next(HsvcAvPhotoPlayer *player)
{
    bool discard = false;

    if (!player || !player->stateInitialized) {
        return false;
    }
    pthread_mutex_lock(&player->stateLock);
    discard = player->swipeAborting || player->swipeFinish == HSVC_AV_PHOTO_SWIPE_FINISH_ABORT;
    pthread_mutex_unlock(&player->stateLock);
    return discard;
}

static void photo_player_clear_swipe_state(HsvcAvPhotoPlayer *player)
{
    if (!player || !player->stateInitialized) {
        return;
    }
    pthread_mutex_lock(&player->stateLock);
    if (!player->swipeInteractive) {
        player->swipeFinish = HSVC_AV_PHOTO_SWIPE_FINISH_NONE;
        player->swipeAborting = false;
        player->swipeProgressPercent = 0;
    }
    pthread_cond_broadcast(&player->stateCond);
    pthread_mutex_unlock(&player->stateLock);
}

static int photo_player_wait_swipe_progress(HsvcAvPhotoPlayer *player, int renderedPercent,
    int *outPercent, int *outFinish)
{
    int ret = 0;

    if (!player || !player->stateInitialized || !outPercent || !outFinish) {
        return -EINVAL;
    }

    pthread_mutex_lock(&player->stateLock);
    while (!photo_player_should_stop(player) &&
        player->swipeFinish == HSVC_AV_PHOTO_SWIPE_FINISH_NONE &&
        (player->swipeProgressPercent == renderedPercent ||
         (renderedPercent < 0 && player->swipeProgressPercent <= 0))) {
        pthread_cond_wait(&player->stateCond, &player->stateLock);
    }
    *outPercent = player->swipeProgressPercent;
    *outFinish = player->swipeFinish;
    if (photo_player_should_stop(player)) {
        ret = -ECANCELED;
    }
    pthread_mutex_unlock(&player->stateLock);
    return ret;
}

typedef struct PhotoEffectEmitArgs {
    HsvcAvPhotoPlayer *player;
    HsvcAvPhotoSurface *oldSurface;
    HsvcAvPhotoSurface *next;
    HsvcAvPhotoSurface *cellFrame;
    HsvcAvPhotoSurface *directFrame;
    HsvcAvPhotoSurface *frontFrame;
    HsvcAvPhotoSurface *blankOld;
    bool hasOld;
    bool animating;
    bool renderDirectToFront;
    bool directPresent;
    bool defaultDirectPresent;
    bool directGridPresent;
    int slotCount;
    int activeSlot;
    HsvcPhotoEffectType renderEffect;
    bool suppressFirstFrame;
    bool paceDisplay;
} PhotoEffectEmitArgs;


static int photo_player_emit_effect_progress(PhotoEffectEmitArgs *a, float progress,
    bool *firstFrameNotified, int *renderedFrames, int64_t *geRenderUs, int64_t *presentUs, int64_t *maxFrameUs)
{
    int ret = 0;
    int64_t frameStartUs;
    int64_t renderStartUs;
    int64_t renderEndUs;
    int64_t presentStartUs;
    int64_t frameEndUs;
    int64_t frameUs;
    HsvcAvPhotoSurface *renderFrame;
    HsvcAvPhotoSurface *effectOldSurface;
    const HsvcAvPhotoSurface *presentFrame;

    if (!a || !a->player || !a->next || !firstFrameNotified || !renderedFrames ||
        !geRenderUs || !presentUs || !maxFrameUs) {
        return -EINVAL;
    }

    frameStartUs = photo_trace_now_us();
    renderFrame = a->cellFrame;
    if (a->renderDirectToFront) {
        renderFrame = a->frontFrame;
    } else if (a->directPresent) {
        ret = a->player->sink.acquire(a->player->sink.opaque, a->directFrame);
        if (ret < 0) {
            return ret;
        }
        renderFrame = a->directFrame;
    }
#if HSVC_AV_PHOTO_ENABLE_DEFAULT_FB_SINK
    if (a->directPresent || a->renderDirectToFront) {
        photo_fb_invalidate_surface(&g_photoFbSink, renderFrame);
    }
#endif
    renderStartUs = photo_trace_now_us();
    effectOldSurface = a->hasOld ? a->oldSurface : (a->animating ? a->blankOld : NULL);
    ret = hsvc_av_photo_effect_render_with_context(&a->player->effectCtx, effectOldSurface,
        a->next, renderFrame, a->renderEffect, progress);
    renderEndUs = photo_trace_now_us();
    *geRenderUs += renderEndUs - renderStartUs;
    presentFrame = renderFrame;
#if HSVC_AV_PHOTO_ENABLE_DEFAULT_FB_SINK
    if (ret < 0 && a->directPresent) {
        photo_fb_discard_render_surface(renderFrame);
    }
#endif
    if (ret >= 0 && a->slotCount > 1 && !a->directGridPresent) {
        ret = photo_grid_update_canvas(a->player, a->activeSlot, renderFrame);
        presentFrame = &a->player->gridCanvas;
    }
    if (ret < 0) {
        return ret;
    }
    presentStartUs = photo_trace_now_us();
#if HSVC_AV_PHOTO_ENABLE_DEFAULT_FB_SINK
    if (a->renderDirectToFront) {
        photo_fb_invalidate_surface(&g_photoFbSink, a->frontFrame);
        ret = photo_fb_pan_page(&g_photoFbSink, 0);
        if (ret == 0) {
            ret = photo_fb_wait_vsync(&g_photoFbSink);
        }
        if (ret < 0) {
            return ret;
        }
    } else if (a->directGridPresent) {
        ret = photo_grid_present_direct(a->player, a->activeSlot, renderFrame);
        if (ret < 0) {
            return ret;
        }
    } else if (a->animating && a->defaultDirectPresent && HSVC_AV_PHOTO_FB_TEMP_PAGES > 2 &&
        g_photoFbSink.bgraTempPages) {
        ret = photo_fb_commit_render_surface(presentFrame, !a->paceDisplay);
        if (ret < 0) {
            photo_fb_discard_render_surface(presentFrame);
            return ret;
        }
    } else if (a->directPresent &&
        (HSVC_AV_PHOTO_FB_TEMP_PAGES <= 2 || g_photoFbSink.bgraTempPages)) {
        ret = photo_fb_present_render_surface_sync(presentFrame);
        if (ret < 0) {
            photo_fb_discard_render_surface(presentFrame);
            return ret;
        }
    } else if (a->directPresent) {
        ret = a->player->sink.commit(a->player->sink.opaque, presentFrame);
        if (ret < 0) {
            photo_fb_discard_render_surface(presentFrame);
            return ret;
        }
    } else
#endif
    if (a->player->sink.present) {
        ret = a->player->sink.present(a->player->sink.opaque, presentFrame);
        if (ret < 0) {
            return ret;
        }
    }
    frameEndUs = photo_trace_now_us();
    *presentUs += frameEndUs - presentStartUs;
    frameUs = frameEndUs - frameStartUs;
    if (frameUs > *maxFrameUs) {
        *maxFrameUs = frameUs;
    }
    (*renderedFrames)++;
    if (!*firstFrameNotified && a->player->firstFrame && !a->suppressFirstFrame) {
        *firstFrameNotified = true;
        photo_player_mark_first_frame(a->player);
        a->player->firstFrame(a->player->firstFrameOpaque);
    }
    return 0;
}

static int photo_player_swipe_frame_count(int totalFrames, float from, float to, int minFrames)
{
    float delta = from > to ? from - to : to - from;
    int n = totalFrames <= 1 ? 1 : (int)(delta * (float)(totalFrames - 1) + 0.5f);

    if (n < minFrames) {
        n = minFrames;
    }
    if (n < 1) {
        n = 1;
    }
    return n;
}

static int photo_player_tween_effect_progress(PhotoEffectEmitArgs *a, bool ignorePaused,
    float from, float to, int frameCount, bool *firstFrameNotified, int *renderedFrames,
    int64_t *geRenderUs, int64_t *presentUs, int64_t *maxFrameUs)
{
    int i;
    int ret = 0;

    if (!a || !a->player) {
        return -EINVAL;
    }
    if (frameCount < 1) {
        frameCount = 1;
    }
    for (i = 1; i <= frameCount; ++i) {
        float progress;

        ret = photo_player_wait_if_paused_ex(a->player, ignorePaused, true, true, NULL);
        if (ret < 0) {
            return ret;
        }
        if (photo_player_should_stop(a->player)) {
            return -ECANCELED;
        }
        progress = from + (to - from) * ((float)i / (float)frameCount);
        ret = photo_player_emit_effect_progress(a, progress, firstFrameNotified, renderedFrames,
            geRenderUs, presentUs, maxFrameUs);
        if (ret < 0) {
            return ret;
        }
    }
    return 0;
}

static int photo_player_render_once(HsvcAvPhotoPlayer *player, bool ignorePaused, bool suppressFirstFrame,
    bool forceNullEffect, bool skipHold, bool refreshCurrentSlot)
{
    int64_t traceStartUs = photo_trace_now_us();
    HsvcAvPhotoDecodedImage decoded = {0};
    HsvcAvPhotoSurface cellFrame = {0};
    HsvcAvPhotoSurface directFrame = {0};
    int slotCount = photo_grid_slot_count(player->gridMode);
    if (slotCount == 1) {
        photo_player_free_grid_slots(player);
    }
    bool directPresent = slotCount == 1 && player->sink.acquire && player->sink.commit;
#if HSVC_AV_PHOTO_ENABLE_DEFAULT_FB_SINK
    bool defaultDirectPresent = directPresent &&
        player->sink.acquire == hsvc_av_photo_sink_acquire &&
        player->sink.commit == hsvc_av_photo_sink_commit;
#else
    bool defaultDirectPresent = false;
#endif
    int activeVisualSlot = slotCount > 1 ? player->nextGridSlot % slotCount : 0;
    int activeSlot = slotCount > 1 ? photo_grid_visual_slot_to_storage_slot(player, activeVisualSlot) : 0;
    if (refreshCurrentSlot && slotCount > 1) {
        int currentVisualSlot = (player->nextGridSlot + slotCount - 1) % slotCount;
        int currentSlot = photo_grid_visual_slot_to_storage_slot(player, currentVisualSlot);
        activeSlot = player->slots[currentSlot].pixels ? currentSlot : activeSlot;
        activeVisualSlot = player->slots[currentSlot].pixels ? currentVisualSlot : activeVisualSlot;
    }
    int cellX = 0;
    int cellY = 0;
    int cellW = player->outputWidth;
    int cellH = player->outputHeight;
    photo_grid_cell_rect(player->gridMode, player->outputWidth, player->outputHeight, activeSlot, &cellX, &cellY,
        &cellW, &cellH);
    (void)cellX;
    (void)cellY;

    int ret = photo_player_wait_if_paused_ex(player, ignorePaused, true, true, NULL);
    if (ret < 0) {
        return ret;
    }
    int64_t decodeStartUs = photo_trace_now_us();
    bool decodedFromCache = false;
#if HSVC_AV_ENABLE_PHOTO_PRELOAD
    bool cacheEnabled = slotCount == 1;
#else
    bool cacheEnabled = false;
#endif
    if (cacheEnabled) {
        ret = photo_player_acquire_decoded(player, player->uri, cellW, cellH, player->displayMode,
            &decoded, &decodedFromCache);
    } else {
        ret = player->decode(player->decodeOpaque, player->uri, cellW, cellH, player->displayMode, &decoded);
    }
    int64_t decodeUs = photo_trace_now_us() - decodeStartUs;
    if (ret < 0) {
        return ret;
    }
    HsvcAvPhotoSurface *next = &decoded.surface;
    ret = photo_player_wait_if_paused_ex(player, ignorePaused, true, true, NULL);
    if (ret < 0) {
        if (ret == -ECANCELED && !photo_player_swipe_discard_next(player)) {
            if (cacheEnabled && !decoded.stream) {
                photo_player_cache_keep_decoded(player, player->uri, next, decodedFromCache);
                photo_player_bind_current_from_cache(player, player->uri);
            } else {
                photo_player_adopt_next_as_old(player, next, slotCount, activeSlot);
            }
        }
        photo_player_release_decoded(&decoded, decodedFromCache);
        return ret;
    }
    if (photo_player_should_stop(player)) {
        if (!photo_player_swipe_discard_next(player)) {
            if (cacheEnabled && !decoded.stream) {
                photo_player_cache_keep_decoded(player, player->uri, next, decodedFromCache);
                photo_player_bind_current_from_cache(player, player->uri);
            } else {
                photo_player_adopt_next_as_old(player, next, slotCount, activeSlot);
            }
        }
        photo_player_release_decoded(&decoded, decodedFromCache);
        return -ECANCELED;
    }
    int sinkRenderW = slotCount > 1 ? player->outputWidth : next->width;
    int sinkRenderH = slotCount > 1 ? player->outputHeight : next->height;
    int sinkTargetW = player->targetWidth > 0 ? player->targetWidth :
        (slotCount > 1 ? player->outputWidth : cellW);
    int sinkTargetH = player->targetHeight > 0 ? player->targetHeight :
        (slotCount > 1 ? player->outputHeight : cellH);
    ret = photo_player_open_sink_if_needed(player, sinkRenderW, sinkRenderH, sinkTargetW, sinkTargetH);
    if (ret < 0) {
        photo_player_release_decoded(&decoded, decodedFromCache);
        return ret;
    }
#if HSVC_AV_PHOTO_ENABLE_DEFAULT_FB_SINK
    HsvcAvPhotoZoomRect initialZoomRect;
    photo_player_get_zoom_rect(player, &initialZoomRect);
    if (initialZoomRect.valid) {
        ret = photo_player_apply_zoom(player);
        if (ret < 0) {
            photo_player_release_decoded(&decoded, decodedFromCache);
            return ret;
        }
    }
#endif
    bool firstFrameNotified = false;
    int renderedFrames = 0;
    int64_t geRenderUs = 0;
    int64_t presentUs = 0;
    int64_t maxFrameUs = 0;
    HsvcAvPhotoSurface blankOld = {0};
    if (decoded.stream) {
        pthread_mutex_lock(&player->stateLock);
        player->effectInProgress = false;
        pthread_mutex_unlock(&player->stateLock);
        HsvcAvPhotoSurface *streamSlot = slotCount > 1 ? &player->slots[activeSlot] : &player->current;
        if (streamSlot == &player->current) {
            photo_player_free_current(player);
        } else {
            hsvc_av_photo_surface_free(streamSlot);
        }
        /* Negative means play animated streams to decoder EOS; zero keeps refresh paths first-frame only. */
        int maxPlayMs = skipHold ? 0 : -1;
        bool streamIgnorePaused = ignorePaused && skipHold;
        ret = photo_player_present_stream(player, &decoded, slotCount, activeSlot, maxPlayMs,
            &renderedFrames, &presentUs, &firstFrameNotified, streamIgnorePaused, suppressFirstFrame,
            slotCount > 1 ? streamSlot : NULL);
        if (ret >= 0 && ret != HSVC_AV_PHOTO_PLAY_RESTART_REQUESTED && slotCount > 1 && !refreshCurrentSlot) {
            player->nextGridSlot = (activeVisualSlot + 1) % slotCount;
        }
        int64_t totalUs = photo_trace_now_us() - traceStartUs;
        int64_t playUs = totalUs - decodeUs;
        if (playUs < 0) {
            playUs = 0;
        }
        //printf("[photo_effect_trace] effect=%d(%s) size=%dx%d has_old=0 frames=stream start=0 rendered=%d "
        //    "ret=%d decode_us=%lld ge_us=%lld present_us=%lld max_frame_us=%lld total_us=%lld play_us=%lld\n",
        //    (int)HSVC_PHOTO_EFFECT_NULL, hsvc_av_photo_effect_name(HSVC_PHOTO_EFFECT_NULL), cellW, cellH,
        //    renderedFrames, ret, (long long)decodeUs, (long long)geRenderUs, (long long)presentUs,
        //    (long long)maxFrameUs, (long long)totalUs, (long long)playUs);
        photo_player_decoded_image_free(&decoded);
        if (ret == HSVC_AV_PHOTO_PLAY_RESTART_REQUESTED) {
            photo_player_free_current(player);
            player->zoomSnapshotActive = false;
            return ret;
        }
        return ret < 0 ? ret : HSVC_AV_PHOTO_PLAY_HOLD_CONSUMED;
    }
    HsvcAvPhotoSurface *oldSurface = slotCount > 1 ? &player->slots[activeSlot] : &player->current;
    bool hasOld = oldSurface->pixels && oldSurface->width == next->width && oldSurface->height == next->height;
    HsvcPhotoEffectType effect = HSVC_PHOTO_EFFECT_NULL;
    HsvcPhotoEffectType renderEffect = HSVC_PHOTO_EFFECT_NULL;
    if (!forceNullEffect) {
        player->realEffectType = hsvc_av_photo_effect_resolve(player->effectType, player->realEffectType);
        effect = player->realEffectType;
        int rotateType = hsvc_av_photo_player_get_rotate_type(player);
        int mirrorType = hsvc_av_photo_player_get_mirror_type(player);
        renderEffect = hsvc_av_photo_effect_remap_for_orient(effect, rotateType, mirrorType);
    }
    bool directGridPresent = photo_grid_can_direct_present(player, slotCount);
    if (directGridPresent) {
        hsvc_av_photo_surface_free(&player->gridCanvas);
    }
    int frames = renderEffect != HSVC_PHOTO_EFFECT_NULL ?
        hsvc_av_photo_effect_transition_frames(renderEffect, next->width, next->height) : 1;
    int startFrame = hasOld && frames > 1 && !photo_effect_can_present_start_frame(renderEffect) ? 1 : 0;
    bool animating = frames > 1;
    photo_player_set_effect_in_progress(player, animating);
    HsvcAvPhotoSurfaceFormat renderFormat = animating ? photo_anim_surface_format() : HSVC_AV_PHOTO_SURFACE_BGRA8888;
    bool renderDirectToFront = defaultDirectPresent && frames == 1;
    HsvcAvPhotoSurface frontFrame = {0};
#if HSVC_AV_PHOTO_ENABLE_DEFAULT_FB_SINK
    if (renderDirectToFront) {
        photo_fb_get_front_surface(&g_photoFbSink, &frontFrame);
        if (!frontFrame.pixels || frontFrame.width != next->width || frontFrame.height != next->height) {
            photo_player_release_decoded(&decoded, decodedFromCache);
            return -EINVAL;
        }
    }
#endif
    if (!directPresent) {
        ret = hsvc_av_photo_surface_alloc_format(&cellFrame, next->width, next->height, renderFormat);
        if (ret < 0) {
            photo_player_release_decoded(&decoded, decodedFromCache);
            return ret;
        }
    }
    if (slotCount > 1 && !directGridPresent) {
        ret = photo_grid_rebuild_canvas_format(player, renderFormat);
    }
    if (ret >= 0 && !hasOld && animating) {
        ret = hsvc_av_photo_surface_alloc_format(&blankOld, next->width, next->height, renderFormat);
        if (ret >= 0) {
            ret = hsvc_av_photo_surface_clear_with_context(&player->effectCtx, &blankOld);
        }
    }
    if (ret < 0) {
        photo_player_release_decoded(&decoded, decodedFromCache);
        hsvc_av_photo_surface_free(&cellFrame);
        hsvc_av_photo_surface_free(&blankOld);
        return ret;
    }
    hsvc_av_photo_surface_cache_clean(next);
    if (hasOld) {
        hsvc_av_photo_surface_cache_clean(oldSurface);
    } else if (animating) {
        hsvc_av_photo_surface_cache_clean(&blankOld);
    }
#if HSVC_AV_PHOTO_ENABLE_DEFAULT_FB_SINK
    if (renderDirectToFront) {
        hsvc_av_photo_surface_cache_clean(&frontFrame);
    } else
#endif
    if (!directPresent) {
        hsvc_av_photo_surface_cache_clean(&cellFrame);
    }
    bool previousCacheManaged = player->effectCtx.cacheManagedByCaller;
    player->effectCtx.cacheManagedByCaller = true;
    bool swipeMode = false;
    bool keepOldSurface = false;
    PhotoEffectEmitArgs emitArgs = {
        .player = player,
        .oldSurface = oldSurface,
        .next = next,
        .cellFrame = &cellFrame,
        .directFrame = &directFrame,
        .frontFrame = &frontFrame,
        .blankOld = &blankOld,
        .hasOld = hasOld,
        .animating = animating,
        .renderDirectToFront = renderDirectToFront,
        .directPresent = directPresent,
        .defaultDirectPresent = defaultDirectPresent,
        .directGridPresent = directGridPresent,
        .slotCount = slotCount,
        .activeSlot = activeSlot,
        .renderEffect = renderEffect,
        .suppressFirstFrame = suppressFirstFrame,
        .paceDisplay = false,
    };
    if (player->stateInitialized) {
        pthread_mutex_lock(&player->stateLock);
        swipeMode = slotCount == 1 && animating &&
            (photo_player_swipe_interactive_locked(player) ||
             player->swipeFinish != HSVC_AV_PHOTO_SWIPE_FINISH_NONE ||
             player->swipeAborting);
        pthread_mutex_unlock(&player->stateLock);
    }
    emitArgs.paceDisplay = false;
    bool runStandardAnim = !swipeMode;
    if (swipeMode) {
        int renderedPercent = -1;
        float shownProgress = -1.0f;

        /* The 50px switch already selected this photo. Preload while the finger is still down. */
        if (cacheEnabled && !decoded.stream) {
            photo_player_kick_preload(player, cellW, cellH, player->displayMode);
        }
        while (true) {
            float from;
            float target;
            int tweenFrames;

            ret = photo_player_wait_if_paused_ex(player, ignorePaused, true, true, NULL);
            if (ret < 0) {
                break;
            }
            if (photo_player_should_stop(player)) {
                if (shownProgress >= 0.0f) {
                    (void)photo_player_emit_effect_progress(&emitArgs, 1.0f, &firstFrameNotified,
                        &renderedFrames, &geRenderUs, &presentUs, &maxFrameUs);
                }
                ret = -ECANCELED;
                break;
            }
            int percent = 0;
            int finish = HSVC_AV_PHOTO_SWIPE_FINISH_NONE;
            ret = photo_player_wait_swipe_progress(player, renderedPercent, &percent, &finish);
            if (ret < 0) {
                if (shownProgress >= 0.0f) {
                    (void)photo_player_emit_effect_progress(&emitArgs, 1.0f, &firstFrameNotified,
                        &renderedFrames, &geRenderUs, &presentUs, &maxFrameUs);
                }
                break;
            }
            if (finish != HSVC_AV_PHOTO_SWIPE_FINISH_NONE) {
                bool commit = finish == HSVC_AV_PHOTO_SWIPE_FINISH_COMMIT;

                if (shownProgress < 0.0f) {
                    /* Flick: released before decode showed a frame. Use the normal 0→100 animation. */
                    if (commit) {
                        runStandardAnim = true;
                    } else {
                        keepOldSurface = true;
                    }
                } else {
                    target = commit ? 1.0f : 0.0f;
                    from = shownProgress;
                    tweenFrames = photo_player_swipe_frame_count(frames, from, target, 1);
                    if (!commit && cacheEnabled && !decoded.stream) {
                        photo_player_kick_preload(player, cellW, cellH, player->displayMode);
                    }
                    emitArgs.paceDisplay = true;
                    ret = photo_player_tween_effect_progress(&emitArgs, ignorePaused, from, target,
                        tweenFrames, &firstFrameNotified, &renderedFrames, &geRenderUs,
                        &presentUs, &maxFrameUs);
                    if (ret == -ECANCELED) {
                        (void)photo_player_emit_effect_progress(&emitArgs, target, &firstFrameNotified,
                            &renderedFrames, &geRenderUs, &presentUs, &maxFrameUs);
                    }
                    emitArgs.paceDisplay = false;
                    if (ret >= 0 && !commit) {
                        keepOldSurface = true;
                    }
                }
                break;
            }
            /* Finger still down after decode: jump to the finger position, no tween. */
            target = (float)percent / 100.0f;
            ret = photo_player_emit_effect_progress(&emitArgs, target, &firstFrameNotified,
                &renderedFrames, &geRenderUs, &presentUs, &maxFrameUs);
            if (ret < 0) {
                break;
            }
            shownProgress = target;
            renderedPercent = percent;
        }
        if (ret < 0) {
            runStandardAnim = false;
        }
    }
    if (runStandardAnim && cacheEnabled && !decoded.stream) {
        photo_player_kick_preload(player, cellW, cellH, player->displayMode);
    }
    if (runStandardAnim) {
        for (int i = startFrame; i < frames; ++i) {
            float progress;

            ret = photo_player_wait_if_paused_ex(player, ignorePaused, true, true, NULL);
            if (ret < 0) {
                break;
            }
            if (photo_player_should_stop(player)) {
                if (i > startFrame) {
                    (void)photo_player_emit_effect_progress(&emitArgs, 1.0f, &firstFrameNotified,
                        &renderedFrames, &geRenderUs, &presentUs, &maxFrameUs);
                }
                ret = -ECANCELED;
                break;
            }
            progress = frames <= 1 ? 1.0f : (float)i / (float)(frames - 1);
            ret = photo_player_emit_effect_progress(&emitArgs, progress, &firstFrameNotified,
                &renderedFrames, &geRenderUs, &presentUs, &maxFrameUs);
            if (ret < 0) {
                break;
            }
        }
    }

    if (ret >= 0 && !keepOldSurface) {
#if HSVC_AV_PHOTO_ENABLE_DEFAULT_FB_SINK
        if (renderDirectToFront) {
            if (g_photoFbSink.lockInitialized) {
                pthread_mutex_lock(&g_photoFbSink.lock);
                photo_fb_reset_page_states_locked(&g_photoFbSink);
                pthread_cond_broadcast(&g_photoFbSink.cond);
                pthread_mutex_unlock(&g_photoFbSink.lock);
            }
            photo_fb_release_temp_pages(&g_photoFbSink);
            if (cacheEnabled) {
                photo_player_cache_keep_decoded(player, player->uri, next, decodedFromCache);
                photo_player_bind_current_from_cache(player, player->uri);
            } else {
                photo_player_free_current(player);
                player->current = frontFrame;
                player->currentOwnedBySink = true;
            }
        } else if (defaultDirectPresent) {
            HsvcAvPhotoSurface front = {0};
            PHOTO_FB_TRACE("render done, move final frame to front");
            ret = photo_fb_present_static_surface(&g_photoFbSink, next, &front);
            if (ret >= 0) {
                if (cacheEnabled) {
                    photo_player_cache_keep_decoded(player, player->uri, next, decodedFromCache);
                    photo_player_bind_current_from_cache(player, player->uri);
                } else {
                    photo_player_free_current(player);
                    player->current = front;
                    player->currentOwnedBySink = true;
                }
            }
        } else
#endif
        {
            if (oldSurface == &player->current) {
                if (cacheEnabled) {
                    photo_player_cache_keep_decoded(player, player->uri, next, decodedFromCache);
                    photo_player_bind_current_from_cache(player, player->uri);
                } else {
                    photo_player_free_current(player);
                    *oldSurface = *next;
                    memset(next, 0, sizeof(*next));
                }
            } else {
                ret = photo_grid_store_slot_surface(player, oldSurface, next);
            }
            if (ret >= 0) {
                if (slotCount > 1) {
                    if (!refreshCurrentSlot) {
                        player->nextGridSlot = (activeVisualSlot + 1) % slotCount;
                    }
                    if (directGridPresent) {
                        ret = photo_grid_present_direct_front(player, activeSlot, oldSurface);
                    } else if (animating && player->sink.present) {
                        ret = photo_grid_rebuild_canvas_format(player, HSVC_AV_PHOTO_SURFACE_BGRA8888);
                        if (ret >= 0) {
                            ret = player->sink.present(player->sink.opaque, &player->gridCanvas);
                        }
                    }
                } else if (animating && player->sink.present) {
                    ret = player->sink.present(player->sink.opaque, oldSurface);
                }
            }
        }
        if (cacheEnabled) {
            photo_player_kick_preload(player, cellW, cellH, player->displayMode);
        }
    } else if (keepOldSurface) {
        if (cacheEnabled && !decoded.stream) {
            photo_player_cache_keep_decoded(player, player->uri, next, decodedFromCache);
            photo_player_kick_preload(player, cellW, cellH, player->displayMode);
        } else if (!decoded.stream) {
#if HSVC_AV_ENABLE_PHOTO_PRELOAD
            photo_player_hold_aborted_next(player, next);
#endif
        }
    } else if (ret == -ECANCELED && !photo_player_swipe_discard_next(player)) {
        /*
         * A new photo interrupted this transition. Keep the already-decoded
         * next frame as current so the following effect uses 2->3, not 1->3.
         * Steal the buffer; do not copy or present it again.
         */
        if (cacheEnabled && !decoded.stream) {
            photo_player_cache_keep_decoded(player, player->uri, next, decodedFromCache);
            photo_player_bind_current_from_cache(player, player->uri);
        } else {
            photo_player_adopt_next_as_old(player, next, slotCount, activeSlot);
        }
    }
    photo_player_release_decoded(&decoded, decodedFromCache);
    hsvc_av_photo_surface_free(&cellFrame);
    hsvc_av_photo_surface_free(&blankOld);
    player->effectCtx.cacheManagedByCaller = previousCacheManaged;
    photo_player_clear_swipe_state(player);
    int64_t totalUs = photo_trace_now_us() - traceStartUs;
    int64_t playUs = totalUs - decodeUs;
    if (playUs < 0) {
        playUs = 0;
    }
    //printf("[photo_effect_trace] effect=%d(%s) size=%dx%d has_old=%d frames=%d start=%d rendered=%d "
    //    "ret=%d decode_us=%lld ge_us=%lld present_us=%lld max_frame_us=%lld total_us=%lld play_us=%lld\n",
    //    (int)effect, hsvc_av_photo_effect_name(effect), cellW, cellH, hasOld ? 1 : 0, frames, startFrame,
    //    renderedFrames, ret, (long long)decodeUs, (long long)geRenderUs, (long long)presentUs,
    //    (long long)maxFrameUs, (long long)totalUs, (long long)playUs);
    return ret;
}

static void *photo_player_render_thread(void *arg)
{
    HsvcAvPhotoPlayer *player = (HsvcAvPhotoPlayer *)arg;
    pthread_mutex_lock(&player->renderLock);
    do {
        bool suppressFirstFrame = photo_player_first_frame_shown(player);
        player->renderResult = photo_player_render_once(player, true, suppressFirstFrame, false, false, false);
        photo_player_apply_pending_grid_mode(player);
    } while (player->renderResult == HSVC_AV_PHOTO_PLAY_RESTART_REQUESTED &&
        !photo_player_should_stop(player));
    if (player->renderResult == HSVC_AV_PHOTO_PLAY_RESTART_REQUESTED) {
        player->renderResult = -ECANCELED;
    }
    while (true) {
        pthread_mutex_lock(&player->stateLock);
        bool applyDeferredZoom = player->renderResult >= 0 && player->deferredZoomRefresh &&
            player->zoomRectValid;
        if (applyDeferredZoom) {
            player->deferredZoomRefresh = false;
            pthread_mutex_unlock(&player->stateLock);
            int zoomRet = photo_player_refresh_zoom_locked(player);
            if (zoomRet < 0 && player->renderResult >= 0) {
                player->renderResult = zoomRet;
            }
            continue;
        }
        if (player->renderResult < 0 || !player->zoomRectValid) {
            player->deferredZoomRefresh = false;
        }
        player->effectInProgress = false;
        pthread_mutex_unlock(&player->renderLock);
        pthread_mutex_unlock(&player->stateLock);
        break;
    }
    return NULL;
}

static int photo_player_open_sink_if_needed(HsvcAvPhotoPlayer *player, int width, int height,
    int targetWidth, int targetHeight)
{
    if (!player) {
        return -EINVAL;
    }
    if (targetWidth <= 0) {
        targetWidth = width;
    }
    if (targetHeight <= 0) {
        targetHeight = height;
    }
    if (width <= 0 || height <= 0 || targetWidth <= 0 || targetHeight <= 0) {
        return -EINVAL;
    }
    if (player->sinkOpened && player->sinkWidth == width && player->sinkHeight == height &&
        player->sinkTargetWidth == targetWidth && player->sinkTargetHeight == targetHeight) {
        return 0;
    }

    int ret = 0;
    if (player->sink.openScaled) {
        ret = player->sink.openScaled(player->sink.opaque, width, height, targetWidth, targetHeight);
    } else if (player->sink.open) {
        ret = player->sink.open(player->sink.opaque, width, height);
    }
    if (ret < 0) {
        player->sinkOpened = false;
        player->sinkWidth = 0;
        player->sinkHeight = 0;
        player->sinkTargetWidth = 0;
        player->sinkTargetHeight = 0;
        return ret;
    }
    if (player->sink.openScaled || player->sink.open) {
        player->sinkOpened = true;
        player->sinkWidth = width;
        player->sinkHeight = height;
        player->sinkTargetWidth = targetWidth;
        player->sinkTargetHeight = targetHeight;
    }
    return 0;
}

int hsvc_av_photo_player_play(HsvcAvPhotoPlayer *player)
{
    if (!player || !player->initialized || !player->created || !player->decode) {
        return -EINVAL;
    }
    photo_player_start_play(player);

    player->renderResult = 0;
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, HSVC_AV_PHOTO_THREAD_STACK_SIZE);
    player->renderThreadStarted = true;
    int createRet = pthread_create(&player->renderThread, &attr, photo_player_render_thread, player);
    pthread_attr_destroy(&attr);
    if (createRet != 0) {
        player->renderThreadStarted = false;
        photo_player_set_play_state(player, false, false, false);
        return -createRet;
    }
    pthread_join(player->renderThread, NULL);
    player->renderThreadStarted = false;
    photo_player_apply_pending_grid_mode(player);

    int ret = player->renderResult;
    if (ret == HSVC_AV_PHOTO_PLAY_HOLD_CONSUMED) {
        ret = 0;
    } else if (ret >= 0) {
        ret = sleep_ms_interruptible(player, player->holdMs, false);
    }
    return photo_player_finish_play(player, ret);
}

static int photo_player_render_static_locked(HsvcAvPhotoPlayer *player)
{
    int ret = photo_player_render_once(player, true, true, true, true, true);
    photo_player_apply_pending_grid_mode(player);
    return ret == HSVC_AV_PHOTO_PLAY_HOLD_CONSUMED ? 0 : ret;
}

static int photo_player_refresh_static(HsvcAvPhotoPlayer *player)
{
    if (!player || !player->initialized || !player->created || !player->decode ||
        !player->renderLockInitialized) {
        return -EINVAL;
    }

    if (pthread_mutex_trylock(&player->renderLock) != 0) {
        return photo_player_request_refresh_if_pausing(player) ? 0 : -EBUSY;
    }
    int ret = photo_player_render_static_locked(player);
    pthread_mutex_unlock(&player->renderLock);

    return ret;
}

int hsvc_av_photo_player_refresh_zoom(HsvcAvPhotoPlayer *player)
{
    if (!player || !player->initialized || !player->created || !player->renderLockInitialized) {
        return -EINVAL;
    }

    pthread_mutex_lock(&player->stateLock);
    if (player->effectInProgress) {
        player->deferredZoomRefresh = true;
        pthread_mutex_unlock(&player->stateLock);
        return 0;
    }
    pthread_mutex_unlock(&player->stateLock);

    /*
     * Animated stream playback holds renderLock while paused inside the render
     * thread. Blocking here deadlocks DisplayMgr zoom notify (which also holds
     * g_avMtx). Queue a zoom-only refresh that decodes one still into current.
     */
    if (pthread_mutex_trylock(&player->renderLock) != 0) {
        if (photo_player_request_zoom_refresh_if_pausing(player)) {
            return 0;
        }
        return -EBUSY;
    }
    int ret = photo_player_ensure_zoom_snapshot_and_present_locked(player);
    pthread_mutex_unlock(&player->renderLock);
    return ret;
}

static int photo_player_refresh_zoom_locked(HsvcAvPhotoPlayer *player)
{
#if HSVC_AV_PHOTO_ENABLE_DEFAULT_FB_SINK
    int ret = photo_player_apply_zoom(player);
    if (ret >= 0) {
        ret = photo_player_present_zoom_from_current(player);
    }
#else
    int ret = 0;
#endif
    return ret;
}

static int photo_player_refresh_rotate_steps(HsvcAvPhotoPlayer *player, int steps)
{
    if (!player || steps == 0) {
        return steps == 0 ? 0 : -EINVAL;
    }
    if (!player->initialized || !player->created || !player->decode || !player->renderLockInitialized) {
        return -EINVAL;
    }

    if (pthread_mutex_trylock(&player->renderLock) != 0) {
        bool requested = false;
        pthread_mutex_lock(&player->stateLock);
        if (player->playing && !player->playFinished) {
            if (player->streamPresentActive) {
                player->currentRotateType = photo_player_rotate_with_steps(player->currentRotateType, steps);
                player->rotateOverride = true;
                photo_player_request_stream_restart_locked(player, true);
                requested = true;
            } else if (photo_player_request_refresh_if_pausing_locked(player)) {
                player->currentRotateType = photo_player_rotate_with_steps(player->currentRotateType, steps);
                player->rotateOverride = true;
                requested = true;
            }
            if (requested) {
                pthread_cond_broadcast(&player->stateCond);
            }
        }
        pthread_mutex_unlock(&player->stateLock);
        if (!requested) {
            return -EBUSY;
        }
        return 0;
    }

    int prevRotate = 0;
    pthread_mutex_lock(&player->stateLock);
    prevRotate = player->currentRotateType;
    player->currentRotateType = photo_player_rotate_with_steps(player->currentRotateType, steps);
    player->rotateOverride = true;
    pthread_mutex_unlock(&player->stateLock);

    if (player->decodeLockInitialized) {
        pthread_mutex_lock(&player->decodeLock);
        photo_cache_clear_all(player);
        pthread_mutex_unlock(&player->decodeLock);
    }
    photo_player_free_held_next(player);
    int ret = photo_player_render_static_locked(player);

    pthread_mutex_lock(&player->stateLock);
    player->rotateOverride = false;
    if (ret < 0) {
        player->currentRotateType = prevRotate;
    }
    pthread_mutex_unlock(&player->stateLock);
    pthread_mutex_unlock(&player->renderLock);
    return ret;
}

int hsvc_av_photo_player_refresh(HsvcAvPhotoPlayer *player)
{
    return photo_player_refresh_static(player);
}

int hsvc_av_photo_player_pause(HsvcAvPhotoPlayer *player)
{
    if (!player || !player->initialized || !player->created || !player->stateInitialized) {
        return -EINVAL;
    }

    int ret = 0;
    pthread_mutex_lock(&player->stateLock);
    if (player->paused || player->pauseRequested) {
        ret = 0;
    } else if (player->playFinished || !player->playing) {
        ret = -EINVAL;
    } else {
        player->pauseRequested = true;
    }
    pthread_cond_broadcast(&player->stateCond);
    pthread_mutex_unlock(&player->stateLock);
    return ret;
}

int hsvc_av_photo_player_resume(HsvcAvPhotoPlayer *player)
{
    if (!player || !player->initialized || !player->created || !player->stateInitialized) {
        return -EINVAL;
    }

    int ret = 0;
    pthread_mutex_lock(&player->stateLock);
    if (player->playFinished || !player->playing) {
        ret = -EINVAL;
    } else {
        player->pauseRequested = false;
        player->paused = false;
        player->pauseNotified = false;
        player->pendingRotateSteps = 0;
        player->refreshRequested = false;
        player->zoomRefreshRequested = false;
        pthread_cond_broadcast(&player->stateCond);
    }
    pthread_mutex_unlock(&player->stateLock);
    photo_player_wake_decode(player);
    return ret;
}

static int hsvc_av_photo_player_rotate_steps(HsvcAvPhotoPlayer *player, int steps)
{
    if (!player || !player->initialized || !player->created || !player->stateInitialized) {
        return -EINVAL;
    }
    if (steps == 0) {
        return 0;
    }

    pthread_mutex_lock(&player->stateLock);
    bool active = player->playing && !player->playFinished;
    bool waitForPausePoint = active && player->pauseRequested && !player->paused;
    if (!active) {
        pthread_mutex_unlock(&player->stateLock);
        return -EINVAL;
    }
    if (waitForPausePoint) {
        player->pendingRotateSteps = photo_player_rotate_with_steps(player->pendingRotateSteps, steps);
    }
    pthread_mutex_unlock(&player->stateLock);

    if (waitForPausePoint) {
        return 0;
    }
    return photo_player_refresh_rotate_steps(player, steps);
}

int hsvc_av_photo_player_rotate_clockwise(HsvcAvPhotoPlayer *player)
{
    return hsvc_av_photo_player_rotate_steps(player, 1);
}

int hsvc_av_photo_player_rotate_anticlockwise(HsvcAvPhotoPlayer *player)
{
    return hsvc_av_photo_player_rotate_steps(player, -1);
}

bool hsvc_av_photo_player_is_paused(HsvcAvPhotoPlayer *player)
{
    bool paused = false;
    if (!player || !player->stateInitialized) {
        return false;
    }

    pthread_mutex_lock(&player->stateLock);
    paused = player->paused;
    pthread_mutex_unlock(&player->stateLock);
    return paused;
}

bool hsvc_av_photo_player_has_first_frame(HsvcAvPhotoPlayer *player)
{
    bool firstFrameShown = false;
    if (!player || !player->stateInitialized) {
        return false;
    }

    pthread_mutex_lock(&player->stateLock);
    firstFrameShown = player->firstFrameShown;
    pthread_mutex_unlock(&player->stateLock);
    return firstFrameShown;
}

int hsvc_av_photo_player_stop(HsvcAvPhotoPlayer *player, bool releaseDisplay)
{
    if (!player) {
        return -EINVAL;
    }
    if (player->stateInitialized) {
        pthread_mutex_lock(&player->stateLock);
        player->pauseRequested = false;
        player->paused = false;
        player->pauseNotified = false;
        player->refreshRequested = false;
        player->zoomRefreshRequested = false;
        player->effectInProgress = false;
        player->deferredZoomRefresh = false;
        player->streamNeedsRestart = false;
        player->pauseAfterStreamRestart = false;
        player->swipeInteractive = false;
        pthread_cond_broadcast(&player->stateCond);
        pthread_mutex_unlock(&player->stateLock);
    }
    photo_player_wake_decode(player);
    if (player->renderThreadStarted && !pthread_equal(pthread_self(), player->renderThread)) {
        pthread_join(player->renderThread, NULL);
        player->renderThreadStarted = false;
    }
    photo_player_clear_swipe_state(player);
    if (releaseDisplay) {
        photo_player_stop_preload_thread(player);
        photo_cache_clear_all(player);
        free(player->neighborPrevUri);
        free(player->neighborNextUri);
        player->neighborPrevUri = NULL;
        player->neighborNextUri = NULL;
        photo_player_free_held_next(player);
        photo_player_free_current(player);
        photo_player_free_grid_slots(player);
        if (player->sink.close && player->sinkOpened) {
            player->sink.close(player->sink.opaque);
        } else if (player->sink.clear) {
            player->sink.clear(player->sink.opaque);
        }
        player->sinkOpened = false;
        player->sinkWidth = 0;
        player->sinkHeight = 0;
        player->sinkTargetWidth = 0;
        player->sinkTargetHeight = 0;
    }
    photo_player_set_play_state(player, false, false, false);
    return 0;
}

#if HSVC_AV_PHOTO_ENABLE_DEFAULT_FB_SINK
HSVC_AV_PHOTO_WEAK int hsvc_av_photo_sink_open_scaled(void *opaque, int width, int height,
    int targetWidth, int targetHeight)
{
    (void)opaque;
    if (width <= 0 || height <= 0 || targetWidth <= 0 || targetHeight <= 0) {
        return -EINVAL;
    }
    HsvcAvPhotoFbSink *sink = &g_photoFbSink;
    bool bgraTempPages = width != targetWidth || height != targetHeight;
    PHOTO_FB_TRACE("open request %dx%d target=%dx%d existing_fd=%d temp_pages=%d", width, height,
        targetWidth, targetHeight, sink->fd, HSVC_AV_PHOTO_FB_TEMP_PAGES);
    if (sink->fd >= 0 && sink->pixels && sink->width == width && sink->height == height) {
        sink->bgraTempPages = bgraTempPages;
        photo_fb_configure_page_formats(sink);
        int ret = photo_fb_set_scale(sink, width, height, targetWidth, targetHeight);
        if (ret < 0) {
            PHOTO_FB_TRACE("open reuse set scale ret=%d", ret);
            return ret;
        }
        ret = photo_fb_reset_pages(sink);
        if (ret < 0) {
            PHOTO_FB_TRACE("open reuse reset ret=%d", ret);
            return ret;
        }
        ret = photo_fb_start_display_thread(sink);
        if (ret < 0) {
            PHOTO_FB_TRACE("open reuse start thread ret=%d", ret);
            return ret;
        }
        ret = photo_fb_blank(sink, FB_BLANK_UNBLANK);
        PHOTO_FB_TRACE("open reuse done ret=%d", ret);
        return ret;
    }

    photo_fb_release(sink);
    sink->fd = open(HSVC_AV_PHOTO_FBDEV_PATH, O_RDWR);
    if (sink->fd < 0) {
        return -errno;
    }

    struct fb_var_screeninfo vinfo;
    memset(&vinfo, 0, sizeof(vinfo));
    if (ioctl(sink->fd, FBIOGET_VSCREENINFO, &vinfo) < 0) {
        int ret = -errno;
        photo_fb_release(sink);
        return ret;
    }

    vinfo.xres = (uint32_t)width;
    vinfo.yres = (uint32_t)height;
    vinfo.xres_virtual = (uint32_t)width;
    vinfo.yres_virtual = (uint32_t)height;
    vinfo.xoffset = 0;
    vinfo.yoffset = 0;
    vinfo.bits_per_pixel = 32;
    vinfo.red.offset = 16;
    vinfo.red.length = 8;
    vinfo.green.offset = 8;
    vinfo.green.length = 8;
    vinfo.blue.offset = 0;
    vinfo.blue.length = 8;
    vinfo.transp.offset = 24;
    vinfo.transp.length = 8;
    if (ioctl(sink->fd, FBIOPUT_VSCREENINFO, &vinfo) < 0) {
        int ret = -errno;
        photo_fb_release(sink);
        return ret;
    }
    int ret = photo_fb_set_scale(sink, width, height, targetWidth, targetHeight);
    if (ret < 0) {
        photo_fb_release(sink);
        return ret;
    }

    struct fb_fix_screeninfo finfo;
    memset(&finfo, 0, sizeof(finfo));
    if (ioctl(sink->fd, FBIOGET_FSCREENINFO, &finfo) < 0) {
        int ret = -errno;
        PHOTO_FB_TRACE("open get finfo failed errno=%d", errno);
        photo_fb_release(sink);
        return ret;
    }
    PHOTO_FB_TRACE("open original finfo smem_start=0x%lx smem_len=%u line=%u", finfo.smem_start,
        finfo.smem_len, finfo.line_length);

    sink->width = width;
    sink->height = height;
    sink->targetWidth = targetWidth;
    sink->targetHeight = targetHeight;
    sink->bgraTempPages = bgraTempPages;
    photo_fb_configure_page_formats(sink);

#if HSVC_AV_PHOTO_HAS_HCFB_PUT_FIX
    ret = photo_fb_alloc_page(sink, 0);
    if (ret < 0) {
        photo_fb_release(sink);
        return ret;
    }
    unsigned long phys = (unsigned long)PHY_ADDR(sink->pixels);
    finfo.smem_start = phys;
    finfo.smem_len = (uint32_t)sink->pageSizes[0];
    finfo.line_length = (uint32_t)sink->pagePitches[0];
    if (ioctl(sink->fd, HCFBIOPUT_FSCREENINFO, &finfo) < 0) {
        ret = -errno;
        PHOTO_FB_TRACE("open put finfo failed ptr=%p phys=0x%lx size=%zu pitch=%d errno=%d", sink->pixels,
            phys, sink->size, sink->pitch, errno);
        photo_fb_release(sink);
        return ret;
    }
    sink->finfo = finfo;
    PHOTO_FB_TRACE("open set finfo ptr=%p phys=0x%lx size=%zu pitch=%d", sink->pixels, phys, sink->size,
        sink->pitch);
#else
    photo_fb_release(sink);
    return -ENOSYS;
#endif

    memset(&sink->vinfo, 0, sizeof(sink->vinfo));
    if (ioctl(sink->fd, FBIOGET_VSCREENINFO, &sink->vinfo) < 0) {
        int ret = -errno;
        photo_fb_release(sink);
        return ret;
    }
    sink->pageCount = HSVC_AV_PHOTO_FB_MAX_PAGES;
    if (pthread_mutex_init(&sink->lock, NULL) != 0) {
        photo_fb_release(sink);
        return -ENOMEM;
    }
    if (pthread_cond_init(&sink->cond, NULL) != 0) {
        pthread_mutex_destroy(&sink->lock);
        sink->lockInitialized = false;
        photo_fb_release(sink);
        return -ENOMEM;
    }
    sink->lockInitialized = true;
    if (pthread_mutex_init(&sink->displayIoLock, NULL) != 0) {
        photo_fb_release(sink);
        return -ENOMEM;
    }
    sink->displayIoLockInitialized = true;

    ret = hsvc_av_photo_effect_context_init(&sink->copyCtx);
    if (ret < 0) {
        photo_fb_release(sink);
        return ret;
    }
    sink->copyCtxInitialized = true;

    ret = photo_fb_reset_pages(sink);
    if (ret < 0) {
        PHOTO_FB_TRACE("open reset ret=%d", ret);
        photo_fb_release(sink);
        return ret;
    }
    ret = photo_fb_start_display_thread(sink);
    if (ret < 0) {
        PHOTO_FB_TRACE("open start thread ret=%d", ret);
        photo_fb_release(sink);
        return ret;
    }
    ret = photo_fb_blank(sink, FB_BLANK_UNBLANK);
    PHOTO_FB_TRACE("open done ret=%d pages=%d front=%p", ret, sink->pageCount, sink->pixels);
    return ret;
}

HSVC_AV_PHOTO_WEAK int hsvc_av_photo_sink_open(void *opaque, int width, int height)
{
    return hsvc_av_photo_sink_open_scaled(opaque, width, height, width, height);
}

HSVC_AV_PHOTO_WEAK int hsvc_av_photo_sink_present(void *opaque, const HsvcAvPhotoSurface *surface)
{
    (void)opaque;
    HsvcAvPhotoFbSink *sink = &g_photoFbSink;
    if (!surface || !surface->pixels || surface->width <= 0 || surface->height <= 0 ||
        surface->pitch < photo_fb_format_pitch(surface->width, surface->format) || !sink->copyCtxInitialized) {
        return -EINVAL;
    }

    HsvcAvPhotoSurface back = {0};
    int ret = hsvc_av_photo_sink_acquire(NULL, &back);
    if (ret < 0) {
        return ret;
    }
    if (surface->pixels != back.pixels) {
        ret = hsvc_av_photo_surface_blit_with_context(&sink->copyCtx, surface, &back, 0, 0);
        if (ret < 0) {
            photo_fb_discard_render_surface(&back);
            return ret;
        }
    }
    return hsvc_av_photo_sink_commit(NULL, &back);
}

HSVC_AV_PHOTO_WEAK int hsvc_av_photo_sink_acquire(void *opaque, HsvcAvPhotoSurface *surface)
{
    HsvcAvPhotoPlayer *player = (HsvcAvPhotoPlayer *)opaque;
    HsvcAvPhotoFbSink *sink = &g_photoFbSink;
    if (!surface || sink->fd < 0 || !sink->pixels || sink->pageSize == 0) {
        return -EINVAL;
    }

    if (!sink->lockInitialized) {
        return -EINVAL;
    }

    pthread_mutex_lock(&sink->lock);
    int pageIndex = photo_fb_free_page_locked(sink);
    if (pageIndex < 0) {
        PHOTO_FB_TRACE("acquire wait ready=%d front=%d busy=%d stop=%d", sink->readyCount, sink->frontIndex,
            sink->displayBusy ? 1 : 0, sink->displayThreadStop ? 1 : 0);
    }
    while (pageIndex < 0 && !sink->displayThreadStop) {
        if (photo_player_should_stop(player)) {
            pthread_mutex_unlock(&sink->lock);
            return -ECANCELED;
        }
        struct timespec timeout;
        photo_make_timeout(&timeout, HSVC_AV_PHOTO_ACQUIRE_WAIT_MS);
        pthread_cond_timedwait(&sink->cond, &sink->lock, &timeout);
        pageIndex = photo_fb_free_page_locked(sink);
        if (pageIndex < 0) {
            PHOTO_FB_TRACE("acquire still waiting ready=%d front=%d busy=%d", sink->readyCount,
                sink->frontIndex, sink->displayBusy ? 1 : 0);
        }
    }
    if (sink->displayThreadStop) {
        pthread_mutex_unlock(&sink->lock);
        return -ECANCELED;
    }
    sink->pageStates[pageIndex] = HSVC_AV_PHOTO_FB_PAGE_RENDERING;
    pthread_mutex_unlock(&sink->lock);

    if (!photo_fb_page_ptr(sink, pageIndex)) {
        int ret = photo_fb_alloc_page(sink, pageIndex);
        if (ret < 0) {
            PHOTO_FB_TRACE("acquire alloc page=%d ret=%d", pageIndex, ret);
            pthread_mutex_lock(&sink->lock);
            sink->pageStates[pageIndex] = HSVC_AV_PHOTO_FB_PAGE_FREE;
            pthread_cond_broadcast(&sink->cond);
            pthread_mutex_unlock(&sink->lock);
            return ret;
        }
    }
    uint8_t *pixels = photo_fb_page_ptr(sink, pageIndex);
    if (!pixels) {
        return -EINVAL;
    }
    memset(surface, 0, sizeof(*surface));
    surface->width = sink->width;
    surface->height = sink->height;
    surface->pitch = sink->pagePitches[pageIndex];
    surface->format = sink->pageFormats[pageIndex];
    surface->pixels = pixels;
    PHOTO_FB_TRACE("acquire page=%d ptr=%p", pageIndex, pixels);
    return 0;
}

static int photo_fb_commit_render_surface(const HsvcAvPhotoSurface *surface, bool skipPreVsync)
{
    HsvcAvPhotoFbSink *sink = &g_photoFbSink;
    int pageIndex = photo_fb_page_index(sink, surface);
    if (pageIndex < 0) {
        PHOTO_FB_TRACE("commit unknown surface ptr=%p ret=%d", surface ? surface->pixels : NULL, pageIndex);
        return pageIndex;
    }
    if (!surface || !surface->pixels || sink->fd < 0 || !sink->lockInitialized) {
        PHOTO_FB_TRACE("commit invalid page=%d surface=%p ptr=%p fd=%d lock=%d", pageIndex, surface,
            surface ? surface->pixels : NULL, sink->fd, sink->lockInitialized ? 1 : 0);
        return -EINVAL;
    }

    photo_fb_invalidate_surface(sink, surface);
    pthread_mutex_lock(&sink->lock);
    if (sink->pageStates[pageIndex] != HSVC_AV_PHOTO_FB_PAGE_RENDERING) {
        PHOTO_FB_TRACE("commit bad state page=%d state=%d", pageIndex, sink->pageStates[pageIndex]);
        pthread_mutex_unlock(&sink->lock);
        return -EINVAL;
    }
    sink->pageStates[pageIndex] = HSVC_AV_PHOTO_FB_PAGE_READY;
    sink->pageSkipPreVsync[pageIndex] = skipPreVsync;
    sink->readySeq[pageIndex] = sink->nextReadySeq++;
    sink->readyCount++;
    int readyCount = sink->readyCount;
    pthread_cond_broadcast(&sink->cond);
    pthread_mutex_unlock(&sink->lock);
    PHOTO_FB_TRACE("commit page=%d ptr=%p ready=%d", pageIndex, surface->pixels, readyCount);
    return 0;
}

HSVC_AV_PHOTO_WEAK int hsvc_av_photo_sink_commit(void *opaque, const HsvcAvPhotoSurface *surface)
{
    (void)opaque;
    return photo_fb_commit_render_surface(surface, false);
}

HSVC_AV_PHOTO_WEAK int hsvc_av_photo_sink_clear(void *opaque)
{
    (void)opaque;
    HsvcAvPhotoFbSink *sink = &g_photoFbSink;
    if (sink->fd >= 0 && sink->pixels && sink->size > 0 && sink->pageCount >= 1) {
        photo_fb_reset_pages(sink);
    }
    return 0;
}

HSVC_AV_PHOTO_WEAK int hsvc_av_photo_sink_close(void *opaque)
{
    (void)opaque;
    PHOTO_FB_TRACE("close");
    photo_fb_stop_display_thread(&g_photoFbSink);
#ifdef FB_BLANK_BLANK
    photo_fb_blank(&g_photoFbSink, FB_BLANK_BLANK);
#endif
    photo_fb_release(&g_photoFbSink);
    PHOTO_FB_TRACE("close done");
    return 0;
}
#else
HSVC_AV_PHOTO_WEAK int hsvc_av_photo_sink_open(void *opaque, int width, int height)
{
    (void)opaque;
    (void)width;
    (void)height;
    return -ENOSYS;
}

HSVC_AV_PHOTO_WEAK int hsvc_av_photo_sink_open_scaled(void *opaque, int width, int height,
    int targetWidth, int targetHeight)
{
    (void)opaque;
    (void)width;
    (void)height;
    (void)targetWidth;
    (void)targetHeight;
    return -ENOSYS;
}

HSVC_AV_PHOTO_WEAK int hsvc_av_photo_sink_present(void *opaque, const HsvcAvPhotoSurface *surface)
{
    (void)opaque;
    (void)surface;
    return -ENOSYS;
}

HSVC_AV_PHOTO_WEAK int hsvc_av_photo_sink_clear(void *opaque)
{
    (void)opaque;
    return 0;
}

HSVC_AV_PHOTO_WEAK int hsvc_av_photo_sink_close(void *opaque)
{
    (void)opaque;
    return 0;
}

HSVC_AV_PHOTO_WEAK int hsvc_av_photo_sink_acquire(void *opaque, HsvcAvPhotoSurface *surface)
{
    (void)opaque;
    (void)surface;
    return -ENOSYS;
}

HSVC_AV_PHOTO_WEAK int hsvc_av_photo_sink_commit(void *opaque, const HsvcAvPhotoSurface *surface)
{
    (void)opaque;
    (void)surface;
    return -ENOSYS;
}
#endif

static uint32_t photo_player_test_hash(const char *text)
{
    uint32_t hash = 2166136261U;
    if (!text) {
        return hash;
    }
    while (*text) {
        hash ^= (uint8_t)*text++;
        hash *= 16777619U;
    }
    return hash;
}

static void photo_player_test_fill_surface(HsvcAvPhotoSurface *surface, const char *seed)
{
    uint32_t hash = photo_player_test_hash(seed);
    uint8_t baseR = (uint8_t)(hash >> 16);
    uint8_t baseG = (uint8_t)(hash >> 8);
    uint8_t baseB = (uint8_t)hash;
    int width = surface->width;
    int height = surface->height;

    for (int y = 0; y < height; ++y) {
        uint8_t *row = surface->pixels + (size_t)y * (size_t)surface->pitch;
        for (int x = 0; x < width; ++x) {
            uint8_t *p = row + (size_t)x * 4U;
            p[0] = (uint8_t)(baseB + x * 255 / width);
            p[1] = (uint8_t)(baseG + y * 255 / height);
            p[2] = (uint8_t)(baseR + (x + y) * 127 / (width + height));
            p[3] = 0xff;
        }
    }

    int stripeW = width / 8;
    if (stripeW < 1) {
        stripeW = 1;
    }
    for (int y = height / 4; y < height * 3 / 4; ++y) {
        uint8_t *row = surface->pixels + (size_t)y * (size_t)surface->pitch;
        for (int x = width / 2 - stripeW; x < width / 2 + stripeW; ++x) {
            if (x < 0 || x >= width) {
                continue;
            }
            uint8_t *p = row + (size_t)x * 4U;
            p[0] = 0xff;
            p[1] = 0xff;
            p[2] = 0xff;
            p[3] = 0xff;
        }
    }
}

static uint32_t photo_player_test_checksum(const HsvcAvPhotoSurface *surface)
{
    uint32_t checksum = 2166136261U;
    if (!surface || !surface->pixels) {
        return 0;
    }
    for (int y = 0; y < surface->height; ++y) {
        const uint8_t *row = surface->pixels + (size_t)y * (size_t)surface->pitch;
        for (int x = 0; x < surface->width * 4; ++x) {
            checksum ^= row[x];
            checksum *= 16777619U;
        }
    }
    return checksum;
}

static int PhotoPlayerTestDecode(void *opaque, const char *uri, int width, int height,
    HsvcPhotoDisplayMode displayMode, HsvcAvPhotoDecodedImage *out)
{
    (void)opaque;
    (void)displayMode;
    if (!out || width <= 0 || height <= 0) {
        return -EINVAL;
    }

    int ret = hsvc_av_photo_surface_alloc(&out->surface, width, height);
    if (ret < 0) {
        return ret;
    }
    photo_player_test_fill_surface(&out->surface, uri);
    return 0;
}

static int PhotoPlayerTestDecodeSurface(const char *uri, int width, int height, HsvcAvPhotoSurface *out)
{
    HsvcAvPhotoDecodedImage decoded = {0};
    int ret = PhotoPlayerTestDecode(NULL, uri, width, height, HSVC_PHOTO_DIS_MODE_FULLSCREEN, &decoded);
    if (ret < 0) {
        return ret;
    }
    *out = decoded.surface;
    memset(&decoded.surface, 0, sizeof(decoded.surface));
    photo_player_decoded_image_free(&decoded);
    return 0;
}

static HsvcAvPhotoSinkOps photo_player_test_sink_ops(void)
{
    HsvcAvPhotoSinkOps sink = {0};
    if (hsvc_av_photo_test_get_sink(&sink) == 0) {
        return sink;
    }
    sink.open = hsvc_av_photo_sink_open;
    sink.openScaled = hsvc_av_photo_sink_open_scaled;
    sink.present = hsvc_av_photo_sink_present;
    sink.clear = hsvc_av_photo_sink_clear;
    sink.close = hsvc_av_photo_sink_close;
    return sink;
}

static int PhotoPlayerSinkTest(int argc, char *argv[])
{
    int width = argc > 1 ? atoi(argv[1]) : 640;
    int height = argc > 2 ? atoi(argv[2]) : 360;
    int holdMs = argc > 3 ? atoi(argv[3]) : 1000;
    if (width <= 0 || height <= 0) {
        printf("usage: photo_player sink [width] [height] [hold_ms]\n");
        return -EINVAL;
    }

    HsvcAvPhotoSurface surface = {0};
    HsvcAvPhotoSinkOps sink = photo_player_test_sink_ops();
    int ret = hsvc_av_photo_surface_alloc(&surface, width, height);
    if (ret < 0) {
        printf("[photo_player_sink_test] alloc failed ret=%d\n", ret);
        return ret;
    }
    photo_player_test_fill_surface(&surface, "sink");

    ret = sink.open ? sink.open(sink.opaque, width, height) : -ENOSYS;
    if (ret == 0 && sink.present) {
        ret = sink.present(sink.opaque, &surface);
    }
    printf("[photo_player_sink_test] present ret=%d checksum=0x%08x\n",
        ret, photo_player_test_checksum(&surface));
    if (ret == 0) {
        sleep_ms_interruptible(NULL, holdMs, false);
    }
    if (sink.clear) {
        sink.clear(sink.opaque);
    }
    if (sink.close) {
        sink.close(sink.opaque);
    }
    hsvc_av_photo_surface_free(&surface);
	return ret;
}

static HsvcPhotoEffectType photo_player_test_effect_from_cli(int effect)
{
	switch (effect) {
	case 88:
		return HSVC_PHOTO_EFFECT_OLD_SPLIT_4_ROTATE_OUT_BOTTOM_CCW_CW;
	case 89:
		return HSVC_PHOTO_EFFECT_NEW_SPLIT_4_ROTATE_IN_BOTTOM_CCW_CW;
	default:
		return (HsvcPhotoEffectType)effect;
	}
}

static int PhotoPlayerGeTest(int argc, char *argv[])
{
	int width = argc > 1 ? atoi(argv[1]) : 640;
	int height = argc > 2 ? atoi(argv[2]) : 360;
	int effectArg = argc > 3 ? atoi(argv[3]) : HSVC_PHOTO_EFFECT_FADE;
	HsvcPhotoEffectType effect = photo_player_test_effect_from_cli(effectArg);
	int progressPercent = argc > 4 ? atoi(argv[4]) : 50;
	int holdMs = argc > 5 ? atoi(argv[5]) : 1000;
	if (width <= 0 || height <= 0 || effect < 0 || effect >= HSVC_PHOTO_EFFECT_MAX ||
	    progressPercent < 0 || progressPercent > 100) {
		printf("usage: photo_player ge [width] [height] [effect] [progress_percent] [hold_ms]\n");
		return -EINVAL;
    }

    HsvcAvPhotoSurface oldImage = {0};
    HsvcAvPhotoSurface newImage = {0};
    HsvcAvPhotoSurface dst = {0};
    HsvcAvPhotoEffectContext ctx = {0};
    int ret = hsvc_av_photo_surface_alloc(&oldImage, width, height);
    if (ret == 0) {
        ret = hsvc_av_photo_surface_alloc(&newImage, width, height);
    }
    if (ret == 0) {
        ret = hsvc_av_photo_surface_alloc(&dst, width, height);
    }
    if (ret == 0) {
        ret = hsvc_av_photo_effect_context_init(&ctx);
    }
	if (ret == 0) {
		photo_player_test_fill_surface(&oldImage, "ge-old");
		photo_player_test_fill_surface(&newImage, "ge-new");
		ret = hsvc_av_photo_effect_render_with_context(&ctx, &oldImage, &newImage, &dst,
		    effect, (float)progressPercent / 100.0f);
    }

    uint32_t checksum = photo_player_test_checksum(&dst);
    HsvcAvPhotoSinkOps sink = photo_player_test_sink_ops();
    int sinkRet = ret;
    if (ret == 0) {
        sinkRet = sink.open ? sink.open(sink.opaque, width, height) : -ENOSYS;
        if (sinkRet == 0 && sink.present) {
            sinkRet = sink.present(sink.opaque, &dst);
            sleep_ms_interruptible(NULL, holdMs, false);
        }
        if (sink.clear) {
            sink.clear(sink.opaque);
        }
        if (sink.close) {
            sink.close(sink.opaque);
        }
    }

	printf("[photo_player_ge_test] ge_ret=%d sink_ret=%d effect_arg=%d effect=%d(%s) progress=%d "
	    "checksum=0x%08x\n",
	    ret, sinkRet, effectArg, (int)effect, hsvc_av_photo_effect_name(effect), progressPercent, checksum);
    hsvc_av_photo_effect_context_deinit(&ctx);
    hsvc_av_photo_surface_free(&oldImage);
    hsvc_av_photo_surface_free(&newImage);
    hsvc_av_photo_surface_free(&dst);
    return ret;
}

static int PhotoPlayerTestProgressFrame(const char *uri, const char *secondUri, int width, int height, int holdMs,
	int effectArg, HsvcPhotoEffectType effect, int progressPercent)
{
    HsvcAvPhotoSurface oldImage = {0};
    HsvcAvPhotoSurface newImage = {0};
    HsvcAvPhotoSurface dst = {0};
    HsvcAvPhotoEffectContext ctx = {0};
    int ret = PhotoPlayerTestDecodeSurface(uri, width, height, &oldImage);
    if (ret == 0) {
        ret = PhotoPlayerTestDecodeSurface(secondUri, width, height, &newImage);
    }
    if (ret == 0) {
        ret = hsvc_av_photo_surface_alloc(&dst, width, height);
    }
    if (ret == 0) {
        ret = hsvc_av_photo_effect_context_init(&ctx);
    }
	if (ret == 0) {
		ret = hsvc_av_photo_effect_render_with_context(&ctx, &oldImage, &newImage, &dst,
		    effect, (float)progressPercent / 100.0f);
    }

    uint32_t checksum = photo_player_test_checksum(&dst);
    HsvcAvPhotoSinkOps sink = photo_player_test_sink_ops();
    int sinkRet = ret;
    if (ret == 0) {
        sinkRet = sink.open ? sink.open(sink.opaque, width, height) : -ENOSYS;
        if (sinkRet == 0 && sink.present) {
            sinkRet = sink.present(sink.opaque, &dst);
            sleep_ms_interruptible(NULL, holdMs, false);
        }
        if (sink.clear) {
            sink.clear(sink.opaque);
        }
        if (sink.close) {
            sink.close(sink.opaque);
        }
    }

	printf("[photo_player_test] progress_frame ret=%d sink_ret=%d seed=%s width=%d height=%d effect_arg=%d "
	    "effect=%d(%s) progress=%d checksum=0x%08x\n",
	    ret, sinkRet, uri, width, height, effectArg, (int)effect, hsvc_av_photo_effect_name(effect),
	    progressPercent, checksum);
    hsvc_av_photo_effect_context_deinit(&ctx);
    hsvc_av_photo_surface_free(&oldImage);
    hsvc_av_photo_surface_free(&newImage);
    hsvc_av_photo_surface_free(&dst);
    return ret;
}

static int PhotoPlayerTest(int argc, char *argv[])
{
    const char *uri = argc > 1 ? argv[1] : "photo_player_test";
	int width = argc > 2 ? atoi(argv[2]) : 640;
	int height = argc > 3 ? atoi(argv[3]) : 360;
	int holdMs = argc > 4 ? atoi(argv[4]) : 300;
	int effectArg = argc > 5 ? atoi(argv[5]) : HSVC_PHOTO_EFFECT_FADE;
	HsvcPhotoEffectType effect = photo_player_test_effect_from_cli(effectArg);
	int progressPercent = argc > 6 ? atoi(argv[6]) : -1;

	if (width <= 0 || height <= 0 || effect < 0 || effect >= HSVC_PHOTO_EFFECT_MAX ||
        progressPercent < -1 || progressPercent > 100) {
        printf("usage: photo_player test [seed] [width] [height] [hold_ms] [effect] [progress_percent]\n");
        return -EINVAL;
    }

    char secondUri[HSVC_AV_MAX_URI_LEN];
    snprintf(secondUri, sizeof(secondUri), "%s#next", uri);

	if (progressPercent >= 0) {
		return PhotoPlayerTestProgressFrame(uri, secondUri, width, height, holdMs, effectArg, effect,
		    progressPercent);
	}

    HsvcAvPhotoPlayer player;
    hsvc_av_photo_player_init(&player);
	HsvcAvPhotoSinkOps testSink = photo_player_test_sink_ops();
	if (testSink.open || testSink.present || testSink.clear || testSink.close) {
		hsvc_av_photo_player_set_sink(&player, &testSink);
	}
	hsvc_av_photo_player_set_decoder(&player, PhotoPlayerTestDecode, NULL);
	hsvc_av_photo_player_set_output(&player, width, height);
	hsvc_av_photo_player_set_display_mode(&player, HSVC_PHOTO_DIS_MODE_FULLSCREEN);
	hsvc_av_photo_player_set_effect(&player, effect);
	hsvc_av_photo_player_set_hold_ms(&player, holdMs);

	printf("[photo_player_test] start seed=%s width=%d height=%d effect_arg=%d effect=%d(%s) hold=%d\n",
	    uri, width, height, effectArg, (int)effect, hsvc_av_photo_effect_name(effect), holdMs);

    int ret = hsvc_av_photo_player_create(&player, uri);
    if (ret == 0) {
        ret = hsvc_av_photo_player_play(&player);
    }
    if (ret == 0) {
        ret = hsvc_av_photo_player_create(&player, secondUri);
    }
    if (ret == 0) {
        ret = hsvc_av_photo_player_play(&player);
    }

    hsvc_av_photo_player_stop(&player, true);
    hsvc_av_photo_player_deinit(&player);
    printf("[photo_player_test] done ret=%d\n", ret);
    return ret;
}

#include <kernel/lib/console.h>
CONSOLE_CMD(photo_player, NULL, NULL, CONSOLE_CMD_MODE_SELF, "photo player test entry")
CONSOLE_CMD(test, "photo_player", PhotoPlayerTest, CONSOLE_CMD_MODE_SELF,
    "photo_player test [seed] [width] [height] [hold_ms] [effect] [progress_percent]")
CONSOLE_CMD(sink, "photo_player", PhotoPlayerSinkTest, CONSOLE_CMD_MODE_SELF,
    "photo_player sink [width] [height] [hold_ms]")
CONSOLE_CMD(ge, "photo_player", PhotoPlayerGeTest, CONSOLE_CMD_MODE_SELF,
    "photo_player ge [width] [height] [effect] [progress_percent] [hold_ms]")

#ifdef __HCRTOS__
#if defined(HSVC_AV_ENABLE_PHOTO_EFFECT_PIPELINE) && HSVC_AV_ENABLE_PHOTO_EFFECT_PIPELINE
/* photo effect mode globals live in av.c, consumed by hsvc_av_photo_effect.c */
extern int g_avPhotoEffectRandomMode;
extern int g_avPhotoEffectForcedIndex;

static int AVPhotoEffectRandomModeCmd(int argc, char *argv[])
{
    if (argc >= 2)
        g_avPhotoEffectRandomMode = atoi(argv[1]) ? 1 : 0;
    if (!g_avPhotoEffectRandomMode && argc >= 3) {
        int seq = atoi(argv[2]);
        if (seq < 1 || seq > 98) {
            printf("[photo_player] invalid sequential start %d, valid range: 1..98\n", seq);
            return -1;
        }
        hsvc_av_photo_effect_set_sequential_index((unsigned int)(seq - 1));
        printf("[photo_player] photo effect sequential start=%d\n", seq);
    }
    printf("[photo_player] photo effect random mode=%d (%s)\n", g_avPhotoEffectRandomMode,
        g_avPhotoEffectRandomMode ? "random" : "sequential");
    return 0;
}

static bool AVPhotoEffectTypeValid(int value)
{
    return value >= HSVC_PHOTO_EFFECT_SHUTTERS && value < HSVC_PHOTO_EFFECT_MAX &&
        value != HSVC_PHOTO_EFFECT_RANDOM;
}

static int AVPhotoEffectForceCmd(int argc, char *argv[])
{
    if (argc < 2) {
        printf("usage: photo_player photo_effect <0|effect_type>\n");
        printf("  0: restore random/sequential\n");
        printf("  effect_type: force HsvcPhotoEffectType enum value\n");
        return 0;
    }

    int value = atoi(argv[1]);
    if (value == 0) {
        g_avPhotoEffectForcedIndex = 0;
        printf("[photo_player] photo effect force cleared, mode=%s\n",
            g_avPhotoEffectRandomMode ? "random" : "sequential");
        return 0;
    }
    if (!AVPhotoEffectTypeValid(value)) {
        printf("[photo_player] invalid photo effect type %d\n", value);
        return -1;
    }

    g_avPhotoEffectForcedIndex = value;
    printf("[photo_player] photo effect forced type=%d(%s)\n",
        value, hsvc_av_photo_effect_name((HsvcPhotoEffectType)value));
    return 0;
}

CONSOLE_CMD(photo_effect_random, "photo_player", AVPhotoEffectRandomModeCmd, CONSOLE_CMD_MODE_SELF,
    "set photo effect random mode: 0=sequential [start] 1=random")
CONSOLE_CMD(photo_effect, "photo_player", AVPhotoEffectForceCmd, CONSOLE_CMD_MODE_SELF,
    "force photo effect type: 0=restore <type>=HsvcPhotoEffectType")
#endif
#endif
