#define LOG_TAG "lcd_spi_ili9341"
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
#include "../lcd_main.h"
#include <hcuapi/spidev.h>

/*
*	TIME: 2024 10 09
*	support: MP C300 V2 BOARD

	spi-master {
        pinmux-active = <PINPAD_B13 10 PINPAD_B12 10>;
        cs-pin = <PINPAD_B17>;
        sclk = <50000000>;
        dma-mode = <1>;
        transfer-mode = <3>;
        status = "okay";

        spidev@1 {
                devpath = "/dev/spidev1";
                reg = <0>;
                spi-max-frequency = <50000000>;
                status = "okay";
        };
	};

	lcd-spi_ili9341{
		// spi-gpio-sck	= <PINPAD_B13>;
		// spi-gpio-mosi	= <PINPAD_B12>;
		spi-gpio-dc		= <PINPAD_B15>;
		spi-gpio-cs		= <PINPAD_B17>;
		spi-devpath = "/dev/spidev1";
		reset = <PINPAD_B18>;
		default-off;
		status = "okay";
	};

	lcd{
		lcd-map-name = "lcd-spi_ili9341";
		default-off;
		status = "okay";
	};

	or

	lcd-spi_ili9341{
		spi-gpio-sck	= <PINPAD_B13>;
		spi-gpio-mosi	= <PINPAD_B12>;
		spi-gpio-dc		= <PINPAD_B15>;
		spi-gpio-cs		= <PINPAD_B17>;
		// spi-devpath = "/dev/spidev1";
		reset = <PINPAD_B18>;
		default-off;
		status = "okay";
	};

	lcd{
		lcd-map-name = "lcd-spi_ili9341";
		default-off;
		status = "okay";
	};
*/
#define LCD_W 240
#define LCD_H 320
#define WHITE 0xFFFF
#define BLACK 0x0000
#define BLUE 0x001F
#define YELLOW 0xFFE0
#define USE_HORIZONTAL 0

#define SPI_MOSI_SET lcd_gpio_set_output(spi_ili9341dev.spi_mosi_num, 1)
#define SPI_SCLK_SET lcd_gpio_set_output(spi_ili9341dev.spi_clk_num, 1)
#define SPI_CS_SET lcd_gpio_set_output(spi_ili9341dev.spi_cs, 1)

#define SPI_MOSI_CLR lcd_gpio_set_output(spi_ili9341dev.spi_mosi_num, 0)
#define SPI_SCLK_CLR lcd_gpio_set_output(spi_ili9341dev.spi_clk_num, 0)
#define SPI_CS_CLR lcd_gpio_set_output(spi_ili9341dev.spi_cs, 0)

#define LCD_LED lcd_gpio_set_output(spi_ili9341dev.spi_backlight, 1)
#define LCD_RS_SET lcd_gpio_set_output(spi_ili9341dev.spi_dc, 1) //DC
#define LCD_RST_SET lcd_gpio_set_output(spi_ili9341dev.lcd_reset_num, 1)

#define LCD_RS_CLR lcd_gpio_set_output(spi_ili9341dev.spi_dc, 0)
#define LCD_RST_CLR lcd_gpio_set_output(spi_ili9341dev.lcd_reset_num, 0)

typedef struct {
	u16 width;
	u16 height;
	u16 id;
	u8 dir;
	u16 wramcmd;
	u16 setxcmd;
	u16 setycmd;
	u8 xoffset;
	u8 yoffset;
} _lcd_dev;

typedef struct spi_ili9341_dev {
	u32 spi_clk_num;
	u32 spi_mosi_num;
	u32 spi_cs;
	u32 spi_dc;
	u32 spi_backlight;
	u32 lcd_reset_num;
	const char *spi_devpath;
} spi_ili9341_dev_t;

static _lcd_dev lcddev;
static u16 POINT_COLOR = 0x0000;
static spi_ili9341_dev_t spi_ili9341dev;

static int lcd_spi_dev_write(uint8_t *u8_value, int len)
{
	int ret = 0;
	int fd = -1;

	if (spi_ili9341dev.spi_devpath == NULL)
		return -1;

	fd = open(spi_ili9341dev.spi_devpath, O_RDWR);
	if (fd <= 0) {
		log_e("no found spidev %s \n", spi_ili9341dev.spi_devpath);
		return -1;
	}

	struct spi_ioc_transfer xfer[1] = { {
		.tx_buf = (unsigned long)u8_value,
		.rx_buf = (unsigned long)NULL,
		.len = len,
		.delay_usecs = 0,
		.bits_per_word = 1,
	} };

	ret = ioctl(fd, SPI_IOC_MESSAGE(1), &xfer);
	if (ret < 1) {
		log_e("can't send  spi message\n");
		return -1;
	}

	close(fd);

	return 0;
}

