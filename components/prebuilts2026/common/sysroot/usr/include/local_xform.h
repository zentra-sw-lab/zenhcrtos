/*  HICHIP CONFIDENTIAL
 *
 *    Copyright (C) Hichip Semiconductor
 *    All Rights Reserved
 *
 *  Unauthorized copying of this file, via any medium is strictly prohibited.
 *  If you encounter this file and do not have permission, please contact
 *  the copyright holders and delete this file.
 */

#ifndef HICHIP_IMAGE_PP_LOCAL_XFORM_H
#define HICHIP_IMAGE_PP_LOCAL_XFORM_H

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include <hcuapi/pixfmt.h>
#include <hcuapi/vidmp.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum LxfPicFitMode {
    LXF_PFM_FIT,
    LXF_PFM_FILL,
    LXF_PFM_CENTER,
    LXF_PFM_STRETCH,
} LxfPicFitMode;

#define LXF_MAX_N_CONTEXT 4

typedef struct LxfContext {
    float max_up_scaling_ratio;
    uint16_t bg_definition;
    int8_t scaling_filter_y_taps;
    int8_t scaling_filter_c_taps;
    uint8_t geo_flag;
    uint16_t disp_width; // TODO
    uint16_t disp_height; // TODO
    LxfPicFitMode (*eval_pic_fit_mode)(int disp_width, int disp_height, int pic_width, int pic_height);
    //
    void *mm_opaque; // memory management opaque
    void *(*malloc)(void *mm_opaque, size_t size);
    void *(*malloc_aligned)(void *mm_opaque, size_t size, int alignment);
    // malloc_framebuf?
    void (*free)(void *mm_opaque, void*);
} LxfContext;

/// @return default LXF context
LxfContext *lxf_ctx_default(void);
LxfContext *lxf_ctx_create(void);

// int lxf_ctx_set_max_up_scaling(LxfContext *ctx, float ratio);
// int lxf_ctx_set_bg_definition(LxfContext *ctx, int def);
// int lxf_ctx_set_scaling_filter_taps(LxfContext *ctx, int y_taps, int c_taps);
// int lxf_ctx_set_post_geo_transform(LxfContext *ctx);
// int lxf_ctx_set_transpose_buf(LxfContext *ctx);

#define LXF_KNOB_FLIP_H_BIT         0
#define LXF_KNOB_FLIP_V_BIT         1
#define LXF_KNOB_TRANSPOSE_BIT      2
#define LXF_KNOB_DISP_SIZE_BUF_BIT  3
#define LXF_KNOB_FILL_BG_BIT        4
#define LXF_KNOB_CACHE_CROP_OUT_BIT 5
#define LXF_KNOB_OUT_BGRA_BIT       6

#define LXF_DEFINE_KNOB(knob_name)  \
    LXF_KNOB_ ## knob_name = 1u << LXF_KNOB_ ## knob_name ## _BIT

enum {
    LXF_DEFINE_KNOB(FLIP_H),
    LXF_DEFINE_KNOB(FLIP_V),
    LXF_DEFINE_KNOB(TRANSPOSE),
    LXF_DEFINE_KNOB(DISP_SIZE_BUF),
    LXF_DEFINE_KNOB(FILL_BG),
    LXF_DEFINE_KNOB(CACHE_CROP_OUT),
    LXF_DEFINE_KNOB(OUT_BGRA),
};

#define LXF_KNOB_GEO_MASK   (LXF_KNOB_FLIP_H | LXF_KNOB_FLIP_V | LXF_KNOB_TRANSPOSE)

typedef struct Lxf Lxf;

typedef struct LxfRect {
    int x, y, w, h;
} LxfRect;

typedef struct VFrameParam {
    int pix_fmt;
    int width;
    int height;
    int coded_width;
    int coded_height;
    LxfRect viewport; // viewport on display to show picture
    LxfRect cropping; // cropping from picture to show
} VFrameParam;

// FIXME decouple from ffmpeg
typedef struct AVFrame AVFrame;
typedef struct AVCodecContext AVCodecContext;

void lxf_crop_nv12(void *ysrc, void *csrc, void *ydst, void *cdst,
	int y_src_stride, int c_src_stride, int y_dst_stride, int c_dst_stride,
	int src_width, int src_height, int render_width, int render_height);

/**
 * @addtogroup lxf_common_api
 * LXF common API that apply to YUV block, raster, and PNG-i modes
 * @{
 */
void lxf_free(Lxf **lxf);

/**
 * @brief Starts a frame for processing.
 *
 * @param lxf
 * @param width
 * @param height
 * @param data point to NV12 luma and chroma buffer
 * @param linesize
 */
