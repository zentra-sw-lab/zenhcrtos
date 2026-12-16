#define LOG_TAG "lcd_univdev"
#define ELOG_OUTPUT_LVL ELOG_LVL_ERROR
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <fcntl.h>
#include <getopt.h>
#include <sys/ioctl.h>
#include <kernel/io.h>
#include <kernel/types.h>
#include <kernel/vfs.h>
#include <kernel/lib/console.h>
#include <kernel/elog.h>
#include <kernel/lib/fdt_api.h>
#include <kernel/module.h>
#include <hcuapi/gpio.h>
#include <hcuapi/pinpad.h>
#include <hcuapi/pinmux.h>
#include <hcuapi/glock.h>
#include <kernel/io.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include <hcuapi/spidev.h>
#include "../lcd_main.h"
#include <kernel/delay.h>
#include <hcuapi/i2c-master.h>

/*******************************************************
	TIME: 2023 11 29
	support: This is a universal SPI driver
	spi-gpio {
		gpio-sck = <PINPAD_R08>;
		gpio-mosi = <PINPAD_T01>;
		gpio-miso = <PINPAD_INVALID>;
		num-chipselects = <1>;
		cs-gpios = <PINPAD_R00>;
		status = "okay";

		spidev@2 {
			devpath = "/dev/spidev2";
			reg = <0>;
			spi-max-frequency = <300000>;
			status = "okay";
		};
	};

	lcd-univdev{
		devpath = "/dev/spidev2";
		reset	= <PINPAD_T07>;
		spi-bit = <9>;		//8;9;16;32
		rotate-sequence = [	//direction cmds length data
			00 01 02 36 00
			00 02 02 00 01
			01 01 02 36 00
			01 02 02 10 01
		];

		lcd-init-sequence = [	//cmds length data
			01 02 11 00
			03 01 78
			01 02 29 00
		];

		default-off;
		status = "okay";
	};

	lcd{
		lcd-map-name = "lcd-univdev";
		default-off;
		status = "okay";
	};
********************************************************/

#define SPI_STATUS_WRITE_CMDS 0x01
#define SPI_STATUS_WRITE_DATA 0x02
#define SPI_STATUS_DELAY 0x03
#define SPI_STATUS_SET_POWER 0x04
#define SPI_STATUS_SET_RESET 0x05
#define SPI_STATUS_SET_STBYB 0x06
#define SPI_STATUS_SET_PINPAD0 0x07
#define SPI_STATUS_SET_PINPAD1 0x08
#define SPI_STATUS_SET_OTHER_PINPAD 0x09
#define SPI_STATUS_SET_PINPAD_MODE 0x0A
#define SPI_STATUS_QUIT 0xFF

typedef struct univdev_priv {
	const char *i2c_devpath;
	const char *spi_devpath;
	struct hc_lcd_mode_info info;
	struct hc_lcd_init_sequence *sequence;
	unsigned char *packet;
	struct pinmux_setting *i2csel_state;
	struct pinmux_setting *i2c_state;
	unsigned char *rotate_packet;
	int rotate_count;
	int count;
	int devflag;
	int mode;
} univdev_priv_t;

static univdev_priv_t univdev;

void __attribute__((weak)) hc_sf_spi_lock_async(void)
{
}

void __attribute__((weak)) hc_sf_spi_unlock_async(void)
{
}

static void univdev_glock_lock(void)
{
	hc_sf_spi_lock_async();
}

static void univdev_glock_unlock(void)
{
	hc_sf_spi_unlock_async();
}

static int lcd_spi_dev_write(uint8_t *u8_value, int len)
{
	int ret = 0;
	int fd = -1;

	if (univdev.spi_devpath == NULL)
		return -1;

	fd = open(univdev.spi_devpath, O_RDWR);
	if (fd <= 0) {
		log_e("no found spidev %s \n", univdev.spi_devpath);
		return -1;
	}

	if (ioctl(fd, SPI_IOC_WR_MODE32, &univdev.info.spi.mode) == -1) {
		log_e("can't set spi mode");
		return 0;
	}

	struct spi_ioc_transfer xfer[1] = { {
		.tx_buf = (unsigned long)u8_value,
		.rx_buf = (unsigned long)NULL,
		.len = len,
		.delay_usecs = 0,
		.speed_hz = 30000,
		.bits_per_word = univdev.info.spi.bit,
	} };

	ret = ioctl(fd, SPI_IOC_MESSAGE(1), &xfer);
	if (ret < 1) {
		log_e("can't send  spi message\n");
		return -1;
	}

	close(fd);

	return 0;
}

