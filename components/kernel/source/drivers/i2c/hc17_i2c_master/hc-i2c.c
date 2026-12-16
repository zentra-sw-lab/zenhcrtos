#define LOG_TAG "i2c"
#define ELOG_OUTPUT_LVL ELOG_LVL_ERROR
#include <kernel/elog.h>

#include <stdio.h>
#include <string.h>
#include <malloc.h>
#include <errno.h>
#include <fcntl.h>
#include <time.h>
#include <sys/time.h>
#include <debug.h>
#include <sys/unistd.h>
#include <sys/ioctl.h>
#include <kernel/io.h>
#include <nuttx/i2c/i2c_master.h>
#include <kernel/lib/fdt_api.h>
#include <kernel/module.h>
#include <kernel/ld.h>
#include <hcuapi/pinmux.h>
#include <linux/jiffies.h>
#include <linux/irqreturn.h>
#include <linux/sched.h>
#include <freertos/semphr.h>
#include <kernel/drivers/hc_clk_gate.h>

#include <kernel/completion.h>
#include "i2c_reg_struct.h"

#define ISR_TDI			(1 << 0)  // trans_done
#define ISR_DNEE		(1 << 1)  // dev_not_exist
#define ISR_DBIE		(1 << 2)  // dev_busy
#define ISR_ARBLI		(1 << 3)  // arbiter_lost
#define ISR_SS			(1 << 4)  // slave_selec
#define ISR_SP			(1 << 5)  // start
#define ISR_FF			(1 << 6)  // rx_fifo_full
#define ISR_FE			(1 << 7)  // rx_fifo_empty
#define ISR1_FT			0x01

#define IER_TDI			(1 << 0)  // trans_done
#define IER_DNEE		(1 << 1)  // dev_not_exist
#define IER_DBIE		(1 << 2)  // dev_busy
#define IER_ARBLI		(1 << 3)  // arbiter_lost
#define IER_SS			(1 << 4)  // slave_selec
#define IER_SP			(1 << 5)  // start
#define IER_FF			(1 << 6)  // rx_fifo_full
#define IER_FE			(1 << 7)  // rx_fifo_empty

#define ISR1_RX_FIFO_TRIGGER	(1 << 0)  // rx_fifo_trigger
#define ISR1_TX_FIFO_TRIGGER	(1 << 1)  // tx_fifo_trigger
#define IER1_RX_FIFO_TRIGGER	(1 << 0)  // rx_fifo_trigger
#define IER1_TX_FIFO_TRIGGER	(1 << 1)  // tx_fifo_trigger

#define HSR_FE			(1 << 0)  // rx_fifo_empty
#define HSR_FF			(1 << 1)  // rx_fifo_full
#define HSR_FU			(1 << 2)  // rx_fifo_underrun
#define HSR_FO			(1 << 3)  // rx_fifo_overrun
#define HSR_FER			(1 << 4)  // rx_fifo_error
#define HSR_HB			(1 << 5)  // host_busy
#define HSR_DNE			(1 << 6)  // device_not_exist
#define HSR_DB			(1 << 7)  // device_busy

#define ISR3_TX_FIFO_FULL	(1 << 1)  // tx_fifo_full (in isr3)
#define ISR3_TX_FIFO_EMPTY	(1 << 2)  // tx_fifo_empty (in isr3)
#define IER3_TX_FIFO_FULL	(1 << 1)  // tx_fifo_full (in ier3)
#define IER3_TX_FIFO_EMPTY	(1 << 2)  // tx_fifo_empty (in ier3)

#define HCR_ST			(1 << 0)  // st
#define HCR_CP_WRITE		0x00
#define HCR_CP_CUR_READ		0x04
#define HCR_CP_SEQ_READ		0x08
#define HCR_CP_STD_READ		0x0c
#define HCR_SR			(1 << 4)  // sr_en
#define HCR_EO			(1 << 5)  // eddc_en
#define HCR_DNEE		(1 << 6)  // dev_not_exist_en
#define HCR_HCE			(1 << 7)  // host_ctrl_en

#define I2C_SCB_TIME_OUT	100
#define CLEAR_FIFO		0x80
#define MASTER_MODE		0x80
#define BC_VAL			0x1f
#define I2C_RETRY		10
#define TIMES_OUT		500

#define LOW_SPEED		23600
#define CLOCK_1_843M		921500
#define CLOCK_12M		6000000

#define	STOP_ 

#define HC_I2C_TMPBUFFER_DEPTH		64
#define HC_I2C_FIFO_DEPTH	32

struct i2c_master_s *g_i2c[4];

enum hc_i2c_state {
	HC_I2C_STAT_INIT_FAIL	= -2,
	HC_I2C_STAT_RW_ERR	= -1,
	HC_I2C_STAT_INIT	= 0,
	HC_I2C_STAT_RW		= 1,
	HC_I2C_STAT_RW_SUCCESS	= 2,
};

static void *ctrlreg[4] = {
	(void *)&I2C0CTRL,
	(void *)&I2C1CTRL,
	(void *)&I2C2CTRL,
	(void *)&I2C3CTRL,
};

