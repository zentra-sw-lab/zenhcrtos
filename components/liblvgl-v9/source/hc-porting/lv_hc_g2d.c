/**
 * @file lv_hc_g2d.c
 */

/*********************
 *      INCLUDES
 *********************/
#include "lv_hc_g2d.h"

#if LV_HC_USE_G2D

#include "draw/lv_draw_image_private.h"
#include "draw/lv_image_decoder_private.h"
#include "draw/sw/lv_draw_sw.h"
#include "draw/sw/blend/lv_draw_sw_blend_private.h"
#include "draw/sw/lv_draw_sw_mask_private.h"
#include "misc/lv_area_private.h"
#include "misc/lv_math.h"
#include "stdlib/lv_mem.h"
#include <limits.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define LV_HC_G2D_DEBUG 0

#if LV_HC_G2D_DEBUG
#define LV_LOG_INFO(fmt, ...) printf("[g2d]"fmt"\r\n", ##__VA_ARGS__)
#define LV_LOG_ERROR(fmt, ...) printf("[g2d]"fmt"\r\n", ##__VA_ARGS__)
#define LV_LOG_WARN(fmt, ...) printf("[g2d]"fmt"\r\n", ##__VA_ARGS__)
#endif

/*********************
 *      DEFINES
 *********************/

#define DRAW_UNIT_ID_HC_G2D  11

#ifndef LV_HC_G2D_MIN_TASK_AREA
#define LV_HC_G2D_MIN_TASK_AREA 120
#endif

#ifndef LV_HC_G2D_CACHE_SAFE_OVERWRITE
#define LV_HC_G2D_CACHE_SAFE_OVERWRITE 1
#endif

#ifndef LV_HC_G2D_USE_DRAW_UNIT
#define LV_HC_G2D_USE_DRAW_UNIT 1
#endif

#ifndef LV_HC_G2D_USE_MATRIX_TRANSFORM
#define LV_HC_G2D_USE_MATRIX_TRANSFORM 1
#endif

#ifndef LV_HC_G2D_ASYNC_ROOT_RMW
#define LV_HC_G2D_ASYNC_ROOT_RMW 0
#endif

/* Temporary sync-only test mode: keep the G2D draw unit, but execute accepted
 * hardware tasks inline from dispatch instead of using the render thread. */
#ifndef LV_HC_G2D_FORCE_SYNC
#define LV_HC_G2D_FORCE_SYNC 0
#endif

#ifndef LV_HC_G2D_ROUND_MASK_CACHE_SIZE
#define LV_HC_G2D_ROUND_MASK_CACHE_SIZE 12
#endif

#ifndef LV_HC_G2D_ROUND_MASK_CACHE_MAX_BYTES
#define LV_HC_G2D_ROUND_MASK_CACHE_MAX_BYTES (256U * 1024U)
#endif

#ifndef LV_HC_G2D_ROUND_MASK_CACHE_MAX_SINGLE_BYTES
#define LV_HC_G2D_ROUND_MASK_CACHE_MAX_SINGLE_BYTES (LV_HC_G2D_ROUND_MASK_CACHE_MAX_BYTES / 2U)
#endif

#ifndef LV_HC_G2D_ROUND_MASK_LOG_PERIOD
#define LV_HC_G2D_ROUND_MASK_LOG_PERIOD 64
#endif

#define HC_G2D_ROUND_MASK_STRIDE_ALIGN (HC_MEM_ALIGN_MASK + 1U)

#if LV_HC_G2D_USE_MATRIX_TRANSFORM
#define HC_G2D_MATRIX_ONE (1 << 16)
#endif

/**********************
 *      TYPEDEFS
 **********************/

typedef enum {
	HC_G2D_ACCESS_OVERWRITE = 0,
	HC_G2D_ACCESS_RMW,
} hc_g2d_dst_access_t;

typedef enum {
	HC_G2D_TARGET_ROOT_ARGB8888 = 0,
	HC_G2D_TARGET_CHILD_LAYER,
	HC_G2D_TARGET_OTHER,
} hc_g2d_target_class_t;

typedef enum {
	HC_G2D_EXEC_ASYNC = 0,
	HC_G2D_EXEC_SYNC,
	HC_G2D_EXEC_FALLBACK,
} hc_g2d_exec_policy_t;

typedef struct {
	void * base;
	unsigned long phys;
	uint32_t check_size;
	uint32_t align_offset;
	lv_coord_t x_offset_px;
	uint32_t pitch;
	uint32_t width;
	uint32_t height;
} hc_g2d_surface_view_t;

typedef struct {
	bool used;
	lv_coord_t w;
	lv_coord_t h;
	lv_coord_t stride;
	int32_t radius;
	uint8_t * buf;
	uint32_t size;
	uint32_t last_used;
	uint32_t ref_cnt; /* Pinned after get until the GE blit path calls put. */
} hc_g2d_round_mask_cache_entry_t;

#define HC_G2D_AREA_FMT "(%d,%d)-(%d,%d) %dx%d"
#define HC_G2D_AREA_ARGS(a) (int)(a)->x1, (int)(a)->y1, (int)(a)->x2, (int)(a)->y2, \
			    (int)lv_area_get_width(a), (int)lv_area_get_height(a)

/**********************
 *  STATIC PROTOTYPES
 **********************/

static const char * hc_g2d_task_type_str(lv_draw_task_type_t type);
static const char * hc_g2d_target_class_str(hc_g2d_target_class_t target_class);
static const char * hc_g2d_dst_access_str(hc_g2d_dst_access_t access);
static const char * hc_g2d_exec_policy_str(hc_g2d_exec_policy_t policy);
static const char * hc_g2d_cf_str(lv_color_format_t cf);
static const char * hc_g2d_ge_fmt_str(HCGESurfacePixelFormat fmt);
static const char * hc_g2d_blend_mode_str(HCGESurfaceBlendMode mode);
static const char * hc_g2d_image_dsc_reject_reason(const lv_draw_image_dsc_t * draw_dsc, bool is_layer);
static bool hc_g2d_can_clip_radius_mask_image(const lv_draw_image_dsc_t * draw_dsc, bool is_layer);
static const char * hc_g2d_can_blend_with_dest_reject_reason(lv_color_format_t dest_cf,
							      const lv_draw_image_dsc_t * draw_dsc, bool is_layer);

static int32_t hc_g2d_evaluate_cb(lv_draw_unit_t * draw_unit, lv_draw_task_t * task);
static int32_t hc_g2d_dispatch_cb(lv_draw_unit_t * draw_unit, lv_layer_t * layer);
static int32_t hc_g2d_delete_cb(lv_draw_unit_t * draw_unit);
static int32_t hc_g2d_wait_for_finish_cb(lv_draw_unit_t * draw_unit);

static void hc_g2d_execute(lv_draw_task_t * task);
#if !LV_HC_G2D_FORCE_SYNC
static void * hc_g2d_render_thread_cb(void * arg);
#endif
static void hc_g2d_fill(lv_draw_task_t * task, const lv_draw_fill_dsc_t * draw_dsc);
static void hc_g2d_image(lv_draw_task_t * task, const lv_draw_image_dsc_t * draw_dsc, const lv_area_t * coords);
static void hc_g2d_layer(lv_draw_task_t * task, const lv_draw_image_dsc_t * draw_dsc, const lv_area_t * coords);
static void hc_g2d_image_core_cb(lv_draw_task_t * task, const lv_draw_image_dsc_t * draw_dsc,
				 const lv_image_decoder_dsc_t * decoder_dsc, lv_draw_image_sup_t * sup,
				 const lv_area_t * img_coords, const lv_area_t * clipped_img_area);
static bool hc_g2d_blit_clip_radius_mask(lv_draw_task_t * task, const lv_draw_image_dsc_t * draw_dsc,
					 const lv_draw_buf_t * decoded, const lv_area_t * img_coords,
					 const lv_area_t * clipped_img_area);

static bool ge_rect_fill(void * dest_buf, lv_coord_t dest_stride, HCGESurfacePixelFormat dest_fmt,
			 const lv_area_t * fill_area, lv_color_t color, uint8_t opa, bool raw_color);
static bool hc_g2d_blit_a8_mask(void * dst_buf, const lv_area_t * dst_area, lv_coord_t dst_stride,
				HCGESurfacePixelFormat dst_fmt, const lv_area_t * crop, const void * src_buf,
				const lv_area_t * src_area, lv_coord_t src_stride, HCGESurfacePixelFormat src_fmt,
				const void * mask_buf, const lv_area_t * mask_area, lv_coord_t mask_stride,
				uint8_t opa, const int32_t * matrix, bool clean_mask);
static bool hc_g2d_blit_rgb565a8(void * dst_buf, const lv_area_t * dst_area, lv_coord_t dst_stride,
				 HCGESurfacePixelFormat dst_fmt, const lv_area_t * crop, const void * src_buf,
				 const lv_area_t * src_area, lv_coord_t src_stride, const void * mask_buf,
				 lv_coord_t mask_stride, uint8_t opa);

static bool hc_g2d_dest_cf_supported(lv_color_format_t cf);
static bool hc_g2d_src_cf_supported(lv_color_format_t cf);
static bool hc_g2d_cf_has_alpha(lv_color_format_t cf);
static bool hc_g2d_ge_format_has_alpha(HCGESurfacePixelFormat fmt);
static bool hc_g2d_image_dsc_supported(const lv_draw_image_dsc_t * draw_dsc, bool is_layer);
static bool hc_g2d_can_blend_with_dest(lv_color_format_t dest_cf, const lv_draw_image_dsc_t * draw_dsc, bool is_layer);
static bool hc_g2d_uses_premultiplied_alpha(lv_color_format_t cf);
static bool hc_g2d_image_task_uses_alpha(const lv_draw_image_dsc_t * draw_dsc, bool is_layer);
static hc_g2d_target_class_t hc_g2d_classify_target_layer(const lv_layer_t * layer);
static hc_g2d_dst_access_t hc_g2d_classify_fill_access(const lv_draw_fill_dsc_t * draw_dsc);
static hc_g2d_dst_access_t hc_g2d_classify_image_access(const lv_draw_image_dsc_t * draw_dsc, bool is_layer);
#if LV_HC_G2D_USE_MATRIX_TRANSFORM
static bool hc_g2d_make_image_matrix(const lv_layer_t * layer, const lv_area_t * img_coords,
				     const lv_draw_image_dsc_t * draw_dsc, int32_t matrix[9]);
static int32_t hc_g2d_trigo_q16(int32_t angle, bool cosine);
static bool hc_g2d_i64_to_i32(int64_t value, int32_t * out);
#endif
static bool hc_g2d_is_rgb565a8_image_task(const lv_draw_image_dsc_t * draw_dsc);
static bool hc_g2d_can_async_root_alpha_layer(const lv_draw_image_dsc_t * draw_dsc);
static hc_g2d_exec_policy_t hc_g2d_choose_exec_policy(const lv_draw_task_t * task);
static bool hc_g2d_task_too_small(const lv_draw_task_t * task);
static bool hc_g2d_area_too_small(const lv_area_t * area);
static bool hc_g2d_blit_uses_alpha(const hc_g2d_blit_t * blit);
static bool hc_g2d_blit_needs_dst_clean(const hc_g2d_blit_t * blit, uint8_t dst_px_size);
static bool hc_g2d_fill_needs_dst_clean(uint8_t opa, bool raw_color, bool clear_transparent,
					const lv_area_t * area, lv_coord_t stride_px, uint8_t px_size);
static bool hc_g2d_can_skip_dst_clean_for_overwrite(const lv_area_t * area, lv_coord_t stride_px, uint8_t px_size);
static uint32_t hc_g2d_area_cache_span(const lv_area_t * area, lv_coord_t stride_px, uint8_t px_size);
static bool hc_g2d_prepare_surface_view(const void * buf, const lv_area_t * area, lv_coord_t stride_px,
					uint8_t px_size, hc_g2d_surface_view_t * view);
static void hc_g2d_cache_clean_region(const void * addr, uint32_t len);
static void hc_g2d_cache_invalidate_region(const void * addr, uint32_t len);
#if LV_DRAW_SW_COMPLEX
static const uint8_t * hc_g2d_get_round_mask(const lv_area_t * coords, int32_t radius, lv_coord_t * stride);
static void hc_g2d_put_round_mask(const uint8_t * buf);
static bool hc_g2d_build_round_mask(uint8_t * buf, lv_coord_t stride, const lv_area_t * coords, int32_t radius);
static hc_g2d_round_mask_cache_entry_t * hc_g2d_round_mask_find_free_locked(void);
static hc_g2d_round_mask_cache_entry_t * hc_g2d_round_mask_find_lru_locked(void);
static bool hc_g2d_round_mask_make_room_locked(uint32_t size);
static void hc_g2d_round_mask_free_entry_locked(hc_g2d_round_mask_cache_entry_t * entry);
static void hc_g2d_round_mask_log_stats_locked(const char * event, lv_coord_t w, lv_coord_t h, int32_t radius);
static void hc_g2d_round_mask_dump_locked(void);
static void hc_g2d_round_mask_cache_deinit(void);
#endif

/**********************
 *  STATIC VARIABLES
 **********************/
#define LV_HC_G2D_USE_MUTEX 0

hcge_context * hcge_ctx = NULL;
#if LV_HC_G2D_USE_MUTEX
static pthread_mutex_t hcge_mutex;
static bool hcge_mutex_inited;
#endif
#if LV_DRAW_SW_COMPLEX
static pthread_mutex_t hc_g2d_round_mask_mutex;
static bool hc_g2d_round_mask_mutex_inited;
static hc_g2d_round_mask_cache_entry_t hc_g2d_round_mask_cache[LV_HC_G2D_ROUND_MASK_CACHE_SIZE];
static uint32_t hc_g2d_round_mask_req_cnt;
static uint32_t hc_g2d_round_mask_hit_cnt;
static uint32_t hc_g2d_round_mask_miss_cnt;
static uint32_t hc_g2d_round_mask_full_cnt;
static uint32_t hc_g2d_round_mask_alloc_fail_cnt;
static uint32_t hc_g2d_round_mask_build_fail_cnt;
static uint32_t hc_g2d_round_mask_high_water;
static uint32_t hc_g2d_round_mask_evict_cnt;
static uint32_t hc_g2d_round_mask_too_big_cnt;
static uint32_t hc_g2d_round_mask_busy_cnt;
static uint32_t hc_g2d_round_mask_bytes_used;
static uint32_t hc_g2d_round_mask_lru_tick;
#endif

/**********************
 *      MACROS
 **********************/


#if LV_HC_G2D_USE_MUTEX
#define LV_HCGE_LOCK()   pthread_mutex_lock(&hcge_mutex)
#define LV_HCGE_UNLOCK() pthread_mutex_unlock(&hcge_mutex)
#else
#define LV_HCGE_LOCK()
#define LV_HCGE_UNLOCK()
#endif

/**********************
 *   GLOBAL FUNCTIONS
 **********************/

void hc_g2d_lock(void)
{
	LV_HCGE_LOCK();
}

void hc_g2d_unlock(void)
{
	LV_HCGE_UNLOCK();
}

uint8_t hc_g2d_color_format_get_size(lv_color_format_t cf)
{
	switch(cf) {
	case LV_COLOR_FORMAT_RGB565:
	case LV_COLOR_FORMAT_ARGB1555:
	case LV_COLOR_FORMAT_ARGB4444:
		return 2;
	case LV_COLOR_FORMAT_RGB888:
		return 3;
	case LV_COLOR_FORMAT_XRGB8888:
	case LV_COLOR_FORMAT_ARGB8888:
	case LV_COLOR_FORMAT_ARGB8888_PREMULTIPLIED:
		return 4;
	default:
		return 0;
	}
}

static bool hc_g2d_prepare_surface_view(const void * buf, const lv_area_t * area, lv_coord_t stride_px,
					uint8_t px_size, hc_g2d_surface_view_t * view)
{
	uintptr_t addr;
	uintptr_t base;
	uint64_t pitch;
	uint64_t size;

	if(view == NULL) return false;
	lv_memzero(view, sizeof(*view));
	if(buf == NULL || area == NULL || px_size == 0 || stride_px <= 0) return false;
	if(area->x1 < 0 || area->y1 < 0 || area->x2 < area->x1 || area->y2 < area->y1) return false;
	if(area->x2 >= stride_px) return false;

	addr = (uintptr_t)buf;
	view->align_offset = (uint32_t)(addr & HC_MEM_ALIGN_MASK);
	if(view->align_offset % px_size) return false;

	base = addr - view->align_offset;
	view->x_offset_px = view->align_offset / px_size;
	pitch = (uint64_t)(uint32_t)stride_px * px_size;
	size = (uint64_t)view->align_offset + ((uint64_t)(uint32_t)area->y2 + 1U) * pitch;
	if(pitch > UINT32_MAX || size > UINT32_MAX) return false;

	view->base = (void *)base;
	view->pitch = (uint32_t)pitch;
	view->check_size = (uint32_t)size;
	view->width = (uint32_t)stride_px + (uint32_t)view->x_offset_px;
	view->height = (uint32_t)area->y2 + 1U;

	if(!hc_g2d_check_addr((uint32_t)(uintptr_t)base, view->check_size)) return false;

	view->phys = (unsigned long)hc_g2d_virt2phy(view->base);
	return true;
}

#if LV_DRAW_SW_COMPLEX
static bool hc_g2d_build_round_mask(uint8_t * buf, lv_coord_t stride, const lv_area_t * coords, int32_t radius)
{
	lv_draw_sw_mask_radius_param_t mask_param;
	void * masks[2] = { NULL, NULL };
	lv_coord_t w;
	lv_coord_t h;
	lv_coord_t y;

	if(buf == NULL || coords == NULL) return false;
	w = lv_area_get_width(coords);
	h = lv_area_get_height(coords);
	if(w <= 0 || h <= 0 || stride < w) return false;

	lv_draw_sw_mask_radius_init(&mask_param, coords, radius, false);
	masks[0] = &mask_param;

	for(y = coords->y1; y <= coords->y2; y++) {
		uint8_t * row = buf + (uint32_t)(y - coords->y1) * (uint32_t)stride;
		lv_draw_sw_mask_res_t res;

		lv_memset(row, 0xff, (size_t)w);
		res = lv_draw_sw_mask_apply(masks, row, coords->x1, y, w);
		if(res == LV_DRAW_SW_MASK_RES_TRANSP) {
			lv_memset(row, 0x00, (size_t)w);
		}
		if(stride > w) {
			lv_memset(row + w, 0x00, (size_t)(stride - w));
		}
	}

	lv_draw_sw_mask_free_param(&mask_param);
	return true;
}

static hc_g2d_round_mask_cache_entry_t * hc_g2d_round_mask_find_free_locked(void)
{
	uint32_t i;

	for(i = 0; i < LV_HC_G2D_ROUND_MASK_CACHE_SIZE; i++) {
		if(!hc_g2d_round_mask_cache[i].used) return &hc_g2d_round_mask_cache[i];
	}

	return NULL;
}

static hc_g2d_round_mask_cache_entry_t * hc_g2d_round_mask_find_lru_locked(void)
{
	uint32_t i;
	hc_g2d_round_mask_cache_entry_t * victim = NULL;

	for(i = 0; i < LV_HC_G2D_ROUND_MASK_CACHE_SIZE; i++) {
		hc_g2d_round_mask_cache_entry_t * entry = &hc_g2d_round_mask_cache[i];
		if(!entry->used || entry->ref_cnt != 0) continue;
		if(victim == NULL || entry->last_used < victim->last_used) victim = entry;
	}

	return victim;
}

