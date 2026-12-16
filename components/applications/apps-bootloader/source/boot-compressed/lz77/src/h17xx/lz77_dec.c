#include <errno.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>

#include "h17xx_png_reg.h"
#include <kernel/io.h>

#include "lz77_table.h"

#define PLTE_TABLE_SIZE 1024
#define HCPNG_INT_ST_BIT    28
#define HCPNG_DEC_START_VAL 0x1
#define HCPNG_DEC_CONTINUE_VAL 0x2
#define IS_BIT_SET(data, bit) (((data) & (1 << (bit))) != 0)
#define HCPNG_IRQ_STATUS_MASK ((1U << DEC_INT_finish_int_offset) | \
			       (1U << DEC_INT_err_int_offset) | \
			       (1U << DEC_INT_bs_req_int_offset) | \
			       (1U << DEC_INT_lit_end_int_offset))
#define HCPNG_SYS_REG_BASE (0xb8800000)
#define HCPNG_CLK_REG (0xb8806310)
#define H17XX_CACHELINE     32

typedef enum {
	PNG_IRQ_INVAILD = 0,
	PNG_IRQ_FINISH = 8,
	PNG_IRQ_ERR,
	PNG_IRQ_BS_REQ,
	PNG_IRQ_LIT_END,
} png_irq_type_e;

typedef struct {
	lz77_info_t lz77;
	uint8_t *out_start_addr;
	uint8_t *bs_start_addr;
	size_t out_size;
} lz77_dec_info_t;

void cache_flush(void *src, unsigned long len, unsigned long cacheline);

static void *hclz77_memalign(size_t alignment, size_t size)
{
	uintptr_t raw_addr;
	uintptr_t aligned_addr;
	void *raw;

	if (alignment < sizeof(void *))
		alignment = sizeof(void *);

	raw = malloc(size + alignment - 1 + sizeof(void *));
	if (!raw)
		return NULL;

	raw_addr = (uintptr_t)raw + sizeof(void *);
	aligned_addr = (raw_addr + alignment - 1) & ~(uintptr_t)(alignment - 1);
	((void **)aligned_addr)[-1] = raw;

	return (void *)aligned_addr;
}

static void hclz77_free(void *ptr)
{
	if (ptr)
		free(((void **)ptr)[-1]);
}

static void destroy_lz77_info(lz77_dec_info_t *info)
{
	if (info->lz77.tb_start_addr) {
		hclz77_free(info->lz77.tb_start_addr);
		info->lz77.tb_start_addr = NULL;
	}

	if (info->lz77.swin_start_addr) {
		hclz77_free(info->lz77.swin_start_addr);
		info->lz77.swin_start_addr = NULL;
	}

	info->bs_start_addr = NULL;
	info->out_start_addr = NULL;
	info->out_size = 0;
}

static inline void hcpng_enable(void)
{
	REG32_SET_BIT(HCPNG_CLK_REG, 0x00000101);
}

static inline void hcpng_disable(void)
{
	REG32_CLR_BIT(HCPNG_CLK_REG, 0x00000101);
}

static void hcpng_hw_reset(void)
{
	REG32_SET_BIT(HCPNG_SYS_REG_BASE + 0x84, BIT25);
	REG32_CLR_BIT(HCPNG_SYS_REG_BASE + 0x84, BIT25);
}

static inline void hcpng_int_enable(void)
{
	REG32_SET_BIT(HCPNG_SYS_REG_BASE + 0x3C, BIT28);
}

static inline void hcpng_int_disable(void)
{
	REG32_CLR_BIT(HCPNG_SYS_REG_BASE + 0x3C, BIT28);
}

static void update_lz77_tb_regs(volatile PNG_Module_t *regs,
				const lz77_info_t *lz77_info)
{
	regs->fmt_cfg.bits.lz77_only = 1;
	regs->tb_update.bits.lz77_table_upd = lz77_info->huff_table_upd;
	regs->swin_lens.bits.slide_win_lens = lz77_info->slide_win_lens;
	regs->bs_cfg.bits.bs_last = lz77_info->bs_last;
	regs->fmt_cfg.bits.compr_mode = lz77_info->compressed_mode;
	regs->bs_bit_offset.bits.bs_bit_offset = lz77_info->bs_bit_offset;
	regs->bs_bit_lens.bits.bs_bit_lens = lz77_info->bs_bit_lens;
}

static void init_regs(volatile PNG_Module_t *regs,
		      const lz77_dec_info_t *dec_info)
{
	uint32_t out_start_phy_addr =
		(uint32_t)PHY_ADDR(dec_info->out_start_addr);
	uint32_t swin_start_phy_addr =
		(uint32_t)PHY_ADDR(dec_info->lz77.swin_start_addr);
	uint32_t tb_start_phy_addr =
		(uint32_t)PHY_ADDR(dec_info->lz77.tb_start_addr);

	regs->fmt_cfg.bits.lz77_only = 1;
	regs->tb_update.bits.plte_table_upd = 0;
	regs->pxl_start_addr.val = out_start_phy_addr;
	regs->swin_start_addr.val = swin_start_phy_addr;
	regs->tb_start_addr.val = tb_start_phy_addr;
	update_lz77_tb_regs(regs, &dec_info->lz77);
}

