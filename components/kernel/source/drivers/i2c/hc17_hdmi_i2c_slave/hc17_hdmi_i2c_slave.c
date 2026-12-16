#include <stdio.h>
#include <string.h>
#include <malloc.h>
#include <errno.h>
#include <sys/unistd.h>

#include <kernel/ld.h>
#include <kernel/lib/fdt_api.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

#include <hcuapi/pinmux.h>
#include <hcuapi/i2c-slave.h>
#include <linux/completion.h>
#include <kernel/drivers/hc_clk_gate.h>
#include <kernel/completion.h>
#include <kernel/io.h>
#include "i2c_reg_struct.h"

#define READ_BUF_INIT		0x01
#define WRITE_BUF_INIT		0x10

#define FIFO_TRIGGER_CLE	0xff
#define FIFO_TRIGGER_EN		0x01

/* ISR 中禁止使用 gettimeofday()，这里用固定次数轮询避免死循环 */
#define I2CS_FIFO_POLL_RETRY	10000

#define IER_DEV_BUSY		0x20
#define ISR_DEV_BUSY		0x04
#define HSR_ST			0x20

static void *ctrlreg[6] = {
	(void *)&I2C0CTRL,
	(void *)&I2C1CTRL,
	(void *)&I2C2CTRL,
	(void *)&I2C3CTRL,
	(void *)&HDRXI2C0CTRL,
	(void *)&HDRXI2C1CTRL,
};

static void *irq_num[6] = {
	(void *)&I2C0_INTR,
	(void *)&I2C1_INTR,
	(void *)&I2C2_INTR,
	(void *)&I2C3_INTR,
	(void *)&HDRX_I2C0_INTR,
	(void *)&HDRX_I2C1_INTR,
};

static int i2c_gate_array[6] = {
	I2C1_CLK,
	I2C2_CLK,
	I2C3_CLK,
	I2C4_CLK,
	HDRX_I2C0_CLK,
	HDRX_I2C1_CLK,
};

#define I2CS_RESET_PULSE_US	1000
/* 摘除 ISR 后等待在飞实例退出的时间，覆盖最坏情况的
 * FIFO 轮询超时与错误路径 printf 串口输出 */
#define I2CS_ISR_DRAIN_US	10000

struct hc_hdmi_i2cs_priv_s {
	struct i2c_slave_s i2cs;

	uint32_t base;
	uint32_t irq;
	int port;

	int slave_addr;
	int addr_nbits;

	int eddc_addr;

	uint8_t *read_buffer;
	int read_buflen;

	const uint8_t *write_buffer;
	int write_buflen;
	int index;

	int (*callback)(void *arg);
	void *callback_arg;

	int refs;
	int buf_flag;
	QueueHandle_t	 lock;

    struct completion transfer_complete;
	int				transfer_result;
	volatile int			bus_unsafe;	/* 传输进行中(有活动未见 STOP) */
};


static int hc_hdmi_i2cs_read(struct i2c_slave_s *dev,
			     uint8_t *buffer, int buflen);
static int hc_hdmi_i2cs_write(struct i2c_slave_s *dev, 
			      const uint8_t *buffer, int buflen);
static int hc_hdmi_i2cs_setownaddress(struct i2c_slave_s *dev,
				      int addr, int nbits);
static int hc_hdmi_i2cs_setddcaddress(struct i2c_slave_s *dev, int eddc_addr);

static const struct i2c_slaveops_s hc_hdmi_i2cs_slaveops = {
	.setddcaddress		= hc_hdmi_i2cs_setddcaddress,
	.setownaddress		= hc_hdmi_i2cs_setownaddress,
	.write			= hc_hdmi_i2cs_write,
	.read			= hc_hdmi_i2cs_read,
	.registercallback	= NULL,
};

static int hc_hdmi_i2cs_setownaddress(struct i2c_slave_s *dev,
				      int addr, int nbits)
{
	struct hc_hdmi_i2cs_priv_s *priv = (struct hc_hdmi_i2cs_priv_s *)dev;

	i2c_reg_t *reg= (i2c_reg_t *)priv->base;
	
	if (nbits == 7) {
		priv->slave_addr = addr;		
		priv->addr_nbits = 7;
		reg->sar.slave_address = priv->slave_addr;
	}	

	return 0;
}

