#include <kernel/module.h>
#include <kernel/vfs.h>
#include <sys/unistd.h>
#include <errno.h>
#include <kernel/lib/fdt_api.h>
#include <kernel/ld.h>
#include <kernel/drivers/input.h>
#include <hcuapi/input-event-codes.h>
#include <hcuapi/input.h>
#include <linux/jiffies.h>
#include "../../../saradc/adc_16xx_reg_struct.h"
#include "adc_tp.h"
#include <linux/io.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

#define CH0_1_CEPI_ST		0x300

/* 单点 ADC 屏：按 Type A 协议上报 ABS_MT_SLOT / ABS_MT_TRACKING_ID / ABS_MT_POSITION_* */
#define ADC_TP_MT_SLOT_IDX	0
#define ADC_TP_MT_TRACKING_ID	0

/* 与 ui-input-pointer 默认 raw 区间一致（见 TP_DEFAULT_*） */
#define ADC_TP_DFLT_X_MIN_RAW	226
#define ADC_TP_DFLT_X_MAX_RAW	632
#define ADC_TP_DFLT_Y_MIN_RAW	68
#define ADC_TP_DFLT_Y_MAX_RAW	411
#define ADC_TP_DEBOUNCE_RAW_THRESH   8   /* 实测稳定 batch range 0~3，噪声 batch 19+，取 8 留余量 */
#define ADC_TP_JITTER_DEADZONE_PX    3   /* 映射后小幅抖动死区 */

#define ADC_TP_PRESS_CONFIRM_SAMPLES  3

/* 触摸坐标调试：1=打印 raw/映射坐标，定位问题后改 0 */
#define ADC_TP_COORD_DEBUG 0
#if ADC_TP_COORD_DEBUG
#define ADC_TP_DBG(fmt, ...) printf("[TP-DRV] " fmt "\n", ##__VA_ARGS__)
#else
#define ADC_TP_DBG(fmt, ...) do {} while (0)
#endif

/* 全局采样缓冲区 */
static struct adc_tp_param ch_xp_param = {0};
static struct adc_tp_param ch_xm_param = {0};

static int touch_pressed = 0;
static int s_last_mx = -1, s_last_my = -1;
static int s_press_confirm_cnt = 0;   /* 按下确认计数器 */

static inline int abs_int(int x)
{
	return (x < 0) ? -x : x;
}

/* 3 点中值：比均值更能抑制单点 outlier（在 range 阈值边缘仍可能有一个偏点） */
static int adc_tp_median3(int a, int b, int c)
{
	int t;

	if (a > b) {
		t = a;
		a = b;
		b = t;
	}
	if (b > c) {
		t = b;
		b = c;
		c = t;
	}
	if (a > b) {
		t = a;
		a = b;
		b = t;
	}
	return b;
}

/* 与 ui-input-pointer touch_apply_mapped_from_raw() 相同算法；输出 0..width-1, 0..height-1 */
static void adc_tp_map_to_panel(struct adc_tp_priv *priv, int raw_x, int raw_y,
			       int *out_x, int *out_y)
{
	int x_range = priv->x_max_raw - priv->x_min_raw;
	int y_range = priv->y_max_raw - priv->y_min_raw;
	int rx = raw_x;
	int ry = raw_y;
	int imx = (int)priv->width > 1 ? (int)priv->width - 1 : 1;
	int imy = (int)priv->height > 1 ? (int)priv->height - 1 : 1;

	if (x_range <= 0 || y_range <= 0) {
		*out_x = (int)raw_x * imx / 255;
		*out_y = (int)raw_y * imy / 255;
		if (*out_x < 0)
			*out_x = 0;
		if (*out_y < 0)
			*out_y = 0;
		if (*out_x > imx)
			*out_x = imx;
		if (*out_y > imy)
			*out_y = imy;
		return;
	}

	if (rx < priv->x_min_raw)
		rx = priv->x_min_raw;
	if (rx > priv->x_max_raw)
		rx = priv->x_max_raw;
	if (ry < priv->y_min_raw)
		ry = priv->y_min_raw;
	if (ry > priv->y_max_raw)
		ry = priv->y_max_raw;

	if (priv->swap_xy) {
		*out_y = (priv->x_max_raw - rx) * imy / x_range;
		*out_x = (ry - priv->y_min_raw) * imx / y_range;
	} else {
		*out_x = (priv->x_max_raw - rx) * imx / x_range;
		*out_y = (ry - priv->y_min_raw) * imy / y_range;
	}
}

