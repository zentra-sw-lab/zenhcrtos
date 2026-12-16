#include <stdio.h>
#include <string.h>
#include <malloc.h>
#include <errno.h>
#include <fcntl.h>
#include <debug.h>
#include <kernel/ld.h>
#include <nuttx/pwm/pwm.h>
#include <kernel/lib/fdt_api.h>
#include <kernel/module.h>
#include <hcuapi/pinmux.h>
#include <kernel/io.h>
#include <linux/io.h>
#include <linux/slab.h>
#include <linux/printk.h>
#include <linux/dma-mapping.h>
#include <linux/jiffies.h>
#include <kernel/drivers/hc_clk_gate.h>
#include <kernel/lib/fdt_api.h>
#include <generated/br2_autoconf.h>
#include <nuttx/fs/fs.h>
#include <unistd.h>
#include <hcuapi/pwm.h>
#include <kernel/completion.h>

#include "1700_pwm_reg.h"
#include "1700_pwm_reg_struct.h"

struct hc_pwm_priv {
	const struct	pwm_ops_s *ops;
	int		id;
	const char 	*path;
	pwm_reg_t	*base;
	int		polarity;
	int 		step_motor_ch0;
	int 		step_motor_ch1;
	int 		step_motor_ch2;
	int 		step_motor_ch3;
	SemaphoreHandle_t lock;
	struct completion	completion;
};

static int step_get_steps(const struct pwm_info_s *info)
{
	if (info->step_per_beat == STEP_MOTOR_4_BEAT)
		return 4;
	if (info->step_per_beat == STEP_MOTOR_8_BEAT)
		return 8;

	return -1;
}

static int pwm_out_frq(struct hc_pwm_priv *priv, int id, const struct pwm_info_s *info)
{
	uint32_t duty, frq;
	pwm_reg_t *reg = (pwm_reg_t *)priv->base;
	uint32_t clk_source = 0;

	duty = info->duty_ns * 100 / info->period_ns;
	frq = (1000 * 1000 * 1000) / info->period_ns;

	if (frq > (PWM_27M_CLK / 2)) {
		reg->pwm_clk_sel.val |= (1 << id); //enable 108Mhz
		reg->pwm_mode1.pwm_clk_en &= ~(1 << id);
		clk_source = PWM_108M_CLK;
	} else {
		reg->pwm_clk_sel.val &= ~(1 << id); //disable 108Mhz
		reg->pwm_mode1.pwm_clk_en |= 1 << id;
		clk_source = PWM_27M_CLK;
	}

	if (frq > (clk_source / 2))
		return -1;

	uint32_t tmp = clk_source / frq - 2;
	reg->pwm_gap_time.stepm_gap_time = tmp * duty / 100;
	reg->pwm_delay_time.stepm_delay_time = tmp - reg->pwm_gap_time.stepm_gap_time;

	return 0;
}

