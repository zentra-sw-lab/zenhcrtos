#include <stdlib.h>
#include <unistd.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <stdio.h>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/ioctl.h>
#include <pthread.h>

#include <hc-porting/keystone_sw_fix.h>
#include <hcge/ge_api.h>

#if defined(__HCRTOS__)
#include <kernel/io.h>
#include <kernel/fb.h>
#include <hcuapi/fb.h>
#include <hcuapi/dis.h>
#include <kernel/lib/fdt_api.h>
#else
#include <linux/fb.h>
#include <hcuapi/fb.h>
#include <hcuapi/dis.h>
#include <sys/cachectl.h>
#endif
#include <errno.h>
#include "lv_hc_init.h"
#include "lv_hc_g2d.h"
#include "lvgl.h"

#if 0
#define FBDEV_DBG printf
#else
#define FBDEV_DBG(...) do{}while(0)
#endif

enum {
	FB_OPT_NONE = 0,
	FB_ROTATE_90_270 = 1<<0,
	FB_FLIP = 1<<1,
	FB_ROTATE_FLIP = (FB_FLIP | FB_ROTATE_90_270),
};

#define FBDEV_ALIGN32(addr) (((addr) + 0x1F) & ~0x1F)
#define U8_TO_U32_BE(p) \
    ( ((uint32_t)((p)[0]) << 24) | \
      ((uint32_t)((p)[1]) << 16) | \
      ((uint32_t)((p)[2]) <<  8) | \
      ((uint32_t)((p)[3])      ) )

#ifndef LV_HC_G2D_ARGB_PARTIAL_FB_SYNC
#define LV_HC_G2D_ARGB_PARTIAL_FB_SYNC 0
#endif

typedef struct {
	lv_coord_t stretch_dx;
	lv_coord_t stretch_dy;
	uint32_t rotate;
	uint8_t screen_dir;
	uint8_t h_flip;
	uint8_t v_flip;
	bool flip_en;
	bool scale_en;
	hcfb_scale_t scale;
	int dis_type;
} lv_hc_dts_info_t;

typedef struct {
	int fbfd;
	void *lv_mem_adr;
	int lv_mem_size;
	lv_display_t *disp;
	lv_hc_dts_info_t dts_info;
	struct fb_var_screeninfo varinfo;
	struct fb_fix_screeninfo fixinfo;

	uint8_t *fbp0;
	uint8_t *fbp1;
	void *draw_fb;
	int screen_size;
	int pixel_bytes;
	int fb_onoff;

	HCGESurfacePixelFormat pixel_fmt;

	uint8_t *full_canvas;
	uint32_t disp_rotate;
	uint32_t h_flip;
	uint32_t v_flip;
	uint32_t screen_dir;
	uint32_t flip_support;
	lv_coord_t stretch_dx;
	lv_coord_t stretch_dy;
	uint8_t fb_buf_num;

	/* 预计算的缓冲区信息，用于延迟注册 */
	void *lv_buf1;
	void *lv_buf2;
	uint32_t lv_draw_buf_size;
	lv_display_render_mode_t lv_render_mode;

#if LV_HC_KEYSTONE_KEEP_ASPECT_RATIO
	hcfb_viewport_t kaf_viewport;
	hcfb_viewport_t prev_viewport;
#endif
} lv_hc_fb_t;

static lv_hc_fb_t *g_hcFbDft = NULL;

static int _lv_hc_fbdev_allocate_buffers(lv_hc_fb_t *dsc, lv_hc_conf_t *conf);
static void _lv_hc_sw_blit_ks_fix(struct kaf_ctx_t *ctx, int fix_flag, int dst_width, int dst_height, int dst_stride_px, uint32_t *dst_buf);
static void _lv_hc_cacheflush_area_span(const void *addr, lv_coord_t width_px, lv_coord_t height_px,
		lv_coord_t stride_px, uint32_t px_size);


#define ASIGN_PRECT(rect, _x1, _y1, _x2, _y2)                                                                          \
	do {                                                                                                           \
		(rect)->x1 = _x1;                                                                                      \
		(rect)->y1 = _y1;                                                                                      \
		(rect)->x2 = _x2;                                                                                      \
		(rect)->y2 = _y2;                                                                                      \
	} while (0)

static void _lv_hc_cacheflush_area_span(const void *addr, lv_coord_t width_px, lv_coord_t height_px,
		lv_coord_t stride_px, uint32_t px_size)
{
	uint32_t len;
	uintptr_t start;
	uintptr_t end;

	if (addr == NULL || width_px <= 0 || height_px <= 0 || stride_px <= 0 || px_size == 0) {
		return;
	}

	len = ((uint32_t)height_px - 1U) * (uint32_t)stride_px * px_size + (uint32_t)width_px * px_size;
	start = ((uintptr_t)addr) & ~((uintptr_t)HC_MEM_ALIGN_MASK);
	end = (((uintptr_t)addr + len + HC_MEM_ALIGN_MASK) & ~((uintptr_t)HC_MEM_ALIGN_MASK));
	cacheflush((void *)start, (uint32_t)(end - start), DCACHE);
}

static uint32_t _lv_hc_custom_tick_get(void)
{
#ifdef __HCRTOS__
	return xTaskGetTickCount()/portTICK_PERIOD_MS;
#else
	struct timespec tv_now;
	assert(clock_gettime(CLOCK_BOOTTIME, &tv_now) == 0);
	return tv_now.tv_sec * 1000 + tv_now.tv_nsec / 1000000;
#endif
}

static void fbdev_wait_for_vsync(lv_hc_fb_t *dsc)
{
	int ret;

	if(dsc->fbfd < 0) return;

	ret = 0;
	if(ioctl(dsc->fbfd, FBIO_WAITFORVSYNC, &ret) < 0) {
		perror("ioctl() / FBIO_WAITFORVSYNC");
	}
}

size_t lv_hc_get_mem_size(void)
{
	return g_hcFbDft ? g_hcFbDft->lv_mem_size : 0;
}

void *lv_hc_get_mem_adr(void)
{
	return g_hcFbDft ? g_hcFbDft->lv_mem_adr : NULL;
}



#if defined(__linux__)
static uint32_t _lv_hc_get_param_from_dts(const char *path)
{
	int fd = open(path, O_RDONLY);
	uint32_t value = 0;

	if (fd >= 0) {
		uint8_t buf[4];
		if (read(fd, buf, 4) == 4) {
			value = ((uint32_t)(buf[0] & 0xff) << 24) |
			       ((uint32_t)(buf[1] & 0xff) << 16) |
			       ((uint32_t)(buf[2] & 0xff) << 8) |
			       ((uint32_t)(buf[3] & 0xff));
		}
		close(fd);
	}
	return value;
}

static void _lv_hc_get_string_from_dts(const char *path, char *status, int size)
{
	int fd = open(path, O_RDONLY);

	if (fd >= 0) {
		read(fd, status, size);
		close(fd);
		printf("status: %s\n", status);
	}
}
#endif /* __linux__ */

static int _lv_hc_bytes_per_pixel(int bits_per_pixel)
{
	return (bits_per_pixel >= 24) ? 4 : (bits_per_pixel >= 15) ? 2 : 1;
}

static void _lv_hc_fbdev_set_scale(lv_hc_fb_t *dsc)
{
	hcfb_scale_t scale_param = { 1280, 720, 1920, 1080 }; /* update later... */

	if (dsc->dts_info.scale_en == 0) {
		struct dis_screen_info screen = { 0 };
		int disfd = open("/dev/dis", O_RDWR);
		if (disfd < 0) {
			perror("Error open /dev/dis");
			return;
		}

		screen.distype = dsc->dts_info.dis_type;
		printf("screen.distype: %d\n", screen.distype);
		if (ioctl(disfd, DIS_GET_SCREEN_INFO, &screen) != 0) {
			close(disfd);
			return;
		}

		close(disfd);

		scale_param.h_div = dsc->varinfo.xres;
		scale_param.v_div = dsc->varinfo.yres;
		scale_param.h_mul = screen.area.w;
		scale_param.v_mul = screen.area.h;
	} else {
		scale_param.h_div = dsc->dts_info.scale.h_div;
		scale_param.v_div = dsc->dts_info.scale.v_div;
		scale_param.h_mul = dsc->dts_info.scale.h_mul;
		scale_param.v_mul = dsc->dts_info.scale.v_mul;
	}

	if (ioctl(dsc->fbfd, HCFBIOSET_SCALE, &scale_param) != 0) {
		perror("Error set scale param");
	}
}

/* Setup color depth configuration */
static void _lv_hc_setup_color_depth(lv_hc_fb_t *dsc, int color_depth)
{
	switch (color_depth) {
	case LV_HC_FB_COLOR_DEPTH_32_ARGB:
		dsc->varinfo.bits_per_pixel = 32;
		dsc->varinfo.red.length = 8;
		dsc->varinfo.green.length = 8;
		dsc->varinfo.blue.length = 8;
		dsc->varinfo.transp.length = 8;
		dsc->pixel_fmt = HCGE_DSPF_ARGB;
		break;
	case LV_HC_FB_COLOR_DEPTH_16_ARGB1555:
		dsc->varinfo.bits_per_pixel = 16;
		dsc->varinfo.red.length = 5;
		dsc->varinfo.green.length = 5;
		dsc->varinfo.blue.length = 5;
		dsc->varinfo.transp.length = 1;
		dsc->pixel_fmt = HCGE_DSPF_ARGB1555;
		break;
	case LV_HC_FB_COLOR_DEPTH_16_ARGB4444:
	default:
		/* ARGB4444 */
		dsc->varinfo.bits_per_pixel = 16;
		dsc->varinfo.red.length = 4;
		dsc->varinfo.green.length = 4;
		dsc->varinfo.blue.length = 4;
		dsc->varinfo.transp.length = 4;
		dsc->pixel_fmt = HCGE_DSPF_ARGB4444;
		break;
	}
}