static void hc_g2d_round_mask_free_entry_locked(hc_g2d_round_mask_cache_entry_t * entry)
{
	uint32_t slot;

	if(entry == NULL || !entry->used) return;
	if(entry->ref_cnt != 0) {
		LV_LOG_WARN("round mask cache evict reject: %dx%d radius=%d ref=%" LV_PRIu32,
			    (int)entry->w, (int)entry->h, (int)entry->radius, entry->ref_cnt);
		return;
	}

	slot = (uint32_t)(entry - hc_g2d_round_mask_cache);
	hc_g2d_round_mask_evict_cnt++;
	LV_LOG_INFO("round mask cache evict: slot=%" LV_PRIu32 " %dx%d stride=%d radius=%d"
		    " size=%" LV_PRIu32 " bytes_before=%" LV_PRIu32 " evict=%" LV_PRIu32,
		    slot, (int)entry->w, (int)entry->h, (int)entry->stride, (int)entry->radius,
		    entry->size, hc_g2d_round_mask_bytes_used, hc_g2d_round_mask_evict_cnt);

	if(hc_g2d_round_mask_bytes_used >= entry->size) {
		hc_g2d_round_mask_bytes_used -= entry->size;
	}
	else {
		hc_g2d_round_mask_bytes_used = 0;
	}

	lv_free(entry->buf);
	lv_memzero(entry, sizeof(*entry));
}

static bool hc_g2d_round_mask_make_room_locked(uint32_t size)
{
	if(size == 0 || size > LV_HC_G2D_ROUND_MASK_CACHE_MAX_BYTES) return false;

	while(hc_g2d_round_mask_find_free_locked() == NULL ||
	      hc_g2d_round_mask_bytes_used > LV_HC_G2D_ROUND_MASK_CACHE_MAX_BYTES - size) {
		hc_g2d_round_mask_cache_entry_t * victim = hc_g2d_round_mask_find_lru_locked();
		if(victim == NULL) {
			hc_g2d_round_mask_busy_cnt++;
			return false;
		}
		hc_g2d_round_mask_free_entry_locked(victim);
	}

	return true;
}

static void hc_g2d_put_round_mask(const uint8_t * buf)
{
	uint32_t i;

	if(buf == NULL || !hc_g2d_round_mask_mutex_inited) return;

	pthread_mutex_lock(&hc_g2d_round_mask_mutex);
	for(i = 0; i < LV_HC_G2D_ROUND_MASK_CACHE_SIZE; i++) {
		hc_g2d_round_mask_cache_entry_t * entry = &hc_g2d_round_mask_cache[i];
		if(entry->used && entry->buf == buf) {
			if(entry->ref_cnt > 0) {
				entry->ref_cnt--;
			}
			else {
				LV_LOG_WARN("round mask cache put with zero ref: %dx%d radius=%d",
					    (int)entry->w, (int)entry->h, (int)entry->radius);
			}
			pthread_mutex_unlock(&hc_g2d_round_mask_mutex);
			return;
		}
	}
	pthread_mutex_unlock(&hc_g2d_round_mask_mutex);

	LV_LOG_WARN("round mask cache put unknown buf=%p", (const void *)buf);
}

static void hc_g2d_round_mask_log_stats_locked(const char * event, lv_coord_t w, lv_coord_t h, int32_t radius)
{
	uint32_t i;
	uint32_t used = 0;
	uint32_t bytes = 0;

	for(i = 0; i < LV_HC_G2D_ROUND_MASK_CACHE_SIZE; i++) {
		if(hc_g2d_round_mask_cache[i].used) {
			used++;
			bytes += hc_g2d_round_mask_cache[i].size;
		}
	}

	if(used > hc_g2d_round_mask_high_water) hc_g2d_round_mask_high_water = used;
	if(bytes != hc_g2d_round_mask_bytes_used) {
		LV_LOG_WARN("round mask cache bytes mismatch: calc=%" LV_PRIu32 " tracked=%" LV_PRIu32,
			    bytes, hc_g2d_round_mask_bytes_used);
	}

	LV_LOG_INFO("round mask cache %s: cfg=%d used=%" LV_PRIu32 " high=%" LV_PRIu32
		    " bytes=%" LV_PRIu32 "/%u single_max=%u req=%" LV_PRIu32 " hit=%" LV_PRIu32
		    " miss=%" LV_PRIu32 " full=%" LV_PRIu32 " alloc_fail=%" LV_PRIu32
		    " build_fail=%" LV_PRIu32 " evict=%" LV_PRIu32 " too_big=%" LV_PRIu32
		    " busy=%" LV_PRIu32 " last=%dx%d radius=%d",
		    event, LV_HC_G2D_ROUND_MASK_CACHE_SIZE, used, hc_g2d_round_mask_high_water,
		    bytes, (unsigned)LV_HC_G2D_ROUND_MASK_CACHE_MAX_BYTES,
		    (unsigned)LV_HC_G2D_ROUND_MASK_CACHE_MAX_SINGLE_BYTES,
		    hc_g2d_round_mask_req_cnt, hc_g2d_round_mask_hit_cnt,
		    hc_g2d_round_mask_miss_cnt, hc_g2d_round_mask_full_cnt,
		    hc_g2d_round_mask_alloc_fail_cnt, hc_g2d_round_mask_build_fail_cnt,
		    hc_g2d_round_mask_evict_cnt, hc_g2d_round_mask_too_big_cnt,
		    hc_g2d_round_mask_busy_cnt,
		    (int)w, (int)h, (int)radius);
}

static void hc_g2d_round_mask_dump_locked(void)
{
	uint32_t i;

	for(i = 0; i < LV_HC_G2D_ROUND_MASK_CACHE_SIZE; i++) {
		const hc_g2d_round_mask_cache_entry_t * entry = &hc_g2d_round_mask_cache[i];
		if(!entry->used) continue;
		LV_LOG_INFO("round mask cache slot[%" LV_PRIu32 "]: %dx%d stride=%d radius=%d"
			    " size=%" LV_PRIu32 " ref=%" LV_PRIu32 " last=%" LV_PRIu32,
			    i, (int)entry->w, (int)entry->h, (int)entry->stride, (int)entry->radius,
			    entry->size, entry->ref_cnt, entry->last_used);
	}
}

static const uint8_t * hc_g2d_get_round_mask(const lv_area_t * coords, int32_t radius, lv_coord_t * stride)
{
	lv_area_t rel_coords;
	lv_coord_t w;
	lv_coord_t h;
	uint64_t size64;
	uint32_t stride32;
	uint32_t size;
	uint32_t i;
	hc_g2d_round_mask_cache_entry_t * free_entry = NULL;
	uint8_t * buf;

	if(stride) *stride = 0;
	if(coords == NULL || !hc_g2d_round_mask_mutex_inited) return NULL;

	w = lv_area_get_width(coords);
	h = lv_area_get_height(coords);
	if(w <= 0 || h <= 0) return NULL;

	stride32 = LV_ALIGN_UP((uint32_t)w, HC_G2D_ROUND_MASK_STRIDE_ALIGN);
	if(stride32 > (uint32_t)INT_MAX) return NULL;
	size64 = (uint64_t)stride32 * (uint64_t)(uint32_t)h;
	if(size64 > UINT32_MAX) return NULL;
	size = (uint32_t)size64;

	pthread_mutex_lock(&hc_g2d_round_mask_mutex);
	hc_g2d_round_mask_req_cnt++;
	for(i = 0; i < LV_HC_G2D_ROUND_MASK_CACHE_SIZE; i++) {
		hc_g2d_round_mask_cache_entry_t * entry = &hc_g2d_round_mask_cache[i];
		if(entry->used) {
			if(entry->w == w && entry->h == h && entry->radius == radius) {
				if(stride) *stride = entry->stride;
				buf = entry->buf;
				entry->last_used = ++hc_g2d_round_mask_lru_tick;
				entry->ref_cnt++;
				hc_g2d_round_mask_hit_cnt++;
#if LV_HC_G2D_ROUND_MASK_LOG_PERIOD > 0
				if((hc_g2d_round_mask_req_cnt % LV_HC_G2D_ROUND_MASK_LOG_PERIOD) == 0) {
					hc_g2d_round_mask_log_stats_locked("periodic", w, h, radius);
				}
#endif
				pthread_mutex_unlock(&hc_g2d_round_mask_mutex);
				return buf;
			}
		}
	}

	hc_g2d_round_mask_miss_cnt++;

	if((LV_HC_G2D_ROUND_MASK_CACHE_MAX_SINGLE_BYTES > 0 &&
	    size > LV_HC_G2D_ROUND_MASK_CACHE_MAX_SINGLE_BYTES) ||
	   size > LV_HC_G2D_ROUND_MASK_CACHE_MAX_BYTES) {
		bool log_too_big;

		hc_g2d_round_mask_too_big_cnt++;
		log_too_big = hc_g2d_round_mask_too_big_cnt == 1;
#if LV_HC_G2D_ROUND_MASK_LOG_PERIOD > 0
		if((hc_g2d_round_mask_too_big_cnt % LV_HC_G2D_ROUND_MASK_LOG_PERIOD) == 0) {
			log_too_big = true;
		}
#endif
		if(log_too_big) hc_g2d_round_mask_log_stats_locked("too_big", w, h, radius);
		pthread_mutex_unlock(&hc_g2d_round_mask_mutex);
		return NULL;
	}

	if(!hc_g2d_round_mask_make_room_locked(size)) {
		bool log_full;

		hc_g2d_round_mask_full_cnt++;
		log_full = hc_g2d_round_mask_full_cnt == 1;
#if LV_HC_G2D_ROUND_MASK_LOG_PERIOD > 0
		if((hc_g2d_round_mask_full_cnt % LV_HC_G2D_ROUND_MASK_LOG_PERIOD) == 0) log_full = true;
#endif
		if(log_full) {
			hc_g2d_round_mask_log_stats_locked("full", w, h, radius);
			hc_g2d_round_mask_dump_locked();
		}
		pthread_mutex_unlock(&hc_g2d_round_mask_mutex);
		return NULL;
	}

	free_entry = hc_g2d_round_mask_find_free_locked();
	if(free_entry == NULL) {
		hc_g2d_round_mask_full_cnt++;
		hc_g2d_round_mask_log_stats_locked("no_free", w, h, radius);
		pthread_mutex_unlock(&hc_g2d_round_mask_mutex);
		return NULL;
	}

	buf = lv_malloc(size);
	if(buf == NULL) {
		hc_g2d_round_mask_alloc_fail_cnt++;
		hc_g2d_round_mask_log_stats_locked("alloc_fail", w, h, radius);
		pthread_mutex_unlock(&hc_g2d_round_mask_mutex);
		return NULL;
	}

	lv_area_set(&rel_coords, 0, 0, w - 1, h - 1);
	if(!hc_g2d_build_round_mask(buf, (lv_coord_t)stride32, &rel_coords, radius)) {
		hc_g2d_round_mask_build_fail_cnt++;
		lv_free(buf);
		hc_g2d_round_mask_log_stats_locked("build_fail", w, h, radius);
		pthread_mutex_unlock(&hc_g2d_round_mask_mutex);
		return NULL;
	}
	hc_g2d_cache_clean_region(buf, size);

	free_entry->used = true;
	free_entry->w = w;
	free_entry->h = h;
	free_entry->stride = (lv_coord_t)stride32;
	free_entry->radius = radius;
	free_entry->buf = buf;
	free_entry->size = size;
	free_entry->last_used = ++hc_g2d_round_mask_lru_tick;
	free_entry->ref_cnt = 1;
	hc_g2d_round_mask_bytes_used += size;

	if(stride) *stride = free_entry->stride;
	hc_g2d_round_mask_log_stats_locked("add", w, h, radius);
	pthread_mutex_unlock(&hc_g2d_round_mask_mutex);
	return buf;
}

static void hc_g2d_round_mask_cache_deinit(void)
{
	uint32_t i;

	if(!hc_g2d_round_mask_mutex_inited) return;

	pthread_mutex_lock(&hc_g2d_round_mask_mutex);
	if(hc_g2d_round_mask_req_cnt || hc_g2d_round_mask_high_water) {
		hc_g2d_round_mask_log_stats_locked("deinit", 0, 0, 0);
		hc_g2d_round_mask_dump_locked();
	}
	for(i = 0; i < LV_HC_G2D_ROUND_MASK_CACHE_SIZE; i++) {
		if(hc_g2d_round_mask_cache[i].used) {
			if(hc_g2d_round_mask_cache[i].ref_cnt != 0) {
				LV_LOG_WARN("round mask cache deinit with ref: slot=%" LV_PRIu32
					    " %dx%d radius=%d ref=%" LV_PRIu32,
					    i, (int)hc_g2d_round_mask_cache[i].w,
					    (int)hc_g2d_round_mask_cache[i].h,
					    (int)hc_g2d_round_mask_cache[i].radius,
					    hc_g2d_round_mask_cache[i].ref_cnt);
			}
			lv_free(hc_g2d_round_mask_cache[i].buf);
		}
		lv_memzero(&hc_g2d_round_mask_cache[i], sizeof(hc_g2d_round_mask_cache[i]));
	}
	pthread_mutex_unlock(&hc_g2d_round_mask_mutex);

	pthread_mutex_destroy(&hc_g2d_round_mask_mutex);
	hc_g2d_round_mask_mutex_inited = false;
	hc_g2d_round_mask_req_cnt = 0;
	hc_g2d_round_mask_hit_cnt = 0;
	hc_g2d_round_mask_miss_cnt = 0;
	hc_g2d_round_mask_full_cnt = 0;
	hc_g2d_round_mask_alloc_fail_cnt = 0;
	hc_g2d_round_mask_build_fail_cnt = 0;
	hc_g2d_round_mask_high_water = 0;
	hc_g2d_round_mask_evict_cnt = 0;
	hc_g2d_round_mask_too_big_cnt = 0;
	hc_g2d_round_mask_busy_cnt = 0;
	hc_g2d_round_mask_bytes_used = 0;
	hc_g2d_round_mask_lru_tick = 0;
}
#endif

HCGESurfacePixelFormat hc_g2d_cf_to_ge_format(lv_color_format_t cf)
{
	switch(cf) {
	case LV_COLOR_FORMAT_RGB565:
		return HCGE_DSPF_RGB16;
	case LV_COLOR_FORMAT_ARGB1555:
		return HCGE_DSPF_ARGB1555;
	case LV_COLOR_FORMAT_ARGB4444:
		return HCGE_DSPF_ARGB4444;
	case LV_COLOR_FORMAT_RGB888:
		return HCGE_DSPF_RGB24;
	case LV_COLOR_FORMAT_XRGB8888:
	case LV_COLOR_FORMAT_ARGB8888:
	case LV_COLOR_FORMAT_ARGB8888_PREMULTIPLIED:
		return HCGE_DSPF_ARGB;
	default:
		return HCGE_DSPF_UNKNOWN;
	}
}

bool hc_g2d_format_supported(lv_color_format_t cf)
{
	return hc_g2d_cf_to_ge_format(cf) != HCGE_DSPF_UNKNOWN;
}

int lv_draw_hcg2d_init(void)
{
	LV_LOG_INFO("init begin: use_draw_unit=%d force_sync=%d matrix=%d async_root_rmw=%d"
		    " round_mask_cache=%d round_mask_max_bytes=%u round_mask_max_single=%u"
		    " round_mask_log_period=%d",
		    LV_HC_G2D_USE_DRAW_UNIT, LV_HC_G2D_FORCE_SYNC,
		    LV_HC_G2D_USE_MATRIX_TRANSFORM, LV_HC_G2D_ASYNC_ROOT_RMW,
		    LV_HC_G2D_ROUND_MASK_CACHE_SIZE, (unsigned)LV_HC_G2D_ROUND_MASK_CACHE_MAX_BYTES,
		    (unsigned)LV_HC_G2D_ROUND_MASK_CACHE_MAX_SINGLE_BYTES, LV_HC_G2D_ROUND_MASK_LOG_PERIOD);

	if(!hcge_ctx && hcge_open(&hcge_ctx) != 0) {
		LV_LOG_ERROR("hcge_open failed");
		return -1;
	}

#if LV_HC_G2D_USE_MUTEX
	if(!hcge_mutex_inited) {
		pthread_mutex_init(&hcge_mutex, NULL);
		hcge_mutex_inited = true;
	}
#endif

#if LV_DRAW_SW_COMPLEX
	if(!hc_g2d_round_mask_mutex_inited) {
		pthread_mutex_init(&hc_g2d_round_mask_mutex, NULL);
		hc_g2d_round_mask_mutex_inited = true;
	}
#endif

	if(LV_HC_G2D_USE_DRAW_UNIT) {
		lv_draw_hc_g2d_unit_t * unit = lv_draw_create_unit(sizeof(lv_draw_hc_g2d_unit_t));
		unit->base_unit.evaluate_cb = hc_g2d_evaluate_cb;
		unit->base_unit.dispatch_cb = hc_g2d_dispatch_cb;
		unit->base_unit.delete_cb = hc_g2d_delete_cb;
		unit->base_unit.wait_for_finish_cb = hc_g2d_wait_for_finish_cb;
		unit->base_unit.name = "HC_G2D";
		pthread_mutex_init(&unit->task_mutex, NULL);
		pthread_cond_init(&unit->task_cond, NULL);
#if LV_HC_G2D_FORCE_SYNC
		unit->thread_inited = false;
#else
		if(pthread_create(&unit->thread, NULL, hc_g2d_render_thread_cb, unit) != 0) {
			pthread_cond_destroy(&unit->task_cond);
			pthread_mutex_destroy(&unit->task_mutex);
			return -1;
		}
		unit->thread_inited = true;
#endif
	}

	LV_LOG_INFO("init done: hcge_ctx=%p mutex_inited=%d", (void *)hcge_ctx, hcge_mutex_inited ? 1 : 0);

	return 0;
}

void lv_draw_hcg2d_deinit(void)
{
	LV_LOG_INFO("deinit begin");

	if(hcge_ctx) {
		hcge_close(hcge_ctx);
		hcge_ctx = NULL;
	}

#if LV_DRAW_SW_COMPLEX
	hc_g2d_round_mask_cache_deinit();
#endif

#if LV_HC_G2D_USE_MUTEX
	if(hcge_mutex_inited) {
		pthread_mutex_destroy(&hcge_mutex);
		hcge_mutex_inited = false;
	}
#endif

	LV_LOG_INFO("deinit done");
}

