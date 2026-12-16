#include "dynfifo.h"
#include "dynfifo_reg_struct.h"
#include <string.h>
#include <stdlib.h>
#include <kernel/ld.h>
#include <kernel/drivers/hc_clk_gate.h>
#include <stdio.h>
#include <unistd.h>

/* FIFO使用状态标记（位掩码） */
#define DYNFIFO_FIFO0_BIT (1 << 0)    /* FIFO0使用标记 */
#define DYNFIFO_FIFO1_BIT (1 << 1)    /* FIFO1使用标记 */
#define DYNFIFO_COMBINED_BIT (1 << 2) /* 组合模式使用标记 */

/* 全局句柄数组，用于管理不同FIFO的句柄 */
static dynfifo_handle_t* handle_array[3] = {NULL, NULL, NULL};

/* 控制寄存器基地址数组 */
static void *ctrlreg[2] = {
	(void *)&DYNFIFO0CTRL,
	(void *)&DYNFIFO1CTRL,
};

/* 静态变量：FIFO使用状态 */
static uint32_t dynfifo_usage_mask = 0;

/* 内部辅助函数声明 */
static inline int dynfifo_validate_handle(const dynfifo_handle_t* handle);
static inline int dynfifo_validate_config(const dynfifo_config_t* config);
static void dynfifo_update_config_reg(dynfifo_handle_t* handle);
static dynfifo_err_t dynfifo_check_and_claim(dynfifo_sel_t fifo_sel);
static void dynfifo_release(dynfifo_sel_t fifo_sel);

static inline int dynfifo_validate_handle(const dynfifo_handle_t* handle)
{
	return (handle != NULL && handle->initialized) ? 1 : 0;
}

static inline int dynfifo_validate_config(const dynfifo_config_t* config)
{
	if (config == NULL)
		return 0;

	/* 检查FIFO选择有效性 */
	if (config->fifo_sel != DYNFIFO_SEL_FIFO0 &&
	    config->fifo_sel != DYNFIFO_SEL_FIFO1 &&
	    config->fifo_sel != DYNFIFO_SEL_COMBINED)
		return 0;

	/* 检查IP选择有效性 */
	if (config->ip_sel < DYNFIFO_IP_HDRX_I2C0_RX ||
	    config->ip_sel > DYNFIFO_IP_UART3_TX)
		return 0;

	/* 检查触发级别范围 */
	if (config->fifo_sel == DYNFIFO_SEL_COMBINED) {
		if (config->trigger_level > 255)
			return 0;
	} else {
		if (config->trigger_level > 127)
			return 0;
	}

	return 1;
}

static dynfifo_err_t dynfifo_check_and_claim(dynfifo_sel_t fifo_sel)
{
	uint32_t required_bits = 0;
	uint32_t conflict_bits = 0;

	/* 确定需要的位和冲突的位 */
	switch (fifo_sel) {
		case DYNFIFO_SEL_FIFO0:
			required_bits = DYNFIFO_FIFO0_BIT;
			conflict_bits =
				DYNFIFO_FIFO0_BIT | DYNFIFO_COMBINED_BIT;
			break;
		case DYNFIFO_SEL_FIFO1:
			required_bits = DYNFIFO_FIFO1_BIT;
			conflict_bits =
				DYNFIFO_FIFO1_BIT | DYNFIFO_COMBINED_BIT;
			break;
		case DYNFIFO_SEL_COMBINED:
			required_bits = DYNFIFO_COMBINED_BIT;
			conflict_bits = DYNFIFO_FIFO0_BIT | DYNFIFO_FIFO1_BIT |
					DYNFIFO_COMBINED_BIT;
			break;
		default:
			return DYNFIFO_ERR_INVALID_PARAM;
	}

	/* 检查是否有冲突 */
	if (dynfifo_usage_mask & conflict_bits) {
		/* 如果组合模式已被使用，或者单独FIFO已被使用 */
		if (dynfifo_usage_mask & DYNFIFO_COMBINED_BIT) {
			return DYNFIFO_ERR_FIFO_IN_USE;
		}
		/* 如果组合模式要使用，但FIFO0或FIFO1已被单独使用 */
		if (fifo_sel == DYNFIFO_SEL_COMBINED &&
		    (dynfifo_usage_mask &
		     (DYNFIFO_FIFO0_BIT | DYNFIFO_FIFO1_BIT))) {
			return DYNFIFO_ERR_FIFO_CONFLICT;
		}
		/* 如果FIFO0或FIFO1已被单独使用 */
		if (fifo_sel != DYNFIFO_SEL_COMBINED &&
		    (dynfifo_usage_mask & required_bits)) {
			return DYNFIFO_ERR_FIFO_IN_USE;
		}
	}

	/* 占用FIFO */
	dynfifo_usage_mask |= required_bits;

	return DYNFIFO_OK;
}

