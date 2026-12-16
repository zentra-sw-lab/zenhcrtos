#define LOG_TAG "lcd_st7701sv2"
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
#include <kernel/io.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include <hcuapi/spidev.h>
#include "../lcd_main.h"
/*
*	TIME: 2022 11 12
*	support: C3000 V1.1 demo board
*	PINPAD_T18 clk
*	PINPAD_T17 mosi
*	PINPAD_B08 cs

	lcd-st7701sv2{
		spi-gpio-cs		= <PINPAD_B08>;
		spi-gpio-sck	= <PINPAD_T18>;
		spi-gpio-mosi	= <PINPAD_T17>;
		default-off;
		status = "okay";
	};

	lcd{
		lcd-map-name = "lcd-st7701sv2";
		default-off;
		status = "okay";
	};

	or

	spi-gpio {
		pinmux-active = <PINPAD_T15 0 PINPAD_T16 0 PINPAD_T17 0 PINPAD_T18 0>;

		gpio-sck = <PINPAD_T18>;
		gpio-mosi = <PINPAD_T17>;
		gpio-miso = <PINPAD_T16>;
		num-chipselects = <1>;
		cs-gpios = <PINPAD_L15>;
		status = "okay";
		spidev@2 {
			devpath = "/dev/spidev2";
			cs_gpio = <PINPAD_B08>;
			spi-max-frequency = <50000000>;
			status = "okay";
			mutex-lock = "sf_lock";
		};
	};

	lcd-st7701sv2{
		// device_type = "hichip,hcrtos-setup-setbit";
		// reg_bit = <0xb8800094 17 1>;
		// spi-gpio-cs		= <PINPAD_B08>;
		// spi-gpio-sck	= <PINPAD_T18>;
		// spi-gpio-mosi	= <PINPAD_T17>;
		spi-devpath = "/dev/spidev2";
		default-off;
		status = "okay";
	};

	lcd{
		lcd-map-name = "lcd-st7701sv2";
		default-off;
		status = "okay";
	};
*/

#define	W_CMD_H		(0x20)
#define	W_CMD_L		(0X00)
#define W_DATA_CMD	(0x40)
#define R_DATA_CMD	(0xc0)
#define SET_DWORD(i, d)			(*(volatile unsigned long *)(i)) = (d)
#define GET_DWORD(i)			(*(volatile unsigned long *)(i))
static void st7701sv2_write_command(unsigned short data);
static void st7701sv2_write_data(unsigned char data);
static int st7701sv2_display_init(void);
static void lcd_reset(void);

typedef struct st7701sv2_dev{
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
	const char *spi_devpath;
}st7701sv2_dev_t;

static st7701sv2_dev_t st7701sv2dev;

