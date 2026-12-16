#include <stdint.h>
#include <unistd.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <getopt.h>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <linux/delay.h>
#include <kernel/lib/console.h>

#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <freertos/semphr.h>
#include <freertos/queue.h>
#include <kernel/lib/console.h>
#include <linux/sched.h>
#include "bouncebuf.h"

#include <hcuapi/iocbase.h>
#include "dw_mmc.h"


#define PAGE_SIZE 4096

/* Internal DMA Controller (IDMAC) descriptor for 32-bit addressing mode */
struct dwmci_idmac32 {
	u32 des0;	/* Control descriptor */
	u32 des1;	/* Buffer size */
	u32 des2;	/* Buffer physical address */
	u32 des3;	/* Next descriptor physical address */
} __aligned(ARCH_DMA_MINALIGN);

/* Register offsets for DW MMC blocks with 32-bit IDMAC */
static const struct dwmci_idmac_regs dwmci_idmac_regs32 = {
	.dbaddrl	= DWMCI_DBADDR,
	.idsts		= DWMCI_IDSTS,
	.idinten	= DWMCI_IDINTEN,
	.dscaddrl	= DWMCI_DSCADDR,
	.bufaddrl	= DWMCI_BUFADDR,
};

struct dw_mci_tuning_data {
	const u8 *blk_pattern;
	unsigned int blksz;
};

struct range_t {
	int start;
	int end; /* inclusive */
};

static const u8 tuning_blk_pattern_4bit[] = {
	0xff, 0x0f, 0xff, 0x00, 0xff, 0xcc, 0xc3, 0xcc, 0xc3, 0x3c, 0xcc,
	0xff, 0xfe, 0xff, 0xfe, 0xef, 0xff, 0xdf, 0xff, 0xdd, 0xff, 0xfb,
	0xff, 0xfb, 0xbf, 0xff, 0x7f, 0xff, 0x77, 0xf7, 0xbd, 0xef, 0xff,
	0xf0, 0xff, 0xf0, 0x0f, 0xfc, 0xcc, 0x3c, 0xcc, 0x33, 0xcc, 0xcf,
	0xff, 0xef, 0xff, 0xee, 0xff, 0xfd, 0xff, 0xfd, 0xdf, 0xff, 0xbf,
	0xff, 0xbb, 0xff, 0xf7, 0xff, 0xf7, 0x7f, 0x7b, 0xde,
};

static const u8 tuning_blk_pattern_8bit[] = {
	0xff, 0xff, 0x00, 0xff, 0xff, 0xff, 0x00, 0x00, 0xff, 0xff, 0xcc, 0xcc,
	0xcc, 0x33, 0xcc, 0xcc, 0xcc, 0x33, 0x33, 0xcc, 0xcc, 0xcc, 0xff, 0xff,
	0xff, 0xee, 0xff, 0xff, 0xff, 0xee, 0xee, 0xff, 0xff, 0xff, 0xdd, 0xff,
	0xff, 0xff, 0xdd, 0xdd, 0xff, 0xff, 0xff, 0xbb, 0xff, 0xff, 0xff, 0xbb,
	0xbb, 0xff, 0xff, 0xff, 0x77, 0xff, 0xff, 0xff, 0x77, 0x77, 0xff, 0x77,
	0xbb, 0xdd, 0xee, 0xff, 0xff, 0xff, 0xff, 0x00, 0xff, 0xff, 0xff, 0x00,
	0x00, 0xff, 0xff, 0xcc, 0xcc, 0xcc, 0x33, 0xcc, 0xcc, 0xcc, 0x33, 0x33,
	0xcc, 0xcc, 0xcc, 0xff, 0xff, 0xff, 0xee, 0xff, 0xff, 0xff, 0xee, 0xee,
	0xff, 0xff, 0xff, 0xdd, 0xff, 0xff, 0xff, 0xdd, 0xdd, 0xff, 0xff, 0xff,
	0xbb, 0xff, 0xff, 0xff, 0xbb, 0xbb, 0xff, 0xff, 0xff, 0x77, 0xff, 0xff,
	0xff, 0x77, 0x77, 0xff, 0x77, 0xbb, 0xdd, 0xee,
};



/**
 * wait_for_bit_x()	waits for bit set/cleared in register
 *
 * Function polls register waiting for specific bit(s) change
 * (either 0->1 or 1->0). It can fail under two conditions:
 * - Timeout
 * - User interaction (CTRL-C)
 * Function succeeds only if all bits of masked register are set/cleared
 * (depending on set option).
 *
 * @param reg		Register that will be read (using read_x())
 * @param mask		Bit(s) of register that must be active
 * @param set		Selects wait condition (bit set or clear)
 * @param timeout_ms	Timeout (in milliseconds)
 * @param breakable	Enables CTRL-C interruption
 * Return:		0 on success, -ETIMEDOUT or -EINTR on failure
 */

#define BUILD_WAIT_FOR_BIT(sfx, type, read)				\
									\
static inline int wait_for_bit_##sfx(const void *reg,			\
				     const type mask,			\
				     const bool set,			\
				     const unsigned int timeout_ms,	\
				     const bool breakable)		\
{									\
	type val;							\
	unsigned int timeout_cnt = timeout_ms*1000;				\
									\
	while (1) {							\
		val = read(reg);					\
									\
		if (!set)						\
			val = ~val;					\
									\
		if ((val & mask) == mask)				\
			return 0;					\
									\
		timeout_cnt--;				\
		if (timeout_cnt == 0) \
			break;					\
									\
		udelay(1);						\
		schedule();					\
	}								\
									\
	printf("%s: Timeout (reg=%p mask=%x wait_set=%i)\n", __func__,	\
	      reg, mask, set);						\
									\
	return -ETIMEDOUT;						\
}

BUILD_WAIT_FOR_BIT(le32, u32, readl)

int sd_mmc_w_r_err_excpt(void)
{
	while(1){
		;
	}
}

void hc_sys_mmc_src_clk_sel(struct dwmci_host *host, u32 src_clk_sel)
{
	u32 *reg;
	u32 tmp_val;
	u32 bit_offset;
	u32 bit_mask;

	if(host->sd_index == 0) {
		reg = H16XX_MMC_SRC_CLK_SEL_ADDR;
		bit_offset = 0;
		bit_mask = 0x7;
	} else {
		reg = H16XX_MMC_SRC_CLK_SEL_ADDR;
		bit_offset = 4;
		bit_mask = 0x7;
	}

	tmp_val = readl(reg);
	tmp_val &= ~(bit_mask << bit_offset);
	tmp_val |= ((src_clk_sel) << bit_offset);
	writel(tmp_val, reg);

	printf("setup source clock"
		" :0x%x (0x0:99MHZ 0x1:198Mhz 0x2:297Mhz 0x3:396Mhz 0x4:238Mhz 0x5:170Mhz 0x6:132Mhz 0x7:24Mhz)\n",
		(src_clk_sel));
}


/* mod_by clark.zhao 2025_0521 */
void hc_sys_mmc_clk_disable(struct dwmci_host *host, u8 disable)
{
	u32 *reg;
	u32 tmp_val;
	u32 bit_offset;

	if(host->sd_index == 0) {
		reg = H16XX_MMC_GATE_EN_ADDR;
		bit_offset = 1;
	} else {
		reg = H16XX_MMC_GATE_EN_ADDR;
		bit_offset = 2;
	}
	tmp_val = readl(reg);

	if (disable == 0) {	//origin is wrong, mod clark.zhao
		tmp_val &= ~(1 << bit_offset);
	} else {
		tmp_val |= (1 << bit_offset);
	}
	writel(tmp_val, reg);
}

void hc_sys_mmc_module_reset_sel(struct dwmci_host *host, u8 sel)
{
	u32 *reg;
	u32 tmp_val;
	u32 bit_offset;

	if(host->sd_index == 0) {
		reg = H16XX_MMC_MODULE_RESET_ADDR;
		bit_offset = 18;
	} else {
		reg = H16XX_MMC_MODULE_RESET_ADDR;
		bit_offset = 26;
	}
	tmp_val = readl(reg);
	tmp_val &= ~(1 << bit_offset);
	tmp_val |= (sel << bit_offset);
	writel(tmp_val, reg);
}

void hc_sys_mmc_ldo_vol_sel(struct dwmci_host *host, u8 sel)
{
	u32 *reg;
	u32 tmp_val;
	u32 bit_offset;

	if(host->sd_index == 0) {
		reg = H16XX_MMC_LDO_CTL_REG_ADDR;
		bit_offset = 28;

		tmp_val = readl(reg);
		tmp_val &= ~(0x3 << bit_offset);
		tmp_val |= (sel << bit_offset);
		writel(tmp_val, reg);		
	} else {
		;
	}	
}