/* Allocate various buffers from framebuffer memory */
static int _lv_hc_fbdev_allocate_buffers(lv_hc_fb_t *dsc, lv_hc_conf_t *conf)
{
	uint32_t limit = dsc->fixinfo.smem_len;
	// 1. 硬件显示区 (始终基于 fbp0)
	uint32_t current_offset = dsc->screen_size * dsc->fb_buf_num;
	if (current_offset > limit) {
		printf("Error: FB memory too small for display buffers! Required: %u, Available: %u\n",
			(unsigned int)current_offset, (unsigned int)limit);
		return -1;
	}

	dsc->draw_fb = dsc->fbp0;
	if (dsc->fb_buf_num > 1) {
		dsc->fbp1 = dsc->fbp0 + dsc->screen_size;
	} else {
		dsc->fbp1 = NULL;
	}
	
	// 2. 决定 LVGL 渲染模式和缓冲区位置
	dsc->lv_render_mode = LV_HC_FBDEV_RENDER_MODE;

#if LV_HC_KEYSTONE_KEEP_ASPECT_RATIO
	/* 16:9 等比例缩放模式：必须有全屏中间画布 (full_canvas) 作为 LVGL 渲染目标，最后再统一通过软件或硬件缩放到 FB */
	dsc->lv_render_mode = LV_DISPLAY_RENDER_MODE_FULL;
#endif

	/* 关键修正：如果开启了软件旋转/翻转，绝不能使用 DIRECT 模式直接在 FB 上进行原地像素转换，否则会导致源像素被覆盖损坏。
	 * 必须使用 PARTIAL 或 FULL 模式配合中间缓冲。 */
	if ((dsc->disp_rotate || dsc->h_flip || dsc->v_flip) && dsc->lv_render_mode == LV_DISPLAY_RENDER_MODE_DIRECT) {
		dsc->lv_render_mode = LV_DISPLAY_RENDER_MODE_PARTIAL;
	}

	if (dsc->lv_render_mode == LV_DISPLAY_RENDER_MODE_FULL) {
		if (current_offset + dsc->screen_size > limit) {
			printf("Error: FB memory too small for FULL render buffer!\n");
			return -1;
		}
		dsc->full_canvas = (uint8_t *)dsc->fbp0 + current_offset;
		current_offset += dsc->screen_size;

		dsc->lv_buf1 = dsc->full_canvas;
		dsc->lv_buf2 = NULL;
		dsc->lv_draw_buf_size = dsc->screen_size;
	}
	else if (dsc->lv_render_mode == LV_DISPLAY_RENDER_MODE_PARTIAL) {
		dsc->lv_draw_buf_size = LV_HC_DRAW_BUFFER_SIZE * dsc->varinfo.xres * dsc->pixel_bytes;

		if (current_offset + dsc->lv_draw_buf_size > limit) {
			printf("Error: FB memory too small for PARTIAL buffer 1!\n");
			return -1;
		}
		dsc->lv_buf1 = (uint8_t *)dsc->fbp0 + current_offset;
		current_offset += dsc->lv_draw_buf_size;

		if (LV_HC_DRAW_BUFFER_COUNT == 2) {
			if (current_offset + dsc->lv_draw_buf_size > limit) {
				printf("Error: FB memory too small for PARTIAL buffer 2!\n");
				return -1;
			}
			dsc->lv_buf2 = (uint8_t *)dsc->fbp0 + current_offset;
			current_offset += dsc->lv_draw_buf_size;
		} else {
			dsc->lv_buf2 = NULL;
		}

		dsc->full_canvas = NULL;
	}
	// DIRECT 模式：直接渲染到 FB
	else {
		dsc->lv_buf1 = dsc->fbp0;
		/* 如果物理 FB 有两个，且是 DIRECT 模式，则直接把第二个 FB 分配给 LVGL 实现真正的硬件双缓冲 */
		dsc->lv_buf2 = (dsc->fb_buf_num > 1) ? dsc->fbp1 : NULL;
		dsc->lv_draw_buf_size = dsc->screen_size;
		dsc->full_canvas = NULL;
	}

	// 3. 计算最终的堆空间 (Heap)
	uint32_t aligned_offset = FBDEV_ALIGN32(current_offset);
	if (aligned_offset < dsc->fixinfo.smem_len) {
		// 关键点：设置 lv_mem_adr 为真正的可用剩余空间起始地址
		dsc->lv_mem_adr = (uint8_t *)dsc->fbp0 + aligned_offset;
		dsc->lv_mem_size = dsc->fixinfo.smem_len - aligned_offset;
	} else {
		dsc->lv_mem_size = 0;
#if LV_HC_MEM_FROM_FB
		printf("Error: No memory left for LVGL heap in Framebuffer!\n");
		return -1;
#endif
	}

#ifdef __HCRTOS__
	taskENTER_CRITICAL();
#endif
	printf("\nPartitioning Results (%s):\n", 
		dsc->lv_render_mode == LV_DISPLAY_RENDER_MODE_FULL ? "FULL" : 
		(dsc->lv_render_mode == LV_DISPLAY_RENDER_MODE_DIRECT ? "DIRECT" : "PARTIAL"));
	printf("  FB Config: %d buffers, Size: %d KB per FB, Resolution: (%d x %d)\n", dsc->fb_buf_num, dsc->screen_size / 1024, LV_HC_SCREEN_HOR_RES, LV_HC_SCREEN_VER_RES);
	printf("  FB0: %p, FB1: %p\n", dsc->fbp0, dsc->fbp1);
	printf("  Virt Disp (Full Canvas): %p\n", dsc->full_canvas);
	printf("  LVGL Draw Buffers: buf1=%p, buf2=%p, size=%d KB\n", 
		dsc->lv_buf1, dsc->lv_buf2, dsc->lv_draw_buf_size / 1024);
	printf("  Heap Start: %p, Size: %d KB\n", dsc->lv_mem_adr, dsc->lv_mem_size / 1024);
#ifdef __HCRTOS__
	taskEXIT_CRITICAL();
#endif

	return 0;
}

#if LV_HC_KEYSTONE_AA_SW_FIX
static bool lv_hc_is_kaf_enabled(lv_hc_fb_t *dsc)
{
	if (!dsc || dsc->fbfd < 0) return false;
	
	if ((dsc->varinfo.xres > dsc->varinfo.yres) && 
		(dsc->disp_rotate == 0 || dsc->disp_rotate == 180) && 
		(dsc->varinfo.bits_per_pixel == 32)) {
		
		unsigned long onoff = 0;
		if (ioctl(dsc->fbfd, HCFBIOGET_SCALE_ONOFF, &onoff) == 0) {
			return !onoff;
		}
	}
	return false;
}

static struct kaf_ctx_t *lv_hc_get_initialized_kaf_ctx(int width, int height)
{
	static struct kaf_ctx_t *ctx = NULL;
	static int last_w = 0, last_h = 0;

	if (!ctx) {
		ctx = kaf_get_ctx();
	}

	if (width != last_w || height != last_h) {
		kaf_init(ctx, width, height, KAF_KNOB_NONE);
		last_w = width;
		last_h = height;
	}
	return ctx;
}
#endif

#if LV_HC_KEYSTONE_KEEP_ASPECT_RATIO
static void _lv_hc_sw_canvas_stretch(lv_hc_fb_t *dsc, uint32_t *src, int src_w, int src_h,
		uint32_t *dst, int dst_stride_px,
		const hcfb_viewport_t *vp)
{
	int32_t rotate = dsc->disp_rotate;
	bool h_flip = dsc->h_flip;
	bool v_flip = dsc->v_flip;

	for (int y = 0; y < (int)vp->height; y++) {
		for (int x = 0; x < (int)vp->width; x++) {
			/* 1. 计算缩放后的原始逻辑坐标 */
			int sx = x * src_w / (int)vp->width;
			int sy = y * src_h / (int)vp->height;

			/* 2. 处理翻转 (Flip) */
			if (h_flip) sx = src_w - 1 - sx;
			if (v_flip) sy = src_h - 1 - sy;

			/* 3. 处理旋转 (Rotate) */
			int final_sx, final_sy;
			if (rotate == 90) {
				final_sx = sy;
				final_sy = src_w - 1 - sx;
			} else if (rotate == 180) {
				final_sx = src_w - 1 - sx;
				final_sy = src_h - 1 - sy;
			} else if (rotate == 270) {
				final_sx = src_h - 1 - sy;
				final_sy = sx;
			} else {
				final_sx = sx;
				final_sy = sy;
			}

			/* 边界安全检查 */
			if (final_sx < 0) final_sx = 0; if (final_sx >= src_w) final_sx = src_w - 1;
			if (final_sy < 0) final_sy = 0; if (final_sy >= src_h) final_sy = src_h - 1;

			dst[(vp->y + y) * dst_stride_px + (vp->x + x)] = src[final_sy * src_w + final_sx];
		}
	}
}
#endif

/**
 * Flush a buffer to the marked area
 * @param drv pointer to driver where this function belongs
 * @param area an area where to copy `px_map`
 * @param px_map an array of pixels to copy to the `area` part of the screen
 */
