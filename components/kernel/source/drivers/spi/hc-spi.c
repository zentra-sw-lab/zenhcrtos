#include <errno.h>
#include <unistd.h>
#include <kernel/module.h>
#include <kernel/completion.h>
#include <kernel/drivers/spi.h>
#include <kernel/lib/fdt_api.h>
#include <kernel/ld.h>
#include <hcuapi/pinmux.h>

#include <linux/io.h>
#include <linux/slab.h>
#include <linux/printk.h>
#include <linux/dma-mapping.h>
#include <linux/jiffies.h>
#include <kernel/drivers/hc_clk_gate.h>
#include <kernel/lib/fdt_api.h>
#include <generated/br2_autoconf.h>
#include <nuttx/fs/fs.h>


#define REG_SF_BASE				(0)
#include "hc_sf_reg.h"

#define DIV_ROUND_UP(n, d) (((n) + (d) - 1) / (d))

#define MAX_INLINE_NUM_CS			(16)
#define SPI_INVALID_DMA_ADDR			(0xffffffff)

#define SFLASH_DMACTRL_TX_DEFCONFIG                                            \
	(F_SF_0064_DMA_INT_EN | F_SF_0064_ARBIT_MODE | F_SF_0064_ACCESS_REQ |  \
	 F_SF_0064_ACCESS_MODE | F_SF_0064_DMA_DIR | F_SF_0064_DMA_START)

#ifdef CONFIG_SOC_HC15XX
#define SFLASH_DMACTRL_RX_DEFCONFIG                                            \
	(F_SF_0064_DMA_INT_EN | F_SF_0064_ARBIT_MODE | \
	 F_SF_0064_ACCESS_REQ | F_SF_0064_ACCESS_MODE | F_SF_0064_DMA_START)
#else
#define SFLASH_DMACTRL_RX_DEFCONFIG                                            \
	(F_SF_0064_PRE_READ_EN | F_SF_0064_DMA_INT_EN | F_SF_0064_ARBIT_MODE | \
	 F_SF_0064_ACCESS_REQ | F_SF_0064_ACCESS_MODE | F_SF_0064_DMA_START)
#endif

#define SFLASH_CONF0_DEFCONFIG			(0x03)
#define SFLASH_CONF1_DEFCONFIG			(F_SF_0099_DATA_HIT | F_SF_0099_ADDR_HIT | F_SF_0099_CODE_HIT)

#define SF_CLK_SEL_MARK 		0xffff3fff

#ifdef CONFIG_SOC_HC16XX
#define CLOCK_SELECT_REGISTRE1 		0x7c
#define SF_CLK_SEL_198MHZ 		0x00008000
#elif defined(CONFIG_SOC_HC17XX)
#define CLOCK_SELECT_REGISTRE1 		0x90
#define SF_CLK_SEL_198MHZ 		0x00004000
#endif

/*
 *  mode    cmd    addr+dummy     data
 * MODE0     1          1          1
 * MODE1     1          1          2
 * MODE2     1          2          2
 * MODE3     1          4          4
 * MODE4     4          4          4
 * MODE5     1          1          4
 * MODE6     2          2          2
 */
#define SFLASH_MODE_0 (0)
#define SFLASH_MODE_1 (1)
#define SFLASH_MODE_2 (2)
#define SFLASH_MODE_3 (3)
#define SFLASH_MODE_4 (4)
#define SFLASH_MODE_5 (5)
#define SFLASH_MODE_6 (6)
#define SFLASH_ADDR_3BYTES (0)
#define SFLASH_ADDR_4BYTES (1)
#define SFLASH_ADDR_1BYTES (2)
#define SFLASH_ADDR_2BYTES (3)
#define SFLASH_CONF2_DEFCONFIG			(SFLASH_MODE_0 | SFLASH_ADDR_3BYTES)

#define SFLASH_SIZE_2MB (0)
#define SFLASH_SIZE_4MB (1)
#define SFLASH_SIZE_8MB (2)
#define SFLASH_SIZE_16MB (3)
#define SFLASH_CONF3_DEFCONFIG			(SFLASH_SIZE_16MB << F_SF_009B_SIZE_S)

#define HC_SPI_CLK_108MHZ			(108 * 1000 * 1000)
#define HC_SPI_CLK				(HC_SPI_CLK_108MHZ)

#define DMA_ADDR_ALIGN				(32)
#define DMA_LEN_ALIGN				(32)
#define BOUNCE_BUF_LEN				(4096)
#define DMA_LEN_MIN				(0x100)
#define DMA_LEN_MAX				(0x400000)
#define DMA_TRANS_TIMEOUT			msecs_to_jiffies(10000)

static void hc_spi_reset(void);
static SemaphoreHandle_t sf_lock;

struct hc_spi {
	int			irq;

	uint32_t		sclk;

	struct pinmux_setting	*active_state;
	void			*iobase;

	void			*inlinepiobase[MAX_INLINE_NUM_CS];
	void			**piobase;
	uint32_t		num_cs;

	struct spi_device	*spi;

	struct completion	completion;
	uint8_t			*bounce_buf;
	bool			single_byte;
};

enum spi_dma_dir {
	SPI_DMA_TX,
	SPI_DMA_RX
};

