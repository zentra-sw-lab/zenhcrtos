#include <stdio.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <malloc.h>

#ifdef __HCRTOS__
#include <cpu_func.h>
#include <kernel/io.h>
#endif

#include <hcge/ge_api.h>

#ifndef ARRAY_SIZE
#define ARRAY_SIZE(a) (sizeof(a) / sizeof((a)[0]))
#endif

#define TEST_W 4
#define TEST_H 4

typedef struct {
    uint8_t b;
    uint8_t g;
    uint8_t r;
    uint8_t a;
} pixel_argb_t;

typedef struct {
    hcge_context *ctx;
    void *src_buf;
    void *mask_buf;
    void *dst_buf;
    size_t buf_size;
} ge_test_env_t;

static bool ge_stretch_blit_with_render_options(ge_test_env_t *env, HCGESurfacePixelFormat dst_fmt,
                                                HCGESurfacePixelFormat src_fmt, uint32_t dst_pitch,
                                                uint32_t src_pitch, uint32_t dst_h, uint32_t src_h,
                                                uint8_t global_opa, bool src_alpha,
                                                HCGESurfaceRenderOptions render_options);
static bool ge_blit_with_render_options(ge_test_env_t *env, HCGESurfacePixelFormat dst_fmt,
                                        HCGESurfacePixelFormat src_fmt, uint32_t dst_pitch,
                                        uint32_t src_pitch, uint32_t dst_h, uint32_t src_h,
                                        uint8_t global_opa, bool src_alpha,
                                        HCGESurfaceRenderOptions render_options,
                                        const int32_t matrix[6], bool affine_matrix,
                                        int dx, int dy);

static inline uint8_t mix_chan(uint8_t src, uint8_t dst, uint8_t alpha)
{
    return (uint8_t)((src * alpha + dst * (255 - alpha) + 127) / 255);
}

static inline uint8_t modulate_alpha(uint8_t src_alpha, uint8_t global_alpha)
{
    return (uint8_t)((src_alpha * global_alpha + 127) / 255);
}

static inline uint16_t pack_rgb565(uint8_t r, uint8_t g, uint8_t b)
{
    return (uint16_t)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
}

static inline void unpack_rgb565(uint16_t c, uint8_t *r, uint8_t *g, uint8_t *b)
{
    uint8_t r5 = (uint8_t)((c >> 11) & 0x1F);
    uint8_t g6 = (uint8_t)((c >> 5) & 0x3F);
    uint8_t b5 = (uint8_t)(c & 0x1F);

    *r = (uint8_t)((r5 << 3) | (r5 >> 2));
    *g = (uint8_t)((g6 << 2) | (g6 >> 4));
    *b = (uint8_t)((b5 << 3) | (b5 >> 2));
}

static inline uint16_t pack_argb1555(uint8_t a, uint8_t r, uint8_t g, uint8_t b)
{
    return (uint16_t)(((a >= 0x80 ? 1U : 0U) << 15) |
                      ((r & 0xF8) << 7) |
                      ((g & 0xF8) << 2) |
                      (b >> 3));
}

static inline void unpack_argb1555(uint16_t c, uint8_t *a, uint8_t *r, uint8_t *g, uint8_t *b)
{
    uint8_t r5 = (uint8_t)((c >> 10) & 0x1F);
    uint8_t g5 = (uint8_t)((c >> 5) & 0x1F);
    uint8_t b5 = (uint8_t)(c & 0x1F);

    *a = (c & 0x8000U) ? 0xFF : 0x00;
    *r = (uint8_t)((r5 << 3) | (r5 >> 2));
    *g = (uint8_t)((g5 << 3) | (g5 >> 2));
    *b = (uint8_t)((b5 << 3) | (b5 >> 2));
}

static inline uint16_t pack_argb4444(uint8_t a, uint8_t r, uint8_t g, uint8_t b)
{
    return (uint16_t)(((a & 0xF0) << 8) |
                      ((r & 0xF0) << 4) |
                      (g & 0xF0) |
                      ((b & 0xF0) >> 4));
}

static inline void unpack_argb4444(uint16_t c, uint8_t *a, uint8_t *r, uint8_t *g, uint8_t *b)
{
    *a = (uint8_t)(((c >> 12) & 0x0F) * 17);
    *r = (uint8_t)(((c >> 8) & 0x0F) * 17);
    *g = (uint8_t)(((c >> 4) & 0x0F) * 17);
    *b = (uint8_t)((c & 0x0F) * 17);
}

static void cache_sync_buf(void *buf, size_t len)
{
#ifdef __HCRTOS__
    flush_cache(buf, len);
    cache_invalidate(buf, len);
#else
    (void)buf;
    (void)len;
#endif
}

static bool init_env(ge_test_env_t *env)
{
    memset(env, 0, sizeof(*env));

    env->buf_size = TEST_W * TEST_H * 4;
    env->src_buf = memalign(32, env->buf_size);
    env->mask_buf = memalign(32, TEST_W * TEST_H);
    env->dst_buf = memalign(32, env->buf_size);
    if(env->src_buf == NULL || env->mask_buf == NULL || env->dst_buf == NULL) return false;

    if(hcge_open(&env->ctx) != 0) return false;

    memset(env->src_buf, 0, env->buf_size);
    memset(env->mask_buf, 0, TEST_W * TEST_H);
    memset(env->dst_buf, 0, env->buf_size);
    cache_sync_buf(env->src_buf, env->buf_size);
    cache_sync_buf(env->mask_buf, TEST_W * TEST_H);
    cache_sync_buf(env->dst_buf, env->buf_size);
    return true;
}

static void deinit_env(ge_test_env_t *env)
{
    if(env->ctx) hcge_close(env->ctx);
    free(env->src_buf);
    free(env->mask_buf);
    free(env->dst_buf);
}

static bool ge_fill_argb8888(ge_test_env_t *env, pixel_argb_t color, uint8_t global_opa)
{
    hcge_state *state = &env->ctx->state;
    HCGERectangle rect = {0, 0, TEST_W, TEST_H};

    hcge_state_init(state);
    state->accel = HCGE_DFXL_FILLRECTANGLE;
    state->destination.config.size.w = TEST_W;
    state->destination.config.size.h = TEST_H;
    state->destination.config.format = HCGE_DSPF_ARGB;
    state->dst.phys = (unsigned long)PHY_ADDR(env->dst_buf);
    state->dst.pitch = TEST_W * 4;
    state->mod_hw = HCGE_SMF_CLIP;
    state->clip.x1 = 0;
    state->clip.y1 = 0;
    state->clip.x2 = TEST_W - 1;
    state->clip.y2 = TEST_H - 1;
    state->drawingflags = global_opa < 255 ? HCGE_DSDRAW_BLEND : HCGE_DSDRAW_NOFX;
    state->src_blend = HCGE_DSBF_SRCALPHA;
    state->dst_blend = HCGE_DSBF_INVSRCALPHA;
    state->color.a = global_opa;
    state->color.r = color.r;
    state->color.g = color.g;
    state->color.b = color.b;

    cache_sync_buf(env->dst_buf, env->buf_size);
    hcge_set_state(env->ctx, state, state->accel);
    hcge_fill_rect(env->ctx, &rect);
    hcge_engine_sync(env->ctx);
    cache_sync_buf(env->dst_buf, env->buf_size);
    return true;
}

static bool ge_blit(ge_test_env_t *env, HCGESurfacePixelFormat dst_fmt, HCGESurfacePixelFormat src_fmt,
                    uint32_t dst_pitch, uint32_t src_pitch, uint32_t dst_h, uint32_t src_h,
                    uint8_t global_opa, bool src_alpha)
{
    return ge_blit_with_render_options(env, dst_fmt, src_fmt, dst_pitch, src_pitch,
                                       dst_h, src_h, global_opa, src_alpha,
                                       HCGE_DSRO_NONE, NULL, true, 0, 0);
}