static void _lv_hc_flush_cb_sw(lv_display_t *disp, const lv_area_t *area, uint8_t *px_map)
{
	lv_hc_fb_t *dsc = lv_display_get_driver_data(disp);
	uint8_t *fbp = (uint8_t *)dsc->draw_fb;
	if (fbp == NULL) fbp = dsc->fbp0;

	int32_t act_x1 = (area->x1 < 0) ? 0 : area->x1;
	int32_t act_y1 = (area->y1 < 0) ? 0 : area->y1;
	int32_t act_x2 = (area->x2 > (int32_t)dsc->varinfo.xres - 1) ?
			  (int32_t)dsc->varinfo.xres - 1 : area->x2;
	int32_t act_y2 = (area->y2 > (int32_t)dsc->varinfo.yres - 1) ?
			  (int32_t)dsc->varinfo.yres - 1 : area->y2;

	/* If the clipped area is fully outside the screen just finish */
	if (act_x1 > act_x2 || act_y1 > act_y2) {
		lv_display_flush_ready(disp);
		return;
	}

	/* The original (unclipped) width of `area` in px_map */
	const lv_coord_t w_full = (dsc->lv_render_mode == LV_DISPLAY_RENDER_MODE_PARTIAL) ?
		(area->x2 - area->x1 + 1) : dsc->varinfo.xres;
	/* The clipped width that will actually be copied to framebuffer */
	const lv_coord_t w_clip = (act_x2 - act_x1 + 1);
	/* Offset in px_map (in pixels) when area is clipped on left/top */
	const lv_coord_t x_ofs = (act_x1 - area->x1);
	const lv_coord_t y_ofs = (act_y1 - area->y1);

	int32_t xres = dsc->varinfo.xres;
	int32_t yres = dsc->varinfo.yres;
	int32_t line_length = dsc->fixinfo.line_length;

#if LV_HC_KEYSTONE_KEEP_ASPECT_RATIO
	/* 如果正在渲染到虚拟 16:9 画布，我们跳过直接向 FB 的拷贝/旋转过程。
	 * 所有的画面组合与缩放将在最后的 is_last 块中统一处理。 */
	if (px_map == (uint8_t *)dsc->full_canvas) {
		goto skip_copy_to_fb;
	}
#endif

	/* 32 or 24 bit per pixel */
	if (dsc->varinfo.bits_per_pixel == 32 || dsc->varinfo.bits_per_pixel == 24) {
		uint32_t *fbp32 = (uint32_t *)fbp;
		uint32_t *px_map32 = (uint32_t *)px_map;

		if (dsc->disp_rotate == 0 && !dsc->h_flip && !dsc->v_flip) {
			if (px_map != fbp) {
				for (int32_t y = act_y1; y <= act_y2; y++) {
					uint32_t *src;
					if (dsc->lv_render_mode == LV_DISPLAY_RENDER_MODE_PARTIAL) {
						src = px_map32 + (y_ofs + (y - act_y1)) * w_full + x_ofs;
					} else {
						src = px_map32 + y * w_full + act_x1;
					}
					long int location = (act_x1 + dsc->varinfo.xoffset) +
							   (y) * line_length / 4;
					memcpy(&fbp32[location], src, w_clip * 4);
				}
			}
		} else {
			for (int32_t y = act_y1; y <= act_y2; y++) {
				for (int32_t x = act_x1; x <= act_x2; x++) {
					uint32_t color;
					if (dsc->lv_render_mode == LV_DISPLAY_RENDER_MODE_PARTIAL) {
						color = px_map32[(y_ofs + (y - act_y1)) * w_full + (x_ofs + (x - act_x1))];
					} else {
						color = px_map32[y * w_full + x];
					}
					int32_t tx = dsc->h_flip ? (xres - 1 - x) : x;
					int32_t ty = dsc->v_flip ? (yres - 1 - y) : y;
					int32_t fb_x, fb_y;
					if (dsc->disp_rotate == 90) {
						fb_x = yres - 1 - ty;
						fb_y = tx;
					} else if (dsc->disp_rotate == 180) {
						fb_x = xres - 1 - tx;
						fb_y = yres - 1 - ty;
					} else if (dsc->disp_rotate == 270) {
						fb_x = ty;
						fb_y = xres - 1 - tx;
					} else {
						fb_x = tx;
						fb_y = ty;
					}
					fbp32[(fb_y) * line_length / 4 + (fb_x + dsc->varinfo.xoffset)] = color;
				}
			}
		}
	}
	/* 16 bit per pixel */
	else if (dsc->varinfo.bits_per_pixel == 16) {
		uint16_t *fbp16 = (uint16_t *)fbp;
		uint16_t *px_map16 = (uint16_t *)px_map;

		if (dsc->disp_rotate == 0 && !dsc->h_flip && !dsc->v_flip) {
			if (px_map != fbp) {
				for (int32_t y = act_y1; y <= act_y2; y++) {
					uint16_t *src;
					if (dsc->lv_render_mode == LV_DISPLAY_RENDER_MODE_PARTIAL) {
						src = px_map16 + (y_ofs + (y - act_y1)) * w_full + x_ofs;
					} else {
						src = px_map16 + y * w_full + act_x1;
					}
					long int location = (act_x1 + dsc->varinfo.xoffset) +
							   (y) * line_length / 2;
					memcpy(&fbp16[location], src, w_clip * 2);
				}
			}
		} else {
			for (int32_t y = act_y1; y <= act_y2; y++) {
				for (int32_t x = act_x1; x <= act_x2; x++) {
					uint16_t color;
					if (dsc->lv_render_mode == LV_DISPLAY_RENDER_MODE_PARTIAL) {
						color = px_map16[(y_ofs + (y - act_y1)) * w_full + (x_ofs + (x - act_x1))];
					} else {
						color = px_map16[y * w_full + x];
					}
					int32_t tx = dsc->h_flip ? (xres - 1 - x) : x;
					int32_t ty = dsc->v_flip ? (yres - 1 - y) : y;
					int32_t fb_x, fb_y;
					if (dsc->disp_rotate == 90) {
						fb_x = yres - 1 - ty;
						fb_y = tx;
					} else if (dsc->disp_rotate == 180) {
						fb_x = xres - 1 - tx;
						fb_y = yres - 1 - ty;
					} else if (dsc->disp_rotate == 270) {
						fb_x = ty;
						fb_y = xres - 1 - tx;
					} else {
						fb_x = tx;
						fb_y = ty;
					}
					fbp16[(fb_y) * line_length / 2 + (fb_x + dsc->varinfo.xoffset)] = color;
				}
			}
		}
	}
	/* 8 bit per pixel */
	else if (dsc->varinfo.bits_per_pixel == 8) {
		uint8_t *fbp8 = (uint8_t *)fbp;
		int32_t y;

		if (px_map != fbp) {
			for (y = act_y1; y <= act_y2; y++) {
				uint8_t *px_map8;
				if (dsc->lv_render_mode == LV_DISPLAY_RENDER_MODE_PARTIAL) {
					px_map8 = (uint8_t *)px_map + (y_ofs + (y - act_y1)) * w_full + x_ofs;
				} else {
					px_map8 = (uint8_t *)px_map + y * w_full + act_x1;
				}

				long int location = (act_x1 + dsc->varinfo.xoffset) +
					   (y) * line_length;
				memcpy(&fbp8[location], px_map8, w_clip);
			}
		}
	}

	/* Flush framebuffer cache to ensure hardware sees the latest data */
	/* This is required when framebuffer memory is cacheable */
	if (act_x1 <= act_x2 && act_y1 <= act_y2) {
		/* Calculate the start address of the flushed area in framebuffer */
		/* Use full-line flush for better stability and correctness */
		uint8_t *flush_start = fbp + (act_y1 + dsc->varinfo.yoffset) * line_length;
		/* Calculate the size of the flushed area */
		uint32_t flush_size = (act_y2 - act_y1 + 1) * line_length;
		/* Flush the cache for the framebuffer region */
		cacheflush(flush_start, flush_size, DCACHE);
	}

skip_copy_to_fb:
	if (lv_display_flush_is_last(disp)) {
#if LV_HC_KEYSTONE_KEEP_ASPECT_RATIO
		if (dsc->full_canvas) {
			lv_memset(dsc->draw_fb, 0, dsc->screen_size);

#if LV_HC_KEYSTONE_AA_SW_FIX
			bool kaf_enabled = lv_hc_is_kaf_enabled(dsc);
			struct kaf_ctx_t *kaf_ctx = NULL;
			if (kaf_enabled) {
				kaf_ctx = lv_hc_get_initialized_kaf_ctx(disp->hor_res, dsc->varinfo.yres);
				kaf_start_frame(kaf_ctx);
				lv_area_t logic_area = {0, 0, disp->hor_res - 1, disp->ver_res - 1};
				kaf_catch_edge(kaf_ctx, 0, 0, 0, &logic_area, dsc->full_canvas, disp->hor_res);
			}
#endif

			_lv_hc_sw_canvas_stretch(dsc, (uint32_t *)dsc->full_canvas, disp->hor_res, disp->ver_res,
						 (uint32_t *)dsc->draw_fb, dsc->varinfo.xres, &dsc->kaf_viewport);

#if LV_HC_KEYSTONE_AA_SW_FIX
			if (kaf_enabled) {
				const int fix_flag = kaf_fix(kaf_ctx);
				if (fix_flag) {
					uint32_t *dst_ptr = (uint32_t *)dsc->draw_fb +
							    dsc->kaf_viewport.y * dsc->varinfo.xres +
							    dsc->kaf_viewport.x;
					_lv_hc_sw_blit_ks_fix(kaf_ctx, fix_flag, dsc->kaf_viewport.width,
							      dsc->kaf_viewport.height, dsc->varinfo.xres, dst_ptr);
				}
				kaf_end_frame(kaf_ctx);
			}
#endif
			cacheflush(dsc->draw_fb, dsc->screen_size, DCACHE);
		}
#else
#if LV_HC_KEYSTONE_AA_SW_FIX
		if (lv_hc_is_kaf_enabled(dsc)) {
			struct kaf_ctx_t *kaf_ctx = lv_hc_get_initialized_kaf_ctx(dsc->varinfo.xres, dsc->varinfo.yres);
			if (kaf_start_frame(kaf_ctx) == KAF_STATUS_FRAME_ACTIVE) {
				lv_area_t full_screen = {0, 0, dsc->varinfo.xres - 1, dsc->varinfo.yres - 1};
				kaf_catch_edge(kaf_ctx, 0, 0, 0, &full_screen, dsc->draw_fb, dsc->varinfo.xres);
				const int fix_flag = kaf_fix(kaf_ctx);
				if (fix_flag) {
					_lv_hc_sw_blit_ks_fix(kaf_ctx, fix_flag, dsc->varinfo.xres, dsc->varinfo.yres,
							      dsc->varinfo.xres, (uint32_t *)dsc->draw_fb);
				}
			}
			kaf_end_frame(kaf_ctx);
		}
#endif
#endif

		if (dsc->fb_buf_num > 1 && dsc->fbfd >= 0 && dsc->fbp1 != NULL) {
			dsc->varinfo.yoffset = (dsc->draw_fb == dsc->fbp0) ? 0 : dsc->varinfo.yres;
			ioctl(dsc->fbfd, FBIOPAN_DISPLAY, &dsc->varinfo);
			int vsync = 0;
			ioctl(dsc->fbfd, FBIO_WAITFORVSYNC, &vsync);

			/* Sync buffers: copy current FB to next FB to ensure continuity for partial updates.
			 * 关键修正：只有在 PARTIAL 模式下才需要进行 Buffer 间的 memcpy 同步。
			 * 在 FULL 模式下（全屏重绘）和 DIRECT 模式下（真双缓冲），
			 * 同步操作不仅多余，还会导致显示异常和性能下降。 */
			if (dsc->lv_render_mode == LV_DISPLAY_RENDER_MODE_PARTIAL) {
				void *next_fb = (dsc->draw_fb == dsc->fbp0) ? dsc->fbp1 : dsc->fbp0;
				memcpy(next_fb, dsc->draw_fb, dsc->screen_size);
				cacheflush(next_fb, dsc->screen_size, DCACHE);
			}

			dsc->draw_fb = (dsc->draw_fb == dsc->fbp0) ? dsc->fbp1 : dsc->fbp0;
		}

		if (dsc->fb_onoff == 0) {
			if (ioctl(dsc->fbfd, FBIOBLANK, FB_BLANK_UNBLANK) != 0) {
				perror("ioctl(FBIOBLANK)");
				return;
			}
			dsc->fb_onoff = 1;
		}
	}

	lv_display_flush_ready(disp);
}