void hc_sys_mmc_ldo_mode_sel(struct dwmci_host *host, u8 sel)
{
	u32 *reg;
	u32 tmp_val;
	u32 bit_offset;

	if(host->sd_index == 0) {
		reg = H16XX_MMC_LDO_CTL_REG_ADDR;
		bit_offset = 24;

		tmp_val = readl(reg);
		tmp_val &= ~(0x3 << bit_offset);
		tmp_val |= (sel << bit_offset);
		writel(tmp_val, reg);		
	} else {
		;
	}	
}

u32 hc_sys_mmc_get_pkg_bond_inf(struct dwmci_host *host)
{
	u32 *reg;
	u32 tmp_val = 0;
	u32 bit_offset = 0;

	if(host->sd_index == 0) {
		;
	} else {
		reg = H17XX_CHIPID_VER;
		bit_offset = 1;
		tmp_val = readl(reg);
	}	

	tmp_val = (tmp_val & (1<<bit_offset)) >> bit_offset;
	printf("sdmmc%d get chipid bond[10]: %d \n", host->sd_index, tmp_val);

	return tmp_val;
}

void hc_sys_mmc_gpio_pinmux_sel(struct dwmci_host *host, u32 mfp_index)
{
	u32 *reg;
	u32 tmp_val;
	
	if(host->sd_index == 0) {

		printf("sdmmc0 gpio t0~t5 fun, cfg \n");

		/* gpio-t0~t5 fun1 */
		reg = H16XX_MMC_T0_T3_PINMUX_ADDR;
		tmp_val = 0xf9f9f9f9;
		writel(tmp_val, reg);
		reg = H16XX_MMC_T4_T7_PINMUX_ADDR;
		tmp_val = readl(reg);
		tmp_val &= ~(0xff | 0xff << 8 | 0xff << 16);
		tmp_val |= 0xf9f9f9;
		writel(tmp_val, reg);
	
	} else {
		if (mfp_index == 0) {

			printf("sdmmc1 gpio b16~b25 fun, cfg \n");

			/* gpio-b16~b25 fun3 */
			/* mod_by clark.zhao 2025-0619 */
			reg = H17XX_GPIOB_REG4_ADDR;
			tmp_val = 0x03030303;
			writel(tmp_val, reg);

			reg = H17XX_GPIOB_REG5_ADDR;
			tmp_val = 0x03030303;
			writel(tmp_val, reg);
						
			reg = H17XX_GPIOB_REG6_ADDR;
			tmp_val = readl(reg);
			tmp_val &= ~(0xffff);
			tmp_val |= 0x0303;
			writel(tmp_val, reg);
		} else {

			printf("sdmmc1 gpio t13~t22 fun, cfg \n");
			//pinmux 的说明？？
			/* gpio-t13~t22 fun3 */
			/* mod_by clark.zhao 2025-0619 */
			reg = H17XX_GPIOT_REG3_ADDR;
			tmp_val = readl(reg);
			tmp_val &= ~(0xffffff00);
			tmp_val |= 0x03030300;
			writel(tmp_val, reg);

			reg = H17XX_GPIOT_REG4_ADDR;
			tmp_val = 0x03030303;
			writel(tmp_val, reg);
						
			reg = H17XX_GPIOT_REG5_ADDR;
			tmp_val = readl(reg);
			tmp_val &= ~(0x00ffffff);
			tmp_val |= 0x00030303;
			writel(tmp_val, reg);
		}
	}	
}

void hc_sys_mmc_gpio_sd_clk_pad_drv_sel(struct dwmci_host *host, u32 mfp_index, u32 pad_drv)
{
	u32 *reg;
	u32 tmp_val;
	
	// reg = H16XX_MMC_T0_T3_PINMUX_ADDR;
	// tmp_val = 0xf9f9f9f9;
	// writel(tmp_val, reg);
	// reg = H16XX_MMC_T4_T7_PINMUX_ADDR;
	// tmp_val = readl(reg);
	// tmp_val &= ~(0xff | 0xff << 8 | 0xff << 16);
	// tmp_val |= 0xf9f9f9;
	// writel(tmp_val, reg);

	if(host->sd_index == 0) {
		/* gpio-t0~t5 fun1 */
		// tbd, spec not-ready 2025-0604
	
	} else {
		if (mfp_index == 0) {
			/* gpio-b16~b25 fun3 */
			// tbd, spec not-ready 2025-0604
		} else {
			/* gpio-t13~t22 fun3 */
			// tbd, spec not-ready 2025-0604
		}
	}	
}

void hc_sys_mmc_gpio_sd_cmd_data_pad_drv_sel(struct dwmci_host *host, u32 mfp_index, u32 pad_drv)
{
	u32 *reg;
	u32 tmp_val;
	
	if(host->sd_index == 0) {
		/* gpio-t0~t5 fun1 */
		// tbd, spec not-ready 2025-0604
	
	} else {
		if (mfp_index == 0) {
			/* gpio-b16~b25 fun3 */
			// tbd, spec not-ready 2025-0604
		} else {
			/* gpio-t13~t22 fun3 */
			// tbd, spec not-ready 2025-0604
		}
	}	
}

void hc_sys_mmc_gpio_sd_cmd_data_pull_up_sel(struct dwmci_host *host, u32 mfp_index, u32 pull_up)
{
	u32 *reg;
	u32 tmp_val;
	
	if(host->sd_index == 0) {
		/* gpio-t0~t5 fun1 */
		// tbd, spec not-ready 2025-0604
	
	} else {
		if (mfp_index == 0) {
			/* gpio-b16~b25 fun3 */
			// tbd, spec not-ready 2025-0604
		} else {
			/* gpio-t13~t22 fun3 */
			// tbd, spec not-ready 2025-0604
		}
	}	
}

void hc_sys_mmc_tx_drv_clk_phase_sel(struct dwmci_host *host, u32 sel)
{
	u32 *reg;
	u32 tmp_val;
	u32 bit_offset;

	if(host->sd_index == 0) {
		reg = H16XX_MMC0_CLK_SEL_ADDR;
		bit_offset = 14;
	} else {
		reg = H16XX_MMC1_CLK_SEL_ADDR;
		bit_offset = 14;
	}

	tmp_val = readl(reg);
	tmp_val &= ~(0x3 << bit_offset);
	tmp_val |= (sel << bit_offset);
	writel(tmp_val, reg);
}

void hc_sys_mmc_tx_drv_clk_inv_sel(struct dwmci_host *host, u32 sel)
{
	u32 *reg;
	u32 tmp_val;
	u32 bit_offset;

	if(host->sd_index == 0) {
		reg = H16XX_MMC0_CLK_SEL_ADDR;
		bit_offset = 13;
	} else {
		reg = H16XX_MMC1_CLK_SEL_ADDR;
		bit_offset = 13;
	} 

	tmp_val = readl(reg);
	tmp_val &= ~(0x1 << bit_offset);
	tmp_val |= (sel << bit_offset);

	writel(tmp_val, reg);
}

void hc_sys_mmc_tx_drv_clk_dly_sel(struct dwmci_host *host, u32 sel)
{
	u32 *reg;
	u32 tmp_val;
	u32 bit_offset;

	if(host->sd_index == 0) {
		reg = H16XX_MMC0_CLK_SEL_ADDR;
		bit_offset = 8;
	} else {
		reg = H16XX_MMC1_CLK_SEL_ADDR;
		bit_offset = 8;
	} 

	tmp_val = readl(reg);
	tmp_val &= ~(0x1f << bit_offset);
	tmp_val |= (sel << bit_offset);

	writel(tmp_val, reg);
}

void hc_sys_mmc_rx_sample_clk_phase_sel(struct dwmci_host *host, u32 sel)
{
	u32 *reg;
	u32 tmp_val;
	u32 bit_offset;

	if(host->sd_index == 0) {
		reg = H16XX_MMC0_CLK_SEL_ADDR;
		bit_offset = 6;
	} else {
		reg = H16XX_MMC1_CLK_SEL_ADDR;
		bit_offset = 6;
	} 

	tmp_val = readl(reg);
	tmp_val &= ~(0x3 << bit_offset);
	tmp_val |= (sel << bit_offset);

	writel(tmp_val, reg);
}

void hc_sys_mmc_rx_sample_clk_inv_sel(struct dwmci_host *host, u32 sel)
{
	u32 *reg;
	u32 tmp_val;
	u32 bit_offset;

	if(host->sd_index == 0) {
		reg = H16XX_MMC0_CLK_SEL_ADDR;
		bit_offset = 5;
	} else {
		reg = H16XX_MMC1_CLK_SEL_ADDR;
		bit_offset = 5;
	} 

	tmp_val = readl(reg);
	tmp_val &= ~(0x1 << bit_offset);
	tmp_val |= (sel << bit_offset);

	writel(tmp_val, reg);
}

