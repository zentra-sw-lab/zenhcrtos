#include <generated/br2_autoconf.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/unistd.h>
#include <fcntl.h>
#include <kernel/elog.h>
#include <sys/poll.h>
#include <kernel/module.h>
#include <kernel/io.h>
#include <kernel/lib/console.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <nuttx/i2c/i2c_master.h>
#include <kernel/drivers/hc_clk_gate.h>
#include <kernel/drivers/hcusb.h>

#define MAX_I2C_NUM	8
static char i2cdev[64];

/* start usb to iic */
enum USB2IIC_RPC_ID {
	USB2IIC_RPC_ID_NONE = 0,
	USB2IIC_RPC_ID_APLL,
	USB2IIC_RPC_ID_INIT,
	USB2IIC_RPC_PORT_INIT,
	USB2IIC_RPC_ID_READ,
	USB2IIC_RPC_ID_WRITE,
	USB2IIC_RPC_ID_WRITE_DIVIDE,
	USB2IIC_RPC_ID_DEINIT,
};

enum USB2IIC_MODE {
	USB2IIC_HARD_MODE = 1,
	USB2IIC_SOFT_MODE = 2,
};

enum USB2IIC_RPC_DIR {
	USB2IIC_RPC_H2D = 1, /* host to target device */
	USB2IIC_RPC_D2H = 2, /* target device to host */
};

enum USB2IIC_CLK {
	USB2IIC_CLK_100K = 1,
	USB2IIC_CLK_200K = 2,
	USB2IIC_CLK_400K = 3,
};

enum USB2IIC_REG_ADDR_WIDTH {
	USB2IIC_REG_ADDR_WIDTH_8  = 1,
	USB2IIC_REG_ADDR_WIDTH_16 = 2,
	USB2IIC_REG_ADDR_WIDTH_32 = 3,
};

enum USB2IIC_ID_STATUS {
	USB2IIC_ID_STATUS_SETUP = 1,
	USB2IIC_ID_STATUS_DONE = 2,
};

enum USB2IIC_CHIP {
	USB2IIC_CHIP_15XX = 1,
	USB2IIC_CHIP_16XX = 2,
};

enum USB2IIC_PORT {
	USB2IIC_HARD_PORT_0 = 0,
	USB2IIC_HARD_PORT_1 = 1,
	USB2IIC_HARD_PORT_2 = 2,
	USB2IIC_HARD_PORT_3 = 3 ,
	USB2IIC_SOFT_PORT_0 = 4,
	USB2IIC_SOFT_PORT_1 = 5,
	USB2IIC_SOFT_PORT_2 = 6,
	USB2IIC_SOFT_PORT_3 = 7 ,
};

enum USB2IIC_PORT_SELECT {
	USB2IIC_PORT_NO_SELECT = 0,
	USB2IIC_PORT_SELECT = 1,
};

typedef struct {
	char mode;
	char i2c_port;
	bool selected;
} i2c_port_t;

enum USB2IIC_APLL {
	USB2IIC_APLL_1,
	USB2IIC_APLL_2,
	USB2IIC_APLL_3,
	USB2IIC_APLL_4,
	USB2IIC_APLL_6,
	USB2IIC_APLL_8,
	USB2IIC_APLL_12,
	USB2IIC_APLL_24,
};

typedef struct {
	uint8_t id;
	uint8_t id_status;
	i2c_port_t i2c[8];
	uint8_t clk;
	uint8_t apll;
	uint8_t dev_addr;
	uint32_t reg_addr;
	uint8_t reg_addr_width;
	uint32_t data_len;
	uint32_t data_buf;
	uint16_t crc;
	uint8_t divide_by;
} usb2iic_param_t;
/* end usb to iic */

uint16_t frame_CRC16(uint8_t *buf, uint8_t size)
{
	unsigned short wCRC = 0x0000;
	unsigned short wCPoly = 0x1021;
	unsigned char wChar = 0;

	while (size--) {
		wChar = *(buf++);
		wCRC ^= (wChar << 8);
		for (int i = 0; i < 8; i++) {
			if (wCRC & 0x8000)
				wCRC = (wCRC << 1) ^ wCPoly;
			else
				wCRC = wCRC << 1;
		}
	}

	return (wCRC);
}

static void app_main(void *pvParameters);
static void usb2iic_rpc_backend(void *pvParameters);
static int usb2iic_data_d2h(void *buf, uint32_t len);
static void apll_set_clk(void *rpc);

