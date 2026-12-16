#include <stdio.h>
#include <kernel/io.h>
#include <kernel/drivers/hc_clk_gate.h>
#include <kernel/drivers/hc_cpu_clk.h>
#include <hcuapi/sysdata.h>
#include "standby_priv.h"

#ifdef CONFIG_SOC_HC17XX

#if defined(CONFIG_KEY_ADC) || defined(CONFIG_POLL_ADC)
#include "../saradc/hc_adc_get_calibration.h"
extern int __sysdata_read_17xx_adc_calibration(uint16_t *val);
extern int __flash_otp_read_17xx_adc_calibration(uint16_t *val);
#endif

#define DEF_ADC_VAL 3000

/* HC17XX SARADC 寄存器物理地址 (ADCCTRL = 0xb8820000) */
#define HC17XX_SAR_BASE      0xb8820000
#define HC17XX_SAR_CMOR_BASE (HC17XX_SAR_BASE + 0x00d0)
#define HC17XX_SAR_CMOR(ch)  (HC17XX_SAR_CMOR_BASE + ((ch) * 4))

#define MHZ2MCTRL2(x) (((((x) * 10) - 27) / 27) | 0x8000)
#define HC17XX_HCPU_STANDBY_CLK_IDX_24M 5
#define HC17XX_HCPU_STANDBY_CLK_IDX_0M  6
#define HC17XX_MCPU_STANDBY_CLK_IDX_24M 6

#if defined(CONFIG_BOOT_HCLINUX_DUALCORE) || \
	defined(CONFIG_BOOT_HCLINUX_SINGLECORE) || \
	defined(CONFIG_BOOT_HCRTOS_OR_HCLINUX_DUALCORE) || \
	defined(CONFIG_BOOT_HCLINUX_DUALCORE_OR_HCRTOS) || \
	defined(CONFIG_BOOT_HCLINUX_DUALCORE_OR_HCLINUX_DUALCORE)
#define HC17XX_HCPU_STANDBY_CLK_IDX HC17XX_HCPU_STANDBY_CLK_IDX_24M
#elif defined(CONFIG_BOOT_HCRTOS) || defined(CONFIG_BOOT_HCRTOS_DUALCORE) || \
	defined(CONFIG_BOOT_HCRTOS_OR_HCRTOS)
#define HC17XX_HCPU_STANDBY_CLK_IDX HC17XX_HCPU_STANDBY_CLK_IDX_0M
#else
#define HC17XX_HCPU_STANDBY_CLK_IDX HC17XX_HCPU_STANDBY_CLK_IDX_24M
#endif

/* ------------------------------------------------------------------ */
/* CPU 时钟                                                             */
/* ------------------------------------------------------------------ */

void standby_set_cpu_clock(void)
{
	hw_watchdog_reset(50000);
	/*
	 * Linux 场景下 standby 代码在 HCPU 执行，HCPU 不能切到 0MHz；
	 * 未明确配置纯 HCRTOS 时也按 Linux 场景保守处理。
	 */
	hcpu_clk_config(HC17XX_HCPU_STANDBY_CLK_IDX, 0);
	mcpu_clk_config(HC17XX_MCPU_STANDBY_CLK_IDX_24M, 0);
	hw_watchdog_disable();
}

void standby_recover_cpu_clock(void)
{
	/* HC17XX 无需恢复操作 */
}

void STANDBY_ATTR_TEXT standby_reset_cpu_clock(void)
{
	REG32_CLR_BIT(0xb8800490, 0x1 << 5);
	hw_watchdog_reset(50000);
	/* scpu clock will be reset in hcboot after reset */
	/* TODO: reset mcpu clock as per strapin (current: 594) */
	REG32_SET_FIELD2((uint32_t)&MSYSIO0 + 0x74, 8, 3, 0);
	REG32_SET_FIELD2((uint32_t)&MSYSIO0 + 0x74, 22, 1, 1);
	hw_watchdog_disable();
}

void standby_usb_suspend(void)
{
	/* 确保 USB 时钟已开启，再操作控制器寄存器进入 SUSPEND */
	hc_clk_enable(USB0_CLK);
	standby_clock_usb(0);

	hc_clk_enable(USB1_CLK);
	standby_clock_usb(1);
}

/* ------------------------------------------------------------------ */
/* ADC 校准值                                                           */
/* ------------------------------------------------------------------ */

