#include <stdio.h>
#include <string.h>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <kernel/io.h>
#include <kernel/drivers/hc_clk_gate.h>
#include <hcuapi/efuse.h>
#include <hcuapi/sysdata.h>
#include "standby_priv.h"

#ifdef CONFIG_SOC_HC16XX

#define DEF_ADC_VAL 1860

/* ------------------------------------------------------------------ */
/* CPU 时钟                                                             */
/* ------------------------------------------------------------------ */

void standby_set_cpu_clock(void)
{
	hw_watchdog_reset(50000);
	standby_ctrl.sys_0x74 = REG32_READ((uint32_t)&MSYSIO0 + 0x74);
	standby_ctrl.sys_0x9c = REG32_READ((uint32_t)&MSYSIO0 + 0x9c);
	/* scpu: 24MHz */
	REG32_SET_FIELD2((uint32_t)&MSYSIO0 + 0x9c, 8, 3, 5);
	/* mcpu: 24MHz */
	REG32_SET_FIELD2((uint32_t)&MSYSIO0 + 0x74, 8, 3, 6);
	REG32_SET_FIELD2((uint32_t)&MSYSIO0 + 0x74, 22, 1, 1);
	hw_watchdog_disable();
}

void standby_recover_cpu_clock(void)
{
	hw_watchdog_reset(50000);
	REG32_WRITE((uint32_t)&MSYSIO0 + 0x9c, standby_ctrl.sys_0x9c);
	REG32_WRITE((uint32_t)&MSYSIO0 + 0x74, standby_ctrl.sys_0x74);
	REG32_SET_FIELD2((uint32_t)&MSYSIO0 + 0x74, 22, 1, 1);
	hw_watchdog_disable();
}