static int hc_hdmi_i2cs_setddcaddress(struct i2c_slave_s *dev, int eddc_addr)
{
	struct hc_hdmi_i2cs_priv_s *priv = (struct hc_hdmi_i2cs_priv_s *)dev;

	i2c_reg_t *reg= (i2c_reg_t *)priv->base;

	priv->eddc_addr = eddc_addr;	

	reg->eddc_addr = eddc_addr;	

	return 0;
}

static int hc_hdmi_i2cs_write(struct i2c_slave_s *dev, 
			      const uint8_t *buffer, int buflen)
{
	struct hc_hdmi_i2cs_priv_s *priv;

	priv = (struct hc_hdmi_i2cs_priv_s *)dev;
//	i2c_reg_t *reg = (i2c_reg_t *)priv->base;

	printf("i2cs_write:%p %d\n",buffer,buflen);
	xSemaphoreTake(priv->lock, portMAX_DELAY);

//	reg->ier1.tx_fifo_trigger = 0x00;

	reinit_completion(&priv->transfer_complete);
	priv->transfer_result = 0;
	priv->index = 0;
	priv->write_buffer = buffer;
	priv->write_buflen = buflen;

	priv->buf_flag |= WRITE_BUF_INIT;
//	if (priv->buf_flag & READ_BUF_INIT)
//		reg->ier1.tx_fifo_trigger = 0x01;

	xSemaphoreGive(priv->lock);
	
	return 0;
}

static int hc_hdmi_i2cs_read(struct i2c_slave_s *dev,
			     uint8_t *buffer, int buflen)
{
#if 0
	struct hc_hdmi_i2cs_priv_s *priv;

	priv = (struct hc_hdmi_i2cs_priv_s *)dev;
	//i2c_reg_t *reg = (i2c_reg_t *)priv->base;

	xSemaphoreTake(priv->lock, portMAX_DELAY);

	//reg->ier1.fifo_trigger_int_en = 0x00;
	
	priv->read_buffer = buffer;
	priv->read_buflen = buflen;

	priv->buf_flag |= READ_BUF_INIT;
	
	//if (priv->buf_flag & WRITE_BUF_INIT) {
	//	reg->ier1.fifo_trigger_int_en = 0x01;
	//}

	xSemaphoreGive(priv->lock);
#endif

	return 0;
}

/* 等待 TX FIFO 变空（flush 后确认），超时返回 -ETIMEDOUT */
static inline int i2cs_wait_tx_fifo_empty(i2c_reg_t *reg)
{
	int timeout = I2CS_FIFO_POLL_RETRY;

	while (reg->hsr2.tx_fifo_empty != 1) {
		if (--timeout <= 0)
			return -ETIMEDOUT;
	}
	return 0;
}

/* 等待 TX FIFO 非空（写入后确认），超时返回 -ETIMEDOUT */
static inline int i2cs_wait_tx_fifo_not_empty(i2c_reg_t *reg)
{
	int timeout = I2CS_FIFO_POLL_RETRY;

	while (reg->hsr2.tx_fifo_empty == 1) {
		if (--timeout <= 0)
			return -ETIMEDOUT;
	}
	return 0;
}

/* 等待 RX FIFO 非空（最危险的死循环点），超时返回 -ETIMEDOUT */
static inline int i2cs_wait_rx_fifo_not_empty(i2c_reg_t *reg)
{
	int timeout = I2CS_FIFO_POLL_RETRY;

	while (reg->hsr.rx_fifo_empty == 1) {
		if (--timeout <= 0)
			return -ETIMEDOUT;
	}
	return 0;
}

static inline void i2cs_abort_transfer(struct hc_hdmi_i2cs_priv_s *priv,
					 i2c_reg_t *reg, int err)
{
	reg->dev_control.slave_send_data_en = 0x00;
	reg->fcr.rx_fifo_flush = 1;
	reg->fcr.tx_fifo_flush = 1;
	priv->index = 0;
	priv->bus_unsafe = 0;
	priv->transfer_result = err;
	complete(&priv->transfer_complete);
}