/*
 * 用户实测：四角在一次映射后仍留边（如最小约 (50,15)、最大约 (750,465)），
 * 再线性拉伸到 [0, width-1]×[0, height-1]。
 */
static void adc_tp_apply_panel_linear_fit(struct adc_tp_priv *priv, int *mx, int *my)
{
	int span_x, span_y;
	int imx, imy;
	int x, y;

	if (!priv->panel_linear_fit || priv->calib_from_property)
		return;

	span_x = priv->panel_obs_x_max - priv->panel_obs_x_min;
	span_y = priv->panel_obs_y_max - priv->panel_obs_y_min;
	if (span_x <= 0 || span_y <= 0)
		return;

	imx = priv->width > 1 ? (int)priv->width - 1 : 1;
	imy = priv->height > 1 ? (int)priv->height - 1 : 1;

	x = (*mx - priv->panel_obs_x_min) * imx / span_x;
	y = (*my - priv->panel_obs_y_min) * imy / span_y;

	if (x < 0)
		x = 0;
	if (y < 0)
		y = 0;
	if (x > imx)
		x = imx;
	if (y > imy)
		y = imy;
	*mx = x;
	*my = y;
}

static void adc_tp_report_mt_down(struct adc_tp_priv *priv, int x, int y)
{
	struct input_dev *idev = priv->input;

	if (!idev)
		return;

	input_mt_slot(idev, ADC_TP_MT_SLOT_IDX);
	input_report_abs(idev, ABS_MT_TRACKING_ID, ADC_TP_MT_TRACKING_ID);
	input_report_abs(idev, ABS_MT_POSITION_X, x);
	input_report_abs(idev, ABS_MT_POSITION_Y, y);
	input_mt_sync(idev);

	if (!touch_pressed) {
		input_report_key(idev, BTN_TOUCH, 1);
		touch_pressed = 1;
	}
	input_sync(idev);
}

static void adc_tp_report_mt_up(struct adc_tp_priv *priv)
{
	struct input_dev *idev = priv->input;

	if (!idev)
		return;

	input_mt_slot(idev, ADC_TP_MT_SLOT_IDX);
	input_report_abs(idev, ABS_MT_TRACKING_ID, -1);
	input_mt_sync(idev);
	input_report_key(idev, BTN_TOUCH, 0);
	input_sync(idev);
	touch_pressed = 0;
}

