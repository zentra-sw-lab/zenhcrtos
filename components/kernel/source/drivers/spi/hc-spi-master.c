#define LOG_TAG "spim"
#define ELOG_OUTPUT_LVL ELOG_LVL_ALL
#include <kernel/elog.h>

#include <stdio.h>
#include <stdlib.h>
#include <stdio.h>
#include <sys/unistd.h>
#include <errno.h>
#include <kernel/module.h>
#include <kernel/completion.h>
#include <kernel/drivers/spi.h>
#include <kernel/lib/fdt_api.h>
#include <hcuapi/pinmux.h>
#include <hcuapi/gpio.h>
#include <linux/io.h>
#include <kernel/ld.h>
#include <linux/slab.h>
#include <linux/printk.h>
#include <linux/dma-mapping.h>
#include <linux/sched.h>
#include <linux/jiffies.h>
#include <kernel/drivers/hc_clk_gate.h>

#include "spi_reg_struct.h"

#define TMOD_TX_AND_RX				0x00 << 8
#define TMOD_TX_ONLY				0x01 << 8
#define TMOD_RX_ONLY				0x02 << 8
#define MOTOROLA_SPI				0x00 << 4
#define SCPOL_HIGH				0x01 << 6
#define SCPH_HIGH				0x01 << 6
#define SCPOL_LOW				0x00 << 6
#define SCPH_LOW				0x00 << 6
#define DFS_8BIT				0x07 << 0

#define FIFO_HALF				0x08
#define FIFO_LENGTH				16

#define DMA_TIMEOUT				msecs_to_jiffies(10000)
#define DMA_LEN_MIN				(0x100)

#define HC_SPIM_CLK				198 * 1000 * 1000

#define DMA_ADDR_ALIGN				(16)
#define DMA_LEN_ALIGN				(16)
#define SPI_DMA_BOUNCE_BUF_SIZE		(4096)

#define SPI_DMA_ALIGN_SIZE 16
#define SPI_DMA_OFFSET 16

struct hc_spim_priv {
	int			irq;
	int			err;

	uint32_t		dma;
	uint32_t		clk;
	uint32_t		sclk;
	uint32_t		mode;

	void			*base;

	struct pinctrl		*pctl;
	struct pinctrl_state	*active;

	struct spi_device	*spi;
	struct platform_device	*pdev;

	struct completion	completion;

	uint32_t 		num_cs;
	uint32_t 		cs_padctl;
	void*			tx_bounce_buf;
	void*			tx_bounce_buf_orig;
	void*			rx_bounce_buf;
	void*			rx_bounce_buf_orig;

	struct pinmux_setting 	*active_state;
	uint32_t		rx_smp_dly;
};

static void hc_spim_interrupt(uint32_t param)
{
	struct hc_spim_priv *priv	= (struct hc_spim_priv *)param;
	spi_reg_t *reg 			= (spi_reg_t *)priv->base;

	if (reg->isr.mstis) {
		complete(&priv->completion);
		reg->msticr.msticr = 1;
	}

	return;
}

static void hc_spim_set_cs(struct spi_device *spi, bool enable)
{
	struct hc_spim_priv *priv = spi_master_get_devdata(spi->master);
	if (priv->cs_padctl != PINPAD_INVALID)
		gpio_set_output(priv->cs_padctl, enable);

	return;
}

static void hc_spim_calcu_div(struct hc_spim_priv *priv, uint32_t clk)
{
	uint16_t div = 2, i = 2;
	spi_reg_t *reg = (spi_reg_t *)priv->base;
	uint32_t best_diff = 0xFFFFFFFF;
	uint32_t best_src_clk = 198000000;
	uint32_t best_div = 2;
	uint32_t best_clk_sel = 0;
	int s;

	const uint32_t src_clks[] = {
		198000000, // 00: 198M
		170000000, // 01: 170M
		148000000, // 10: 148M
		108000000  // 11: 108M
	};

	reg->ssienr.ssi_en = 0x00;

	for (s = 0; s < 4; s++) {
		for (i = 2; i <= 254; i += 2) {
			uint32_t actual_clk = src_clks[s] / i;
			uint32_t diff = abs(actual_clk - clk);

			if (diff < best_diff) {
				best_diff = diff;
				best_div = i;
				best_src_clk = src_clks[s];
				best_clk_sel = s;
			}
		}
	}

	uint32_t tmp = readl((uint32_t *)(&SYSIO0 + 0x90));
	tmp &= 0xFFCFFFFF;
	tmp |= (best_clk_sel << 20);
	writel(tmp, (uint32_t *)((uint32_t)&SYSIO0 + 0x90));

	reg->baudr.sckdv = best_div;

	reg->ssienr.ssi_en = 0x01;
}