static void hc_hdmi_i2cs_reset_port(int port)
{
	switch (port) {
	case 0:
		REG32_SET_BIT((uint32_t)&RST_CTRL0, BIT18);
		usleep(I2CS_RESET_PULSE_US);
		REG32_CLR_BIT((uint32_t)&RST_CTRL0, BIT18);
		break;
	case 1:
		REG32_SET_BIT((uint32_t)&RST_CTRL0, BIT25);
		usleep(I2CS_RESET_PULSE_US);
		REG32_CLR_BIT((uint32_t)&RST_CTRL0, BIT25);
		break;
	case 2:
		REG32_SET_BIT((uint32_t)&RST_CTRL0, BIT26);
		usleep(I2CS_RESET_PULSE_US);
		REG32_CLR_BIT((uint32_t)&RST_CTRL0, BIT26);
		break;
	case 3:
		REG32_SET_BIT((uint32_t)&RST_CTRL1, BIT12);
		usleep(I2CS_RESET_PULSE_US);
		REG32_CLR_BIT((uint32_t)&RST_CTRL1, BIT12);
		break;
	case 4:
		REG32_SET_BIT((uint32_t)&RST_CTRL0, BIT6);
		usleep(I2CS_RESET_PULSE_US);
		REG32_CLR_BIT((uint32_t)&RST_CTRL0, BIT6);
		break;
	case 5:
		REG32_SET_BIT((uint32_t)&RST_CTRL0, BIT7);
		usleep(I2CS_RESET_PULSE_US);
		REG32_CLR_BIT((uint32_t)&RST_CTRL0, BIT7);
		break;
	default:
		break;
	}
}

/*
 * 数据耗尽(index 超出 write_buflen)后返回 0x00,master 超读时继续应答;
 * index 仍持续递增,保证 STOP 时 index -= tx_fifo_cnt 回退后完成判定仍成立。
 */
static inline uint8_t i2cs_next_tx_byte(struct hc_hdmi_i2cs_priv_s *priv)
{
	uint8_t data = 0x00;

	if (priv->write_buffer != NULL &&
	    priv->index >= 0 &&
	    priv->index < priv->write_buflen)
		data = priv->write_buffer[priv->index];

	priv->index++;
	return data;
}

static void hc_hdmi_i2cs_isr(uint32_t param)
{
	struct hc_hdmi_i2cs_priv_s *priv = (struct hc_hdmi_i2cs_priv_s *)param;
	i2c_reg_t *reg = (i2c_reg_t *)priv->base;
	uint8_t isr1_val;
	uint8_t isr2_val;
	uint8_t isr3_val;
	int i;

	isr1_val = reg->isr1.val;
	isr2_val = reg->isr2.val;
	isr3_val = reg->isr3.val;

	reg->isr1.val = isr1_val;
	reg->isr2.val = isr2_val;
	reg->isr3.val = isr3_val;

	if (isr2_val & (1 << 4) && priv->index == 0 && (reg->addr_got.val == 0xa1)) { //解决当master插入时,没有发送写信号,直接发送读信号.
		priv->bus_unsafe = 1;
		reg->dev_control.slave_send_data_en = 0x00;
		reg->fcr.tx_fifo_flush = 1;

		if (i2cs_wait_tx_fifo_empty(reg) < 0) {
			printf("i2cs_isr: tx fifo flush timeout\n");
			i2cs_abort_transfer(priv, reg, -ETIMEDOUT);
			return;
		}

		for (i = 0; i < 32; i++)
			reg->data_register = i2cs_next_tx_byte(priv);

		if (i2cs_wait_tx_fifo_not_empty(reg) < 0) {
			printf("i2cs_isr: tx fifo write timeout\n");
			i2cs_abort_transfer(priv, reg, -ETIMEDOUT);
			return;
		}
		reg->dev_control.slave_send_data_en = 0x01;
	}

	/* rx fifo trigger 中断处理 */
	if (isr1_val & (1 << 0)) {
		priv->bus_unsafe = 1;
		if (i2cs_wait_rx_fifo_not_empty(reg) < 0) { //等待rx中有数据
			printf("i2cs_isr: rx fifo empty timeout\n");
			i2cs_abort_transfer(priv, reg, -ETIMEDOUT);
			return;
		}

		while (reg->hsr.rx_fifo_empty == 0)
			priv->index = reg->data_register;

		reg->dev_control.slave_send_data_en = 0x00;
		reg->fcr.tx_fifo_flush = 1;

		//if (i2cs_wait_tx_fifo_empty(reg) < 0) {
		//	printf("i2cs_isr: tx fifo flush timeout(rx path)\n");
		//	i2cs_abort_transfer(priv, reg, -ETIMEDOUT);
		//	return;
		//}

		for (i = 0; i < 32; i++)
			reg->data_register = i2cs_next_tx_byte(priv);

		if (i2cs_wait_tx_fifo_not_empty(reg) < 0) {
			printf("i2cs_isr: tx fifo write timeout(rx path)\n");
			i2cs_abort_transfer(priv, reg, -ETIMEDOUT);
			return;
		}
		reg->dev_control.slave_send_data_en = 0x01;
	}

	/* tx fifo trigger 中断处理 */
	if (isr1_val & (1 << 1)) {
		priv->bus_unsafe = 1;
		while (reg->hsr2.tx_fifo_full == 0 &&
		       reg->isr3.stop == 0)
			reg->data_register = i2cs_next_tx_byte(priv);
	}

	/* stop 中断处理 */
	if (isr3_val & (1 << 0)) {
		priv->bus_unsafe = 0;
		priv->index -= reg->tx_fifo_cnt;
		if (priv->index >= priv->write_buflen) {
			priv->index = 0;
			priv->transfer_result = 0;
			complete(&priv->transfer_complete);
		}
	}
}

