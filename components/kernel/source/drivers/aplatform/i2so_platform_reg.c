#include <kernel/drivers/snd.h>
#include <kernel/io.h>
#include <kernel/drivers/platform_register.h>
#include <kernel/drivers/avinit.h>
#include <hcuapi/gpio.h>
#include <hcuapi/sysdata.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <freertos/semphr.h>

#define I2S_PLATFORM_DAI_COUNT 3

static struct snd_soc_platform i2so_platform = {
	.name = "i2so-platform",
	.devname = "i2so",
	.direction = SND_STREAM_PLAYBACK,
	.driver = &i2so_platform_driver,
	.priv = &i2so_platform_dev,
	.dais = LIST_HEAD_INIT(i2so_platform.dais),
};

typedef enum {
	I2S_PLATFORM_I2SO = 0,
	I2S_PLATFORM_I2SOB = 1,
} i2s_platform_type_t;

struct snd_soc_dai_link_component* create_i2s_platform_dais(i2s_platform_type_t platform_type) 
{
	struct snd_soc_dai_link_component *dais = malloc(I2S_PLATFORM_DAI_COUNT * sizeof(struct snd_soc_dai_link_component));
	if (!dais) {
		 return NULL;
	}
    
	// Initialize all name to NULL
	dais[0].name = NULL;
	dais[1].name = NULL;
	dais[2].name = NULL;
    
    // Set default suffix based on i2s type
	const char *suffix = (platform_type == I2S_PLATFORM_I2SOB) ? "b" : "";
    
	if (platform_type == I2S_PLATFORM_I2SOB) {
		dais[0].name = strdup("i2sob-dai");
		dais[1].name = strdup("hdmi-audio-for-i2sob-dai");
		dais[2].name = strdup("cjc8990b-for-i2so-dai");
	} else { // i2so
		dais[0].name = strdup("i2so-dai");
		dais[1].name = strdup("hdmi-audio-for-i2so-dai");
		dais[2].name = strdup("cjc8990-for-i2so-dai");
	}

	// Check if string allocation succeeded
	if (!dais[0].name || !dais[1].name || !dais[2].name) {
		goto error;
	}

	int np;
	const char *status;

	// Need to check device list - priority cjc8990
	const char *devices[] = {
		"cjc8990", "cjc8988", "wm8960", "jy6311"  // Note: cjc8990 is placed first
	};
	const char *dai_names[] = {
		"cjc8990", "cjc8988", "wm8960", "jy6311"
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
				snprintf(new_name, sizeof(new_name), "%s%s-for-i2so-dai", dai_names[i], suffix);
                
				// Update DAI name
				free(dais[2].name);
				dais[2].name = strdup(new_name);
				break; // Exit after finding first available device
			}
		}
	}
	printf("dais[0]= %s\n", dais[0].name);
	printf("dais[1]= %s\n", dais[1].name);
	printf("dais[2]= %s\n", dais[2].name);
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
		if (dais[2].name) {
			free(dais[2].name);
		}
		free(dais);
	}
	return NULL;
}


int i2s_platform_common_init(const char *i2s_path, const char *platform_path,
								i2s_platform_type_t platform_type,
								struct i2so_platform_device *platform_dev,
								struct snd_soc_platform *platform)
{
	int np;
	u32 vol, fade_param;
	struct sysdata sysdata;

	if (fdt_node_probe_by_path(i2s_path) < 0)
		return 0;

	np = fdt_node_probe_by_path(platform_path);
	if (np < 0) {
		return 0;
	}

	platform_dev->pinmux_data = fdt_get_property_pinmux(np, "data");

	// Get volume
	if (sys_get_sysdata(&sysdata) != 0) {
		fdt_get_property_u_32_index(np, "volume", 0, &vol);
	} else {
		vol = sysdata.volume;
	}
	platform_dev->volume = (vol <= 100) ? vol : 100;

	if (!fdt_get_property_u_32_index(np, "fade", 0, &fade_param)) {
		platform_dev->fade_disable = !fade_param;
	} else {
		platform_dev->fade_disable = 0;
	}
	if (!fdt_get_property_u_32_index(np, "fade_speed", 0, &fade_param)) {
		platform_dev->fade_speed = (fade_param > 0xff) ? 0xff : fade_param;
	} else {
		platform_dev->fade_speed = 5;
	}
	printf("i2so_platform_common_init\n");
	platform_dev->sem = xSemaphoreCreateMutex();   

	struct snd_soc_dai_link_component *platform_dais = create_i2s_platform_dais(platform_type);
	platform->dailinks = platform_dais;
	platform->num_dailinks = I2S_PLATFORM_DAI_COUNT;

	return snd_soc_register_platform(platform);
}

int i2so_platform_init(void)
{
	printf("enter i2so platform init");
	return i2s_platform_common_init("/hcrtos/i2s", "/hcrtos/i2so", 
		I2S_PLATFORM_I2SO, &i2so_platform_dev, &i2so_platform);
}
