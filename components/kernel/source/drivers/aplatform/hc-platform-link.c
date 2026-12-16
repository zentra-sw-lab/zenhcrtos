#include <kernel/drivers/snd.h>
#include <kernel/io.h>
#include <stdio.h>
#include <kernel/lib/fdt_api.h>
#include <string.h>
#include "i2s_type.h"

typedef enum i2s_clock_mode {
	I2S_MODE_MASTER = 0,
	I2S_MODE_SLAVE = 1,
	I2S_MODE_DEPLL = 2,
}i2s_clock_mode;

/* sndcard0 */
static struct snd_soc_dai_link_component hc_platform_dais[] = {
	{
		.name = "apll-dai",
	},
};

static struct snd_soc_dai_link_component hc_platforms[] = {

#if CONFIG_AUDIO_I2SO_SUPPORT
	{
		.name = "i2so-platform",
	},
#endif
#if CONFIG_AUDIO_SPO_SUPPORT
	{
		.name = "spo-platform",
	},
#endif
#if CONFIG_AUDIO_TDMI_SUPPORT
	{
		.name = "tdmi-platform",
	},
#endif
#if CONFIG_AUDIO_PDMI0_SUPPORT
	{
		.name = "pdmi0-platform",
	},
#endif
#if CONFIG_AUDIO_I2SI_SUPPORT
	{
		.name = "i2si-platform",
	},
#endif
#if CONFIG_AUDIO_I2SITX_SUPPORT
	{
		.name = "i2sitx-platform",
	},
#endif
#if CONFIG_AUDIO_PCMO_SUPPORT
	{
		.name = "pcmo-platform",
	},
#endif
#if CONFIG_VIDEO_HDMI_RX_SUPPORT
	{
		.name = "htx-platform",
	},
#endif
#if CONFIG_AUDIO_PCMI_SUPPORT
	{
		.name = "pcmi-platform",
	},
#endif
#if CONFIG_AUDIO_PCMI0_SUPPORT
	{
		.name = "pcmi0-platform",
	},
#endif
#if CONFIG_AUDIO_PCMI1_SUPPORT
	{
		.name = "pcmi1-platform",
	},
#endif
#if CONFIG_AUDIO_PCMI2_SUPPORT
	{
		.name = "pcmi2-platform",
	},
#endif
#if CONFIG_AUDIO_I2SI0_SUPPORT
	{
		.name = "i2si0-platform",
	},
#endif
#if CONFIG_AUDIO_I2SI1_SUPPORT
	{
		.name = "i2si1-platform",
	},
#endif
#if CONFIG_AUDIO_I2SI2_SUPPORT
	{
		.name = "i2si2-platform",
	},
#endif
};

static struct snd_soc_dai_link hc_links = {
	.dais = NULL,
	.num_dais = 0,
	.platforms = hc_platforms,
	.num_platforms = ARRAY_SIZE(hc_platforms),
};

/***************************************************************/

/* sndcard1 */
static struct snd_soc_dai_link_component hc_platforms1[] = {
#if CONFIG_AUDIO_SPIN_SUPPORT
	{
		.name = "spin-platform",
	},
#endif
};

static struct snd_soc_dai_link hc_links1 = {
	.dais = NULL,
	.num_dais = 0,
	.platforms = hc_platforms1,
	.num_platforms = ARRAY_SIZE(hc_platforms1),
};

/***************************************************************/
#if CONFIG_SOC_HC17XX

/* sndcard2 */
static struct snd_soc_dai_link_component hc_platforms_b[] = {
#if CONFIG_AUDIO_I2SOB_SUPPORT
	{
		.name = "i2sob-platform",
	},
#endif
#if CONFIG_AUDIO_I2SIB_SUPPORT
	{
		.name = "i2sib-platform",
	},
#endif
#if CONFIG_AUDIO_I2SITXB_SUPPORT
	{
		.name = "i2sitxb-platform",
	},
#endif
#if CONFIG_AUDIO_PCMIB_SUPPORT
	{
		.name = "pcmib-platform",
	},
#endif
#if CONFIG_AUDIO_PCMOB_SUPPORT
	{
		.name = "pcmob-platform",
	},
#endif

};

static struct snd_soc_dai_link_component hc_platforms_b_slave[] = {
#if CONFIG_AUDIO_I2SOB_SUPPORT
	{
		.name = "i2sob-platform",
	},
#endif
#if CONFIG_AUDIO_I2SIB_SUPPORT
	{
		.name = "i2sib-platform",
	},
#endif
#if CONFIG_AUDIO_I2SITXB_SUPPORT
	{
		.name = "i2sitxb-platform",
	},
#endif
#if CONFIG_AUDIO_PCMIB_SUPPORT
	{
		.name = "pcmib-platform",
	},
#endif
};


