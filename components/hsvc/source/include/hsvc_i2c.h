#ifndef __HSVC_I2C_H__
#define __HSVC_I2C_H__

#ifdef __cplusplus
extern "C" {
#endif

#ifdef __linux__
#include <sys/types.h>
#endif

#define HSVC_I2C_SERVICE "I2C"

typedef enum {
	HSVC_I2C_MSG_OPEN,
	HSVC_I2C_MSG_CLOSE,
	HSVC_I2C_MSG_TRANSFER,
} HsvcI2cMsgType;

typedef enum {
	HSVC_I2C_ID_NONE,
	HSVC_I2C_ID_0,
	HSVC_I2C_ID_1,
	HSVC_I2C_ID_2,
	HSVC_I2C_ID_3,
} HsvcI2cId;

typedef struct {
	uint8_t HsvcI2cReadData[0];
} HsvcI2cTransferResp;

typedef struct {
	int id;
	int msgc;
	struct {
		uint16_t addr;              /* Slave address (7- or 10-bit) */
		uint16_t flags;             /* See I2C_M_* definitions */
		ssize_t length;             /* Length of the buffer in bytes */
	} msgv[3];
	uint8_t buffer[0];
} HsvcI2cReq;

#ifdef __cplusplus
}
#endif

#endif /* __HSVC_I2C_H__ */