static int i2c_irq_nb[4] = {
	(int)&I2C0_INTR,
	(int)&I2C1_INTR,
	(int)&I2C2_INTR,
	(int)&I2C3_INTR,
};

static int i2c_gate_array[4] = {
	I2C1_CLK,
	I2C2_CLK,
	I2C3_CLK,
	I2C4_CLK,
};

struct hc_i2cdev_s {
	struct		i2c_master_s dev;
	i2c_reg_t	*base;
	uint8_t		port;
	int		state;
	uint32_t	baudrate;
	struct		i2c_msg_ext_s msg;
	int		stop;
	int		eddc_flag; 
	int		ridx;
	int		widx;
	unsigned long	timeout;

	struct completion	r_completion;
	struct completion	w_completion;
	struct completion	completion;
	QueueHandle_t	 lock;
	uint8_t		tmpbuffer[HC_I2C_TMPBUFFER_DEPTH];
};

static void hc_i2c_master_init(struct hc_i2cdev_s *priv);

static int hc_i2c_wait_host_ready(struct hc_i2cdev_s *priv,
				  unsigned long timeout_jiffies)
{
	unsigned long deadline;
	int timeout = 0;
	i2c_reg_t *reg =(i2c_reg_t *) priv->base;

	deadline = jiffies + timeout_jiffies;

	while (!timeout) {
		if (time_after_eq(jiffies, deadline))
			timeout = 1;

		if ((reg->hsr.host_busy) == 0)
			return 0;

		cond_resched();
	}

	i2cdebug("host ready time out\n");

	return -ETIMEDOUT;
}

static int hc_i2c_wait_dev_ready(struct hc_i2cdev_s *priv,
				 unsigned long timeout_jiffies)
{
	unsigned long deadline;
	int timeout = 0;

	i2c_reg_t *reg = (i2c_reg_t *)priv->base;
	deadline = jiffies + timeout_jiffies;

	while (!timeout) {
		if (time_after_eq(jiffies, deadline))
			timeout = 1;

		if ((reg->hsr.val & (HSR_DB | HSR_DNE | HSR_HB)) == 0)
			return 0;
		else if ((reg->isr2.val & (ISR_DNEE | ISR_DBIE | ISR_ARBLI)))
			return -1;

		cond_resched();
	}

	i2cdebug("dev ready time out\n");

	return -ETIMEDOUT;
}

static int hc_i2c_wait_trans_done(struct hc_i2cdev_s *priv,
				  unsigned long timeout_jiffies)
{
	unsigned long deadline;
	int timeout = 0;
	uint8_t status;

	i2c_reg_t *reg = (i2c_reg_t *)priv->base;
	deadline = jiffies + timeout_jiffies;

	while (!timeout) {
		if (time_after_eq(jiffies, deadline))
			timeout = 1;

		status = reg->isr2.val;

		if ((status & ISR_TDI) != 0)
			return 0;
		else if ((status & (ISR_DNEE | ISR_DBIE | ISR_ARBLI)) != 0) {
			return -1;
		}

		cond_resched();
	}

	i2cdebug("trans done time out\n");

	return -ETIMEDOUT;
}

static int hc_i2c_wait_fifo_not_full(struct hc_i2cdev_s *priv)	
{
	unsigned long deadline;
	int timeout = 0;
	unsigned long timeout_jiffies = priv->timeout;
	i2c_reg_t *reg = (i2c_reg_t *)priv->base;
	deadline = jiffies + timeout_jiffies;

	while (!timeout) {
		if (time_after_eq(jiffies, deadline))
			timeout = 1;

		if (reg->hsr2.tx_fifo_full == 0)
			return 0;

		cond_resched();
	}

	i2cdebug("fifo not full time out\n");

	return -ETIMEDOUT;
}

static int hc_i2c_wait_fifo_not_empty(struct hc_i2cdev_s *priv,
                                     unsigned long timeout_jiffies)
{
	unsigned long deadline;
	int timeout = 0;
	i2c_reg_t *reg = (i2c_reg_t *)priv->base;
	deadline = jiffies + timeout_jiffies;

	while (!timeout) {
		if (reg->hsr.rx_fifo_empty == 0)
			return 0;

		if (time_after_eq(jiffies, deadline))
			timeout = 1; 
			cond_resched();
	}

	i2cdebug("fifo not empty time out\n");

	return -ETIMEDOUT;
}

static void hc_i2c_interrupt(uint32_t param)
{
	struct hc_i2cdev_s *priv = (struct hc_i2cdev_s *)param;
	uint8_t *wdata = priv->msg.buffer;
	i2c_reg_t *reg = priv->base;

	uint8_t status2 = reg->isr2.val;
	reg->isr1.val = 0xff;
	reg->isr2.val = 0xff;

	if (priv->msg.flags & I2C_M_READ && ((status2 & ISR_TDI) == ISR_TDI))
		complete(&priv->r_completion);
	else if (((priv->msg.flags & I2C_M_READ) == 0) && ((status2 & ISR_TDI) == ISR_TDI))
		complete(&priv->w_completion);
	else {
		while (priv->widx) {
			if (reg->hsr2.tx_fifo_full == 1) {
				break;
			}

			reg->data_register = wdata[priv->msg.length - priv->widx];
			priv->widx--;
		}

		if (priv->widx == 0)
			complete(&priv->completion);
	}
}

