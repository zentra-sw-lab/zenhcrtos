#ifndef __HCPNG_DRV_H__
#define __HCPNG_DRV_H__

#include <stdint.h>
#include <string.h>
#include <stdbool.h>
#include <stdio.h>

#include <png_type.h>
#include "lz77_table.h"

#define PLTE_TABLE_SIZE                     (1024)

#define HCPNG_DEBUG_LEVEL 2
#define HCPNG_LOG(level, prefix, ...) \
		do { \
			if (HCPNG_DEBUG_LEVEL >= (level)) \
				printf(prefix __VA_ARGS__); \
		} while(0)

#define HCPNG_DEBUG(...) HCPNG_LOG(4, "[PNG_DEBUG]", __VA_ARGS__)
#define HCPNG_INFO(...)  HCPNG_LOG(3, "[PNG_INFO]", __VA_ARGS__)
#define HCPNG_WARN(...)  HCPNG_LOG(2, "[PNG_WARN]", __VA_ARGS__)
#define HCPNG_ERR(...)   HCPNG_LOG(1, "[PNG_ERROR]", __VA_ARGS__)

#define DIV_CEIL(a, b) (((a) + (b) - 1) / (b))

static const uint8_t PNG_HEADER[8] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n'};

typedef enum {
	PNG_IRQ_INVAILD = 0,
	PNG_IRQ_FINISH = 8,
	PNG_IRQ_ERR,
	PNG_IRQ_BS_REQ,
	PNG_IRQ_LIT_END,
} png_irq_type_e;

typedef enum {
	PNG_BUSY = 0,
	TB_UPD_BUSY,
	BS_BUSY,
	LZ77_DEC_BUSY,
	LZ77_OUT_BUSY,
	FLT_BUSY,
	WBC_BUSY,
	BS_ERR = 16,
	LZ77_ERR,
	FLT_ERR,
	WBC_ERR,
} png_status_type_e;

typedef struct {
	uint8_t a;
	uint8_t r;
	uint8_t g;
	uint8_t b;
} color_t;

typedef struct {
	uint32_t width;
	uint32_t height;
	hcpng_color_type_e color_type;
	uint8_t bit_depth;
	uint8_t compression;
	uint8_t filter;
	uint8_t interlace;
	uint16_t ckey_gray;
	uint16_t ckey_r;
	uint16_t ckey_g;
	uint16_t ckey_b;
} ihdr_t;

typedef struct {
	// png header
	ihdr_t hdr;
	int lz77_byte_lens;
	uint8_t channel;
	uint8_t clut_en;
	uint8_t lz77_only;
	size_t pic_pitch;

	// png process
	hcpng_pixel_output_format_e pxl_ofmt;
	uint8_t dither_en;
	uint8_t dither_mode;
	uint8_t ckey_en;
	color_t bg;
	color_t ckey;
	int plte_table_upd;

	// inflate
	lz77_info_t lz77;

	// address
	uint8_t *pxl_start_addr;
	uint8_t *bs_start_addr;
} png_info_t;

typedef struct {
	uint8_t *begin;
	uint8_t *end;
	uint8_t *pos;
	uint32_t hold;
	uint8_t  bits;
} png_bit_stream_t;

typedef struct {
	size_t size;
	uint32_t type;
	uint8_t *data;
	uint32_t crc;
} png_chunk_t;

typedef struct {
	size_t count;
	size_t capacity;
	size_t total_size;
	png_chunk_t *chunks;
} idat_chunk_arr_t;

void init_idat_chunk_array(idat_chunk_arr_t *arr, size_t initial_capacity);

void add_idat_chunk(idat_chunk_arr_t *arr, png_chunk_t *chunk);

void free_idat_chunk_array(idat_chunk_arr_t *arr);

uint32_t get_adler32(uint8_t *data, size_t size);

/* png interface */
int ofmt_to_byte_per_pixel(hcpng_pixel_output_format_e ofmt);

int png_init_from_header(png_info_t *png_info, hcpng_pixel_output_format_e ofmt);

void destroy_png_info(png_info_t *png_info);

int gen_lz77_table(lz77_info_t *lz77_info, png_bit_stream_t *strm,
					uint8_t *table, bool is_first_bs);

int parse_chunks_and_read_data(uint8_t *png_data_start, size_t png_data_size, uint8_t *plte_tble_ptr, 
					idat_chunk_arr_t* idat_chunks, ihdr_t *ihdr);

void clut124_to_argb(uint8_t *pxl_data, uint32_t w, uint32_t h,
	const uint32_t *plte_tble, uint8_t bit_depth);

void gray_to_argb(uint8_t *pxl_data, uint32_t w, uint32_t h);

void gray_alpha_to_argb(uint8_t *pxl_data, uint32_t w, uint32_t h);

hcpng_pixel_output_format_e match_in_out_format(const png_info_t *png_info, hcpng_pixel_output_format_e ofmt);

#endif
