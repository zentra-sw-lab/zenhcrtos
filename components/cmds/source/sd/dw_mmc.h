/* SPDX-License-Identifier: GPL-2.0+ */
/*
 * (C) Copyright 2012 SAMSUNG Electronics
 * Jaehoon Chung <jh80.chung@samsung.com>
 */

#ifndef __CMD_DWMMC_HW_H
#define __CMD_DWMMC_HW_H
#include "cmd_mmc.h"
#include <linux/io.h>
#include <kernel/io.h>

#define H17XX_CHIPID_VER (void*)(0xB8800000)

#define MMC_SEND_TUNING_BLOCK    19   /* adtc                    R1  */
#define MMC_SEND_TUNING_BLOCK_HS200	21	/* adtc R1  */


#define H16XX_MMC_GATE_EN_ADDR (void*)(0xB8800060)
#define H16XX_MMC_MODULE_RESET_ADDR (void*)(0xB8800084)

#define H16XX_MMC_SRC_CLK_SEL_ADDR (void*)(0xB8800098)
#define H17xx_SDIO_SRC_CLK_99MHZ  (0x0)
#define H17xx_SDIO_SRC_CLK_198MHZ (0x1)
#define H17xx_SDIO_SRC_CLK_297MHZ (0x2)
#define H17xx_SDIO_SRC_CLK_396MHZ (0x3)
#define H17xx_SDIO_SRC_CLK_238MHZ (0x4)
#define H17xx_SDIO_SRC_CLK_170MHZ (0x5)
#define H17xx_SDIO_SRC_CLK_132MHZ (0x6)
#define H17xx_SDIO_SRC_CLK_24MHZ  (0x7)

#define H16XX_MMC_LDO_CTL_REG_ADDR (void*)(0xB8800184)
#define H16XX_MMC_LDO_VOL_1V7 (0)
#define H16XX_MMC_LDO_VOL_1V8 (1)
#define H16XX_MMC_LDO_VOL_1V9 (2)

#define H16XX_MMC_LDO_PWROFF_MODE (0)
#define H16XX_MMC_LDO_BYPASS_MODE (1)
#define H16XX_MMC_LDO_EN_MODE (2)

#define H16XX_MMC0_CLK_SEL_ADDR (void*)(0xB8800000 + 0x410)
#define H16XX_MMC1_CLK_SEL_ADDR (void*)(0xB8800000 + 0x414)
#define CONFIG_SDIO_PHASE_00	(0)
#define CONFIG_SDIO_PHASE_90	(1)
#define CONFIG_SDIO_PHASE_180	(2)
#define CONFIG_SDIO_PHASE_270	(3)

#define H16XX_MMC_T0_T3_PINMUX_ADDR (void*)(0xB8800560)
#define H16XX_MMC_T4_T7_PINMUX_ADDR (void*)(0xB8800564)

#define H17XX_GPIOT_REG3_ADDR (void*)(0xB880056c)
#define H17XX_GPIOT_REG4_ADDR (void*)(0xB8800570)
#define H17XX_GPIOT_REG5_ADDR (void*)(0xB8800574)

#define H17XX_GPIOB_REG4_ADDR (void*)(0xB88004f0)
#define H17XX_GPIOB_REG5_ADDR (void*)(0xB88004f4)
#define H17XX_GPIOB_REG6_ADDR (void*)(0xB88004f8)

#define MMC_INSTANCE_NUM	(2)
#define MMC0_IO_ADDR		(0xb884C000)
#define MMC1_IO_ADDR		(0xb883C000)	//smaller than sdmmc0

#define H16XX_DATA_TIMEOUT_CNT (20000)

#define DWMCI_CTRL		0x000
#define	DWMCI_PWREN		0x004
#define DWMCI_CLKDIV		0x008
#define DWMCI_CLKSRC		0x00c
#define DWMCI_CLKENA		0x010
#define DWMCI_TMOUT		0x014
#define DWMCI_CTYPE		0x018
#define DWMCI_BLKSIZ		0x01c
#define DWMCI_BYTCNT		0x020
#define DWMCI_INTMASK		0x024
#define DWMCI_CMDARG		0x028
#define DWMCI_CMD		0x02c
#define DWMCI_RESP0		0x030
#define DWMCI_RESP1		0x034
#define DWMCI_RESP2		0x038
#define DWMCI_RESP3		0x03c
#define DWMCI_MINTSTS		0x040
#define DWMCI_RINTSTS		0x044
#define DWMCI_STATUS		0x048
#define DWMCI_FIFOTH		0x04c
#define DWMCI_CDETECT		0x050
#define DWMCI_WRTPRT		0x054
#define DWMCI_GPIO		0x058
#define DWMCI_TCMCNT		0x05c
#define DWMCI_TBBCNT		0x060
#define DWMCI_DEBNCE		0x064
#define DWMCI_USRID		0x068
#define DWMCI_VERID		0x06c
#define DWMCI_HCON		0x070
#define DWMCI_UHS_REG		0x074
#define DWMCI_BMOD		0x080
#define DWMCI_PLDMND		0x084
#define DWMCI_DATA		0x200
/* Registers to support IDMAC 32-bit address mode */
#define DWMCI_DBADDR		0x088
#define DWMCI_IDSTS		0x08c
#define DWMCI_IDINTEN		0x090
#define DWMCI_DSCADDR		0x094
#define DWMCI_BUFADDR		0x098

