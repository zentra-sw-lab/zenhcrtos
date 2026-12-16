#include <kernel/module.h>
#include <sys/unistd.h>
#include <errno.h>
#include <kernel/lib/fdt_api.h>
#include <kernel/ld.h>
#include <kernel/drivers/input.h>
#include <hcuapi/input-event-codes.h>
#include <hcuapi/input.h>
#include <hcuapi/efuse.h>
#include <linux/jiffies.h>
#include "hc_17xx_saradc_reg.h"
#include "hc_17xx_key_adc.h"
#include <sys/types.h>
#include <sys/stat.h>
#include <sys/ioctl.h>
#include <fcntl.h>
#include <stdio.h>
#include <nuttx/fs/fs.h>
#include <linux/slab.h>
#include <hcuapi/sysdata.h>
#include <hcuapi/persistentmem.h>
#include "hc_adc_get_calibration.h"

extern uint32_t global_sampl_times;

#define QUERY_ADC_ADJUST_WAY_NONE               0
#define QUERY_ADC_ADJUST_WAY_EFUSE              1
#define QUERY_ADC_ADJUST_WAY_FLASH              2
#define QUERY_ADC_ADJUST_WAY_CHANNEL            3

#define QUERY_ADC_MAX_VOLTAGE			3000

struct adc_priv_17xx
{
	int 			ch_id;
	struct 			device *dev;
	void 			__iomem *base;
	int			adjust_channel; /* -1 : invalid, other : valid */
	uint16_t		adjust_way;  /* adjust way : channel > flash > efuse > none */
	uint16_t		adjust_value;
	uint16_t		sample_value;
	int 			dts_refer_value;
};

static void hc_key_adc_adjust_init(struct adc_priv_17xx *priv);

static int queryadc_open(struct file *filep)
{
	return 0;
}

static int queryadc_close(struct file *filep)
{
	return 0;
}

static ssize_t queryadc_read(struct file *filep, char *buffer, size_t buflen)
{
	struct inode *inode = filep->f_inode;
	struct adc_priv_17xx *priv = inode->i_private;
	sar_module_t *reg = (sar_module_t *)priv->base;
	uint8_t id = 0, adjust_id = 0;
	uint16_t sar_dout = 0;

	if (!buffer || buflen < sizeof(uint16_t))
		return -EINVAL;

	id = priv->ch_id;
	adjust_id = priv->adjust_channel;

	if (priv->adjust_value == 0)
		hc_key_adc_adjust_init(priv);

	if (priv->adjust_way == QUERY_ADC_ADJUST_WAY_NONE)
		return -1;

	if (priv->adjust_way == QUERY_ADC_ADJUST_WAY_CHANNEL)
		priv->adjust_value = reg->wmor0[adjust_id].bits.ch_stats_data_d2;

	if (priv->adjust_way != QUERY_ADC_ADJUST_WAY_NONE) {
		if ((reg->wmor0[id].bits.ch_stats_data_d2 * priv->sample_value / priv->adjust_value) > 0x3ff )
			sar_dout = 0x3ff;
		else
			sar_dout =
				reg->wmor0[priv->ch_id].bits.ch_stats_data_d2 * priv->sample_value / priv->adjust_value;
	}
	/*	else
		sar_dout = reg->wmor0[id].bits.ch_stats_data_d2;
	*/

	*(uint16_t *)buffer = sar_dout;

	return buflen;

}

static const struct file_operations query_fops = {
	.open  = queryadc_open, /* open */
	.close = queryadc_close, /* close */
	.read  = queryadc_read, /* read */
};

static void hc_key_adc_init(struct adc_priv_17xx *priv, int ch_id)
{
	sar_module_t *reg = (sar_module_t *)priv->base;

	uint32_t tmp = readl((uint32_t *)(&SYSIO0 + 0x9c));
	tmp &= 0xFFFF0000;
	tmp |= 0x00000006;
	writel(tmp, (uint32_t *)((uint32_t)&SYSIO0 + 0x9c));

	reg->sdcr1.bits.touch_panel_mode_sel	                = 0x00;
	reg->cetr0[priv->ch_id].bits.ch_counter_end_thre	= 0x09;
	reg->acr0[priv->ch_id].bits.ch_ave_counter		= 0x1e;
	reg->wcvr[priv->ch_id].bits.cmp_default_value_ch	= 0x3ff;
	reg->ctr[priv->ch_id].bits.ch_counter_thre		= 0x20;
	reg->sdcr1.val			                        |= 0x01 << (16 + priv->ch_id);

	reg->sier.bits.out_wait_end_int_en	                = 0x01;
	reg->sdcr.val			                        &= 0x0fffffff;
	reg->sdcr.bits.average_sel		                = 0x00;
	reg->wdvr[priv->ch_id].bits.default_value_ch		= 0;

	reg->swar0[priv->ch_id].bits.wait_ch_ave_counter        = 0x29;
	reg->swcr1[priv->ch_id].bits.wait_ch_counter_threshold  = 0x2a;

	reg->sar_ctrlr.val		                        = 0x00;
	reg->acr.bits.pwd		                        = 0x00;
	reg->ser.bits.sar_en                                    = 0x01;

	return;
}