static int st7701sv2_display_init(void)
{
	gpio_configure(st7701sv2dev.spi_clk_num,GPIO_DIR_OUTPUT);//clk
	gpio_configure(st7701sv2dev.spi_mosi_num,GPIO_DIR_OUTPUT);//mosi
	gpio_configure(st7701sv2dev.spi_cs_num,GPIO_DIR_OUTPUT);//cs
	gpio_configure(st7701sv2dev.lcd_stbyb_num,GPIO_DIR_OUTPUT);//STBYB
	gpio_configure(st7701sv2dev.spi_miso_num,GPIO_DIR_OUTPUT);//miso
	printf("lcd init %s %d\n", __func__, __LINE__);
	//LV2 Page 1 enable
		//st7701sv2-CPT40-TRADE
	st7701sv2_write_command(0x1100);
	st7701sv2_write_data(0x00);
	usleep(50);

	st7701sv2_write_command(0xFF00);st7701sv2_write_data(0x77);
	st7701sv2_write_command(0xFF01);st7701sv2_write_data(0x01);
	st7701sv2_write_command(0xFF02);st7701sv2_write_data(0X00);
	st7701sv2_write_command(0xFF03);st7701sv2_write_data(0X00);
	st7701sv2_write_command(0xFF04);st7701sv2_write_data(0x10);

	st7701sv2_write_command(0xC000);st7701sv2_write_data(0xE9);
	st7701sv2_write_command(0xC001);st7701sv2_write_data(0x03);

	st7701sv2_write_command(0xC100);st7701sv2_write_data(0x0C);
	st7701sv2_write_command(0xC101);st7701sv2_write_data(0x02);

	st7701sv2_write_command(0xC200);st7701sv2_write_data(0x10);
	st7701sv2_write_command(0xC201);st7701sv2_write_data(0x06);

	st7701sv2_write_command(0xCC00);st7701sv2_write_data(0x38);

	st7701sv2_write_command(0xB000);st7701sv2_write_data(0X40);
	st7701sv2_write_command(0xB001);st7701sv2_write_data(0x0B);
	st7701sv2_write_command(0xB002);st7701sv2_write_data(0x58);
	st7701sv2_write_command(0xB003);st7701sv2_write_data(0x0C);
	st7701sv2_write_command(0xB004);st7701sv2_write_data(0x11);
	st7701sv2_write_command(0xB005);st7701sv2_write_data(0x06);
	st7701sv2_write_command(0xB006);st7701sv2_write_data(0x0B);
	st7701sv2_write_command(0xB007);st7701sv2_write_data(0x08);
	st7701sv2_write_command(0xB008);st7701sv2_write_data(0x09);
	st7701sv2_write_command(0xB009);st7701sv2_write_data(0x26);
	st7701sv2_write_command(0xB00A);st7701sv2_write_data(0x06);
	st7701sv2_write_command(0xB00B);st7701sv2_write_data(0x15);
	st7701sv2_write_command(0xB00C);st7701sv2_write_data(0x18);
	st7701sv2_write_command(0xB00D);st7701sv2_write_data(0x6A);
	st7701sv2_write_command(0xB00E);st7701sv2_write_data(0x6E);
	st7701sv2_write_command(0xB00F);st7701sv2_write_data(0x4F);


	st7701sv2_write_command(0xB100);st7701sv2_write_data(0X40);
	st7701sv2_write_command(0xB101);st7701sv2_write_data(0x11);
	st7701sv2_write_command(0xB102);st7701sv2_write_data(0x57);
	st7701sv2_write_command(0xB103);st7701sv2_write_data(0x0D);
	st7701sv2_write_command(0xB104);st7701sv2_write_data(0x11);
	st7701sv2_write_command(0xB105);st7701sv2_write_data(0x07);
	st7701sv2_write_command(0xB106);st7701sv2_write_data(0x0B);
	st7701sv2_write_command(0xB107);st7701sv2_write_data(0x09);
	st7701sv2_write_command(0xB108);st7701sv2_write_data(0x08);
	st7701sv2_write_command(0xB109);st7701sv2_write_data(0x26);
	st7701sv2_write_command(0xB10A);st7701sv2_write_data(0x05);
	st7701sv2_write_command(0xB10B);st7701sv2_write_data(0xD3);
	st7701sv2_write_command(0xB10C);st7701sv2_write_data(0x0D);
	st7701sv2_write_command(0xB10D);st7701sv2_write_data(0x6B);
	st7701sv2_write_command(0xB10E);st7701sv2_write_data(0x6E);
	st7701sv2_write_command(0xB10F);st7701sv2_write_data(0x4F);

	//
	st7701sv2_write_command(0xFF00);st7701sv2_write_data(0x77);
	st7701sv2_write_command(0xFF01);st7701sv2_write_data(0x01);
	st7701sv2_write_command(0xFF02);st7701sv2_write_data(0X00);
	st7701sv2_write_command(0xFF03);st7701sv2_write_data(0X00);
	st7701sv2_write_command(0xFF04);st7701sv2_write_data(0x11);

	st7701sv2_write_command(0xB000);st7701sv2_write_data(0x56);
	st7701sv2_write_command(0xB100);st7701sv2_write_data(0x3A);
	st7701sv2_write_command(0xB200);st7701sv2_write_data(0x87);
	st7701sv2_write_command(0xB300);st7701sv2_write_data(0x80);
	st7701sv2_write_command(0xB500);st7701sv2_write_data(0x4D);
	st7701sv2_write_command(0xB700);st7701sv2_write_data(0x85);
	st7701sv2_write_command(0xB800);st7701sv2_write_data(0x10);
	st7701sv2_write_command(0xB900);st7701sv2_write_data(0x10);
	st7701sv2_write_command(0xBC00);st7701sv2_write_data(0x03);


	st7701sv2_write_command(0xC000);st7701sv2_write_data(0x89);
	st7701sv2_write_command(0xC100);st7701sv2_write_data(0x78);
	st7701sv2_write_command(0xC200);st7701sv2_write_data(0x78);
	st7701sv2_write_command(0xD000);st7701sv2_write_data(0x88);

	st7701sv2_write_command(0xE000);st7701sv2_write_data(0X00);
	st7701sv2_write_command(0xE001);st7701sv2_write_data(0X00);
	st7701sv2_write_command(0xE002);st7701sv2_write_data(0x02);

	st7701sv2_write_command(0xE100);st7701sv2_write_data(0x04);
	st7701sv2_write_command(0xE101);st7701sv2_write_data(0X00);
	st7701sv2_write_command(0xE102);st7701sv2_write_data(0X00);
	st7701sv2_write_command(0xE103);st7701sv2_write_data(0X00);
	st7701sv2_write_command(0xE104);st7701sv2_write_data(0x05);
	st7701sv2_write_command(0xE105);st7701sv2_write_data(0X00);
	st7701sv2_write_command(0xE106);st7701sv2_write_data(0X00);
	st7701sv2_write_command(0xE107);st7701sv2_write_data(0X00);
	st7701sv2_write_command(0xE108);st7701sv2_write_data(0X00);
	st7701sv2_write_command(0xE109);st7701sv2_write_data(0x20);
	st7701sv2_write_command(0xE10A);st7701sv2_write_data(0x20);

	st7701sv2_write_command(0xE200);st7701sv2_write_data(0x00);
	st7701sv2_write_command(0xE201);st7701sv2_write_data(0x00);
	st7701sv2_write_command(0xE202);st7701sv2_write_data(0x00);
	st7701sv2_write_command(0xE203);st7701sv2_write_data(0x00);
	st7701sv2_write_command(0xE204);st7701sv2_write_data(0x00);
	st7701sv2_write_command(0xE205);st7701sv2_write_data(0X00);
	st7701sv2_write_command(0xE206);st7701sv2_write_data(0x00);
	st7701sv2_write_command(0xE207);st7701sv2_write_data(0X00);
	st7701sv2_write_command(0xE208);st7701sv2_write_data(0x00);
	st7701sv2_write_command(0xE209);st7701sv2_write_data(0X00);
	st7701sv2_write_command(0xE20A);st7701sv2_write_data(0x00);
	st7701sv2_write_command(0xE20B);st7701sv2_write_data(0X00);
	st7701sv2_write_command(0xE20C);st7701sv2_write_data(0X00);

	st7701sv2_write_command(0xE300);st7701sv2_write_data(0X00);
	st7701sv2_write_command(0xE301);st7701sv2_write_data(0X00);
	st7701sv2_write_command(0xE302);st7701sv2_write_data(0x33);
	st7701sv2_write_command(0xE303);st7701sv2_write_data(0x00);

	st7701sv2_write_command(0xE400);st7701sv2_write_data(0x22);
	st7701sv2_write_command(0xE401);st7701sv2_write_data(0x00);

	st7701sv2_write_command(0xE500);st7701sv2_write_data(0x04);
	st7701sv2_write_command(0xE501);st7701sv2_write_data(0x5C);
	st7701sv2_write_command(0xE502);st7701sv2_write_data(0xA0);
	st7701sv2_write_command(0xE503);st7701sv2_write_data(0xA0);
	st7701sv2_write_command(0xE504);st7701sv2_write_data(0x06);
	st7701sv2_write_command(0xE505);st7701sv2_write_data(0x5C);
	st7701sv2_write_command(0xE506);st7701sv2_write_data(0xA0);
	st7701sv2_write_command(0xE507);st7701sv2_write_data(0xA0);
	st7701sv2_write_command(0xE508);st7701sv2_write_data(0x00);
	st7701sv2_write_command(0xE509);st7701sv2_write_data(0x00);
	st7701sv2_write_command(0xE50A);st7701sv2_write_data(0x00);
	st7701sv2_write_command(0xE50B);st7701sv2_write_data(0x00);
	st7701sv2_write_command(0xE50C);st7701sv2_write_data(0x00);
	st7701sv2_write_command(0xE50D);st7701sv2_write_data(0x00);
	st7701sv2_write_command(0xE50E);st7701sv2_write_data(0x00);
	st7701sv2_write_command(0xE50F);st7701sv2_write_data(0x00);

	st7701sv2_write_command(0xE600);st7701sv2_write_data(0X00);
	st7701sv2_write_command(0xE601);st7701sv2_write_data(0X00);
	st7701sv2_write_command(0xE602);st7701sv2_write_data(0x33);
	st7701sv2_write_command(0xE603);st7701sv2_write_data(0x00);

	st7701sv2_write_command(0xE700);st7701sv2_write_data(0x22);
	st7701sv2_write_command(0xE701);st7701sv2_write_data(0x00);

	st7701sv2_write_command(0xE800);st7701sv2_write_data(0x05);
	st7701sv2_write_command(0xE801);st7701sv2_write_data(0x5C);
	st7701sv2_write_command(0xE802);st7701sv2_write_data(0xA0);
	st7701sv2_write_command(0xE803);st7701sv2_write_data(0xA0);
	st7701sv2_write_command(0xE804);st7701sv2_write_data(0x07);
	st7701sv2_write_command(0xE805);st7701sv2_write_data(0x5C);
	st7701sv2_write_command(0xE806);st7701sv2_write_data(0xA0);
	st7701sv2_write_command(0xE807);st7701sv2_write_data(0xA0);
	st7701sv2_write_command(0xE808);st7701sv2_write_data(0x00);
	st7701sv2_write_command(0xE809);st7701sv2_write_data(0x00);
	st7701sv2_write_command(0xE80A);st7701sv2_write_data(0x00);
	st7701sv2_write_command(0xE80B);st7701sv2_write_data(0x00);
	st7701sv2_write_command(0xE80C);st7701sv2_write_data(0x00);
	st7701sv2_write_command(0xE80D);st7701sv2_write_data(0x00);
	st7701sv2_write_command(0xE80E);st7701sv2_write_data(0x00);
	st7701sv2_write_command(0xE80F);st7701sv2_write_data(0x00);

	st7701sv2_write_command(0xEB00);st7701sv2_write_data(0x02);
	st7701sv2_write_command(0xEB01);st7701sv2_write_data(0X00);
	st7701sv2_write_command(0xEB02);st7701sv2_write_data(0x40);
	st7701sv2_write_command(0xEB03);st7701sv2_write_data(0x40);
	st7701sv2_write_command(0xEB04);st7701sv2_write_data(0x00);
	st7701sv2_write_command(0xEB05);st7701sv2_write_data(0x00);
	st7701sv2_write_command(0xEB06);st7701sv2_write_data(0x00);

	st7701sv2_write_command(0xEC00);st7701sv2_write_data(0x00);
	st7701sv2_write_command(0xEC01);st7701sv2_write_data(0X00);

	st7701sv2_write_command(0xED00);st7701sv2_write_data(0xFA);
	st7701sv2_write_command(0xED01);st7701sv2_write_data(0x45);
	st7701sv2_write_command(0xED02);st7701sv2_write_data(0x0B);
	st7701sv2_write_command(0xED03);st7701sv2_write_data(0xFF);
	st7701sv2_write_command(0xED04);st7701sv2_write_data(0xFF);
	st7701sv2_write_command(0xED05);st7701sv2_write_data(0xFF);
	st7701sv2_write_command(0xED06);st7701sv2_write_data(0xFF);
	st7701sv2_write_command(0xED07);st7701sv2_write_data(0xFF);
	st7701sv2_write_command(0xED08);st7701sv2_write_data(0xFf);
	st7701sv2_write_command(0xED09);st7701sv2_write_data(0xFF);
	st7701sv2_write_command(0xED0A);st7701sv2_write_data(0xfF);
	st7701sv2_write_command(0xED0B);st7701sv2_write_data(0xFF);
	st7701sv2_write_command(0xED0C);st7701sv2_write_data(0xFF);
	st7701sv2_write_command(0xED0D);st7701sv2_write_data(0xB0);
	st7701sv2_write_command(0xED0E);st7701sv2_write_data(0x54);
	st7701sv2_write_command(0xED0F);st7701sv2_write_data(0xAF);

	st7701sv2_write_command(0xEF00);st7701sv2_write_data(0x08);
	st7701sv2_write_command(0xEF01);st7701sv2_write_data(0x08);
	st7701sv2_write_command(0xEF02);st7701sv2_write_data(0x08);
	st7701sv2_write_command(0xEF03);st7701sv2_write_data(0x45);
	st7701sv2_write_command(0xEF04);st7701sv2_write_data(0x3F);
	st7701sv2_write_command(0xEF05);st7701sv2_write_data(0x54);


	st7701sv2_write_command(0xFF00);st7701sv2_write_data(0x77);
	st7701sv2_write_command(0xFF01);st7701sv2_write_data(0x01);
	st7701sv2_write_command(0xFF02);st7701sv2_write_data(0X00);
	st7701sv2_write_command(0xFF03);st7701sv2_write_data(0X00);
	st7701sv2_write_command(0xFF04);st7701sv2_write_data(0X00);//
		

		
	st7701sv2_write_command(0x3a00); st7701sv2_write_data(0x70);
		
	st7701sv2_write_command(0x3600); st7701sv2_write_data(0x00);
		
	st7701sv2_write_command(0x2000);
	st7701sv2_write_data(0x00);


	st7701sv2_write_command(0x2900);
	st7701sv2_write_data(0x00);
		
	usleep(120 * 1000);
}