static int __hc_i2c_read_msg(struct hc_i2cdev_s *priv, int rlen, uint8_t *rdata)
{
	i2c_reg_t *reg = priv->base;

	reg->hcr.val &= MASTER_MODE;
	reg->hsr.val = 0;
	reg->ier2.val &= ~(IER_TDI | IER_DNEE | IER_DBIE | IER_ARBLI);
	reg->isr2.val = (IER_TDI | IER_DNEE | IER_DBIE | IER_ARBLI);
	reg->sar.val = priv->msg.addr << 1;
	reg->scb_bc_12_5 = ((rlen >> 5) & 0xff);
	reg->fcr.val = (CLEAR_FIFO | (rlen & 0x1f));
	reg->scl_brake_en.en = 0x0;

	priv->ridx = 0;
	if ((priv->msg.flags & I2C_M_NOSTART) == 0) {
		if ((priv->msg.flags & I2C_M_NOSTOP) == 0)
			reg->hcr.val |= HCR_CP_CUR_READ;
	} else {
		if (priv->eddc_flag)
			reg->hcr.val |= HCR_EO;

		reg->hcr.val |= HCR_CP_SEQ_READ;
	}

	reg->ier2.val |= IER_TDI;
	reg->hcr.val |= (HCR_HCE | HCR_DNEE);
	reg->hcr.val |= HCR_ST;

	if (wait_for_completion_timeout(&priv->r_completion, msecs_to_jiffies(CONFIG_I2C_SCB_MASTER_TIMES_OUT))) {
		while (priv->ridx < rlen) {
			if (reg->hsr.rx_fifo_empty == 1)
				break;

			rdata[priv->ridx++] = reg->data_register;
		}
	}

	if (priv->ridx < rlen)
		priv->state = HC_I2C_STAT_RW_ERR;
	else
		priv->state = HC_I2C_STAT_RW_SUCCESS;

	return priv->state;
}

static int __hc_i2c_read_msg_full(struct hc_i2cdev_s *priv)
{
	unsigned long timeout_jiffies;
	unsigned long deadline;
	int rlen = priv->msg.length;
	uint8_t *rdata = priv->msg.buffer;
	i2c_reg_t *reg = priv->base;

	reg->hcr.val &= MASTER_MODE;
	reg->hsr.val = 0;
	reg->ier2.val &= ~(IER_TDI | IER_DNEE | IER_DBIE | IER_ARBLI);
	reg->isr2.val = (IER_TDI | IER_DNEE | IER_DBIE | IER_ARBLI);
	reg->sar.val = priv->msg.addr << 1;
	reg->scb_bc_12_5 = ((rlen >> 5) & 0xff);
	reg->fcr.val = (CLEAR_FIFO | (rlen & 0x1f));
	reg->scl_brake_en.en = 0x0;

	priv->ridx = 0;
	if ((priv->msg.flags & I2C_M_NOSTART) == 0) {
		if ((priv->msg.flags & I2C_M_NOSTOP) == 0)
			reg->hcr.val |= HCR_CP_CUR_READ;
	} else {
		if (priv->eddc_flag)
			reg->hcr.val |= HCR_EO;

		reg->hcr.val |= HCR_CP_SEQ_READ;
	}

	reg->hcr.val |= (HCR_HCE | HCR_DNEE);
	reg->hcr.val |= HCR_ST;

	timeout_jiffies = msecs_to_jiffies(CONFIG_I2C_SCB_MASTER_TIMES_OUT);
	deadline = jiffies + timeout_jiffies;

	while (priv->ridx < rlen) {
		while ((priv->ridx < rlen) && (reg->hsr.rx_fifo_empty == 0)) {
			rdata[priv->ridx++] = reg->data_register;
			deadline = jiffies + timeout_jiffies;
		}

		if (priv->ridx == rlen)
			break;

		if (reg->isr2.val & (ISR_DNEE | ISR_DBIE | ISR_ARBLI))
			break;

		if (time_after_eq(jiffies, deadline)) {
			i2cdebug("read fifo empty time out\n");
			break;
		}

		cond_resched();
	}

	if ((priv->ridx == rlen) &&
	    (hc_i2c_wait_trans_done(priv, timeout_jiffies) == 0))
		priv->state = HC_I2C_STAT_RW_SUCCESS;
	else
		priv->state = HC_I2C_STAT_RW_ERR;

	return priv->state;
}

