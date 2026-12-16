#ifndef HSVC_HND_CRC32_H
#define HSVC_HND_CRC32_H

#include <stdint.h>
#include <stddef.h>

#ifdef __HCRTOS__
#include <crc32.h>
#else
uint32_t crc32(uint32_t crc, const uint8_t *buf, uint32_t len);
#endif

#endif
