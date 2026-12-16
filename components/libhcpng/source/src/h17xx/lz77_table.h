#ifndef __LZ77_TABLE_H__
#define __LZ77_TABLE_H__

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include <kernel/io.h>

#ifdef __cplusplus
extern "C" {
#endif

/* LZ77 table size constant */
#define LZ77_TABLE_SIZE (784)

/* Maximum bits for Huffman codes */
#define LZ77_MAXBITS 15

/* FAR pointer modifier for compatibility */
#ifndef FAR
	#define FAR
#endif

typedef struct {
	unsigned char op;           /* operation, extra bits, table bits */
	unsigned char bits;         /* bits in this part of the code */
	unsigned short val;         /* offset in table or code value */
} lz77_code_t;

typedef struct {
	uint8_t slide_win_lens;     /* sliding window length */
	uint8_t bs_last;            /* is last block flag */
	uint8_t compressed_mode;    /* compression mode (0=none, 1=static, 2=dynamic) */
	uint8_t huff_table_upd;     /* huffman table update flag */
	uint32_t adler;             /* adler32 checksum */
	uint32_t bs_bit_offset;     /* bit stream offset */
	uint32_t bs_bit_lens;       /* bit stream length in bits */

	uint8_t *tb_start_addr;     /* table start address */
	uint8_t *swin_start_addr;   /* sliding window start address */
} lz77_info_t;

typedef struct {
	uint8_t *begin;             /* stream begin pointer */
	uint8_t *end;               /* stream end pointer */
	uint8_t *pos;               /* current position pointer */
	uint32_t hold;              /* bit buffer */
	uint8_t  bits;              /* number of bits in buffer */
} lz77_bit_stream_t;

typedef enum {
	LZ77_OK = 0x0000,
	LZ77_HEADER_CHECK_ERR = 0x1001,
	LZ77_LEN_CHECK_ERR,
	LZ77_INVALID_COMPRESSED_MODE,
	LZ77_INVALID_CODE_LENGTH,
	LZ77_OVER_SUBSCRIBED,
	LZ77_INCOMPLETE_SET,
	LZ77_ADLER32_CHECK_ERR,
	LZ77_INVALID_BIT_LEN_REPEAT,
	LZ77_BLOCK_ZERO_LEN,
} lz77_error_code_e;

int lz77_gen_table(lz77_info_t *lz77_info, lz77_bit_stream_t *strm,
				   uint8_t *table, bool is_first_bs);

static inline void lz77_bit_stream_init(lz77_bit_stream_t *strm, uint8_t *data, size_t size)
{
	strm->begin = data;
	strm->end = data + size;
	strm->pos = data;
	strm->hold = 0;
	strm->bits = 0;
}
				   
static inline uint32_t lz77_bit_stream_get_bits(lz77_bit_stream_t *strm, uint8_t num_bits)
{
	if (num_bits > 31) return strm->hold;
	return strm->hold & ((1U << num_bits) - 1);
}

static inline void lz77_bit_stream_drop_bits(lz77_bit_stream_t *strm, uint8_t num_bits)
{
	strm->hold >>= num_bits;
	strm->bits -= num_bits;
}

static inline int lz77_bit_stream_pull_byte(lz77_bit_stream_t *strm)
{
	if (strm->pos < strm->end) {
		strm->hold += (uint32_t)(*strm->pos++) << strm->bits;
		strm->bits += 8;
		return 0;
	}
	return -1;
}

static inline int lz77_bit_stream_need_bits(lz77_bit_stream_t *strm, uint8_t num_bits)
{
	while (strm->bits < num_bits) {
		int ret = lz77_bit_stream_pull_byte(strm);
		if (ret < -0) return ret;
	}
	return 0;
}

static inline void lz77_bit_stream_skip_bits(lz77_bit_stream_t *strm, size_t num_bits)
{
	if (num_bits < strm->bits) {
		lz77_bit_stream_drop_bits(strm, num_bits);
		return;
	}
	size_t skip_bytes = (num_bits - strm->bits) / 8;
	size_t skip_bits = (num_bits - strm->bits) % 8;
	
	/* reset bit buf */
	strm->hold = 0;
	strm->bits = 0;

	/* update pos and bits */
	strm->pos += skip_bytes;
	if (skip_bits > 0) {
		lz77_bit_stream_pull_byte(strm);
		lz77_bit_stream_drop_bits(strm, skip_bits);
	}
}

static inline size_t lz77_bit_stream_get_remain_bits(lz77_bit_stream_t *strm)
{
	return (strm->end - strm->pos) * 8 + strm->bits;
}

static inline size_t lz77_bit_stream_get_bit_offset(lz77_bit_stream_t *strm)
{
	size_t phy_addr = (size_t)PHY_ADDR(strm->pos);
	return phy_addr * 8 - strm->bits;
}

#ifdef __cplusplus
}
#endif

#endif /* __LZ77_TABLE_H__ */
