#include <stdlib.h>
#include <stdio.h>
#include <generated/br2_autoconf.h>
#include <kernel/io.h>

#include <hcuapi/gpio.h>
#include "hc_gpio.h"

static void * ctrlreg[5] = {
	(void *)&GPIOLCTRL,
	(void *)&GPIOBCTRL,
	(void *)&GPIORCTRL,
	(void *)&GPIOTCTRL,
#if defined(CONFIG_SOC_HC16XX) || defined(CONFIG_SOC_HC17XX)
	(void *)&GPIOLVDSCTRL,
#endif
};

#if defined(CONFIG_SOC_HC17XX)
static void * padctrlreg[4] = {
    (void *)&GPIOL_PADCTRL,
    (void *)&GPIOB_PADCTRL,
    (void *)&GPIOR_PADCTRL,
    (void *)&GPIOT_PADCTRL,
};
#endif


static int gpio_config_setin(pinpad_e padctl)
{
	uint32_t bit = BIT(padctl % 32);
	void *reg = ctrlreg[padctl / 32] + DIR_REG;

	if (padctl >= PINPAD_MAX)
		return -1;

	REG32_CLR_BIT(reg, bit);

	return 0;
}

static void gpio_config_setout(pinpad_e padctl)
{
	uint32_t bit = BIT(padctl % 32);
	void *reg = ctrlreg[padctl / 32] + DIR_REG;

#if defined(CONFIG_SOC_HC17XX)
	if (padctl >= PINPAD_LVDS_MAX)
		return;
#else
	if (padctl >= PINPAD_MAX)
		return;
#endif

	REG32_SET_BIT(reg, bit);
	
	return ;
}

static void gpio_set_output_high(pinpad_e padctl)
{
	uint32_t bit = BIT(padctl % 32);
	void *reg = ctrlreg[padctl / 32];

	if (padctl < PINPAD_MAX)
		reg += OUTPUT_VAL_REG;
	
	REG32_SET_BIT(reg, bit);
	
	return ;
}

static void gpio_set_output_low(pinpad_e padctl)
{
	uint32_t bit = BIT(padctl % 32);
	void *reg = ctrlreg[padctl / 32];

	if (padctl < PINPAD_MAX)
		reg += OUTPUT_VAL_REG;
	
	REG32_CLR_BIT(reg, bit);
	
	return ;
}

/******************************************************************************
 * Public Function
 *****************************************************************************/
void gpio_set_output(pinpad_e padctl, bool val)
{
#if defined(CONFIG_SOC_HC16XX) || defined(CONFIG_SOC_HC17XX)
	if (padctl >= PINPAD_LVDS_MAX)
		return;
#else
	if (padctl >= PINPAD_MAX)
		return;
#endif

	if (val)
		gpio_set_output_high(padctl);
	else
		gpio_set_output_low(padctl);
	return ;
}

int gpio_get_input(pinpad_e padctl)
{
	uint32_t bit = padctl % 32;
	void *reg = ctrlreg[padctl / 32] + INPUT_ST_REG;
	
	if (padctl >= PINPAD_MAX)
		return -1;

	return ((REG32_READ(reg) >> bit) & 0x1);	
}

int gpio_configure(pinpad_e padctl, gpio_pinset_t pinset)
{
#if defined(CONFIG_SOC_HC16XX) || defined(CONFIG_SOC_HC17XX)
	if (padctl >= PINPAD_LVDS_MAX)
#else
	if (padctl >= PINPAD_MAX)
#endif
		return -1;

	pinmux_configure(padctl, 0);
	switch (pinset & GPIO_DIR_MUSK) {
	case GPIO_DIR_INPUT: {
		if (!gpio_config_setin(padctl))
			gpio_config_irq(padctl, pinset);
		else
			return -1;
	} break;
	case GPIO_DIR_OUTPUT:
		gpio_config_setout(padctl);
		break;
	default:
		break;
	}

#if defined(CONFIG_SOC_HC17XX)
	if (padctl < PINPAD_MAX)
		gpio_apply_pad_config(padctl, pinset);
#endif

	return 0;
}