static void adc_tp_process_data(struct adc_tp_priv *priv)
{


	if (!priv || !priv->input)
		return;

	if ((ch_xp_param.num == ADC_TP_BUF_LEN) && (ch_xm_param.num == ADC_TP_BUF_LEN))
	{
		/* 计算3个采样的最大-最小范围（比相邻diff更可靠） */
		int xp_vals[3] = {
			(int)ch_xp_param.ch_buf[0],
			(int)ch_xp_param.ch_buf[1],
			(int)ch_xp_param.ch_buf[2]
		};
		int xm_vals[3] = {
			(int)ch_xm_param.ch_buf[0],
			(int)ch_xm_param.ch_buf[1],
			(int)ch_xm_param.ch_buf[2]
		};

		int xp_min = xp_vals[0], xp_max = xp_vals[0];
		int xm_min = xm_vals[0], xm_max = xm_vals[0];
		for (int i = 1; i < 3; i++) {
			if (xp_vals[i] < xp_min) xp_min = xp_vals[i];
			if (xp_vals[i] > xp_max) xp_max = xp_vals[i];
			if (xm_vals[i] < xm_min) xm_min = xm_vals[i];
			if (xm_vals[i] > xm_max) xm_max = xm_vals[i];
		}

		int xp_range = xp_max - xp_min;
		int xm_range = xm_max - xm_min;

		if ((xp_range <= ADC_TP_DEBOUNCE_RAW_THRESH) && (xm_range <= ADC_TP_DEBOUNCE_RAW_THRESH))
		{
			int raw_xp = adc_tp_median3(xp_vals[0], xp_vals[1], xp_vals[2]);
			int raw_xm = adc_tp_median3(xm_vals[0], xm_vals[1], xm_vals[2]);
			int mx, my;
			ch_xp_param.num = 0;
			ch_xm_param.num = 0;

			/* 次数消抖：只有连续稳定采样达到阈值才真正确认按下，过滤硬件噪声 */
			s_press_confirm_cnt++;
			if (s_press_confirm_cnt < ADC_TP_PRESS_CONFIRM_SAMPLES) {
				/* 还没达到确认次数，继续累积稳定采样 */
				return;
			}
			priv->last_raw_x = raw_xp;
			priv->last_raw_y = raw_xm;
			if (priv->report_panel) {
				adc_tp_map_to_panel(priv, raw_xp, raw_xm, &mx, &my);
				adc_tp_apply_panel_linear_fit(priv, &mx, &my);

				/* 像素级死区去抖：小变化不更新，防止左右抖动 */
				if (s_last_mx >= 0 && s_last_my >= 0) {
					int dx = abs_int(mx - s_last_mx);
					int dy = abs_int(my - s_last_my);
					if (dx < ADC_TP_JITTER_DEADZONE_PX &&
					    dy < ADC_TP_JITTER_DEADZONE_PX) {
						mx = s_last_mx;
						my = s_last_my;
					}
				}
				s_last_mx = mx;
				s_last_my = my;

				ADC_TP_DBG("report panel: raw=(%d,%d) panel=(%d,%d) confirm=%d",
					   raw_xp, raw_xm, mx, my, s_press_confirm_cnt);
				adc_tp_report_mt_down(priv, mx, my);
			} else {
				if (s_last_mx >= 0 &&
				    abs_int(raw_xp - s_last_mx) < ADC_TP_DEBOUNCE_RAW_THRESH &&
				    s_last_my >= 0 &&
				    abs_int(raw_xm - s_last_my) < ADC_TP_DEBOUNCE_RAW_THRESH) {
					raw_xp = s_last_mx;
					raw_xm = s_last_my;
				}
				s_last_mx = raw_xp;
				s_last_my = raw_xm;
				ADC_TP_DBG("report raw: raw=(%d,%d) confirm=%d",
					   raw_xp, raw_xm, s_press_confirm_cnt);
				adc_tp_report_mt_down(priv, raw_xp, raw_xm);
			}
		}
		else
		{
			/* 不稳定：丢弃本 batch；已按下时不重置 confirm，避免持按时偶发噪声导致坐标断流 */
			ADC_TP_DBG("reject unstable: xp=[%d,%d,%d] range=%d xm=[%d,%d,%d] range=%d",
				   xp_vals[0], xp_vals[1], xp_vals[2], xp_range,
				   xm_vals[0], xm_vals[1], xm_vals[2], xm_range);
			if (!touch_pressed)
				s_press_confirm_cnt = 0;
			ch_xp_param.num = 0;
			ch_xm_param.num = 0;
		}
	}
}

static void adc_tp_interrupt(uint32_t param)
{
	struct adc_tp_priv *priv = (struct adc_tp_priv *)param;
	adc_reg_t *reg = (adc_reg_t *)priv->base;
	uint16_t adc_val;
	uint16_t irq_status;

	irq_status = reg->status_ctl.val;

	uint16_t xp_val = reg->read_data[1].val;
	uint16_t xm_val = reg->read_data[0].val;

	if (xp_val < 0x10 || (xm_val >= 0xdc && xm_val <= 0xdf && xp_val < 0x10))
	{
		if (touch_pressed) {
			ADC_TP_DBG("release: xp=%u xm=%u", xp_val, xm_val);
			adc_tp_report_mt_up(priv);
		}
		s_press_confirm_cnt = 0;
		s_last_mx = -1;
		s_last_my = -1;
		goto clear_irq;
	}

	if ((irq_status & CH0_1_CEPI_ST) ||
	   reg->status_ctl.ch0_counter_end_pluse_int_st == 1 ||
	   reg->status_ctl.ch1_counter_end_pluse_int_st == 1 ||
	   (xp_val >= 0x10 && xm_val < 0xdc))
	{
		adc_val = xp_val;
		if (ch_xp_param.num < ADC_TP_BUF_LEN)
			ch_xp_param.ch_buf[ch_xp_param.num++] = adc_val;

		adc_val = xm_val;
		if (ch_xm_param.num < ADC_TP_BUF_LEN)
			ch_xm_param.ch_buf[ch_xm_param.num++] = adc_val;

		adc_tp_process_data(priv);
	}

clear_irq:
	reg->status_ctl.val |= 0x3f;
}

static int adc_tp_open(struct input_dev *dev)
{
	struct adc_tp_priv *priv = input_get_drvdata(dev);
	adc_reg_t *reg = (adc_reg_t *)priv->base;

	if (priv->open_count == 0)
		reg->saradc_en.sar_en = 0x01;
	priv->open_count++;
	return 0;
}

