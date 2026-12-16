#include <stdlib.h>
#include <stdint.h>
#include "hcpng_internal.h"

#define MAXBITS 15
#ifndef FAR
	#define FAR
#endif

#define BYTES_TO_UINT16_BE(ptr) \
	((uint16_t)(((uint16_t)((uint8_t *)(ptr))[0] << 8) | \
				((uint16_t)((uint8_t *)(ptr))[1])))

#define BYTES_TO_UINT32_BE(ptr) \
	((uint32_t)(((uint32_t)((uint8_t *)(ptr))[0] << 24) | \
				((uint32_t)((uint8_t *)(ptr))[1] << 16) | \
				((uint32_t)((uint8_t *)(ptr))[2] << 8) | \
				((uint32_t)((uint8_t *)(ptr))[3])))

#define COPY_BYTES_AND_SKIP(base_ptr, offset, data, copy_size, skip_size) \
	do { \
		memcpy((base_ptr + offset), (data), (copy_size)); \
		(offset) += ((copy_size) + (skip_size)); \
	} while(0)

#define PNG_CHUNK_TYPE_IHDR  BYTES_TO_UINT32_BE("IHDR")
#define PNG_CHUNK_TYPE_IDAT  BYTES_TO_UINT32_BE("IDAT")
#define PNG_CHUNK_TYPE_PLTE  BYTES_TO_UINT32_BE("PLTE")
#define PNG_CHUNK_TYPE_tRNS  BYTES_TO_UINT32_BE("tRNS")

typedef struct {
	unsigned char op;           /* operation, extra bits, table bits */
	unsigned char bits;         /* bits in this part of the code */
	unsigned short val;         /* offset in table or code value */
} code;

/* TODO: more format */
hcpng_pixel_output_format_e match_in_out_format(const png_info_t *png_info, hcpng_pixel_output_format_e ofmt)
{
	if (ofmt == PIXEL_OUTPUT_FORMAT_ARGB8888) {
		if (png_info->hdr.color_type == COLOR_TYPE_CLUT
			&& png_info->hdr.bit_depth != 8) {
			return PIXEL_OUTPUT_FORMAT_CLUT8;
		} else if (png_info->hdr.color_type == COLOR_TYPE_GRAY) {
			return PIXEL_OUTPUT_FORMAT_CLUT8;
		} else if (png_info->hdr.color_type == COLOR_TYPE_GRAY_ALPHA) {
			return PIXEL_OUTPUT_FORMAT_RGB565;
		}
	}
	return ofmt;
}

/* Index color value in-place */
void clut124_to_argb(uint8_t *pxl_data, uint32_t w, uint32_t h,
					 const uint32_t *plte_tble, uint8_t bit_depth)
{
	uint32_t bytes_per_row = DIV_CEIL(w * bit_depth, 8);

	uint32_t mask = (1 << bit_depth) - 1;

	for (int y = h - 1; y >= 0; y--) {
		for (int x = w - 1; x >= 0; x--) {
			uint32_t bit_pos = y * bytes_per_row * 8 + x * bit_depth;
			uint32_t byte_pos = bit_pos / 8;
			uint32_t bit_offset = bit_pos % 8;

			uint32_t index = (pxl_data[byte_pos] >> (8 - bit_depth - bit_offset)) & mask;
			uint32_t argb_pos = y * w + x;

			*((uint32_t *)pxl_data + argb_pos) = plte_tble[index];
		}
	}
}

void gray_to_argb(uint8_t *pxl_data, uint32_t w, uint32_t h)
{
	for (int y = h - 1; y >= 0; y--) {
		for (int x = w - 1; x >= 0; x--) {
			uint32_t gray_val = pxl_data[y * w + x];
			uint32_t argb_color = 0xFF000000 | (gray_val << 16) | (gray_val << 8) | gray_val;
			uint32_t argb_pos = y * w + x;
			*((uint32_t *)pxl_data + argb_pos) = argb_color;
		}
	}
}