bool hc_g2d_blit(hc_g2d_blit_t * blit, bool f_cache)
{
	uint8_t dst_px_size = 0;
	uint8_t src_px_bytes = 0;
	uint32_t src_size;
	uint32_t dst_size;
	uint32_t src_cache_len;
	uint32_t dst_cache_len;
	uint8_t * src_cache_ptr;
	uint8_t * dst_cache_ptr;
	hc_g2d_surface_view_t src_view;
	hc_g2d_surface_view_t dst_view;
	bool use_alpha;
	bool same_size;
	bool use_blit_path;
	hcge_state * state;
	HCGERectangle srect;
	HCGERectangle drect;
	bool need_clean_dst;
	bool use_matrix;
	const char * blend_mode_str;

	switch(blit->dst_fmt) {
	case HCGE_DSPF_ARGB1555:
	case HCGE_DSPF_RGB16:
	case HCGE_DSPF_ARGB4444:
		dst_px_size = 2;
		break;
	case HCGE_DSPF_RGB24:
		dst_px_size = 3;
		break;
	case HCGE_DSPF_ARGB:
		dst_px_size = 4;
		break;
	default:
		return false;
	}

	switch(blit->src_fmt) {
	case HCGE_DSPF_ARGB1555:
	case HCGE_DSPF_RGB16:
	case HCGE_DSPF_ARGB4444:
		src_px_bytes = 2;
		break;
	case HCGE_DSPF_RGB24:
		src_px_bytes = 3;
		break;
	case HCGE_DSPF_ARGB:
		src_px_bytes = 4;
		break;
	default:
		return false;
	}

	src_cache_ptr = (uint8_t *)blit->src_buf + (uint32_t)blit->src_area->y1 * blit->src_stride * src_px_bytes +
			(uint32_t)blit->src_area->x1 * src_px_bytes;
	dst_cache_ptr = (uint8_t *)blit->dst_buf + (uint32_t)blit->dst_area->y1 * blit->dst_stride * dst_px_size +
			(uint32_t)blit->dst_area->x1 * dst_px_size;
	src_cache_len = hc_g2d_area_cache_span(blit->src_area, blit->src_stride, src_px_bytes);
	dst_cache_len = hc_g2d_area_cache_span(blit->dst_area, blit->dst_stride, dst_px_size);
	use_alpha = hc_g2d_blit_uses_alpha(blit);
	use_matrix = blit->matrix_enable;
	need_clean_dst = hc_g2d_blit_needs_dst_clean(blit, dst_px_size);
	blend_mode_str = "unset";
	same_size = lv_area_get_width(blit->src_area) == lv_area_get_width(blit->dst_area) &&
		    lv_area_get_height(blit->src_area) == lv_area_get_height(blit->dst_area);
	use_blit_path = use_matrix || blit->angle > 0 || blit->h_flip || blit->v_flip || !blit->stretch || same_size;

	if(!hc_g2d_prepare_surface_view(blit->dst_buf, blit->dst_area, blit->dst_stride, dst_px_size, &dst_view)) {
		dst_size = dst_view.check_size;
		LV_LOG_WARN("blit reject: dst addr invalid dst=%p size=%" LV_PRIu32 " dst_area=" HC_G2D_AREA_FMT
			    " src_area=" HC_G2D_AREA_FMT " dst_fmt=%s src_fmt=%s align_off=%" LV_PRIu32,
			    blit->dst_buf, dst_size, HC_G2D_AREA_ARGS(blit->dst_area), HC_G2D_AREA_ARGS(blit->src_area),
			    hc_g2d_ge_fmt_str(blit->dst_fmt), hc_g2d_ge_fmt_str(blit->src_fmt),
			    dst_view.align_offset);
		return false;
	}
	if(!hc_g2d_prepare_surface_view(blit->src_buf, blit->src_area, blit->src_stride, src_px_bytes, &src_view)) {
		src_size = src_view.check_size;
		LV_LOG_WARN("blit reject: src addr invalid src=%p size=%" LV_PRIu32 " dst_area=" HC_G2D_AREA_FMT
			    " src_area=" HC_G2D_AREA_FMT " dst_fmt=%s src_fmt=%s align_off=%" LV_PRIu32,
			    blit->src_buf, src_size, HC_G2D_AREA_ARGS(blit->dst_area), HC_G2D_AREA_ARGS(blit->src_area),
			    hc_g2d_ge_fmt_str(blit->dst_fmt), hc_g2d_ge_fmt_str(blit->src_fmt),
			    src_view.align_offset);
		return false;
	}
	if(use_matrix && (src_view.x_offset_px != 0 || dst_view.x_offset_px != 0)) {
		LV_LOG_INFO("blit reject: matrix with shifted surface src_shift=%" LV_PRId32 " dst_shift=%" LV_PRId32
			    " src=%p dst=%p src_area=" HC_G2D_AREA_FMT " dst_area=" HC_G2D_AREA_FMT,
			    (int32_t)src_view.x_offset_px, (int32_t)dst_view.x_offset_px,
			    blit->src_buf, blit->dst_buf, HC_G2D_AREA_ARGS(blit->src_area),
			    HC_G2D_AREA_ARGS(blit->dst_area));
		return false;
	}

	hc_g2d_lock();

	state = &hcge_ctx->state;
	hcge_state_init(state);

	if(blit->h_flip) state->blittingflags |= HCGE_DSBLIT_FLIP_HORIZONTAL;
	if(blit->v_flip) state->blittingflags |= HCGE_DSBLIT_FLIP_VERTICAL;

	if(use_alpha &&
	   (blit->src_fmt == HCGE_DSPF_ARGB || blit->src_fmt == HCGE_DSPF_ARGB1555 || blit->src_fmt == HCGE_DSPF_ARGB4444)) {
		state->blittingflags |= HCGE_DSBLIT_BLEND_ALPHACHANNEL;
	}
	if(use_alpha && blit->opa < LV_OPA_MAX) {
		state->blittingflags |= HCGE_DSBLIT_BLEND_COLORALPHA;
	}

	state->mod_hw = HCGE_SMF_CLIP;
	if(blit->crop) {
		state->clip.x1 = blit->crop->x1 + dst_view.x_offset_px;
		state->clip.y1 = blit->crop->y1;
		state->clip.x2 = blit->crop->x2 + dst_view.x_offset_px;
		state->clip.y2 = blit->crop->y2;
	}
	else {
		state->clip.x1 = dst_view.x_offset_px;
		state->clip.y1 = 0;
		state->clip.x2 = dst_view.x_offset_px + blit->dst_stride - 1;
		state->clip.y2 = blit->dst_area->y2;
	}

	state->color.a = blit->opa;
	state->src_blend = HCGE_DSBF_SRCALPHA;
	state->dst_blend = HCGE_DSBF_INVSRCALPHA;

	if(blit->angle > 0) {
		state->blittingflags |= HCGE_DSBLIT_ROTATE;
		hcge_ctx->angle = blit->angle;
		if(blit->pivot) {
			hcge_ctx->pivot.x = blit->pivot->x;
			hcge_ctx->pivot.y = blit->pivot->y;
		}
	}
	else {
		hcge_ctx->angle = 0;
	}

#if LV_HC_G2D_USE_MATRIX_TRANSFORM
	if(use_matrix) {
		state->render_options |= HCGE_DSRO_MATRIX;
		state->affine_matrix = true;
		for(int i = 0; i < 9; i++) {
			state->matrix[i] = blit->matrix[i];
		}
	}
#endif

	state->destination.config.size.w = dst_view.width;
	state->destination.config.size.h = dst_view.height;
	state->destination.config.format = blit->dst_fmt;
	state->dst.phys = dst_view.phys;
	state->dst.pitch = dst_view.pitch;

	state->source.config.size.w = src_view.width;
	state->source.config.size.h = src_view.height;
	state->source.config.format = blit->src_fmt;
	state->src.phys = src_view.phys;
	state->src.pitch = src_view.pitch;

	drect.x = blit->dst_area->x1 + dst_view.x_offset_px;
	drect.y = blit->dst_area->y1;
	drect.w = lv_area_get_width(blit->dst_area);
	drect.h = lv_area_get_height(blit->dst_area);

	srect.x = blit->src_area->x1 + src_view.x_offset_px;
	srect.y = blit->src_area->y1;
	srect.w = lv_area_get_width(blit->src_area);
	srect.h = lv_area_get_height(blit->src_area);

	if(f_cache) {
		hc_g2d_cache_clean_region(src_cache_ptr, src_cache_len);
		if(need_clean_dst) {
			hc_g2d_cache_clean_region(dst_cache_ptr, dst_cache_len);
		}
	}

	if(use_blit_path) {
		if(use_matrix) {
			state->blend_mode = use_alpha ? HCGE_BLEND_ALPHA : HCGE_BLEND_DFB;
		}
		else if(!use_alpha && blit->angle == 0 && !blit->h_flip && !blit->v_flip) {
			state->blend_mode = HCGE_BLEND_PATTERN_BYPASS;
		}
		else if(use_alpha || (blit->angle > 0 && blit->stretch)) {
			state->blend_mode = HCGE_BLEND_ALPHA;
		}
		else {
			state->blend_mode = HCGE_BLEND_DFB;
		}
		blend_mode_str = hc_g2d_blend_mode_str(state->blend_mode);

		state->accel = HCGE_DFXL_BLIT;
		hcge_set_state(hcge_ctx, state, state->accel);
		LV_LOG_TRACE("blit submit: mode=blit blend=%s matrix=%d alpha=%d cover=%d replace=%d stretch=%d same_size=%d "
			     "clean_dst=%d crop=%d src=" HC_G2D_AREA_FMT " dst=" HC_G2D_AREA_FMT " src_stride=%" LV_PRId32
			     " dst_stride=%" LV_PRId32 " src_fmt=%s dst_fmt=%s src_shift=%" LV_PRId32
			     " dst_shift=%" LV_PRId32 " src_base=%p dst_base=%p",
			     blend_mode_str, use_matrix ? 1 : 0, use_alpha ? 1 : 0, blit->cover ? 1 : 0,
			     blit->replace ? 1 : 0, blit->stretch ? 1 : 0, same_size ? 1 : 0, need_clean_dst ? 1 : 0,
			     blit->crop ? 1 : 0, HC_G2D_AREA_ARGS(blit->src_area), HC_G2D_AREA_ARGS(blit->dst_area),
			     (int32_t)blit->src_stride, (int32_t)blit->dst_stride,
			     hc_g2d_ge_fmt_str(blit->src_fmt), hc_g2d_ge_fmt_str(blit->dst_fmt),
			     (int32_t)src_view.x_offset_px, (int32_t)dst_view.x_offset_px,
			     src_view.base, dst_view.base);
		if(!hcge_blit(hcge_ctx, &srect, use_matrix ? 0 : drect.x, use_matrix ? 0 : drect.y)) {
			LV_LOG_WARN("blit submit failed: mode=blit blend=%s matrix=%d angle=%d h_flip=%d v_flip=%d",
				    blend_mode_str, use_matrix ? 1 : 0, (int)blit->angle, blit->h_flip ? 1 : 0,
				    blit->v_flip ? 1 : 0);
			hc_g2d_unlock();
			return false;
		}
	}
	else {
		state->blend_mode = blit->cover ? HCGE_BLEND_DFB : HCGE_BLEND_ALPHA;
		blend_mode_str = hc_g2d_blend_mode_str(state->blend_mode);
		state->accel = HCGE_DFXL_STRETCHBLIT;
		hcge_set_state(hcge_ctx, state, state->accel);
		LV_LOG_TRACE("blit submit: mode=stretch blend=%s alpha=%d cover=%d replace=%d stretch=%d same_size=%d "
			     "clean_dst=%d crop=%d src=" HC_G2D_AREA_FMT " dst=" HC_G2D_AREA_FMT " src_stride=%" LV_PRId32
			     " dst_stride=%" LV_PRId32 " src_fmt=%s dst_fmt=%s src_shift=%" LV_PRId32
			     " dst_shift=%" LV_PRId32 " src_base=%p dst_base=%p",
			     blend_mode_str, use_alpha ? 1 : 0, blit->cover ? 1 : 0, blit->replace ? 1 : 0,
			     blit->stretch ? 1 : 0, same_size ? 1 : 0, need_clean_dst ? 1 : 0, blit->crop ? 1 : 0,
			     HC_G2D_AREA_ARGS(blit->src_area), HC_G2D_AREA_ARGS(blit->dst_area),
			     (int32_t)blit->src_stride, (int32_t)blit->dst_stride,
			     hc_g2d_ge_fmt_str(blit->src_fmt), hc_g2d_ge_fmt_str(blit->dst_fmt),
			     (int32_t)src_view.x_offset_px, (int32_t)dst_view.x_offset_px,
			     src_view.base, dst_view.base);
		if(!hcge_stretch_blit(hcge_ctx, &srect, &drect)) {
			LV_LOG_WARN("blit submit failed: mode=stretch blend=%s alpha=%d cover=%d", blend_mode_str,
				    use_alpha ? 1 : 0, blit->cover ? 1 : 0);
			hc_g2d_unlock();
			return false;
		}
	}

	if(hcge_engine_sync(hcge_ctx) != 0) {
		LV_LOG_WARN("engine sync failed: mode=%s matrix=%d alpha=%d cover=%d replace=%d",
			    use_blit_path ? "blit" : "stretch", use_matrix ? 1 : 0, use_alpha ? 1 : 0,
			    blit->cover ? 1 : 0, blit->replace ? 1 : 0);
		hc_g2d_unlock();
		return false;
	}
	if(f_cache) {
		hc_g2d_cache_invalidate_region(dst_cache_ptr, dst_cache_len);
	}
	hc_g2d_unlock();
	LV_LOG_TRACE("blit done: mode=%s matrix=%d alpha=%d cover=%d replace=%d clean_dst=%d src_shift=%" LV_PRId32
		     " dst_shift=%" LV_PRId32,
		     use_blit_path ? "blit" : "stretch", use_matrix ? 1 : 0, use_alpha ? 1 : 0, blit->cover ? 1 : 0,
		     blit->replace ? 1 : 0, need_clean_dst ? 1 : 0, (int32_t)src_view.x_offset_px,
		     (int32_t)dst_view.x_offset_px);
	return true;
}

void hc_g2d_memset(void * dst, uint8_t val, size_t len)
{
	uint8_t * d8 = dst;
	uintptr_t d_align;

	if(dst == NULL || len == 0) return;
	if(hcge_ctx == NULL || len <= 20U * 1024U) {
		memset(dst, val, len);
		return;
	}

	d_align = (uintptr_t)d8 & HC_MEM_ALIGN_MASK;
	if(d_align) {
		size_t head = (HC_MEM_ALIGN_MASK + 1U) - d_align;
		if(head > len) head = len;
		memset(d8, val, head);
		d8 += head;
		len -= head;
	}

	if(len > 20U * 1024U) {
		const lv_coord_t fill_w = 1024;
		const size_t fill_pitch = (size_t)fill_w * 4U;
		size_t fill_h = len / fill_pitch;

		if(fill_h > 0 && fill_h <= (size_t)INT32_MAX) {
			lv_area_t area = { 0, 0, fill_w - 1, (lv_coord_t)fill_h - 1 };
			lv_color_t color;
			size_t fill_len = fill_h * fill_pitch;

			memset(&color, val, sizeof(color));
			if(ge_rect_fill(d8, fill_w, HCGE_DSPF_ARGB, &area, color, val, true)) {
				d8 += fill_len;
				len -= fill_len;
			}
		}
	}

	if(len > 0) {
		memset(d8, val, len);
	}
}

#if defined(LV_USE_STDLIB_STRING) && LV_USE_STDLIB_STRING == LV_STDLIB_BUILTIN
void LV_ATTRIBUTE_FAST_MEM lv_memset(void * dst, uint8_t v, size_t len)
{
	hc_g2d_memset(dst, v, len);
}
#endif

void hc_g2d_sync_locked(void)
{
	hc_g2d_lock();
	hcge_engine_sync(hcge_ctx);
	hc_g2d_unlock();
}

static bool hc_g2d_blit_uses_alpha(const hc_g2d_blit_t * blit)
{
	if(blit->replace) return false;
	if(blit->opa < LV_OPA_MAX) return true;
	if(blit->src_fmt == HCGE_DSPF_ARGB || blit->src_fmt == HCGE_DSPF_ARGB1555 || blit->src_fmt == HCGE_DSPF_ARGB4444) {
		return true;
	}

	return !blit->cover;
}

static bool hc_g2d_task_too_small(const lv_draw_task_t * task)
{
#if LV_HC_G2D_MIN_TASK_AREA > 0
	lv_area_t draw_area;

	if(task == NULL) return true;
	if(!lv_area_intersect(&draw_area, &task->_real_area, &task->clip_area)) return true;

	return hc_g2d_area_too_small(&draw_area);
#else
	LV_UNUSED(task);
	return false;
#endif
}

static bool hc_g2d_area_too_small(const lv_area_t * area)
{
#if LV_HC_G2D_MIN_TASK_AREA > 0
	if(area == NULL) return true;
	return (uint32_t)lv_area_get_size(area) < LV_HC_G2D_MIN_TASK_AREA;
#else
	LV_UNUSED(area);
	return false;
#endif
}

static const char * hc_g2d_task_type_str(lv_draw_task_type_t type)
{
	switch(type) {
	case LV_DRAW_TASK_TYPE_FILL: return "fill";
	case LV_DRAW_TASK_TYPE_BORDER: return "border";
	case LV_DRAW_TASK_TYPE_BOX_SHADOW: return "box_shadow";
	case LV_DRAW_TASK_TYPE_LETTER: return "letter";
	case LV_DRAW_TASK_TYPE_LABEL: return "label";
	case LV_DRAW_TASK_TYPE_IMAGE: return "image";
	case LV_DRAW_TASK_TYPE_LAYER: return "layer";
	case LV_DRAW_TASK_TYPE_LINE: return "line";
	case LV_DRAW_TASK_TYPE_ARC: return "arc";
	case LV_DRAW_TASK_TYPE_TRIANGLE: return "triangle";
	case LV_DRAW_TASK_TYPE_MASK_RECTANGLE: return "mask_rect";
	case LV_DRAW_TASK_TYPE_MASK_BITMAP: return "mask_bitmap";
#if LV_USE_VECTOR_GRAPHIC
	case LV_DRAW_TASK_TYPE_VECTOR: return "vector";
#endif
#if LV_USE_3DTEXTURE
	case LV_DRAW_TASK_TYPE_3D: return "3d";
#endif
	case LV_DRAW_TASK_TYPE_NONE:
	default:
		return "none";
	}
}

static const char * hc_g2d_target_class_str(hc_g2d_target_class_t target_class)
{
	switch(target_class) {
	case HC_G2D_TARGET_ROOT_ARGB8888: return "root_argb8888";
	case HC_G2D_TARGET_CHILD_LAYER: return "child_layer";
	default:
		return "other";
	}
}

static const char * hc_g2d_dst_access_str(hc_g2d_dst_access_t access)
{
	switch(access) {
	case HC_G2D_ACCESS_OVERWRITE: return "overwrite";
	default:
		return "rmw";
	}
}

static const char * hc_g2d_exec_policy_str(hc_g2d_exec_policy_t policy)
{
	switch(policy) {
	case HC_G2D_EXEC_ASYNC: return "async";
	case HC_G2D_EXEC_SYNC: return "sync";
	default:
		return "fallback";
	}
}

static const char * hc_g2d_cf_str(lv_color_format_t cf)
{
	switch(cf) {
	case LV_COLOR_FORMAT_RGB565: return "RGB565";
	case LV_COLOR_FORMAT_RGB565_SWAPPED: return "RGB565_SWAPPED";
	case LV_COLOR_FORMAT_RGB565A8: return "RGB565A8";
	case LV_COLOR_FORMAT_AL88: return "AL88";
	case LV_COLOR_FORMAT_L8: return "L8";
	case LV_COLOR_FORMAT_A8: return "A8";
	case LV_COLOR_FORMAT_RGB888: return "RGB888";
	case LV_COLOR_FORMAT_XRGB8888: return "XRGB8888";
	case LV_COLOR_FORMAT_ARGB8888: return "ARGB8888";
	case LV_COLOR_FORMAT_ARGB8888_PREMULTIPLIED: return "ARGB8888_PREMULT";
	case LV_COLOR_FORMAT_ARGB1555: return "ARGB1555";
	case LV_COLOR_FORMAT_ARGB4444: return "ARGB4444";
	case LV_COLOR_FORMAT_I1: return "I1";
	default:
		return "UNKNOWN";
	}
}

static const char * hc_g2d_ge_fmt_str(HCGESurfacePixelFormat fmt)
{
	switch(fmt) {
	case HCGE_DSPF_RGB16: return "RGB16";
	case HCGE_DSPF_ARGB1555: return "ARGB1555";
	case HCGE_DSPF_ARGB4444: return "ARGB4444";
	case HCGE_DSPF_RGB24: return "RGB24";
	case HCGE_DSPF_ARGB: return "ARGB";
	default:
		return "UNKNOWN";
	}
}

static const char * hc_g2d_blend_mode_str(HCGESurfaceBlendMode mode)
{
	switch(mode) {
	case HCGE_BLEND_DFB: return "DFB";
	case HCGE_BLEND_ALPHA: return "ALPHA";
	case HCGE_BLEND_SOURCE_BYPASS: return "SOURCE_BYPASS";
	case HCGE_BLEND_PATTERN_BYPASS: return "PATTERN_BYPASS";
	case HCGE_BLEND_BOOL_OPT_ENABLE: return "BOOL_OPT_ENABLE";
	case HCGE_BLEND_BOOL_OPT_ENABLE_NO_ALPHA: return "BOOL_OPT_ENABLE_NO_ALPHA";
	default:
		return "UNKNOWN";
	}
}