static int lcd_spi_write_cmds(uint8_t *u8_value, int len)
{
	if (univdev.info.spi.bit == 9 || univdev.info.spi.bit == 16) {
		if (len < 2) {
			log_e("format error\n");
			return -1;
		}
	} else if (univdev.info.spi.bit == 32) {
		if (len < 4) {
			log_e("format error\n");
			return -1;
		}
	}
	return lcd_spi_dev_write(u8_value, len);
}

static int lcd_spi_write_data(uint8_t *u8_value, int len)
{
	if (univdev.info.spi.bit == 9 || univdev.info.spi.bit == 16) {
		if (len < 2) {
			log_e("format error\n");
			return -1;
		}
	} else if (univdev.info.spi.bit == 32) {
		if (len < 4) {
			log_e("format error\n");
			return -1;
		}
	}

	return lcd_spi_dev_write(u8_value, len);
}

static int lcd_i2c_dev_write(uint8_t i2c_id, uint8_t *u8_value, int len)
{
	int ret = 0;
	struct i2c_transfer_s xfer_write;
	struct i2c_msg_s i2c_msg_write;
	int fd = 0;

	if (univdev.i2c_devpath == NULL)
		return -1;

	fd = open(univdev.i2c_devpath, O_RDWR);
	if (fd < 0) {
		log_e("i2c open error %s\n", univdev.i2c_devpath);
		return -1;
	}

	i2c_msg_write.addr = (i2c_id >> 1);
	i2c_msg_write.flags = 0x0;
	i2c_msg_write.buffer = u8_value;
	i2c_msg_write.length = len;

	xfer_write.msgv = &i2c_msg_write;
	xfer_write.msgc = 1;

	ret = ioctl(fd, I2CIOC_TRANSFER, &xfer_write);
	if (ret < 0) {
		log_e("%s:i2c read error.\n", __func__);
	}

	close(fd);

	return ret;
}

static int lcd_i2c_write_data(uint8_t *u8_value, int len)
{
	if (len < 2) {
		log_e("len < 2 %d", len);
		return -1;
	}

	return lcd_i2c_dev_write(u8_value[0], &u8_value[1], len - 1);
}

static int lcd_i2c_write_cmds(uint8_t *u8_value, int len)
{
	if (len < 2) {
		log_e("len < 2 %d", len);
		return -1;
	}

	return lcd_i2c_dev_write(u8_value[0], &u8_value[1], len - 1);
}

static int univdev_write_cmds(uint8_t *u8_value, int len)
{
	int ret = 0;

	if (univdev.devflag == LCD_INIT_SEQUENCE_SPI)
		ret = lcd_spi_write_cmds(u8_value, len);
	else if (univdev.devflag == LCD_INIT_SEQUENCE_I2C)
		ret = lcd_i2c_write_cmds(u8_value, len);

	return ret;
}

static int univdev_wirte_data(uint8_t *u8_value, int len)
{
	int ret = 0;

	if (univdev.devflag == LCD_INIT_SEQUENCE_SPI)
		ret = lcd_spi_write_data(u8_value, len);
	else if (univdev.devflag == LCD_INIT_SEQUENCE_I2C)
		ret = lcd_i2c_write_data(u8_value, len);

	return ret;
}

