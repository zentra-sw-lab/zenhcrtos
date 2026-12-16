#define LOG_TAG "lcd_st9306mcu"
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
*	TIME: 2026 06 04
*   FOR B3100 AND D3100D MCU OK WORK
	st9306mcu {
		padctl-0 =  <PINPAD_LVDS_DN3>;//B3
		padctl-1 =  <PINPAD_LVDS_CP0>;//B4
		padctl-2 =  <PINPAD_LVDS_CN0>;//B5
		padctl-3 =  <PINPAD_LVDS_DP2>;//B6
		padctl-4 =  <PINPAD_LVDS_DN2>;//B7
		padctl-5 =  <PINPAD_LVDS_DN6>;//G2
		padctl-6 =  <PINPAD_LVDS_DP5>;//G3
		padctl-7 =  <PINPAD_LVDS_DN5>;//G4
		padctl-8 =  <PINPAD_LVDS_DP4>;//G5
		padctl-9 =  <PINPAD_LVDS_DN4>;//G6
		padctl-10 = <PINPAD_LVDS_DP3>;//G7
		padctl-11 = <PINPAD_LVDS_DP7>;//R3
		padctl-12 = <PINPAD_LVDS_DN7>;//R4
		padctl-13 = <PINPAD_LVDS_CP1>;//R5
		padctl-14 = <PINPAD_LVDS_CN1>;//R6
		padctl-15 = <PINPAD_LVDS_DP6>;//R7
		reset = <PINPAD_T23>;
		cs = <PINPAD_LVDS_DN1>;
		wr = <PINPAD_LVDS_DP1>;
		rs = <PINPAD_LVDS_DP0>;
		// rd = <PINPAD_LVDS_DP0>;
		// default-off;
		#if 0//9306
		mcu-init-sequence = [
				fe 10
				ef 10
				36 10 E8 00
				3a 10 05 00
				a4 10 44 00 44 00
				a5 10 42 00 42 00
				aa 10 88 00 88 00
				e8 10 10 00 5a 00
				e3 10 01 00 10 00
				ff 10 61 00
				AC 10 00 00
				Ad 10 33 00
				ae 10 2b 00
				Af 10 55 00
				a6 10 36 00 36 00
				a7 10 37 00 37 00
				a8 10 0c 00 0c 00
				a9 10 36 00 36 00
				2a 10 00 00 00 00 00 00 ef 00
				2b 10 00 00 00 00 01 00 3f 00
				2c 10
				F0 10 02 00 00 00 00 00 00 00 00 00 00 00
				F1 10 01 00 02 00 00 00 00 00 00 00 0E 00
				F2 10 00 00 00 00 18 00 05 00 04 00 2C 00
				F3 10 0C 00 0B 00 49 00 05 00 05 00 5E 00
				F4 10 0B 00 16 00 14 00 02 00 03 00 0F 00
				F5 10 0A 00 16 00 15 00 2E 00 2E 00 0F 00
				35 10 00 00
				44 10 00 00 0a 00
				11 10
				63 20
				29 10
				FF FF
		];
		#endif
		#if 1//8357
		mcu-init-sequence = [
				B9 10 FF 00 83 00 57 00
				05 20
				B6 10 2C 00
				11 10
				63 20
				21 10
				35 10
				36 10 A0 00
				3A 10 55 00
				B0 10 68 00
				CC 10 09 00
				B1 10 00 00 15 00 1C 00 1C 00 83 00 48 00
				C0 10 50 00 50 00 01 00 3C 00 1E 00 08 00
				B4 10 02 00 40 00 00 00 2A 00 2A 00 0D 00 78 00
				E0 10 02 00 08 00 11 00 23 00 2C 00 40 00 4A 00 52 00 48 00 41 00 3C 00 33 00 2E 00 28 00 27 00 1B 00 02 00 08 00 11 00 23 00 2C 00 40 00 4A 00 52 00 48 00 41 00 3C 00 33 00 2E 00 28 00 27 00 1B 00 00 00 01 00
				29 10
				FF FF
		];
		#endif
		#if 0//st7796
		mcu-init-sequence = [
			64 20
			11 10
			64 20
			f0 10 C3 00
			f0 10 96 00
			36 10 E8 00
			3A 10 55 00
			B4 10 01 00
			e8 10 40 00 8a 00 00 00 00 00 29 00 19 00 a5 00 33 00
			c1 10 06 00
			c2 10 a7 00
			c5 10 18 00
			e0 10 f0 00 09 00 0b 00 06 00 04 00 15 00 2f 00 54 00 42 00 3c 00 17 00 14 00 18 00 1b 00
			e1 10 f0 00 09 00 0b 00 06 00 04 00 03 00 2d 00 43 00 42 00 3b 00 16 00 14 00 17 00 1b 00
			f0 10 3c 00
			f0 10 69 00
			64 20
			29 10
			FF FF
		];
		#endif
		status = "okay";
	};
	lcd{
		lcd-map-name = "lcd-st9306mcu";
		default-off;
		status = "okay";
	};