static void dynfifo_release(dynfifo_sel_t fifo_sel)
{
	uint32_t release_bits = 0;

	switch (fifo_sel) {
		case DYNFIFO_SEL_FIFO0:
			release_bits = DYNFIFO_FIFO0_BIT;
			break;
		case DYNFIFO_SEL_FIFO1:
			release_bits = DYNFIFO_FIFO1_BIT;
			break;
		case DYNFIFO_SEL_COMBINED:
			release_bits = DYNFIFO_COMBINED_BIT;
			break;
		default:
			return;
	}

	/* 清除使用标记 */
	dynfifo_usage_mask &= ~release_bits;
}

static void dynfifo_update_config_reg(dynfifo_handle_t* handle)
{
	dynfifo_reg_t* fifo0_reg = (dynfifo_reg_t *)ctrlreg[0];
	dynfifo_reg_t* fifo1_reg = (dynfifo_reg_t *)ctrlreg[1];

	switch (handle->fifo_sel) {
		case DYNFIFO_SEL_FIFO0:
			fifo0_reg->config.dynfifo_ip_sel =
				handle->config.ip_sel;
			break;
		case DYNFIFO_SEL_FIFO1:
			fifo1_reg->config.dynfifo_ip_sel =
				handle->config.ip_sel;
			break;
		case DYNFIFO_SEL_COMBINED:
			fifo0_reg->config.dynfifo_ip_sel =
				handle->config.ip_sel;
			fifo1_reg->config.dynfifo_ip_sel =
				handle->config.ip_sel;
			break;
	}

	switch (handle->fifo_sel) {
		case DYNFIFO_SEL_FIFO0:
			fifo0_reg->trg_lvl_config.dynfifo_trg_lvl =
				handle->config.trigger_level;
			break;
		case DYNFIFO_SEL_FIFO1:
			fifo1_reg->trg_lvl_config.dynfifo_trg_lvl =
				handle->config.trigger_level;
			break;
		case DYNFIFO_SEL_COMBINED:
			fifo0_reg->_256byte_trg_lvl_config.dynfifo_256byte_trg_lvl =
				handle->config.trigger_level;
			break;
	}
}

dynfifo_handle_t* dynfifo_init(const dynfifo_config_t* config)
{
	dynfifo_err_t ret;
	dynfifo_handle_t* handle;

	/* 1. 参数检查 */
	if (config == NULL)
		return NULL;

	if (!dynfifo_validate_config(config))
		return NULL;

	/* 2. 检查FIFO是否已被占用 */
	ret = dynfifo_check_and_claim(config->fifo_sel);
	if (ret != DYNFIFO_OK)
		return NULL;

	/* 3. 分配并初始化句柄 */
	handle_array[config->fifo_sel] = malloc(sizeof(dynfifo_handle_t));
	if (handle_array[config->fifo_sel] == NULL) {
		/* 分配失败，释放已占用的FIFO */
		dynfifo_release(config->fifo_sel);
		return NULL;
	}

	handle = handle_array[config->fifo_sel];
	memset(handle, 0, sizeof(dynfifo_handle_t));

	handle->config = *config;
	handle->fifo_sel = config->fifo_sel;
	handle->initialized = 1;

	dynfifo_reset(handle);

	dynfifo_update_config_reg(handle);

	dynfifo_enable(handle);

	return handle;
}

