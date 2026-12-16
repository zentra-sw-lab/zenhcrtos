#define LOG_TAG "lcd_st7735mcu"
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
#include <hcuapi/mipi.h>
#include <kernel/delay.h>
#include "../lcd_main.h"
#include <nuttx/wqueue.h>
#include <kernel/wait.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <freertos/semphr.h>
#include <freertos/event_groups.h>
#include <hcuapi/dis.h>
#include <cpu_func.h>
/*
*	
	function: config st7735 8 bit mcu config
	TIME: 2026 06 04 D3100D v1 OK WORK
	st7735mcu {
		padctl-0 =  <PINPAD_LVDS_DP7>;//R0
		padctl-1 =  <PINPAD_LVDS_DN7>;//R1
		padctl-2 =  <PINPAD_LVDS_CP1>;//R2
		padctl-3 =  <PINPAD_LVDS_CN1>;//R3
		padctl-4 =  <PINPAD_LVDS_DP6>;//R4
		padctl-5 =  <PINPAD_LVDS_DN6>;//R5
		padctl-6 =  <PINPAD_LVDS_DP5>;//R6
		padctl-7 =  <PINPAD_LVDS_DN5>;//R7
		reset = <PINPAD_LVDS_DP4>;
		cs = <PINPAD_LVDS_DN1>;
		wr = <PINPAD_LVDS_DP1>;
		rs = <PINPAD_LVDS_DP0>;
		rd = <PINPAD_LVDS_DN0>;
		default-off;
		status = "okay";
	};

	lcd {
		lcd-map-name = "lcd-st7735mcu";
		default-off;
		status = "okay";
	};

	TIME: 2024 04 23 demo board B200 v2.3
	rgb: rgb {
		pinmux-active = <
			PINPAD_T07 PINMUX_T07_PRGB_G0
			PINPAD_T08 PINMUX_T08_PRGB_G1
			PINPAD_T09 PINMUX_T09_PRGB_G2
			PINPAD_T10 PINMUX_T10_PRGB_G3
			PINPAD_T11 PINMUX_T11_PRGB_G4
			PINPAD_T12 PINMUX_T12_PRGB_G5
			PINPAD_T13 PINMUX_T13_PRGB_G6
			PINPAD_T14 PINMUX_T14_PRGB_G7
			PINPAD_L07 PINMUX_L07_PRGB_CLK
			PINPAD_L08 PINMUX_L08_PRGB_HSYN
			PINPAD_L09 PINMUX_L09_PRGB_VSYNC
			PINPAD_L10 PINMUX_L10_PRGB_DE>;
		ejtag = "disabled";
		status = "okay";
	};
	st7735mcu {
		padctl-0 =  <PINPAD_T07>;//G0
		padctl-1 =  <PINPAD_T08>;//G1
		padctl-2 =  <PINPAD_T09>;//G2
		padctl-3 =  <PINPAD_T10>;//G3
		padctl-4 =  <PINPAD_T11>;//G4
		padctl-5 =  <PINPAD_T12>;//G5
		padctl-6 =  <PINPAD_T13>;//G6
		padctl-7 =  <PINPAD_T14>;//G7
		reset = <PINPAD_T06>;
		cs = <PINPAD_L10>;
		wr = <PINPAD_L07>;
		rs = <PINPAD_L08>;
		rd = <PINPAD_L09>;
		default-off;
		status = "okay";
	};
	lcd{
		lcd-map-name = "lcd-st7735mcu";
		default-off;
		status = "okay";
	};

	or

	TIME: 2024 04 23 demo board B100 v1.3
	rgb: rgb {
		pinmux-active = <
				PINPAD_T01 PINMUX_T01_PRGB_G0
				PINPAD_R08 PINMUX_R08_PRGB_G1
				PINPAD_T03 PINMUX_T03_PRGB_G2
				PINPAD_T00 PINMUX_T00_PRGB_G3
				PINPAD_T02 PINMUX_T02_PRGB_G4
				PINPAD_T04 PINMUX_T04_PRGB_G6
				PINPAD_T05 PINMUX_T05_PRGB_G5
				PINPAD_T06 PINMUX_T06_PRGB_G7
				PINPAD_T15 PINMUX_T15_PRGB_CLK
				PINPAD_L08 PINMUX_L08_PRGB_HSYN
				PINPAD_L09 PINMUX_L09_PRGB_VSYNC
				PINPAD_L10 PINMUX_L10_PRGB_DE>;
		ejtag = "disabled";
		status = "okay";
	};

	st7735mcu {
		padctl-0 =  <PINPAD_T01>;//G0
		padctl-1 =  <PINPAD_R08>;//G1
		padctl-2 =  <PINPAD_T03>;//G2
		padctl-3 =  <PINPAD_T00>;//G3
		padctl-4 =  <PINPAD_T02>;//G4
		padctl-5 =  <PINPAD_T04>;//G5
		padctl-6 =  <PINPAD_T05>;//G6
		padctl-7 =  <PINPAD_T06>;//G7
		reset = <PINPAD_B01>;
		cs = <PINPAD_L10>;
		wr = <PINPAD_T15>;
		rs = <PINPAD_L08>;
		rd = <PINPAD_L09>;
		// default-off;
		status = "okay";
	};
	lcd{
		lcd-map-name = "lcd-st7735mcu";
		default-off;
		status = "okay";
	};
*/

