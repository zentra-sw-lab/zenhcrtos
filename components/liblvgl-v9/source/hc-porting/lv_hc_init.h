#ifndef __LV_HC_INIT_H__
#define __LV_HC_INIT_H__
#include <stdint.h>
#include <stdbool.h>
#include "../src/display/lv_display.h"

struct hcfb_viewport;
typedef struct hcfb_viewport hcfb_viewport_t;

typedef enum {
	DISP_DIR_HOR,
	DISP_DIR_VER
} disp_dir_e;

typedef struct {
	char fbdev_path[64];
	uint16_t hor_res;
	uint16_t ver_res;

#define LV_HC_GPU_SW 1
#define LV_HC_GPU_GE 2
	uint8_t gpu;

	uint32_t buf1_size;
	uint32_t buf2_size;
	uint32_t heap_size;

#define LV_HC_DEFCONFIG                 0 /* based on SDK's default config */
#define LV_HC_HEAP_BUFFER_FROM_FB       1 /* from frambuffer by mmap */
#define LV_HC_HEAP_BUFFER_FROM_MALLOC   2 /* from system memory by malloc */
	uint8_t buf_from;

	char dts_cfg_path[64];
	/* support 0, 90, 180, 270 */
	uint16_t sw_rotated;

#define LV_HC_FB_COLOR_DEPTH_32_ARGB     1
#define LV_HC_FB_COLOR_DEPTH_16_ARGB1555 2
#define LV_HC_FB_COLOR_DEPTH_16_ARGB4444 3
	int color_depth;

	bool hotplug_support;
	bool no_cached;

	/*
	 * 1: for single buffer
	 * 2: for dual buffer
	 * other: from menuconfig
	 */
	uint8_t fb_buf_num;

	uint16_t xres;
	uint16_t yres;
} lv_hc_conf_t;

lv_display_t *lv_hc_init(void);
lv_display_t *lv_hc_init_ext(lv_hc_conf_t *conf);

/* new api */
void lv_hc_set_rotate(int rotate, int hor_flip, int ver_flip);
void lv_hc_set_rotate_and_resolution_sw(int rotate, int xres, int yres);
void lv_hc_set_hor_scr_rotate(int rotate, int hor_flip, int ver_flip, int xoff, int yoff);
void lv_hc_set_viewport(hcfb_viewport_t *viewport);

void lv_hc_set_rotate_ext(lv_display_t *disp, int rotate, int hor_flip, int ver_flip);
void lv_hc_set_rotate_and_resolution_sw_ext(lv_display_t *disp, int rotate, int xres, int yres);
void lv_hc_set_hor_scr_rotate_ext(lv_display_t *disp, int rotate, int hor_flip, int ver_flip, int xoff, int yoff);
void lv_hc_set_viewport_ext(lv_display_t *disp, hcfb_viewport_t *viewport);
void lv_hc_change_disp_dir(disp_dir_e dir);

/* deprecated, but keep available for backword compatible */
void fbdev_set_rotate(int rotate, int hor_flip, int ver_flip);
void fbdev_set_rotate_and_resolution_sw(int rotate, int xres, int yres);
void fbdev_hor_scr_rotate(int rotate, int hor_flip, int ver_flip, int xoff, int yoff);
void fbdev_set_viewport(hcfb_viewport_t *viewport);
lv_display_t *hc_lvgl_init(void);
lv_display_t *lv_hc_init_ex(lv_hc_conf_t *conf);
void hc_lvgl_change_disp_dir(disp_dir_e dir);

#endif
