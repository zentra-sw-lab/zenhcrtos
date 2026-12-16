#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <malloc.h>
#include <pthread.h>
#include <sys/mman.h>
#include <sys/ioctl.h>
#include <kernel/io.h>
#include <cpu_func.h>
#include <unistd.h>

#include <png_api.h>
#include <h17xx_png_reg.h>
#include <hcuapi/png.h>
#include "hcpng_internal.h"

#define HCPNG_DEV "/dev/png"
#define HCPNG_DEC_START_VAL		0x1
#define HCPNG_DEC_CONTINUE_VAL 	0x2
#define HCPNG_DEC_BUSY_MASK (1U << 6 - 1)
#define HCPNG_SWIN_EXTRA_MARGIN 256
#define IS_BIT_SET(data, bit) (((data) & (1 << (bit))) != 0)
#define UPDATE_REG(reg, val) (reg) = (val)

typedef struct {
	int png_fd;
	volatile PNG_Module_t *png_regs;
	pthread_mutex_t lock;
	uint32_t start_ctrl;
	int ref_cnt;
} hcpng_context_t;

static hcpng_context_t *g_ctx = NULL;

static uint8_t log2_uint8(uint8_t n)
{
	uint8_t cnt = 0;
	while (n > 1) {
		n >>= 1;
		cnt++;
	}
	return cnt;
}

static inline void write_reg(volatile PNG_Module_t *regs, const PNG_Module_t *regs_buf)
{
	uint32_t *addr = (uint32_t *)regs;
	uint32_t *buf = (uint32_t *)regs_buf;
	uint32_t *end = addr + sizeof(PNG_Module_t) / sizeof(uint32_t);
	for (; addr < end; addr++, buf++) {
		if (*addr != *buf) {
			*addr = *buf;
			HCPNG_DEBUG("Reg write: %p 0x%08X\n", addr, (unsigned int)*buf);
		}
	}
}

static bool is_png_dec_busy(volatile PNG_Module_t *regs)
{
	return regs->dec_status.val & HCPNG_DEC_BUSY_MASK;
}

static void hcpng_hw_reset(hcpng_context_t *ctx)
{
	int retry_cnt = 10;
	while(is_png_dec_busy(ctx->png_regs) && retry_cnt >= 0) {
		retry_cnt--;
		HCPNG_WARN("png busy, retry...\n");
		usleep(5000);
	}
	HCPNG_DEBUG("png reset\n");
	ioctl(g_ctx->png_fd, HCPNG_RESET);
}

static int hcpng_driver_init(hcpng_context_t *ctx)
{
	hcpng_hw_reset(ctx);
	ioctl(ctx->png_fd, HCPNG_REQUEST_IRQ);
	return 0;
}

int hcpng_open(void)
{
	int ret = 0;
	void *regs_addr = NULL;
	if (g_ctx) {
		g_ctx->ref_cnt++;
		return 0;
	}
	g_ctx = (hcpng_context_t *)calloc(1, sizeof(hcpng_context_t));
	if (!g_ctx) {
		HCPNG_ERR("ctx malloc failed.");
		ret = -ENOMEM;
		goto fail;
	}
	g_ctx->png_fd = open(HCPNG_DEV, O_RDWR);
	if (g_ctx->png_fd < 0) {
		HCPNG_ERR("Open %s error\n", HCPNG_DEV);
		ret = -1;
		goto fail;
	}

	ioctl(g_ctx->png_fd, HCPNG_GET_REGISTER, &regs_addr);
	if (regs_addr == NULL) {
		HCPNG_ERR("get register error.\n");
		ret = -1;
		goto fail;
	}

	g_ctx->png_regs = (PNG_Module_t *)regs_addr;
	pthread_mutex_init(&g_ctx->lock, NULL);
	hcpng_driver_init(g_ctx);

	g_ctx->ref_cnt++;
	return ret;
fail:
	if (g_ctx) {
		if (g_ctx->png_fd > 0)
			close(g_ctx->png_fd);
		free(g_ctx);
		g_ctx = NULL;
	}
	return ret;
}