static bool ge_blit_with_render_options(ge_test_env_t *env, HCGESurfacePixelFormat dst_fmt,
                                        HCGESurfacePixelFormat src_fmt, uint32_t dst_pitch,
                                        uint32_t src_pitch, uint32_t dst_h, uint32_t src_h,
                                        uint8_t global_opa, bool src_alpha,
                                        HCGESurfaceRenderOptions render_options,
                                        const int32_t matrix[6], bool affine_matrix,
                                        int dx, int dy)
{
    hcge_state *state = &env->ctx->state;
    HCGERectangle srect = {0, 0, TEST_W, TEST_H};

    hcge_state_init(state);
    state->accel = HCGE_DFXL_BLIT;
    state->destination.config.size.w = TEST_W;
    state->destination.config.size.h = dst_h;
    state->destination.config.format = dst_fmt;
    state->dst.phys = (unsigned long)PHY_ADDR(env->dst_buf);
    state->dst.pitch = dst_pitch;
    state->source.config.size.w = TEST_W;
    state->source.config.size.h = src_h;
    state->source.config.format = src_fmt;
    state->src.phys = (unsigned long)PHY_ADDR(env->src_buf);
    state->src.pitch = src_pitch;
    state->mod_hw = HCGE_SMF_CLIP;
    state->clip.x1 = 0;
    state->clip.y1 = 0;
    state->clip.x2 = TEST_W - 1;
    state->clip.y2 = TEST_H - 1;
    state->render_options = render_options;
    state->affine_matrix = affine_matrix;
    if(matrix != NULL) {
        int i;
        for(i = 0; i < 6; i++) state->matrix[i] = matrix[i];
    }
    state->color.a = global_opa;
    state->src_blend = HCGE_DSBF_SRCALPHA;
    state->dst_blend = HCGE_DSBF_INVSRCALPHA;
    if(src_alpha) state->blittingflags |= HCGE_DSBLIT_BLEND_ALPHACHANNEL;
    if(global_opa < 255) state->blittingflags |= HCGE_DSBLIT_BLEND_COLORALPHA;
    state->blend_mode = HCGE_BLEND_ALPHA;

    cache_sync_buf(env->src_buf, env->buf_size);
    cache_sync_buf(env->dst_buf, env->buf_size);
    hcge_set_state(env->ctx, state, state->accel);
    hcge_blit(env->ctx, &srect, dx, dy);
    hcge_engine_sync(env->ctx);
    cache_sync_buf(env->dst_buf, env->buf_size);
    return true;
}

static bool ge_stretch_blit(ge_test_env_t *env, HCGESurfacePixelFormat dst_fmt, HCGESurfacePixelFormat src_fmt,
                            uint32_t dst_pitch, uint32_t src_pitch, uint32_t dst_h, uint32_t src_h,
                            uint8_t global_opa, bool src_alpha)
{
    return ge_stretch_blit_with_render_options(env, dst_fmt, src_fmt, dst_pitch, src_pitch,
                                               dst_h, src_h, global_opa, src_alpha, HCGE_DSRO_NONE);
}

static bool ge_stretch_blit_with_render_options(ge_test_env_t *env, HCGESurfacePixelFormat dst_fmt,
                                                HCGESurfacePixelFormat src_fmt, uint32_t dst_pitch,
                                                uint32_t src_pitch, uint32_t dst_h, uint32_t src_h,
                                                uint8_t global_opa, bool src_alpha,
                                                HCGESurfaceRenderOptions render_options)
{
    hcge_state *state = &env->ctx->state;
    HCGERectangle srect = {0, 0, TEST_W, TEST_H};
    HCGERectangle drect = {0, 0, TEST_W, TEST_H};

    hcge_state_init(state);
    state->accel = HCGE_DFXL_STRETCHBLIT;
    state->destination.config.size.w = TEST_W;
    state->destination.config.size.h = dst_h;
    state->destination.config.format = dst_fmt;
    state->dst.phys = (unsigned long)PHY_ADDR(env->dst_buf);
    state->dst.pitch = dst_pitch;
    state->source.config.size.w = TEST_W;
    state->source.config.size.h = src_h;
    state->source.config.format = src_fmt;
    state->src.phys = (unsigned long)PHY_ADDR(env->src_buf);
    state->src.pitch = src_pitch;
    state->mod_hw = HCGE_SMF_CLIP;
    state->clip.x1 = 0;
    state->clip.y1 = 0;
    state->clip.x2 = TEST_W - 1;
    state->clip.y2 = TEST_H - 1;
    state->render_options = render_options;
    state->color.a = global_opa;
    state->src_blend = HCGE_DSBF_SRCALPHA;
    state->dst_blend = HCGE_DSBF_INVSRCALPHA;
    if(src_alpha) state->blittingflags |= HCGE_DSBLIT_BLEND_ALPHACHANNEL;
    if(global_opa < 255) state->blittingflags |= HCGE_DSBLIT_BLEND_COLORALPHA;
    state->blend_mode = HCGE_BLEND_ALPHA;

    cache_sync_buf(env->src_buf, env->buf_size);
    cache_sync_buf(env->dst_buf, env->buf_size);
    hcge_set_state(env->ctx, state, state->accel);
    hcge_stretch_blit(env->ctx, &srect, &drect);
    hcge_engine_sync(env->ctx);
    cache_sync_buf(env->dst_buf, env->buf_size);
    return true;
}


static bool ge_blit_rect(ge_test_env_t *env, HCGESurfacePixelFormat dst_fmt, HCGESurfacePixelFormat src_fmt,
                         uint32_t dst_pitch, uint32_t src_pitch, uint32_t dst_h, uint32_t src_h,
                         const HCGERectangle *clip, const HCGERectangle *srect, int dx, int dy,
                         uint8_t global_opa, bool src_alpha)
{
    hcge_state *state = &env->ctx->state;
    HCGERectangle local_clip = {0, 0, TEST_W, TEST_H};

    hcge_state_init(state);
    state->accel = HCGE_DFXL_BLIT;
    state->destination.config.size.w = TEST_W;
    state->destination.config.size.h = dst_h;
    state->destination.config.format = dst_fmt;
    state->dst.phys = (unsigned long)PHY_ADDR(env->dst_buf);
    state->dst.pitch = dst_pitch;
    state->source.config.size.w = TEST_W;
    state->source.config.size.h = src_h;
    state->source.config.format = src_fmt;
    state->src.phys = (unsigned long)PHY_ADDR(env->src_buf);
    state->src.pitch = src_pitch;
    state->mod_hw = HCGE_SMF_CLIP;
    if(clip == NULL) {
        state->clip.x1 = local_clip.x;
        state->clip.y1 = local_clip.y;
        state->clip.x2 = local_clip.w - 1;
        state->clip.y2 = local_clip.h - 1;
    } else {
        state->clip.x1 = clip->x;
        state->clip.y1 = clip->y;
        state->clip.x2 = clip->x + clip->w - 1;
        state->clip.y2 = clip->y + clip->h - 1;
    }
    state->color.a = global_opa;
    state->src_blend = HCGE_DSBF_SRCALPHA;
    state->dst_blend = HCGE_DSBF_INVSRCALPHA;
    if(src_alpha) state->blittingflags |= HCGE_DSBLIT_BLEND_ALPHACHANNEL;
    if(global_opa < 255) state->blittingflags |= HCGE_DSBLIT_BLEND_COLORALPHA;
    state->blend_mode = HCGE_BLEND_ALPHA;

    cache_sync_buf(env->src_buf, env->buf_size);
    cache_sync_buf(env->dst_buf, env->buf_size);
    hcge_set_state(env->ctx, state, state->accel);
    hcge_blit(env->ctx, (HCGERectangle *)srect, dx, dy);
    hcge_engine_sync(env->ctx);
    cache_sync_buf(env->dst_buf, env->buf_size);
    return true;
}

