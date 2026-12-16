#ifndef __RTC_REG_STRUCT_H__
#define __RTC_REG_STRUCT_H__

#ifndef __KERNEL__
#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>
#endif

typedef volatile struct rtc_reg {

	union {
		struct {
			/**
			bitpos: [[0]]
			RTC计数器使能信号
			 */
			uint32_t rtc_cnt_en:			1;
			uint32_t reserved1:			7;
			/**
			bitpos: [[8]]
			RTC计数值更新信号，写1将RTC_CNT_LOAD寄存器的值赋给RTC_CNT，防止写过程中的进位导致写入错误；
			读回为0
			 */
			uint32_t rtc_update:			1;
			/**
			bitpos: [[9]]
			清空SNAPSHOT寄存器，读回为0
			 */
			uint32_t rtc_snapshot_clr:			1;
			/**
			bitpos: [[10]]
			写1将RTC计数器当前计数值更新到RTC_CNT_READ寄存器，再由软件读出RTC_CNT_READ寄存器，防止读过程中的进位导致读出错误；
			读回为0
			 */
			uint32_t rtc_capture:			1;
			uint32_t reserved11:			5;
			/**
			bitpos: [[16]]
			RTC_CNT计数溢出标志位，写1清零
			 */
			uint32_t rtc_overflow:			1;
			uint32_t reserved17:			15;
		};
		uint32_t val;
	} rtc_ctrl_reg;	/* REG_RTC_BASE + 0x0 */

	union {
		struct {
			/**
			bitpos: [[31:0]]
			RTC软件写入值低32位，在RTC_UPDATE时更新到RTC计数器
			 */
			uint32_t rtc_load_l:			32;
		};
		uint32_t val;
	} rtc_load_l_reg;	/* REG_RTC_BASE + 0x4 */

	union {
		struct {
			/**
			bitpos: [[31:0]]
			RTC软件写入值高32位，在RTC_UPDATE时更新到RTC计数器
			 */
			uint32_t rtc_load_h:			32;
		};
		uint32_t val;
	} rtc_load_h_reg;	/* REG_RTC_BASE + 0x8 */

	union {
		struct {
			/**
			bitpos: [[31:0]]
			RTC_SNAPSHOT低32位，在watchdog发出复位信号时更新，软件通过写RTC_SNAPSHOT_CLR位清零
			 */
			uint32_t rtc_snapshot_l:			32;
		};
		uint32_t val;
	} rtc_snapshot_l_reg;	/* REG_RTC_BASE + 0xc */

	union {
		struct {
			/**
			bitpos: [[31:0]]
			RTC_SNAPSHOT高32位，在watchdog发出复位信号时更新，软件通过写RTC_SNAPSHOT_CLR位清零
			 */
			uint32_t rtc_snapshot_h:			32;
		};
		uint32_t val;
	} rtc_snapshot_h_reg;	/* REG_RTC_BASE + 0x10 */

	union {
		struct {
			/**
			bitpos: [[31:0]]
			RTC计数器读出值低32位，在软件将RTC_CAPTURE位写1时更新为RTC计数器当前计数值
			 */
			uint32_t rtc_cnt_read_l:			32;
		};
		uint32_t val;
	} rtc_cnt_read_l_reg;	/* REG_RTC_BASE + 0x14 */

	union {
		struct {
			/**
			bitpos: [[31:0]]
			RTC计数器读出值高32位，在软件将RTC_CAPTURE位写1时更新为RTC计数器当前计数值
			 */
			uint32_t rtc_cnt_read_h:			32;
		};
		uint32_t val;
	} rtc_cnt_read_h_reg;	/* REG_RTC_BASE + 0x18 */

} rtc_reg_t;


#ifndef __KERNEL__
#ifdef __cplusplus
}
#endif
#endif

#endif  /* __RTC_REG_STRUCT_H__ */
