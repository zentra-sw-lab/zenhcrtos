#include <string.h>
#include <stdlib.h>
#include <hcuapi/dis.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <unistd.h>
#include "fb_hal_driver.h"
#include "fb_lld_vcp0_reg.h"

#if FB_VCP0_SUPPORTED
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
} vcp0_quad_config_t;

static const struct {
	hcfb_color_fmt_e color_format;  // Color format enumeration
	vcp0_pixel_format_t pix_fmt;     // VCP0 pixel format
} vcp0_pix_fmt_map[] = {
	{HCFB_FMT_RGB888,    PXL_FMT_RGB888},
	{HCFB_FMT_ARGB8888,  PXL_FMT_ARGB8888},
	{HCFB_FMT_RGB444,    PXL_FMT_RGB444},
	{HCFB_FMT_ARGB4444,  PXL_FMT_ARGB4444},
	{HCFB_FMT_RGB555,    PXL_FMT_RGB555},
	{HCFB_FMT_ARGB1555,  PXL_FMT_ARGB1555},
	{HCFB_FMT_RGB565,    PXL_FMT_RGB565},
};

static uint32_t vcp0_fb_phys_addr(struct hcfb_device *fbdev)
{
	if (!fbdev->fb_mem)
		return 0;
	return (uint32_t)PHY_ADDR(fbdev->fb_mem + fbdev->off_pitch);
}

static void vcp0_commit_hcfb_info(vcp0_quad_config_t *config, uint32_t addr_framebuf, bool enable)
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
	param.use_vcp0 = 1;
	param.addr_framebuf = addr_framebuf;
	param.mirror_enable = config->mirror ? 1 : 0;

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

static int vcp0_show_onoff(struct hcfb_device *fbdev, bool on)
{
	hc_fb_driver_t *driver = fbdev->driver;
	vcp0_quad_config_t *config = (vcp0_quad_config_t *)driver->par;

	fbdev->show_onoff = on;
	if (!on)
		REG32_CLR_BIT(fbdev->debase + VCP0_PIC_EN_REG, BIT(1));
	if (config)
		vcp0_commit_hcfb_info(config, vcp0_fb_phys_addr(fbdev), on);
	return 0;
}

static void vcp0_set_pixel_format(struct hcfb_device *fbdev)
{
	vcp0_pixel_format_t pxl_fmt = PXL_FMT_ARGB8888; // Default format
	hc_fb_driver_t *driver = fbdev->driver;
	vcp0_quad_config_t *config = (vcp0_quad_config_t *)driver->par;

	// Find corresponding VCP0 pixel format based on color_format
	for (int i = 0; i < sizeof(vcp0_pix_fmt_map) / sizeof(vcp0_pix_fmt_map[0]); i++) {
		if (vcp0_pix_fmt_map[i].color_format == fbdev->color_format) {
			pxl_fmt = vcp0_pix_fmt_map[i].pix_fmt;
			break;
		}
	}

	config->pixfmt = pxl_fmt;
	config->rgb_order = fbdev->rgb_order;
}

/**
 * Hardware initialization
 */
static int vcp0_hw_init(struct hcfb_device *fbdev)
{
	return 0;
}

/**
 * Hardware deinitialization
 */
static int vcp0_hw_deinit(struct hcfb_device *fbdev)
{
	return 0;
}


/**
 * Set display resolution
 */
static int vcp0_set_resolution(struct hcfb_device *fbdev)
{
	hc_fb_driver_t *driver = fbdev->driver;
	vcp0_quad_config_t *config = (vcp0_quad_config_t *)driver->par;

	config->vp_x = fbdev->sx;
	config->vp_y = fbdev->sy;
	config->src_w = fbdev->src_w;
	config->src_h = fbdev->src_h;
	config->vp_w = fbdev->ex - fbdev->sx + 1;
	config->vp_h = fbdev->ey - fbdev->sy + 1;
	config->rotate = fbdev->transform.rotate;
	config->mirror = fbdev->transform.mirror;
	config->pitch = fbdev->pitch;

	vcp0_commit_hcfb_info(config, vcp0_fb_phys_addr(fbdev), fbdev->show_onoff);

	return 0;
}

/**
 * Set scaling ratio
 */
static int vcp0_set_scale(struct hcfb_device *fbdev)
{
	return 0;
}

/**
 * Update display parameters
 */
static int vcp0_update(struct hcfb_device *fbdev)
{
	// Set scaling ratio
	vcp0_set_scale(fbdev);

	vcp0_set_pixel_format(fbdev);

	// Set resolution
	vcp0_set_resolution(fbdev);
	return 0;
}

int hc17xx_fb_vcp0_driver_init(hc_fb_driver_t *driver)
{
	driver->hw_init = vcp0_hw_init;
	driver->update = vcp0_update;
	driver->set_scale = vcp0_set_scale;
	driver->show_onoff = vcp0_show_onoff;
	driver->set_resolution = vcp0_set_resolution;
	driver->hw_deinit = vcp0_hw_deinit;
	driver->par = malloc(sizeof(vcp0_quad_config_t));
	if(!driver->par) {
		return -1;
	}

	memset(driver->par, 0, sizeof(vcp0_quad_config_t));
	return 0;
}
#else
int hc17xx_fb_vcp0_driver_init(hc_fb_driver_t *driver)
{
	return -1;
}
#endif