int hcpng_close(void)
{
	if (g_ctx && --g_ctx->ref_cnt <= 0) {
		ioctl(g_ctx->png_fd, HCPNG_FREE_IRQ, 0);
		if (g_ctx->png_fd > 0)
			close(g_ctx->png_fd);
		free(g_ctx);
		g_ctx = NULL;
	}
	return 0;
}

static void update_lz77_tb_regs(volatile PNG_Module_t *regs, const lz77_info_t *lz77_info)
{
	/* huff table update */
	UPDATE_REG(regs->tb_update.bits.lz77_table_upd, lz77_info->huff_table_upd);

	/* slide windows length */
	UPDATE_REG(regs->swin_lens.bits.slide_win_lens, lz77_info->slide_win_lens);

	/* bs configure */
	UPDATE_REG(regs->bs_cfg.bits.bs_last, lz77_info->bs_last);

	/* fmt compressed mode */
	UPDATE_REG(regs->fmt_cfg.bits.compr_mode, lz77_info->compressed_mode);

	/* bs */
	UPDATE_REG(regs->bs_bit_offset.bits.bs_bit_offset, lz77_info->bs_bit_offset);
	UPDATE_REG(regs->bs_bit_lens.bits.bs_bit_lens, lz77_info->bs_bit_lens);
}

static void init_regs(volatile PNG_Module_t *regs, const png_info_t *png_info)
{
	/* pxl width and height */
	UPDATE_REG(regs->pxl_wh.bits.width, png_info->hdr.width);
	UPDATE_REG(regs->pxl_wh.bits.height, png_info->hdr.height);

	/* pxl pitch */
	UPDATE_REG(regs->pxl_pitch.bits.pic_pitch, png_info->pic_pitch);
	UPDATE_REG(regs->pxl_pitch.bits.output_fmt, png_info->pxl_ofmt);

	/* format configure */
	UPDATE_REG(regs->fmt_cfg.bits.bit_depth, log2_uint8(png_info->hdr.bit_depth));
	UPDATE_REG(regs->fmt_cfg.bits.color_type, png_info->hdr.color_type);
	UPDATE_REG(regs->fmt_cfg.bits.lz77_only, png_info->lz77_only);
	UPDATE_REG(regs->fmt_cfg.bits.clut_en, png_info->clut_en);
	UPDATE_REG(regs->fmt_cfg.bits.ckey_en, png_info->ckey_en);		/* TODO: when customed color key, priority to color key */
	UPDATE_REG(regs->fmt_cfg.bits.dither_en, png_info->dither_en);
	UPDATE_REG(regs->fmt_cfg.bits.dither_mode, png_info->dither_mode);

	/* color keying */
	if (png_info->hdr.color_type == COLOR_TYPE_GRAY 
		|| png_info->hdr.color_type == COLOR_TYPE_GRAY_ALPHA) {
		UPDATE_REG(regs->ckey_color.bits.color_blue, png_info->hdr.ckey_gray);
	} else {
		UPDATE_REG(regs->ckey_color.bits.color_blue, png_info->hdr.ckey_b);
	}
	UPDATE_REG(regs->ckey_color.bits.color_green, png_info->hdr.ckey_g);
	UPDATE_REG(regs->ckey_color.bits.color_red, png_info->hdr.ckey_r);

	/* bg color */
	UPDATE_REG(regs->bg_color.bits.bg_alpha, png_info->bg.a);
	UPDATE_REG(regs->bg_color.bits.bg_blue, png_info->bg.b);
	UPDATE_REG(regs->bg_color.bits.bg_green, png_info->bg.g);
	UPDATE_REG(regs->bg_color.bits.bg_red, png_info->bg.r);

	/* lz77 byte lens */
	UPDATE_REG(regs->byte_lens.bits.lz77_byte_lens, png_info->lz77_byte_lens);

	/* plte table update */
	UPDATE_REG(regs->tb_update.bits.plte_table_upd, png_info->plte_table_upd);

	/* pxl addr */
	uint32_t pxl_start_phy_addr = (uint32_t)PHY_ADDR(png_info->pxl_start_addr);
	UPDATE_REG(regs->pxl_start_addr.val, pxl_start_phy_addr);
	
	/* swin addr */
	uint32_t swin_start_phy_addr = (uint32_t)PHY_ADDR(png_info->lz77.swin_start_addr);
	UPDATE_REG(regs->swin_start_addr.val, swin_start_phy_addr);
	
	/* table addr */
	uint32_t tb_start_phy_addr = (uint32_t)PHY_ADDR(png_info->lz77.tb_start_addr);
	UPDATE_REG(regs->tb_start_addr.val, tb_start_phy_addr);

	/* lz77 */
	update_lz77_tb_regs(regs, &png_info->lz77);

	HCPNG_DEBUG("tb start phy addr: %p\n", (void *)tb_start_phy_addr);
	HCPNG_DEBUG("pxl start phy addr: %p\n", (void *)pxl_start_phy_addr);
	HCPNG_DEBUG("swin start phy addr: %p\n", (void *)swin_start_phy_addr);

	/* interrupt */
	UPDATE_REG(regs->dec_int.bits.finish_int_en, 1);
	UPDATE_REG(regs->dec_int.bits.err_int_en, 1);
	UPDATE_REG(regs->dec_int.bits.bs_req_int_en, 1);
	UPDATE_REG(regs->dec_int.bits.lit_end_int_en, 1);
}

