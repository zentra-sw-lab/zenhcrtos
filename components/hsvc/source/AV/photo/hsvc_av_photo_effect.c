#include "hsvc_av_photo_effect.h"
#include "hsvc_av_photo_mmz.h"

#include <errno.h>
#include <limits.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#if defined(__HCRTOS__)
#include <cpu_func.h>
#include <kernel/io.h>
#endif

#include "../../common/hsvc_mmz_adapter.h"

#include <pthread.h>
#include "hcge/ge_api.h"

/*
 * Preload lays a photo out on its own thread while the render thread is still
 * issuing effect blits. Both use the same GE context, and its state is not
 * thread-safe. The blur pass can land in the destination while the following
 * sharp blit is redirected, so the blurred background does not match the photo.
 *
 * Do not also call hcge_begin_job() here. That lock is the GE device mutex,
 * and hcge_engine_sync() already holds it across the ioctl. Keeping the job
 * open through sync leaves the mutex owned while LVGL needs it, so a fast
 * swipe deadlocks.
 */
static pthread_mutex_t g_photoGeLock;
static pthread_once_t g_photoGeLockOnce = PTHREAD_ONCE_INIT;

static void photo_ge_lock_init(void)
{
    pthread_mutexattr_t attr;

    pthread_mutexattr_init(&attr);
    pthread_mutexattr_settype(&attr, PTHREAD_MUTEX_RECURSIVE);
    pthread_mutex_init(&g_photoGeLock, &attr);
    pthread_mutexattr_destroy(&attr);
}

static void photo_ge_lock(void)
{
    pthread_once(&g_photoGeLockOnce, photo_ge_lock_init);
    pthread_mutex_lock(&g_photoGeLock);
}

static void photo_ge_unlock(void)
{
    pthread_mutex_unlock(&g_photoGeLock);
}

#if defined(HSVC_AV_PHOTO_SWITCH_EFFECT_ZOOM_PUSH)
#define PHOTO_SWITCH_EFFECT_NEXT HSVC_PHOTO_EFFECT_ZOOM_PUSH_RIGHT_TO_LEFT
#define PHOTO_SWITCH_EFFECT_PREV HSVC_PHOTO_EFFECT_ZOOM_PUSH_LEFT_TO_RIGHT
#elif defined(HSVC_AV_PHOTO_SWITCH_EFFECT_PUSH)
#define PHOTO_SWITCH_EFFECT_NEXT HSVC_PHOTO_EFFECT_PUSH_FROM_RIGHT
#define PHOTO_SWITCH_EFFECT_PREV HSVC_PHOTO_EFFECT_PUSH_FROM_LEFT
#else /* default: zoom push through the axis */
#define PHOTO_SWITCH_EFFECT_NEXT HSVC_PHOTO_EFFECT_ZOOM_PUSH_AXIS_RIGHT_TO_LEFT
#define PHOTO_SWITCH_EFFECT_PREV HSVC_PHOTO_EFFECT_ZOOM_PUSH_AXIS_LEFT_TO_RIGHT
#endif

HsvcPhotoEffectType hsvc_av_photo_switch_effect_next(void)
{
    return PHOTO_SWITCH_EFFECT_NEXT;
}

HsvcPhotoEffectType hsvc_av_photo_switch_effect_prev(void)
{
    return PHOTO_SWITCH_EFFECT_PREV;
}

#define HSVC_PHOTO_PROGRESS_SHIFT 16
#define HSVC_PHOTO_PROGRESS_ONE (1 << HSVC_PHOTO_PROGRESS_SHIFT)
#define HSVC_PHOTO_PROGRESS_HALF (HSVC_PHOTO_PROGRESS_ONE >> 1)
#define HSVC_PHOTO_WAVE_REF_WIDTH 1920
#define HSVC_PHOTO_WAVE_REF_HEIGHT 1080
#define HSVC_PHOTO_WAVE_BANDS_BASE 32
#define HSVC_PHOTO_WAVE_CURVED_BANDS_BASE 48
#define HSVC_PHOTO_WAVE_CURVED_V_BANDS_BASE 96
#define HSVC_PHOTO_WAVE_CURVED_RANDOM_V_BANDS_BASE 128
#define HSVC_PHOTO_WAVE_BANDS_MIN 16
#define HSVC_PHOTO_WAVE_CURVED_BANDS_MIN 24
#define HSVC_PHOTO_WAVE_CURVED_V_BANDS_MIN 32
#define HSVC_PHOTO_WAVE_CURVED_RANDOM_V_BANDS_MIN 40
#define HSVC_PHOTO_WAVE_CURVED_AMP_DIV 8
#define HSVC_PHOTO_WAVE_FACTOR 70164
#define HSVC_PHOTO_TRIG_SHIFT 15
#define HSVC_PHOTO_TRIG_ONE (1 << HSVC_PHOTO_TRIG_SHIFT)
#define HSVC_PHOTO_SCALE_MIN 3277
#define HSVC_PHOTO_ROCHADE_CURVE 70
#define HSVC_PHOTO_MATRIX_ONE HSVC_PHOTO_PROGRESS_ONE
#define HSVC_PHOTO_EFFECT_FRAMES_DEFAULT 36
#define HSVC_PHOTO_EFFECT_FRAMES_MIN 36
#define HSVC_PHOTO_EFFECT_FRAMES_MAX 60
#define HSVC_PHOTO_EFFECT_FRAMES_PER_STEP 24
#define HSVC_PHOTO_2_5D_PAGE_BANDS 24

#ifndef HSVC_AV_PHOTO_RGB565_DITHER_ENABLE
#define HSVC_AV_PHOTO_RGB565_DITHER_ENABLE 1
#endif

#ifndef HSVC_AV_PHOTO_LAYOUT_SMOOTH_SCALE_ENABLE
#define HSVC_AV_PHOTO_LAYOUT_SMOOTH_SCALE_ENABLE 1
#endif

typedef int32_t HsvcPhotoProgressQ;

static uint32_t g_randomState;

static const int16_t hsvc_photo_sin_q15[360] = {
    0, 572, 1144, 1715, 2286, 2856, 3425, 3993, 4560, 5126, 5690, 6252,
    6813, 7371, 7927, 8481, 9032, 9580, 10126, 10668, 11207, 11743, 12275, 12803,
    13328, 13848, 14365, 14876, 15384, 15886, 16384, 16877, 17364, 17847, 18324, 18795,
    19261, 19720, 20174, 20622, 21063, 21498, 21926, 22348, 22763, 23170, 23571, 23965,
    24351, 24730, 25102, 25466, 25822, 26170, 26510, 26842, 27166, 27482, 27789, 28088,
    28378, 28660, 28932, 29197, 29452, 29698, 29935, 30163, 30382, 30592, 30792, 30983,
    31164, 31336, 31499, 31651, 31795, 31928, 32052, 32166, 32270, 32365, 32449, 32524,
    32588, 32643, 32688, 32723, 32748, 32763, 32768, 32763, 32748, 32723, 32688, 32643,
    32588, 32524, 32449, 32365, 32270, 32166, 32052, 31928, 31795, 31651, 31499, 31336,
    31164, 30983, 30792, 30592, 30382, 30163, 29935, 29698, 29452, 29197, 28932, 28660,
    28378, 28088, 27789, 27482, 27166, 26842, 26510, 26170, 25822, 25466, 25102, 24730,
    24351, 23965, 23571, 23170, 22763, 22348, 21926, 21498, 21063, 20622, 20174, 19720,
    19261, 18795, 18324, 17847, 17364, 16877, 16384, 15886, 15384, 14876, 14365, 13848,
    13328, 12803, 12275, 11743, 11207, 10668, 10126, 9580, 9032, 8481, 7927, 7371,
    6813, 6252, 5690, 5126, 4560, 3993, 3425, 2856, 2286, 1715, 1144, 572,
    0, -572, -1144, -1715, -2286, -2856, -3425, -3993, -4560, -5126, -5690, -6252,
    -6813, -7371, -7927, -8481, -9032, -9580, -10126, -10668, -11207, -11743, -12275, -12803,
    -13328, -13848, -14365, -14876, -15384, -15886, -16384, -16877, -17364, -17847, -18324, -18795,
    -19261, -19720, -20174, -20622, -21063, -21498, -21926, -22348, -22763, -23170, -23571, -23965,
    -24351, -24730, -25102, -25466, -25822, -26170, -26510, -26842, -27166, -27482, -27789, -28088,
    -28378, -28660, -28932, -29197, -29452, -29698, -29935, -30163, -30382, -30592, -30792, -30983,
    -31164, -31336, -31499, -31651, -31795, -31928, -32052, -32166, -32270, -32365, -32449, -32524,
    -32588, -32643, -32688, -32723, -32748, -32763, -32768, -32763, -32748, -32723, -32688, -32643,
    -32588, -32524, -32449, -32365, -32270, -32166, -32052, -31928, -31795, -31651, -31499, -31336,
    -31164, -30983, -30792, -30592, -30382, -30163, -29935, -29698, -29452, -29197, -28932, -28660,
    -28378, -28088, -27789, -27482, -27166, -26842, -26510, -26170, -25822, -25466, -25102, -24730,
    -24351, -23965, -23571, -23170, -22763, -22348, -21926, -21498, -21063, -20622, -20174, -19720,
    -19261, -18795, -18324, -17847, -17364, -16877, -16384, -15886, -15384, -14876, -14365, -13848,
    -13328, -12803, -12275, -11743, -11207, -10668, -10126, -9580, -9032, -8481, -7927, -7371,
    -6813, -6252, -5690, -5126, -4560, -3993, -3425, -2856, -2286, -1715, -1144, -572,
};

static int i32_sqrt(int val)
{
    int r = 0;
    int x;
    int shift;

    if (val <= 0) {
        return 0;
    }

    for (shift = 0; shift < 32; shift += 2) {
        x = 0x40000000 >> shift;

        if (x + r <= val) {
            val -= x + r;
            r = (r >> 1) | x;
        } else {
            r >>= 1;
        }
    }

    return r;
}

static HsvcPhotoProgressQ progress_from_float(float progress)
{
    if (progress <= 0.0f) {
        return 0;
    }
    if (progress >= 1.0f) {
        return HSVC_PHOTO_PROGRESS_ONE;
    }
    return (HsvcPhotoProgressQ)(progress * (float)HSVC_PHOTO_PROGRESS_ONE + 0.5f);
}

static int mul_progress(int value, HsvcPhotoProgressQ progress)
{
    return (int)(((int64_t)value * (int64_t)progress + (HSVC_PHOTO_PROGRESS_ONE / 2)) >> HSVC_PHOTO_PROGRESS_SHIFT);
}

static int mul_progress_half(int value, HsvcPhotoProgressQ progress)
{
    return (int)(((int64_t)value * (int64_t)progress + HSVC_PHOTO_PROGRESS_ONE) >> (HSVC_PHOTO_PROGRESS_SHIFT + 1));
}

static int mul_progress_neg_remainder(int value, HsvcPhotoProgressQ progress)
{
    return -mul_progress(value, HSVC_PHOTO_PROGRESS_ONE - progress);
}

static uint8_t progress_alpha_q(HsvcPhotoProgressQ progress)
{
    int alpha = (int)(((int64_t)progress * 255 + (HSVC_PHOTO_PROGRESS_ONE / 2)) >> HSVC_PHOTO_PROGRESS_SHIFT);
    if (alpha < 0) {
        return 0;
    }
    if (alpha > 255) {
        return 255;
    }
    return (uint8_t)alpha;
}

static int16_t trig_sin_q15(int angleDeg)
{
    int idx = angleDeg % 360;
    if (idx < 0) {
        idx += 360;
    }
    return hsvc_photo_sin_q15[idx];
}

static int16_t trig_cos_q15(int angleDeg)
{
    return trig_sin_q15(angleDeg + 90);
}

static HsvcPhotoProgressQ clamp_scale_q(HsvcPhotoProgressQ scale)
{
    if (scale < HSVC_PHOTO_SCALE_MIN) {
        return HSVC_PHOTO_SCALE_MIN;
    }
    if (scale > HSVC_PHOTO_PROGRESS_ONE) {
        return HSVC_PHOTO_PROGRESS_ONE;
    }
    return scale;
}

static int scaled_wave_bands(int axisLength, int refLength, int baseBands, int minBands)
{
    if (axisLength <= 0 || refLength <= 0 || baseBands <= 0) {
        return 0;
    }

    int bands = (int)(((int64_t)baseBands * axisLength + (refLength / 2)) / refLength);
    if (bands < minBands) {
        bands = minBands;
    }
    if (bands > baseBands) {
        bands = baseBands;
    }
    if (bands > axisLength) {
        bands = axisLength;
    }
    return bands;
}

static int wave_horizontal_bands(int height)
{
    return scaled_wave_bands(height, HSVC_PHOTO_WAVE_REF_HEIGHT,
        HSVC_PHOTO_WAVE_BANDS_BASE, HSVC_PHOTO_WAVE_BANDS_MIN);
}

static int wave_curved_horizontal_bands(int height)
{
    return scaled_wave_bands(height, HSVC_PHOTO_WAVE_REF_HEIGHT,
        HSVC_PHOTO_WAVE_CURVED_BANDS_BASE, HSVC_PHOTO_WAVE_CURVED_BANDS_MIN);
}

static int wave_curved_vertical_bands_for_width(int width, bool useRandom)
{
    return scaled_wave_bands(width, HSVC_PHOTO_WAVE_REF_WIDTH,
        useRandom ? HSVC_PHOTO_WAVE_CURVED_RANDOM_V_BANDS_BASE : HSVC_PHOTO_WAVE_CURVED_V_BANDS_BASE,
        useRandom ? HSVC_PHOTO_WAVE_CURVED_RANDOM_V_BANDS_MIN : HSVC_PHOTO_WAVE_CURVED_V_BANDS_MIN);
}

static HsvcAvPhotoSurfaceFormat surface_format(const HsvcAvPhotoSurface *surface)
{
    if (!surface) {
        return HSVC_AV_PHOTO_SURFACE_BGRA8888;
    }
    switch (surface->format) {
    case HSVC_AV_PHOTO_SURFACE_RGB565:
        return HSVC_AV_PHOTO_SURFACE_RGB565;
    case HSVC_AV_PHOTO_SURFACE_BGRA8888:
    default:
        return HSVC_AV_PHOTO_SURFACE_BGRA8888;
    }
}

static int surface_bytes_per_pixel_format(HsvcAvPhotoSurfaceFormat format)
{
    return format == HSVC_AV_PHOTO_SURFACE_RGB565 ? 2 : 4;
}

static int surface_pitch_for_format(int width, HsvcAvPhotoSurfaceFormat format)
{
    return width * surface_bytes_per_pixel_format(format);
}

int hsvc_av_photo_surface_alloc_format(HsvcAvPhotoSurface *surface, int width, int height,
    HsvcAvPhotoSurfaceFormat format)
{
    if (!surface || width <= 0 || height <= 0) {
        return -EINVAL;
    }
    format = surface_format(&(HsvcAvPhotoSurface){.format = format});
    int pitch = surface_pitch_for_format(width, format);
    size_t size = (size_t)pitch * (size_t)height;
    memset(surface, 0, sizeof(*surface));
    surface->width = width;
    surface->height = height;
    surface->pitch = pitch;
    surface->format = format;
    surface->pixels = (uint8_t *)mmz_memalign(0, 32, size);
    if (!surface->pixels) {
        memset(surface, 0, sizeof(*surface));
        return -ENOMEM;
    }
    return 0;
}

int hsvc_av_photo_surface_alloc(HsvcAvPhotoSurface *surface, int width, int height)
{
    return hsvc_av_photo_surface_alloc_format(surface, width, height, HSVC_AV_PHOTO_SURFACE_BGRA8888);
}

void hsvc_av_photo_surface_free(HsvcAvPhotoSurface *surface)
{
    if (!surface) {
        return;
    }
    if (surface->pixels) {
        mmz_free(0, surface->pixels);
    }
    memset(surface, 0, sizeof(*surface));
}

int hsvc_av_photo_surface_copy(HsvcAvPhotoSurface *dst, const HsvcAvPhotoSurface *src)
{
    if (!dst || !src || !src->pixels || src->width <= 0 || src->height <= 0 ||
        src->pitch < surface_pitch_for_format(src->width, surface_format(src))) {
        return -EINVAL;
    }
    int ret = hsvc_av_photo_surface_alloc_format(dst, src->width, src->height, surface_format(src));
    if (ret < 0) {
        return ret;
    }
    ret = hsvc_av_photo_effect_render(NULL, src, dst, HSVC_PHOTO_EFFECT_NULL, 1.0f);
    if (ret < 0) {
        hsvc_av_photo_surface_free(dst);
    }
    return ret;
}

static HsvcPhotoEffectType effect_from_random_index(unsigned int index)
{
    unsigned int count = 0;
    for (int e = HSVC_PHOTO_EFFECT_SHUTTERS; e < HSVC_PHOTO_EFFECT_MAX; ++e) {
        if (e != HSVC_PHOTO_EFFECT_RANDOM) {
            ++count;
        }
    }
    if (count == 0) {
        return HSVC_PHOTO_EFFECT_SHUTTERS;
    }
    index %= count;
    for (int e = HSVC_PHOTO_EFFECT_SHUTTERS; e < HSVC_PHOTO_EFFECT_MAX; ++e) {
        if (e == HSVC_PHOTO_EFFECT_RANDOM) {
            continue;
        }
        if (index == 0) {
            return (HsvcPhotoEffectType)e;
        }
        --index;
    }
    return HSVC_PHOTO_EFFECT_SHUTTERS;
}

static unsigned int effect_random_index(void)
{
#if 0
    return g_randomState++;
#endif
    uint32_t state = g_randomState;
    if (state == 0) {
        state = (uint32_t)time(NULL);
        state ^= (uint32_t)(uintptr_t)&g_randomState;
        if (state == 0) {
            state = 0x6d2b79f5U;
        }
    }
    state ^= state << 13;
    state ^= state >> 17;
    state ^= state << 5;
    g_randomState = state;
    return state;
}

#if defined(HSVC_AV_ENABLE_PHOTO_EFFECT_PIPELINE) && HSVC_AV_ENABLE_PHOTO_EFFECT_PIPELINE
extern int g_avPhotoEffectRandomMode;
extern int g_avPhotoEffectForcedIndex;
static unsigned int g_sequentialEffectIndex;
#endif

HsvcPhotoEffectType hsvc_av_photo_effect_resolve(HsvcPhotoEffectType effect, HsvcPhotoEffectType previous)
{
    (void)previous;
    if (effect != HSVC_PHOTO_EFFECT_RANDOM) {
        return effect;
    }
#if defined(HSVC_AV_ENABLE_PHOTO_EFFECT_PIPELINE) && HSVC_AV_ENABLE_PHOTO_EFFECT_PIPELINE
    if (g_avPhotoEffectForcedIndex > 0) {
        return (HsvcPhotoEffectType)g_avPhotoEffectForcedIndex;
    }
    if (g_avPhotoEffectRandomMode) {
        return effect_from_random_index(effect_random_index());
    } else {
        return effect_from_random_index(g_sequentialEffectIndex++);
    }
#else
    return effect_from_random_index(effect_random_index());
#endif
}

void hsvc_av_photo_effect_set_sequential_index(unsigned int index)
{
#if defined(HSVC_AV_ENABLE_PHOTO_EFFECT_PIPELINE) && HSVC_AV_ENABLE_PHOTO_EFFECT_PIPELINE
    g_sequentialEffectIndex = index;
#endif
    (void)index;
}

static bool effect_is_wave_tri_move(HsvcPhotoEffectType effect)
{
    return effect == HSVC_PHOTO_EFFECT_WAVE_TRI_RIGHT || effect == HSVC_PHOTO_EFFECT_WAVE_TRI_LEFT ||
        effect == HSVC_PHOTO_EFFECT_WAVE_TRI_DOWN || effect == HSVC_PHOTO_EFFECT_WAVE_TRI_UP;
}

static bool effect_is_wave_tri_wedge(HsvcPhotoEffectType effect)
{
    return effect == HSVC_PHOTO_EFFECT_WAVE_LEFT_DOWN || effect == HSVC_PHOTO_EFFECT_WAVE_LEFT_UP ||
        effect == HSVC_PHOTO_EFFECT_WAVE_RIGHT_UP || effect == HSVC_PHOTO_EFFECT_WAVE_RIGHT_DOWN;
}

static bool effect_is_wave_diamond(HsvcPhotoEffectType effect)
{
    return effect == HSVC_PHOTO_EFFECT_WAVE_DIAMOND_CENTER_OUT ||
        effect == HSVC_PHOTO_EFFECT_WAVE_DIAMOND_EDGES_IN;
}

static bool effect_is_wave_double(HsvcPhotoEffectType effect)
{
    return effect == HSVC_PHOTO_EFFECT_WAVE_DOUBLE_RIGHT_DOWN_IN ||
        effect == HSVC_PHOTO_EFFECT_WAVE_DOUBLE_LEFT_DOWN_IN ||
        effect == HSVC_PHOTO_EFFECT_WAVE_DOUBLE_RIGHT_DOWN_OUT ||
        effect == HSVC_PHOTO_EFFECT_WAVE_DOUBLE_LEFT_DOWN_OUT;
}

int hsvc_av_photo_effect_transition_frames(HsvcPhotoEffectType effect, int width, int height)
{
    if (effect == HSVC_PHOTO_EFFECT_NULL) {
        return 1;
    }

    if (effect >= HSVC_PHOTO_EFFECT_OLD_ROTATE_OUT_BOTTOM_LEFT_CW &&
        effect <= HSVC_PHOTO_EFFECT_NEW_SPLIT_4_ROTATE_IN_BOTTOM_CCW_CW) {
        return 36;
    }

    if (effect_is_wave_tri_move(effect)) {
        bool horizontal = effect == HSVC_PHOTO_EFFECT_WAVE_TRI_RIGHT || effect == HSVC_PHOTO_EFFECT_WAVE_TRI_LEFT;
        int span = horizontal ? width : height;
        if (span <= 0) {
            span = 1;
        }
        int depth = span / 2;
        int travel = span + depth * 2;
        int frames = travel / HSVC_PHOTO_EFFECT_FRAMES_PER_STEP;
        if (frames < HSVC_PHOTO_EFFECT_FRAMES_MIN) {
            frames = HSVC_PHOTO_EFFECT_FRAMES_MIN;
        }
        if (frames > HSVC_PHOTO_EFFECT_FRAMES_MAX) {
            frames = HSVC_PHOTO_EFFECT_FRAMES_MAX;
        }
        return frames;
    }

    if (effect_is_wave_tri_wedge(effect) || effect_is_wave_diamond(effect) || effect_is_wave_double(effect)) {
        return 36;
    }

    if (effect >= HSVC_PHOTO_EFFECT_2_5D_FLIP_CARD && effect <= HSVC_PHOTO_EFFECT_2_5D_CUBE_TURN) {
        return effect == HSVC_PHOTO_EFFECT_2_5D_PAGE_CURL ? 42 : 36;
    }

    (void)width;
    (void)height;
    return HSVC_PHOTO_EFFECT_FRAMES_DEFAULT;
}