void hc_sys_mmc_rx_sample_clk_dly_sel(struct dwmci_host *host, u32 sel)
{
	u32 *reg;
	u32 tmp_val;
	u32 bit_offset;

	if(host->sd_index == 0) {
		reg = H16XX_MMC0_CLK_SEL_ADDR;
		bit_offset = 0;
	} else {
		reg = H16XX_MMC1_CLK_SEL_ADDR;
		bit_offset = 0;
	} 

	tmp_val = readl(reg);
	tmp_val &= ~(0x1f << bit_offset);
	tmp_val |= (sel << bit_offset);

	writel(tmp_val, reg);
}

static int dwmci_wait_reset(struct dwmci_host *host, u32 value)
{
	unsigned long timeout = 1000;
	u32 ctrl;

	dwmci_writel(host, DWMCI_CTRL, value);

	while (timeout--) {
		ctrl = dwmci_readl(host, DWMCI_CTRL);
		if (!(ctrl & DWMCI_RESET_ALL))
			return 1;
	}
	return 0;
}

static void dwmci_wait_while_busy(struct dwmci_host *host, struct mmc_cmd *cmd)
{
	unsigned int timeout = 250; /* 2msec */
	ulong start;

	while (dwmci_readl(host, DWMCI_STATUS) & DWMCI_BUSY) {
		usleep(2000);
		timeout--;
		if (timeout == 0) {
			printf("%s: Timeout on data busy, continue anyway\n",
			      __func__);
		}
	}
}

static void dwmci_set_idma_desc32(struct dwmci_idmac32 *desc, u32 control,
				  u32 buf_size, u32 buf_addr)
{
	phys_addr_t desc_phys = virt_to_phys(desc);
	u32 next_desc_phys = desc_phys + sizeof(struct dwmci_idmac32);

	desc->des0 = control;
	desc->des1 = buf_size;
	desc->des2 = buf_addr;
	desc->des3 = next_desc_phys;
}

static void dwmci_prepare_desc(struct dwmci_host *host, struct mmc_data *data,
			       void *cur_idmac, void *bounce_buffer)
{
	struct dwmci_idmac32 *desc32 = cur_idmac;
	ulong data_start, data_end = 0,data_end_align;
	unsigned int blk_cnt, i;

	data_start = (ulong)cur_idmac;
	blk_cnt = data->blocks;

	for (i = 0;; i++) {
		phys_addr_t buf_phys = virt_to_phys(bounce_buffer);
		unsigned int flags, cnt;

		flags = DWMCI_IDMAC_OWN | DWMCI_IDMAC_CH;
		if (i == 0)
			flags |= DWMCI_IDMAC_FS;
		if (blk_cnt <= 8) {
			flags |= DWMCI_IDMAC_LD;
			cnt = data->blocksize * blk_cnt;
		} else {
			cnt = data->blocksize * 8;
		}

		{
			dwmci_set_idma_desc32(desc32, flags, cnt,
					      buf_phys + i * PAGE_SIZE);
			desc32++;
		}

		if (blk_cnt <= 8)
			break;
		blk_cnt -= 8;
	}

	data_end = (ulong)desc32;
	//need cache flush
	//flush_dcache_range(data_start, roundup(data_end, ARCH_DMA_MINALIGN));
	data_end_align = roundup(data_end, ARCH_DMA_MINALIGN);
	cache_flush((void *)data_start, (unsigned int)(data_end_align - data_start));
}

static void dwmci_prepare_data(struct dwmci_host *host, struct mmc_data *data,
			       void *cur_idmac, void *bounce_buffer)
{
	const u32 idmacl = virt_to_phys(cur_idmac) & 0xffffffff;
	const u32 idmacu = (u64)virt_to_phys(cur_idmac) >> 32;
	unsigned long ctrl;

	dwmci_wait_reset(host, DWMCI_CTRL_FIFO_RESET);

	/* Clear IDMAC interrupt */
	dwmci_writel(host, host->regs->idsts, 0xffffffff);

	dwmci_writel(host, host->regs->dbaddrl, idmacl);

	dwmci_prepare_desc(host, data, cur_idmac, bounce_buffer);

	ctrl = dwmci_readl(host, DWMCI_CTRL);
	ctrl |= DWMCI_IDMAC_EN | DWMCI_DMA_EN;
	dwmci_writel(host, DWMCI_CTRL, ctrl);

	ctrl = dwmci_readl(host, DWMCI_BMOD);
	ctrl |= DWMCI_BMOD_IDMAC_FB | DWMCI_BMOD_IDMAC_EN;
	dwmci_writel(host, DWMCI_BMOD, ctrl);

	dwmci_writel(host, DWMCI_BLKSIZ, data->blocksize);
	dwmci_writel(host, DWMCI_BYTCNT, data->blocksize * data->blocks);
}
				   
static int dwmci_set_transfer_mode(struct dwmci_host *host,
				  struct mmc_data *data)
{
	unsigned long mode;

	mode = DWMCI_CMD_DATA_EXP;
	if (data->flags & MMC_DATA_WRITE)
		mode |= DWMCI_CMD_RW;

	return mode;
}

static int dwmci_fifo_ready(struct dwmci_host *host, u32 bit, u32 *len)
{
	u32 timeout = 20000;

	*len = dwmci_readl(host, DWMCI_STATUS);
	while (--timeout && (*len & bit)) {
		udelay(200);
		*len = dwmci_readl(host, DWMCI_STATUS);
	}

	if (!timeout) {
		printf("%s: FIFO underflow timeout\n", __func__);
		return -ETIMEDOUT;
	}

	return 0;
}

static int dwmci_dma_transfer(struct dwmci_host *host, uint flags,
			      struct bounce_buffer *bbstate)
{
	int ret;
	u32 mask, ctrl;

	printf("[%s][%d] run here \n", __func__, __LINE__);

	if (flags == MMC_DATA_READ)
		mask = DWMCI_IDINTEN_RI;
	else
		mask = DWMCI_IDINTEN_TI;
	
	ret = wait_for_bit_le32(host->ioaddr + host->regs->idsts, mask, true,
				1000, false);
	if (ret)
		printf("%s: DWMCI_IDINTEN mask 0x%x timeout\n", __func__, mask);

	/* Clear interrupts */
	dwmci_writel(host, host->regs->idsts, DWMCI_IDINTEN_MASK);

	ctrl = dwmci_readl(host, DWMCI_CTRL);
	ctrl &= ~DWMCI_DMA_EN;
	dwmci_writel(host, DWMCI_CTRL, ctrl);

	bounce_buffer_stop(bbstate);
	return ret;
}


/* 该函数禁止被优化 */
void __attribute__((optimize("O0"))) delay_awhile(void) {

	u32 temp = 0;
	while(1) {
		temp++;
		if(temp > 0x0010){
			break;
		}
	}

	// printf(".\n");
}

