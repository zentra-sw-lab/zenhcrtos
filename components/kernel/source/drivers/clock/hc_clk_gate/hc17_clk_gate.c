#define CLOCK_GATE_REG_0 0xb8800060
#define CLOCK_GATE_REG_1 0xb8800064
#define CLOCK_GATE_REG_2 0xb8800068

enum CLOCK_GATE_17 {
	HC17_SFLASH_CLK			= 0,
	HC17_SDMMC0_CLK			= 1,
	HC17_SDMMC1_CLK			= 2,
	HC17_CRYDSC_CLK			= 3,
	HC17_EMAC_CLK			= 4,
	HC17_SARADC_CLK			= 5,
	HC17_HCDMA0_CLK			= 6,
	HC17_SPIM_CLK			= 7,
	HC17_AUDIO_CLK			= 8,
	HC17_BOOTROM_SRAM_CLK		= 9,
	HC17_USB0_CLK			= 10,
	HC17_USB1_CLK			= 11,
	HC17_USB_CLK			= 12,
	HC17_TSDMA_CLK			= 13,
	HC17_SPIM1_CLK			= 14,

	HC17_VE_BOOTROM_SRAM_CLK	= 0+32,
	HC17_VE_CLK			= 1+32,
	HC17_H265_CLK			= 2+32,
	HC17_H264_ENC_CLK		= 3+32,
	HC17_DI_CLK			= 4+32,
	HC17_JENC_CLK			= 5+32,
	HC17_GE_CLK			= 6+32,
	HC17_VIN_CLK			= 8+32,
	HC17_HDRX_VIN_CLK		= 9+32,
	HC17_TVDEC_VIN_CLK		= 10+32,
	HC17_HDRX_CLK			= 11+32,
	HC17_LVDS_CLK			= 12+32,
	HC17_DE_CLK			= 13+32,
	HC17_HDTX_CLK			= 14+32,
	HC17_MIPI_CLK			= 15+32,
	HC17_TVDEC_CLK			= 16+32,

	HC17_I2C0_CLK			= 0+64,
	HC17_I2C1_CLK			= 1+64,
	HC17_I2C2_CLK			= 2+64,
	HC17_I2C3_CLK			= 3+64,
	HC17_HDRX_I2C0_CLK		= 4+64,
	HC17_HDRX_I2C1_CLK		= 5+64,
	HC17_RTC_CLK			= 6+64,
	HC17_IRRX_CLK			= 7+64,
	HC17_UART0_CLK			= 8+64,
	HC17_UART1_CLK			= 9+64,
	HC17_UART2_CLK			= 10+64,
	HC17_UART3_CLK			= 11+64,
	HC17_SB_UART_CLK		= 12+64,
	HC17_IRTX_CLK			= 13+64,
	HC17_TIMER_CLK			= 14+64,
	HC17_EFS_CLK			= 15+64,
	HC17_SB_DYNFIFO0_CLK		= 16+64,
	HC17_SB_DYNFIFO1_CLK		= 17+64,
	HC17_PWM_CLK			= 18+48,
	HC17_WATCHDOG_CLK		= 29+64,
	HC17_SB_CLK			= 20+64,
	HC17_SB_108M_CLK		= 21+64,
	HC17_SB_1843M_CLK		= 22+64,
	HC17_SB_27M_CLK			= 23+64,
};

