#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stdio.h>
#include "lz77_table.h"

#define LZ77_DEBUG_LEVEL 2
#define LZ77_LOG(level, prefix, ...) \
		do { \
			if (LZ77_DEBUG_LEVEL >= (level)) \
				printf(prefix __VA_ARGS__); \
		} while(0)

#define LZ77_DEBUG(...) LZ77_LOG(4, "[LZ77_DEBUG]", __VA_ARGS__)
#define LZ77_INFO(...)  LZ77_LOG(3, "[LZ77_INFO]", __VA_ARGS__)
#define LZ77_WARN(...)  LZ77_LOG(2, "[LZ77_WARN]", __VA_ARGS__)
#define LZ77_ERR(...)   LZ77_LOG(1, "[LZ77_ERROR]", __VA_ARGS__)

/* Utility macros */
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

int lz77_gen_codes_table(unsigned lens[], lz77_code_t FAR* FAR* code_table,
						 unsigned FAR* bits)
{
	unsigned len;      /* a code's length in bits */
	unsigned sym;      /* index of code symbols */
	unsigned min, max; /* minimum and maximum code lengths */
	unsigned root;     /* number of index bits for root table */
	unsigned curr;     /* number of index bits for current table */
	unsigned drop;     /* code bits to drop for sub-table */
	unsigned used;     /* code entries in table used */
	unsigned huff;     /* Huffman code */
	unsigned incr;     /* for incrementing code, index */
	unsigned fill;     /* index for replicating entries */
	unsigned low;      /* low bits for current root entry */
	unsigned mask;     /* mask for low root bits */
	lz77_code_t here;  /* table entry for duplication */
	lz77_code_t FAR* next; /* next available space in table */
	unsigned short work[19];
	unsigned short count[LZ77_MAXBITS + 1] = {0};
	unsigned short offs[LZ77_MAXBITS + 1];

	/* Count number of codes for each length */
	for (sym = 0; sym < 19; sym++) {
		count[lens[sym]]++;
	}

	/* Bound code lengths, force root to be within code lengths */
	root = *bits;
	for (max = LZ77_MAXBITS; max >= 1; max--) {
		if (count[max] != 0) break;
	}
	if (root > max) root = max;
	if (max == 0) {                     /* no symbols to code at all */
		here.op = (unsigned char)64;    /* invalid code marker */
		here.bits = (unsigned char)1;
		here.val = (unsigned short)0;
		**code_table = here;
		LZ77_ERR("Invalid code length\n");
		return -LZ77_INVALID_CODE_LENGTH;
	}
	for (min = 1; min < max; min++) {
		if (count[min] != 0) break;
	}
	if (root < min) root = min;

	/* Check for an over-subscribed or incomplete set of lengths */
	int left = 1;
	for (len = 1; len <= LZ77_MAXBITS; len++) {
		left <<= 1;
		left -= count[len];
		if (left < 0) return -LZ77_OVER_SUBSCRIBED; /* over-subscribed */
	}
	if (left > 0 && max != 1) return -LZ77_INCOMPLETE_SET;
	/* Generate offsets into symbol table for each length */
	offs[1] = 0;
	for (len = 1; len < LZ77_MAXBITS; len++) {
		offs[len + 1] = offs[len] + count[len];
	}

	/* Sort symbols by length, by symbol order within each length */
	for (sym = 0; sym < 19; sym++) {
		if (lens[sym] != 0) work[offs[lens[sym]]++] = (unsigned short)sym;
	}

	/* Initialize state for loop */
	huff = 0;             /* starting code */
	sym = 0;              /* starting code symbol */
	len = min;            /* starting code length */
	next = *code_table;   /* current table to fill in */
	curr = root;          /* current table index bits */
	drop = 0;             /* current bits to drop from code for index */
	low = (unsigned)(-1); /* trigger new sub-table when len > root */
	used = 1U << root;    /* use root table entries */
	mask = used - 1;      /* mask for comparing low */

	/* Process all codes and make table entries */
	for (;;) {
		/* Create table entry */
		here.bits = (unsigned char)(len - drop);
		here.op = (unsigned char)0;
		here.val = work[sym];

		/* Replicate for those indices with low len bits equal to huff */
		incr = 1U << (len - drop);
		fill = 1U << curr;
		min = fill; /* save offset to next table */
		do {
			fill -= incr;
			next[(huff >> drop) + fill] = here;
		} while (fill != 0);

		/* Increment code */
		incr = 1U << (len - 1);
		while (huff & incr) incr >>= 1;
		if (incr != 0) {
			huff &= incr - 1;
			huff += incr;
		} else {
			huff = 0;
		}

		/* Go to next symbol, update count, len */
		sym++;
		if (--(count[len]) == 0) {
			if (len == max) break;
			len = lens[work[sym]];
		}

		/* Create new sub-table if needed */
		if (len > root && (huff & mask) != low) {
			/* If first time, transition to sub-tables */
			if (drop == 0) drop = root;

			/* Increment past last table */
			next += min; /* here min is 1 << curr */

			/* Determine length of next table */
			curr = len - drop;
			left = (int)(1 << curr);
			while (curr + drop < max) {
				left -= count[curr + drop];
				if (left <= 0) break;
				curr++;
				left <<= 1;
			}

			/* Check for enough space */
			used += 1U << curr;

			/* Point entry in root table to sub-table */
			low = huff & mask;
			(*code_table)[low].op = (unsigned char)curr;
			(*code_table)[low].bits = (unsigned char)root;
			(*code_table)[low].val = (unsigned short)(next - *code_table);
		}
	}

	/* Fill in remaining table entry if code is incomplete */
	if (huff != 0) {
		here.op = (unsigned char)64; /* invalid code marker */
		here.bits = (unsigned char)(len - drop);
		here.val = (unsigned short)0;
		next[huff] = here;
	}

	/* Set return parameters */
	*bits = root;
	return LZ77_OK;
}

