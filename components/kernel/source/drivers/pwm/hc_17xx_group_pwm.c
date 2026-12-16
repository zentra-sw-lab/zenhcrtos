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

typedef struct {
	int		group_ch;
	int		polarity;
} hc_17xx_group_info;

struct hc_pwm_priv {
	const struct	pwm_ops_s *ops;
	int		id;
	const char 	*path;
	pwm_reg_t	*base;
	int		group_ch_member;
	hc_17xx_group_info *group;
	SemaphoreHandle_t lock;
};

static int pwm_out_frq(struct hc_pwm_priv *priv, const struct pwm_info_s *info)
{
	pwm_reg_t *reg = (pwm_reg_t *)priv->base;
	uint32_t frq = (1000 * 1000 * 1000) / info->period_ns;
	uint32_t duty = info->duty_ns * 100 / info->period_ns;
	uint32_t clk_source = 0;

	reg->pwm_group_en.pwm_grp_clk_sel = priv->group[0].group_ch;
	reg->pwm_mode1.pwm_clk_en |= 1 << priv->group[0].group_ch;

	if (frq > (PWM_27M_CLK / 2)) {
		reg->pwm_clk_sel.val |= (1 << priv->group[0].group_ch);
		reg->pwm_mode1.pwm_clk_en &= ~(1 << priv->group[0].group_ch);
		clk_source = PWM_108M_CLK;
	} else {
		reg->pwm_clk_sel.val &= ~(1 << priv->group[0].group_ch);
		reg->pwm_mode1.pwm_clk_en |= (1 << priv->group[0].group_ch);
		clk_source = PWM_27M_CLK;
	}

	if ((clk_source / frq) < 2)
		reg->pwm_group_set.pwm_grp_cyc = 2;
	else if ((clk_source / frq) > 0xFFFF)
		reg->pwm_group_set.pwm_grp_cyc = 0xFFFF;
	else
		reg->pwm_group_set.pwm_grp_cyc = clk_source / frq;

	if (reg->pwm_group_set.pwm_grp_cyc == 2)
		reg->pwm_cp_h_lvl_w[priv->group[0].group_ch].pwm_cp_h_lvl_w = 1;
	else
		reg->pwm_group_set.pwm_grp_h_lvl_w = reg->pwm_group_set.pwm_grp_cyc * duty / 100;

	return 0;
}

static int hc_pwm_setup(struct pwm_lowerhalf_s *dev)
{
	return 0;
}

static int hc_pwm_start(struct pwm_lowerhalf_s *dev, const struct pwm_info_s *info)
{
	int i = 0;
	struct hc_pwm_priv *priv = (struct hc_pwm_priv *)dev;
	pwm_reg_t *reg = (pwm_reg_t *)priv->base;

	xSemaphoreTake(priv->lock, portMAX_DELAY);

	for (i = 0; i < priv->group_ch_member; i++) {
		reg->pwm_phase_offset[priv->group[i].group_ch].pwm_grp_phs_ofst = info->pwm_grp_phs_ofst[i];

		reg->pwm_group_en.val |= ((priv->group[i].group_ch + 1) << (16 + i * 4));
		reg->pwm_en[priv->group[i].group_ch].pwm_en = 1;

		reg->pwm_mode0.group_pair_en |= 1 << priv->group[i].group_ch;
		reg->pwm_en[priv->group[i].group_ch].pwm_pol = priv->group[i].polarity;

		reg->pwm_en[priv->group[i].group_ch].pwm_en = 1;
	}

	pwm_out_frq(priv, info);

	reg->pwm_group_en.pwm_grp_en = 1;

	xSemaphoreGive(priv->lock);

	return 0;
}

static int hc_pwm_stop(struct pwm_lowerhalf_s *dev)
{
	struct hc_pwm_priv *priv = (struct hc_pwm_priv *)dev;
	pwm_reg_t *reg = (pwm_reg_t *)priv->base;

	xSemaphoreTake(priv->lock, portMAX_DELAY);

	reg->pwm_group_en.pwm_grp_en = 0;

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

	fdt_get_property_u_32_index(np, "group_ch_member", 0, &priv->group_ch_member);
	if (priv->group_ch_member > 8 || priv->group_ch_member <= 0)
		return -1;

	priv->group = (hc_17xx_group_info *)malloc(sizeof(hc_17xx_group_info) * priv->group_ch_member);
	fdt_get_property_u_32_array(np, "group_ch", (u32 *)priv->group, priv->group_ch_member * 2);
	if (!priv->group)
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
		return -1;

	pwm->priv = (void *)priv;
	priv->lock = xSemaphoreCreateMutex();

	ret = pwm_register(priv->path, pwm);
	if (ret < 0)
		pwmerr("ERROR: /dev/group_pwm register failed: %d\n", ret);

	return ret;
}

static int hc_pwm_init(void)
{
	int rc = 0;

	rc |= hc_pwm_probe("/hcrtos/group_pwm", 0);

	return rc;
}

module_driver(pwm, hc_pwm_init, NULL, 0);