static int step_program(struct hc_pwm_priv *priv, const struct pwm_info_s *info)
{
	int ret;
	int step;
	int i;
	pwm_reg_t *reg = (pwm_reg_t *)priv->base;

	step = step_get_steps(info);
	if (step < 0)
		return -1;

	reg->pwm_mode1.stepm0_step_mode = info->step_per_beat;
	reg->pwm_motor_toggle_mode.stepm_toggle_mode = info->motor_toggle_mode;
	for (i = 0; i < 8; i++)
		reg->stepm_pwm_rotation_sequence[i].step = 0;

	if (info->motor_toggle_mode == MOTOR_TOGGLE_FORWARD_MODE) {
		for (i = 0; i < step; i++)
			reg->stepm_pwm_rotation_sequence[i].step =
				info->step_per_beat_todo[i];
	} else if (info->motor_toggle_mode == MOTOR_TOGGLE_REVERSE_MODE) {
		reg->stepm_pwm_rotation_sequence[0].step =
			info->step_per_beat_todo[step - 1];
		for (i = 1; i < step; i++)
			reg->stepm_pwm_rotation_sequence[i].step =
				info->step_per_beat_todo[i - 1];
	} else {
		return -1;
	}

	reg->stepm_pwm_step_counter.stepm_step_cnt = info->cnt_num;

	reg->pwm_mode0.step_motor_en |= 1 << priv->step_motor_ch0;
	reg->pwm_mode0.step_motor_en |= 1 << priv->step_motor_ch1;
	reg->pwm_mode0.step_motor_en |= 1 << priv->step_motor_ch2;
	reg->pwm_mode0.step_motor_en |= 1 << priv->step_motor_ch3;

	reg->stepm_pwm_out_sel.stepm_pwm_out0_sel = priv->step_motor_ch0 + 1;
	reg->stepm_pwm_out_sel.stepm_pwm_out1_sel = priv->step_motor_ch1 + 1;
	reg->stepm_pwm_out_sel.stepm_pwm_out2_sel = priv->step_motor_ch2 + 1;
	reg->stepm_pwm_out_sel.stepm_pwm_out3_sel = priv->step_motor_ch3 + 1;

	reg->pwm_mode3.stepm_clk_sel = priv->step_motor_ch0;

	ret = pwm_out_frq(priv, priv->step_motor_ch0, info);
	if (ret < 0)
		return ret;

	reg->pwm_en[priv->step_motor_ch0].pwm_en = 1;
	reg->pwm_en[priv->step_motor_ch1].pwm_en = 1;
	reg->pwm_en[priv->step_motor_ch2].pwm_en = 1;
	reg->pwm_en[priv->step_motor_ch3].pwm_en = 1;

	reg->pwm_mode2.stepm_en = 1;
	reg->pwm_con.pwm_en = 1;

	return 0;
}

static int hc_pwm_setup(struct pwm_lowerhalf_s *dev)
{
	return 0;
}

static int hc_pwm_start(struct pwm_lowerhalf_s *dev, const struct pwm_info_s *info)
{
	int ret = 0;
	struct hc_pwm_priv *priv = (struct hc_pwm_priv *)dev;
	pwm_reg_t *reg = (pwm_reg_t *)priv->base;

	xSemaphoreTake(priv->lock, portMAX_DELAY);
	ret = step_program(priv, info);
	if (ret < 0) {
		xSemaphoreGive(priv->lock);
		return ret;
	}

	reg->stepm_pwm_motor_mode.val = 0;
	reg->stepm_pwm_motor_mode.start_en = 1;

	if (wait_for_completion_timeout(&priv->completion, msecs_to_jiffies(info->cnt_num * 1000 * 1000)) == 0)
		ret = -1;

	xSemaphoreGive(priv->lock);
	return ret;
}

static int hc_pwm_stop(struct pwm_lowerhalf_s *dev)
{
	struct hc_pwm_priv *priv = (struct hc_pwm_priv *)dev;
	pwm_reg_t *reg = (pwm_reg_t *)priv->base;

	reg->stepm_pwm_motor_mode.val = 0;
	reg->stepm_pwm_motor_mode.standby_en = 1;
	reg->pwm_mode2.stepm_en = 0;
	complete(&priv->completion);

	return 0;
}