static void dummp_info(void *rpc);

static int I2C_Read(uint8_t slv, char *writebuf, uint32_t writelen, char *readbuf, uint32_t readlen)
{
	int ret = 0;
	int fd;

	fd = open(i2cdev, O_RDWR);
	if (fd < 0)
		return -1;
	struct i2c_transfer_s xfer_read;
	struct i2c_msg_s i2c_msg_read[2] = { 0 };

	i2c_msg_read[0].addr = slv;
	i2c_msg_read[0].flags = 0x0;
	i2c_msg_read[0].buffer = writebuf;
	i2c_msg_read[0].length = writelen;

	i2c_msg_read[1].addr = slv;
	i2c_msg_read[1].flags = 0x1;
	i2c_msg_read[1].buffer = readbuf;
	i2c_msg_read[1].length = readlen;

	xfer_read.msgv = i2c_msg_read;
	xfer_read.msgc = 2;

	ret = ioctl(fd, I2CIOC_TRANSFER, &xfer_read);
	if (ret < 0)
		printf("%s: i2c read error.\n", __func__);

	close(fd);

	return ret;
}

static int I2C_Write(uint8_t slv, char *writebuf, uint32_t writelen)
{
	int ret;
	int fd;
	int i;

	fd = open(i2cdev, O_RDWR);
	if (fd < 0)
		return -1;

	struct i2c_transfer_s xfer_read;
	struct i2c_msg_s i2c_msg_read[1] = { 0 };

	i2c_msg_read[0].addr = slv;
	i2c_msg_read[0].flags = 0x0;
	i2c_msg_read[0].buffer = writebuf;
	i2c_msg_read[0].length = writelen;

	xfer_read.msgv = i2c_msg_read;
	xfer_read.msgc = 1;

	ret = ioctl(fd, I2CIOC_TRANSFER, &xfer_read);
	if (ret < 0)
		printf("%s: i2c wirte error.\n", __func__);

	close(fd);

	return ret;
}

static void usb2iic_init(void *rpc)
{
	/* try open */
	int fd, i;
	usb2iic_param_t *arg = (usb2iic_param_t *)rpc;
	char dev[64];

	for (i = 0; i < MAX_I2C_NUM; i++) {
		arg->i2c[i].i2c_port = -1;
	}

	for (i = 0; i < 4; i++) {
		sprintf(dev, "/dev/i2c%d", i);
		fd = open(dev, O_RDWR);
		if (fd > 0) {
			arg->i2c[i].i2c_port = i;
			arg->i2c[i].mode = USB2IIC_HARD_MODE;
			close(fd);
		}
	}

	for (i = 0; i < 4; i++) {
		sprintf(dev, "/dev/gpio-i2c%d", i);
		fd = open(dev, O_RDWR);
		if (fd > 0) {
			arg->i2c[i + 4].i2c_port = i + 4;
			arg->i2c[i + 4].mode = USB2IIC_SOFT_MODE;
			close(fd);
		}
	}

	arg->id = USB2IIC_RPC_ID_INIT;
	arg->id_status = USB2IIC_ID_STATUS_DONE;

//	dummp_info(arg);

	usb2iic_data_d2h(arg, sizeof(usb2iic_param_t));
}

static void usb2iic_port_init(void *rpc)
{
	usb2iic_param_t *arg = (usb2iic_param_t *)rpc;

	for (int i = 0; i < 8; i++) {
		if ((arg->i2c[i].i2c_port != -1) && arg->i2c[i].selected != USB2IIC_PORT_NO_SELECT) {
			if (arg->i2c[i].mode == USB2IIC_HARD_MODE)
				sprintf(i2cdev, "/dev/i2c%d", i);
			else
				sprintf(i2cdev, "/dev/gpio-i2c%d", i);
			break;
		}
	}

	printf("%s selected\n", i2cdev);

	apll_set_clk(rpc);

	arg->id = USB2IIC_RPC_PORT_INIT;
	arg->id_status = USB2IIC_ID_STATUS_DONE;
	usb2iic_data_d2h(arg, sizeof(usb2iic_param_t));
}

uint16_t swap_bytes16(uint16_t value)
{
	return (value << 8) | (value >> 8);
}