/* Registers card-th */
#define DWMCI_CARD_TH		0x100
#define DWMCI_CARD_TH_VAL_offset		(16)
#define DWMCI_CARD_TH_TX_EN_offset		(2)
#define DWMCI_CARD_TH_RX_EN_offset		(0)

/* Registers clkctrl */
#define DWMCI_CCLKCTRL		0x114
#define DWMCI_CCLKCTRL_CLKOUT_INVERT		BIT(0)
#define DWMCI_CCLKCTRL_SAMPLE_CLK_SEL		BIT(2)

/* Registers to support IDMAC 64-bit address mode */
#define DWMCI_DBADDRL		0x088
#define DWMCI_DBADDRU		0x08c
#define DWMCI_IDSTS64		0x090
#define DWMCI_IDINTEN64		0x094
#define DWMCI_DSCADDRL		0x098
#define DWMCI_DSCADDRU		0x09c
#define DWMCI_BUFADDRL		0x0a0
#define DWMCI_BUFADDRU		0x0a4

/* Interrupt Mask register */
#define DWMCI_INTMSK_ALL	0xffffffff
#define DWMCI_INTMSK_RE		BIT(1)
#define DWMCI_INTMSK_CDONE	BIT(2)
#define DWMCI_INTMSK_DTO	BIT(3)
#define DWMCI_INTMSK_TXDR	BIT(4)
#define DWMCI_INTMSK_RXDR	BIT(5)
#define DWMCI_INTMSK_RCRC	BIT(6)
#define DWMCI_INTMSK_DCRC	BIT(7)
#define DWMCI_INTMSK_RTO	BIT(8)
#define DWMCI_INTMSK_DRTO	BIT(9)
#define DWMCI_INTMSK_HTO	BIT(10)
#define DWMCI_INTMSK_FRUN	BIT(11)
#define DWMCI_INTMSK_HLE	BIT(12)
#define DWMCI_INTMSK_SBE	BIT(13)
#define DWMCI_INTMSK_ACD	BIT(14)
#define DWMCI_INTMSK_EBE	BIT(15)

/* Raw interrupt register */
#define DWMCI_DATA_ERR		(DWMCI_INTMSK_EBE | DWMCI_INTMSK_SBE | \
				 DWMCI_INTMSK_HLE | DWMCI_INTMSK_FRUN | \
				 DWMCI_INTMSK_EBE | DWMCI_INTMSK_DCRC)
#define DWMCI_DATA_TOUT		(DWMCI_INTMSK_HTO | DWMCI_INTMSK_DRTO)

/* CTRL register */
#define DWMCI_CTRL_RESET	BIT(0)
#define DWMCI_CTRL_FIFO_RESET	BIT(1)
#define DWMCI_CTRL_DMA_RESET	BIT(2)
#define DWMCI_DMA_EN		BIT(5)
#define DWMCI_CTRL_SEND_AS_CCSD	BIT(10)
#define DWMCI_IDMAC_EN		BIT(25)
#define DWMCI_RESET_ALL		(DWMCI_CTRL_RESET | DWMCI_CTRL_FIFO_RESET |\
				DWMCI_CTRL_DMA_RESET)

/* CMD register */
#define DWMCI_CMD_RESP_EXP	BIT(6)
#define DWMCI_CMD_RESP_LENGTH	BIT(7)
#define DWMCI_CMD_CHECK_CRC	BIT(8)
#define DWMCI_CMD_DATA_EXP	BIT(9)
#define DWMCI_CMD_RW		BIT(10)
#define DWMCI_CMD_SEND_STOP	BIT(12)
#define DWMCI_CMD_PRV_DAT_WAIT	BIT(13)
#define DWMCI_CMD_ABORT_STOP	BIT(14)
#define DWMCI_CMD_SEND_INITIALIZATION	BIT(15)
#define DWMCI_CMD_UPD_CLK	BIT(21)
#define DWMCI_CMD_USE_HOLD_REG	BIT(29)
#define DWMCI_CMD_START		BIT(31)

/* CLKENA register */
#define DWMCI_CLKEN_ENABLE	BIT(0)
#define DWMCI_CLKEN_LOW_PWR	BIT(16)

