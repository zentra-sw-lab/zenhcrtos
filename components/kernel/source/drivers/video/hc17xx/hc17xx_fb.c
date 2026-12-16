#include <unistd.h>
#include <stdio.h>
#include <stdlib.h>
#include <malloc.h>
#include <stdint.h>
#include <stdbool.h>
#include <errno.h>
#include <string.h>
#include <kernel/io.h>
#include <kernel/module.h>
#include <kernel/wait.h>
#include <kernel/lib/console.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <freertos/semphr.h>
#include <hcuapi/tvtype.h>
#include <kernel/lib/fdt_api.h>
#include <nuttx/wqueue.h>
#include <hcuapi/fb.h>
#include <kernel/fb.h>
#include <hcuapi/mmz.h>
#include <nuttx/fs/fs.h>
#include <asm-generic/page.h>
#include <fcntl.h>
#include <sys/ioctl.h>

#include "hc17xx_fb.h"
#include "fb_hal_driver.h"

#ifndef max
#define max(a, b) (a > b ? a : b)
#endif
#ifndef min
#define min(a, b) ((a) < (b) ? (a) : (b))
#endif
#define SCALE_DIR_OFF		(0)
#define SCALE_DIR_UP		(1)

static inline uint32_t aligned_div_log2(uint32_t numerator, uint32_t den_log2)
{
	return (numerator + ((1 << den_log2) - 1)) >> den_log2;
}

static inline uint32_t eval_pitch_byte(uint32_t npixel, uint32_t bpp)
{
	const uint32_t bit_alignment_log2 = 3; // 1-byte align
	const uint32_t padding = (1 << bit_alignment_log2) - 1;
	const uint32_t to_byte_lsh = (bit_alignment_log2 - 3);
	return ((npixel * bpp + padding) >> bit_alignment_log2) << to_byte_lsh;
}

static void hcfb_notify_vblank(void *arg, unsigned long param)
{
	struct hcfb_device *fbdev = (struct hcfb_device *)arg;

	fbdev->vblank_count++;
	// printf("vblank_count: %d\n", fbdev->vblank_count);
	wake_up(&fbdev->wait);
}

static int hcfb_waitforvblank(struct hcfb_device *fbdev)
{
	unsigned int count = fbdev->vblank_count;
	int ret;
	struct work_notifier_s info = { 0 };
	info.evtype = DIS_NOTIFY_VBLANK;
	info.qid = HPWORK;
	info.remote = false;
	info.oneshot = true;
	info.qualifier = NULL;
	info.arg = fbdev;
	info.worker2 = hcfb_notify_vblank;
	fbdev->vblank_ntkey = work_notifier_setup(&info);
	ret = wait_event_timeout(fbdev->wait, count != fbdev->vblank_count, 33);
	if (ret == 0) {
		ret = -1;
		work_notifier_teardown(fbdev->vblank_ntkey);
		fbdev->vblank_ntkey = -1;
	} else {
		ret = 0;
	}
	return ret;
}

static int hcfb_get_screen_info(struct hcfb_device *fbdev)
{
	int disfd = -1;
	dis_screen_info_t screen = { 0 };

	disfd = open("/dev/dis", O_RDWR);
	if( disfd < 0) {
		printf("open /dev/dis failed, ret=%d\n", disfd);
		return -1;
	}

	screen.distype = DIS_TYPE_HD;
	if(ioctl(disfd, DIS_GET_SCREEN_INFO, &screen)) {
		close(disfd);
		return -1;
	}

	fbdev->screen = screen;
	close(disfd);
	return 0;
}

