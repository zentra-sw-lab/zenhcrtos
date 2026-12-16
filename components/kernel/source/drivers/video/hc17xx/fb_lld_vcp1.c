#include <string.h>
#include <stdlib.h>
#include <hcuapi/dis.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <unistd.h>
#include "fb_hal_driver.h"
#include "fb_lld_vcp1_reg.h"

#if FB_VCP1_SUPPORTED
typedef struct {
    // Source image parameters
    uint16_t src_w;
    uint16_t src_h;
    uint8_t pixfmt;
    // Viewport parameters
    uint16_t vp_x;
    uint16_t vp_y;
    uint16_t vp_w;
    uint16_t vp_h;
	uint8_t rotate;
	uint8_t mirror;
	uint8_t rgb_order;
	uint32_t pitch;
} vcp1_quad_config_t;

static const struct {
	hcfb_color_fmt_e color_format;  // Color format enumeration
	vcp1_pixel_format_t pix_fmt;     // VCP1 pixel format
} vcp1_pix_fmt_map[] = {
	{HCFB_FMT_RGB888,    PXL_FMT_RGB888},
	{HCFB_FMT_ARGB8888,  PXL_FMT_ARGB8888},
	{HCFB_FMT_RGB444,    PXL_FMT_RGB444},
	{HCFB_FMT_ARGB4444,  PXL_FMT_ARGB4444},
	{HCFB_FMT_RGB555,    PXL_FMT_RGB555},
	{HCFB_FMT_ARGB1555,  PXL_FMT_ARGB1555},
	{HCFB_FMT_RGB565,    PXL_FMT_RGB565},
};

static uint32_t vcp1_fb_phys_addr(struct hcfb_device *fbdev)
{
	if (!fbdev->fb_mem)
		return 0;
	return (uint32_t)PHY_ADDR(fbdev->fb_mem + fbdev->off_pitch);
}

static void vcp1_commit_hcfb_info(vcp1_quad_config_t *config, uint32_t addr_framebuf, bool enable)
{
	int fd = 0;
	dis_hcfb_info_t param = {0};
	uint8_t rotate;

	param.distype = DIS_TYPE_HD;
	param.enable = enable;
	param.src_w = config->src_w;
	param.src_h = config->src_h;
	param.pixfmt = config->pixfmt;
	param.rgb_order = config->rgb_order;
	param.dst_area.x = config->vp_x;
	param.dst_area.y = config->vp_y;
	param.dst_area.w = config->vp_w;
	param.dst_area.h = config->vp_h;
	param.pitch = config->pitch;
	/* FB rotate is counterclockwise; DIS uses clockwise */
	rotate = config->rotate;
	if (rotate == HCFB_ROTATE_90)
		rotate = HCFB_ROTATE_270;
	else if (rotate == HCFB_ROTATE_270)
		rotate = HCFB_ROTATE_90;
	param.rotate_mode = rotate;
	param.mirror_enable = config->mirror ? 1 : 0;
	param.use_vcp0 = 0;
	param.addr_framebuf = addr_framebuf;

	fd = open("/dev/dis", O_RDWR);
	if (fd < 0) {
		perror("Error opening display device");
		return;
	}
	if (ioctl(fd, DIS_SET_HCFB_INFO, &param) < 0) {
		close(fd);
		return;
	}
	close(fd);
}

static int vcp1_show_onoff(struct hcfb_device *fbdev, bool on)
{
	hc_fb_driver_t *driver = fbdev->driver;
	vcp1_quad_config_t *config = (vcp1_quad_config_t *)driver->par;

	fbdev->show_onoff = on;
	if (!on)
		REG32_CLR_BIT(fbdev->debase + VCP1_PIC_EN_REG, BIT(2));
	if (config)
		vcp1_commit_hcfb_info(config, vcp1_fb_phys_addr(fbdev), on);
	return 0;
}

