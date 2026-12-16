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
*	TIME: 2025 07 12
	 dsi0-ks90fh-t90i30s-g01 {
		status = "okay";
	};
*/
#define MIPIDEV_PATH  "/dev/mipi"

static int dsi0_ks90fh_t90i030s_g01_display_init(void)
{
	int fb = 0;
	printf("%s %d \n",__func__,__LINE__);
	fb = open(MIPIDEV_PATH, O_RDWR);
	if (fb < 0) {
		log_e("open %s failed, ret=%d\n", MIPIDEV_PATH, fb);
		return -1;
	}
	ioctl(fb, MIPI_DSI_INIT, NULL);
	close(fb);
	return 0;
}


static int dsi0_ks90fh_t90i030s_g01_probe(const char *node)
{
	int np = fdt_node_probe_by_path(node);

	if (np < 0) {
		goto error;
	}

	dsi0_ks90fh_t90i030s_g01_display_init();
error:
	return 0;
}

static int dsi0_ks90fh_t90i030s_g01_init(void)
{
	dsi0_ks90fh_t90i030s_g01_probe("/hcrtos/dsi0-ks90fh-t90i30s-g01");
	return 0;
}

module_driver(dsi0, dsi0_ks90fh_t90i030s_g01_init, NULL, 2)