static int hc_spi_set_clk_div(struct hc_spi *hs, u32 rate)
{
	int i = 0;
	uint32_t div = 0;
	uint32_t clk_reg = 0;
	uint32_t tmp1 = HC_SPI_CLK, tmp2 = HC_SPI_CLK;

#if defined(CONFIG_SOC_HC16XX) || defined(CONFIG_SOC_HC17XX)
	if (rate > 54 * 1000 * 1000) {
		taskENTER_CRITICAL();
		clk_reg = REG32_READ((uint32_t)&MSYSIO0 + CLOCK_SELECT_REGISTRE1);
		clk_reg &= SF_CLK_SEL_MARK;
		clk_reg |= SF_CLK_SEL_198MHZ;
		REG32_WRITE((uint32_t)&MSYSIO0 + CLOCK_SELECT_REGISTRE1, clk_reg);
		taskEXIT_CRITICAL();
		return 0;
	}
#endif

	for (; i < 0x10; i++) {
		tmp1 = HC_SPI_CLK / (2 * i + 2);
		if (abs(tmp1 - rate) < tmp2) {
			tmp2 = abs(tmp1 - rate);
			div = i;
		}
	}

#if defined(CONFIG_SOC_HC16XX) || defined(CONFIG_SOC_HC17XX)
	taskENTER_CRITICAL();
	clk_reg = REG32_READ((uint32_t)&MSYSIO0 + CLOCK_SELECT_REGISTRE1);
	clk_reg &= SF_CLK_SEL_MARK;
	REG32_WRITE((uint32_t)&MSYSIO0 +  CLOCK_SELECT_REGISTRE1, clk_reg);
	taskEXIT_CRITICAL();
#endif
	return div;
}

static void hc_spi_set_clk_rate(struct hc_spi *hs, u32 rate)
{
	u32 div = hc_spi_set_clk_div(hs, rate);

	writeb(SFLASH_CONF3_DEFCONFIG | (div & F_SF_009B_CLK_DIV_M),
	       hs->iobase + R_SF_CONF3);
	writeb((div >> 4) & F_SF_0004_CLK_DIV_EXT_M,
	       hs->iobase + R_SF_CLK_DIV_EXT);
}

static inline void hc_spi_set_clock_mode(struct hc_spi *hs, u32 mode)
{
	writeb((mode & (SPI_CPHA | SPI_CPOL)) << 1, hs->iobase + R_SF_CPU_DMA_CTRL + 1);
}

static int hc_spi_setup(struct spi_device *spi)
{
	struct hc_spi  *hs = spi_master_get_devdata(spi->master);

	writeb(SFLASH_CONF3_DEFCONFIG, hs->iobase + R_SF_CONF3);
	writeb(SFLASH_CONF2_DEFCONFIG, hs->iobase + R_SF_CONF2);
	writeb(SFLASH_CONF1_DEFCONFIG, hs->iobase + R_SF_CONF1);
	writeb(SFLASH_CONF0_DEFCONFIG, hs->iobase + R_SF_CONF0);

	hc_spi_set_clock_mode(hs, spi->mode);

	return 0;
}

static void hc_spi_dma_transfer_tx(struct hc_spi *hs, void *buf, u32 len)
{
	u32 val;
	u32 dma_flash_addr;
	u32 dma_mem_addr;
	bool use_byte_mode;
	dma_addr_t tx_dma;

	tx_dma = dma_map_single(NULL, buf, len, DMA_TO_DEVICE);
	if (dma_mapping_error(dev, tx_dma)) {
		dev_err(dev, "DMA map tx fail!\n");
		return;
	}

	init_completion(&hs->completion);

	writel(tx_dma & F_SF_0058_DMA_MEM_ADDR_M, hs->iobase + R_SF_DMA_MEM_ADDR);

	val = readl(hs->iobase + R_SF_CONF0);
	val |= (1 << 21 | 1 << 15);
	writel(val, hs->iobase + R_SF_CONF0);

	dma_flash_addr = readl(hs->iobase + R_SF_DMA_FLASH_ADDR);
	dma_mem_addr = readl(hs->iobase + R_SF_DMA_MEM_ADDR);
	use_byte_mode = ((len % DMA_LEN_ALIGN) != 0) || ((dma_flash_addr % 4) != 0) || ((dma_mem_addr % 4) != 0);

	if (use_byte_mode)
		writel(SFLASH_DMACTRL_TX_DEFCONFIG | F_SF_0064_BYTE_TRANSFER_EN | hs->spi->chip_select,
		       hs->iobase + R_SF_DMA_CTRL);
	else
		writel(SFLASH_DMACTRL_TX_DEFCONFIG | hs->spi->chip_select,
		       hs->iobase + R_SF_DMA_CTRL);

	if (wait_for_completion_timeout(&hs->completion, DMA_TRANS_TIMEOUT) == 0) {
		dev_err(dev, "DMA tx timed out!\n");
		dma_unmap_single(NULL, tx_dma, len, DMA_TO_DEVICE);
		return;
	}

	val = readl(hs->iobase + R_SF_CONF0);
	val &= ~(1 << 21 | 1 << 15);
	writel(val, hs->iobase + R_SF_CONF0);

	dma_unmap_single(NULL, tx_dma, len, DMA_TO_DEVICE);

	return;
}

