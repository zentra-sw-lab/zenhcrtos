#include <generated/br2_autoconf.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <kernel/delay.h>
#include <common.h>
#include <kernel/lib/console.h>
#include <hcuapi/snd.h>
#include <hcuapi/gpio.h>
#include <hcuapi/persistentmem.h>
#include <hcuapi/sysdata.h>
#include <sys/ioctl.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <freertos/queue.h>
#include <dt-bindings/gpio/gpio.h>
#include <kernel/lib/fdt_api.h>
#if CONFIG_BOOT_SUPPORT_HEADPHONE_INSPECTION_C6P2
#define SYS_DATA_DEV    "/dev/persistentmem"
typedef struct headphone_inspection
{
	int mute_pin;
	int mute_polarity;
	int headset_pin;
	int headset_polarity;
}headphone_inspection_t;

static headphone_inspection_t hiconfig = {PINPAD_L20, GPIO_ACTIVE_LOW, PINPAD_L14, GPIO_ACTIVE_LOW};

static void headphone_inspection_thread(void *pvParameters)
{
	gpio_configure(hiconfig.headset_pin, GPIO_DIR_INPUT);
	gpio_configure(hiconfig.mute_pin, GPIO_DIR_OUTPUT);
	while(1)
	{
		gpio_configure(hiconfig.headset_pin, GPIO_DIR_INPUT);
		if(gpio_get_input(hiconfig.headset_pin) == hiconfig.headset_polarity) {
			gpio_set_output(hiconfig.mute_pin, !hiconfig.mute_polarity);
		} else {
			gpio_set_output(hiconfig.mute_pin, hiconfig.mute_polarity);
		}
		gpio_configure(hiconfig.mute_pin, GPIO_DIR_OUTPUT);
		usleep(500 * 1000);
	}
}

static int cube_memory_get(struct persistentmem_node *node)
{
	int fd;

	fd = open(SYS_DATA_DEV, O_SYNC | O_RDWR);
	if (fd < 0) {
		printf("open /dev/persistentmem failed\n");
		return -1;
	}

	if (ioctl(fd, PERSISTENTMEM_IOCTL_NODE_GET, node) < 0) {
		close(fd);
		return -1;
	}

	close(fd);
	return 0;
}

static int avparam_get_volume(uint8_t *volume)
{
	struct persistentmem_node node;
	node.id = PERSISTENTMEM_NODE_ID_AVPARAM;
	node.offset = 0;
	node.size = 1;
	node.buf = volume;
	if (!cube_memory_get(&node)) {
		return 0;
	}
	return -1;
}

static void set_i2so_volume(void)
{
	uint8_t vol = 0;
	int snd_fd = -1;
	snd_fd = open("/dev/sndC0i2so", O_WRONLY);
	if (snd_fd < 0) {
		printf("open snd_fd %d failed\n", snd_fd);
		return;
	}
	if(!avparam_get_volume(&vol)) {
		ioctl(snd_fd, SND_IOCTL_SET_VOLUME, &vol);
	}
	ioctl(snd_fd, SND_IOCTL_SET_HDMI_MUTE, 1);
	close(snd_fd);
}

static void get_panel_dts_info(void)
{
	int np = fdt_node_probe_by_path("/panel");
	if(np < 0){
		return;
	}
	fdt_get_property_u_32_index(np, "speaker-output", 0, &hiconfig.mute_pin);
	fdt_get_property_u_32_index(np, "headphone-detect", 0, &hiconfig.headset_pin);
	printf("%d %d\n", hiconfig.mute_pin, hiconfig.headset_pin);
}

void headphone_inspection_task_init(void)
{
	set_i2so_volume();
	get_panel_dts_info();
	REG32_WRITE(0xb883a1E8, 0x123);
	xTaskCreate(headphone_inspection_thread, "headphonedetection", 0x1000, NULL, portPRI_TASK_NORMAL, NULL);
}

const char *get_headphone_inspection_show_av_fpath(void)
{
	return "/media/mmcblk0p2/cubegm/xgame-logo.hc";
}
#endif