*/

#define LCD_WIDTH 480
#define LCD_HIGH 320
#define LCD_ST9306_TEST 1

typedef struct st9306mcu_dev{
	u32 mcu_padctl[16];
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

}st9306mcu_dev_t;

#if 0
static unsigned short LCDReg_DataInfo[] = {
	0x10fe,
	0x10ef,
	0x1036,0xE8,
	0x103a,0x05,
	0x10a4,0x44,0x44,
	0x10a5,0x42,0x42,
	0x10aa,0x88,0x88,
	0x10e8,0x10,0x5a,
	0x10e3,0x01,0x10,
	0x10ff,0x61,
	0x10AC,0x00,
	0x10Ad,0x33,
	0x10ae,0x2b,
	0x10Af,0x55,
	0x10a6,0x36,0x36,
	0x10a7,0x37,0x37,
	0x10a8,0x0c,0x0c,
	0x10a9,0x36,0x36,
	0x102a,0x00,0x00,0x00,0xef,
	0x102b,0x00,0x00,0x01,0x3f,
	0x102c,
	0x10F0,0x02,0x00,0x00,0x00,0x00,0x00,
	0x10F1,0x01,0x02,0x00,0x00,0x00,0x0E,
	0x10F2,0x00,0x00,0x18,0x05,0x04,0x2C,
	0x10F3,0x0C,0x0B,0x49,0x05,0x05,0x5E,
	0x10F4,0x0B,0x16,0x14,0x02,0x03,0x0F,
	0x10F5,0x0A,0x16,0x15,0x2E,0x2E,0x0F,
	0x1035,0x00,
	0x1044,0x00,0x0a,
	0x1011,

	0x2063,
	0x1029,
	0xFFFF
};	
#endif

#if 0
static unsigned short LCDReg_DataInfo[] = {
	0x10B9,0xFF,0x83,0x57,
	0x2005,
	0x10B6,0x2C,
	0x1011,
	0x2063,
	0x1021,
	0x1035,
	0x1036,0xA0,
	0x103A,0x55,
	0x10B0,0x68,
	0x10CC,0x09,
	0x10B1,0x00,0x15,0x1C,0x1C,0x83,0x48,
	0x10C0,0x50,0x50,0x01,0x3C,0x1E,0x08,
	0x10B4,0x02,0x40,0x00,0x2A,0x2A,0x0D,0x78,
	0x10E0,0x02,0x08,0x11,0x23,0x2C,0x40,0x4A,0x52,0x48,0x41,0x3C,0x33,0x2E,0x28,0x27,0x1B,0x02,0x08,0x11,0x23,0x2C,0x40,0x4A,0x52,0x48,0x41,0x3C,0x33,0x2E,0x28,0x27,0x1B,0x00,0x01,
	0x1029,
	0xFFFF,
};
#endif

