#include <stdio.h>
#include <string.h>
#include <malloc.h>
#include <errno.h>
#include <unistd.h>
#include <fcntl.h>
#include <debug.h>
#include <kernel/ld.h>
#include <nuttx/pwm/pwm.h>
#include <kernel/lib/fdt_api.h>
#include <kernel/module.h>
#include <hcuapi/pinmux.h>
#include <kernel/io.h>
#include <linux/io.h>
#include <kernel/completion.h>

#include <linux/io.h>
#include <linux/slab.h>
#include <linux/printk.h>
#include <linux/dma-mapping.h>
#include <linux/jiffies.h>
#include <kernel/drivers/hc_clk_gate.h>
#include <kernel/lib/fdt_api.h>
#include <generated/br2_autoconf.h>
#include <nuttx/fs/fs.h>

#include "1700_pwm_reg.h"
#include "1700_pwm_reg_struct.h"

#define DC_CNT	(0xFFFFFFFF)
#define DC_MODE_IRQ	0

struct hc_pwm_priv {
	const struct	pwm_ops_s *ops;
	const char 	*path;
	pwm_reg_t	*base;
	int		polarity;
	bool		input_detect_mode;
	int 		dc_motor_ch0;
	int 		dc_motor_ch1;
	SemaphoreHandle_t lock;
};

static int hc_pwm_setup(struct pwm_lowerhalf_s *dev)
{
	return 0;
}

static int pwm_out_frq(struct hc_pwm_priv *priv, int id, const struct pwm_info_s *info)
{
	uint32_t pwm_clksel = 1;
	uint32_t duty, frq;
	pwm_reg_t *reg = (pwm_reg_t *)priv->base;

	duty = info->duty_ns * 100 / info->period_ns;
	frq = (1000 * 1000 * 1000) / info->period_ns;

	if (frq > (PWM_27M_CLK / 2)) {
		reg->pwm_clk_sel.val |= (1 << id); //enable 108Mhz
		reg->pwm_frquency[id].pwm_cyc = PWM_108M_CLK / frq;
		reg->pwm_mode1.pwm_clk_en &= ~(1 << id);
	} else {
		reg->pwm_clk_sel.val &= ~(1 << id); //disable 108Mhz
		for (pwm_clksel = 1; pwm_clksel < 0xFFFF; pwm_clksel++) {
			if ((PWM_27M_CLK / 0xFFFF / pwm_clksel) <= frq <= (PWM_27M_CLK / 2 / pwm_clksel))
				break;
		}
		reg->pwm_frquency[id].pwm_cyc = PWM_27M_CLK / frq / pwm_clksel;
		reg->pwm_frquency[id].pwm_clksel = pwm_clksel;
		reg->pwm_mode1.pwm_clk_en |= 1 << id;
	}

	if (pwm_clksel == 0xFFFF)
		return -1;

	reg->pwm_pulse_width[id].pwm_h_lvl_w = reg->pwm_frquency[id].pwm_cyc * duty / 100;

	reg->pwm_en[id].pwm_en = 1;

	return 0;
}