static int hcfb_set_color_format(struct hcfb_device *fbdev, struct fb_var_screeninfo *var)
{
	fbdev->rgb_order = (var->red.offset < var->blue.offset) ?
			   HCFB_RGB_ORDER_ABGR : HCFB_RGB_ORDER_ARGB;
	if (var->bits_per_pixel == 16) {
		if (var->green.length == 6) {
			fbdev->color_format = HCFB_FMT_RGB565;
		} else if(var->transp.length == 0 && var->green.length == 5) {
			fbdev->color_format = HCFB_FMT_RGB555;
		} else if (var->green.length == 5 && var->transp.length == 1) {
			fbdev->color_format = HCFB_FMT_ARGB1555;
		} else {
			if (var->transp.length == 0) {
				fbdev->color_format = HCFB_FMT_RGB444;
			} else if (var->transp.length == 4) {
				fbdev->color_format = HCFB_FMT_ARGB4444;
			} else {
				return -1;
			}
		}
	} else if (var->bits_per_pixel == 24) {
		if (var->transp.length == 0) {
			fbdev->color_format = HCFB_FMT_RGB888;
		} else {
			return -1;
		}
	} else if (var->bits_per_pixel == 32) {
		if (var->transp.length == 8) {
			fbdev->color_format = HCFB_FMT_ARGB8888;
		} else if (var->transp.length == 0) {
			fbdev->color_format = HCFB_FMT_RGB888;
		} 
		// else if (var->transp.length == 2 && var->transp.offset == 30) {
		// 	fbdev->color_format = HCFB_FMT_ARGB2101010;
		// }
		// else if (var->transp.length == 2 && var->transp.offset == 0) {
		// 	fbdev->color_format = HCFB_FMT_RGBA1010102;
		// } 
		else {
			return -1;
		}
	} else {
		return -1;
	}

	return 0;
}

static int hcfb_update(struct hcfb_device *fbdev, struct fb_var_screeninfo *var)
{
	uint32_t x, y, w, h, h_mul, h_div, v_mul, v_div;
	int ret;
	hcfb_viewport_t *vp = &fbdev->view_port;

	ret = hcfb_get_screen_info(fbdev);
	if (ret)
		return ret;

	ret = hcfb_set_color_format(fbdev, var);
	if (ret)
		return ret;

	fbdev->bits_per_pixel = var->bits_per_pixel;
	fbdev->green_length = var->green.length;
	fbdev->transp_length = var->transp.length;

	fbdev->pitch = eval_pitch_byte(var->xres_virtual, var->bits_per_pixel);

	fbdev->src_w = var->xres;
	if (var->yres_virtual - var->yoffset >= var->yres)
		fbdev->src_h = var->yres;
	else
		fbdev->src_h = var->yres_virtual - var->yoffset;

	if(vp->enable == 1) {
		fbdev->sx = vp->x;
		fbdev->sy = vp->y;
		fbdev->ex = vp->width - 1 + vp->x;
		fbdev->ey = vp->height - 1 + vp->y;
	} else {
		x = fbdev->left;
		y = fbdev->top;
		w = fbdev->src_w;
		h = fbdev->src_h;
		h_mul = fbdev->h_mul;
		h_div = fbdev->h_div;
		v_mul = fbdev->v_mul;
		v_div = fbdev->v_div;
		fbdev->sx = x * h_mul / h_div;
		fbdev->sy = y * v_mul / v_div;
		fbdev->ex = (uint16_t)((w) * h_mul / h_div) - 1 + fbdev->sx;
		fbdev->ey = (uint16_t)((h) * v_mul / v_div) - 1 + fbdev->sy;
	}
	if(fbdev->ex > (fbdev->screen.area.w -1))
		fbdev->ex = fbdev->screen.area.w -1;

	if(fbdev->ey > (fbdev->screen.area.h - 1))
			fbdev->ey = fbdev->screen.area.h - 1;

	if((fbdev->h_mul == fbdev->h_div) && (fbdev->v_mul == fbdev->v_div))
		fbdev->scale_dir = SCALE_DIR_OFF;
	else
		fbdev->scale_dir = SCALE_DIR_UP;
	return 0;
}


