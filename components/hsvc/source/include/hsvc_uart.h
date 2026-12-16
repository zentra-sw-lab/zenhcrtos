/**
 * @file
 * @brief                Hichip File Manager Service
 * @par Copyright(c):    Hichip Semiconductor (c) 2023
 */

#ifndef __HSVC_UART_H__
#define __HSVC_UART_H__

#include "hsvc_com.h"

#ifdef __cplusplus
extern "C" {
#endif

#define HSVC_UART_SERVICE "Uart"

typedef enum {
	HSVC_UART_MSG_OPEN,
	HSVC_UART_MSG_CLOSE,
	HSVC_UART_MSG_WRITE,
	HSVC_UART_MSG_READ,
} HsvcUartMsgType;

typedef enum {
	HSVC_UART_ID_NONE,
	HSVC_UART_ID_0,
	HSVC_UART_ID_1,
	HSVC_UART_ID_2,
	HSVC_UART_ID_3,
} HsvcUartId;

typedef struct {
	int id;
	int len;
	char buf[0];
} HsvcUartReq;

#define TOPIC_HSVC_

#ifdef __cplusplus
}
#endif

#endif /* __HSVC_UART_H__ */
