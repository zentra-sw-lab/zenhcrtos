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
#include <freertos/semphr.h>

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

struct hc_pwm_priv {
	const struct	pwm_ops_s *ops;
	int		id;
	const char 	*path;
	pwm_reg_t	*base;
	int 		complementary_ch0;
	int 		complementary_ch1;
	int 		pwm_cp_death_time_en;
	bool 		pwm_cp_brake_pol;
	SemaphoreHandle_t lock;
};

static int hc_pwm_setup(struct pwm_lowerhalf_s *dev)
{
	return 0;
}

static int hc_complementary_pwm_out_frq(struct hc_pwm_priv *priv, int id, const struct pwm_info_s *info)
{
	pwm_reg_t *reg = (pwm_reg_t *)priv->base;
	uint32_t frq = (1000 * 1000 * 1000) / info->period_ns;
	uint32_t duty = info->duty_ns * 100 / info->period_ns;
	uint32_t clk_source = 0;

	reg->pwm_cp_clk_sel[id].pwm_cp_clk_sel = priv->complementary_ch0;

	if (frq > (PWM_27M_CLK / 2)) {
		reg->pwm_clk_sel.val |= (1 << priv->complementary_ch0);
		reg->pwm_mode1.pwm_clk_en &= ~(1 << priv->complementary_ch0);
		clk_source = PWM_108M_CLK;
	} else {
		reg->pwm_clk_sel.val &= ~(1 << priv->complementary_ch0);
		reg->pwm_mode1.pwm_clk_en |= (1 << priv->complementary_ch0);
		clk_source = PWM_27M_CLK;
	}

	if ((clk_source / frq) < 2)
		reg->pwm_cp_cyc[id].pwm_cp_cyc = 2;
	else if ((clk_source / frq) > 0xFFFF)
		reg->pwm_cp_cyc[id].pwm_cp_cyc = 0xFFFF;
	else
		reg->pwm_cp_cyc[id].pwm_cp_cyc = clk_source / frq;

	if (reg->pwm_cp_cyc[id].pwm_cp_cyc == 2)
		reg->pwm_cp_h_lvl_w[id].pwm_cp_h_lvl_w = 1;
	else
		reg->pwm_cp_h_lvl_w[id].pwm_cp_h_lvl_w = reg->pwm_cp_cyc[id].pwm_cp_cyc * duty / 100;

	return 0;
}

static int hc_pwm_start(struct pwm_lowerhalf_s *dev, const struct pwm_info_s *info)
{
	struct hc_pwm_priv *priv = (struct hc_pwm_priv *)dev;
	pwm_reg_t *reg = (pwm_reg_t *)priv->base;

	int id = priv->id;

	xSemaphoreTake(priv->lock, portMAX_DELAY);

	reg->pwm_mode0.comple_out_en |= (1 << priv->complementary_ch0);
	reg->pwm_mode0.comple_out_en |= (1 << priv->complementary_ch1);

	reg->pwm_cp_out_sel[id].pwm_cp_out0_sel = priv->complementary_ch0 + 1;
	reg->pwm_cp_out_sel[id].pwm_cp_out1_sel = priv->complementary_ch1 + 1;

	hc_complementary_pwm_out_frq(priv, id, info);

	reg->pwm_cp_brake[id].pwm_cp_brake_pol = info->pwm_cp_brake_pol;
	reg->pwm_en[priv->complementary_ch0].pwm_en = 1;
	reg->pwm_en[priv->complementary_ch1].pwm_en = 1;

	if (info->pwm_death_time == 0) {
		reg->pwm_death_period[id].pwm_death_time = 0x0;
		reg->pwm_complementary_output_pair[id].pwm_cp_death_time_en = 0;
	} else {
		reg->pwm_death_period[id].pwm_death_time = info->pwm_death_time;
		reg->pwm_complementary_output_pair[id].pwm_cp_death_time_en = 1;
	}

	reg->pwm_cp_brake[priv->id].pwm_cp_brake_en = 0;
	reg->pwm_complementary_output_pair[id].pwm_cp_pair_en = 1;

	xSemaphoreGive(priv->lock);
	return 0;
}

static int hc_pwm_stop(struct pwm_lowerhalf_s *dev)
{
	struct hc_pwm_priv *priv = (struct hc_pwm_priv *)dev;
	pwm_reg_t *reg = (pwm_reg_t *)priv->base;

	xSemaphoreTake(priv->lock, portMAX_DELAY);

	reg->pwm_cp_brake[priv->id].pwm_cp_brake_en = 1;

	xSemaphoreGive(priv->lock);

	return 0;
}

static int hc_pwm_ioctl(struct pwm_lowerhalf_s *dev, int cmd, unsigned long arg)
{
	struct hc_pwm_priv *priv = (struct hc_pwm_priv *)dev;
	pwm_reg_t *reg = (pwm_reg_t *)priv->base;

	xSemaphoreTake(priv->lock, portMAX_DELAY);

	switch (cmd) {
		case PWMIOC_MOTOR_IMMEDIATELY_BRAKE:
			reg->pwm_cp_brake[priv->id].pwm_cp_brake_pol = 1;
			reg->pwm_cp_brake[priv->id].pwm_cp_brake_en = 1;
			break;
		case PWMIOC_MOTOR_IMMEDIATELY_STANDBY:
			reg->pwm_cp_brake[priv->id].pwm_cp_brake_pol = 0;
			reg->pwm_cp_brake[priv->id].pwm_cp_brake_en = 1;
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

static void hc_pwm_config(struct hc_pwm_priv *priv)
{
	pwm_reg_t *reg = (pwm_reg_t *)priv->base;

	reg->pwm_con.pwm_en = 1;
	return;
}

static int hc_pwm_probe(const char *node, int id)
{
	int ret = 0;
	int np;
	struct pinmux_setting *active_state;
	struct pwm_lowerhalf_s *pwm;
	pwm = (struct pwm_lowerhalf_s *)malloc(sizeof(struct pwm_lowerhalf_s));
	struct hc_pwm_priv *priv = (struct hc_pwm_priv *)malloc(sizeof(struct hc_pwm_priv));

	if (!priv || !pwm) {
		pwmerr("ERROR: init %s fail\n", node);
		return -1;
	}

	memset(priv, 0, sizeof(struct hc_pwm_priv));

	np = fdt_node_probe_by_path(node);
	if (np < 0)
		return 0;

	if (id >= 2)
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

	priv->complementary_ch0 = -1;
	priv->complementary_ch1 = -1;

	fdt_get_property_u_32_index(np, "complementary_ch0", 0, &priv->complementary_ch0);
	fdt_get_property_u_32_index(np, "complementary_ch1", 0, &priv->complementary_ch1);

	if ((priv->complementary_ch0 == -1) || (priv->complementary_ch1 == -1))
		return -1;

	hc_pwm_config(priv);

	pwm->priv = (void *)priv;
	priv->lock = xSemaphoreCreateMutex();

	ret = pwm_register(priv->path, pwm);
	if (ret < 0)
		pwmerr("ERROR: pwm@%d register failed: %d\n", id, ret);

	return ret;
}

static int hc_pwm_init(void)
{
	int rc = 0;

	rc |= hc_pwm_probe("/hcrtos/complementary_pwm@0", 0);
	rc |= hc_pwm_probe("/hcrtos/complementary_pwm@1", 1);

	return rc;
}

module_driver(pwm, hc_pwm_init, NULL, 0);