static int irq_handle_update_table(hcpng_context_t *ctx, lz77_bit_stream_t *strm, lz77_info_t *lz77_info)
{
	uint32_t hw_bit_offset = ctx->png_regs->hw_bit_offset.bits.hw_bs_bit_offset - ctx->png_regs->bs_bit_offset.bits.bs_bit_offset;
	lz77_bit_stream_skip_bits(strm, hw_bit_offset);

	int ret = LZ77_OK;
	do {
		ret = lz77_gen_table(lz77_info, strm, lz77_info->tb_start_addr + PLTE_TABLE_SIZE, false);
		if (ret == -LZ77_BLOCK_ZERO_LEN)
			HCPNG_DEBUG("zero len block, skip\n");
	} while (ret == -LZ77_BLOCK_ZERO_LEN);
	if (ret < 0) {
		HCPNG_ERR("generate lz77 table err: %d\n", ret);
		return ret;
	}
	flush_cache(lz77_info->tb_start_addr + PLTE_TABLE_SIZE, LZ77_TABLE_SIZE);
	cache_invalidate(lz77_info->tb_start_addr + PLTE_TABLE_SIZE, LZ77_TABLE_SIZE);

	PNG_Module_t png_regs_buf = *(ctx->png_regs);
	update_lz77_tb_regs(&png_regs_buf, lz77_info);
	write_reg(ctx->png_regs, &png_regs_buf);

	g_ctx->start_ctrl = HCPNG_DEC_CONTINUE_VAL;
	return LZ77_OK;
}

static int irq_handle_err(hcpng_context_t *ctx)
{
	uint32_t err_state = ctx->png_regs->dec_status.val;
	if (IS_BIT_SET(err_state, DEC_STATUS_bs_err_offset)) {
		HCPNG_ERR("decode bs err\n");
		return -PNG_DEC_BS_ERR;
	} else if (IS_BIT_SET(err_state, DEC_STATUS_flt_err_offset)) {
		HCPNG_ERR("decode flt err\n");
		return -PNG_DEC_FLT_ERR;
	} else if (IS_BIT_SET(err_state, DEC_STATUS_lz77_err_offset)) {
		HCPNG_ERR("decode lz77 err\n");
		return -PNG_DEC_LZ77_ERR;
	} else if (IS_BIT_SET(err_state, DEC_STATUS_wbc_err_offset)) {
		HCPNG_ERR("decode wbc err\n");
		return -PNG_DEC_WBC_ERR;
	}
}

static png_irq_type_e get_irq_type(hcpng_context_t *ctx)
{
	uint32_t irq_status;
	ioctl(ctx->png_fd, HCPNG_GET_IRQ_STATUS, &irq_status);
	HCPNG_DEBUG("irq status: %x\n", (unsigned int)irq_status);
	if (IS_BIT_SET(irq_status, DEC_INT_err_int_offset)) {
		return PNG_IRQ_ERR;
	} else if (IS_BIT_SET(irq_status, DEC_INT_finish_int_offset)) {
		return PNG_IRQ_FINISH;
	} else if (IS_BIT_SET(irq_status, DEC_INT_lit_end_int_offset)) {
		return PNG_IRQ_LIT_END;
	} else if (IS_BIT_SET(irq_status, DEC_INT_bs_req_int_offset)) {
		return PNG_IRQ_BS_REQ;
	}
	return PNG_IRQ_INVAILD;
}

