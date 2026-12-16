#ifndef _HC_H51XX_H
#define _HC_H51XX_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus  */




int hc_h51xx_uart_init(long cmd);
int hc_h51xx_preboot_burn(void);
int hc_h51xx_data_burn(uint8_t *data, unsigned int datalen);


#ifdef __cplusplus
}
#endif /* __cplusplus  */
#endif