static int hcfb_alloc_mem(struct fb_info *info)
{
	struct hcfb_device *fbdev = (struct hcfb_device *)(info->par);
	int layer_size;

	fbdev->pitch = eval_pitch_byte(info->var.xres_virtual, info->var.bits_per_pixel);
	info->fix.line_length = fbdev->pitch;

	if (fbdev->buffer_source == HCFB_BUFFER_SOURCE_NONE)
		return 0;

	layer_size = eval_pitch_byte(info->var.xres_virtual, info->var.bits_per_pixel) * info->var.yres_virtual;

	if (fbdev->fb_mem) {
		if (layer_size <= fbdev->fb_len) {
			info->fix.smem_start = fbdev->fb_phys;
			info->fix.smem_len = fbdev->fb_len;
			info->screen_base = fbdev->fb_mem;
			info->screen_size = fbdev->fb_len;
			return 0;
		}

		if (fbdev->buffer_source == HCFB_BUFFER_SOURCE_MMZ0 || fbdev->buffer_source == HCFB_BUFFER_SOURCE_STATIC_ALLOC) {
			fb_err(info, "fail to allocate framebuffer (size: %dK))", layer_size / 1024);
			return -ENOMEM;
		} else {
			printf("layer_size (%dK) is larger than fb_len (%ldK)", layer_size / 1024, fbdev->fb_len / 1024);
			free(fbdev->fb_mem);
			fbdev->fb_mem = NULL;
			return hcfb_alloc_mem(info);
		}
	} else {
		layer_size += fbdev->extra_fb_len;
		if (fbdev->buffer_source == HCFB_BUFFER_SOURCE_MMZ0) {
			fbdev->fb_mem = mmz_malloc(0, layer_size);
		} else if (fbdev->buffer_source == HCFB_BUFFER_SOURCE_STATIC_ALLOC) {
			if (fbdev->use_static_header) {
				if (!fbdev->static_header) {
					fbdev->static_header = (void *)MIPS_CACHED_ADDR(fbdev->fb_static_phys);
					memset(fbdev->static_header, 0, fbdev->static_header_size);
				}
				fbdev->fb_mem = fbdev->static_header + fbdev->static_header_size;
				fbdev->fb_phys = fbdev->fb_static_phys + fbdev->static_header_size;
				layer_size = fbdev->fb_static_len - fbdev->static_header_size;
			} else {
				fbdev->fb_mem = (void *)MIPS_CACHED_ADDR(fbdev->fb_static_phys);
				fbdev->fb_phys = fbdev->fb_static_phys;
				layer_size = fbdev->fb_static_len;
			}
			printf("fbdev->static_header: %p\n", fbdev->static_header);
			printf("fbdev->fb_mem: %p\n", fbdev->fb_mem);
			printf("fbdev->fb_phys: %08lx\n", fbdev->fb_phys);
			printf("layer_size: %08x\n", (unsigned int)layer_size);
		} else {
			fbdev->fb_mem = malloc(layer_size);
		}

		if (!fbdev->fb_mem) {
			fb_err(info, "fail to allocate framebuffer (size: %dK))", layer_size / 1024);
			return -ENOMEM;
		}

		fbdev->fb_len = layer_size;

		fbdev->fb_phys = (unsigned long)PHY_ADDR(fbdev->fb_mem);

		info->fix.smem_start = fbdev->fb_phys;
		info->fix.smem_len = layer_size;
		info->screen_base = fbdev->fb_mem;
		info->screen_size = layer_size;
	}

	/*memset(fbdev->fb_mem, 0, layer_size);*/

	return 0;
}

static void hcfb_free_mem(struct fb_info *info)
{
	struct hcfb_device *fbdev = (struct hcfb_device *)(info->par);

	if (fbdev->buffer_source == HCFB_BUFFER_SOURCE_NONE)
		return;

	if (fbdev->buffer_source == HCFB_BUFFER_SOURCE_MMZ0)
		mmz_free(0, fbdev->fb_mem);
	else if (fbdev->buffer_source == HCFB_BUFFER_SOURCE_STATIC_ALLOC){
		//nothing to do
	}else
		free(fbdev->fb_mem);

	fbdev->fb_mem = NULL;
	fbdev->fb_phys = 0;
	fbdev->fb_len = 0;
	info->fix.smem_start = 0;
	info->fix.smem_len = 0;
	info->screen_base = NULL;
	info->screen_size = 0;
}

static void hcfb_hwdeinit(struct hcfb_device *fbdev,
			  struct fb_var_screeninfo *var)
{
	hcfb_hal_hw_deinit(fbdev);
	if (fbdev->vblank_ntkey != -1) {
		work_notifier_teardown(fbdev->vblank_ntkey);
		fbdev->vblank_ntkey = -1;
	}
}

