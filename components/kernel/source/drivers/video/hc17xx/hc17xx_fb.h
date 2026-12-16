#ifndef _HC17XX_FB_H
#define _HC17XX_FB_H

#include <kernel/fb.h>
#include <kernel/types.h>
#include <kernel/wait.h>
#include <hcuapi/fb.h>
#include <hcuapi/dis.h>

#define FB_GCP_SUPPORTED 1
#define FB_VCP1_SUPPORTED 1
#define FB_VCP0_SUPPORTED 1

#define GCP_OFFSET_ADDR             0x1800
#define VCP0_OFFSET_ADDR             0x1000
#define VCP1_OFFSET_ADDR             0x1400

#define __FB_DEBUG__ 1

#if __FB_DEBUG__
#define fb_err(info, fmt, ...) \
        printf(fmt, ##__VA_ARGS__)
#else
#define fb_err(info, fmt, ...)                                                 \
	do {                                                                   \
	} while (0)
#endif

struct hcfb_device {
	dis_screen_info_t screen;
	void *driver;
	int open_cnt;
	int hwinited;
	void *debase;
	void *iobase;
	unsigned char *fb_mem;
	size_t fb_len;
	unsigned long fb_phys;
	uint32_t off_pitch;

	uint32_t fb_static_phys;
	uint32_t fb_static_len;

#define HCFB_BUFFER_SOURCE_SYSTEM 0
#define HCFB_BUFFER_SOURCE_MMZ0   1
#define HCFB_BUFFER_SOURCE_NONE   2
#define HCFB_BUFFER_SOURCE_STATIC_ALLOC 3
	int buffer_source;

	wait_queue_head_t wait;
	int vblank_ntkey;
	unsigned int vblank_count;

	uint8_t scale_mode;
	uint8_t scale_dir;
	uint8_t scale_ep_on;
	uint16_t h_scale;
	uint16_t v_scale;
	uint16_t h_div;
	uint16_t v_div;
	uint16_t h_mul;
	uint16_t v_mul;
	uint16_t left;
	uint16_t top;
	uint16_t sx;
	uint16_t ex;
	uint16_t sy;
	uint16_t ey;
	uint16_t src_w;
	uint16_t src_h;
	uint16_t green_length;
	uint16_t transp_length;
	uint16_t pitch;

	uint8_t *static_header;
	uint32_t use_static_header;
	uint32_t static_header_size;
	uint32_t static_header_offset;

	hcfb_color_fmt_e color_format;
	uint8_t rgb_order;
	uint16_t bits_per_pixel;

	uint8_t pre_multiply; // HW to multiply color with alpha
#define FILT_PREF_DEFAULT       0
#define FILT_PREF_AUTO          1
#define FILT_PREF_FORCE_BL      2
#define FILT_PREF_FORCE_4X3     3
	size_t extra_fb_len;
	hcfb_mmap_cache_e mmap_cache;
	bool show_onoff;
	bool external_update_pending;
	uint8_t id;
	bool is_transformed;
	hcfb_viewport_t view_port;
	hcfb_transform_t transform;
};

#endif /* _HC17XX_FB_H */