static int hc_hdmi_i2cs_init(struct hc_hdmi_i2cs_priv_s *priv)
{
	i2c_reg_t *reg	= (i2c_reg_t *)priv->base;
	int ret;

	reg->hcr.host_ctrl_en           = 0x00;
	reg->sar.slave_address		= priv->slave_addr;

	reg->eddc_addr			= priv->eddc_addr;

	reg->dev_control.slave_ddc_en	= 0x00;

	reg->hpcc			= 0x02;
	reg->lpcc 			= 0x02;

	reg->ier1.tx_fifo_trigger	= 0x01;
	reg->tx_fifo_trigger_level	= 0x0f;

	reg->rx_fifo_trigger_level	= 0x01;
	reg->ier1.rx_fifo_trigger	= 0x01;

	//reg->ier2.start			= 0x01;
	
	reg->ier2.slave_selec		= 0x01;
	reg->ier3.stop			= 0x01;
	//reg->dev_control.slave_send_data_en = 0x01;

	ret = xPortInterruptInstallISR(priv->irq, hc_hdmi_i2cs_isr,
					       (uint32_t)priv);
	if (ret < 0) {
		/* ISR 注册失败时关闭外设中断，避免留下无处理函数的中断源 */
		reg->ier1.val = 0x00;
		reg->ier2.val = 0x00;
		reg->ier3.val = 0x00;
		return ret;
	}

	return 0;
}

/*
 * 总线死锁恢复:master 中途断开导致 SDA 被从机锁低时,复位控制器并重新
 * 初始化;write_buffer 保留,master 插回可直接重读。
 * 含 usleep,仅限任务上下文调用。
 */
static int hc_hdmi_i2cs_bus_recover(struct hc_hdmi_i2cs_priv_s *priv)
{
	i2c_reg_t *reg = (i2c_reg_t *)priv->base;
	int ret;

	xSemaphoreTake(priv->lock, portMAX_DELAY);

	reg->ier1.val = 0x00;
	reg->ier2.val = 0x00;
	reg->ier3.val = 0x00;
	xPortInterruptRemoveISR(priv->irq, hc_hdmi_i2cs_isr);

	/* remove 只解除注册,不等待正在执行的 ISR 退出;先关中断使能并
	 * 等在飞实例跑完,避免其访问复位后的硬件、补发 complete() */
	usleep(I2CS_ISR_DRAIN_US);

	hc_hdmi_i2cs_reset_port(priv->port);
	priv->index = 0;
	priv->bus_unsafe = 0;
	priv->transfer_result = 0;
	reinit_completion(&priv->transfer_complete);
	ret = hc_hdmi_i2cs_init(priv);

	xSemaphoreGive(priv->lock);

	if (ret < 0) {
		printf("i2cs: bus recovery failed (%d)\n", ret);
		return ret;
	}

	printf("i2cs: bus recovered\n");
	return 0;
}

struct i2c_slave_s *hc_hdmi_i2cs_initialize(int port, struct i2c_slave_s *param)
{
	int np;
	int ret;
	int priv_allocated = 0;
	char name[128];
	struct hc_hdmi_i2cs_priv_s *priv = (struct hc_hdmi_i2cs_priv_s *)param;
	struct pinmux_setting *active_state;

	if (port < 0 || (unsigned int)port >= ARRAY_SIZE(ctrlreg))
		return NULL;

	memset(name, 0, sizeof(name));
	sprintf(name, "/hcrtos/hdmi_i2cs@%d", port);
	np = fdt_node_probe_by_path(name);
	if (np < 0)
		return NULL;

