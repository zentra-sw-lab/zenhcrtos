#include <generated/br2_autoconf.h>

#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <kernel/io.h>
#include <kernel/ld.h>
#include <hcuapi/pinmux.h>
#include <hcuapi/gpio.h>
#include <kernel/lib/fdt_api.h>

static int is_ejtag_force_enable(void)
{
	static int cached_force_enable = -1;
	int np;
	int force_enable = 0;

	if (cached_force_enable >= 0)
		return cached_force_enable;

	np = fdt_node_probe_by_path("/hcrtos/ejtag");
	if (np < 0) {
		cached_force_enable = 0;
		return 0;
	}

	if (fdt_get_property_u_32_index(np, "force-enable", 0, &force_enable)) {
		cached_force_enable = 0;
		return 0;
	}

	cached_force_enable = !!force_enable;
	return cached_force_enable;
}

int pinmux_configure(pinpad_e padctl, pinmux_pinset_t muxset)
{
	pinmux_pinset_t func = muxset & PINMUX_FUNC_MASK;

#if defined(CONFIG_SOC_HC16XX) || defined(CONFIG_SOC_HC17XX)
#if defined(CONFIG_SOC_HC16XX)		
	switch (padctl) {
	case PINPAD_L01:
	case PINPAD_L02:
	case PINPAD_L03:
	case PINPAD_L04:
	case PINPAD_L05:
	case PINPAD_B12:
	case PINPAD_B13:
	case PINPAD_B15:
	case PINPAD_B16:
	case PINPAD_B17:
		if (!is_ejtag_force_enable())
			sys_strap_pin_ejtag_disable();
		break;
	}
#elif defined(CONFIG_SOC_HC17XX)
	switch (padctl) {
	case PINPAD_L15:
	case PINPAD_L16:
	case PINPAD_L17:
	case PINPAD_L18:
	case PINPAD_L19:
	case PINPAD_R00:
	case PINPAD_R01:
	case PINPAD_R02:
	case PINPAD_R03:
	case PINPAD_R04:
	case PINPAD_B10:
	case PINPAD_B11:
	case PINPAD_B12:
	case PINPAD_B13:
	case PINPAD_B14:
		if (!is_ejtag_force_enable())
			sys_strap_pin_ejtag_disable();
		break;
	}
#endif

	if (padctl >= PINPAD_T00 && padctl <= PINPAD_T05 && func == 0) {
		func |= (0xf0); /* enhance driver capability */
		REG32_SET_BIT(0xb8800184, BIT24);
	}
#endif
	if (padctl < 32)
		REG8_WRITE((uint32_t)&PINMUXL + padctl, func);
	else if (padctl < 64)
		REG8_WRITE((uint32_t)&PINMUXB + padctl - 32, func);
	else if (padctl < 96)
		REG8_WRITE((uint32_t)&PINMUXR + padctl - 64, func);
	else if (padctl < 128)
		REG8_WRITE((uint32_t)&PINMUXT + padctl - 96, func);
#if defined(CONFIG_SOC_HC17XX)
	else if (padctl < 160)
		REG8_SET_FIELD2((uint32_t)&PINMUXLVDS + (padctl - 128) / 2, padctl % 2 ? 4 : 0, 4, func);
#endif
	else
		return -1;

#if defined(CONFIG_SOC_HC17XX)
	if (muxset & PINMUX_PAD_ATTR_MASK)
		gpio_apply_pad_config(padctl, muxset);
#endif

	return 0;
}

int pinmux_select_setting(struct pinmux_setting *setting)
{
	int i;

	if (!setting)
		return 0;

	for (i = 0; i < setting->num_pins; i++) {
		pinmux_configure(setting->settings[i].pin, setting->settings[i].func);
	}

	return 0;
}

struct pinmux_setting *fdt_get_property_pinmux(int np, const char *name)
{
	u32 i, pin, func, num_pins;
	struct pinmux_setting *setting;
	char node[64];

	if (np < 0)
		return NULL;

	if (!name)
		strncpy(node, "pinmux", sizeof(node));
	else
		snprintf(node, sizeof(node), "pinmux-%s", name);

	num_pins = 0;
	if (fdt_get_property_data_by_name(np, node, &num_pins) == NULL)
		num_pins = 0;
	num_pins >>= 3;

	if (num_pins == 0)
		return NULL;

	setting = malloc(sizeof(struct pinmux_setting) +
			 num_pins * sizeof(struct pinmux_setting_mux));
	if (!setting)
		return NULL;

	setting->num_pins = num_pins;
	for (i = 0; i < num_pins; i++) {
		fdt_get_property_u_32_index(np, node, i * 2, &pin);
		fdt_get_property_u_32_index(np, node, i * 2 + 1, &func);

		setting->settings[i].pin = pin;
		setting->settings[i].func = func;
	}

	return setting;
}