#define LCD_WIDTH 480
#define LCD_HIGH 320
#define MCU_8080_BIT_NUM 8
#define LCD_ST7735_TEST 0

typedef struct st7735mcu_dev{
	u32 mcu_padctl[MCU_8080_BIT_NUM];
	u32 mcu8080_cs_num;
	u32 mcu8080_wr_num;
	u32 mcu8080_rd_num;
	u32 mcu8080_rs_num;
	u32 mcu8080_reset;
	u32 irq_padctl;
	u32 width;
	u32 high;
	unsigned char *packet;
	unsigned int count;
	int stop_flag;
#if defined(CONFIG_SOC_HC15XX) || defined(CONFIG_SOC_HC17XX)
	struct pinmux_setting *mcu8080_padctl;
#endif

}st7735mcu_dev_t;

static st7735mcu_dev_t st7735mcudev = {0};
static int lcd_count = 0;

static void lcd_delay(void)
{
	usleep(2);
}

#if 1
static void lcd_cs(void)
{
	lcd_gpio_set_output(st7735mcudev.mcu8080_cs_num,0);
}

static void lcd_cs_clear(void)
{
	lcd_gpio_set_output(st7735mcudev.mcu8080_cs_num,1);
}
#else
static void lcd_cs(void)
{
	lcd_gpio_set_output(st7735mcudev.mcu8080_cs_num,1);
}

static void lcd_cs_clear(void)
{
	lcd_gpio_set_output(st7735mcudev.mcu8080_cs_num,0);
}
#endif
static void lcd_wr(void)
{
	lcd_gpio_set_output(st7735mcudev.mcu8080_wr_num,0);
}

static void lcd_wr_clear(void)
{
	lcd_gpio_set_output(st7735mcudev.mcu8080_wr_num,1);
}

static void lcd_rd(void)
{
	lcd_gpio_set_output(st7735mcudev.mcu8080_rd_num,0);
}

static void lcd_rd_clear(void)
{
	lcd_gpio_set_output(st7735mcudev.mcu8080_rd_num,1);
}

static void lcd_rs(void)
{
	lcd_gpio_set_output(st7735mcudev.mcu8080_rs_num,0);
}

static void lcd_rs_clear(void)
{
	lcd_gpio_set_output(st7735mcudev.mcu8080_rs_num,1);
}

static void lcd_reset(void)
{
	lcd_gpio_set_output(st7735mcudev.mcu8080_reset, 1);
	msleep(100);
	lcd_gpio_set_output(st7735mcudev.mcu8080_reset, 0);
	msleep(50);
	lcd_gpio_set_output(st7735mcudev.mcu8080_reset, 1);
	msleep(120);
}