const char *hsvc_av_photo_effect_name(HsvcPhotoEffectType effect)
{
    switch (effect) {
    case HSVC_PHOTO_EFFECT_NULL: return "null";
    case HSVC_PHOTO_EFFECT_SHUTTERS: return "shutters";
    case HSVC_PHOTO_EFFECT_BRUSH: return "brush_left_to_right";
    case HSVC_PHOTO_EFFECT_SLIDE: return "slide_from_right";
    case HSVC_PHOTO_EFFECT_MOSAIC: return "mosaic";
    case HSVC_PHOTO_EFFECT_FADE: return "fade";
    case HSVC_PHOTO_EFFECT_SLIDE2: return "slide_from_bottom";
    case HSVC_PHOTO_EFFECT_RANDOM: return "random";
    case HSVC_PHOTO_EFFECT_BRUSH_TOP_TO_BOTTOM: return "brush_top_to_bottom";
    case HSVC_PHOTO_EFFECT_BRUSH_RIGHT_TO_LEFT: return "brush_right_to_left";
    case HSVC_PHOTO_EFFECT_BRUSH_BOTTOM_TO_TOP: return "brush_bottom_to_top";
    case HSVC_PHOTO_EFFECT_BOX_TOP_LEFT: return "box_top_left";
    case HSVC_PHOTO_EFFECT_BOX_TOP_RIGHT: return "box_top_right";
    case HSVC_PHOTO_EFFECT_BOX_BOTTOM_RIGHT: return "box_bottom_right";
    case HSVC_PHOTO_EFFECT_BOX_BOTTOM_LEFT: return "box_bottom_left";
    case HSVC_PHOTO_EFFECT_BOX_TOP_CENTER: return "box_top_center";
    case HSVC_PHOTO_EFFECT_BOX_RIGHT_CENTER: return "box_right_center";
    case HSVC_PHOTO_EFFECT_BOX_BOTTOM_CENTER: return "box_bottom_center";
    case HSVC_PHOTO_EFFECT_BOX_LEFT_CENTER: return "box_left_center";
    case HSVC_PHOTO_EFFECT_FOUR_BOX_CORNERS_IN: return "four_box_corners_in";
    case HSVC_PHOTO_EFFECT_FOUR_BOX_CORNERS_OUT: return "four_box_corners_out";
    case HSVC_PHOTO_EFFECT_PUSH_FROM_LEFT: return "push_from_left";
    case HSVC_PHOTO_EFFECT_PUSH_FROM_RIGHT: return "push_from_right";
    case HSVC_PHOTO_EFFECT_PUSH_FROM_TOP: return "push_from_top";
    case HSVC_PHOTO_EFFECT_PUSH_FROM_BOTTOM: return "push_from_bottom";
    case HSVC_PHOTO_EFFECT_INSERT_SPIN_CLOCKWISE: return "insert_spin_clockwise";
    case HSVC_PHOTO_EFFECT_INSERT_SPIN_COUNTERCLOCKWISE: return "insert_spin_counterclockwise";
    case HSVC_PHOTO_EFFECT_INSERT_CENTER: return "insert_center";
    case HSVC_PHOTO_EFFECT_INSERT_TOP_LEFT: return "insert_top_left";
    case HSVC_PHOTO_EFFECT_INSERT_TOP_RIGHT: return "insert_top_right";
    case HSVC_PHOTO_EFFECT_INSERT_BOTTOM_LEFT: return "insert_bottom_left";
    case HSVC_PHOTO_EFFECT_INSERT_BOTTOM_RIGHT: return "insert_bottom_right";
    case HSVC_PHOTO_EFFECT_ROCHADE_RIGHT: return "rochade_right";
    case HSVC_PHOTO_EFFECT_ROCHADE_LEFT: return "rochade_left";
    case HSVC_PHOTO_EFFECT_ROCHADE_UP: return "rochade_up";
    case HSVC_PHOTO_EFFECT_ROCHADE_DOWN: return "rochade_down";
    case HSVC_PHOTO_EFFECT_WAVE_DOWN: return "wave_down";
    case HSVC_PHOTO_EFFECT_WAVE_UP: return "wave_up";
    case HSVC_PHOTO_EFFECT_WAVE_LEFT: return "wave_left";
    case HSVC_PHOTO_EFFECT_WAVE_RIGHT: return "wave_right";
    case HSVC_PHOTO_EFFECT_WAVE_LEFT_DOWN: return "wave_left_down";
    case HSVC_PHOTO_EFFECT_WAVE_LEFT_UP: return "wave_left_up";
    case HSVC_PHOTO_EFFECT_WAVE_RIGHT_UP: return "wave_right_up";
    case HSVC_PHOTO_EFFECT_WAVE_RIGHT_DOWN: return "wave_right_down";
    case HSVC_PHOTO_EFFECT_WAVE_DOUBLE_RIGHT_DOWN_IN: return "wave_double_right_down_in";
    case HSVC_PHOTO_EFFECT_WAVE_DOUBLE_LEFT_DOWN_IN: return "wave_double_left_down_in";
    case HSVC_PHOTO_EFFECT_WAVE_DOUBLE_RIGHT_DOWN_OUT: return "wave_double_right_down_out";
    case HSVC_PHOTO_EFFECT_WAVE_DOUBLE_LEFT_DOWN_OUT: return "wave_double_left_down_out";
    case HSVC_PHOTO_EFFECT_ZOOM_PUSH_LEFT_TO_RIGHT: return "zoom_push_left_to_right";
    case HSVC_PHOTO_EFFECT_ZOOM_PUSH_RIGHT_TO_LEFT: return "zoom_push_right_to_left";
    case HSVC_PHOTO_EFFECT_ZOOM_PUSH_TOP_TO_BOTTOM: return "zoom_push_top_to_bottom";
    case HSVC_PHOTO_EFFECT_ZOOM_PUSH_BOTTOM_TO_TOP: return "zoom_push_bottom_to_top";
    case HSVC_PHOTO_EFFECT_ZOOM_PUSH_TOP_LEFT_TO_BOTTOM_RIGHT: return "zoom_push_top_left_to_bottom_right";
    case HSVC_PHOTO_EFFECT_ZOOM_PUSH_TOP_RIGHT_TO_BOTTOM_LEFT: return "zoom_push_top_right_to_bottom_left";
    case HSVC_PHOTO_EFFECT_ZOOM_PUSH_BOTTOM_LEFT_TO_TOP_RIGHT: return "zoom_push_bottom_left_to_top_right";
    case HSVC_PHOTO_EFFECT_ZOOM_PUSH_BOTTOM_RIGHT_TO_TOP_LEFT: return "zoom_push_bottom_right_to_top_left";
    case HSVC_PHOTO_EFFECT_WAVE_SINE_RIGHT: return "wave_sine_right";
    case HSVC_PHOTO_EFFECT_WAVE_SINE_LEFT: return "wave_sine_left";
    case HSVC_PHOTO_EFFECT_WAVE_SINE_DOWN: return "wave_sine_down";
    case HSVC_PHOTO_EFFECT_WAVE_SINE_UP: return "wave_sine_up";
    case HSVC_PHOTO_EFFECT_WAVE_RANDOM_RIGHT: return "wave_random_right";
    case HSVC_PHOTO_EFFECT_WAVE_RANDOM_LEFT: return "wave_random_left";
    case HSVC_PHOTO_EFFECT_WAVE_RANDOM_DOWN: return "wave_random_down";
    case HSVC_PHOTO_EFFECT_WAVE_RANDOM_UP: return "wave_random_up";
    case HSVC_PHOTO_EFFECT_ZOOM_PUSH_AXIS_LEFT_TO_RIGHT: return "zoom_push_axis_left_to_right";
    case HSVC_PHOTO_EFFECT_ZOOM_PUSH_AXIS_RIGHT_TO_LEFT: return "zoom_push_axis_right_to_left";
    case HSVC_PHOTO_EFFECT_ZOOM_PUSH_AXIS_TOP_TO_BOTTOM: return "zoom_push_axis_top_to_bottom";
    case HSVC_PHOTO_EFFECT_ZOOM_PUSH_AXIS_BOTTOM_TO_TOP: return "zoom_push_axis_bottom_to_top";
    case HSVC_PHOTO_EFFECT_WAVE_TRI_RIGHT: return "wave_tri_right";
    case HSVC_PHOTO_EFFECT_WAVE_TRI_LEFT: return "wave_tri_left";
    case HSVC_PHOTO_EFFECT_WAVE_TRI_DOWN: return "wave_tri_down";
    case HSVC_PHOTO_EFFECT_WAVE_TRI_UP: return "wave_tri_up";
    case HSVC_PHOTO_EFFECT_WAVE_DIAMOND_CENTER_OUT: return "wave_diamond_center_out";
    case HSVC_PHOTO_EFFECT_WAVE_DIAMOND_EDGES_IN: return "wave_diamond_edges_in";
    case HSVC_PHOTO_EFFECT_OLD_SPIN_SCALE_OUT_CLOCKWISE: return "old_spin_scale_out_clockwise";
    case HSVC_PHOTO_EFFECT_OLD_SPIN_SCALE_OUT_COUNTERCLOCKWISE: return "old_spin_scale_out_counterclockwise";
    case HSVC_PHOTO_EFFECT_2_5D_FLIP_CARD: return "2_5d_flip_card";
    case HSVC_PHOTO_EFFECT_2_5D_PAGE_CURL: return "2_5d_page_curl";
    case HSVC_PHOTO_EFFECT_2_5D_DOOR_OPEN: return "2_5d_door_open";
    case HSVC_PHOTO_EFFECT_2_5D_GALLERY_STACK: return "2_5d_gallery_stack";
    case HSVC_PHOTO_EFFECT_2_5D_CUBE_TURN: return "2_5d_cube_turn";
    case HSVC_PHOTO_EFFECT_RECT_CENTER_OUT: return "rect_center_out";
    case HSVC_PHOTO_EFFECT_RECT_EDGES_IN: return "rect_edges_in";
    case HSVC_PHOTO_EFFECT_SPLIT_VERTICAL_IN: return "split_vertical_in";
    case HSVC_PHOTO_EFFECT_SPLIT_VERTICAL_OUT: return "split_vertical_out";
    case HSVC_PHOTO_EFFECT_SPLIT_HORIZONTAL_IN: return "split_horizontal_in";
    case HSVC_PHOTO_EFFECT_SPLIT_HORIZONTAL_OUT: return "split_horizontal_out";
    case HSVC_PHOTO_EFFECT_OLD_ROTATE_OUT_BOTTOM_LEFT_CW: return "old_rotate_out_bottom_left_cw";
    case HSVC_PHOTO_EFFECT_OLD_ROTATE_OUT_BOTTOM_LEFT_CCW: return "old_rotate_out_bottom_left_ccw";
    case HSVC_PHOTO_EFFECT_OLD_ROTATE_OUT_BOTTOM_RIGHT_CW: return "old_rotate_out_bottom_right_cw";
    case HSVC_PHOTO_EFFECT_OLD_ROTATE_OUT_BOTTOM_RIGHT_CCW: return "old_rotate_out_bottom_right_ccw";
    case HSVC_PHOTO_EFFECT_NEW_ROTATE_IN_BOTTOM_LEFT_CW: return "new_rotate_in_bottom_left_cw";
    case HSVC_PHOTO_EFFECT_NEW_ROTATE_IN_BOTTOM_LEFT_CCW: return "new_rotate_in_bottom_left_ccw";
    case HSVC_PHOTO_EFFECT_NEW_ROTATE_IN_BOTTOM_RIGHT_CW: return "new_rotate_in_bottom_right_cw";
    case HSVC_PHOTO_EFFECT_NEW_ROTATE_IN_BOTTOM_RIGHT_CCW: return "new_rotate_in_bottom_right_ccw";
    case HSVC_PHOTO_EFFECT_OLD_SPLIT_ROTATE_OUT_BOTTOM_CW_CCW: return "old_split_rotate_out_bottom_cw_ccw";
    case HSVC_PHOTO_EFFECT_OLD_SPLIT_ROTATE_OUT_BOTTOM_CCW_CW: return "old_split_rotate_out_bottom_ccw_cw";
    case HSVC_PHOTO_EFFECT_OLD_SPLIT_4_ROTATE_OUT_BOTTOM_CCW_CW:
        return "old_split_4_rotate_out_bottom_ccw_cw";
    case HSVC_PHOTO_EFFECT_NEW_SPLIT_4_ROTATE_IN_BOTTOM_CCW_CW:
        return "new_split_4_rotate_in_bottom_ccw_cw";
    default: return "unknown";
    }
}

static bool valid_surface(const HsvcAvPhotoSurface *surface)
{
    return surface && surface->pixels && surface->width > 0 && surface->height > 0 &&
        surface->pitch >= surface_pitch_for_format(surface->width, surface_format(surface));
}

static HCGESurfacePixelFormat ge_format_for_surface(const HsvcAvPhotoSurface *surface)
{
    return surface_format(surface) == HSVC_AV_PHOTO_SURFACE_RGB565 ? HCGE_DSPF_RGB16 : HCGE_DSPF_ARGB;
}

static HCGE_CoreSurface make_ge_surface(const HsvcAvPhotoSurface *surface)
{
    HCGE_CoreSurface ge = {0};
    ge.config.format = ge_format_for_surface(surface);
    ge.config.size.w = surface->width;
    ge.config.size.h = surface->height;
    return ge;
}

static HCGE_CoreSurfaceBuffer make_ge_buffer(const HsvcAvPhotoSurface *surface)
{
    HCGE_CoreSurfaceBuffer buffer = {0};
#if defined(__linux__)
    buffer.phys = (uintptr_t)hsvc_mmz_virt_to_phys(surface->pixels);
#elif defined(__HCRTOS__)
    /* Board GE consumes physical addresses; PC simulation consumes process pointers. */
    buffer.phys = (uintptr_t)PHY_ADDR(surface->pixels);
#else
    buffer.phys = (uintptr_t)surface->pixels;
#endif
    buffer.pitch = (unsigned int)surface->pitch;
    return buffer;
}

static void surface_cache_clean(const HsvcAvPhotoSurface *surface)
{
#if defined(__linux__)
    if (valid_surface(surface)) {
        hsvc_mmz_cache_clean(surface->pixels, (size_t)surface->pitch * (size_t)surface->height);
    }
#elif defined(__HCRTOS__)
    if (valid_surface(surface)) {
        flush_cache(surface->pixels, (uint32_t)((size_t)surface->pitch * (size_t)surface->height));
    }
#else
    (void)surface;
#endif
}

static void surface_cache_invalidate(const HsvcAvPhotoSurface *surface)
{
#if defined(__linux__)
    if (valid_surface(surface)) {
        hsvc_mmz_cache_clean(surface->pixels, (size_t)surface->pitch * (size_t)surface->height);
    }
#elif defined(__HCRTOS__)
    if (valid_surface(surface)) {
        cache_invalidate(surface->pixels, (uint32_t)((size_t)surface->pitch * (size_t)surface->height));
    }
#else
    (void)surface;
#endif
}

void hsvc_av_photo_surface_cache_clean(const HsvcAvPhotoSurface *surface)
{
    surface_cache_clean(surface);
}

static void setup_dst(hcge_state *state, const HsvcAvPhotoSurface *dst)
{
    state->destination = make_ge_surface(dst);
    state->dst = make_ge_buffer(dst);
#if HSVC_AV_PHOTO_RGB565_DITHER_ENABLE
    state->dither_en = surface_format(dst) == HSVC_AV_PHOTO_SURFACE_RGB565;
#endif
}

static void setup_src(hcge_state *state, const HsvcAvPhotoSurface *src)
{
    state->source = make_ge_surface(src);
    state->src = make_ge_buffer(src);
}

static void setup_clip(hcge_state *state, int x, int y, int w, int h)
{
    if (w <= 0 || h <= 0) {
        state->mod_hw &= ~HCGE_SMF_CLIP;
        return;
    }
    state->mod_hw |= HCGE_SMF_CLIP;
    state->clip.x1 = x;
    state->clip.y1 = y;
    state->clip.x2 = x + w - 1;
    state->clip.y2 = y + h - 1;
}

static void clamp_min_size(int *width, int *height)
{
    if (*width < 1) {
        *width = 1;
    }
    if (*height < 1) {
        *height = 1;
    }
}

static void compute_aspect_fit_size(int srcW, int srcH, int dstW, int dstH, bool allowUpscale, int *scaledW,
    int *scaledH)
{
    if (!allowUpscale && srcW <= dstW && srcH <= dstH) {
        *scaledW = srcW;
        *scaledH = srcH;
        return;
    }

    int64_t byWidth = (int64_t)dstW * srcH;
    int64_t byHeight = (int64_t)dstH * srcW;
    if (byWidth <= byHeight) {
        *scaledW = dstW;
        *scaledH = (int)(((int64_t)srcH * dstW + srcW / 2) / srcW);
    } else {
        *scaledH = dstH;
        *scaledW = (int)(((int64_t)srcW * dstH + srcH / 2) / srcH);
    }
    clamp_min_size(scaledW, scaledH);
}

static void compute_aspect_cover_size(int srcW, int srcH, int dstW, int dstH, int *scaledW, int *scaledH)
{
    int64_t byWidth = (int64_t)dstW * srcH;
    int64_t byHeight = (int64_t)dstH * srcW;
    if (byWidth >= byHeight) {
        *scaledW = dstW;
        *scaledH = (int)(((int64_t)srcH * dstW + srcW / 2) / srcW);
    } else {
        *scaledH = dstH;
        *scaledW = (int)(((int64_t)srcW * dstH + srcH / 2) / srcH);
    }
    clamp_min_size(scaledW, scaledH);
}

static HCGERectangle compute_aspect_cover_src_rect(int srcW, int srcH, int dstW, int dstH)
{
    int coverW;
    int coverH;
    compute_aspect_cover_size(srcW, srcH, dstW, dstH, &coverW, &coverH);

    HCGERectangle rect = {0, 0, srcW, srcH};
    if (coverW == dstW) {
        int cropH = (int)(((int64_t)dstH * srcW + coverW / 2) / coverW);
        if (cropH > srcH) {
            cropH = srcH;
        }
        rect.y = (srcH - cropH) / 2;
        rect.h = cropH;
    } else {
        int cropW = (int)(((int64_t)dstW * srcH + coverH / 2) / coverH);
        if (cropW > srcW) {
            cropW = srcW;
        }
        rect.x = (srcW - cropW) / 2;
        rect.w = cropW;
    }
    return rect;
}

static bool ge_fill_black(hcge_context *ctx, HsvcAvPhotoSurface *dst)
{
    hcge_state *state = &ctx->state;
    hcge_state_init(state);
    setup_dst(state, dst);
    setup_clip(state, 0, 0, dst->width, dst->height);
    state->color = (HCGEColor){255, 0, 0, 0};
    hcge_set_state(ctx, state, HCGE_DFXL_FILLRECTANGLE);
    HCGERectangle rect = {0, 0, dst->width, dst->height};
    return hcge_fill_rect(ctx, &rect);
}

static bool ge_fill_color_rect(hcge_context *ctx, HsvcAvPhotoSurface *dst, const HCGERectangle *rect,
    HCGEColor color, uint8_t alpha)
{
    if (!rect || rect->w <= 0 || rect->h <= 0 || alpha == 0) {
        return true;
    }

    hcge_state *state = &ctx->state;
    hcge_state_init(state);
    setup_dst(state, dst);
    state->color = color;
    state->color.a = alpha;
    if (alpha < 255) {
        state->drawingflags = HCGE_DSDRAW_BLEND;
        state->src_blend = HCGE_DSBF_SRCALPHA;
        state->dst_blend = HCGE_DSBF_INVSRCALPHA;
    }
    setup_clip(state, 0, 0, dst->width, dst->height);
    hcge_set_state(ctx, state, HCGE_DFXL_FILLRECTANGLE);
    HCGERectangle dstRect = *rect;
    return hcge_fill_rect(ctx, &dstRect);
}

static bool ge_blit_full(hcge_context *ctx, const HsvcAvPhotoSurface *src, HsvcAvPhotoSurface *dst,
    int dx, int dy, uint8_t alpha, const HCGERectangle *clip)
{
    if (clip && (clip->w <= 0 || clip->h <= 0)) {
        return true;
    }

    int sx = 0;
    int sy = 0;
    int sw = src->width;
    int sh = src->height;
    int dstX = dx;
    int dstY = dy;

    if (dstX < 0) {
        sx = -dstX;
        sw -= sx;
        dstX = 0;
    }
    if (dstY < 0) {
        sy = -dstY;
        sh -= sy;
        dstY = 0;
    }
    if (dstX + sw > dst->width) {
        sw = dst->width - dstX;
    }
    if (dstY + sh > dst->height) {
        sh = dst->height - dstY;
    }
    if (sw <= 0 || sh <= 0) {
        return true;
    }

    hcge_state *state = &ctx->state;
    hcge_state_init(state);
    setup_dst(state, dst);
    setup_src(state, src);
    if (alpha < 255) {
        state->blittingflags = HCGE_DSBLIT_BLEND_COLORALPHA;
        state->color.a = alpha;
    }
    if (clip) {
        setup_clip(state, clip->x, clip->y, clip->w, clip->h);
    } else {
        setup_clip(state, 0, 0, dst->width, dst->height);
    }
    hcge_set_state(ctx, state, HCGE_DFXL_BLIT);
    HCGERectangle srcRect = {sx, sy, sw, sh};
    return hcge_blit(ctx, &srcRect, dstX, dstY);
}

static bool ge_stretch_full_ex(hcge_context *ctx, const HsvcAvPhotoSurface *src, HsvcAvPhotoSurface *dst,
    const HCGERectangle *drect, uint8_t alpha, const HCGERectangle *clip, bool smoothFilter)
{
    if (!drect || drect->w <= 0 || drect->h <= 0) {
        return true;
    }
    hcge_state *state = &ctx->state;
    hcge_state_init(state);
    setup_dst(state, dst);
    setup_src(state, src);
    if (smoothFilter) {
        state->drawingflags = HCGE_DSDRAW_BI_LINEAR;
        state->render_options = HCGE_DSRO_SMOOTH_UPSCALE | HCGE_DSRO_SMOOTH_DOWNSCALE | HCGE_DSRO_POLYNOMIAL2;
        //state->render_options = HCGE_DSRO_SMOOTH_UPSCALE | HCGE_DSRO_SMOOTH_DOWNSCALE;
    }
    if (alpha < 255) {
        state->blittingflags = HCGE_DSBLIT_BLEND_COLORALPHA;
        state->color.a = alpha;
    }
    if (clip) {
        setup_clip(state, clip->x, clip->y, clip->w, clip->h);
    } else {
        setup_clip(state, 0, 0, dst->width, dst->height);
    }
    hcge_set_state(ctx, state, HCGE_DFXL_STRETCHBLIT);
    HCGERectangle srcRect = {0, 0, src->width, src->height};
    HCGERectangle dstRect = *drect;
    return hcge_stretch_blit(ctx, &srcRect, &dstRect);
}

static bool ge_stretch_full(hcge_context *ctx, const HsvcAvPhotoSurface *src, HsvcAvPhotoSurface *dst,
    const HCGERectangle *drect, uint8_t alpha, const HCGERectangle *clip)
{
    return ge_stretch_full_ex(ctx, src, dst, drect, alpha, clip, false);
}

static bool ge_stretch_full_smooth(hcge_context *ctx, const HsvcAvPhotoSurface *src, HsvcAvPhotoSurface *dst,
    const HCGERectangle *drect, uint8_t alpha, const HCGERectangle *clip)
{
    return ge_stretch_full_ex(ctx, src, dst, drect, alpha, clip, true);
}

static bool ge_stretch_rect_ex(hcge_context *ctx, const HsvcAvPhotoSurface *src, HsvcAvPhotoSurface *dst,
    const HCGERectangle *srect, const HCGERectangle *drect, uint8_t alpha, const HCGERectangle *clip,
    bool smoothFilter)
{
    if (!srect || !drect || srect->w <= 0 || srect->h <= 0 || drect->w <= 0 || drect->h <= 0) {
        return true;
    }
    hcge_state *state = &ctx->state;
    hcge_state_init(state);
    setup_dst(state, dst);
    setup_src(state, src);
    if (smoothFilter) {
        state->drawingflags = HCGE_DSDRAW_BI_LINEAR;
        //state->render_options = HCGE_DSRO_SMOOTH_UPSCALE | HCGE_DSRO_SMOOTH_DOWNSCALE | HCGE_DSRO_POLYNOMIAL_FILTER;
        state->render_options = HCGE_DSRO_SMOOTH_UPSCALE | HCGE_DSRO_SMOOTH_DOWNSCALE;
    }
    if (alpha < 255) {
        state->blittingflags = HCGE_DSBLIT_BLEND_COLORALPHA;
        state->color.a = alpha;
    }
    if (clip) {
        setup_clip(state, clip->x, clip->y, clip->w, clip->h);
    } else {
        setup_clip(state, 0, 0, dst->width, dst->height);
    }
    hcge_set_state(ctx, state, HCGE_DFXL_STRETCHBLIT);
    HCGERectangle srcRect = *srect;
    HCGERectangle dstRect = *drect;
    return hcge_stretch_blit(ctx, &srcRect, &dstRect);
}

static bool ge_stretch_rect(hcge_context *ctx, const HsvcAvPhotoSurface *src, HsvcAvPhotoSurface *dst,
    const HCGERectangle *srect, const HCGERectangle *drect, uint8_t alpha, const HCGERectangle *clip)
{
    return ge_stretch_rect_ex(ctx, src, dst, srect, drect, alpha, clip, false);
}

static bool ge_stretch_rect_smooth(hcge_context *ctx, const HsvcAvPhotoSurface *src, HsvcAvPhotoSurface *dst,
    const HCGERectangle *srect, const HCGERectangle *drect, uint8_t alpha, const HCGERectangle *clip)
{
    return ge_stretch_rect_ex(ctx, src, dst, srect, drect, alpha, clip, true);
}

