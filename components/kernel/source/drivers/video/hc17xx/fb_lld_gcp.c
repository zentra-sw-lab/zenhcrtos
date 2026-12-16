#include "fb_hal_driver.h"
#include "fb_lld_gcp_reg.h"
#if FB_GCP_SUPPORTED
//set gcp reg
static int gcp_show_onoff(struct hcfb_device *fbdev, bool on)
{
	fbdev->show_onoff = on;
	if (on) {
		REG32_SET_BIT(fbdev->debase + GCP_PIC_EN_REG, BIT(3));//top gcp0_en
	} else {
		REG32_CLR_BIT(fbdev->debase + GCP_PIC_EN_REG, BIT(3));//top gcp0_en disbaled
	}
	return 0;
}

static void gcp_set_pixel_format(struct hcfb_device *fbdev)
{
	volatile gcp_regs_t *regs = (volatile gcp_regs_t *)fbdev->iobase;
	int pxl_fmt = regs->gcp0_pxl_fmt.bits.pic_pxl_fmt;
	if(fbdev->color_format == HCFB_FMT_RGB888) {
		pxl_fmt = GCP_PXL_FMT_RGB888;
	} else if(fbdev->color_format == HCFB_FMT_ARGB8888) {
		pxl_fmt = GCP_PXL_FMT_ARGB8888;
	} else if(fbdev->color_format == HCFB_FMT_RGB444) {
		pxl_fmt = GCP_PXL_FMT_RGB444;
	} else if(fbdev->color_format == HCFB_FMT_ARGB4444) {
		pxl_fmt = GCP_PXL_FMT_ARGB4444; 
	} else if(fbdev->color_format == HCFB_FMT_RGB555) {
		pxl_fmt = GCP_PXL_FMT_RGB555;
	} else if(fbdev->color_format == HCFB_FMT_ARGB1555) {
		pxl_fmt = GCP_PXL_FMT_ARGB1555;
	} else if(fbdev->color_format == HCFB_FMT_RGB565) {
		pxl_fmt = GCP_PXL_FMT_RGB565;
	}
	// else if(fbdev->color_format == HCFB_FMT_ARGB2101010) {
	// 	pxl_fmt = GCP_PXL_FMT_ARGB2101010;
	// } else if(fbdev->color_format == HCFB_FMT_RGBA1010102) {
	// 	pxl_fmt = GCP_PXL_FMT_RGBA1010102;
	// } 
	else {
		fb_err(info, "Unsupported pixel format: %d\n", fbdev->color_format);
	}
	regs->gcp0_pxl_fmt.bits.pic_pxl_fmt = pxl_fmt;
	regs->gcp0_pxl_fmt.bits.pic_rgb_order = fbdev->rgb_order;
	// printf("Set pixel format: %d\n", fbdev->color_format);
}

/**
 * Hardware initialization
 */
static int gcp_hw_init(struct hcfb_device *fbdev)
{
	/* Force cast to correct struct type */
	volatile gcp_regs_t *regs = (volatile gcp_regs_t *)fbdev->iobase;
	/* Enable PIC0 */
	regs->gcp_pic_en.bits.gcp_pic0_en = 1;
	regs->gcp_pic_en.bits.gcp_pic1_en = 0;
	regs->gcp_pic_en.bits.gcp_pic2_en = 0;
	regs->gcp_pic_en.bits.gcp_pic3_en = 0;

	/* Disable hardware register selection, use software configuration */
	regs->gcp_hw_reg_sel.bits.hw_reg_sel = 0;

	/* Initialize control registers */
	// regs->gcp0_ctrl.bits.l1d_en = 1;         /* Enable L1D */
	regs->gcp0_ctrl.bits.intp_en = 1;        /* Enable interpolation */
	regs->gcp0_ctrl.bits.rdma_en = 1;        /* Enable RDMA */

	/* Set default pixel format to RGB888 */
	regs->gcp0_pxl_fmt.bits.pic_rgb_order = GCP_RGB_ORDER_RGB;
	REG32_SET_BIT(fbdev->debase + GCP_FLT_RGB_UPDATE, BIT(8));
	REG32_SET_BIT(fbdev->debase + GCP_FLT_RGB_UPDATE, BIT(12));

	return 0;
}