static void hc_i2c_write_msg_ext(struct hc_i2cdev_s *priv)
{
	ssize_t i;
	uint32_t w_offset = 0;
	i2c_reg_t *reg = priv->base;
	uint32_t total_wlen = priv->msg.length;
	ssize_t tmp_len;
	ssize_t wlen;

	reg->hcr.val &= MASTER_MODE;
	reg->hsr.val = 0;
	reg->ier2.val &= ~(IER_TDI | IER_DNEE | IER_DBIE | IER_ARBLI);
	reg->isr2.val = (IER_TDI | IER_DNEE | IER_DBIE | IER_ARBLI);
	reg->sar.val = priv->msg.addr << 1;

	assert(priv->msg.reg_length <= HC_I2C_TMPBUFFER_DEPTH);

	for (i = 0; i < priv->msg.reg_length; i++) {
		priv->tmpbuffer[i] = priv->msg.buffer[i];
	}

	while (total_wlen) {
		if (total_wlen >= HC_I2C_FIFO_DEPTH) {
			wlen = HC_I2C_FIFO_DEPTH;
			tmp_len = wlen - priv->msg.reg_length;
		} else {
			wlen = total_wlen;
			if (w_offset == 0)
				tmp_len = wlen - priv->msg.reg_length;
			else
				tmp_len = wlen;
		}

		reg->scb_bc_12_5 = (((tmp_len + priv->msg.reg_length) >> 5) & 0xff);
		reg->fcr.val = (CLEAR_FIFO | ((tmp_len + priv->msg.reg_length) & 0x1f));

		for (i = 0; i < priv->msg.reg_length; i++) {
			reg->data_register = priv->tmpbuffer[i];
		}

		for (i = 0; i < tmp_len; i++) {
			reg->data_register = priv->msg.buffer[priv->msg.reg_length + w_offset + i];
		}

		reg->ier2.val |= IER_TDI;
		reg->hcr.val |= (HCR_HCE | HCR_DNEE | HCR_CP_WRITE);
		reg->hcr.val |= HCR_ST;

		if (!wait_for_completion_timeout(&priv->w_completion, msecs_to_jiffies(CONFIG_I2C_SCB_MASTER_TIMES_OUT))) {
			priv->state = HC_I2C_STAT_RW_ERR;
			return;
		}

		if (w_offset == 0)
			total_wlen -= priv->msg.reg_length;

		total_wlen -= tmp_len;

		w_offset += i;

		if (priv->msg.reg_length == 1) {
			priv->tmpbuffer[0] += tmp_len;
			if(priv->tmpbuffer[0] + tmp_len >= 0x100)
				i2cinfo("write access address exceeds the range\n");
		} else {
			if (priv->tmpbuffer[priv->msg.reg_length - 1] + tmp_len >= 0x100) {
				priv->tmpbuffer[priv->msg.reg_length - 1] =
					(priv->tmpbuffer[priv->msg.reg_length - 1] + tmp_len) % 0x100;
				priv->tmpbuffer[priv->msg.reg_length - 2]++;
			} else
				priv->tmpbuffer[priv->msg.reg_length - 1] += tmp_len;
		}
	}

	priv->state = HC_I2C_STAT_RW_SUCCESS;

	return;
}

static void hc_i2c_write_msg(struct hc_i2cdev_s *priv)
{
	int j;
	i2c_reg_t *reg = priv->base;
	int wlen = priv->msg.length;
	uint8_t *wdata = priv->msg.buffer;
	unsigned long tmout = 0;
	int status = 0;
	int tmp_wlen = priv->msg.length;

	if ((priv->eddc_flag == 0x01) && ((priv->msg.flags & I2C_M_NOSTART) == 0)) {
		reg->eddc_addr = priv->msg.addr;
		reg->seg_pointer = wdata[0];
		return ;
	}

	if (priv->msg.flags & I2C_M_NOSTOP) {
		reg->ssar.val = wdata[0];
		reg->scb_ssar_en.val = ((wlen-1) & 0x3);
		for (j = 0; j < ((wlen - 1) & 0x3); j++)
			reg->dev_offset_byte2[j] = wdata[j+1];
		return ;
	}

	for (j = 10; j > 0; j--) {
		wlen = priv->msg.length;
		reg->hcr.val &= MASTER_MODE;
		reg->hsr.val = 0;
		reg->ier2.val &= ~(IER_TDI | IER_DNEE | IER_DBIE | IER_ARBLI);
		reg->isr2.val = 0xFF;
		reg->sar.val = priv->msg.addr << 1;
		reg->scb_bc_12_5 = ((wlen >> 5) & 0xff);
		reg->fcr.val = (CLEAR_FIFO | (wlen & 0x1f));
		reg->ssar.val = wdata[0];

		if (wlen <= 32) {
			while (wlen) {
				reg->data_register = wdata[tmp_wlen - wlen];
				wlen--;
				if (wlen == 0) {
					usleep(1000);
					reg->hcr.val = (HCR_HCE | HCR_DNEE | HCR_CP_WRITE | HCR_ST);
				}
			}
		} else {
			while (reg->hsr2.tx_fifo_full == 0) {
				reg->data_register = wdata[tmp_wlen - wlen];
				wlen--;
			}

			priv->widx = wlen;
			reg->tx_fifo_trigger_level = 8;
			reg->isr1.val = 0xff;
			reg->ier1.tx_fifo_trigger = 1;

			reg->hcr.val = (HCR_HCE | HCR_DNEE | HCR_CP_WRITE | HCR_ST);

			tmout = (unsigned long)priv->msg.length * 8 * 1000 / priv->baudrate;
			tmout += msecs_to_jiffies(5);
			wait_for_completion_timeout(&priv->completion, tmout);
			reg->ier1.tx_fifo_trigger = 0;
		}

		if (hc_i2c_wait_dev_ready(priv, 100) == 0) {
			break;
		} else
			status = 0;
		usleep(1000);
	}

	if (j == 0) {
		priv->state = HC_I2C_STAT_RW_ERR;
		return;
	}

	if (hc_i2c_wait_trans_done(priv, 1000) != 0) {
		priv->state = HC_I2C_STAT_RW_ERR;
		return;
	}

	priv->state = HC_I2C_STAT_RW_SUCCESS;

	return;
}