static int start_and_get_irq_by_interrupt(hcpng_context_t *ctx, png_irq_type_e *irq_type)
{
	int ret;
	ret = ioctl(g_ctx->png_fd, HCPNG_START_AND_SYNC_TIMEOUT, g_ctx->start_ctrl);
	if (ret < 0) {
		HCPNG_ERR("decode sync timeout\n");
		hcpng_hw_reset(g_ctx);
		pthread_mutex_unlock(&g_ctx->lock);
		return -PNG_DEC_TIMEOUT;
	}

	*irq_type = get_irq_type(g_ctx);
	return PNG_OK;
}

static int png_hw_decompress(png_info_t *png_info, size_t bs_size)
{
	int ret = PNG_OK;

	if (!g_ctx) {
		HCPNG_ERR("hcpng not initialized, call hcpng_open() first\n");
		return -PNG_UNKONWN_ERR;
	}

	/* Generate first lz77 table */
	lz77_bit_stream_t strm;
	lz77_bit_stream_init(&strm, png_info->bs_start_addr, bs_size);
	uint32_t adler32 = get_adler32(png_info->bs_start_addr, bs_size);

	ret = lz77_gen_table(&png_info->lz77, &strm, png_info->lz77.tb_start_addr + PLTE_TABLE_SIZE, true);
	if (ret < 0) {
		HCPNG_ERR("generate first lz77 table err: %d\n", ret);
		goto fail;
	}
	flush_cache(png_info->lz77.tb_start_addr, PLTE_TABLE_SIZE + LZ77_TABLE_SIZE);
	cache_invalidate(png_info->lz77.tb_start_addr, PLTE_TABLE_SIZE + LZ77_TABLE_SIZE);

	size_t swin_line_size = png_info->channel *
		DIV_CEIL(png_info->hdr.width * png_info->hdr.bit_depth, 8);
	if (png_info->pxl_ofmt == PIXEL_OUTPUT_FORMAT_RGB888) {
		swin_line_size = png_info->hdr.width * ofmt_to_byte_per_pixel(PIXEL_OUTPUT_FORMAT_ARGB8888);
	}
	size_t swin_need_size = (1U << (png_info->lz77.slide_win_lens + 8)) +
		swin_line_size + HCPNG_SWIN_EXTRA_MARGIN;
	HCPNG_DEBUG("swin need size: %lu\n", swin_need_size);
	png_info->lz77.swin_start_addr = memalign(32, swin_need_size);
	if (!png_info->lz77.swin_start_addr) {
		HCPNG_ERR("swin malloc failed, size: %lu\n", swin_need_size);
		ret = -PNG_NO_MEM;
		goto fail;
	}
	flush_cache(png_info->lz77.swin_start_addr, swin_need_size);
	cache_invalidate(png_info->lz77.swin_start_addr, swin_need_size);

	/* Init regs and start decoding */
	pthread_mutex_lock(&g_ctx->lock);

	PNG_Module_t png_regs_buf = *(g_ctx->png_regs);
	init_regs(&png_regs_buf, png_info);
	write_reg(g_ctx->png_regs, &png_regs_buf);

	g_ctx->start_ctrl = HCPNG_DEC_START_VAL;

	png_irq_type_e irq_type;

	while (1) {
		/* Wait hardware process */
		HCPNG_DEBUG("waiting for decoding...\n");
		ret = start_and_get_irq_by_interrupt(g_ctx, &irq_type);
		if (ret < 0) {
			goto fail;
		}

		HCPNG_DEBUG("irq type: %d\n", irq_type);
		if (irq_type == PNG_IRQ_ERR) {
			ret = irq_handle_err(g_ctx);
			hcpng_hw_reset(g_ctx);
			pthread_mutex_unlock(&g_ctx->lock);
			goto fail;
		} else if (irq_type == PNG_IRQ_FINISH) {
			HCPNG_DEBUG("status: %lu\n", g_ctx->png_regs->dec_status.val);
			break;
		} else if (irq_type == PNG_IRQ_LIT_END) {
			ret = irq_handle_update_table(g_ctx, &strm, &png_info->lz77);
			if (ret < 0) {
				goto fail;
			}
		} else if (irq_type == PNG_IRQ_BS_REQ) {
			ret = irq_handle_update_table(g_ctx, &strm, &png_info->lz77);
			if (ret < 0) {
				goto fail;
			}
		}
	}

	if (g_ctx->png_regs->adler32.val != adler32) {
		pthread_mutex_unlock(&g_ctx->lock);
		HCPNG_ERR("adler32 check failed, sw adler32: %lu, hw adler32: %lu\n", adler32, g_ctx->png_regs->adler32.val);
		ret = -ZLIB_ADLER32_CHECK_ERR;
		goto fail;
	}
	pthread_mutex_unlock(&g_ctx->lock);
	ret = PNG_OK;

fail:
	return ret;
}

