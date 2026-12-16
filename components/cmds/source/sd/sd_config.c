#include <stdint.h>
#include <unistd.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <getopt.h>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <kernel/delay.h>
#include <linux/delay.h>
#include <kernel/lib/console.h>
#include <asm-generic/div64.h>

#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <freertos/semphr.h>
#include <freertos/queue.h>
#include <kernel/lib/console.h>

#include <hcuapi/iocbase.h>

extern void set_sd_max_clk(unsigned int max_clk);
extern void hc_set_gpio_drv(unsigned char index,unsigned char clk_drv,unsigned char data_drv);
extern void hc_get_cur_voltage(unsigned char index);
extern void hc_get_cur_voltage(unsigned char index);

static int sd_entry(int argc, char **argv)
{
	(void)argc;
	(void)argv;
	return 0;
}

static int sd_config_max_clk(int argc, char * argv[])
{
	unsigned int max_clk = 0;
	
	optind = 0;
	opterr = 0;
	optopt = 0;
	if (argc < 2) {
		printf("parameters error.\n");
		return -1;
	}
	max_clk = atoi(argv[1]);
	set_sd_max_clk(max_clk);
	return 0;
}

static int sd_config_sd_drv(int argc, char * argv[])
{
	unsigned char clk_drv = 0;
	unsigned char data_drv = 0;
	unsigned char index = 0;
	optind = 0;
	opterr = 0;
	optopt = 0;
	if (argc < 4) {
		printf("parameters error.\n");
		return -1;
	}
	index = atoi(argv[1]);
	clk_drv = atoi(argv[2]);
	data_drv = atoi(argv[3]);
	hc_set_gpio_drv(index,clk_drv,data_drv);
	return 0;
}

static int sd_get_cur_voltage(int argc, char * argv[])
{
	unsigned char clk_drv = 0;
	unsigned char data_drv = 0;
	unsigned char index = 0;
	optind = 0;
	opterr = 0;
	optopt = 0;
	if (argc < 2) {
		printf("parameters error.\n");
		return -1;
	}
	index = atoi(argv[1]);
	hc_get_cur_voltage(index);
	return 0;
}

CONSOLE_CMD(sd_config, NULL, sd_entry, CONSOLE_CMD_MODE_SELF, "enter sd config utilities")
CONSOLE_CMD(config_max_clk,"sd_config",sd_config_max_clk,CONSOLE_CMD_MODE_SELF,"config card max clk")
CONSOLE_CMD(config_sd_drv,"sd_config",sd_config_sd_drv,CONSOLE_CMD_MODE_SELF,"config sd gpio drv:config_sd_drv index clk_drv data_drv")
CONSOLE_CMD(get_cur_vol,"sd_config",sd_get_cur_voltage,CONSOLE_CMD_MODE_SELF,"get sd cur voltage")