static void hc_i2c_read_msg(struct hc_i2cdev_s *priv)
{
	uint8_t rlen = 0;
	uint32_t _rlen = priv->msg.length;
	uint8_t *rdata = priv->msg.buffer;
	i2c_reg_t *reg = priv->base;

	/* Pure read can stream the whole payload; only combined write-then-read
	 * keeps the FIFO-sized sequential-read chunking.
	 */
	if ((priv->msg.flags & I2C_M_NOSTART) == 0) {
		__hc_i2c_read_msg_full(priv);
		return;
	}

	while (_rlen) {
		if (_rlen >= HC_I2C_FIFO_DEPTH)
			rlen = HC_I2C_FIFO_DEPTH;
		else
			rlen = _rlen;

		priv->msg.length = rlen;

		if (__hc_i2c_read_msg(priv, rlen, rdata) != HC_I2C_STAT_RW_SUCCESS)
			return;

		_rlen -= rlen;
		rdata += rlen;

		if (reg->scb_ssar_en.offset_byte_select == 0) {
			reg->ssar.val += rlen;
			if (reg->ssar.val + rlen >= 0x100)
				i2cinfo("read access address exceeds the range\n");
		} else {
			if (((reg->dev_offset_byte2[reg->scb_ssar_en.offset_byte_select - 1]) + rlen) >= 0x100) {
				if (reg->scb_ssar_en.offset_byte_select == 1) {
					reg->ssar.val++;
					reg->dev_offset_byte2[0] = (reg->dev_offset_byte2[0] + rlen) % 0x100;
				} else {
					reg->dev_offset_byte2[reg->scb_ssar_en.offset_byte_select - 2]++;
					reg->dev_offset_byte2[reg->scb_ssar_en.offset_byte_select - 1] =
						(reg->dev_offset_byte2[reg->scb_ssar_en.offset_byte_select - 1] +
						 rlen) %
						0x100;
				}
			} else
				reg->dev_offset_byte2[reg->scb_ssar_en.offset_byte_select - 1] += rlen;
		}
	}
}

static int hc_i2c_xfer_msg(struct hc_i2cdev_s *priv, struct i2c_msg_s *msgs, struct i2c_msg_ext_s *msgs_ext)
{
	int ret;

	if (msgs) {
		priv->msg.frequency = msgs->frequency;
		priv->msg.addr = msgs->addr;
		priv->msg.flags = msgs->flags;
		priv->msg.buffer = msgs->buffer;
		priv->msg.length = msgs->length;
		priv->msg.reg_length = 0;
	} else if (msgs_ext) {
		priv->msg.frequency = msgs_ext->frequency;
		priv->msg.addr = msgs_ext->addr;
		priv->msg.flags = msgs_ext->flags;
		priv->msg.buffer = msgs_ext->buffer;
		priv->msg.length = msgs_ext->length;
		priv->msg.reg_length = msgs_ext->reg_length;
	}

	priv->state = HC_I2C_STAT_INIT;

	if ((ret = hc_i2c_wait_host_ready(priv, 1000)) != 0)
		return HC_I2C_STAT_RW_ERR;

	priv->state = HC_I2C_STAT_RW;

	if (priv->msg.flags & I2C_M_READ)
		hc_i2c_read_msg(priv);
	else {
		if (priv->msg.reg_length == 0)
			hc_i2c_write_msg(priv);
		else
			hc_i2c_write_msg_ext(priv);
	}

	ret = priv->state;

	return ret;

}

static int hc_i2c_timeout(struct i2c_master_s *dev, unsigned long timeout)
{
	struct hc_i2cdev_s *priv = (struct hc_i2cdev_s *) dev;
	priv->timeout = timeout;
	return 0;
}