#if defined(CONFIG_KEY_ADC) || defined(CONFIG_POLL_ADC)
static uint16_t hc_17xx_key_adc_adjust_init(void)
{
	uint16_t def_val = 0;

	/* 优先从 Flash/持久化存储读取校准值 */
	if (!__sysdata_read_17xx_adc_calibration(&def_val)) {
		printf("ADC calibration from flash: 0x%x\n", def_val);
		return def_val;
	}

#ifdef CONFIG_KEY_ADC_SAVE_CALIBRATION_TO_OTP
	/* 尝试从 OTP 读取校准值 */
	if (!__flash_otp_read_17xx_adc_calibration(&def_val)) {
		printf("ADC calibration from OTP: 0x%x\n", def_val);
		return def_val;
	}
#endif

	/* 使用默认值 (HC17XX 10位 ADC 最大值) */
	def_val = 0x03ff;
	return def_val;
}
#endif /* CONFIG_KEY_ADC || CONFIG_POLL_ADC */

/* ------------------------------------------------------------------ */
/* SAR ADC 初始化                                                       */
/* ------------------------------------------------------------------ */

#if defined(CONFIG_KEY_ADC) || defined(CONFIG_POLL_ADC)
int standby_saradc_init(void)
{
	standby_ctrl.saradc_def_val = hc_17xx_key_adc_adjust_init();

	printf("ADC KEY Default Val = 0x%x\n", standby_ctrl.saradc_def_val);

	return 0;
}

int standby_qureyadc_init(void)
{
	standby_ctrl.saradc_def_val = hc_17xx_key_adc_adjust_init();

	printf("Query ADC Default Val = 0x%x\n", standby_ctrl.saradc_def_val);

	return 0;
}
#else
int standby_saradc_init(void)
{
	return 0;
}

int standby_qureyadc_init(void)
{
	return 0;
}
#endif /* CONFIG_KEY_ADC || CONFIG_POLL_ADC */

/* ------------------------------------------------------------------ */
/* SAR ADC 中断处理                                                     */
/* ------------------------------------------------------------------ */

int STANDBY_ATTR_TEXT standby_saradc_interrupt(struct standby_ctrl *pctrl)
{
	int ret = 0;
	int ch = pctrl->saradc.channel;
	uint16_t val, min, max;

	/* 读取 ADC 原始值 (10位, CMOR 寄存器低 10 位) */
	val = REG16_READ(HC17XX_SAR_CMOR(ch)) & 0x3ff;

	min = (standby_ctrl.saradc_def_val * pctrl->saradc.min) / DEF_ADC_VAL;
	max = (standby_ctrl.saradc_def_val * pctrl->saradc.max) / DEF_ADC_VAL;
#ifdef CONFIG_OUT_HC_SCANCODE
	printf("ADC min:0x%x, max:0x%x, val:0x%x\n", min, max, val);
#endif

	if ((val >= min) && (val <= max))
		pctrl->saradc_detect_count++;
	else
		pctrl->saradc_detect_count = 0;

	if (pctrl->saradc_detect_count >= 3) {
#ifdef CONFIG_STANDBY_STR_MOD
		/* 等待按键释放 */
		do {
			val = REG16_READ(HC17XX_SAR_CMOR(ch)) & 0x3ff;
		} while ((val >= min) && (val <= max));
#endif
		ret = standby_exit();
	}

	return ret;
}

int STANDBY_ATTR_TEXT standby_queryadc_st_monitor(struct standby_ctrl *pctrl)
{
	int ret = 0;
	int ch = pctrl->queryadc.channel;
	uint16_t val, min, max;

	val = REG16_READ(HC17XX_SAR_CMOR(ch)) & 0x3ff;

	min = (standby_ctrl.saradc_def_val * pctrl->queryadc.min) / DEF_ADC_VAL;
	max = (standby_ctrl.saradc_def_val * pctrl->queryadc.max) / DEF_ADC_VAL;

	/* queryadc 逻辑相反：值在范围内时计数清零，范围外时计数增加 */
	if ((val >= min) && (val <= max))
		pctrl->queryadc_detect_count = 0;
	else
		pctrl->queryadc_detect_count++;

	if (pctrl->queryadc_detect_count >= 3)
		ret = standby_exit();

	return ret;
}

/* ------------------------------------------------------------------ */
/* HDMI RX PHY 低功耗                                                   */
/* ------------------------------------------------------------------ */

#define HDMI_RX_PHY_REG_BASE_ADDR (0xB8814000)