/**
 * Hardware deinitialization
 */
static int gcp_hw_deinit(struct hcfb_device *fbdev)
{
	/* Force cast to correct struct type */
	return 0;
}

/**
 * Set display resolution
 */
static int gcp_set_resolution(struct hcfb_device *fbdev)
{
	volatile gcp_regs_t *regs = (volatile gcp_regs_t *)fbdev->iobase;
	/* Set composition size */
	regs->gcp0_cmb_size.bits.gcp0_cmb_h = fbdev->src_w;
	regs->gcp0_cmb_size.bits.gcp0_cmb_v = fbdev->src_h;

	/* Set target display range */
	regs->gcp0_cmb_dst_min.bits.gcp0_cmb_dst_hmin = fbdev->sx;
	regs->gcp0_cmb_dst_min.bits.gcp0_cmb_dst_vmin = fbdev->sy;
	regs->gcp0_cmb_dst_max.bits.gcp0_cmb_dst_hmax = fbdev->ex;
	regs->gcp0_cmb_dst_max.bits.gcp0_cmb_dst_vmax = fbdev->ey;
	regs->gcp0_pic0_cmb_vcfg.bits.gcp0_pic0_cmb_vmin = 0;
	regs->gcp0_pic0_cmb_vcfg.bits.gcp0_pic0_cmb_vmax = fbdev->src_h - 1;
	regs->gcp0_pic0_pitch.bits.gcp0_pic0_pitch = fbdev->pitch;
	//printf("Set resolution: %dx%d\n", fbdev->src_w, fbdev->src_h);
	return 0;
}

#define INC_NBIT_FRAC 12
static int calc_inc(int src_size, int dst_size)
{
	return ((src_size - 1) << INC_NBIT_FRAC) / (dst_size - 1);
}

/**
 * Set scaling ratio
 */
static int gcp_set_scale(struct hcfb_device *fbdev)
{
	volatile gcp_regs_t *regs = (volatile gcp_regs_t *)fbdev->iobase;
	if(fbdev->h_div == fbdev->h_mul && fbdev->v_div == fbdev->v_mul) {
		regs->gcp0_pxl_fmt.bits.gcp0_flt_2x2_en = 1; // Enable 4x4 filtering
		regs->gcp0_pxl_fmt.bits.gcp0_flt_duplicate = 1;// 1:1 mode
	} else {
		regs->gcp0_pxl_fmt.bits.gcp0_flt_2x2_en = 1; // Enable 4x4 filtering
		regs->gcp0_pxl_fmt.bits.gcp0_flt_duplicate = 0;// Non 1:1 mode
	}
	/* Set source increment (scaling) */
	regs->gcp0_src_inc.bits.gcp0_src_hinc = calc_inc(fbdev->h_div, fbdev->h_mul);  /* UQ4.12 format */
	regs->gcp0_src_inc.bits.gcp0_src_vinc = calc_inc(fbdev->v_div, fbdev->v_mul);
	return 0;
}

/**
 * Update display parameters
 */
static int gcp_update(struct hcfb_device *fbdev)
{
	volatile gcp_regs_t *regs = (volatile gcp_regs_t *)fbdev->iobase;
	gcp_set_resolution(fbdev);
	gcp_set_scale(fbdev);

	regs->gcp0_pic0_base = (uint32_t)PHY_ADDR(fbdev->fb_mem + fbdev->off_pitch);
	gcp_set_pixel_format(fbdev);
	return 0;
}

int hc17xx_fb_gcp_driver_init(hc_fb_driver_t *driver)
{
	driver->hw_init = gcp_hw_init;
	driver->hw_deinit = gcp_hw_deinit;
	driver->update = gcp_update;
	driver->set_scale = gcp_set_scale;
	driver->show_onoff = gcp_show_onoff;
	driver->set_resolution = gcp_set_resolution;
	return 0;
}
#else
int hc17xx_fb_gcp_driver_init(hc_fb_driver_t *driver)
{
	return -1;
}
#endif