static int hc_i2c_check_noirq_error(struct hc_i2cdev_s *priv)
{
	i2c_reg_t *reg = priv->base;
	uint8_t status = reg->isr2.val;

	if ((status & (ISR_DNEE | ISR_DBIE | ISR_ARBLI)) == 0)
		return 0;

	if (status & ISR_DNEE)
		i2cdebug("device not exist during noirq transfer\n");
	else if (status & ISR_DBIE)
		i2cdebug("device busy during noirq transfer\n");
	else
		i2cdebug("arbiter lost during noirq transfer\n");

	return HC_I2C_STAT_RW_ERR;
}

static int hc_i2c_read_msg_noirq(struct hc_i2cdev_s *priv)
{
	i2c_reg_t *reg = priv->base;
	uint8_t *rdata = priv->msg.buffer;
	struct timeval tv;
	struct timeval start;
	int ret = 0;

	taskENTER_CRITICAL();
	reg->hcr.val &= MASTER_MODE;
	reg->ier1.val = 0;
	reg->ier2.val = 0;
	reg->ier3.val = 0;
	reg->isr1.val = 0xFF;
	reg->isr2.val = 0xFF;
	reg->isr3.val = 0xFF;
	reg->scl_brake_en.en = 0x1;
	reg->sar.val = priv->msg.addr << 1;
	reg->scb_bc_12_5 = ((priv->msg.length >> 5) & 0xff);
	reg->fcr.val = (CLEAR_FIFO | (priv->msg.length & 0x1f));

	priv->ridx = 0;
	if ((priv->msg.flags & I2C_M_NOSTART) == 0) {
		if ((priv->msg.flags & I2C_M_NOSTOP) == 0)
			reg->hcr.val |= HCR_CP_CUR_READ;
	} else {
		if (priv->eddc_flag)
			reg->hcr.val |= HCR_EO;

		reg->hcr.val |= HCR_CP_SEQ_READ;
	}

	reg->hcr.val |= (HCR_HCE | HCR_DNEE);
	reg->hcr.val |= HCR_ST;

	gettimeofday(&start, NULL);
	while (priv->ridx < priv->msg.length) {
		ret = hc_i2c_check_noirq_error(priv);
		if (ret < 0)
			break;

		if (reg->hsr.rx_fifo_empty == 1) {
			gettimeofday(&tv, NULL);
			if ((tv.tv_sec - start.tv_sec) * 1000 + (tv.tv_usec - start.tv_usec) / 1000 >= CONFIG_I2C_SCB_MASTER_TIMES_OUT) {
				i2cdebug("read fifo empty time out\n");
				break;
			}
			continue;
		}

		rdata[priv->ridx++] = reg->data_register;
	}

	gettimeofday(&start, NULL);
	while (!reg->isr2.trans_done) {
		ret = hc_i2c_check_noirq_error(priv);
		if (ret < 0)
			break;

		gettimeofday(&tv, NULL);
		if ((tv.tv_sec - start.tv_sec) * 1000 + (tv.tv_usec - start.tv_usec) / 1000 >= CONFIG_I2C_SCB_MASTER_TIMES_OUT) {
			i2cdebug("read trans done time out\n");
			break;
		}
	}

	if ((ret < 0) || !reg->isr2.trans_done || (priv->ridx < priv->msg.length))
		priv->state = HC_I2C_STAT_RW_ERR;
	else
		priv->state = HC_I2C_STAT_RW_SUCCESS;

	taskEXIT_CRITICAL();
	return priv->state;
}

static void hc_i2c_write_msg_noirq(struct hc_i2cdev_s *priv)
{
	uint32_t j;
	i2c_reg_t *reg = priv->base;
	int wlen = priv->msg.length;
	uint8_t *wdata = priv->msg.buffer;
	int tmp_wlen = priv->msg.length;

	struct timeval tv;
	struct timeval start;
	int ret = 0;

	taskENTER_CRITICAL();
	if ((priv->eddc_flag == 0x01) && ((priv->msg.flags & I2C_M_NOSTART) == 0)) {
		reg->eddc_addr = priv->msg.addr;
		reg->seg_pointer = wdata[0];
		taskEXIT_CRITICAL();
		return;
	}

	if (priv->msg.flags & I2C_M_NOSTOP) {
		reg->ssar.val = wdata[0];
		reg->scb_ssar_en.val = ((wlen-1) & 0x3);
		for (j = 0; j < ((wlen - 1) & 0x3); j++)
			reg->dev_offset_byte2[j] = wdata[j+1];
		taskEXIT_CRITICAL();
		return;
	}

	wlen = priv->msg.length;
	reg->hsr.val = 0;
	reg->ier1.val = 0;
	reg->ier2.val = 0;
	reg->ier3.val = 0;
	reg->isr1.val = 0xFF;
	reg->isr2.val = 0xFF;
	reg->isr3.val = 0xFF;
	reg->sar.val = priv->msg.addr << 1;
	reg->scb_bc_12_5 = ((wlen >> 5) & 0xff);
	reg->fcr.val = (CLEAR_FIFO | (wlen & 0x1f));
	reg->hcr.val = (HCR_HCE | HCR_DNEE | HCR_CP_WRITE);

	while (wlen) {
		ret = hc_i2c_check_noirq_error(priv);
		if (ret < 0)
			break;

		if (reg->hsr2.tx_fifo_full == 0) {
			reg->data_register = wdata[tmp_wlen - wlen];
			wlen--;
		}

		if (reg->hsr2.tx_fifo_full == 1 || wlen == 0)
			reg->hcr.val |= HCR_ST;
	}

	gettimeofday(&start, NULL);
	while (!reg->isr2.trans_done) {
		ret = hc_i2c_check_noirq_error(priv);
		if (ret < 0)
			break;

		gettimeofday(&tv, NULL);
		if ((tv.tv_sec - start.tv_sec) * 1000 + (tv.tv_usec - start.tv_usec) / 1000 >= CONFIG_I2C_SCB_MASTER_TIMES_OUT) {
			i2cdebug("write trans done time out\n");
			break;
		}
	}

	if ((ret < 0) || !reg->isr2.trans_done || (wlen != 0))
		priv->state = HC_I2C_STAT_RW_ERR;
	else
		priv->state = HC_I2C_STAT_RW_SUCCESS;

	taskEXIT_CRITICAL();

	return;
}

