/**
* @file
* @brief                hudi GPIO interface.
* @par Copyright(c):    Hichip Semiconductor (c) 2024
*/

#ifndef __HUDI_GPIO_H__
#define __HUDI_GPIO_H__

#ifdef __HCRTOS__
#else
#endif
#include "hudi_com.h"

#ifdef __cplusplus
extern "C" {
#endif

#include <hcuapi/pinpad.h>
#include <stdint.h> //uint8_t

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
	HUDI_GPIO_DIR_INPUT = (0 << 0),
	HUDI_GPIO_DIR_OUTPUT = (1 << 0),
} hudi_gpio_pinset_t;

#define HUDI_INVALID_VALUE_32       (0xFFFFFFFF)

/**
* @brief       Config a GPIO for input or output
* @padctl[in]  padctl  The index of GPIO 
* @padctl[in]  pinset  The direction(input/output) of GPIO
* @retval      0       Success
* @retval      other   Error
*/
int hudi_gpio_configure(pinpad_e padctl, hudi_gpio_pinset_t pinset);

/**
* @brief       Set the output GPIO to high level or low level
* @padctl[in]  padctl  The index of output GPIO 
* @padctl[in]  val     The output level
* @retval      0       Success
* @retval      other   Error
*/
void hudi_gpio_output_set(pinpad_e padctl, bool val);

/**
* @brief       Get the level of input GPIO
* @param[in]   padctl  The index of iutput GPIO 
* @retval      0       Success
* @retval      other   Error
*/
int hudi_gpio_input_get(pinpad_e padctl);

#ifdef __cplusplus
}
#endif //end of __HUDI_GPIO_H__

#endif