#if LV_HC_KEYSTONE_AA_SW_FIX || LV_HC_KEYSTONE_KEEP_ASPECT_RATIO
static void _lv_hc_sw_blit_ks_fix(struct kaf_ctx_t *ctx, int fix_flag,
		int dst_width, int dst_height,
		int dst_stride_px, uint32_t *dst_buf)
{
	int span;
	const uint32_t *p;
	uint32_t *dst;
	if (fix_flag & KAF_EDGE_LEFT) {
		p = kaf_get_left_edge(ctx, &span, NULL);
		dst = dst_buf;
		for (int y = 0; y < dst_height; ++y) {
			for (int x = 0; x < span; ++x) {
				// dst[x] = 0xff00ff00;
				dst[x] = p[x];
			}
			dst += dst_stride_px;
			p += span;
		}
	}
	if (fix_flag & KAF_EDGE_RIGHT) {
		p = kaf_get_right_edge(ctx, &span, NULL);
		dst = dst_buf + dst_width - span;
		for (int y = 0; y < dst_height; ++y) {
			for (int x = 0; x < span; ++x) {
				// dst[x] = 0xffff0000;
				dst[x] = p[x];
			}
			dst += dst_stride_px;
			p += span;
		}
	}
	cacheflush(dst_buf, dst_stride_px * dst_height * sizeof(*dst_buf), DCACHE);
}

static void (*blit_ks_fix)(struct kaf_ctx_t*, int, int, int, int, uint32_t*) = _lv_hc_sw_blit_ks_fix;

static void _lv_hc_set_rect_per_chopping(const lv_area_t *area, const lv_area_t *chopped,
		lv_area_t *srect)
{
	srect->x1 = chopped->x1 - area->x1;
	srect->y1 = chopped->y1 - area->y1;
	srect->x2 = srect->x1 + chopped->x2 - chopped->x1;
	srect->y2 = srect->y1 + chopped->y2 - chopped->y1;
}
#endif // LV_HC_KEYSTONE_AA_SW_FIX


#if LV_HC_USE_G2D
static void _lv_hc_g2d_update_canvas(lv_hc_fb_t *dsc,
		lv_color_t *src_buf,
		lv_area_t *src_area,
		lv_coord_t src_stride,
		HCGESurfacePixelFormat src_fmt,
		lv_color_t *dst_buf,
		lv_coord_t dst_stride,
		HCGESurfacePixelFormat dst_fmt,
		lv_coord_t xres,
		lv_coord_t yres,
		bool backup
		)
{
	const int32_t act_x1 = src_area->x1;
	const int32_t act_y1 = src_area->y1;
	lv_coord_t sw = lv_area_get_width(src_area);
	lv_coord_t sh = lv_area_get_height(src_area);

	hc_g2d_blit_t blit = { 0 };
	lv_area_t crop, srect, drect;
	lv_point_t pivot = { 0 };

	blit.dst_buf = dst_buf;
	blit.dst_stride = dst_stride;
	blit.dst_fmt = dst_fmt;
	blit.src_buf = src_buf;
	blit.src_stride = src_stride;
	blit.src_fmt = src_fmt;
	blit.opa = LV_OPA_COVER;
	/* The flush path copies a fully rendered LVGL result area into the OSD framebuffer.
	 * It must replace the destination area, including fully transparent pixels,
	 * otherwise stale UI content remains in previous-frame buffers. */
	blit.cover = true;
	blit.replace = true;

	int dx;
	int dy;
	if ((dsc->disp_rotate == 270)) {
		dx = xres - act_y1 - sh;
		if ((dx + sh) > xres)
			sh = xres - dx;
		dy = act_x1;
	} else if (dsc->disp_rotate == 90) {
		dy = yres - act_x1 - sw;
		if ((dy + sw) > yres)
			sw = yres - dy;
		dx = act_y1;
	} else if (dsc->disp_rotate == 180) {
		dx = xres - act_x1 - sw;
		dy = yres - act_y1 - sh;
	} else {
		dx = act_x1;
		dy = act_y1;
	}

	ASIGN_PRECT(&srect, 0, 0, sw - 1, sh - 1);
	ASIGN_PRECT(&crop, 0, 0, xres - 1, yres - 1);
	if (dsc->disp_rotate == 270 || dsc->disp_rotate == 90) {
		ASIGN_PRECT(&drect, dx, dy, dx + sh - 1, dy + sw - 1);
	} else {
		ASIGN_PRECT(&drect, dx, dy, dx + sw - 1, dy + sh - 1);
	}

	if (backup) {
		blit.src_area = &drect;
		blit.dst_area = &drect;
		blit.angle = 0;
	} else {
		blit.src_area = &srect;
		blit.dst_area = &drect;
		blit.angle = dsc->disp_rotate;
		blit.h_flip = dsc->h_flip;
		blit.v_flip = dsc->v_flip;
		pivot.x = sw / 2;
		pivot.y = sh / 2;
		blit.pivot = &pivot;
	}
	blit.crop = &crop;

#if LV_HC_KEYSTONE_AA_SW_FIX
	int kaf_enabled = 0;
	if ((xres > yres) && (dsc->disp_rotate == 0 || dsc->disp_rotate == 180) && dsc->varinfo.bits_per_pixel == 32) {
		unsigned long onoff = 0;

		ioctl(dsc->fbfd, HCFBIOGET_SCALE_ONOFF, &onoff);
		kaf_enabled = !onoff;
	}
	struct kaf_ctx_t *kaf_ctx = kaf_get_ctx();

	if (kaf_enabled) {
		static int kaf_initialized = 0;
		if (!kaf_initialized) {
			unsigned knob = KAF_KNOB_NONE;
			if (LV_HC_KEYSTONE_AA_SW_FIX_ALWAYS_CHOP_BAD_EDGE) {
				knob |= KAF_KNOB_ALWAYS_CHOP_EDGE_DEAD_ZONE;
			}
			kaf_init(kaf_ctx, xres, yres, knob);
			kaf_initialized = 1;
		}
		kaf_start_frame(kaf_ctx);
		kaf_catch_edge(kaf_ctx, dsc->disp_rotate, dsc->h_flip, dsc->v_flip, src_area, src_buf, sw);
		lv_area_t chopped;
		kaf_chop_edge(kaf_ctx, src_area, dsc->disp_rotate, dsc->h_flip, dsc->v_flip, &chopped);
		_lv_hc_set_rect_per_chopping(src_area, &chopped, &srect);
		drect.x1 += srect.x1; // h_flip is ignored here
		kaf_end_frame(kaf_ctx);
	}
#endif
	hc_g2d_blit(&blit, false);
} // Close update_canvas