#if 0
static unsigned short LCDReg_DataInfo[] = {
	0x20ff,
	0x1011,
	//0x2064,
	0x10f0,0xC3,
	0x10f0,0x96,
	0x1036,0xE8,//0xE8
	0x103A,0x55,//0x05
	0x10B4,0x01,
	//0x10B5,0x12,0x24,0x00,0x0a,
	//0x10B6,0x80,0x02,0x3b,
	0x10e8,0x40,0x8a,0x00,0x00,0x29,0x19,0xa5,0x33,
	0x10c1,0x06,
	0x10c2,0xa7,
	0x10c5,0x18,
	0x10e0,0xf0,0x09,0x0b,0x06,0x04,0x15,0x2f,0x54,0x42,0x3c,0x17,0x14,0x18,0x1b,
	0x10e1,0xf0,0x09,0x0b,0x06,0x04,0x03,0x2d,0x43,0x42,0x3b,0x16,0x14,0x17,0x1b,
	0x10f0,0x3c,
	0x10f0,0x69,
	0x2064,
	//0x2064,
	//0x2064,
	0x1029,
	0xFFFF
};
#endif

static st9306mcu_dev_t st9306mcudev = {0};
static int lcd_count = 0;

static void lcd_delay(void)
{
	// msleep(1);
	usleep(2);
}

#if 1
static void lcd_cs(void)
{
	lcd_gpio_set_output(st9306mcudev.mcu8080_cs_num,0);
}

static void lcd_cs_clear(void)
{
	lcd_gpio_set_output(st9306mcudev.mcu8080_cs_num,1);
}
#else
static void lcd_cs(void)
{
	lcd_gpio_set_output(st9306mcudev.mcu8080_cs_num,1);
}

static void lcd_cs_clear(void)
{
	lcd_gpio_set_output(st9306mcudev.mcu8080_cs_num,0);
}
#endif
static void lcd_wr(void)
{
	lcd_gpio_set_output(st9306mcudev.mcu8080_wr_num,0);
}

static void lcd_wr_clear(void)
{
	lcd_gpio_set_output(st9306mcudev.mcu8080_wr_num,1);
}

static void lcd_rd(void)
{
	lcd_gpio_set_output(st9306mcudev.mcu8080_rd_num,0);
}

static void lcd_rd_clear(void)
{
	lcd_gpio_set_output(st9306mcudev.mcu8080_rd_num,1);
}

static void lcd_rs(void)
{
	lcd_gpio_set_output(st9306mcudev.mcu8080_rs_num,0);
}

static void lcd_rs_clear(void)
{
	lcd_gpio_set_output(st9306mcudev.mcu8080_rs_num,1);
}

static void lcd_reset(void)
{
	lcd_gpio_set_output(st9306mcudev.mcu8080_reset, 1);
	msleep(100);
	lcd_gpio_set_output(st9306mcudev.mcu8080_reset, 0);
	msleep(100);
	lcd_gpio_set_output(st9306mcudev.mcu8080_reset, 1);
	msleep(100);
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
		for(int i = 0; i < 16; i++)
		{
			gpio_configure(st9306mcudev.mcu_padctl[i], GPIO_DIR_OUTPUT);
		}
	}
	else
	{
		if(st9306mcudev.mcu8080_padctl)
			pinmux_select_setting(st9306mcudev.mcu8080_padctl);
	}
#else

#endif
}

static int st9306mcu_lcd_data_output(u32 data_val)
{
	lcd_gpio_set_output(st9306mcudev.mcu_padctl[0], ((data_val>>0)&0x1));
	lcd_gpio_set_output(st9306mcudev.mcu_padctl[1], ((data_val>>1)&0x1));
	lcd_gpio_set_output(st9306mcudev.mcu_padctl[2], ((data_val>>2)&0x1));
	lcd_gpio_set_output(st9306mcudev.mcu_padctl[3], ((data_val>>3)&0x1));
	lcd_gpio_set_output(st9306mcudev.mcu_padctl[4], ((data_val>>4)&0x1));
	lcd_gpio_set_output(st9306mcudev.mcu_padctl[5], ((data_val>>5)&0x1));
	lcd_gpio_set_output(st9306mcudev.mcu_padctl[6], ((data_val>>6)&0x1));
	lcd_gpio_set_output(st9306mcudev.mcu_padctl[7], ((data_val>>7)&0x1));
	lcd_gpio_set_output(st9306mcudev.mcu_padctl[8], ((data_val>>8)&0x1));
	lcd_gpio_set_output(st9306mcudev.mcu_padctl[9], ((data_val>>9)&0x1));
	lcd_gpio_set_output(st9306mcudev.mcu_padctl[10], ((data_val>>10)&0x1));
	lcd_gpio_set_output(st9306mcudev.mcu_padctl[11], ((data_val>>11)&0x1));
	lcd_gpio_set_output(st9306mcudev.mcu_padctl[12], ((data_val>>12)&0x1));
	lcd_gpio_set_output(st9306mcudev.mcu_padctl[13], ((data_val>>13)&0x1));
	lcd_gpio_set_output(st9306mcudev.mcu_padctl[14], ((data_val>>14)&0x1));
	lcd_gpio_set_output(st9306mcudev.mcu_padctl[15], ((data_val>>15)&0x1));
}

