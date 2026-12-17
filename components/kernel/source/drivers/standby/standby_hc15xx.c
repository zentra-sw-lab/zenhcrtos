#include <stdio.h>
#include <kernel/io.h>
#include <kernel/drivers/hc_clk_gate.h>
#include "standby_priv.h"

#ifdef CONFIG_SOC_HC15XX

#define DEF_ADC_VAL 1860

void standby_set_cpu_clock(void)
{
	hw_watchdog_reset(50000);
	/* 13.5MHz */
	REG32_SET_BIT((uint32_t)&MSYSIO0 + 0x3c0, BIT0);
	hw_watchdog_disable();
}

void standby_recover_cpu_clock(void)
{
	/* HC15XX 无需恢复操作 */
}

void STANDBY_ATTR_TEXT standby_reset_cpu_clock(void)
{
	REG32_CLR_BIT(0xb8800490, 0x1 << 5);
	hw_watchdog_reset(50000);
	/* TODO: reset cpu clock as per strapin (current: 594Mhz) */
	REG32_SET_FIELD2((uint32_t)&MSYSIO0 + 0x74, 8, 3, 0);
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
	/* ADC 自动更新值 */
	REG8_WRITE(0xb8818407, 0x00);
	REG16_WRITE(0xb8818408, 0x00);
	standby_ctrl.saradc_def_val = hc_key_adc_adjust_init();
	REG32_SET_BIT(0xb8818404, BIT0);

	printf("ADC DEF = 0x%x\n", standby_ctrl.saradc_def_val);

	return 0;
}

int standby_qureyadc_init(void)
{
	/* ADC 自动更新值 */
	REG8_WRITE(0xb8818407, 0x00);
	REG16_WRITE(0xb8818408, 0x00);
	standby_ctrl.saradc_def_val = hc_key_adc_adjust_init();
	REG32_SET_BIT(0xb8818404, BIT0);

	printf("QUERY ADC DEF = 0x%x\n", standby_ctrl.saradc_def_val);

	return 0;
}

/* ------------------------------------------------------------------ */
/* SAR ADC 中断处理                                                     */
/* ------------------------------------------------------------------ */

int STANDBY_ATTR_TEXT standby_saradc_interrupt(struct standby_ctrl *pctrl)
{
	int min = pctrl->saradc.min;
	int max = pctrl->saradc.max;
	uint8_t val = REG8_READ(0xb8818402);
	uint8_t def_val = pctrl->saradc_def_val;
	int Val = val * DEF_ADC_VAL;
	int ret = 0;

	if ((Val >= min * def_val) && (Val <= max * def_val))
		pctrl->saradc_detect_count++;
	else
		pctrl->saradc_detect_count = 0;

	if (pctrl->saradc_detect_count > 3)
		ret = standby_exit();

	return ret;
}

int STANDBY_ATTR_TEXT standby_queryadc_st_monitor(struct standby_ctrl *pctrl)
{
	int min = pctrl->saradc.min;
	int max = pctrl->saradc.max;
	uint8_t val = REG8_READ(0xb8818402);
	uint8_t def_val = pctrl->saradc_def_val;
	int Val = val * DEF_ADC_VAL;
	int ret = 0;

	if ((Val >= min * def_val) && (Val <= max * def_val))
		pctrl->queryadc_detect_count = 0;
	else
		pctrl->queryadc_detect_count++;

	if (pctrl->queryadc_detect_count > 3)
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

	REG32_WRITE_SYNC(0xb8800060, 0x00000000);
	REG32_WRITE_SYNC(0xb8800064, 0x00000000);

	REG32_SET_BIT(0xb8800080, 0x1 << 24);
	REG32_SET_BIT(0xb8800084, 0x1 << 29);
	REG32_SET_BIT(0xb8800084, 0x1 << 17);
	REG32_SET_BIT(0xb8818200, 0x1 << 16);

	REG32_SET_BIT(0xb8804004, 0x1 << 0);
	REG32_SET_BIT(0xb8804084, 0x7 << 8);

	REG32_SET_BIT(0xb880b000, 0x7 << 16);

	REG32_CLR_BIT(0xb8800380, 0x1 << 31);
	REG32_SET_BIT(0xb8800380, 0x1 << 30);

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

	REG32_SET_BIT(0xb8800470, 0x1 << 5);
	REG32_SET_BIT(0xb8800470, 0x1 << 4);
	REG32_SET_BIT(0xb8800470, 0x1 << 3);

	clk0_mask |= (BIT26 | BIT25 | BIT19 | BIT18 | BIT17 | BIT16);
	clk1_mask |= (BIT27 | BIT14);
	clk0_mask |= (BIT10 | BIT9 | BIT8 | BIT7);

	clk0_mask |= (BIT3 | BIT1 | BIT0);

	clk1_mask |= (BIT29 | BIT25 | BIT24 | BIT23 | BIT22 | BIT21 | BIT20);
	clk1_mask |= (BIT18 | BIT17 | BIT15 | BIT12 | BIT11 | BIT10 | BIT9);
	clk1_mask |= (BIT8 | BIT7 | BIT6 | BIT5 | BIT4 | BIT3 | BIT2 | BIT1 | BIT0);

	REG32_WRITE_SYNC(0xb8800060, clk0_mask);
	REG32_WRITE_SYNC(0xb8800064, clk1_mask);
}

/* ------------------------------------------------------------------ */
/* DDR 低功耗                                                           */
/* ------------------------------------------------------------------ */

void STANDBY_ATTR_TEXT standby_close_ddr(void)
{
	REG8_READ(0xb8801004);
	REG8_WRITE(0xb8801004, 0x00);
	REG32_CLR_BIT(0xb8801033, 0x1 << 5);
	REG32_SET_BIT(0xb880108c, 0x9 << 10);
	REG32_SET_BIT(0xb880108c, 0x1 << 14);

	while (((REG32_READ(0xb880108c) >> 15) & 0x01) != 1);
	/* 关闭 DDR 时钟 */
	REG32_SET_BIT(0xb8800060, 0x1 << 15);

	REG32_WRITE_SYNC(0xb8800060, 0x060f07fe);
	REG32_WRITE_SYNC(0xb8800064, 0xffffffff);

	standby_ddr_set(&standby_ctrl);
}

/* ------------------------------------------------------------------ */
/* DDR retention（STR 模式，HC15XX 无实现）                             */
/* ------------------------------------------------------------------ */

void STANDBY_ATTR_TEXT standby_enter_ddr_retention_mode(void)
{
}

void STANDBY_ATTR_TEXT standby_exit_ddr_retention_mode(void)
{
}

#endif /* CONFIG_SOC_HC15XX */
