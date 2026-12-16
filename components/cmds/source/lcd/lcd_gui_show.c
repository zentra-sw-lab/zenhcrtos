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
#include <kernel/lib/console.h>
#include "lcd_gui.h"
#include <hcuapi/fb.h>
#include <kernel/fb.h>
#include <kernel/lib/fdt_api.h>
#include <kernel/lib/libfdt/libfdt.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <hcuapi/dis.h>

struct lcd_printf_info_t
{
	int x;
	int y;
	int bc;
	int fc;
	int mode;
	int size;
};
static struct lcd_printf_info_t lcd_printf_info = {0,0, LCD_WHITE, LCD_BLUE, 0, 16};
static struct hc_lcd_area lcd_area = {0, 240, 0, 240};

static int lcd_int_cb(int argc, char *argv[])
{
	lcd_area.xEnd = lcd_get_screen_width();
	lcd_area.yEnd = lcd_get_screen_height();

	lcd_init();

	lcd_clear(lcd_area, LCD_WHITE);
	lcd_printf(10,60,"8X16:abcde01234");
	lcd_printf(10,76,"8X16:ABCDE01234");
	lcd_printf(10,92,"8X16:%06d %06x", 100, 1000);
	lcd_printf(10,160,"16X16:中英测试--%s%d%%", "hichip", 12);
}

static int lcd_test_enter(int argc, char *argv[])
{
	return 0;
}

static void lcd_print_usage(const char *prog)
{
		printf("Usage: %s \n", prog);
		puts(	"  -d --num		set lcd_printf_info num\n"
				"  -s --str		set lcd_printf_info character string\n"
				"  -x --xpos	set lcd_printf_info xpos\n"
				"  -y --ypos	set lcd_printf_info ypos\n"
				"  -B --bc		set lcd_printf_info background color\n"
				"  -F --fc		set lcd_printf_info front color\n"
				"  -M --mode	set lcd_printf_info mode\n"
				"  -S --size	set lcd_printf_info size\n"
				"eg: characters -d 10 -s helloworld -x 0 -y 0"
		);
}

static int lcd_show_characters(int argc, char *argv[])
{
	int fb = 0;
	char * str = NULL;
	int num = 0;
	static const struct option lopts[] = {
			{ "str",		1, 0, 's' },
			{ "num",		1, 0, 'd' },
			{ "xpos",		1, 0, 'x' },
			{ "ypos",		1, 0, 'y' },
			{ "bc",			1, 0, 'B' },
			{ "fc",			1, 0, 'F' },
			{ "mode",		1, 0, 'M' },
			{ "size",		1, 0, 'S' },
			{ "help",		1, 0, 'h' },
			{ "NULL",		0, 0, 0 },
		};

	opterr = 0;
	optind = 0;
	while (1) {
		int c;

		c = getopt_long(argc, argv, "d:s:x:y:B:F:M:S:h", lopts, NULL);
		if (c == -1) {
			break;
		}

		switch(c) {
		case 'd':
			num = atoi((const char*)optarg);
			break;
		case 's':
			str = optarg;
			break;
		case 'x':
			lcd_printf_info.x = atoi((const char*)optarg);
			break;
		case 'y':
			lcd_printf_info.y = atoi((const char*)optarg);
			break;
		case 'B':
			lcd_printf_info.bc = atoi((const char*)optarg);
			break;
		case 'F':
			lcd_printf_info.fc = atoi((const char*)optarg);
			break;
		case 'M':
			lcd_printf_info.mode = atoi((const char*)optarg);
			break;
		case 'S':
			lcd_printf_info.size = atoi((const char*)optarg);
			break;
		case 'h':
			lcd_print_usage(argv[0]);
			break;
		default:
			lcd_print_usage(argv[0]);
			return -1;
		}
	}
	printf("%s %d\n", __func__, __LINE__);

	lcd_printf(lcd_printf_info.x,lcd_printf_info.y,"%B%F%M%Sentered: %s %06d %06x", lcd_printf_info.bc, lcd_printf_info.fc, lcd_printf_info.mode, lcd_printf_info.size, str, num, num);

	return 0;
}


static void lcd_clear_print_usage(const char *prog)
{
		printf("Usage: %s \n", prog);
		puts(	"  -c --num		set lcd 16 base clear color\n"
				"  -d --num		set lcd 10 base clear color\n"
				"  -x --xStart	set lcd_printf_info xStart\n"
				"  -X --xEnd	set lcd_printf_info xEnd\n"
				"  -y --yStart	set lcd_printf_info yStart\n"
				"  -Y --yEnd	set lcd_printf_info yEnd\n"
				"eg: clear -c 0xffffff"
		);
}

static int lcd_show_clear(int argc, char *argv[])
{
	int color = 0;
	
	static const struct option lopts[] = {
			{ "ten_color",		1, 0, 'd' },
			{ "color",		1, 0, 'c' },
			{ "xStart",		1, 0, 'x' },
			{ "xEnd",		1, 0, 'y' },
			{ "yStart",		1, 0, 'X' },
			{ "yEnd",		1, 0, 'Y' },
			{ "NULL",		0, 0, 0 },
		};

	opterr = 0;
	optind = 0;
	while (1) {
		int c;

		c = getopt_long(argc, argv, "d:c:x:y:X:Y:h", lopts, NULL);
		if (c == -1) {
			break;
		}

		switch(c) {
		case 'd':
			color = atoi((const char*)optarg);
			break;
		case 'c':
			sscanf(optarg, "%x", &color);
			break;
		case 'x':
			lcd_area.xStart = atoi((const char*)optarg);
			break;
		case 'y':
			lcd_area.yStart = atoi((const char*)optarg);
			break;
		case 'X':
			lcd_area.xEnd = atoi((const char*)optarg);
			break;
		case 'Y':
			lcd_area.yEnd = atoi((const char*)optarg);
			break;
		case 'h':
			lcd_clear_print_usage(argv[0]);
			break;
		default:
			lcd_clear_print_usage(argv[0]);
			return -1;
		}
	}
	lcd_clear(lcd_area, color);
	printf("x1: %d y1: %d x2: %d x2: %d color = %d\n", lcd_area.xStart, lcd_area.yStart, lcd_area.xEnd, lcd_area.yEnd, color);
	return 0;
}

CONSOLE_CMD(ui_show, NULL, lcd_test_enter, CONSOLE_CMD_MODE_SELF, "enter spi ui show test")
CONSOLE_CMD(init, "ui_show", lcd_int_cb, CONSOLE_CMD_MODE_SELF, "eg: init")
CONSOLE_CMD(characters, "ui_show", lcd_show_characters, CONSOLE_CMD_MODE_SELF, "eg: characters -h")
CONSOLE_CMD(clear, "ui_show", lcd_show_clear, CONSOLE_CMD_MODE_SELF, "eg: clear -h")
