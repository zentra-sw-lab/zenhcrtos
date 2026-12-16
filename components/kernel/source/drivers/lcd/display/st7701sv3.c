#define LOG_TAG "lcd_st7701sv3"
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
#include <kernel/delay.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include <hcuapi/spidev.h>
#include "../lcd_main.h"

/*
*	TIME: 2024 01 05
*	support: hc d3000 v1.1 demo board
	spi-gpio {
		pinmux-active = <PINPAD_T15 0 PINPAD_T16 0 PINPAD_T17 0 PINPAD_T18 0>;

		gpio-sck = <PINPAD_T18>;
		gpio-mosi = <PINPAD_T17>;
		gpio-miso = <PINPAD_T16>;
		num-chipselects = <1>;
		cs-gpios = <PINPAD_L15>;
		status = "disabled";
		spidev@2 {
			devpath = "/dev/spidev2";
			cs_gpio = <PINPAD_L04>;
			spi-max-frequency = <50000000>;
			status = "disabled";
			mutex-lock = "sf_lock";
		};
	};

	lcd-st7701sv3{
		spi-gpio-cs		= <PINPAD_B08>;
		spi-gpio-sck	= <PINPAD_T18>;
		spi-gpio-mosi	= <PINPAD_T17>;
		// devpath = "/dev/spidev2";
		default-off;
		status = "okay";
	};
	lcd{
		lcd-map-name = "lcd-st7701sv3";
		default-off;
		status = "okay";
	};
*/

typedef struct st7701sv3_dev{
	u32 spi_clk_num;
	u32 spi_clk_vaild_edge;
	u32 spi_cs_num;
	u32 spi_cs_polar;
	u32 spi_mosi_num;
	u32 spi_miso_num;
	u32 spi_is_9bit;
	u32 spi_mode;
	u32 lcd_reset_num;
	u32 lcd_reset_polar;
	u32 lcd_stbyb_num;
	u32 lcd_stbyb_polar;
	u32 cur_type;
	int spi_fd;
	const char *spi_devpath;
}st7701sv3_dev_t;
static st7701sv3_dev_t st7701sv3dev;


static void gpio_spi_set_mosi(unsigned char data)
{
	lcd_gpio_set_output(st7701sv3dev.spi_mosi_num,(bool)data);
}

static void gpio_spi_generate_clk(void)
{
	if(st7701sv3dev.spi_clk_vaild_edge == 1)//1
		lcd_gpio_set_output(st7701sv3dev.spi_clk_num,1);
	else
		lcd_gpio_set_output(st7701sv3dev.spi_clk_num,0);
	usleep(2);
	if(st7701sv3dev.spi_clk_vaild_edge == 1)//1
		lcd_gpio_set_output(st7701sv3dev.spi_clk_num,0);
	else
		lcd_gpio_set_output(st7701sv3dev.spi_clk_num,1);
}

static void gpio_spi_enable_cs(void)//==0
{
	if(st7701sv3dev.spi_cs_polar == 0)
		lcd_gpio_set_output(st7701sv3dev.spi_cs_num,0);
	else
		lcd_gpio_set_output(st7701sv3dev.spi_cs_num,1);
}

static void gpio_spi_disable_cs(void)
{
	if(st7701sv3dev.spi_cs_polar == 0)
		lcd_gpio_set_output(st7701sv3dev.spi_cs_num,1);//cs
	else
		lcd_gpio_set_output(st7701sv3dev.spi_cs_num,0);//cs
}

static void gpio_spi_init_clk(void)
{
	if(st7701sv3dev.spi_clk_vaild_edge == 1)//1 //==1
		lcd_gpio_set_output(st7701sv3dev.spi_clk_num,0);//sck
	else
		lcd_gpio_set_output(st7701sv3dev.spi_clk_num,1);//sck
}

static void lcd_gpio_spi_write(unsigned char bit_9,unsigned char cmd)
{
	int i=0;
	unsigned char cmd_val = 0;
	gpio_spi_disable_cs();//cs
	usleep(10);
	gpio_spi_init_clk();//sck
	gpio_spi_enable_cs();
	usleep(2);
	if(st7701sv3dev.spi_is_9bit == 1)
	{
		gpio_spi_set_mosi(bit_9);//sda dat=0
		usleep(3);
		gpio_spi_generate_clk();
	}
	for(i=8;i>0;i--){
		cmd_val = (cmd>>(i-1))&0x1;
		gpio_spi_set_mosi(cmd_val);
		usleep(2);
		gpio_spi_generate_clk();
	}
	usleep(2);
	gpio_spi_disable_cs();
	gpio_spi_set_mosi(0);
	usleep(10);
}

