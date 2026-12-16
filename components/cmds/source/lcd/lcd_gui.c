#include <stdlib.h>
#include <unistd.h>
#include <poll.h>
#include <stdio.h>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <string.h>
#include <kernel/delay.h>
#include <getopt.h>
#include <dt-bindings/gpio/gpio.h>
#include <stdarg.h>
#include "FONT.H"
#include "lcd_gui.h"

#define LCD_W 240
#define LCD_H 240
#define LCD_PRINTF_BUF_MAX 50

#define LCD_RGB_565 1
#define LCD_RGB_TYPE LCD_RGB_565
#if LCD_RGB_TYPE == LCD_RGB_565
#define LCD_BUF_LEN 2
#else
#define LCD_BUF_LEN 2
#endif

#define LCDDEV_PATH  "/dev/lcddev"

struct pos {
	int x;
	int y;
};

static unsigned short POINT_COLOR = 0x0000;//Background
static unsigned char str_buf[LCD_W * LCD_H * LCD_BUF_LEN];

static void LCD_SetWindows(unsigned short xStar, unsigned short yStar, unsigned short xEnd, unsigned short yEnd)
{
	int fd = 0;
	struct hc_lcd_area area = {};

	area.xStart = xStar;
	area.yStart = yStar;
	area.xEnd = xEnd;
	area.yEnd = yEnd;
	fd = open(LCDDEV_PATH, O_RDWR);
	if (fd < 0) {
		printf("open %s failed, ret=%d\n", LCDDEV_PATH, fd);
		return;
	}
	ioctl(fd, LCD_SET_AREA, &area);
	close(fd);
}

static void LCD_DrawPoint(unsigned short x,unsigned short y)
{
	int fd = 0;
	struct hc_lcd_drawpoint point = {};

	point.x = x;
	point.y = y;
	point.color = POINT_COLOR;
	fd = open(LCDDEV_PATH, O_RDWR);
	if (fd < 0) {
		printf("open %s failed, ret=%d\n", LCDDEV_PATH, fd);
		return;
	}
	ioctl(fd, LCD_DRAW_POINT, &point);
	close(fd);
}

static void Lcd_WriteData_16Bit(unsigned short Data)
{
	int fd = 0;
	unsigned char str_buf[2] = { 0 };
	str_buf[0] = Data >> 8;
	str_buf[1] = Data;
	fd = open(LCDDEV_PATH, O_RDWR);
	if (fd) {
		write(fd, str_buf, 2);
		close(fd);
	}
}

static struct pos LCD_ShowChar(unsigned short x, unsigned short y, unsigned short fc, unsigned short bc, unsigned char num, unsigned char size, unsigned char mode)
{
	unsigned char temp = 0;
	unsigned char pos = 0, t = 0;
	unsigned short colortemp = POINT_COLOR;
	struct pos ret_pos = { 0 };
	num = num - ' ';
	LCD_SetWindows(x, y, x + size / 2 - 1, y + size - 1);
	if (!mode) {
		for (pos = 0; pos < size; pos++) {
			if (size == 12)
				temp = asc2_1206[num][pos];
			else if (size == 16)
				temp = asc2_1608[num][pos];
			for (t = 0; t < size / 2; t++) {
				if (temp & 0x01)
					Lcd_WriteData_16Bit(fc);
				else
					Lcd_WriteData_16Bit(bc);
				temp >>= 1;
			}
		}
	} else {
		for (pos = 0; pos < size; pos++) {
			if (size == 12)
				temp = asc2_1206[num][pos];
			else if (size == 16)
				temp = asc2_1608[num][pos];
			for (t = 0; t < size / 2; t++) {
				POINT_COLOR = fc;
				if (temp & 0x01)
					LCD_DrawPoint(x + t, y + pos);
				temp >>= 1;
			}
		}
	}
	POINT_COLOR = colortemp;
	LCD_SetWindows(0, 0, LCD_W - 1, LCD_H - 1);
	ret_pos.y = y;
	ret_pos.x = x + size / 2;
	return ret_pos;
}