void gray_alpha_to_argb(uint8_t *pxl_data, uint32_t w, uint32_t h)
{
	for (int y = h - 1; y >= 0; y--) {
		for (int x = w - 1; x >= 0; x--) {
			uint32_t gray_val = pxl_data[y * w * 2 + x * 2];
			uint32_t alpha_val = pxl_data[y * w * 2 + x * 2 + 1];
			uint32_t argb_color = (alpha_val << 24) | (gray_val << 16) | (gray_val << 8) | gray_val;
			uint32_t argb_pos = y * w + x;
			*((uint32_t *)pxl_data + argb_pos) = argb_color;
		}
	}
}

void init_idat_chunk_array(idat_chunk_arr_t *arr, size_t initial_capacity)
{
	if (initial_capacity == 0) {
		HCPNG_ERR("Invalid initial_capacity: 0\n");
		arr->chunks = NULL;
		arr->count = 0;
		arr->total_size = 0;
		arr->capacity = 0;
		return;
	}

	arr->chunks = (png_chunk_t *)malloc(initial_capacity * sizeof(png_chunk_t));
	if (!arr->chunks) {
		HCPNG_ERR("Failed to allocate chunks array (%zu entries)\n", initial_capacity);
		arr->count = 0;
		arr->total_size = 0;
		arr->capacity = 0;
		return;
	}

	arr->count = 0;
	arr->total_size = 0;
	arr->capacity = initial_capacity;
}

void add_idat_chunk(idat_chunk_arr_t *arr, png_chunk_t *chunk)
{
	if (arr->count >= arr->capacity) {
		/* Safety check: prevent malloc(0) if capacity is 0 */
		if (arr->capacity == 0) {
			HCPNG_ERR("Cannot expand array with zero capacity\n");
			return;
		}

		/* Safety check: prevent integer overflow */
		if (arr->capacity > SIZE_MAX / 2 / sizeof(png_chunk_t)) {
			HCPNG_ERR("Capacity overflow when expanding array\n");
			return;
		}

		png_chunk_t *new_chunks = malloc(2 * arr->capacity * sizeof(png_chunk_t));
		if (!new_chunks) {
			HCPNG_ERR("Failed to expand chunks array (from %zu to %zu entries)\n",
			          arr->capacity, 2 * arr->capacity);
			return;
		}
		for (uint32_t i = 0; i < arr->capacity; ++i) {
			new_chunks[i] = arr->chunks[i];
		}
		arr->capacity *= 2;
		free(arr->chunks);
		arr->chunks = new_chunks;
	}
	arr->chunks[arr->count++] = *chunk;
	arr->total_size += chunk->size;
}

void free_idat_chunk_array(idat_chunk_arr_t *arr)
{
	free(arr->chunks);
}

int ofmt_to_byte_per_pixel(hcpng_pixel_output_format_e ofmt)
{
	switch (ofmt) {
	case PIXEL_OUTPUT_FORMAT_ARGB8888:
		return 4;
	case PIXEL_OUTPUT_FORMAT_RGB888:
		return 3;
	case PIXEL_OUTPUT_FORMAT_ARGB4444:
	case PIXEL_OUTPUT_FORMAT_ARGB1555:
	case PIXEL_OUTPUT_FORMAT_RGB565:
	case PIXEL_OUTPUT_FORMAT_RGB444:
		return 2;
	case PIXEL_OUTPUT_FORMAT_CLUT8:
		return 1;
	default:
		return -1;
	}
}

int color_type_to_channel_count(hcpng_color_type_e ct)
{
	switch (ct) {
	case COLOR_TYPE_GRAY:
		return 1;
	case COLOR_TYPE_GRAY_ALPHA:
		return 2;
	case COLOR_TYPE_TRUE_COLOR:
		return 3;
	case COLOR_TYPE_TRUE_COLOR_ALPHA:
		return 4;
	case COLOR_TYPE_CLUT:
		return 1;
	default:
		return -1;
	}
}