uint32_t swap_bytes32(uint32_t value)
{
	return ((value & 0x000000FF) << 16) | ((value & 0x0000FF00) << 16) | ((value & 0x00FF0000) >> 16) |
	       ((value & 0xFF000000) >> 16);
}

static void usb2iic_read(void *rpc)
{
	usb2iic_param_t *arg = (usb2iic_param_t *)rpc;
	unsigned char *dbuf = (unsigned char *)arg->data_buf;
	int ret = 0;

	if ((dbuf != NULL) && arg->data_len != 0) {
		if (arg->reg_addr_width == USB2IIC_REG_ADDR_WIDTH_16) {
			arg->reg_addr = swap_bytes16(arg->reg_addr);
		} else if (arg->reg_addr_width == USB2IIC_REG_ADDR_WIDTH_32) {
			arg->reg_addr = swap_bytes32(arg->reg_addr);
		}

		ret = I2C_Read(arg->dev_addr, (char *)&arg->reg_addr, arg->reg_addr_width, (char *)dbuf, arg->data_len);
		if (ret > 0) {
			arg->id = USB2IIC_RPC_ID_READ;
			arg->id_status = USB2IIC_ID_STATUS_DONE;
			arg->crc = frame_CRC16((uint8_t *)dbuf, arg->data_len);
			printf("arg->crc = %d\n", arg->crc);
			usb2iic_data_d2h(arg, sizeof(usb2iic_param_t));
		}
	}
}

static void dummp_info(void *rpc)
{
	usb2iic_param_t *arg = (usb2iic_param_t *)rpc;

	printf("\n");
	printf("\t	arg->id = %d\n", arg->id);
	printf("\t	arg->id_status = %d\n", arg->id_status);
	for (unsigned int i = 0; i < 8; i++) {
		printf("\t	arg->i2c[%d].mode = %d\n", i, arg->i2c[i].mode);
		printf("\t	arg->i2c[%d].i2c_port = %d\n", i, arg->i2c[i].i2c_port);
		printf("\t	arg->i2c[%d].selected = %d\n", i, arg->i2c[i].selected);
	}
	printf("\t	arg->clk = %d\n", arg->clk);
	printf("\t	arg->dev_addr = %x\n", arg->dev_addr);
	printf("\t	arg->reg_addr = %lx\n", arg->reg_addr);
	printf("\t	arg->reg_addr_width = %d\n", arg->reg_addr_width);
	printf("\t	arg->data_len = %ld\n", arg->data_len);
	printf("\t	arg->crc = %d\n", arg->crc);
	printf("\t	arg->apll = %d\n", arg->apll);
	printf("\t	arg->divide_by = %d\n", arg->divide_by);
}

static int usb2iic_write(void *rpc)
{
	uint32_t i = 0;
	usb2iic_param_t *arg = (usb2iic_param_t *)rpc;
	unsigned char *dbuf = (unsigned char *)arg->data_buf;

	uint32_t writelen = arg->data_len + arg->reg_addr_width;
	char *writebuf = malloc(writelen);

	if (writebuf == NULL) {
		printf("%s:%d malloc fail\n", __func__, __LINE__);
		return -1;
	}

	/* MSB switch LSB */
	if (arg->reg_addr_width == USB2IIC_REG_ADDR_WIDTH_16) {
		arg->reg_addr = swap_bytes16(arg->reg_addr);
	} else if (arg->reg_addr_width == USB2IIC_REG_ADDR_WIDTH_32) {
		arg->reg_addr = swap_bytes32(arg->reg_addr);
	}

	for (i; i < arg->reg_addr_width; i++)
		writebuf[i] = (arg->reg_addr >> (i * 8)) & 0xFF;

	memcpy(writebuf + i, dbuf, arg->data_len);

	I2C_Write(arg->dev_addr, writebuf, writelen);

	if (writebuf != NULL) {
		free(writebuf);
		writebuf = NULL;
	}

	arg->id = USB2IIC_RPC_ID_WRITE;
	arg->id_status = USB2IIC_ID_STATUS_DONE;
	usb2iic_data_d2h(arg, sizeof(usb2iic_param_t));

	return 0;
}

