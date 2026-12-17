#define CLOCK_GATE_REG_0 0xb8800060
#define CLOCK_GATE_REG_1 0xb8800064
#define CLOCK_GATE_REG_2 0xb880008c

enum CLOCK_GATE_15 {
	HC15_SFLASH_CLK 		= 0,
	HC15_SDIO_CLK 			= 1,
	HC15_DESCRAMBLE_CLK 		= 3,
	HC15_TSG_CLK 			= 7,
	HC15_DEMUX1_CLK 		= 8,
	HC15_DEMUX2_CLK 		= 9,
	HC15_TS_SWITCH_CLK 		= 10,
	HC15_SAR_ADC_CLK 		= 12,
	HC15_DDR3PHY_APB_CLK 		= 14,
	HC15_DM_CTRL_DFI_CLK		= 15,
	HC15_UART1_CLK 			= 16,
	HC15_UART2_CLK 			= 17,
	HC15_I2C1_CLK 			= 18,
	HC15_HDMI_TX_PHY_REFP_CLK 	= 19,
	HC15_WATCHDOG_CLK 		= 22,
	HC15_REALTIMER_CLK 		= 23,
	HC15_I2C2_CLK 			= 25,
	HC15_I2C3_CLK 			= 26,
	HC15_SB_MEM_ILB_CLK		= 28,
	HC15_SB_108M_CLK 		= 29,
	HC15_SB_1843M_CLK 		= 30,
	HC15_SB_27M_CLK 		= 31,
	HC15_VOU_HD_CLK 		= 0+32,
	HC15_VE_CLK 			= 1+32,
	HC15_DE_CLK			= 2+32,
	HC15_TVENC_SD_CLK 		= 3+32,
	HC15_GE_CLK 			= 4+32,
	HC15_TVENC_HD_CLK 		= 5+32,
	HC15_VIN_CLK 			= 6+32,
	HC15_DE_HDMI_CLK 		= 7+32,
	HC15_VDAC1_CLK 			= 8+32,
	HC15_VDAC2_CLK 			= 9+32,
	HC15_VDAC3_CLK 			= 10+32,
	HC15_VDAC4_CLK 			= 11+32,
	HC15_SGDMA1_CLK 		= 12+32,
	HC15_HDMI_TX_CLK 		= 14+32,
	HC15_AUDIO_CLK 			= 15+32,
	HC15_DVI_CLK 			= 17+32,
	HC15_VOU_HD_EXT_CLK 		= 18+32,
	HC15_SPO_CLK 			= 20+32,
	HC15_DDP_SPO_CLK 		= 21+32,
	HC15_TSDMA_CLK 			= 22+32,
	HC15_JENC_CLK 			= 23+32,
	HC15_USB0_CLK 			= 24+32,
	HC15_USB1_CLK 			= 25+32,
	HC15_HDMI_TX_PHY_SYS_CLK  	= 27+32,
	HC15_BOOTROM_CLK 		= 29+32,
};

static uint32_t clk_gate[MAX_GATE] = {
	HC15_SFLASH_CLK,
	HC15_SDIO_CLK,
	NONE,
	HC15_DESCRAMBLE_CLK,
	HC15_TSG_CLK,
	HC15_DEMUX1_CLK,
	HC15_DEMUX2_CLK,
	HC15_TS_SWITCH_CLK,
	NONE,
	HC15_SAR_ADC_CLK,
	NONE,
	HC15_DDR3PHY_APB_CLK,
	HC15_DM_CTRL_DFI_CLK,
	HC15_UART1_CLK,
	HC15_UART2_CLK,
	HC15_I2C1_CLK,
	HC15_HDMI_TX_PHY_REFP_CLK,
	HC15_WATCHDOG_CLK,
	HC15_REALTIMER_CLK,
	HC15_I2C2_CLK,
	HC15_I2C3_CLK,
	NONE,
	HC15_SB_MEM_ILB_CLK,
	HC15_SB_108M_CLK,
	HC15_SB_1843M_CLK,
	HC15_SB_27M_CLK,
	HC15_VOU_HD_CLK,
	HC15_VE_CLK,
	HC15_DE_CLK,
	HC15_TVENC_SD_CLK,
	HC15_GE_CLK,
	HC15_TVENC_HD_CLK,
	HC15_VIN_CLK,
	HC15_DE_HDMI_CLK,
	HC15_VDAC1_CLK,
	HC15_VDAC2_CLK,
	HC15_VDAC3_CLK,
	HC15_VDAC4_CLK,
	NONE,
	HC15_SGDMA1_CLK,
	NONE,
	HC15_HDMI_TX_CLK,
	HC15_AUDIO_CLK,
	NONE,
	HC15_DVI_CLK,
	HC15_VOU_HD_EXT_CLK,
	HC15_SPO_CLK,
	HC15_DDP_SPO_CLK,
	HC15_TSDMA_CLK,
	HC15_JENC_CLK,
	HC15_USB0_CLK,
	HC15_USB1_CLK,
	HC15_HDMI_TX_PHY_SYS_CLK,
	NONE,
	HC15_BOOTROM_CLK,
	NONE,
	NONE,
	NONE,
	NONE,
	NONE,
	NONE,
	NONE,
	NONE,
	NONE,
	NONE,
	NONE,
	NONE,
	NONE,
	NONE,
	NONE,
	NONE,
	NONE,
	NONE,
	NONE,
	NONE,
	NONE,
	NONE,
	NONE,
	NONE,
	NONE,
	NONE,
	NONE,
};