static void hc_spim_set_bits_per_word(struct spi_controller *master, struct spi_device *spi, struct spi_transfer *xfer)
{
	struct hc_spim_priv *priv = spi_master_get_devdata(master);
	spi_reg_t *reg = (spi_reg_t *)priv->base;

	reg->ssienr.ssi_en = 0x00;

	if (0x4 <= xfer->bits_per_word && xfer->bits_per_word <= 0x10)
		reg->ctrl0.dfs = xfer->bits_per_word - 1;
	else
		reg->ctrl0.dfs = 0x7;

	reg->ssienr.ssi_en = 0x01;
}

static void hc_spim_set_lsb_first(struct spi_device *spi)
{
	struct hc_spim_priv *priv = spi_master_get_devdata(spi->master);

	spi_reg_t *reg = (spi_reg_t *)priv->base;

	reg->ssienr.ssi_en = 0x00;

	if (spi->mode & SPI_LSB_FIRST)
		reg->spi_lsbf.val = 0x01;
	else
		reg->spi_lsbf.val = 0x00;

	reg->ssienr.ssi_en = 0x01;
}

static void hc_spim_set_mode(struct spi_device *spi)
{
	struct hc_spim_priv *priv = spi_master_get_devdata(spi->master);

	spi_reg_t *reg = (spi_reg_t *)priv->base;

	reg->ssienr.ssi_en = 0x00;

	reg->ctrl0.scpol = (spi->mode & SPI_CPOL) ? 1 : 0;
	reg->ctrl0.scph = (spi->mode & SPI_CPHA) ? 1 : 0;

	reg->ssienr.ssi_en = 0x01;
}

static void hc_spim_init(struct hc_spim_priv *priv)
{
	spi_reg_t *reg = (spi_reg_t *)priv->base;

	reg->ssienr.ssi_en = 0x00;

	reg->ctrl0.tmod = 0x00;
	reg->rx_smp_dly.val = priv->rx_smp_dly;
	reg->ctrl0.dfs = 0x07;
	reg->ctrl0.frf = 0x00;
	reg->txftlr.tft = 0x0f;
	reg->dmalatr.dmalatr = 0x1f;
	reg->rxftlr.rft = 0xF;
	reg->rxftlr.rfafth = 0x1c;

	reg->spi_ctrlr0.pause_en = 1;
	reg->spi_lsbf.val	= 0x00;

	switch (priv->mode) {
	case 0:
		reg->ctrl0.scph	= 0;
		reg->ctrl0.scpol= 0;
		break;
	case 1:
		reg->ctrl0.scph	= 1;
		reg->ctrl0.scpol= 0;
		break;
	case 2:
		reg->ctrl0.scph	= 0;
		reg->ctrl0.scpol= 1;
		break;
	case 3:
		reg->ctrl0.scph	= 1;
		reg->ctrl0.scpol= 1;
		break;
	default:
		dev_err(&pdev->dev, "spi mode select error\n");
		break;
	}

	hc_spim_calcu_div(priv, priv->clk);

	reg->imr.val		= 0x00;
	reg->mvcr.val		= 0x00;
}