static bool hc_g2d_can_clip_radius_mask_image(const lv_draw_image_dsc_t * draw_dsc, bool is_layer)
{
#if LV_DRAW_SW_COMPLEX
	lv_color_format_t src_cf;

	if(draw_dsc == NULL || draw_dsc->clip_radius <= 0) return false;
	if(draw_dsc->blend_mode != LV_BLEND_MODE_NORMAL) return false;
	if(draw_dsc->bitmap_mask_src != NULL) return false;
	if(draw_dsc->skew_x != 0 || draw_dsc->skew_y != 0) return false;
	if(draw_dsc->recolor_opa > LV_OPA_MIN) return false;
	if(draw_dsc->colorkey != NULL) return false;
	if(draw_dsc->tile) return false;

#if !LV_HC_G2D_USE_MATRIX_TRANSFORM
	if(draw_dsc->rotation != 0 || draw_dsc->scale_x != LV_SCALE_NONE || draw_dsc->scale_y != LV_SCALE_NONE) {
		return false;
	}
#endif

	if(is_layer) {
		const lv_layer_t * layer = (const lv_layer_t *)draw_dsc->src;
		if(layer == NULL || layer->draw_buf == NULL) return false;
		src_cf = layer->color_format;
	}
	else {
		if(draw_dsc->src == NULL || lv_image_src_get_type(draw_dsc->src) != LV_IMAGE_SRC_VARIABLE) return false;
		src_cf = draw_dsc->header.cf;
		if(src_cf >= LV_COLOR_FORMAT_PROPRIETARY_START) return false;
	}

	if(hc_g2d_uses_premultiplied_alpha(src_cf)) return false;
	if(src_cf == LV_COLOR_FORMAT_RGB565A8 || src_cf == LV_COLOR_FORMAT_A8 ||
	   src_cf == LV_COLOR_FORMAT_L8 || src_cf == LV_COLOR_FORMAT_AL88) {
		return false;
	}

	return hc_g2d_src_cf_supported(src_cf);
#else
	LV_UNUSED(draw_dsc);
	LV_UNUSED(is_layer);
	return false;
#endif
}

static const char * hc_g2d_image_dsc_reject_reason(const lv_draw_image_dsc_t * draw_dsc, bool is_layer)
{
	if(draw_dsc == NULL) return "null_draw_dsc";
	if(draw_dsc->blend_mode != LV_BLEND_MODE_NORMAL) return "blend_mode";
	if(draw_dsc->bitmap_mask_src != NULL) return "bitmap_mask_src";
	if(draw_dsc->clip_radius != 0 && !hc_g2d_can_clip_radius_mask_image(draw_dsc, is_layer)) return "clip_radius";
	if(draw_dsc->skew_x != 0 || draw_dsc->skew_y != 0) return "skew";
	if(draw_dsc->recolor_opa > LV_OPA_MIN) return "recolor";
#if !LV_HC_G2D_USE_MATRIX_TRANSFORM
	if(draw_dsc->rotation != 0 &&
	   (draw_dsc->scale_x != LV_SCALE_NONE || draw_dsc->scale_y != LV_SCALE_NONE)) return "rot_scale";
#endif
	if(draw_dsc->tile &&
	   (draw_dsc->rotation != 0 || draw_dsc->scale_x != LV_SCALE_NONE || draw_dsc->scale_y != LV_SCALE_NONE)) {
		return "tile_transform";
	}

	if(!is_layer) {
		if(lv_image_src_get_type(draw_dsc->src) != LV_IMAGE_SRC_VARIABLE) return "image_src_type";
		if(hc_g2d_uses_premultiplied_alpha(draw_dsc->header.cf)) return "src_premult";
		if(draw_dsc->header.cf >= LV_COLOR_FORMAT_PROPRIETARY_START) return "proprietary_src";
		if(draw_dsc->header.cf == LV_COLOR_FORMAT_RGB565A8) {
			if(draw_dsc->rotation != 0 || draw_dsc->scale_x != LV_SCALE_NONE || draw_dsc->scale_y != LV_SCALE_NONE) {
				return "rgb565a8_transform";
			}
			if(draw_dsc->recolor_opa > LV_OPA_MIN || draw_dsc->colorkey != NULL) return "rgb565a8_recolor";
		}
		if(!hc_g2d_src_cf_supported(draw_dsc->header.cf)) return "src_cf";
	}
	else {
		const lv_layer_t * layer = (const lv_layer_t *)draw_dsc->src;

		if(layer == NULL) return "null_layer";
		if(layer->draw_buf == NULL) return "layer_no_buf";
		if(hc_g2d_uses_premultiplied_alpha(layer->color_format)) return "layer_premult";
		if(draw_dsc->tile) return "layer_tile";
		if(!hc_g2d_src_cf_supported(layer->color_format)) return "src_cf";
	}

	return NULL;
}

static const char * hc_g2d_can_blend_with_dest_reject_reason(lv_color_format_t dest_cf,
							      const lv_draw_image_dsc_t * draw_dsc, bool is_layer)
{
	lv_color_format_t src_cf;

	if(hc_g2d_uses_premultiplied_alpha(dest_cf)) return "dest_premult";

	if(is_layer) {
		const lv_layer_t * layer = (const lv_layer_t *)draw_dsc->src;
		if(layer == NULL) return "null_layer";
		if(layer->draw_buf == NULL) return "layer_no_buf";
		src_cf = layer->color_format;
	}
	else {
		if(draw_dsc == NULL) return "null_draw_dsc";
		if(draw_dsc->src == NULL) return "null_src";
		if(lv_image_src_get_type(draw_dsc->src) != LV_IMAGE_SRC_VARIABLE) return "src_type";
		src_cf = draw_dsc->header.cf;
	}

	if(hc_g2d_uses_premultiplied_alpha(src_cf)) return "src_premult";
	if(!hc_g2d_src_cf_supported(src_cf)) return "src_cf";
	return NULL;
}

static bool hc_g2d_blit_needs_dst_clean(const hc_g2d_blit_t * blit, uint8_t dst_px_size)
{
	/* GE writes dst through external memory while CPU may still hold dirty data in the same
	 * cache lines for neighboring pixels. Keep the conservative clean for RMW jobs and for
	 * overwrite jobs whose cache maintenance span can include pixels outside the written area. */
	if(blit->matrix_enable || blit->angle > 0) return true;
	if(hc_g2d_blit_uses_alpha(blit)) return true;
	return !hc_g2d_can_skip_dst_clean_for_overwrite(blit->dst_area, blit->dst_stride, dst_px_size);
}

static bool hc_g2d_fill_needs_dst_clean(uint8_t opa, bool raw_color, bool clear_transparent,
					const lv_area_t * area, lv_coord_t stride_px, uint8_t px_size)
{
	bool overwrite = raw_color || clear_transparent || opa >= LV_OPA_MAX;

	if(!overwrite) return true;
	return !hc_g2d_can_skip_dst_clean_for_overwrite(area, stride_px, px_size);
}

static bool hc_g2d_can_skip_dst_clean_for_overwrite(const lv_area_t * area, lv_coord_t stride_px, uint8_t px_size)
{
#if LV_HC_G2D_CACHE_SAFE_OVERWRITE
	uint32_t start_bytes;
	uint32_t end_bytes;

	if(area == NULL || px_size == 0 || stride_px <= 0) return false;
	if(area->x1 < 0 || area->x2 < area->x1 || area->x2 >= stride_px) return false;

	if(area->x1 == 0 && area->x2 == stride_px - 1) return true;

	if(lv_area_get_height(area) != 1) return false;

	start_bytes = (uint32_t)area->x1 * px_size;
	end_bytes = ((uint32_t)area->x2 + 1U) * px_size;
	return ((start_bytes & HC_MEM_ALIGN_MASK) == 0) && ((end_bytes & HC_MEM_ALIGN_MASK) == 0);
#else
	LV_UNUSED(area);
	LV_UNUSED(stride_px);
	LV_UNUSED(px_size);
	return false;
#endif
}

static uint32_t hc_g2d_area_cache_span(const lv_area_t * area, lv_coord_t stride_px, uint8_t px_size)
{
	uint32_t pitch = (uint32_t)stride_px * px_size;
	uint32_t width_bytes = (uint32_t)lv_area_get_width(area) * px_size;
	uint32_t height = (uint32_t)lv_area_get_height(area);

	if(height == 0 || width_bytes == 0) return 0;
	return (height - 1U) * pitch + width_bytes;
}

static void hc_g2d_cache_clean_region(const void * addr, uint32_t len)
{
	uintptr_t start;
	uintptr_t end;

	if(addr == NULL || len == 0) return;

	start = ((uintptr_t)addr) & ~((uintptr_t)HC_MEM_ALIGN_MASK);
	end = (((uintptr_t)addr + len + HC_MEM_ALIGN_MASK) & ~((uintptr_t)HC_MEM_ALIGN_MASK));
	hc_g2d_cache_clean((void *)start, (uint32_t)(end - start));
}

static void hc_g2d_cache_invalidate_region(const void * addr, uint32_t len)
{
	uintptr_t start;
	uintptr_t end;

	if(addr == NULL || len == 0) return;

	start = ((uintptr_t)addr) & ~((uintptr_t)HC_MEM_ALIGN_MASK);
	end = (((uintptr_t)addr + len + HC_MEM_ALIGN_MASK) & ~((uintptr_t)HC_MEM_ALIGN_MASK));
	hc_g2d_cache_invalidate((void *)start, (uint32_t)(end - start));
}

/**********************
 *   STATIC FUNCTIONS
 **********************/

static int32_t hc_g2d_evaluate_cb(lv_draw_unit_t * draw_unit, lv_draw_task_t * task)
{
	const lv_draw_dsc_base_t * base_dsc = task->draw_dsc;
	const lv_layer_t * layer = base_dsc->layer;
	hc_g2d_target_class_t target_class;
	const char * reason;
	const char * task_type;
	const char * layer_cf;
	hc_g2d_dst_access_t access = HC_G2D_ACCESS_RMW;

	LV_UNUSED(draw_unit);

	task_type = hc_g2d_task_type_str(task->type);
	layer_cf = hc_g2d_cf_str(layer ? layer->color_format : LV_COLOR_FORMAT_UNKNOWN);
	target_class = hc_g2d_classify_target_layer(layer);

	if(layer == NULL) {
		LV_LOG_INFO("eval reject: task=%s target=%s layer=null", task_type, hc_g2d_target_class_str(target_class));
		return 0;
	}
	if(!hc_g2d_dest_cf_supported(layer->color_format)) {
		LV_LOG_INFO("eval reject: task=%s target=%s layer_cf=%s area=" HC_G2D_AREA_FMT " clip=" HC_G2D_AREA_FMT
			    " reason=dest_cf",
			    task_type, hc_g2d_target_class_str(target_class), layer_cf, HC_G2D_AREA_ARGS(&task->_real_area),
			    HC_G2D_AREA_ARGS(&task->clip_area));
		return 0;
	}
	if(hc_g2d_task_too_small(task)) {
		LV_LOG_INFO("eval reject: task=%s target=%s layer_cf=%s area=" HC_G2D_AREA_FMT " clip=" HC_G2D_AREA_FMT
			    " reason=too_small",
			    task_type, hc_g2d_target_class_str(target_class), layer_cf, HC_G2D_AREA_ARGS(&task->_real_area),
			    HC_G2D_AREA_ARGS(&task->clip_area));
		return 0;
	}

	switch(task->type) {
	case LV_DRAW_TASK_TYPE_FILL: {
		const lv_draw_fill_dsc_t * draw_dsc = task->draw_dsc;

		if(draw_dsc->radius != 0) {
			LV_LOG_INFO("eval reject: task=%s target=%s layer_cf=%s area=" HC_G2D_AREA_FMT " reason=radius",
				    task_type, hc_g2d_target_class_str(target_class), layer_cf, HC_G2D_AREA_ARGS(&task->_real_area));
			return 0;
		}
		if(draw_dsc->grad.dir != LV_GRAD_DIR_NONE) {
			LV_LOG_INFO("eval reject: task=%s target=%s layer_cf=%s area=" HC_G2D_AREA_FMT " reason=gradient",
				    task_type, hc_g2d_target_class_str(target_class), layer_cf, HC_G2D_AREA_ARGS(&task->_real_area));
			return 0;
		}

		access = hc_g2d_classify_fill_access(draw_dsc);

		if(task->preference_score > 70) {
			task->preference_score = 70;
			task->preferred_draw_unit_id = DRAW_UNIT_ID_HC_G2D;
		}
		LV_LOG_INFO("eval accept: task=%s target=%s layer_cf=%s area=" HC_G2D_AREA_FMT
			    " access=%s score=%u unit=%u",
			    task_type, hc_g2d_target_class_str(target_class), layer_cf, HC_G2D_AREA_ARGS(&task->_real_area),
			    hc_g2d_dst_access_str(access), (unsigned)task->preference_score,
			    (unsigned)DRAW_UNIT_ID_HC_G2D);
		return 1;
	}
	case LV_DRAW_TASK_TYPE_IMAGE: {
		const lv_draw_image_dsc_t * draw_dsc = task->draw_dsc;

		reason = hc_g2d_image_dsc_reject_reason(draw_dsc, false);
		if(reason) {
			LV_LOG_INFO("eval reject: task=%s target=%s layer_cf=%s src_cf=%s area=" HC_G2D_AREA_FMT
				    " reason=%s",
				    task_type, hc_g2d_target_class_str(target_class), layer_cf, hc_g2d_cf_str(draw_dsc->header.cf),
				    HC_G2D_AREA_ARGS(&task->_real_area), reason);
			return 0;
		}
		reason = hc_g2d_can_blend_with_dest_reject_reason(layer->color_format, draw_dsc, false);
		if(reason) {
			LV_LOG_INFO("eval reject: task=%s target=%s layer_cf=%s src_cf=%s area=" HC_G2D_AREA_FMT
				    " reason=%s",
				    task_type, hc_g2d_target_class_str(target_class), layer_cf, hc_g2d_cf_str(draw_dsc->header.cf),
				    HC_G2D_AREA_ARGS(&task->_real_area), reason);
			return 0;
		}
		access = hc_g2d_classify_image_access(draw_dsc, false);

		if(task->preference_score > 70) {
			task->preference_score = 70;
			task->preferred_draw_unit_id = DRAW_UNIT_ID_HC_G2D;
		}
		LV_LOG_INFO("eval accept: task=%s target=%s layer_cf=%s src_cf=%s area=" HC_G2D_AREA_FMT
			    " access=%s alpha=%d rot=%d scale=%d tile=%d clip_radius=%d score=%u unit=%u",
			    task_type, hc_g2d_target_class_str(target_class), layer_cf, hc_g2d_cf_str(draw_dsc->header.cf),
			    HC_G2D_AREA_ARGS(&task->_real_area), hc_g2d_dst_access_str(access),
			    draw_dsc->opa < LV_OPA_MAX ? 1 : 0, (int)draw_dsc->rotation,
			    (draw_dsc->scale_x != LV_SCALE_NONE || draw_dsc->scale_y != LV_SCALE_NONE) ? 1 : 0,
			    draw_dsc->tile ? 1 : 0, (int)draw_dsc->clip_radius, (unsigned)task->preference_score,
			    (unsigned)DRAW_UNIT_ID_HC_G2D);
		return 1;
	}
	case LV_DRAW_TASK_TYPE_LAYER: {
		const lv_draw_image_dsc_t * draw_dsc = task->draw_dsc;

		reason = hc_g2d_image_dsc_reject_reason(draw_dsc, true);
		if(reason) {
			const lv_layer_t * src_layer = (const lv_layer_t *)draw_dsc->src;
			LV_LOG_INFO("eval reject: task=%s target=%s layer_cf=%s src_cf=%s area=" HC_G2D_AREA_FMT
				    " reason=%s",
				    task_type, hc_g2d_target_class_str(target_class), layer_cf,
				    src_layer ? hc_g2d_cf_str(src_layer->color_format) : "NULL",
				    HC_G2D_AREA_ARGS(&task->_real_area), reason);
			return 0;
		}
		reason = hc_g2d_can_blend_with_dest_reject_reason(layer->color_format, draw_dsc, true);
		if(reason) {
			const lv_layer_t * src_layer = (const lv_layer_t *)draw_dsc->src;
			LV_LOG_INFO("eval reject: task=%s target=%s layer_cf=%s src_cf=%s area=" HC_G2D_AREA_FMT
				    " reason=%s",
				    task_type, hc_g2d_target_class_str(target_class), layer_cf,
				    src_layer ? hc_g2d_cf_str(src_layer->color_format) : "NULL",
				    HC_G2D_AREA_ARGS(&task->_real_area), reason);
			return 0;
		}
		access = hc_g2d_classify_image_access(draw_dsc, true);

		if(task->preference_score > 70) {
			task->preference_score = 70;
			task->preferred_draw_unit_id = DRAW_UNIT_ID_HC_G2D;
		}
		{
			const lv_layer_t * src_layer = (const lv_layer_t *)draw_dsc->src;
			LV_LOG_INFO("eval accept: task=%s target=%s layer_cf=%s src_cf=%s area=" HC_G2D_AREA_FMT
				    " access=%s alpha=%d rot=%d scale=%d tile=%d clip_radius=%d score=%u unit=%u",
				    task_type, hc_g2d_target_class_str(target_class), layer_cf,
				    src_layer ? hc_g2d_cf_str(src_layer->color_format) : "NULL",
				    HC_G2D_AREA_ARGS(&task->_real_area), hc_g2d_dst_access_str(access),
				    draw_dsc->opa < LV_OPA_MAX ? 1 : 0, (int)draw_dsc->rotation,
				    (draw_dsc->scale_x != LV_SCALE_NONE || draw_dsc->scale_y != LV_SCALE_NONE) ? 1 : 0,
				    draw_dsc->tile ? 1 : 0, (int)draw_dsc->clip_radius, (unsigned)task->preference_score,
				    (unsigned)DRAW_UNIT_ID_HC_G2D);
		}
		return 1;
	}
	default:
		LV_LOG_INFO("eval reject: task=%s target=%s layer_cf=%s area=" HC_G2D_AREA_FMT " reason=task_type",
			    task_type, hc_g2d_target_class_str(target_class), layer_cf, HC_G2D_AREA_ARGS(&task->_real_area));
		return 0;
	}
}