static void hc_spi_dma_transfer_rx(struct hc_spi *hs, void *buf, u32 len)
{
	u32 dma_flash_addr;
	u32 dma_mem_addr;
	u32 dma_ctrl;
	dma_addr_t rx_dma;
	u32 val;

	rx_dma = dma_map_single(NULL, buf, len, DMA_FROM_DEVICE);
	if (dma_mapping_error(dev, rx_dma)) {
		dev_err(dev, "DMA map rx fail!\n");
		return;
	}

	init_completion(&hs->completion);

	writel(rx_dma & F_SF_0058_DMA_MEM_ADDR_M, hs->iobase + R_SF_DMA_MEM_ADDR);

	val = readl(hs->iobase + R_SF_CONF0);
	val |= (1 << 21 | 1 << 14);
	writel(val, hs->iobase + R_SF_CONF0);

	dma_flash_addr = readl(hs->iobase + R_SF_DMA_FLASH_ADDR);
	dma_mem_addr = readl(hs->iobase + R_SF_DMA_MEM_ADDR);

	if (((len % DMA_LEN_ALIGN) != 0) || ((dma_flash_addr % 4) != 0) || ((dma_mem_addr % 4) != 0)) {
		dma_ctrl = (SFLASH_DMACTRL_RX_DEFCONFIG & ~F_SF_0064_PRE_READ_EN) | F_SF_0064_BYTE_TRANSFER_EN |
			   hs->spi->chip_select;
	} else {
		dma_ctrl = SFLASH_DMACTRL_RX_DEFCONFIG | hs->spi->chip_select;
	}
	writel(dma_ctrl, hs->iobase + R_SF_DMA_CTRL);
	if (dma_ctrl & F_SF_0064_BYTE_TRANSFER_EN)
		hs->single_byte = true;

	if (wait_for_completion_timeout(&hs->completion, DMA_TRANS_TIMEOUT) == 0) {
		dev_err(dev, "DMA rx timed out!\n");
		dma_unmap_single(NULL, rx_dma, len, DMA_FROM_DEVICE);
		return;
	}

	val = readl(hs->iobase + R_SF_CONF0);
	val &= ~(1 << 21 | 1 << 14);
	writel(val, hs->iobase + R_SF_CONF0);

	dma_unmap_single(NULL, rx_dma, len, DMA_FROM_DEVICE);

	return;
}

static void hc_spi_dma_transfer(struct hc_spi *hs, void *buf, u32 len, int dir)
{
	writel(len, hs->iobase + R_SF_SQI_COUNT);
	writel(len, hs->iobase + R_SF_DMA_LEN);

	if (dir == SPI_DMA_TX) {
		hc_spi_dma_transfer_tx(hs, buf, len);
	} else {
		hc_spi_dma_transfer_rx(hs, buf, len);
	}

	return;
}

static void hc_spi_pio_rx(struct hc_spi *hs, u8 *buf, u32 len)
{
	u8 *dst = buf;
	u32 copy_left = len;
	u32 pioaddr = (u32)hs->piobase[hs->spi->chip_select];

	while (copy_left) {
		if ((copy_left % 4 == 0) && ((u32)dst % 4 == 0)) {
			*(u32 *)dst = *(u32 *)pioaddr;
			dst += 4;
			copy_left -= 4;
		} else {
			*dst = *(u8 *)pioaddr;
			dst++;
			copy_left--;
		}
	}

	return;
}

static void hc_spi_pio_tx(struct hc_spi *hs, u8 *buf, u32 len)
{
	u8 *src = buf;
	u32 copy_left = len;
	u32 pioaddr = (u32)hs->piobase[hs->spi->chip_select];

	while (copy_left) {
		if ((copy_left % 4 == 0) && ((u32)src % 4 == 0)) {
			*(u32 *)(pioaddr) = *(u32 *)src;
			src += 4;
			copy_left -= 4;
		} else {
			*(u8 *)(pioaddr) = *src;
			src++;
			copy_left--;
		}
	}

	return;
}

static void hc_spi_set_multi_io(struct hc_spi *hs, int mode)
{
	u8 val;

	val = readb(hs->iobase + R_SF_CONF2);
	val &= ~(F_SF_009A_MODE_M);
	val |= mode;
	writeb(val, hs->iobase + R_SF_CONF2);
}