static void _lv_hc_g2d_canvas_stretch(lv_hc_fb_t *dsc,
		lv_color_t *src,
		lv_area_t *src_area,
		lv_color_t *dst,
		lv_area_t *dst_area,
		HCGESurfacePixelFormat pixel_fmt)
{
	hc_g2d_blit_t blit = { 0 };
	lv_area_t crop = { 0, 0, dsc->varinfo.xres - 1, dsc->varinfo.yres - 1};

	blit.dst_buf = dst;
	blit.dst_area = dst_area;
	blit.dst_stride = dsc->varinfo.xres;
	blit.src_buf = src;
	blit.src_fmt = blit.dst_fmt = pixel_fmt;
	blit.src_area = src_area;
	blit.src_stride = lv_area_get_width(src_area);
	blit.opa = LV_OPA_COVER;
	blit.crop = &crop;
	blit.v_flip = dsc->v_flip;
	blit.h_flip = dsc->h_flip;
	blit.angle = dsc->disp_rotate;
	blit.stretch = true;
	blit.cover = true;
	hc_g2d_blit(&blit, false);
}


static void _lv_hc_g2d_fb_swap(lv_display_t *disp, HCGESurfacePixelFormat pixel_fmt)
{
	int ret;
	hc_g2d_blit_t blit = { 0 };
	lv_area_t drect = { 0 };
	lv_hc_fb_t *dsc = lv_display_get_driver_data(disp);
	lv_area_t crop = { 0, 0, dsc->varinfo.xres - 1, dsc->varinfo.yres - 1};

	if(dsc->draw_fb == dsc->fbp0)
		dsc->varinfo.yoffset = 0;
	else
		dsc->varinfo.yoffset = dsc->varinfo.yres;
	ret = ioctl(dsc->fbfd, FBIOPAN_DISPLAY, &dsc->varinfo);
	if (ret < 0) {
		perror("ioctl() / FBIOPAN_DISPLAY");
	}

	ret = 0;
	ioctl(dsc->fbfd, FBIO_WAITFORVSYNC, &ret);
	if (ret < 0) {
		perror("ioctl() / FBIO_WAITFORVSYNC");
	}

	/* Sync buffers: copy current FB to next FB to ensure continuity for partial updates.
	 * 关键修正：只有在 PARTIAL 模式下才需要进行 Buffer 间的同步。
	 * 在 FULL 模式下（全屏重绘），同步操作是冗余的。 */
	if (dsc->lv_render_mode == LV_DISPLAY_RENDER_MODE_PARTIAL) {
		bool no_ks_aa_sw_fix = true;
		bool allow_area_sync = (pixel_fmt != HCGE_DSPF_ARGB) || LV_HC_G2D_ARGB_PARTIAL_FB_SYNC;
#if LV_HC_KEYSTONE_AA_SW_FIX
		no_ks_aa_sw_fix = 0;
#endif
		/* ARGB OSD partial rendering can invalidate only the scrolled label area while
		 * neighboring antialiased/clip-composited pixels above it still depend on the
		 * previous buffer state. Area-only sync then causes visible flicker. */
		if (allow_area_sync && no_ks_aa_sw_fix && dsc->disp_rotate == 0 && !dsc->h_flip && !dsc->v_flip) {
			for (int i = 0; i < disp->inv_p; i++) {
				if (disp->inv_area_joined[i] == 0) {
					lv_color_t *src_buf, *dst_buf;
					if (dsc->draw_fb == dsc->fbp0) {
						src_buf = (lv_color_t *)dsc->fbp0;
						dst_buf = (lv_color_t *)dsc->fbp1;
					} else {
						src_buf = (lv_color_t *)dsc->fbp1;
						dst_buf = (lv_color_t *)dsc->fbp0;
					}
					_lv_hc_g2d_update_canvas(dsc, src_buf, &disp->inv_areas[i], dsc->varinfo.xres,
								 pixel_fmt, dst_buf, dsc->varinfo.xres, pixel_fmt,
								 dsc->varinfo.xres, dsc->varinfo.yres, true);
				}
			}
		} else {
			ASIGN_PRECT(&drect, 0, 0, dsc->varinfo.xres - 1, dsc->varinfo.yres - 1);
			blit.dst_stride = blit.src_stride = dsc->varinfo.xres;
			blit.dst_buf = (lv_color_t *)((dsc->draw_fb == dsc->fbp0)? dsc->fbp1: dsc->fbp0);
			blit.dst_area = blit.src_area = &drect;
			blit.crop = &crop;
			blit.src_buf = (lv_color_t *)dsc->draw_fb;
			blit.src_fmt = blit.dst_fmt = pixel_fmt;
			blit.opa = LV_OPA_COVER;
			blit.v_flip = 0;
			blit.h_flip = 0;
			blit.angle = 0;
			blit.cover = true;
			blit.replace = true;
			hc_g2d_blit(&blit, false);
		}
	}

	dsc->draw_fb = (dsc->draw_fb == dsc->fbp0)?dsc->fbp1:dsc->fbp0;
	FBDEV_DBG("flip: dsc->varinfo.yoffset: %03d, draw_fb:%p, fbp0: %p, fbp1: %p\n", dsc->varinfo.yoffset,
			dsc->draw_fb, dsc->fbp0, dsc->fbp1);
}

static void _lv_hc_flush_cb_g2d(lv_display_t *disp, const lv_area_t *area, uint8_t *px_map)
{
	lv_hc_fb_t *dsc = lv_display_get_driver_data(disp);
	bool is_last = lv_display_flush_is_last(disp);

	if (dsc->draw_fb == NULL || area->x2 < 0 || area->y2 < 0) {
		lv_display_flush_ready(disp);
		return;
	}

	lv_color_t *dst_buf;
	HCGESurfacePixelFormat dst_fmt = dsc->pixel_fmt;
	HCGESurfacePixelFormat src_fmt;
	lv_coord_t sw = lv_area_get_width(area);
	lv_coord_t sh = lv_area_get_height(area);
	lv_coord_t src_stride;
	uint8_t *src_map = px_map;
	uint32_t src_px_size = LV_COLOR_FORMAT_GET_SIZE(LV_COLOR_FORMAT_NATIVE_WITH_ALPHA);

#if LV_HC_KEYSTONE_KEEP_ASPECT_RATIO
	dst_buf = (lv_color_t *)dsc->full_canvas;
#else
	dst_buf = (lv_color_t *)dsc->draw_fb;
#endif

	if (px_map == (uint8_t *)dst_buf) {
		goto skip_update;
	}

	if (dsc->lv_render_mode == LV_DISPLAY_RENDER_MODE_PARTIAL) {
		src_stride = sw;
	} else {
		/* In FULL/DIRECT-like paths px_map points to the whole render buffer, not to the
		 * top-left pixel of the invalidated area. Offset the source pointer explicitly. */
		src_stride = disp->hor_res;
		src_map += ((uint32_t)area->y1 * src_stride + (uint32_t)area->x1) * src_px_size;
	}

#if LV_COLOR_DEPTH == 16
	src_fmt = HCGE_DSPF_RGB16;
#elif LV_COLOR_DEPTH == 32
	src_fmt = HCGE_DSPF_ARGB;
#else
#error "Don't support color format"
#endif

	/* Ensure only the rendered source span is in RAM before G2D access. In FULL/DIRECT
	 * modes src_stride can be the full screen width while area is much narrower. */
	_lv_hc_cacheflush_area_span(src_map, sw, sh, src_stride, src_px_size);
	
#if LV_HC_KEYSTONE_KEEP_ASPECT_RATIO
	/* 当开启比例维持时，渲染过程不进行旋转，旋转将延迟到 is_last 的缩放阶段统一处理 */
	int32_t orig_rotate = dsc->disp_rotate;
	bool orig_h = dsc->h_flip;
	bool orig_v = dsc->v_flip;
	dsc->disp_rotate = 0;
	dsc->h_flip = 0;
	dsc->v_flip = 0;

	_lv_hc_g2d_update_canvas(dsc, (lv_color_t *)src_map, (lv_area_t *)area, src_stride, src_fmt, dst_buf, disp->hor_res,
				 dst_fmt, disp->hor_res, disp->ver_res, false);

	dsc->disp_rotate = orig_rotate;
	dsc->h_flip = orig_h;
	dsc->v_flip = orig_v;
#else
	_lv_hc_g2d_update_canvas(dsc, (lv_color_t *)src_map, (lv_area_t *)area, src_stride, src_fmt, dst_buf, dsc->varinfo.xres,
				 dst_fmt, dsc->varinfo.xres, dsc->varinfo.yres, false);
#endif

skip_update:
	if (!is_last) {
		return lv_display_flush_ready(disp);
	}

	if (dsc->lv_render_mode == LV_DISPLAY_RENDER_MODE_FULL &&
	    dsc->fb_buf_num <= 1 &&
	    dsc->full_canvas != NULL) {
		fbdev_wait_for_vsync(dsc);
	}

#if LV_HC_KEYSTONE_KEEP_ASPECT_RATIO
	if (dsc->full_canvas) {
		/* 清除背景 */
		lv_memset(dsc->draw_fb, 0, dsc->screen_size);

#if LV_HC_KEYSTONE_AA_SW_FIX
		/* 在缩放之前，先从逻辑画布抓取原始 UI 边缘 */
		bool kaf_enabled = lv_hc_is_kaf_enabled(dsc);
		struct kaf_ctx_t *kaf_ctx = NULL;
		if (kaf_enabled) {
			kaf_ctx = lv_hc_get_initialized_kaf_ctx(disp->hor_res, disp->ver_res);
			kaf_start_frame(kaf_ctx);
			lv_area_t logic_area = {0, 0, disp->hor_res - 1, disp->ver_res - 1};
			kaf_catch_edge(kaf_ctx, 0, 0, 0, &logic_area, dsc->full_canvas, disp->hor_res);
		}
#endif

		/* 执行缩放 + 旋转 + 翻转 (G2D 加速) */
		lv_area_t src_area = {0, 0, disp->hor_res - 1, disp->ver_res - 1};
		lv_area_t dst_area = {
			dsc->kaf_viewport.x,
			dsc->kaf_viewport.y,
			dsc->kaf_viewport.x + dsc->kaf_viewport.width - 1,
			dsc->kaf_viewport.y + dsc->kaf_viewport.height - 1,
		};
		_lv_hc_g2d_canvas_stretch(dsc, (lv_color_t *)dsc->full_canvas, &src_area,
				(lv_color_t *)dsc->draw_fb, &dst_area, dst_fmt);

#if LV_HC_KEYSTONE_AA_SW_FIX
		if (kaf_enabled) {
			const int fix_flag = kaf_fix(kaf_ctx);
			if (fix_flag) {
				/* 将修正后的边缘像素回写到 FB 的视口边缘位置 */
				blit_ks_fix(kaf_ctx, fix_flag, dsc->varinfo.xres, dsc->varinfo.yres, dsc->varinfo.xres, (uint32_t *)dsc->draw_fb);
			}
			kaf_end_frame(kaf_ctx);
		}
#endif
	}
#else
#if LV_HC_KEYSTONE_AA_SW_FIX
	if (lv_hc_is_kaf_enabled(dsc)) {
		struct kaf_ctx_t *kaf_ctx = lv_hc_get_initialized_kaf_ctx(dsc->varinfo.xres, dsc->varinfo.yres);
		if (kaf_start_frame(kaf_ctx) == KAF_STATUS_FRAME_ACTIVE) {
			lv_area_t full_screen = {0, 0, dsc->varinfo.xres - 1, dsc->varinfo.yres - 1};
			kaf_catch_edge(kaf_ctx, 0, 0, 0, &full_screen, dsc->draw_fb, dsc->varinfo.xres);
			const int fix_flag = kaf_fix(kaf_ctx);
			if (fix_flag) {
				blit_ks_fix(kaf_ctx, fix_flag, dsc->varinfo.xres, dsc->varinfo.yres, dsc->varinfo.xres, (uint32_t *)dsc->draw_fb);
			}
		}
		kaf_end_frame(kaf_ctx);
	}
#endif
#endif

	if (dsc->fb_buf_num > 1 && dsc->fbfd >= 0 && dsc->fbp1 != NULL) {
		_lv_hc_g2d_fb_swap(disp, dst_fmt);
	}

	if (dsc->fb_onoff == 0) {
		if (ioctl(dsc->fbfd, FBIOBLANK, FB_BLANK_UNBLANK) != 0) {
			perror("ioctl(FBIOBLANK)");
			return;
		}
		dsc->fb_onoff = 1;
	}

	lv_display_flush_ready(disp);
}
#endif // LV_HC_USE_G2D

