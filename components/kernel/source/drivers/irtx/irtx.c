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
#include <nuttx/wqueue.h>
#include <kernel/elog.h>
#include <hcuapi/pinmux.h>
#include <kernel/lib/fdt_api.h>
#include "irtx_reg_struct.h"
#include "irtx_reg.h"
#include <fcntl.h>
#include <sys/ioctl.h>
#include <unistd.h>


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

static struct work_s work;
static int cur_ir_proto = 0;

static irtx_reg_t *preg = (irtx_reg_t *)&IRTX0;
static int byte_idx;
static int loop_cnt;
static int bit_idx;
static int byte_total;
static const char * pbuf;
static uint8_t fan_code[2];
static SemaphoreHandle_t irtx_semphr = NULL;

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

static void irtx_finish_hsr_handler(void *data)
{
	xSemaphoreGive(irtx_semphr);
}

static void irtx_isr_handler(uint32_t data)
{
	uint8_t state = preg->isr.val;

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
		work_queue(HPWORK, &work, irtx_finish_hsr_handler, (void *)NULL, 0);
	}
}

static int irtx_nec_write(const char *buf, int size)
{
	byte_idx = 0;
	bit_idx = 0;
	byte_total = size;
	pbuf = buf;

	/*reset FIFO */
	preg->host_fifo_data.val = 0;
	preg->fifoctrl.fifo_initial = 1;

	/*leading code*/
	/* (9/1000)/(1/38000) = 0x156*/
	/* (4.5/1000)/(1/38000) = 0xAB*/
	preg->host_fifo_data.val = 0x8000 | 0x157;
	preg->host_fifo_data.val = 0x0000 | 0xAA;

	irtx_nec_setup_fifo();

	preg->irtxctrl.irtx_en = 1;
	preg->irtxctrl.tx_en = 1;

	return size;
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

	preg->irtxctrl.irtx_en = 1;
	preg->irtxctrl.tx_en = 1;

	return size;
}

static ssize_t irtx_write(struct file *filep, const char *buffer, size_t buflen)
{
	BaseType_t ret;

	ret = xSemaphoreTake(irtx_semphr, 1000 / portTICK_PERIOD_MS);

	if (ret == pdFALSE) {
		log_e("send ir fail");
		return -1;
	}

	/*nec decode*/
	if (cur_ir_proto == 0){
		irtx_nec_write(buffer, buflen);
	}
	else if (cur_ir_proto == 1){
		irtx_imtfan_write(buffer, buflen);
	}

	return 0;
}

static const struct file_operations g_irtx_ops = {
	.open = dummy_open, /* open */
	.close = dummy_close, /* close */
	.read = dummy_read, /* read */
	.write = irtx_write, /* write */
	.seek = NULL, /* seek */
	.ioctl = NULL, /* ioctl */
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
	
	irtx_semphr = xSemaphoreCreateBinary();
	xSemaphoreGive(irtx_semphr);
	if(!irtx_semphr)
		log_e("Create irtx_semphr fail");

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