static void hc_spi_transfer_tx(struct hc_spi *hs, void *buf, unsigned len)
{
	u32 copy_left;
	u8 *src;
	u8 *align_addr = NULL;
	u8 *dma_src;

	copy_left = len;
	src = (u8 *)buf;
	dma_src = src;

	writeb(0, hs->iobase + R_SF_CONF0);
	writeb(0, hs->iobase + R_SF_CONF1);
	writel(0, hs->iobase + R_SF_DMA_FLASH_ADDR);
	writel(0, hs->iobase + R_SF_DMA_MEM_ADDR);
	writel(0, hs->iobase + R_SF_SQI_COUNT);
	writel(0, hs->iobase + R_SF_ADDR_CONF);
	writel(0, hs->iobase + R_SF_DMA_CTRL);

	u8 sf_conf1 = 0;
	u8 sf_conf2 = 0;

	sf_conf1 = readb(hs->iobase + R_SF_CONF1);
	sf_conf2 = readb(hs->iobase + R_SF_CONF2);
	sf_conf2 &= ~(F_SF_009A_CONTINUE_COUNT_EN_M | F_SF_009A_ADDR_BYTES_M);

	sf_conf1 |= F_SF_0099_DATA_HIT;
	if (len > 1) {
		sf_conf1 |= F_SF_0099_CONTINUE_WRITE;
		sf_conf2 |= F_SF_009A_CONTINUE_COUNT_EN;
	}

	writeb(sf_conf1, hs->iobase + R_SF_CONF1);
	writeb(sf_conf2, hs->iobase + R_SF_CONF2);

	writel(0, hs->iobase + R_SF_DMA_FLASH_ADDR);
	if (!IS_ALIGNED((u32)buf, DMA_ADDR_ALIGN) || !IS_ALIGNED(len, DMA_LEN_ALIGN)) {
		if (len <= BOUNCE_BUF_LEN) {
			if (hs->bounce_buf == NULL)
				hs->bounce_buf = memalign(DMA_ADDR_ALIGN, BOUNCE_BUF_LEN);
			memcpy(hs->bounce_buf, buf, len);
			dma_src = hs->bounce_buf;
		} else {
			align_addr = memalign(DMA_ADDR_ALIGN, ALIGN(len, DMA_LEN_ALIGN));
			if (align_addr == NULL) {
				dev_err(dev, "memalign %d fail\n", ALIGN(len, DMA_LEN_ALIGN));
				return;
			}
			memcpy(align_addr, buf, len);
			dma_src = align_addr;
		}
	}

	src = dma_src;
	while (copy_left) {
		u32 dma_copy_left;

		if (copy_left > DMA_LEN_MAX) {
			dma_copy_left = DMA_LEN_MAX & (~(DMA_LEN_ALIGN - 1));
		} else if (copy_left > DMA_LEN_ALIGN) {
			dma_copy_left = copy_left & (~(DMA_LEN_ALIGN - 1));
		} else {
			dma_copy_left = copy_left;
		}

		hc_spi_dma_transfer(hs, src, dma_copy_left, SPI_DMA_TX);
		src += dma_copy_left;
		copy_left -= dma_copy_left;
	}

	if (align_addr != NULL)
		free(align_addr);

	return;
}

static void hc_spi_transfer_rx(struct hc_spi *hs, void *buf, unsigned len)
{
	u32 copy_left;
	u8 *dst = (u8 *)buf;
	u8 *dma_dst = dst;
	u8 *cur_dst;
	u8 *align_addr = NULL;

	copy_left = len;

	writeb(0, hs->iobase + R_SF_CONF0);
	writeb(0, hs->iobase + R_SF_CONF1);
	writel(0, hs->iobase + R_SF_DMA_FLASH_ADDR);
	writel(0, hs->iobase + R_SF_DMA_MEM_ADDR);
	writel(0, hs->iobase + R_SF_SQI_COUNT);
	writel(0, hs->iobase + R_SF_ADDR_CONF);
	writel(0, hs->iobase + R_SF_DMA_CTRL);

	writeb(F_SF_0099_DATA_HIT, hs->iobase + R_SF_CONF1);

	writel(0, hs->iobase + R_SF_DMA_FLASH_ADDR);
	if (!IS_ALIGNED((u32)buf, DMA_ADDR_ALIGN) || !IS_ALIGNED(len, DMA_LEN_ALIGN)) {
		if (len <= BOUNCE_BUF_LEN) {
			if (hs->bounce_buf == NULL)
				hs->bounce_buf = memalign(DMA_ADDR_ALIGN, BOUNCE_BUF_LEN);
			dma_dst = hs->bounce_buf;
		} else {
			align_addr = memalign(DMA_ADDR_ALIGN, ALIGN(len, DMA_LEN_ALIGN));
			if (align_addr == NULL) {
				dev_err(dev, "memalign %d fail\n", ALIGN(len, DMA_LEN_ALIGN));
				return;
			}
			dma_dst = align_addr;
		}
	}

	cur_dst = dma_dst;
	while (copy_left) {
		u32 dma_copy_left;
		u32 body_len;
		u32 remain_len;

		if (copy_left > DMA_LEN_MAX)
			dma_copy_left = DMA_LEN_MAX & (~(DMA_LEN_ALIGN - 1));
		else
			dma_copy_left = copy_left;

		body_len = dma_copy_left & (~(DMA_LEN_ALIGN - 1));
		remain_len = dma_copy_left & (DMA_LEN_ALIGN - 1);

		if (body_len) {
			hc_spi_dma_transfer(hs, cur_dst, body_len, SPI_DMA_RX);
			cur_dst += body_len;
			copy_left -= body_len;
		}

		if (remain_len) {
			hc_spi_dma_transfer(hs, cur_dst, remain_len, SPI_DMA_RX);
			cur_dst += remain_len;
			copy_left -= remain_len;
		}
	}

	if (dma_dst != dst) {
		memcpy(dst, dma_dst, len);
		if (align_addr != NULL)
			free(align_addr);
	}
	return;
}