/*
mode 1: switch ttl gpio
mode 0: switch ttl rgb 565
*/
static void lcd_configure_mode_switch(int mode)
{
#ifdef CONFIG_SOC_HC16XX 
	u32 temp1 = 0;
	temp1 = REG32_READ(0xb8800094);
	if(mode)
		temp1 = (temp1&0x0fffffff)|(5<<28);
	else
		temp1 = (temp1&0x0fffffff)|(2<<28);
	REG32_WRITE(0xb8800094, temp1);

#elif defined(CONFIG_SOC_HC15XX) || defined(CONFIG_SOC_HC17XX)
	if(mode)
	{
		for(int i = 0; i < MCU_8080_BIT_NUM; i++)
		{
			gpio_configure(st7735mcudev.mcu_padctl[i], GPIO_DIR_OUTPUT);
		}
		gpio_configure(st7735mcudev.mcu8080_cs_num, GPIO_DIR_OUTPUT);
		gpio_configure(st7735mcudev.mcu8080_wr_num, GPIO_DIR_OUTPUT);
		gpio_configure(st7735mcudev.mcu8080_rs_num, GPIO_DIR_OUTPUT);
		gpio_configure(st7735mcudev.mcu8080_rd_num, GPIO_DIR_OUTPUT);
	}
	else
	{
		if(st7735mcudev.mcu8080_padctl)
			pinmux_select_setting(st7735mcudev.mcu8080_padctl);
	}
#else

#endif
}

static void lcd_config_data_dir(int val)
{
	if (!val) {
		for (int j = 0; j < MCU_8080_BIT_NUM; j++) {
			gpio_configure(st7735mcudev.mcu_padctl[j], GPIO_DIR_INPUT);
		}
	} else {
		for (int j = 0; j < MCU_8080_BIT_NUM; j++) {
			gpio_configure(st7735mcudev.mcu_padctl[j], GPIO_DIR_OUTPUT);
		}
	}
}
static void lcd_data_input(unsigned int *data)
{
	unsigned int rd_data = 0;
	for(int i = 0; i < MCU_8080_BIT_NUM; i++)
	{
		if(gpio_get_input(st7735mcudev.mcu_padctl[i]) == 1)
			rd_data |= (1 << i);
	}
	*data = rd_data;
}

static unsigned int lcd_read_data_16bit(void)
{
	unsigned int rd_data = 0;
	lcd_rs_clear();
	lcd_cs();
	lcd_config_data_dir(0);
	lcd_rd();
	usleep(2);
	lcd_data_input(&rd_data);
	lcd_rd_clear();
	lcd_cs_clear();
	lcd_config_data_dir(1);
	return rd_data;
}

static int st7735mcu_lcd_data_output(u32 data_val)
{
	for(int i = 0; i < MCU_8080_BIT_NUM; i++)
	{
		lcd_gpio_set_output(st7735mcudev.mcu_padctl[i], ((data_val>>i)&0x1));
	}
}

static void lcd_write_cmd_8bit( unsigned short cmd_val)
{
	lcd_rs();
	lcd_cs();
	st7735mcu_lcd_data_output(cmd_val);
	lcd_wr();
	// lcd_delay();
	lcd_wr_clear();
	lcd_cs_clear();
	lcd_rs_clear();
}

static void lcd_write_data_8bit( unsigned short data_val)
{
	lcd_rs_clear();
	lcd_cs();
	st7735mcu_lcd_data_output(data_val);
	lcd_wr();
	// lcd_delay();
	lcd_wr_clear();
	lcd_cs_clear();
	lcd_rs_clear();
}

static void LCD_CPU_WR_INDEX(unsigned short cmd_val)
{
	lcd_write_cmd_8bit(cmd_val);
}

static void LCD_CPU_WR_DATA(unsigned short data_val)
{
	lcd_write_data_8bit(data_val);
}

static void LCD_WriteRAM_Prepare(void)
{
	LCD_CPU_WR_INDEX(0x2c);
}

static void LCD_SetCursor(unsigned short Xpos, unsigned short Ypos)
{
	LCD_CPU_WR_INDEX(0x2a);
	LCD_CPU_WR_DATA(Xpos >> 8); //0
	LCD_CPU_WR_DATA(Xpos & 0xFF);
	LCD_CPU_WR_DATA((st7735mcudev.width - 1) >> 8); //128
	LCD_CPU_WR_DATA((st7735mcudev.width - 1) & 0xFF);

	LCD_CPU_WR_INDEX(0x2b);
	LCD_CPU_WR_DATA(Ypos >> 8);
	LCD_CPU_WR_DATA(Ypos & 0xFF);
	LCD_CPU_WR_DATA((st7735mcudev.high - 1) >> 8); //160
	LCD_CPU_WR_DATA((st7735mcudev.high - 1) & 0xFF);
}