static void gpio_spi_set_mosi(unsigned char data)
{
	lcd_gpio_set_output(st7701sv2dev.spi_mosi_num,(bool)data);
}

static void gpio_spi_generate_clk(void)
{
	if(st7701sv2dev.spi_clk_vaild_edge == 1)//1 
		lcd_gpio_set_output(st7701sv2dev.spi_clk_num,1);
	else
		lcd_gpio_set_output(st7701sv2dev.spi_clk_num,0);
	usleep(2);
	if(st7701sv2dev.spi_clk_vaild_edge == 1)//1 
		lcd_gpio_set_output(st7701sv2dev.spi_clk_num,0);
	else
		lcd_gpio_set_output(st7701sv2dev.spi_clk_num,1);
}
static void gpio_spi_enable_cs(void)//==0
{
	if(st7701sv2dev.spi_cs_polar == 0)	
		lcd_gpio_set_output(st7701sv2dev.spi_cs_num,0);
	else
		lcd_gpio_set_output(st7701sv2dev.spi_cs_num,1);
	// printf("%s %d val = %08lx\n",__FUNCTION__,__LINE__,GET_DWORD(0xb8800054));
}

static void gpio_spi_disable_cs(void)
{
	if(st7701sv2dev.spi_cs_polar == 0)
		lcd_gpio_set_output(st7701sv2dev.spi_cs_num,1);//cs
	else
		lcd_gpio_set_output(st7701sv2dev.spi_cs_num,0);//cs
	// printf("%s %d val = %08lx\n",__FUNCTION__,__LINE__,GET_DWORD(0xb8800054));
}