static unsigned int hc_spi_transfer_setup_mode(struct hc_spi *hs, struct spi_transfer *t)
{
	unsigned int mode = 0x0;

	if (!t->hw_transfers)
		mode = max(t->rx_nbits, t->tx_nbits);
	else {
		if (t->rx_len != 0)
			mode = t->cmd_nbits << 16 | t->addr_nbits << 8 | t->rx_nbits;
		else
			mode = t->cmd_nbits << 16 | t->addr_nbits << 8 | t->tx_nbits;
	}

	switch (mode) {
	case 0x020202:
		/*cmd + addr + data : 2 + 2 + 2*/
		hc_spi_set_multi_io(hs, SFLASH_MODE_6);
		break;
	case SPI_NBITS_QUAD:
	case 0x010104:
		/*cmd + addr + data : 1 + 1 + 4*/
		hc_spi_set_multi_io(hs, SFLASH_MODE_5);
		break;
	case 0x040404:
		/*cmd + addr + data : 4 + 4 + 4*/
		hc_spi_set_multi_io(hs, SFLASH_MODE_4);
		break;
	case 0x010404:
		/*cmd + addr + data : 1 + 4 + 4*/
		hc_spi_set_multi_io(hs, SFLASH_MODE_3);
		break;
	case 0x010202:
		/*cmd + addr + data : 1 + 2 + 2*/
		hc_spi_set_multi_io(hs, SFLASH_MODE_2);
		break;
	case SPI_NBITS_DUAL:
	case 0x010102:
		/*cmd + addr + data : 1 + 1 + 2*/
		hc_spi_set_multi_io(hs, SFLASH_MODE_1);
		break;
	case 0x010101:
	default:
		/*cmd + addr + data : 1 + 1 + 1*/
		hc_spi_set_multi_io(hs, SFLASH_MODE_0);
		break;
	}

	return mode;
}

static void hc_spi_set_cs(struct spi_device *spi, bool enable)
{
	struct hc_spi *hs = spi_controller_get_devdata(spi->master);
	u32 val;

	if (!enable) {
		if (hs->active_state) {
			pinmux_select_setting(hs->active_state);
		}
		val = readl(hs->iobase + R_SF_TIMING_CTRL);
		val &= ~(F_SF_00C8_CS_PROGRAM_M | F_SF_00C8_CS_PROGRAM_EN_M);
		val |= ((3 << F_SF_00C8_CS_PROGRAM_S) | F_SF_00C8_CS_PROGRAM_EN);
		writel(val, hs->iobase + R_SF_TIMING_CTRL);
	} else {
		val = readl(hs->iobase + R_SF_TIMING_CTRL);
		val &= ~F_SF_00C8_CS_PROGRAM_M;
		writel(val, hs->iobase + R_SF_TIMING_CTRL);
		val &= ~F_SF_00C8_CS_PROGRAM_EN;
		writel(val, hs->iobase + R_SF_TIMING_CTRL);
	}
}

static u32 hc_spi_addr_mapping(u32 dmaaddr, bool access)
{
	u32 pioaddr;
#if defined(CONFIG_SOC_HC17XX)
	pioaddr = dmaaddr;
#else
	u32 tmp_addr = dmaaddr & 0x00C00000;
	if (tmp_addr >= 0x00C00000)
		pioaddr = (dmaaddr - 0x00C00000);
	else if (tmp_addr >= 0x00800000)
		pioaddr = (dmaaddr - 0x00400000);
	else if (tmp_addr >= 0x00400000)
		pioaddr = (dmaaddr + 0x00400000);
	else
		pioaddr = (dmaaddr + 0x00C00000);
#endif

	if ((pioaddr & 0x00C00000) == 0x00C00000) {
		if (access) {
#if defined(CONFIG_SOC_HC17XX)
			REG32_CLR_BIT(0xb8800220, BIT(24));
			REG32_CLR_BIT(0xb8870000, BIT(9));
			REG32_SET_BIT(0xb8870000, BIT(8));
#endif
			REG32_SET_BIT(0xb8870000, BIT(0));
		} else {
#if defined(CONFIG_SOC_HC17XX)
			REG32_SET_BIT(0xb8800220, BIT(24));
#endif
			REG32_CLR_BIT(0xb8870000, BIT(0));
		}
	}
	return pioaddr;
}

static int __hc_hw_dma_spi_transfer_one(struct spi_master *master,
			       struct spi_device *spi,
			       struct spi_transfer *xfer)
{
	struct hc_spi *hs = spi_master_get_devdata(master);
	hs->spi = spi;

	u32 dmaaddr;
	u32 pioaddr;
	u32 copy_left;
	u32 dma_copy_left;
	u8 *src;
	u8 sf_conf1 = 0;
	u8 sf_conf2 = 0;

	writeb(0, hs->iobase + R_SF_CONF0);
	writeb(0, hs->iobase + R_SF_CONF1);
	writel(0, hs->iobase + R_SF_DMA_FLASH_ADDR);
	writel(0, hs->iobase + R_SF_DMA_MEM_ADDR);
	writel(0, hs->iobase + R_SF_SQI_COUNT);
	writel(0, hs->iobase + R_SF_ADDR_CONF);
	writel(0, hs->iobase + R_SF_DMA_CTRL);