void *hc_g2d_virt2phy(void *virt_addr)
{
#ifdef __HCRTOS__
	return PHY_ADDR(virt_addr);
#else
	return (void *)(g_hcFbDft->fixinfo.smem_start + ((uint32_t)virt_addr - g_hcFbDft->fbp0));
#endif
}

bool hc_g2d_check_addr(uint32_t virt_addr, uint32_t size)
{
#ifdef __linux__
	if (virt_addr < (uint32_t)g_hcFbDft->fbp0 ||
	    (virt_addr + size) > ((uint32_t)g_hcFbDft->fbp0 + g_hcFbDft->fixinfo.smem_len)) {
		return false;
	}
#endif

	if (virt_addr & 0x1F) {
		return false;
	}

	return true;
}

void lv_hc_set_rotate_ext(lv_display_t *disp, int rotate, int hor_flip, int ver_flip)
{
	lv_hc_fb_t *dsc = lv_display_get_driver_data(disp);
	if (dsc->fbfd < 0)
		return;

	dsc->h_flip = hor_flip;
	dsc->v_flip = ver_flip;

	if (ioctl(dsc->fbfd, FBIOGET_VSCREENINFO, &dsc->varinfo) == -1) {
		printf("Error reading variable information");
		return;
	}

	if (((dsc->disp_rotate == 90 || dsc->disp_rotate == 270) && (rotate == 0 || rotate == 180)) ||
			((dsc->disp_rotate == 0 || dsc->disp_rotate == 180) && (rotate == 90 || rotate == 270))) {
		int xres_old = dsc->varinfo.xres;
		dsc->varinfo.xres = dsc->varinfo.yres;
		dsc->varinfo.xres_virtual = dsc->varinfo.yres;
		dsc->varinfo.yres_virtual = xres_old * (dsc->varinfo.yres_virtual / dsc->varinfo.yres);
		dsc->varinfo.yres = xres_old;
	}

	dsc->disp_rotate = rotate;
	dsc->screen_size = dsc->varinfo.xres * dsc->varinfo.yres * _lv_hc_bytes_per_pixel(dsc->varinfo.bits_per_pixel);
	if (dsc->varinfo.yres != dsc->varinfo.yres_virtual) {
		dsc->fbp1 = dsc->fbp0 + dsc->screen_size;
	}

	// Get variable screen information
	if (ioctl(dsc->fbfd, FBIOPUT_VSCREENINFO, &dsc->varinfo) == -1) {
		perror("Error setting variable information\n");
		return;
	}

	if (ioctl(dsc->fbfd, FBIOGET_FSCREENINFO, &dsc->fixinfo) == -1) {
		perror("Error reading fixed information\n");
		return;
	}

	//Used flip to replace rotate to speed up display
	if (dsc->flip_support && dsc->disp_rotate == 180) {
		dsc->disp_rotate = 0;
		dsc->h_flip = (dsc->h_flip == 0) ? 1 : 0;
		dsc->v_flip = (dsc->v_flip == 0) ? 1 : 0;
	}

	if (disp) {
		lv_obj_invalidate(lv_display_get_screen_active(disp));
		lv_refr_now(disp);
	}
}

void lv_hc_set_rotate(int rotate, int hor_flip, int ver_flip)
{
	lv_hc_set_rotate_ext(lv_display_get_default(), rotate, hor_flip, ver_flip);
}

void lv_hc_set_rotate_and_resolution_sw_ext(lv_display_t *disp, int rotate, int xres, int yres)
{
	lv_hc_fb_t *dsc = lv_display_get_driver_data(disp);
	printf("xres: %d, yres: %d, rotate: %d\n", xres, yres, rotate);

	if (!disp) {
		printf("disp is NULL\n");
		return;
	}

	// Set resolution
	lv_display_set_resolution(disp, xres, yres);

	// Set rotation if needed
	if (rotate >= 0) {
		lv_display_rotation_t rotation = LV_DISPLAY_ROTATION_0;
		switch(rotate) {
			case 0:
				rotation = LV_DISPLAY_ROTATION_0;
				break;
			case 90:
				rotation = LV_DISPLAY_ROTATION_90;
				break;
			case 180:
				rotation = LV_DISPLAY_ROTATION_180;
				break;
			case 270:
				rotation = LV_DISPLAY_ROTATION_270;
				break;
			default:
				break;
		}
		lv_display_set_rotation(disp, rotation);
	}

	// Get variable screen information
	if(ioctl(dsc->fbfd, FBIOGET_VSCREENINFO, &dsc->varinfo) == -1) {
		perror("Error reading variable information");
		return;
	}
	dsc->varinfo.xres = xres;
	dsc->varinfo.yres = yres;
	dsc->varinfo.xres_virtual = xres;
	dsc->varinfo.yres_virtual = yres;
	// Get variable screen information
	if(ioctl(dsc->fbfd, FBIOPUT_VSCREENINFO, &dsc->varinfo) == -1) {
		perror("Error reading variable information");
		return;
	}

	// Get fixed screen information
	if(ioctl(dsc->fbfd, FBIOGET_FSCREENINFO, &dsc->fixinfo) == -1) {
		perror("Error reading fixed information");
		return;
	}

	_lv_hc_fbdev_set_scale(dsc);

	if (disp) {
		lv_refr_now(disp);
	}
}

void lv_hc_set_rotate_and_resolution_sw(int rotate, int xres, int yres)
{
	lv_hc_set_rotate_and_resolution_sw_ext(lv_display_get_default(), rotate, xres, yres);
}

/*
 * This api for horizontal screen to rotate and scale.
 * Rotate = {0, 90, 180, 270}, with anti-clockwise,
 * yoff and xoff is valid only with rotate equal to 90 or 270,
 * which display UI with left-top corner offset.
 * hor_flip: 1 is horizontal flip, 0 is nothing.
 * ver_flip: 1 is vertical flip, 0 is nothing.
 */