static int lcd_spi_dev_write(unsigned char bit_9, unsigned char cmd)
{
	int ret = 0;
	uint8_t wdata[2] = { 0 };
	int spi_fd = 0;

	spi_fd = open(st7701sv3dev.spi_devpath, O_RDWR);
	if (spi_fd <= 0) {
		log_e("no found spidev\n");
		return -1;
	}

	wdata[1] = bit_9;
	wdata[0] = cmd;

	struct spi_ioc_transfer xfer[1] = { {
		.tx_buf = (unsigned long)wdata,
		.rx_buf = (unsigned long)NULL,
		.len = 2,
		.delay_usecs = 0,
		.speed_hz = 30000,
		.bits_per_word = 9,
	} };

	ret = ioctl(spi_fd, SPI_IOC_MESSAGE(1), &xfer);

	if (ret < 1) {
		log_e("can't send  spi message\n");
		return -1;
	}

	close(spi_fd);

	return ret;
}

static void lcd_gpio_spi_config_write_16bit(unsigned short cmd)
{
	int i=0;
	unsigned char cmd_val = 0;
	gpio_spi_disable_cs();//cs
	usleep(10);
	gpio_spi_init_clk();//sck
	gpio_spi_enable_cs();
	usleep(2);

	for(i=16;i>0;i--){
		cmd_val = (cmd>>(i-1))&0x1;
		gpio_spi_set_mosi(cmd_val);
		usleep(2);
		gpio_spi_generate_clk();
	}
	usleep(2);
	gpio_spi_disable_cs();
	gpio_spi_set_mosi(0);
	usleep(10);
}

static void lcd_gpio_spi_config_write(unsigned char bit_9,unsigned char cmd)
{
	if(st7701sv3dev.spi_fd > 0)
		lcd_spi_dev_write(bit_9, cmd);
	else
		lcd_gpio_spi_write(bit_9, cmd);
		// lcd_gpio_spi_config_write_16bit(bit_9<<8 | cmd);
}

static void st7701sv3_write_data(unsigned char data)
{
	lcd_gpio_spi_config_write(1,data);
}

static void st7701sv3_spi_sends_data(unsigned char *data,unsigned char len)
{
	int i=len;
	do{
		st7701sv3_write_data(*data++);
	}
	while(i--);
}
static void st7701sv3_write_command(unsigned short cmds)
{
	lcd_gpio_spi_config_write(0,(unsigned char)cmds);
}

static void lcd_reset(void)
{
	if(st7701sv3dev.lcd_reset_num!=PINPAD_INVALID)
	{
		lcd_gpio_set_output(st7701sv3dev.lcd_reset_num,!st7701sv3dev.lcd_reset_polar);
		usleep(500*1000);
		lcd_gpio_set_output(st7701sv3dev.lcd_reset_num,st7701sv3dev.lcd_reset_polar);
		usleep(500*1000);
		lcd_gpio_set_output(st7701sv3dev.lcd_reset_num,!st7701sv3dev.lcd_reset_polar);
		usleep(500*1000);
	}
}