void lz77_gen_static_table(uint8_t *table, size_t table_size)
{
	static const uint32_t lit_vaild_byte = 0x1c0;
	static const uint32_t lit_range_len7 = 0x00170000;
	static const uint32_t lit_range_len8 = 0x00c70030;
	static const uint32_t lit_range_len9 = 0x01ff0190;
	static const uint32_t lit_offset_len_8_9 = 0x00ae0018;
	static const uint32_t lit_offset_len_10_11 = 0x011e011e;

	static const uint32_t dist_vaild_byte = 0x10;
	static const uint32_t dist_range_len5 = 0x001f0000;
	static const uint8_t dist_offset_after_len5 = 0x20;

	size_t table_pos = 0;
	memset(table, 0, table_size);
	memset(table, 0xff, 15 * sizeof(uint32_t)); /* Initialize to all 1s (invalid) */
	table_pos += 6 * sizeof(uint32_t);
	COPY_BYTES_AND_SKIP(table, table_pos, &lit_range_len7, sizeof(uint32_t), 0);    /* Length 7 range 0x0000-0x0017 */
	COPY_BYTES_AND_SKIP(table, table_pos, &lit_range_len8, sizeof(uint32_t), 0);    /* Length 8 range 0x0030-0x00c7 */

	/* Length 9 range 0x0190-0x01ff, lengths 10-15 invalid, skip */
	COPY_BYTES_AND_SKIP(table, table_pos, &lit_range_len9, sizeof(uint32_t), 6 * sizeof(uint32_t));
	/* Lower 15 bits indicate validity of lengths 1-15 */
	COPY_BYTES_AND_SKIP(table, table_pos, &lit_vaild_byte, sizeof(uint32_t), 0);

	table_pos += 6 * sizeof(uint16_t); /* Offsets for lengths 2-7 are 0 */
	COPY_BYTES_AND_SKIP(table, table_pos, &lit_offset_len_8_9, 2 * sizeof(uint16_t), 0); /* Offsets for lengths 8-9 */

	for (int i = 0; i < 3; i++) {
		COPY_BYTES_AND_SKIP(table, table_pos, &lit_offset_len_10_11, 2 * sizeof(uint16_t), 0); /* Offsets for lengths 10+ stay the same */
	}
	table_pos += 2 * sizeof(uint16_t);

	/* Symbol table for literals/lengths */
	for (uint16_t i = 256; i <= 279; i++) {
		COPY_BYTES_AND_SKIP(table, table_pos, &i, sizeof(uint16_t), 0);
	}
	for (uint16_t i = 0; i <= 143; i++) {
		COPY_BYTES_AND_SKIP(table, table_pos, &i, sizeof(uint16_t), 0);
	}
	for (uint16_t i = 280; i <= 285; i++) {
		COPY_BYTES_AND_SKIP(table, table_pos, &i, sizeof(uint16_t), 0);
	}
	for (uint16_t i = 144; i <= 255; i++) {
		COPY_BYTES_AND_SKIP(table, table_pos, &i, sizeof(uint16_t), 0);
	}
	table_pos += 2 * sizeof(uint16_t);

	/* Distance table range */
	memset(table + table_pos, 0xff, 15 * sizeof(uint32_t));
	table_pos += 4 * sizeof(uint32_t);
	COPY_BYTES_AND_SKIP(table, table_pos, &dist_range_len5, sizeof(uint32_t), 10 * sizeof(uint32_t));
	COPY_BYTES_AND_SKIP(table, table_pos, &dist_vaild_byte, sizeof(uint32_t), 0);

	/* Distance table offset */
	table_pos += 4 * sizeof(uint8_t); /* Offsets for lengths 2-5 are 0 */
	memset(table + table_pos, dist_offset_after_len5, 10 * sizeof(uint8_t)); /* Offsets for lengths 6-15 are 0x20 */
	table_pos += 12 * sizeof(uint8_t);

	/* Distance table symbols */
	for (unsigned char i = 0; i <= 31; i++) {
		table[table_pos++] = i;
	}
}