static int32_t hc_g2d_dispatch_cb(lv_draw_unit_t * draw_unit, lv_layer_t * layer)
{
	lv_draw_hc_g2d_unit_t * unit = (lv_draw_hc_g2d_unit_t *)draw_unit;
	lv_draw_task_t * task;
	hc_g2d_exec_policy_t exec_policy;
	hc_g2d_target_class_t target_class;
	const char * task_type;
	const char * layer_cf;

#if !LV_HC_G2D_FORCE_SYNC
	pthread_mutex_lock(&unit->task_mutex);
	if(unit->task_act) {
		pthread_mutex_unlock(&unit->task_mutex);
		return 0;
	}
	pthread_mutex_unlock(&unit->task_mutex);
#else
	LV_UNUSED(unit);
#endif

	task = lv_draw_get_available_task(layer, NULL, DRAW_UNIT_ID_HC_G2D);
	if(!task || task->preferred_draw_unit_id != DRAW_UNIT_ID_HC_G2D) return LV_DRAW_UNIT_IDLE;

	if(lv_draw_layer_alloc_buf(layer) == NULL) {
		LV_LOG_WARN("dispatch reject: layer buffer alloc failed layer=%p cf=%s", (void *)layer,
			    hc_g2d_cf_str(layer ? layer->color_format : LV_COLOR_FORMAT_UNKNOWN));
		return LV_DRAW_UNIT_IDLE;
	}

	task_type = hc_g2d_task_type_str(task->type);
	layer_cf = hc_g2d_cf_str(layer ? layer->color_format : LV_COLOR_FORMAT_UNKNOWN);
	target_class = hc_g2d_classify_target_layer(layer);

	exec_policy = hc_g2d_choose_exec_policy(task);
#if LV_HC_G2D_FORCE_SYNC
	if(exec_policy == HC_G2D_EXEC_ASYNC) exec_policy = HC_G2D_EXEC_SYNC;
#endif
	LV_LOG_INFO("dispatch: task=%s target=%s layer_cf=%s area=" HC_G2D_AREA_FMT " policy=%s state=%d score=%u",
		    task_type, hc_g2d_target_class_str(target_class), layer_cf, HC_G2D_AREA_ARGS(&task->_real_area),
		    hc_g2d_exec_policy_str(exec_policy), task->state, (unsigned)task->preference_score);
	if(exec_policy == HC_G2D_EXEC_FALLBACK) {
		LV_LOG_INFO("dispatch fallback: task=%s target=%s layer_cf=%s area=" HC_G2D_AREA_FMT,
			    task_type, hc_g2d_target_class_str(target_class), layer_cf, HC_G2D_AREA_ARGS(&task->_real_area));
		return LV_DRAW_UNIT_IDLE;
	}

	task->state = LV_DRAW_TASK_STATE_IN_PROGRESS;
	task->draw_unit = draw_unit;

	if(exec_policy == HC_G2D_EXEC_SYNC) {
		/* The root ARGB8888 screen layer is the hot path where software text/glyph rendering and
		 * read-modify-write GE jobs most frequently touch the same draw buffer in one frame.
		 * Keep the validated overwrite-style whitelist async and serialize the rest here. */
		LV_LOG_INFO("dispatch sync: task=%s target=%s layer_cf=%s area=" HC_G2D_AREA_FMT,
			    task_type, hc_g2d_target_class_str(target_class), layer_cf, HC_G2D_AREA_ARGS(&task->_real_area));
		hc_g2d_execute(task);
		task->state = LV_DRAW_TASK_STATE_FINISHED;
		lv_draw_dispatch_request();
		return 1;
	}

#if !LV_HC_G2D_FORCE_SYNC
	pthread_mutex_lock(&unit->task_mutex);
	unit->task_act = task;
	pthread_cond_signal(&unit->task_cond);
	pthread_mutex_unlock(&unit->task_mutex);

	LV_LOG_INFO("dispatch async queued: task=%s target=%s layer_cf=%s area=" HC_G2D_AREA_FMT,
		    task_type, hc_g2d_target_class_str(target_class), layer_cf, HC_G2D_AREA_ARGS(&task->_real_area));

	return 1;
#else
	return LV_DRAW_UNIT_IDLE;
#endif
}

static int32_t hc_g2d_delete_cb(lv_draw_unit_t * draw_unit)
{
	lv_draw_hc_g2d_unit_t * unit = (lv_draw_hc_g2d_unit_t *)draw_unit;

	if(unit->thread_inited) {
		pthread_mutex_lock(&unit->task_mutex);
		unit->exit_thread = true;
		pthread_cond_signal(&unit->task_cond);
		pthread_mutex_unlock(&unit->task_mutex);
		pthread_join(unit->thread, NULL);
		unit->thread_inited = false;
	}

	pthread_cond_destroy(&unit->task_cond);
	pthread_mutex_destroy(&unit->task_mutex);
	return LV_RESULT_OK;
}

static int32_t hc_g2d_wait_for_finish_cb(lv_draw_unit_t * draw_unit)
{
	lv_draw_hc_g2d_unit_t * unit = (lv_draw_hc_g2d_unit_t *)draw_unit;

	pthread_mutex_lock(&unit->task_mutex);
	while(unit->task_act != NULL) {
		pthread_cond_wait(&unit->task_cond, &unit->task_mutex);
	}
	pthread_mutex_unlock(&unit->task_mutex);

	return 1;
}

static void hc_g2d_execute(lv_draw_task_t * task)
{
	const char * task_type = hc_g2d_task_type_str(task ? task->type : LV_DRAW_TASK_TYPE_NONE);
	lv_area_t area = { 0 };
	lv_area_t clip_area = { 0 };

	if(task) {
		area = task->_real_area;
		clip_area = task->clip_area;
	}

	LV_LOG_TRACE("execute begin: task=%s area=" HC_G2D_AREA_FMT " clip=" HC_G2D_AREA_FMT,
		     task_type, HC_G2D_AREA_ARGS(&area), HC_G2D_AREA_ARGS(&clip_area));

	switch(task->type) {
	case LV_DRAW_TASK_TYPE_FILL:
		hc_g2d_fill(task, task->draw_dsc);
		break;
	case LV_DRAW_TASK_TYPE_IMAGE:
		hc_g2d_image(task, task->draw_dsc, &task->area);
		break;
	case LV_DRAW_TASK_TYPE_LAYER:
		hc_g2d_layer(task, task->draw_dsc, &task->area);
		break;
	default:
		break;
	}

	LV_LOG_TRACE("execute end: task=%s", task_type);
}

#if !LV_HC_G2D_FORCE_SYNC
static void * hc_g2d_render_thread_cb(void * arg)
{
	lv_draw_hc_g2d_unit_t * unit = (lv_draw_hc_g2d_unit_t *)arg;

	while(true) {
		lv_draw_task_t * task;

		pthread_mutex_lock(&unit->task_mutex);
		while(unit->task_act == NULL && !unit->exit_thread) {
			pthread_cond_wait(&unit->task_cond, &unit->task_mutex);
		}

		if(unit->exit_thread) {
			pthread_mutex_unlock(&unit->task_mutex);
			break;
		}

		task = unit->task_act;
		pthread_mutex_unlock(&unit->task_mutex);

		hc_g2d_execute(task);

		pthread_mutex_lock(&unit->task_mutex);
		if(unit->task_act == task) {
			task->state = LV_DRAW_TASK_STATE_FINISHED;
			unit->task_act = NULL;
		}
		pthread_cond_broadcast(&unit->task_cond);
		pthread_mutex_unlock(&unit->task_mutex);

		lv_draw_dispatch_request();
	}

	return NULL;
}
#endif

static void hc_g2d_fill(lv_draw_task_t * task, const lv_draw_fill_dsc_t * draw_dsc)
{
	lv_layer_t * layer = task->target_layer;
	lv_area_t draw_area;
	HCGESurfacePixelFormat dest_fmt;

	if(!lv_area_intersect(&draw_area, &task->area, &task->clip_area)) {
		LV_LOG_INFO("fill skip: no intersection area=" HC_G2D_AREA_FMT " clip=" HC_G2D_AREA_FMT,
			    HC_G2D_AREA_ARGS(&task->area), HC_G2D_AREA_ARGS(&task->clip_area));
		return;
	}

	dest_fmt = hc_g2d_cf_to_ge_format(layer->color_format);
	if(dest_fmt == HCGE_DSPF_UNKNOWN) {
		LV_LOG_WARN("fill fallback: unsupported dst cf=%s", hc_g2d_cf_str(layer->color_format));
		return;
	}

	lv_area_move(&draw_area, -layer->buf_area.x1, -layer->buf_area.y1);
	if(!ge_rect_fill(layer->draw_buf->data, layer->draw_buf->header.stride / hc_g2d_color_format_get_size(layer->color_format),
			 dest_fmt, &draw_area, draw_dsc->color, draw_dsc->opa, false)) {
		lv_draw_fill_dsc_t fallback_dsc = *draw_dsc;
		LV_LOG_INFO("fill fallback: ge_rect_fill failed dst_cf=%s area=" HC_G2D_AREA_FMT " opa=%u",
			    hc_g2d_cf_str(layer->color_format), HC_G2D_AREA_ARGS(&draw_area), (unsigned)draw_dsc->opa);
		lv_draw_sw_fill(task, &fallback_dsc, &task->area);
	}
}

static void hc_g2d_image(lv_draw_task_t * task, const lv_draw_image_dsc_t * draw_dsc, const lv_area_t * coords)
{
	if(draw_dsc->tile) {
		lv_draw_image_tiled_helper(task, draw_dsc, coords, hc_g2d_image_core_cb);
	}
	else {
		lv_draw_image_normal_helper(task, draw_dsc, coords, hc_g2d_image_core_cb);
	}
}

static void hc_g2d_layer(lv_draw_task_t * task, const lv_draw_image_dsc_t * draw_dsc, const lv_area_t * coords)
{
	lv_layer_t * layer_to_draw = (lv_layer_t *)draw_dsc->src;
	lv_draw_image_dsc_t new_draw_dsc;

	if(layer_to_draw->draw_buf == NULL) {
		LV_LOG_INFO("layer fallback: src layer has no draw_buf area=" HC_G2D_AREA_FMT, HC_G2D_AREA_ARGS(coords));
		return;
	}
	if(hc_g2d_uses_premultiplied_alpha(layer_to_draw->color_format)) {
		LV_LOG_INFO("layer fallback: premult src_cf=%s area=" HC_G2D_AREA_FMT,
			    hc_g2d_cf_str(layer_to_draw->color_format), HC_G2D_AREA_ARGS(coords));
		lv_draw_sw_layer(task, draw_dsc, coords);
		return;
	}

	new_draw_dsc = *draw_dsc;
	new_draw_dsc.src = layer_to_draw->draw_buf;
	new_draw_dsc.header = layer_to_draw->draw_buf->header;

	hc_g2d_image(task, &new_draw_dsc, coords);
}

static bool hc_g2d_blit_clip_radius_mask(lv_draw_task_t * task, const lv_draw_image_dsc_t * draw_dsc,
					 const lv_draw_buf_t * decoded, const lv_area_t * img_coords,
					 const lv_area_t * clipped_img_area)
{
#if LV_DRAW_SW_COMPLEX
	lv_layer_t * layer;
	lv_area_t rel_clip_area;
	lv_area_t rel_img_area;
	lv_area_t src_area;
	lv_area_t dst_area;
	lv_area_t crop_area;
	lv_area_t mask_full_area;
	lv_area_t mask_area;
	lv_coord_t mask_stride;
	const uint8_t * mask_buf;
	uint8_t dst_px_size;
	uint8_t src_px_size;
	uint32_t src_stride_bytes;
	lv_coord_t dst_stride;
	lv_coord_t src_stride;
	HCGESurfacePixelFormat dst_fmt;
	HCGESurfacePixelFormat src_fmt;
	int32_t img_w;
	int32_t img_h;
	bool transformed;
	const int32_t * matrix_ptr = NULL;
	bool ret;
#if LV_HC_G2D_USE_MATRIX_TRANSFORM
	int32_t matrix[9];
#endif

	if(task == NULL || draw_dsc == NULL || decoded == NULL || img_coords == NULL || clipped_img_area == NULL) {
		LV_LOG_WARN("clip_radius mask reject: invalid args task=%p dsc=%p decoded=%p img=%p clip=%p",
			    (void *)task, (const void *)draw_dsc, (const void *)decoded,
			    (const void *)img_coords, (const void *)clipped_img_area);
		return false;
	}
	if(draw_dsc->clip_radius <= 0) {
		LV_LOG_INFO("clip_radius mask reject: radius=%d image=" HC_G2D_AREA_FMT,
			    (int)draw_dsc->clip_radius, HC_G2D_AREA_ARGS(img_coords));
		return false;
	}
	transformed = draw_dsc->rotation != 0 || draw_dsc->scale_x != LV_SCALE_NONE || draw_dsc->scale_y != LV_SCALE_NONE;
#if !LV_HC_G2D_USE_MATRIX_TRANSFORM
	if(transformed) {
		LV_LOG_INFO("clip_radius mask reject: matrix disabled rot=%d scale_x=%d scale_y=%d image="
			    HC_G2D_AREA_FMT,
			    (int)draw_dsc->rotation, (int)draw_dsc->scale_x, (int)draw_dsc->scale_y,
			    HC_G2D_AREA_ARGS(img_coords));
		return false;
	}
#endif
	if(draw_dsc->tile || draw_dsc->bitmap_mask_src != NULL || draw_dsc->recolor_opa > LV_OPA_MIN ||
	   draw_dsc->colorkey != NULL) {
		LV_LOG_INFO("clip_radius mask reject: unsupported image dsc tile=%d bitmap_mask=%p recolor_opa=%u"
			    " colorkey=%p image=" HC_G2D_AREA_FMT,
			    draw_dsc->tile ? 1 : 0, (const void *)draw_dsc->bitmap_mask_src,
			    (unsigned)draw_dsc->recolor_opa, (const void *)draw_dsc->colorkey,
			    HC_G2D_AREA_ARGS(img_coords));
		return false;
	}
	if(decoded->header.cf == LV_COLOR_FORMAT_RGB565A8 || decoded->header.cf == LV_COLOR_FORMAT_A8 ||
	   decoded->header.cf == LV_COLOR_FORMAT_L8 || decoded->header.cf == LV_COLOR_FORMAT_AL88 ||
	   hc_g2d_uses_premultiplied_alpha(decoded->header.cf)) {
		LV_LOG_INFO("clip_radius mask reject: unsupported decoded cf=%s premult=%d image=" HC_G2D_AREA_FMT,
			    hc_g2d_cf_str(decoded->header.cf),
			    hc_g2d_uses_premultiplied_alpha(decoded->header.cf) ? 1 : 0,
			    HC_G2D_AREA_ARGS(img_coords));
		return false;
	}
	if(decoded->header.w == 0 || decoded->header.h == 0) {
		LV_LOG_INFO("clip_radius mask reject: decoded size zero decoded=%" LV_PRIu32 "x%" LV_PRIu32
			    " image=" HC_G2D_AREA_FMT,
			    decoded->header.w, decoded->header.h, HC_G2D_AREA_ARGS(img_coords));
		return false;
	}
	img_w = lv_area_get_width(img_coords);
	img_h = lv_area_get_height(img_coords);
	if(img_w <= 0 || img_h <= 0) {
		LV_LOG_INFO("clip_radius mask reject: image area invalid image=" HC_G2D_AREA_FMT,
			    HC_G2D_AREA_ARGS(img_coords));
		return false;
	}

	layer = task->target_layer;
	if(layer == NULL || layer->draw_buf == NULL) {
		LV_LOG_WARN("clip_radius mask reject: missing target layer layer=%p draw_buf=%p image="
			    HC_G2D_AREA_FMT,
			    (void *)layer, layer ? (void *)layer->draw_buf : NULL, HC_G2D_AREA_ARGS(img_coords));
		return false;
	}

	dst_px_size = hc_g2d_color_format_get_size(layer->color_format);
	src_px_size = hc_g2d_color_format_get_size(decoded->header.cf);
	if(dst_px_size == 0 || src_px_size == 0) {
		LV_LOG_INFO("clip_radius mask reject: px size zero dst_cf=%s src_cf=%s image=" HC_G2D_AREA_FMT,
			    hc_g2d_cf_str(layer->color_format), hc_g2d_cf_str(decoded->header.cf),
			    HC_G2D_AREA_ARGS(img_coords));
		return false;
	}
	if(layer->draw_buf->header.stride % dst_px_size) {
		LV_LOG_INFO("clip_radius mask reject: dst stride unaligned dst_cf=%s stride=%" LV_PRIu32
			    " px=%u image=" HC_G2D_AREA_FMT,
			    hc_g2d_cf_str(layer->color_format), layer->draw_buf->header.stride,
			    (unsigned)dst_px_size, HC_G2D_AREA_ARGS(img_coords));
		return false;
	}

	dst_fmt = hc_g2d_cf_to_ge_format(layer->color_format);
	src_fmt = hc_g2d_cf_to_ge_format(decoded->header.cf);
	if(dst_fmt == HCGE_DSPF_UNKNOWN || src_fmt == HCGE_DSPF_UNKNOWN) {
		LV_LOG_INFO("clip_radius mask reject: ge fmt unknown dst_cf=%s src_cf=%s image=" HC_G2D_AREA_FMT,
			    hc_g2d_cf_str(layer->color_format), hc_g2d_cf_str(decoded->header.cf),
			    HC_G2D_AREA_ARGS(img_coords));
		return false;
	}

	src_stride_bytes = decoded->header.stride ? decoded->header.stride : decoded->header.w * src_px_size;
	if(src_stride_bytes % src_px_size) {
		LV_LOG_INFO("clip_radius mask reject: src stride unaligned src_cf=%s stride=%" LV_PRIu32
			    " px=%u image=" HC_G2D_AREA_FMT,
			    hc_g2d_cf_str(decoded->header.cf), src_stride_bytes, (unsigned)src_px_size,
			    HC_G2D_AREA_ARGS(img_coords));
		return false;
	}
	dst_stride = layer->draw_buf->header.stride / dst_px_size;
	src_stride = src_stride_bytes / src_px_size;

	dst_area = *clipped_img_area;
	lv_area_move(&dst_area, -layer->buf_area.x1, -layer->buf_area.y1);
	crop_area = *clipped_img_area;
	lv_area_move(&crop_area, -layer->buf_area.x1, -layer->buf_area.y1);

	mask_full_area = draw_dsc->image_area;
	if(lv_area_get_width(&mask_full_area) <= 0 || lv_area_get_height(&mask_full_area) <= 0) {
		mask_full_area = *img_coords;
	}

#if LV_HC_G2D_USE_MATRIX_TRANSFORM
	if(transformed) {
		if(decoded->header.w != (uint32_t)img_w || decoded->header.h != (uint32_t)img_h) {
			LV_LOG_INFO("clip_radius mask reject: decoded/img size mismatch decoded=%" LV_PRIu32 "x%" LV_PRIu32
				    " img=%dx%d image=" HC_G2D_AREA_FMT,
				    decoded->header.w, decoded->header.h, (int)img_w, (int)img_h,
				    HC_G2D_AREA_ARGS(img_coords));
			return false;
		}
		if(!hc_g2d_make_image_matrix(layer, img_coords, draw_dsc, matrix)) {
			LV_LOG_INFO("clip_radius mask reject: matrix build failed rot=%d scale_x=%d scale_y=%d image="
				    HC_G2D_AREA_FMT,
				    (int)draw_dsc->rotation, (int)draw_dsc->scale_x, (int)draw_dsc->scale_y,
				    HC_G2D_AREA_ARGS(img_coords));
			return false;
		}
		matrix_ptr = matrix;

		src_area.x1 = 0;
		src_area.y1 = 0;
		src_area.x2 = img_w - 1;
		src_area.y2 = img_h - 1;

		mask_area.x1 = img_coords->x1 - mask_full_area.x1;
		mask_area.y1 = img_coords->y1 - mask_full_area.y1;
		mask_area.x2 = mask_area.x1 + img_w - 1;
		mask_area.y2 = mask_area.y1 + img_h - 1;
	}
	else
#endif
	{
		rel_clip_area = *clipped_img_area;
		rel_img_area = *img_coords;
		lv_area_move(&rel_clip_area, -img_coords->x1, -img_coords->y1);
		lv_area_move(&rel_img_area, -img_coords->x1, -img_coords->y1);
		if(!lv_area_intersect(&src_area, &rel_clip_area, &rel_img_area)) return true;

		mask_area.x1 = clipped_img_area->x1 - mask_full_area.x1;
		mask_area.y1 = clipped_img_area->y1 - mask_full_area.y1;
		mask_area.x2 = mask_area.x1 + lv_area_get_width(clipped_img_area) - 1;
		mask_area.y2 = mask_area.y1 + lv_area_get_height(clipped_img_area) - 1;
	}

	if(mask_area.x1 < 0 || mask_area.y1 < 0 ||
	   mask_area.x2 >= lv_area_get_width(&mask_full_area) ||
	   mask_area.y2 >= lv_area_get_height(&mask_full_area)) {
		LV_LOG_INFO("clip_radius mask reject: mask area out of bounds image=" HC_G2D_AREA_FMT
			    " clip=" HC_G2D_AREA_FMT " mask=" HC_G2D_AREA_FMT,
			    HC_G2D_AREA_ARGS(&mask_full_area), HC_G2D_AREA_ARGS(clipped_img_area),
			    HC_G2D_AREA_ARGS(&mask_area));
		return false;
	}

	mask_buf = hc_g2d_get_round_mask(&mask_full_area, draw_dsc->clip_radius, &mask_stride);
	if(mask_buf == NULL || mask_stride <= 0) {
		LV_LOG_INFO("clip_radius mask reject: round mask unavailable image=" HC_G2D_AREA_FMT
			    " clip=" HC_G2D_AREA_FMT " mask_full=" HC_G2D_AREA_FMT
			    " radius=%d stride=%d",
			    HC_G2D_AREA_ARGS(img_coords), HC_G2D_AREA_ARGS(clipped_img_area),
			    HC_G2D_AREA_ARGS(&mask_full_area), (int)draw_dsc->clip_radius,
			    (int)mask_stride);
		return false;
	}

	LV_LOG_TRACE("clip_radius mask submit: src_cf=%s dst_cf=%s src=" HC_G2D_AREA_FMT
		     " dst=" HC_G2D_AREA_FMT " mask=" HC_G2D_AREA_FMT " radius=%d matrix=%d",
		     hc_g2d_cf_str(decoded->header.cf), hc_g2d_cf_str(layer->color_format),
		     HC_G2D_AREA_ARGS(&src_area), HC_G2D_AREA_ARGS(&dst_area), HC_G2D_AREA_ARGS(&mask_area),
		     (int)draw_dsc->clip_radius, transformed ? 1 : 0);

	ret = hc_g2d_blit_a8_mask(layer->draw_buf->data, &dst_area, dst_stride, dst_fmt, &crop_area,
				  decoded->data, &src_area, src_stride, src_fmt, mask_buf, &mask_area,
				  mask_stride, draw_dsc->opa, matrix_ptr, false);
	hc_g2d_put_round_mask(mask_buf);
	if(!ret) {
		LV_LOG_INFO("clip_radius mask reject: a8 mask blit failed src_cf=%s dst_cf=%s src="
			    HC_G2D_AREA_FMT " dst=" HC_G2D_AREA_FMT " mask=" HC_G2D_AREA_FMT
			    " radius=%d matrix=%d opa=%u",
			    hc_g2d_cf_str(decoded->header.cf), hc_g2d_cf_str(layer->color_format),
			    HC_G2D_AREA_ARGS(&src_area), HC_G2D_AREA_ARGS(&dst_area),
			    HC_G2D_AREA_ARGS(&mask_area), (int)draw_dsc->clip_radius,
			    transformed ? 1 : 0, (unsigned)draw_dsc->opa);
	}
	return ret;
#else
	LV_UNUSED(task);
	LV_UNUSED(draw_dsc);
	LV_UNUSED(decoded);
	LV_UNUSED(img_coords);
	LV_UNUSED(clipped_img_area);
	LV_LOG_INFO("clip_radius mask reject: LV_DRAW_SW_COMPLEX disabled");
	return false;
#endif
}