static void hc_key_adc_adjust_init(struct adc_priv_17xx *priv)
{
	/* channel adjust */
	if (priv->adjust_way == QUERY_ADC_ADJUST_WAY_CHANNEL) {
		return;
	}

	/* flash adjust */
#ifdef CONFIG_KEY_ADC_SAVE_CALIBRATION_TO_OTP
	if (!__flash_otp_read_adc_calibration(&priv->adjust_value)) {
		priv->adjust_way = QUERY_ADC_ADJUST_WAY_FLASH;
		return;
	}
#endif

	if (!__sysdata_read_17xx_adc_calibration(&priv->adjust_value)) {
		priv->adjust_way = QUERY_ADC_ADJUST_WAY_FLASH;
		return;
	}

	/* efuse adjust */
	if (!__efuse_read_17xx_adc_calibration(&priv->adjust_value)) {
		priv->adjust_way = QUERY_ADC_ADJUST_WAY_EFUSE;
		return;
	}
	/* no adjust way */
	priv->adjust_way = QUERY_ADC_ADJUST_WAY_NONE;

}

static int hc_17xx_queryadc_probe(char *node, int id)
{
	int np;
	int ret = -EINVAL;
	const char * path;
	const char *status;
	struct adc_priv_17xx *priv;

	np = fdt_get_node_offset_by_path(node);
	if (np < 0) {
		return 0;
	}

	if (!fdt_get_property_string_index(np, "status", 0, &status) &&
	    !strcmp(status, "disabled"))
		return 0;

	if (fdt_get_property_string_index(np, "devpath", 0, &path)) {
		return -ENOENT;
	}

	priv = kzalloc(sizeof(struct adc_priv_17xx), GFP_KERNEL);
	if (!priv)
		return -ENOMEM;

	priv->base = (void *)&ADCCTRL;
	priv->ch_id = id;

	priv->adjust_channel = -1;
	fdt_get_property_u_32_index(np, "adjust_channel", 0, &priv->adjust_channel);
	if (priv->adjust_channel != -1) {
		hc_key_adc_init(priv, priv->adjust_channel);
		priv->adjust_way = QUERY_ADC_ADJUST_WAY_CHANNEL;
	}

	ret = fdt_get_property_u_32_index(np, "adc_ref_voltage", 0, &priv->dts_refer_value);
	if (ret != 0) {
		printf("%s:%d can't get property adc_ref_voltage, use default\n", __func__, __LINE__);
		priv->sample_value = 3000 * 0x3FF / QUERY_ADC_MAX_VOLTAGE;
	} else {
		if (priv->dts_refer_value > QUERY_ADC_MAX_VOLTAGE) {
			printf("refer_value to big , must small 3000mV\n");
			return -1;
		} else
			priv->sample_value = priv->dts_refer_value * 0x3FF / QUERY_ADC_MAX_VOLTAGE;
	}

	hc_key_adc_adjust_init(priv);
	hc_key_adc_init(priv, priv->ch_id);

	global_sampl_times -= 1;
	if (global_sampl_times < 4)
		global_sampl_times = 4;

	register_driver(path, &query_fops, 0666, priv);

	return 0;

err:
	kfree(priv);

	return ret;
}

static int hc_17xx_queryadc_init(void)
{
    int ret = 0;

    ret |= hc_17xx_queryadc_probe("/hcrtos/queryadc0", 0);
    ret |= hc_17xx_queryadc_probe("/hcrtos/queryadc1", 1);
    ret |= hc_17xx_queryadc_probe("/hcrtos/queryadc2", 2);
    ret |= hc_17xx_queryadc_probe("/hcrtos/queryadc3", 3);
    ret |= hc_17xx_queryadc_probe("/hcrtos/queryadc4", 4);
    ret |= hc_17xx_queryadc_probe("/hcrtos/queryadc5", 5);

    return ret;
}

module_driver(saradc, hc_17xx_queryadc_init, NULL, 0)