static int normalize_rotate_type(int rotateType)
{
    if (rotateType < 0) {
        rotateType = 0;
    }
    return rotateType % 4;
}

static HCGESurfaceBlittingFlags rotate_blit_flag(int rotateType)
{
    switch (normalize_rotate_type(rotateType)) {
    case 1:
        return HCGE_DSBLIT_ROTATE270;
    case 2:
        return HCGE_DSBLIT_ROTATE180;
    case 3:
        return HCGE_DSBLIT_ROTATE90;
    case 0:
    default:
        return HCGE_DSBLIT_NOFX;
    }
}

static HCGESurfaceBlittingFlags mirror_blit_flags(int mirrorType)
{
    HCGESurfaceBlittingFlags flags = HCGE_DSBLIT_NOFX;
    if (mirrorType == 1 || mirrorType == 3) {
        flags |= HCGE_DSBLIT_FLIP_HORIZONTAL;
    }
    if (mirrorType == 2 || mirrorType == 3) {
        flags |= HCGE_DSBLIT_FLIP_VERTICAL;
    }
    return flags;
}

static bool transform_needed(int rotateType, int mirrorType)
{
    return normalize_rotate_type(rotateType) != 0 || mirrorType != 0;
}

typedef struct HsvcPhotoOrientMatrix {
    int a;
    int b;
    int c;
    int d;
} HsvcPhotoOrientMatrix;

static HsvcPhotoOrientMatrix orient_matrix(int rotateType, int mirrorType)
{
    HsvcPhotoOrientMatrix m;
    switch (normalize_rotate_type(rotateType)) {
    case 1:
        m = (HsvcPhotoOrientMatrix){0, -1, 1, 0};
        break;
    case 2:
        m = (HsvcPhotoOrientMatrix){-1, 0, 0, -1};
        break;
    case 3:
        m = (HsvcPhotoOrientMatrix){0, 1, -1, 0};
        break;
    case 0:
    default:
        m = (HsvcPhotoOrientMatrix){1, 0, 0, 1};
        break;
    }

    if (mirrorType == 1 || mirrorType == 3) {
        m.a = -m.a;
        m.c = -m.c;
    }
    if (mirrorType == 2 || mirrorType == 3) {
        m.b = -m.b;
        m.d = -m.d;
    }
    return m;
}

typedef enum HsvcPhotoEffectOrientKind {
    HSVC_PHOTO_EFFECT_ORIENT_DIR4,
    HSVC_PHOTO_EFFECT_ORIENT_AXIS2,
    HSVC_PHOTO_EFFECT_ORIENT_CORNER4,
    HSVC_PHOTO_EFFECT_ORIENT_EDGE4,
    HSVC_PHOTO_EFFECT_ORIENT_DIAG4,
    HSVC_PHOTO_EFFECT_ORIENT_SPLIT4,
    HSVC_PHOTO_EFFECT_ORIENT_SPIN2,
} HsvcPhotoEffectOrientKind;

typedef struct HsvcPhotoEffectOrientGroup {
    const HsvcPhotoEffectType *effects;
    uint8_t count;
    uint8_t kind;
} HsvcPhotoEffectOrientGroup;

static int orient_find_vec_index(const int8_t *vx, const int8_t *vy, int count, int x, int y)
{
    for (int i = 0; i < count; ++i) {
        if (vx[i] == x && vy[i] == y) {
            return i;
        }
    }
    return -1;
}

static int orient_map_vec_index(int index, const int8_t *vx, const int8_t *vy, int count, int rotateType,
    int mirrorType)
{
    HsvcPhotoOrientMatrix m = orient_matrix(rotateType, mirrorType);
    int x = vx[index % count];
    int y = vy[index % count];
    int mapped = orient_find_vec_index(vx, vy, count, m.a * x + m.b * y, m.c * x + m.d * y);
    return mapped >= 0 ? mapped : index;
}

static int orient_map_effect_index(int index, int kind, int rotateType, int mirrorType)
{
    static const int8_t dirX[4] = {1, 0, -1, 0};
    static const int8_t dirY[4] = {0, 1, 0, -1};
    static const int8_t cornerX[4] = {-1, 1, 1, -1};
    static const int8_t cornerY[4] = {-1, -1, 1, 1};
    static const int8_t diagX[4] = {1, -1, -1, 1};
    static const int8_t diagY[4] = {1, 1, -1, -1};

    switch (kind) {
    case HSVC_PHOTO_EFFECT_ORIENT_AXIS2:
        return orient_map_vec_index(0, dirX, dirY, 4, rotateType, mirrorType) & 1;
    case HSVC_PHOTO_EFFECT_ORIENT_CORNER4:
        return orient_map_vec_index(index, cornerX, cornerY, 4, rotateType, mirrorType);
    case HSVC_PHOTO_EFFECT_ORIENT_EDGE4:
        return orient_map_vec_index(index, dirX, dirY, 4, rotateType, mirrorType);
    case HSVC_PHOTO_EFFECT_ORIENT_DIAG4:
        return orient_map_vec_index(index, diagX, diagY, 4, rotateType, mirrorType);
    case HSVC_PHOTO_EFFECT_ORIENT_SPLIT4: {
        int axis = orient_map_vec_index(index >= 2 ? 1 : 0, dirX, dirY, 4, rotateType, mirrorType) & 1;
        return (axis ? 2 : 0) + (index & 1);
    }
    case HSVC_PHOTO_EFFECT_ORIENT_SPIN2:
        return (mirrorType == 1 || mirrorType == 2) ? (index ^ 1) : index;
    case HSVC_PHOTO_EFFECT_ORIENT_DIR4:
    default:
        return orient_map_vec_index(index, dirX, dirY, 4, rotateType, mirrorType);
    }
}

static int photo_effect_rotate_before_mirror(int rotateType, int mirrorType)
{
    int rotate = normalize_rotate_type(rotateType);

    /*
     * DisplayMgr may express a mirrored portrait display as another equivalent
     * rotate+mirror pair (for example rotate=3 -> rotate=1, mirror=1).  Effects
     * are user-directional, so remap them against the logical rotation before
     * that mirror decomposition.
     */
    if (mirrorType == 1 || mirrorType == 2) {
        rotate = (4 - rotate) & 3;
    }
    return rotate;
}

#define PHOTO_EFFECT_COUNT(a) ((uint8_t)(sizeof(a) / sizeof((a)[0])))
#define PHOTO_EFFECT_GROUP(a, k) { (a), PHOTO_EFFECT_COUNT(a), (k) }

HsvcPhotoEffectType hsvc_av_photo_effect_remap_for_orient(HsvcPhotoEffectType effect, int rotateType,
    int mirrorType)
{
    static const HsvcPhotoEffectType push[] = {
        HSVC_PHOTO_EFFECT_PUSH_FROM_RIGHT, HSVC_PHOTO_EFFECT_PUSH_FROM_BOTTOM,
        HSVC_PHOTO_EFFECT_PUSH_FROM_LEFT, HSVC_PHOTO_EFFECT_PUSH_FROM_TOP,
    };
    static const HsvcPhotoEffectType brush[] = {
        HSVC_PHOTO_EFFECT_BRUSH, HSVC_PHOTO_EFFECT_BRUSH_TOP_TO_BOTTOM,
        HSVC_PHOTO_EFFECT_BRUSH_RIGHT_TO_LEFT, HSVC_PHOTO_EFFECT_BRUSH_BOTTOM_TO_TOP,
    };
    static const HsvcPhotoEffectType rochade[] = {
        HSVC_PHOTO_EFFECT_ROCHADE_RIGHT, HSVC_PHOTO_EFFECT_ROCHADE_DOWN,
        HSVC_PHOTO_EFFECT_ROCHADE_LEFT, HSVC_PHOTO_EFFECT_ROCHADE_UP,
    };
    static const HsvcPhotoEffectType wave[] = {
        HSVC_PHOTO_EFFECT_WAVE_RIGHT, HSVC_PHOTO_EFFECT_WAVE_DOWN,
        HSVC_PHOTO_EFFECT_WAVE_LEFT, HSVC_PHOTO_EFFECT_WAVE_UP,
    };
    static const HsvcPhotoEffectType waveSine[] = {
        HSVC_PHOTO_EFFECT_WAVE_SINE_RIGHT, HSVC_PHOTO_EFFECT_WAVE_SINE_DOWN,
        HSVC_PHOTO_EFFECT_WAVE_SINE_LEFT, HSVC_PHOTO_EFFECT_WAVE_SINE_UP,
    };
    static const HsvcPhotoEffectType waveRandom[] = {
        HSVC_PHOTO_EFFECT_WAVE_RANDOM_RIGHT, HSVC_PHOTO_EFFECT_WAVE_RANDOM_DOWN,
        HSVC_PHOTO_EFFECT_WAVE_RANDOM_LEFT, HSVC_PHOTO_EFFECT_WAVE_RANDOM_UP,
    };
    static const HsvcPhotoEffectType waveTri[] = {
        HSVC_PHOTO_EFFECT_WAVE_TRI_RIGHT, HSVC_PHOTO_EFFECT_WAVE_TRI_DOWN,
        HSVC_PHOTO_EFFECT_WAVE_TRI_LEFT, HSVC_PHOTO_EFFECT_WAVE_TRI_UP,
    };
    static const HsvcPhotoEffectType zoomPush[] = {
        HSVC_PHOTO_EFFECT_ZOOM_PUSH_LEFT_TO_RIGHT, HSVC_PHOTO_EFFECT_ZOOM_PUSH_TOP_TO_BOTTOM,
        HSVC_PHOTO_EFFECT_ZOOM_PUSH_RIGHT_TO_LEFT, HSVC_PHOTO_EFFECT_ZOOM_PUSH_BOTTOM_TO_TOP,
    };
    static const HsvcPhotoEffectType zoomAxis[] = {
        HSVC_PHOTO_EFFECT_ZOOM_PUSH_AXIS_LEFT_TO_RIGHT, HSVC_PHOTO_EFFECT_ZOOM_PUSH_AXIS_TOP_TO_BOTTOM,
        HSVC_PHOTO_EFFECT_ZOOM_PUSH_AXIS_RIGHT_TO_LEFT, HSVC_PHOTO_EFFECT_ZOOM_PUSH_AXIS_BOTTOM_TO_TOP,
    };
    static const HsvcPhotoEffectType slide[] = {
        HSVC_PHOTO_EFFECT_SLIDE, HSVC_PHOTO_EFFECT_SLIDE2,
    };
    static const HsvcPhotoEffectType boxCorner[] = {
        HSVC_PHOTO_EFFECT_BOX_TOP_LEFT, HSVC_PHOTO_EFFECT_BOX_TOP_RIGHT,
        HSVC_PHOTO_EFFECT_BOX_BOTTOM_RIGHT, HSVC_PHOTO_EFFECT_BOX_BOTTOM_LEFT,
    };
    static const HsvcPhotoEffectType insertCorner[] = {
        HSVC_PHOTO_EFFECT_INSERT_TOP_LEFT, HSVC_PHOTO_EFFECT_INSERT_TOP_RIGHT,
        HSVC_PHOTO_EFFECT_INSERT_BOTTOM_RIGHT, HSVC_PHOTO_EFFECT_INSERT_BOTTOM_LEFT,
    };
    static const HsvcPhotoEffectType boxEdge[] = {
        HSVC_PHOTO_EFFECT_BOX_RIGHT_CENTER, HSVC_PHOTO_EFFECT_BOX_BOTTOM_CENTER,
        HSVC_PHOTO_EFFECT_BOX_LEFT_CENTER, HSVC_PHOTO_EFFECT_BOX_TOP_CENTER,
    };
    static const HsvcPhotoEffectType zoomDiag[] = {
        HSVC_PHOTO_EFFECT_ZOOM_PUSH_TOP_LEFT_TO_BOTTOM_RIGHT,
        HSVC_PHOTO_EFFECT_ZOOM_PUSH_TOP_RIGHT_TO_BOTTOM_LEFT,
        HSVC_PHOTO_EFFECT_ZOOM_PUSH_BOTTOM_RIGHT_TO_TOP_LEFT,
        HSVC_PHOTO_EFFECT_ZOOM_PUSH_BOTTOM_LEFT_TO_TOP_RIGHT,
    };
    static const HsvcPhotoEffectType waveDiag[] = {
        HSVC_PHOTO_EFFECT_WAVE_RIGHT_DOWN, HSVC_PHOTO_EFFECT_WAVE_LEFT_DOWN,
        HSVC_PHOTO_EFFECT_WAVE_LEFT_UP, HSVC_PHOTO_EFFECT_WAVE_RIGHT_UP,
    };
    static const HsvcPhotoEffectType split[] = {
        HSVC_PHOTO_EFFECT_SPLIT_VERTICAL_IN, HSVC_PHOTO_EFFECT_SPLIT_VERTICAL_OUT,
        HSVC_PHOTO_EFFECT_SPLIT_HORIZONTAL_IN, HSVC_PHOTO_EFFECT_SPLIT_HORIZONTAL_OUT,
    };
    static const HsvcPhotoEffectType insertSpin[] = {
        HSVC_PHOTO_EFFECT_INSERT_SPIN_CLOCKWISE, HSVC_PHOTO_EFFECT_INSERT_SPIN_COUNTERCLOCKWISE,
    };
    static const HsvcPhotoEffectOrientGroup groups[] = {
        PHOTO_EFFECT_GROUP(push, HSVC_PHOTO_EFFECT_ORIENT_DIR4),
        PHOTO_EFFECT_GROUP(brush, HSVC_PHOTO_EFFECT_ORIENT_DIR4),
        PHOTO_EFFECT_GROUP(rochade, HSVC_PHOTO_EFFECT_ORIENT_DIR4),
        PHOTO_EFFECT_GROUP(wave, HSVC_PHOTO_EFFECT_ORIENT_DIR4),
        PHOTO_EFFECT_GROUP(waveSine, HSVC_PHOTO_EFFECT_ORIENT_DIR4),
        PHOTO_EFFECT_GROUP(waveRandom, HSVC_PHOTO_EFFECT_ORIENT_DIR4),
        PHOTO_EFFECT_GROUP(waveTri, HSVC_PHOTO_EFFECT_ORIENT_DIR4),
        PHOTO_EFFECT_GROUP(zoomPush, HSVC_PHOTO_EFFECT_ORIENT_DIR4),
        PHOTO_EFFECT_GROUP(zoomAxis, HSVC_PHOTO_EFFECT_ORIENT_DIR4),
        PHOTO_EFFECT_GROUP(slide, HSVC_PHOTO_EFFECT_ORIENT_AXIS2),
        PHOTO_EFFECT_GROUP(boxCorner, HSVC_PHOTO_EFFECT_ORIENT_CORNER4),
        PHOTO_EFFECT_GROUP(insertCorner, HSVC_PHOTO_EFFECT_ORIENT_CORNER4),
        PHOTO_EFFECT_GROUP(boxEdge, HSVC_PHOTO_EFFECT_ORIENT_EDGE4),
        PHOTO_EFFECT_GROUP(zoomDiag, HSVC_PHOTO_EFFECT_ORIENT_DIAG4),
        PHOTO_EFFECT_GROUP(waveDiag, HSVC_PHOTO_EFFECT_ORIENT_DIAG4),
        PHOTO_EFFECT_GROUP(split, HSVC_PHOTO_EFFECT_ORIENT_SPLIT4),
        PHOTO_EFFECT_GROUP(insertSpin, HSVC_PHOTO_EFFECT_ORIENT_SPIN2),
    };
    int effectRotateType = photo_effect_rotate_before_mirror(rotateType, mirrorType);

    for (unsigned int i = 0; i < sizeof(groups) / sizeof(groups[0]); ++i) {
        for (uint8_t j = 0; j < groups[i].count; ++j) {
            if (groups[i].effects[j] == effect) {
                return groups[i].effects[orient_map_effect_index(j, groups[i].kind, effectRotateType, mirrorType)];
            }
        }
    }
    return effect;
}

static HsvcPhotoOrientMatrix orient_matrix_mul(HsvcPhotoOrientMatrix lhs, HsvcPhotoOrientMatrix rhs)
{
    return (HsvcPhotoOrientMatrix){
        lhs.a * rhs.a + lhs.b * rhs.c,
        lhs.a * rhs.b + lhs.b * rhs.d,
        lhs.c * rhs.a + lhs.d * rhs.c,
        lhs.c * rhs.b + lhs.d * rhs.d,
    };
}

static void orient_matrix_to_transform(HsvcPhotoOrientMatrix m, int *rotateType, int *mirrorType)
{
    static const struct {
        int rotate;
        int mirror;
        HsvcPhotoOrientMatrix matrix;
    } candidates[] = {
        {0, 0, {1, 0, 0, 1}},
        {1, 0, {0, -1, 1, 0}},
        {2, 0, {-1, 0, 0, -1}},
        {3, 0, {0, 1, -1, 0}},
        {0, 1, {-1, 0, 0, 1}},
        {1, 1, {0, -1, -1, 0}},
        {2, 1, {1, 0, 0, -1}},
        {3, 1, {0, 1, 1, 0}},
    };

    for (unsigned int i = 0; i < sizeof(candidates) / sizeof(candidates[0]); ++i) {
        HsvcPhotoOrientMatrix c = candidates[i].matrix;
        if (m.a == c.a && m.b == c.b && m.c == c.c && m.d == c.d) {
            *rotateType = candidates[i].rotate;
            *mirrorType = candidates[i].mirror;
            return;
        }
    }

    *rotateType = 0;
    *mirrorType = 0;
}

static void combine_transform(int firstRotateType, int firstMirrorType, int secondRotateType, int secondMirrorType,
    int *rotateType, int *mirrorType)
{
    HsvcPhotoOrientMatrix first = orient_matrix(firstRotateType, firstMirrorType);
    HsvcPhotoOrientMatrix second = orient_matrix(secondRotateType, secondMirrorType);
    HsvcPhotoOrientMatrix combined = orient_matrix_mul(second, first);
    orient_matrix_to_transform(combined, rotateType, mirrorType);
}

static bool ge_transform_full(hcge_context *ctx, const HsvcAvPhotoSurface *src, HsvcAvPhotoSurface *dst,
    int rotateType, int mirrorType)
{
    hcge_state *state = &ctx->state;
    int geRotateType = normalize_rotate_type(rotateType);

    if (mirrorType == 1 || mirrorType == 2) {
        geRotateType = (4 - geRotateType) & 3;
    }

    hcge_state_init(state);
    setup_dst(state, dst);
    setup_src(state, src);
    state->blittingflags = rotate_blit_flag(geRotateType) | mirror_blit_flags(mirrorType);
    /*
     * This transform builds an intermediate ARGB surface.  It must copy the
     * source pixels, including alpha, instead of blending with stale MMZ
     * contents; otherwise transparent GIF pixels can leave previous frames in
     * the rotated/flipped surface on src16 GE.
     */
    state->blend_mode = HCGE_BLEND_PATTERN_BYPASS;
    setup_clip(state, 0, 0, dst->width, dst->height);
    hcge_set_state(ctx, state, HCGE_DFXL_BLIT);
    HCGERectangle srcRect = {0, 0, src->width, src->height};
    return hcge_blit(ctx, &srcRect, 0, 0);
}

static int hsvc_av_photo_surface_transform_with_context(HsvcAvPhotoEffectContext *effectCtx,
    const HsvcAvPhotoSurface *src, HsvcAvPhotoSurface *dst, int rotateType, int mirrorType)
{
    if (!effectCtx || !effectCtx->ge || !valid_surface(src) || !dst) {
        return -EINVAL;
    }

    rotateType = normalize_rotate_type(rotateType);
    int transformedW = (rotateType == 1 || rotateType == 3) ? src->height : src->width;
    int transformedH = (rotateType == 1 || rotateType == 3) ? src->width : src->height;
    int ret = hsvc_av_photo_surface_alloc(dst, transformedW, transformedH);
    if (ret < 0) {
        return ret;
    }

    hcge_context *ctx = (hcge_context *)effectCtx->ge;
    surface_cache_clean(src);
    surface_cache_clean(dst);
    bool ok = ge_transform_full(ctx, src, dst, rotateType, mirrorType);
    if (ok) {
        ok = hcge_engine_sync(ctx) == 0;
    }
    if (ok) {
        surface_cache_invalidate(dst);
    }
    if (!ok) {
        hsvc_av_photo_surface_free(dst);
        return -EIO;
    }
    return 0;
}

static bool ge_layout_blur_background(hcge_context *ctx, const HsvcAvPhotoSurface *src, HsvcAvPhotoSurface *dst)
{
    HCGERectangle srect = compute_aspect_cover_src_rect(src->width, src->height, dst->width, dst->height);
    HCGERectangle drect = {0, 0, dst->width, dst->height};

    /* Approximate blur through repeated resampling. GE has no convolution/blur API. */
    bool ok = ge_stretch_rect_smooth(ctx, src, dst, &srect, &drect, 255, NULL);
    if (!ok) {
        return false;
    }

    int blurW = dst->width / 4;
    int blurH = dst->height / 4;
    int midW = dst->width / 8;
    int midH = dst->height / 8;
    int tinyW = dst->width / 16;
    int tinyH = dst->height / 16;
    int microW = dst->width / 32;
    int microH = dst->height / 32;
    clamp_min_size(&blurW, &blurH);
    clamp_min_size(&midW, &midH);
    clamp_min_size(&tinyW, &tinyH);
    clamp_min_size(&microW, &microH);

    HsvcAvPhotoSurface tmp1 = {0};
    HsvcAvPhotoSurface tmp2 = {0};
    HsvcAvPhotoSurfaceFormat format = surface_format(dst);
    if (hsvc_av_photo_surface_alloc_format(&tmp1, blurW, blurH, format) < 0) {
        return false;
    }
    if (hsvc_av_photo_surface_alloc_format(&tmp2, midW, midH, format) < 0) {
        hsvc_av_photo_surface_free(&tmp1);
        return false;
    }

    surface_cache_clean(&tmp1);
    surface_cache_clean(&tmp2);

    HCGERectangle blurRect = {0, 0, blurW, blurH};
    HCGERectangle midRect = {0, 0, midW, midH};
    HCGERectangle tinyRect = {0, 0, tinyW, tinyH};
    HCGERectangle microRect = {0, 0, microW, microH};

    // Use ping-pong between tmp1 and tmp2 to perform multi-step resampling.
    // tmp1 is used for 'blur' and 'tiny' levels, tmp2 is used for 'mid' and 'micro' levels.
    // The pitch of each surface remains constant based on its initial allocation.

    // Step 1: dst -> tmp1 (blur level)
    tmp1.width = blurW; tmp1.height = blurH;
    ok = ge_stretch_full_smooth(ctx, dst, &tmp1, &blurRect, 255, NULL);

    // Step 2: blur (tmp1) -> mid (tmp2)
    if (ok) {
        tmp1.width = blurW; tmp1.height = blurH;
        tmp2.width = midW; tmp2.height = midH;
        ok = ge_stretch_full_smooth(ctx, &tmp1, &tmp2, &midRect, 255, NULL);
    }
    // Step 3: mid (tmp2) -> tiny (tmp1 reused)
    if (ok) {
        tmp2.width = midW; tmp2.height = midH;
        tmp1.width = tinyW; tmp1.height = tinyH;
        ok = ge_stretch_full_smooth(ctx, &tmp2, &tmp1, &tinyRect, 255, NULL);
    }
    // Step 4: tiny (tmp1) -> micro (tmp2 reused)
    if (ok) {
        tmp1.width = tinyW; tmp1.height = tinyH;
        tmp2.width = microW; tmp2.height = microH;
        ok = ge_stretch_full_smooth(ctx, &tmp1, &tmp2, &microRect, 255, NULL);
    }
    // Step 5: micro (tmp2) -> tiny (tmp1 reused)
    if (ok) {
        tmp2.width = microW; tmp2.height = microH;
        tmp1.width = tinyW; tmp1.height = tinyH;
        ok = ge_stretch_full_smooth(ctx, &tmp2, &tmp1, &tinyRect, 255, NULL);
    }
    // Step 6: tiny (tmp1) -> mid (tmp2 reused)
    if (ok) {
        tmp1.width = tinyW; tmp1.height = tinyH;
        tmp2.width = midW; tmp2.height = midH;
        ok = ge_stretch_full_smooth(ctx, &tmp1, &tmp2, &midRect, 255, NULL);
    }
    // Step 7: mid (tmp2) -> blur (tmp1 reused)
    if (ok) {
        tmp2.width = midW; tmp2.height = midH;
        tmp1.width = blurW; tmp1.height = blurH;
        ok = ge_stretch_full_smooth(ctx, &tmp2, &tmp1, &blurRect, 255, NULL);
    }
    // Step 8: blur (tmp1) -> dst (full)
    if (ok) {
        tmp1.width = blurW; tmp1.height = blurH;
        ok = ge_stretch_full_smooth(ctx, &tmp1, dst, &drect, 255, NULL);
    }

    /*
     * The blur pipeline queues GE operations that read and write tmp1/tmp2.
     * They must remain allocated until the engine has consumed the final
     * command; otherwise a subsequent frame can reuse their MMZ memory while
     * GE is still accessing it.
     */
    if (ok) {
        ok = hcge_engine_sync(ctx) == 0;
    }
    hsvc_av_photo_surface_free(&tmp2);
    hsvc_av_photo_surface_free(&tmp1);
    return ok;
}