static void lcd_write_cmd_16bit( unsigned short cmd_val)
{
	lcd_rs();
	lcd_cs();
	st9306mcu_lcd_data_output(cmd_val);
	lcd_wr();
	lcd_delay();
	lcd_wr_clear();
	lcd_cs_clear();
	lcd_rs_clear();
}

static void lcd_write_data_16bit( unsigned short data_val)
{
	lcd_rs_clear();
	lcd_cs();
	st9306mcu_lcd_data_output(data_val);
	lcd_wr();
	lcd_delay();
	lcd_wr_clear();
	lcd_cs_clear();
	lcd_rs_clear();
}

static void LCD_CPU_WR_INDEX(unsigned short cmd_val)
{
	lcd_write_cmd_16bit(cmd_val);
}

static void LCD_CPU_WR_DATA(unsigned short data_val)
{
	lcd_write_data_16bit(data_val);
}

static void LCD_WriteRAM_Prepare(void)
{
	LCD_CPU_WR_INDEX(0x2c);
}

static void LCD_SetCursor(unsigned short Xpos, unsigned short Ypos)
{
	LCD_CPU_WR_INDEX(0x2a);
	LCD_CPU_WR_DATA(Xpos>>8);//0
	LCD_CPU_WR_DATA(Xpos&0xFF);
	LCD_CPU_WR_DATA((st9306mcudev.width - 1)>>8);//320
	LCD_CPU_WR_DATA((st9306mcudev.width - 1)&0xFF);

	LCD_CPU_WR_INDEX(0x2b);
	LCD_CPU_WR_DATA(Ypos>>8);
	LCD_CPU_WR_DATA(Ypos&0xFF);
	LCD_CPU_WR_DATA((st9306mcudev.high - 1)>>8);//240
	LCD_CPU_WR_DATA((st9306mcudev.high - 1)&0xFF);
	// LCD_WriteRAM_Prepare();
}

static void lcd_clear(unsigned short color)
{
	u32 i = 0;

	LCD_SetCursor(0,0);
	LCD_WriteRAM_Prepare();

	for(i = 0; i < st9306mcudev.high; i++)
	{
		for(u32 j = 0; j < st9306mcudev.width; j++)
			LCD_CPU_WR_DATA(color);
	}
	// LCD_CPU_WR_INDEX(0x2c);

}

static int st9306mcu_lcd_write_data(u32 *cmd,u32 len)
{
	printf("%s %d %d\n",__func__, __LINE__, *cmd);
	// lcd_configure_mode_switch(1);
	while(len--)
		LCD_CPU_WR_DATA( *cmd++);

	lcd_configure_mode_switch(0);
}

static int st9306mcu_lcd_write_cmds(u32 *cmd,u32 len)
{
	printf("%s %d %d\n",__func__, __LINE__, *cmd);
	
	lcd_configure_mode_switch(1);
	LCD_CPU_WR_INDEX( (unsigned short)*cmd);
	// lcd_configure_mode_switch(0);
}

static void lcd_notify_vblank_cb(unsigned long param)
{
	if(st9306mcudev.stop_flag)
		return;

	if(lcd_count <= 50)
	{
		if(lcd_count++%5 == 0)
		{
			lcd_configure_mode_switch(1);
			LCD_SetCursor(0,0);
			LCD_WriteRAM_Prepare();
			lcd_configure_mode_switch(0);
		}
	}
}

