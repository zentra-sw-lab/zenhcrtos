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

#include <kernel/lib/console.h>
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
	int		polarity;
	SemaphoreHandle_t lock;
};

static int pwm_out_frq(struct hc_pwm_priv *priv, int id, const struct pwm_info_s *info)
{
	uint32_t pwm_clksel = 1;
	uint32_t duty, frq;
	pwm_reg_t *reg = (pwm_reg_t *)priv->base;
	priv->polarity = info->polarity;

	duty = info->duty_ns * 100 / info->period_ns;
	frq = (1000 * 1000 * 1000) / info->period_ns;

	if (frq > (PWM_27M_CLK / 2)) {
		reg->pwm_clk_sel.val |= (1 << id); //enable 108Mhz
		reg->pwm_frquency[id].pwm_cyc = PWM_108M_CLK / frq;
	} else {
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

	reg->pwm_en[id].pwm_pol = priv->polarity;
	reg->pwm_en[id].pwm_en = 1;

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

	xSemaphoreTake(priv->lock, portMAX_DELAY);
	ret = pwm_out_frq(priv, priv->id, info);
	xSemaphoreGive(priv->lock);

	return ret;
}

static int hc_pwm_stop(struct pwm_lowerhalf_s *dev)
{
	struct hc_pwm_priv *priv = (struct hc_pwm_priv *)dev;
	pwm_reg_t *reg = (pwm_reg_t *)priv->base;

	xSemaphoreTake(priv->lock, portMAX_DELAY);
	reg->pwm_en[priv->id].pwm_en = 0;
	xSemaphoreGive(priv->lock);

	return 0;
}

static int hc_pwm_ioctl(struct pwm_lowerhalf_s *dev, int cmd, unsigned long arg)
{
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

	reg->pwm_mode[priv->id].pwm_out_mode = F_1700_PWM_OUT_MODE_CONTINUOUS_MODE;
	reg->pwm_en[priv->id].pwm_pol = priv->polarity;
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
	priv->polarity = 0;

	if (fdt_get_property_string_index(np, "devpath", 0, &priv->path)) {
		pwmerr("ERROR: init fail\n");
		return -1;
	}

	active_state = fdt_get_property_pinmux(np, "active");
	if (active_state) {
		pinmux_select_setting(active_state);
		free(active_state);
	}

	fdt_get_property_u_32_index(np, "polarity", 0, &priv->polarity);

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
	if (ret == -ENODEV)
		return 0;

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

	rc |= hc_pwm_probe("/hcrtos/pwm@0", 0);
	rc |= hc_pwm_probe("/hcrtos/pwm@1", 1);
	rc |= hc_pwm_probe("/hcrtos/pwm@2", 2);
	rc |= hc_pwm_probe("/hcrtos/pwm@3", 3);
	rc |= hc_pwm_probe("/hcrtos/pwm@4", 4);
	rc |= hc_pwm_probe("/hcrtos/pwm@5", 5);
	rc |= hc_pwm_probe("/hcrtos/pwm@6", 6);
	rc |= hc_pwm_probe("/hcrtos/pwm@7", 7);

	return rc;
}

module_driver(pwm, hc_pwm_init, NULL, 0);