static int32_t matrix_fixed_q16(int32_t value)
{
    return value;
}

static int32_t matrix_translate_q16(int value)
{
    return (int32_t)((int64_t)value * HSVC_PHOTO_MATRIX_ONE);
}

static bool ge_affine_blit_rect(hcge_context *ctx, const HsvcAvPhotoSurface *src, HsvcAvPhotoSurface *dst,
    const HCGERectangle *srcRect, int32_t m00, int32_t m01, int32_t m02, int32_t m10, int32_t m11,
    int32_t m12, uint8_t alpha, const HCGERectangle *clip)
{
    if (!srcRect || srcRect->w <= 0 || srcRect->h <= 0 || alpha == 0) {
        return true;
    }
    if (clip && (clip->w <= 0 || clip->h <= 0)) {
        return true;
    }

    hcge_state *state = &ctx->state;
    hcge_state_init(state);
    setup_dst(state, dst);
    setup_src(state, src);
    state->render_options = HCGE_DSRO_MATRIX | HCGE_DSRO_SMOOTH_UPSCALE | HCGE_DSRO_SMOOTH_DOWNSCALE;
    state->affine_matrix = true;
    state->matrix[0] = matrix_fixed_q16(m00);
    state->matrix[1] = matrix_fixed_q16(m01);
    state->matrix[2] = matrix_fixed_q16(m02);
    state->matrix[3] = matrix_fixed_q16(m10);
    state->matrix[4] = matrix_fixed_q16(m11);
    state->matrix[5] = matrix_fixed_q16(m12);
    state->matrix[6] = 0;
    state->matrix[7] = 0;
    state->matrix[8] = matrix_fixed_q16(HSVC_PHOTO_MATRIX_ONE);
    if (alpha < 255) {
        state->blittingflags = HCGE_DSBLIT_BLEND_COLORALPHA;
        state->color.a = alpha;
    }
    if (clip) {
        setup_clip(state, clip->x, clip->y, clip->w, clip->h);
    } else {
        setup_clip(state, 0, 0, dst->width, dst->height);
    }
    hcge_set_state(ctx, state, HCGE_DFXL_BLIT);
    HCGERectangle rect = *srcRect;
    return hcge_blit(ctx, &rect, 0, 0);
}

static int32_t affine_mul_q16(int32_t a, int32_t b)
{
    int64_t v = (int64_t)a * (int64_t)b;
    if (v >= 0) {
        v += HSVC_PHOTO_MATRIX_ONE / 2;
    } else {
        v -= HSVC_PHOTO_MATRIX_ONE / 2;
    }
    return (int32_t)(v >> HSVC_PHOTO_PROGRESS_SHIFT);
}

static int32_t trig_q15_to_q16(int16_t v)
{
    return (int32_t)v * 2;
}

static bool ge_affine_blit_rotate_scale_pivot(hcge_context *ctx, const HsvcAvPhotoSurface *src,
    HsvcAvPhotoSurface *dst, const HCGERectangle *srcRect, HsvcPhotoProgressQ scaleQ, int angleDeg,
    int srcPivotX, int srcPivotY, int dstPivotX, int dstPivotY, uint8_t alpha)
{
    if (!srcRect || srcRect->w <= 0 || srcRect->h <= 0 || scaleQ <= 0 || alpha == 0) {
        return true;
    }

    int hwAngle = angleDeg % 360;
    if (hwAngle < 0) {
        hwAngle += 360;
    }
    hwAngle = (360 - hwAngle) % 360;

    int32_t cosQ = trig_q15_to_q16(trig_cos_q15(hwAngle));
    int32_t sinQ = trig_q15_to_q16(trig_sin_q15(hwAngle));
    int32_t m00 = affine_mul_q16(scaleQ, cosQ);
    int32_t m01 = -affine_mul_q16(scaleQ, sinQ);
    int32_t m10 = affine_mul_q16(scaleQ, sinQ);
    int32_t m11 = affine_mul_q16(scaleQ, cosQ);
    int32_t m02 = (int32_t)((int64_t)matrix_translate_q16(dstPivotX) - (int64_t)m00 * srcPivotX -
        (int64_t)m01 * srcPivotY);
    int32_t m12 = (int32_t)((int64_t)matrix_translate_q16(dstPivotY) - (int64_t)m10 * srcPivotX -
        (int64_t)m11 * srcPivotY);

    return ge_affine_blit_rect(ctx, src, dst, srcRect, m00, m01, m02, m10, m11, m12, alpha, NULL);
}

static bool ge_affine_blit_to_quad(hcge_context *ctx, const HsvcAvPhotoSurface *src, HsvcAvPhotoSurface *dst,
    const HCGERectangle *srcRect, int dstX, int dstY, int dstW, int dstH, int shearTop, int shearBottom,
    uint8_t alpha, const HCGERectangle *clip)
{
    if (!srcRect || srcRect->w <= 0 || srcRect->h <= 0 || dstW <= 0 || dstH <= 0) {
        return true;
    }

    int32_t sxQ = (int32_t)(((int64_t)dstW * HSVC_PHOTO_MATRIX_ONE + srcRect->w / 2) / srcRect->w);
    int32_t syQ = (int32_t)(((int64_t)dstH * HSVC_PHOTO_MATRIX_ONE + srcRect->h / 2) / srcRect->h);
    int32_t shearQ = (int32_t)(((int64_t)(shearBottom - shearTop) * HSVC_PHOTO_MATRIX_ONE + srcRect->h / 2) /
        srcRect->h);
    int64_t txQ = matrix_translate_q16(dstX + shearTop);
    int64_t tyQ = matrix_translate_q16(dstY);

    return ge_affine_blit_rect(ctx, src, dst, srcRect, sxQ, shearQ, (int32_t)txQ, 0, syQ, (int32_t)tyQ, alpha,
        clip);
}

static int32_t affine_div_q16(int value, int denom)
{
    int64_t n = (int64_t)value * HSVC_PHOTO_MATRIX_ONE;
    if (n >= 0) {
        n += denom / 2;
    } else {
        n -= denom / 2;
    }
    return (int32_t)(n / denom);
}

static bool ge_affine_blit_to_parallelogram(hcge_context *ctx, const HsvcAvPhotoSurface *src,
    HsvcAvPhotoSurface *dst, const HCGERectangle *srcRect, int x0, int y0, int x1, int y1, int x2, int y2,
    uint8_t alpha, const HCGERectangle *clip)
{
    if (!srcRect || srcRect->w <= 0 || srcRect->h <= 0) {
        return true;
    }

    int32_t m00 = affine_div_q16(x1 - x0, srcRect->w);
    int32_t m10 = affine_div_q16(y1 - y0, srcRect->w);
    int32_t m01 = affine_div_q16(x2 - x0, srcRect->h);
    int32_t m11 = affine_div_q16(y2 - y0, srcRect->h);
    int32_t m02 = matrix_translate_q16(x0);
    int32_t m12 = matrix_translate_q16(y0);

    return ge_affine_blit_rect(ctx, src, dst, srcRect, m00, m01, m02, m10, m11, m12, alpha, clip);
}

static bool ge_matrix_blit_full(hcge_context *ctx, const HsvcAvPhotoSurface *src, HsvcAvPhotoSurface *dst,
    HsvcPhotoProgressQ scaleQ, int angleDeg, int centerX, int centerY, uint8_t alpha)
{
    if (scaleQ <= 0) {
        return true;
    }

    HCGERectangle srcRect = {0, 0, src->width, src->height};
    return ge_affine_blit_rotate_scale_pivot(ctx, src, dst, &srcRect, scaleQ, angleDeg, src->width / 2,
        src->height / 2, centerX, centerY, alpha);
}

static bool ge_matrix_blit_pivot(hcge_context *ctx, const HsvcAvPhotoSurface *src, HsvcAvPhotoSurface *dst,
    const HCGERectangle *srcRect, int angleDeg, int srcPivotX, int srcPivotY, int dstPivotX, int dstPivotY,
    uint8_t alpha)
{
    if (!srcRect || srcRect->w <= 0 || srcRect->h <= 0) {
        return true;
    }

    return ge_affine_blit_rotate_scale_pivot(ctx, src, dst, srcRect, HSVC_PHOTO_PROGRESS_ONE, angleDeg,
        srcPivotX, srcPivotY, dstPivotX, dstPivotY, alpha);
}

static bool ge_copy_new(hcge_context *ctx, const HsvcAvPhotoSurface *newImage, HsvcAvPhotoSurface *dst)
{
    return ge_blit_full(ctx, newImage, dst, 0, 0, 255, NULL);
}

static int photo_surface_clear_with_context(HsvcAvPhotoEffectContext *effectCtx, HsvcAvPhotoSurface *dst)
{
    if (!effectCtx || !effectCtx->ge || !valid_surface(dst)) {
        return -EINVAL;
    }

    hcge_context *ctx = (hcge_context *)effectCtx->ge;
    surface_cache_clean(dst);
    bool ok = ge_fill_black(ctx, dst);
    if (ok) {
        ok = hcge_engine_sync(ctx) == 0;
    }
    if (ok) {
        surface_cache_invalidate(dst);
    }
    return ok ? 0 : -EIO;
}

int hsvc_av_photo_surface_clear_with_context(HsvcAvPhotoEffectContext *effectCtx, HsvcAvPhotoSurface *dst)
{
    int ret;

    photo_ge_lock();
    ret = photo_surface_clear_with_context(effectCtx, dst);
    photo_ge_unlock();
    return ret;
}

static int photo_surface_blit_with_context(HsvcAvPhotoEffectContext *effectCtx, const HsvcAvPhotoSurface *src,
    HsvcAvPhotoSurface *dst, int dx, int dy)
{
    if (!effectCtx || !effectCtx->ge || !valid_surface(src) || !valid_surface(dst)) {
        return -EINVAL;
    }

    hcge_context *ctx = (hcge_context *)effectCtx->ge;
    surface_cache_clean(src);
    surface_cache_clean(dst);
    bool ok = ge_blit_full(ctx, src, dst, dx, dy, 255, NULL);
    if (ok) {
        ok = hcge_engine_sync(ctx) == 0;
    }
    if (ok) {
        surface_cache_invalidate(dst);
    }
    return ok ? 0 : -EIO;
}

int hsvc_av_photo_surface_blit_with_context(HsvcAvPhotoEffectContext *effectCtx, const HsvcAvPhotoSurface *src,
    HsvcAvPhotoSurface *dst, int dx, int dy)
{
    int ret;

    photo_ge_lock();
    ret = photo_surface_blit_with_context(effectCtx, src, dst, dx, dy);
    photo_ge_unlock();
    return ret;
}

static int photo_zoom_clamp_rect(int *x, int *y, int *w, int *h, int limitW, int limitH)
{
    if (!x || !y || !w || !h || limitW <= 0 || limitH <= 0)
        return -EINVAL;
    if (*w <= 0 || *h <= 0)
        return -EINVAL;
    if (*x < 0) {
        *w += *x;
        *x = 0;
    }
    if (*y < 0) {
        *h += *y;
        *y = 0;
    }
    if (*x + *w > limitW)
        *w = limitW - *x;
    if (*y + *h > limitH)
        *h = limitH - *y;
    return (*w > 0 && *h > 0) ? 0 : -EINVAL;
}

static int photo_surface_apply_viewport_zoom_with_context(HsvcAvPhotoEffectContext *effectCtx,
    const HsvcAvPhotoSurface *src, HsvcAvPhotoSurface *dst,
    int baseX, int baseY, int baseW, int baseH,
    int zoomSrcX, int zoomSrcY, int zoomSrcW, int zoomSrcH)
{
    if (!effectCtx || !effectCtx->ge || !valid_surface(src) || !valid_surface(dst) ||
        baseW <= 0 || baseH <= 0) {
        return -EINVAL;
    }

    if (zoomSrcW >= baseW && zoomSrcH >= baseH) {
        return photo_surface_blit_with_context(effectCtx, src, dst, 0, 0);
    }

    int sx = (int)((int64_t)(zoomSrcX - baseX) * src->width / baseW);
    int sy = (int)((int64_t)(zoomSrcY - baseY) * src->height / baseH);
    int sw = (int)((int64_t)zoomSrcW * src->width / baseW);
    int sh = (int)((int64_t)zoomSrcH * src->height / baseH);
    if (photo_zoom_clamp_rect(&sx, &sy, &sw, &sh, src->width, src->height) < 0) {
        return -EINVAL;
    }

    hcge_context *ctx = (hcge_context *)effectCtx->ge;
    surface_cache_clean(src);
    surface_cache_clean(dst);
    bool ok = ge_stretch_rect_smooth(ctx, src, dst, &(HCGERectangle){ sx, sy, sw, sh },
        &(HCGERectangle){ 0, 0, dst->width, dst->height }, 255, NULL);
    if (ok) {
        ok = hcge_engine_sync(ctx) == 0;
    }
    if (ok) {
        surface_cache_invalidate(dst);
    }
    return ok ? 0 : -EIO;
}

int hsvc_av_photo_surface_apply_viewport_zoom_with_context(HsvcAvPhotoEffectContext *effectCtx,
    const HsvcAvPhotoSurface *src, HsvcAvPhotoSurface *dst,
    int baseX, int baseY, int baseW, int baseH,
    int zoomSrcX, int zoomSrcY, int zoomSrcW, int zoomSrcH)
{
    int ret;

    photo_ge_lock();
    ret = photo_surface_apply_viewport_zoom_with_context(effectCtx, src, dst, baseX, baseY, baseW, baseH,
        zoomSrcX, zoomSrcY, zoomSrcW, zoomSrcH);
    photo_ge_unlock();
    return ret;
}

static int hsvc_av_photo_surface_layout_core_with_context(HsvcAvPhotoEffectContext *effectCtx,
    const HsvcAvPhotoSurface *src, HsvcAvPhotoSurface *dst, HsvcPhotoDisplayMode displayMode, bool srcHasAlpha)
{
    if (!effectCtx || !effectCtx->ge || !valid_surface(src) || !valid_surface(dst) ||
        surface_format(dst) != HSVC_AV_PHOTO_SURFACE_BGRA8888) {
        return -EINVAL;
    }

    hcge_context *ctx = (hcge_context *)effectCtx->ge;
    surface_cache_clean(src);
    surface_cache_clean(dst);
    bool useBlurBackground = displayMode == HSVC_PHOTO_DIS_MODE_AUTO ||
        displayMode == HSVC_PHOTO_DIS_MODE_REALSIZE_BG;
    /*
     * The blur path can sample/blend alpha pixels into dst. Seed dst with an
     * opaque base only when the decoded source really carries alpha.
     */
    bool ok = true;
    if (srcHasAlpha || !useBlurBackground) {
        ok = ge_fill_black(ctx, dst);
    }
    if (ok && useBlurBackground) {
        ok = ge_layout_blur_background(ctx, src, dst);
    }
    if (!ok) {
        return -EIO;
    }

    HCGERectangle srect = {0, 0, src->width, src->height};
    HCGERectangle drect = {0, 0, dst->width, dst->height};
    switch (displayMode) {
    case HSVC_PHOTO_DIS_MODE_FULLSCREEN:
        break;
    case HSVC_PHOTO_DIS_MODE_CROP: {
        srect = compute_aspect_cover_src_rect(src->width, src->height, dst->width, dst->height);
        break;
    }
    case HSVC_PHOTO_DIS_MODE_REALSIZE:
    case HSVC_PHOTO_DIS_MODE_REALSIZE_BG:
        compute_aspect_fit_size(src->width, src->height, dst->width, dst->height, false, &drect.w, &drect.h);
        drect.x = (dst->width - drect.w) / 2;
        drect.y = (dst->height - drect.h) / 2;
        break;
    case HSVC_PHOTO_DIS_MODE_SCALE:
    case HSVC_PHOTO_DIS_MODE_AUTO:
    default:
        compute_aspect_fit_size(src->width, src->height, dst->width, dst->height, true, &drect.w, &drect.h);
        drect.x = (dst->width - drect.w) / 2;
        drect.y = (dst->height - drect.h) / 2;
        break;
    }

#if HSVC_AV_PHOTO_LAYOUT_SMOOTH_SCALE_ENABLE
    ok = ge_stretch_rect_smooth(ctx, src, dst, &srect, &drect, 255, NULL);
#else
    ok = ge_stretch_rect(ctx, src, dst, &srect, &drect, 255, NULL);
#endif
    if (ok) {
        ok = hcge_engine_sync(ctx) == 0;
    }
    if (ok) {
        surface_cache_invalidate(dst);
    }
    return ok ? 0 : -EIO;
}

int hsvc_av_photo_surface_layout_transform_with_context(HsvcAvPhotoEffectContext *effectCtx,
    const HsvcAvPhotoSurface *src, HsvcAvPhotoSurface *dst, HsvcPhotoDisplayMode displayMode, int rotateType,
    int mirrorType)
{
    return hsvc_av_photo_surface_layout_orient_alpha_with_context(effectCtx, src, dst, displayMode, 0, 0,
        rotateType, mirrorType, false);
}

int hsvc_av_photo_surface_layout_orient_with_context(HsvcAvPhotoEffectContext *effectCtx,
    const HsvcAvPhotoSurface *src, HsvcAvPhotoSurface *dst, HsvcPhotoDisplayMode displayMode, int exifRotateType,
    int exifMirrorType, int displayRotateType, int displayMirrorType)
{
    return hsvc_av_photo_surface_layout_orient_alpha_with_context(effectCtx, src, dst, displayMode, exifRotateType,
        exifMirrorType, displayRotateType, displayMirrorType, false);
}

static int photo_surface_layout_orient_alpha_with_context(HsvcAvPhotoEffectContext *effectCtx,
    const HsvcAvPhotoSurface *src, HsvcAvPhotoSurface *dst, HsvcPhotoDisplayMode displayMode, int exifRotateType,
    int exifMirrorType, int displayRotateType, int displayMirrorType, bool srcHasAlpha)
{
    if (!effectCtx || !effectCtx->ge || !valid_surface(src) || !valid_surface(dst)) {
        return -EINVAL;
    }

    int combinedRotateType = 0;
    int combinedMirrorType = 0;
    combine_transform(exifRotateType, exifMirrorType, displayRotateType, displayMirrorType, &combinedRotateType,
        &combinedMirrorType);

    if (!transform_needed(combinedRotateType, combinedMirrorType)) {
        return hsvc_av_photo_surface_layout_core_with_context(effectCtx, src, dst, displayMode, srcHasAlpha);
    }

    HsvcAvPhotoSurface transformed = {0};
    int ret = hsvc_av_photo_surface_transform_with_context(effectCtx, src, &transformed, combinedRotateType,
        combinedMirrorType);
    if (ret < 0) {
        return ret;
    }

    ret = hsvc_av_photo_surface_layout_core_with_context(effectCtx, &transformed, dst, displayMode, srcHasAlpha);
    hsvc_av_photo_surface_free(&transformed);
    return ret;
}

int hsvc_av_photo_surface_layout_orient_alpha_with_context(HsvcAvPhotoEffectContext *effectCtx,
    const HsvcAvPhotoSurface *src, HsvcAvPhotoSurface *dst, HsvcPhotoDisplayMode displayMode, int exifRotateType,
    int exifMirrorType, int displayRotateType, int displayMirrorType, bool srcHasAlpha)
{
    int ret;

    photo_ge_lock();
    ret = photo_surface_layout_orient_alpha_with_context(effectCtx, src, dst, displayMode, exifRotateType,
        exifMirrorType, displayRotateType, displayMirrorType, srcHasAlpha);
    photo_ge_unlock();
    return ret;
}

int hsvc_av_photo_surface_layout_with_context(HsvcAvPhotoEffectContext *effectCtx, const HsvcAvPhotoSurface *src,
    HsvcAvPhotoSurface *dst, HsvcPhotoDisplayMode displayMode)
{
    return hsvc_av_photo_surface_layout_transform_with_context(effectCtx, src, dst, displayMode, 0, 0);
}

typedef struct HsvcPhotoWaveAxis {
    int sx;
    int sy;
    int vx;
    int vy;
    int64_t len2;
} HsvcPhotoWaveAxis;

static bool effect_is_wave(HsvcPhotoEffectType effect)
{
    return effect >= HSVC_PHOTO_EFFECT_WAVE_DOWN && effect <= HSVC_PHOTO_EFFECT_WAVE_RIGHT;
}

static void wave_axis_init(HsvcPhotoWaveAxis *axis, HsvcPhotoEffectType effect, int w, int h)
{
    int maxX = w > 1 ? w - 1 : 1;
    int maxY = h > 1 ? h - 1 : 1;
    int ex = 0;
    int ey = 0;

    axis->sx = 0;
    axis->sy = 0;
    switch (effect) {
    case HSVC_PHOTO_EFFECT_WAVE_DOWN:
        axis->sx = maxX / 2;
        axis->sy = 0;
        ex = maxX / 2;
        ey = maxY;
        break;
    case HSVC_PHOTO_EFFECT_WAVE_UP:
        axis->sx = maxX / 2;
        axis->sy = maxY;
        ex = maxX / 2;
        ey = 0;
        break;
    case HSVC_PHOTO_EFFECT_WAVE_LEFT:
        axis->sx = maxX;
        axis->sy = maxY / 2;
        ex = 0;
        ey = maxY / 2;
        break;
    case HSVC_PHOTO_EFFECT_WAVE_RIGHT:
        axis->sy = maxY / 2;
        ex = maxX;
        ey = maxY / 2;
        break;
    default:
        ex = maxX;
        ey = maxY;
        break;
    }

    axis->vx = ex - axis->sx;
    axis->vy = ey - axis->sy;
    axis->len2 = (int64_t)axis->vx * axis->vx + (int64_t)axis->vy * axis->vy;
}

static HsvcPhotoProgressQ wave_axis_t(const HsvcPhotoWaveAxis *axis, int x, int y)
{
    if (axis->len2 <= 0) {
        return 0;
    }

    int64_t dot = (int64_t)(x - axis->sx) * axis->vx + (int64_t)(y - axis->sy) * axis->vy;
    if (dot <= 0) {
        return 0;
    }
    if (dot >= axis->len2) {
        return HSVC_PHOTO_PROGRESS_ONE;
    }
    return (HsvcPhotoProgressQ)((dot << HSVC_PHOTO_PROGRESS_SHIFT) / axis->len2);
}

static void wave_stops(HsvcPhotoProgressQ progress, HsvcPhotoProgressQ *opaqueStop, HsvcPhotoProgressQ *transparentStop)
{
    *opaqueStop = (HsvcPhotoProgressQ)(((int64_t)progress * HSVC_PHOTO_WAVE_FACTOR) >> HSVC_PHOTO_PROGRESS_SHIFT) -
        (HSVC_PHOTO_WAVE_FACTOR - HSVC_PHOTO_PROGRESS_ONE);
    *transparentStop =
        (HsvcPhotoProgressQ)(((int64_t)progress * HSVC_PHOTO_WAVE_FACTOR) >> HSVC_PHOTO_PROGRESS_SHIFT);
}

static uint8_t wave_mask_alpha(HsvcPhotoProgressQ t, HsvcPhotoProgressQ opaqueStop, HsvcPhotoProgressQ transparentStop)
{
    if (t <= opaqueStop) {
        return 255;
    }
    if (t >= transparentStop) {
        return 0;
    }

    int span = transparentStop - opaqueStop;
    if (span <= 0) {
        return t <= transparentStop ? 255 : 0;
    }
    int alpha = (int)(((int64_t)(transparentStop - t) * 255 + (span / 2)) / span);
    if (alpha < 0) {
        return 0;
    }
    if (alpha > 255) {
        return 255;
    }
    return (uint8_t)alpha;
}