static void h1700_hdmi_rx_phy_hal_power_off(void)
{
	REG32_CLR_BIT(HDMI_RX_PHY_REG_BASE_ADDR + 0x30, BIT22);
	REG32_CLR_BIT(HDMI_RX_PHY_REG_BASE_ADDR + 0x30, BIT21);
	REG32_CLR_BIT(HDMI_RX_PHY_REG_BASE_ADDR + 0x30, BIT20);
	REG32_CLR_BIT(HDMI_RX_PHY_REG_BASE_ADDR + 0x30, BIT19);
	REG32_SET_BIT(HDMI_RX_PHY_REG_BASE_ADDR + 0x30, BIT23);
	REG32_CLR_BIT(HDMI_RX_PHY_REG_BASE_ADDR + 0x30, BIT18);
	REG32_CLR_BIT(HDMI_RX_PHY_REG_BASE_ADDR + 0x30, BIT17);
	REG32_CLR_BIT(HDMI_RX_PHY_REG_BASE_ADDR + 0x30, BIT16);
	REG32_SET_BIT(HDMI_RX_PHY_REG_BASE_ADDR + 0x30, BIT4);
	REG32_SET_BIT(HDMI_RX_PHY_REG_BASE_ADDR + 0x30, BIT3);
	REG32_CLR_BIT(HDMI_RX_PHY_REG_BASE_ADDR + 0x30, BIT2);
	REG32_CLR_BIT(HDMI_RX_PHY_REG_BASE_ADDR + 0x2C, BIT2);
	REG32_CLR_BIT(HDMI_RX_PHY_REG_BASE_ADDR + 0x2C, BIT1);
	REG32_SET_BIT(HDMI_RX_PHY_REG_BASE_ADDR + 0x10, BIT11);
	REG32_CLR_BIT(HDMI_RX_PHY_REG_BASE_ADDR + 0x10, BIT10);
	REG32_CLR_BIT(HDMI_RX_PHY_REG_BASE_ADDR + 0x10, BIT9);
	REG32_CLR_BIT(HDMI_RX_PHY_REG_BASE_ADDR + 0x10, BIT8);
	REG32_CLR_BIT(HDMI_RX_PHY_REG_BASE_ADDR + 0x10, BIT15);
	REG32_CLR_BIT(HDMI_RX_PHY_REG_BASE_ADDR + 0x10, BIT14);
	REG32_CLR_BIT(HDMI_RX_PHY_REG_BASE_ADDR + 0x10, BIT13);
	REG32_CLR_BIT(HDMI_RX_PHY_REG_BASE_ADDR + 0x10, BIT12);
	REG32_SET_BIT(HDMI_RX_PHY_REG_BASE_ADDR + 0x10, BIT23);
	REG32_CLR_BIT(HDMI_RX_PHY_REG_BASE_ADDR + 0x10, BIT16);
	REG32_CLR_BIT(HDMI_RX_PHY_REG_BASE_ADDR + 0x10, BIT18);
	REG32_SET_BIT(HDMI_RX_PHY_REG_BASE_ADDR + 0x10, BIT20);
	REG32_CLR_BIT(HDMI_RX_PHY_REG_BASE_ADDR + 0x10, BIT28);
	REG32_SET_BIT(HDMI_RX_PHY_REG_BASE_ADDR + 0x10, BIT27);
	REG32_SET_BIT(HDMI_RX_PHY_REG_BASE_ADDR + 0x14, BIT7);
	REG32_CLR_BIT(HDMI_RX_PHY_REG_BASE_ADDR + 0x14, BIT20);
	REG32_CLR_BIT(HDMI_RX_PHY_REG_BASE_ADDR + 0x14, BIT28);
	REG32_CLR_BIT(HDMI_RX_PHY_REG_BASE_ADDR + 0x18, BIT4);
	REG32_SET_BIT(HDMI_RX_PHY_REG_BASE_ADDR + 0x1C, BIT31);
	REG32_CLR_BIT(HDMI_RX_PHY_REG_BASE_ADDR + 0x1C, BIT24);
	REG32_SET_BIT(HDMI_RX_PHY_REG_BASE_ADDR + 0x00, BIT7);
	REG32_CLR_BIT(HDMI_RX_PHY_REG_BASE_ADDR + 0x20, BIT6);
	REG32_CLR_BIT(HDMI_RX_PHY_REG_BASE_ADDR + 0x20, BIT14);
	REG32_CLR_BIT(HDMI_RX_PHY_REG_BASE_ADDR + 0x20, BIT22);
	REG32_CLR_BIT(HDMI_RX_PHY_REG_BASE_ADDR + 0x20, BIT30);
	REG32_CLR_BIT(HDMI_RX_PHY_REG_BASE_ADDR + 0xF0, BIT7);
}