static int dwmci_data_transfer(struct dwmci_host *host, struct mmc_data *data)
{
	int ret = 0;
	u32 timeout, mask, size, i, len = 0;
	u32 *buf = NULL;
	u32 time_cnt = 0;
	size = data->blocksize * data->blocks;
	if (data->flags == MMC_DATA_READ)
		buf = (unsigned int *)data->dest;
	else
		buf = (unsigned int *)data->src;

	time_cnt = H16XX_DATA_TIMEOUT_CNT;
	size /= 4;

	printf("[%s][%d] run here \n", __func__, __LINE__);

	for (;;) {
		mask = dwmci_readl(host, DWMCI_RINTSTS);

		/* Error during data transfer */
		if (mask & (DWMCI_DATA_ERR | DWMCI_DATA_TOUT)) {
			printf("%s %d: DATA ERROR! mask=0x%x\n", __func__, __LINE__, mask);
			ret = -EINVAL;
			break;
		}
		
		if (host->fifo_mode && size) {

			printf("[%s][%d] run here \n", __func__, __LINE__);

			len = 0;
			if (data->flags == MMC_DATA_READ &&
				(mask & (DWMCI_INTMSK_RXDR | DWMCI_INTMSK_DTO))) {
				dwmci_writel(host, DWMCI_RINTSTS,
							mask & (DWMCI_INTMSK_RXDR |
								DWMCI_INTMSK_DTO));
				while (size) {
					ret = dwmci_fifo_ready(host,
							DWMCI_FIFO_EMPTY,
							&len);
					if (ret < 0)
						break;

					len = (len >> DWMCI_FIFO_SHIFT) &
							DWMCI_FIFO_MASK;
					len = min(size, len);
					for (i = 0; i < len; i++) {
						*buf++ =
						dwmci_readl(host, DWMCI_DATA);

						#ifdef SDMMC_data_trans_wait
						/* add_by clark.zhao 2025_0624 for debug */
						delay_awhile();
						#endif
					}

					size = size > len ? (size - len) : 0;
				}
			} else if (data->flags == MMC_DATA_WRITE &&
					(mask & DWMCI_INTMSK_TXDR)) {
				while (size) {
					ret = dwmci_fifo_ready(host,
							DWMCI_FIFO_FULL,
							&len);
					if (ret < 0)
						break;

					len = host->fifo_depth - ((len >>
							DWMCI_FIFO_SHIFT) &
							DWMCI_FIFO_MASK);
					len = min(size, len);
					for (i = 0; i < len; i++) {
						dwmci_writel(host, DWMCI_DATA,*buf++);

						#ifdef SDMMC_data_trans_wait
						/* add_by clark.zhao 2025_0624 for debug */
						delay_awhile();
						#endif
					}
						
					size = size > len ? (size - len) : 0;
				}
				dwmci_writel(host, DWMCI_RINTSTS,
							DWMCI_INTMSK_TXDR);
			}
		}

		/* Data arrived correctly */
		if (mask & DWMCI_INTMSK_DTO) {
			printf("%s %d: data transfer over !\n", __func__, __LINE__);
			ret = 0;

			/* check again: add by clark.zhao */
			mask = dwmci_readl(host, DWMCI_RINTSTS);
			printf("%s %d: check_int_pd_again mask=0x%x\n", __func__, __LINE__, mask);

			break;
		}

		/* Check for timeout */
		usleep(2000);
		time_cnt--;
		if (time_cnt == 0) {
			printf("%s %d: Timeout waiting for data!\n", __func__, __LINE__);
			ret = -ETIMEDOUT;
			break;
		}
	}

	dwmci_writel(host, DWMCI_RINTSTS, mask);

	return ret;
}

static int dwmci_send_cmd_common(struct dwmci_host *host, struct mmc_cmd *cmd,
				 struct mmc_data *data, void *cur_idmac)
{
	int ret = 0, flags = 0, i;
	u32 temp;
#ifdef FPGA
	u32 retry = 100000*10;
#else
	u32 retry = 100000;
#endif

	u32 mask;
	struct bounce_buffer bbstate;
	u32 rsp_index;

	dwmci_wait_while_busy(host, cmd);
	dwmci_writel(host, DWMCI_RINTSTS, DWMCI_INTMSK_ALL); /* clear intr-pd */

	if (data) {

		/* 
		* Defensive programming  
		* check fifo is empty or not, if trans data.
		* add_by clark.zhao 2025_0624
		*/
		temp = dwmci_readl(host, DWMCI_STATUS);
		temp = (temp & 0x3ffe0000) >> 17;
		if(temp){ 
			printf("%s %d: fifo_cnt is %d \n", __func__, __LINE__, temp);
		}

		if (host->fifo_mode) {
			dwmci_writel(host, DWMCI_BLKSIZ, data->blocksize);
			dwmci_writel(host, DWMCI_BYTCNT,
				     data->blocksize * data->blocks);
			dwmci_wait_reset(host, DWMCI_CTRL_FIFO_RESET);
		} else {
			if (data->flags == MMC_DATA_READ) {
				ret = bounce_buffer_start(&bbstate,
						(void *)data->dest,
						data->blocksize *
						data->blocks, GEN_BB_WRITE);
			} else {
				ret = bounce_buffer_start(&bbstate,
						(void *)data->src,
						data->blocksize *
						data->blocks, GEN_BB_READ);
			}

			if (ret)
				return ret;
		
			dwmci_prepare_data(host, data, cur_idmac,
					   bbstate.bounce_buffer);
		}

		/* add card_th cfg by clark.zhao  */
		dwmci_set_card_th_val(host, data->blocksize);
#ifndef SDMMC_card_th_enable		
		dwmci_set_card_th_tx_en(host, 0);
		dwmci_set_card_th_rx_en(host, 0);
#else
		dwmci_set_card_th_tx_en(host, 1);	//write card-th en, 
		dwmci_set_card_th_rx_en(host, 1);	//read card-th en, must set in sd3.0 mode; clk can't be stop in frame;
#endif
	}

	dwmci_writel(host, DWMCI_CMDARG, cmd->cmdarg);

	if (data)
		flags = dwmci_set_transfer_mode(host, data);

	if ((cmd->resp_type & MMC_RSP_136) && (cmd->resp_type & MMC_RSP_BUSY))
		return -EBUSY;

	if (cmd->cmdidx == MMC_CMD_STOP_TRANSMISSION)
		flags |= DWMCI_CMD_ABORT_STOP;
	else
		flags |= DWMCI_CMD_PRV_DAT_WAIT;

	/* add_by clark.zhao 2025_0520*/
	if (cmd->cmdidx ==  MMC_CMD_GO_IDLE_STATE)
		flags |= DWMCI_CMD_SEND_INITIALIZATION;

	if (cmd->resp_type & MMC_RSP_PRESENT) {
		flags |= DWMCI_CMD_RESP_EXP;
		if (cmd->resp_type & MMC_RSP_136)
			flags |= DWMCI_CMD_RESP_LENGTH;
	}

	if (cmd->resp_type & MMC_RSP_CRC)
		flags |= DWMCI_CMD_CHECK_CRC;

	/* 
	 * DWMCI_CMD_USE_HOLD_REG will be controlled by mmc_set_clock.check mmc_clk_cfg_table for more detail
	 * mod_by clark.zhao 2025_0605 
	 */
	// flags |= cmd->cmdidx | DWMCI_CMD_START | DWMCI_CMD_USE_HOLD_REG;
	flags |= cmd->cmdidx | DWMCI_CMD_START;

	//check int_pd before start cmd
#ifdef SDMMC_DEBUG_PRINT	
	mask = dwmci_readl(host, DWMCI_RINTSTS);
	// printf("Sending CMD%d, before cmd int status is %x \n", cmd->cmdidx , mask);
	printf("Sending CMD%d \n", cmd->cmdidx);
#endif

	dwmci_writel(host, DWMCI_CMD, flags);

	for (i = 0; i < retry; i++) {
		mask = dwmci_readl(host, DWMCI_RINTSTS);
		if (mask & DWMCI_INTMSK_CDONE) {
			if (!data) {
				// dwmci_writel(host, DWMCI_RINTSTS, mask);
			}
			break;
		}
	}

	if (i == retry) {
		printf("%s, %d: SW Timeout, int_pd is : %x \n", __func__, __LINE__, mask);
		return -ETIMEDOUT;
	}

	if (mask & DWMCI_INTMSK_RTO) {
		/*
		 * Timeout here is not necessarily fatal. (e)MMC cards
		 * will splat here when they receive CMD55 as they do
		 * not support this command and that is exactly the way
		 * to tell them apart from SD cards. Thus, this output
		 * below shall be printf(). eMMC cards also do not favor
		 * CMD8, please keep that in mind.
		 */
		printf("%s, %d: Response Timeout\n", __func__, __LINE__);
		return -ETIMEDOUT;
	} else if (mask & DWMCI_INTMSK_RE) {
		if (cmd->resp_type & MMC_RSP_136) {
			/*  
			 * add_by clark.zhao 2025_0520 
			 * if 136bit r2, the rsp_index must be 0x3f, bootrom just ignore 
			 */
			rsp_index = (dwmci_readl(host, DWMCI_STATUS) & (0x3f<<11)) >> 11 ;
			if (0x3f != rsp_index) {
				printf("%s, %d: R2 Response index not 0x3f Error\n", __func__, __LINE__);
				return -EIO;
			}
		} else if ( (cmd->cmdidx == SD_CMD_APP_SEND_OP_COND) || (cmd->cmdidx == MMC_CMD_SEND_OP_COND)) {
		    /*  
			 * add_by clark.zhao 2025_0704
			 * if sd-acmd41 or emmc-cmd1, r3 the rsp_index must be 0x3f
			 */
			rsp_index = (dwmci_readl(host, DWMCI_STATUS) & (0x3f<<11)) >> 11 ;
			if (0x3f != rsp_index) {
				printf("%s, %d: R3 Response index not 0x3f Error\n", __func__, __LINE__);
				return -EIO;
			}
		} else {
			printf("%s, %d: Response Error\n", __func__, __LINE__);
			printf("mask is : %x\n", mask);		/* add_by clark.zhao for debug*/
			return -EIO;
		}
	} else if ((cmd->resp_type & MMC_RSP_CRC) &&
		   (mask & DWMCI_INTMSK_RCRC)) {
		printf("%s, %d: Response CRC Error\n", __func__, __LINE__);
		return -EIO;
	}