static bool ge_blit_with_a8_mask(ge_test_env_t *env, HCGESurfacePixelFormat dst_fmt, HCGESurfacePixelFormat src_fmt,
                                 uint32_t dst_pitch, uint32_t src_pitch, uint32_t dst_h, uint32_t src_h,
                                 uint8_t global_opa, bool src_alpha)
{
    hcge_state *state = &env->ctx->state;
    HCGERectangle srect = {0, 0, TEST_W, TEST_H};

    hcge_state_init(state);
    state->accel = HCGE_DFXL_BLIT;
    state->destination.config.size.w = TEST_W;
    state->destination.config.size.h = dst_h;
    state->destination.config.format = dst_fmt;
    state->dst.phys = (unsigned long)PHY_ADDR(env->dst_buf);
    state->dst.pitch = dst_pitch;
    state->source.config.size.w = TEST_W;
    state->source.config.size.h = src_h;
    state->source.config.format = src_fmt;
    state->src.phys = (unsigned long)PHY_ADDR(env->src_buf);
    state->src.pitch = src_pitch;
    state->source_mask.config.size.w = TEST_W;
    state->source_mask.config.size.h = TEST_H;
    state->source_mask.config.format = HCGE_DSPF_A8;
    state->src_mask.phys = (unsigned long)PHY_ADDR(env->mask_buf);
    state->src_mask.pitch = TEST_W;
    state->src_mask_flags = HCGE_DSMF_STENCIL;
    state->src_mask_offset.x = 0;
    state->src_mask_offset.y = 0;
    state->mod_hw = HCGE_SMF_CLIP;
    state->clip.x1 = 0;
    state->clip.y1 = 0;
    state->clip.x2 = TEST_W - 1;
    state->clip.y2 = TEST_H - 1;
    state->color.a = global_opa;
    state->src_blend = HCGE_DSBF_SRCALPHA;
    state->dst_blend = HCGE_DSBF_INVSRCALPHA;
    state->blittingflags |= HCGE_DSBLIT_SRC_MASK_ALPHA;
    if(src_alpha) state->blittingflags |= HCGE_DSBLIT_BLEND_ALPHACHANNEL;
    if(global_opa < 255) state->blittingflags |= HCGE_DSBLIT_BLEND_COLORALPHA;
    state->blend_mode = HCGE_BLEND_ALPHA;

    cache_sync_buf(env->src_buf, env->buf_size);
    cache_sync_buf(env->mask_buf, TEST_W * TEST_H);
    cache_sync_buf(env->dst_buf, env->buf_size);
    hcge_set_state(env->ctx, state, state->accel);
    hcge_blit(env->ctx, &srect, 0, 0);
    hcge_engine_sync(env->ctx);
    cache_sync_buf(env->dst_buf, env->buf_size);
    return true;
}

static bool test_fill_half_opa_black_bug(ge_test_env_t *env)
{
    pixel_argb_t *dst = env->dst_buf;
    pixel_argb_t bg = {.b = 0x30, .g = 0x20, .r = 0x10, .a = 0xFF};
    pixel_argb_t fill = {.b = 0xE0, .g = 0xB0, .r = 0x70, .a = 0xFF};
    pixel_argb_t expect;
    size_t i;

    for(i = 0; i < TEST_W * TEST_H; i++) dst[i] = bg;

    if(!ge_fill_argb8888(env, fill, 0x80)) return false;

    expect.r = mix_chan(fill.r, bg.r, 0x80);
    expect.g = mix_chan(fill.g, bg.g, 0x80);
    expect.b = mix_chan(fill.b, bg.b, 0x80);

    for(i = 0; i < TEST_W * TEST_H; i++) {
        if(abs((int)dst[i].r - (int)expect.r) > 2 ||
           abs((int)dst[i].g - (int)expect.g) > 2 ||
           abs((int)dst[i].b - (int)expect.b) > 2) {
            printf("FAIL fill_half_opa: pixel[%u] got rgba=(%u,%u,%u,%u) expect rgb=(%u,%u,%u)\n",
                   (unsigned)i, dst[i].r, dst[i].g, dst[i].b, dst[i].a,
                   expect.r, expect.g, expect.b);
            return false;
        }
    }

    printf("PASS fill_half_opa\n");
    return true;
}

static bool test_argb8888_over_argb8888(ge_test_env_t *env)
{
    pixel_argb_t *src = env->src_buf;
    pixel_argb_t *dst = env->dst_buf;
    pixel_argb_t s = {.b = 0x00, .g = 0x40, .r = 0xFF, .a = 0x80};
    pixel_argb_t d = {.b = 0x20, .g = 0x80, .r = 0x10, .a = 0xFF};
    pixel_argb_t expect;
    size_t i;

    for(i = 0; i < TEST_W * TEST_H; i++) {
        src[i] = s;
        dst[i] = d;
    }

    if(!ge_blit(env, HCGE_DSPF_ARGB, HCGE_DSPF_ARGB, TEST_W * 4, TEST_W * 4, TEST_H, TEST_H, 0xFF, true)) return false;

    expect.r = mix_chan(s.r, d.r, s.a);
    expect.g = mix_chan(s.g, d.g, s.a);
    expect.b = mix_chan(s.b, d.b, s.a);

    for(i = 0; i < TEST_W * TEST_H; i++) {
        if(abs((int)dst[i].r - (int)expect.r) > 2 ||
           abs((int)dst[i].g - (int)expect.g) > 2 ||
           abs((int)dst[i].b - (int)expect.b) > 2) {
            printf("FAIL argb_over_argb: pixel[%u] got rgba=(%u,%u,%u,%u) expect rgb=(%u,%u,%u)\n",
                   (unsigned)i, dst[i].r, dst[i].g, dst[i].b, dst[i].a,
                   expect.r, expect.g, expect.b);
            return false;
        }
    }

    printf("PASS argb_over_argb\n");
    return true;
}

static bool test_argb8888_global_opa_over_argb8888(ge_test_env_t *env)
{
    pixel_argb_t *src = env->src_buf;
    pixel_argb_t *dst = env->dst_buf;
    uint8_t eff_alpha;
    size_t i;

    for(i = 0; i < TEST_W * TEST_H; i++) {
        src[i].r = 0xE0;
        src[i].g = 0x30;
        src[i].b = 0x90;
        src[i].a = (i & 1U) ? 0x60 : 0xC0;
        dst[i].r = 0x20;
        dst[i].g = 0x90;
        dst[i].b = 0x40;
        dst[i].a = 0xFF;
    }

    if(!ge_blit(env, HCGE_DSPF_ARGB, HCGE_DSPF_ARGB, TEST_W * 4, TEST_W * 4, TEST_H, TEST_H, 0x80, true)) return false;

    for(i = 0; i < TEST_W * TEST_H; i++) {
        eff_alpha = modulate_alpha(src[i].a, 0x80);
        if(abs((int)dst[i].r - (int)mix_chan(src[i].r, 0x20, eff_alpha)) > 3 ||
           abs((int)dst[i].g - (int)mix_chan(src[i].g, 0x90, eff_alpha)) > 3 ||
           abs((int)dst[i].b - (int)mix_chan(src[i].b, 0x40, eff_alpha)) > 3) {
            printf("FAIL argb_global_opa_over_argb: pixel[%u] eff_alpha=%u got rgba=(%u,%u,%u,%u)\n",
                   (unsigned)i, eff_alpha, dst[i].r, dst[i].g, dst[i].b, dst[i].a);
            return false;
        }
    }

    printf("PASS argb_global_opa_over_argb\n");
    return true;
}

