#define LOG_TAG "lcd_dsi0"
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
#include "../lcd_main.h"
/*
*	TIME: 2024 11 15
	lcd-dsi0-9608a {
		
		jd9168v2dev.lcd_reset_num
		default-off;
		status = "okay";
	};
	lcd{
		lcd-map-name = "lcd-dsi0-9608a";
		default-off;
		status = "okay";
	};
*/
#define MIPIDEV_PATH  "/dev/mipi"
static int lcd_reset_num = PINPAD_INVALID;
static void lcd_reset(void)
{
	if (lcd_reset_num != PINPAD_INVALID) {
		lcd_gpio_set_output(lcd_reset_num, 0);
		usleep(120 * 1000);
		lcd_gpio_set_output(lcd_reset_num, 1);
		usleep(120 * 1000);
	}
}

static int dsi0_display_init(void)
{
	int fd = -1;
	lcd_reset();
	fd = open(MIPIDEV_PATH, O_RDWR);
	if (fd < 0) {
		log_e("open %s failed, ret=%d\n", MIPIDEV_PATH, fd);
		return -1;
	}
	ioctl(fd, MIPI_DSI_TIMING_INIT, NULL);
	usleep(120 * 1000);
	ioctl(fd, MIPI_DSI_SET_OFF, NULL);
	ioctl(fd, MIPI_DSI_SEND_DCS_INIT_SEQUENCE, NULL);
	ioctl(fd, MIPI_DSI_SET_ON, NULL);
	close(fd);
	return 0;
}

static struct lcd_map_list dsi0_9608a_map = { .map = {
						      .lcd_init = dsi0_display_init,
						      .name = "lcd-dsi0-9608a",
					      } };

static int dsi0_9608a_probe(const char *node)
{
	int np = fdt_node_probe_by_path(node);

	if (np < 0) {
		goto error;
	}

	fdt_get_property_u_32_index(np, "reset", 0, &lcd_reset_num);

	int default_off = fdt_property_read_bool(np, "default-off");

	if (default_off == 0)
		dsi0_display_init();

	dsi0_9608a_map.map.default_off_val = 0;
	lcd_map_register(&dsi0_9608a_map);
error:
	return 0;
}

static int dsi0_init(void)
{
	dsi0_9608a_probe("/hcrtos/lcd-dsi0-9608a");
	return 0;
}

module_driver(dsi0, dsi0_init, NULL, 2)