int png_init_from_header(png_info_t *png_info, hcpng_pixel_output_format_e ofmt)
{
	int byte_per_pixel = ofmt_to_byte_per_pixel(ofmt);
	if (byte_per_pixel == -1) {
		HCPNG_ERR("Unsupported pixel output format\n");
		return -PNG_UNSUPPORTED_PIXEL_OUTPUT_FMT;
	}

	int channel = color_type_to_channel_count(png_info->hdr.color_type);
	if (channel == -1) {
		HCPNG_ERR("Unsupported color type\n");
		return -PNG_UNSUPPORTED_COLOR_TYPE;
	}
	png_info->clut_en = png_info->hdr.color_type == COLOR_TYPE_CLUT && ofmt != PIXEL_OUTPUT_FORMAT_CLUT8;
	png_info->pxl_ofmt = ofmt;
	png_info->channel = channel;
	png_info->pic_pitch = DIV_CEIL(png_info->hdr.width * byte_per_pixel * png_info->hdr.bit_depth, 8);
	png_info->plte_table_upd = (png_info->hdr.color_type == COLOR_TYPE_CLUT);
	png_info->lz77_byte_lens =
		png_info->hdr.height * (DIV_CEIL(channel * png_info->hdr.width * png_info->hdr.bit_depth, 8) + 1);
	png_info->lz77_only = 0;
	return PNG_OK;
}

void destroy_png_info(png_info_t *png_info)
{
	if (png_info->lz77.tb_start_addr) {
		free(png_info->lz77.tb_start_addr);
		png_info->lz77.tb_start_addr = NULL;
	}
	if (png_info->lz77.swin_start_addr) {
		free(png_info->lz77.swin_start_addr);
		png_info->lz77.swin_start_addr = NULL;
	}
	if (png_info->bs_start_addr) {
		free(png_info->bs_start_addr);
		png_info->bs_start_addr = NULL;
	}
}

static int parse_ihdr(uint8_t *data, size_t data_size, ihdr_t *ihdr)
{
	if (data_size < 13) {
		HCPNG_ERR("Invalid IHDR data size\n");
		return -PNG_INVALID_IHDR_SIZE;
	}

	ihdr->width = BYTES_TO_UINT32_BE(data);
	ihdr->height = BYTES_TO_UINT32_BE(data + 4);
	ihdr->bit_depth = data[8];
	ihdr->color_type = data[9];
	ihdr->compression = data[10];
	ihdr->filter = data[11];
	ihdr->interlace = data[12];

	if (ihdr->compression != 0) {
		HCPNG_ERR("Unsupported compression method\n");
		return -PNG_UNSUPPORTED_COMPRESSION_METHOD;
	}
	if (ihdr->filter != 0) {
		HCPNG_ERR("Unsupported filter method\n");
		return -PNG_UNSUPPORTED_FILTER_METHOD;
	}
	if (ihdr->interlace >= 1) {
		HCPNG_ERR("Unsupported interlace method\n");
		return -PNG_UNSUPPORTED_INTERLACE_METHOD;
	}

	return PNG_OK;
}

static void gen_plte_tble(const png_chunk_t *palette, const png_chunk_t *trans,
							uint8_t *plte_tble)
{
	size_t pos = 0;
	uint8_t trans_data[256];
	memset(trans_data, 255, sizeof(trans_data));
	if (trans)
		memcpy(trans_data, trans->data, trans->size);
	for (size_t i = 0, insertIndex = 0; i + 2 < palette->size; i += 3, insertIndex++) {
		plte_tble[pos++] = palette->data[i + 2];
		plte_tble[pos++] = palette->data[i + 1];
		plte_tble[pos++] = palette->data[i];
		plte_tble[pos++] = trans_data[insertIndex];
	}
}