static int wave_x_at_t(HsvcPhotoProgressQ tLeft, HsvcPhotoProgressQ tRight, int width, HsvcPhotoProgressQ targetT)
{
    if (width <= 1) {
        return tLeft <= targetT ? width : 0;
    }

    int dt = tRight - tLeft;
    if (dt == 0) {
        return tLeft <= targetT ? width : 0;
    }

    int64_t frac = ((int64_t)(targetT - tLeft) << HSVC_PHOTO_PROGRESS_SHIFT) / dt;
    int x = (int)((frac * (width - 1) + (HSVC_PHOTO_PROGRESS_ONE / 2)) >> HSVC_PHOTO_PROGRESS_SHIFT);
    if (x < 0) {
        return 0;
    }
    if (x > width) {
        return width;
    }
    return x;
}

static int clamp_coord(int value, int minValue, int maxValue);

static bool wave_band_clip(const HsvcPhotoWaveAxis *axis, int width, int height, int y0, int bandH,
    HsvcPhotoProgressQ opaqueStop, HsvcPhotoProgressQ transparentStop, HCGERectangle *clip, uint8_t *alpha)
{
    int yc = y0 + bandH / 2;
    HsvcPhotoProgressQ tLeft = wave_axis_t(axis, 0, yc);
    HsvcPhotoProgressQ tRight = wave_axis_t(axis, width - 1, yc);

    if (tLeft == tRight) {
        *alpha = wave_mask_alpha(tLeft, opaqueStop, transparentStop);
        if (*alpha == 0) {
            return false;
        }
        *clip = (HCGERectangle){0, y0, width, bandH};
        return true;
    }

    if (tLeft >= transparentStop && tRight >= transparentStop) {
        return false;
    }
    if (tLeft <= opaqueStop && tRight <= opaqueStop) {
        *clip = (HCGERectangle){0, y0, width, bandH};
        *alpha = 255;
        return true;
    }

    if (tRight >= tLeft) {
        int xOpaque = wave_x_at_t(tLeft, tRight, width, opaqueStop);
        if (xOpaque > 0) {
            *clip = (HCGERectangle){0, y0, xOpaque, bandH};
            *alpha = 255;
            return true;
        }
        int xTrans = wave_x_at_t(tLeft, tRight, width, transparentStop);
        if (xTrans <= 0) {
            return false;
        }
        int sampleX = xTrans / 2;
        HsvcPhotoProgressQ tSample = wave_axis_t(axis, sampleX, yc);
        *alpha = wave_mask_alpha(tSample, opaqueStop, transparentStop);
        if (*alpha == 0) {
            return false;
        }
        *clip = (HCGERectangle){0, y0, xTrans, bandH};
        return true;
    }

    int xOpaque = wave_x_at_t(tLeft, tRight, width, opaqueStop);
    if (xOpaque < width) {
        int clipW = width - xOpaque;
        if (clipW <= 0) {
            return false;
        }
        *clip = (HCGERectangle){xOpaque, y0, clipW, bandH};
        *alpha = 255;
        return true;
    }
    int xTrans = wave_x_at_t(tLeft, tRight, width, transparentStop);
    if (xTrans >= width) {
        return false;
    }
    int clipW = width - xTrans;
    if (clipW <= 0) {
        return false;
    }
    int sampleX = xTrans + clipW / 2;
    if (sampleX >= width) {
        sampleX = width - 1;
    }
    HsvcPhotoProgressQ tSample = wave_axis_t(axis, sampleX, yc);
    *alpha = wave_mask_alpha(tSample, opaqueStop, transparentStop);
    if (*alpha == 0) {
        return false;
    }
    *clip = (HCGERectangle){xTrans, y0, clipW, bandH};
    return true;
}

static bool render_wave(hcge_context *ctx, const HsvcAvPhotoSurface *oldImage, const HsvcAvPhotoSurface *newImage,
    HsvcAvPhotoSurface *dst, HsvcPhotoEffectType effect, HsvcPhotoProgressQ progress)
{
    if (!effect_is_wave(effect)) {
        return false;
    }

    bool ok = ge_blit_full(ctx, oldImage, dst, 0, 0, 255, NULL);
    if (!ok || progress <= 0) {
        return ok;
    }

    HsvcPhotoWaveAxis axis;
    wave_axis_init(&axis, effect, dst->width, dst->height);

    HsvcPhotoProgressQ opaqueStop;
    HsvcPhotoProgressQ transparentStop;
    wave_stops(progress, &opaqueStop, &transparentStop);

    int bands = wave_horizontal_bands(dst->height);
    if (bands <= 0) {
        return ok;
    }
    int bandH = (dst->height + bands - 1) / bands;

    for (int i = 0; ok && i < bands; ++i) {
        int y0 = i * bandH;
        if (y0 >= dst->height) {
            break;
        }
        int h = bandH;
        if (y0 + h > dst->height) {
            h = dst->height - y0;
        }
        HCGERectangle clip;
        uint8_t alpha = 255;
        if (!wave_band_clip(&axis, dst->width, dst->height, y0, h, opaqueStop, transparentStop, &clip, &alpha)) {
            continue;
        }
        ok = ge_blit_full(ctx, newImage, dst, 0, 0, alpha, &clip);
    }
    return ok;
}

static bool wave_double_axis_init(HsvcPhotoWaveAxis *axis, HsvcPhotoEffectType effect, int w, int h,
    bool *centerOut)
{
    int maxX = w > 1 ? w - 1 : 1;
    int maxY = h > 1 ? h - 1 : 1;
    int ex = maxX;
    int ey = maxY;

    memset(axis, 0, sizeof(*axis));
    *centerOut = effect == HSVC_PHOTO_EFFECT_WAVE_DOUBLE_RIGHT_DOWN_OUT ||
        effect == HSVC_PHOTO_EFFECT_WAVE_DOUBLE_LEFT_DOWN_OUT;

    switch (effect) {
    case HSVC_PHOTO_EFFECT_WAVE_DOUBLE_RIGHT_DOWN_IN:
    case HSVC_PHOTO_EFFECT_WAVE_DOUBLE_RIGHT_DOWN_OUT:
        break;
    case HSVC_PHOTO_EFFECT_WAVE_DOUBLE_LEFT_DOWN_IN:
    case HSVC_PHOTO_EFFECT_WAVE_DOUBLE_LEFT_DOWN_OUT:
        axis->sx = maxX;
        ex = 0;
        break;
    default:
        return false;
    }

    axis->vx = ex - axis->sx;
    axis->vy = ey - axis->sy;
    axis->len2 = (int64_t)axis->vx * axis->vx + (int64_t)axis->vy * axis->vy;
    return axis->len2 > 0;
}

static bool wave_double_draw_clip(hcge_context *ctx, const HsvcAvPhotoSurface *newImage, HsvcAvPhotoSurface *dst,
    int x0, int x1, int y0, int bandH)
{
    x0 = clamp_coord(x0, 0, dst->width);
    x1 = clamp_coord(x1, 0, dst->width);
    if (x1 <= x0) {
        return true;
    }

    HCGERectangle clip = {x0, y0, x1 - x0, bandH};
    return ge_blit_full(ctx, newImage, dst, 0, 0, 255, &clip);
}

static bool wave_double_draw_range(hcge_context *ctx, const HsvcAvPhotoSurface *newImage, HsvcAvPhotoSurface *dst,
    const HsvcPhotoWaveAxis *axis, int y0, int bandH, HsvcPhotoProgressQ low, HsvcPhotoProgressQ high)
{
    int yc = y0 + bandH / 2;
    HsvcPhotoProgressQ tLeft = wave_axis_t(axis, 0, yc);
    HsvcPhotoProgressQ tRight = wave_axis_t(axis, dst->width - 1, yc);
    HsvcPhotoProgressQ tMin = tLeft < tRight ? tLeft : tRight;
    HsvcPhotoProgressQ tMax = tLeft > tRight ? tLeft : tRight;

    if (tMax < low || tMin > high) {
        return true;
    }
    if (tLeft == tRight) {
        return wave_double_draw_clip(ctx, newImage, dst, 0, dst->width, y0, bandH);
    }

    HsvcPhotoProgressQ clippedLow = low > tMin ? low : tMin;
    HsvcPhotoProgressQ clippedHigh = high < tMax ? high : tMax;
    int xLow = wave_x_at_t(tLeft, tRight, dst->width, clippedLow);
    int xHigh = wave_x_at_t(tLeft, tRight, dst->width, clippedHigh);

    if (tRight >= tLeft) {
        return wave_double_draw_clip(ctx, newImage, dst, xLow, xHigh, y0, bandH);
    }
    return wave_double_draw_clip(ctx, newImage, dst, xHigh, xLow, y0, bandH);
}

static bool render_wave_double(hcge_context *ctx, const HsvcAvPhotoSurface *oldImage,
    const HsvcAvPhotoSurface *newImage, HsvcAvPhotoSurface *dst, HsvcPhotoEffectType effect,
    HsvcPhotoProgressQ progress)
{
    bool centerOut = false;
    HsvcPhotoWaveAxis axis;
    if (!wave_double_axis_init(&axis, effect, dst->width, dst->height, &centerOut)) {
        return false;
    }

    bool ok = ge_blit_full(ctx, oldImage, dst, 0, 0, 255, NULL);
    if (!ok || progress <= 0) {
        return ok;
    }

    int bands = wave_curved_horizontal_bands(dst->height);
    if (bands <= 0) {
        return ok;
    }

    HsvcPhotoProgressQ halfProgress = progress >> 1;
    int bandH = (dst->height + bands - 1) / bands;
    for (int i = 0; ok && i < bands; ++i) {
        int y0 = i * bandH;
        if (y0 >= dst->height) {
            break;
        }
        int h = bandH;
        if (y0 + h > dst->height) {
            h = dst->height - y0;
        }

        if (centerOut) {
            ok = wave_double_draw_range(ctx, newImage, dst, &axis, y0, h,
                HSVC_PHOTO_PROGRESS_HALF - halfProgress, HSVC_PHOTO_PROGRESS_HALF + halfProgress);
        } else {
            ok = wave_double_draw_range(ctx, newImage, dst, &axis, y0, h, 0, halfProgress) &&
                wave_double_draw_range(ctx, newImage, dst, &axis, y0, h,
                    HSVC_PHOTO_PROGRESS_ONE - halfProgress, HSVC_PHOTO_PROGRESS_ONE);
        }
    }
    return ok;
}

typedef enum {
    HSVC_PHOTO_WAVE_ORIENT_RIGHT,
    HSVC_PHOTO_WAVE_ORIENT_LEFT,
    HSVC_PHOTO_WAVE_ORIENT_DOWN,
    HSVC_PHOTO_WAVE_ORIENT_UP,
} HsvcPhotoWaveOrient;

typedef enum {
    HSVC_PHOTO_WAVE_TRI_CORNER_TOP_LEFT,
    HSVC_PHOTO_WAVE_TRI_CORNER_TOP_RIGHT,
    HSVC_PHOTO_WAVE_TRI_CORNER_BOTTOM_LEFT,
    HSVC_PHOTO_WAVE_TRI_CORNER_BOTTOM_RIGHT,
} HsvcPhotoWaveTriCorner;

static int clamp_coord(int value, int minValue, int maxValue)
{
    if (value < minValue) {
        return minValue;
    }
    if (value > maxValue) {
        return maxValue;
    }
    return value;
}

static int wave_curved_amplitude(int span)
{
    return span / HSVC_PHOTO_WAVE_CURVED_AMP_DIV;
}

static int wave_sine_offset(int coord, int period, int amplitude)
{
    if (amplitude <= 0 || period <= 0) {
        return 0;
    }

    int angle = (int)(((int64_t)(coord % period) * 360) / period);
    return (int)(((int64_t)amplitude * (int64_t)trig_sin_q15(angle)) >> HSVC_PHOTO_TRIG_SHIFT);
}

static int wave_random_offset(int bandIndex, int amplitude)
{
    if (amplitude <= 0) {
        return 0;
    }

    unsigned int hash = (unsigned int)bandIndex * 1103515245u + 12345u;
    int range = amplitude * 2 + 1;
    return (int)(hash % (unsigned int)range) - amplitude;
}

static bool wave_curved_parse(HsvcPhotoEffectType effect, bool *useRandom, HsvcPhotoWaveOrient *orient)
{
    switch (effect) {
    case HSVC_PHOTO_EFFECT_WAVE_SINE_RIGHT:
        *useRandom = false;
        *orient = HSVC_PHOTO_WAVE_ORIENT_RIGHT;
        return true;
    case HSVC_PHOTO_EFFECT_WAVE_SINE_LEFT:
        *useRandom = false;
        *orient = HSVC_PHOTO_WAVE_ORIENT_LEFT;
        return true;
    case HSVC_PHOTO_EFFECT_WAVE_SINE_DOWN:
        *useRandom = false;
        *orient = HSVC_PHOTO_WAVE_ORIENT_DOWN;
        return true;
    case HSVC_PHOTO_EFFECT_WAVE_SINE_UP:
        *useRandom = false;
        *orient = HSVC_PHOTO_WAVE_ORIENT_UP;
        return true;
    case HSVC_PHOTO_EFFECT_WAVE_RANDOM_RIGHT:
        *useRandom = true;
        *orient = HSVC_PHOTO_WAVE_ORIENT_RIGHT;
        return true;
    case HSVC_PHOTO_EFFECT_WAVE_RANDOM_LEFT:
        *useRandom = true;
        *orient = HSVC_PHOTO_WAVE_ORIENT_LEFT;
        return true;
    case HSVC_PHOTO_EFFECT_WAVE_RANDOM_DOWN:
        *useRandom = true;
        *orient = HSVC_PHOTO_WAVE_ORIENT_DOWN;
        return true;
    case HSVC_PHOTO_EFFECT_WAVE_RANDOM_UP:
        *useRandom = true;
        *orient = HSVC_PHOTO_WAVE_ORIENT_UP;
        return true;
    default:
        return false;
    }
}

static bool wave_curved_horizontal_band(HsvcPhotoWaveOrient orient, int width, int y0, int bandH, int offset,
    HsvcPhotoProgressQ transparentStop, HCGERectangle *clip)
{
    if (orient == HSVC_PHOTO_WAVE_ORIENT_RIGHT) {
        int xEnd = clamp_coord(mul_progress(width, transparentStop) + offset, 0, width);
        if (xEnd <= 0) {
            return false;
        }
        *clip = (HCGERectangle){0, y0, xEnd, bandH};
        return true;
    }

    int xStart = clamp_coord(width - mul_progress(width, transparentStop) + offset, 0, width);
    if (xStart >= width) {
        return false;
    }
    *clip = (HCGERectangle){xStart, y0, width - xStart, bandH};
    return true;
}

static bool wave_curved_vertical_band(HsvcPhotoWaveOrient orient, int height, int x0, int bandW, int offset,
    HsvcPhotoProgressQ transparentStop, HCGERectangle *clip)
{
    if (orient == HSVC_PHOTO_WAVE_ORIENT_DOWN) {
        int yEnd = clamp_coord(mul_progress(height, transparentStop) + offset, 0, height);
        if (yEnd <= 0) {
            return false;
        }
        *clip = (HCGERectangle){x0, 0, bandW, yEnd};
        return true;
    }

    int yStart = clamp_coord(height - mul_progress(height, transparentStop) + offset, 0, height);
    if (yStart >= height) {
        return false;
    }
    *clip = (HCGERectangle){x0, yStart, bandW, height - yStart};
    return true;
}

static bool render_wave_curved(hcge_context *ctx, const HsvcAvPhotoSurface *oldImage, const HsvcAvPhotoSurface *newImage,
    HsvcAvPhotoSurface *dst, HsvcPhotoEffectType effect, HsvcPhotoProgressQ progress)
{
    bool useRandom = false;
    HsvcPhotoWaveOrient orient = HSVC_PHOTO_WAVE_ORIENT_RIGHT;
    if (!wave_curved_parse(effect, &useRandom, &orient)) {
        return false;
    }

    bool ok = ge_blit_full(ctx, oldImage, dst, 0, 0, 255, NULL);
    if (!ok || progress <= 0) {
        return ok;
    }

    HsvcPhotoProgressQ transparentStop;
    {
        HsvcPhotoProgressQ opaqueStop;
        wave_stops(progress, &opaqueStop, &transparentStop);
    }

    int bands = wave_curved_horizontal_bands(dst->height);
    bool horizontal = orient == HSVC_PHOTO_WAVE_ORIENT_RIGHT || orient == HSVC_PHOTO_WAVE_ORIENT_LEFT;
    if (horizontal) {
        if (bands > dst->height) {
            bands = dst->height;
        }
        if (bands <= 0) {
            return ok;
        }

        int bandH = (dst->height + bands - 1) / bands;
        int amplitude = wave_curved_amplitude(dst->width);
        int period = dst->height > 0 ? dst->height : 1;
        for (int i = 0; ok && i < bands; ++i) {
            int y0 = i * bandH;
            if (y0 >= dst->height) {
                break;
            }
            int h = bandH;
            if (y0 + h > dst->height) {
                h = dst->height - y0;
            }
            int yc = y0 + h / 2;
            int offset = useRandom ? wave_random_offset(i, amplitude) : wave_sine_offset(yc, period, amplitude);
            HCGERectangle clip;
            if (!wave_curved_horizontal_band(orient, dst->width, y0, h, offset, transparentStop, &clip)) {
                continue;
            }
            ok = ge_blit_full(ctx, newImage, dst, 0, 0, 255, &clip);
        }
        return ok;
    }

    bands = wave_curved_vertical_bands_for_width(dst->width, useRandom);
    if (bands <= 0) {
        return ok;
    }

    int bandW = (dst->width + bands - 1) / bands;
    int amplitude = wave_curved_amplitude(dst->height);
    int period = dst->width > 0 ? dst->width : 1;
    for (int i = 0; ok && i < bands; ++i) {
        int x0 = i * bandW;
        if (x0 >= dst->width) {
            break;
        }
        int w = bandW;
        if (x0 + w > dst->width) {
            w = dst->width - x0;
        }
        int xc = x0 + w / 2;
        int offset = useRandom ? wave_random_offset(i, amplitude) : wave_sine_offset(xc, period, amplitude);
        HCGERectangle clip;
        if (!wave_curved_vertical_band(orient, dst->height, x0, w, offset, transparentStop, &clip)) {
            continue;
        }
        ok = ge_blit_full(ctx, newImage, dst, 0, 0, 255, &clip);
    }
    return ok;
}

typedef struct {
    HsvcPhotoWaveOrient orient;
    HsvcPhotoWaveTriCorner corner;
    bool wedge;
} HsvcPhotoWaveTriParams;

static bool wave_tri_parse(HsvcPhotoEffectType effect, HsvcPhotoWaveTriParams *params)
{
    switch (effect) {
    case HSVC_PHOTO_EFFECT_WAVE_TRI_RIGHT:
        params->orient = HSVC_PHOTO_WAVE_ORIENT_RIGHT;
        params->corner = HSVC_PHOTO_WAVE_TRI_CORNER_TOP_LEFT;
        params->wedge = false;
        return true;
    case HSVC_PHOTO_EFFECT_WAVE_TRI_LEFT:
        params->orient = HSVC_PHOTO_WAVE_ORIENT_LEFT;
        params->corner = HSVC_PHOTO_WAVE_TRI_CORNER_TOP_RIGHT;
        params->wedge = false;
        return true;
    case HSVC_PHOTO_EFFECT_WAVE_TRI_DOWN:
        params->orient = HSVC_PHOTO_WAVE_ORIENT_DOWN;
        params->corner = HSVC_PHOTO_WAVE_TRI_CORNER_BOTTOM_LEFT;
        params->wedge = false;
        return true;
    case HSVC_PHOTO_EFFECT_WAVE_TRI_UP:
        params->orient = HSVC_PHOTO_WAVE_ORIENT_UP;
        params->corner = HSVC_PHOTO_WAVE_TRI_CORNER_BOTTOM_RIGHT;
        params->wedge = false;
        return true;
    case HSVC_PHOTO_EFFECT_WAVE_RIGHT_DOWN:
        params->orient = HSVC_PHOTO_WAVE_ORIENT_RIGHT;
        params->corner = HSVC_PHOTO_WAVE_TRI_CORNER_TOP_LEFT;
        params->wedge = true;
        return true;
    case HSVC_PHOTO_EFFECT_WAVE_LEFT_DOWN:
        params->orient = HSVC_PHOTO_WAVE_ORIENT_LEFT;
        params->corner = HSVC_PHOTO_WAVE_TRI_CORNER_TOP_RIGHT;
        params->wedge = true;
        return true;
    case HSVC_PHOTO_EFFECT_WAVE_RIGHT_UP:
        params->orient = HSVC_PHOTO_WAVE_ORIENT_DOWN;
        params->corner = HSVC_PHOTO_WAVE_TRI_CORNER_BOTTOM_LEFT;
        params->wedge = true;
        return true;
    case HSVC_PHOTO_EFFECT_WAVE_LEFT_UP:
        params->orient = HSVC_PHOTO_WAVE_ORIENT_UP;
        params->corner = HSVC_PHOTO_WAVE_TRI_CORNER_BOTTOM_RIGHT;
        params->wedge = true;
        return true;
    default:
        return false;
    }
}

static int wave_tri_move_slope_x(int yc, int height, int vtx, int depth)
{
    int half = height > 0 ? height / 2 : 1;

    if (yc <= half) {
        return vtx - depth + (int)(((int64_t)depth * yc) / half);
    }
    return vtx - depth + (int)(((int64_t)depth * (height - yc)) / half);
}

static int wave_tri_move_slope_y(int xc, int width, int vty, int depth)
{
    int half = width > 0 ? width / 2 : 1;

    if (xc <= half) {
        return vty - depth + (int)(((int64_t)depth * xc) / half);
    }
    return vty - depth + (int)(((int64_t)depth * (width - xc)) / half);
}

static int wave_tri_move_front_x_left(int yc, int height, int width, int vtx, int depth)
{
    int xFront = wave_tri_move_slope_x(yc, height, vtx, depth);
    return clamp_coord(xFront, 0, width);
}

static int wave_tri_move_front_x_right(int yc, int height, int width, int vtx, int depth)
{
    int half = height > 0 ? height / 2 : 1;
    int xFront;

    if (yc <= half) {
        xFront = vtx + depth - (int)(((int64_t)depth * yc) / half);
    } else {
        xFront = vtx + depth - (int)(((int64_t)depth * (height - yc)) / half);
    }
    return clamp_coord(xFront, 0, width);
}

static int wave_tri_move_front_y_top(int xc, int width, int height, int vty, int depth)
{
    int yFront = wave_tri_move_slope_y(xc, width, vty, depth);
    return clamp_coord(yFront, 0, height);
}

static int wave_tri_move_front_y_bottom(int xc, int width, int height, int vty, int depth)
{
    int half = width > 0 ? width / 2 : 1;
    int yFront;

    if (xc <= half) {
        yFront = vty + depth - (int)(((int64_t)depth * xc) / half);
    } else {
        yFront = vty + depth - (int)(((int64_t)depth * (width - xc)) / half);
    }
    return clamp_coord(yFront, 0, height);
}

static bool wave_tri_move_horizontal_band(HsvcPhotoWaveOrient orient, int width, int height, int y0, int bandH,
    HsvcPhotoProgressQ progress, HCGERectangle *clip)
{
    int yc = y0 + bandH / 2;
    int depth = width / 2;
    int travel = width + depth * 2;

    if (orient == HSVC_PHOTO_WAVE_ORIENT_RIGHT) {
        int vtx = mul_progress(travel, progress) - depth;
        int xEnd = wave_tri_move_front_x_left(yc, height, width, vtx, depth);
        if (xEnd <= 0) {
            return false;
        }
        *clip = (HCGERectangle){0, y0, xEnd, bandH};
        return true;
    }

    int vtx = width + depth - mul_progress(travel, progress);
    int xStart = wave_tri_move_front_x_right(yc, height, width, vtx, depth);
    if (xStart >= width) {
        return false;
    }
    *clip = (HCGERectangle){xStart, y0, width - xStart, bandH};
    return true;
}