static int hc_pwm_start(struct pwm_lowerhalf_s *dev, const struct pwm_info_s *info)
{
	struct hc_pwm_priv *priv = (struct hc_pwm_priv *)dev;
	pwm_reg_t *reg = (pwm_reg_t *)priv->base;

	xSemaphoreTake(priv->lock, portMAX_DELAY);

	if ((info->motor_toggle_mode == MOTOR_TOGGLE_FORWARD_MODE) ||
	    (info->motor_toggle_mode == MOTOR_TOGGLE_REVERSE_MODE))
		reg->pwm_motor_toggle_mode.dcm_toggle_mode = info->motor_toggle_mode;
	else {
		xSemaphoreGive(priv->lock);
		return -1;
	}

	pwm_out_frq(priv, priv->dc_motor_ch0, info);
	pwm_out_frq(priv, priv->dc_motor_ch1, info);

	reg->pwm_mode0.dc_motor_en |= 1 << priv->dc_motor_ch0;
	reg->pwm_mode0.dc_motor_en |= 1 << priv->dc_motor_ch1;

	reg->pwm_en[priv->dc_motor_ch0].pwm_pol = info->polarity;
	reg->pwm_en[priv->dc_motor_ch1].pwm_pol = info->polarity;

	reg->pwm_en[priv->dc_motor_ch0].pwm_en = 1;
	reg->pwm_en[priv->dc_motor_ch1].pwm_en = 1;

	reg->dcm_pwm_out_sel.dcm_pwm_out0_sel = priv->dc_motor_ch0 + 1;
	reg->dcm_pwm_out_sel.dcm_pwm_out1_sel = priv->dc_motor_ch1 + 1;
	reg->pwm_mode3.dcm_clk_sel = priv->dc_motor_ch0;

	reg->dcm_pwm_step_counter.dcm_step_cnt = info->cnt_num;
	reg->dcm_reload_time.dcm_reload_time = info->reload_time;

	reg->dcm_pwm_motor_mode.val = 0;
	reg->dcm_pwm_motor_mode.start_en = 1;
	reg->pwm_mode2.dcm_en = 0x1;

	xSemaphoreGive(priv->lock);

	return 0;
}

static int hc_pwm_stop(struct pwm_lowerhalf_s *dev)
{
	struct hc_pwm_priv *priv = (struct hc_pwm_priv *)dev;
	pwm_reg_t *reg = (pwm_reg_t *)priv->base;

	xSemaphoreTake(priv->lock, portMAX_DELAY);

	reg->dcm_pwm_motor_mode.brake_en = 1;

	xSemaphoreGive(priv->lock);

	return 0;
}

static int hc_pwm_ioctl(struct pwm_lowerhalf_s *dev, int cmd, unsigned long arg)
{
	struct hc_pwm_priv *priv = (struct hc_pwm_priv *)dev;
	pwm_reg_t *reg = (pwm_reg_t *)priv->base;
	struct pwm_info_s *info = (struct pwm_info_s *)arg;

	xSemaphoreTake(priv->lock, portMAX_DELAY);
	switch (cmd) {
		case PWMIOC_MOTOR_IMMEDIATELY_BRAKE:
			reg->dcm_pwm_motor_mode.val = 0;
			reg->dcm_pwm_motor_mode.brake_en = 1;
			break;
		case PWMIOC_MOTOR_IMMEDIATELY_STANDBY:
			reg->dcm_pwm_motor_mode.val = 0;
			reg->dcm_pwm_motor_mode.standby_en = 1;
			break;
		case PWMIOC_MOTOR_IMMEDIATELY_REVERSE:
			reg->dcm_pwm_motor_mode.val = 0;
			reg->dcm_pwm_motor_mode.reverse_en = 1;
			break;
		case PWMIOC_MOTOR_IMMEDIATELY_RESTART:
			reg->dcm_pwm_motor_mode.val = 0;
			reg->dcm_pwm_step_counter.dcm_step_cnt = info->cnt_num;
			reg->dcm_reload_time.dcm_reload_time = info->reload_time;
			reg->dcm_pwm_motor_mode.restart_en = 1;
			break;
		case PWMIOC_MOTOR_IMMEDIATELY_FORWARD:
			reg->dcm_pwm_motor_mode.val = 0;
			reg->dcm_pwm_motor_mode.forward_en = 1;
			break;
		case PWMIOC_MOTOR_IMMEDIATELY_START:
			reg->dcm_pwm_motor_mode.val = 0;
			reg->dcm_pwm_step_counter.dcm_step_cnt = info->cnt_num;
			reg->dcm_reload_time.dcm_reload_time = info->reload_time;
			reg->dcm_pwm_motor_mode.start_en = 1;
			break;
		default:
			break;
	}
	xSemaphoreGive(priv->lock);
	return 0;
}

static int hc_pwm_shutdown(struct pwm_lowerhalf_s *dev)
{
	return 0;
}

static const struct pwm_ops_s hc_pwm_ops = {
	.setup		= hc_pwm_setup,
	.start		= hc_pwm_start,
	.stop		= hc_pwm_stop,
	.shutdown       = hc_pwm_shutdown,
	.ioctl		= hc_pwm_ioctl,
};

