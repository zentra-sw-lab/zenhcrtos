/**
 * @file lv_gpu_hichip.h
 *
 */

#ifndef LV_GPU_HICHIP_H
#define LV_GPU_HICHIP_H

#define HC_MEM_ALIGN_MASK (0x1F)

#ifdef __cplusplus
extern "C" {
#endif

#include "lvgl.h"
#include "draw/lv_draw_private.h"
#include <hcge/ge_api.h>
#include <pthread.h>
#ifdef __HCRTOS__
#include <cpu_func.h>
#define hc_g2d_cache_clean(a, b) flush_cache((a), (b))
#define hc_g2d_cache_invalidate(a, b) cache_invalidate((a), (b))
#define cacheflush(a, b, c) do { flush_cache((a), (b)); cache_invalidate(a,b); } while (0)
#else
#include <asm/cachectl.h>
#define hc_g2d_cache_clean(a, b) cacheflush((a), (b), DCACHE)
#define hc_g2d_cache_invalidate(a, b) cacheflush((a), (b), DCACHE)
#endif

#if LV_HC_USE_G2D

typedef struct {
	void *dst_buf;
	const lv_area_t *dst_area;
	lv_coord_t dst_stride;
	HCGESurfacePixelFormat dst_fmt;
	const void *src_buf;
	const lv_area_t *src_area;
	lv_coord_t src_stride;
	HCGESurfacePixelFormat src_fmt;
	lv_opa_t opa;
	const lv_area_t *crop;
	double angle;
	lv_point_t *pivot;
	bool v_flip;
	bool h_flip;
	bool stretch;
	bool cover;
	bool replace;
	bool matrix_enable;
	int32_t matrix[9];
} hc_g2d_blit_t;

typedef struct {
	lv_draw_unit_t base_unit;
	lv_draw_task_t *task_act;
	pthread_t thread;
	pthread_mutex_t task_mutex;
	pthread_cond_t task_cond;
	bool thread_inited;
	bool exit_thread;
} lv_draw_hc_g2d_unit_t;

void *hc_g2d_virt2phy(void *virt_addr);
bool hc_g2d_check_addr(uint32_t virt_addr, uint32_t size);
bool hc_g2d_blit(hc_g2d_blit_t *blit, bool f_cache);
void hc_g2d_lock(void);
void hc_g2d_unlock(void);
void hc_g2d_memset(void *dst, uint8_t val, size_t len);
void hc_g2d_sync_locked(void);
bool hc_g2d_format_supported(lv_color_format_t cf);
HCGESurfacePixelFormat hc_g2d_cf_to_ge_format(lv_color_format_t cf);
uint8_t hc_g2d_color_format_get_size(lv_color_format_t cf);

extern hcge_context *hcge_ctx;
int lv_draw_hcg2d_init(void);
void lv_draw_hcg2d_deinit(void);

#endif  /* LV_HC_USE_G2D */

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* LV_GPU_HICHIP_H */