static void hc_g2d_image_core_cb(lv_draw_task_t * task, const lv_draw_image_dsc_t * draw_dsc,
				 const lv_image_decoder_dsc_t * decoder_dsc, lv_draw_image_sup_t * sup,
				 const lv_area_t * img_coords, const lv_area_t * clipped_img_area)
{
	lv_layer_t * layer = task->target_layer;
	const lv_draw_buf_t * decoded = decoder_dsc->decoded;
	lv_area_t src_area;
	lv_area_t dst_area;
	lv_area_t crop_area;
	lv_area_t draw_area;
	lv_point_t pivot;
	hc_g2d_blit_t blit;
	uint8_t src_px_size;
	uint32_t src_stride_bytes;

	LV_UNUSED(sup);

	if(decoded == NULL) {
		LV_LOG_INFO("image fallback: decoded null img=" HC_G2D_AREA_FMT " clip=" HC_G2D_AREA_FMT,
			    HC_G2D_AREA_ARGS(img_coords), HC_G2D_AREA_ARGS(clipped_img_area));
		lv_draw_sw_image(task, draw_dsc, img_coords);
		return;
	}
	if(decoded->header.cf == LV_COLOR_FORMAT_RGB565A8) {
		const uint8_t * mask_buf;

		if(draw_dsc->rotation != 0 || draw_dsc->scale_x != LV_SCALE_NONE || draw_dsc->scale_y != LV_SCALE_NONE) {
			LV_LOG_INFO("image fallback: rgb565a8 transform rot=%d scale_x=%d scale_y=%d img=" HC_G2D_AREA_FMT,
				    (int)draw_dsc->rotation, (int)draw_dsc->scale_x, (int)draw_dsc->scale_y,
				    HC_G2D_AREA_ARGS(img_coords));
			lv_draw_sw_image(task, draw_dsc, img_coords);
			return;
		}

		lv_area_t rel_clip_area = *clipped_img_area;
		lv_area_t rel_img_area = *img_coords;

		lv_area_move(&rel_clip_area, -img_coords->x1, -img_coords->y1);
		lv_area_move(&rel_img_area, -img_coords->x1, -img_coords->y1);

		if(!lv_area_intersect(&src_area, &rel_clip_area, &rel_img_area)) {
			LV_LOG_INFO("image skip: rgb565a8 no src intersection img=" HC_G2D_AREA_FMT " clip=" HC_G2D_AREA_FMT,
				    HC_G2D_AREA_ARGS(img_coords), HC_G2D_AREA_ARGS(clipped_img_area));
			return;
		}

		dst_area = *clipped_img_area;
		lv_area_move(&dst_area, -layer->buf_area.x1, -layer->buf_area.y1);
		crop_area = *clipped_img_area;
		lv_area_move(&crop_area, -layer->buf_area.x1, -layer->buf_area.y1);
		mask_buf = (const uint8_t *)decoded->data + decoded->header.stride * decoded->header.h;

		if(!hc_g2d_blit_rgb565a8(layer->draw_buf->data, &dst_area,
					 layer->draw_buf->header.stride / hc_g2d_color_format_get_size(layer->color_format),
					 hc_g2d_cf_to_ge_format(layer->color_format), &crop_area, decoded->data, &src_area,
					 decoded->header.stride / 2, mask_buf, decoded->header.stride / 2, draw_dsc->opa)) {
			LV_LOG_INFO("image fallback: rgb565a8 blit failed dst_cf=%s src=" HC_G2D_AREA_FMT
				    " dst=" HC_G2D_AREA_FMT " opa=%u",
				    hc_g2d_cf_str(layer->color_format), HC_G2D_AREA_ARGS(&src_area),
				    HC_G2D_AREA_ARGS(&dst_area), (unsigned)draw_dsc->opa);
			lv_draw_sw_image(task, draw_dsc, img_coords);
		}
		return;
	}
	if(!hc_g2d_src_cf_supported(decoded->header.cf) || hc_g2d_uses_premultiplied_alpha(decoded->header.cf)) {
		LV_LOG_INFO("image fallback: decoded src cf unsupported src_cf=%s premult=%d img=" HC_G2D_AREA_FMT,
			    hc_g2d_cf_str(decoded->header.cf),
			    hc_g2d_uses_premultiplied_alpha(decoded->header.cf) ? 1 : 0,
			    HC_G2D_AREA_ARGS(img_coords));
		lv_draw_sw_image(task, draw_dsc, img_coords);
		return;
	}

	src_px_size = hc_g2d_color_format_get_size(decoded->header.cf);
	if(src_px_size == 0) {
		LV_LOG_INFO("image fallback: src px size zero src_cf=%s img=" HC_G2D_AREA_FMT,
			    hc_g2d_cf_str(decoded->header.cf), HC_G2D_AREA_ARGS(img_coords));
		lv_draw_sw_image(task, draw_dsc, img_coords);
		return;
	}

	src_stride_bytes = decoded->header.stride ? decoded->header.stride : decoded->header.w * src_px_size;

	if(draw_dsc->clip_radius > 0) {
		if(hc_g2d_blit_clip_radius_mask(task, draw_dsc, decoded, img_coords, clipped_img_area)) {
			return;
		}
		LV_LOG_INFO("image fallback: clip_radius mask blit failed src_cf=%s dst_cf=%s img=" HC_G2D_AREA_FMT
			    " clip=" HC_G2D_AREA_FMT " radius=%d",
			    hc_g2d_cf_str(decoded->header.cf), hc_g2d_cf_str(layer->color_format),
			    HC_G2D_AREA_ARGS(img_coords), HC_G2D_AREA_ARGS(clipped_img_area),
			    (int)draw_dsc->clip_radius);
		lv_draw_sw_image(task, draw_dsc, img_coords);
		return;
	}

	lv_memzero(&blit, sizeof(blit));
	blit.dst_buf = layer->draw_buf->data;
	blit.dst_stride = layer->draw_buf->header.stride / hc_g2d_color_format_get_size(layer->color_format);
	blit.dst_fmt = hc_g2d_cf_to_ge_format(layer->color_format);
	blit.src_buf = decoded->data;
	blit.src_stride = src_stride_bytes / src_px_size;
	blit.src_fmt = hc_g2d_cf_to_ge_format(decoded->header.cf);
	blit.opa = draw_dsc->opa;
	blit.cover = !hc_g2d_cf_has_alpha(decoded->header.cf) && draw_dsc->opa >= LV_OPA_MAX;

	crop_area = *clipped_img_area;
	lv_area_move(&crop_area, -layer->buf_area.x1, -layer->buf_area.y1);
	blit.crop = &crop_area;

	if(draw_dsc->rotation != 0 || draw_dsc->scale_x != LV_SCALE_NONE || draw_dsc->scale_y != LV_SCALE_NONE) {
		if(draw_dsc->rotation != 0) {
			if(draw_dsc->scale_x != LV_SCALE_NONE || draw_dsc->scale_y != LV_SCALE_NONE) {
#if LV_HC_G2D_USE_MATRIX_TRANSFORM
				if(!hc_g2d_make_image_matrix(layer, img_coords, draw_dsc, blit.matrix)) {
					LV_LOG_INFO("image fallback: matrix build failed rot=%d scale_x=%d scale_y=%d img="
						    HC_G2D_AREA_FMT,
						    (int)draw_dsc->rotation, (int)draw_dsc->scale_x,
						    (int)draw_dsc->scale_y, HC_G2D_AREA_ARGS(img_coords));
					lv_draw_sw_image(task, draw_dsc, img_coords);
					return;
				}
				blit.matrix_enable = true;
#else
				LV_LOG_INFO("image fallback: matrix transform disabled rot=%d scale_x=%d scale_y=%d img="
					    HC_G2D_AREA_FMT,
					    (int)draw_dsc->rotation, (int)draw_dsc->scale_x, (int)draw_dsc->scale_y,
					    HC_G2D_AREA_ARGS(img_coords));
				lv_draw_sw_image(task, draw_dsc, img_coords);
				return;
#endif
			}
			else {
				blit.angle = draw_dsc->rotation / 10.0;
				pivot = draw_dsc->pivot;
				blit.pivot = &pivot;
			}
		}

		lv_area_copy(&draw_area, img_coords);
		lv_image_buf_get_transformed_area(&draw_area, lv_area_get_width(img_coords), lv_area_get_height(img_coords),
						  draw_dsc->rotation, draw_dsc->scale_x, draw_dsc->scale_y, &draw_dsc->pivot);
		draw_area.x1 += img_coords->x1;
		draw_area.y1 += img_coords->y1;
		draw_area.x2 += img_coords->x1;
		draw_area.y2 += img_coords->y1;

		src_area.x1 = 0;
		src_area.y1 = 0;
		src_area.x2 = decoded->header.w - 1;
		src_area.y2 = decoded->header.h - 1;
		dst_area = draw_area;
		lv_area_move(&dst_area, -layer->buf_area.x1, -layer->buf_area.y1);
		if(blit.matrix_enable) {
			dst_area = crop_area;
		}

		blit.src_area = &src_area;
		blit.dst_area = &dst_area;
		blit.stretch = !blit.matrix_enable && (draw_dsc->rotation == 0);
	}
	else {
		lv_area_t rel_clip_area = *clipped_img_area;
		lv_area_t rel_img_area = *img_coords;

		lv_area_move(&rel_clip_area, -img_coords->x1, -img_coords->y1);
		lv_area_move(&rel_img_area, -img_coords->x1, -img_coords->y1);

		if(!lv_area_intersect(&src_area, &rel_clip_area, &rel_img_area)) {
			LV_LOG_INFO("image skip: no src intersection img=" HC_G2D_AREA_FMT " clip=" HC_G2D_AREA_FMT,
				    HC_G2D_AREA_ARGS(img_coords), HC_G2D_AREA_ARGS(clipped_img_area));
			return;
		}

		dst_area = *clipped_img_area;
		lv_area_move(&dst_area, -layer->buf_area.x1, -layer->buf_area.y1);

		blit.src_area = &src_area;
		blit.dst_area = &dst_area;
		blit.stretch = true;
	}

	if(!hc_g2d_blit(&blit, true)) {
		LV_LOG_INFO("image fallback: blit failed src_cf=%s dst_cf=%s src=" HC_G2D_AREA_FMT
			    " dst=" HC_G2D_AREA_FMT " opa=%u matrix=%d angle=%d",
			    hc_g2d_cf_str(decoded->header.cf), hc_g2d_cf_str(layer->color_format),
			    HC_G2D_AREA_ARGS(blit.src_area), HC_G2D_AREA_ARGS(blit.dst_area),
			    (unsigned)draw_dsc->opa, blit.matrix_enable ? 1 : 0, (int)blit.angle);
		lv_draw_sw_image(task, draw_dsc, img_coords);
	}
}

static bool ge_rect_fill(void * dest_buf, lv_coord_t dest_stride, HCGESurfacePixelFormat dest_fmt,
			 const lv_area_t * fill_area, lv_color_t color, uint8_t opa, bool raw_color)
{
	int32_t area_w = lv_area_get_width(fill_area);
	int32_t area_h = lv_area_get_height(fill_area);
	bool clear_transparent = false;
	bool need_clean_dst;
	uint8_t px_size;
	uint32_t cache_len;
	uint8_t * cache_ptr;
	hc_g2d_surface_view_t dst_view;
	hcge_state * state = &hcge_ctx->state;
	HCGERectangle drect;

	switch(dest_fmt) {
	case HCGE_DSPF_ARGB1555:
	case HCGE_DSPF_RGB16:
	case HCGE_DSPF_ARGB4444:
		px_size = 2;
		break;
	case HCGE_DSPF_RGB24:
		px_size = 3;
		break;
	case HCGE_DSPF_ARGB:
		px_size = 4;
		break;
	default:
		LV_LOG_WARN("fill reject: unsupported ge fmt=%s area=" HC_G2D_AREA_FMT,
			    hc_g2d_ge_fmt_str(dest_fmt), HC_G2D_AREA_ARGS(fill_area));
		return false;
	}

	cache_ptr = (uint8_t *)dest_buf + (uint32_t)fill_area->y1 * dest_stride * px_size + (uint32_t)fill_area->x1 * px_size;
	cache_len = hc_g2d_area_cache_span(fill_area, dest_stride, px_size);
	clear_transparent = !raw_color && opa <= LV_OPA_MIN && hc_g2d_ge_format_has_alpha(dest_fmt);
	need_clean_dst = hc_g2d_fill_needs_dst_clean(opa, raw_color, clear_transparent, fill_area, dest_stride, px_size);

	if(!hc_g2d_prepare_surface_view(dest_buf, fill_area, dest_stride, px_size, &dst_view)) {
		LV_LOG_WARN("fill reject: dst addr invalid dst=%p size=%" LV_PRIu32 " fmt=%s stride=%" LV_PRId32
			    " area=" HC_G2D_AREA_FMT " align_off=%" LV_PRIu32,
			    dest_buf, dst_view.check_size, hc_g2d_ge_fmt_str(dest_fmt), (int32_t)dest_stride,
			    HC_G2D_AREA_ARGS(fill_area), dst_view.align_offset);
		return false;
	}

	hc_g2d_lock();
	hcge_state_init(state);

	state->destination.config.size.w = dst_view.width;
	state->destination.config.size.h = dst_view.height;
	state->destination.config.format = dest_fmt;
	state->dst.phys = dst_view.phys;
	state->dst.pitch = dst_view.pitch;

	if(opa < LV_OPA_MAX && !raw_color && !clear_transparent) {
		state->drawingflags = HCGE_DSDRAW_BLEND;
	}

	/* FILLRECTANGLE uses draw-state mapping: driver writes dst_blend to SRC and src_blend to PTN. */
	state->src_blend = HCGE_DSBF_SRCALPHA;
	state->dst_blend = HCGE_DSBF_INVSRCALPHA;

	if(clear_transparent) {
		state->color.a = 0x00;
		state->color.r = 0x00;
		state->color.g = 0x00;
		state->color.b = 0x00;
	}
	else {
		state->color.a = opa;
		state->color.r = color.red;
		state->color.g = color.green;
		state->color.b = color.blue;
	}

	state->mod_hw = HCGE_SMF_CLIP;
	state->clip.x1 = fill_area->x1 + dst_view.x_offset_px;
	state->clip.y1 = fill_area->y1;
	state->clip.x2 = fill_area->x2 + dst_view.x_offset_px;
	state->clip.y2 = fill_area->y2;

	drect.x = fill_area->x1 + dst_view.x_offset_px;
	drect.y = fill_area->y1;
	drect.w = area_w;
	drect.h = area_h;

	state->accel = HCGE_DFXL_FILLRECTANGLE;
	if(need_clean_dst) {
		hc_g2d_cache_clean_region(cache_ptr, cache_len);
	}
	LV_LOG_TRACE("fill submit: dst=%p base=%p phys=%p fmt=%s stride=%" LV_PRId32 " area=" HC_G2D_AREA_FMT
		     " opa=%u raw=%d clear=%d clean_dst=%d cache_len=%" LV_PRIu32 " dst_shift=%" LV_PRId32,
		     dest_buf, dst_view.base, (void *)state->dst.phys, hc_g2d_ge_fmt_str(dest_fmt), (int32_t)dest_stride,
		     HC_G2D_AREA_ARGS(fill_area), (unsigned)opa, raw_color ? 1 : 0, clear_transparent ? 1 : 0,
		     need_clean_dst ? 1 : 0, cache_len, (int32_t)dst_view.x_offset_px);
	hcge_set_state(hcge_ctx, state, state->accel);
	if(!hcge_fill_rect(hcge_ctx, &drect)) {
		LV_LOG_WARN("fill submit failed: fmt=%s area=" HC_G2D_AREA_FMT " opa=%u",
			    hc_g2d_ge_fmt_str(dest_fmt), HC_G2D_AREA_ARGS(fill_area), (unsigned)opa);
		hc_g2d_unlock();
		return false;
	}
	if(hcge_engine_sync(hcge_ctx) != 0) {
		LV_LOG_WARN("fill engine sync failed: fmt=%s area=" HC_G2D_AREA_FMT " opa=%u",
			    hc_g2d_ge_fmt_str(dest_fmt), HC_G2D_AREA_ARGS(fill_area), (unsigned)opa);
		hc_g2d_unlock();
		return false;
	}
	hc_g2d_cache_invalidate_region(cache_ptr, cache_len);
	hc_g2d_unlock();
	LV_LOG_TRACE("fill done: fmt=%s area=" HC_G2D_AREA_FMT " opa=%u clean_dst=%d",
		     hc_g2d_ge_fmt_str(dest_fmt), HC_G2D_AREA_ARGS(fill_area), (unsigned)opa, need_clean_dst ? 1 : 0);

	return true;
}

static bool hc_g2d_dest_cf_supported(lv_color_format_t cf)
{
	return hc_g2d_format_supported(cf) && !hc_g2d_uses_premultiplied_alpha(cf);
}