static void adc_tp_close(struct input_dev *dev)
{
	struct adc_tp_priv *priv = input_get_drvdata(dev);
	adc_reg_t *reg = (adc_reg_t *)priv->base;

	if (priv->open_count <= 0)
		return;
	priv->open_count--;
	if (priv->open_count == 0)
		reg->saradc_en.sar_en = 0x00;
}

static int adc_tp_ioctl(struct file *filep, int cmd, unsigned long arg)
{
	struct inode *inode = filep->f_inode;
	struct input_dev *dev = inode->i_private;
	struct adc_tp_priv *priv = input_get_drvdata(dev);
	struct hc_adc_tp_calib *p;

	if (cmd == EVIOCADC_TP_SET_CALIB) {
	p = (struct hc_adc_tp_calib *)arg;
	if (!p)
		return -EINVAL;
	priv->x_min_raw = p->x_min_raw;
	priv->x_max_raw = p->x_max_raw;
	priv->y_min_raw = p->y_min_raw;
	priv->y_max_raw = p->y_max_raw;
		priv->calib_from_property = 0;
		if (p->x_max_raw > p->x_min_raw && p->y_max_raw > p->y_min_raw)
			priv->calib_from_property = 1;
		s_last_mx = -1;
		s_last_my = -1;
	return 0;
	}
	if (cmd == EVIOCADC_TP_GET_RAW) {
		struct hc_adc_tp_raw *raw = (struct hc_adc_tp_raw *)arg;
		if (!raw)
			return -EINVAL;
		raw->raw_x = priv->last_raw_x;
		raw->raw_y = priv->last_raw_y;
		return 0;
	}
	return -EINVAL;
}

static void adc_tp_init_hw(struct adc_tp_priv *priv)
{
	adc_reg_t *reg = (adc_reg_t *)priv->base;
	adc_wait_reg_t *reg_wait = (adc_wait_reg_t *)priv->base_wait;

	for (int i = 0; i < ADC_TP_CH_NUM; i++) {
		reg->count_end_thr[priv->ch_id[i]].ch = 0x01;
		reg->ave_thr[priv->ch_id[i]].ch = 0x00;
		reg->def_val[priv->ch_id[i]].ch = 0xdc;
		reg->cmp_def_val[priv->ch_id[i]].ch = 0x08;
		reg->count_thr[priv->ch_id[i]].ch = 0x1f;
		reg_wait->new_saradc_ch_ctrl[priv->ch_id[i]].wait_ch_ave_counter = 0x10;
		reg_wait->new_saradc_wait_ch_counter_threshold[priv->ch_id[i]].wait_ch_counter_threshold = 0x20;
	}

	reg->enable_ctl.ch0_counter_end_pluse_int_en = 0x01;
	reg->enable_ctl.ch1_counter_end_pluse_int_en = 0x01;
	reg->enable_ctl.ch2_counter_end_pluse_int_en = 0x01;
	reg->enable_ctl.ch3_counter_end_pluse_int_en = 0x01;

	reg->ctrl_reg.touch_panel_mode_sel = 0x01;
	reg->ctrl_reg.new_arc_mode_sel = 0x01;
	reg->ctrl_reg.ch_wait_val_0 = 0x01;

	reg->saradc_ctl.saradc_pwd = 0x00;
	reg->saradc_ctl.adc8b_sw_ldo_en_core = 0x01;
	reg->saradc_ctl.adc8b_sw_ldo_vout_sel_core = 0x00;
	reg->saradc_ctl.sar_clksel_core = 0x03;
	reg->saradc_ctl.sar_clksel_core_div = 0x34;

	reg->old_read_ch.val &= 0x00ffffff;
	reg->old_read_ch.Average_sel = 0x01;
}