static void SPIv_WriteData(u8 Data)
{
	unsigned char i = 0;
	if (spi_ili9341dev.spi_devpath) {
		lcd_spi_dev_write(&Data, 1);
	} else {
		SPI_CS_CLR;
		for (i = 8; i > 0; i--) {
			if (Data & 0x80)
				SPI_MOSI_SET;
			else
				SPI_MOSI_CLR;
			SPI_SCLK_CLR;
			SPI_SCLK_SET;
			Data <<= 1;
		}
		SPI_CS_SET;
	}
}

static void LCD_WR_REG(u8 data)
{
	LCD_RS_CLR;
	SPIv_WriteData(data);
}

static void LCD_WR_DATA(u8 data)
{
	LCD_RS_SET;
	SPIv_WriteData(data);
}

static void LCD_WriteReg(u8 LCD_Reg, u16 LCD_RegValue)
{
	LCD_WR_REG(LCD_Reg);
	LCD_WR_DATA(LCD_RegValue);
}

static void LCD_WriteRAM_Prepare(void)
{
	LCD_WR_REG(lcddev.wramcmd);
}

static void Lcd_WriteData_16Bit(u16 Data)
{
	LCD_RS_SET;
	SPIv_WriteData(Data >> 8);
	SPIv_WriteData(Data);
}


static void LCD_RESET(void)
{
	LCD_RST_CLR;
	msleep(20);	
	LCD_RST_SET;
	msleep(20);
}

static void LCD_GPIOInit(void)
{
	lcd_gpio_set_output(spi_ili9341dev.spi_dc, 1);
	lcd_gpio_set_output(spi_ili9341dev.lcd_reset_num, 1);
	if (spi_ili9341dev.spi_devpath == NULL) {
		lcd_gpio_set_output(spi_ili9341dev.spi_clk_num, 1);
		lcd_gpio_set_output(spi_ili9341dev.spi_mosi_num, 1);
	}
	lcd_gpio_set_output(spi_ili9341dev.spi_backlight, 1);
	lcd_gpio_set_output(spi_ili9341dev.spi_cs, 1);
	gpio_configure(spi_ili9341dev.spi_cs, GPIO_DIR_OUTPUT);
	gpio_configure(spi_ili9341dev.spi_dc, GPIO_DIR_OUTPUT);
	gpio_configure(spi_ili9341dev.lcd_reset_num, GPIO_DIR_OUTPUT);
	if (spi_ili9341dev.spi_devpath == NULL) {
		gpio_configure(spi_ili9341dev.spi_clk_num, GPIO_DIR_OUTPUT);
		gpio_configure(spi_ili9341dev.spi_mosi_num, GPIO_DIR_OUTPUT);
	}
	gpio_configure(spi_ili9341dev.spi_backlight, GPIO_DIR_OUTPUT);
}

static void LCD_SetWindows(u16 xStar, u16 yStar, u16 xEnd, u16 yEnd)
{
	LCD_WR_REG(lcddev.setxcmd);
	LCD_WR_DATA((xStar + lcddev.xoffset) >> 8);
	LCD_WR_DATA(xStar + lcddev.xoffset);
	LCD_WR_DATA((xEnd + lcddev.xoffset) >> 8);
	LCD_WR_DATA(xEnd + lcddev.xoffset);

	LCD_WR_REG(lcddev.setycmd);
	LCD_WR_DATA((yStar + lcddev.yoffset) >> 8);
	LCD_WR_DATA(yStar + lcddev.yoffset);
	LCD_WR_DATA((yEnd + lcddev.yoffset) >> 8);
	LCD_WR_DATA(yEnd + lcddev.yoffset);

	LCD_WriteRAM_Prepare();
}

static void LCD_Clear(u16 Color)
{
	unsigned int i, m;
	LCD_SetWindows(0, 0, lcddev.width - 1, lcddev.height - 1);
	LCD_RS_SET;
	for (i = 0; i < lcddev.height; i++) {
		for (m = 0; m < lcddev.width; m++) {
			SPIv_WriteData(Color >> 8);
			SPIv_WriteData(Color);
		}
	}
}

static void LCD_SetCursor(u16 Xpos, u16 Ypos)
{
	LCD_SetWindows(Xpos, Ypos, Xpos, Ypos);
}

static void LCD_DrawPoint(u16 x, u16 y)
{
	LCD_SetCursor(x, y);
	Lcd_WriteData_16Bit(POINT_COLOR);
}