static bool hc_g2d_src_cf_supported(lv_color_format_t cf)
{
	switch(cf) {
	case LV_COLOR_FORMAT_RGB565:
	case LV_COLOR_FORMAT_RGB565A8:
	case LV_COLOR_FORMAT_RGB888:
	case LV_COLOR_FORMAT_XRGB8888:
	case LV_COLOR_FORMAT_ARGB8888:
	case LV_COLOR_FORMAT_ARGB1555:
	case LV_COLOR_FORMAT_ARGB4444:
		return true;
	default:
		return false;
	}
}

static bool hc_g2d_cf_has_alpha(lv_color_format_t cf)
{
	switch(cf) {
	case LV_COLOR_FORMAT_ARGB8888:
	case LV_COLOR_FORMAT_ARGB1555:
	case LV_COLOR_FORMAT_ARGB4444:
		return true;
	default:
		return false;
	}
}

static bool hc_g2d_ge_format_has_alpha(HCGESurfacePixelFormat fmt)
{
	switch(fmt) {
	case HCGE_DSPF_ARGB:
	case HCGE_DSPF_ARGB1555:
	case HCGE_DSPF_ARGB4444:
		return true;
	default:
		return false;
	}
}

static bool hc_g2d_uses_premultiplied_alpha(lv_color_format_t cf)
{
	return cf == LV_COLOR_FORMAT_ARGB8888_PREMULTIPLIED;
}

static bool hc_g2d_image_dsc_supported(const lv_draw_image_dsc_t * draw_dsc, bool is_layer)
{
	if(draw_dsc->blend_mode != LV_BLEND_MODE_NORMAL) return false;
	if(draw_dsc->bitmap_mask_src != NULL) return false;
	if(draw_dsc->clip_radius != 0 && !hc_g2d_can_clip_radius_mask_image(draw_dsc, is_layer)) return false;
	if(draw_dsc->skew_x != 0 || draw_dsc->skew_y != 0) return false;
	if(draw_dsc->recolor_opa > LV_OPA_MIN) return false;
#if !LV_HC_G2D_USE_MATRIX_TRANSFORM
	if(draw_dsc->rotation != 0 &&
	   (draw_dsc->scale_x != LV_SCALE_NONE || draw_dsc->scale_y != LV_SCALE_NONE)) return false;
#endif
	if(draw_dsc->tile &&
	   (draw_dsc->rotation != 0 || draw_dsc->scale_x != LV_SCALE_NONE || draw_dsc->scale_y != LV_SCALE_NONE)) {
		return false;
	}

	if(!is_layer) {
		if(lv_image_src_get_type(draw_dsc->src) != LV_IMAGE_SRC_VARIABLE) return false;
		if(hc_g2d_uses_premultiplied_alpha(draw_dsc->header.cf)) return false;
		if(draw_dsc->header.cf >= LV_COLOR_FORMAT_PROPRIETARY_START) return false;
		if(draw_dsc->header.cf == LV_COLOR_FORMAT_RGB565A8) {
			if(draw_dsc->rotation != 0 || draw_dsc->scale_x != LV_SCALE_NONE || draw_dsc->scale_y != LV_SCALE_NONE) {
				return false;
			}
			if(draw_dsc->recolor_opa > LV_OPA_MIN || draw_dsc->colorkey != NULL) return false;
		}
		return hc_g2d_src_cf_supported(draw_dsc->header.cf);
	}
	else {
		const lv_layer_t * layer = (const lv_layer_t *)draw_dsc->src;

		if(layer == NULL || layer->draw_buf == NULL) return false;
		if(hc_g2d_uses_premultiplied_alpha(layer->color_format)) return false;
		if(draw_dsc->tile) return false;

		return hc_g2d_src_cf_supported(layer->color_format);
	}
}

static bool hc_g2d_can_blend_with_dest(lv_color_format_t dest_cf, const lv_draw_image_dsc_t * draw_dsc, bool is_layer)
{
	lv_color_format_t src_cf;

	if(hc_g2d_uses_premultiplied_alpha(dest_cf)) return false;

	if(is_layer) {
		const lv_layer_t * layer = (const lv_layer_t *)draw_dsc->src;
		if(layer == NULL || layer->draw_buf == NULL) return false;
		src_cf = layer->color_format;
	}
	else if(draw_dsc->src && lv_image_src_get_type(draw_dsc->src) == LV_IMAGE_SRC_VARIABLE) {
		const lv_image_dsc_t * img = draw_dsc->src;
		src_cf = img->header.cf;
	}
	else {
		return false;
	}

	if(hc_g2d_uses_premultiplied_alpha(src_cf)) return false;
	return hc_g2d_src_cf_supported(src_cf);
}

static hc_g2d_target_class_t hc_g2d_classify_target_layer(const lv_layer_t * layer)
{
	if(layer == NULL) return HC_G2D_TARGET_OTHER;
	if(layer->parent != NULL) return HC_G2D_TARGET_CHILD_LAYER;
	if(layer->color_format == LV_COLOR_FORMAT_ARGB8888) return HC_G2D_TARGET_ROOT_ARGB8888;
	return HC_G2D_TARGET_OTHER;
}

static hc_g2d_dst_access_t hc_g2d_classify_fill_access(const lv_draw_fill_dsc_t * draw_dsc)
{
	if(draw_dsc == NULL) return HC_G2D_ACCESS_RMW;
	if(draw_dsc->opa >= LV_OPA_MAX) return HC_G2D_ACCESS_OVERWRITE;
	return HC_G2D_ACCESS_RMW;
}

static bool hc_g2d_image_task_uses_alpha(const lv_draw_image_dsc_t * draw_dsc, bool is_layer)
{
	lv_color_format_t src_cf;

	if(draw_dsc->opa < LV_OPA_MAX) return true;

	if(is_layer) {
		const lv_layer_t * layer = (const lv_layer_t *)draw_dsc->src;
		if(layer == NULL || layer->draw_buf == NULL) return true;
		src_cf = layer->color_format;
	}
	else {
		if(draw_dsc->src == NULL || lv_image_src_get_type(draw_dsc->src) != LV_IMAGE_SRC_VARIABLE) return true;
		src_cf = draw_dsc->header.cf;
	}

	if(src_cf == LV_COLOR_FORMAT_RGB565A8) return true;
	return hc_g2d_cf_has_alpha(src_cf);
}

#if LV_HC_G2D_USE_MATRIX_TRANSFORM
static int32_t hc_g2d_trigo_q16(int32_t angle, bool cosine)
{
	int32_t angle_limited = angle % 3600;
	int32_t angle_low;
	int32_t angle_high;
	int32_t angle_rem;
	int32_t v1;
	int32_t v2;
	int32_t q15;

	if(angle_limited < 0) angle_limited += 3600;

	angle_low = angle_limited / 10;
	angle_high = angle_low + 1;
	angle_rem = angle_limited - (angle_low * 10);

	v1 = cosine ? lv_trigo_cos((int16_t)angle_low) : lv_trigo_sin((int16_t)angle_low);
	v2 = cosine ? lv_trigo_cos((int16_t)angle_high) : lv_trigo_sin((int16_t)angle_high);
	q15 = (v1 * (10 - angle_rem) + v2 * angle_rem) / 10;

	return q15 * (1 << (16 - LV_TRIGO_SHIFT));
}

static bool hc_g2d_i64_to_i32(int64_t value, int32_t * out)
{
	if(value > INT32_MAX || value < INT32_MIN) return false;
	*out = (int32_t)value;
	return true;
}

static bool hc_g2d_make_image_matrix(const lv_layer_t * layer, const lv_area_t * img_coords,
				     const lv_draw_image_dsc_t * draw_dsc, int32_t matrix[9])
{
	int32_t cos_q16;
	int32_t sin_q16;
	int64_t m0;
	int64_t m1;
	int64_t m2;
	int64_t m3;
	int64_t m4;
	int64_t m5;
	int64_t origin_x;
	int64_t origin_y;
	int64_t pivot_x;
	int64_t pivot_y;

	if(layer == NULL || img_coords == NULL || draw_dsc == NULL || matrix == NULL) return false;
	if(draw_dsc->scale_x <= 0 || draw_dsc->scale_y <= 0) return false;

	cos_q16 = hc_g2d_trigo_q16(draw_dsc->rotation, true);
	sin_q16 = hc_g2d_trigo_q16(draw_dsc->rotation, false);

	m0 = ((int64_t)cos_q16 * draw_dsc->scale_x) / LV_SCALE_NONE;
	m1 = -(((int64_t)sin_q16 * draw_dsc->scale_y) / LV_SCALE_NONE);
	m3 = ((int64_t)sin_q16 * draw_dsc->scale_x) / LV_SCALE_NONE;
	m4 = ((int64_t)cos_q16 * draw_dsc->scale_y) / LV_SCALE_NONE;

	origin_x = (int64_t)img_coords->x1 - layer->buf_area.x1;
	origin_y = (int64_t)img_coords->y1 - layer->buf_area.y1;
	pivot_x = draw_dsc->pivot.x;
	pivot_y = draw_dsc->pivot.y;

	m2 = (origin_x + pivot_x) * HC_G2D_MATRIX_ONE - m0 * pivot_x - m1 * pivot_y;
	m5 = (origin_y + pivot_y) * HC_G2D_MATRIX_ONE - m3 * pivot_x - m4 * pivot_y;

	if(!hc_g2d_i64_to_i32(m0, &matrix[0])) return false;
	if(!hc_g2d_i64_to_i32(m1, &matrix[1])) return false;
	if(!hc_g2d_i64_to_i32(m2, &matrix[2])) return false;
	if(!hc_g2d_i64_to_i32(m3, &matrix[3])) return false;
	if(!hc_g2d_i64_to_i32(m4, &matrix[4])) return false;
	if(!hc_g2d_i64_to_i32(m5, &matrix[5])) return false;
	matrix[6] = 0;
	matrix[7] = 0;
	matrix[8] = HC_G2D_MATRIX_ONE;

	return true;
}
#endif

static hc_g2d_dst_access_t hc_g2d_classify_image_access(const lv_draw_image_dsc_t * draw_dsc, bool is_layer)
{
	if(draw_dsc == NULL) return HC_G2D_ACCESS_RMW;
	if(draw_dsc->rotation != 0) return HC_G2D_ACCESS_RMW;
	if(!hc_g2d_image_task_uses_alpha(draw_dsc, is_layer)) return HC_G2D_ACCESS_OVERWRITE;
	return HC_G2D_ACCESS_RMW;
}

static bool hc_g2d_is_rgb565a8_image_task(const lv_draw_image_dsc_t * draw_dsc)
{
	if(draw_dsc == NULL || draw_dsc->src == NULL) return false;
	if(lv_image_src_get_type(draw_dsc->src) != LV_IMAGE_SRC_VARIABLE) return false;
	return draw_dsc->header.cf == LV_COLOR_FORMAT_RGB565A8;
}

static bool hc_g2d_can_async_root_alpha_layer(const lv_draw_image_dsc_t * draw_dsc)
{
	const lv_layer_t * src_layer;

	if(draw_dsc == NULL) return false;
	if(!hc_g2d_image_task_uses_alpha(draw_dsc, true)) return false;
	if(draw_dsc->opa < LV_OPA_MAX) return false;
	if(draw_dsc->rotation != 0) return false;
	if(draw_dsc->scale_x != LV_SCALE_NONE || draw_dsc->scale_y != LV_SCALE_NONE) return false;
	if(draw_dsc->tile) return false;

	src_layer = (const lv_layer_t *)draw_dsc->src;
	if(src_layer == NULL || src_layer->draw_buf == NULL) return false;
	if(hc_g2d_uses_premultiplied_alpha(src_layer->color_format)) return false;

	/* Conservative whitelist used when LV_HC_G2D_ASYNC_ROOT_RMW is disabled. */
	return true;
}

/* LVGL v9.4 lets SW and GE draw units run in parallel on the same frame. The scheduler only
 * guarantees cache-line-aware task independence on a layer; it does not decide whether a GE path
 * may safely keep running asynchronously against a shared dst buffer. Use this matrix here:
 *
 * overwrite + root/open target  -> async
 * overwrite + child/closed target -> async
 * rmw + root/open target -> async when LV_HC_G2D_ASYNC_ROOT_RMW is enabled
 * rmw + child/closed target -> async candidate, validate per subset
 *
 * If LV_HC_G2D_ASYNC_ROOT_RMW is disabled, root RMW jobs fall back to the validated whitelist:
 * - root RGB565A8 image path: async
 * - root 1:1 alpha layer with opa==255, no transform, no tile: async
 * - root RMW fill follows LV_HC_G2D_ASYNC_ROOT_RMW as well
 */
static hc_g2d_exec_policy_t hc_g2d_choose_exec_policy(const lv_draw_task_t * task)
{
	const lv_layer_t * layer;
	hc_g2d_target_class_t target_class;

	if(task == NULL) return HC_G2D_EXEC_FALLBACK;

	layer = task->target_layer;
	target_class = hc_g2d_classify_target_layer(layer);

	switch(task->type) {
	case LV_DRAW_TASK_TYPE_FILL: {
		const lv_draw_fill_dsc_t * draw_dsc = task->draw_dsc;
		hc_g2d_dst_access_t access = hc_g2d_classify_fill_access(draw_dsc);

		if(target_class == HC_G2D_TARGET_ROOT_ARGB8888 && access == HC_G2D_ACCESS_RMW) {
#if LV_HC_G2D_ASYNC_ROOT_RMW
			return HC_G2D_EXEC_ASYNC;
#else
			return HC_G2D_EXEC_SYNC;
#endif
		}

		return HC_G2D_EXEC_ASYNC;
	}
	case LV_DRAW_TASK_TYPE_IMAGE: {
		const lv_draw_image_dsc_t * draw_dsc = task->draw_dsc;
		hc_g2d_dst_access_t access = hc_g2d_classify_image_access(draw_dsc, false);

		if(target_class != HC_G2D_TARGET_ROOT_ARGB8888) return HC_G2D_EXEC_ASYNC;
		if(hc_g2d_is_rgb565a8_image_task(draw_dsc)) return HC_G2D_EXEC_ASYNC;
		if(access == HC_G2D_ACCESS_OVERWRITE) return HC_G2D_EXEC_ASYNC;
#if LV_HC_G2D_ASYNC_ROOT_RMW
		return HC_G2D_EXEC_ASYNC;
#else
		return HC_G2D_EXEC_SYNC;
#endif
	}
	case LV_DRAW_TASK_TYPE_LAYER: {
		const lv_draw_image_dsc_t * draw_dsc = task->draw_dsc;
		hc_g2d_dst_access_t access = hc_g2d_classify_image_access(draw_dsc, true);

		if(target_class != HC_G2D_TARGET_ROOT_ARGB8888) return HC_G2D_EXEC_ASYNC;
		if(access == HC_G2D_ACCESS_OVERWRITE) return HC_G2D_EXEC_ASYNC;
		if(hc_g2d_can_async_root_alpha_layer(draw_dsc)) return HC_G2D_EXEC_ASYNC;
#if LV_HC_G2D_ASYNC_ROOT_RMW
		return HC_G2D_EXEC_ASYNC;
#else
		return HC_G2D_EXEC_SYNC;
#endif
	}
	default:
		return HC_G2D_EXEC_FALLBACK;
	}
}

