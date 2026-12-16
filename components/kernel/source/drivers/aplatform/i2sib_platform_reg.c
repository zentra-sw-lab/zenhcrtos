#include <kernel/drivers/snd.h>
#include <kernel/io.h>
#include <kernel/drivers/platform_register.h>
#include <kernel/drivers/avinit.h>

static struct snd_soc_platform i2sib_platform = {
	.name = "i2sib-platform",
	.devname = "i2sib",
	.direction = SND_STREAM_CAPTURE,
	.driver = &i2sib_platform_driver,
	.priv = &i2sib_platform_dev,
	.dailinks = NULL,
	.num_dailinks = 0,
	.dais = LIST_HEAD_INIT(i2sib_platform.dais),
};

typedef enum {
	I2S_PLATFORM_I2SI = 0,
	I2S_PLATFORM_I2SIB = 1,
} i2si_platform_type_t;

extern struct snd_soc_dai_link_component* create_i2si_platform_dais(i2si_platform_type_t i2s_type);

extern int i2si_platform_common_init(const char *platform_path, const char *parent_path,
									struct i2si_platform_device *platform_dev,
									struct snd_soc_platform *platform,
									i2si_platform_type_t i2s_type);


int i2sib_platform_init(void)
{
	return i2si_platform_common_init("/hcrtos/i2sib", "/hcrtos/i2sb",
			&i2sib_platform_dev, &i2sib_platform, I2S_PLATFORM_I2SIB);
}