void hc_clk_disable_all(void)
{
	unsigned long val;
	*((uint32_t *)CLOCK_GATE_REG_0) = 0x060f07fe;

	val = 0xffff7fff;
	if (REG32_READ((void *)&SYS_HCPROGRAMMER_FLAG_REG) & BIT30) {
		/* keep USB0 clock for hcprogrammer */
		val &= ~BIT24;
	}
	if (REG32_READ((void *)&SYS_HCPROGRAMMER_FLAG_REG) & BIT31) {
		/* keep USB1 clock for hcprogrammer */
		val &= ~BIT25;
	}
	*((uint32_t *)CLOCK_GATE_REG_1) = val;
}

void hc_clk_enable(enum CLOCK_GATE gate)
{
	int clock = clk_gate[gate];
	volatile uint32_t *clock_gate_reg_0 = (volatile uint32_t *)CLOCK_GATE_REG_0;
	volatile uint32_t *clock_gate_reg_1 = (volatile uint32_t *)CLOCK_GATE_REG_1;
	volatile uint32_t tmp_val;

	if (clock < 0)
		return;

	if ((clock > HC15_BOOTROM_CLK) | (clock < HC15_SFLASH_CLK))
		return;

	if (clock < HC15_VOU_HD_CLK) {
		tmp_val = *clock_gate_reg_0;
		*clock_gate_reg_0 = (tmp_val & (~(1 << clock)));
	} else {
		tmp_val = *clock_gate_reg_1;
		*clock_gate_reg_1 = (tmp_val & (~(1 << (clock - 32))));
	}

	clk_cref[gate]++;
}

void hc_clk_disable(enum CLOCK_GATE gate)
{
	int clock = clk_gate[gate];
	volatile uint32_t *clock_gate_reg_0 = (volatile uint32_t *)CLOCK_GATE_REG_0;
	volatile uint32_t *clock_gate_reg_1 = (volatile uint32_t *)CLOCK_GATE_REG_1;
	volatile uint32_t tmp_val;

	if ((clock < 0) || (clk_cref[gate] == 0))
		return;

	if ((clock > HC15_BOOTROM_CLK) | (clock < HC15_SFLASH_CLK))
		return;

	clk_cref[gate]--;
	if (clk_cref[gate] != 0)
		return;

	if (clock < HC15_VOU_HD_CLK) {
		tmp_val = *clock_gate_reg_0;
		*clock_gate_reg_0 = (tmp_val | (1 << clock));
	} else {
		tmp_val = *clock_gate_reg_1;
		*clock_gate_reg_1 = (tmp_val | (1 << (clock - 32)));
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

	if ((clock > HC15_BOOTROM_CLK) || (clock < HC15_SFLASH_CLK))
		return 0;

	if (clock < HC15_VOU_HD_CLK) {
		desc->reg_addr = CLOCK_GATE_REG_0;
		desc->bit = clock;
	} else {
		desc->reg_addr = CLOCK_GATE_REG_1;
		desc->bit = clock - 32;
	}

	desc->valid = 1;
	return 0;
}
