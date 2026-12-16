#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "hsvc_av.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum HsvcAvPhotoSurfaceFormat {
    HSVC_AV_PHOTO_SURFACE_BGRA8888 = 0,
    HSVC_AV_PHOTO_SURFACE_RGB565,
} HsvcAvPhotoSurfaceFormat;

typedef struct HsvcAvPhotoSurface {
    int width;
    int height;
    int pitch;
    HsvcAvPhotoSurfaceFormat format;
    uint8_t *pixels;
} HsvcAvPhotoSurface;

typedef struct HsvcAvPhotoEffectContext {
    void *ge;
    bool cacheManagedByCaller;
} HsvcAvPhotoEffectContext;

int hsvc_av_photo_surface_alloc(HsvcAvPhotoSurface *surface, int width, int height);
int hsvc_av_photo_surface_alloc_format(HsvcAvPhotoSurface *surface, int width, int height,
    HsvcAvPhotoSurfaceFormat format);
void hsvc_av_photo_surface_free(HsvcAvPhotoSurface *surface);
int hsvc_av_photo_surface_copy(HsvcAvPhotoSurface *dst, const HsvcAvPhotoSurface *src);
void hsvc_av_photo_surface_cache_clean(const HsvcAvPhotoSurface *surface);

HsvcPhotoEffectType hsvc_av_photo_effect_resolve(HsvcPhotoEffectType effect, HsvcPhotoEffectType previous);
void hsvc_av_photo_effect_set_sequential_index(unsigned int index);
HsvcPhotoEffectType hsvc_av_photo_effect_remap_for_orient(HsvcPhotoEffectType effect, int rotateType,
    int mirrorType);
const char *hsvc_av_photo_effect_name(HsvcPhotoEffectType effect);
int hsvc_av_photo_effect_transition_frames(HsvcPhotoEffectType effect, int width, int height);

int hsvc_av_photo_surface_clear_with_context(HsvcAvPhotoEffectContext *ctx, HsvcAvPhotoSurface *dst);
int hsvc_av_photo_surface_blit_with_context(HsvcAvPhotoEffectContext *ctx, const HsvcAvPhotoSurface *src,
    HsvcAvPhotoSurface *dst, int dx, int dy);
int hsvc_av_photo_surface_apply_viewport_zoom_with_context(HsvcAvPhotoEffectContext *ctx,
    const HsvcAvPhotoSurface *src, HsvcAvPhotoSurface *dst,
    int baseX, int baseY, int baseW, int baseH,
    int zoomSrcX, int zoomSrcY, int zoomSrcW, int zoomSrcH);
int hsvc_av_photo_surface_layout_with_context(HsvcAvPhotoEffectContext *ctx, const HsvcAvPhotoSurface *src,
    HsvcAvPhotoSurface *dst, HsvcPhotoDisplayMode displayMode);
int hsvc_av_photo_surface_layout_transform_with_context(HsvcAvPhotoEffectContext *ctx,
    const HsvcAvPhotoSurface *src, HsvcAvPhotoSurface *dst, HsvcPhotoDisplayMode displayMode, int rotateType,
    int mirrorType);
int hsvc_av_photo_surface_layout_orient_with_context(HsvcAvPhotoEffectContext *ctx,
    const HsvcAvPhotoSurface *src, HsvcAvPhotoSurface *dst, HsvcPhotoDisplayMode displayMode, int exifRotateType,
    int exifMirrorType, int displayRotateType, int displayMirrorType);
int hsvc_av_photo_surface_layout_orient_alpha_with_context(HsvcAvPhotoEffectContext *ctx,
    const HsvcAvPhotoSurface *src, HsvcAvPhotoSurface *dst, HsvcPhotoDisplayMode displayMode, int exifRotateType,
    int exifMirrorType, int displayRotateType, int displayMirrorType, bool srcHasAlpha);

int hsvc_av_photo_effect_context_init(HsvcAvPhotoEffectContext *ctx);
void hsvc_av_photo_effect_context_deinit(HsvcAvPhotoEffectContext *ctx);

int hsvc_av_photo_effect_render_with_context(HsvcAvPhotoEffectContext *ctx, const HsvcAvPhotoSurface *oldImage,
    const HsvcAvPhotoSurface *newImage, HsvcAvPhotoSurface *dst, HsvcPhotoEffectType effect, float progress);

int hsvc_av_photo_effect_render(const HsvcAvPhotoSurface *oldImage, const HsvcAvPhotoSurface *newImage,
    HsvcAvPhotoSurface *dst, HsvcPhotoEffectType effect, float progress);

#ifdef __cplusplus
}
#endif