	sf_conf1 = readb(hs->iobase + R_SF_CONF1);
	sf_conf2 = readb(hs->iobase + R_SF_CONF2);

	/* cmd */
	sf_conf1 |= F_SF_0099_CODE_HIT;
	writeb(xfer->cmd, hs->iobase + R_SF_CONF0);
	hs->single_byte = false;

	/* addr */
	pioaddr = dmaaddr = (u32)hs->piobase[hs->spi->chip_select];

	sf_conf2 |= F_SF_009A_ADDR_4BYTES;

	if (xfer->addr) {
		sf_conf1 |= F_SF_0099_ADDR_HIT;
		sf_conf2 &= ~(F_SF_009A_CONTINUE_COUNT_EN_M | F_SF_009A_ADDR_BYTES_M);

		switch (xfer->n_addr) {
		case 1:
			sf_conf2 |= F_SF_009A_ADDR_1BYTES;
			break;
		case 2:
			sf_conf2 |= F_SF_009A_ADDR_2BYTES;
			break;
		case 3:
			sf_conf2 |= F_SF_009A_ADDR_3BYTES;
			break;
		case 4:
			sf_conf2 |= F_SF_009A_ADDR_4BYTES;
			writel(F_SF_00B8_ADDR_BYTE_PROG_EN | (*(u8 *)(xfer->addr)), hs->iobase + R_SF_ADDR_CONF);
			break;
		}

		for (int i = xfer->n_addr - 1; i >= 0; i--) {
			dmaaddr |= (*(u8 *)(xfer->addr + i) << (8 * (xfer->n_addr - i - 1)));
		}
	}

	/* dummy */
	if (xfer->dummy_data) {
		sf_conf1 |= F_SF_0099_DUMMY_HIT;

		switch (xfer->dummy_data) {
		case 2:
			sf_conf1 |= F_SF_0099_DUMMY_2_NUM;
			break;
		case 3:
			sf_conf1 |= F_SF_0099_DUMMY_3_NUM;
			break;
		case 4:
			sf_conf1 |= F_SF_0099_DUMMY_4_NUM;
			break;
		case 1:
		default:
			sf_conf1 |= F_SF_0099_DUMMY_1_NUM;
			break;
		}
	}

