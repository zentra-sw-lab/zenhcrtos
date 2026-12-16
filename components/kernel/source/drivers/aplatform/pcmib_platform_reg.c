#include <kernel/drivers/snd.h>
#include <kernel/io.h>
#include <kernel/drivers/platform_register.h>
#include <kernel/drivers/avinit.h>

static struct snd_soc_dai_link_component pcmib_platform_dais[] = {
	{
		.name = "i2sob-for-pcmi-dai",
	},
	{
		.name = "pcmoib-dai",
	},
	{
		.name = "pcmib-dai",
	},
	{
		.name = "wm8960b-for-pcmi-dai",
	},
};

static struct snd_soc_platform pcmib_platform = {
	.name = "pcmib-platform",
	.devname = "pcmib",
	.direction = SND_STREAM_CAPTURE,
	.driver = &i2sib_platform_driver,
	.priv = &i2sib_platform_dev,
	.dailinks = pcmib_platform_dais,
	.num_dailinks = ARRAY_SIZE(pcmib_platform_dais),
	.dais = LIST_HEAD_INIT(pcmib_platform.dais),
};

int pcmib_platform_init(void)
{
	int np;

	np = fdt_node_probe_by_path("/hcrtos/pcmib");
	if (np < 0) {
		return 0;
	}

	i2sib_platform_dev.pinmux_data = fdt_get_property_pinmux(np, "data");
	return snd_soc_register_platform(&pcmib_platform);
}