static int hcfb_open(struct fb_info *info, int user)
{
	int ret = 0;

	struct hcfb_device *fbdev = (struct hcfb_device *)info->par;

	if (info == NULL) {
		fb_err(info, " info is null, 0x%x\n", (unsigned int)info);
		return -1;
	}

	if (fbdev == NULL) {
		fb_err(info, "fbdev is %x\n", (unsigned int)fbdev);
		return -1;
	}

	ret = hcfb_alloc_mem(info);
	if (ret != 0) {
		fb_err(info, "Failed to allocate framebuffer memory\n");
		return ret;
	}

	if (fbdev->hwinited == 0) {
		init_waitqueue_head(&fbdev->wait);
		hcfb_hal_hw_init(fbdev);
		fbdev->hwinited = 1;
	}

	if(fbdev->buffer_source != HCFB_BUFFER_SOURCE_NONE)
		hcfb_hal_update(fbdev);

	if(user)
		fbdev->open_cnt++;

	return 0;
}

static int hcfb_release(struct fb_info *info, int user)
{
	struct hcfb_device *fbdev = (struct hcfb_device *)info->par;

	if (user) {
		fbdev->open_cnt--;
	}

	if (fbdev->open_cnt == 0 && fbdev->hwinited == 1) {
		hcfb_hal_show_onoff(fbdev, 0);
		hcfb_hwdeinit(fbdev, &info->var);
		//hcfb_free_mem(info);
		fbdev->hwinited = 0;
	}

	return 0;
}

static int hcfb_setcolreg(unsigned regno, unsigned red, unsigned green, unsigned blue, unsigned transp, struct fb_info *info)
{
	return 0;
}

static int hcfb_check_var(struct fb_var_screeninfo *var, struct fb_info *info)
{
	bool bgr_order = var->red.offset < var->blue.offset;
	// Check validity of variable parameters
	if (var->bits_per_pixel != 16 && var->bits_per_pixel != 24 && var->bits_per_pixel != 32) {
		return -EINVAL;
	}

	if (var->xres > 2047 || var->yres > 2047) {
		return -EINVAL;
	}

	switch (var->bits_per_pixel) {
		case 16:
			if (var->green.length <= 4) {
			var->green.length = 4;
			} else if (var->green.length <= 5) {
				var->green.length = 5;
			} else {
				var->green.length = 6;
			}

			var->blue.length =
				(var->green.length == 6) ? 5 : var->green.length;
			var->blue.msb_right = 0;
			var->green.msb_right = 0;
			var->red.length =
				(var->green.length == 6) ? 5 : var->green.length;
			var->red.msb_right = 0;
			if (bgr_order) {
				var->red.offset = 0;
				var->green.offset = var->red.offset + var->red.length;
				var->blue.offset = var->green.offset + var->green.length;
			} else {
				var->blue.offset = 0;
				var->green.offset = var->blue.offset + var->blue.length;
				var->red.offset = var->green.offset + var->green.length;
			}
			if (var->transp.length == 0) {
				var->transp.offset = 0;
				var->transp.length = 0;
			} else {
				if (bgr_order) {
					var->transp.offset =
						(var->blue.offset + var->blue.length) & 0xF;
				} else {
					var->transp.offset =
						(var->red.offset + var->red.length) & 0xF;
				}
				var->transp.length = 16 - var->transp.offset;
			}
			var->transp.msb_right = 0;
			break;
		case 24:
			var->red.length = 8;
			var->red.msb_right = 0;
			var->green.length = 8;
			var->green.offset = 8;
			var->green.msb_right = 0;
			var->blue.length = 8;
			var->blue.msb_right = 0;
			if (bgr_order) {
				var->red.offset = 0;
				var->blue.offset = 16;
			} else {
				var->red.offset = 16;
				var->blue.offset = 0;
			}
			var->transp.offset = 0;
			var->transp.length = 0;
			var->transp.msb_right = 0;
			break;
		case 32:
			var->red.length = 8;
			var->red.msb_right = 0;
			var->green.offset = 8;
			var->green.length = 8;
			var->green.msb_right = 0;
			var->blue.length = 8;
			var->blue.msb_right = 0;
			if (bgr_order) {
				var->red.offset = 0;
				var->blue.offset = 16;
			} else {
				var->red.offset = 16;
				var->blue.offset = 0;
			}
			var->transp.offset = 24;
			if (var->transp.length) {
				var->transp.length = 8;
			}
			var->transp.msb_right = 0;
			break;
		default:
			return -EINVAL;
	}
	return 0;
}

