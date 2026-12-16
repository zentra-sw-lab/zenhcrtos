#ifndef __HCUAPI_HCPNG_H_H
#define __HCUAPI_HCPNG_H_H

#include <hcuapi/iocbase.h>

#define HCPNG_REQUEST_IRQ               _IO (PNG_IOCBASE, 0x01)
#define HCPNG_START_AND_SYNC_TIMEOUT    _IO (PNG_IOCBASE, 0x02)
#define HCPNG_FREE_IRQ                  _IO (PNG_IOCBASE, 0x03)
#define HCPNG_RESET                     _IO (PNG_IOCBASE, 0x04)
#define HCPNG_GET_REGISTER              _IOR (PNG_IOCBASE, 0x05, void *)
#define HCPNG_GET_IRQ_STATUS            _IOR (PNG_IOCBASE, 0x06, uint32_t)

#endif // __HCUAPI_HCPNG_H_H

