#include <kernel/drivers/snd.h>
#include <kernel/io.h>
#include <kernel/drivers/platform_register.h>
#include <kernel/drivers/avinit.h>

static struct snd_soc_dai_link_component pcmob_platform_dais[] = {
	{
		.name = "pcmob-dai",
	},
	{
		.name = "i2sob-for-pcmo-dai",
	},
	{
		.name = "wm8960b-for-pcmo-dai",
	},
};

static struct snd_soc_platform pcmob_platform = {
	.name = "pcmob-platform",
	.devname = "pcmob",
	.direction = SND_STREAM_PLAYBACK,
	.driver = &i2sob_platform_driver,
	.priv = &i2sob_platform_dev,
	.dailinks = pcmob_platform_dais,
	.num_dailinks = ARRAY_SIZE(pcmob_platform_dais),
	.dais = LIST_HEAD_INIT(pcmob_platform.dais),
};

int pcmob_platform_init(void)
{
	int np;

	np = fdt_node_probe_by_path("/hcrtos/pcmob");
	if (np < 0) {
		return 0;
	}
	i2sob_platform_dev.pinmux_data = fdt_get_property_pinmux(np, "data");

	return snd_soc_register_platform(&pcmob_platform);
}
