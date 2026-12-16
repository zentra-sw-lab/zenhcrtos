#ifndef MP5_INPUT_INTERNAL_H
#define MP5_INPUT_INTERNAL_H
#include <stdint.h>
void mp5_touch_init(void);
void mp5_touch_feed(uint16_t type,uint16_t code,int value,uint32_t now);
void mp5_touch_tick(uint32_t now);
void mp5_raw_feed(uint16_t source,uint16_t type,uint16_t code,int32_t value);
void mp5_raw_touch_cancel(void);
#endif