dynfifo_err_t dynfifo_deinit(dynfifo_handle_t* handle)
{
	if (!dynfifo_validate_handle(handle))
		return DYNFIFO_ERR_INVALID_PARAM;

	dynfifo_disable(handle);

	dynfifo_release(handle->fifo_sel);

	/* 从数组中清除句柄 */
	if (handle->fifo_sel < 3)
		handle_array[handle->fifo_sel] = NULL;

	free(handle);

	return DYNFIFO_OK;
}

dynfifo_err_t dynfifo_enable(dynfifo_handle_t* handle)
{
	dynfifo_reg_t* fifo0_reg = (dynfifo_reg_t *)ctrlreg[0];
	dynfifo_reg_t* fifo1_reg = (dynfifo_reg_t *)ctrlreg[1];

	if (!dynfifo_validate_handle(handle))
		return DYNFIFO_ERR_INVALID_PARAM;

	switch (handle->fifo_sel) {
		case DYNFIFO_SEL_FIFO0:
			fifo0_reg->config.dynfifo_en = 1;
			break;
		case DYNFIFO_SEL_FIFO1:
			fifo1_reg->config.dynfifo_en = 1;
			break;
		case DYNFIFO_SEL_COMBINED:
			fifo0_reg->config.dynfifo_en = 1;
			fifo1_reg->config.dynfifo_en = 1;
			break;
	}
	return DYNFIFO_OK;
}

dynfifo_err_t dynfifo_disable(dynfifo_handle_t* handle)
{
	dynfifo_reg_t* fifo0_reg = (dynfifo_reg_t *)ctrlreg[0];
	dynfifo_reg_t* fifo1_reg = (dynfifo_reg_t *)ctrlreg[1];
	if (!dynfifo_validate_handle(handle))
		return DYNFIFO_ERR_INVALID_PARAM;

	switch (handle->fifo_sel) {
		case DYNFIFO_SEL_FIFO0:
			fifo0_reg->config.dynfifo_en = 0;
			break;
		case DYNFIFO_SEL_FIFO1:
			fifo1_reg->config.dynfifo_en = 0;
			break;
		case DYNFIFO_SEL_COMBINED:
			fifo0_reg->config.dynfifo_en = 0;
			fifo1_reg->config.dynfifo_en = 0;
			break;
	}

	return DYNFIFO_OK;
}

dynfifo_err_t dynfifo_reset(dynfifo_handle_t* handle)
{
	if (!dynfifo_validate_handle(handle))
		return DYNFIFO_ERR_INVALID_PARAM;

	switch (handle->fifo_sel) {
		case DYNFIFO_SEL_FIFO0:
			hc_clk_disable(SB_DYNFIFO0_CLK);
			usleep(10);
			hc_clk_enable(SB_DYNFIFO0_CLK);
			break;
		case DYNFIFO_SEL_FIFO1:
			hc_clk_disable(SB_DYNFIFO1_CLK);
			usleep(10);
			hc_clk_enable(SB_DYNFIFO1_CLK);
			break;
		case DYNFIFO_SEL_COMBINED:
			hc_clk_disable(SB_DYNFIFO0_CLK);
			hc_clk_disable(SB_DYNFIFO1_CLK);
			usleep(10);
			hc_clk_enable(SB_DYNFIFO0_CLK);
			hc_clk_enable(SB_DYNFIFO1_CLK);
			break;
	}

	return DYNFIFO_OK;
}