void lxf_start_frame(Lxf *lxf,
                     int width, int height,
                     uint8_t *const data[2], const int linesize[2]);

/**
 * @brief Ends a frame. All processing required for the frame buffer
 *  shall be finished after the call.
 */
void lxf_end_frame(Lxf *lxf);
/// @}

/**
 * @addtogroup lxf_yuv_block
 * LXF YUV block mode API
 * @{
 */
Lxf *lxf_ctx_create_yuv_blk_lxf(LxfContext *ctx,
        int src_width, int src_height, int chroma_w_rshift, int chroma_h_rshift,
        int n_components, int block_size_log2,
        const LxfRect *cropping, const LxfRect *viewport, uint32_t knobs);

int lxf_start_block_row(Lxf *lxf, int component, int block_y, uint8_t **ptr, int *linesize);
void lxf_end_block_row(Lxf *lxf, int component, int block_y);
/// @}

/**
 * @addtogroup lxf_raster_api
 * @{
 */
Lxf *lxf_ctx_create_raster_lxf(LxfContext *ctx,
        int n_components, int bits_per_pixel, int indexed,
        int src_width, int src_height,
        const LxfRect *cropping, const LxfRect *viewport, uint32_t knobs);

Lxf *lxf_ctx_create_raster_lxf2(LxfContext *ctx, enum FFPixelFormat pixfmt,
        int n_components, int bits_per_pixel, int indexed,
        int src_width, int src_height,
        const LxfRect *cropping, const LxfRect *viewport, uint32_t knobs);


void lxf_feed_row(Lxf *lxf, int y, const uint8_t *data);
/// @}

/**
 * @addtogroup lxf_png_i_api
 * LXF PNG interlaced mode API
 * @{
 */
Lxf *lxf_ctx_create_png_i_lxf(LxfContext *ctx,
        int n_components, int bits_per_pixel, int indexed,
        int src_width, int src_height,
        const LxfRect *cropping, const LxfRect *viewport, uint32_t knobs);

void init_png_put_ctx(Lxf *lxf);
void lxf_feed_png_i_row(Lxf *lxf, int pass, int y, const uint8_t *data);
/// @}

/**
 * @param palette in ((A << 24) | (R << 16) | (G << 8) | B) format
 * @addtogroup lxf_raster_api
 * @addtogroup lxf_png_i_api
 */
void lxf_set_palette(Lxf *lxf, const uint32_t *palette, int n);

//////

enum LxfGeoTransform {
    LXF_GEO_TRANSFORM_FLIP_H,
    LXF_GEO_TRANSFORM_FLIP_V,
    LXF_GEO_TRANSFORM_ROT_0,
    LXF_GEO_TRANSFORM_ROT_90_CW,
    LXF_GEO_TRANSFORM_ROT_180_CW,
    LXF_GEO_TRANSFORM_ROT_270_CW,
    LXF_GEO_TRANSFORM_ROT_90_CCW,
    LXF_GEO_TRANSFORM_ROT_180_CCW,
    LXF_GEO_TRANSFORM_ROT_270_CCW,
};

/**
 * @brief Translate geometry transform operation into transform flag
 * @param flag LXF geometry transform flag, shall be initialized to 0
 * @return LXF geometry transform flag, or -1 if failed.
 */
int lxf_translate_geo_transform(int flag, enum LxfGeoTransform xfrom);

/**
 * @brief Translate clockwise rotation into transform flag
 * @param flag LXF geometry transform flag, shall be initialized to 0
 * @return LXF geometry transform flag, or -1 if failed.
 */
int lxf_rotate_clockwise(uint32_t flag, rotate_type_e rotate_type);

/**
 * @brief Translate flip horizontal into transform flag
 * @param flag LXF geometry transform flag, shall be initialized to 0
 * @return LXF geometry transform flag, or -1 if failed.
 */
uint32_t lxf_flip_horizontal(uint32_t flag);

/**
 * @brief Translate flip vertical into transform flag
 * @param flag LXF geometry transform flag, shall be initialized to 0
 * @return LXF geometry transform flag, or -1 if failed.
 */
uint32_t lxf_flip_vertical(uint32_t flag);

uint32_t lxf_concat_geo_transform(uint32_t flag, uint32_t next);

typedef struct LineSource {
    void *opaque;
    const uint8_t *(*fetch)(void *, int);
    void (*release)(void *, const uint8_t*);
} LineSource;

#ifdef __cplusplus
}
#endif

#endif // HICHIP_IMAGE_PP_LOCAL_XFORM_H
