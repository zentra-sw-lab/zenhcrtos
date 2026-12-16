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
#include <unistd.h>

#include "1700_pwm_reg.h"
#include "1700_pwm_reg_struct.h"

#define PWM_DETECT_IRQ 1
#define PWM_DETECT_RS_FLL 0
#define PWM_DETECT_RS_FLL_NUM 1
#define PWM_DETECT_RS_FLL_FILTERING 1

struct hc_pwm_priv {
	const struct	pwm_ops_s *ops;
	int		detect_ch;
	const char 	*path;
	pwm_reg_t	*base;
	int		polarity;
	uint16_t 	pwm_clk_div;
	bool		input_detect_mode;
	uint8_t		pwm_value_r;
	uint8_t		pwm_glitch_v;
	uint32_t	detect_rs_edge_num;
	uint32_t	detect_fll_edge_num;
	int		g_id;
	SemaphoreHandle_t lock;
};

static int hc_pwm_setup(struct pwm_lowerhalf_s *dev)
{
	return 0;
}

static int hc_pwm_start(struct pwm_lowerhalf_s *dev,
			const struct pwm_info_s *info)
{
	return 0;
}

static int hc_pwm_stop(struct pwm_lowerhalf_s *dev)
{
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

#if PWM_DETECT_IRQ
static void detect_pwm_isr(uint32_t parameter)
{
	struct hc_pwm_priv *priv = (struct hc_pwm_priv *)parameter;

	pwm_reg_t *reg = (pwm_reg_t *)priv->base;

	if (reg->pwm_rs_edge_det_int_status.val & (1 << priv->g_id)) {
		reg->pwm_rs_edge_det_int_status.val |= (1 << priv->g_id);
		reg->pwm_measure.pwm_rs_edge_det_clr |= (1 << priv->g_id);
		log_i("%s:%d PWM rise detect%d rise %ld\n", __func__, __LINE__, priv->g_id,
		       reg->input_rs_det_counter[priv->g_id].val);
	}
	if (reg->pwm_fll_edge_det_int_status.val & (1 << priv->g_id)) {
		reg->pwm_fll_edge_det_int_status.val |= (1 << priv->g_id);
		reg->pwm_measure.pwm_fll_edge_det_clr |= (1 << priv->g_id);
		log_i("%s:%d PWM fall detect%d detect fall %ld\n", __func__, __LINE__, priv->g_id,
		       reg->input_fll_det_counter[priv->g_id].val);
	}

	if (reg->pwm_rs_edge_rch_int_status.val & (1 << priv->g_id)) {
		reg->pwm_rs_edge_rch_int_status.val |= (1 << priv->g_id);
		log_i("%s:%d PWM rise detect%d detect rise %ld\n", __func__, __LINE__, priv->g_id,
		       reg->input_rs_det_counter[priv->g_id].val);
		reg->rs_fll_cnter_clr.pwm_rs_cnter_clr |= (1 << priv->g_id);
	}

	if (reg->pwm_fll_edge_rch_int_status.val & (1 << priv->g_id)) {
		reg->pwm_fll_edge_rch_int_status.val |= (1 << priv->g_id);
		log_i("%s:%d PWM fall detect%d detect fall %ld\n", __func__, __LINE__, priv->g_id,
		       reg->input_fll_det_counter[priv->g_id].val);
		reg->rs_fll_cnter_clr.pwm_fll_cnter_clr |= (1 << priv->g_id);
	}

	log_i("%s:%d\n", __func__, __LINE__);

}
#endif

static int hc_pwminitialize(const char *node, struct hc_pwm_priv *priv)
{
	priv->ops = &hc_pwm_ops;
	priv->base = (pwm_reg_t *)&PWMCTRL;
	priv->polarity = 0;

	/* Public initialization section */
	pwm_reg_t *reg = (pwm_reg_t *)priv->base;

	reg->pwm_mode1.pwm_clk_en |= 1 << priv->detect_ch;
	reg->pwm_con.pwm_en = 1;

	reg->pwm_en[priv->detect_ch].pwm_en = 1;
	reg->pwm_inout_sel.val |= (0x1 << priv->detect_ch);

	if (priv->g_id == 0)
		reg->pwm_con.pwm_in0_sel = priv->detect_ch + 1;
	else
		reg->pwm_con.pwm_in1_sel = priv->detect_ch + 1;

#if PWM_DETECT_RS_FLL_FILTERING
	reg->pwm_input_suppress_glitch[priv->g_id].pwm_value_r =  priv->pwm_value_r ;
	reg->pwm_input_suppress_glitch[priv->g_id].pwm_glitch_v = priv->pwm_glitch_v;
#endif
	reg->pwm_input_suppress_glitch[priv->g_id].pwm_suppress_glitch_mode = 0x1;

#if PWM_DETECT_RS_FLL
	reg->rs_fll_detect_en.pwm_rs_edge_det_en |= (1 << priv->g_id);
	reg->rs_fll_detect_en.pwm_fll_edge_det_en |= (1 << priv->g_id);
	reg->pwm_rs_edge_det_int_en.pwm_rs_edge_det_int_en |= (1 << priv->g_id);
	reg->pwm_fll_edge_det_int_en.pwm_fll_edge_det_int_en |= (1 << priv->g_id);
#endif

#if PWM_DETECT_RS_FLL_NUM
	reg->rs_fll_detect_en.pwm_rs_cnter_en |= (1 << priv->g_id);
	reg->rs_fll_detect_en.pwm_fll_cnter_en |= (1 << priv->g_id);

	reg->pwm_rs_edge_rch_int_en.pwm_rs_edge_rch_int_en |= (1 << priv->g_id);
	reg->pwm_fll_edge_rch_int_en.pwm_fll_edge_rch_int_en |= (1 << priv->g_id);
#endif

	reg->rs_fll_cnter_clr.val = 0xFFFFFFFF;

#if PWM_DETECT_IRQ
	reg->pwm_rs_edge_rch_int_status.val = 0xFF;	//clr irq status
	reg->pwm_fll_edge_rch_int_status.val = 0xFF;	//clr irq status

	reg->pwm_rs_int_threshold[priv->g_id].rs_edge_num = priv->detect_rs_edge_num;
	reg->pwm_fll_int_threshold[priv->g_id].fll_edge_num = priv->detect_fll_edge_num;

	xPortInterruptInstallISR((int32_t)&PWM_INTR, detect_pwm_isr, (uint32_t)priv);
#endif

	reg->pwm_mode1.input_det_en |= (1 << priv->detect_ch);


}

static const struct file_operations input_detect_fops = {
	.open 	= 	dummy_open,
	.close 	= 	dummy_close,
	.read 	= 	dummy_read,
	.write 	= 	dummy_write,
	.poll 	= 	NULL,
	.ioctl 	= 	NULL
};

static int hc_pwm_probe(const char *node, int g_id)
{
	int np;
	int ret = 0;

	struct pinmux_setting *active_state;
	struct pwm_lowerhalf_s *pwm;
	struct hc_pwm_priv *priv;

	pwm = (struct pwm_lowerhalf_s *)malloc(sizeof(struct pwm_lowerhalf_s));

	priv = (struct hc_pwm_priv *)malloc(sizeof(struct hc_pwm_priv));
	if (!priv || !pwm) {
		pwmerr("ERROR: init %s fail\n", node);
		return -1;
	}
	memset(priv, 0, sizeof(struct hc_pwm_priv));

	np = fdt_node_probe_by_path(node);
	if (np < 0)
		return 0;

	if (fdt_get_property_string_index(np, "devpath", 0, &priv->path)) {
		pwmerr("ERROR: init fail\n");
		return -1;
	}

	fdt_get_property_u_32_index(np, "detect_ch", 0, &priv->detect_ch);

	active_state = fdt_get_property_pinmux(np, "active");
	if (active_state) {
		pinmux_select_setting(active_state);
		free(active_state);
	}

	priv->pwm_value_r = 0x03;
	priv->pwm_glitch_v = 0x04;
	priv->detect_rs_edge_num = 0x0F;
	priv->detect_fll_edge_num = 0x0F;

	fdt_get_property_u_32_index(np, "pwm_value_r", 0,(u32*)&priv->pwm_value_r);
	fdt_get_property_u_32_index(np, "pwm_glitch_v", 0, (u32*)&priv->pwm_glitch_v);

	fdt_get_property_u_32_index(np, "detect_rs_edge_num", 0, (u32*)&priv->detect_rs_edge_num);
	fdt_get_property_u_32_index(np, "detect_fll_edge_num", 0, (u32*)&priv->detect_fll_edge_num);

	pwm->priv = (void *)priv;

	priv->g_id  = g_id;
	ret = hc_pwminitialize(node, priv);
	if (ret == -ENODEV)
		return 0;

	register_driver(priv->path, &input_detect_fops, 0666, priv);
}

static int hc_pwm_init(void)
{
	int rc = 0;

	rc |= hc_pwm_probe("/hcrtos/rise_fall_input_detect@0", 0);
	rc |= hc_pwm_probe("/hcrtos/rise_fall_input_detect@1", 1);

	return rc;
}

module_driver(pwm, hc_pwm_init, NULL, 0);