static int GUI_DrawFont16(unsigned short x, unsigned short y, unsigned short fc, unsigned short bc, const unsigned char *s,unsigned char mode)
{
	unsigned char i, j;
	unsigned short k;
	unsigned short HZnum;
	unsigned short x0 = x;
	HZnum = sizeof(tfont16) / sizeof(typFNT_GB16);

	for (k = 0; k < HZnum; k++) {
		if ((tfont16[k].Index[0] == *(s)) &&
		    (tfont16[k].Index[1] == *(s + 1))) {
			LCD_SetWindows(x, y, x + 16 - 1, y + 16 - 1);
			for (i = 0; i < 16 * 2; i++) {
				for (j = 0; j < 8; j++) {
					if (!mode) {
						if (tfont16[k].Msk[i] & (0x80 >> j))
							Lcd_WriteData_16Bit(fc);
						else
							Lcd_WriteData_16Bit(bc);
					} else {
						POINT_COLOR = fc;
						if (tfont16[k].Msk[i] & (0x80 >> j))
							LCD_DrawPoint(x, y);
						x++;
						if ((x - x0) == 16) {
							x = x0;
							y++;
							break;
						}
					}
				}
			}
		}
		continue;
	}

	LCD_SetWindows(0, 0, LCD_W - 1, LCD_H - 1);
	return x + 16;
}

static struct pos Show_Str(unsigned short x, unsigned short y, unsigned short fc, unsigned short bc, unsigned char *str,unsigned char size,unsigned char mode)
{
	unsigned short x0 = x;
	unsigned char bHz = 0;
	struct pos pos_val= {0};
	
	while (*str != 0)
	{
		if (!bHz) {
			if (x > (LCD_W - size / 2) || y > (LCD_H - size))
			{
				pos_val.x = x;
				pos_val.y = y;
				return pos_val;
			}
			if (*str > 0x80)
				bHz = 1;
			else
			{
				if (*str == 0x0D)
				{
					y += size;
					x = x0;
					str++;
				} else {
					if (size > 16)
					{
						LCD_ShowChar(x, y, fc, bc, *str, 16, mode);
						x += 8;
					} else {
						LCD_ShowChar(x, y, fc, bc, *str, size, mode);
						x += size / 2;
					}
				}
				str++;
			}
		} else
		{
			if (x > (LCD_W - size) || y > (LCD_H - size))
			{
				pos_val.x = x;
				pos_val.y = y;
				return pos_val;
			}
			bHz = 0;
			GUI_DrawFont16(x, y, fc, bc, str, mode);
			str += 3;
			x += size;
		}
	}
	pos_val.x = x;
	pos_val.y = y;
	return pos_val;
}

static void *memset16(void *s, int c, size_t n) {
	unsigned short *p = s;
	while (n--) {
		*p++ = c;
	}
	return s;
}

void lcd_clear(struct hc_lcd_area area, unsigned short Color)
{
	int fd = 0;

	memset16(str_buf, (Color>>8) | ((Color & 0xff) <<8), (LCD_W * LCD_H));
	LCD_SetWindows(area.xStart, area.yStart, area.xEnd, area.yEnd);
	fd = open(LCDDEV_PATH, O_RDWR);
	if(fd)
	{
		write(fd, str_buf, LCD_W * LCD_H * LCD_BUF_LEN);
		close(fd);
	}
}