static void lcd_clear(unsigned int color)
{
	u32 i = 0;

	LCD_SetCursor(0,0);
	LCD_WriteRAM_Prepare();

	for(i = 0; i < st7735mcudev.high; i++)
	{
		for(u32 j = 0; j < st7735mcudev.width; j++)
		{
			LCD_CPU_WR_DATA(color);
			LCD_CPU_WR_DATA(color >> 8);
			LCD_CPU_WR_DATA(color >> 16);
		}
	}
}

static int st7735mcu_lcd_write_data(u32 *cmd, u32 len)
{
	printf("%s %d %d\n", __func__, __LINE__, *cmd);
	// lcd_configure_mode_switch(1);
	while (len--)
		LCD_CPU_WR_DATA(*cmd++);

	lcd_configure_mode_switch(0);
}

static int st7735mcu_lcd_write_cmds(u32 *cmd, u32 len)
{
	printf("%s %d %d\n", __func__, __LINE__, *cmd);

	lcd_configure_mode_switch(1);
	LCD_CPU_WR_INDEX((unsigned short)*cmd);
	// lcd_configure_mode_switch(0);
}

static void lcd_notify_vblank_cb(unsigned long param)
{
	if (lcd_count <= 50 && st7735mcudev.stop_flag) {
		if (lcd_count++ % 10 == 0) {
			lcd_configure_mode_switch(1);
			LCD_SetCursor(0, 0);
			LCD_WriteRAM_Prepare();
			lcd_configure_mode_switch(0);
		}
	}
}

static int st7735mcu_set_vblank_cb(void)
{
	int fd = -1;
	dis_vblank_cb_param_t st7735mcu_vblank;
	if(st7735mcudev.irq_padctl == PINPAD_INVALID)
	{
		st7735mcu_vblank.cb = lcd_notify_vblank_cb;
		st7735mcu_vblank.distype = DIS_TYPE_HD;
		st7735mcu_vblank.param = 0;
		fd = open("/dev/dis" , O_WRONLY);
		if(fd > 0)
		{
			ioctl(fd , DIS_SET_VBLANK_CB , &st7735mcu_vblank);
			close(fd);
		}
	}
	return 0;
}

static int st7735mcu_lcd_onoff(u32 onoff)
{
	static int first = 0;
	if(onoff == 0x65537)
	{
		first = 1;
	}
	else
		lcd_count = 0;

	if(first == 0)
		return 0;

	printf("%s %d %d\n", __func__, __LINE__, onoff);
	lcd_configure_mode_switch(1);
	lcd_clear((unsigned short)onoff);
	lcd_configure_mode_switch(0);
}

static void st7735mcu_gpio_irq(uint32_t param)
{
	lcd_configure_mode_switch(1);
	LCD_SetCursor(0,0);
	LCD_WriteRAM_Prepare();
	lcd_configure_mode_switch(0);
	return;
}

static void st7735mcu_gpio_iqr_work(void)
{
	if(st7735mcudev.irq_padctl != PINPAD_INVALID)
	{
		int ret = 0;
		gpio_configure(st7735mcudev.irq_padctl, GPIO_DIR_INPUT | GPIO_IRQ_FALLING);
		ret = gpio_irq_request(st7735mcudev.irq_padctl, st7735mcu_gpio_irq, 0);
		if (ret < 0)
		{
			log_e("%s %d error\n", __func__, __LINE__);
		}
	}
}