static int hc_spi_busy(struct hc_spim_priv *priv)
{
	unsigned long timeout_jiffies = 10000;
	unsigned long deadline;
	int timeout = 0;
	spi_reg_t *reg = (spi_reg_t *)priv->base;

	deadline = jiffies + timeout_jiffies;
	while (!timeout) {
		if (time_after_eq(jiffies, deadline))
			timeout = 1;

		if (reg->sr.busy == 0)
			return 0;

		cond_resched();
	}

	dev_err(&priv->pdev->dev, "spim busy time out\n");

	return -ETIMEDOUT;
}

static int hc_spi_rxfifo_no_empty(struct hc_spim_priv* priv)
{
	unsigned long timeout_jiffies = 10000;
	unsigned long deadline;
	int timeout = 0;
	spi_reg_t *reg = (spi_reg_t *)priv->base;

	deadline = jiffies + timeout_jiffies;
	while (!timeout) {
		if (time_after_eq(jiffies, deadline))
			timeout = 1;

		if (reg->sr.rfne == 1)
			return 0;

		cond_resched();
	}

	dev_err(&priv->pdev->dev, "rx fifo no empty time out\n");

	return -ETIMEDOUT;
}

static int hc_spi_txfifo_empty(struct hc_spim_priv* priv)
{
	unsigned long timeout_jiffies = 10000;
	unsigned long deadline;
	int timeout = 0;
	spi_reg_t *reg = (spi_reg_t *)priv->base;

	deadline = jiffies + timeout_jiffies;
	while (!timeout) {
		if (time_after_eq(jiffies, deadline))
			timeout = 1;

		if (reg->sr.tfe == 1)
			return 0;

		cond_resched();
	}

	dev_err(&priv->pdev->dev, "tx fifo full empty out\n");

	return -ETIMEDOUT;

}

static int hc_spi_txfifo_no_full(struct hc_spim_priv* priv)
{
	unsigned long timeout_jiffies = 10000;
	unsigned long deadline;
	int timeout = 0;
	spi_reg_t *reg = (spi_reg_t *)priv->base;

	deadline = jiffies + timeout_jiffies;
	while (!timeout) {
		if (time_after_eq(jiffies, deadline))
			timeout = 1;

		if (reg->sr.tfnf == 1)
			return 0;

		cond_resched();
	}

	dev_err(&priv->pdev->dev, "tx fifo no full time out\n");

	return -ETIMEDOUT;


}

static void hc_spi_pio_tx(struct hc_spim_priv *priv, uint8_t *buf, uint32_t len)
{

	int index = 0;
	spi_reg_t *reg = (spi_reg_t *)priv->base;

	reg->ssienr.ssi_en = 0x00;
	reg->ctrl1.ndf = 0x0;
	reg->ctrl0.tmod = 0x01;
	reg->ssienr.ssi_en = 0x01;

	while (index != len) {
		hc_spi_txfifo_no_full(priv);
		reg->dr_low[0] = buf[index++];
	}

	hc_spi_txfifo_empty(priv);

	return;
}

static void hc_spi_pio_rx(struct hc_spim_priv *priv, uint8_t *buf, uint32_t len)
{
	spi_reg_t *reg = (spi_reg_t *)priv->base;
	int index = 0;

	reg->ssienr.ssi_en = 0x00;
	reg->ctrl1.ndf = len - 1;
	reg->ctrl0.tmod = 0x02;
	reg->ssienr.ssi_en = 0x01;

	reg->dr_low[0] = 0x00;
	while (index != len) {
		hc_spi_rxfifo_no_empty(priv);
		buf[index++] = reg->dr_low[0];
	}
}