	if (cmd->resp_type & MMC_RSP_PRESENT) {
		if (cmd->resp_type & MMC_RSP_136) {
			cmd->response[0] = dwmci_readl(host, DWMCI_RESP3);
			cmd->response[1] = dwmci_readl(host, DWMCI_RESP2);
			cmd->response[2] = dwmci_readl(host, DWMCI_RESP1);
			cmd->response[3] = dwmci_readl(host, DWMCI_RESP0);
		} else {
			cmd->response[0] = dwmci_readl(host, DWMCI_RESP0);
		}
	}
	udelay(1000);
	if (data) {
		ret = dwmci_data_transfer(host, data);
		if(ret) { /* add_by clark.zhao , return if err */
			return -EIO; 
		}

		printf("[%s][%d] run here \n", __func__, __LINE__);

		if (!host->fifo_mode)
			ret = dwmci_dma_transfer(host, data->flags, &bbstate);
	}

	udelay(100);

	return ret;
}
				 
int dwmci_send_cmd(struct dwmci_host *host, struct mmc_cmd *cmd,
			  struct mmc_data *data)
{
	const unsigned int buf_size = data ? DIV_ROUND_UP(data->blocks, 8) : 0;

	ALLOC_CACHE_ALIGN_BUFFER(struct dwmci_idmac32, idmac, buf_size);
	return dwmci_send_cmd_common(host, cmd, data, idmac);
}

static int dwmci_control_clken(struct dwmci_host *host, bool on)
{
#ifndef SDMMC_CLK_AlWAYS_ON
	const u32 val = on ? DWMCI_CLKEN_ENABLE | DWMCI_CLKEN_LOW_PWR : 0;
#else
	const u32 val = on ? DWMCI_CLKEN_ENABLE : 0;
#endif	

	const u32 cmd_only_clk = DWMCI_CMD_PRV_DAT_WAIT | DWMCI_CMD_UPD_CLK;
	int timeout = 10000;
	u32 status;

	dwmci_writel(host, DWMCI_CLKENA, val);

	/* Inform CIU */
	dwmci_writel(host, DWMCI_CMD, DWMCI_CMD_START | cmd_only_clk);
	do {
		status = dwmci_readl(host, DWMCI_CMD);
		if (timeout-- < 0) {
			printf("%s, %d: Timeout!\n", __func__, __LINE__);
			return -ETIMEDOUT;
		}
	} while (status & DWMCI_CMD_START);

	return 0;
}

/*
 * Update the clock divider.
 *
 * To prevent a clock glitch keep the clock stopped during the update of
 * clock divider and clock source.
 */
static int dwmci_update_div(struct dwmci_host *host, u32 div)
{
	int ret;

	/* Disable clock */
	ret = dwmci_control_clken(host, false);
	if (ret)
		return ret;

	/* Set clock to desired speed */
	dwmci_writel(host, DWMCI_CLKDIV, div);
	dwmci_writel(host, DWMCI_CLKSRC, 0);

	/* Enable clock */
	return dwmci_control_clken(host, true);
}

int dwmci_set_internal_div(struct dwmci_host *host, u32 sdc_internal_div)
{
	u32 ret;
	u32 div;

	/* decode div to register seting div */
	if (sdc_internal_div == 1)
		div = 0; /* bypass mode */
	else
		div = (sdc_internal_div) /2 ;

	ret = dwmci_update_div(host, div);
	if (ret)
		return ret;

	printf("sdc internal div is:%d, clk is %d \n", sdc_internal_div, host->clock);
	return 0;
}

void dwmci_set_use_hold_register(struct dwmci_host *host, u32 sdc_uhr)
{
	u32 uhr, regs;

	regs = dwmci_readl(host, DWMCI_CMD);
	if (sdc_uhr)
		regs |= DWMCI_CMD_USE_HOLD_REG;
	else
		regs &= ~DWMCI_CMD_USE_HOLD_REG;
	dwmci_writel(host, DWMCI_CMD, regs);
}

/* 0x100 register */
void dwmci_set_card_th_val(struct dwmci_host *host, u32 val)
{
	u32 uhr, regs;

	regs = dwmci_readl(host, DWMCI_CARD_TH);
	regs &= ~(0xfff << DWMCI_CARD_TH_VAL_offset);
	regs |= val <<DWMCI_CARD_TH_VAL_offset;
	dwmci_writel(host, DWMCI_CARD_TH, regs);
}

void dwmci_set_card_th_tx_en(struct dwmci_host *host, u32 val)
{
	u32 uhr, regs;

	regs = dwmci_readl(host, DWMCI_CARD_TH);
	regs &= ~(1 << DWMCI_CARD_TH_TX_EN_offset);
	regs |= val <<DWMCI_CARD_TH_TX_EN_offset;
	dwmci_writel(host, DWMCI_CARD_TH, regs);
}

void dwmci_set_card_th_rx_en(struct dwmci_host *host, u32 val)
{
	u32 uhr, regs;

	regs = dwmci_readl(host, DWMCI_CARD_TH);
	regs &= ~(1 << DWMCI_CARD_TH_RX_EN_offset);
	regs |= val <<DWMCI_CARD_TH_RX_EN_offset;
	dwmci_writel(host, DWMCI_CARD_TH, regs);
}

void dwmci_set_clkout_invert(struct dwmci_host *host, u32 val)
{
	u32 uhr, regs;

	regs = dwmci_readl(host, DWMCI_CCLKCTRL);
	if (val)
		regs |= DWMCI_CCLKCTRL_CLKOUT_INVERT;
	else
		regs &= ~DWMCI_CCLKCTRL_CLKOUT_INVERT;
	dwmci_writel(host, DWMCI_CCLKCTRL, regs);
}

void dwmci_set_sample_clk_sel(struct dwmci_host *host, u32 val)
{
	u32 uhr, regs;

	regs = dwmci_readl(host, DWMCI_CCLKCTRL);
	if (val)
		regs |= DWMCI_CCLKCTRL_SAMPLE_CLK_SEL;
	else
		regs &= ~DWMCI_CCLKCTRL_SAMPLE_CLK_SEL;
	dwmci_writel(host, DWMCI_CCLKCTRL, regs);
}

void dwmci_set_buswidth(struct dwmci_host *host, u32 bus_width)
{
	u32 ctype, regs;

	host-> bus_width = bus_width;
	
	switch (bus_width) {
	case 8:
		printf("sdmmc%d bus-width 8-line cfg --------------------- \n", host->sd_index);
		ctype = DWMCI_CTYPE_8BIT;
		break;
	case 4:
		printf("sdmmc%d bus-width 4-line cfg ---------------------  \n", host->sd_index);
		ctype = DWMCI_CTYPE_4BIT;
		break;
	default:
		printf("sdmmc%d bus-width 1-line cfg ---------------------  \n", host->sd_index);
		ctype = DWMCI_CTYPE_1BIT;
		break;
	}
	dwmci_writel(host, DWMCI_CTYPE, ctype);
}

static void dwmci_set_ddr_mode(struct dwmci_host *host, u32 ddr_mode)
{
	u32 ctype, regs;

	regs = dwmci_readl(host, DWMCI_UHS_REG);
	if (ddr_mode)
		regs |= DWMCI_DDR_MODE;
	else
		regs &= ~DWMCI_DDR_MODE;
	dwmci_writel(host, DWMCI_UHS_REG, regs);
}

static void dwmci_init_fifo(struct dwmci_host *host)
{
	u32 fifo_thr, fifoth_val;

	if (!host->fifo_depth) {
		u32 fifo_size;

		/*
		 * Automatically detect FIFO depth from FIFOTH register.
		 * Power-on value of RX_WMark is FIFO_DEPTH-1.
		 */
		fifo_size = dwmci_readl(host, DWMCI_FIFOTH);
		fifo_size = ((fifo_size & RX_WMARK_MASK) >> RX_WMARK_SHIFT) + 1;
		host->fifo_depth = fifo_size;
	}

	fifo_thr = host->fifo_depth / 2;
	fifoth_val = MSIZE(0x2) | RX_WMARK(fifo_thr - 1) | TX_WMARK(fifo_thr);
	dwmci_writel(host, DWMCI_FIFOTH, fifoth_val);
}