static bool test_stretch_argb8888_global_opa_over_argb8888(ge_test_env_t *env)
{
    pixel_argb_t *src = env->src_buf;
    pixel_argb_t *dst = env->dst_buf;
    uint8_t eff_alpha;
    size_t i;

    for(i = 0; i < TEST_W * TEST_H; i++) {
        src[i].r = 0xE0;
        src[i].g = 0x30;
        src[i].b = 0x90;
        src[i].a = (i & 1U) ? 0x60 : 0xC0;
        dst[i].r = 0x20;
        dst[i].g = 0x90;
        dst[i].b = 0x40;
        dst[i].a = 0xFF;
    }

    if(!ge_stretch_blit(env, HCGE_DSPF_ARGB, HCGE_DSPF_ARGB, TEST_W * 4, TEST_W * 4, TEST_H, TEST_H, 0x80, true)) {
        return false;
    }

    for(i = 0; i < TEST_W * TEST_H; i++) {
        eff_alpha = modulate_alpha(src[i].a, 0x80);
        if(abs((int)dst[i].r - (int)mix_chan(src[i].r, 0x20, eff_alpha)) > 3 ||
           abs((int)dst[i].g - (int)mix_chan(src[i].g, 0x90, eff_alpha)) > 3 ||
           abs((int)dst[i].b - (int)mix_chan(src[i].b, 0x40, eff_alpha)) > 3) {
            printf("FAIL stretch_argb_global_opa_over_argb: pixel[%u] eff_alpha=%u got rgba=(%u,%u,%u,%u)\n",
                   (unsigned)i, eff_alpha, dst[i].r, dst[i].g, dst[i].b, dst[i].a);
            return false;
        }
    }

    printf("PASS stretch_argb_global_opa_over_argb\n");
    return true;
}

static bool test_stretch_argb8888_global_opa_over_argb8888_smooth(ge_test_env_t *env)
{
    pixel_argb_t *src = env->src_buf;
    pixel_argb_t *dst = env->dst_buf;
    uint8_t eff_alpha;
    size_t i;

    for(i = 0; i < TEST_W * TEST_H; i++) {
        src[i].r = 0xE0;
        src[i].g = 0x30;
        src[i].b = 0x90;
        src[i].a = (i & 1U) ? 0x60 : 0xC0;
        dst[i].r = 0x20;
        dst[i].g = 0x90;
        dst[i].b = 0x40;
        dst[i].a = 0xFF;
    }

    if(!ge_stretch_blit_with_render_options(env, HCGE_DSPF_ARGB, HCGE_DSPF_ARGB,
                                            TEST_W * 4, TEST_W * 4, TEST_H, TEST_H,
                                            0x80, true, HCGE_DSRO_SMOOTH_UPSCALE)) {
        return false;
    }

    for(i = 0; i < TEST_W * TEST_H; i++) {
        eff_alpha = modulate_alpha(src[i].a, 0x80);
        if(abs((int)dst[i].r - (int)mix_chan(src[i].r, 0x20, eff_alpha)) > 3 ||
           abs((int)dst[i].g - (int)mix_chan(src[i].g, 0x90, eff_alpha)) > 3 ||
           abs((int)dst[i].b - (int)mix_chan(src[i].b, 0x40, eff_alpha)) > 3) {
            printf("FAIL stretch_argb_global_opa_over_argb_smooth: pixel[%u] eff_alpha=%u got rgba=(%u,%u,%u,%u)\n",
                   (unsigned)i, eff_alpha, dst[i].r, dst[i].g, dst[i].b, dst[i].a);
            return false;
        }
    }

    printf("PASS stretch_argb_global_opa_over_argb_smooth\n");
    return true;
}

static bool test_argb8888_partial_rect_over_argb8888(ge_test_env_t *env)
{
    pixel_argb_t *src = env->src_buf;
    pixel_argb_t *dst = env->dst_buf;
    HCGERectangle srect = {1, 1, 2, 2};
    pixel_argb_t bg = {.b = 0x20, .g = 0x80, .r = 0x10, .a = 0xFF};
    size_t i;

    for(i = 0; i < TEST_W * TEST_H; i++) {
        src[i].r = (i == 5 || i == 6 || i == 9 || i == 10) ? 0xE0 : 0x30;
        src[i].g = (i == 5 || i == 6 || i == 9 || i == 10) ? 0x40 : 0x20;
        src[i].b = (i == 5 || i == 6 || i == 9 || i == 10) ? 0x90 : 0x10;
        src[i].a = (i == 5 || i == 6 || i == 9 || i == 10) ? 0x80 : 0x00;
        dst[i] = bg;
    }

    if(!ge_blit_rect(env, HCGE_DSPF_ARGB, HCGE_DSPF_ARGB, TEST_W * 4, TEST_W * 4, TEST_H, TEST_H,
                     NULL, &srect, 1, 0, 0xFF, true)) return false;

    for(i = 0; i < TEST_W * TEST_H; i++) {
        bool touched = (i == 1 || i == 2 || i == 5 || i == 6);
        uint8_t expect_r = bg.r;
        uint8_t expect_g = bg.g;
        uint8_t expect_b = bg.b;
        if(touched) {
            size_t src_i = (i == 1) ? 5 : (i == 2) ? 6 : (i == 5) ? 9 : 10;
            expect_r = mix_chan(src[src_i].r, bg.r, src[src_i].a);
            expect_g = mix_chan(src[src_i].g, bg.g, src[src_i].a);
            expect_b = mix_chan(src[src_i].b, bg.b, src[src_i].a);
        }
        if(abs((int)dst[i].r - (int)expect_r) > 3 ||
           abs((int)dst[i].g - (int)expect_g) > 3 ||
           abs((int)dst[i].b - (int)expect_b) > 3) {
            printf("FAIL argb_partial_rect_over_argb8888: pixel[%u] got rgba=(%u,%u,%u,%u) expect rgb=(%u,%u,%u)\n",
                   (unsigned)i, dst[i].r, dst[i].g, dst[i].b, dst[i].a, expect_r, expect_g, expect_b);
            return false;
        }
    }

    printf("PASS argb_partial_rect_over_argb8888\n");
    return true;
}

static bool test_argb8888_clipped_over_argb8888(ge_test_env_t *env)
{
    pixel_argb_t *src = env->src_buf;
    pixel_argb_t *dst = env->dst_buf;
    HCGERectangle srect = {0, 0, 4, 4};
    HCGERectangle clip = {1, 1, 2, 2};
    pixel_argb_t bg = {.b = 0x10, .g = 0x30, .r = 0x90, .a = 0xFF};
    size_t i;

    for(i = 0; i < TEST_W * TEST_H; i++) {
        src[i].r = 0xF0;
        src[i].g = 0x40;
        src[i].b = 0x20;
        src[i].a = 0x80;
        dst[i] = bg;
    }

    if(!ge_blit_rect(env, HCGE_DSPF_ARGB, HCGE_DSPF_ARGB, TEST_W * 4, TEST_W * 4, TEST_H, TEST_H,
                     &clip, &srect, 0, 0, 0xFF, true)) return false;

    for(i = 0; i < TEST_W * TEST_H; i++) {
        bool touched = (i == 5 || i == 6 || i == 9 || i == 10);
        uint8_t expect_r = touched ? mix_chan(0xF0, bg.r, 0x80) : bg.r;
        uint8_t expect_g = touched ? mix_chan(0x40, bg.g, 0x80) : bg.g;
        uint8_t expect_b = touched ? mix_chan(0x20, bg.b, 0x80) : bg.b;
        if(abs((int)dst[i].r - (int)expect_r) > 3 ||
           abs((int)dst[i].g - (int)expect_g) > 3 ||
           abs((int)dst[i].b - (int)expect_b) > 3) {
            printf("FAIL argb_clipped_over_argb8888: pixel[%u] got rgba=(%u,%u,%u,%u) expect rgb=(%u,%u,%u)\n",
                   (unsigned)i, dst[i].r, dst[i].g, dst[i].b, dst[i].a, expect_r, expect_g, expect_b);
            return false;
        }
    }

    printf("PASS argb_clipped_over_argb8888\n");
    return true;
}