static int hc_spi_dma_tx(struct hc_spim_priv *priv, char *buf, unsigned len)
{
	dma_addr_t tx_dma;
	spi_reg_t *reg = (spi_reg_t *)priv->base;
	int ret = 0;

	tx_dma = dma_map_single(NULL, buf, len, DMA_TO_DEVICE);
	if (dma_mapping_error(&priv->pdev->dev, tx_dma)) {
		dev_err(&priv->pdev->dev, "DMA map tx fail!\n");
		return -ENOMEM;
	}

	init_completion(&priv->completion);

	reg->ssienr.ssi_en	= 0x00;
	reg->ctrl0.tmod		= 0x1;
	if ((reg->ctrl0.dfs + 1) > 8)
		reg->ctrl1.val = (len / 2) - 1;
	else
		reg->ctrl1.val = len - 1;
	reg->dmamwar		= 0;
	reg->dmamrar		= tx_dma & 0x0fffffff;
	reg->imr.val		= 0x20;
        reg->ser.ser            = 0x01;
	reg->ssienr.ssi_en	= 0x01;
	reg->dmacr.dmacr	= 0x01;

	if (wait_for_completion_timeout(&priv->completion, DMA_TIMEOUT) == 0) {
		dev_err(&priv->pdev->dev, "DMA tx time out!\n");
		ret = -ETIMEDOUT;
	}
	dma_unmap_single(NULL, tx_dma, len, DMA_TO_DEVICE);

	return ret;
}

static int hc_spi_dma_rx(struct hc_spim_priv *priv, char *buf, unsigned len)
{
	dma_addr_t rx_dma;
	spi_reg_t *reg = (spi_reg_t *)priv->base;
	int ret = 0;

	rx_dma = dma_map_single(NULL, buf, len, DMA_FROM_DEVICE);
	if (dma_mapping_error(&priv->pdev->dev, rx_dma)) {
	        dev_err(&priv->pdev->dev, "DMA map rx fail!\n");
	        return -ENOMEM;
	}

	init_completion(&priv->completion);

	reg->ssienr.ssi_en      = 0x00;
	reg->ctrl0.tmod         = 0x2;
	reg->imr.val            = 0x20;
	if ((reg->ctrl0.dfs + 1) > 8)
		reg->ctrl1.val = (len / 2) - 1;
	else
		reg->ctrl1.val = len - 1;
	reg->dmamwar            = rx_dma & 0x0fffffff;
	reg->dmamrar		= 0;
	reg->ssienr.ssi_en      = 0x01;
	reg->ser.ser            = 0x01;
	reg->dmacr.dmacr        = 0x01;

	if (wait_for_completion_timeout(&priv->completion, DMA_TIMEOUT) == 0) {
	        dev_err(&priv->pdev->dev, "DMA rx time out!\n");
	        ret = -ETIMEDOUT;
	}

	dma_unmap_single(NULL, rx_dma, len, DMA_FROM_DEVICE);

	return ret;
}

static int hc_spi_transfer_tx(struct hc_spim_priv *priv, char *buf, size_t ori_len)
{
	unsigned size = 0x10000;
	unsigned index = 0;
	unsigned tmp;
	char *src = buf;
	size_t len = ori_len;
	char *align_addr = NULL;
	void *alloc_ptr = NULL;
	int ret = 0;
	bool need_realloc = false;

	if (!IS_ALIGNED((u32)buf, SPI_DMA_ALIGN_SIZE) || !IS_ALIGNED(ori_len, SPI_DMA_ALIGN_SIZE) || ((u32)buf & SPI_DMA_ALIGN_SIZE) == 0) {
		need_realloc = true;
	}

	/*
	 * If the buffer is large than 64K, we must reallocate memory to ensure that
	 * the data is continuous in physical memory. But we don't know whether the
	 * buffer is continuous in physical memory, so we always reallocate memory.
	 */
	if (len > size)
		need_realloc = true;

	if (need_realloc) {
		size_t align_len = ALIGN(ori_len, SPI_DMA_ALIGN_SIZE);

		if (align_len <= SPI_DMA_BOUNCE_BUF_SIZE) {
			if (priv->tx_bounce_buf == NULL) {
				void *tmp_ptr = memalign(32, SPI_DMA_BOUNCE_BUF_SIZE + 32);
				if (tmp_ptr == NULL) {
					dev_err(dev, "memalign %d fail\n", SPI_DMA_BOUNCE_BUF_SIZE + 32);
					return -ENOMEM;
				}
				priv->tx_bounce_buf = (void *)((u8 *)tmp_ptr + 16);
				priv->tx_bounce_buf_orig = tmp_ptr;
			}
			memcpy(priv->tx_bounce_buf, buf, ori_len);
			src = (char *)priv->tx_bounce_buf;
		} else {
			size_t alloc_size = ALIGN(align_len, DMA_LEN_ALIGN) + 32;
			void *tmp_ptr = memalign(32, alloc_size);
			if (tmp_ptr == NULL) {
				dev_err(dev, "memalign %ld fail\n", alloc_size);
				return -ENOMEM;
			}
			alloc_ptr = tmp_ptr;
			align_addr = (char *)((u8 *)tmp_ptr + 16);
			memcpy(align_addr, buf, ori_len);
			src = align_addr;
		}
	}

	while (len != 0) {
		if (len > size)
			tmp = size;
		else
			tmp = len;

		ret = hc_spi_dma_tx(priv, src + index, tmp);
		if (ret)
			goto out;

		index += tmp;
		len -= tmp;
	}
out:
	if (alloc_ptr != NULL)
		free(alloc_ptr);

	return ret;
}