static int st7701sv3_display_init(void)
{
	gpio_spi_disable_cs();
	gpio_configure(st7701sv3dev.spi_clk_num,GPIO_DIR_OUTPUT);//clk
	gpio_configure(st7701sv3dev.spi_cs_num,GPIO_DIR_OUTPUT);//mosi
	gpio_configure(st7701sv3dev.spi_mosi_num,GPIO_DIR_OUTPUT);//cs
	gpio_configure(st7701sv3dev.lcd_reset_num,GPIO_DIR_OUTPUT);//reset
	printf("%s %d\n", __FUNCTION__,__LINE__);

	lcd_reset();
	msleep(120);

	st7701sv3_write_command(0x11);
	msleep(20); //msleep 20ms
	//---------------------------------------Bank0 Setting-------------------------------------------------//
	//------------------------------------Display Control setting----------------------------------------------//
	st7701sv3_write_command(0xFF);
	st7701sv3_write_data(0x77);
	st7701sv3_write_data(0x01);
	st7701sv3_write_data(0x00);
	st7701sv3_write_data(0x00);
	st7701sv3_write_data(0x10);
	st7701sv3_write_command(0xC0);
	st7701sv3_write_data(0xE9);
	st7701sv3_write_data(0x03);
	st7701sv3_write_command(0xC1);
	st7701sv3_write_data(0x11);
	st7701sv3_write_data(0x02);
	st7701sv3_write_command(0xC2);
	st7701sv3_write_data(0x31);
	st7701sv3_write_data(0x08);
	st7701sv3_write_command(0xCC);
	st7701sv3_write_data(0x10);
	//-------------------------------------Gamma Cluster Setting-------------------------------------------//
	st7701sv3_write_command(0xB0);
	st7701sv3_write_data(0x00);
	st7701sv3_write_data(0x06);
	st7701sv3_write_data(0x11);
	st7701sv3_write_data(0x12);
	st7701sv3_write_data(0x18);
	st7701sv3_write_data(0x0A);
	st7701sv3_write_data(0x0A);
	st7701sv3_write_data(0x09);
	st7701sv3_write_data(0x09);
	st7701sv3_write_data(0x1D);
	st7701sv3_write_data(0x09);
	st7701sv3_write_data(0x14);
	st7701sv3_write_data(0x10);
	st7701sv3_write_data(0x0E);
	st7701sv3_write_data(0x11);
	st7701sv3_write_data(0x19);
	st7701sv3_write_command(0xB1);
	st7701sv3_write_data(0x00);
	st7701sv3_write_data(0x06);
	st7701sv3_write_data(0x11);
	st7701sv3_write_data(0x11);
	st7701sv3_write_data(0x15);
	st7701sv3_write_data(0x09);
	st7701sv3_write_data(0x0B);
	st7701sv3_write_data(0x09);
	st7701sv3_write_data(0x09);
	st7701sv3_write_data(0x23);
	st7701sv3_write_data(0x09);
	st7701sv3_write_data(0x17);
	st7701sv3_write_data(0x14);
	st7701sv3_write_data(0x18);
	st7701sv3_write_data(0x1E);
	st7701sv3_write_data(0x19);
	//---------------------------------------End Gamma Setting----------------------------------------------//
	//------------------------------------End Display Control setting----------------------------------------//
	//-----------------------------------------Bank0 Setting End---------------------------------------------//
	//-------------------------------------------Bank1 Setting---------------------------------------------------//
	//-------------------------------- Power Control Registers Initial --------------------------------------//
	st7701sv3_write_command(0xFF);
	st7701sv3_write_data(0x77);
	st7701sv3_write_data(0x01);
	st7701sv3_write_data(0x00);
	st7701sv3_write_data(0x00);
	st7701sv3_write_data(0x11);
	st7701sv3_write_command(0xB0);
	st7701sv3_write_data(0x4D);
	//-------------------------------------------Vcom Setting---------------------------------------------------//
	st7701sv3_write_command(0xB1);
	st7701sv3_write_data(0x3A);
	//-----------------------------------------End Vcom Setting-----------------------------------------------//
	st7701sv3_write_command(0xB2);
	st7701sv3_write_data(0x07);
	st7701sv3_write_command(0xB3);
	st7701sv3_write_data(0x80);
	st7701sv3_write_command(0xB5);
	st7701sv3_write_data(0x47);
	st7701sv3_write_command(0xB7);
	st7701sv3_write_data(0x85);
	st7701sv3_write_command(0xB8);
	st7701sv3_write_data(0x21);
	st7701sv3_write_command(0xB9);
	st7701sv3_write_data(0x10);
	st7701sv3_write_command(0xC1);
	st7701sv3_write_data(0x78);
	st7701sv3_write_command(0xC2);
	st7701sv3_write_data(0x78);
	st7701sv3_write_command(0xD0);
	st7701sv3_write_data(0x88);
	//---------------------------------End Power Control Registers Initial -------------------------------//
	msleep(100);
	//---------------------------------------------GIP Setting----------------------------------------------------//
	st7701sv3_write_command(0xE0);
	st7701sv3_write_data(0x00);
	st7701sv3_write_data(0x00);
	st7701sv3_write_data(0x02);
	st7701sv3_write_command(0xE1);
	st7701sv3_write_data(0x08);
	st7701sv3_write_data(0x00);
	st7701sv3_write_data(0x0A);
	st7701sv3_write_data(0x00);
	st7701sv3_write_data(0x07);
	st7701sv3_write_data(0x00);
	st7701sv3_write_data(0x09);
	st7701sv3_write_data(0x00);
	st7701sv3_write_data(0x00);
	st7701sv3_write_data(0x33);
	st7701sv3_write_data(0x33);
	st7701sv3_write_command(0xE2);
	st7701sv3_write_data(0x00);
	st7701sv3_write_data(0x00);
	st7701sv3_write_data(0x00);
	st7701sv3_write_data(0x00);
	st7701sv3_write_data(0x00);
	st7701sv3_write_data(0x00);
	st7701sv3_write_data(0x00);
	st7701sv3_write_data(0x00);
	st7701sv3_write_data(0x00);
	st7701sv3_write_data(0x00);
	st7701sv3_write_data(0x00);
	st7701sv3_write_data(0x00);
	st7701sv3_write_data(0x00);
	st7701sv3_write_command(0xE3);
	st7701sv3_write_data(0x00);
	st7701sv3_write_data(0x00);
	st7701sv3_write_data(0x33);
	st7701sv3_write_data(0x33);
	st7701sv3_write_command(0xE4);
	st7701sv3_write_data(0x44);
	st7701sv3_write_data(0x44);
	st7701sv3_write_command(0xE5);
	st7701sv3_write_data(0x0E);
	st7701sv3_write_data(0x60);
	st7701sv3_write_data(0xAF);
	st7701sv3_write_data(0xAF);
	st7701sv3_write_data(0x10);
	st7701sv3_write_data(0x60);
	st7701sv3_write_data(0xAF);
	st7701sv3_write_data(0xAF);
	st7701sv3_write_data(0x0A);
	st7701sv3_write_data(0x60);
	st7701sv3_write_data(0xAF);
	st7701sv3_write_data(0xAF);
	st7701sv3_write_data(0x0C);
	st7701sv3_write_data(0x60);
	st7701sv3_write_data(0xAF);
	st7701sv3_write_data(0xAF);
	st7701sv3_write_command(0xE6);
	st7701sv3_write_data(0x00);
	st7701sv3_write_data(0x00);
	st7701sv3_write_data(0x33);
	st7701sv3_write_data(0x33);
	st7701sv3_write_command(0xE7);
	st7701sv3_write_data(0x44);
	st7701sv3_write_data(0x44);
	st7701sv3_write_command(0xE8);
	st7701sv3_write_data(0x0D);
	st7701sv3_write_data(0x60);
	st7701sv3_write_data(0xAF);
	st7701sv3_write_data(0xAF);
	st7701sv3_write_data(0x0F);
	st7701sv3_write_data(0x60);
	st7701sv3_write_data(0xAF);
	st7701sv3_write_data(0xAF);
	st7701sv3_write_data(0x09);
	st7701sv3_write_data(0x60);
	st7701sv3_write_data(0xAF);
	st7701sv3_write_data(0xAF);
	st7701sv3_write_data(0x0B);
	st7701sv3_write_data(0x60);
	st7701sv3_write_data(0xAF);
	st7701sv3_write_data(0xAF);
	st7701sv3_write_command(0xEB);
	st7701sv3_write_data(0x02);
	st7701sv3_write_data(0x01);
	st7701sv3_write_data(0xE4);
	st7701sv3_write_data(0xE4);
	st7701sv3_write_data(0x44);
	st7701sv3_write_data(0x00);
	st7701sv3_write_data(0x40);
	st7701sv3_write_command(0xEC);
	st7701sv3_write_data(0x02);
	st7701sv3_write_data(0x01);
	st7701sv3_write_command(0xED);
	st7701sv3_write_data(0xAB);
	st7701sv3_write_data(0x89);
	st7701sv3_write_data(0x76);
	st7701sv3_write_data(0x54);
	st7701sv3_write_data(0x01);
	st7701sv3_write_data(0xFF);
	st7701sv3_write_data(0xFF);
	st7701sv3_write_data(0xFF);
	st7701sv3_write_data(0xFF);
	st7701sv3_write_data(0xFF);
	st7701sv3_write_data(0xFF);
	st7701sv3_write_data(0x10);
	st7701sv3_write_data(0x45);
	st7701sv3_write_data(0x67);
	st7701sv3_write_data(0x98);
	st7701sv3_write_data(0xBA);

	st7701sv3_write_command(0x3A);
	st7701sv3_write_data(0x77);


	st7701sv3_write_command(0x36);
	st7701sv3_write_data(0x00);
	//--------------------------------------------End GIP Setting-----------------------------------------------//
	//------------------------------ Power Control Registers Initial End-----------------------------------//
	//------------------------------------------Bank1 Setting----------------------------------------------------//
	st7701sv3_write_command(0xFF);
	st7701sv3_write_data(0x77);
	st7701sv3_write_data(0x01);
	st7701sv3_write_data(0x00);
	st7701sv3_write_data(0x00);
	st7701sv3_write_data(0x00);
	st7701sv3_write_command(0x29);

	return 0;
}