static int adc_tp_probe(char *node)
{
	int np;
	int ret = -EINVAL;
	struct adc_tp_priv *priv;
	u32 u32tmp;

	np = fdt_get_node_offset_by_path(node);
	if (np < 0)
		return -ENOMEM;

	priv = kzalloc(sizeof(struct adc_tp_priv), GFP_KERNEL);
	if (!priv)
		return -ENOMEM;

	priv->input = input_allocate_device();
	if (!priv->input)
		goto err;

	priv->irq = (int)&SAR_ADC_INTR;
	if (priv->irq < 0) {
		ret = priv->irq;
		goto err;
	}

	priv->base = (void *)&ADCCTRL;
	priv->base_wait = (void *)(0xb8800160);

	ret = fdt_get_property_u_32_array(np, "channel_id", priv->ch_id, ADC_TP_CH_NUM);
	if (ret < 0)
		goto err;

	ret = fdt_get_property_u_32_index(np, "width", 0, (u32 *)&priv->width);
	if (ret < 0)
		priv->width = 1024;

	ret = fdt_get_property_u_32_index(np, "height", 0, (u32 *)&priv->height);
	if (ret < 0)
		priv->height = 600;

	priv->swap_xy = 0;
	if (fdt_get_property_u_32_index(np, "swap-xy", 0, &u32tmp) == 0)
		priv->swap_xy = u32tmp;

	priv->x_min_raw = ADC_TP_DFLT_X_MIN_RAW;
	priv->x_max_raw = ADC_TP_DFLT_X_MAX_RAW;
	priv->y_min_raw = ADC_TP_DFLT_Y_MIN_RAW;
	priv->y_max_raw = ADC_TP_DFLT_Y_MAX_RAW;
	if (fdt_get_property_u_32_index(np, "x-min-raw", 0, &u32tmp) == 0)
		priv->x_min_raw = (int)u32tmp;
	if (fdt_get_property_u_32_index(np, "x-max-raw", 0, &u32tmp) == 0)
		priv->x_max_raw = (int)u32tmp;
	if (fdt_get_property_u_32_index(np, "y-min-raw", 0, &u32tmp) == 0)
		priv->y_min_raw = (int)u32tmp;
	if (fdt_get_property_u_32_index(np, "y-max-raw", 0, &u32tmp) == 0)
		priv->y_max_raw = (int)u32tmp;

	priv->report_panel = 0;
	priv->calib_from_property = 0;
	if (fdt_get_property_u_32_index(np, "report-panel", 0, &u32tmp) == 0)
		priv->report_panel = u32tmp;

	priv->panel_linear_fit = 0;
	if (fdt_get_property_u_32_index(np, "panel-obs-x-min", 0, &u32tmp) == 0)
		priv->panel_obs_x_min = (int)u32tmp;
	else
		goto panel_fit_done;
	if (fdt_get_property_u_32_index(np, "panel-obs-x-max", 0, &u32tmp) == 0)
		priv->panel_obs_x_max = (int)u32tmp;
	else
		goto panel_fit_done;
	if (fdt_get_property_u_32_index(np, "panel-obs-y-min", 0, &u32tmp) == 0)
		priv->panel_obs_y_min = (int)u32tmp;
	else
		goto panel_fit_done;
	if (fdt_get_property_u_32_index(np, "panel-obs-y-max", 0, &u32tmp) == 0)
		priv->panel_obs_y_max = (int)u32tmp;
	else
		goto panel_fit_done;
	if (priv->panel_obs_x_max > priv->panel_obs_x_min &&
	    priv->panel_obs_y_max > priv->panel_obs_y_min)
		priv->panel_linear_fit = 1;
panel_fit_done:

	priv->input->name = "adc_tp";
	__set_bit(EV_ABS, priv->input->evbit);
	__set_bit(EV_KEY, priv->input->evbit);

	{

		int imx = priv->width > 1 ? (int)priv->width - 1 : 1;
		int imy = priv->height > 1 ? (int)priv->height - 1 : 1;
		int abs_x_max = priv->report_panel ? imx : 1023;
		int abs_y_max = priv->report_panel ? imy : 1023;

		/* 同时覆盖 raw/panel 两种上报范围 */
		input_set_abs_params(priv->input, ABS_MT_POSITION_X, 0, abs_x_max, 0, 0);
		input_set_abs_params(priv->input, ABS_MT_POSITION_Y, 0, abs_y_max, 0, 0);
		__set_bit(ABS_MT_POSITION_X, priv->input->absbit);
		__set_bit(ABS_MT_POSITION_Y, priv->input->absbit);
	}

	ret = input_mt_init_slots(priv->input, 1, INPUT_MT_DIRECT);
	if (ret < 0)
		goto err;

	priv->input->open = adc_tp_open;
	priv->input->close = adc_tp_close;
	priv->input->ioctl = adc_tp_ioctl;

	adc_tp_init_hw(priv);
	input_set_drvdata(priv->input, priv);

	ret = input_register_device(priv->input);
	if (ret < 0)
		goto err;

	xPortInterruptInstallISR(priv->irq, adc_tp_interrupt, (uint32_t)priv);
	return 0;

err:
	if (priv->input)
		input_free_device(priv->input);
	kfree(priv);
	return ret;
}

static int adc_tp_driver_init(void)
{
	return adc_tp_probe("/hcrtos/touch-adc");
}

module_driver(adc_tp, adc_tp_driver_init, NULL, 1)