void lv_hc_set_hor_scr_rotate_ext(lv_display_t *disp, int rotate, int hor_flip, int ver_flip, int xoff, int yoff)
{
	lv_hc_fb_t *dsc = lv_display_get_driver_data(disp);

	if(dsc->screen_dir && !dsc->full_canvas) {
		dsc->full_canvas = lv_malloc(dsc->screen_size);
		if(!dsc->full_canvas) {
			printf("Not enough memory\n");
			return;
		}
	}

	dsc->h_flip = hor_flip;
	dsc->v_flip = ver_flip;

	dsc->disp_rotate = rotate;

	//Used flip to replace rotate to speed up display
	if(dsc->flip_support && dsc->disp_rotate == 180) {
		dsc->disp_rotate = 0;
		dsc->h_flip = (dsc->h_flip == 0)?1:0;
		dsc->v_flip = (dsc->v_flip == 0)?1:0;
	}

	if(dsc->stretch_dx >= 0 && dsc->stretch_dx < dsc->varinfo.xres)
		dsc->stretch_dx = xoff;
	if(dsc->stretch_dy >= 0 && dsc->stretch_dy < dsc->varinfo.yres)
		dsc->stretch_dy = yoff;

	FBDEV_DBG("%s:disp_rotate: %ld, hor_flip: %ld, ver_flip: %ld, xoff: %d, yoff: %d\n",
			__func__, dsc->disp_rotate, dsc->h_flip,
			dsc->v_flip, xoff, yoff);

	/* 关键修复：在双缓冲模式下，如果显示参数发生变化，必须清空并同步两个 Buffer */
	if (dsc->fb_buf_num > 1) {
		lv_memset(dsc->fbp0, 0, dsc->screen_size);
		if (dsc->fbp1) {
			lv_memset(dsc->fbp1, 0, dsc->screen_size);
		}
		cacheflush(dsc->fbp0, dsc->screen_size, DCACHE);
		if (dsc->fbp1) {
			cacheflush(dsc->fbp1, dsc->screen_size, DCACHE);
		}
	}

	if (disp) {
		lv_obj_invalidate(lv_display_get_screen_active(disp));
		lv_refr_now(disp);
	}
}

void lv_hc_set_hor_scr_rotate(int rotate, int hor_flip, int ver_flip, int xoff, int yoff)
{
	lv_hc_set_hor_scr_rotate_ext(lv_display_get_default(), rotate, hor_flip, ver_flip, xoff, yoff);
}

void lv_hc_set_viewport_ext(lv_display_t *disp, hcfb_viewport_t *viewport)
{
	lv_hc_fb_t *dsc = lv_display_get_driver_data(disp);
#if LV_HC_KEYSTONE_KEEP_ASPECT_RATIO
	dsc->kaf_viewport = *viewport;
	FBDEV_DBG("kaf_viewport.x: %d, kaf_viewport.y: %d, kaf_viewport.width: %d, kaf_viewport.height:%d\n",
			dsc->kaf_viewport.x, dsc->kaf_viewport.y, dsc->kaf_viewport.width, dsc->kaf_viewport.height);
#endif
}

void lv_hc_set_viewport(hcfb_viewport_t *viewport)
{
	lv_hc_set_viewport_ext(lv_display_get_default(), viewport);
}

static void _lv_hc_get_dts_info(lv_hc_fb_t *dsc, lv_hc_conf_t *conf)
{
	uint32_t val = 0;
	int np, fd;
	const char *rotate_path;

	LV_UNUSED(np);
	LV_UNUSED(fd);

	dsc->dts_info.dis_type = DIS_TYPE_HD;
#ifdef __linux__
	val = _lv_hc_get_param_from_dts("/proc/device-tree/hcrtos/de-engine/dual-de-enable");
#else
	np = fdt_node_probe_by_path("/hcrtos/de-engine");
	if (np >= 0)
		fdt_get_property_u_32_index(np, "dual-de-enable", 0, &val);
#endif
	if (val) {
#ifdef __linux__
		val = _lv_hc_get_param_from_dts("/proc/device-tree/soc/fb0@18808000/reg");
#else
		np = fdt_node_probe_by_path("/hcrtos/fb0/reg");
		if (np >= 0)
			fdt_get_property_u_32_index(np, "reg", 0, &val);
#endif
		if ((val & 0xFFFFFFF) == 0x883a000)
			dsc->dts_info.dis_type = DIS_TYPE_UHD;
	}

#ifdef __linux__
	fd = open("/proc/device-tree/soc/fb0@18808000/scale", O_RDONLY);
	if (fd >= 0) {
		uint8_t buf[16];
		uint8_t *tmp = buf;
		if (read(fd, buf, 16) == 16) {
			dsc->dts_info.scale.h_div = U8_TO_U32_BE(tmp);
			dsc->dts_info.scale.v_div = U8_TO_U32_BE(tmp + 4);
			dsc->dts_info.scale.h_mul = U8_TO_U32_BE(tmp + 8);
			dsc->dts_info.scale.v_mul = U8_TO_U32_BE(tmp + 12);
			dsc->dts_info.scale_en = true;
		}
		close(fd);
	}
#else
	np = fdt_node_probe_by_path("/hcrtos/fb0");
	if (np >= 0) {
		val = fdt_property_read_bool(np, "scale-enable");
		if (val) {
			fdt_get_property_data_by_name(np, "scale", &val);
			if (val == 16) {
				fdt_get_property_u_32_index(np, "scale", 0, &val);
				dsc->dts_info.scale.h_div = (uint16_t)val;
				fdt_get_property_u_32_index(np, "scale", 1, &val);
				dsc->dts_info.scale.v_div = (uint16_t)val;
				fdt_get_property_u_32_index(np, "scale", 2, &val);
				dsc->dts_info.scale.h_mul = (uint16_t)val;
				fdt_get_property_u_32_index(np, "scale", 3, &val);
				dsc->dts_info.scale.v_mul = (uint16_t)val;
				dsc->dts_info.scale_en = true;
			}
		}
	}
#endif

#ifdef __linux__
#define ROTATE_CONFIG_PATH "/proc/device-tree/hcrtos/rotate"
#else
#define ROTATE_CONFIG_PATH "/hcrtos/rotate"
#endif
	if (conf == NULL || !conf->dts_cfg_path[0])
		rotate_path = ROTATE_CONFIG_PATH;
	else
		rotate_path = conf->dts_cfg_path;

#ifdef __linux__
	char status[16] = {0};
	char path[128];
	sprintf(path, "%s/status", rotate_path);
	_lv_hc_get_string_from_dts(path, status, sizeof(status));
	if (strcmp(status, "okay") == 0) {
		sprintf(path, "%s/rotate", rotate_path);
		dsc->dts_info.rotate = _lv_hc_get_param_from_dts(path);
		sprintf(path, "%s/flip_support", rotate_path);
		dsc->dts_info.flip_en = !!_lv_hc_get_param_from_dts(path);
		sprintf(path, "%s/h_flip", rotate_path);
		dsc->dts_info.h_flip = !!_lv_hc_get_param_from_dts(path);
		sprintf(path, "%s/v_flip", rotate_path);
		dsc->dts_info.v_flip = !!_lv_hc_get_param_from_dts(path);
		sprintf(path, "%s/screen_dir", rotate_path);
		dsc->dts_info.screen_dir = !!_lv_hc_get_param_from_dts(path);
		sprintf(path, "%s/stretch_dx", rotate_path);
		dsc->dts_info.stretch_dx = _lv_hc_get_param_from_dts(path);
		sprintf(path, "%s/stretch_dy", rotate_path);
		dsc->dts_info.stretch_dy = _lv_hc_get_param_from_dts(path);
	}
#else
	np = fdt_node_probe_by_path(rotate_path);
	if (np >= 0) {
		if (!fdt_get_property_u_32_index(np, "rotate", 0, (u32 *)&val))
			dsc->dts_info.rotate = val;
		if (!fdt_get_property_u_32_index(np, "flip_support", 0, (u32 *)&val))
			dsc->dts_info.flip_en = !!val;
		if (!fdt_get_property_u_32_index(np, "h_flip", 0, (u32 *)&val))
			dsc->dts_info.h_flip = !!val;
		if (!fdt_get_property_u_32_index(np, "v_flip", 0, (u32 *)&val))
			dsc->dts_info.v_flip = !!val;
		if (!fdt_get_property_u_32_index(np, "screen_dir", 0, (u32 *)&val))
			dsc->dts_info.screen_dir = !!val;
		if (!fdt_get_property_u_32_index(np, "stretch_dx", 0, &val))
			dsc->dts_info.stretch_dx = (lv_coord_t)val;
		if (!fdt_get_property_u_32_index(np, "stretch_dy", 0, &val))
			dsc->dts_info.stretch_dy = (lv_coord_t)val;
	}
#endif

	dsc->disp_rotate = dsc->dts_info.rotate;
	dsc->h_flip = dsc->dts_info.h_flip;
	dsc->v_flip = dsc->dts_info.v_flip;
	dsc->screen_dir = dsc->dts_info.screen_dir;
	dsc->flip_support = dsc->dts_info.flip_en;
	dsc->stretch_dx = dsc->dts_info.stretch_dx;
	dsc->stretch_dy = dsc->dts_info.stretch_dy;
}