static bool test_argb8888_offset_blit_over_argb8888(ge_test_env_t *env)
{
    pixel_argb_t *src = env->src_buf;
    pixel_argb_t *dst = env->dst_buf;
    HCGERectangle srect = {0, 1, 3, 2};
    pixel_argb_t bg = {.b = 0x70, .g = 0x30, .r = 0x20, .a = 0xFF};
    size_t i;

    for(i = 0; i < TEST_W * TEST_H; i++) {
        src[i].r = (i >= 4 && i <= 6) || (i >= 8 && i <= 10) ? 0xD0 : 0x10;
        src[i].g = (i >= 4 && i <= 6) || (i >= 8 && i <= 10) ? 0xA0 : 0x10;
        src[i].b = (i >= 4 && i <= 6) || (i >= 8 && i <= 10) ? 0x30 : 0x10;
        src[i].a = (i >= 4 && i <= 6) || (i >= 8 && i <= 10) ? 0x60 : 0x00;
        dst[i] = bg;
    }

    if(!ge_blit_rect(env, HCGE_DSPF_ARGB, HCGE_DSPF_ARGB, TEST_W * 4, TEST_W * 4, TEST_H, TEST_H,
                     NULL, &srect, 1, 1, 0xFF, true)) return false;

    for(i = 0; i < TEST_W * TEST_H; i++) {
        bool touched = (i == 5 || i == 6 || i == 7 || i == 9 || i == 10 || i == 11);
        uint8_t expect_r = bg.r;
        uint8_t expect_g = bg.g;
        uint8_t expect_b = bg.b;
        if(touched) {
            size_t src_i = (i == 5) ? 4 : (i == 6) ? 5 : (i == 7) ? 6 : (i == 9) ? 8 : (i == 10) ? 9 : 10;
            expect_r = mix_chan(src[src_i].r, bg.r, src[src_i].a);
            expect_g = mix_chan(src[src_i].g, bg.g, src[src_i].a);
            expect_b = mix_chan(src[src_i].b, bg.b, src[src_i].a);
        }
        if(abs((int)dst[i].r - (int)expect_r) > 3 ||
           abs((int)dst[i].g - (int)expect_g) > 3 ||
           abs((int)dst[i].b - (int)expect_b) > 3) {
            printf("FAIL argb_offset_blit_over_argb8888: pixel[%u] got rgba=(%u,%u,%u,%u) expect rgb=(%u,%u,%u)\n",
                   (unsigned)i, dst[i].r, dst[i].g, dst[i].b, dst[i].a, expect_r, expect_g, expect_b);
            return false;
        }
    }

    printf("PASS argb_offset_blit_over_argb8888\n");
    return true;
}

static bool test_argb8888_matrix_translate_over_argb8888(ge_test_env_t *env)
{
    pixel_argb_t *src = env->src_buf;
    pixel_argb_t *dst = env->dst_buf;
    pixel_argb_t bg = {.b = 0x70, .g = 0x30, .r = 0x20, .a = 0xFF};
    const int32_t matrix[6] = {
        0x10000, 0, 0x10000,
        0, 0x10000, 0x10000
    };
    size_t i;

    for(i = 0; i < TEST_W * TEST_H; i++) {
        src[i].r = (i <= 2) || (i >= 4 && i <= 6) ? 0xD0 : 0x10;
        src[i].g = (i <= 2) || (i >= 4 && i <= 6) ? 0xA0 : 0x10;
        src[i].b = (i <= 2) || (i >= 4 && i <= 6) ? 0x30 : 0x10;
        src[i].a = (i <= 2) || (i >= 4 && i <= 6) ? 0x60 : 0x00;
        dst[i] = bg;
    }

    if(!ge_blit_with_render_options(env, HCGE_DSPF_ARGB, HCGE_DSPF_ARGB,
                                    TEST_W * 4, TEST_W * 4, TEST_H, TEST_H,
                                    0xFF, true, HCGE_DSRO_MATRIX, matrix, true, 0, 0)) {
        return false;
    }

    for(i = 0; i < TEST_W * TEST_H; i++) {
        bool touched = (i == 5 || i == 6 || i == 7 || i == 9 || i == 10 || i == 11);
        uint8_t expect_r = bg.r;
        uint8_t expect_g = bg.g;
        uint8_t expect_b = bg.b;
        if(touched) {
            size_t src_i = (i == 5) ? 0 : (i == 6) ? 1 : (i == 7) ? 2 : (i == 9) ? 4 : (i == 10) ? 5 : 6;
            expect_r = mix_chan(src[src_i].r, bg.r, src[src_i].a);
            expect_g = mix_chan(src[src_i].g, bg.g, src[src_i].a);
            expect_b = mix_chan(src[src_i].b, bg.b, src[src_i].a);
        }
        if(abs((int)dst[i].r - (int)expect_r) > 3 ||
           abs((int)dst[i].g - (int)expect_g) > 3 ||
           abs((int)dst[i].b - (int)expect_b) > 3) {
            printf("FAIL argb_matrix_translate_over_argb8888: pixel[%u] got rgba=(%u,%u,%u,%u) expect rgb=(%u,%u,%u)\n",
                   (unsigned)i, dst[i].r, dst[i].g, dst[i].b, dst[i].a, expect_r, expect_g, expect_b);
            return false;
        }
    }

    printf("PASS argb_matrix_translate_over_argb8888\n");
    return true;
}

static bool test_argb8888_over_rgb565(ge_test_env_t *env)
{
    pixel_argb_t *src = env->src_buf;
    uint16_t *dst = env->dst_buf;
    uint8_t dst_r;
    uint8_t dst_g;
    uint8_t dst_b;
    uint8_t out_r;
    uint8_t out_g;
    uint8_t out_b;
    uint8_t expect_r;
    uint8_t expect_g;
    uint8_t expect_b;
    size_t i;

    for(i = 0; i < TEST_W * TEST_H; i++) {
        src[i].r = 0xFF;
        src[i].g = 0xFF;
        src[i].b = 0xFF;
        src[i].a = (i % 3 == 0) ? 0x00 : ((i % 3 == 1) ? 0x80 : 0xFF);
        dst[i] = pack_rgb565(0x00, 0x40, 0xC0);
    }

    if(!ge_blit(env, HCGE_DSPF_RGB16, HCGE_DSPF_ARGB, TEST_W * 2, TEST_W * 4, TEST_H, TEST_H, 0xFF, true)) return false;

    for(i = 0; i < TEST_W * TEST_H; i++) {
        unpack_rgb565(dst[i], &out_r, &out_g, &out_b);
        expect_r = mix_chan(0xFF, 0x00, src[i].a);
        expect_g = mix_chan(0xFF, 0x40, src[i].a);
        expect_b = mix_chan(0xFF, 0xC0, src[i].a);
        unpack_rgb565(pack_rgb565(expect_r, expect_g, expect_b), &dst_r, &dst_g, &dst_b);
        if(abs((int)out_r - (int)dst_r) > 8 ||
           abs((int)out_g - (int)dst_g) > 4 ||
           abs((int)out_b - (int)dst_b) > 8) {
            printf("FAIL argb_over_rgb565: pixel[%u] alpha=%u got rgb=(%u,%u,%u) expect rgb565-rgb=(%u,%u,%u)\n",
                   (unsigned)i, src[i].a, out_r, out_g, out_b, dst_r, dst_g, dst_b);
            return false;
        }
    }

    printf("PASS argb_over_rgb565\n");
    return true;
}

