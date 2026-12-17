#define LOG_TAG "irtx"
#define ELOG_OUTPUT_LVL ELOG_LVL_ERROR

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <kernel/io.h>
#include <kernel/ld.h>
#include <kernel/vfs.h>
#include <kernel/module.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <freertos/semphr.h>
#include <kernel/elog.h>
#include <hcuapi/pinmux.h>
#include <kernel/lib/fdt_api.h>
#include "irtx_reg_struct.h"
#include "irtx_reg.h"
#include <fcntl.h>
#include <sys/ioctl.h>
#include <unistd.h>
#include <hcuapi/irtx.h>


#ifdef __HCRTOS__
#include <kernel/lib/console.h>
#include <kernel/lib/fdt_api.h>
#include <kernel/completion.h>
#include <hcuapi/gpio.h>
#include <generated/br2_autoconf.h>
#else
#include <termios.h>
#include <signal.h>
#include "console.h"
#include <autoconf.h>
#endif


#define IRTX_FIFO_THR (20)
#define IRTX_FIFO_LEN (32)

/*NEC send lsb first*/
static const unsigned char IRTX_BIT_MASK[8] = { 0x01, 0x02, 0x04, 0x08, 0x10, 0x20 , 0x40, 0x80 };

static int cur_ir_proto = 0;

static irtx_reg_t *preg = (irtx_reg_t *)&IRTX0;
static int byte_idx;
static int loop_cnt;
static int bit_idx;
static int byte_total;
static uint8_t nec_buf[4];
static const char *pbuf = (const char *)nec_buf;
static uint8_t fan_code[2];
static SemaphoreHandle_t irtx_semphr = NULL;
static SemaphoreHandle_t irtx_op_mutex = NULL;
static volatile uint8_t irtx_busy;

static inline void irtx_nec_setup_fifo(void)
{
	uint8_t fifo_space = IRTX_FIFO_LEN - preg->fifo_cnt.fifo_cnt;

	for (; byte_idx < byte_total && fifo_space > 1;) {
		for (; bit_idx < 8 && fifo_space > 1; bit_idx++, fifo_space -= 2) {
			preg->host_fifo_data.val = 0x8000 | 0x0016;
#define POLARITY ((*(pbuf + byte_idx)) & IRTX_BIT_MASK[bit_idx])
			if (POLARITY == 0)
				preg->host_fifo_data.val = 0x0000 | 0x0015;
			else
				preg->host_fifo_data.val = 0x0000 | 0x0040;
		}

		if (bit_idx == 8) {
			bit_idx = 0;
			byte_idx++;
		}
	}

	if (byte_idx == 4 && bit_idx == 0 && fifo_space > 0) {
		preg->host_fifo_data.val = 0x8000 | 0x0016;
		byte_idx = 5;
	}
}

static inline void irtx_imtfan_setup_fifo(void)
{
	uint8_t fifo_space = IRTX_FIFO_LEN - preg->fifo_cnt.fifo_cnt;
	while (1) {
		if (fifo_space == 0 || loop_cnt == 0)
			break;

		for (; bit_idx >= 0 && fifo_space >= 2; bit_idx--, fifo_space -= 2) {
#define POLARITY1 (fan_code[bit_idx / 8] & IRTX_BIT_MASK[bit_idx % 8])
			if (POLARITY1 == 0) {
				preg->host_fifo_data.val = 0x8000 | 0x0032;
				preg->host_fifo_data.val = 0x0000 | 0x000D;
			} else {
				preg->host_fifo_data.val = 0x8000 | 0x0012;
				preg->host_fifo_data.val = 0x0000 | 0x002D;
			}
		}

		if (bit_idx < 0 && fifo_space > 0) {
			preg->host_fifo_data.val = 0x0000 | 0x0109; //0x00F7
			bit_idx = 11;
			loop_cnt--;
			/* subtract 1 will cause error, why? */
			fifo_space -= 2;
		}
	}
}

static void irtx_isr_handler(uint32_t data)
{
	uint8_t state = preg->isr.val;
	BaseType_t higher_priority_task_woken = pdFALSE;

	preg->isr.val = state;

	if (state & F_IRTX_FIFO_NEAR_EMPTY_TRIGGER) {
		if (cur_ir_proto == 0)
			irtx_nec_setup_fifo();
		else if (cur_ir_proto == 1)
			irtx_imtfan_setup_fifo();
	}
	if (state & F_IRTX_TX_FINISH_TRIGGER) {
		preg->irtxctrl.irtx_en = 0;
		preg->irtxctrl.tx_en = 0;
		if (irtx_busy && irtx_semphr) {
			irtx_busy = 0;
			xSemaphoreGiveFromISR(irtx_semphr,
					      &higher_priority_task_woken);
			portYIELD_FROM_ISR(higher_priority_task_woken);
		}
	}
}

