#ifndef __HCPNG_API_H_H_
#define __HCPNG_API_H_H_

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>
#include <stdbool.h>
#include <stdlib.h>
#include "png_type.h"

typedef struct {
	bool ckey_en;
	bool dither_en;
	hcpng_dither_mode_e dither_mode;
	uint16_t ckey_r;
	uint16_t ckey_g;
	uint16_t ckey_b;
	hcpng_pixel_output_format_e ofmt;
	void *(*alloc_cb)(void* ctx, size_t size);
	void *alloc_ctx;
} hcpng_opts_t;

int hcpng_open(void);

int hcpng_close(void);

int hcpng_dec(uint8_t **out, uint32_t *w, uint32_t *h,
				uint8_t *in, size_t insize, const hcpng_opts_t *opts);

int lz77BuffToBuffDecompress(unsigned char *outData, unsigned long *deompressedSize,
	unsigned char *inData, unsigned long inLength);

#ifdef __cplusplus
}
#endif

#endif /* __HCPNG_API_H_H_ */