static int __st7735mcu_display_init__(void)
{
#if 1
	LCD_CPU_WR_INDEX(0xD3);
	printf("data1 %d data2 %d data3 %d data %d\n", lcd_read_data_16bit(), lcd_read_data_16bit(), lcd_read_data_16bit(), lcd_read_data_16bit());

	LCD_CPU_WR_INDEX(0x11);
	msleep(120);

	LCD_CPU_WR_INDEX(0xB1);
	LCD_CPU_WR_DATA(0x05);
	LCD_CPU_WR_DATA(0X3C);
	LCD_CPU_WR_DATA(0X3C);

	LCD_CPU_WR_INDEX(0xB2);
	LCD_CPU_WR_DATA(0x05);
	LCD_CPU_WR_DATA(0X3C);
	LCD_CPU_WR_DATA(0X3C);

	LCD_CPU_WR_INDEX(0xB3);
	LCD_CPU_WR_DATA(0x05);
	LCD_CPU_WR_DATA(0X3C);
	LCD_CPU_WR_DATA(0X3C);
	LCD_CPU_WR_DATA(0x05);
	LCD_CPU_WR_DATA(0X3C);
	LCD_CPU_WR_DATA(0X3C);

	LCD_CPU_WR_INDEX(0xB4);
	LCD_CPU_WR_DATA(0x03);

	LCD_CPU_WR_INDEX(0xC0);
	LCD_CPU_WR_DATA(0X28);
	LCD_CPU_WR_DATA(0X08);
	LCD_CPU_WR_DATA(0x04);

	LCD_CPU_WR_INDEX(0xC1);
	LCD_CPU_WR_DATA(0xC0);

	LCD_CPU_WR_INDEX(0xC2);
	LCD_CPU_WR_DATA(0x0D);
	LCD_CPU_WR_DATA(0x00);

	LCD_CPU_WR_INDEX(0xC3);
	LCD_CPU_WR_DATA(0x8D);
	LCD_CPU_WR_DATA(0x2A);

	LCD_CPU_WR_INDEX(0xC4);
	LCD_CPU_WR_DATA(0x8D);
	LCD_CPU_WR_DATA(0xEE);

	LCD_CPU_WR_INDEX(0xC5);
	LCD_CPU_WR_DATA(0x10); //0x1a

	LCD_CPU_WR_INDEX(0x36);
	// LCD_CPU_WR_DATA(0xc0);     //0x08 20240416
	LCD_CPU_WR_DATA(0xA0); //0x08

	LCD_CPU_WR_INDEX(0xE0);
	LCD_CPU_WR_DATA(0X04);
	LCD_CPU_WR_DATA(0X22);
	LCD_CPU_WR_DATA(0x07);
	LCD_CPU_WR_DATA(0X0A);
	LCD_CPU_WR_DATA(0X2E);
	LCD_CPU_WR_DATA(0x30);
	LCD_CPU_WR_DATA(0X25);
	LCD_CPU_WR_DATA(0X2A);
	LCD_CPU_WR_DATA(0x28);
	LCD_CPU_WR_DATA(0X26);
	LCD_CPU_WR_DATA(0X2E);
	LCD_CPU_WR_DATA(0x3A);
	LCD_CPU_WR_DATA(0X00);
	LCD_CPU_WR_DATA(0X01);
	LCD_CPU_WR_DATA(0x03);
	LCD_CPU_WR_DATA(0X13);

	LCD_CPU_WR_INDEX(0xE1);
	LCD_CPU_WR_DATA(0X04);
	LCD_CPU_WR_DATA(0X16);
	LCD_CPU_WR_DATA(0x06);
	LCD_CPU_WR_DATA(0X0D);
	LCD_CPU_WR_DATA(0X2D);
	LCD_CPU_WR_DATA(0x26);
	LCD_CPU_WR_DATA(0X23);
	LCD_CPU_WR_DATA(0X27);
	LCD_CPU_WR_DATA(0x27);
	LCD_CPU_WR_DATA(0X25);
	LCD_CPU_WR_DATA(0X2D);
	LCD_CPU_WR_DATA(0x3B);
	LCD_CPU_WR_DATA(0X00);
	LCD_CPU_WR_DATA(0X01);
	LCD_CPU_WR_DATA(0x04);
	LCD_CPU_WR_DATA(0X13);

	LCD_CPU_WR_INDEX(0x3A);
	LCD_CPU_WR_DATA(0X06);

	LCD_CPU_WR_INDEX(0x29);
#endif
#if 0
	LCD_CPU_WR_INDEX(0x11);     

	msleep(120);                

	LCD_CPU_WR_INDEX(0xB2);     
	LCD_CPU_WR_DATA(0x0C);   
	LCD_CPU_WR_DATA(0x0C);   
	LCD_CPU_WR_DATA(0x00);   
	LCD_CPU_WR_DATA(0x33);   
	LCD_CPU_WR_DATA(0x33);  

	LCD_CPU_WR_INDEX(0x35);     
	LCD_CPU_WR_DATA(0x00);  

	LCD_CPU_WR_INDEX(0x36);     
	LCD_CPU_WR_DATA(0x00);   

	LCD_CPU_WR_INDEX(0x3A);     
	LCD_CPU_WR_DATA(0x77);     //RGB888
	// LCD_CPU_WR_DATA(0x55);     //RGB565

	LCD_CPU_WR_INDEX(0xB7);     
	LCD_CPU_WR_DATA(0x35);   

	LCD_CPU_WR_INDEX(0xBB);     
	LCD_CPU_WR_DATA(0x34);   

	LCD_CPU_WR_INDEX(0xC0);     
	LCD_CPU_WR_DATA(0x2C);   

	LCD_CPU_WR_INDEX(0xC2);     
	LCD_CPU_WR_DATA(0x01);   

	LCD_CPU_WR_INDEX(0xC3);     
	LCD_CPU_WR_DATA(0x13);//4.5V   

	LCD_CPU_WR_INDEX(0xC4);     
	LCD_CPU_WR_DATA(0x20);    

	LCD_CPU_WR_INDEX(0xC6);     
	LCD_CPU_WR_DATA(0x0F);   

	LCD_CPU_WR_INDEX(0xD0);     
	LCD_CPU_WR_DATA(0xA4);   
	LCD_CPU_WR_DATA(0xA1);   

	LCD_CPU_WR_INDEX(0xD6);     
	LCD_CPU_WR_DATA(0xA1); 

	LCD_CPU_WR_INDEX(0xE0);
	LCD_CPU_WR_DATA(0xD0);
	LCD_CPU_WR_DATA(0x0A);
	LCD_CPU_WR_DATA(0x10);
	LCD_CPU_WR_DATA(0x0C);
	LCD_CPU_WR_DATA(0x0C);
	LCD_CPU_WR_DATA(0x18);
	LCD_CPU_WR_DATA(0x35);
	LCD_CPU_WR_DATA(0x43);
	LCD_CPU_WR_DATA(0x4D);
	LCD_CPU_WR_DATA(0x39);
	LCD_CPU_WR_DATA(0x13);
	LCD_CPU_WR_DATA(0x13);
	LCD_CPU_WR_DATA(0x2D);
	LCD_CPU_WR_DATA(0x34);

	LCD_CPU_WR_INDEX(0xE1);
	LCD_CPU_WR_DATA(0xD0);
	LCD_CPU_WR_DATA(0x05);
	LCD_CPU_WR_DATA(0x0B);
	LCD_CPU_WR_DATA(0x06);
	LCD_CPU_WR_DATA(0x05);
	LCD_CPU_WR_DATA(0x02);
	LCD_CPU_WR_DATA(0x35);
	LCD_CPU_WR_DATA(0x43);
	LCD_CPU_WR_DATA(0x4D);
	LCD_CPU_WR_DATA(0x16);
	LCD_CPU_WR_DATA(0x15);
	LCD_CPU_WR_DATA(0x15);
	LCD_CPU_WR_DATA(0x2E);
	LCD_CPU_WR_DATA(0x32);

	LCD_CPU_WR_INDEX(0x21);  

	LCD_CPU_WR_INDEX(0x29);     

	LCD_CPU_WR_INDEX(0x2C); 
#endif
}

