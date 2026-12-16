#ifndef __IRTX_REG_STRUCT_H__
#define __IRTX_REG_STRUCT_H__

#ifndef __KERNEL__
#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>
#endif

typedef volatile struct irtx_reg {
	union {
		struct {
			uint8_t irtx_en : 1;
			uint8_t tx_en : 1;
			uint8_t reserved2 : 4;
			uint8_t inv_en : 1;
			uint8_t carrier_en : 1;
		};
		uint8_t val;
	} irtxctrl;
	union {
		struct {
			uint8_t fifo_threshold : 6;
			uint8_t reserved6 : 1;
			uint8_t fifo_initial : 1;
		};
		uint8_t val;
	} fifoctrl;
	uint16_t carrier_period_div;
	uint16_t pulse_high_div;
	union {
		struct {
			uint8_t fifo_near_empty : 1;
			uint8_t fifo_empty : 1;
			uint8_t tx_over : 1;
			uint8_t tx_finished : 1;
			uint8_t reserved4 : 4;
		};
		uint8_t val;
	} ier;
	union {
		struct {
			uint8_t fifo_near_empty_trigger : 1;
			uint8_t fifo_empty_trigger : 1;
			uint8_t tx_over_trigger : 1;
			uint8_t tx_finish_trigger : 1;
			uint8_t reserved4 : 4;
		};
		uint8_t val;
	} isr;
	union {
		struct {
			uint32_t data_len : 15;
			uint32_t data_val : 1;
			uint32_t reserved16 : 16;
		};
		uint32_t val;
	} host_fifo_data;
	union {
		struct {
			uint8_t fifo_cnt : 6;
			uint8_t reserved6 : 2;
		};
		uint8_t val;
	} fifo_cnt;
} irtx_reg_t;

#ifndef __KERNEL__
#ifdef __cplusplus
}
#endif
#endif

#endif /* IRTX_REG_STRUCT_H__ */
