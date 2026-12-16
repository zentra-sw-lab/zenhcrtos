#define LOG_TAG "LCD_DSI0_JD9165BA"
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
 * Panel: BOE 9.0" IPS (TV090WS0-Q00 / RS090WS001-A1) with JD9165BA
 * Resolution: 1024x600, RGB888, 4-lane MIPI DSI
 *
 * 1. You need add a node to dts. eg:
 *		lcd-JD9165BA {
 *			reset = <PINPAD_L07>;
 *			default-off;
 *			status = "okay";
 *		};
 *
 *		lcd {
 *			lcd-map-name = "lcd-JD9165BA";
 *			default-off;
 *			status = "okay";
 *		};
 *
 * 2. You need to make sure that the status of the mipi: dsi0 nodes in your dts is okay 
 *		mipi: dsi0 {
 *			status = "okay";
 *		};
 *
 * Note: the lcd-map-name has the "lcd-" prefix, but the device-tree
 * node itself does not; the driver probes /hcrtos/dsi0-JD9165BA.
 */
#define MIPIDEV_PATH  "/dev/mipi"

static int lcd_reset_num = PINPAD_INVALID;

static void lcd_reset(void)
{
    if (lcd_reset_num != PINPAD_INVALID) {
        /* C311-V03 schematic: MIPI_RESET drives NPN Q3 low-side switch.
         * GPIO high -> Q3 on -> RSTB pulled low (reset active).
         * GPIO low  -> Q3 off -> RSTB pulled up to 1.8V (reset release).
         * Therefore reset is active-high.
         */
        lcd_gpio_set_output(lcd_reset_num, 1);
        usleep(120 * 1000);
        lcd_gpio_set_output(lcd_reset_num, 0);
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

static struct lcd_map_list dsi0_JD9165BA_map = {
    .map = {
        .lcd_init = dsi0_display_init,
        .name = "lcd-dsi0-JD9165BA",
    }
};

static int dsi0_JD9165BA_probe(const char *node)
{
    int np = fdt_node_probe_by_path(node);

    if (np < 0) {
        log_e("probe %s failed, np=%d\n", node, np);
        goto error;
    }

    fdt_get_property_u_32_index(np, "reset", 0, &lcd_reset_num);

    int default_off = fdt_property_read_bool(np, "default-off");

    if (default_off == 0)
        dsi0_display_init();

    dsi0_JD9165BA_map.map.default_off_val = 0;
    lcd_map_register(&dsi0_JD9165BA_map);
error:
    return 0;
}

static int dsi0_JD9165BA_init(void)
{
    dsi0_JD9165BA_probe("/hcrtos/lcd-JD9165BA");
    return 0;
}

module_driver(dsi0_JD9165BA, dsi0_JD9165BA_init, NULL, 2)