size_t lz77_gen_dynamic_table(unsigned short FAR* lens, unsigned codes,
							   uint8_t *table, size_t table_size, char type_name)
{
	unsigned sym; /* index of code symbols */
	unsigned short count[LZ77_MAXBITS + 1] = {0}; /* number of codes of each length */
	unsigned short offs[LZ77_MAXBITS + 2] = {0}; /* offsets in table for each length */
	unsigned next_code[LZ77_MAXBITS + 1] = {0};
	unsigned code = 0;
	unsigned short work[288] = {0}; /* 288 = 256 + 32 */
	unsigned max_min[LZ77_MAXBITS + 1] = {0};
	unsigned size = 0;
	size_t table_pos = 0;
	memset(table, 0, table_size);

	/* Count number of symbols for each code length */
	for (unsigned sym = 0; sym < codes; sym++) {
		count[lens[sym]]++;
	}

	/* Generate starting code for each length and offsets */
	offs[1] = 0;
	for (unsigned bits = 1; bits <= LZ77_MAXBITS; bits++) {
		next_code[bits] = code;             /* Starting code for current length */
		code = (code + count[bits]) << 1;   /* Starting code for next length */
		offs[bits + 1] = offs[bits] + count[bits];
	}

	/* Build bit stream table format */
	unsigned vaild_byte = 0;
	memset(max_min, 0xff, (LZ77_MAXBITS + 1) * sizeof(uint32_t));

	/* Handle special case of length 1 */
	if (count[1] == 1) {
		max_min[1] = 1;
		vaild_byte |= 1;
	} else if (count[1] == 2) {
		max_min[1] = 1 << 16 | 1;
		vaild_byte |= 1;
	} else if (count[1] > 2) {
		LZ77_ERR("parse huffman table Error\n");
		return 0;
	}

	/* Process lengths 2-15 */
	for (int i = 2; i <= LZ77_MAXBITS; i++) {
		if (count[i] > 0) {
			max_min[i] = (next_code[i] + count[i] - 1 << 16) | next_code[i];
			vaild_byte |= 1 << (i - 1);
		}
	}

	/* Write max/min codes: high 16 bits = max, low 16 bits = min, format: 32bit x 15 entries */
	COPY_BYTES_AND_SKIP(table, table_pos, max_min + 1, 15 * sizeof(uint32_t), 0);
	/* Write valid byte: 32 bits, only lower 15 bits are meaningful */
	COPY_BYTES_AND_SKIP(table, table_pos, &vaild_byte, sizeof(uint32_t), 0);

	if (type_name == 'L') {
		/* Literal/Length table */
		/* Offset table: 9bit -> 16bit, format: 16bit x 14 entries */
		COPY_BYTES_AND_SKIP(table, table_pos, &offs[2], (LZ77_MAXBITS - 1) * sizeof(uint16_t), 0);
		table_pos += 4; /* Pad with 2 x 16bit zeros */

		/* Symbol table */
		for (sym = 0; sym < codes; sym++) {
			if (lens[sym] != 0) work[offs[lens[sym]]++] = (uint16_t)sym;
		}
		COPY_BYTES_AND_SKIP(table, table_pos, work, codes * sizeof(uint16_t), 0);
		size = 0x2a0;
	} else if (type_name == 'D') {
		/* Distance table */
		/* Offset table: 5bit -> 8bit, format: 8bit x 14 entries */
		for (int i = 2; i <= LZ77_MAXBITS; i++) {
			table[table_pos++] = offs[i] & 0xff;
		}
		table_pos += 2; /* Pad with 2 x 8bit zeros */

		/* Symbol table */
		for (sym = 0; sym < codes; sym++) {
			if (lens[sym] != 0) work[offs[lens[sym]]++] = (uint16_t)sym;
		}
		for (unsigned i = 0; i < codes; i++) {
			table[table_pos++] = work[i] & 0xff;
		}
		size = 0x70;
	}
	return size;
}