static uint32_t clk_gate[MAX_GATE] = {
	HC17_SFLASH_CLK,			/* SFLASH_CLK */
	HC17_SDMMC0_CLK,			/* SDIO_CLK */
	NONE,					/* NAND_FLASH_CLK */
	HC17_CRYDSC_CLK,			/* DESCRAMBLE_CLK */
	NONE,					/* TSG_CLK */
	NONE,					/* DEMUX1_CLK */
	NONE,					/* DEMUX2_CLK */
	NONE,					/* TS_SWITCH_CLK */
	HC17_EMAC_CLK,				/* ETH_MAC_CLK */
	HC17_SARADC_CLK,			/* SAR_ADC_CLK */
	NONE,					/* VDEC_CLK */
	NONE,					/* DDR_PHY_APB_CLK */
	NONE,					/* DFI_CLK */
	HC17_UART1_CLK,				/* UART1_CLK */
	HC17_UART2_CLK,				/* UART2_CLK */
	HC17_I2C1_CLK,				/* I2C1_CLK */
	NONE,					/* HDMI_TX_PHY_REFP_CLK */
	HC17_WATCHDOG_CLK,			/* WATCHDOG_CLK */
	HC17_TIMER_CLK,				/* REALTIMER_CLK */
	HC17_I2C2_CLK,				/* I2C2_CLK */
	HC17_I2C3_CLK,				/* I2C3_CLK */
	NONE,					/* I2C4_CLK */
	HC17_SB_CLK,				/* SB_APB_CLK */
	HC17_SB_108M_CLK,			/* SB_108M_CLK */
	HC17_SB_1843M_CLK,			/* SB_1843M_CLK */
	HC17_SB_27M_CLK,			/* SB_27M_CLK */
	NONE,					/* VOU_HD_CLK */
	HC17_VE_CLK,				/* VE_CLK */
	HC17_DE_CLK,				/* DE_CLK */
	NONE,					/* TVENC_SD_CLK */
	HC17_GE_CLK,				/* GE_CLK */
	NONE,					/* TVENC_HD_CLK */
	HC17_VIN_CLK,				/* VIN_CLK */
	NONE,					/* DE_HDMI_CLK */
	NONE,					/* VDAC1_CLK */
	NONE,					/* VDAC2_CLK */
	NONE,					/* VDAC3_CLK */
	NONE,					/* VDAC4_CLK */
	HC17_UART3_CLK,				/* UART3_4_CLK */
	HC17_HCDMA0_CLK,			/* SGDMA1_CLK */
	NONE,					/* SGDMA2_CLK */
	HC17_HDTX_CLK,				/* HDMI_TX_CLK */
	HC17_AUDIO_CLK,				/* AUDIO_CLK */
	HC17_SPIM_CLK,				/* SPI_MASTER_CLK */
	NONE,					/* DVI_CLK */
	NONE,					/* VOU_HD_EXT_CLK */
	NONE,					/* SPO_CLK */
	NONE,					/* DDP_SPO_CLK */
	HC17_TSDMA_CLK,				/* TSDMA_CLK */
	HC17_JENC_CLK,				/* JENC_CLK */
	HC17_USB0_CLK,				/* USB0_CLK */
	HC17_USB1_CLK,				/* USB1_CLK */
	NONE,					/* HDMI_TX_PHY_SYS_CLK */
	HC17_MIPI_CLK,				/* MIPI_CLK */
	HC17_BOOTROM_SRAM_CLK,			/* BOOTROM_CLK */
	HC17_TVDEC_CLK,				/* TVDEC_CLK */
	NONE,					/* CPU1_CLK */
	NONE,					/* DE4K_HDMI_CLK */
	NONE,					/* DE4K_EXTO_CLK */
	NONE,					/* DE4K_CLK */
	NONE,					/* DE4K_DVI_CLK */
	NONE,					/* DE4K_VIN_CLK */
	NONE,					/* DE4K_VOU_HD_CLK */
	NONE,					/* LVDS_CH1_PIXEL_CLK */
	HC17_LVDS_CLK,				/* LVDS_CLK */
	HC17_HDRX_VIN_CLK,			/* VID_HDMI_CLK */
	HC17_HDRX_VIN_CLK,			/* VID_CVBS_CLK */
	HC17_HDRX_CLK,				/* HRX_CLK */
	NONE,					/* HRX_IAUDCLK */
	NONE,					/* RGB_CLK */
	NONE,					/* PQ_CLK */
	NONE,					/* AUD_EXTI_1_BCLK_P1 */
	NONE,					/* AUD_EXTI_SP_CLK_P1 */
	NONE,					/* AUD_EXTO_1_MCLK_P0 */
	NONE,					/* AUD_EXTO_SP_CLK_P0 */
	NONE,					/* AUD_EXTO_HDMI_ADAC_1_BCLK_P0 */
	NONE,					/* AUD_EXTO_HDMI_ADAC_1_BCLK_P1 */
	NONE,					/* AUD_EXTO_HDMI_ADAC_1_BCLK_P2 */
	NONE,					/* AUD_HDMI_SP_CLK_P0 */
	NONE,					/* AUD_HDMI_SP_CLK_P1 */
	NONE,					/* HDMI_F128_LR_CLK */
	NONE,					/* AUD_PCMO_BCLK_CLK */
	HC17_SDMMC1_CLK,			/* SDMMC1_CLK */
	HC17_USB_CLK,				/* USB_CLK_DIS */
	HC17_VE_BOOTROM_SRAM_CLK,		/* VE_BOOTROM_SRAM_CLK */
	HC17_H265_CLK,				/* H265_CLK */
	HC17_H264_ENC_CLK,			/* H264_ENC_CLK */
	HC17_DI_CLK,				/* DI_CLK */
	NONE,					/* HDRX_VIN_CLK */
	HC17_HDRX_I2C0_CLK,			/* HDRX_I2C0_CLK */
	HC17_HDRX_I2C1_CLK,			/* HDRX_I2C1_CLK */
	HC17_RTC_CLK,				/* RTC_CLK */
	HC17_IRRX_CLK,				/* IRRX_CLK */
	HC17_UART3_CLK,				/* UART3_CLK */
	HC17_SB_UART_CLK,			/* SB_UART_CLK */
	HC17_EFS_CLK,				/* EFS_CLK */
	HC17_SB_DYNFIFO0_CLK,			/* SB_DYNFIFO0_CLK */
	HC17_SB_DYNFIFO1_CLK,			/* SB_DYNFIFO1_CLK */
	HC17_PWM_CLK,				/* PWM_CLK */
	HC17_IRTX_CLK,				/* IRTX_CLK */
};

