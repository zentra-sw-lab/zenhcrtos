#ifndef __DYNFIFO_DRIVER_H__
#define __DYNFIFO_DRIVER_H__

#include "dynfifo_reg_struct.h"

#ifdef __cplusplus
extern "C" {
#endif

/* DynFIFO 配置参数 */
#define DYNFIFO_SINGLE_DEPTH		128		/* 单个FIFO深度：128字节 */
#define DYNFIFO_COMBINED_DEPTH		256		/* 组合模式深度：256字节 */

/* DynFIFO IP选择枚举 */
typedef enum {
	DYNFIFO_IP_HDRX_I2C0_RX = 0x01,
	DYNFIFO_IP_HDRX_I2C0_TX = 0x02,
	DYNFIFO_IP_HDRX_I2C1_RX = 0x03,
	DYNFIFO_IP_HDRX_I2C1_TX = 0x04,
	DYNFIFO_IP_I2C0_RX = 0x05,
	DYNFIFO_IP_I2C0_TX = 0x06,
	DYNFIFO_IP_I2C1_RX = 0x07,
	DYNFIFO_IP_I2C1_TX = 0x08,
	DYNFIFO_IP_I2C2_RX = 0x09,
	DYNFIFO_IP_I2C2_TX = 0x0a,
	DYNFIFO_IP_I2C3_RX = 0x0b,
	DYNFIFO_IP_I2C3_TX = 0x0c,
	DYNFIFO_IP_UART0_RX = 0x0d,
	DYNFIFO_IP_UART0_TX = 0x0e,
	DYNFIFO_IP_UART1_RX = 0x0f,
	DYNFIFO_IP_UART1_TX = 0x10,
	DYNFIFO_IP_UART2_RX = 0x11,
	DYNFIFO_IP_UART2_TX = 0x12,
	DYNFIFO_IP_UART3_RX = 0x13,
	DYNFIFO_IP_UART3_TX = 0x14,
} dynfifo_ip_sel_t;

/* DynFIFO FIFO选择 */
typedef enum {
	DYNFIFO_SEL_FIFO0 = 0,			/* 使用第一个FIFO（128字节） */
	DYNFIFO_SEL_FIFO1 = 1,			/* 使用第二个FIFO（128字节） */
	DYNFIFO_SEL_COMBINED = 2,		/* 使用两个FIFO组合（256字节） */
} dynfifo_sel_t;

/* DynFIFO 状态标志 */
typedef struct {
	uint32_t empty;			/* FIFO空标志 */
	uint32_t full;			/* FIFO满标志 */
	uint32_t trigger;		/* FIFO触发标志 */
} dynfifo_status_t;

/* DynFIFO 配置参数 */
typedef struct {
	dynfifo_sel_t fifo_sel;			/* FIFO选择：FIFO0/FIFO1/COMBINED */
	dynfifo_ip_sel_t ip_sel;		/* IP接口选择 */
	uint32_t trigger_level;			/* 触发级别阈值（128字节模式：0-127，256字节模式：0-255） */
} dynfifo_config_t;

/* DynFIFO 驱动句柄 */
typedef struct {
	dynfifo_config_t config;		/* 当前配置 */
	dynfifo_sel_t fifo_sel;			/* 当前使用的FIFO选择 */
	uint32_t initialized;			/* 初始化标记 */
} dynfifo_handle_t;

/* 函数返回值定义 */
typedef enum {
	DYNFIFO_OK = 0,
	DYNFIFO_ERR_INVALID_PARAM = -1,
	DYNFIFO_ERR_NOT_INIT = -2,
	DYNFIFO_ERR_FIFO_FULL = -3,
	DYNFIFO_ERR_FIFO_EMPTY = -4,
	DYNFIFO_ERR_TIMEOUT = -5,
	DYNFIFO_ERR_FIFO_IN_USE = -6,		/* FIFO已被占用 */
	DYNFIFO_ERR_FIFO_CONFLICT = -7,		/* FIFO使用冲突（如组合模式时FIFO0或FIFO1已被单独使用） */
} dynfifo_err_t;

dynfifo_handle_t *dynfifo_init(const dynfifo_config_t *config);
dynfifo_err_t dynfifo_deinit(dynfifo_handle_t *handle);
dynfifo_err_t dynfifo_enable(dynfifo_handle_t *handle);
dynfifo_err_t dynfifo_disable(dynfifo_handle_t *handle);
dynfifo_err_t dynfifo_reset(dynfifo_handle_t *handle);
int dynfifo_is_fifo_in_use(dynfifo_sel_t fifo_sel);
dynfifo_err_t dynfifo_get_status(dynfifo_handle_t *handle, dynfifo_status_t *status);
dynfifo_err_t dynfifo_is_empty(dynfifo_handle_t *handle, uint32_t *is_empty);
dynfifo_err_t dynfifo_is_full(dynfifo_handle_t *handle, uint32_t *is_full);
dynfifo_err_t dynfifo_is_triggered(dynfifo_handle_t *handle, uint32_t *is_triggered);
dynfifo_err_t dynfifo_get_count(dynfifo_handle_t *handle, uint32_t *count);
dynfifo_err_t dynfifo_flush(dynfifo_handle_t *handle);

#ifdef __cplusplus
}
#endif

#endif /* __DYNFIFO_DRIVER_H__ */