/* Card type register */
#define DWMCI_CTYPE_1BIT	0
#define DWMCI_CTYPE_4BIT	BIT(0)
#define DWMCI_CTYPE_8BIT	BIT(16)

/* Status register */
#define DWMCI_FIFO_EMPTY	BIT(2)
#define DWMCI_FIFO_FULL		BIT(3)
#define DWMCI_BUSY		BIT(9)
#define DWMCI_FIFO_MASK		0x1fff
#define DWMCI_FIFO_SHIFT	17

/* FIFOTH register */
#define MSIZE(x)		((x) << 28)
#define RX_WMARK(x)		((x) << 16)
#define TX_WMARK(x)		(x)
#define RX_WMARK_SHIFT		16
#define RX_WMARK_MASK		(0xfff << RX_WMARK_SHIFT)

#define DWMCI_IDMAC_OWN		BIT(31)
#define DWMCI_IDMAC_CH		BIT(4)
#define DWMCI_IDMAC_FS		BIT(3)
#define DWMCI_IDMAC_LD		BIT(2)

/* Bus Mode register */
#define DWMCI_BMOD_IDMAC_RESET	BIT(0)
#define DWMCI_BMOD_IDMAC_FB	BIT(1)
#define DWMCI_BMOD_IDMAC_EN	BIT(7)

/* UHS register */
#define DWMCI_DDR_MODE		BIT(16)

/* Internal IDMAC interrupt defines */
#define DWMCI_IDINTEN_RI	BIT(1)
#define DWMCI_IDINTEN_TI	BIT(0)
#define DWMCI_IDINTEN_MASK	(DWMCI_IDINTEN_TI | DWMCI_IDINTEN_RI)

/**
 * struct dwmci_idmac_regs - Offsets of IDMAC registers
 *
 * @dbaddrl:	Descriptor base address, lower 32 bits
 * @dbaddru:	Descriptor base address, upper 32 bits
 * @idsts:	Internal DMA status
 * @idinten:	Internal DMA interrupt enable
 * @dscaddrl:	IDMAC descriptor address, lower 32 bits
 * @dscaddru:	IDMAC descriptor address, upper 32 bits
 * @bufaddrl:	Current data buffer address, lower 32 bits
 * @bufaddru:	Current data buffer address, upper 32 bits
 */
struct dwmci_idmac_regs {
	u32 dbaddrl;
	u32 dbaddru;
	u32 idsts;
	u32 idinten;
	u32 dscaddrl;
	u32 dscaddru;
	u32 bufaddrl;
	u32 bufaddru;
};

/**
 * struct dwmci_host - Information about a designware MMC host
 *
 * @name:	Device name
 * @ioaddr:	Base I/O address of controller
 * @caps:	Capabilities - see MMC_MODE_...
 * @clock:	Current clock frequency (after internal divider), Hz
 * @bus_hz:	Bus speed in Hz, if @get_mmc_clk() is NULL
 * @dev_index:	Arbitrary device index for use by controller
 * @dev_id:	Arbitrary device ID for use by controller
 * @buswidth:	Bus width in bits (8 or 4)
 * @fifo_depth:	Depth of FIFO, bytes (or 0 for automatic detection)
 * @mmc:	Pointer to generic MMC structure for this device
 * @priv:	Private pointer for use by controller
 * @clksel:	(Optional) Platform function to run when speed/width is changed
 * @board_init:	(Optional) Platform function to run on init
 * @cfg:	Internal MMC configuration, for !CONFIG_BLK cases
 * @fifo_mode:	Use FIFO mode (not DMA) to read and write data
 * @dma_64bit_address: Whether DMA supports 64-bit address mode or not
 * @regs:	Registers that can vary for different DW MMC block versions
 */
struct dwmci_host {
	u8 sd_index;
	void *ioaddr;
	unsigned int caps;
	unsigned int clock;		/* sd_clk_out freq */
	uint bus_width;
	int ddr_mode;
	unsigned int bus_hz;	/* sd_clk_in freq */
	u32 fifo_depth;
	const struct dwmci_idmac_regs *regs;
	struct mmc_config *cfg;	/* provided configuration */
	uint card_caps;
	uint host_caps;
	uint ocr;
	char op_cond_pending;	/* 1 if we are waiting on an op_cond command */
	uint version;
	int high_capacity;
	uint dsr;
	uint dsr_imp;
	uint scr[2];
	uint csd[4];
	uint cid[4];
	ushort rca;
	u8 part_support;
	u8 part_attr;
	u8 wr_rel_set;
	u8 part_config;
	u8 gen_cmd6_time;	/* units: 10 ms */
	u8 part_switch_time;	/* units: 10 ms */
	uint has_init;
	bool clk_disable; /* true if the clock can be turned off */
	bool fifo_mode;
	enum bus_mode selected_mode; /* mode currently used */
	uint tran_speed;
	char init_in_progress;	/* 1 if we have done mmc_start_init() */
	uint read_bl_len;
	uint write_bl_len;
	uint erase_grp_size;	/* in 512-byte sectors */
	uint legacy_speed; /* speed for the legacy mode provided by the card */
	u8 *ext_csd;
	u64 capacity;
	bool can_trim;
	u64 capacity_user;
	u64 capacity_boot;
	u64 capacity_rpmb;
	u64 capacity_gp[4];
	u32 cardtype;		/* cardtype read from the MMC */
	u32	lba;		/* number of blocks */
	unsigned char hwpart;
	enum mmc_voltage signal_voltage;
	struct sd_ssr	ssr;	/* SD status register */