static int irtx_nec_write(const char *buf, int size)
{
	if (!buf || size != sizeof(nec_buf))
		return -EINVAL;
	memcpy(nec_buf, buf, sizeof(nec_buf));
	byte_idx = 0;
	bit_idx = 0;
	byte_total = size;

	/*reset FIFO */
	preg->host_fifo_data.val = 0;
	preg->fifoctrl.fifo_initial = 1;

	/*leading code*/
	/* (9/1000)/(1/38000) = 0x156*/
	/* (4.5/1000)/(1/38000) = 0xAB*/
	preg->host_fifo_data.val = 0x8000 | 0x157;
	preg->host_fifo_data.val = 0x0000 | 0xAA;

	irtx_nec_setup_fifo();

	irtx_busy = 1;
	preg->irtxctrl.irtx_en = 1;
	preg->irtxctrl.tx_en = 1;

	return size;
}

static int irtx_nec_repeat_write(void)
{
	/* Prevent the near-empty ISR from appending stale full-frame state. */
	byte_idx = 5;
	bit_idx = 0;
	byte_total = sizeof(nec_buf);

	/* 38 kHz ticks: 9 ms mark, 2.25 ms space, 0.56 ms mark. */
	preg->host_fifo_data.val = 0;
	preg->fifoctrl.fifo_initial = 1;
	preg->host_fifo_data.val = 0x8000 | 0x157;
	preg->host_fifo_data.val = 0x0000 | 0x55;
	preg->host_fifo_data.val = 0x8000 | 0x16;
	irtx_busy = 1;
	preg->irtxctrl.irtx_en = 1;
	preg->irtxctrl.tx_en = 1;
	return 0;
}

static void irtx_abort(void)
{
	uint8_t state;

	taskENTER_CRITICAL();
	irtx_busy = 0;
	preg->irtxctrl.irtx_en = 0;
	preg->irtxctrl.tx_en = 0;
	preg->fifoctrl.fifo_initial = 1;
	state = preg->isr.val;
	preg->isr.val = state;
	byte_idx = 0;
	bit_idx = 0;
	byte_total = 0;
	taskEXIT_CRITICAL();
	while (xSemaphoreTake(irtx_semphr, 0) == pdTRUE) {
	}
	xSemaphoreGive(irtx_semphr);
}

static int irtx_imtfan_write(const char *buf, int size)
{
	fan_code[1] = 0x2;
	fan_code[0] = (*buf) & 0x7f;
	bit_idx = 11;
	/*indicate how many times to transmit*/
	loop_cnt = 8;

	/*reset FIFO */
	preg->host_fifo_data.val = 0;
	preg->fifoctrl.fifo_initial = 1;

	irtx_imtfan_setup_fifo();

	irtx_busy = 1;
	preg->irtxctrl.irtx_en = 1;
	preg->irtxctrl.tx_en = 1;

	return size;
}

static ssize_t irtx_write(struct file *filep, const char *buffer, size_t buflen)
{
	BaseType_t ret;

	if (!irtx_semphr || !irtx_op_mutex)
		return -ENODEV;
	if (!buffer)
		return -EINVAL;
	if (cur_ir_proto == 0 && buflen != sizeof(nec_buf))
		return -EINVAL;
	if (cur_ir_proto == 1 && buflen < 1)
		return -EINVAL;
	if (cur_ir_proto != 0 && cur_ir_proto != 1)
		return -EOPNOTSUPP;
	if (xSemaphoreTake(irtx_op_mutex, 1000 / portTICK_PERIOD_MS) != pdTRUE)
		return -EBUSY;
	ret = xSemaphoreTake(irtx_semphr, 1000 / portTICK_PERIOD_MS);

	if (ret == pdFALSE) {
		log_e("send ir fail");
		irtx_abort();
		xSemaphoreGive(irtx_op_mutex);
		return -ETIMEDOUT;
	}

	/*nec decode*/
	if (cur_ir_proto == 0){
		irtx_nec_write(buffer, buflen);
	}
	else if (cur_ir_proto == 1){
		irtx_imtfan_write(buffer, buflen);
	}
	xSemaphoreGive(irtx_op_mutex);

	return 0;
}