static int univdev_burstwrite_data(u32 *data, u32 len)
{
	uint8_t *wdata = NULL;
	int bit = 1;
	u32 i = 0, j = 0;

	if (univdev.devflag == LCD_INIT_SEQUENCE_SPI) {
		bit = (univdev.info.spi.bit / 8) + ((univdev.info.spi.bit / 8 == 0) ? 1 : 0);
		wdata = (uint8_t *)malloc(bit * len);
	} else if (univdev.devflag == LCD_INIT_SEQUENCE_I2C) {
		wdata = (uint8_t *)malloc(len);
	}

	if (wdata == NULL)
		return -1;

	memset(wdata, 0, bit * len);

	if (univdev.devflag == LCD_INIT_SEQUENCE_SPI) {
		while (i < len) {
			data[i] |= univdev.info.spi.ordata;
			wdata[j] = (uint8_t)data[i];
			if (bit == 2) {
				wdata[j + 1] = (uint8_t)(data[i] >> 8);
			} else if (bit == 4) {
				wdata[j + 1] = (uint8_t)(data[i] >> 8);
				wdata[j + 2] = (uint8_t)(data[i] >> 16);
				wdata[j + 3] = (uint8_t)(data[i] >> 24);
			}
			i++;
			j = i * bit;
		}
	} else if (univdev.devflag == LCD_INIT_SEQUENCE_I2C) {
		while (i < len) {
			data[i] |= univdev.info.i2c.ordata;
			wdata[j] = (uint8_t)data[i];
		}
		i++;
		j = i * bit;
	}

	univdev_wirte_data(wdata, bit * len);

	free(wdata);
	return 0;
}

static int univdev_burstwrite_cmds(u32 *cmds, u32 len)
{
	uint8_t *wdata = NULL;
	int bit = 1;
	u32 i = 0, j = 0;

	if (univdev.devflag == LCD_INIT_SEQUENCE_SPI) {
		bit = (univdev.info.spi.bit / 8) + ((univdev.info.spi.bit / 8 == 0) ? 1 : 0);
		wdata = (uint8_t *)malloc(bit * len);
	} else if (univdev.devflag == LCD_INIT_SEQUENCE_I2C) {
		wdata = (uint8_t *)malloc(len);
	}

	if (wdata == NULL)
		return -1;

	memset(wdata, 0, bit * len);

	if (univdev.devflag == LCD_INIT_SEQUENCE_SPI) {
		while (i < len) {
			cmds[i] |= univdev.info.spi.orcmds;
			wdata[j] = (uint8_t)cmds[i];
			if (bit == 2) {
				wdata[j + 1] = (uint8_t)(cmds[i] >> 8);
			} else if (bit == 4) {
				wdata[j + 1] = (uint8_t)(cmds[i] >> 8);
				wdata[j + 2] = (uint8_t)(cmds[i] >> 16);
				wdata[j + 3] = (uint8_t)(cmds[i] >> 24);
			}
			i++;
			j = i * bit;
		}
	} else if (univdev.devflag == LCD_INIT_SEQUENCE_I2C) {
		while (i < len) {
			cmds[i] |= univdev.info.i2c.orcmds;
			wdata[j] = (uint8_t)cmds[i];
		}
		i++;
		j = i * bit;
	}

	univdev_write_cmds(wdata, bit * len);

	free(wdata);
	return 0;
}

static int univdev_lcd_set_power(u32 val)
{
	lcd_gpio_set_output(univdev.info.pinpad.power, val);
}

static int univdev_lcd_set_reset(u32 val)
{
	lcd_gpio_set_output(univdev.info.pinpad.reset, val);
}

static int univdev_lcd_set_stbyb(u32 val)
{
	lcd_gpio_set_output(univdev.info.pinpad.stbyb, val);
}

static int univdev_lcd_set_pinpad0(u32 val)
{
	lcd_gpio_set_output(univdev.info.pinpad.pinpad0, val);
}

static int univdev_lcd_set_pinpad1(u32 val)
{
	lcd_gpio_set_output(univdev.info.pinpad.pinpad0, val);
}

static int univdev_set_mode_info(struct hc_lcd_mode_info *info)
{
	if (info == NULL)
		return -1;

	if (univdev.mode & LCD_INIT_SEQUENCE_I2C) {
		univdev.info.i2c = info->i2c;
	}

	if (univdev.mode & LCD_INIT_SEQUENCE_SPI) {
		univdev.info.spi = info->spi;
	}

	univdev.info.pinpad = info->pinpad;

	return 0;
}

struct hc_lcd_mode_info *univdev_get_mode_info(void)
{
	univdev.info.mode = univdev.mode;
	return &univdev.info;
}

static int univdev_set_init_sequence(struct hc_lcd_init_sequence *sequence)
{
	if (sequence == NULL)
		return 0;

	if (univdev.sequence == NULL) {
		univdev.sequence = malloc(sizeof(struct hc_lcd_init_sequence));
		if (univdev.sequence == NULL)
			return -1;
	}

	memcpy(univdev.sequence, sequence, sizeof(struct hc_lcd_init_sequence));
	univdev.packet = univdev.sequence->packet;
	univdev.count = univdev.sequence->count;
	univdev.devflag = univdev.sequence->flag;

	return 0;
}