/* ------------------------------------------------------------------ */
/* 时钟门控                                                             */
/* ------------------------------------------------------------------ */

void standby_close_clocks(void)
{
	REG32_WRITE(0xb8800060, 0x0);
	REG32_WRITE(0xb8800064, 0x0);
	REG32_WRITE(0xb8800068, 0x0);

	/* CVBS */
	REG32_SET_BIT(0xb8800184, BIT21 | BIT20 | BIT19 | BIT18 | BIT17 | BIT16 | BIT9 | BIT8);

	/* HDRX */
	h1700_hdmi_rx_phy_hal_power_off();

	REG32_SET_FIELD2(0xb88000a0, 23, 3, 0x4);  /* LVDS PHY */
	REG32_SET_FIELD2(0xb8818e04, 29, 2, 0x0);  /* Efuse LDO */
	REG32_SET_FIELD2(0xb8800184, 24, 2, 0x0);  /* SDIO LDO */
	REG32_SET_FIELD2(0xb8800450, 29, 3, 0x0);  /* POR */

	REG32_SET_BIT(0xb8800470, BIT5);           /* APLL */
	REG32_SET_BIT(0xb8800490, BIT5);           /* DEPLL */

	REG32_SET_FIELD2(0xb88001c8, 14, 2, 0x0);  /* MCPU ADPLL */
	REG32_SET_FIELD2(0xb88001d8, 14, 2, 0x0);  /* HCPU ADPLL */
	REG32_SET_FIELD2(0xb88001e8, 14, 2, 0x0);  /* VE ADPLL */
	REG32_SET_FIELD2(0xb88001f8, 14, 2, 0x0);  /* DE ADPLL */
	REG32_SET_FIELD2(0xb88002f8, 14, 2, 0x0);  /* H264ENC ADPLL */
	REG32_SET_FIELD2(0xb88002e8, 14, 2, 0x0);  /* GE ADPLL */

	*((uint32_t *)0xb8800060) = 0x00007fde | 0x00007fff;
	if (standby_ctrl.saradc_enabled || standby_ctrl.queryadc_enabled)
		REG32_CLR_BIT(0xb8800060, BIT5);
	*((uint32_t *)0xb8800064) = 0x0001ff7f | 0x0001fffe;
	*((uint32_t *)0xb8800068) = 0x0007a070 | 0x0007a07f;
	*((uint32_t *)0xb8800080) = 0x7800bbf6;
	*((uint32_t *)0xb8800084) = 0xefdf41ef;
	*((uint32_t *)0xb8800088) = 0x0000007e;
}

/* ------------------------------------------------------------------ */
/* DDR 低功耗                                                           */
/* ------------------------------------------------------------------ */

void STANDBY_ATTR_TEXT standby_close_ddr(void)
{
	/* 关闭 DDR 控制器 */
	REG8_READ(0xb8801004);
	REG8_WRITE(0xb8801004, 0x00);
	REG32_CLR_BIT(0xb8801033, 0x1 << 5);

	/* DDR PHY 低功耗模式 */
	REG8_WRITE(0xb883e01b, 0x20);
	REG32_WRITE(0xb883e038, 0x3bc4011a);
	REG8_WRITE(0xb883e03c, 0x1c);
	REG16_WRITE(0xb883e042, 0xf110);

	/* 关闭 DDR DLL */
	REG32_CLR_BIT(0xb8801030, 0x1 << 30);

	/* DDR LDO */
	REG32_SET_BIT(0xb8800200, BIT5);

	/* DDR PHY reset */
	REG32_SET_BIT(0xb8800084, 0x1 << 4);

	if (standby_ctrl.ddr_enabled)
		standby_ddr_set(&standby_ctrl);
}

/* ------------------------------------------------------------------ */
/* DDR retention（STR 模式，HC17XX 暂无实现）                           */
/* ------------------------------------------------------------------ */

void STANDBY_ATTR_TEXT standby_enter_ddr_retention_mode(void)
{
}

void STANDBY_ATTR_TEXT standby_exit_ddr_retention_mode(void)
{
}

#endif /* CONFIG_SOC_HC17XX */