int hcpng_dec(uint8_t **out, uint32_t *w, uint32_t *h,
				uint8_t *in, size_t insize, const hcpng_opts_t *opts)
{
	hcpng_opts_t _opts = {0};
	if (opts) {
		_opts = *opts;
	}
	int ret = PNG_OK;
	png_info_t png_info = {0};
	png_info.lz77.tb_start_addr = (uint8_t *)memalign(32, PLTE_TABLE_SIZE + LZ77_TABLE_SIZE);
	if (!png_info.lz77.tb_start_addr) {
		HCPNG_ERR("table malloc failed, size: %d\n", PLTE_TABLE_SIZE + LZ77_TABLE_SIZE);
		return -PNG_NO_MEM;
	}

	/* parse png chunk */
	idat_chunk_arr_t idat_chunks;
	init_idat_chunk_array(&idat_chunks, 16);
	ret = parse_chunks_and_read_data(in, insize, png_info.lz77.tb_start_addr, 
		&idat_chunks, &png_info.hdr);
	if (ret != PNG_OK) {
		HCPNG_ERR("parse chunk failed\n");
		goto fail;
	}

	/* merge all idat and build zlib stream to decoder */
	size_t bs_size = 0;
	bs_size = idat_chunks.total_size;
	png_info.bs_start_addr = malloc(idat_chunks.total_size);
	if (!png_info.bs_start_addr) {
		HCPNG_ERR("bs malloc failed, size: %lu\n", idat_chunks.total_size);
		ret = -PNG_NO_MEM;
		goto fail;
	}
	HCPNG_DEBUG("bit stream start addr: %p\n", png_info.bs_start_addr);
	uint8_t *pos = png_info.bs_start_addr;
	for (uint32_t i = 0; i < idat_chunks.count; i++) {
		memcpy(pos, idat_chunks.chunks[i].data, idat_chunks.chunks[i].size);
		pos += idat_chunks.chunks[i].size;
		if ((size_t)(pos - png_info.bs_start_addr) > bs_size) {
			HCPNG_ERR("An unknown error occurred during the concatenation of idat.\n");	/* TODO ? */
			HCPNG_ERR("The progress of IDAT processing: %lu / %lu\n", i, idat_chunks.count);
			ret = -PNG_UNKONWN_ERR;
			goto fail;
		}
	}
	flush_cache(png_info.bs_start_addr, bs_size);
	cache_invalidate(png_info.bs_start_addr, bs_size);
	free_idat_chunk_array(&idat_chunks);
	hcpng_pixel_output_format_e ofmt = match_in_out_format(&png_info, _opts.ofmt);
	if (ofmt == PNG_PIXEL_OUTPUT_FORMAT_INVALID) {
		HCPNG_ERR("invalid output format\n");
		ret = -PNG_UNSUPPORTED_PIXEL_OUTPUT_FMT;
		goto fail;
	}
	png_init_from_header(&png_info, ofmt);

	*w = png_info.hdr.width;
	*h = png_info.hdr.height;
	size_t pxl_size = png_info.hdr.height * png_info.pic_pitch;
	if (ofmt != _opts.ofmt) {
		pxl_size = png_info.hdr.width * png_info.hdr.height * ofmt_to_byte_per_pixel(_opts.ofmt);
	}
	HCPNG_DEBUG("pxl size: %lu\n", pxl_size);
	if (_opts.alloc_cb) {
		*out = _opts.alloc_cb(_opts.alloc_ctx, pxl_size);
	} else {
		*out = malloc(pxl_size);
	}
	if (!*out) {
		HCPNG_ERR("pxl malloc failed, size: %lu\n", pxl_size);
		ret = -PNG_NO_MEM;
		goto fail;
	}
	flush_cache(*out, pxl_size);
	HCPNG_DEBUG("pxl start addr: %p\n", *out);
	png_info.pxl_start_addr = *out;

	png_info.ckey_en = _opts.ckey_en;
	png_info.ckey.r = _opts.ckey_r;
	png_info.ckey.g = _opts.ckey_g;
	png_info.ckey.b = _opts.ckey_b;
	ret = png_hw_decompress(&png_info, bs_size);
	if (ret != PNG_OK) {
		HCPNG_ERR("png_hw_decompress failed\n");
		goto fail;
	}

	cache_invalidate(*out, pxl_size);
	if (ofmt != _opts.ofmt) {
		if (_opts.ofmt == PIXEL_OUTPUT_FORMAT_ARGB8888) {
			if (png_info.hdr.color_type == COLOR_TYPE_CLUT && png_info.hdr.bit_depth != 8) {
				clut124_to_argb(*out, png_info.hdr.width, png_info.hdr.height, (uint32_t *)png_info.lz77.tb_start_addr, png_info.hdr.bit_depth);
			} else if (png_info.hdr.color_type == COLOR_TYPE_GRAY) {
				gray_to_argb(*out, png_info.hdr.width, png_info.hdr.height);
			} else if (png_info.hdr.color_type == COLOR_TYPE_GRAY_ALPHA) {
				gray_alpha_to_argb(*out, png_info.hdr.width, png_info.hdr.height);
			}
		}
		/* TODO: other format convert */
	}

fail:
	/* Cleanup allocated resources */
	destroy_png_info(&png_info);
	return ret;
}