static void gpio_spi_init_clk(void)
{
	if(st7701sv2dev.spi_clk_vaild_edge == 1)//1 //==1
		lcd_gpio_set_output(st7701sv2dev.spi_clk_num,0);//sck
	else
		lcd_gpio_set_output(st7701sv2dev.spi_clk_num,1);//sck
		
}

static void lcd_gpio_spi_config_write(unsigned char bit_9,unsigned char cmd)
{
	int i=0;
	unsigned char cmd_val = 0;
	gpio_spi_disable_cs();//cs
	usleep(10);
	gpio_spi_init_clk();//sck
	gpio_spi_enable_cs();
	usleep(2);
	if(st7701sv2dev.spi_is_9bit == 1)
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

static unsigned char lcd_gpio_spi_config_read(unsigned char bit_9,unsigned char cmd,unsigned char len)
{
	int i=0;
	unsigned char cmd_val = 0;
	unsigned char get_reg_val = 0;
	unsigned char len_t = len;
	gpio_spi_disable_cs();//cs
	usleep(10);
	gpio_spi_init_clk();//sck
	gpio_spi_enable_cs();
	usleep(2);
	if(st7701sv2dev.spi_is_9bit == 1)
	{
		gpio_spi_set_mosi(bit_9);//sda dat=0
		usleep(3);
		gpio_spi_generate_clk();
	}
	gpio_configure(st7701sv2dev.spi_mosi_num, GPIO_DIR_OUTPUT);//sda
	for(i=8;i>0;i--){
		cmd_val = (cmd>>(i-1))&0x1;
		gpio_spi_set_mosi(cmd_val);
		usleep(2);
		gpio_spi_generate_clk();
	}
	usleep(2);
	gpio_spi_set_mosi(0);
	while(len_t--)
	{
		if(st7701sv2dev.spi_mode == 0)
			gpio_configure(st7701sv2dev.spi_mosi_num, GPIO_DIR_INPUT);//sda
		for(i=8;i>0;i--)
		{
			if(st7701sv2dev.spi_mode == 0)
				cmd_val = gpio_get_input(st7701sv2dev.spi_mosi_num);
			get_reg_val |= cmd_val<<(i-1);
			gpio_spi_generate_clk();
			usleep(2);
		}
		if(st7701sv2dev.spi_mode == 0)
			gpio_configure(st7701sv2dev.spi_mosi_num, GPIO_DIR_OUTPUT);//sda
		gpio_spi_disable_cs();
	}
	gpio_spi_set_mosi(0);
	usleep(10);
	return get_reg_val;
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

static int lcd_spi_dev_write_data(unsigned short data)
{
	int ret = 0;
	uint8_t wdata[2] = { 0 };
	int spi_fd = -1;

	if(st7701sv2dev.spi_devpath == NULL)
		return -1;

	spi_fd = open(st7701sv2dev.spi_devpath, O_RDWR);
	if (spi_fd <= 0) {
		log_e("no found spidev\n");
		return -1;
	}

	wdata[1] = (u8)(data >> 8);
	wdata[0] = (u8)(data);

	struct spi_ioc_transfer xfer[1] = { {
		.tx_buf = (unsigned long)wdata,
		.rx_buf = (unsigned long)NULL,
		.len = 2,
		.delay_usecs = 0,
		.speed_hz = 30000,
		.bits_per_word = 16,
	} };

	ret = ioctl(spi_fd, SPI_IOC_MESSAGE(1), &xfer);

	if (ret < 1) {
		log_e("can't send  spi message\n");
		return -1;
	}

	close(spi_fd);

	return ret;
}

static void lcd_spi_write_data(unsigned short cmd)
{
	if(st7701sv2dev.spi_devpath == NULL)
		lcd_gpio_spi_config_write_16bit(cmd);
	else
		lcd_spi_dev_write_data(cmd);
}

static void lcd_gpio_spi_config_send_cmds(unsigned char cmds)
{
	lcd_gpio_spi_config_write(0,cmds);
}

static void lcd_gpio_spi_config_send_data(unsigned char data)
{
	lcd_gpio_spi_config_write(1,data);
}

static void lcd_spi_send_cmds(unsigned char cmds)
{
	lcd_gpio_spi_config_write(0,cmds);
}

static void lcd_reset(void)
{
	if(st7701sv2dev.lcd_reset_num!=0xff)
	{
		lcd_gpio_set_output(st7701sv2dev.lcd_reset_num,1);
		usleep(500*1000);
		lcd_gpio_set_output(st7701sv2dev.lcd_reset_num,0);
		usleep(500*1000);
		lcd_gpio_set_output(st7701sv2dev.lcd_reset_num,1);
		usleep(500*1000);
	}
}
static unsigned char lcd_gpio_spi_config_read_16bit(unsigned char cmd)
{
	
	int i=0;
	unsigned char cmd_val = 0;
	unsigned char get_reg_val = 0;
	gpio_spi_disable_cs();//cs
	usleep(10);
	gpio_spi_init_clk();//sck
	gpio_spi_enable_cs();
	usleep(2);
	gpio_configure(st7701sv2dev.spi_mosi_num, GPIO_DIR_OUTPUT);//sda
	for(i=8;i>0;i--){
		cmd_val = (cmd>>(i-1))&0x1;
		gpio_spi_set_mosi(cmd_val);
		usleep(2);
		gpio_spi_generate_clk();
	}
	usleep(2);
	gpio_spi_set_mosi(0);
	if(st7701sv2dev.spi_mode == 0)
		gpio_configure(st7701sv2dev.spi_mosi_num, GPIO_DIR_INPUT);//sda
	for(i=8;i>0;i--)
	{
		if(st7701sv2dev.spi_mode == 0)
			cmd_val = gpio_get_input(st7701sv2dev.spi_mosi_num);
		else
			cmd_val = gpio_get_input(st7701sv2dev.spi_miso_num);
		get_reg_val |= cmd_val<<(i-1);
		gpio_spi_generate_clk();
		usleep(2);
	}
	gpio_spi_disable_cs();
	gpio_spi_set_mosi(0);
	usleep(10);
	return get_reg_val;
}

static void st7701sv2_write_command(unsigned short data)
{
	unsigned short send_data = 0;
	unsigned char command_data = 0;
	command_data = (data>>8)&0xff;
	send_data = command_data|(W_CMD_H<<8);
	lcd_spi_write_data(send_data);
	command_data= data&0xff;
	send_data = command_data|(W_CMD_L<<8);
	lcd_spi_write_data(send_data);
}

static void st7701sv2_write_data(unsigned char data)
{
	unsigned short send_data = 0;
	unsigned char command_data = 0;
	command_data = (data)&0xff;
	send_data = command_data|(W_DATA_CMD<<8);
	lcd_spi_write_data(send_data);
}

static struct lcd_map_list st7701sv2_map = {
	.map = {
		.lcd_init = st7701sv2_display_init,
		.name = "lcd-st7701sv2",
	}
};

static int st7701sv2_probe(const char *node)
{
	int np = fdt_node_probe_by_path(node);
	int fd = -1;
	if(np < 0){
		goto error;
	}

	memset(&st7701sv2dev,0,sizeof(struct st7701sv2_dev));

	st7701sv2dev.spi_clk_num = PINPAD_INVALID;//lcddrv->gpio_spi_config.sck;
	st7701sv2dev.spi_clk_vaild_edge=1;
	st7701sv2dev.spi_cs_polar=0;
	st7701sv2dev.spi_is_9bit=1;
	st7701sv2dev.spi_cs_num = PINPAD_INVALID;//lcddrv->gpio_spi_config.cs;
	st7701sv2dev.spi_mosi_num = PINPAD_INVALID;//lcddrv->gpio_spi_config.mosi;
	st7701sv2dev.spi_miso_num = PINPAD_INVALID;//lcddrv->gpio_spi_config.miso;
	st7701sv2dev.lcd_stbyb_num = PINPAD_INVALID;//lcddrv->gpio_spi_config.stbyb;
	st7701sv2dev.lcd_stbyb_polar = 0;
	st7701sv2dev.lcd_reset_num = PINPAD_INVALID;
#if 0
// gpio_configure(PINPAD_T23,GPIO_DIR_OUTPUT);//reset
	st7701sv2dev.spi_clk_num=PINPAD_L03;
	st7701sv2dev.spi_clk_vaild_edge=1;
	st7701sv2dev.spi_cs_polar=0;
	st7701sv2dev.spi_is_9bit=1;
	st7701sv2dev.spi_cs_num=PINPAD_L01;
	st7701sv2dev.spi_mosi_num=PINPAD_L02;
	st7701sv2dev.lcd_reset_num=PINPAD_INVALID;
	st7701sv2dev.lcd_reset_polar=0;
#endif
	fdt_get_property_u_32_index(np, "reset",			0, &st7701sv2dev.lcd_reset_num);
	fdt_get_property_u_32_index(np, "spi-gpio-sck",		0, &st7701sv2dev.spi_clk_num);
	fdt_get_property_u_32_index(np, "spi-gpio-mosi",	0, &st7701sv2dev.spi_mosi_num);
	fdt_get_property_u_32_index(np, "spi-gpio-miso",	0, &st7701sv2dev.spi_miso_num);
	fdt_get_property_u_32_index(np, "spi-gpio-cs",		0, &st7701sv2dev.spi_cs_num);
	fdt_get_property_u_32_index(np, "spi-gpio-stbyb",	0, &st7701sv2dev.lcd_stbyb_num);
	log_d("st7701sv2dev.lcd_stbyb_num = %d %d %d %d\n",st7701sv2dev.spi_clk_num,st7701sv2dev.spi_mosi_num,st7701sv2dev.spi_cs_num,st7701sv2dev.lcd_stbyb_num);

	fd = -1;
	st7701sv2dev.spi_devpath = NULL;
	fdt_get_property_string_index(np, "spi-devpath", 0, &st7701sv2dev.spi_devpath);
	if(st7701sv2dev.spi_devpath != NULL)
	{
		fd = open(st7701sv2dev.spi_devpath, O_RDWR);
		if(fd < 0)
		{
			log_e("fd open error devpath = %s\n", st7701sv2dev.spi_devpath);
			return 0;
		}
		u32 mode = SPI_MODE_0;
		if (ioctl(fd, SPI_IOC_WR_MODE32, &mode) == -1) {
			log_e("can't set spi mode");
			return 0;
		}
		close(fd);
	}

	int default_off = fdt_property_read_bool(np, "default-off");
	if(default_off ==0)
		st7701sv2_display_init();

	st7701sv2_map.map.default_off_val = default_off;
	lcd_map_register(&st7701sv2_map);
error:
	return 0;
}

static int st7701sv2_init(void)
{
	st7701sv2_probe("/hcrtos/lcd-st7701sv2");
	return 0;
}

module_driver(st7701sv2, st7701sv2_init, NULL, 2)