static int hc_spi_transfer_rx(struct hc_spim_priv *priv, void *buf, size_t ori_len)
{
	unsigned size = 0x10000;
	unsigned index = 0;
	unsigned tmp;
	char *dst = buf;
	size_t len = ori_len;
	char *align_addr = NULL;
	void *alloc_ptr = NULL;
	int ret = 0;
	bool need_realloc = false;

	if (!IS_ALIGNED((u32)buf, SPI_DMA_ALIGN_SIZE) || !IS_ALIGNED(ori_len, SPI_DMA_ALIGN_SIZE) || ((u32)buf & SPI_DMA_ALIGN_SIZE) == 0) {
		need_realloc = true;
	}

	if (need_realloc) {
		size_t align_len = ALIGN(ori_len, SPI_DMA_ALIGN_SIZE);

		if (align_len <= SPI_DMA_BOUNCE_BUF_SIZE) {
			if (priv->rx_bounce_buf == NULL) {
				void *tmp_ptr = memalign(32, SPI_DMA_BOUNCE_BUF_SIZE + 32);
				if (tmp_ptr == NULL) {
					dev_err(dev, "memalign %d fail\n", SPI_DMA_BOUNCE_BUF_SIZE + 32);
					return -ENOMEM;
				}
				priv->rx_bounce_buf = (void *)((u8 *)tmp_ptr + 16);
				priv->rx_bounce_buf_orig = tmp_ptr;
			}
			dst = (char *)priv->rx_bounce_buf;
		} else {
			size_t alloc_size = ALIGN(align_len, DMA_LEN_ALIGN) + 32;
			void *tmp_ptr = memalign(32, alloc_size);
			if (tmp_ptr == NULL) {
				dev_err(dev, "memalign %ld fail\n", alloc_size);
				return -ENOMEM;
			}
			alloc_ptr = tmp_ptr;
			align_addr = (char *)((u8 *)tmp_ptr + 16);
			dst = align_addr;
		}
	}

	while (len != 0) {
		if (len > size)
			tmp = size;
		else
			tmp = len;

		ret = hc_spi_dma_rx(priv, dst + index, tmp);
		if (ret)
			goto out;

		index += tmp;
		len -= tmp;
	}

out:
	if (need_realloc) {
		if (ori_len <= DMA_LEN_ALIGN) {
			memcpy(buf, priv->rx_bounce_buf, ori_len);
		} else {
			if (align_addr != NULL) {
				memcpy(buf, align_addr, ori_len);
				if (alloc_ptr != NULL)
					free(alloc_ptr);
			}
		}
	}

	return ret;
}

static void hc_spim_set_transfer_dummy(struct spi_controller *master, struct spi_device *spi, struct spi_transfer *xfer)
{
	struct hc_spim_priv *priv = spi_master_get_devdata(master);
	spi_reg_t *reg = (spi_reg_t *)priv->base;

	if (xfer->dummy_data) {
		reg->ssienr.ssi_en = 0x00;
		reg->spi_ctrlr0.dmy_cyc = xfer->dummy_data;
		reg->ssienr.ssi_en = 0x01;
	}
}