#if defined(CONFIG_SOC_HC17XX)
int gpio_apply_pad_config(pinpad_e padctl, uint32_t pinset)
{
	if (padctl >= PINPAD_MAX)
		return 0;

	void *reg = padctrlreg[padctl / 32] + (padctl % 32);
	uint8_t padval = REG8_READ(reg);
	uint32_t attr = pinset & GPIO_PAD_MUSK;

	/* 如果未携带任何 PAD 配置，则保持原寄存器值不变 */
	if (attr == 0)
		return 0;

	if ((attr & PINPAD_ATTR_HIZ) == PINPAD_ATTR_HIZ) {
		padval &= ~(BIT0 | BIT1);
	} else {
		if ((attr & PINPAD_ATTR_PU) == PINPAD_ATTR_PU) {
			padval &= ~BIT1;
			padval |= BIT0;
		}

		if ((attr & PINPAD_ATTR_PD) == PINPAD_ATTR_PD) {
			padval &= ~BIT0;
			padval |= BIT1;
		}
	}

	/* ST / SL / IE：显式控制，带标志则置 1，否则清 0 */
	if ((attr & PINPAD_ATTR_ST) == PINPAD_ATTR_ST)
		padval |= BIT2;

	if ((attr & PINPAD_ATTR_SL) == PINPAD_ATTR_SL)
		padval |= BIT3;

	if ((attr & PINPAD_ATTR_IE) == PINPAD_ATTR_IE)
		padval |= BIT4;

	/* 驱动强度：仅当设置了任意 DS_LVL 标志时才更新 */
	if (attr & (PINPAD_ATTR_DS_LVL0 |
		    PINPAD_ATTR_DS_LVL1 |
		    PINPAD_ATTR_DS_LVL2 |
		    PINPAD_ATTR_DS_LVL3 |
		    PINPAD_ATTR_DS_LVL4 |
		    PINPAD_ATTR_DS_LVL5 |
		    PINPAD_ATTR_DS_LVL6)) {
		padval &= ~(7 << 5);
		padval |= pinset >> (5 + 8);
	}

	REG8_WRITE(reg, padval);

	return 0;
}
#else
int gpio_apply_pad_config(pinpad_e padctl, uint32_t pinset)
{
	(void)padctl;
	(void)pinset;
	return 0;
}
#endif

int gpio_get_configure(pinpad_e padctl, gpio_pinset_t *pinset)
{
	if (padctl >= PINPAD_MAX)
		return -1;

	uint32_t bit = BIT(padctl % 32);
	void *reg = ctrlreg[padctl / 32] + DIR_REG;

	if ((REG32_READ(reg) & bit))
		*pinset = GPIO_DIR_OUTPUT;
	else
		*pinset = GPIO_DIR_INPUT;

#if defined(CONFIG_SOC_HC17XX)
	reg = padctrlreg[padctl / 32] + (padctl % 32);
	uint32_t padval = REG8_READ(reg);

	*pinset = *pinset | (padval<<8);
#endif

	return 0;
}

#include <kernel/lib/console.h>

static int gpio_test(int argc, char *argv[])
{
	int gpio_pin = 0;
	int val = 0;

	if (argc > 2) {
		gpio_pin = atoi(argv[1]);
		val = atoi(argv[2]);
		gpio_set_output(gpio_pin, (bool)val);
		gpio_configure(gpio_pin, GPIO_DIR_OUTPUT);
		printf("set gpio_pin = %d, val = %d\n", gpio_pin, val);
	} else if (2 == argc) {
		gpio_pin = atoi(argv[1]);
		gpio_configure(gpio_pin, GPIO_DIR_INPUT);
		val = gpio_get_input(gpio_pin);
		printf("get gpio_pin = %d, val = %d\n", gpio_pin, val);
	} else {
		printf("Usage: gpio 99 1\n");
	}
	return 0;
}

CONSOLE_CMD(gpio, "gpio_test", gpio_test, CONSOLE_CMD_MODE_SELF, "Get/Set gpio , eg: gpio 99 1")