static void dwmci_init_dma(struct dwmci_host *host)
{
	int addr_config;
	if (host->fifo_mode)
		return;
	
	addr_config = (dwmci_readl(host, DWMCI_HCON) >> 27) & 0x1;
	if (addr_config == 1) {
		printf("%s: IDMAC supports 64-bit address mode,ERROR...\n", __func__);
	} else {
		//host->dma_64bit_address = false;
		host->regs = &dwmci_idmac_regs32;
		printf("%s: IDMAC supports 32-bit address mode\n", __func__);
	}

	dwmci_writel(host, host->regs->idinten, DWMCI_IDINTEN_MASK);
}

static int dwmci_hc1600_switch_voltage(struct dwmci_host *mmc)
{
	u32 tmp_val, uhs = 0;
	u32 *reg;
	reg = H16XX_MMC_LDO_CTL_REG_ADDR;
	tmp_val = readl(reg);
	if (mmc->signal_voltage == MMC_SIGNAL_VOLTAGE_180) {
		tmp_val &= ~(0x3 << 24);
		tmp_val &= ~(0x3 << 28);
		tmp_val |= (0x2 << 24); // bit[25:24] = 0x2
		tmp_val |= (0x1 << 28); // bit[29:28] = 0x1
	} else {
		tmp_val &= ~(0x3 << 24);
		tmp_val |= (0x1 << 24); // bit[25:24] = 0x1
	}
	writel(tmp_val, reg);
	printf("set voltage - %s V\n", mmc->signal_voltage == MMC_SIGNAL_VOLTAGE_180 ? "1.8" : "3.3");
	msleep(10);
}
extern int mmc_send_stop_transmission(struct dwmci_host *mmc, bool write);
static int dw_mci_tuning_test(struct dwmci_host *mmc, u32 opcode,
			      struct dw_mci_tuning_data *tuning_data,
			      u8 *blk_test)
{
	const u8 *blk_pattern = tuning_data->blk_pattern;
	unsigned int blksz = tuning_data->blksz;
	struct mmc_cmd cmd = { 0 };
	struct mmc_data data = { 0 };

	memset(blk_test, 0, blksz);

	cmd.cmdidx = MMC_CMD_READ_MULTIPLE_BLOCK;
	cmd.cmdarg = 0;
	cmd.resp_type = MMC_RSP_R1 | MMC_CMD_ADTC;

	data.dest = blk_test;
    data.blocks = 1;
    data.blocksize = blksz;
    data.flags = MMC_DATA_READ;

    dwmci_writel(mmc, DWMCI_TMOUT, ~0);
	#if 0
	mmc_wait_for_req(mmc, &mrq);
	if (!cmd.error && !data.error) {
		if (!memcmp(blk_pattern, blk_test, blksz)) {
			#if 0
			printf("execute tuning, set reading latecy ok !!!\r\n");
			#endif
			return 0;
		}
		#if 0
		printf("execute tuning, set reading latecy fail !!!\r\n");
		#endif
		return -EIO;
	} else {
		#if 0
		dev_err(host->dev,
			"Tuning error: cmd.error:%d, data.error:%d\n",
			cmd.error, data.error);
		#endif
		if (cmd.error)
			return cmd.error;
		else
			return data.error;
	}
	#else
	
   if (dwmci_send_cmd(mmc, &cmd, &data)){
#ifdef SDMMC_DEBUG_Halt
	   sd_mmc_w_r_err_excpt();
#else
		return -1;
#endif
   }

   if (mmc_send_stop_transmission(mmc, false)) {
	   printf("mmc fail to send stop cmd\n");
	   return -1;
   }
   return 0;
	#endif
}
static int find_one_ranges(const char *arr, int n, struct range_t *out, int out_cap)
{
  int count = 0;
  int i = 0;

  while (i < n) {
	  while (i < n && arr[i] == 0) {
		  i++;
	  }
	  if (i >= n) {
		  break;
	  }
	  int start = i;
	  while (i < n && arr[i] == 1) {
		  i++;
	  }
	  int end = i - 1;

	  if (count < out_cap) {
		  out[count].start = (int)start;
		  out[count].end = (int)end;
	  }
	  count++;
  }
  
  return count; // 返回总段数；若 count > out_cap 说明输出缓冲不够
}
static void hc_mmc_set_phase_dly(struct dwmci_host *slot, int phase,int dly)
{
	hc_sys_mmc_rx_sample_clk_phase_sel(slot,phase);
	hc_sys_mmc_rx_sample_clk_dly_sel(slot,dly);
}

static struct range_t longest_range(const struct range_t *ranges, u8 count,bool *find_best)
{
    struct range_t best = { -1, -1 };
    int best_len = 0;

    for (u8 i = 0; i < count; ++i) {
        int len = ranges[i].end - ranges[i].start + 1;
        if (len > best_len) {
            best = ranges[i];
            best_len = len;
        }
    }
	if (best_len)
		*find_best = true;
	else
		*find_best = false;
    return best;  // 若 count 为 0 则返回 {-1, -1}
}

static void hc_mmc_set_phase_dly_by_range(struct dwmci_host *slot,u8 phase_try_cnt,u8 delay_try_cnt,u8 real_combined_mid)
{
	u8 set_phase,set_dly;
	if (phase_try_cnt == 1) {
		set_phase = 0;
		if (real_combined_mid > delay_try_cnt)
			set_dly = real_combined_mid-delay_try_cnt;
		else
			set_dly = real_combined_mid;
	} else if (phase_try_cnt   == 2){
		if (real_combined_mid > delay_try_cnt * 2) {
			set_phase = 0;
			set_dly = real_combined_mid - 2 * delay_try_cnt;
		} else if (real_combined_mid > delay_try_cnt){
			set_phase = 2;
			set_dly = real_combined_mid;
		} else {
			set_phase = 0;
			set_dly = real_combined_mid;
		}
	} else {
		if (real_combined_mid > delay_try_cnt * 4 ) {
			set_phase = 0;
			set_dly = real_combined_mid - delay_try_cnt * 4;
		} else if (real_combined_mid > delay_try_cnt * 3 ) {
			set_phase = 3;
			set_dly = real_combined_mid - delay_try_cnt * 3;
		} else if (real_combined_mid > delay_try_cnt * 2 ) {
			set_phase = 2;
			set_dly = real_combined_mid - delay_try_cnt * 2;
		} else if (real_combined_mid > delay_try_cnt) {
			set_phase = 1;
			set_dly = real_combined_mid - delay_try_cnt;
		} else {
			set_phase = 0;
			set_dly = real_combined_mid;
		}
	}
	hc_mmc_set_phase_dly(slot,set_phase,set_dly);
}