static bool wave_tri_move_vertical_band(HsvcPhotoWaveOrient orient, int width, int height, int x0, int bandW,
    HsvcPhotoProgressQ progress, HCGERectangle *clip)
{
    int xc = x0 + bandW / 2;
    int depth = height / 2;
    int travel = height + depth * 2;

    if (orient == HSVC_PHOTO_WAVE_ORIENT_DOWN) {
        int vty = mul_progress(travel, progress) - depth;
        int yEnd = wave_tri_move_front_y_top(xc, width, height, vty, depth);
        if (yEnd <= 0) {
            return false;
        }
        *clip = (HCGERectangle){x0, 0, bandW, yEnd};
        return true;
    }

    int vty = height + depth - mul_progress(travel, progress);
    int yStart = wave_tri_move_front_y_bottom(xc, width, height, vty, depth);
    if (yStart >= height) {
        return false;
    }
    *clip = (HCGERectangle){x0, yStart, bandW, height - yStart};
    return true;
}

static int wave_tri_wedge_threshold(int width, int height, HsvcPhotoProgressQ progress)
{
    int area = width > 0 && height > 0 ? width * height : 1;
    return mul_progress(area * 2, progress);
}

static bool wave_tri_wedge_band(HsvcPhotoWaveTriCorner corner, int width, int height, int y0, int bandH,
    HsvcPhotoProgressQ progress, HCGERectangle *clip)
{
    int yc = y0 + bandH / 2;
    int denom = height > 0 ? height : 1;
    int threshold = wave_tri_wedge_threshold(width, height, progress);
    int yFromTop = yc;
    int yFromBottom = height - yc;

    if (corner == HSVC_PHOTO_WAVE_TRI_CORNER_TOP_LEFT ||
        corner == HSVC_PHOTO_WAVE_TRI_CORNER_BOTTOM_LEFT) {
        int yDist = corner == HSVC_PHOTO_WAVE_TRI_CORNER_TOP_LEFT ? yFromTop : yFromBottom;
        int xEnd = (int)(((int64_t)threshold - (int64_t)yDist * width) / denom);
        xEnd = clamp_coord(xEnd, 0, width);
        if (xEnd <= 0) {
            return false;
        }
        *clip = (HCGERectangle){0, y0, xEnd, bandH};
        return true;
    }

    int yDist = corner == HSVC_PHOTO_WAVE_TRI_CORNER_TOP_RIGHT ? yFromTop : yFromBottom;
    int xStart = (int)(((int64_t)width * height + (int64_t)yDist * width - (int64_t)threshold) / denom);
    xStart = clamp_coord(xStart, 0, width);
    if (xStart >= width) {
        return false;
    }
    *clip = (HCGERectangle){xStart, y0, width - xStart, bandH};
    return true;
}

static bool render_wave_tri(hcge_context *ctx, const HsvcAvPhotoSurface *oldImage, const HsvcAvPhotoSurface *newImage,
    HsvcAvPhotoSurface *dst, HsvcPhotoEffectType effect, HsvcPhotoProgressQ progress)
{
    HsvcPhotoWaveTriParams params = {HSVC_PHOTO_WAVE_ORIENT_RIGHT, HSVC_PHOTO_WAVE_TRI_CORNER_TOP_LEFT, false};
    if (!wave_tri_parse(effect, &params)) {
        return false;
    }

    bool ok = ge_blit_full(ctx, oldImage, dst, 0, 0, 255, NULL);
    if (!ok || progress <= 0) {
        return ok;
    }

    bool horizontal = params.wedge || params.orient == HSVC_PHOTO_WAVE_ORIENT_RIGHT ||
        params.orient == HSVC_PHOTO_WAVE_ORIENT_LEFT;
    if (horizontal) {
        int bands = wave_curved_horizontal_bands(dst->height);
        if (bands <= 0) {
            return ok;
        }

        int bandH = (dst->height + bands - 1) / bands;
        for (int i = 0; ok && i < bands; ++i) {
            int y0 = i * bandH;
            if (y0 >= dst->height) {
                break;
            }
            int h = bandH;
            if (y0 + h > dst->height) {
                h = dst->height - y0;
            }
            HCGERectangle clip;
            bool hasClip = params.wedge ?
                wave_tri_wedge_band(params.corner, dst->width, dst->height, y0, h, progress, &clip) :
                wave_tri_move_horizontal_band(params.orient, dst->width, dst->height, y0, h, progress, &clip);
            if (!hasClip) {
                continue;
            }
            ok = ge_blit_full(ctx, newImage, dst, 0, 0, 255, &clip);
        }
        return ok;
    }

    int bands = wave_curved_vertical_bands_for_width(dst->width, false);
    if (bands <= 0) {
        return ok;
    }

    int bandW = (dst->width + bands - 1) / bands;
    for (int i = 0; ok && i < bands; ++i) {
        int x0 = i * bandW;
        if (x0 >= dst->width) {
            break;
        }
        int w = bandW;
        if (x0 + w > dst->width) {
            w = dst->width - x0;
        }
        HCGERectangle clip;
        bool hasClip = wave_tri_move_vertical_band(params.orient, dst->width, dst->height, x0, w, progress, &clip);
        if (!hasClip) {
            continue;
        }
        ok = ge_blit_full(ctx, newImage, dst, 0, 0, 255, &clip);
    }
    return ok;
}

static int64_t wave_diamond_full_threshold(int width, int height)
{
    int centerX = width / 2;
    int centerY = height / 2;
    int left = centerX;
    int right = width - centerX;
    int top = centerY;
    int bottom = height - centerY;
    int maxX = left > right ? left : right;
    int maxY = top > bottom ? top : bottom;

    return (int64_t)maxX * height + (int64_t)maxY * width;
}

static bool wave_diamond_band(int width, int height, int y0, int bandH, int64_t threshold,
    HCGERectangle *clip)
{
    int centerX = width / 2;
    int centerY = height / 2;
    int yc = y0 + bandH / 2;
    int yDist = yc > centerY ? yc - centerY : centerY - yc;
    int64_t xBudget = threshold - (int64_t)yDist * width;

    if (xBudget < 0) {
        return false;
    }

    int xRadius = height > 0 ? (int)(xBudget / height) : 0;
    int xStart = clamp_coord(centerX - xRadius, 0, width);
    int xEnd = clamp_coord(centerX + xRadius, 0, width);
    if (xEnd <= xStart) {
        return false;
    }

    *clip = (HCGERectangle){xStart, y0, xEnd - xStart, bandH};
    return true;
}

static bool render_wave_diamond_center_out(hcge_context *ctx, const HsvcAvPhotoSurface *oldImage,
    const HsvcAvPhotoSurface *newImage, HsvcAvPhotoSurface *dst, HsvcPhotoProgressQ progress)
{
    bool ok = ge_blit_full(ctx, oldImage, dst, 0, 0, 255, NULL);
    if (!ok || progress <= 0) {
        return ok;
    }
    if (progress >= HSVC_PHOTO_PROGRESS_ONE) {
        return ge_blit_full(ctx, newImage, dst, 0, 0, 255, NULL);
    }

    int bands = wave_curved_horizontal_bands(dst->height);
    if (bands <= 0) {
        return ok;
    }

    int64_t full = wave_diamond_full_threshold(dst->width, dst->height);
    int64_t threshold = ((int64_t)progress * full + (HSVC_PHOTO_PROGRESS_ONE / 2)) >> HSVC_PHOTO_PROGRESS_SHIFT;
    int bandH = (dst->height + bands - 1) / bands;
    for (int i = 0; ok && i < bands; ++i) {
        int y0 = i * bandH;
        if (y0 >= dst->height) {
            break;
        }
        int h = bandH;
        if (y0 + h > dst->height) {
            h = dst->height - y0;
        }
        HCGERectangle clip;
        if (!wave_diamond_band(dst->width, dst->height, y0, h, threshold, &clip)) {
            continue;
        }
        ok = ge_blit_full(ctx, newImage, dst, 0, 0, 255, &clip);
    }
    return ok;
}

static bool render_wave_diamond_edges_in(hcge_context *ctx, const HsvcAvPhotoSurface *oldImage,
    const HsvcAvPhotoSurface *newImage, HsvcAvPhotoSurface *dst, HsvcPhotoProgressQ progress)
{
    bool ok = ge_blit_full(ctx, oldImage, dst, 0, 0, 255, NULL);
    if (!ok || progress <= 0) {
        return ok;
    }
    if (progress >= HSVC_PHOTO_PROGRESS_ONE) {
        return ge_blit_full(ctx, newImage, dst, 0, 0, 255, NULL);
    }

    int bands = wave_curved_horizontal_bands(dst->height);
    if (bands <= 0) {
        return ok;
    }

    int64_t full = wave_diamond_full_threshold(dst->width, dst->height);
    int64_t threshold = ((int64_t)(HSVC_PHOTO_PROGRESS_ONE - progress) * full +
        (HSVC_PHOTO_PROGRESS_ONE / 2)) >> HSVC_PHOTO_PROGRESS_SHIFT;
    int bandH = (dst->height + bands - 1) / bands;
    for (int i = 0; ok && i < bands; ++i) {
        int y0 = i * bandH;
        if (y0 >= dst->height) {
            break;
        }
        int h = bandH;
        if (y0 + h > dst->height) {
            h = dst->height - y0;
        }

        HCGERectangle center;
        bool hasCenter = wave_diamond_band(dst->width, dst->height, y0, h, threshold, &center);
        if (!hasCenter) {
            HCGERectangle fullBand = {0, y0, dst->width, h};
            ok = ge_blit_full(ctx, newImage, dst, 0, 0, 255, &fullBand);
            continue;
        }

        if (center.x > 0) {
            HCGERectangle left = {0, y0, center.x, h};
            ok = ge_blit_full(ctx, newImage, dst, 0, 0, 255, &left);
        }
        if (ok && center.x + center.w < dst->width) {
            HCGERectangle right = {center.x + center.w, y0, dst->width - center.x - center.w, h};
            ok = ge_blit_full(ctx, newImage, dst, 0, 0, 255, &right);
        }
    }
    return ok;
}

static bool render_wave_diamond(hcge_context *ctx, const HsvcAvPhotoSurface *oldImage,
    const HsvcAvPhotoSurface *newImage, HsvcAvPhotoSurface *dst, HsvcPhotoEffectType effect,
    HsvcPhotoProgressQ progress)
{
    if (effect == HSVC_PHOTO_EFFECT_WAVE_DIAMOND_CENTER_OUT) {
        return render_wave_diamond_center_out(ctx, oldImage, newImage, dst, progress);
    }
    if (effect == HSVC_PHOTO_EFFECT_WAVE_DIAMOND_EDGES_IN) {
        return render_wave_diamond_edges_in(ctx, oldImage, newImage, dst, progress);
    }
    return false;
}

static HCGERectangle make_brush_clip(const HsvcAvPhotoSurface *dst, HsvcPhotoEffectType effect,
    HsvcPhotoProgressQ progress)
{
    int w = mul_progress(dst->width, progress);
    int h = mul_progress(dst->height, progress);
    switch (effect) {
    case HSVC_PHOTO_EFFECT_BRUSH_TOP_TO_BOTTOM:
        return (HCGERectangle){0, 0, dst->width, h};
    case HSVC_PHOTO_EFFECT_BRUSH_RIGHT_TO_LEFT:
        return (HCGERectangle){dst->width - w, 0, w, dst->height};
    case HSVC_PHOTO_EFFECT_BRUSH_BOTTOM_TO_TOP:
        return (HCGERectangle){0, dst->height - h, dst->width, h};
    case HSVC_PHOTO_EFFECT_BRUSH:
    default:
        return (HCGERectangle){0, 0, w, dst->height};
    }
}

static HCGERectangle make_box_clip(const HsvcAvPhotoSurface *dst, HsvcPhotoEffectType effect,
    HsvcPhotoProgressQ progress)
{
    int w = mul_progress(dst->width, progress);
    int h = mul_progress(dst->height, progress);
    switch (effect) {
    case HSVC_PHOTO_EFFECT_BOX_TOP_RIGHT:
        return (HCGERectangle){dst->width - w, 0, w, h};
    case HSVC_PHOTO_EFFECT_BOX_BOTTOM_RIGHT:
        return (HCGERectangle){dst->width - w, dst->height - h, w, h};
    case HSVC_PHOTO_EFFECT_BOX_BOTTOM_LEFT:
        return (HCGERectangle){0, dst->height - h, w, h};
    case HSVC_PHOTO_EFFECT_BOX_TOP_CENTER:
        return (HCGERectangle){(dst->width - w) / 2, 0, w, h};
    case HSVC_PHOTO_EFFECT_BOX_RIGHT_CENTER:
        return (HCGERectangle){dst->width - w, (dst->height - h) / 2, w, h};
    case HSVC_PHOTO_EFFECT_BOX_BOTTOM_CENTER:
        return (HCGERectangle){(dst->width - w) / 2, dst->height - h, w, h};
    case HSVC_PHOTO_EFFECT_BOX_LEFT_CENTER:
        return (HCGERectangle){0, (dst->height - h) / 2, w, h};
    case HSVC_PHOTO_EFFECT_BOX_TOP_LEFT:
    default:
        return (HCGERectangle){0, 0, w, h};
    }
}

static bool render_four_box(hcge_context *ctx, const HsvcAvPhotoSurface *oldImage, const HsvcAvPhotoSurface *newImage,
    HsvcAvPhotoSurface *dst, HsvcPhotoEffectType effect, HsvcPhotoProgressQ progress)
{
    bool ok = ge_blit_full(ctx, oldImage, dst, 0, 0, 255, NULL);
    int w = mul_progress_half(dst->width, progress);
    int h = mul_progress_half(dst->height, progress);
    int insetX = 0;
    int insetY = 0;
    if (effect == HSVC_PHOTO_EFFECT_FOUR_BOX_CORNERS_OUT) {
        insetX = ((dst->width / 2) - w) / 2;
        insetY = ((dst->height / 2) - h) / 2;
    }
    HCGERectangle clips[4] = {
        {insetX, insetY, w, h},
        {dst->width - w - insetX, insetY, w, h},
        {insetX, dst->height - h - insetY, w, h},
        {dst->width - w - insetX, dst->height - h - insetY, w, h},
    };
    for (int i = 0; ok && i < 4; ++i) {
        ok = ge_blit_full(ctx, newImage, dst, 0, 0, 255, &clips[i]);
    }
    return ok;
}

static HCGERectangle make_rect_center_out_clip(const HsvcAvPhotoSurface *dst, HsvcPhotoProgressQ progress)
{
    int w = mul_progress(dst->width, progress);
    int h = mul_progress(dst->height, progress);
    return (HCGERectangle){(dst->width - w) / 2, (dst->height - h) / 2, w, h};
}

static bool render_rect_edges_in(hcge_context *ctx, const HsvcAvPhotoSurface *oldImage,
    const HsvcAvPhotoSurface *newImage, HsvcAvPhotoSurface *dst, HsvcPhotoProgressQ progress)
{
    bool ok = ge_blit_full(ctx, oldImage, dst, 0, 0, 255, NULL);
    int edgeW = mul_progress_half(dst->width, progress);
    int edgeH = mul_progress_half(dst->height, progress);
    int centerH = dst->height - edgeH * 2;
    if (centerH < 0) {
        centerH = 0;
    }

    HCGERectangle clips[4] = {
        {0, 0, dst->width, edgeH},
        {0, dst->height - edgeH, dst->width, edgeH},
        {0, edgeH, edgeW, centerH},
        {dst->width - edgeW, edgeH, edgeW, centerH},
    };
    for (int i = 0; ok && i < 4; ++i) {
        ok = ge_blit_full(ctx, newImage, dst, 0, 0, 255, &clips[i]);
    }
    return ok;
}

static bool render_rect_window(hcge_context *ctx, const HsvcAvPhotoSurface *oldImage,
    const HsvcAvPhotoSurface *newImage, HsvcAvPhotoSurface *dst, HsvcPhotoEffectType effect,
    HsvcPhotoProgressQ progress)
{
    if (effect == HSVC_PHOTO_EFFECT_RECT_EDGES_IN) {
        return render_rect_edges_in(ctx, oldImage, newImage, dst, progress);
    }

    bool ok = ge_blit_full(ctx, oldImage, dst, 0, 0, 255, NULL);
    (void)effect;
    HCGERectangle clip = make_rect_center_out_clip(dst, progress);
    return ok && ge_blit_full(ctx, newImage, dst, 0, 0, 255, &clip);
}

static bool blit_clip_if_visible(hcge_context *ctx, const HsvcAvPhotoSurface *newImage, HsvcAvPhotoSurface *dst,
    HCGERectangle clip)
{
    if (clip.w <= 0 || clip.h <= 0) {
        return true;
    }
    return ge_blit_full(ctx, newImage, dst, 0, 0, 255, &clip);
}

static bool render_split(hcge_context *ctx, const HsvcAvPhotoSurface *oldImage, const HsvcAvPhotoSurface *newImage,
    HsvcAvPhotoSurface *dst, HsvcPhotoEffectType effect, HsvcPhotoProgressQ progress)
{
    bool ok = ge_blit_full(ctx, oldImage, dst, 0, 0, 255, NULL);
    if (!ok || progress <= 0) {
        return ok;
    }

    switch (effect) {
    case HSVC_PHOTO_EFFECT_SPLIT_VERTICAL_IN: {
        int leftTarget = dst->width / 2;
        int rightTarget = dst->width - leftTarget;
        int leftW = mul_progress(leftTarget, progress);
        int rightW = mul_progress(rightTarget, progress);
        ok = blit_clip_if_visible(ctx, newImage, dst, (HCGERectangle){0, 0, leftW, dst->height}) &&
            blit_clip_if_visible(ctx, newImage, dst, (HCGERectangle){dst->width - rightW, 0, rightW, dst->height});
        break;
    }
    case HSVC_PHOTO_EFFECT_SPLIT_VERTICAL_OUT: {
        int centerX = dst->width / 2;
        int leftW = mul_progress(centerX, progress);
        int rightW = mul_progress(dst->width - centerX, progress);
        ok = blit_clip_if_visible(ctx, newImage, dst, (HCGERectangle){centerX - leftW, 0, leftW, dst->height}) &&
            blit_clip_if_visible(ctx, newImage, dst, (HCGERectangle){centerX, 0, rightW, dst->height});
        break;
    }
    case HSVC_PHOTO_EFFECT_SPLIT_HORIZONTAL_IN: {
        int topTarget = dst->height / 2;
        int bottomTarget = dst->height - topTarget;
        int topH = mul_progress(topTarget, progress);
        int bottomH = mul_progress(bottomTarget, progress);
        ok = blit_clip_if_visible(ctx, newImage, dst, (HCGERectangle){0, 0, dst->width, topH}) &&
            blit_clip_if_visible(ctx, newImage, dst, (HCGERectangle){0, dst->height - bottomH, dst->width, bottomH});
        break;
    }
    case HSVC_PHOTO_EFFECT_SPLIT_HORIZONTAL_OUT: {
        int centerY = dst->height / 2;
        int topH = mul_progress(centerY, progress);
        int bottomH = mul_progress(dst->height - centerY, progress);
        ok = blit_clip_if_visible(ctx, newImage, dst, (HCGERectangle){0, centerY - topH, dst->width, topH}) &&
            blit_clip_if_visible(ctx, newImage, dst, (HCGERectangle){0, centerY, dst->width, bottomH});
        break;
    }
    default:
        ok = false;
        break;
    }

    return ok;
}

static bool zoom_push_is_axis(HsvcPhotoEffectType effect)
{
    return effect >= HSVC_PHOTO_EFFECT_ZOOM_PUSH_AXIS_LEFT_TO_RIGHT &&
        effect <= HSVC_PHOTO_EFFECT_ZOOM_PUSH_AXIS_BOTTOM_TO_TOP;
}

static void zoom_push_layout(HsvcPhotoEffectType effect, int width, int height, HsvcPhotoProgressQ progress,
    HCGERectangle *oldRect, HCGERectangle *newRect, bool *drawOld, bool *drawNew)
{
    int oldW;
    int oldH;
    int newW;
    int newH;

    if (zoom_push_is_axis(effect)) {
        switch (effect) {
        case HSVC_PHOTO_EFFECT_ZOOM_PUSH_AXIS_LEFT_TO_RIGHT:
        case HSVC_PHOTO_EFFECT_ZOOM_PUSH_AXIS_RIGHT_TO_LEFT:
            oldW = mul_progress(width, HSVC_PHOTO_PROGRESS_ONE - progress);
            oldH = height;
            newW = mul_progress(width, progress);
            newH = height;
            break;
        case HSVC_PHOTO_EFFECT_ZOOM_PUSH_AXIS_TOP_TO_BOTTOM:
        case HSVC_PHOTO_EFFECT_ZOOM_PUSH_AXIS_BOTTOM_TO_TOP:
        default:
            oldW = width;
            oldH = mul_progress(height, HSVC_PHOTO_PROGRESS_ONE - progress);
            newW = width;
            newH = mul_progress(height, progress);
            break;
        }
    } else {
        oldW = mul_progress(width, HSVC_PHOTO_PROGRESS_ONE - progress);
        oldH = mul_progress(height, HSVC_PHOTO_PROGRESS_ONE - progress);
        newW = mul_progress(width, progress);
        newH = mul_progress(height, progress);
    }
    int oldX = 0;
    int oldY = 0;
    int newX = 0;
    int newY = 0;

    *drawOld = oldW > 0 && oldH > 0;
    *drawNew = newW > 0 && newH > 0;

    switch (effect) {
    case HSVC_PHOTO_EFFECT_ZOOM_PUSH_AXIS_LEFT_TO_RIGHT:
    case HSVC_PHOTO_EFFECT_ZOOM_PUSH_LEFT_TO_RIGHT:
        newX = 0;
        newY = zoom_push_is_axis(effect) ? 0 : (height - newH) / 2;
        oldX = width - oldW;
        oldY = zoom_push_is_axis(effect) ? 0 : (height - oldH) / 2;
        break;
    case HSVC_PHOTO_EFFECT_ZOOM_PUSH_AXIS_RIGHT_TO_LEFT:
    case HSVC_PHOTO_EFFECT_ZOOM_PUSH_RIGHT_TO_LEFT:
        newX = width - newW;
        newY = zoom_push_is_axis(effect) ? 0 : (height - newH) / 2;
        oldX = 0;
        oldY = zoom_push_is_axis(effect) ? 0 : (height - oldH) / 2;
        break;
    case HSVC_PHOTO_EFFECT_ZOOM_PUSH_AXIS_TOP_TO_BOTTOM:
    case HSVC_PHOTO_EFFECT_ZOOM_PUSH_TOP_TO_BOTTOM:
        newX = zoom_push_is_axis(effect) ? 0 : (width - newW) / 2;
        newY = 0;
        oldX = zoom_push_is_axis(effect) ? 0 : (width - oldW) / 2;
        oldY = height - oldH;
        break;
    case HSVC_PHOTO_EFFECT_ZOOM_PUSH_AXIS_BOTTOM_TO_TOP:
    case HSVC_PHOTO_EFFECT_ZOOM_PUSH_BOTTOM_TO_TOP:
        newX = zoom_push_is_axis(effect) ? 0 : (width - newW) / 2;
        newY = height - newH;
        oldX = zoom_push_is_axis(effect) ? 0 : (width - oldW) / 2;
        oldY = 0;
        break;
    case HSVC_PHOTO_EFFECT_ZOOM_PUSH_TOP_LEFT_TO_BOTTOM_RIGHT:
        newX = 0;
        newY = 0;
        oldX = width - oldW;
        oldY = height - oldH;
        break;
    case HSVC_PHOTO_EFFECT_ZOOM_PUSH_TOP_RIGHT_TO_BOTTOM_LEFT:
        newX = width - newW;
        newY = 0;
        oldX = 0;
        oldY = height - oldH;
        break;
    case HSVC_PHOTO_EFFECT_ZOOM_PUSH_BOTTOM_LEFT_TO_TOP_RIGHT:
        newX = 0;
        newY = height - newH;
        oldX = width - oldW;
        oldY = 0;
        break;
    case HSVC_PHOTO_EFFECT_ZOOM_PUSH_BOTTOM_RIGHT_TO_TOP_LEFT:
    default:
        newX = width - newW;
        newY = height - newH;
        oldX = 0;
        oldY = 0;
        break;
    }

    *oldRect = (HCGERectangle){oldX, oldY, oldW, oldH};
    *newRect = (HCGERectangle){newX, newY, newW, newH};
}