int lz77BuffToBuffDecompress(unsigned char *outData, unsigned long *deompressedSize,
	unsigned char *inData, unsigned long inLength)
{
	int ret = PNG_OK;
	png_info_t png_info = {0};

	if (!g_ctx) {
		HCPNG_ERR("hcpng not initialized, call hcpng_open() first\n");
		return -PNG_UNKONWN_ERR;
	}

	if (!outData || !deompressedSize || !inData || inLength == 0) {
		HCPNG_ERR("invalid parameters\n");
		return -PNG_UNKONWN_ERR;
	}

	/* Allocate Huffman table buffer (PLTE + LZ77 table) */
	png_info.lz77.tb_start_addr = memalign(32, PLTE_TABLE_SIZE + LZ77_TABLE_SIZE);
	if (!png_info.lz77.tb_start_addr) {
		HCPNG_ERR("table malloc failed, size: %d\n", PLTE_TABLE_SIZE + LZ77_TABLE_SIZE);
		return -PNG_NO_MEM;
	}

	/* Set lz77_only mode - hardware will ignore PNG-specific parameters */
	png_info.lz77_only = 1;

	/* Set input/output addresses */
	png_info.bs_start_addr = inData;
	png_info.pxl_start_addr = outData;

	flush_cache(png_info.bs_start_addr, inLength);
	cache_invalidate(png_info.bs_start_addr, inLength);
	ret = png_hw_decompress(&png_info, inLength);
	if (ret != PNG_OK) {
		HCPNG_ERR("lz77 hardware decompression failed, ret: %d\n", ret);
		goto fail;
	}

	/* Get decompressed size from hardware register */
	*deompressedSize = g_ctx->png_regs->dec_byte_lens.val;
	HCPNG_DEBUG("decompressed size: %lu\n", *deompressedSize);

fail:
	/* Cleanup allocated resources */
	png_info.bs_start_addr = NULL;
	destroy_png_info(&png_info);

	return ret;
}