static bool test_argb8888_global_opa_over_rgb565(ge_test_env_t *env)
{
    pixel_argb_t *src = env->src_buf;
    uint16_t *dst = env->dst_buf;
    uint8_t out_r;
    uint8_t out_g;
    uint8_t out_b;
    uint8_t expect_r;
    uint8_t expect_g;
    uint8_t expect_b;
    uint8_t quant_r;
    uint8_t quant_g;
    uint8_t quant_b;
    uint8_t eff_alpha;
    size_t i;

    for(i = 0; i < TEST_W * TEST_H; i++) {
        src[i].r = 0xF0;
        src[i].g = 0x30;
        src[i].b = 0xA0;
        src[i].a = (i & 1U) ? 0x80 : 0xC0;
        dst[i] = pack_rgb565(0x20, 0x80, 0x40);
    }

    if(!ge_blit(env, HCGE_DSPF_RGB16, HCGE_DSPF_ARGB, TEST_W * 2, TEST_W * 4, TEST_H, TEST_H, 0x80, true)) return false;

    for(i = 0; i < TEST_W * TEST_H; i++) {
        eff_alpha = modulate_alpha(src[i].a, 0x80);
        expect_r = mix_chan(src[i].r, 0x20, eff_alpha);
        expect_g = mix_chan(src[i].g, 0x80, eff_alpha);
        expect_b = mix_chan(src[i].b, 0x40, eff_alpha);
        unpack_rgb565(dst[i], &out_r, &out_g, &out_b);
        unpack_rgb565(pack_rgb565(expect_r, expect_g, expect_b), &quant_r, &quant_g, &quant_b);
        if(abs((int)out_r - (int)quant_r) > 8 ||
           abs((int)out_g - (int)quant_g) > 4 ||
           abs((int)out_b - (int)quant_b) > 8) {
            printf("FAIL argb_global_opa_over_rgb565: pixel[%u] eff_alpha=%u got rgb=(%u,%u,%u) expect rgb565-rgb=(%u,%u,%u)\n",
                   (unsigned)i, eff_alpha, out_r, out_g, out_b, quant_r, quant_g, quant_b);
            return false;
        }
    }

    printf("PASS argb_global_opa_over_rgb565\n");
    return true;
}

static bool test_stretch_argb8888_global_opa_over_rgb565(ge_test_env_t *env)
{
    pixel_argb_t *src = env->src_buf;
    uint16_t *dst = env->dst_buf;
    uint8_t out_r;
    uint8_t out_g;
    uint8_t out_b;
    uint8_t expect_r;
    uint8_t expect_g;
    uint8_t expect_b;
    uint8_t quant_r;
    uint8_t quant_g;
    uint8_t quant_b;
    uint8_t eff_alpha;
    size_t i;

    for(i = 0; i < TEST_W * TEST_H; i++) {
        src[i].r = 0xF0;
        src[i].g = 0x30;
        src[i].b = 0xA0;
        src[i].a = (i & 1U) ? 0x80 : 0xC0;
        dst[i] = pack_rgb565(0x20, 0x80, 0x40);
    }

    if(!ge_stretch_blit(env, HCGE_DSPF_RGB16, HCGE_DSPF_ARGB, TEST_W * 2, TEST_W * 4, TEST_H, TEST_H, 0x80, true)) {
        return false;
    }

    for(i = 0; i < TEST_W * TEST_H; i++) {
        eff_alpha = modulate_alpha(src[i].a, 0x80);
        expect_r = mix_chan(src[i].r, 0x20, eff_alpha);
        expect_g = mix_chan(src[i].g, 0x80, eff_alpha);
        expect_b = mix_chan(src[i].b, 0x40, eff_alpha);
        unpack_rgb565(dst[i], &out_r, &out_g, &out_b);
        unpack_rgb565(pack_rgb565(expect_r, expect_g, expect_b), &quant_r, &quant_g, &quant_b);
        if(abs((int)out_r - (int)quant_r) > 8 ||
           abs((int)out_g - (int)quant_g) > 4 ||
           abs((int)out_b - (int)quant_b) > 8) {
            printf("FAIL stretch_argb_global_opa_over_rgb565: pixel[%u] eff_alpha=%u got rgb=(%u,%u,%u) expect rgb565-rgb=(%u,%u,%u)\n",
                   (unsigned)i, eff_alpha, out_r, out_g, out_b, quant_r, quant_g, quant_b);
            return false;
        }
    }

    printf("PASS stretch_argb_global_opa_over_rgb565\n");
    return true;
}

static bool test_stretch_argb8888_global_opa_over_rgb565_smooth(ge_test_env_t *env)
{
    pixel_argb_t *src = env->src_buf;
    uint16_t *dst = env->dst_buf;
    uint8_t out_r;
    uint8_t out_g;
    uint8_t out_b;
    uint8_t expect_r;
    uint8_t expect_g;
    uint8_t expect_b;
    uint8_t quant_r;
    uint8_t quant_g;
    uint8_t quant_b;
    uint8_t eff_alpha;
    size_t i;

    for(i = 0; i < TEST_W * TEST_H; i++) {
        src[i].r = 0xF0;
        src[i].g = 0x30;
        src[i].b = 0xA0;
        src[i].a = (i & 1U) ? 0x80 : 0xC0;
        dst[i] = pack_rgb565(0x20, 0x80, 0x40);
    }

    if(!ge_stretch_blit_with_render_options(env, HCGE_DSPF_RGB16, HCGE_DSPF_ARGB,
                                            TEST_W * 2, TEST_W * 4, TEST_H, TEST_H,
                                            0x80, true, HCGE_DSRO_SMOOTH_DOWNSCALE)) {
        return false;
    }

    for(i = 0; i < TEST_W * TEST_H; i++) {
        eff_alpha = modulate_alpha(src[i].a, 0x80);
        expect_r = mix_chan(src[i].r, 0x20, eff_alpha);
        expect_g = mix_chan(src[i].g, 0x80, eff_alpha);
        expect_b = mix_chan(src[i].b, 0x40, eff_alpha);
        unpack_rgb565(dst[i], &out_r, &out_g, &out_b);
        unpack_rgb565(pack_rgb565(expect_r, expect_g, expect_b), &quant_r, &quant_g, &quant_b);
        if(abs((int)out_r - (int)quant_r) > 8 ||
           abs((int)out_g - (int)quant_g) > 4 ||
           abs((int)out_b - (int)quant_b) > 8) {
            printf("FAIL stretch_argb_global_opa_over_rgb565_smooth: pixel[%u] eff_alpha=%u got rgb=(%u,%u,%u) expect rgb565-rgb=(%u,%u,%u)\n",
                   (unsigned)i, eff_alpha, out_r, out_g, out_b, quant_r, quant_g, quant_b);
            return false;
        }
    }

    printf("PASS stretch_argb_global_opa_over_rgb565_smooth\n");
    return true;
}


