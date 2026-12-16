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
#include <hcuapi/gpio.h>

#include "1700_pwm_reg.h"
#include "1700_pwm_reg_struct.h"

#define PULSE_NUM_IRQ	0

struct hc_pwm_priv {
	const struct	pwm_ops_s *ops;
	int		id;
	const char 	*path;
	pwm_reg_t	*base;
	int		polarity;
	uint16_t 	pwm_clk_div;
};

static int hc_pwm_setup(struct pwm_lowerhalf_s *dev)
{
	return 0;
}

static void pwm_isr(uint32_t parameter)
{
	struct hc_pwm_priv *priv = (struct hc_pwm_priv *)parameter;

	pwm_reg_t *reg = (pwm_reg_t *)priv->base;

	uint32_t tmp = reg->pwm_pul_counter[priv->id].pwm_pul_cnter;

	printf("%s:%d id = %d ,tmp = %ld\n", __func__, __LINE__, priv->id, tmp);

	if (reg->pwm_pul_cnter_fsh_int_status.pwm_pul_cnter_fsh_int_status & (1 << priv->id)) {
		reg->pwm_pul_cnter_fsh_int_status.pwm_pul_cnter_fsh_int_status |= (1 << priv->id);
		printf("%s:%d id = %d\n", __func__, __LINE__, priv->id);
	}
}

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

	if (info->cnt_num >= 0xFFFF)
		reg->pwm_pul_num[priv->id].pwm_pul_num = 0xFFFF;
	else
		reg->pwm_pul_num[priv->id].pwm_pul_num = info->cnt_num;

	reg->pwm_en[priv->id].pwm_en = 1;
	reg->pwm_mode[priv->id].pwm_pul_mode_str = 0x1;

	return 0;
}

static int hc_pwm_start(struct pwm_lowerhalf_s *dev, const struct pwm_info_s *info)
{
	int ret = 0;
	struct hc_pwm_priv *priv = (struct hc_pwm_priv *)dev;

	ret = pwm_out_frq(priv, priv->id, info);

	return ret;
}

static int hc_pwm_stop(struct pwm_lowerhalf_s *dev)
{
	struct hc_pwm_priv *priv = (struct hc_pwm_priv *)dev;
	pwm_reg_t *reg = (pwm_reg_t *)priv->base;

	reg->pwm_pul_num[priv->id].pwm_pul_num = 0;
	reg->pwm_en[priv->id].pwm_en = 0;
	reg->pwm_mode[priv->id].pwm_pul_mode_str = 0x0;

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

static void hc_pwm_config(struct hc_pwm_priv *priv, int id)
{
	priv->id = id;
	pwm_reg_t *reg = (pwm_reg_t *)priv->base;

#if PULSE_NUM_IRQ
	reg->pwm_pul_cnter_fsh_int_status.val = 0xFF;
	xPortInterruptInstallISR((int32_t)&PWM_INTR, pwm_isr, (uint32_t)priv);
	reg->pwm_pul_fsh_int_thr[id].pul_fsh_int_thr = 1;
	reg->pwm_pul_cnter_fsh_int_en.pwm_pul_cnter_fsh_int_en |= (1 << priv->id);
#endif

	reg->pwm_mode[id].pwm_out_mode = F_1700_PWM_OUT_MODE_PULSE_MODE;
	reg->pwm_en[id].pwm_pol = priv->polarity;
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

	hc_pwm_config(priv, id);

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
	ret = pwm_register(priv->path, pwm);
	if (ret < 0)
		pwmerr("ERROR: pwm@%d register failed: %d\n", id, ret);

	return ret;
}

static int hc_pwm_init(void)
{
	int rc = 0;

	rc |= hc_pwm_probe("/hcrtos/pulse_pwm@0", 0);
	rc |= hc_pwm_probe("/hcrtos/pulse_pwm@1", 1);
	rc |= hc_pwm_probe("/hcrtos/pulse_pwm@2", 2);
	rc |= hc_pwm_probe("/hcrtos/pulse_pwm@3", 3);
	rc |= hc_pwm_probe("/hcrtos/pulse_pwm@4", 4);
	rc |= hc_pwm_probe("/hcrtos/pulse_pwm@5", 5);
	rc |= hc_pwm_probe("/hcrtos/pulse_pwm@6", 6);
	rc |= hc_pwm_probe("/hcrtos/pulse_pwm@7", 7);

	return rc;
}

module_driver(pwm, hc_pwm_init, NULL, 0);