	/* tx/rx data */
	if (xfer->tx_len) {
		sf_conf1 |= F_SF_0099_DATA_HIT;

		if (xfer->tx_len > 1) {
			sf_conf1 |= F_SF_0099_CONTINUE_WRITE;
			sf_conf2 |= F_SF_009A_CONTINUE_COUNT_EN;
		}

		writeb(sf_conf1, hs->iobase + R_SF_CONF1);
		writeb(sf_conf2, hs->iobase + R_SF_CONF2);

		u8 *src = (u8 *)xfer->tx_buf;
		u32 copy_left = xfer->tx_len;
		u8 *align_addr = NULL;

		if (!IS_ALIGNED((u32)src, DMA_ADDR_ALIGN) || !IS_ALIGNED(copy_left, DMA_LEN_ALIGN)) {
			if (copy_left <= BOUNCE_BUF_LEN) {
				if (hs->bounce_buf == NULL)
					hs->bounce_buf = memalign(DMA_ADDR_ALIGN, BOUNCE_BUF_LEN);
				src = hs->bounce_buf;
			} else {
				align_addr = memalign(DMA_ADDR_ALIGN, ALIGN(copy_left, DMA_LEN_ALIGN));
				if (align_addr == NULL) {
					dev_err(dev, "memalign %d fail\n", ALIGN(copy_left, DMA_LEN_ALIGN));
					return -ENOMEM;
				}
				src = align_addr;
			}
			memcpy(src, xfer->tx_buf, copy_left);
		}

		dma_copy_left = copy_left;
		while (copy_left) {
			if (dma_copy_left > DMA_LEN_MAX)
				dma_copy_left = DMA_LEN_MAX & (~(DMA_LEN_ALIGN - 1));

			writel(dmaaddr & F_SF_005C_DMA_FLASH_ADDR_M, hs->iobase + R_SF_DMA_FLASH_ADDR);
			hc_spi_dma_transfer(hs, src, dma_copy_left, SPI_DMA_TX);
			src += dma_copy_left;
			copy_left -= dma_copy_left;
			dmaaddr += dma_copy_left;
		}

		if (align_addr)
			free(align_addr);
	} else if (xfer->rx_len) {
		sf_conf1 |= F_SF_0099_DATA_HIT;

		if (xfer->rx_len > 1) {
			sf_conf1 |= F_SF_0099_CONTINUE_READ;
			sf_conf2 |= F_SF_009A_CONTINUE_COUNT_EN;
		}

		writeb(sf_conf1, hs->iobase + R_SF_CONF1);
		writeb(sf_conf2, hs->iobase + R_SF_CONF2);

		u8 *dst = xfer->rx_buf;
		u32 copy_left;
		u32 __copy_left = xfer->rx_len;
		bool access_over_16Mbyte = false;
		u8 *align_addr = NULL;

		if (!IS_ALIGNED((u32)dst, DMA_ADDR_ALIGN) || !IS_ALIGNED(__copy_left, DMA_LEN_ALIGN)) {
			if (__copy_left <= BOUNCE_BUF_LEN) {
				if (hs->bounce_buf == NULL)
					hs->bounce_buf = memalign(DMA_ADDR_ALIGN, BOUNCE_BUF_LEN);
				dst = hs->bounce_buf;
			} else {
				align_addr = memalign(DMA_ADDR_ALIGN, ALIGN(__copy_left, DMA_LEN_ALIGN));
				if (align_addr == NULL) {
					dev_err(dev, "memalign %d fail\n", ALIGN(__copy_left, DMA_LEN_ALIGN));
					return -ENOMEM;
				}
				dst = align_addr;
			}
		}

		while (__copy_left) {
			if (access_over_16Mbyte)
				writel(F_SF_00B8_ADDR_BYTE_PROG_EN | 0x01, hs->iobase + R_SF_ADDR_CONF);

			if ((dmaaddr & 0x00FFFFFF) + __copy_left > 0x1000000) {
				copy_left = 0x1000000 - (dmaaddr & 0x00FFFFFF);
				access_over_16Mbyte = true;
			} else
				copy_left = __copy_left;

			while (copy_left) {
				if (copy_left > DMA_LEN_MAX)
					dma_copy_left = DMA_LEN_MAX & (~(DMA_LEN_ALIGN - 1));
				else
					dma_copy_left = copy_left;

				writel(dmaaddr & F_SF_005C_DMA_FLASH_ADDR_M, hs->iobase + R_SF_DMA_FLASH_ADDR);
				if ((dmaaddr & 0x3) != 0) {
					hc_spi_dma_transfer(hs, dst, dma_copy_left, SPI_DMA_RX);
				} else {
					if ((dma_copy_left & (~(DMA_LEN_ALIGN - 1))) > 0)
						hc_spi_dma_transfer(hs, dst, dma_copy_left & (~(DMA_LEN_ALIGN - 1)),
								    SPI_DMA_RX);
					if (dma_copy_left & (DMA_LEN_ALIGN - 1)) {
						u32 tail = dma_copy_left & (~(DMA_LEN_ALIGN - 1));
						u32 remain = dma_copy_left & (DMA_LEN_ALIGN - 1);
						writel((dmaaddr + tail) & F_SF_005C_DMA_FLASH_ADDR_M,
						       hs->iobase + R_SF_DMA_FLASH_ADDR);
						hc_spi_dma_transfer(hs, dst + tail, remain, SPI_DMA_RX);
					}
				}
				dst += dma_copy_left;
				copy_left -= dma_copy_left;
				__copy_left -= dma_copy_left;
				dmaaddr += dma_copy_left;
			}
		}

		if (!IS_ALIGNED((u32)xfer->rx_buf, DMA_ADDR_ALIGN) || !IS_ALIGNED(xfer->rx_len, DMA_LEN_ALIGN)) {
			memcpy(xfer->rx_buf, (align_addr) ? align_addr : hs->bounce_buf, xfer->rx_len);
			if (align_addr)
				free(align_addr);
		}
	} else {
		writeb(sf_conf1, hs->iobase + R_SF_CONF1);
		writeb(sf_conf2, hs->iobase + R_SF_CONF2);

		u8 tmp = 0xA5;
		writel(dmaaddr & F_SF_005C_DMA_FLASH_ADDR_M, hs->iobase + R_SF_DMA_FLASH_ADDR);
		hc_spi_dma_transfer(hs, &tmp, 1, SPI_DMA_TX);
	}

	return 0;
}

static int hc_spi_transfer_one(struct spi_master *master,
			       struct spi_device *spi,
			       struct spi_transfer *xfer)
{
	struct hc_spi *hs = spi_master_get_devdata(master);
	unsigned long speed_hz;
	unsigned int mode;
	int ret = 0;

	hs->spi = spi;

	hc_spi_setup(spi);

	speed_hz = spi->max_speed_hz;
	if (xfer->speed_hz)
		speed_hz = xfer->speed_hz;
	if (speed_hz > hs->sclk)
		speed_hz = hs->sclk;

	hc_spi_set_clk_rate(hs, speed_hz);

	hc_spi_set_clock_mode(hs, spi->mode);

	mode = hc_spi_transfer_setup_mode(hs, xfer);

	if (xfer->hw_transfers) {
		ret = __hc_hw_dma_spi_transfer_one(master, spi, xfer);
		if (hs->single_byte == true)
			hc_spi_reset();
		hs->single_byte = false;
		return ret;
	}

	if (xfer->tx_buf != NULL && xfer->len != 0) {
		hc_spi_transfer_tx(hs, (void *)xfer->tx_buf, xfer->len);
	}

	if (xfer->rx_buf != NULL && xfer->len != 0) {
		hc_spi_transfer_rx(hs, xfer->rx_buf, xfer->len);
	}

	return 0;
}