static int hcfb_set_par(struct fb_info *info)
{
	struct hcfb_device *fbdev = (struct hcfb_device *)info->par;
	struct fb_var_screeninfo *var = &info->var;
	int ret = 0;
	bool onoff = fbdev->show_onoff;

	info->fix.line_length = eval_pitch_byte(var->xres_virtual, var->bits_per_pixel);

	if (fbdev->hwinited) {
		if (fbdev->bits_per_pixel == var->bits_per_pixel &&
			fbdev->src_w == var->xres && fbdev->src_h == var->yres &&
			fbdev->green_length == var->green.length &&
			fbdev->transp_length == var->transp.length) {
			if (onoff&&!(var->vmode & FB_VMODE_YWRAP)) {
				hcfb_hal_show_onoff(fbdev, 1);
			}
			return 0;
		}
		// if(onoff)
		// gma_show_onoff_sync(fbdev, 0);
	}

	hcfb_set_color_format(fbdev, var);

	ret = hcfb_alloc_mem(info);
	if (ret) {
		fb_err(info,"Failed to alloc memory for framebuffer device: %d\n", ret);
		return ret;
	}

	fbdev->bits_per_pixel = var->bits_per_pixel;
	fbdev->green_length = var->green.length;
	fbdev->transp_length = var->transp.length;
	fbdev->pitch = eval_pitch_byte(var->xres_virtual, var->bits_per_pixel);
	fbdev->src_w = var->xres;
	fbdev->src_h = var->yres;

	if (fbdev->buffer_source == HCFB_BUFFER_SOURCE_NONE && fbdev->hwinited) {
		fbdev->external_update_pending = true;
		return 0;
	}

	hcfb_update(fbdev, var);
	hcfb_hal_update(fbdev);

	if (onoff&&(!(var->vmode & FB_VMODE_YWRAP))) {
		hcfb_hal_show_onoff(fbdev, 1);
	}

	return 0;
}

static int hcfb_pan_display(struct fb_var_screeninfo *var, struct fb_info *info)
{
	struct hcfb_device *fbdev = (struct hcfb_device *)info->par;

	fbdev->off_pitch = info->fix.line_length * var->yoffset +
			     aligned_div_log2(var->xoffset * fbdev->bits_per_pixel, 3);
	// Update offset
	info->var.xoffset = var->xoffset;
	info->var.yoffset = var->yoffset;

	// Update display
	hcfb_update(fbdev, &info->var);
	hcfb_hal_update(fbdev);
	return 0;
}

static int hcfb_set_scale(struct fb_info *info, hcfb_scale_t *scale)
{
	struct hcfb_device *fbdev = (struct hcfb_device *)info->par;
	fbdev->h_div = scale->h_div;
	fbdev->h_mul = scale->h_mul;
	fbdev->v_div = scale->v_div;
	fbdev->v_mul = scale->v_mul;
	hcfb_update(fbdev, &info->var);
	hcfb_hal_set_scale(fbdev);
	hcfb_hal_set_resolution(fbdev);
	return 0;
}

static void hcfb_set_left_top(struct fb_info *info,hcfb_lefttop_pos_t *pos)
{
	struct hcfb_device *fbdev = (struct hcfb_device *)info->par;
	if (fbdev && pos) {
		fbdev->left = pos->left;
		fbdev->top = pos->top;
	}
}

static int hcfb_put_fix(struct fb_info *info, struct fb_fix_screeninfo *fix)
{
	struct hcfb_device *fbdev = (struct hcfb_device *)(info->par);
	int layer_size;

	if (fbdev->buffer_source != HCFB_BUFFER_SOURCE_NONE)
		return 0;

	layer_size = eval_pitch_byte(info->var.xres_virtual, info->var.bits_per_pixel) * info->var.yres_virtual;

	if (fix->smem_len < layer_size)
		return -EINVAL;

	fbdev->fb_mem = (unsigned char *)MIPS_CACHED_ADDR(fix->smem_start);
	fbdev->fb_phys = (unsigned long)PHY_ADDR(fix->smem_start);
	fbdev->fb_len = layer_size;

	info->fix.smem_start = fbdev->fb_phys;
	info->fix.smem_len   = layer_size;
	info->screen_base = fbdev->fb_mem;
	info->screen_size = layer_size;

	if (fbdev->external_update_pending) {
		hcfb_update(fbdev, &info->var);
		fbdev->external_update_pending = false;
	}
	hcfb_hal_update(fbdev);

	return 0;
}