static int dw_mci_hc1700_execute_tuning(struct dwmci_host *slot, u32 opcode)
{
	struct dw_mci_tuning_data tuning_data;
	unsigned int blksz = 0;
	u8 *blk_test;
	int ret = 0;
	int i,j;
	struct range_t *ranges = NULL;
	struct range_t best_range;
	unsigned int range_count = 0;
	int longest_range_len = -1;
	int loop_time = 0;
	int full_span_dly_cnt = 0;
	u8 phase_try_cnt,phase_try_gap,delay_try_cnt;
	u8 *phase_dly_list;
	u8 set_phase,set_dly;
	
	//printk("[%s][%d]bus_hz=%d\n",__FUNCTION__,__LINE__,slot->clock);
	loop_time = 1000000000/slot->clock;
	full_span_dly_cnt = loop_time*10/4;

	if ( full_span_dly_cnt <= 32){
		//dly 足够cover 整个周期
		phase_try_cnt = 1;//相位偏移
		phase_try_gap = 4;
		delay_try_cnt = full_span_dly_cnt;
	} else if( full_span_dly_cnt <= 64){
		//dly 只能够cover 半个周期
		phase_try_cnt = 2;
		phase_try_gap = 2;
		delay_try_cnt = full_span_dly_cnt << 1;
	} else {
		//dly 只能够cover 1/4个周期
		phase_try_cnt = 4;
		phase_try_gap = 1;
		delay_try_cnt = full_span_dly_cnt << 2;
	}
	
	if (opcode == MMC_SEND_TUNING_BLOCK_HS200) {
		if (slot->bus_width == 8) {
			tuning_data.blk_pattern = tuning_blk_pattern_8bit;
			tuning_data.blksz = sizeof(tuning_blk_pattern_8bit);
		} else if (slot->bus_width == 4) {
			tuning_data.blk_pattern = tuning_blk_pattern_4bit;
			tuning_data.blksz = sizeof(tuning_blk_pattern_4bit);
		} else {
			return -EINVAL;
		}
	} else if (opcode == MMC_SEND_TUNING_BLOCK) {
		tuning_data.blk_pattern = tuning_blk_pattern_4bit;
		tuning_data.blksz = sizeof(tuning_blk_pattern_4bit);
	} else {
		printf("Undefined command(%d) for tuning\n",
			opcode);
		return -EINVAL;
	}

	blksz = tuning_data.blksz;
	blk_test = malloc(blksz);
	if (!blk_test)
		return -ENOMEM;
	
	phase_dly_list = malloc(full_span_dly_cnt + 1);//kmalloc_array(full_span_dly_cnt + 1, 1, GFP_KERNEL);
	if (!phase_dly_list) {
		ret = -ENOMEM;
		goto free_blk_test;
	}

	ranges = malloc((full_span_dly_cnt + 1)* sizeof(*ranges));//kmalloc_array(full_span_dly_cnt + 1, sizeof(*ranges), GFP_KERNEL);
	if (!ranges) {
		ret = -ENOMEM;
		goto free1;
	}

	for(i = 0; i < phase_try_cnt; i = i + phase_try_gap){
			for(j = 0; j < delay_try_cnt; j++){
			//clear flag
			phase_dly_list[phase_try_cnt*i + j]=0;//最多128个点
			//set phase & dly
			hc_mmc_set_phase_dly(slot,i,j);
			ret= !dw_mci_tuning_test(slot, opcode, &tuning_data, blk_test);
			//记录
			phase_dly_list[i*phase_try_cnt + j] = ret; //pass or fail， 75MHz的case下, 只有32个点有效
			if (opcode == MMC_SEND_TUNING_BLOCK)
           		mdelay(1);
    		else
           		/* MMC_SEND_TUNING_BLOCK_HS200 */
            	mdelay(5);
		}
	}

	range_count = find_one_ranges(phase_dly_list,phase_try_cnt*delay_try_cnt,ranges,full_span_dly_cnt + 1);
	
	if (range_count == 0) {
		printf("All phases bad!");
		ret = -EIO;
		hc_mmc_set_phase_dly(slot,0,0);
		goto free_all;
	}
	if ((range_count == 1) && (ranges[0].start == 0) && (ranges[0].end == phase_try_cnt*delay_try_cnt - 1)) {
		if (phase_try_cnt == 1) {
			set_phase = 0;
			set_dly = delay_try_cnt/2;
		} else{
			set_phase = 2;
			set_dly = 0;
		}
		hc_mmc_set_phase_dly(slot,set_phase,set_dly);
		printf("All phases work, using default phase %d.",0);
		goto free_all;
	}
	
	u8 real_combined_mid = 0;
	if ((range_count == 2) && (ranges[0].start == 0)){
		u8 combined_start = ranges[1].start;
		u8 combined_end = ranges[1].end+ranges[0].end;
		u8 combined_mid = combined_end - combined_start;
		if (combined_mid + ranges[1].start > ranges[1].end) {
			real_combined_mid = combined_mid + ranges[1].start - ranges[1].end;
		} else {
			real_combined_mid = combined_mid + ranges[1].start;
		}
		hc_mmc_set_phase_dly_by_range(slot,phase_try_cnt,delay_try_cnt,real_combined_mid);
		goto free_all;
	}
	/* Find the longest range */
	#if 0
	for (i = 0; i < range_count; i++) {
		int len = (ranges[i].end - ranges[i].start + 1);
		if (longest_range_len < len) {
			longest_range_len = len;
			longest_range = i;
		}
	}
	#else
	bool find_best = false;
	
	best_range = longest_range(ranges,range_count,&find_best);
	if (!find_best) {
		printf("All phases bad!");
		ret = -EIO;
		hc_mmc_set_phase_dly(slot,0,0);
		goto free_all;
	}

	real_combined_mid = best_range.start + (best_range.end - best_range.start + 1)/2;
	
	#endif
	
	#if 0
	dev_err(host->dev, "Best phase range %d-%d (%d len)\n",
		TUNING_ITERATION_TO_PHASE(ranges[longest_range].start),
		TUNING_ITERATION_TO_PHASE(ranges[longest_range].end),
		longest_range_len);
	#endif
	
	hc_mmc_set_phase_dly_by_range(slot,phase_try_cnt,delay_try_cnt,real_combined_mid);
	
free_all:
	if (ranges) {
		free(ranges);
		ranges = NULL;
	}
free1:
	free(phase_dly_list);
	phase_dly_list = NULL;
free_blk_test:
	free(blk_test);
	blk_test = NULL;
	return ret;
}


int dwmci_set_ios(struct dwmci_host *host)
{
	u32 ctype, regs;
	printf("Bus width = %d, clock: %d\n",  host->bus_width, host->clock);

	// dwmci_set_internal_div(host);
	// dwmci_set_buswidth(host);
	// dwmci_hc1600_switch_voltage(host);
	return 0;
}

static u32 mmc_clk_cfg_table[][8]= 
{	
#ifdef H16xx
	//sd_clk, 	src_clk_sel, 		 sdc_internal_div, tx_phase, 				tx_uhr, clkout_invert, rx_phase_en; rx_dly_en	
	{200000, 	H1600_SDIO_SRC_CLK_99MHZ, 	248, 		CONFIG_SDIO_PHASE_00, 		0, 		1,				0, 				0},//innternal_div != 1
	{400000, 	H1600_SDIO_SRC_CLK_99MHZ, 	124, 		CONFIG_SDIO_PHASE_00, 		0, 		1,				0, 				0},//innternal_div != 1
	{12000000, 	H1600_SDIO_SRC_CLK_99MHZ, 	4, 			CONFIG_SDIO_PHASE_00, 		0, 		1,				0, 				0},//innternal_div != 1
	{24000000, 	H1600_SDIO_SRC_CLK_99MHZ, 	2, 			CONFIG_SDIO_PHASE_00, 		0, 		1,				0, 				0},//innternal_div != 1
	{50000000, 	H1600_SDIO_SRC_CLK_99MHZ, 	1, 			CONFIG_SDIO_PHASE_90, 		1, 		0,				1, 				1},	// rx-tuning
	{100000000, H1600_SDIO_SRC_CLK_198MHZ, 	1, 			CONFIG_SDIO_PHASE_90, 		1, 		0,				1, 				1},	// rx-tuning
	{150000000, H1600_SDIO_SRC_CLK_300MHZ, 	1, 			CONFIG_SDIO_PHASE_90, 		1, 		0,				1, 				1},	// rx-tuning
	{200000000, H1600_SDIO_SRC_CLK_396MHZ, 	1, 			CONFIG_SDIO_PHASE_90, 		1, 		0,				1, 				1},	// rx-tuning
#endif

#ifdef H17xx
		//sd_clk, src_clk_sel,           sdc_internal_div, tx_phase, 			tx_uhr, clkout_invert,	rx_phase_en; 	rx_dly_en
	#ifdef FPGA //for fpga
		{200000, H17xx_SDIO_SRC_CLK_24MHZ, 		60, 		CONFIG_SDIO_PHASE_00,  	0, 		1,				0, 				0},	//innternal_div != 1
		{400000, H17xx_SDIO_SRC_CLK_24MHZ, 		30, 		CONFIG_SDIO_PHASE_00, 	0, 		1,				0, 				0},	//innternal_div != 1
		{12000000, H17xx_SDIO_SRC_CLK_24MHZ, 	1, 			CONFIG_SDIO_PHASE_00, 	0, 		1,				0, 				0}
		// {12000000, H17xx_SDIO_SRC_CLK_24MHZ, 	30, 			CONFIG_SDIO_PHASE_00, 	0, 		1,				0, 				0}
	#else	//for asic or sim
		{200000, H17xx_SDIO_SRC_CLK_24MHZ, 		60, 		CONFIG_SDIO_PHASE_00,  	0, 		1,				0, 				0},	//innternal_div != 1
		{400000, H17xx_SDIO_SRC_CLK_24MHZ, 		30, 		CONFIG_SDIO_PHASE_00, 	0, 		1,				0, 				0},	//innternal_div != 1
		{12000000, H17xx_SDIO_SRC_CLK_24MHZ, 	1, 			CONFIG_SDIO_PHASE_90, 	1, 		0,				1, 				1},
		{24000000, H17xx_SDIO_SRC_CLK_99MHZ, 	2, 			CONFIG_SDIO_PHASE_00, 	0, 		1,				0, 				0},	//innternal_div != 1
		{50000000, H17xx_SDIO_SRC_CLK_99MHZ, 	1, 			CONFIG_SDIO_PHASE_90, 	1, 		0,				1, 				1},
		{66000000, H17xx_SDIO_SRC_CLK_132MHZ, 	1, 			CONFIG_SDIO_PHASE_90, 	1, 		0,				1, 				1},
		// {75000000, H17xx_SDIO_SRC_CLK_150MHZ, 	1, 			CONFIG_SDIO_PHASE_90, 	1, 		0,				1, 				1},
		{85000000, H17xx_SDIO_SRC_CLK_170MHZ, 	1, 			CONFIG_SDIO_PHASE_90, 	1, 		0,				1, 				1},
		{100000000, H17xx_SDIO_SRC_CLK_198MHZ, 	1, 			CONFIG_SDIO_PHASE_90, 	1, 		0,				1, 				1},
		{120000000, H17xx_SDIO_SRC_CLK_238MHZ, 	1, 			CONFIG_SDIO_PHASE_90, 	1, 		0,				1, 				1},
		{150000000, H17xx_SDIO_SRC_CLK_297MHZ, 	1, 			CONFIG_SDIO_PHASE_90, 	1, 		0,				1, 				1},
		{200000000, H17xx_SDIO_SRC_CLK_396MHZ, 	1, 			CONFIG_SDIO_PHASE_90, 	1, 		0,				1, 				1}
	#endif
#endif
};