static void vcp1_set_pixel_format(struct hcfb_device *fbdev)
{
	volatile vcp1_reg_t *regs = (volatile vcp1_reg_t *)fbdev->iobase;
	vcp1_pixel_format_t pxl_fmt = PXL_FMT_ARGB8888; // Default format
	hc_fb_driver_t *driver = fbdev->driver;
	vcp1_quad_config_t *config = (vcp1_quad_config_t *)driver->par;

	// Find corresponding VCP1 pixel format based on color_format
	for (int i = 0; i < sizeof(vcp1_pix_fmt_map) / sizeof(vcp1_pix_fmt_map[0]); i++) {
		if (vcp1_pix_fmt_map[i].color_format == fbdev->color_format) {
			pxl_fmt = vcp1_pix_fmt_map[i].pix_fmt;
			break;
		}
	}

	if(pxl_fmt == PXL_FMT_ARGB8888 || pxl_fmt == PXL_FMT_ARGB4444 || pxl_fmt == PXL_FMT_ARGB1555) {
		regs->vcp1_ctrl.bits.depremult_en = 1;   /* Enable depremult */
		regs->vcp1_ctrl.bits.premult_en = 1;     /* Enable premult */
	} else {
		regs->vcp1_ctrl.bits.depremult_en = 0;   /* Enable depremult */
		regs->vcp1_ctrl.bits.premult_en = 0;     /* Enable premult */
	}

	config->pixfmt = pxl_fmt;
	config->rgb_order = fbdev->rgb_order;
}

/**
 * Hardware initialization
 */
static int vcp1_hw_init(struct hcfb_device *fbdev)
{
	// Cast to correct structure type
	volatile vcp1_reg_t *regs = (volatile vcp1_reg_t *)fbdev->iobase;

	// Initialize control register - set to 0x0018043F as required by de_cfg.txt
	// Calculate control register value: 0x0018043F
	// Binary decomposition: 0000 0000 0001 1000 0000 0100 0011 1111
	regs->vcp1_ctrl.bits.depremult_en = 1;   /* Enable depremult */
	if(fbdev->pre_multiply)
		regs->vcp1_ctrl.bits.premult_en = 1;     /* Enable premult */
	else
		regs->vcp1_ctrl.bits.premult_en = 0;     /* Enable premult */

	return 0;
}

/**
 * Hardware deinitialization
 */
static int vcp1_hw_deinit(struct hcfb_device *fbdev)
{
	return 0;
}


/**
 * Set display resolution
 */
static int vcp1_set_resolution(struct hcfb_device *fbdev)
{
	hc_fb_driver_t *driver = fbdev->driver;
	vcp1_quad_config_t *config = (vcp1_quad_config_t *)driver->par;

	config->vp_x = fbdev->sx;
	config->vp_y = fbdev->sy;
	config->src_w = fbdev->src_w;
	config->src_h = fbdev->src_h;
	config->vp_w = fbdev->ex - fbdev->sx + 1;
	config->vp_h = fbdev->ey - fbdev->sy + 1;
	config->rotate = fbdev->transform.rotate;
	config->mirror = fbdev->transform.mirror;
	config->pitch = fbdev->pitch;

	vcp1_commit_hcfb_info(config, vcp1_fb_phys_addr(fbdev), fbdev->show_onoff);

	return 0;
}

/**
 * Set scaling ratio
 */
static int vcp1_set_scale(struct hcfb_device *fbdev)
{
	return 0;
}

/**
 * Update display parameters
 */
static int vcp1_update(struct hcfb_device *fbdev)
{
	// Set scaling ratio
	vcp1_set_scale(fbdev);

	// Set pixel format
	vcp1_set_pixel_format(fbdev);

	// Set resolution
	vcp1_set_resolution(fbdev);
	return 0;
}

int hc17xx_fb_vcp1_driver_init(hc_fb_driver_t *driver)
{
	driver->hw_init = vcp1_hw_init;
	driver->update = vcp1_update;
	driver->set_scale = vcp1_set_scale;
	driver->show_onoff = vcp1_show_onoff;
	driver->set_resolution = vcp1_set_resolution;
	driver->hw_deinit = vcp1_hw_deinit;
	driver->par = malloc(sizeof(vcp1_quad_config_t));
	if(!driver->par) {
		return -1;
	}

	memset(driver->par, 0, sizeof(vcp1_quad_config_t));
	return 0;
}
#else
int hc17xx_fb_vcp1_driver_init(hc_fb_driver_t *driver)
{
	return -1;
}
#endif
