/**
 * @file lv_hc_png.c
 *
 */

/*********************
 *      INCLUDES
 *********************/
#include "../src/draw/lv_image_decoder_private.h"
#include "../src/core/lv_global.h"
#include "lvgl.h"
#if LV_HC_USE_LIBPNG2

#include "lv_hc_png.h"
#if !LV_HC_USE_HWPNG
#include <src/libs/lodepng/lodepng.h>
#endif
#include <stdlib.h>

#if LV_HC_USE_HWPNG
#include <hcpng/png_api.h>
#endif

/*********************
 *      DEFINES
 *********************/

#define DECODER_NAME    "HC_PNG"

#define image_cache_draw_buf_handlers &(LV_GLOBAL_DEFAULT()->image_cache_draw_buf_handlers)

/**********************
 *  STATIC PROTOTYPES
 **********************/
static lv_result_t decoder_info(lv_image_decoder_t * decoder, lv_image_decoder_dsc_t * dsc, lv_image_header_t * header);
static lv_result_t decoder_open(lv_image_decoder_t * decoder, lv_image_decoder_dsc_t * dsc);
static void decoder_close(lv_image_decoder_t * decoder, lv_image_decoder_dsc_t * dsc);
static void convert_color_depth(uint8_t * img, uint32_t px_cnt);
static bool is_png_path_data(const uint8_t * data);
static lv_result_t read_png_header_from_file(const char * fn, lv_image_header_t * header);
static lv_draw_buf_t * decode_png_data(const uint8_t * png_data, size_t png_data_size);
static lv_draw_buf_t * decode_png_file(const char * fn);
static void *lv_hcpng_mem_alloc(void *ctx, size_t size);
static uint8_t * alloc_file(const char * fn, size_t * size);

/**********************
 *   GLOBAL FUNCTIONS
 **********************/

void lv_hc_png_init(void)
{
    lv_image_decoder_t * dec = lv_image_decoder_create();
    lv_image_decoder_set_info_cb(dec, decoder_info);
    lv_image_decoder_set_open_cb(dec, decoder_open);
    lv_image_decoder_set_close_cb(dec, decoder_close);

    dec->name = DECODER_NAME;

#if LV_HC_USE_HWPNG
    int ret = hcpng_open();
#endif
}

/**********************
 *   STATIC FUNCTIONS
 **********************/

static lv_result_t decoder_info(lv_image_decoder_t * decoder, lv_image_decoder_dsc_t * dsc, lv_image_header_t * header)
{
    LV_UNUSED(decoder);

    static const uint8_t magic[] = {0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a};
    uint32_t * size = NULL;
    uint8_t buf[24];

    if(dsc->src_type == LV_IMAGE_SRC_FILE) {
        uint32_t rn = 0;
        lv_fs_read(&dsc->file, buf, sizeof(buf), &rn);
        if(rn != sizeof(buf)) return LV_RESULT_INVALID;
        if(lv_memcmp(buf, magic, sizeof(magic)) != 0) return LV_RESULT_INVALID;
        size = (uint32_t *)&buf[16];
    }
    else if(dsc->src_type == LV_IMAGE_SRC_VARIABLE) {
        const lv_image_dsc_t * img_dsc = dsc->src;
        if(img_dsc == NULL || img_dsc->data == NULL) return LV_RESULT_INVALID;

        if(is_png_path_data(img_dsc->data)) {
            return read_png_header_from_file((const char *)img_dsc->data, header);
        }

        if(img_dsc->data_size < sizeof(buf)) return LV_RESULT_INVALID;
        if(lv_memcmp(img_dsc->data, magic, sizeof(magic)) != 0) return LV_RESULT_INVALID;
        size = ((uint32_t *)img_dsc->data) + 4;
    }
    else {
        return LV_RESULT_INVALID;
    }

    header->cf = LV_COLOR_FORMAT_ARGB8888;
    header->w = (int32_t)((size[0] & 0xff000000) >> 24) + ((size[0] & 0x00ff0000) >> 8);
    header->h = (int32_t)((size[1] & 0xff000000) >> 24) + ((size[1] & 0x00ff0000) >> 8);

    return LV_RESULT_OK;
}