static int spi_ili9341_write_data_u8(u8 *cmd, u32 len)
{
	LCD_RS_SET;
	if (spi_ili9341dev.spi_devpath) {
		lcd_spi_dev_write(cmd, len);
	} else {
		while (len--) {
			SPIv_WriteData(*cmd++);
		}
	}
	return 0;
}

static int spi_ili9341_set_area(struct hc_lcd_area *area)
{
	LCD_SetWindows(area->xStart, area->yStart, area->xEnd, area->yEnd);
}

static int spi_ili9341_set_drawpoint(struct hc_lcd_drawpoint *pos)
{
	LCD_SetCursor(pos->x, pos->y);
	Lcd_WriteData_16Bit((u16)pos->color);
}

static int LCD_direction(lcd_rotate_type_e direction)
{
	lcddev.setxcmd = 0x2A;
	lcddev.setycmd = 0x2B;
	lcddev.wramcmd = 0x2C;
	switch (direction) {
	case 0:
		lcddev.width = LCD_W;
		lcddev.height = LCD_H;
		lcddev.xoffset = 0;
		lcddev.yoffset = 0;
		// LCD_WriteReg(0x36, 0); //BGR==1,MY==0,MX==0,MV==0
		break;
	case 1:
		lcddev.width = LCD_H;
		lcddev.height = LCD_W;
		lcddev.xoffset = 0;
		lcddev.yoffset = 0;
		// LCD_WriteReg(0x36, (1 << 6) | (1 << 5)); //BGR==1,MY==1,MX==0,MV==1
		break;
	case 2:
		lcddev.width = LCD_W;
		lcddev.height = LCD_H;
		lcddev.xoffset = 0;
		lcddev.yoffset = 80;
		// LCD_WriteReg(0x36, (1 << 6) | (1 << 7)); //BGR==1,MY==0,MX==0,MV==0
		break;
	case 3:
		lcddev.width = LCD_H;
		lcddev.height = LCD_W;
		lcddev.xoffset = 80;
		lcddev.yoffset = 0;
		// LCD_WriteReg(0x36, (1 << 7) | (1 << 5)); //BGR==1,MY==1,MX==0,MV==1
		break;
	default:
		break;
	}
}

static void LCD_Init(void)
{
	printf("%s %d\n", __func__, __LINE__);
	LCD_GPIOInit();
	LCD_RESET();
	LCD_WR_REG(0x11);  
	LCD_WR_DATA(0x00); 

	LCD_WR_REG(0xCF);  
	LCD_WR_DATA(0X00); 
	LCD_WR_DATA(0XC1); 
	LCD_WR_DATA(0X30);

	LCD_WR_REG(0xED);  
	LCD_WR_DATA(0X64); 
	LCD_WR_DATA(0X03); 
	LCD_WR_DATA(0X12);
	LCD_WR_DATA(0X81);

	LCD_WR_REG(0xE8);  
	LCD_WR_DATA(0X85); 
	LCD_WR_DATA(0X11); 
	LCD_WR_DATA(0X78);

	LCD_WR_REG(0xF6);  
	LCD_WR_DATA(0X01); 
	LCD_WR_DATA(0X30); 
	LCD_WR_DATA(0X00);

	LCD_WR_REG(0xCB);  
	LCD_WR_DATA(0X39); 
	LCD_WR_DATA(0X2C); 
	LCD_WR_DATA(0X00);
	LCD_WR_DATA(0X34);
	LCD_WR_DATA(0X05);

	LCD_WR_REG(0xF7);  
	LCD_WR_DATA(0X20); 

	LCD_WR_REG(0xEA);  
	LCD_WR_DATA(0X00); 
	LCD_WR_DATA(0X00); 

	LCD_WR_REG(0xC0);  
	LCD_WR_DATA(0X20); 

	LCD_WR_REG(0xC1);  
	LCD_WR_DATA(0X11); 

	LCD_WR_REG(0xC5);  
	LCD_WR_DATA(0X31); 
	LCD_WR_DATA(0X3C); 

	LCD_WR_REG(0xC7);  
	LCD_WR_DATA(0XA9); 

	LCD_WR_REG(0x3A);  
	LCD_WR_DATA(0X55); 
	
	LCD_WR_REG(0x36);  
	LCD_WR_DATA(0x48);

	LCD_WR_REG(0xB1);  
	LCD_WR_DATA(0X00); 
	LCD_WR_DATA(0X10); 

	LCD_WR_REG(0xB4);  
	LCD_WR_DATA(0X00); 
	LCD_WR_DATA(0X00); 

	LCD_WR_REG(0xF2);  
	LCD_WR_DATA(0X00); 

	LCD_WR_REG(0x26);  
	LCD_WR_DATA(0X01); 

	LCD_WR_REG(0xE0);  
	LCD_WR_DATA(0X0F); 
	LCD_WR_DATA(0X17); 
	LCD_WR_DATA(0X14); 
	LCD_WR_DATA(0X09); 
	LCD_WR_DATA(0X0C); 
	LCD_WR_DATA(0X06); 
	LCD_WR_DATA(0X43); 
	LCD_WR_DATA(0X75); 
	LCD_WR_DATA(0X36); 
	LCD_WR_DATA(0X08); 
	LCD_WR_DATA(0X13); 
	LCD_WR_DATA(0X05); 
	LCD_WR_DATA(0X10); 
	LCD_WR_DATA(0X0B); 
	LCD_WR_DATA(0X08); 
	LCD_WR_REG(0xE1);  
	LCD_WR_DATA(0X00); 
	LCD_WR_DATA(0X1F); 
	LCD_WR_DATA(0X23); 
	LCD_WR_DATA(0X03); 
	LCD_WR_DATA(0X0E); 
	LCD_WR_DATA(0X04); 
	LCD_WR_DATA(0X39); 
	LCD_WR_DATA(0X25); 
	LCD_WR_DATA(0X4D); 
	LCD_WR_DATA(0X06); 
	LCD_WR_DATA(0X0D); 
	LCD_WR_DATA(0X0B); 
	LCD_WR_DATA(0X33); 
	LCD_WR_DATA(0X37); 
	LCD_WR_DATA(0X0F); 
	LCD_WR_REG(0x29); 
	LCD_direction(USE_HORIZONTAL);
	LCD_LED;
	msleep(120);
	// LCD_Clear(WHITE);
	// msleep(1000);
	// LCD_Clear(BLUE);
}

