#ifndef __WDT_REG_STRUCT_H__
#define __WDT_REG_STRUCT_H__

#ifndef __KERNEL__
#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>
#endif

typedef volatile struct wdt_reg {
	/**
 WDT counter (WDTCNT)
 This register is the counter of WDT.
 When TMEN bit in WDTCTRL register is’1’, WDTCNT increases at the frequency defined by
 the CLKDIV field in WDTCTRL register,
 After WDTCNT reaches 0xFFFFFFFF,it stops counting and generates a reset signal or
 interrupt signal depending on the setting of WDTCTRL register.
	 */
	uint32_t count; /* REG_WDT_BASE + 0x0 */

	union {
		struct {
			/**
			bitpos: [[1:0]]
			This field specifies the clock divisor for counting frequency.
						00: counting frequency = 27MHz frequency / 32
						01: counting frequency = 27MHz frequency / 64
						10: counting frequency = 27MHz frequency / 128
						11: counting frequency = 27MHz frequency / 256
			 */
			uint32_t clkdiv:			2;
			uint32_t reserved2:			1;
			/**
			bitpos: [[3]]
			Timer overflow status (RO),
			it is cleared when count is reloaded with value != 0xffffffff or ien = 0
			0:Not overflow
			1:Overflow
			 */
			uint32_t overflow:			1;
			uint32_t reserved4:			28;
		};
		uint32_t val;
	} conf;	/* REG_WDT_BASE + 0x4 */

	union {
		struct {
			/**
			bitpos: [[7:0]]
			Timer Enable (TMEN)
			This field is used to enable WDTCNT start counting.
			When this field is not C1, WDTCNT increases at the frequency defined in CLKDIV field.If this bit is 0,
			WDTCNT stops counting and stays at the same value.
			C1:Disable
			Other:Enable
			 */
			uint32_t en:			8;
			/**
			bitpos: [[15:8]]
			Timer Interrupt Enable(TIEN)
			This field is used to enable Timer Interrupt function.
			When this field is not C1, the Timer Interrupt function is enabled.The WDT_INTRJ signal goes low when timer overflows.
			The WDT_INTRJ signal keeps in low until WDTCNT is reloaded with a new value that is not 0xFFFFFFFF or TIEN is clear to 0.
			C1:Disable
			Other:Enable
			 */
			uint32_t ien:			8;
			/**
			bitpos: [[23:16]]
			Watch Dog Timer Enable (WDTEN)
			This field is used to enable Watch Dog function.
			When this field is not C1,the Watch Dog function is enabled.The WDT_RSTJ signal goes low when timer overflows.
			The WDT_RSTJ signal keeps in low,until WDT module receives a reset signal and then WDTCNT becomes 0.Clearing WDTEN to 0 also clears WDT_RSTJ,too.
			C1:Disable
			Other:Enable
			 */
			uint32_t wdten:			8;
			/**
			bitpos: [[31:24]]
			Watch Dog Timer to CPU Enable (WDT_2C_EN)
			This field is used to enable Watch Dog function.
			When this field is not C1,the Watch Dog function is enabled. The WDT_2C_RSTJ signal goes low when timer overflows.The WDT_2C_RSTJ signal keeps in low,
			until WDT module receives a reset signal and then WDTCNT becomes 0.Clearing WDTEN to 0 also clears WDT_2C_RSTJ,too.
			C1:Disable
			Other:Enable
			 */
			uint32_t wdt_2c_en:			8;
		};
		uint32_t val;
	} conf2;	/* REG_WDT_BASE + 0x8 */

	uint32_t reserved_c; /* REG_WDT_BASE + 0xc */
	uint32_t reserved_10; /* REG_WDT_BASE + 0x10 */
	uint32_t reserved_14; /* REG_WDT_BASE + 0x14 */
	uint32_t reserved_18; /* REG_WDT_BASE + 0x18 */

	union {
		struct {
			/**
			bitpos: [[31:0]]
			Watch Dog Register Write Control (WDT_WR_EN)
			This field is used to enable Watch Dog write register function.When this field is 1ACCE551, then it is able to write watchdog register.
			Other:Disable
			1ACCE551:Enable
			 */
			uint32_t wdt_wr_en:			32;
		};
		uint32_t val;
	} wclrl;	/* REG_WDT_BASE + 0x1c */

} wdt_reg_t;


#ifndef __KERNEL__
#ifdef __cplusplus
}
#endif
#endif

#endif  /* __WDT_REG_STRUCT_H__ */