static int st9306mcu_set_vblank_cb(void)
{
	int fd = -1;
	dis_vblank_cb_param_t st9306mcu_vblank;
	if(st9306mcudev.irq_padctl == PINPAD_INVALID)
	{
		st9306mcu_vblank.cb = lcd_notify_vblank_cb;
		st9306mcu_vblank.distype = DIS_TYPE_HD;
		st9306mcu_vblank.param = 0;
		fd = open("/dev/dis" , O_WRONLY);
		if(fd > 0)
		{
			ioctl(fd , DIS_SET_VBLANK_CB , &st9306mcu_vblank);
			close(fd);
		}
	}
	return 0;
}

static int st9306mcu_lcd_onoff(u32 onoff)
{
	if(onoff == 0xffff)
	{
		lcd_count = 0xffff;
	}
	else
		lcd_count = 0;
	printf("%s %d %d\n", __func__, __LINE__, onoff);
	lcd_configure_mode_switch(1);
	lcd_clear((unsigned short)onoff);
	lcd_configure_mode_switch(0);
}

static void st9306_gpio_irq(uint32_t param)
{
	lcd_configure_mode_switch(1);
	LCD_SetCursor(0,0);
	LCD_WriteRAM_Prepare();
	lcd_configure_mode_switch(0);
	return;
}

static void st9306_gpio_iqr_work(void)
{
	if(st9306mcudev.irq_padctl != PINPAD_INVALID)
	{
		int ret = 0;
		gpio_configure(st9306mcudev.irq_padctl, GPIO_DIR_INPUT | GPIO_IRQ_FALLING);
		ret = gpio_irq_request(st9306mcudev.irq_padctl, st9306_gpio_irq, 0);
		if (ret < 0)
		{
			log_e("%s %d error\n", __func__, __LINE__);
		}
	}
}

static int __st9306mcu_display_init__(void)
{
	unsigned int i = 0;
	unsigned int temp;
#if 1
	printf("%s %d %d\n", __func__, __LINE__, st9306mcudev.count);
	if (st9306mcudev.packet != NULL)
	{
		while(i <= st9306mcudev.count)
		{
			temp = st9306mcudev.packet[i + 1];
			if (temp==0x00)
			{
				LCD_CPU_WR_DATA(st9306mcudev.packet[i]);
			}
			else if (temp==0x10)
			{
				LCD_CPU_WR_INDEX(st9306mcudev.packet[i]);
			}
			else if (temp==0x20)
			{
				msleep(st9306mcudev.packet[i]);
			}
			else if (st9306mcudev.packet[i] ==0xFF && st9306mcudev.packet[i + 1]==0xFF)
				break;
			i = i + 2;
		}
	}
#endif
#if 0
	while(1)
	{
		temp = LCDReg_DataInfo[i] & 0xFF00;
		if (temp==0x00)
		{
			LCD_CPU_WR_DATA(LCDReg_DataInfo[i]);
		}
		else if (temp==0x1000)
		{
			LCD_CPU_WR_INDEX(LCDReg_DataInfo[i]&0xFF);
		}		
		else if (temp==0x2000)
		{
			msleep(LCDReg_DataInfo[i]&0xFF); 
		}
		i++;
		if (LCDReg_DataInfo[i]==0xFFFF) break;
	}
#endif
}

static int st9306mcu_test_show(void)
{
#if LCD_ST9306_TEST
	msleep(120);
	lcd_clear(0);
	msleep(1000);
	lcd_clear(0xf100);
	msleep(1000);
	lcd_clear(0x07e0);
	msleep(1000);
	lcd_clear(0x001f);
	msleep(1000);
#endif
}