static int __hc_spi_transfer_full_duplex(struct hc_spim_priv *priv, char *txbuf, char *rxbuf, size_t len)
{
	int ret = 0;
	dma_addr_t rx_dma;
	dma_addr_t tx_dma;
	spi_reg_t *reg = (spi_reg_t *)priv->base;

	rx_dma = dma_map_single(NULL, rxbuf, len, DMA_FROM_DEVICE);
	if (dma_mapping_error(&priv->pdev->dev, rx_dma)) {
		dev_err(&priv->pdev->dev, "DMA map rx fail!\n");
		return -ENOMEM;
	}

	tx_dma = dma_map_single(NULL, txbuf, len, DMA_TO_DEVICE);
	if (dma_mapping_error(&priv->pdev->dev, tx_dma)) {
		dev_err(&priv->pdev->dev, "DMA map rx fail!\n");
		dma_unmap_single(NULL, rx_dma, len, DMA_FROM_DEVICE);
		return -ENOMEM;
	}

	init_completion(&priv->completion);

	reg->ssienr.ssi_en = 0x00;
	reg->ctrl0.tmod = 0x0;

	reg->imr.val = 0x20;
	if ((reg->ctrl0.dfs + 1) > 8)
		reg->ctrl1.val = (len / 2) - 1;
	else
		reg->ctrl1.val = len - 1;
	reg->dmamwar = rx_dma & 0x0fffffff;
	reg->dmamrar = tx_dma & 0x0fffffff;
	reg->ssienr.ssi_en = 0x01;
	reg->ser.ser = 0x01;
	reg->dmacr.dmacr = 0x01;

	if (wait_for_completion_timeout(&priv->completion, DMA_TIMEOUT) == 0) {
		dev_err(&priv->pdev->dev, "DMA rx time out!\n");
		ret = -ETIMEDOUT;
	}

	dma_unmap_single(NULL, tx_dma, len, DMA_TO_DEVICE);
	dma_unmap_single(NULL, rx_dma, len, DMA_FROM_DEVICE);

	return ret;
}