static int univdev_display_init_locked(void)
{
	int i = 0, j = 0, ret = 0;
	unsigned int temp = 0;
	int count = 0, packet_count = 0;
	unsigned char *packet;

	if (univdev.i2c_state) {
		pinmux_select_setting(univdev.i2c_state);
		for (i = 0; i < univdev.i2c_state->num_pins; i++) {
			gpio_configure(univdev.i2c_state->settings[i].pin, GPIO_DIR_OUTPUT);
			gpio_set_output(univdev.i2c_state->settings[i].pin, 1);
		}
	}

	pinmux_select_setting(univdev.i2csel_state);
	if (univdev.i2csel_state) {
		gpio_configure(univdev.i2csel_state->settings[0].pin, GPIO_DIR_OUTPUT);
		gpio_set_output(univdev.i2csel_state->settings[0].pin, 1);
	}

	gpio_configure(univdev.info.pinpad.reset, GPIO_DIR_OUTPUT); //reset
	gpio_configure(univdev.info.pinpad.stbyb, GPIO_DIR_OUTPUT); //stbyb
	gpio_configure(univdev.info.pinpad.power, GPIO_DIR_OUTPUT); //power
	gpio_configure(univdev.info.pinpad.pinpad0, GPIO_DIR_OUTPUT); //pinpad0
	gpio_configure(univdev.info.pinpad.pinpad1, GPIO_DIR_OUTPUT); //pinpad1

	packet = univdev.packet;
	packet_count = univdev.count;

	if (packet != NULL && packet_count) {
		printf("%s %d spi init %d\n", __func__, __LINE__, packet_count);
		i = 0;
		while (i < packet_count) {
			temp = packet[i];
			log_d("tmp 0x%02x\r\n", temp);
			count = packet[i + 1];
			j = i + 2;
			i += count + 2;
			switch (temp) {
			case SPI_STATUS_WRITE_CMDS:
				ret = univdev_write_cmds(&packet[j], count);
				break;
			case SPI_STATUS_WRITE_DATA:
				ret = univdev_wirte_data(&packet[j], count);
				break;
			case SPI_STATUS_DELAY:
				temp = packet[j];
				switch (count) {
				case 4:
					temp |= (unsigned int)(packet[j + 1]
							       << 8);
					temp |= (unsigned int)(packet[j + 2]
							       << 16);
					temp |= (unsigned int)(packet[j + 3]
							       << 24);
					break;
				case 3:
					temp |= (unsigned int)(packet[j + 1]
							       << 8);
					temp |= (unsigned int)(packet[j + 2]
							       << 16);
					break;
				case 2:
					temp |= (unsigned int)(packet[j + 1]
							       << 8);
					break;
				default:
					break;
				}
				msleep(temp);
				break;
			case SPI_STATUS_SET_POWER:
				univdev_lcd_set_power(packet[j]);
				break;
			case SPI_STATUS_SET_RESET:
				univdev_lcd_set_reset(packet[j]);
				break;
			case SPI_STATUS_SET_STBYB:
				univdev_lcd_set_stbyb(packet[j]);
				break;
			case SPI_STATUS_SET_PINPAD0:
				univdev_lcd_set_pinpad0(packet[j]);
				break;
			case SPI_STATUS_SET_PINPAD1:
				univdev_lcd_set_pinpad1(packet[j]);
				break;
			case SPI_STATUS_SET_OTHER_PINPAD:
				if (count % 3) {
					ret = 1;
					log_e("set other pinpad error\n");
					continue;
				}
				for (int z = 0; z < count; z += 3) {
					temp = packet[j + z];
					gpio_configure(temp, packet[j + 1 + z]);
					if (packet[j + 1] == GPIO_DIR_OUTPUT)
						lcd_gpio_set_output(temp, packet[j + 2 + z]);
				}
				break;
			case SPI_STATUS_SET_PINPAD_MODE:
				if (count % 2) {
					ret = 1;
					log_e("set pinpad mode error\n");
					continue;
				}
				for (int z = 0; z < count; z += 2)
					pinmux_configure(packet[j + z], packet[j + 1 + z]);
				break;
			case SPI_STATUS_QUIT:
				return 0;
			default:
				log_e("error type %d\n", temp);
				return 0;
				break;
			}

			if (ret != 0) {
				log_e("error ret != 0, %d\n", i);
			}
		}
	}

	if (univdev.i2csel_state) {
		gpio_set_output(univdev.i2csel_state->settings[0].pin, 0);
	}
}