static int hc_i2c_xfer_msg_noirq(struct hc_i2cdev_s *priv, struct i2c_msg_s *msgs)
{
	int ret;

	priv->msg.frequency = msgs->frequency;
	priv->msg.addr = msgs->addr;
	priv->msg.flags = msgs->flags;
	priv->msg.buffer = msgs->buffer;
	priv->msg.length = msgs->length;
	priv->msg.reg_length = 0;

	priv->state = HC_I2C_STAT_RW;

	if (priv->msg.flags & I2C_M_READ)
		hc_i2c_read_msg_noirq(priv);
	else
		hc_i2c_write_msg_noirq(priv);

	ret = priv->state;

	return ret;

}

static int __hc_i2c_transfer_noirq(struct i2c_master_s *dev, struct i2c_msg_s *msgs, int count)
{
	int i, ret;
	struct hc_i2cdev_s *priv = (struct hc_i2cdev_s *) dev;

	if (count == 3)
		priv->eddc_flag = 0x01;
	else
		priv->eddc_flag = 0x00;

	taskENTER_CRITICAL();
	for (i = 0; i < count; i++, msgs++) {
		if (i == 0)
			msgs->flags &= ~I2C_M_NOSTART;
		else
			msgs->flags |= I2C_M_NOSTART;

		if (i == count - 1)
			msgs->flags &= ~I2C_M_NOSTOP;
		else
			msgs->flags |= I2C_M_NOSTOP;

		ret = hc_i2c_xfer_msg_noirq(priv, msgs);
		if (ret < 0) {
			goto out;
		}
	}

	ret = count;

out:
	taskEXIT_CRITICAL();

	return ret;
}

static int __hc_i2c_transfer(struct i2c_master_s *dev, struct i2c_msg_s *msgs, struct i2c_msg_ext_s *msgs_ext,
			     int count)
{
	int i, ret;
	struct hc_i2cdev_s *priv = (struct hc_i2cdev_s *) dev;

	if (count == 3)
		priv->eddc_flag = 0x01;
	else
		priv->eddc_flag = 0x00;

	xSemaphoreTake(priv->lock, portMAX_DELAY);
	if (msgs) {
		for (i = 0; i < count; i++, msgs++) {
			if (i == 0)
				msgs->flags &= ~I2C_M_NOSTART;
			else
				msgs->flags |= I2C_M_NOSTART;

			if (i == count - 1)
				msgs->flags &= ~I2C_M_NOSTOP;
			else
				msgs->flags |= I2C_M_NOSTOP;

			ret = hc_i2c_xfer_msg(priv, msgs, NULL);

			if (ret < 0) {
				xSemaphoreGive(priv->lock);
				return ret;
			}
		}
	} else if (msgs_ext) {
		for (i = 0; i < count; i++, msgs_ext++) {
			if (i == 0)
				msgs_ext->flags &= ~I2C_M_NOSTART;
			else
				msgs_ext->flags |= I2C_M_NOSTART;

			if (i == count - 1)
				msgs_ext->flags &= ~I2C_M_NOSTOP;
			else
				msgs_ext->flags |= I2C_M_NOSTOP;

			ret = hc_i2c_xfer_msg(priv, NULL, msgs_ext);

			if (ret < 0) {
				xSemaphoreGive(priv->lock);
				return ret;
			}
		}
	}

	xSemaphoreGive(priv->lock);

	return count;	
}

int hc_i2c_transfer_noirq(int id, struct i2c_msg_s *msgs, int count)
{
	if (g_i2c[id])
		return __hc_i2c_transfer_noirq(g_i2c[id], msgs, count);

	return -1;
}

static int hc_i2c_transfer(struct i2c_master_s *dev, struct i2c_msg_s *msgs, int count)
{
	return __hc_i2c_transfer(dev, msgs, NULL, count);
}

static int hc_i2c_transfer_ext(struct i2c_master_s *dev, struct i2c_msg_ext_s *msgs_ext, int count)
{
	return __hc_i2c_transfer(dev, NULL, msgs_ext, count);
}