void STANDBY_ATTR_TEXT standby_reset_cpu_clock(void)
{
	REG32_CLR_BIT(0xb8800490, 0x1 << 5);
	hw_watchdog_reset(50000);
	/* scpu clock will be reset in hcboot after reset */
	/* TODO: reset mcpu clock as per strapin (current: 900Mhz) */
	REG32_SET_FIELD2((uint32_t)&MSYSIO0 + 0x74, 8, 3, 4);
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
/* SAR ADC 初始化                                                       */
/* ------------------------------------------------------------------ */

int standby_saradc_init(void)
{
	standby_ctrl.saradc_def_val = hc_key_adc_adjust_init();
	REG32_SET_BIT(0xb8818474, BIT0);

	printf("ADC KEY Default Val = 0x%x\n", standby_ctrl.saradc_def_val);

	return 0;
}

int standby_qureyadc_init(void)
{
	standby_ctrl.saradc_def_val = hc_key_adc_adjust_init();
	REG32_SET_BIT(0xb8818474, BIT0);

	printf("Query ADC Default Val = 0x%x\n", standby_ctrl.saradc_def_val);

	return 0;
}

/* ------------------------------------------------------------------ */
/* SAR ADC 中断处理                                                     */
/* ------------------------------------------------------------------ */

int STANDBY_ATTR_TEXT standby_saradc_interrupt(struct standby_ctrl *pctrl)
{
	int ret = 0;
	int ch = pctrl->saradc.channel;

	if (ch > 3)
		ch += 2;
	uint8_t val = REG8_READ(0xb88184d0 + ch);
	int min = (standby_ctrl.saradc_def_val * pctrl->saradc.min) / DEF_ADC_VAL;
	int max = (standby_ctrl.saradc_def_val * pctrl->saradc.max) / DEF_ADC_VAL;

	if ((val >= min) && (val <= max)) {
		pctrl->saradc_detect_count++;
#ifdef CONFIG_OUT_HC_SCANCODE
		printf("ADC min:0x%x, max:0x%x, val:0x%x\n", min, max, val);
#endif
	} else {
		pctrl->saradc_detect_count = 0;
	}

	if (pctrl->saradc_detect_count >= 3) {
#ifdef CONFIG_STANDBY_STR_MOD
		while ((val >= min) && (val <= max))
			val = REG8_READ(0xb88184d0 + ch);
#endif
		ret = standby_exit();
	}

	return ret;
}

int STANDBY_ATTR_TEXT standby_queryadc_st_monitor(struct standby_ctrl *pctrl)
{
	int ret = 0;
	int ch = pctrl->queryadc.channel;

	if (ch > 3)
		ch += 2;
	uint8_t val = REG8_READ(0xb88184d0 + ch);
	int min = (standby_ctrl.saradc_def_val * pctrl->queryadc.min) / DEF_ADC_VAL;
	int max = (standby_ctrl.saradc_def_val * pctrl->queryadc.max) / DEF_ADC_VAL;

	if ((val >= min) && (val <= max))
		pctrl->queryadc_detect_count = 0;
	else
		pctrl->queryadc_detect_count++;

	if (pctrl->queryadc_detect_count >= 3)
		ret = standby_exit();

	return ret;
}

/* ------------------------------------------------------------------ */
/* 时钟门控                                                             */
/* ------------------------------------------------------------------ */

void standby_close_clocks(void)
{
	uint32_t clk0_mask = 0; /* 0xb8800060 */
	uint32_t clk1_mask = 0; /* 0xb8800064 */
	uint32_t clk2_mask = 0; /* 0xb880008c */

	REG32_WRITE_SYNC(0xb8800060, 0x00000000);
	REG32_WRITE_SYNC(0xb8800064, 0x00000000);
	REG32_WRITE_SYNC(0xb880008c, 0x00000000);

	if (standby_ctrl.hdmi_enabled) {
		REG32_CLR_BIT(0xb882c1b2, 0x1 << 0);
		REG32_CLR_BIT(0xb882c1b2, 0x1 << 1);
		REG32_CLR_BIT(0xb882c1b2, 0x1 << 2);
		REG32_CLR_BIT(0xb882c1b2, 0x1 << 3);

		REG32_CLR_BIT(0xb882c1c2, 0x1 << 0);
		REG32_CLR_BIT(0xb882c1c2, 0x1 << 1);
		REG32_CLR_BIT(0xb882c1c2, 0x1 << 2);

		REG32_CLR_BIT(0xb882c1cc, 0x1 << 0);
		REG32_CLR_BIT(0xb882c1cc, 0x1 << 1);
		REG32_CLR_BIT(0xb882c1cc, 0x1 << 2);
		REG32_CLR_BIT(0xb882c1cc, 0x1 << 3);

		REG32_CLR_BIT(0xb882c1b4, 0x1 << 0);
		REG32_CLR_BIT(0xb882c1b4, 0x1 << 1);
		REG32_CLR_BIT(0xb882c1b4, 0x1 << 2);

		REG32_SET_BIT(0xb882c1a0, 0x1 << 0);
		REG32_SET_BIT(0xb882c1aa, 0x1 << 0);

		REG32_CLR_BIT(0xb882c1b0, 0x1 << 2);
		REG32_CLR_BIT(0xb882c1b0, 0x1 << 3);
	}

	REG32_SET_BIT(0xb8800490, 0x1 << 5);

	REG32_SET_BIT(0xb8800470, 0x1 << 5);
	REG32_SET_BIT(0xb8800470, 0x1 << 4);
	REG32_SET_BIT(0xb8800470, 0x1 << 3);

	REG32_CLR_BIT(0xb8800380, 0x1 << 31);
	REG32_SET_BIT(0xb8800380, 0x1 << 30);

	REG32_CLR_BIT(0xb88003b0, 0x1 << 31);
	REG32_SET_BIT(0xb88003b0, 0x1 << 30);

	REG32_CLR_BIT(0xb8800390, 0x1 << 31);
	REG32_SET_BIT(0xb8800390, 0x1 << 30);

	REG32_CLR_BIT(0xb88003a0, 0x1 << 31);
	REG32_SET_BIT(0xb88003a0, 0x1 << 30);

	REG32_SET_BIT(0xb8800200, 0x1 << 16);

#ifdef CONFIG_CLOSE_SIDO
	REG32_CLR_BIT(0xb8800184, 0x1 << 25);
	REG32_CLR_BIT(0xb8800184, 0x1 << 23);
	REG32_CLR_BIT(0xb8800184, 0x1 << 24);
	clk0_mask |= (BIT11 | BIT1);
#endif

#ifdef CONFIG_CLOSE_VDAC
	REG32_SET_BIT(0xb8804004, 0x1 << 0);
	REG32_SET_BIT(0xb8804084, 0x07 << 8);
#endif

#if ((defined CONFIG_CLOSE_LVDS_0) && (defined CONFIG_CLOSE_LVDS_1))
	REG32_SET_BIT(0xb8800440, 0x1 << 2);
#endif
#if ((defined CONFIG_CLOSE_LVDS_0) || (defined CONFIG_CLOSE_LVDS_1))

#ifdef CONFIG_CLOSE_LVDS_0
	REG32_CLR_BIT(0xb8800440, 0x1 << 0);
	REG32_CLR_BIT(0xb886010f, 0x1 << 3);
#endif
#ifdef CONFIG_CLOSE_LVDS_1
	REG32_CLR_BIT(0xb8800440, 0x1 << 1);
	REG32_CLR_BIT(0xb886014f, 0x1 << 3);
#endif

#if ((defined CONFIG_CLOSE_LVDS_0) && (defined CONFIG_CLOSE_LVDS_1))
	clk2_mask |= (BIT8 | BIT7);
#endif

#endif

#ifdef CONFIG_CLOSE_MIPI
	REG32_SET_BIT(0xb8800084, 0x1 << 7);
	REG32_SET_BIT(0xb8800080, 0x1 << 30);
	clk1_mask |= BIT28;
#endif

#ifdef CONFIG_CLOSE_CVBS
	REG32_SET_BIT(0xb8800180, 0x1 << 24);
	REG32_SET_BIT(0xb8800180, 0x1 << 25);
	REG32_CLR_BIT(0xb8800180, 0x1 << 26);
	REG32_SET_BIT(0xb8800180, 0x1 << 27);
	REG32_SET_BIT(0xb8800180, 0x1 << 28);
	REG32_SET_BIT(0xb8800180, 0x1 << 29);
#endif

#ifdef CONFIG_CLOSE_HDRX
	REG32_SET_BIT(0xb8814030, 0x1 << 3);
	REG32_SET_BIT(0xb8814030, 0x1 << 4);
	REG32_SET_BIT(0xb8814010, 0x1 << 20);
	REG32_CLR_BIT(0xb8814010, 0x1 << 18);
	REG32_SET_BIT(0xb881401c, 0x1 << 31);
	REG32_CLR_BIT(0xb881401c, 0x1 << 24);
	REG32_SET_BIT(0xb8814014, 0x1 << 23);
	REG32_CLR_BIT(0xb8814014, 0x1 << 20);
	REG32_CLR_BIT(0xb8814014, 0x1 << 28);
	REG32_CLR_BIT(0xb8814018, 0x1 << 4);
	REG32_SET_BIT(0xb8814030, 0x1 << 23);
	REG32_CLR_BIT(0xb8814030, 0x1 << 16);
	REG32_CLR_BIT(0xb8814030, 0x1 << 17);
	REG32_CLR_BIT(0xb8814030, 0x1 << 18);
	REG32_SET_BIT(0xb8814000, 0x1 << 7);
	REG32_CLR_BIT(0xb8814020, 0x1 << 6);
	REG32_CLR_BIT(0xb8814020, 0x1 << 14);
	REG32_CLR_BIT(0xb8814020, 0x1 << 22);
	REG32_SET_BIT(0xb8814010, 0x1 << 11);
	REG32_CLR_BIT(0xb8814010, 0x1 << 8);
	REG32_CLR_BIT(0xb8814010, 0x1 << 9);
	REG32_CLR_BIT(0xb8814010, 0x1 << 10);

	clk2_mask |= (BIT11 | BIT12);
#endif

	/* USB */
	REG32_SET_BIT(0xb8800084, 0x01 << 17);
	REG32_SET_BIT(0xb8800084, 0x01 << 29);

	/* ADC */
	if (!standby_ctrl.saradc_enabled && !standby_ctrl.queryadc_enabled) {
		REG32_SET_BIT(0xb881840c, 0x01 << 1);
		REG32_CLR_BIT(0xb881840c, 0x01 << 5);
		clk0_mask |= BIT12;
	}

	/* POK */
	REG32_CLR_BIT(0xb8800450, 0x01 << 0);

	/* PM */
	REG32_CLR_BIT(0xb8800300, 0x01 << 0);
	REG32_CLR_BIT(0xb8800304, 0x01 << 0);
	REG32_CLR_BIT(0xb8800308, 0x01 << 0);

	clk0_mask |= (BIT0 | BIT2);
	clk1_mask |= (BIT24 | BIT25);
	clk0_mask |= BIT13;
	REG32_SET_BIT(0xb8800063, 0x1 << 1);
	clk1_mask |= BIT23;
	clk2_mask |= (BIT0 | BIT1 | BIT2 | BIT3);
	clk1_mask |= (BIT2 | BIT7 | BIT18 | BIT17);
	clk1_mask |= (BIT5 | BIT3 | BIT8 | BIT9 | BIT10);
	clk1_mask |= (BIT30 | BIT6 | BIT15 | BIT16 | BIT12 | BIT13 | BIT22);
	clk2_mask |= (BIT14 | BIT27 | BIT10 | BIT9);
	clk2_mask |= (BIT26 | BIT25 | BIT24 | BIT23 | BIT22);
	clk2_mask |= (BIT21 | BIT20 | BIT19 | BIT18 | BIT17 | BIT16);
	clk0_mask |= BIT3;
	clk0_mask |= (BIT10 | BIT9 | BIT8 | BIT7);

	REG32_WRITE_SYNC(0xb8800060, clk0_mask);
	REG32_WRITE_SYNC(0xb8800064, clk1_mask);
	REG32_WRITE_SYNC(0xb880008c, clk2_mask);
}

/* ------------------------------------------------------------------ */
/* DDR 低功耗                                                           */
/* ------------------------------------------------------------------ */

void STANDBY_ATTR_TEXT standby_close_ddr(void)
{
#ifdef CONFIG_CLOSE_DDR
	REG32_WRITE_SYNC(0xb8800060, 0x000c2f8e);
	REG32_WRITE_SYNC(0xb8800064, 0x7ffff7ff);
	REG32_WRITE_SYNC(0xb880008c, 0xffffffff);

	REG8_READ(0xb8801004);
	REG8_WRITE(0xb8801004, 0x00);
	REG32_CLR_BIT(0xb8801033, 0x1 << 5);
	REG8_WRITE(0xb883e01b, 0x20);
	REG32_WRITE(0xb883e038, 0x3bc4011a);
	REG8_WRITE(0xb883e03c, 0x1c);
	REG16_WRITE(0xb883e042, 0xf110);

	REG32_CLR_BIT(0xb8801030, 0x1 << 30);
	REG32_SET_BIT(0xb8800084, 0x1 << 4); /* DDR PHY reset */

	/* 关闭 DDR 时钟 */
	REG32_SET_BIT(0xb8800060, 0x1 << 15);
#endif
	if (standby_ctrl.ddr_enabled)
		standby_ddr_set(&standby_ctrl);
}

/* ------------------------------------------------------------------ */
/* DDR retention（STR 模式）                                            */
/* ------------------------------------------------------------------ */

void STANDBY_ATTR_TEXT standby_enter_ddr_retention_mode(void)
{
	uint32_t dm_iobase = 0xb8801000;
	uint32_t dp_iobase = 0xb883e000;

	/* 进入自刷新模式 */
	REG32_SET_BIT(dm_iobase + 0x33, BIT0);

	/* 配置 PHY IO PAD 为断电模式 */
	REG32_WRITE(dp_iobase + 0x38, 0x3bc4011a);
	REG8_WRITE(dp_iobase + 0x3c, 0x1c);
	REG16_WRITE(dp_iobase + 0x42, 0xf110);
}

void STANDBY_ATTR_TEXT standby_exit_ddr_retention_mode(void)
{
	uint32_t dm_iobase = 0xb8801000;
	uint32_t dp_iobase = 0xb883e000;

	REG32_WRITE(dp_iobase + 0x38, 0x30400812);
	REG8_WRITE(dp_iobase + 0x3c, 0x80);
	REG16_WRITE(dp_iobase + 0x42, 0xf000);

	/* 配置 PHY IO PAD 为动态断电 */
	REG8_WRITE(dp_iobase + 0x8f, 0x80);
	REG8_WRITE(dp_iobase + 0x3e, 0xcc);

	/* 退出自刷新模式 */
	REG32_CLR_BIT(dm_iobase + 0x33, BIT0);
}

#endif /* CONFIG_SOC_HC16XX */