static size_t read_chunk(uint8_t *data, size_t data_size, png_chunk_t *chunk)
{
	size_t data_pos = 0;
	chunk->size = BYTES_TO_UINT32_BE(data);
	data_pos += 4;

	if (chunk->size <= 0 || (chunk->size + 12) > data_size) {
		HCPNG_DEBUG("Invalid chunk size, %lu\n", chunk->size);
		return 0;
	}
	chunk->type = BYTES_TO_UINT32_BE(data + data_pos);
	data_pos += 4;
	chunk->data = data + data_pos;
	data_pos += chunk->size;
	chunk->crc = BYTES_TO_UINT32_BE(data + data_pos);
	data_pos += 4;
	return data_pos;
}

int parse_chunks_and_read_data(uint8_t *png_data_start, size_t png_data_size, uint8_t *plte_tble_ptr, 
								idat_chunk_arr_t* idat_chunks, ihdr_t *ihdr)
{
	if (png_data_size < sizeof(PNG_HEADER)) {
		HCPNG_ERR("Invalid PNG header\n");
		return -PNG_FILE_TRUNCATED;
	}
	uint8_t header[8];
	uint8_t *png_data_pos = png_data_start;
	memcpy(header, png_data_pos, sizeof(header));
	png_data_pos += sizeof(header);

	bool png_valid = memcmp(header, PNG_HEADER, sizeof(PNG_HEADER)) == 0;

	if (!png_valid) {
		HCPNG_ERR("Invalid PNG signature\n");
		return -PNG_INVALID_SIGNATURE;
	}
	png_chunk_t palette_data = {0};
	png_chunk_t chunk = {0};
	bool ihdr_valid = false;
	bool is_trns_valid = false;

	while (1) {
		if (png_data_pos - png_data_start < 4) {
			break;
		}
		size_t remain_data_size = png_data_size - (png_data_pos - png_data_start);
		size_t read_bytes = read_chunk(png_data_pos, remain_data_size, &chunk);
		if (read_bytes) {
			png_data_pos += read_bytes;
		} else {
			break;
		}

		if (chunk.type == PNG_CHUNK_TYPE_IHDR) {
			int ret = parse_ihdr(chunk.data, chunk.size, ihdr);
			if (ret != PNG_OK) {
				HCPNG_ERR("Invalid IHDR chunk\n");
				return ret;
			}
			ihdr_valid = true;
		} else if (chunk.type == PNG_CHUNK_TYPE_PLTE) {
			palette_data = chunk;
		} else if (chunk.type == PNG_CHUNK_TYPE_tRNS) {
			if (ihdr->color_type == COLOR_TYPE_CLUT) {
				gen_plte_tble(&palette_data, &chunk, plte_tble_ptr);
				is_trns_valid = true;
			} else if (ihdr->color_type == COLOR_TYPE_GRAY) {
				ihdr->ckey_gray = BYTES_TO_UINT16_BE(chunk.data);
			} else if (ihdr->color_type == COLOR_TYPE_TRUE_COLOR) {
				ihdr->ckey_r = BYTES_TO_UINT16_BE(chunk.data);
				ihdr->ckey_g = BYTES_TO_UINT16_BE(chunk.data + 2);
				ihdr->ckey_b = BYTES_TO_UINT16_BE(chunk.data + 4);
			} else {
				HCPNG_WARN("tRNS chunk not supported for color type.\n");
			}
		} else if (chunk.type == PNG_CHUNK_TYPE_IDAT) {
			add_idat_chunk(idat_chunks, &chunk);
		}
	}
	if (!ihdr_valid) {
		HCPNG_ERR("IHDR chunk missing\n");
		return -PNG_FILE_TRUNCATED;
	}
	if (!is_trns_valid && ihdr->color_type == COLOR_TYPE_CLUT) {
		gen_plte_tble(&palette_data, NULL, plte_tble_ptr);
	}
	return PNG_OK;
}

uint32_t get_adler32(uint8_t *data, size_t size)
{
	if (size < 4) {
		HCPNG_ERR("Invalid data size for adler32\n");
		return -1U;
	}
	return BYTES_TO_UINT32_BE(data + size - 4);
}