static int hc_spi_transfer_full_duplex(struct hc_spim_priv *priv, char *txbuf, char *rxbuf, size_t ori_len)
{
	int ret = 0;
	unsigned size = 0x10000;
	unsigned index = 0;
	unsigned tmp;
	char *src = txbuf;
	char *dst = rxbuf;
	size_t len = ori_len;
	char *rx_align_addr = NULL;
	char *tx_align_addr = NULL;
	void *rx_alloc_ptr = NULL;
	void *tx_alloc_ptr = NULL;
	bool need_tx_realloc = false;
	bool need_rx_realloc = false;

	if (!IS_ALIGNED((u32)txbuf, SPI_DMA_ALIGN_SIZE) || !IS_ALIGNED(ori_len, SPI_DMA_ALIGN_SIZE) || ((u32)txbuf & SPI_DMA_ALIGN_SIZE) == 0) {
		need_tx_realloc = true;
	}

	if (!IS_ALIGNED((u32)rxbuf, SPI_DMA_ALIGN_SIZE) || !IS_ALIGNED(ori_len, SPI_DMA_ALIGN_SIZE) || ((u32)rxbuf & SPI_DMA_ALIGN_SIZE) == 0) {
		need_rx_realloc = true;
	}

	size_t align_len = ALIGN(ori_len, SPI_DMA_ALIGN_SIZE);

	if (need_tx_realloc) {
		if (align_len <= SPI_DMA_BOUNCE_BUF_SIZE) {
			if (priv->tx_bounce_buf == NULL) {
				void *tmp_ptr = memalign(32, SPI_DMA_BOUNCE_BUF_SIZE + 32);
				if (tmp_ptr == NULL) {
					dev_err(&priv->pdev->dev, "memalign %d fail\n", SPI_DMA_BOUNCE_BUF_SIZE + 32);
					return -ENOMEM;
				}
				priv->tx_bounce_buf = (void *)((u8 *)tmp_ptr + SPI_DMA_OFFSET);
				priv->tx_bounce_buf_orig = tmp_ptr;
			}
			memcpy(priv->tx_bounce_buf, txbuf, ori_len);
			src = (char *)priv->tx_bounce_buf;
		} else {
			size_t alloc_size = ALIGN(align_len, DMA_LEN_ALIGN) + 32;
			void *tmp_ptr = memalign(32, alloc_size);
			if (tmp_ptr == NULL) {
				dev_err(&priv->pdev->dev, "memalign %ld fail\n", alloc_size);
				return -ENOMEM;
			}
			tx_alloc_ptr = tmp_ptr;
			tx_align_addr = (char *)((u8 *)tmp_ptr + SPI_DMA_OFFSET);
			memcpy(tx_align_addr, txbuf, ori_len);
			src = tx_align_addr;
		}
	}

	if (need_rx_realloc) {
		if (align_len <= SPI_DMA_BOUNCE_BUF_SIZE) {
			if (priv->rx_bounce_buf == NULL) {
				void *tmp_ptr = memalign(32, SPI_DMA_BOUNCE_BUF_SIZE + 32);
				if (tmp_ptr == NULL) {
					dev_err(&priv->pdev->dev, "memalign %d fail\n", SPI_DMA_BOUNCE_BUF_SIZE + 32);
					if (tx_alloc_ptr != NULL)
						free(tx_alloc_ptr);
					return -ENOMEM;
				}
				priv->rx_bounce_buf = (void *)((u8 *)tmp_ptr + SPI_DMA_OFFSET);
				priv->rx_bounce_buf_orig = tmp_ptr;
			}
			dst = (char *)priv->rx_bounce_buf;
		} else {
			size_t alloc_size = ALIGN(align_len, DMA_LEN_ALIGN) + 32;
			void *tmp_ptr = memalign(32, alloc_size);
			if (tmp_ptr == NULL) {
				dev_err(&priv->pdev->dev, "memalign %ld fail\n", alloc_size);
				if (tx_alloc_ptr != NULL)
					free(tx_alloc_ptr);
				return -ENOMEM;
			}
			rx_alloc_ptr = tmp_ptr;
			rx_align_addr = (char *)((u8 *)tmp_ptr + SPI_DMA_OFFSET);
			dst = rx_align_addr;
		}
	}

	while (len != 0) {
		if (len > size)
			tmp = size;
		else
			tmp = len;

		ret = __hc_spi_transfer_full_duplex(priv, src + index, dst + index, tmp);
		if (ret < 0)
			goto out;

		index += tmp;
		len -= tmp;
	}

out:
	if (need_rx_realloc) {
		if (align_len <= SPI_DMA_BOUNCE_BUF_SIZE) {
			memcpy(rxbuf, priv->rx_bounce_buf, ori_len);
		} else {
			if (rx_align_addr != NULL) {
				memcpy(rxbuf, rx_align_addr, ori_len);
				if (rx_alloc_ptr != NULL)
					free(rx_alloc_ptr);
			} else if (rx_alloc_ptr != NULL) {
				/* Safety check: if rx_align_addr is NULL but alloc_ptr is not, free it */
				free(rx_alloc_ptr);
			}
		}
	}

	if (tx_alloc_ptr != NULL)
		free(tx_alloc_ptr);

	return ret;
}

static int hc_spim_setup(struct spi_device *spi)
{
	hc_spim_set_lsb_first(spi);

	hc_spim_set_mode(spi);

	return 0;
}

static int hc_spim_transfer_one(struct spi_controller *master, 
		struct spi_device *spi,
		struct spi_transfer *xfer)
{
	struct hc_spim_priv *priv = spi_master_get_devdata(master);
	size_t len = xfer->len;

	uint32_t speed_hz = spi->max_speed_hz;

	if (xfer->speed_hz)
		speed_hz = xfer->speed_hz;
	if (speed_hz > priv->clk)
		speed_hz = priv->clk;

	hc_spim_calcu_div(priv, speed_hz);

	hc_spim_set_bits_per_word(master, spi, xfer);

	hc_spim_set_transfer_dummy(master, spi, xfer);