int lz77_parse_dynamic_table(lz77_bit_stream_t* strm, uint8_t *table, size_t table_size)
{
	/* Code length code order as defined in RFC 1951 */
	static const uint8_t order[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5,
		11, 4, 12, 3, 13, 2, 14, 1, 15};
	lz77_code_t here;

	/* Read header: number of literal/length codes, distance codes, and code length codes */
	lz77_bit_stream_need_bits(strm, 14);
	unsigned nlen = lz77_bit_stream_get_bits(strm, 5) + 257;
	lz77_bit_stream_drop_bits(strm, 5);
	unsigned ndist = lz77_bit_stream_get_bits(strm, 5) + 1;
	lz77_bit_stream_drop_bits(strm, 5);
	unsigned ncode = lz77_bit_stream_get_bits(strm, 4) + 4;
	lz77_bit_stream_drop_bits(strm, 4);

	unsigned lenbits = 7;

	/* Read code length codes */
	unsigned codes[19] = { 0 };
	for (unsigned i = 0; i < ncode; i++) {
		lz77_bit_stream_need_bits(strm, 3);
		codes[order[i]] = lz77_bit_stream_get_bits(strm, 3);
		lz77_bit_stream_drop_bits(strm, 3);
	}

	/* Build code length Huffman table */
	lz77_code_t code_table[(1 << lenbits)];
	lz77_code_t FAR *code_table_ptr = code_table;
	int ret = lz77_gen_codes_table(codes, &code_table_ptr, &lenbits);
	if (ret != LZ77_OK) {
		return ret;
	}

	/* Decode literal/length and distance code lengths */
	unsigned short lens[320];
	uint8_t len = 0;
	unsigned i = 0;
	uint32_t consume_bits = 14 + ncode * 3;

	while ((i < nlen + ndist)) {
		/* Decode next code */
		for (;;) {
			here = code_table[lz77_bit_stream_get_bits(strm, lenbits)];
			if ((uint32_t)(here.bits) <= strm->bits) break;
			lz77_bit_stream_pull_byte(strm);
		}
		consume_bits += here.bits;
		uint8_t copy = 0;

		if (here.val < 16) {
			/* Literal code length */
			lz77_bit_stream_drop_bits(strm, here.bits);
			lens[i++] = here.val;
		} else if (here.val == 16) {
			/* Repeat previous code length 3-6 times */
			lz77_bit_stream_need_bits(strm, here.bits + 2);
			lz77_bit_stream_drop_bits(strm, here.bits);
			if (i == 0) {
				return -LZ77_INVALID_BIT_LEN_REPEAT;
			}
			copy = 3 + lz77_bit_stream_get_bits(strm, 2);
			consume_bits += 2;
			len = lens[i - 1];
			lz77_bit_stream_drop_bits(strm, 2);
		} else if (here.val == 17) {
			/* Repeat zero 3-10 times */
			lz77_bit_stream_need_bits(strm, here.bits + 3);
			lz77_bit_stream_drop_bits(strm, here.bits);
			copy = 3 + lz77_bit_stream_get_bits(strm, 3);
			consume_bits += 3;
			len = 0;
			lz77_bit_stream_drop_bits(strm, 3);
		} else if (here.val == 18) {
			/* Repeat zero 11-138 times */
			lz77_bit_stream_need_bits(strm, here.bits + 7);
			lz77_bit_stream_drop_bits(strm, here.bits);
			copy = 11 + lz77_bit_stream_get_bits(strm, 7);
			consume_bits += 7;
			len = 0;
			lz77_bit_stream_drop_bits(strm, 7);
		} else {
			LZ77_ERR("invalid code length\n");
			return -LZ77_INVALID_CODE_LENGTH;
		}

		/* Copy the code length */
		while (copy--) {
			lens[i++] = len;
		}
	}

	/* Generate literal/length and distance tables */
	size_t fill_size = lz77_gen_dynamic_table(lens, nlen, table, table_size, 'L');
	if (fill_size == 0)
		return -LZ77_OVER_SUBSCRIBED;
	fill_size = lz77_gen_dynamic_table(lens + nlen, ndist, table + fill_size, table_size - fill_size, 'D');
	if (fill_size == 0)
		return -LZ77_OVER_SUBSCRIBED;

	return LZ77_OK;
}