static void st7735mcu_test_show(void)
{
#if LCD_ST7735_TEST
	msleep(120);
	lcd_clear(0);
	msleep(1000);
	lcd_clear(0xff0000);
	msleep(1000);
	lcd_clear(0x0000ff);
	msleep(1000);
	lcd_clear(0x00ff00);
	msleep(1000);
#endif
}

static int st7735mcu_display_init(void)
{
	st7735mcudev.stop_flag = 0;
	msleep(120);
	for (int j = 0; j < MCU_8080_BIT_NUM; j++) {
		gpio_configure(st7735mcudev.mcu_padctl[j], GPIO_DIR_OUTPUT);
	}
	gpio_configure(st7735mcudev.mcu8080_reset, GPIO_DIR_OUTPUT);
	gpio_configure(st7735mcudev.mcu8080_cs_num, GPIO_DIR_OUTPUT);
	gpio_configure(st7735mcudev.mcu8080_wr_num, GPIO_DIR_OUTPUT);
	gpio_configure(st7735mcudev.mcu8080_rs_num, GPIO_DIR_OUTPUT);
	gpio_configure(st7735mcudev.mcu8080_rd_num, GPIO_DIR_OUTPUT);
	lcd_gpio_set_output(st7735mcudev.mcu8080_rd_num, 1);

	lcd_reset();
	__st7735mcu_display_init__();

	st7735mcu_test_show();

	st7735mcu_set_vblank_cb();
	st7735mcu_gpio_iqr_work();

	st7735mcudev.stop_flag = 1;
	return 0;
}