static int usb2iic_write_divide(void *rpc)
{
	usb2iic_param_t *arg = (usb2iic_param_t *)rpc;

	for (uint32_t i = 0; i < arg->data_len; i += arg->divide_by)
		I2C_Write(arg->dev_addr, (unsigned char *)(arg->data_buf + i), arg->divide_by);

	arg->id = USB2IIC_RPC_ID_WRITE_DIVIDE;
	arg->id_status = USB2IIC_ID_STATUS_DONE;
	usb2iic_data_d2h(arg, sizeof(usb2iic_param_t));

	return 0;
}

static int usb2iic_data_d2h(void *buf, uint32_t len)
{
	int fd, wr;
	struct pollfd pfd;
	usb2iic_param_t *arg = (usb2iic_param_t *)buf;
	unsigned char *dbuf = (unsigned char *)arg->data_buf;

	fd = open("/dev/winusb", O_RDWR);
	if (fd < 0) {
		printf("Cannot open /dev/winusb\n");
		return -1;
	}

	wr = write(fd, buf, len);
	if (wr < 0) {
		printf(" ==> write error ..\n");
		return -1;
	}

	if (arg->id == USB2IIC_RPC_ID_READ && arg->data_len != 0 && dbuf != NULL) {
		wr = write(fd, dbuf, arg->data_len);
		if (wr < 0) {
			printf(" ==> write error ..\n");
			return -1;
		}
		printf("%s:%d\n", __func__, __LINE__);
		printf("\n");
		printf("data device to host:\n\t");
		for (uint32_t i = 0; i < arg->data_len; i++) {
			printf("%02x ", dbuf[i]);

			if ((i + 1) % 16 == 0)
				printf("\n");

			if ((i + 1) % 8 == 0)
				printf("\t");
		}
		printf("\n");
	}

	close(fd);

	return 0;
}

static int usb2iic_data_h2d(void *buf, uint32_t len)
{
	int fd, index;
	int rd;
	struct pollfd pfd;

	usb2iic_param_t *arg = (usb2iic_param_t *)buf;

	unsigned char *dbuf = (unsigned char *)arg->data_buf;

	if (dbuf != NULL) {
		printf("%s free %p\n", __func__, dbuf);
		free(dbuf);
		dbuf = NULL;
	}

	fd = open("/dev/winusb", O_RDWR);
	if (fd < 0) {
		printf("Cannot open /dev/winusb\n");
		return -1;
	}
	pfd.fd = fd;
	pfd.events = POLLIN | POLLRDNORM;

	printf("\n\n======== wait for receiving data from PC host ============\n");

	if (poll(&pfd, 1, -1) <= 0) {
		printf(" ==> poll abort ...\n");
		close(fd);
		return -1;
	}

	rd = read(fd, buf, len);
	if (rd < 0) {
		printf(" ==> read error ..\n");
		close(fd);
		return -1;
	}

#if 0
	printf("read len: %d\n", rd);
	for (index = 0; index < rd; index++) {
		if (index % 16 == 0)
			printf("%.4xh: ", index);

		printf("%2.2x ", ((unsigned char *)buf)[index]);

		if (index % 16 == 15)
			printf("\n");
	}
#endif

	if (((arg->id == USB2IIC_RPC_ID_WRITE) || (arg->id == USB2IIC_RPC_ID_READ) ||
	     (arg->id == USB2IIC_RPC_ID_WRITE_DIVIDE)) &&
	    arg->data_len != 0) {
		dbuf = malloc(arg->data_len);
		printf("%s:%d malloc %p\n", __func__, __LINE__, dbuf);
		if (dbuf == NULL) {
			printf("%s:%d malloc fail\n",__func__,__LINE__);
			close(fd);
			return -1;
		}
		arg->data_buf = (uint32_t)dbuf;

		if ((arg->id == USB2IIC_RPC_ID_WRITE) || (arg->id == USB2IIC_RPC_ID_WRITE_DIVIDE)) {
			rd = read(fd, dbuf, arg->data_len);
			if (rd < 0) {
				printf(" ==> read error ..\n");
				close(fd);
				return -1;
			}
			/* check crc */
			if (arg->crc != frame_CRC16((uint8_t *)dbuf, arg->data_len)) {
				printf("arg->crc = %d, cal crc = %d\n", arg->crc,
				       frame_CRC16((uint8_t *)dbuf, arg->data_len));
				close(fd);
				return -1;
			}
			printf("\n");
			printf("data host to device:\n\t");
			for (uint32_t i = 0; i < arg->data_len; i++) {
				printf("%02x ", dbuf[i]);

				if ((i + 1) % 16 == 0)
					printf("\n");

				if ((i + 1) % 8 == 0)
					printf("\t");
			}
			printf("\n");
		}
	}

	close(fd);
	return 0;
}

