#include <stdio.h>
#include <stdint.h>
#include <sys/ioctl.h>
#include <kernel/module.h>
#include <sys/unistd.h>
#include <errno.h>
#include <nuttx/fs/fs.h>
#include <kernel/io.h>
#include <kernel/ld.h>
#include <linux/slab.h>
#include <linux/io.h>
#include <linux/uaccess.h>
#include <hcuapi/tsensor.h>
#include <kernel/drivers/hc_clk_gate.h>
#include "hc_17xx_saradc_reg.h"
#include <kernel/delay.h>

#define TSENSOR_DEVICE_PATH     "/dev/tsensor"

#define TSENSOR_CTRL_BASE       0xb8800000
#define TSENSOR_CTRL_OFF        0x0450
#define TSENSOR_DATA_BASE       0xb8820000
#define TSENSOR_DATA_OFF        0x0018

#define TSENSOR_EN_BIT29        BIT(29)
#define TSENSOR_EN_BIT30        BIT(30)
#define TSENSOR_EN_BIT14        BIT(14)
#define TSENSOR_EN_BIT15        BIT(15)
#define TSENSOR_EN_BIT16        BIT(16)

#define TSENSOR_IP_SEL_SHIFT    21
#define TSENSOR_IP_SEL_MASK     (0x7 << TSENSOR_IP_SEL_SHIFT)

struct tsensor_priv {
	unsigned long ctrl_reg;
	unsigned long data_reg;
	int refs;
	uint8_t initialized;
	uint8_t adc_initialized;
};

static void tsensor_adc6_init(void)
{
	sar_module_t *reg = (sar_module_t *)&ADCCTRL;
	const int ch_id = 6;
	unsigned long sysio0_cfg_reg = (unsigned long)&SYSIO0 + 0x9c;
	uint32_t tmp;

	tmp = readl((uint32_t *)sysio0_cfg_reg);
	tmp &= 0xFFFF0000;
	tmp |= 0x00000006;
	writel(tmp, (uint32_t *)sysio0_cfg_reg);

	reg->sdcr1.bits.touch_panel_mode_sel = 0x00;
	reg->cetr0[ch_id].bits.ch_counter_end_thre = 0x09;
	reg->acr0[ch_id].bits.ch_ave_counter = 0x1e;
	reg->wcvr[ch_id].bits.cmp_default_value_ch = 0x3ff;
	reg->ctr[ch_id].bits.ch_counter_thre = 0x20;
	reg->sdcr1.val |= 0x01 << (16 + ch_id);

	reg->sier.bits.out_wait_end_int_en = 0x01;
	reg->sdcr.val &= 0x0fffffff;
	reg->sdcr.bits.average_sel = 0x00;
	reg->wdvr[ch_id].bits.default_value_ch = 0;

	reg->swar0[ch_id].bits.wait_ch_ave_counter = 0x29;
	reg->swcr1[ch_id].bits.wait_ch_counter_threshold = 0x2a;

	reg->sar_ctrlr.val = 0x00;
	reg->acr.bits.pwd = 0x00;
	reg->ser.bits.sar_en = 0x01;
}

static void tsensor_hw_init(struct tsensor_priv *priv)
{
	if (priv->initialized)
		return;

	hc_clk_enable(SAR_ADC_CLK);

	if (!priv->adc_initialized) {
		tsensor_adc6_init();
		priv->adc_initialized = 1;
	}

	REG32_SET_BIT(priv->ctrl_reg, TSENSOR_EN_BIT29);
	REG32_SET_BIT(priv->ctrl_reg, TSENSOR_EN_BIT30);
	REG32_SET_BIT(priv->ctrl_reg, TSENSOR_EN_BIT14);
	REG32_SET_BIT(priv->ctrl_reg, TSENSOR_EN_BIT15);
	REG32_SET_BIT(priv->ctrl_reg, TSENSOR_EN_BIT16);

	priv->initialized = 1;
}

static void tsensor_hw_deinit(struct tsensor_priv *priv)
{
	if (!priv->initialized)
		return;

	hc_clk_disable(SAR_ADC_CLK);
	priv->initialized = 0;
	priv->adc_initialized = 0;
}

