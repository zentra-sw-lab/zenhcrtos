#ifndef _LCD_GUI_H_
#define _LCD_GUI_H_
#include <hcuapi/lcd.h>

#define LCD_WHITE 0xFFFF
#define LCD_BLACK 0x0000
#define LCD_RED 0xF800
#define LCD_GREEN 0x07E0
#define LCD_BLUE 0x001F

int lcd_init(void);
void lcd_printf(unsigned short x, unsigned short y, const char *format, ...);
void lcd_clear(struct hc_lcd_area area, unsigned short Color);
int lcd_get_screen_width(void);
int lcd_get_screen_height(void);
#endif
