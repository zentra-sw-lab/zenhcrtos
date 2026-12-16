#define LOG_TAG "LCD_DSI0_JD9365DA"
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
The function of this file is to set the mipi screen JD9365DA rotation
but you need to do this in advance like :
    1. You need add a node to dts. eg：
    lcd{
        lcd-map-name = "lcd-JD9365DA";
        default-off; 
        status = "okay";
    };

2. You need to make sure that the status of the mipi: dsi0 nodes in your dts is okay 
    mipi: dsi0 {
        status = "okay";
    };
*/

static int JD9365DA_rorate(lcd_rotate_type_e dir);
#define MIPIDEV_PATH  "/dev/mipi"

static struct lcd_map_list JD9365DA_map = {
    .map = {
        .lcd_rorate = JD9365DA_rorate,
        .name = "lcd-JD9365DA",
    }
};

static int JD9365DA_dsi0_probe(const char *node)
{
    int np = fdt_node_probe_by_path(node);
    if (np < 0) {
        goto error;
    }
    lcd_map_register(&JD9365DA_map);
error:
    return 0;
}

static int JD9365DA_write_rotate_data(unsigned char data)
{
    int fd = 0;
    unsigned long arg = 0;
    fd = open(MIPIDEV_PATH, O_RDWR);
    if (fd < 0) {
        log_e("open %s failed, ret=%d\n", MIPIDEV_PATH, fd);
        return -1;
    }
    struct hc_dcs_cmds cmds = {
        .count = 5 ,
        .packet = {0x15,0x00,0x02,0x36,0x00}
    };
    cmds.packet[4] = data;
    arg = (unsigned long)&cmds;
    ioctl(fd, MIPI_DSI_SET_ON, NULL);
    ioctl(fd, MIPI_DSI_SEND_DCS_CMDS, arg);
    close(fd);
}

static int JD9365DA_rorate(lcd_rotate_type_e dir)
{
    unsigned char data =0x00;
    log_d("dir = %d\n",dir);
    switch(dir) {
        case LCD_ROTATE_0:
            data = 0x00;
            break;
        case LCD_H_MIRROR:
            data = 0x80;
            break;
        case LCD_ROTATE_180:
            data = 0xc0;
            break;
        case LCD_V_MIRROR:
            data = 0x40;
            break;
    }
    JD9365DA_write_rotate_data(data);
    return 0;
}

static int JD9365DA_dsi0_init(void)
{
    JD9365DA_dsi0_probe("/hcrtos/dsi0");
    return 0;
}

module_driver(JD9365DA, JD9365DA_dsi0_init, NULL, 1)