static void hc_spi_interrupt(uint32_t priv)
{
	struct hc_spi *hs = (struct hc_spi *)priv;

	writel(F_SF_00A0_DMA_LEN_ERR_ST | F_SF_00A0_DMA_INT_ST, hs->iobase + R_SF_INT_ST);
	// writel(0 , hs->iobase + R_SF_DMA_CTRL);
	if (hs->spi)
		writel(0 | hs->spi->chip_select, hs->iobase + R_SF_DMA_CTRL);
	else
		writel(0, hs->iobase + R_SF_DMA_CTRL);

	complete(&hs->completion);

	return;
}

void hc_sf_spi_lock_async(void)
{
	xSemaphoreTakeRecursive(sf_lock, portMAX_DELAY);
}

void hc_sf_spi_unlock_async(void)
{
	xSemaphoreGiveRecursive(sf_lock);
}

static int hc_spi_prot_open(struct file *filep)
{
	hc_sf_spi_lock_async();
	return 0;
}

static int hc_spi_prot_close(struct file *filep)
{
	hc_sf_spi_unlock_async();
	return 0;
}

static const struct file_operations sf_file_ops = {
	.open = hc_spi_prot_open, /* open */
	.close = hc_spi_prot_close, /* close */
	.read = dummy_read, /* read */
	.write = dummy_write, /* write */
	.seek = NULL, /* seek */
	.ioctl = NULL, /* ioctl */
	.poll = NULL/* poll */
};

static void hc_spi_device_add(struct hc_spi *hs)
{
	register_driver("/dev/sf_protect", &sf_file_ops, 0666, NULL);
	return;
}

static void hc_spi_reset(void)
{
	REG32_SET_BIT((uint32_t)&RST_CTRL0, BIT14);
	usleep(10);
	REG32_CLR_BIT((uint32_t)&RST_CTRL0, BIT14);
}

static int hc_spi_probe(const char *node)
{
	struct spi_master *master;
	struct hc_spi *hs;
	size_t ctlr_size = ALIGN(sizeof(*master), 32);
	struct pinmux_setting *active_state;
	int np;
	int ret;
	unsigned long chipid = get_chip_id();

	np = fdt_node_probe_by_path(node);
	if (np < 0)
		return 0;

	master = kzalloc(sizeof(*hs) + ctlr_size, GFP_KERNEL);
	if (!master) {
		return -ENOMEM;
	}

	hc_clk_enable(SFLASH_CLK);
	hc_spi_reset();

	master->mode_bits = SPI_CPOL | SPI_CPHA | SPI_CS_HIGH | SPI_TX_DUAL |
			    SPI_TX_QUAD | SPI_RX_DUAL | SPI_RX_QUAD;
	master->setup = hc_spi_setup;
	master->transfer_one = hc_spi_transfer_one;
	master->set_cs = hc_spi_set_cs;
	master->name = "hc-sf-spi";

	spi_controller_set_devdata(master, (void *)master + ctlr_size);

	hs = spi_controller_get_devdata(master);

	sf_lock = xSemaphoreCreateRecursiveMutex();

	hs->iobase = (void *)&SFSPI0;
	hs->num_cs = 2;

	master->num_chipselect = hs->num_cs;

	hs->bounce_buf = NULL;
	hs->piobase = hs->inlinepiobase;
	if (get_processor_id() == 0 && ((get_chip_id() == 0x1600a) || (get_chip_id() == 0x1700a))) {
		hs->piobase[0] = (void *)0xaf000000; /* for CS0 */
		hs->piobase[1] = (void *)0xad000000; /* for CS1 */
		REG32_CLR_BIT(0xb8800220, BIT(24));
	} else {
		hs->piobase[0] = (void *)0xbf000000; /* for CS0 */
		hs->piobase[1] = (void *)0xbd000000; /* for CS1 */
	}

	hs->irq = (int)&SF_INTR;

	hs->sclk = 54000000;

	hs->active_state = fdt_get_property_pinmux(np, "active");
	if (hs->active_state) {
		pinmux_select_setting(hs->active_state);
	}

	fdt_get_property_u_32_index(np, "sclk", 0, (u32 *)&hs->sclk);
	if (hs->sclk > SFSPI_MAX_CLK)
		hs->sclk = SFSPI_MAX_CLK;

	master->max_speed_hz = hs->sclk;

	init_completion(&hs->completion);

	xPortInterruptInstallISR(hs->irq, hc_spi_interrupt, (uint32_t)hs);

	if (get_processor_id() == 0 && ((get_chip_id() == 0x1700a))) {
		REG32_CLR_BIT(0xb8870000, BIT(9));
		REG32_SET_BIT(0xb8870000, BIT(8));
	}

	ret = spi_register_master(master);
	if (ret) {
		dev_err(dev, "failed register spi master!\n");
		goto err_free_irq;
	}

	hc_spi_device_add(hs);

	return 0;

err_free_irq:
	xPortInterruptRemoveISR(hs->irq, hc_spi_interrupt);

err_put_master:
	free(master);

	return ret;
}

static int hc_spi_init(void)
{
	int rc = 0;

	rc = hc_spi_probe("/hcrtos/sfspi");

	return rc;
}

module_system(hc_spisf, hc_spi_init, NULL, 0)
