#include <stdlib.h>
#include <unistd.h>
#include <poll.h>
#include <stdio.h>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <kernel/lib/console.h>
#include <string.h>
#include <hcuapi/lvds.h>
#include <hcuapi/gpio.h>
#include <kernel/delay.h>
#include <getopt.h>
#include <dt-bindings/gpio/gpio.h>
#include <kernel/lib/fdt_api.h>


static int color_test_enter(int argc, char *argv[])
{
	return 0;
}

static int get_de_mode(void)
{
	static unsigned int de_4kwork = 0;
	static int on_work = 0;
	int np = 0;
	if(on_work == 0)
	{
		np = fdt_get_node_offset_by_path( "/hcrtos/de-engine");
		if (np < 0) {
			printf("Get error /hcrtos/de-engine/\n");
			return -1;
		}
		on_work = 1;
		fdt_get_property_u_32_index(np, "de4k-output", 0, &de_4kwork);
	}
	
	return de_4kwork;

}

#if defined(CONFIG_SOC_HC15XX)
static void color_start(void)
{
	REG32_SET_BIT(0xb8808080, BIT(21));
	REG32_SET_BIT(0xb8808084, BIT(21));
	REG32_CLR_BIT(0xb8808000, BIT(2));
	REG32_SET_BIT(0xb8808000, BIT(2));
}
static void color_stop(void)
{
	REG32_CLR_BIT(0xb8808080, BIT(21));
	REG32_CLR_BIT(0xb8808084, BIT(21));
	REG32_WRITE(0xb8808000, 0x10);
	REG32_WRITE(0xb8808000, 0x15);
}
static void color_set_val(unsigned int colorVal)
{
	REG32_WRITE(0xb8808088, colorVal);
}
#elif defined(CONFIG_SOC_HC16XX)
static void color_start(void)
{
	int val = 0;
	val = get_de_mode();
	if(val == 0)
	{
		REG32_SET_BIT(0xb8808080, BIT(21));
		REG32_SET_BIT(0xb8808084, BIT(21));
		REG32_CLR_BIT(0xb8808000, BIT(2));
		REG32_SET_BIT(0xb8808000, BIT(2));
	}
	else if(val == 1)
	{
		REG32_SET_BIT(0xb883a080, BIT(21));
		REG32_SET_BIT(0xb883a084, BIT(21));
		REG32_CLR_BIT(0xb883a000, BIT(2));
		REG32_SET_BIT(0xb883a000, BIT(2));
	}
}
static void color_stop(void)
{
	int val = 0;
	val = get_de_mode();
	if(val == 0)
	{
		REG32_CLR_BIT(0xb8808080, BIT(21));
		REG32_CLR_BIT(0xb8808084, BIT(21));
		REG32_WRITE(0xb8808000, 0x10);
		REG32_WRITE(0xb8808000, 0x15);
	}
	else if(val == 1)
	{
		REG32_CLR_BIT(0xb883a080, BIT(21));
		REG32_CLR_BIT(0xb883a084, BIT(21));
		REG32_WRITE(0xb883a000, 0x10);
		REG32_WRITE(0xb883a000, 0x15);
	}
}
static void color_set_val(unsigned int colorVal)
{
	int val = 0;
	val = get_de_mode();
	if(val == 0)
		REG32_WRITE(0xb8808088, colorVal);
	else
		REG32_WRITE(0xb883a088, colorVal);
}
#elif defined(CONFIG_SOC_HC17XX)
struct color_val {
    unsigned int top_mcp_reg;
	unsigned int mcp_reg;
    unsigned int a_b_value;
    unsigned int g_r_value;
};

struct color_val defalut_color_val = {.top_mcp_reg = 0x40000001, .mcp_reg = 0x10};

static void color_start(void)
{
	defalut_color_val.top_mcp_reg = REG32_READ(0xb8808004);
	defalut_color_val.mcp_reg = REG32_READ(0xb8808400);
	defalut_color_val.g_r_value = REG32_READ(0xb8808434);
	defalut_color_val.a_b_value = REG32_READ(0xb8808438);

	REG32_WRITE(0xb8808004, 0x40000001);
	REG32_WRITE(0xb8808400, 0x10);
}

static void color_stop(void)
{
	if(REG32_READ(0xb8808004) == 0x40000001)
	{
		REG32_WRITE(0xb8808004, defalut_color_val.top_mcp_reg);
		REG32_WRITE(0xb8808400, defalut_color_val.mcp_reg);
		REG32_WRITE(0xb8808434, defalut_color_val.g_r_value);
		REG32_WRITE(0xb8808438, defalut_color_val.a_b_value);
	}
}

static void color_set_val(unsigned int colorVal)
{
	struct color_val color_val = {0};
	unsigned int a = ((colorVal >> 24) & 0xFF) << 4;  // A
    unsigned int b = ((colorVal >> 8) & 0xFF) << 4;   // B
    unsigned int g = ((colorVal >> 16) & 0xFF) << 4;   // G
    unsigned int r = ((colorVal >> 0) & 0xFF) << 4;  // R
	color_val.a_b_value = (a << 16) | b;
	color_val.g_r_value = (g << 16) | r;
	REG32_WRITE(0xb8808434, color_val.g_r_value);
	REG32_WRITE(0xb8808438, color_val.a_b_value);
	printf("a_b_value: 0x%08X, g_r_value: 0x%08X, colorVal: 0x%08X\n", 
           color_val.a_b_value, color_val.g_r_value, colorVal);
}

#else
static void color_start(void)
{

}

static void colo_stop(void)
{

}

static void color_set_val(unsigned int colorVal)
{

}

#endif

static int color_set_cb(int argc, char *argv[])
{
	u32 colorVal = 0;
	unsigned char color_data_buf[9] = { 0 };
	char *ptr = NULL;
	int len = 0;
	
	if(argc > 1)
	{
		len = strlen(argv[1]);
		if (len > 8)
			printf("len >8 %s",  argv[1]);
		else
			memcpy(color_data_buf, argv[1], len);
		colorVal = strtoll(color_data_buf, &ptr, 16);
		printf("%s %d 0x%x \n", __func__, __LINE__, colorVal);
		colorVal = ((colorVal & 0xff0000) >>16) | ((colorVal & 0x00ff00) << 8) | ((colorVal & 0xff) << 8);
		color_set_val(colorVal);
	}
	return 0;
}

static int color_start_cb(int argc, char *argv[])
{
	color_start();
	return 0;
}

static int color_stop_cb(int argc, char *argv[])
{
	color_stop();
	return 0;
}

CONSOLE_CMD(color, NULL, color_test_enter, CONSOLE_CMD_MODE_SELF, "enter color test")
CONSOLE_CMD(set, "color", color_set_cb, CONSOLE_CMD_MODE_SELF, "eg: set 00ff00")
CONSOLE_CMD(start, "color", color_start_cb, CONSOLE_CMD_MODE_SELF, "eg: start")
CONSOLE_CMD(stop, "color", color_stop_cb, CONSOLE_CMD_MODE_SELF, "eg: stop")