/* 
 * decode paramter form clock : 
 */
static int mmc_clk_cfg_table_get_index(uint clock)
{
	uint index= 0;
	uint table_rol_cnt;

	table_rol_cnt = sizeof(mmc_clk_cfg_table)/sizeof(mmc_clk_cfg_table[0]);

	/* less than min */
	if (clock < mmc_clk_cfg_table[0][0]){
		index = 0;
		goto _fun_exit;
	}

	/* bigger than max */
	if (clock > mmc_clk_cfg_table[table_rol_cnt-1][0]){
		index = table_rol_cnt-1;
		goto _fun_exit;
	}		

	/* can i+1 by overflow ? */
	for (uint i = 0; i < table_rol_cnt; i++) { 
		/* just equal i */
		if (clock == mmc_clk_cfg_table[i][0]){
			index = i;
			break;
		}

		/* between i & i+1 , set i */
		if ( (clock > mmc_clk_cfg_table[i][0]) && (clock < mmc_clk_cfg_table[i+1][0]) ){
			index = i;
			break;
		}
	}

_fun_exit:
	printf("clock table index is : %d \n", index);
	return index;
}

/* mod_by clark.zhao 2025_0603 */
int mmc_set_clock(struct dwmci_host *mmc, uint clock, bool disable)
{
	uint index = 0;
	
	if (!disable) {
		if (clock > mmc->cfg->f_max)
			clock = mmc->cfg->f_max;

		if (clock < mmc->cfg->f_min)
			clock = mmc->cfg->f_min;
	}

	mmc->clock = clock;
	mmc->clk_disable = disable;

	index = mmc_clk_cfg_table_get_index(clock);					//fetch table
	mmc->clock = mmc_clk_cfg_table[index][0];					//update clock to near-est value from valid-table
	mmc->src_clk_sel = mmc_clk_cfg_table[index][1];
	mmc->tx_phase_cfg = mmc_clk_cfg_table[index][3];
	mmc->rx_phase_shift_en = mmc_clk_cfg_table[index][6];
	mmc->rx_delay_chain_en = mmc_clk_cfg_table[index][7];

	mmc->sdc_internal_div = mmc_clk_cfg_table[index][2];
	mmc->sdc_uhr = mmc_clk_cfg_table[index][4];
	mmc->sdc_clkout_inv = mmc_clk_cfg_table[index][5];

	/* parameters cfg */
	// system cfg
	hc_sys_mmc_src_clk_sel(mmc, mmc->src_clk_sel);				//determine here by clock
	hc_sys_mmc_tx_drv_clk_phase_sel(mmc, mmc->tx_phase_cfg);	//determine here by clock
	hc_sys_mmc_tx_drv_clk_inv_sel(mmc, 0);						//not use，just for debug
	hc_sys_mmc_tx_drv_clk_dly_sel(mmc, 0);						//not ues，just for debug
	hc_sys_mmc_rx_sample_clk_phase_sel(mmc, 0);					//set 0 here; if rx_phase_shift_en = 1, it can updated by tuning
	hc_sys_mmc_rx_sample_clk_inv_sel(mmc, 0);					//not use，just for debug
	hc_sys_mmc_rx_sample_clk_dly_sel(mmc, 0);					//set 0 here; if rx_delay_chain_en = 1, it can updated by tuning

	//sdc cfg
	dwmci_set_internal_div(mmc, mmc->sdc_internal_div);			//determine here by clock
	dwmci_set_use_hold_register(mmc, mmc->sdc_uhr);				//determine here by clock
	dwmci_set_clkout_invert(mmc, mmc->sdc_clkout_inv);			//determine here by clock
	
	/*
	 * sdmmc spec changed，
	 * 0x114_bit[2],  0： from rx_smaple_clk ; 1: from sd_clk_out loopback;  default is 0;
	 * we just want rx clk form rx_sample clk. so, no need to set now. 
	 * mod_by clark.zhao 2025-0619 
	*/
	// dwmci_set_sample_clk_sel(mmc, 1);														

	printf("clock is %s (%dHz)\n", disable ? "disabled" : "enabled", clock);

	// dwmci_set_ios();
}

int mmc_board_int(struct dwmci_host *host)
{
	u32 *reg;
	u32 tmp_val;

	u32 mfp_index = 0;
	u32 pad_drv = 0;

	/* setup voltage as 3.3 */
	hc_sys_mmc_ldo_mode_sel(host, H16XX_MMC_LDO_BYPASS_MODE);
	
	/* cfg gpio pinmux , pad_drv */
	// mfp_index = hc_sys_mmc_get_pkg_bond_inf(host);				
	// mfp_index = 0;	//force test
	mfp_index = 1;	//force test

#ifdef SDMMC_bootrom_not_cfg_pinmux_1line
	printf("sdmmc%d pinmux not cfg, for bootrom test \n", host->sd_index);
#else
	hc_sys_mmc_gpio_pinmux_sel(host, mfp_index);						//bootrom not need to cfg
	hc_sys_mmc_gpio_sd_clk_pad_drv_sel(host, mfp_index, pad_drv + 1);	//bootrom not need to cfg
	hc_sys_mmc_gpio_sd_cmd_data_pad_drv_sel(host, mfp_index, pad_drv);	//bootrom not need to cfg
	hc_sys_mmc_gpio_sd_cmd_data_pull_up_sel(host, mfp_index, 1);		//bootrom not need to cfg
#endif

	/* cfg sdmmc module clk_en */
	hc_sys_mmc_clk_disable(host, 0);	//register is def as 'dis', set 0 will support clk for sdmmc 

	/* cfg sdmmc module reset; add_by clark.zhao 2025_0521 */
	//reset 寄存器是否正确？
	hc_sys_mmc_module_reset_sel(host, 0);
	hc_sys_mmc_module_reset_sel(host, 1);	//reset
	hc_sys_mmc_module_reset_sel(host, 0);	//release-reset
	/* 
	 * interface clk: sd_clk
	 * Enumerate at 400KHz, 
	 * this fun must be set after module clk_en & reset, 
	 * if not, sdmmc internal register can't be access-ed  
	 */
	mmc_set_clock(host, host->clock, MMC_CLK_ENABLE);
}

int dwmci_init(struct dwmci_host *host) 
{
	mmc_board_int(host);
	printf("[%s][%d] run here \n", __func__, __LINE__);

	/* PWREN signal has not used, delete_by clark.zhao 2025_0521 */
#if 0
	dwmci_writel(host, DWMCI_PWREN, 0);
	msleep(10);
	dwmci_writel(host, DWMCI_PWREN, 1);
	printf("[%s][%d] run here \n", __func__, __LINE__);
#endif

	if (!dwmci_wait_reset(host, DWMCI_RESET_ALL)) {
		printf("%s[%d] Fail-reset!!\n", __func__, __LINE__);
		return -EIO;
	}
	printf("[%s][%d] run here \n", __func__, __LINE__);

	/* clear all intr-pd */
	dwmci_writel(host, DWMCI_RINTSTS, 0xffffffff);
	dwmci_writel(host, DWMCI_INTMASK, 0);

	/* set TO-CNT */
	dwmci_writel(host, DWMCI_TMOUT, 0xffffffff);

	/* fifo and idma cfg */
	dwmci_writel(host, DWMCI_BMOD, 1);
	dwmci_init_fifo(host);
	dwmci_init_dma(host);

	/* dis clk ?  it will be enabled in fun: mmc_set_clock ... -> dwmci_control_clken */
	// dwmci_writel(host, DWMCI_CLKENA, 0);
	// dwmci_writel(host, DWMCI_CLKSRC, 0);	/* this reg is reserved */
	return 0;
}

