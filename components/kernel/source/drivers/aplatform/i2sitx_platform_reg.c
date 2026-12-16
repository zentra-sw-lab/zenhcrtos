#include <kernel/drivers/snd.h>
#include <kernel/io.h>
#include <kernel/drivers/platform_register.h>
#include <kernel/drivers/avinit.h>
#include <hcuapi/gpio.h>
#include <hcuapi/sysdata.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <freertos/semphr.h>

static struct snd_soc_dai_link_component i2sitx_platform_dais[] = {
	{
		.name = "i2sitx-dai",
	},
	{
		.name = "hdmi-audio-for-i2sitx-dai",
	}
};

static struct snd_soc_platform i2sitx_platform = {
	.name = "i2sitx-platform",
	.devname = "i2sitx",
	.direction = SND_STREAM_PLAYBACK,
	.driver = &i2sitx_platform_driver,
	.priv = &i2sitx_platform_dev,
	.dailinks = i2sitx_platform_dais,
	.num_dailinks = ARRAY_SIZE(i2sitx_platform_dais),
	.dais = LIST_HEAD_INIT(i2sitx_platform.dais),
};

int i2sitx_platform_common_init(const char *parent_path,
			const char *platform_path,
			const char *pinmux_owner_path,
			struct i2sitx_platform_device *platform_dev,
			struct snd_soc_platform *platform)
{
	int np, pinmux_np;
	u32 vol;
	struct sysdata sysdata;

	// Find parent device node
	if (fdt_node_probe_by_path(parent_path) < 0)
		return 0;

	// Find platform node
	np = fdt_node_probe_by_path(platform_path);
	if (np < 0) {
		return 0;
	}

	// Get pinmux_data from owner (i2so/i2sob) because i2sitx mixes into i2so path
	pinmux_np = fdt_node_probe_by_path(pinmux_owner_path);
	if (pinmux_np >= 0) {
		platform_dev->pinmux_data = fdt_get_property_pinmux(pinmux_np, "data");
	} else {
		platform_dev->pinmux_data = NULL;
	}

	// Get volume
	if (sys_get_sysdata(&sysdata) != 0) {
		fdt_get_property_u_32_index(np, "volume", 0, &vol);
	} else {
		vol = sysdata.volume;
	}

	platform_dev->volume = (vol <= 100) ? vol : 100;
	platform_dev->sem = xSemaphoreCreateMutex();
	printf("enter i2sitx platform init\n");
	return snd_soc_register_platform(platform);
}

int i2sitx_platform_init(void)
{
	return i2sitx_platform_common_init("/hcrtos/i2s", "/hcrtos/i2sitx", "/hcrtos/i2so",
		&i2sitx_platform_dev, &i2sitx_platform);
}