static int univdev_display_init(void)
{
	univdev_glock_lock();
	univdev_display_init_locked();
	univdev_glock_unlock();
}

static int univdev_rotate_locked(lcd_rotate_type_e direct)
{
	int i = 0, j = 0, ret = 0;
	unsigned int temp = 0;
	unsigned char direct_val = 0;
	int count = 0, packet_count = 0;
	unsigned char *packet;

	packet = univdev.rotate_packet;
	packet_count = univdev.rotate_count;

	if(packet == NULL)
		return -1;

	if (univdev.i2c_state) {
		pinmux_select_setting(univdev.i2c_state);
		for (i = 0; i < univdev.i2c_state->num_pins; i++) {
			gpio_configure(univdev.i2c_state->settings[i].pin, GPIO_DIR_OUTPUT);
			gpio_set_output(univdev.i2c_state->settings[i].pin, 1);
		}
	}

	pinmux_select_setting(univdev.i2csel_state);
	if (univdev.i2csel_state) {
		gpio_configure(univdev.i2csel_state->settings[0].pin, GPIO_DIR_OUTPUT);
		gpio_set_output(univdev.i2csel_state->settings[0].pin, 1);
	}

	if (packet != NULL && packet_count) {
		printf("%s %d rotate_count %d direct :%d\n", __func__, __LINE__, packet_count, direct);
		i = 0;
		while (i < packet_count) {
			direct_val = packet[i];
			temp = packet[i + 1];
			log_d("tmp 0x%02x\r\n", temp);
			count = packet[i + 2];
			j = i + 3;
			i += count + 3;
			if (direct_val == direct) {
				switch (temp) {
				case SPI_STATUS_WRITE_CMDS:
					ret = univdev_write_cmds(&packet[j], count);
					break;
				case SPI_STATUS_WRITE_DATA:
					ret = univdev_wirte_data(&packet[j], count);
					break;
				case SPI_STATUS_SET_PINPAD0:
					univdev_lcd_set_pinpad0(packet[j]);
					break;
				case SPI_STATUS_SET_PINPAD1:
					univdev_lcd_set_pinpad1(packet[j]);
					break;
				default:
					log_e("error type %d\n", temp);
					return 0;
					break;
				}
			}

			if (ret != 0) {
				log_e("error ret != 0, %d\n", i);
			}
		}
	}

	if (univdev.i2csel_state) {
		gpio_set_output(univdev.i2csel_state->settings[0].pin, 0);
	}
	return 0;
}

int univdev_lcd_rorate(lcd_rotate_type_e direct)
{
	univdev_glock_lock();
	univdev_rotate_locked(direct);
	univdev_glock_unlock();
}

static struct lcd_map_list univdev_map = {
	.map = {
		.lcd_init = univdev_display_init,
		.lcd_power_onoff = univdev_lcd_set_power,
		.lcd_write_cmds = univdev_burstwrite_cmds,
		.lcd_write_data = univdev_burstwrite_data,
		.lcd_set_mode_info = univdev_set_mode_info,
		.lcd_get_mode_info = univdev_get_mode_info,
		.lcd_set_init_sequence = univdev_set_init_sequence,
		.lcd_rorate = univdev_lcd_rorate,
		.name = "lcd-univdev",
	}
};

