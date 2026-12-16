#include <kernel/drivers/snd.h>
#include <kernel/io.h>
#include <kernel/drivers/platform_register.h>
#include <kernel/drivers/avinit.h>
#include <hcuapi/gpio.h>
#include <hcuapi/sysdata.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <freertos/semphr.h>

static struct snd_soc_platform i2sob_platform = {
	.name = "i2sob-platform",
	.devname = "i2sob",
	.direction = SND_STREAM_PLAYBACK,
	.driver = &i2sob_platform_driver,
	.priv = &i2sob_platform_dev,
	.dailinks = NULL,
	.num_dailinks = 0,
	.dais = LIST_HEAD_INIT(i2sob_platform.dais),
};

typedef enum {
	I2S_PLATFORM_I2SO,
	I2S_PLATFORM_I2SOB
} i2s_platform_type_t;

extern int i2s_platform_common_init(const char *i2s_path, const char *platform_path,
									i2s_platform_type_t platform_type,
									struct i2so_platform_device *platform_dev,
									struct snd_soc_platform *platform);

extern struct snd_soc_dai_link_component* create_i2s_platform_dais(i2s_platform_type_t platform_type);

int i2sob_platform_init(void)
{
	return i2s_platform_common_init("/hcrtos/i2sb", "/hcrtos/i2sob", 
		I2S_PLATFORM_I2SOB, &i2sob_platform_dev, &i2sob_platform);
}