static struct snd_soc_dai_link_component hc_platform_depll_dais[] = {
	{
		.name = "depll-dai",
	},
};

static struct snd_soc_dai_link hc_links_b = {
	.platforms = hc_platforms_b,
	.num_platforms = ARRAY_SIZE(hc_platforms_b),
};

static struct snd_soc_dai_link hc_links_b_slave = {
	.platforms = hc_platforms_b_slave,
	.num_platforms = ARRAY_SIZE(hc_platforms_b_slave),
};

#endif

static i2s_clock_mode i2sa_current_mode = I2S_MODE_MASTER; 
static i2s_clock_mode i2sb_current_mode = I2S_MODE_MASTER; 

int hc_parse_i2sb_mode(int type)
{
	int np;
	const char *status;
	if (type == I2S_B) {
		np = fdt_node_probe_by_path("/hcrtos/i2sb");
		if (np < 0) {
			return 0;
		}

		if (!fdt_get_property_string_index(np, "clock-mode", 0, &status) &&
			!strcmp(status, "master")) {
			i2sb_current_mode = I2S_MODE_MASTER;
		} else if (!fdt_get_property_string_index(np, "clock-mode", 0, &status) &&
			!strcmp(status, "slave")) {
			i2sb_current_mode = I2S_MODE_SLAVE;
		} else if (!fdt_get_property_string_index(np, "clock-mode", 0, &status) &&
			!strcmp(status, "depll")) {
			i2sb_current_mode = I2S_MODE_DEPLL;
		} else {
			i2sb_current_mode = I2S_MODE_MASTER;
		}
		printf("hc_parse_i2sb_mode %d\n", i2sb_current_mode);
	} else if (type == I2S_A) {
		printf("enter hc_parse_i2sb_mode\n");
		np = fdt_node_probe_by_path("/hcrtos/i2s");
		if (np < 0) {
			return 0;
		}

		if (!fdt_get_property_string_index(np, "clock-mode", 0, &status) &&
			!strcmp(status, "master")) {
			i2sa_current_mode = I2S_MODE_MASTER;
		} else if (!fdt_get_property_string_index(np, "clock-mode", 0, &status) &&
			!strcmp(status, "slave")) {
			i2sa_current_mode = I2S_MODE_SLAVE;
		} else {
			i2sa_current_mode = I2S_MODE_MASTER;
		}
		printf("i2sa_current_mode %d\n", i2sa_current_mode);
	}
	return 0;
}
/***************************************************************/

int hc_dai_link_init(void)
{
	int ret = 0;
	printf("enter hc_dai_link_init\n");
	hc_parse_i2sb_mode(I2S_A);
	if (i2sa_current_mode == I2S_MODE_SLAVE) {
		hc_links.dais = NULL;
		hc_links.num_dais = 0;
	} else if (i2sa_current_mode == I2S_MODE_MASTER) {
		printf("hc_dai_link_init i2s-A\n");
		hc_links.dais = hc_platform_dais;
		hc_links.num_dais = ARRAY_SIZE(hc_platform_dais);
	}
	ret = snd_soc_register_card(&hc_links);
	if(ret) {
		printf("hc_dai_link_init i2s-A,register card 0 fail\n");
		return ret;
	}
	printf("hc_dai_link_init i2s-A,register card 0 success\n");
	ret = snd_soc_register_card(&hc_links1);
	if(ret) {
		printf("hc_dai_link_init i2s-A,register card 1 fail\n");
		return ret;
	}

#if CONFIG_SOC_HC17XX
	printf("hc_dai_link_init i2s-B\n");
	hc_parse_i2sb_mode(I2S_B);
	if (i2sb_current_mode == I2S_MODE_SLAVE) {
		hc_links_b_slave.dais = NULL;
		hc_links_b_slave.num_dais = 0;
		ret = snd_soc_register_card(&hc_links_b_slave);
		if(ret)
			return ret;
	} else if (i2sb_current_mode == I2S_MODE_MASTER) {
		hc_links_b.dais = hc_platform_dais;
		hc_links_b.num_dais = ARRAY_SIZE(hc_platform_dais);
		ret = snd_soc_register_card(&hc_links_b);
		if(ret) {
			printf("hc_dai_link_init i2s-B is master,register card 0 fail\n");
			return ret;
		}
		printf("hc_dai_link_init i2s-B is master,register card 0 success\n");
	} else if (i2sb_current_mode == I2S_MODE_DEPLL) {
		hc_links_b.dais = hc_platform_depll_dais;
		hc_links_b.num_dais = ARRAY_SIZE(hc_platform_depll_dais);
		ret = snd_soc_register_card(&hc_links_b);
		if(ret)
			return ret;
	}
#endif
	return ret;
}