static void hcfb_set_viewport(struct fb_info *info, hcfb_viewport_t *viewport)
{
	struct hcfb_device *fbdev = (struct hcfb_device *)info->par;
	if (fbdev && viewport) {
		memcpy(&fbdev->view_port, viewport, sizeof(hcfb_viewport_t));
		if (fbdev->view_port.apply_now) {
			hcfb_update(fbdev, &info->var);
			hcfb_hal_update(fbdev);
		}
	}
}

static void hcfb_set_transform(struct fb_info *info, hcfb_transform_t *transform)
{
	struct hcfb_device *fbdev = (struct hcfb_device *)info->par;
	if (fbdev && transform) {
		memcpy(&fbdev->transform, transform, sizeof(hcfb_transform_t));
		if (fbdev->transform.apply_now) {
			hcfb_hal_update(fbdev);
		}
	}
}

static int hcfb_ioctl(struct fb_info *info, u32 cmd, unsigned long arg)
{
	int rc = 0;
	struct hcfb_device *fbdev = (struct hcfb_device *)info->par;
	unsigned long on = 0;
	switch (cmd) {
		case FIOC_MMAP: /* Get color plane info */
		{
			void **ppv = (void **)((uintptr_t)arg);
			// struct hcfb_device *fbdev = (struct hcfb_device *)info->par;

			/* Return the address corresponding to the start of frame buffer. */

			if(fbdev->mmap_cache == HCFB_MMAP_NO_CACHE){
				*ppv = (void *)MIPS_UNCACHED_ADDR(info->fix.smem_start);
			} else {
				*ppv = (void *)MIPS_CACHED_ADDR(info->fix.smem_start);
			}
			rc = 0;
			break;
		}
		case HCFBIOSET_SCALE:
			assert((void *)arg != NULL);
			hcfb_set_scale(info, (hcfb_scale_t *)arg);
			rc = 0;
			break;
		case HCFBIOGET_SCALE_ONOFF:
			if(fbdev->scale_dir != SCALE_DIR_OFF)
				on = 1;

			*(unsigned long *)arg = on;
		break;
		case HCFBIOPUT_FSCREENINFO:
			rc = hcfb_put_fix(info, (struct fb_fix_screeninfo *)arg);
			break;
		case FBIO_WAITFORVSYNC:
			rc = hcfb_waitforvblank(fbdev);
		break;
		case HCFBIOSET_MMAP_CACHE:
			if ((hcfb_mmap_cache_e)arg == HCFB_MMAP_CACHE)
				fbdev->mmap_cache = HCFB_MMAP_CACHE;
			else
				fbdev->mmap_cache = HCFB_MMAP_NO_CACHE;
		break;
		case HCFBIOSET_SET_LEFTTOP_POS:
			assert((void *)arg != NULL);
			hcfb_set_left_top(info, (hcfb_lefttop_pos_t *)arg);
			rc = 0;
			break;
		case HCFBIOSET_SET_VIEWPORT:
			assert((void *)arg != NULL);
			hcfb_set_viewport(info, (hcfb_viewport_t *)arg);
			rc = 0;
			break;
		case HCFBIOGET_TRANSFORM:
			if (!fbdev->is_transformed) {
				rc = -EINVAL;
				break;
			}
			assert((void *)arg != NULL);
			memcpy((hcfb_transform_t *)arg, &fbdev->transform, sizeof(hcfb_transform_t));
			rc = 0;
			break;
		case HCFBIOSET_TRANSFORM:
			if (!fbdev->is_transformed) {
				rc = -EINVAL;
				break;
			}
			assert((void *)arg != NULL);
			hcfb_set_transform(info, (hcfb_transform_t *)arg);
			rc = 0;
			break;
		default:
			rc = -ENOTTY;
			break;
	}
	return rc;
}

static int hcfb_blank(int blank, struct fb_info *info)
{
	struct hcfb_device *fbdev = (struct hcfb_device *)info->par;
	if (blank == FB_BLANK_UNBLANK) {
		hcfb_hal_show_onoff(fbdev, 1);
	} else if (blank == FB_BLANK_NORMAL) {
		hcfb_hal_show_onoff(fbdev, 0);
	} else {
		return -1;
	}

	return 0;
}

