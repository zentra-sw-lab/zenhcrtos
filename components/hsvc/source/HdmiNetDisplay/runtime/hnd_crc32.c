#include "hnd_crc32.h"

#ifdef __linux__
uint32_t crc32(uint32_t crc, const uint8_t *buf, uint32_t len)
{
	crc = ~crc;

	while (len--) {
		crc ^= *buf++;
		for (int bit = 0; bit < 8; bit++)
			crc = (crc >> 1) ^ (0xedb88320U & -(crc & 1U));
	}

	return ~crc;
}
#endif