static bool test_argb1555_over_rgb565(ge_test_env_t *env)
{
    uint16_t *src = env->src_buf;
    uint16_t *dst = env->dst_buf;
    uint8_t out_r;
    uint8_t out_g;
    uint8_t out_b;
    uint8_t expect_r;
    uint8_t expect_g;
    uint8_t expect_b;
    uint8_t src_a;
    uint8_t src_r;
    uint8_t src_g;
    uint8_t src_b;
    uint8_t quant_r;
    uint8_t quant_g;
    uint8_t quant_b;
    size_t i;

    for(i = 0; i < TEST_W * TEST_H; i++) {
        src[i] = pack_argb1555((i & 1U) ? 0xFF : 0x00, 0xE0, 0x20, 0x80);
        dst[i] = pack_rgb565(0x10, 0x70, 0x30);
    }

    if(!ge_blit(env, HCGE_DSPF_RGB16, HCGE_DSPF_ARGB1555, TEST_W * 2, TEST_W * 2, TEST_H, TEST_H, 0xFF, true)) return false;

    for(i = 0; i < TEST_W * TEST_H; i++) {
        unpack_argb1555(src[i], &src_a, &src_r, &src_g, &src_b);
        expect_r = mix_chan(src_r, 0x10, src_a);
        expect_g = mix_chan(src_g, 0x70, src_a);
        expect_b = mix_chan(src_b, 0x30, src_a);
        unpack_rgb565(dst[i], &out_r, &out_g, &out_b);
        unpack_rgb565(pack_rgb565(expect_r, expect_g, expect_b), &quant_r, &quant_g, &quant_b);
        if(abs((int)out_r - (int)quant_r) > 8 ||
           abs((int)out_g - (int)quant_g) > 4 ||
           abs((int)out_b - (int)quant_b) > 8) {
            printf("FAIL argb1555_over_rgb565: pixel[%u] alpha=%u got rgb=(%u,%u,%u) expect rgb565-rgb=(%u,%u,%u)\n",
                   (unsigned)i, src_a, out_r, out_g, out_b, quant_r, quant_g, quant_b);
            return false;
        }
    }

    printf("PASS argb1555_over_rgb565\n");
    return true;
}

static bool test_argb1555_over_argb8888(ge_test_env_t *env)
{
    uint16_t *src = env->src_buf;
    pixel_argb_t *dst = env->dst_buf;
    uint8_t src_a;
    uint8_t src_r;
    uint8_t src_g;
    uint8_t src_b;
    pixel_argb_t bg = {.b = 0x30, .g = 0x80, .r = 0x10, .a = 0xFF};
    size_t i;

    for(i = 0; i < TEST_W * TEST_H; i++) {
        src[i] = pack_argb1555((i & 1U) ? 0xFF : 0x00, 0xE0, 0x20, 0x80);
        dst[i] = bg;
    }

    if(!ge_blit(env, HCGE_DSPF_ARGB, HCGE_DSPF_ARGB1555, TEST_W * 4, TEST_W * 2, TEST_H, TEST_H, 0xFF, true)) {
        return false;
    }

    for(i = 0; i < TEST_W * TEST_H; i++) {
        unpack_argb1555(src[i], &src_a, &src_r, &src_g, &src_b);
        if(abs((int)dst[i].r - (int)mix_chan(src_r, bg.r, src_a)) > 3 ||
           abs((int)dst[i].g - (int)mix_chan(src_g, bg.g, src_a)) > 3 ||
           abs((int)dst[i].b - (int)mix_chan(src_b, bg.b, src_a)) > 3) {
            printf("FAIL argb1555_over_argb8888: pixel[%u] alpha=%u got rgba=(%u,%u,%u,%u)\n",
                   (unsigned)i, src_a, dst[i].r, dst[i].g, dst[i].b, dst[i].a);
            return false;
        }
    }

    printf("PASS argb1555_over_argb8888\n");
    return true;
}

static bool test_argb8888_a8mask_over_rgb565(ge_test_env_t *env)
{
    pixel_argb_t *src = env->src_buf;
    uint8_t *mask = env->mask_buf;
    uint16_t *dst = env->dst_buf;
    uint8_t out_r;
    uint8_t out_g;
    uint8_t out_b;
    uint8_t expect_r;
    uint8_t expect_g;
    uint8_t expect_b;
    uint8_t quant_r;
    uint8_t quant_g;
    uint8_t quant_b;
    uint8_t bg_r;
    uint8_t bg_g;
    uint8_t bg_b;
    size_t i;

    for(i = 0; i < TEST_W * TEST_H; i++) {
        src[i].r = 0xF0;
        src[i].g = 0x40;
        src[i].b = 0x20;
        src[i].a = 0xFF;
        mask[i] = (uint8_t)((i * 255U) / (TEST_W * TEST_H - 1U));
        dst[i] = pack_rgb565(0x10, 0x70, 0xC0);
    }

    if(!ge_blit_with_a8_mask(env, HCGE_DSPF_RGB16, HCGE_DSPF_ARGB, TEST_W * 2, TEST_W * 4, TEST_H, TEST_H, 0xFF, true)) {
        return false;
    }

    unpack_rgb565(pack_rgb565(0x10, 0x70, 0xC0), &bg_r, &bg_g, &bg_b);

    for(i = 0; i < TEST_W * TEST_H; i++) {
        expect_r = mix_chan(src[i].r, bg_r, mask[i]);
        expect_g = mix_chan(src[i].g, bg_g, mask[i]);
        expect_b = mix_chan(src[i].b, bg_b, mask[i]);
        unpack_rgb565(dst[i], &out_r, &out_g, &out_b);
        unpack_rgb565(pack_rgb565(expect_r, expect_g, expect_b), &quant_r, &quant_g, &quant_b);
        if(abs((int)out_r - (int)quant_r) > 10 ||
           abs((int)out_g - (int)quant_g) > 4 ||
           abs((int)out_b - (int)quant_b) > 10) {
            printf("FAIL argb_a8mask_over_rgb565: pixel[%u] mask=%u got rgb=(%u,%u,%u) expect rgb565-rgb=(%u,%u,%u)\n",
                   (unsigned)i, mask[i], out_r, out_g, out_b, quant_r, quant_g, quant_b);
            return false;
        }
    }

    printf("PASS argb_a8mask_over_rgb565\n");
    return true;
}

static bool test_rgb565_a8mask_over_argb8888(ge_test_env_t *env)
{
    uint16_t *src = env->src_buf;
    uint8_t *mask = env->mask_buf;
    pixel_argb_t *dst = env->dst_buf;
    uint8_t src_r;
    uint8_t src_g;
    uint8_t src_b;
    pixel_argb_t bg = {.b = 0xC0, .g = 0x70, .r = 0x10, .a = 0xFF};
    size_t i;

    for(i = 0; i < TEST_W * TEST_H; i++) {
        src[i] = pack_rgb565(0xF0, 0x40, 0x20);
        mask[i] = (uint8_t)((i * 255U) / (TEST_W * TEST_H - 1U));
        dst[i] = bg;
    }

    if(!ge_blit_with_a8_mask(env, HCGE_DSPF_ARGB, HCGE_DSPF_RGB16, TEST_W * 4, TEST_W * 2, TEST_H, TEST_H, 0xFF, false)) {
        return false;
    }

    for(i = 0; i < TEST_W * TEST_H; i++) {
        unpack_rgb565(src[i], &src_r, &src_g, &src_b);
        if(abs((int)dst[i].r - (int)mix_chan(src_r, bg.r, mask[i])) > 3 ||
           abs((int)dst[i].g - (int)mix_chan(src_g, bg.g, mask[i])) > 3 ||
           abs((int)dst[i].b - (int)mix_chan(src_b, bg.b, mask[i])) > 3) {
            printf("FAIL rgb565_a8mask_over_argb8888: pixel[%u] mask=%u got rgba=(%u,%u,%u,%u)\n",
                   (unsigned)i, mask[i], dst[i].r, dst[i].g, dst[i].b, dst[i].a);
            return false;
        }
    }

    printf("PASS rgb565_a8mask_over_argb8888\n");
    return true;
}