static int st9306mcu_display_init(void)
{
	st9306mcudev.stop_flag = 1;
	msleep(100);
	for(int j = 0; j < 16; j++)
	{
		gpio_configure(st9306mcudev.mcu_padctl[j], GPIO_DIR_OUTPUT);
	}
	gpio_configure(st9306mcudev.mcu8080_reset, GPIO_DIR_OUTPUT);
	gpio_configure(st9306mcudev.mcu8080_cs_num, GPIO_DIR_OUTPUT);
	gpio_configure(st9306mcudev.mcu8080_wr_num, GPIO_DIR_OUTPUT);
	gpio_configure(st9306mcudev.mcu8080_rs_num, GPIO_DIR_OUTPUT);
	gpio_configure(st9306mcudev.mcu8080_rd_num, GPIO_DIR_OUTPUT);
	lcd_gpio_set_output(st9306mcudev.mcu8080_rd_num, 1);

	lcd_reset();
	lcd_configure_mode_switch(1);

	__st9306mcu_display_init__();

	st9306mcu_test_show();

	st9306mcu_set_vblank_cb();
	st9306_gpio_iqr_work();
	lcd_count = 0;

#ifdef CONFIG_SOC_HC16XX 
	unsigned int temp;
	if(st9306mcudev.width == 320)
	{
	temp = REG32_READ(0xb8800718);
	temp = (temp&0xf0ffffff)|(8<<24);
	REG32_WRITE(0xb8800718, temp);
	}
	else if(st9306mcudev.width == 480)
	{
		temp = REG32_READ(0xb8800718);
		temp = (temp&0xf0ffffff)|(0x1f<<24);
		REG32_WRITE(0xb8800718, temp);
		REG32_WRITE(0xb8800700, 0x1f1f1f1f);
		REG32_WRITE(0xb8800704, 0x1f1f1f1f);
		REG32_WRITE(0xb8800708, 0x1f1f1f1f);
		REG32_WRITE(0xb880070c, 0x1f1f1f1f);
		REG32_WRITE(0xb8800710, 0x1f1f1f1f);
		REG32_WRITE(0xb8800714, 0x1f1f1f1f);
	}
#endif
	st9306mcudev.stop_flag = 0;
	return 0;
}

static struct lcd_map_list st9306mcu_map = { .map = {
						.lcd_init = st9306mcu_display_init,
						.lcd_write_data = st9306mcu_lcd_write_data,
						.lcd_write_cmds = st9306mcu_lcd_write_cmds,
						// .lcd_onoff = st9306mcu_lcd_onoff,
						.name = "lcd-st9306mcu",
					} };