	if (priv == NULL) {
		priv = malloc(sizeof(struct hc_hdmi_i2cs_priv_s));
		if (!priv)
			return NULL;
		priv_allocated = 1;
	}

	hc_clk_enable(i2c_gate_array[port]);

	memset(priv, 0, sizeof(struct hc_hdmi_i2cs_priv_s));

	active_state = fdt_get_property_pinmux(np, "active");
	if (active_state) {
		pinmux_select_setting(active_state);
		free(active_state);
	}

	priv->base = (uint32_t)ctrlreg[port]; 
	priv->irq = (uint32_t)irq_num[port];
	priv->port = port;

	fdt_get_property_u_32_index(np, "slave-addr", 0, &priv->slave_addr);

	fdt_get_property_u_32_index(np, "eddc-addr", 0, &priv->eddc_addr);
		
	priv->i2cs.ops = &hc_hdmi_i2cs_slaveops;

	priv->lock = xSemaphoreCreateMutex();
	if (priv->lock == NULL) {
		hc_clk_disable(i2c_gate_array[port]);
		if (priv_allocated)
			free(priv);
		return NULL;
	}

	priv->refs = 0;
	priv->index = 0;
	/* ISR 注册前完成初始化，避免首个中断访问未初始化的 completion */
	init_completion(&priv->transfer_complete);
	priv->bus_unsafe = 0;
	priv->transfer_result = 0;

	ret = hc_hdmi_i2cs_init(priv);
	if (ret < 0) {
		/* 初始化失败时回收本次创建的同步对象和时钟引用 */
		vSemaphoreDelete(priv->lock);
		hc_clk_disable(i2c_gate_array[port]);
		if (priv_allocated)
			free(priv);
		return NULL;
	}

	priv->refs++;

  	return (struct i2c_slave_s *)priv;
}

int hc_hdmi_i2cs_deinit(struct i2c_slave_s *param)
{
	struct hc_hdmi_i2cs_priv_s *priv = (struct hc_hdmi_i2cs_priv_s *)param;
	i2c_reg_t *reg;
	int ret;

	if ((priv == NULL))
		return -1;

	reg = (i2c_reg_t *)priv->base;
	/* 先关闭外设中断，防止复位和释放对象期间继续产生中断 */
	reg->ier1.val = 0x00;
	reg->ier2.val = 0x00;
	reg->ier3.val = 0x00;
	ret = xPortInterruptRemoveISR(priv->irq, hc_hdmi_i2cs_isr);
	/* remove 不等待已进入 ISR 的实例，必须先等待其退出再释放 priv */
	usleep(I2CS_ISR_DRAIN_US);

	/* 根据端口精确复位对应的 I2C 控制器，避免误复位其他实例 */
	hc_hdmi_i2cs_reset_port(priv->port);

	if (priv->lock != NULL)
		vSemaphoreDelete(priv->lock);
	hc_clk_disable(i2c_gate_array[priv->port]);
	
	free(priv);
	priv = NULL;

	return ret < 0 ? ret : 0;
}

int hc_hdmi_i2cs_wait_for_complete(struct i2c_slave_s *param)
{
    struct hc_hdmi_i2cs_priv_s *priv = (struct hc_hdmi_i2cs_priv_s *)param;
    int ret;
    int recover_ret;

    if ((priv == NULL))
        return -1;

    printf("WAIT I2C\n");
    if (wait_for_completion_timeout(&priv->transfer_complete , 2000) != 0)
    {
        if (priv->transfer_result == 0)
            printf("T I2C OK\n");
        else {
            ret = priv->transfer_result; /* recover 会将其清零,先保存 */
            /* abort 后复位重建,避免状态机残留 */
            printf("T I2C ERR %d\n", ret);
            recover_ret = hc_hdmi_i2cs_bus_recover(priv);
            if (recover_ret < 0)
                return recover_ret;
            return ret;
        }
        return priv->transfer_result;
    }
    else
    {
        printf("WAIT I2 TIME OUT\n");
        /* bus_unsafe=1:有活动无 STOP,master 中途断开,复位释放 SDA;
         * =0 则无传输或已收尾,总线安全,不动作 */
        if (priv->bus_unsafe) {
            recover_ret = hc_hdmi_i2cs_bus_recover(priv);
            if (recover_ret < 0)
                return recover_ret;
        }
        return -ETIMEDOUT;
    }

}
