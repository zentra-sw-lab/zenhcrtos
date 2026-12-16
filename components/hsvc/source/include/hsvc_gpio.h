#ifndef __HSVC_GPIO_H__
#define __HSVC_GPIO_H__

#ifdef __cplusplus
extern "C" {
#endif

#define HSVC_GPIO_SERVICE "gpio"

typedef enum {
	HSVC_GPIO_MSG_CONFIG_GPIO,
	HSVC_GPIO_MSG_CONFIG_IRQ,
	HSVC_GPIO_MSG_FREE,
	HSVC_GPIO_MSG_GET_INPUT,
} HsvcGpioMsgType;

typedef enum {
	HSVC_GPIO_DIR_INPUT,
	HSVC_GPIO_DIR_OUTPUT,
} HsvcGpioDirType;

#define HSVC_GPIO_IRQ_RISING (1 << 0)
#define HSVC_GPIO_IRQ_FALLING (1 << 1)

typedef struct {
	int pinpad;
	bool value;
	HsvcGpioDirType dir;
} HsvcGpioConfigReq;

typedef struct {
	int pinpad;
	int irqType;
} HsvcGpioConfigIrqReq;


#ifdef __cplusplus
}
#endif

#endif /* __HSVC_GPIO_H__ */