static int spi_ili9341_display_init(void)
{
	LCD_Init();
	return 0;
}

static struct lcd_map_list spi_ili9341_map = {
	.map = {
		.lcd_init = spi_ili9341_display_init,
		.lcd_write_data_u8 = spi_ili9341_write_data_u8,
		.lcd_set_area = spi_ili9341_set_area,
		.lcd_draw_point = spi_ili9341_set_drawpoint,
		.name = "lcd-spi_ili9341",
	}
};

static int spi_ili9341_probe(const char *node)
{
	int np = 0;
	int fd = 0;
	np = fdt_node_probe_by_path(node);
	if(np < 0){
		goto error;
	}
	
#if 1
	spi_ili9341dev.spi_backlight = PINPAD_INVALID;//PINPAD_B17;
	spi_ili9341dev.spi_dc = PINPAD_INVALID;//PINPAD_B18;
	spi_ili9341dev.lcd_reset_num = PINPAD_INVALID;//PINPAD_B06;
	spi_ili9341dev.spi_clk_num = PINPAD_INVALID;//PINPAD_B13;
	spi_ili9341dev.spi_mosi_num = PINPAD_INVALID;//PINPAD_B12;
	spi_ili9341dev.spi_cs = PINPAD_INVALID;
#endif

	fdt_get_property_u_32_index(np, "reset", 0, &spi_ili9341dev.lcd_reset_num);
	fdt_get_property_u_32_index(np, "spi-gpio-sck", 0, &spi_ili9341dev.spi_clk_num);
	fdt_get_property_u_32_index(np, "spi-gpio-mosi", 0, &spi_ili9341dev.spi_mosi_num);
	fdt_get_property_u_32_index(np, "spi-gpio-dc", 0, &spi_ili9341dev.spi_dc);
	fdt_get_property_u_32_index(np, "spi-gpio-cs", 0, &spi_ili9341dev.spi_cs);
	fdt_get_property_string_index(np, "spi-devpath", 0, &spi_ili9341dev.spi_devpath);

	if (spi_ili9341dev.spi_devpath != NULL) {
		fd = open(spi_ili9341dev.spi_devpath, O_RDWR);
		if (fd < 0) {
			log_e("fd open error devpath = %s\n", spi_ili9341dev.spi_devpath);
			goto error;
		}
		close(fd);
	}

	int default_off = fdt_property_read_bool(np, "default-off");
	if(default_off ==0)
		spi_ili9341_display_init();

	spi_ili9341_map.map.default_off_val = default_off;

	lcd_map_register(&spi_ili9341_map);

error:
	return 0;
}

static int spi_ili9341_init(void)
{
	spi_ili9341_probe("/hcrtos/lcd-spi_ili9341");
	return 0;
}

module_driver(spi_ili9341, spi_ili9341_init, NULL, 2)
