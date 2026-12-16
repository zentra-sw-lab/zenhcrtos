#ifndef __DYNFIFO_REG_STRUCT_H__
#define __DYNFIFO_REG_STRUCT_H__

#ifndef __KERNEL__
#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>
#endif

typedef volatile struct dynfifo_reg {

	union {
		struct {
			/**
			bitpos: [[0]]
			 */
			uint32_t dynfifo_en:			1;
			/**
			bitpos: [[1]]
			 */
			uint32_t dynfifo_rst:			1;
			uint32_t reserved2:			6;
			/**
			bitpos: [[12:8]]
			dynfifo_ip_sel[4:0] dynfifo的ip选择:
			0x01: hdrx_i2c0_rx
			0x02: hdrx_i2c0_tx
			0x03: hdrx_i2c1_rx
			0x04: hdrx_i2c1_tx
			0x05: i2c0_rx
			0x06: i2c0_tx
			0x07: i2c1_rx
			0x08: i2c1_tx
			0x09: i2c2_rx
			0x0a: i2c2_tx
			0x0b: i2c3_rx
			0x0c: i2c3_tx
			0x0d: uart0_rx
			0x0e: uart0_tx
			0x0f: uart1_rx
			0x10: uart1_tx
			0x11: uart2_rx
			0x12: uart2_tx
			0x13: uart3_rx
			0x14: uart3_tx
			 */
			uint32_t dynfifo_ip_sel:			5;
			uint32_t reserved13:			3;
			/**
			bitpos: [[16]]
			 */
			uint32_t dynfifo_256byte_empty:			1;
			/**
			bitpos: [[17]]
			 */
			uint32_t dynfifo_256byte_full:			1;
			uint32_t reserved18:			2;
			/**
			bitpos: [[20]]
			 */
			uint32_t dynfifo_256byte_trigger:			1;
			uint32_t reserved21:			3;
			/**
			bitpos: [[24]]
			 */
			uint32_t dynfifo_empty:			1;
			/**
			bitpos: [[25]]
			 */
			uint32_t dynfifo_full:			1;
			uint32_t reserved26:			2;
			/**
			bitpos: [[28]]
			 */
			uint32_t dynfifo_trigger:			1;
			uint32_t reserved29:			3;
		};
		uint32_t val;
	} config;	/* REG_DYNFIFO_BASE + 0x0 */

	union {
		struct {
			/**
			bitpos: [[7:0]]
			 */
			uint32_t dynfifo_trg_lvl:			8;
			uint32_t reserved8:			8;
			/**
			bitpos: [[23:16]]
			 */
			uint32_t dynfifo_trg_cnt:			8;
			uint32_t reserved24:			8;
		};
		uint32_t val;
	} trg_lvl_config;	/* REG_DYNFIFO_BASE + 0x4 */

	union {
		struct {
			/**
			bitpos: [[8:0]]
			 */
			uint32_t dynfifo_256byte_trg_lvl:			9;
			uint32_t reserved9:			7;
			/**
			bitpos: [[24:16]]
			 */
			uint32_t dynfifo_256byte_trg_cnt:			9;
			uint32_t reserved25:			7;
		};
		uint32_t val;
	} _256byte_trg_lvl_config;	/* REG_DYNFIFO_BASE + 0x8 */

} dynfifo_reg_t;

extern dynfifo_reg_t DYNFIFO0;

#ifndef __KERNEL__
#ifdef __cplusplus
}
#endif
#endif

#endif  /* __DYNFIFO_REG_STRUCT_H__ */