int lz77_gen_table(lz77_info_t *lz77_info, lz77_bit_stream_t *strm,
				   uint8_t *table, bool is_first_bs)
{
	int ret = LZ77_OK;
	/* Parse ZLIB header on first block */
	if (is_first_bs) {
		uint8_t cmf = *strm->pos++;
		uint8_t flg = *strm->pos++;

		/* Check compression method (should be DEFLATE = 8) */
		if ((cmf & 0x0f) == 0x08) {
			lz77_info->slide_win_lens = (cmf >> 4);
		}

		/* Verify header checksum */
		if (((flg + cmf * 256) % 31) == 0) {
			/* Check for preset dictionary */
			if ((flg & 0x20) == 0x20) {
				strm->pos += 4;
			}
		} else {
			LZ77_ERR("zlib header error\n");
			ret = -LZ77_HEADER_CHECK_ERR;
			return ret;
		}
	}

	/* Read block header */
	lz77_bit_stream_need_bits(strm, 3);
	lz77_info->bs_last = lz77_bit_stream_get_bits(strm, 1);
	lz77_bit_stream_drop_bits(strm, 1);
	uint32_t compressed_mode = lz77_bit_stream_get_bits(strm, 2);
	lz77_bit_stream_drop_bits(strm, 2);
	lz77_info->compressed_mode = compressed_mode != 0;

	/* Handle different compression modes */
	if (compressed_mode == 0) {
		/* No compression - stored block */
		lz77_bit_stream_drop_bits(strm, strm->bits % 8); /* Align to byte boundary */
		int ret = lz77_bit_stream_need_bits(strm, 32);
		if (ret < 0) {
			LZ77_ERR("data no enough, compressed_mode: %lu\n", compressed_mode);
			return -LZ77_LEN_CHECK_ERR;
		}
		uint32_t hold = lz77_bit_stream_get_bits(strm, 32);
		lz77_bit_stream_drop_bits(strm, 32);
		if ((hold & 0xffff) != ((hold >> 16) ^ 0xffff)) {
			LZ77_ERR("invalid stored block lengths, hold: %08lx\n", hold);
			return -LZ77_LEN_CHECK_ERR;
		} else {
			lz77_info->bs_bit_lens = (hold & 0xffff) * 8;
			if (lz77_info->bs_bit_lens == 0 && !lz77_info->bs_last) {
				return -LZ77_BLOCK_ZERO_LEN;
			}
		}
	} else if (compressed_mode == 1) {
		/* Static Huffman compression */
		lz77_gen_static_table(table, LZ77_TABLE_SIZE);
	} else if (compressed_mode == 2) {
		/* Dynamic Huffman compression */
		ret = lz77_parse_dynamic_table(strm, table, LZ77_TABLE_SIZE);
	} else {
		LZ77_ERR("invalid compressed mode: %lu\n", compressed_mode);
		return -LZ77_INVALID_COMPRESSED_MODE;
	}

	/* Update bit stream information */
	lz77_info->bs_bit_offset = lz77_bit_stream_get_bit_offset(strm);
	if (compressed_mode != 0) {
		lz77_info->bs_bit_lens = lz77_bit_stream_get_remain_bits(strm);
	}
	lz77_info->huff_table_upd = compressed_mode != 0;
	LZ77_DEBUG("update table\n");

	return ret;
}