static bool render_zoom_push(hcge_context *ctx, const HsvcAvPhotoSurface *oldImage, const HsvcAvPhotoSurface *newImage,
    HsvcAvPhotoSurface *dst, HsvcPhotoEffectType effect, HsvcPhotoProgressQ progress)
{
    HCGERectangle oldRect;
    HCGERectangle newRect;
    bool drawOld;
    bool drawNew;

    zoom_push_layout(effect, dst->width, dst->height, progress, &oldRect, &newRect, &drawOld, &drawNew);

    bool ok = ge_fill_black(ctx, dst);
    if (drawOld) {
        ok = ok && ge_stretch_full(ctx, oldImage, dst, &oldRect, 255, NULL);
    }
    if (drawNew) {
        ok = ok && ge_stretch_full(ctx, newImage, dst, &newRect, 255, NULL);
    }
    return ok;
}

static bool render_push(hcge_context *ctx, const HsvcAvPhotoSurface *oldImage, const HsvcAvPhotoSurface *newImage,
    HsvcAvPhotoSurface *dst, HsvcPhotoEffectType effect, HsvcPhotoProgressQ progress)
{
    int oldX = 0;
    int oldY = 0;
    int newX = 0;
    int newY = 0;
    switch (effect) {
    case HSVC_PHOTO_EFFECT_PUSH_FROM_LEFT:
        oldX = mul_progress(dst->width, progress);
        newX = mul_progress_neg_remainder(dst->width, progress);
        break;
    case HSVC_PHOTO_EFFECT_PUSH_FROM_RIGHT:
        oldX = -mul_progress(dst->width, progress);
        newX = mul_progress(dst->width, HSVC_PHOTO_PROGRESS_ONE - progress);
        break;
    case HSVC_PHOTO_EFFECT_PUSH_FROM_TOP:
        oldY = mul_progress(dst->height, progress);
        newY = mul_progress_neg_remainder(dst->height, progress);
        break;
    case HSVC_PHOTO_EFFECT_PUSH_FROM_BOTTOM:
    default:
        oldY = -mul_progress(dst->height, progress);
        newY = mul_progress(dst->height, HSVC_PHOTO_PROGRESS_ONE - progress);
        break;
    }
    return ge_fill_black(ctx, dst) && ge_blit_full(ctx, oldImage, dst, oldX, oldY, 255, NULL) &&
        ge_blit_full(ctx, newImage, dst, newX, newY, 255, NULL);
}

static bool render_insert(hcge_context *ctx, const HsvcAvPhotoSurface *oldImage, const HsvcAvPhotoSurface *newImage,
    HsvcAvPhotoSurface *dst, HsvcPhotoEffectType effect, HsvcPhotoProgressQ progress)
{
    bool ok = ge_blit_full(ctx, oldImage, dst, 0, 0, 255, NULL);
    if (!ok || progress <= 0) {
        return ok;
    }
    if (effect == HSVC_PHOTO_EFFECT_INSERT_SPIN_CLOCKWISE ||
        effect == HSVC_PHOTO_EFFECT_INSERT_SPIN_COUNTERCLOCKWISE) {
        int angleDeg = (int)(((int64_t)progress * 360 + (HSVC_PHOTO_PROGRESS_ONE / 2)) >> HSVC_PHOTO_PROGRESS_SHIFT);
        if (effect == HSVC_PHOTO_EFFECT_INSERT_SPIN_CLOCKWISE) {
            angleDeg = -angleDeg;
        }
        return ge_matrix_blit_full(ctx, newImage, dst, progress, angleDeg, dst->width / 2, dst->height / 2, 255);
    }

    int w = mul_progress(dst->width, progress);
    int h = mul_progress(dst->height, progress);
    int x = 0;
    int y = 0;
    switch (effect) {
    case HSVC_PHOTO_EFFECT_INSERT_TOP_LEFT:
        break;
    case HSVC_PHOTO_EFFECT_INSERT_TOP_RIGHT:
        x = dst->width - w;
        break;
    case HSVC_PHOTO_EFFECT_INSERT_BOTTOM_LEFT:
        y = dst->height - h;
        break;
    case HSVC_PHOTO_EFFECT_INSERT_BOTTOM_RIGHT:
        x = dst->width - w;
        y = dst->height - h;
        break;
    case HSVC_PHOTO_EFFECT_INSERT_CENTER:
    default:
        x = (dst->width - w) / 2;
        y = (dst->height - h) / 2;
        break;
    }
    HCGERectangle drect = {x, y, w, h};
    return ge_stretch_full(ctx, newImage, dst, &drect, 255, NULL);
}

static bool render_old_spin_scale_out(hcge_context *ctx, const HsvcAvPhotoSurface *oldImage,
    const HsvcAvPhotoSurface *newImage, HsvcAvPhotoSurface *dst, HsvcPhotoEffectType effect,
    HsvcPhotoProgressQ progress)
{
    if (progress <= 0) {
        return ge_blit_full(ctx, oldImage, dst, 0, 0, 255, NULL);
    }
    if (progress >= HSVC_PHOTO_PROGRESS_ONE) {
        return ge_blit_full(ctx, newImage, dst, 0, 0, 255, NULL);
    }

    bool ok = ge_blit_full(ctx, newImage, dst, 0, 0, 255, NULL);
    if (!ok) {
        return ok;
    }

    HsvcPhotoProgressQ scale = HSVC_PHOTO_PROGRESS_ONE - progress;
    int angleDeg = (int)(((int64_t)progress * 360 + (HSVC_PHOTO_PROGRESS_ONE / 2)) >> HSVC_PHOTO_PROGRESS_SHIFT);
    if (effect == HSVC_PHOTO_EFFECT_OLD_SPIN_SCALE_OUT_COUNTERCLOCKWISE) {
        angleDeg = -angleDeg;
    }
    return ge_matrix_blit_full(ctx, oldImage, dst, scale, angleDeg, dst->width / 2, dst->height / 2, 255);
}

static int rochade_curve_from_half(int half, int coord)
{
    int ac = coord < 0 ? -coord : coord;
    if (half <= 0 || ac >= half) {
        return 0;
    }
    int64_t diff = (int64_t)half * half - (int64_t)ac * ac;
    return (i32_sqrt((int)diff) * HSVC_PHOTO_ROCHADE_CURVE) / half;
}

static HsvcPhotoProgressQ rochade_scale_q(bool usePlusCurve, int curve, int span)
{
    int delta = usePlusCurve ? (HSVC_PHOTO_ROCHADE_CURVE + curve) : (HSVC_PHOTO_ROCHADE_CURVE - curve);
    int64_t sub = ((int64_t)delta * 2) << HSVC_PHOTO_PROGRESS_SHIFT;
    HsvcPhotoProgressQ scale = (HsvcPhotoProgressQ)(HSVC_PHOTO_PROGRESS_ONE - sub / span);
    return clamp_scale_q(scale);
}

static bool render_rochade(hcge_context *ctx, const HsvcAvPhotoSurface *oldImage, const HsvcAvPhotoSurface *newImage,
    HsvcAvPhotoSurface *dst, HsvcPhotoEffectType effect, HsvcPhotoProgressQ progress)
{
    bool horizontal = effect == HSVC_PHOTO_EFFECT_ROCHADE_RIGHT || effect == HSVC_PHOTO_EFFECT_ROCHADE_LEFT;
    bool positive = effect == HSVC_PHOTO_EFFECT_ROCHADE_RIGHT || effect == HSVC_PHOTO_EFFECT_ROCHADE_DOWN;
    HsvcPhotoProgressQ stateQ = progress > HSVC_PHOTO_PROGRESS_HALF ? progress - HSVC_PHOTO_PROGRESS_ONE : progress;
    int x = horizontal ? mul_progress(dst->width, stateQ) : 0;
    int y = horizontal ? 0 : mul_progress(dst->height, stateQ);
    int w2 = dst->width / 2;
    int h2 = dst->height / 2;
    int curveX = horizontal ? x : rochade_curve_from_half(h2, y);
    int curveY = horizontal ? rochade_curve_from_half(w2, x) : y;
    bool firstHalf = progress < HSVC_PHOTO_PROGRESS_HALF;

    HsvcPhotoProgressQ ff;
    HsvcPhotoProgressQ ft;
    if (horizontal) {
        ff = rochade_scale_q(!firstHalf, curveY, dst->height);
        ft = rochade_scale_q(firstHalf, curveY, dst->height);
    } else {
        ff = rochade_scale_q(!firstHalf, curveX, dst->width);
        ft = rochade_scale_q(firstHalf, curveX, dst->width);
    }

    bool ok = ge_fill_black(ctx, dst);
    const HsvcAvPhotoSurface *first = firstHalf ? newImage : oldImage;
    const HsvcAvPhotoSurface *second = firstHalf ? oldImage : newImage;
    HsvcPhotoProgressQ firstScale = firstHalf ? ft : ff;
    HsvcPhotoProgressQ secondScale = firstHalf ? ff : ft;
    int firstX;
    int firstY;
    int secondX;
    int secondY;
    if (horizontal) {
        firstX = mul_progress(w2, HSVC_PHOTO_PROGRESS_ONE - firstScale) + (positive ? -x : x);
        firstY = HSVC_PHOTO_ROCHADE_CURVE + curveY;
        secondX = mul_progress(w2, HSVC_PHOTO_PROGRESS_ONE - secondScale) + (positive ? x : -x);
        secondY = HSVC_PHOTO_ROCHADE_CURVE - curveY;
    } else {
        firstX = HSVC_PHOTO_ROCHADE_CURVE + curveX;
        firstY = mul_progress(h2, HSVC_PHOTO_PROGRESS_ONE - firstScale) + (positive ? -y : y);
        secondX = HSVC_PHOTO_ROCHADE_CURVE - curveX;
        secondY = mul_progress(h2, HSVC_PHOTO_PROGRESS_ONE - secondScale) + (positive ? y : -y);
    }
    HCGERectangle firstRect = {firstX, firstY, mul_progress(dst->width, firstScale),
        mul_progress(dst->height, firstScale)};
    HCGERectangle secondRect = {secondX, secondY, mul_progress(dst->width, secondScale),
        mul_progress(dst->height, secondScale)};
    ok = ok && ge_stretch_full(ctx, first, dst, &firstRect, 255, NULL);
    ok = ok && ge_stretch_full(ctx, second, dst, &secondRect, 255, NULL);
    return ok;
}

static int pivot_rotate_angle_from_progress(HsvcPhotoProgressQ progress, bool clockwise, bool rotateIn)
{
    HsvcPhotoProgressQ angleProgress = rotateIn ? progress - HSVC_PHOTO_PROGRESS_ONE : progress;
    int angle = (int)(((int64_t)angleProgress * 90 + (HSVC_PHOTO_PROGRESS_ONE / 2)) >>
        HSVC_PHOTO_PROGRESS_SHIFT);
    return clockwise ? angle : -angle;
}

static bool pivot_rotate_parse_single(HsvcPhotoEffectType effect, bool *rotateIn, bool *leftPivot, bool *clockwise)
{
    *rotateIn = false;
    *leftPivot = true;
    *clockwise = true;

    switch (effect) {
    case HSVC_PHOTO_EFFECT_OLD_ROTATE_OUT_BOTTOM_LEFT_CW:
        return true;
    case HSVC_PHOTO_EFFECT_OLD_ROTATE_OUT_BOTTOM_LEFT_CCW:
        *clockwise = false;
        return true;
    case HSVC_PHOTO_EFFECT_OLD_ROTATE_OUT_BOTTOM_RIGHT_CW:
        *leftPivot = false;
        return true;
    case HSVC_PHOTO_EFFECT_OLD_ROTATE_OUT_BOTTOM_RIGHT_CCW:
        *leftPivot = false;
        *clockwise = false;
        return true;
    case HSVC_PHOTO_EFFECT_NEW_ROTATE_IN_BOTTOM_LEFT_CW:
        *rotateIn = true;
        return true;
    case HSVC_PHOTO_EFFECT_NEW_ROTATE_IN_BOTTOM_LEFT_CCW:
        *rotateIn = true;
        *clockwise = false;
        return true;
    case HSVC_PHOTO_EFFECT_NEW_ROTATE_IN_BOTTOM_RIGHT_CW:
        *rotateIn = true;
        *leftPivot = false;
        return true;
    case HSVC_PHOTO_EFFECT_NEW_ROTATE_IN_BOTTOM_RIGHT_CCW:
        *rotateIn = true;
        *leftPivot = false;
        *clockwise = false;
        return true;
    default:
        return false;
    }
}

static bool render_pivot_rotate_single(hcge_context *ctx, const HsvcAvPhotoSurface *oldImage,
    const HsvcAvPhotoSurface *newImage, HsvcAvPhotoSurface *dst, HsvcPhotoEffectType effect,
    HsvcPhotoProgressQ progress)
{
    bool rotateIn;
    bool leftPivot;
    bool clockwise;
    if (!pivot_rotate_parse_single(effect, &rotateIn, &leftPivot, &clockwise)) {
        return false;
    }

    const HsvcAvPhotoSurface *background = rotateIn ? oldImage : newImage;
    const HsvcAvPhotoSurface *rotating = rotateIn ? newImage : oldImage;
    if (!rotateIn && progress <= 0) {
        return ge_blit_full(ctx, oldImage, dst, 0, 0, 255, NULL);
    }

    bool ok = ge_blit_full(ctx, background, dst, 0, 0, 255, NULL);
    if (!ok) {
        return false;
    }

    HCGERectangle srcRect = {0, 0, rotating->width, rotating->height};
    int pivotX = leftPivot ? 0 : dst->width - 1;
    int pivotY = dst->height - 1;
    int angle = pivot_rotate_angle_from_progress(progress, clockwise, rotateIn);
    return ge_matrix_blit_pivot(ctx, rotating, dst, &srcRect, angle, pivotX, pivotY, pivotX, pivotY, 255);
}

static bool render_pivot_rotate_split_out(hcge_context *ctx, const HsvcAvPhotoSurface *oldImage,
    const HsvcAvPhotoSurface *newImage, HsvcAvPhotoSurface *dst, HsvcPhotoEffectType effect,
    HsvcPhotoProgressQ progress)
{
    bool leftClockwise;
    bool rightClockwise;
    switch (effect) {
    case HSVC_PHOTO_EFFECT_OLD_SPLIT_ROTATE_OUT_BOTTOM_CW_CCW:
        leftClockwise = true;
        rightClockwise = false;
        break;
    case HSVC_PHOTO_EFFECT_OLD_SPLIT_ROTATE_OUT_BOTTOM_CCW_CW:
        leftClockwise = false;
        rightClockwise = true;
        break;
    default:
        return false;
    }

    if (progress <= 0) {
        return ge_blit_full(ctx, oldImage, dst, 0, 0, 255, NULL);
    }

    bool ok = ge_blit_full(ctx, newImage, dst, 0, 0, 255, NULL);
    if (!ok) {
        return false;
    }

    int leftW = oldImage->width / 2;
    int rightW = oldImage->width - leftW;
    HCGERectangle leftRect = {0, 0, leftW, oldImage->height};
    HCGERectangle rightRect = {leftW, 0, rightW, oldImage->height};
    int leftAngle = pivot_rotate_angle_from_progress(progress, leftClockwise, false);
    int rightAngle = pivot_rotate_angle_from_progress(progress, rightClockwise, false);
    ok = ge_matrix_blit_pivot(ctx, oldImage, dst, &leftRect, leftAngle, 0, oldImage->height - 1,
        0, dst->height - 1, 255);
    ok = ok && ge_matrix_blit_pivot(ctx, oldImage, dst, &rightRect, rightAngle, rightW - 1,
        oldImage->height - 1, dst->width - 1, dst->height - 1, 255);
    return ok;
}

static bool render_pivot_rotate_quad_piece(hcge_context *ctx, const HsvcAvPhotoSurface *image,
    HsvcAvPhotoSurface *dst, int x, int y, int w, int h, bool clockwise, bool rightPivot, bool bottomPivot,
    bool rotateIn, HsvcPhotoProgressQ progress)
{
    HCGERectangle rect = {x, y, w, h};
    int angle = pivot_rotate_angle_from_progress(progress, clockwise, rotateIn);
    int srcPivotX = rightPivot ? w - 1 : 0;
    int srcPivotY = bottomPivot ? h - 1 : 0;
    int dstPivotX = rightPivot ? x + w - 1 : x;
    int dstPivotY = bottomPivot ? y + h - 1 : y;
    return ge_matrix_blit_pivot(ctx, image, dst, &rect, angle, srcPivotX, srcPivotY, dstPivotX, dstPivotY, 255);
}

static bool render_pivot_rotate_split4_out_pieces(hcge_context *ctx, const HsvcAvPhotoSurface *image,
    HsvcAvPhotoSurface *dst, bool rotateIn, HsvcPhotoProgressQ progress)
{
    int leftW = image->width / 2;
    int rightW = image->width - leftW;
    int topH = image->height / 2;
    int bottomH = image->height - topH;
    bool ok = render_pivot_rotate_quad_piece(ctx, image, dst, 0, 0, leftW, topH, true, false, false,
        rotateIn, progress);
    ok = ok && render_pivot_rotate_quad_piece(ctx, image, dst, leftW, 0, rightW, topH, false, true, false, rotateIn,
        progress);
    ok = ok && render_pivot_rotate_quad_piece(ctx, image, dst, 0, topH, leftW, bottomH, false, false, true,
        rotateIn, progress);
    ok = ok && render_pivot_rotate_quad_piece(ctx, image, dst, leftW, topH, rightW, bottomH, true, true, true,
        rotateIn, progress);
    return ok;
}

static bool render_pivot_rotate_split4_in_pieces(hcge_context *ctx, const HsvcAvPhotoSurface *image,
    HsvcAvPhotoSurface *dst, HsvcPhotoProgressQ progress)
{
    int leftW = image->width / 2;
    int rightW = image->width - leftW;
    int topH = image->height / 2;
    int bottomH = image->height - topH;
    bool ok = render_pivot_rotate_quad_piece(ctx, image, dst, 0, 0, leftW, topH, false, false, false, true,
        progress);
    ok = ok && render_pivot_rotate_quad_piece(ctx, image, dst, leftW, 0, rightW, topH, true, true, false, true,
        progress);
    ok = ok && render_pivot_rotate_quad_piece(ctx, image, dst, 0, topH, leftW, bottomH, true, false, true, true,
        progress);
    ok = ok && render_pivot_rotate_quad_piece(ctx, image, dst, leftW, topH, rightW, bottomH, false, true, true, true,
        progress);
    return ok;
}

static bool render_pivot_rotate_split4_out(hcge_context *ctx, const HsvcAvPhotoSurface *oldImage,
    const HsvcAvPhotoSurface *newImage, HsvcAvPhotoSurface *dst, HsvcPhotoEffectType effect,
    HsvcPhotoProgressQ progress)
{
    if (effect != HSVC_PHOTO_EFFECT_OLD_SPLIT_4_ROTATE_OUT_BOTTOM_CCW_CW) {
        return false;
    }

    if (progress <= 0) {
        return ge_blit_full(ctx, oldImage, dst, 0, 0, 255, NULL);
    }

    bool ok = ge_blit_full(ctx, newImage, dst, 0, 0, 255, NULL);
    if (!ok) {
        return false;
    }

    return render_pivot_rotate_split4_out_pieces(ctx, oldImage, dst, false, progress);
}

static bool render_pivot_rotate_split4_in(hcge_context *ctx, const HsvcAvPhotoSurface *oldImage,
    const HsvcAvPhotoSurface *newImage, HsvcAvPhotoSurface *dst, HsvcPhotoEffectType effect,
    HsvcPhotoProgressQ progress)
{
    if (effect != HSVC_PHOTO_EFFECT_NEW_SPLIT_4_ROTATE_IN_BOTTOM_CCW_CW) {
        return false;
    }

    if (progress <= 0) {
        return ge_blit_full(ctx, oldImage, dst, 0, 0, 255, NULL);
    }

    if (progress >= HSVC_PHOTO_PROGRESS_ONE) {
        return ge_blit_full(ctx, newImage, dst, 0, 0, 255, NULL);
    }

    bool ok = ge_blit_full(ctx, oldImage, dst, 0, 0, 255, NULL);
    if (!ok) {
        return false;
    }

    return render_pivot_rotate_split4_in_pieces(ctx, newImage, dst, progress);
}

static int ease_in_out_progress(HsvcPhotoProgressQ progress)
{
    int64_t t = progress;
    return (int)((t * t * (3 * (int64_t)HSVC_PHOTO_PROGRESS_ONE - 2 * t) +
        ((int64_t)HSVC_PHOTO_PROGRESS_ONE * HSVC_PHOTO_PROGRESS_ONE / 2)) /
        ((int64_t)HSVC_PHOTO_PROGRESS_ONE * HSVC_PHOTO_PROGRESS_ONE));
}

static uint8_t fade_alpha_from_visible_width(int visibleW, int fullW)
{
    if (fullW <= 0 || visibleW <= 0) {
        return 0;
    }
    int alpha = 96 + (visibleW * 159 + fullW / 2) / fullW;
    if (alpha > 255) {
        alpha = 255;
    }
    return (uint8_t)alpha;
}

static bool render_2_5d_flip_card(hcge_context *ctx, const HsvcAvPhotoSurface *oldImage,
    const HsvcAvPhotoSurface *newImage, HsvcAvPhotoSurface *dst, HsvcPhotoProgressQ progress)
{
    bool ok = ge_fill_black(ctx, dst);
    HCGERectangle full = {0, 0, dst->width, dst->height};
    int t = ease_in_out_progress(progress);
    bool firstHalf = t < HSVC_PHOTO_PROGRESS_HALF;
    int halfT = firstHalf ? t * 2 : (t - HSVC_PHOTO_PROGRESS_HALF) * 2;
    const HsvcAvPhotoSurface *image = firstHalf ? oldImage : newImage;

    int minW = dst->width / 12;
    if (minW < 2) {
        minW = 2;
    }
    int widthQ = firstHalf ? HSVC_PHOTO_PROGRESS_ONE - halfT : halfT;
    int cardW = minW + mul_progress(dst->width - minW, widthQ);
    int x = (dst->width - cardW) / 2;
    int shearMag = mul_progress(dst->height / 8, firstHalf ? halfT : HSVC_PHOTO_PROGRESS_ONE - halfT);
    int shearTop = firstHalf ? shearMag : -shearMag;
    int shearBottom = -shearTop;
    int shade = mul_progress(96, firstHalf ? halfT : HSVC_PHOTO_PROGRESS_ONE - halfT);
    uint8_t alpha = fade_alpha_from_visible_width(cardW, dst->width);

    ok = ok && ge_affine_blit_to_quad(ctx, image, dst, &full, x, 0, cardW, dst->height, shearTop, shearBottom,
        alpha, NULL);
    if (ok && shade > 0) {
        HCGERectangle shadeRect = {x, 0, cardW, dst->height};
        ok = ge_fill_color_rect(ctx, dst, &shadeRect, (HCGEColor){255, 0, 0, 0}, (uint8_t)shade);
    }
    return ok;
}

static bool render_2_5d_page_curl(hcge_context *ctx, const HsvcAvPhotoSurface *oldImage,
    const HsvcAvPhotoSurface *newImage, HsvcAvPhotoSurface *dst, HsvcPhotoProgressQ progress)
{
    bool ok = ge_blit_full(ctx, oldImage, dst, 0, 0, 255, NULL);
    int reveal = mul_progress(dst->width, progress);
    if (reveal <= 0) {
        return ok;
    }

    HCGERectangle flatClip = {0, 0, reveal, dst->height};
    ok = ok && ge_blit_full(ctx, newImage, dst, 0, 0, 255, &flatClip);

    int bandW = (dst->width + HSVC_PHOTO_2_5D_PAGE_BANDS - 1) / HSVC_PHOTO_2_5D_PAGE_BANDS;
    if (bandW < 1) {
        bandW = 1;
    }
    HCGERectangle clip = {0, 0, dst->width, dst->height};
    int curlWidth = dst->width / 5;
    if (curlWidth < bandW * 2) {
        curlWidth = bandW * 2;
    }
    int xStart = reveal - curlWidth;
    if (xStart < 0) {
        xStart = 0;
    }

    for (int x = xStart; ok && x < reveal; x += bandW) {
        int w = bandW;
        if (x + w > reveal) {
            w = reveal - x;
        }
        if (w <= 0) {
            continue;
        }

        int dist = reveal - (x + w / 2);
        int localQ = dist >= curlWidth ? HSVC_PHOTO_PROGRESS_ONE :
            (int)(((int64_t)dist * HSVC_PHOTO_PROGRESS_ONE) / curlWidth);
        int curlQ = HSVC_PHOTO_PROGRESS_ONE - localQ;
        int lift = mul_progress(dst->height / 18, curlQ);
        int shear = mul_progress(dst->height / 12, curlQ);
        int dx = mul_progress(dst->width / 32, curlQ);
        HCGERectangle srcRect = {x, 0, w, dst->height};
        ok = ge_affine_blit_to_quad(ctx, newImage, dst, &srcRect, x + dx, -lift / 2, w, dst->height + lift,
            -shear, shear, 255, &clip);
    }
    return ok;
}