static int irq_handle_update_table(volatile PNG_Module_t *png_regs,
				   uint32_t *start_ctrl,
				   lz77_bit_stream_t *strm,
				   lz77_info_t *lz77_info)
{
	uint32_t hw_bit_offset =
		png_regs->hw_bit_offset.bits.hw_bs_bit_offset -
		png_regs->bs_bit_offset.bits.bs_bit_offset;
	int ret = LZ77_OK;

	lz77_bit_stream_skip_bits(strm, hw_bit_offset);

	do {
		ret = lz77_gen_table(lz77_info, strm,
				     lz77_info->tb_start_addr + PLTE_TABLE_SIZE,
				     false);
	} while (ret == -LZ77_BLOCK_ZERO_LEN);

	if (ret < 0)
		return ret;

	cache_flush(lz77_info->tb_start_addr,
		    PLTE_TABLE_SIZE + LZ77_TABLE_SIZE, H17XX_CACHELINE);

	update_lz77_tb_regs(png_regs, lz77_info);
	*start_ctrl = HCPNG_DEC_CONTINUE_VAL;

	return LZ77_OK;
}

static int start_and_get_irq_by_interrupt(volatile PNG_Module_t *png_regs,
					  uint32_t start_ctrl,
					  png_irq_type_e *irq_type)
{
	uint32_t irq_status;
	uint32_t status_bits;

	if (png_regs->bs_cfg.bits.bs_last) {
		png_regs->dec_int.val = 0x7;
	} else {
		png_regs->dec_int.val = 0xf;
	}
	png_regs->start_ctrl.val = start_ctrl;

	while (!REG32_GET_BIT(HCPNG_SYS_REG_BASE + 0x34, BIT28))
		;

	irq_status = png_regs->dec_int.val;
	if (IS_BIT_SET(irq_status, DEC_INT_err_int_offset))
		*irq_type = PNG_IRQ_ERR;
	else if (IS_BIT_SET(irq_status, DEC_INT_finish_int_offset))
		*irq_type = PNG_IRQ_FINISH;
	else if (IS_BIT_SET(irq_status, DEC_INT_lit_end_int_offset))
		*irq_type = PNG_IRQ_LIT_END;
	else if (IS_BIT_SET(irq_status, DEC_INT_bs_req_int_offset))
		*irq_type = PNG_IRQ_BS_REQ;
	else
		*irq_type = PNG_IRQ_INVAILD;

	/* First, reset, then disable the interrupt enable. */
	png_regs->dec_int.val = irq_status;
	png_regs->dec_int.val = 0x0;
	return LZ77_OK;
}

static int png_hw_decompress(volatile PNG_Module_t *png_regs,
			     lz77_dec_info_t *dec_info,
			     size_t bs_size)
{
	int ret = 0;
	lz77_bit_stream_t strm;
	uint32_t adler32;
	size_t swin_need_size;
	png_irq_type_e irq_type;
	uint32_t start_ctrl;

	lz77_bit_stream_init(&strm, dec_info->bs_start_addr, bs_size);
	adler32 = get_adler32(dec_info->bs_start_addr, bs_size);

	ret = lz77_gen_table(&dec_info->lz77, &strm,
			     dec_info->lz77.tb_start_addr + PLTE_TABLE_SIZE,
			     true);
	if (ret < 0)
		return ret;

	cache_flush(dec_info->lz77.tb_start_addr,
		    PLTE_TABLE_SIZE + LZ77_TABLE_SIZE, H17XX_CACHELINE);

	swin_need_size = 1 << (dec_info->lz77.slide_win_lens + 8);
	dec_info->lz77.swin_start_addr = hclz77_memalign(32, swin_need_size);
	if (!dec_info->lz77.swin_start_addr)
		return -LZ77_NO_MEM;

	memset(dec_info->lz77.swin_start_addr, 0, swin_need_size);
	cache_flush(dec_info->lz77.swin_start_addr, swin_need_size, H17XX_CACHELINE);

	init_regs(png_regs, dec_info);
	start_ctrl = HCPNG_DEC_START_VAL;

	hcpng_int_enable();

	while (1) {
		ret = start_and_get_irq_by_interrupt(png_regs, start_ctrl, &irq_type);
		if (ret < 0) break;

		if (irq_type == PNG_IRQ_ERR) {
			hcpng_hw_reset();
			ret = -LZ77_HW_DECOMPRESS_ERR;
			break;
		}
		if (irq_type == PNG_IRQ_FINISH)
			break;
		if (irq_type == PNG_IRQ_LIT_END || irq_type == PNG_IRQ_BS_REQ) {
			ret = irq_handle_update_table(png_regs, &start_ctrl, &strm,
						      &dec_info->lz77);
			if (ret < 0) break;
		}
	}

	hcpng_int_disable();
	if (ret < 0)
		return ret;
	if (png_regs->adler32.val != adler32)
		return -LZ77_ADLER32_CHECK_ERR;
	return LZ77_OK;
}

int lz77BuffToBuffDecompress(unsigned char *outData,
			     unsigned long *deompressedSize,
			     unsigned char *inData,
			     unsigned long inLength)
{
	int ret;
	volatile PNG_Module_t *png_regs = (PNG_Module_t *)PNG_BASE;
	lz77_dec_info_t dec_info = {0};

	if (!outData || !deompressedSize || !inData || inLength == 0)
		return -EINVAL;

	dec_info.lz77.tb_start_addr = hclz77_memalign(32,
						      PLTE_TABLE_SIZE +
						      LZ77_TABLE_SIZE);
	if (!dec_info.lz77.tb_start_addr)
		return -LZ77_NO_MEM;

	dec_info.bs_start_addr = inData;
	dec_info.out_start_addr = outData;
	dec_info.out_size = *deompressedSize;

	cache_flush(dec_info.bs_start_addr, inLength, H17XX_CACHELINE);

	hcpng_enable();
	hcpng_hw_reset();
	ret = png_hw_decompress(png_regs, &dec_info, inLength);
	if (ret < 0) {
		destroy_lz77_info(&dec_info);
		hcpng_disable();
		return ret;
	}

	*deompressedSize = png_regs->dec_byte_lens.val;

	destroy_lz77_info(&dec_info);
	hcpng_disable();
	return 0;
}