static const struct i2c_ops_s hc_i2c_ops = {
	.transfer = hc_i2c_transfer,
	.transfer_ext = hc_i2c_transfer_ext,
	.transfer_noirq = __hc_i2c_transfer_noirq,
	.timeout = hc_i2c_timeout,
};

static void hc_i2c_master_init(struct hc_i2cdev_s *priv)
{
	int irq = i2c_irq_nb[priv->port];
	uint32_t bps = priv->baudrate;
	i2c_reg_t *reg = priv->base;	

	if (irq < 0)
		return;

	if (bps <= 0) {
		priv->state = HC_I2C_STAT_INIT_FAIL;
		return;
	}

	if (bps < 3600)
		bps = 3600;
	if (bps > 1000000)
		bps = 1000000;

	//reg->ier.val    &= IER_FE | IER_FF | IER_SP | IER_SS;
	//reg->ier1.val   = 0;

	if (bps < LOW_SPEED) {
		reg->dev_control.fin_set = 0x1;
		reg->hpcc = (CLOCK_1_843M / bps) - 3;
		reg->lpcc = (CLOCK_1_843M / bps) - 3;
	} else {
		reg->dev_control.fin_set = 0x0;
		reg->hpcc = (CLOCK_12M / bps) - 3;
		reg->lpcc = (CLOCK_12M / bps) - 3;
	}
	reg->psur = reg->lpcc / 2;
	reg->psdr = reg->lpcc / 2;
	reg->rsur = reg->lpcc / 2;
	reg->shdr = reg->lpcc / 2;

	reg->dev_control.data_hold_sel = 0x3;
	reg->fcr.val = CLEAR_FIFO;
	reg->hcr.val = HCR_HCE;

	xPortInterruptInstallISR((uint32_t)irq, hc_i2c_interrupt, (uint32_t)priv);

	priv->state = HC_I2C_STAT_INIT;
	return ;
}

static void hc_i2c_slave_init(struct hc_i2cdev_s *priv)
{
	return ;
}

static void strapin_set(uint32_t clear_val, uint32_t set_val)
{
	return ;
}

static struct i2c_master_s *i2cbus_initialize(const char *node, int port)
{
	int np;
	struct hc_i2cdev_s *priv;
	const char *path;
	const char *mode;
	unsigned int baudrate;
	const char *status;
	struct pinmux_setting *active_state;

	np = fdt_node_probe_by_path(node);
	if (np < 0)
		return NULL;

	if (!fdt_get_property_string_index(np, "status", 0, &status) &&
	    !strcmp(status, "disabled"))
		return 0;

	if (fdt_get_property_string_index(np, "devpath", 0, &path))
		return NULL;
		
	priv = (struct hc_i2cdev_s *)malloc(sizeof(struct hc_i2cdev_s));
	if (!priv)
		return NULL;

	memset(priv, 0, sizeof(struct hc_i2cdev_s));
	priv->port = port;
	priv->base = (i2c_reg_t *)ctrlreg[port];

	init_completion(&priv->r_completion);
	init_completion(&priv->w_completion);
	init_completion(&priv->completion);

	hc_clk_enable(i2c_gate_array[port]);
	
	baudrate = 0;
	fdt_get_property_string_index(np, "mode", 0, &mode);
	fdt_get_property_u_32_index(np, "baudrate", 0, &baudrate);

	active_state = fdt_get_property_pinmux(np, "active");
	if (active_state) {
		pinmux_select_setting(active_state);
		free(active_state);
	}

	if (!strcmp(mode, "slave")) {
		hc_i2c_slave_init(priv);
	} else {
		priv->lock = xSemaphoreCreateMutex();
		priv->baudrate = baudrate;
		hc_i2c_master_init(priv);
	}
		
	if (priv->state < 0)
		return NULL;

	priv->timeout = 1000;
	priv->dev.ops = &hc_i2c_ops;

	return &priv->dev;
}

static int i2cbus_uninitialize(struct i2c_master_s *dev)
{
	return 0;
}

static int i2c_probe(const char *node, int id)
{
	int ret = 0;
	struct i2c_master_s *i2c;

	i2c = i2cbus_initialize(node, id);
	if (i2c == NULL) {
		return 0;
	}

	i2c->simulate = 0;
	ret = i2c_register(i2c, id);
	if (ret < 0) {
		i2cerr("ERROR: Failed to register I2C0 driver:%d\n",\
				ret);

		i2cbus_uninitialize(i2c);
	}

	g_i2c[id] = i2c;

	return ret;
}


static int i2c_init(void)
{
	int rc = 0;

	rc |= i2c_probe("/hcrtos/i2c@0", 0);
	rc |= i2c_probe("/hcrtos/i2c@1", 1);
	rc |= i2c_probe("/hcrtos/i2c@2", 2);
	rc |= i2c_probe("/hcrtos/i2c@3", 3);

	return rc;
}

module_driver(i2c, i2c_init, NULL, 0)