static lv_result_t decoder_open(lv_image_decoder_t * decoder, lv_image_decoder_dsc_t * dsc)
{
    LV_PROFILER_DECODER_BEGIN_TAG("lv_hc_png_decoder_open");

    lv_draw_buf_t * decoded = NULL;

    if(dsc->src_type == LV_IMAGE_SRC_FILE) {
        decoded = decode_png_file((const char *)dsc->src);
    }
    else if(dsc->src_type == LV_IMAGE_SRC_VARIABLE) {
        const lv_image_dsc_t * img_dsc = dsc->src;
        if(img_dsc == NULL || img_dsc->data == NULL) {
            LV_PROFILER_DECODER_END_TAG("lv_hc_png_decoder_open");
            return LV_RESULT_INVALID;
        }

        if(is_png_path_data(img_dsc->data)) {
            decoded = decode_png_file((const char *)img_dsc->data);
        }
        else {
            decoded = decode_png_data(img_dsc->data, img_dsc->data_size);
        }
    }
    else {
        LV_PROFILER_DECODER_END_TAG("lv_hc_png_decoder_open");
        return LV_RESULT_INVALID;
    }

    if(decoded == NULL) {
        LV_PROFILER_DECODER_END_TAG("lv_hc_png_decoder_open");
        return LV_RESULT_INVALID;
    }

    lv_draw_buf_t * adjusted = lv_image_decoder_post_process(dsc, decoded);
    if(adjusted == NULL) {
        lv_draw_buf_destroy(decoded);
        LV_PROFILER_DECODER_END_TAG("lv_hc_png_decoder_open");
        return LV_RESULT_INVALID;
    }

    if(adjusted != decoded) {
        lv_draw_buf_destroy(decoded);
        decoded = adjusted;
    }

    dsc->decoded = decoded;

    if(dsc->args.no_cache || !lv_image_cache_is_enabled()) {
        LV_PROFILER_DECODER_END_TAG("lv_hc_png_decoder_open");
        return LV_RESULT_OK;
    }

    lv_image_cache_data_t search_key;
    search_key.src_type = dsc->src_type;
    search_key.src = dsc->src;
    search_key.slot.size = decoded->data_size;

    lv_cache_entry_t * entry = lv_image_decoder_add_to_cache(decoder, &search_key, decoded, NULL);
    if(entry == NULL) {
        LV_LOG_WARN("hc_png cache add failed, fallback to no-cache path");
        dsc->args.no_cache = true;
        LV_PROFILER_DECODER_END_TAG("lv_hc_png_decoder_open");
        return LV_RESULT_OK;
    }

    dsc->cache_entry = entry;
    LV_PROFILER_DECODER_END_TAG("lv_hc_png_decoder_open");
    return LV_RESULT_OK;
}

static void decoder_close(lv_image_decoder_t * decoder, lv_image_decoder_dsc_t * dsc)
{
    LV_UNUSED(decoder);

    if(dsc->args.no_cache || !lv_image_cache_is_enabled() || dsc->cache_entry == NULL) {
        lv_draw_buf_destroy((lv_draw_buf_t *)dsc->decoded);
    }
}

static bool is_png_path_data(const uint8_t * data)
{
    if(data == NULL) return false;

    return data[0] >= 'A' && data[0] <= 'Z' && data[1] == ':';
}

static lv_result_t read_png_header_from_file(const char * fn, lv_image_header_t * header)
{
    uint8_t buf[24];
    static const uint8_t magic[] = {0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a};
    lv_fs_file_t f;
    lv_fs_res_t res;
    uint32_t rn = 0;
    uint32_t * size;

    res = lv_fs_open(&f, fn, LV_FS_MODE_RD);
    if(res != LV_FS_RES_OK) return LV_RESULT_INVALID;

    res = lv_fs_read(&f, buf, sizeof(buf), &rn);
    lv_fs_close(&f);
    if(res != LV_FS_RES_OK || rn != sizeof(buf)) return LV_RESULT_INVALID;
    if(lv_memcmp(buf, magic, sizeof(magic)) != 0) return LV_RESULT_INVALID;

    size = (uint32_t *)&buf[16];
    header->cf = LV_COLOR_FORMAT_ARGB8888;
    header->w = (int32_t)((size[0] & 0xff000000) >> 24) + ((size[0] & 0x00ff0000) >> 8);
    header->h = (int32_t)((size[1] & 0xff000000) >> 24) + ((size[1] & 0x00ff0000) >> 8);

    return LV_RESULT_OK;
}