static bool test_argb8888_a8mask_over_argb8888(ge_test_env_t *env)
{
    pixel_argb_t *src = env->src_buf;
    uint8_t *mask = env->mask_buf;
    pixel_argb_t *dst = env->dst_buf;
    pixel_argb_t bg = {.b = 0xC0, .g = 0x70, .r = 0x10, .a = 0xFF};
    size_t i;

    for(i = 0; i < TEST_W * TEST_H; i++) {
        src[i].r = 0xF0;
        src[i].g = 0x40;
        src[i].b = 0x20;
        src[i].a = 0xFF;
        mask[i] = (uint8_t)((i * 255U) / (TEST_W * TEST_H - 1U));
        dst[i] = bg;
    }

    if(!ge_blit_with_a8_mask(env, HCGE_DSPF_ARGB, HCGE_DSPF_ARGB, TEST_W * 4, TEST_W * 4, TEST_H, TEST_H, 0xFF, false)) {
        return false;
    }

    for(i = 0; i < TEST_W * TEST_H; i++) {
        if(abs((int)dst[i].r - (int)mix_chan(src[i].r, bg.r, mask[i])) > 3 ||
           abs((int)dst[i].g - (int)mix_chan(src[i].g, bg.g, mask[i])) > 3 ||
           abs((int)dst[i].b - (int)mix_chan(src[i].b, bg.b, mask[i])) > 3) {
            printf("FAIL argb_a8mask_over_argb8888: pixel[%u] mask=%u got rgba=(%u,%u,%u,%u)\n",
                   (unsigned)i, mask[i], dst[i].r, dst[i].g, dst[i].b, dst[i].a);
            return false;
        }
    }

    printf("PASS argb_a8mask_over_argb8888\n");
    return true;
}

static bool test_glyph_like_a8mask_over_argb8888(ge_test_env_t *env)
{
    pixel_argb_t *src = env->src_buf;
    uint8_t *mask = env->mask_buf;
    pixel_argb_t *dst = env->dst_buf;
    pixel_argb_t bg = {.b = 0x60, .g = 0x50, .r = 0x40, .a = 0xFF};
    static const uint8_t glyph_mask[TEST_W * TEST_H] = {
        0x00, 0x40, 0x00, 0x00,
        0x00, 0xC0, 0x20, 0x00,
        0x10, 0xFF, 0x60, 0x00,
        0x00, 0x80, 0x00, 0x00,
    };
    size_t i;

    for(i = 0; i < TEST_W * TEST_H; i++) {
        src[i].r = 0xF8;
        src[i].g = 0xF8;
        src[i].b = 0xF8;
        src[i].a = 0xFF;
        mask[i] = glyph_mask[i];
        dst[i] = bg;
    }

    if(!ge_blit_with_a8_mask(env, HCGE_DSPF_ARGB, HCGE_DSPF_ARGB, TEST_W * 4, TEST_W * 4, TEST_H, TEST_H, 0xFF, false)) {
        return false;
    }

    for(i = 0; i < TEST_W * TEST_H; i++) {
        if(abs((int)dst[i].r - (int)mix_chan(src[i].r, bg.r, mask[i])) > 3 ||
           abs((int)dst[i].g - (int)mix_chan(src[i].g, bg.g, mask[i])) > 3 ||
           abs((int)dst[i].b - (int)mix_chan(src[i].b, bg.b, mask[i])) > 3) {
            printf("FAIL glyph_a8mask_over_argb8888: pixel[%u] mask=%u got rgba=(%u,%u,%u,%u)\n",
                   (unsigned)i, mask[i], dst[i].r, dst[i].g, dst[i].b, dst[i].a);
            return false;
        }
    }

    printf("PASS glyph_a8mask_over_argb8888\n");
    return true;
}

static bool test_argb4444_over_argb8888(ge_test_env_t *env)
{
    uint16_t *src = env->src_buf;
    pixel_argb_t *dst = env->dst_buf;
    uint8_t src_a;
    uint8_t src_r;
    uint8_t src_g;
    uint8_t src_b;
    pixel_argb_t bg = {.b = 0x10, .g = 0x90, .r = 0x20, .a = 0xFF};
    size_t i;

    for(i = 0; i < TEST_W * TEST_H; i++) {
        uint8_t alpha = (uint8_t)((i % 4U) * 0x50U);
        src[i] = pack_argb4444(alpha, 0xD0, 0x40, 0xB0);
        dst[i] = bg;
    }

    if(!ge_blit(env, HCGE_DSPF_ARGB, HCGE_DSPF_ARGB4444, TEST_W * 4, TEST_W * 2, TEST_H, TEST_H, 0xFF, true)) return false;

    for(i = 0; i < TEST_W * TEST_H; i++) {
        unpack_argb4444(src[i], &src_a, &src_r, &src_g, &src_b);
        if(abs((int)dst[i].r - (int)mix_chan(src_r, bg.r, src_a)) > 3 ||
           abs((int)dst[i].g - (int)mix_chan(src_g, bg.g, src_a)) > 3 ||
           abs((int)dst[i].b - (int)mix_chan(src_b, bg.b, src_a)) > 3) {
            printf("FAIL argb4444_over_argb8888: pixel[%u] alpha=%u got rgba=(%u,%u,%u,%u)\n",
                   (unsigned)i, src_a, dst[i].r, dst[i].g, dst[i].b, dst[i].a);
            return false;
        }
    }

    printf("PASS argb4444_over_argb8888\n");
    return true;
}

#ifdef __HCRTOS__
int hcge_alpha_blend_test_main(int argc, char **argv)
#else
int main(int argc, char **argv)
#endif
{
    ge_test_env_t env;
    bool ok;
    (void)argc;
    (void)argv;

    if(!init_env(&env)) {
        printf("FAIL init_env\n");
        return -1;
    }

    ok = true;
    ok = test_fill_half_opa_black_bug(&env) && ok;
    ok = test_argb8888_over_argb8888(&env) && ok;
    ok = test_argb8888_global_opa_over_argb8888(&env) && ok;
    ok = test_stretch_argb8888_global_opa_over_argb8888(&env) && ok;
    ok = test_stretch_argb8888_global_opa_over_argb8888_smooth(&env) && ok;
    ok = test_argb8888_partial_rect_over_argb8888(&env) && ok;
    ok = test_argb8888_clipped_over_argb8888(&env) && ok;
    ok = test_argb8888_offset_blit_over_argb8888(&env) && ok;
    ok = test_argb8888_matrix_translate_over_argb8888(&env) && ok;
    ok = test_argb8888_over_rgb565(&env) && ok;
    ok = test_argb8888_global_opa_over_rgb565(&env) && ok;
    ok = test_stretch_argb8888_global_opa_over_rgb565(&env) && ok;
    ok = test_stretch_argb8888_global_opa_over_rgb565_smooth(&env) && ok;
    ok = test_argb1555_over_rgb565(&env) && ok;
    ok = test_argb1555_over_argb8888(&env) && ok;
    ok = test_argb8888_a8mask_over_rgb565(&env) && ok;
    ok = test_rgb565_a8mask_over_argb8888(&env) && ok;
    ok = test_argb8888_a8mask_over_argb8888(&env) && ok;
    ok = test_glyph_like_a8mask_over_argb8888(&env) && ok;
    ok = test_argb4444_over_argb8888(&env) && ok;

    deinit_env(&env);
    return ok ? 0 : -1;
}

#ifdef __HCRTOS__
#include <kernel/lib/console.h>
CONSOLE_CMD(alpha_blend, "ge", hcge_alpha_blend_test_main, CONSOLE_CMD_MODE_SELF, "alpha blend test")
#endif