	if ((xfer->tx_buf != NULL) && (xfer->rx_buf != NULL))
		return hc_spi_transfer_full_duplex(priv, (char *)xfer->tx_buf, xfer->rx_buf, len);
	else {
		if ((xfer->tx_buf != NULL) && (xfer->len != 0))
			return hc_spi_transfer_tx(priv, (void *)xfer->tx_buf, len);

		if ((xfer->rx_buf != NULL) && (xfer->len != 0))
			return hc_spi_transfer_rx(priv, xfer->rx_buf, len);
	}

	return 0;
}

static int hc_spim_probe(const char *node, int id)
{
	struct spi_controller *master;
	struct hc_spim_priv *priv;
	size_t ctlr_size = ALIGN(sizeof(*master), 32);
	int np, ret;

	np = fdt_node_probe_by_path(node);
	if (np < 0) {
		printf("%s return at line %d (np=%d)\n", __func__, __LINE__, np);
		return 0;
	}

	master = kzalloc(sizeof(*priv) + ctlr_size, GFP_KERNEL);
	if (!master) {
		printf("%s return at line %d (-ENOMEM)\n", __func__, __LINE__);
		return -ENOMEM;
	}

	master->mode_bits = SPI_CPOL | SPI_CPHA | SPI_CS_HIGH | SPI_LSB_FIRST;
	master->bits_per_word_mask = SPI_BPW_RANGE_MASK(4, 16);

	master->setup		= hc_spim_setup;
	master->set_cs		= hc_spim_set_cs;
	master->transfer_one	= hc_spim_transfer_one;

	spi_controller_set_devdata(master, (void *)master + ctlr_size);

	priv = spi_controller_get_devdata(master);

	if (id == 0) {
		master->name = "hc-spi";
		priv->base = (void *)&SPIMASTER;
		priv->irq = (int)&SPI_MASTER_INTR;
#ifdef CONFIG_SOC_HC16XX
		hc_clk_enable(SPI_MASTER_CLK);
#elif defined(CONFIG_SOC_HC17XX)
//		hc_clk_enable(HC17_SPIM_CLK);
#endif
	} else {
		master->name = "hc-spi1";
		priv->base = (void *)&SPIMASTER1;
		priv->irq = (int)&SPI_MASTER1_INTR;
//		hc_clk_enable(HC17_SPIM1_CLK);
	}
	priv->num_cs = 1;
	master->num_chipselect = priv->num_cs;

	priv->active_state = fdt_get_property_pinmux(np, "active");
	if (priv->active_state) {
		pinmux_select_setting(priv->active_state);
	}

	priv->cs_padctl = PINPAD_INVALID;
	priv->clk = 100 * 1000 * 1000;
	priv->rx_smp_dly = 0x1;

	fdt_get_property_u_32_index(np, "cs-pin", 0, (u32 *)&priv->cs_padctl);
	fdt_get_property_u_32_index(np, "sclk", 0, (u32 *)&priv->clk);
	fdt_get_property_u_32_index(np, "transfer-mode", 0, (u32 *)&priv->mode);
	fdt_get_property_u_32_index(np, "rx_smp_dly", 0, (u32 *)&priv->rx_smp_dly);

	if (priv->cs_padctl != PINPAD_INVALID) {
		gpio_configure(priv->cs_padctl, GPIO_DIR_OUTPUT);
		gpio_set_output(priv->cs_padctl, 1);
	}

	master->max_speed_hz = priv->clk;

	init_completion(&priv->completion);

	xPortInterruptInstallISR(priv->irq, hc_spim_interrupt, (uint32_t)priv);

	hc_spim_init(priv);

	ret = spi_register_master(master);

	return 0;
}

static int hc_spim_initialize(void)
{
	int rc = 0;

	rc = hc_spim_probe("/hcrtos/spi-master", 0);
#ifdef CONFIG_SOC_HC17XX
	rc = hc_spim_probe("/hcrtos/spi-master1", 1);
#endif

	return rc;
}

module_system(spi_master, hc_spim_initialize, NULL, 0)