static int st7701sv3_rorate(lcd_rotate_type_e dir)
{
	unsigned char data = 0x0+0x10;
	log_d("dir = %d\n",dir);
	switch(dir)
	{
		case LCD_ROTATE_0:
			data = 0x0;
			break;
		case LCD_H_MIRROR:
			data = 0x0;
			break;
		case LCD_ROTATE_180:
			data = 0x10;
			break;
		case LCD_V_MIRROR:
			data = 0x10;
			break;
	}
	st7701sv3_write_command(0x36);	
	st7701sv3_write_data(data);//(data); //v
	return 0;
}

static struct lcd_map_list st7701sv3_map = {
	.map = {
		.lcd_init = st7701sv3_display_init,
		.lcd_rorate = st7701sv3_rorate,
		.name = "lcd-st7701sv3",
	}
};

static int st7701sv3_probe(const char *node)
{
	int np = fdt_node_probe_by_path(node);

	if(np < 0){
		goto error;
	}

	memset(&st7701sv3dev,0,sizeof(struct st7701sv3_dev));

	st7701sv3dev.spi_clk_num = PINPAD_INVALID;//lcddrv->gpio_spi_config.sck;
	st7701sv3dev.spi_clk_vaild_edge=1;
	st7701sv3dev.spi_cs_polar = 0;
	st7701sv3dev.spi_is_9bit = 1;
	st7701sv3dev.spi_cs_num = PINPAD_INVALID;//lcddrv->gpio_spi_config.cs;
	st7701sv3dev.spi_mosi_num = PINPAD_INVALID;//lcddrv->gpio_spi_config.mosi;
	st7701sv3dev.spi_miso_num = PINPAD_INVALID;//lcddrv->gpio_spi_config.miso;
	st7701sv3dev.lcd_stbyb_num = PINPAD_INVALID;//lcddrv->gpio_spi_config.stbyb;
	st7701sv3dev.lcd_stbyb_polar = 0;
	st7701sv3dev.lcd_reset_num = PINPAD_INVALID;


	fdt_get_property_u_32_index(np, "reset", 			0, &st7701sv3dev.lcd_reset_num);
	fdt_get_property_u_32_index(np, "spi-gpio-sck", 	0, &st7701sv3dev.spi_clk_num);
	fdt_get_property_u_32_index(np, "spi-gpio-mosi", 	0, &st7701sv3dev.spi_mosi_num);
	fdt_get_property_u_32_index(np, "spi-gpio-miso", 	0, &st7701sv3dev.spi_miso_num);
	fdt_get_property_u_32_index(np, "spi-gpio-cs", 		0, &st7701sv3dev.spi_cs_num);
	fdt_get_property_u_32_index(np, "spi-gpio-stbyb", 	0, &st7701sv3dev.lcd_stbyb_num);

#if 0
	st7701sv3dev.spi_clk_num=PINPAD_L20;
	st7701sv3dev.spi_clk_vaild_edge=1;
	st7701sv3dev.spi_cs_polar=0;
	st7701sv3dev.spi_is_9bit=1;
	st7701sv3dev.spi_cs_num=PINPAD_L19;
	st7701sv3dev.spi_mosi_num=PINPAD_L21;
	st7701sv3dev.lcd_reset_num=PINPAD_L00;
	st7701sv3dev.lcd_reset_polar=0;
#endif

	st7701sv3dev.spi_fd = -1;
	fdt_get_property_string_index(np, "devpath", 0, &st7701sv3dev.spi_devpath);
	if(st7701sv3dev.spi_devpath != NULL)
	{
		st7701sv3dev.spi_fd = open(st7701sv3dev.spi_devpath, O_RDWR);
		if(st7701sv3dev.spi_fd < 0)
		{
			log_e("st7701sv3dev.spi_fd open error devpath = %s\n", st7701sv3dev.spi_devpath);
			return 0;
		}
		u32 mode = SPI_MODE_0;
		if (ioctl(st7701sv3dev.spi_fd, SPI_IOC_WR_MODE32, &mode) == -1) {
			log_e("can't set spi mode");
			return 0;
		}
		close(st7701sv3dev.spi_fd);
	}

	int default_off = fdt_property_read_bool(np, "default-off");
	if(default_off ==0)
		st7701sv3_display_init();

	log_d("st7701sv3dev.lcd_stbyb_num = %d %d %d %d %d default_off = %d\n",st7701sv3dev.spi_clk_num,st7701sv3dev.spi_mosi_num,st7701sv3dev.spi_cs_num,st7701sv3dev.lcd_stbyb_num,st7701sv3dev.lcd_reset_num,default_off);
	st7701sv3_map.map.default_off_val = default_off;

	lcd_map_register(&st7701sv3_map);
error:
	return 0;
}

static int st7701sv3_init(void)
{
	st7701sv3_probe("/hcrtos/lcd-st7701sv3");
	return 0;
}

module_driver(st7701sv3, st7701sv3_init, NULL, 2)