static int _lv_hc_fbdev_set_file(lv_hc_fb_t *dsc, lv_hc_conf_t *conf)
{
	const char *path;

	if (conf == NULL || !conf->fbdev_path[0])
		path = LV_HC_FBDEV_PATH;
	else 
		path = conf->fbdev_path;

	dsc->fbfd = open(path, O_RDWR);
	if (dsc->fbfd == -1) {
		perror("Error: cannot open framebuffer device");
		return -1;
	}

	if (ioctl(dsc->fbfd, FBIOGET_VSCREENINFO, &dsc->varinfo) == -1) {
		perror("Error get varinfo");
		return -1;
	}
#ifdef __linux__
	dsc->varinfo.activate |= FB_ACTIVATE_FORCE;
#endif

	int color_depth;
	color_depth = LV_HC_FB_COLOR_DEPTH;
	if (conf)
		color_depth = conf->color_depth;
	        _lv_hc_setup_color_depth(dsc, color_depth);
	if (conf && conf->xres > 0 && conf->yres > 0) {
		dsc->varinfo.xres = conf->xres;
		dsc->varinfo.yres = conf->yres;
	}

	if (conf && conf->fb_buf_num > 0)
		dsc->fb_buf_num = conf->fb_buf_num;
	else if (LV_HC_FBDEV_BUFFER_COUNT > 0)
		dsc->fb_buf_num = LV_HC_FBDEV_BUFFER_COUNT;
	else {
		dsc->fb_buf_num = 1; // 纯省内存模式
	}

	if (dsc->fb_buf_num > 1) {
		dsc->varinfo.yres_virtual = 2 * dsc->varinfo.yres;
	} else {
		dsc->varinfo.yres_virtual = dsc->varinfo.yres;
	}

	if (ioctl(dsc->fbfd, FBIOPUT_VSCREENINFO, &dsc->varinfo) == -1) {
		perror("Error set varinfo");
		return -1;
	}

	if (ioctl(dsc->fbfd, FBIOGET_FSCREENINFO, &dsc->fixinfo) == -1) {
		perror("Error reading fixed information");
		return -1;
	}

	printf("variable screen: %dx%d, %dbpp\n", (int)dsc->varinfo.xres, (int)dsc->varinfo.yres,
	       (int)dsc->varinfo.bits_per_pixel);

	dsc->pixel_bytes = _lv_hc_bytes_per_pixel(dsc->varinfo.bits_per_pixel);

	dsc->screen_size = dsc->varinfo.xres * dsc->varinfo.yres * dsc->pixel_bytes;

	_lv_hc_fbdev_set_scale(dsc);

	/* Set memory mapping cache mode */
	if (conf && conf->no_cached) {
		ioctl(dsc->fbfd, HCFBIOSET_MMAP_CACHE, HCFB_MMAP_NO_CACHE);
	} else {
		ioctl(dsc->fbfd, HCFBIOSET_MMAP_CACHE, HCFB_MMAP_CACHE);
	}

	/* Map the device to memory */
	dsc->fbp0 = (uint8_t *)mmap(0, dsc->fixinfo.smem_len, PROT_READ | PROT_WRITE, MAP_SHARED, dsc->fbfd, 0);
	if ((intptr_t)dsc->fbp0 == -1) {
		perror("Error: failed to map framebuffer device to memory");
		return -1;
	}
	memset(dsc->fbp0, 0, dsc->screen_size);
	cacheflush(dsc->fbp0, dsc->screen_size, DCACHE);

	printf("pixel_bytes: %d, screen_size: %08x\n", dsc->pixel_bytes, dsc->screen_size);
	printf("The framebuffer device was mapped to memory successfully.\n");

	return 0;
}

void lv_hc_deinit(lv_display_t *disp)
{
	lv_hc_fb_t *dsc = lv_display_get_driver_data(disp);
	if (dsc) {
		if (dsc->fbfd >= 0)
			close(dsc->fbfd);
		if (g_hcFbDft == dsc)
			g_hcFbDft = NULL;
		free(dsc);
	}
}

lv_display_t *lv_hc_init_ext(lv_hc_conf_t *conf)
{
	lv_hc_fb_t *dsc = calloc(1, sizeof(lv_hc_fb_t));
	if (!dsc) return NULL;

	// 1. 获取 DTS 配置信息
	_lv_hc_get_dts_info(dsc, conf);

	// 2. 设置 FB 设备并 mmap 获取物理基址 (dsc->fbp0)
	if (_lv_hc_fbdev_set_file(dsc, conf)) {
		free(dsc);
		return NULL;
	}

	// 3. 核心改进：在初始化 LVGL 之前，先完成物理空间切分！
	// 这会基于 fbp0 计算并存储所有缓冲区地址及真正的 dsc->lv_mem_adr (堆起始地址)
	if (_lv_hc_fbdev_allocate_buffers(dsc, conf) != 0) {
		lv_hc_deinit(NULL);
		return NULL;
	}

#if LV_HC_KEYSTONE_KEEP_ASPECT_RATIO
	dsc->kaf_viewport.x = 0;
	dsc->kaf_viewport.y = 0;
	dsc->kaf_viewport.width = dsc->varinfo.xres;
	dsc->kaf_viewport.height = dsc->varinfo.yres;
	dsc->prev_viewport = dsc->kaf_viewport;
#endif

	// 4. 绑定全局引用，使得接下来的 lv_hc_get_mem_adr() 钩子函数能立即返回正确地址
	g_hcFbDft = dsc;

	/* 5. 现在可以安全地初始化 LVGL 内核了 (堆管理器会根据上一步的地址进行初始化) */
	lv_init();
	lv_tick_set_cb(_lv_hc_custom_tick_get);

	// 6. 创建逻辑显示对象
	lv_display_t *disp = lv_display_create(LV_HC_SCREEN_HOR_RES, LV_HC_SCREEN_VER_RES);
	if (!disp) {
		lv_hc_deinit(NULL); 
		return NULL;
	}
	dsc->disp = disp;
	lv_display_set_driver_data(disp, dsc);

	if (dsc->varinfo.bits_per_pixel == 32) {
		lv_display_set_color_format(disp, LV_COLOR_FORMAT_ARGB8888);
	}

	// 7. 正式注册预计算好的缓冲区到 LVGL
	lv_display_set_buffers(disp, dsc->lv_buf1, dsc->lv_buf2, dsc->lv_draw_buf_size, dsc->lv_render_mode);

	/* 设置显示相关的回调 */
	lv_display_flush_cb_t cb;
#if LV_HC_USE_G2D
	cb = (conf && conf->gpu != LV_HC_GPU_GE) ? _lv_hc_flush_cb_sw : _lv_hc_flush_cb_g2d;
#else
	cb = _lv_hc_flush_cb_sw;
#endif
	lv_display_set_flush_cb(disp, cb);

	return disp;
}
lv_display_t *lv_hc_init(void)
{
	return lv_hc_init_ext(NULL);
}

void lv_hc_change_disp_dir(disp_dir_e dir)
{
	lv_display_t *disp = lv_display_get_default();
	if (disp == NULL) {
		return;
	}

	if (dir == DISP_DIR_HOR) {
		lv_display_set_resolution(disp, LV_HC_SCREEN_HOR_RES, LV_HC_SCREEN_VER_RES);
	} else if (dir == DISP_DIR_VER) {
		lv_display_set_resolution(disp, LV_HC_SCREEN_VER_RES, LV_HC_SCREEN_HOR_RES);
	}
}

#if ( INCLUDE_xTaskGetIdleTaskHandle == 1 )
uint32_t lv_hc_cpu_usage_get(void)
{
        static uint32_t nowtime      = 0;
        static uint32_t oldtime      = 0;
        static uint32_t oldtotaltime = 0;
        static uint32_t nowtotaltime = 0;
        static uint32_t cpuusage     = 0;

        oldtotaltime = nowtotaltime;
        nowtotaltime = portGET_RUN_TIME_COUNTER_VALUE();
        oldtime      = nowtime;
        nowtime      = xTaskGetIdleRunTimeCounter();
        cpuusage = 100 - (((nowtime - oldtime) * 100) / (nowtotaltime - oldtotaltime));
        return cpuusage;
}
#else
uint32_t lv_hc_cpu_usage_get(void)
{
        uint32_t cpu = 100 - lv_timer_get_idle();
        return cpu;
}
#endif

/* deprecated, but keep available for backword compatible */
void fbdev_set_rotate(int rotate, int hor_flip, int ver_flip)
    __attribute__((alias("lv_hc_set_rotate")));
void fbdev_set_rotate_and_resolution_sw(int rotate, int xres, int yres)
    __attribute__((alias("lv_hc_set_rotate_and_resolution_sw")));
void fbdev_hor_scr_rotate(int rotate, int hor_flip, int ver_flip, int xoff, int yoff)
    __attribute__((alias("lv_hc_set_hor_scr_rotate")));
void fbdev_set_viewport(hcfb_viewport_t *viewport)
    __attribute__((alias("lv_hc_set_viewport")));
int fbdev_set_rotate_ext(lv_display_t *disp, int rotate, int hor_flip, int ver_flip)
    __attribute__((alias("lv_hc_set_rotate_ext")));
int fbdev_set_rotate_and_resolution_sw_ext(lv_display_t *disp, int rotate, int xres, int yres)
    __attribute__((alias("lv_hc_set_rotate_and_resolution_sw_ext")));
int fbdev_hor_scr_rotate_ext(lv_display_t *disp, int rotate, int hor_flip, int ver_flip, int xoff, int yoff)
    __attribute__((alias("lv_hc_set_hor_scr_rotate_ext")));
int fbdev_set_viewport_ext(lv_display_t *disp, hcfb_viewport_t *viewport)
    __attribute__((alias("lv_hc_set_viewport_ext")));
lv_display_t *hc_lvgl_init(void)
    __attribute__((alias("lv_hc_init")));
lv_display_t *lv_hc_init_ex(lv_hc_conf_t *conf)
    __attribute__((alias("lv_hc_init_ext")));
void hc_lvgl_change_disp_dir(disp_dir_e dir)
    __attribute__((alias("lv_hc_change_disp_dir")));