#if DC_MODE_IRQ
static void pwm_isr(uint32_t parameter)
{
	struct hc_pwm_priv *priv = (struct hc_pwm_priv *)parameter;
	pwm_reg_t *reg = (pwm_reg_t *)priv->base;

	if (reg->pwm_int_status.dcm_cnter_fsh_int_status & 0x1) {
		reg->pwm_int_status.dcm_cnter_fsh_int_status = 1;
		reg->pwm_motor_toggle_mode.dcm_toggle_mode = 0x2;
		reg->dcm_reload_time.dcm_reload_time = DC_CNT;
	}
}
#endif

static void hc_pwm_config(struct hc_pwm_priv *priv, int id ,int id2)
{
	pwm_reg_t *reg = (pwm_reg_t *)priv->base;

#if DC_MODE_IRQ
	reg->pwm_int_status.dcm_cnter_fsh_int_status = 1;
	reg->dcm_pwm_int_threshold.dcm_motor_fsh_int_thr = 0x1FFFF;
	xPortInterruptInstallISR((int32_t)&PWM_INTR, pwm_isr, (uint32_t)priv);
	reg->pwm_int_en.dcm0_cnter_fsh_int_en = 1;
#endif
	reg->pwm_en[priv->dc_motor_ch0].pwm_pol = priv->polarity;
	reg->pwm_en[priv->dc_motor_ch1].pwm_pol = priv->polarity;

	reg->pwm_con.pwm_en = 1;
}

static int hc_pwminitialize(const char *node, int id, struct hc_pwm_priv *priv)
{
	int np;
	struct pinmux_setting *active_state;

	np = fdt_node_probe_by_path(node);
	if (np < 0)
		return -ENODEV;

	priv->ops = &hc_pwm_ops;
	priv->base = (pwm_reg_t *)&PWMCTRL;

	if (fdt_get_property_string_index(np, "devpath", 0, &priv->path)) {
		pwmerr("ERROR: init fail\n");
		return -1;
	}

	active_state = fdt_get_property_pinmux(np, "active");
	if (active_state) {
		pinmux_select_setting(active_state);
		free(active_state);
	}

	priv->dc_motor_ch0 = -1;
	priv->dc_motor_ch1 = -1;
	priv->polarity = 0;

	fdt_get_property_u_32_index(np, "dc_motor_ch0", 0, &priv->dc_motor_ch0);
	fdt_get_property_u_32_index(np, "dc_motor_ch1", 0, &priv->dc_motor_ch1);
	fdt_get_property_u_32_index(np, "polarity", 0, &priv->polarity);

	if ((priv->dc_motor_ch0 == -1) || (priv->dc_motor_ch1 == -1))
		return -1;

	hc_pwm_config(priv, priv->dc_motor_ch0, priv->dc_motor_ch1);

	return 0;
}

static int hc_pwm_probe(const char *node, int id)
{
	int ret = 0;

	struct pwm_lowerhalf_s *pwm;
	pwm = (struct pwm_lowerhalf_s *)malloc(sizeof(struct pwm_lowerhalf_s));
	struct hc_pwm_priv *priv = (struct hc_pwm_priv *)malloc(sizeof(struct hc_pwm_priv));

	if (!priv || !pwm) {
		pwmerr("ERROR: init %s fail\n", node);
		return -1;
	}

	memset(priv, 0, sizeof(struct hc_pwm_priv));

	ret = hc_pwminitialize(node, id, priv);
	if (ret < 0)
		return ret;

	pwm->priv = (void *)priv;
	priv->lock = xSemaphoreCreateMutex();

	ret = pwm_register(priv->path, pwm);
	if (ret < 0)
		pwmerr("ERROR: dc_motor_pwm register failed: %d\n", ret);

	return ret;
}

static int hc_pwm_init(void)
{
	int rc = 0;

	rc |= hc_pwm_probe("/hcrtos/dc_motor_pwm", 0);

	return rc;
}

module_driver(pwm, hc_pwm_init, NULL, 0);