	/* add_by clark.zhao 2025_0602 */
	unsigned int src_clk_sel;			/* tx_phase_sel */
	unsigned int tx_phase_cfg;			/* tx_phase_cfg, cfg-ed */
	unsigned int rx_phase_shift_en;		/* just indicate rx-phase-en , should be cfg by tuning */
	unsigned int rx_delay_chain_en;		/* just indicate rx-phase-en , should be cfg by tuning */

	unsigned int sdc_internal_div;
	unsigned int sdc_clkout_inv;		/* sdc clkout_invert offset_0x114_bit[0] */
	unsigned int sdc_uhr;				/* sdc use_hold_register offset_0x2c_bit[29] */
};

static inline void dwmci_writel(struct dwmci_host *host, int reg, u32 val)
{
	writel(val, host->ioaddr + reg);
}

static inline void dwmci_writew(struct dwmci_host *host, int reg, u16 val)
{
	writew(val, host->ioaddr + reg);
}

static inline void dwmci_writeb(struct dwmci_host *host, int reg, u8 val)
{
	writeb(val, host->ioaddr + reg);
}

static inline u32 dwmci_readl(struct dwmci_host *host, int reg)
{
	return readl(host->ioaddr + reg);
}

static inline u16 dwmci_readw(struct dwmci_host *host, int reg)
{
	return readw(host->ioaddr + reg);
}

static inline u8 dwmci_readb(struct dwmci_host *host, int reg)
{
	return readb(host->ioaddr + reg);
}

/* Export the operations to drivers */



/* add_by clark.zhao 2025_0603 */
extern int sd_mmc_w_r_err_excpt(void);

extern void hc_sys_mmc_src_clk_sel(struct dwmci_host *host, u32 src_clk_sel);
extern void hc_sys_mmc_clk_disable(struct dwmci_host *host, u8 enable);
extern void hc_sys_mmc_module_reset_sel(struct dwmci_host *host, u8 sel);
extern void hc_sys_mmc_ldo_vol_sel(struct dwmci_host *host, u8 sel);
extern void hc_sys_mmc_ldo_mode_sel(struct dwmci_host *host, u8 sel);
extern void hc_sys_mmc_gpio_pinmux_sel(struct dwmci_host *host, u32 mfp_index);
extern void hc_sys_mmc_tx_drv_clk_phase_sel(struct dwmci_host *host, u32 sel);
extern void hc_sys_mmc_tx_drv_clk_inv_sel(struct dwmci_host *host, u32 sel);
extern void hc_sys_mmc_tx_drv_clk_dly_sel(struct dwmci_host *host, u32 sel);
extern void hc_sys_mmc_rx_sample_clk_phase_sel(struct dwmci_host *host, u32 sel);
extern void hc_sys_mmc_rx_sample_clk_inv_sel(struct dwmci_host *host, u32 sel);
extern void hc_sys_mmc_rx_sample_clk_dly_sel(struct dwmci_host *host, u32 sel);

extern int mmc_set_clock(struct dwmci_host *mmc, uint clock, bool disable);

extern int dwmci_set_internal_div(struct dwmci_host *host, u32 sdc_internal_div);
extern void dwmci_set_use_hold_register(struct dwmci_host *host, u32 sdc_uhr);

extern void dwmci_set_card_th_val(struct dwmci_host *host, u32 val);
extern void dwmci_set_card_th_tx_en(struct dwmci_host *host, u32 val);
extern void dwmci_set_card_th_rx_en(struct dwmci_host *host, u32 val);

extern void dwmci_set_buswidth(struct dwmci_host *host, u32 bus_width);

int dwmci_send_cmd(struct dwmci_host *host, struct mmc_cmd *cmd,
			  struct mmc_data *data);
int dwmci_init(struct dwmci_host *host);
int dwmci_set_ios(struct dwmci_host *host);


#endif	/* __CMD_DWMMC_HW_H */