static lv_draw_buf_t * decode_png_file(const char * fn)
{
    uint8_t * png_data = NULL;
    size_t png_data_size = 0;

    png_data = alloc_file(fn, &png_data_size);
    if(png_data == NULL) return NULL;

    lv_draw_buf_t * decoded = decode_png_data(png_data, png_data_size);
    lv_free(png_data);
    return decoded;
}

static lv_draw_buf_t * decode_png_data(const uint8_t * png_data, size_t png_data_size)
{
    unsigned error;
    unsigned png_width = 0;
    unsigned png_height = 0;
    lv_draw_buf_t * decoded = NULL;

#if LV_HC_USE_HWPNG
    uint8_t * img_data = NULL;
#endif

    if(png_data == NULL || png_data_size == 0) return NULL;

#if LV_HC_USE_HWPNG
#if LV_HC_USE_G2D
    hc_g2d_sync_locked();
#endif
    hcpng_opts_t opts;
    lv_memzero(&opts, sizeof(opts));
    opts.ofmt = PIXEL_OUTPUT_FORMAT_ARGB8888;
    opts.alloc_cb = lv_hcpng_mem_alloc;

    error = hcpng_dec(&img_data, &png_width, &png_height, png_data, png_data_size, &opts);
    if(error == PNG_OK && img_data != NULL) {
        decoded = lv_draw_buf_create_ex(image_cache_draw_buf_handlers, png_width, png_height, LV_COLOR_FORMAT_ARGB8888,
                                        4 * png_width);
        if(decoded == NULL) {
            free(img_data);
            return NULL;
        }

        lv_memcpy(decoded->data, img_data, 4U * png_width * png_height);
        free(img_data);
    }
    else {
        if(img_data != NULL) free(img_data);
        LV_LOG_WARN("hcpng decode error %u", error);
    }
#else

    if(decoded == NULL) {
        error = lodepng_decode32((unsigned char **)&decoded, &png_width, &png_height, png_data, png_data_size);
        if(error) {
            if(decoded != NULL) lv_draw_buf_destroy(decoded);
            LV_LOG_WARN("lodepng decode error %u", error);
            return NULL;
        }
    }

    convert_color_depth(decoded->data, png_width * png_height);
#endif

    return decoded;
}

static void convert_color_depth(uint8_t * img, uint32_t px_cnt)
{
    lv_color32_t * img_argb = (lv_color32_t *)img;
    uint32_t i;

    for(i = 0; i < px_cnt; i++) {
        uint8_t blue = img_argb[i].blue;
        img_argb[i].blue = img_argb[i].red;
        img_argb[i].red = blue;
    }
}

static void *lv_hcpng_mem_alloc(void *ctx, size_t size)
{
        return malloc(size);
}

static uint8_t * alloc_file(const char * fn, size_t * size)
{
    uint8_t * data = NULL;
    lv_fs_file_t f;
    lv_fs_res_t res;
    uint32_t data_size = 0;
    uint32_t rn = 0;

    *size = 0;

    res = lv_fs_open(&f, fn, LV_FS_MODE_RD);
    if(res != LV_FS_RES_OK) {
        LV_LOG_WARN("can't open %s", fn);
        return NULL;
    }

    res = lv_fs_seek(&f, 0, LV_FS_SEEK_END);
    if(res != LV_FS_RES_OK) goto failed;

    res = lv_fs_tell(&f, &data_size);
    if(res != LV_FS_RES_OK) goto failed;

    res = lv_fs_seek(&f, 0, LV_FS_SEEK_SET);
    if(res != LV_FS_RES_OK) goto failed;

    data = lv_malloc(data_size);
    if(data == NULL) {
        LV_LOG_WARN("malloc failed for %s", fn);
        goto failed;
    }

    res = lv_fs_read(&f, data, data_size, &rn);
    if(res != LV_FS_RES_OK || rn != data_size) {
        LV_LOG_WARN("read file failed %s", fn);
        lv_free(data);
        data = NULL;
        goto failed;
    }

    *size = data_size;

failed:
    lv_fs_close(&f);
    return data;
}
#endif /* LV_HC_USE_LIBPNG2 */