void hc_clk_disable_all(void)
{
	unsigned long flag;

	/* CVBS-ADC power ctrl (HC1700): write 1 to power off */
	REG32_SET_BIT(0xb8800184, BIT21| BIT20| BIT19| BIT18| BIT17| BIT16| BIT9| BIT8);

	/* LVDS */
	REG32_CLR_BIT(0xb88000a0, BIT(25));

	*((uint32_t *)CLOCK_GATE_REG_0) = 0x00007fff;
	*((uint32_t *)CLOCK_GATE_REG_1) = 0x0001fffe;
	*((uint32_t *)CLOCK_GATE_REG_2) = 0x00032040;

	flag = REG32_READ((void *)&SYS_HCPROGRAMMER_FLAG_REG);
	if (flag & BIT30) {
		REG32_CLR_BIT(CLOCK_GATE_REG_0, BIT10);
		REG32_CLR_BIT(CLOCK_GATE_REG_0, BIT12);
	}
	if (flag & BIT31) {
		REG32_CLR_BIT(CLOCK_GATE_REG_0, BIT11);
		REG32_CLR_BIT(CLOCK_GATE_REG_0, BIT12);
	}
}

void hc_clk_enable(enum CLOCK_GATE gate)
{
	if (gate >= MAX_GATE)
		return;

	int clock = clk_gate[gate];
	volatile uint32_t *clock_gate_reg_0 = (volatile uint32_t *)CLOCK_GATE_REG_0;
	volatile uint32_t *clock_gate_reg_1 = (volatile uint32_t *)CLOCK_GATE_REG_1;
	volatile uint32_t *clock_gate_reg_2 = (volatile uint32_t *)CLOCK_GATE_REG_2;
	volatile uint32_t tmp_val;

	if (clock < 0)
		return;

	if (clock < 32) {
		tmp_val = *clock_gate_reg_0;
		*clock_gate_reg_0 = (tmp_val & (~(1 << clock)));
	} else if (clock < 64) {
		tmp_val = *clock_gate_reg_1;
		*clock_gate_reg_1 = (tmp_val & (~(1 << (clock - 32))));
	} else if (clock < 96) {
		tmp_val = *clock_gate_reg_2;
		*clock_gate_reg_2 = (tmp_val & (~(1 << (clock - 64))));
	} else {
		return;
	}

	clk_cref[gate]++;
}

void hc_clk_disable(enum CLOCK_GATE gate)
{
	if (gate >= MAX_GATE)
		return;

	int clock = clk_gate[gate];
	volatile uint32_t *clock_gate_reg_0 = (volatile uint32_t *)CLOCK_GATE_REG_0;
	volatile uint32_t *clock_gate_reg_1 = (volatile uint32_t *)CLOCK_GATE_REG_1;
	volatile uint32_t *clock_gate_reg_2 = (volatile uint32_t *)CLOCK_GATE_REG_2;
	volatile uint32_t tmp_val;

	if ((clock < 0) || (clk_cref[gate] == 0))
		return;

	clk_cref[gate]--;
	if (clk_cref[gate] != 0)
		return;

	if (clock < 32) {
		tmp_val = *clock_gate_reg_0;
		*clock_gate_reg_0 = (tmp_val | (1 << clock));
	} else if (clock < 64) {
		tmp_val = *clock_gate_reg_1;
		*clock_gate_reg_1 = (tmp_val | (1 << (clock - 32)));
	} else if (clock < 96) {
		tmp_val = *clock_gate_reg_2;
		*clock_gate_reg_2 = (tmp_val | (1 << (clock - 64)));
	} else {
		return;
	}
}

int hc_clk_gate_get_desc(enum CLOCK_GATE gate, struct hc_clk_gate_desc *desc)
{
	int clock;

	if ((desc == NULL) || (gate >= MAX_GATE))
		return -1;

	desc->name = clk_gate_name[gate] ? clk_gate_name[gate] : "UNKNOWN";
	desc->reg_addr = 0;
	desc->bit = 0;
	desc->valid = 0;

	clock = clk_gate[gate];
	if (clock < 0)
		return 0;

	if (clock < 32) {
		desc->reg_addr = CLOCK_GATE_REG_0;
		desc->bit = clock;
	} else if (clock < 64) {
		desc->reg_addr = CLOCK_GATE_REG_1;
		desc->bit = clock - 32;
	} else if (clock < 96) {
		desc->reg_addr = CLOCK_GATE_REG_2;
		desc->bit = clock - 64;
	} else {
		return 0;
	}

	desc->valid = 1;
	return 0;
}