void lcd_printf(unsigned short x, unsigned short y, const char *format, ...)
{
	va_list args;
	unsigned short x0 = x;
	unsigned char bHz = 0;
	unsigned short size = 16;
	unsigned short bc = LCD_WHITE;
	unsigned short fc = LCD_BLUE;
	unsigned short mode = 0;
	char buf[LCD_PRINTF_BUF_MAX] = { 0 };
	char default_buf[LCD_PRINTF_BUF_MAX] = { 0 };
	int len = 0;
	int value = 0;
	struct pos pos_val = { 0 };
	char *str = NULL;
	char character = 0;
	char padding_char = 0;
	int bitwidth = 0;

	va_start(args, format);
	while (*format != '\0') {
		if (*format != '%') {
			if (!bHz) {
				if (x > (LCD_W - size / 2) || y > (LCD_H - size))
					return;
				if (*format < 0)
					bHz = 1;
				else {
					if (*format == 0x0D) {
						y += size;
						x = x0;
						format++;
					} else {
						if (size > 16) {
							pos_val = LCD_ShowChar(x, y, fc, bc, *format, 16, mode);
							x = pos_val.x;
							y = pos_val.y;
						} else {
							pos_val = LCD_ShowChar(x, y, fc, bc, *format, size, mode);
							x = pos_val.x;
							y = pos_val.y;
						}
					}
					format++;
				}
			}else {
				if (x > (LCD_W - size) || y > (LCD_H - size))
					return;
				bHz = 0;
				x = GUI_DrawFont16(x, y, fc, bc, format, mode);
				format += 3;
			}
		}
		else {
again:
			switch (*(format + 1)) {
				case 'd':
					value = va_arg(args, int);
					memset(buf, 0 , LCD_PRINTF_BUF_MAX);
					memset(default_buf, 0, LCD_PRINTF_BUF_MAX);

					if(bitwidth == 0)
						sprintf(buf, "%d", value);
					else {
						sprintf(default_buf, "%%%c*%dd", padding_char, bitwidth);
						sprintf(buf, default_buf, bitwidth, value);
					}
					pos_val = Show_Str(x, y, fc, bc, buf, size, mode);
					x = pos_val.x;
					y = pos_val.y;
					break;
				case 'x':
					value = va_arg(args, int);
					memset(buf, 0 , LCD_PRINTF_BUF_MAX);
					memset(default_buf, 0, LCD_PRINTF_BUF_MAX);
					if(bitwidth == 0)
						sprintf(buf, "%x", value);
					else{
						sprintf(default_buf, "%%%c*%dx", padding_char, bitwidth);
						sprintf(buf, default_buf, bitwidth, value);
					}
					pos_val = Show_Str(x, y, fc, bc, buf, size, mode);
					x = pos_val.x;
					y = pos_val.y;
					break;
				case 's':
					str = va_arg(args, char*);
					if(str != NULL)
					{
						pos_val = Show_Str(x, y, fc, bc, str, size, mode);
						x = pos_val.x;
						y = pos_val.y;
					}
					break;
				case 'B':
					bc = va_arg(args, int);
					break;
				case 'F':
					fc = va_arg(args, int);
					break;
				case 'M':
					mode = va_arg(args, int);
					break;
				case 'S':
					size = va_arg(args, int);
					break;
				case '%': 
					pos_val = Show_Str(x, y, fc, bc, "%", size, mode);
					x = pos_val.x;
					y = pos_val.y;
					break;
				default:
					character = *(format + 2);
					if(character >= '0' && character <= '9')
					{
						padding_char = *(format + 1);
						memset(default_buf, 0, LCD_PRINTF_BUF_MAX);
						for(int i = 0; i < LCD_PRINTF_BUF_MAX - 1; i++)
						{
							character = *(format + 2);
							if(character>= '0' && character <= '9')
							{
								format++;
								default_buf[i] = character;
							}
							else if(character == 'x' || character == 'd')
							{
								format++;
								bitwidth = atoi((const char*)default_buf);
								goto again;
							}
						}
					}
					padding_char = 0;
					bitwidth = 0;
					break;
			}
			format += 2;
		}
	}

	va_end(args);
}

int lcd_init(void)
{
	int fd = 0;
	fd = open(LCDDEV_PATH, O_RDWR);
	if (fd < 0) {
		printf("open %s failed, ret=%d\n", LCDDEV_PATH, fd);
		return -1;
	}
	ioctl(fd, LCD_INIT, NULL);
	close(fd);
	return 0;
}

int lcd_get_screen_width(void)
{
	return LCD_W;
}

int lcd_get_screen_height(void)
{
	return LCD_H;
}
