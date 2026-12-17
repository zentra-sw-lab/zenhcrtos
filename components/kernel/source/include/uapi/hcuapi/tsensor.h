#ifndef _HCUAPI_TSENSOR_H_
#define _HCUAPI_TSENSOR_H_

#ifdef __cplusplus
extern "C" {
#endif

#include <hcuapi/iocbase.h>

#ifndef __KERNEL__
#include <stdint.h>
#endif

typedef enum TSENSOR_IP_TYPE {
	TSENSOR_IP_H265 = 0,
	TSENSOR_IP_DDR,
	TSENSOR_IP_HCPU,
	TSENSOR_IP_MCPU,
	TSENSOR_IP_DE,
	TSENSOR_IP_MAX,
} tsensor_ip_type_e;

struct tsensor_value {
	uint8_t ip_type;
	uint8_t reserved;
	uint16_t value;
};

#define TSENSOR_GET_VALUE _IOWR(TSENSOR_IOCBASE, 0, struct tsensor_value)

#ifdef __cplusplus
}
#endif

#endif /* _HCUAPI_TSENSOR_H_ */
