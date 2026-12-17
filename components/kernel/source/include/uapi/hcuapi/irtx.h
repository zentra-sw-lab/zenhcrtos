#ifndef __HCUAPI_IRTX_H__
#define __HCUAPI_IRTX_H__

#include <stdint.h>
#include <sys/ioctl.h>

#define IRTX_IOCBASE 'I'

struct irtx_nec_request {
	uint8_t data[4];
	uint8_t repeat;
	uint8_t reserved[3];
	uint32_t timeout_ms;
};

#define IRTX_SEND_NEC _IOW(IRTX_IOCBASE, 0x01, struct irtx_nec_request)
#endif