static int univdev_probe(const char *node)
{
	int np = fdt_node_probe_by_path(node);
	int fd = -1;
	int default_off = 0;

	if (np < 0) {
		goto error;
	}

	memset(&univdev, 0, sizeof(struct univdev_priv));

	univdev.info.spi.mode = SPI_MODE_0;
	univdev.info.spi.bit = 8;
	univdev.info.spi.orcmds = 0;
	univdev.info.spi.ordata = 0;
	univdev.info.pinpad.stbyb = PINPAD_INVALID;
	univdev.info.pinpad.reset = PINPAD_INVALID;
	univdev.info.pinpad.power = PINPAD_INVALID;
	univdev.info.pinpad.pinpad0 = PINPAD_INVALID;
	univdev.info.pinpad.pinpad1 = PINPAD_INVALID;

	univdev.mode = LCD_INIT_SEQUENCE_DEFAULT;
	univdev.devflag = LCD_INIT_SEQUENCE_DEFAULT;
	fdt_get_property_u_32_index(np, "stbyb", 0, &univdev.info.pinpad.stbyb);
	fdt_get_property_u_32_index(np, "power", 0, &univdev.info.pinpad.power);
	fdt_get_property_u_32_index(np, "reset", 0, &univdev.info.pinpad.reset);
	fdt_get_property_u_32_index(np, "pinpad0", 0, &univdev.info.pinpad.pinpad0);
	fdt_get_property_u_32_index(np, "pinpad1", 0, &univdev.info.pinpad.pinpad1);

	univdev.packet = (u8 *)fdt_get_property_data_by_name(np, "lcd-init-sequence", &univdev.count);
	if (univdev.packet == NULL) {
		univdev.packet = NULL;
		univdev.count = 0;
	}

	univdev.rotate_packet = (u8 *)fdt_get_property_data_by_name(np, "rotate-sequence", &univdev.rotate_count);
	if (univdev.rotate_packet == NULL) {
		univdev.rotate_count = 0;
	}
geti2cinfo:
	fdt_get_property_string_index(np, "i2c-devpath", 0, &univdev.i2c_devpath);
	if (univdev.i2c_devpath != NULL) {
		fd = open(univdev.i2c_devpath, O_RDWR);
		if (fd < 0) {
			log_e("fd open error devpath = %s\n",
			      univdev.i2c_devpath);
			goto getspiinfo;
		}
		close(fd);
	} else {
		printf("%s %d not i2c_devpath\n", __func__, __LINE__);
		goto getspiinfo;
	}
	univdev.mode |= LCD_INIT_SEQUENCE_I2C;
	univdev.devflag = LCD_INIT_SEQUENCE_I2C;
	fdt_get_property_u_32_index(np, "i2c-addr", 0, &univdev.info.i2c.addr);
	fdt_get_property_u_32_index(np, "i2c-orcmds", 0, &univdev.info.i2c.orcmds);
	fdt_get_property_u_32_index(np, "i2c-ordata", 0, &univdev.info.i2c.ordata);
	univdev.i2c_state = fdt_get_property_pinmux(np, "i2c");
	univdev.i2csel_state = fdt_get_property_pinmux(np, "i2csel");

getspiinfo:
	fdt_get_property_string_index(np, "spi-devpath", 0,
				      &univdev.spi_devpath);
	if (univdev.spi_devpath != NULL) {
		fd = open(univdev.spi_devpath, O_RDWR);
		if (fd < 0) {
			log_e("fd open error devpath = %s\n",
			      univdev.spi_devpath);
			goto toregister;
		}
		close(fd);
	} else {
		printf("%s %d not spi_devpath\n", __func__, __LINE__);
		goto toregister;
	}
	univdev.devflag = LCD_INIT_SEQUENCE_SPI;
	univdev.mode |= LCD_INIT_SEQUENCE_SPI;
	fdt_get_property_u_32_index(np, "spi-bit", 0, &univdev.info.spi.bit);
	fdt_get_property_u_32_index(np, "spi-mode", 0, &univdev.info.spi.mode);
	fdt_get_property_u_32_index(np, "spi-orcmds", 0, &univdev.info.spi.orcmds);
	fdt_get_property_u_32_index(np, "spi-ordata", 0, &univdev.info.spi.ordata);

	log_d("univdev.info.spi = %d %d \n", univdev.info.spi.bit, univdev.info.spi.mode);

toregister:
	default_off = fdt_property_read_bool(np, "default-off");
	if (default_off == 0)
		univdev_display_init();

	univdev_map.map.default_off_val = default_off;
	lcd_map_register(&univdev_map);
error:
	return 0;
}

static int univdev_init(void)
{
	univdev_probe("/hcrtos/lcd-univdev");
	return 0;
}

module_driver(univdev, univdev_init, NULL, 2)
