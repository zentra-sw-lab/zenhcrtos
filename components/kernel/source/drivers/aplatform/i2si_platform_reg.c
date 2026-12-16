#include <kernel/drivers/snd.h>
#include <kernel/io.h>
#include <kernel/drivers/platform_register.h>
#include <kernel/drivers/avinit.h>

#define I2SI_PLATFORM_DAI_COUNT 2

static struct snd_soc_platform i2si_platform = {
	.name = "i2si-platform",
	.devname = "i2si",
	.direction = SND_STREAM_CAPTURE,
	.driver = &i2si_platform_driver,
	.priv = &i2si_platform_dev,
	.dailinks = NULL,
	.num_dailinks = 0,
	.dais = LIST_HEAD_INIT(i2si_platform.dais),
};

typedef enum {
	I2S_PLATFORM_I2SI = 0,
	I2S_PLATFORM_I2SIB = 1,
} i2si_platform_type_t;

struct snd_soc_dai_link_component* create_i2si_platform_dais(i2si_platform_type_t i2s_type) 
{
	struct snd_soc_dai_link_component *dais = malloc(I2SI_PLATFORM_DAI_COUNT * sizeof(struct snd_soc_dai_link_component));
	if (!dais) {
		return NULL;
	}
	
	// Initialize all name to NULL
	dais[0].name = NULL;
	dais[1].name = NULL;

	// Set default suffix based on i2s type
	const char *suffix = (i2s_type == I2S_PLATFORM_I2SIB) ? "b" : "";
	
	if (i2s_type == I2S_PLATFORM_I2SIB) {
		dais[0].name = strdup("i2sib-dai");
		dais[1].name = strdup("cjc8990b-for-i2si-dai");
	} else { // i2so
		dais[0].name = strdup("i2si-dai");
		dais[1].name = strdup("cjc8990-for-i2si-dai");
	}

	// Check if string allocation succeeded
	if (!dais[0].name || !dais[1].name) {
		goto error;
	}

	int np;
	const char *status;

	// Need to check device list - priority cjc8990
	const char *devices[] = {
		"cjc8990", "cjc8988", "wm8960", "jy6311", "cl3016"
	};
	const char *dai_names[] = {
		"cjc8990", "cjc8988", "wm8960", "jy6311", "cl3016"
	};
	int device_count = sizeof(devices) / sizeof(devices[0]);

	for (int i = 0; i < device_count; i++) {
		char path[64];
		snprintf(path, sizeof(path), "/hcrtos/%s%s", devices[i], suffix);
		
		 np = fdt_node_probe_by_path(path);
		if (np >= 0) {
			if (!fdt_get_property_string_index(np, "status", 0, &status) &&
				!strcmp(status, "okay")) {
				// Create new DAI name
				char new_name[64];
				snprintf(new_name, sizeof(new_name), "%s%s-for-i2si-dai", dai_names[i], suffix);
				// Update DAI name
				free(dais[1].name);
				dais[1].name = strdup(new_name);
				break; // Exit after finding first available device
			}
		}
	}
	printf("i2si dais[0].name %s\n", dais[0].name);
	printf("i2si dais[1].name %s\n", dais[1].name);
	return dais;

error:
	// Clean up resources
	if (dais) {
		if (dais[0].name) {
			free(dais[0].name);
		}
		if (dais[1].name) {
			free(dais[1].name);
		}
		free(dais);
	}
	return NULL;
}

int i2si_platform_common_init(const char *platform_path, const char *parent_path,
									struct i2si_platform_device *platform_dev,
									struct snd_soc_platform *platform,
									i2si_platform_type_t i2s_type)
{
	int np;
	u32 vol, ch_layout;

	// Find platform node
	np = fdt_node_probe_by_path(platform_path);
	if (np < 0) {
		return 0;
	}
	
	// Check device node
	if (fdt_node_probe_by_path(parent_path) < 0) {
		return 0;
	}

	// Get pinmux data
	platform_dev->pinmux_data = fdt_get_property_pinmux(np, "data");

	// Get volume
	vol = 0xff;
	fdt_get_property_u_32_index(np, "volume", 0, &vol);
	platform_dev->volume = vol;

	// Get channel layout
	ch_layout = SND_CH_FRONT_LEFT | SND_CH_FRONT_RIGHT;
	fdt_get_property_u_32_index(np, "layout", 0, &ch_layout);
	platform_dev->ch_layout = ch_layout;

	// Create DAI link
	struct snd_soc_dai_link_component *platform_dais = create_i2si_platform_dais(i2s_type);
	platform->dailinks = platform_dais;
	platform->num_dailinks = I2SI_PLATFORM_DAI_COUNT;

	return snd_soc_register_platform(platform);
}

int i2si_platform_init(void)
{
	printf("i2si_platform_init\n");
	return i2si_platform_common_init("/hcrtos/i2si", "/hcrtos/i2s",
			&i2si_platform_dev, &i2si_platform, I2S_PLATFORM_I2SI);
}