dynfifo_err_t dynfifo_get_status(dynfifo_handle_t* handle,
				 dynfifo_status_t* status)
{
	dynfifo_reg_t* reg = NULL;

	switch (handle->config.fifo_sel) {
		case DYNFIFO_SEL_FIFO0:
		case DYNFIFO_SEL_COMBINED:
			reg = (dynfifo_reg_t *)ctrlreg[0];
			break;
		case DYNFIFO_SEL_FIFO1:
			reg = (dynfifo_reg_t *)ctrlreg[1];
			break;
	}

	if (!dynfifo_validate_handle(handle))
		return DYNFIFO_ERR_INVALID_PARAM;

	if (status == NULL)
		return DYNFIFO_ERR_INVALID_PARAM;

	/* 根据FIFO选择读取不同的状态位 */
	if (handle->config.fifo_sel == DYNFIFO_SEL_COMBINED) {
		/* 读取256字节模式状态 */
		status->empty = reg->config.dynfifo_256byte_empty;
		status->full = reg->config.dynfifo_256byte_full;
		status->trigger = reg->config.dynfifo_256byte_trigger;
	} else {
		/* 读取128字节模式状态 */
		status->empty = reg->config.dynfifo_empty;
		status->full = reg->config.dynfifo_full;
		status->trigger = reg->config.dynfifo_trigger;
	}

	return DYNFIFO_OK;
}

dynfifo_err_t dynfifo_is_empty(dynfifo_handle_t* handle, uint32_t* is_empty)
{
	if (!dynfifo_validate_handle(handle) || is_empty == NULL)
		return DYNFIFO_ERR_INVALID_PARAM;

	dynfifo_status_t status;
	dynfifo_err_t ret = dynfifo_get_status(handle, &status);
	if (ret != DYNFIFO_OK)
		return ret;

	*is_empty = status.empty;
	return DYNFIFO_OK;
}

dynfifo_err_t dynfifo_is_full(dynfifo_handle_t* handle, uint32_t* is_full)
{
	if (!dynfifo_validate_handle(handle) || is_full == NULL)
		return DYNFIFO_ERR_INVALID_PARAM;

	dynfifo_status_t status;
	dynfifo_err_t ret = dynfifo_get_status(handle, &status);
	if (ret != DYNFIFO_OK)
		return ret;

	*is_full = status.full;
	return DYNFIFO_OK;
}

dynfifo_err_t dynfifo_is_triggered(dynfifo_handle_t* handle,
				   uint32_t* is_triggered)
{
	if (!dynfifo_validate_handle(handle) || is_triggered == NULL)
		return DYNFIFO_ERR_INVALID_PARAM;

	dynfifo_status_t status;
	dynfifo_err_t ret = dynfifo_get_status(handle, &status);
	if (ret != DYNFIFO_OK)
		return ret;

	*is_triggered = status.trigger;
	return DYNFIFO_OK;
}

dynfifo_err_t dynfifo_get_count(dynfifo_handle_t* handle, uint32_t* count)
{
	dynfifo_reg_t* reg = NULL;
	switch (handle->config.fifo_sel) {
		case DYNFIFO_SEL_FIFO0:
		case DYNFIFO_SEL_COMBINED:
			reg = (dynfifo_reg_t *)ctrlreg[0];
			break;
		case DYNFIFO_SEL_FIFO1:
			reg = (dynfifo_reg_t *)ctrlreg[1];
			break;
	}

	if (!dynfifo_validate_handle(handle) || count == NULL)
		return DYNFIFO_ERR_INVALID_PARAM;

	/* 根据FIFO选择读取不同的计数寄存器 */
	if (handle->config.fifo_sel == DYNFIFO_SEL_COMBINED) {
		/* 读取256字节模式计数 */
		*count = reg->_256byte_trg_lvl_config.dynfifo_256byte_trg_cnt;
	} else { /* 读取128字节模式计数 */
		*count = reg->trg_lvl_config.dynfifo_trg_cnt;
	}

	return DYNFIFO_OK;
}

dynfifo_err_t dynfifo_flush(dynfifo_handle_t* handle)
{
	dynfifo_reg_t* fifo0_reg = (dynfifo_reg_t *)ctrlreg[0];
	dynfifo_reg_t* fifo1_reg = (dynfifo_reg_t *)ctrlreg[1];

	if (!dynfifo_validate_handle(handle))
		return DYNFIFO_ERR_INVALID_PARAM;

	fifo0_reg->config.dynfifo_rst = 1;
	fifo1_reg->config.dynfifo_rst = 1;
	usleep(10);
	fifo0_reg->config.dynfifo_rst = 0;
	fifo1_reg->config.dynfifo_rst = 0;
	usleep(10);

	return DYNFIFO_OK;
}