static bool render_2_5d_door_open(hcge_context *ctx, const HsvcAvPhotoSurface *oldImage,
    const HsvcAvPhotoSurface *newImage, HsvcAvPhotoSurface *dst, HsvcPhotoProgressQ progress)
{
    bool ok = ge_blit_full(ctx, newImage, dst, 0, 0, 255, NULL);
    int leftW = dst->width / 2;
    int rightW = dst->width - leftW;
    int t = ease_in_out_progress(progress);
    int minW = dst->width / 24;
    if (minW < 1) {
        minW = 1;
    }
    int panelW = leftW - mul_progress(leftW - minW, t);
    int shear = mul_progress(dst->height / 12, t);
    uint8_t alpha = 255;
    HCGERectangle left = {0, 0, leftW, dst->height};
    HCGERectangle right = {leftW, 0, rightW, dst->height};

    ok = ok && ge_affine_blit_to_quad(ctx, oldImage, dst, &left, 0, 0, panelW, dst->height, -shear, shear,
        alpha, NULL);
    ok = ok && ge_affine_blit_to_quad(ctx, oldImage, dst, &right, dst->width - panelW, 0, panelW, dst->height,
        shear, -shear, alpha, NULL);
    return ok;
}

static bool render_2_5d_gallery_stack(hcge_context *ctx, const HsvcAvPhotoSurface *oldImage,
    const HsvcAvPhotoSurface *newImage, HsvcAvPhotoSurface *dst, HsvcPhotoProgressQ progress)
{
    bool ok = ge_fill_black(ctx, dst);
    int t = ease_in_out_progress(progress);
    int oldScaleQ = HSVC_PHOTO_PROGRESS_ONE - mul_progress((HSVC_PHOTO_PROGRESS_ONE * 5) / 12, t);
    int newScaleQ = HSVC_PHOTO_PROGRESS_ONE - mul_progress(HSVC_PHOTO_PROGRESS_ONE / 6,
        HSVC_PHOTO_PROGRESS_ONE - t);
    int oldW = mul_progress(dst->width, oldScaleQ);
    int oldH = mul_progress(dst->height, oldScaleQ);
    int newW = mul_progress(dst->width, newScaleQ);
    int newH = mul_progress(dst->height, newScaleQ);
    int oldX = (dst->width - oldW) / 2 - mul_progress(dst->width / 6, t);
    int oldY = (dst->height - oldH) / 2 + mul_progress(dst->height / 10, t);
    int newX = (dst->width - newW) / 2 + mul_progress(dst->width / 10, HSVC_PHOTO_PROGRESS_ONE - t);
    int newY = (dst->height - newH) / 2 - mul_progress(dst->height / 18, HSVC_PHOTO_PROGRESS_ONE - t);
    uint8_t oldAlpha = progress_alpha_q(HSVC_PHOTO_PROGRESS_ONE - t);
    uint8_t newAlpha = progress_alpha_q(HSVC_PHOTO_PROGRESS_HALF + t / 2);
    HCGERectangle oldRect = {oldX, oldY, oldW, oldH};
    HCGERectangle newRect = {newX, newY, newW, newH};

    ok = ok && ge_stretch_full(ctx, newImage, dst, &newRect, newAlpha, NULL);
    ok = ok && ge_stretch_full(ctx, oldImage, dst, &oldRect, oldAlpha, NULL);
    return ok;
}

static bool render_2_5d_cube_turn(hcge_context *ctx, const HsvcAvPhotoSurface *oldImage,
    const HsvcAvPhotoSurface *newImage, HsvcAvPhotoSurface *dst, HsvcPhotoProgressQ progress)
{
    int depth = dst->width / 7;
    int depthByHeight = dst->height / 6;
    if (depth > depthByHeight) {
        depth = depthByHeight;
    }
    if (depth < 12) {
        depth = 12;
    }

    int margin = depth / 3;
    if (margin < 6) {
        margin = 6;
    }
    int frontW = dst->width - depth - margin * 2;
    int frontH = dst->height - depth - margin * 2;
    if (frontW <= 1 || frontH <= 1) {
        return render_2_5d_flip_card(ctx, oldImage, newImage, dst, progress);
    }

    int frontX = (dst->width - frontW - depth) / 2;
    int frontY = (dst->height - frontH + depth) / 2;
    int t = ease_in_out_progress(progress);
    int hingeX = frontX + frontW;
    HCGERectangle full = {0, 0, dst->width, dst->height};
    bool ok = ge_fill_black(ctx, dst);

    ok = ok && ge_affine_blit_to_parallelogram(ctx, newImage, dst, &full, frontX + depth, frontY - depth,
        frontX + frontW + depth, frontY - depth, frontX, frontY, 210, NULL);
    ok = ok && ge_affine_blit_to_parallelogram(ctx, newImage, dst, &full, hingeX, frontY,
        hingeX + depth, frontY - depth, hingeX, frontY + frontH, 190, NULL);
    ok = ok && ge_affine_blit_to_parallelogram(ctx, oldImage, dst, &full, frontX, frontY, hingeX, frontY,
        frontX, frontY + frontH, 255, NULL);
    ok = ok && ge_affine_blit_to_parallelogram(ctx, newImage, dst, &full, frontX, frontY, hingeX, frontY,
        frontX, frontY + frontH, progress_alpha_q(t), NULL);
    return ok;
}

static int photo_effect_context_init(HsvcAvPhotoEffectContext *ctx)
{
    if (!ctx) {
        return -EINVAL;
    }
    memset(ctx, 0, sizeof(*ctx));
    hcge_context *ge = NULL;
    if (hcge_open(&ge) != 0 || !ge) {
        return -EIO;
    }
    ctx->ge = ge;
    return 0;
}

int hsvc_av_photo_effect_context_init(HsvcAvPhotoEffectContext *ctx)
{
    int ret;

    photo_ge_lock();
    ret = photo_effect_context_init(ctx);
    photo_ge_unlock();
    return ret;
}

static void photo_effect_context_deinit(HsvcAvPhotoEffectContext *ctx)
{
    if (!ctx) {
        return;
    }
    if (!ctx->ge) {
        return;
    }
    hcge_engine_sync((hcge_context *)ctx->ge);
    hcge_close((hcge_context *)ctx->ge);
    ctx->ge = NULL;
}

void hsvc_av_photo_effect_context_deinit(HsvcAvPhotoEffectContext *ctx)
{
    photo_ge_lock();
    photo_effect_context_deinit(ctx);
    photo_ge_unlock();
}

static int photo_effect_render_with_context(HsvcAvPhotoEffectContext *effectCtx, const HsvcAvPhotoSurface *oldImage,
    const HsvcAvPhotoSurface *newImage, HsvcAvPhotoSurface *dst, HsvcPhotoEffectType effect, float progress)
{
    if (!valid_surface(newImage) || !valid_surface(dst)) {
        return -EINVAL;
    }
    if (newImage->width != dst->width || newImage->height != dst->height) {
        return -EINVAL;
    }

    bool hasOld = valid_surface(oldImage) && oldImage->width == dst->width && oldImage->height == dst->height;
    HsvcPhotoProgressQ progressQ = progress_from_float(progress);

    if (!effectCtx || !effectCtx->ge) {
        return -EIO;
    }
    hcge_context *ctx = (hcge_context *)effectCtx->ge;
    if (!effectCtx->cacheManagedByCaller) {
        surface_cache_clean(newImage);
        if (hasOld) {
            surface_cache_clean(oldImage);
        }
        surface_cache_clean(dst);
    }

    bool ok = true;
    if (!hasOld || effect == HSVC_PHOTO_EFFECT_NULL ||
        (progressQ >= HSVC_PHOTO_PROGRESS_ONE && effect != HSVC_PHOTO_EFFECT_2_5D_CUBE_TURN)) {
        ok = ge_copy_new(ctx, newImage, dst);
        goto done;
    }

    switch (effect) {
    case HSVC_PHOTO_EFFECT_FADE:
        ok = ge_blit_full(ctx, oldImage, dst, 0, 0, 255, NULL) &&
            ge_blit_full(ctx, newImage, dst, 0, 0, progress_alpha_q(progressQ), NULL);
        break;
    case HSVC_PHOTO_EFFECT_SLIDE: {
        int oldOffset = mul_progress_neg_remainder(dst->width, progressQ);
        int newOffset = mul_progress(dst->width, HSVC_PHOTO_PROGRESS_ONE - progressQ);
        ok = ge_fill_black(ctx, dst) && ge_blit_full(ctx, oldImage, dst, oldOffset, 0, 255, NULL) &&
            ge_blit_full(ctx, newImage, dst, newOffset, 0, 255, NULL);
        break;
    }
    case HSVC_PHOTO_EFFECT_SLIDE2: {
        int oldOffset = mul_progress_neg_remainder(dst->height, progressQ);
        int newOffset = mul_progress(dst->height, HSVC_PHOTO_PROGRESS_ONE - progressQ);
        ok = ge_fill_black(ctx, dst) && ge_blit_full(ctx, oldImage, dst, 0, oldOffset, 255, NULL) &&
            ge_blit_full(ctx, newImage, dst, 0, newOffset, 255, NULL);
        break;
    }
    case HSVC_PHOTO_EFFECT_SHUTTERS: {
        ok = ge_blit_full(ctx, oldImage, dst, 0, 0, 255, NULL);
        const int strips = 12;
        int stripW = (dst->width + strips - 1) / strips;
        int reveal = mul_progress(dst->height, progressQ);
        for (int i = 0; ok && i < strips; ++i) {
            int x = i * stripW;
            int w = stripW;
            if (x >= dst->width) {
                break;
            }
            if (x + w > dst->width) {
                w = dst->width - x;
            }
            int y = (i & 1) ? dst->height - reveal : 0;
            HCGERectangle clip = {x, y, w, reveal};
            ok = ge_blit_full(ctx, newImage, dst, 0, 0, 255, &clip);
        }
        break;
    }
    case HSVC_PHOTO_EFFECT_BRUSH:
    case HSVC_PHOTO_EFFECT_BRUSH_TOP_TO_BOTTOM:
    case HSVC_PHOTO_EFFECT_BRUSH_RIGHT_TO_LEFT:
    case HSVC_PHOTO_EFFECT_BRUSH_BOTTOM_TO_TOP: {
        ok = ge_blit_full(ctx, oldImage, dst, 0, 0, 255, NULL);
        HCGERectangle clip = make_brush_clip(dst, effect, progressQ);
        ok = ok && ge_blit_full(ctx, newImage, dst, 0, 0, 255, &clip);
        break;
    }
    case HSVC_PHOTO_EFFECT_BOX_TOP_LEFT:
    case HSVC_PHOTO_EFFECT_BOX_TOP_RIGHT:
    case HSVC_PHOTO_EFFECT_BOX_BOTTOM_RIGHT:
    case HSVC_PHOTO_EFFECT_BOX_BOTTOM_LEFT:
    case HSVC_PHOTO_EFFECT_BOX_TOP_CENTER:
    case HSVC_PHOTO_EFFECT_BOX_RIGHT_CENTER:
    case HSVC_PHOTO_EFFECT_BOX_BOTTOM_CENTER:
    case HSVC_PHOTO_EFFECT_BOX_LEFT_CENTER: {
        ok = ge_blit_full(ctx, oldImage, dst, 0, 0, 255, NULL);
        HCGERectangle clip = make_box_clip(dst, effect, progressQ);
        ok = ok && ge_blit_full(ctx, newImage, dst, 0, 0, 255, &clip);
        break;
    }
    case HSVC_PHOTO_EFFECT_FOUR_BOX_CORNERS_IN:
    case HSVC_PHOTO_EFFECT_FOUR_BOX_CORNERS_OUT:
        ok = render_four_box(ctx, oldImage, newImage, dst, effect, progressQ);
        break;
    case HSVC_PHOTO_EFFECT_RECT_CENTER_OUT:
    case HSVC_PHOTO_EFFECT_RECT_EDGES_IN:
        ok = render_rect_window(ctx, oldImage, newImage, dst, effect, progressQ);
        break;
    case HSVC_PHOTO_EFFECT_SPLIT_VERTICAL_IN:
    case HSVC_PHOTO_EFFECT_SPLIT_VERTICAL_OUT:
    case HSVC_PHOTO_EFFECT_SPLIT_HORIZONTAL_IN:
    case HSVC_PHOTO_EFFECT_SPLIT_HORIZONTAL_OUT:
        ok = render_split(ctx, oldImage, newImage, dst, effect, progressQ);
        break;
    case HSVC_PHOTO_EFFECT_PUSH_FROM_LEFT:
    case HSVC_PHOTO_EFFECT_PUSH_FROM_RIGHT:
    case HSVC_PHOTO_EFFECT_PUSH_FROM_TOP:
    case HSVC_PHOTO_EFFECT_PUSH_FROM_BOTTOM:
        ok = render_push(ctx, oldImage, newImage, dst, effect, progressQ);
        break;
    case HSVC_PHOTO_EFFECT_INSERT_SPIN_CLOCKWISE:
    case HSVC_PHOTO_EFFECT_INSERT_SPIN_COUNTERCLOCKWISE:
    case HSVC_PHOTO_EFFECT_INSERT_CENTER:
    case HSVC_PHOTO_EFFECT_INSERT_TOP_LEFT:
    case HSVC_PHOTO_EFFECT_INSERT_TOP_RIGHT:
    case HSVC_PHOTO_EFFECT_INSERT_BOTTOM_LEFT:
    case HSVC_PHOTO_EFFECT_INSERT_BOTTOM_RIGHT:
        ok = render_insert(ctx, oldImage, newImage, dst, effect, progressQ);
        break;
    case HSVC_PHOTO_EFFECT_OLD_SPIN_SCALE_OUT_CLOCKWISE:
    case HSVC_PHOTO_EFFECT_OLD_SPIN_SCALE_OUT_COUNTERCLOCKWISE:
        ok = render_old_spin_scale_out(ctx, oldImage, newImage, dst, effect, progressQ);
        break;
    case HSVC_PHOTO_EFFECT_ROCHADE_RIGHT:
    case HSVC_PHOTO_EFFECT_ROCHADE_LEFT:
    case HSVC_PHOTO_EFFECT_ROCHADE_UP:
    case HSVC_PHOTO_EFFECT_ROCHADE_DOWN:
        ok = render_rochade(ctx, oldImage, newImage, dst, effect, progressQ);
        break;
    case HSVC_PHOTO_EFFECT_OLD_ROTATE_OUT_BOTTOM_LEFT_CW:
    case HSVC_PHOTO_EFFECT_OLD_ROTATE_OUT_BOTTOM_LEFT_CCW:
    case HSVC_PHOTO_EFFECT_OLD_ROTATE_OUT_BOTTOM_RIGHT_CW:
    case HSVC_PHOTO_EFFECT_OLD_ROTATE_OUT_BOTTOM_RIGHT_CCW:
    case HSVC_PHOTO_EFFECT_NEW_ROTATE_IN_BOTTOM_LEFT_CW:
    case HSVC_PHOTO_EFFECT_NEW_ROTATE_IN_BOTTOM_LEFT_CCW:
    case HSVC_PHOTO_EFFECT_NEW_ROTATE_IN_BOTTOM_RIGHT_CW:
    case HSVC_PHOTO_EFFECT_NEW_ROTATE_IN_BOTTOM_RIGHT_CCW:
        ok = render_pivot_rotate_single(ctx, oldImage, newImage, dst, effect, progressQ);
        break;
    case HSVC_PHOTO_EFFECT_OLD_SPLIT_ROTATE_OUT_BOTTOM_CW_CCW:
    case HSVC_PHOTO_EFFECT_OLD_SPLIT_ROTATE_OUT_BOTTOM_CCW_CW:
        ok = render_pivot_rotate_split_out(ctx, oldImage, newImage, dst, effect, progressQ);
        break;
    case HSVC_PHOTO_EFFECT_OLD_SPLIT_4_ROTATE_OUT_BOTTOM_CCW_CW:
        ok = render_pivot_rotate_split4_out(ctx, oldImage, newImage, dst, effect, progressQ);
        break;
    case HSVC_PHOTO_EFFECT_NEW_SPLIT_4_ROTATE_IN_BOTTOM_CCW_CW:
        ok = render_pivot_rotate_split4_in(ctx, oldImage, newImage, dst, effect, progressQ);
        break;
    case HSVC_PHOTO_EFFECT_WAVE_DOWN:
    case HSVC_PHOTO_EFFECT_WAVE_UP:
    case HSVC_PHOTO_EFFECT_WAVE_LEFT:
    case HSVC_PHOTO_EFFECT_WAVE_RIGHT:
        ok = render_wave(ctx, oldImage, newImage, dst, effect, progressQ);
        break;
    case HSVC_PHOTO_EFFECT_WAVE_DOUBLE_RIGHT_DOWN_IN:
    case HSVC_PHOTO_EFFECT_WAVE_DOUBLE_LEFT_DOWN_IN:
    case HSVC_PHOTO_EFFECT_WAVE_DOUBLE_RIGHT_DOWN_OUT:
    case HSVC_PHOTO_EFFECT_WAVE_DOUBLE_LEFT_DOWN_OUT:
        ok = render_wave_double(ctx, oldImage, newImage, dst, effect, progressQ);
        break;
    case HSVC_PHOTO_EFFECT_WAVE_SINE_RIGHT:
    case HSVC_PHOTO_EFFECT_WAVE_SINE_LEFT:
    case HSVC_PHOTO_EFFECT_WAVE_SINE_DOWN:
    case HSVC_PHOTO_EFFECT_WAVE_SINE_UP:
    case HSVC_PHOTO_EFFECT_WAVE_RANDOM_RIGHT:
    case HSVC_PHOTO_EFFECT_WAVE_RANDOM_LEFT:
    case HSVC_PHOTO_EFFECT_WAVE_RANDOM_DOWN:
    case HSVC_PHOTO_EFFECT_WAVE_RANDOM_UP:
        ok = render_wave_curved(ctx, oldImage, newImage, dst, effect, progressQ);
        break;
    case HSVC_PHOTO_EFFECT_WAVE_TRI_RIGHT:
    case HSVC_PHOTO_EFFECT_WAVE_TRI_LEFT:
    case HSVC_PHOTO_EFFECT_WAVE_TRI_DOWN:
    case HSVC_PHOTO_EFFECT_WAVE_TRI_UP:
    case HSVC_PHOTO_EFFECT_WAVE_LEFT_DOWN:
    case HSVC_PHOTO_EFFECT_WAVE_LEFT_UP:
    case HSVC_PHOTO_EFFECT_WAVE_RIGHT_UP:
    case HSVC_PHOTO_EFFECT_WAVE_RIGHT_DOWN:
        ok = render_wave_tri(ctx, oldImage, newImage, dst, effect, progressQ);
        break;
    case HSVC_PHOTO_EFFECT_WAVE_DIAMOND_CENTER_OUT:
    case HSVC_PHOTO_EFFECT_WAVE_DIAMOND_EDGES_IN:
        ok = render_wave_diamond(ctx, oldImage, newImage, dst, effect, progressQ);
        break;
    case HSVC_PHOTO_EFFECT_2_5D_FLIP_CARD:
        ok = render_2_5d_flip_card(ctx, oldImage, newImage, dst, progressQ);
        break;
    case HSVC_PHOTO_EFFECT_2_5D_PAGE_CURL:
        ok = render_2_5d_page_curl(ctx, oldImage, newImage, dst, progressQ);
        break;
    case HSVC_PHOTO_EFFECT_2_5D_DOOR_OPEN:
        ok = render_2_5d_door_open(ctx, oldImage, newImage, dst, progressQ);
        break;
    case HSVC_PHOTO_EFFECT_2_5D_GALLERY_STACK:
        ok = render_2_5d_gallery_stack(ctx, oldImage, newImage, dst, progressQ);
        break;
    case HSVC_PHOTO_EFFECT_2_5D_CUBE_TURN:
        ok = render_2_5d_cube_turn(ctx, oldImage, newImage, dst, progressQ);
        break;
    case HSVC_PHOTO_EFFECT_ZOOM_PUSH_LEFT_TO_RIGHT:
    case HSVC_PHOTO_EFFECT_ZOOM_PUSH_RIGHT_TO_LEFT:
    case HSVC_PHOTO_EFFECT_ZOOM_PUSH_TOP_TO_BOTTOM:
    case HSVC_PHOTO_EFFECT_ZOOM_PUSH_BOTTOM_TO_TOP:
    case HSVC_PHOTO_EFFECT_ZOOM_PUSH_TOP_LEFT_TO_BOTTOM_RIGHT:
    case HSVC_PHOTO_EFFECT_ZOOM_PUSH_TOP_RIGHT_TO_BOTTOM_LEFT:
    case HSVC_PHOTO_EFFECT_ZOOM_PUSH_BOTTOM_LEFT_TO_TOP_RIGHT:
    case HSVC_PHOTO_EFFECT_ZOOM_PUSH_BOTTOM_RIGHT_TO_TOP_LEFT:
    case HSVC_PHOTO_EFFECT_ZOOM_PUSH_AXIS_LEFT_TO_RIGHT:
    case HSVC_PHOTO_EFFECT_ZOOM_PUSH_AXIS_RIGHT_TO_LEFT:
    case HSVC_PHOTO_EFFECT_ZOOM_PUSH_AXIS_TOP_TO_BOTTOM:
    case HSVC_PHOTO_EFFECT_ZOOM_PUSH_AXIS_BOTTOM_TO_TOP:
        ok = render_zoom_push(ctx, oldImage, newImage, dst, effect, progressQ);
        break;
    case HSVC_PHOTO_EFFECT_MOSAIC:
    case HSVC_PHOTO_EFFECT_RANDOM: {
        ok = ge_blit_full(ctx, oldImage, dst, 0, 0, 255, NULL);
        int block = dst->width > dst->height ? dst->width / 12 : dst->height / 12;
        if (block < 24) {
            block = 24;
        }
        int cols = (dst->width + block - 1) / block;
        int rows = (dst->height + block - 1) / block;
        int total = cols * rows > 1 ? cols * rows : 1;
        int threshold = mul_progress(total, progressQ);
        for (int by = 0; ok && by < rows; ++by) {
            for (int bx = 0; ok && bx < cols; ++bx) {
                int order = (bx * 17 + by * 31 + (bx ^ by) * 7) % total;
                if (order >= threshold) {
                    continue;
                }
                int x = bx * block;
                int y = by * block;
                int w = x + block > dst->width ? dst->width - x : block;
                int h = y + block > dst->height ? dst->height - y : block;
                HCGERectangle clip = {x, y, w, h};
                ok = ge_blit_full(ctx, newImage, dst, 0, 0, 255, &clip);
            }
        }
        break;
    }
    default:
        ok = ge_blit_full(ctx, oldImage, dst, 0, 0, 255, NULL) &&
            ge_blit_full(ctx, newImage, dst, 0, 0, progress_alpha_q(progressQ), NULL);
        break;
    }

done:
    if (ok) {
        ok = hcge_engine_sync(ctx) == 0;
    }
    return ok ? 0 : -EIO;
}

int hsvc_av_photo_effect_render_with_context(HsvcAvPhotoEffectContext *effectCtx, const HsvcAvPhotoSurface *oldImage,
    const HsvcAvPhotoSurface *newImage, HsvcAvPhotoSurface *dst, HsvcPhotoEffectType effect, float progress)
{
    int ret;

    photo_ge_lock();
    ret = photo_effect_render_with_context(effectCtx, oldImage, newImage, dst, effect, progress);
    photo_ge_unlock();
    return ret;
}

int hsvc_av_photo_effect_render(const HsvcAvPhotoSurface *oldImage, const HsvcAvPhotoSurface *newImage,
    HsvcAvPhotoSurface *dst, HsvcPhotoEffectType effect, float progress)
{
    HsvcAvPhotoEffectContext ctx = {0};
    int ret;

    photo_ge_lock();
    ret = photo_effect_context_init(&ctx);
    if (ret >= 0) {
        ret = photo_effect_render_with_context(&ctx, oldImage, newImage, dst, effect, progress);
        photo_effect_context_deinit(&ctx);
    }
    photo_ge_unlock();
    return ret;
}