static struct fb_ops hcfb_ops = {
	.fb_open = hcfb_open,
	.fb_release = hcfb_release,
	.fb_ioctl = hcfb_ioctl,
	.fb_setcolreg = hcfb_setcolreg,
	.fb_check_var = hcfb_check_var,
	.fb_set_par = hcfb_set_par,
	.fb_pan_display = hcfb_pan_display,
	.fb_blank = hcfb_blank,
};

static void hcfb_set_default_var(struct fb_var_screeninfo *var)
{
	memset(var, 0, sizeof(struct fb_var_screeninfo));
	var->xres = 1280;
	var->yres = 720;
	var->xres_virtual = 1280;
	var->yres_virtual = 720;
	var->xoffset = 0;
	var->yoffset = 0;
	var->bits_per_pixel = 32;
	var->red.length = 8;
	var->red.offset = 16;
	var->green.length = 8;
	var->green.offset = 8;
	var->blue.length = 8;
	var->blue.offset = 0;
	var->transp.length = 8;
	var->transp.offset = 24;
}

static void hcfb_set_default_fix(struct fb_fix_screeninfo *fix)
{
	fix->xpanstep = 1;		/* zero if no hardware panning  */
	fix->ypanstep = 1;		/* zero if no hardware panning  */
	fix->ywrapstep = 1;		/* zero if no hardware ywrap    */
}

static void hcfb_set_default_par(struct hcfb_device *fbdev)
{
	fbdev->buffer_source = HCFB_BUFFER_SOURCE_SYSTEM;
	fbdev->left = 0;
	fbdev->top = 0;
	fbdev->pre_multiply = false;
	fbdev->show_onoff = false;
}

static int get_property_u8(int offset, const char *name, u8 default_val, u8 *out)
{
	u32 val;
	if (fdt_get_property_u_32_index(offset, name, 0, &val) == 0) {
		*out = (uint8_t)val;
	} else {
		*out = default_val;
	}
}