static void tsensor_select_ip(struct tsensor_priv *priv, uint8_t ip_type)
{
	uint32_t val;

	val = (ip_type << TSENSOR_IP_SEL_SHIFT) & TSENSOR_IP_SEL_MASK;
	REG32_SET_BITS(priv->ctrl_reg, val, TSENSOR_IP_SEL_MASK);
}

static uint16_t tsensor_read_value(struct tsensor_priv *priv)
{
	return REG16_READ(priv->data_reg);
}

static int tsensor_open(struct file *filep)
{
	struct inode *inode;
	struct tsensor_priv *priv;

	inode = filep->f_inode;
	priv = inode->i_private;

	if (!priv)
		return -EINVAL;

	if (priv->refs == 0)
		tsensor_hw_init(priv);

	priv->refs++;

	return 0;
}

static int tsensor_close(struct file *filep)
{
	struct inode *inode = filep->f_inode;
	struct tsensor_priv *priv = inode->i_private;

	if (!priv)
		return -EINVAL;

	if (priv->refs > 0)
		priv->refs--;

	if (priv->refs == 0)
		tsensor_hw_deinit(priv);

	return 0;
}

static ssize_t tsensor_read(struct file *filep, char *buffer, size_t buflen)
{
	return -ENOSYS;
}

static int tsensor_ioctl(struct file *filep, int cmd, unsigned long arg)
{
	struct inode *inode;
	struct tsensor_priv *priv;
	struct tsensor_value param;

	inode = filep->f_inode;
	priv = inode->i_private;

	if (!priv)
		return -EINVAL;

	if (!arg)
		return -EINVAL;

	switch (cmd) {
	case TSENSOR_GET_VALUE:
		if (copy_from_user(&param, (void *)arg, sizeof(param)))
			return -EFAULT;

		if (param.ip_type >= TSENSOR_IP_MAX)
			return -EINVAL;

		tsensor_select_ip(priv, param.ip_type);
		msleep(10);
		param.value = tsensor_read_value(priv);

		if (copy_to_user((void *)arg, &param, sizeof(param)))
			return -EFAULT;

		return 0;
	default:
		return -ENOTTY;
	}
}

static const struct file_operations tsensor_fops = {
	.open  = tsensor_open,
	.close = tsensor_close,
	.read  = tsensor_read,
	.write = NULL,
	.seek  = NULL,
	.ioctl = tsensor_ioctl,
};

static struct tsensor_priv *g_tsensor_priv = NULL;

static int hc_tsensor_init(void)
{
	struct tsensor_priv *priv;
	int ret;

	priv = kzalloc(sizeof(struct tsensor_priv), GFP_KERNEL);
	if (!priv) {
		printf("tsensor: failed to allocate memory\n");
		return -ENOMEM;
	}

	priv->ctrl_reg = TSENSOR_CTRL_BASE + TSENSOR_CTRL_OFF;
	priv->data_reg = TSENSOR_DATA_BASE + TSENSOR_DATA_OFF;
	priv->refs = 0;
	priv->initialized = 0;
	priv->adc_initialized = 0;

	ret = register_driver(TSENSOR_DEVICE_PATH, &tsensor_fops, 0777, priv);
	if (ret < 0) {
		printf("tsensor: failed to register device, ret=%d\n", ret);
		kfree(priv);
		return ret;
	}

	g_tsensor_priv = priv;

	printf("tsensor: driver initialized, device node: %s\n", TSENSOR_DEVICE_PATH);

	return 0;
}

static int hc_tsensor_exit(void)
{
	unregister_driver(TSENSOR_DEVICE_PATH);

	if (g_tsensor_priv) {
		tsensor_hw_deinit(g_tsensor_priv);
		kfree(g_tsensor_priv);
		g_tsensor_priv = NULL;
	}

	printf("tsensor: driver unloaded\n");
	return 0;
}

module_driver(tsensor, hc_tsensor_init, hc_tsensor_exit, 1)