static void apll_set_clk(void *rpc)
{
	usb2iic_param_t *arg = (usb2iic_param_t *)rpc;
	int clk = 14;

	pinmux_configure(PINPAD_L02, 2);
	pinmux_configure(PINPAD_L03, 2);
	pinmux_configure(PINPAD_L04, 2);

	hc_clk_enable(AUDIO_CLK);

	REG32_WRITE((uint32_t)0xb8800094, (*(uint32_t *)0xb8800094) | (0x01 << 16));
	REG32_WRITE((uint32_t)0xb8800470, 0x00110012);
	REG32_WRITE((uint32_t)0xb8800478, 0x00a80006);
	REG32_WRITE((uint32_t)0xb8800148, ((*(uint32_t *)0xb8800148) & 0x007FFFFF) | clk << 23);

	switch (arg->apll) {
	case USB2IIC_APLL_1:
		clk = 336;
		break;
	case USB2IIC_APLL_2:
		clk = 168;
		break;
	case USB2IIC_APLL_3:
		clk = 112;
		break;
	case USB2IIC_APLL_4:
		clk = 84;
		break;
	case USB2IIC_APLL_6:
		clk = 56;
		break;
	case USB2IIC_APLL_8:
		clk = 42;
		break;
	case USB2IIC_APLL_12:
		clk = 28;
		break;
	case USB2IIC_APLL_24:
		clk = 14;
		break;
	default:
		clk = 14;
		break;
	}

	REG32_WRITE((uint32_t)0xb8800148, ((*(uint32_t *)0xb8800148) & 0x007FFFFF) | clk << 23);
	/* No need to ack */
}

static void module_init_winusb(void)
{
	hcusb_set_mode(CONFIG_USB2IIC_PORT_NUM, MUSB_PERIPHERAL);
	hcusb_gadget_winusb_specified_init(get_udc_name(CONFIG_USB2IIC_PORT_NUM));
}

static void usb2iic_rpc_backend(void *pvParameters)
{
	module_init_winusb();

	usb2iic_param_t *arg = malloc(sizeof(usb2iic_param_t));
	memset(arg, 0x00, sizeof(usb2iic_param_t));

	arg->apll = USB2IIC_APLL_24;
	apll_set_clk(arg);

	while(1) {
		usb2iic_data_h2d(arg, sizeof(usb2iic_param_t));

		dummp_info(arg);

		if (arg->id != USB2IIC_RPC_ID_NONE) {
			if (arg->id == USB2IIC_RPC_ID_INIT) {
				usb2iic_init((void *)arg);
			} else if (arg->id == USB2IIC_RPC_PORT_INIT) {
				usb2iic_port_init((void *)arg);
			} else if (arg->id == USB2IIC_RPC_ID_READ) {
				usb2iic_read((void *)arg);
			} else if (arg->id == USB2IIC_RPC_ID_WRITE) {
				usb2iic_write((void *)arg);
			} else if (arg->id == USB2IIC_RPC_ID_APLL) {
				apll_set_clk((void *)arg);
			} else if (arg->id == USB2IIC_RPC_ID_WRITE_DIVIDE) {
				usb2iic_write_divide((void *)arg);
			}
			arg->id = USB2IIC_RPC_ID_NONE;
		}
		usleep(50 * 1000);
	};

	vTaskDelete(NULL);
}

int main(void)
{
	xTaskCreate(app_main, (const char *)"app_main", configTASK_STACK_DEPTH, NULL, portPRI_TASK_NORMAL, NULL);

	vTaskStartScheduler();

	abort();

	return 0;
}

static void app_main(void *pvParameters)
{
	assert(module_init("all") == 0);

	/* Set default time zone is GMT+8 */
	setenv("TZ", CONFIG_APP_TIMEZONE, 1);
	tzset();

	xTaskCreate(usb2iic_rpc_backend, (const char *)"rpc backend", configTASK_STACK_DEPTH * 2, NULL,
		    portPRI_TASK_NORMAL, NULL);

	console_init();
	/* Console loop */
	console_start();

	/* Program should not run to here. */
	for (;;);

	/* Delete current thread. */
	vTaskDelete(NULL);
}