static int hcfb_probe(const char *node, int id)
{
	struct fb_info *info;
	struct hcfb_device *fbdev;
	u32 iobase = 0;
	u32 deoffset = 0;
	int ret = 0;
	int np = 0;
	const char *buffer_source = NULL;
	static u32 already_register_iobase = 0xffffffff;
	hc_fb_driver_t *driver = NULL;

	u32 fb_static_phys = 0;
	u32 h_div = 1, v_div = 1, h_mul = 1, v_mul = 1;
	u32 rotate = HCFB_ROTATE_0;
	u32 mirror = HCFB_MIRROR_NONE;
	bool is_transformed = 0;

	np = fdt_node_probe_by_path(node);
	if (np < 0)
		return 0;

	if (fdt_get_property_u_32_index(np, "reg", 0, &iobase))
		return 0;

	if(already_register_iobase == iobase)
		return 0;

	driver = hcfb_hal_driver_create(iobase, (uint32_t *)&deoffset, &is_transformed);
	if (driver == NULL) {
		fb_err(NULL, "Failed to create driver for iobase: %p\n", (void *)iobase);
		return -ENOMEM;
	}

	// Allocate framebuffer info structure
	info = framebuffer_alloc(sizeof(struct hcfb_device));
	if (!info) {
		fb_err(NULL, "Failed to allocate framebuffer info\n");
		return -ENOMEM;
	}

	info->fbops = &hcfb_ops;
	info->node = id;

	fbdev = (struct hcfb_device *)info->par;
	memset((void *)fbdev, 0, sizeof(struct hcfb_device));
	fbdev->id = info->node;
	fbdev->driver = (void *)driver;
	fbdev->iobase = (void *)(iobase | 0xa0000000);
	fbdev->debase = (void *)(fbdev->iobase - deoffset);
	// printf("iobase: %p debase: %p\n", fbdev->iobase, fbdev->debase);
	fbdev->is_transformed = is_transformed;

	// Set default parameters
	hcfb_set_default_var(&info->var);
	hcfb_set_default_fix(&info->fix);
	hcfb_set_default_par(fbdev);

	// Get parameters from device tree
	fdt_get_property_u_32_index(np, "bits_per_pixel", 0, (u32 *)&info->var.bits_per_pixel);
	fdt_get_property_u_32_index(np, "xres", 0, (u32 *)&info->var.xres);
	fdt_get_property_u_32_index(np, "yres", 0, (u32 *)&info->var.yres);
	fdt_get_property_u_32_index(np, "xres_virtual", 0, (u32 *)&info->var.xres_virtual);
	fdt_get_property_u_32_index(np, "yres_virtual", 0, (u32 *)&info->var.yres_virtual);
	fdt_get_property_u_32_index(np, "xoffset", 0, (u32 *)&info->var.xoffset);
	fdt_get_property_u_32_index(np, "yoffset", 0, (u32 *)&info->var.yoffset);
	fdt_get_property_u_32_index(np, "extra-buffer-size", 0, (u32 *)&fbdev->extra_fb_len);
	if(fbdev->is_transformed) {
		fdt_get_property_u_32_index(np, "rotate", 0, (u32 *)&rotate);
		fdt_get_property_u_32_index(np, "mirror", 0, (u32 *)&mirror);
	}
	fbdev->transform.rotate = rotate;
	fbdev->transform.mirror = mirror;

	// Get scaling parameters
	fdt_get_property_u_32_index(np, "scale", 0, (u32 *)&h_div);
	fdt_get_property_u_32_index(np, "scale", 1, (u32 *)&v_div);
	fdt_get_property_u_32_index(np, "scale", 2, (u32 *)&h_mul);
	fdt_get_property_u_32_index(np, "scale", 3, (u32 *)&v_mul);

	// Get buffer source
	if (!fdt_get_property_string_index(np, "buffer-source", 0, &buffer_source)) {
		if (!strcmp(buffer_source, "system"))
			fbdev->buffer_source = HCFB_BUFFER_SOURCE_SYSTEM;
		else if (!strcmp(buffer_source, "mmz0"))
			fbdev->buffer_source = HCFB_BUFFER_SOURCE_MMZ0;
		else if (!strcmp(buffer_source, "static"))
			fbdev->buffer_source = HCFB_BUFFER_SOURCE_STATIC_ALLOC;
		else if (!strcmp(buffer_source, "none"))
			fbdev->buffer_source = HCFB_BUFFER_SOURCE_NONE;
	}

	// Get static buffer parameters
	fdt_get_property_u_32_index(np, "buffer-phy-static", 0, (u32 *)&fb_static_phys);
	fdt_get_property_u_32_index(np, "buffer-phy-static", 1, (u32 *)&fbdev->fb_static_len);
	fbdev->fb_static_phys = (fb_static_phys + PAGE_SIZE - 1) & PAGE_MASK;
	fbdev->fb_static_len -= fbdev->fb_static_phys - fb_static_phys;

	get_property_u8(np, "pre-multiply", true, &fbdev->pre_multiply);
	// Check parameter validity
	ret = hcfb_check_var(&info->var, info);
	if (ret) {
		fb_err(info, "Invalid framebuffer var: %d\n", ret);
		goto err_fb;
	}

	// Set scaling parameters to device structure
	fbdev->h_mul = h_mul;
	fbdev->h_div = h_div;
	fbdev->v_mul = v_mul;
	fbdev->v_div = v_div;

	// Allocate framebuffer memory
	ret = hcfb_alloc_mem(info);
	if (ret) {
		goto err_fb;
	}

	ret = hcfb_update(fbdev, &info->var);
	if (ret) {
		goto err_hcfb;
	}

	// Register framebuffer
	ret = register_framebuffer(info);
	if (ret < 0) {
		fb_err(info, "Failed to register framebuffer device: %d\n", ret);
		goto err_hcfb;
	}

	already_register_iobase = iobase;

	if (fdt_property_read_bool(np, "default-on")) {
		hcfb_hal_update(fbdev);
		hcfb_hal_show_onoff(fbdev, true);
	}
	// printf("H1700 framebuffer device %d registered successfully\n", id);
	return 0;

err_hcfb:
	hcfb_free_mem(info);
err_fb:
	framebuffer_release(info);
	return -1;
}

static int fb_init(void)
{
	int ret = 0;

	ret = hcfb_probe("/hcrtos/fb0", 0);
	ret = hcfb_probe("/hcrtos/fb1", 1);
	ret = hcfb_probe("/hcrtos/fb2", 2);

	return ret;
}

module_driver(fb, fb_init, NULL, 1)