static int st9306mcu_probe(const char *node)
{
	int np = 0;
	int i = 0;
	char padctl_name[20] = {0};
	memset(&st9306mcudev, 0, sizeof(st9306mcudev));
	st9306mcudev.width = LCD_WIDTH;
	st9306mcudev.width = LCD_HIGH;
	np = fdt_get_node_offset_by_path( "/hcrtos/de-engine/VPInitInfo/rgb-cfg/timing-para");
	if(np > 0)
	{
		fdt_get_property_u_32_index(np, "h-active-len", 0, &st9306mcudev.width);
		fdt_get_property_u_32_index(np, "v-active-len", 0, &st9306mcudev.high);
	}

	np = fdt_node_probe_by_path(node);
	if (np < 0) {
		goto error;
	}

	for(i = 0; i < 16; i++)
	{
		st9306mcudev.mcu_padctl[i] = PINPAD_INVALID;//B3
		sprintf(padctl_name, "padctl-%d", i);
		fdt_get_property_u_32_index(np, padctl_name, 0, &st9306mcudev.mcu_padctl[i]);
	}
	st9306mcudev.mcu8080_reset = PINPAD_INVALID;
	st9306mcudev.mcu8080_cs_num = PINPAD_INVALID;//DE
	st9306mcudev.mcu8080_wr_num = PINPAD_INVALID;//CLK
	st9306mcudev.mcu8080_rs_num = PINPAD_INVALID; //PINPAD_LVDS_DP0;//HSYNC
	st9306mcudev.mcu8080_rd_num = PINPAD_INVALID;
	st9306mcudev.irq_padctl = PINPAD_INVALID;
	fdt_get_property_u_32_index(np, "reset", 0, &st9306mcudev.mcu8080_reset);
	fdt_get_property_u_32_index(np, "cs", 0, &st9306mcudev.mcu8080_cs_num);
	fdt_get_property_u_32_index(np, "wr", 0, &st9306mcudev.mcu8080_wr_num);
	fdt_get_property_u_32_index(np, "rs", 0, &st9306mcudev.mcu8080_rs_num);
	fdt_get_property_u_32_index(np, "rd", 0, &st9306mcudev.mcu8080_rd_num);
	fdt_get_property_u_32_index(np, "irq", 0, &st9306mcudev.irq_padctl);
	st9306mcudev.packet = (u8 *)fdt_get_property_data_by_name(np, "mcu-init-sequence", &st9306mcudev.count);
	if (st9306mcudev.packet == NULL)
		st9306mcudev.count = 0;

#if defined(CONFIG_SOC_HC15XX) || defined(CONFIG_SOC_HC17XX)
#if defined(CONFIG_SOC_HC17XX)
	int padctl_np = fdt_node_probe_by_path("/hcrtos/lvds");
#elif defined(CONFIG_SOC_HC15XX)
	int padctl_np = fdt_node_probe_by_path("/hcrtos/rgb");
#endif
	const char *status = NULL;
	if(padctl_np)
	{
		st9306mcudev.mcu8080_padctl = fdt_get_property_pinmux(padctl_np, "active");
		if (!st9306mcudev.mcu8080_padctl) {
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
	st9306mcudev.mcu8080_reset = PINPAD_T23;
	st9306mcudev.mcu_padctl[0] = PINPAD_LVDS_DN3;//B3
	st9306mcudev.mcu_padctl[1] = PINPAD_LVDS_CP0;//B4
	st9306mcudev.mcu_padctl[2] = PINPAD_LVDS_CN0;//B5
	st9306mcudev.mcu_padctl[3] = PINPAD_LVDS_DP2;//B6
	st9306mcudev.mcu_padctl[4] = PINPAD_LVDS_DN2;//B7
	st9306mcudev.mcu_padctl[5] = PINPAD_LVDS_DN6;//G2
	st9306mcudev.mcu_padctl[6] = PINPAD_LVDS_DP5;//G3
	st9306mcudev.mcu_padctl[7] = PINPAD_LVDS_DN5;//G4
	st9306mcudev.mcu_padctl[8] = PINPAD_LVDS_DP4;//G5
	st9306mcudev.mcu_padctl[9] = PINPAD_LVDS_DN4;//G6
	st9306mcudev.mcu_padctl[10] = PINPAD_LVDS_DP3;//G7
	st9306mcudev.mcu_padctl[11] = PINPAD_LVDS_DP7;//R3
	st9306mcudev.mcu_padctl[12] = PINPAD_LVDS_DN7;//R4
	st9306mcudev.mcu_padctl[13] = PINPAD_LVDS_CP1;//R5
	st9306mcudev.mcu_padctl[14] = PINPAD_LVDS_CN1;//R6
	st9306mcudev.mcu_padctl[15] = PINPAD_LVDS_DP6;//R7
	st9306mcudev.mcu8080_cs_num = PINPAD_LVDS_DN1;//DE
	st9306mcudev.mcu8080_wr_num = PINPAD_LVDS_DP1;//CLK
	st9306mcudev.mcu8080_rs_num = PINPAD_LVDS_DP0; //PINPAD_LVDS_DP0;//HSYNC
	st9306mcudev.mcu8080_rd_num = PINPAD_LVDS_DP0;
	st9306mcudev.irq_padctl = PINPAD_T22;
#endif

	int default_off = 0;
	default_off = fdt_property_read_bool(np, "default-off");

	if(default_off == 0)
	{
		st9306mcu_display_init();
	}

	st9306mcu_map.map.default_off_val = default_off;

	lcd_map_register(&st9306mcu_map);
error:
	return 0;
}

static int st9306mcu_init(void)
{
	st9306mcu_probe("/hcrtos/st9306mcu");
	return 0;
}

module_driver(st9306mcu, st9306mcu_init, NULL, 2)
