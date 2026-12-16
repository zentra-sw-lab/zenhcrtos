#ifndef _GPIO_H_
#define _GPIO_H_

#ifdef __HCRTOS__

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <kernel/io.h>
#include <hcuapi/pinmux.h>
#include <hcuapi/pinpad.h>

/******************************************************************************
* gpio_inset_t:
*    0 ~ 3bit: gpio dir
*    4 ~ 7bit: irq mode 
*    8 ~ 12bit: pull-up/pull-down/output pad loopback enable/Schmitt Trigger/Slew Rate Limit
*    13 ~ 15bit: driver level(1~7)
******************************************************************************/
typedef uint32_t gpio_pinset_t;

/******************************************************************************
 * gpio_pinset_t member bit wide
 *****************************************************************************/
#define GPIO_DIR_MUSK           NBITS_M(0, 4)
#define GPIO_IRQ_MUSK           NBITS_M(4, 4)
#define GPIO_PAD_MUSK           NBITS_M(8, 8)
#define GPIO_PAD_MODE_MUSK      NBITS_M(8, 5)
#define GPIO_PAD_DS_LVL_MUSK    NBITS_M(13, 3)

/******************************************************************************
 * gpio_pinset_t member start pos
 *****************************************************************************/
#define GPIO_DIR_INPUT          (0 << 0)
#define GPIO_DIR_OUTPUT         (1 << 0)
#define GPIO_IRQ_RISING         (1 << 4)
#define GPIO_IRQ_FALLING        (1 << 5)

extern int gpio_configure(pinpad_e padctl, gpio_pinset_t pinset);
extern int gpio_get_configure(pinpad_e padctl, gpio_pinset_t *pinset);
/* 仅配置 PAD 属性（上拉/下拉/ST/SL/IE/驱动强度），供 pinmux_configure 等复用；pinset 的 bit8~15 有效 */
extern int gpio_apply_pad_config(pinpad_e padctl, uint32_t pinset);

extern void gpio_set_output(pinpad_e padctl, bool val);
extern int gpio_get_input(pinpad_e padctl);

extern int gpio_irq_request(pinpad_e padctl, void (*callback)(uint32_t),
			    uint32_t param);
extern int gpio_irq_request2(pinpad_e padctl, void (*callback)(int, uint32_t),
			    uint32_t param);
extern int gpio_irq_free(pinpad_e padctl, uint32_t param);

extern int gpio_config_irq(pinpad_e padctl, gpio_pinset_t pinset);

int gpio_irq_enable(pinpad_e padctl);
int gpio_irq_disable(pinpad_e padctl);

#define gpio_is_valid(padctl) ((pinpad_e)(padctl) < PINPAD_MAX)

#ifdef __cplusplus
}
#endif

#endif

#endif /* _GPIO_H_ */