static struct lcd_map_list st7735mcu_map = { .map = {
						.lcd_init = st7735mcu_display_init,
						.lcd_write_data = st7735mcu_lcd_write_data,
						.lcd_write_cmds = st7735mcu_lcd_write_cmds,
						.lcd_onoff = st7735mcu_lcd_onoff,
						.name = "lcd-st7735mcu",
					} };

static int st7735mcu_probe(const char *node)
{
	int np = 0;
	int i = 0;
	char padctl_name[20] = {0};
	const char *status = NULL;
	memset(&st7735mcudev, 0, sizeof(st7735mcudev));
	st7735mcudev.width = LCD_WIDTH;
	st7735mcudev.high = LCD_HIGH;
	np = fdt_get_node_offset_by_path( "/hcrtos/de-engine/VPInitInfo/rgb-cfg/timing-para");
	if (np > 0) {
		fdt_get_property_u_32_index(np, "h-active-len", 0, &st7735mcudev.width);
		fdt_get_property_u_32_index(np, "v-active-len", 0, &st7735mcudev.high);
	}

	printf("width = %d, high = %d\n", st7735mcudev.width, st7735mcudev.high);
	np = fdt_node_probe_by_path(node);
	if (np < 0) {
		goto error;
	}

	for(i = 0; i < MCU_8080_BIT_NUM; i++)
	{
		st7735mcudev.mcu_padctl[i] = PINPAD_INVALID;//B3
		sprintf(padctl_name, "padctl-%d", i);
		fdt_get_property_u_32_index(np, padctl_name, 0, &st7735mcudev.mcu_padctl[i]);
#if LCD_ST7735_TEST
		printf("%d\n", st7735mcudev.mcu_padctl[i]);
#endif
	}
	st7735mcudev.mcu8080_reset = PINPAD_INVALID;
	st7735mcudev.mcu8080_cs_num = PINPAD_INVALID;//DE
	st7735mcudev.mcu8080_wr_num = PINPAD_INVALID;//CLK
	st7735mcudev.mcu8080_rs_num = PINPAD_INVALID; //PINPAD_LVDS_DP0;//HSYNC
	st7735mcudev.mcu8080_rd_num = PINPAD_INVALID;
	st7735mcudev.irq_padctl = PINPAD_INVALID;
	fdt_get_property_u_32_index(np, "reset", 0, &st7735mcudev.mcu8080_reset);
	fdt_get_property_u_32_index(np, "cs", 0, &st7735mcudev.mcu8080_cs_num);
	fdt_get_property_u_32_index(np, "wr", 0, &st7735mcudev.mcu8080_wr_num);
	fdt_get_property_u_32_index(np, "rs", 0, &st7735mcudev.mcu8080_rs_num);
	fdt_get_property_u_32_index(np, "rd", 0, &st7735mcudev.mcu8080_rd_num);
	fdt_get_property_u_32_index(np, "irq", 0, &st7735mcudev.irq_padctl);
	st7735mcudev.packet = (u8 *)fdt_get_property_data_by_name(np, "mcu-init-sequence", &st7735mcudev.count);
	if (st7735mcudev.packet == NULL)
		st7735mcudev.count = 0;

#if defined(CONFIG_SOC_HC15XX) || defined(CONFIG_SOC_HC17XX)
#if defined(CONFIG_SOC_HC17XX)
	int padctl_np = fdt_node_probe_by_path("/hcrtos/lvds");
#elif defined(CONFIG_SOC_HC15XX)
	int padctl_np = fdt_node_probe_by_path("/hcrtos/rgb");
#endif
	if(padctl_np)
	{
		st7735mcudev.mcu8080_padctl = fdt_get_property_pinmux(padctl_np, "active");
		if (!st7735mcudev.mcu8080_padctl) {
			log_e(" get active error \n");
		}

		if (!fdt_get_property_string_index(padctl_np, "ejtag", 0, &status)) {
			if (!strcmp(status, "disabled"))
				sys_strap_pin_ejtag_disable();
			else if (!strcmp(status, "okay"))
				sys_strap_pin_ejtag_enable();
		}
	}
#endif

#if 0
	st7735mcudev.irq_padctl = PINPAD_INVALID;
	st7735mcudev.mcu8080_reset = PINPAD_T06;
	// st7735mcudev.mcu8080_reset = PINPAD_INVALID;
#if 1
	st7735mcudev.mcu_padctl[0] = PINPAD_T07;//G0
	st7735mcudev.mcu_padctl[1] = PINPAD_T08;//G1
	st7735mcudev.mcu_padctl[2] = PINPAD_T09;//G2
	st7735mcudev.mcu_padctl[3] = PINPAD_T10;//G3
	st7735mcudev.mcu_padctl[4] = PINPAD_T11;//G4
	st7735mcudev.mcu_padctl[5] = PINPAD_T12;//G5
	st7735mcudev.mcu_padctl[6] = PINPAD_T13;//G6
	st7735mcudev.mcu_padctl[7] = PINPAD_T14;//G7
#endif
#if 0
	st7735mcudev.mcu_padctl[0] = PINPAD_T15;//B0
	st7735mcudev.mcu_padctl[1] = PINPAD_L00;//B1
	st7735mcudev.mcu_padctl[2] = PINPAD_L01;//B2
	st7735mcudev.mcu_padctl[3] = PINPAD_L02;//B3
	st7735mcudev.mcu_padctl[4] = PINPAD_L03;//B4
	st7735mcudev.mcu_padctl[5] = PINPAD_L04;//B5
	st7735mcudev.mcu_padctl[6] = PINPAD_L05;//B6
	st7735mcudev.mcu_padctl[7] = PINPAD_L06;//B7
#endif
	st7735mcudev.mcu_padctl[8] = PINPAD_INVALID;//G5
	st7735mcudev.mcu_padctl[9] = PINPAD_INVALID;//G6
	st7735mcudev.mcu_padctl[10] = PINPAD_INVALID;//G7
	st7735mcudev.mcu_padctl[11] = PINPAD_INVALID;//R3
	st7735mcudev.mcu_padctl[12] = PINPAD_INVALID;//R4
	st7735mcudev.mcu_padctl[13] = PINPAD_INVALID;//R5
	st7735mcudev.mcu_padctl[14] = PINPAD_INVALID;//R6
	st7735mcudev.mcu_padctl[15] = PINPAD_INVALID;//R7
	st7735mcudev.mcu8080_cs_num = PINPAD_L10;//DE
	st7735mcudev.mcu8080_wr_num = PINPAD_L07;//CLK
	st7735mcudev.mcu8080_rs_num = PINPAD_L08; //PINPAD_LVDS_DP0;//HSYNC
	st7735mcudev.mcu8080_rd_num = PINPAD_L09;
	st7735mcudev.width = 160;
	st7735mcudev.high = 128;

	// st7735mcudev.irq_padctl = PINPAD_T22;
#endif

	int default_off = 0;
	default_off = fdt_property_read_bool(np, "default-off");

	if(default_off == 0)
	{
		st7735mcu_display_init();
	}
	st7735mcu_map.map.default_off_val = default_off;

	lcd_map_register(&st7735mcu_map);
error:
	return 0;
}

static int st7735mcu_init(void)
{
	st7735mcu_probe("/hcrtos/st7735mcu");
	return 0;
}

module_driver(st7735mcu, st7735mcu_init, NULL, 2)