static int hc_pwm_ioctl(struct pwm_lowerhalf_s *dev, int cmd, unsigned long arg)
{
	struct hc_pwm_priv *priv = (struct hc_pwm_priv *)dev;
	pwm_reg_t *reg = (pwm_reg_t *)priv->base;
	struct pwm_info_s info = { 0 };
	int ret = 0;

	if (cmd == PWMIOC_MOTOR_IMMEDIATELY_RESTART ||
	    cmd == PWMIOC_MOTOR_IMMEDIATELY_START) {
		if (!arg)
			return -EINVAL;
		memcpy(&info, (void *)arg, sizeof(info));
	}

	switch (cmd) {
		case PWMIOC_MOTOR_IMMEDIATELY_BRAKE:
			reg->stepm_pwm_motor_mode.val = 0;
			reg->stepm_pwm_motor_mode.brake_en = 1;
			complete(&priv->completion);
			break;
		case PWMIOC_MOTOR_IMMEDIATELY_STANDBY:
			reg->stepm_pwm_motor_mode.val = 0;
			reg->stepm_pwm_motor_mode.standby_en = 1;
			complete(&priv->completion);
			break;
		case PWMIOC_MOTOR_IMMEDIATELY_REVERSE:
			reg->stepm_pwm_motor_mode.val = 0;
			reg->stepm_pwm_motor_mode.reverse_en = 1;
			break;
		case PWMIOC_MOTOR_IMMEDIATELY_RESTART:
			reg->pwm_int_status.stepm_cnter_fsh_int_status = 1;
			ret = step_program(priv, &info);
			if (ret < 0)
				return ret;
			reg->stepm_pwm_motor_mode.val = 0;
			reg->stepm_pwm_motor_mode.restart_en = 1;
			break;
		case PWMIOC_MOTOR_IMMEDIATELY_FORWARD:
			reg->stepm_pwm_motor_mode.val = 0;
			reg->stepm_pwm_motor_mode.forward_en = 1;
			break;
		case PWMIOC_MOTOR_IMMEDIATELY_START:
			reg->pwm_int_status.stepm_cnter_fsh_int_status = 1;
			ret = step_program(priv, &info);
			if (ret < 0)
				return ret;
			reg->stepm_pwm_motor_mode.val = 0;
			reg->stepm_pwm_motor_mode.start_en = 1;
			break;
		default:
			break;
	}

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

static void pwm_isr(uint32_t parameter)
{
	struct hc_pwm_priv *priv = (struct hc_pwm_priv *)parameter;
	pwm_reg_t *reg = (pwm_reg_t *)priv->base;

	if ((reg->pwm_int_status.stepm_cnter_fsh_int_status) & 0x01) {
		reg->pwm_int_status.stepm_cnter_fsh_int_status = 1;
		complete(&priv->completion);
	}
}

static void hc_pwm_config(struct hc_pwm_priv *priv)
{
	pwm_reg_t *reg = (pwm_reg_t *)priv->base;

	reg->pwm_en[priv->step_motor_ch0].pwm_pol = priv->polarity;
	reg->pwm_en[priv->step_motor_ch1].pwm_pol = priv->polarity;
	reg->pwm_en[priv->step_motor_ch2].pwm_pol = priv->polarity;
	reg->pwm_en[priv->step_motor_ch3].pwm_pol = priv->polarity;
	reg->pwm_int_status.stepm_cnter_fsh_int_status = 1;
	xPortInterruptInstallISR((int32_t)&PWM_INTR, pwm_isr, (uint32_t)priv);

	reg->stepm_pwm_int_threshold.stepm_motor_fsh_int_thr = 1;
	reg->pwm_int_en.stepm_cnter_fsh_int_en = 1;

	reg->pwm_con.pwm_en = 1;
}

static int hc_pwminitialize(const char *node, int id, struct hc_pwm_priv *priv)
{

	int np;
	struct pinmux_setting *active_state;

	np = fdt_node_probe_by_path(node);
	if (np < 0)
		return -ENODEV;

	priv->id = id;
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

	priv->polarity = 0;
	fdt_get_property_u_32_index(np, "polarity", 0, &priv->polarity);

	priv->step_motor_ch0 = -1;
	priv->step_motor_ch1 = -1;
	priv->step_motor_ch2 = -1;
	priv->step_motor_ch3 = -1;

	fdt_get_property_u_32_index(np, "step_motor_ch0", 0, &priv->step_motor_ch0);
	fdt_get_property_u_32_index(np, "step_motor_ch1", 0, &priv->step_motor_ch1);
	fdt_get_property_u_32_index(np, "step_motor_ch2", 0, &priv->step_motor_ch2);
	fdt_get_property_u_32_index(np, "step_motor_ch3", 0, &priv->step_motor_ch3);

	if ((priv->step_motor_ch0 == -1) || (priv->step_motor_ch1 == -1) || (priv->step_motor_ch2 == -1) ||
	    (priv->step_motor_ch3 == -1))
		return -1;

	hc_pwm_config(priv);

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
	init_completion(&priv->completion);
	priv->lock = xSemaphoreCreateMutex();

	ret = pwm_register(priv->path, pwm);
	if (ret < 0)
		pwmerr("ERROR: pwm@%d register failed: %d\n", id, ret);

	return ret;
}

static int hc_pwm_init(void)
{
	int rc = 0;

	rc |= hc_pwm_probe("/hcrtos/step_motor_pwm", 0);

	return rc;
}

module_driver(pwm, hc_pwm_init, NULL, 0);