static bool hc_g2d_blit_a8_mask(void * dst_buf, const lv_area_t * dst_area, lv_coord_t dst_stride,
				HCGESurfacePixelFormat dst_fmt, const lv_area_t * crop, const void * src_buf,
				const lv_area_t * src_area, lv_coord_t src_stride, HCGESurfacePixelFormat src_fmt,
				const void * mask_buf, const lv_area_t * mask_area, lv_coord_t mask_stride,
				uint8_t opa, const int32_t * matrix, bool clean_mask)
{
	uint8_t dst_px_size = 0;
	uint8_t src_px_size = 0;
	uint32_t src_size;
	uint32_t mask_size;
	uint32_t dst_size;
	uint32_t src_cache_len;
	uint32_t mask_cache_len;
	uint32_t dst_cache_len;
	uint8_t * src_cache_ptr;
	uint8_t * mask_cache_ptr;
	uint8_t * dst_cache_ptr;
	hc_g2d_surface_view_t dst_view;
	hc_g2d_surface_view_t src_view;
	hc_g2d_surface_view_t mask_view;
	hcge_state * state;
	HCGERectangle srect;
	lv_coord_t src_w;
	lv_coord_t src_h;
	lv_coord_t dst_w;
	lv_coord_t dst_h;
	lv_coord_t mask_w;
	lv_coord_t mask_h;
	bool use_matrix = matrix != NULL;

	if(dst_buf == NULL || src_buf == NULL || mask_buf == NULL ||
	   dst_area == NULL || src_area == NULL || mask_area == NULL) {
		LV_LOG_WARN("a8mask reject: null input dst=%p src=%p mask=%p",
			    dst_buf, src_buf, mask_buf);
		return false;
	}

	src_w = lv_area_get_width(src_area);
	src_h = lv_area_get_height(src_area);
	dst_w = lv_area_get_width(dst_area);
	dst_h = lv_area_get_height(dst_area);
	mask_w = lv_area_get_width(mask_area);
	mask_h = lv_area_get_height(mask_area);
	if(src_w <= 0 || src_h <= 0 || dst_w <= 0 || dst_h <= 0 || mask_w <= 0 || mask_h <= 0) {
		LV_LOG_WARN("a8mask reject: empty area src=" HC_G2D_AREA_FMT
			    " mask=" HC_G2D_AREA_FMT " dst=" HC_G2D_AREA_FMT,
			    HC_G2D_AREA_ARGS(src_area), HC_G2D_AREA_ARGS(mask_area),
			    HC_G2D_AREA_ARGS(dst_area));
		return false;
	}
	if(!use_matrix && (src_w != dst_w || src_h != dst_h)) {
		LV_LOG_INFO("a8mask reject: blit size mismatch src=" HC_G2D_AREA_FMT
			    " dst=" HC_G2D_AREA_FMT,
			    HC_G2D_AREA_ARGS(src_area), HC_G2D_AREA_ARGS(dst_area));
		return false;
	}
	if(mask_w < src_w || mask_h < src_h) {
		LV_LOG_INFO("a8mask reject: mask too small src=" HC_G2D_AREA_FMT
			    " mask=" HC_G2D_AREA_FMT,
			    HC_G2D_AREA_ARGS(src_area), HC_G2D_AREA_ARGS(mask_area));
		return false;
	}
	if(dst_stride <= 0 || src_stride <= 0 || mask_stride <= 0 ||
	   dst_area->x1 < 0 || dst_area->y1 < 0 ||
	   src_area->x1 < 0 || src_area->y1 < 0 ||
	   mask_area->x1 < 0 || mask_area->y1 < 0 ||
	   dst_area->x2 >= dst_stride || src_area->x2 >= src_stride || mask_area->x2 >= mask_stride) {
		LV_LOG_INFO("a8mask reject: invalid bounds/stride src=" HC_G2D_AREA_FMT
			    " mask=" HC_G2D_AREA_FMT " dst=" HC_G2D_AREA_FMT
			    " src_stride=%" LV_PRId32 " mask_stride=%" LV_PRId32
			    " dst_stride=%" LV_PRId32,
			    HC_G2D_AREA_ARGS(src_area), HC_G2D_AREA_ARGS(mask_area),
			    HC_G2D_AREA_ARGS(dst_area), (int32_t)src_stride,
			    (int32_t)mask_stride, (int32_t)dst_stride);
		return false;
	}

	switch(dst_fmt) {
	case HCGE_DSPF_ARGB1555:
	case HCGE_DSPF_RGB16:
	case HCGE_DSPF_ARGB4444:
		dst_px_size = 2;
		break;
	case HCGE_DSPF_RGB24:
		dst_px_size = 3;
		break;
	case HCGE_DSPF_ARGB:
		dst_px_size = 4;
		break;
	default:
		LV_LOG_WARN("a8mask reject: unsupported dst fmt=%s dst=" HC_G2D_AREA_FMT " src=" HC_G2D_AREA_FMT,
			    hc_g2d_ge_fmt_str(dst_fmt), HC_G2D_AREA_ARGS(dst_area), HC_G2D_AREA_ARGS(src_area));
		return false;
	}

	switch(src_fmt) {
	case HCGE_DSPF_ARGB1555:
	case HCGE_DSPF_RGB16:
	case HCGE_DSPF_ARGB4444:
		src_px_size = 2;
		break;
	case HCGE_DSPF_RGB24:
		src_px_size = 3;
		break;
	case HCGE_DSPF_ARGB:
		src_px_size = 4;
		break;
	default:
		LV_LOG_WARN("a8mask reject: unsupported src fmt=%s dst=" HC_G2D_AREA_FMT " src=" HC_G2D_AREA_FMT,
			    hc_g2d_ge_fmt_str(src_fmt), HC_G2D_AREA_ARGS(dst_area), HC_G2D_AREA_ARGS(src_area));
		return false;
	}

	src_cache_ptr = (uint8_t *)src_buf + (uint32_t)src_area->y1 * src_stride * src_px_size +
			(uint32_t)src_area->x1 * src_px_size;
	mask_cache_ptr = (uint8_t *)mask_buf + (uint32_t)mask_area->y1 * mask_stride + (uint32_t)mask_area->x1;
	dst_cache_ptr = (uint8_t *)dst_buf + (uint32_t)dst_area->y1 * dst_stride * dst_px_size +
			(uint32_t)dst_area->x1 * dst_px_size;
	src_cache_len = hc_g2d_area_cache_span(src_area, src_stride, src_px_size);
	mask_cache_len = hc_g2d_area_cache_span(mask_area, mask_stride, 1);
	dst_cache_len = hc_g2d_area_cache_span(dst_area, dst_stride, dst_px_size);

	if(!hc_g2d_prepare_surface_view(dst_buf, dst_area, dst_stride, dst_px_size, &dst_view)) {
		dst_size = dst_view.check_size;
		LV_LOG_WARN("a8mask reject: dst addr invalid dst=%p size=%" LV_PRIu32 " dst=" HC_G2D_AREA_FMT
			    " align_off=%" LV_PRIu32,
			    dst_buf, dst_size, HC_G2D_AREA_ARGS(dst_area), dst_view.align_offset);
		return false;
	}
	if(!hc_g2d_prepare_surface_view(src_buf, src_area, src_stride, src_px_size, &src_view)) {
		src_size = src_view.check_size;
		LV_LOG_WARN("a8mask reject: src addr invalid src=%p size=%" LV_PRIu32 " src=" HC_G2D_AREA_FMT
			    " align_off=%" LV_PRIu32,
			    src_buf, src_size, HC_G2D_AREA_ARGS(src_area), src_view.align_offset);
		return false;
	}
	if(!hc_g2d_prepare_surface_view(mask_buf, mask_area, mask_stride, 1, &mask_view)) {
		mask_size = mask_view.check_size;
		LV_LOG_WARN("a8mask reject: mask addr invalid mask=%p size=%" LV_PRIu32 " mask=" HC_G2D_AREA_FMT
			    " align_off=%" LV_PRIu32,
			    mask_buf, mask_size, HC_G2D_AREA_ARGS(mask_area), mask_view.align_offset);
		return false;
	}
	if(use_matrix && (dst_view.x_offset_px != 0 || src_view.x_offset_px != 0 || mask_view.x_offset_px != 0)) {
		LV_LOG_INFO("a8mask reject: matrix with shifted surface src_shift=%" LV_PRId32
			    " mask_shift=%" LV_PRId32 " dst_shift=%" LV_PRId32
			    " src=" HC_G2D_AREA_FMT " mask=" HC_G2D_AREA_FMT " dst=" HC_G2D_AREA_FMT,
			    (int32_t)src_view.x_offset_px, (int32_t)mask_view.x_offset_px,
			    (int32_t)dst_view.x_offset_px, HC_G2D_AREA_ARGS(src_area),
			    HC_G2D_AREA_ARGS(mask_area), HC_G2D_AREA_ARGS(dst_area));
		return false;
	}

	hc_g2d_lock();

	state = &hcge_ctx->state;
	hcge_state_init(state);
	state->blittingflags = HCGE_DSBLIT_SRC_MASK_ALPHA | HCGE_DSBLIT_BLEND_ALPHACHANNEL;
	if(opa < LV_OPA_MAX) {
		state->blittingflags |= HCGE_DSBLIT_BLEND_COLORALPHA;
	}

	state->mod_hw = HCGE_SMF_CLIP;
	if(crop) {
		state->clip.x1 = crop->x1 + dst_view.x_offset_px;
		state->clip.y1 = crop->y1;
		state->clip.x2 = crop->x2 + dst_view.x_offset_px;
		state->clip.y2 = crop->y2;
	}
	else {
		state->clip.x1 = dst_view.x_offset_px;
		state->clip.y1 = 0;
		state->clip.x2 = dst_view.x_offset_px + dst_stride - 1;
		state->clip.y2 = dst_area->y2;
	}

	state->color.a = opa;
	state->src_blend = HCGE_DSBF_SRCALPHA;
	state->dst_blend = HCGE_DSBF_INVSRCALPHA;
	state->blend_mode = HCGE_BLEND_ALPHA;

	state->destination.config.size.w = dst_view.width;
	state->destination.config.size.h = dst_view.height;
	state->destination.config.format = dst_fmt;
	state->dst.phys = dst_view.phys;
	state->dst.pitch = dst_view.pitch;

	state->source.config.size.w = src_view.width;
	state->source.config.size.h = src_view.height;
	state->source.config.format = src_fmt;
	state->src.phys = src_view.phys;
	state->src.pitch = src_view.pitch;

	state->source_mask.config.size.w = mask_view.width;
	state->source_mask.config.size.h = mask_view.height;
	state->source_mask.config.format = HCGE_DSPF_A8;
	state->src_mask.phys = mask_view.phys;
	state->src_mask.pitch = mask_view.pitch;
	state->src_mask_flags = HCGE_DSMF_STENCIL;
	state->src_mask_offset.x = mask_area->x1 + mask_view.x_offset_px;
	state->src_mask_offset.y = mask_area->y1;

#if LV_HC_G2D_USE_MATRIX_TRANSFORM
	if(use_matrix) {
		state->render_options |= HCGE_DSRO_MATRIX;
		state->affine_matrix = true;
		for(int i = 0; i < 9; i++) {
			state->matrix[i] = matrix[i];
		}
	}
#else
	if(use_matrix) {
		hc_g2d_unlock();
		return false;
	}
#endif

	srect.x = src_area->x1 + src_view.x_offset_px;
	srect.y = src_area->y1;
	srect.w = lv_area_get_width(src_area);
	srect.h = lv_area_get_height(src_area);

	hc_g2d_cache_clean_region(src_cache_ptr, src_cache_len);
	if(clean_mask) {
		hc_g2d_cache_clean_region(mask_cache_ptr, mask_cache_len);
	}
	hc_g2d_cache_clean_region(dst_cache_ptr, dst_cache_len);

	state->accel = HCGE_DFXL_BLIT;
	LV_LOG_TRACE("a8mask submit: dst_fmt=%s src_fmt=%s src=" HC_G2D_AREA_FMT " mask=" HC_G2D_AREA_FMT
		     " dst=" HC_G2D_AREA_FMT " crop=%d matrix=%d clean_mask=%d opa=%u dst_stride=%" LV_PRId32
		     " src_stride=%" LV_PRId32 " mask_stride=%" LV_PRId32 " src_shift=%" LV_PRId32
		     " mask_shift=%" LV_PRId32 " dst_shift=%" LV_PRId32,
		     hc_g2d_ge_fmt_str(dst_fmt), hc_g2d_ge_fmt_str(src_fmt), HC_G2D_AREA_ARGS(src_area),
		     HC_G2D_AREA_ARGS(mask_area), HC_G2D_AREA_ARGS(dst_area), crop ? 1 : 0,
		     use_matrix ? 1 : 0, clean_mask ? 1 : 0, (unsigned)opa, (int32_t)dst_stride,
		     (int32_t)src_stride, (int32_t)mask_stride, (int32_t)src_view.x_offset_px, (int32_t)mask_view.x_offset_px,
		     (int32_t)dst_view.x_offset_px);
	hcge_set_state(hcge_ctx, state, state->accel);
	if(!hcge_blit(hcge_ctx, &srect, use_matrix ? 0 : dst_area->x1 + dst_view.x_offset_px,
		      use_matrix ? 0 : dst_area->y1)) {
		LV_LOG_WARN("a8mask submit failed: dst_fmt=%s src_fmt=%s src=" HC_G2D_AREA_FMT
			    " mask=" HC_G2D_AREA_FMT " dst=" HC_G2D_AREA_FMT " matrix=%d opa=%u",
			    hc_g2d_ge_fmt_str(dst_fmt), hc_g2d_ge_fmt_str(src_fmt),
			    HC_G2D_AREA_ARGS(src_area), HC_G2D_AREA_ARGS(mask_area),
			    HC_G2D_AREA_ARGS(dst_area), use_matrix ? 1 : 0, (unsigned)opa);
		hc_g2d_unlock();
		return false;
	}
	if(hcge_engine_sync(hcge_ctx) != 0) {
		LV_LOG_WARN("a8mask engine sync failed: dst_fmt=%s src_fmt=%s src=" HC_G2D_AREA_FMT
			    " mask=" HC_G2D_AREA_FMT " dst=" HC_G2D_AREA_FMT " matrix=%d opa=%u",
			    hc_g2d_ge_fmt_str(dst_fmt), hc_g2d_ge_fmt_str(src_fmt),
			    HC_G2D_AREA_ARGS(src_area), HC_G2D_AREA_ARGS(mask_area),
			    HC_G2D_AREA_ARGS(dst_area), use_matrix ? 1 : 0, (unsigned)opa);
		hc_g2d_unlock();
		return false;
	}
	hc_g2d_cache_invalidate_region(dst_cache_ptr, dst_cache_len);
	hc_g2d_unlock();
	LV_LOG_TRACE("a8mask done: dst_fmt=%s src_fmt=%s src=" HC_G2D_AREA_FMT " mask=" HC_G2D_AREA_FMT
		     " dst=" HC_G2D_AREA_FMT " matrix=%d opa=%u",
		     hc_g2d_ge_fmt_str(dst_fmt), hc_g2d_ge_fmt_str(src_fmt), HC_G2D_AREA_ARGS(src_area),
		     HC_G2D_AREA_ARGS(mask_area), HC_G2D_AREA_ARGS(dst_area), use_matrix ? 1 : 0, (unsigned)opa);

	return true;
}

static bool hc_g2d_blit_rgb565a8(void * dst_buf, const lv_area_t * dst_area, lv_coord_t dst_stride,
				 HCGESurfacePixelFormat dst_fmt, const lv_area_t * crop, const void * src_buf,
				 const lv_area_t * src_area, lv_coord_t src_stride, const void * mask_buf,
				 lv_coord_t mask_stride, uint8_t opa)
{
	uint8_t dst_px_size = 0;
	uint32_t src_size;
	uint32_t mask_size;
	uint32_t dst_size;
	uint32_t src_cache_len;
	uint32_t mask_cache_len;
	uint32_t dst_cache_len;
	uint8_t * src_cache_ptr;
	uint8_t * mask_cache_ptr;
	uint8_t * dst_cache_ptr;
	hc_g2d_surface_view_t dst_view;
	hc_g2d_surface_view_t src_view;
	hc_g2d_surface_view_t mask_view;
	hcge_state * state;
	HCGERectangle srect;

	switch(dst_fmt) {
	case HCGE_DSPF_ARGB1555:
	case HCGE_DSPF_RGB16:
	case HCGE_DSPF_ARGB4444:
		dst_px_size = 2;
		break;
	case HCGE_DSPF_RGB24:
		dst_px_size = 3;
		break;
	case HCGE_DSPF_ARGB:
		dst_px_size = 4;
		break;
	default:
		LV_LOG_WARN("rgb565a8 reject: unsupported dst fmt=%s dst=" HC_G2D_AREA_FMT " src=" HC_G2D_AREA_FMT,
			    hc_g2d_ge_fmt_str(dst_fmt), HC_G2D_AREA_ARGS(dst_area), HC_G2D_AREA_ARGS(src_area));
		return false;
	}

	src_cache_ptr = (uint8_t *)src_buf + (uint32_t)src_area->y1 * src_stride * 2 + (uint32_t)src_area->x1 * 2;
	mask_cache_ptr = (uint8_t *)mask_buf + (uint32_t)src_area->y1 * mask_stride + (uint32_t)src_area->x1;
	dst_cache_ptr = (uint8_t *)dst_buf + (uint32_t)dst_area->y1 * dst_stride * dst_px_size + (uint32_t)dst_area->x1 * dst_px_size;
	src_cache_len = hc_g2d_area_cache_span(src_area, src_stride, 2);
	mask_cache_len = hc_g2d_area_cache_span(src_area, mask_stride, 1);
	dst_cache_len = hc_g2d_area_cache_span(dst_area, dst_stride, dst_px_size);

	if(!hc_g2d_prepare_surface_view(dst_buf, dst_area, dst_stride, dst_px_size, &dst_view)) {
		dst_size = dst_view.check_size;
		LV_LOG_WARN("rgb565a8 reject: dst addr invalid dst=%p size=%" LV_PRIu32 " dst=" HC_G2D_AREA_FMT
			    " align_off=%" LV_PRIu32,
			    dst_buf, dst_size, HC_G2D_AREA_ARGS(dst_area), dst_view.align_offset);
		return false;
	}
	if(!hc_g2d_prepare_surface_view(src_buf, src_area, src_stride, 2, &src_view)) {
		src_size = src_view.check_size;
		LV_LOG_WARN("rgb565a8 reject: src addr invalid src=%p size=%" LV_PRIu32 " src=" HC_G2D_AREA_FMT
			    " align_off=%" LV_PRIu32,
			    src_buf, src_size, HC_G2D_AREA_ARGS(src_area), src_view.align_offset);
		return false;
	}
	if(!hc_g2d_prepare_surface_view(mask_buf, src_area, mask_stride, 1, &mask_view)) {
		mask_size = mask_view.check_size;
		LV_LOG_WARN("rgb565a8 reject: mask addr invalid mask=%p size=%" LV_PRIu32 " src=" HC_G2D_AREA_FMT
			    " align_off=%" LV_PRIu32,
			    mask_buf, mask_size, HC_G2D_AREA_ARGS(src_area), mask_view.align_offset);
		return false;
	}

	hc_g2d_lock();

	state = &hcge_ctx->state;
	hcge_state_init(state);
	state->blittingflags = HCGE_DSBLIT_SRC_MASK_ALPHA;
	if(opa < LV_OPA_MAX) {
		state->blittingflags |= HCGE_DSBLIT_BLEND_COLORALPHA;
	}
	state->mod_hw = HCGE_SMF_CLIP;
	if(crop) {
		state->clip.x1 = crop->x1 + dst_view.x_offset_px;
		state->clip.y1 = crop->y1;
		state->clip.x2 = crop->x2 + dst_view.x_offset_px;
		state->clip.y2 = crop->y2;
	}
	else {
		state->clip.x1 = dst_view.x_offset_px;
		state->clip.y1 = 0;
		state->clip.x2 = dst_view.x_offset_px + dst_stride - 1;
		state->clip.y2 = dst_area->y2;
	}

	state->color.a = opa;
	state->src_blend = HCGE_DSBF_SRCALPHA;
	state->dst_blend = HCGE_DSBF_INVSRCALPHA;
	state->blend_mode = HCGE_BLEND_ALPHA;

	state->destination.config.size.w = dst_view.width;
	state->destination.config.size.h = dst_view.height;
	state->destination.config.format = dst_fmt;
	state->dst.phys = dst_view.phys;
	state->dst.pitch = dst_view.pitch;

	state->source.config.size.w = src_view.width;
	state->source.config.size.h = src_view.height;
	state->source.config.format = HCGE_DSPF_RGB16;
	state->src.phys = src_view.phys;
	state->src.pitch = src_view.pitch;

	state->source_mask.config.size.w = mask_view.width;
	state->source_mask.config.size.h = mask_view.height;
	state->source_mask.config.format = HCGE_DSPF_A8;
	state->src_mask.phys = mask_view.phys;
	state->src_mask.pitch = mask_view.pitch;
	state->src_mask_flags = HCGE_DSMF_STENCIL;
	state->src_mask_offset.x = src_area->x1 + mask_view.x_offset_px;
	state->src_mask_offset.y = src_area->y1;

	srect.x = src_area->x1 + src_view.x_offset_px;
	srect.y = src_area->y1;
	srect.w = lv_area_get_width(src_area);
	srect.h = lv_area_get_height(src_area);

	hc_g2d_cache_clean_region(src_cache_ptr, src_cache_len);
	hc_g2d_cache_clean_region(mask_cache_ptr, mask_cache_len);
	hc_g2d_cache_clean_region(dst_cache_ptr, dst_cache_len);

	state->accel = HCGE_DFXL_BLIT;
	LV_LOG_TRACE("rgb565a8 submit: dst_fmt=%s src=" HC_G2D_AREA_FMT " dst=" HC_G2D_AREA_FMT
		     " crop=%d opa=%u dst_stride=%" LV_PRId32 " src_stride=%" LV_PRId32
		     " mask_stride=%" LV_PRId32 " src_cache=%" LV_PRIu32 " mask_cache=%" LV_PRIu32
		     " dst_cache=%" LV_PRIu32 " src_shift=%" LV_PRId32 " mask_shift=%" LV_PRId32
		     " dst_shift=%" LV_PRId32,
		     hc_g2d_ge_fmt_str(dst_fmt), HC_G2D_AREA_ARGS(src_area), HC_G2D_AREA_ARGS(dst_area),
		     crop ? 1 : 0, (unsigned)opa, (int32_t)dst_stride, (int32_t)src_stride,
		     (int32_t)mask_stride, src_cache_len, mask_cache_len, dst_cache_len,
		     (int32_t)src_view.x_offset_px, (int32_t)mask_view.x_offset_px,
		     (int32_t)dst_view.x_offset_px);
	hcge_set_state(hcge_ctx, state, state->accel);
	if(!hcge_blit(hcge_ctx, &srect, dst_area->x1 + dst_view.x_offset_px, dst_area->y1)) {
		LV_LOG_WARN("rgb565a8 submit failed: dst_fmt=%s src=" HC_G2D_AREA_FMT " dst=" HC_G2D_AREA_FMT
			    " opa=%u",
			    hc_g2d_ge_fmt_str(dst_fmt), HC_G2D_AREA_ARGS(src_area), HC_G2D_AREA_ARGS(dst_area),
			    (unsigned)opa);
		hc_g2d_unlock();
		return false;
	}
	if(hcge_engine_sync(hcge_ctx) != 0) {
		LV_LOG_WARN("rgb565a8 engine sync failed: dst_fmt=%s src=" HC_G2D_AREA_FMT " dst=" HC_G2D_AREA_FMT
			    " opa=%u",
			    hc_g2d_ge_fmt_str(dst_fmt), HC_G2D_AREA_ARGS(src_area), HC_G2D_AREA_ARGS(dst_area),
			    (unsigned)opa);
		hc_g2d_unlock();
		return false;
	}
	hc_g2d_cache_invalidate_region(dst_cache_ptr, dst_cache_len);
	hc_g2d_unlock();
	LV_LOG_TRACE("rgb565a8 done: dst_fmt=%s src=" HC_G2D_AREA_FMT " dst=" HC_G2D_AREA_FMT " opa=%u",
		     hc_g2d_ge_fmt_str(dst_fmt), HC_G2D_AREA_ARGS(src_area), HC_G2D_AREA_ARGS(dst_area),
		     (unsigned)opa);

	return true;
}

#endif /* LV_HC_USE_G2D */
