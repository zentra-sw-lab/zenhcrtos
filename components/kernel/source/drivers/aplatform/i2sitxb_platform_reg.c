#include <kernel/drivers/snd.h>
#include <kernel/io.h>
#include <kernel/drivers/platform_register.h>
#include <kernel/drivers/avinit.h>
#include <hcuapi/gpio.h>
#include <hcuapi/sysdata.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <freertos/semphr.h>

static struct snd_soc_dai_link_component i2sitxb_platform_dais[] = {
	{
		.name = "i2sitxb-dai",
	},
	{
		.name = "hdmi-audio-for-i2sitxb-dai",
	}
};

static struct snd_soc_platform i2sitxb_platform = {
	.name = "i2sitxb-platform",
	.devname = "i2sitxb",
	.direction = SND_STREAM_PLAYBACK,
	.driver = &i2sitxb_platform_driver,
	.priv = &i2sitxb_platform_dev,
	.dailinks = i2sitxb_platform_dais,
	.num_dailinks = ARRAY_SIZE(i2sitxb_platform_dais),
	.dais = LIST_HEAD_INIT(i2sitxb_platform.dais),
};

extern int i2sitx_platform_common_init(const char *parent_path,
			const char *platform_path,
			const char *pinmux_owner_path,
			struct i2sitx_platform_device *platform_dev,
			struct snd_soc_platform *platform);

int i2sitxb_platform_init(void)
{
	return i2sitx_platform_common_init("/hcrtos/i2sb", "/hcrtos/i2sitxb", "/hcrtos/i2sob",
		&i2sitxb_platform_dev, &i2sitxb_platform);
}
