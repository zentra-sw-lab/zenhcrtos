#ifndef _PINMUX_H_
#define _PINMUX_H_

#ifdef __HCRTOS__

#ifdef __cplusplus
extern "C" {
#endif

#include <generated/br2_autoconf.h>
#include <stdint.h>
#include <hcuapi/pinpad.h>

#ifdef CONFIG_SOC_HC16XX
#include "pinmux/hc16xx_pinmux.h"
#elif defined(CONFIG_SOC_HC15XX)
#include "pinmux/hc15xx_pinmux.h"
#elif defined(CONFIG_SOC_HC17XX)
#include "pinmux/hc17xx_pinmux.h"
#else
#error "No pin multiplexing"
#endif

/**
 * pinmux_pinset_t 位域（与 gpio_pinset_t 的 PAD 部分兼容）:
 *   [0:7]   功能选择 (function select)，写入 PINMUX 寄存器
 *   [8:15]  可选 PAD 属性：上拉/下拉/施密特/压摆率/输入使能/驱动强度等，
 *           语义与 hcuapi/pinpad.h 中 PINPAD_ATTR_* 一致，可与之按位或组合使用
 */
typedef uint32_t pinmux_pinset_t;

#define PINMUX_FUNC_MASK        0xFFu
#define PINMUX_PAD_ATTR_MASK    0xFF00u

struct pinmux_setting_mux {
	pinmux_pinset_t func;
	pinpad_e pin;
};

struct pinmux_setting {
	int num_pins;
	struct pinmux_setting_mux settings[0];
};

extern int pinmux_configure(pinpad_e padctl, pinmux_pinset_t muxset);
extern int pinmux_select_setting(struct pinmux_setting *setting);
extern struct pinmux_setting *fdt_get_property_pinmux(int np, const char *name);

#ifdef __cplusplus
}
#endif
#endif
#endif /* _PINMUX_H_ */