static int irtx_ioctl(struct file *filep, int cmd, unsigned long arg)
{
	struct irtx_nec_request req;
	TickType_t timeout;
	TickType_t start;
	TickType_t elapsed;
	BaseType_t ret;

	(void)filep;
	if (cmd != IRTX_SEND_NEC || !arg)
		return -ENOTTY;
	memcpy(&req, (const void *)arg, sizeof(req));
	if (req.repeat > 1 || req.reserved[0] || req.reserved[1] || req.reserved[2])
		return -EINVAL;
	if (cur_ir_proto != 0)
		return -EOPNOTSUPP;
	if (!irtx_semphr || !irtx_op_mutex)
		return -ENODEV;
	timeout = pdMS_TO_TICKS(req.timeout_ms ? req.timeout_ms : 200);
	if (!timeout)
		timeout = 1;
	start = xTaskGetTickCount();
	if (xSemaphoreTake(irtx_op_mutex, timeout) != pdTRUE)
		return -EBUSY;
	elapsed = xTaskGetTickCount() - start;
	ret = xSemaphoreTake(irtx_semphr, elapsed < timeout ? timeout - elapsed : 0);
	if (ret != pdTRUE) {
		irtx_abort();
		xSemaphoreGive(irtx_op_mutex);
		return -ETIMEDOUT;
	}
	if (req.repeat)
		irtx_nec_repeat_write();
	else
		irtx_nec_write((const char *)req.data, sizeof(req.data));
	elapsed = xTaskGetTickCount() - start;
	ret = xSemaphoreTake(irtx_semphr, elapsed < timeout ? timeout - elapsed : 0);
	if (ret == pdTRUE)
		xSemaphoreGive(irtx_semphr);
	else
		irtx_abort();
	xSemaphoreGive(irtx_op_mutex);
	return ret == pdTRUE ? 0 : -ETIMEDOUT;
}

static const struct file_operations g_irtx_ops = {
	.open = dummy_open, /* open */
	.close = dummy_close, /* close */
	.read = dummy_read, /* read */
	.write = irtx_write, /* write */
	.seek = NULL, /* seek */
	.ioctl = irtx_ioctl, /* ioctl */
	.poll = NULL /* poll */
#ifndef CONFIG_DISABLE_PSEUDOFS_OPERATIONS
	,
	.unlink = NULL /* unlink */
#endif
};

static int irtx_probe(const char *node)
{
	int np;
	struct pinmux_setting *active_state;

	np = fdt_node_probe_by_path(node);
	if (np < 0){
		log_e("node probe by path fail\n");
		return 0;
	}

	xPortInterruptInstallISR((int32_t)&IRTX0_INTR, irtx_isr_handler, (uint32_t)NULL);

	active_state = fdt_get_property_pinmux(np, "active");
	if (active_state)
		pinmux_select_setting(active_state);

	preg->irtxctrl.carrier_en = 1;
	preg->irtxctrl.inv_en = 0;
	/*disable to save power*/
	preg->irtxctrl.irtx_en = 0;

	/*set carrier freqency 12000k/38k = 0x13c */
	preg->carrier_period_div = 0x13C;

	/*set 1/3 duty ratio 12000k/38k/3 = 0x69*/
	preg->pulse_high_div = 0x69;

	preg->fifoctrl.fifo_threshold = IRTX_FIFO_THR;

	preg->ier.val = F_IRTX_FIFO_NEAR_EMPTY | F_IRTX_FIFO_EMPTY| F_IRTX_TX_FINISHED;
	irtx_busy = 0;
	
	irtx_semphr = xSemaphoreCreateBinary();
	irtx_op_mutex = xSemaphoreCreateMutex();
	if (!irtx_semphr || !irtx_op_mutex) {
		log_e("Create irtx_semphr fail");
		if (irtx_semphr)
			vSemaphoreDelete(irtx_semphr);
		if (irtx_op_mutex)
			vSemaphoreDelete(irtx_op_mutex);
		irtx_semphr = NULL;
		irtx_op_mutex = NULL;
		return -ENOMEM;
	}
	xSemaphoreGive(irtx_semphr);

	register_driver("/dev/irtx", &g_irtx_ops, 0666, NULL);

	return 0;
}

static int irtx_driver_init(void)
{
	int rc = 0;

	rc |= irtx_probe("/hcrtos/irtx");

	return rc;
}

module_driver(irtx, irtx_driver_init, NULL, 0)
