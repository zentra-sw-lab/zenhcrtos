#include <png_api.h>

int hcpng_open(void)
{
	return 0;
}


int hcpng_close(void)
{
	return 0;
}

int hcpng_dec(uint8_t **out, uint32_t *w, uint32_t *h,
				uint8_t *in, size_t insize, const hcpng_opts_t *opts)
{
	return -1;
}

int lz77BuffToBuffDecompress(unsigned char *outData, unsigned long *deompressedSize,
	unsigned char *inData, unsigned long inLength)
{
	return -1;
}
