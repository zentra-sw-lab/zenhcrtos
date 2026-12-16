#ifndef __WDT_REG_H__
#define __WDT_REG_H__

#ifndef __KERNEL__
#ifdef __cplusplus
extern "c" {
#endif
#endif


#define __REG_WDT_BASE		( REG_WDT_BASE )

/**
 bitpos: [31:0]
 WDT counter (WDTCNT)
 This register is the counter of WDT.
 When TMEN bit in WDTCTRL register is’1’, WDTCNT increases at the frequency defined by
 the CLKDIV field in WDTCTRL register,
 After WDTCNT reaches 0xFFFFFFFF,it stops counting and generates a reset signal or
 interrupt signal depending on the setting of WDTCTRL register.
 */

#define R_WDT_COUNT		( __REG_WDT_BASE + 0x0 )


#define R_WDT_CONF		( __REG_WDT_BASE + 0x4 )

/**
 bitpos: [1:0]
 This field specifies the clock divisor for counting frequency.
 			00: counting frequency = 27MHz frequency / 32
 			01: counting frequency = 27MHz frequency / 64
 			10: counting frequency = 27MHz frequency / 128
 			11: counting frequency = 27MHz frequency / 256
 */
#define F_WDT_0004_CLKDIV 0x00000003
#define F_WDT_0004_CLKDIV_M 0x00000003
#define F_WDT_0004_CLKDIV_V 0x3
#define F_WDT_0004_CLKDIV_S 0
/**
 bitpos: [3]
 Timer overflow status (RO),
 it is cleared when count is reloaded with value != 0xffffffff or ien = 0
 0:Not overflow
 1:Overflow
 */
#define F_WDT_0004_OVERFLOW 0x00000008
#define F_WDT_0004_OVERFLOW_M 0x00000008
#define F_WDT_0004_OVERFLOW_V 0x1
#define F_WDT_0004_OVERFLOW_S 3

#define R_WDT_CONF2		( __REG_WDT_BASE + 0x8 )

/**
 bitpos: [7:0]
 Timer Enable (TMEN)
 This field is used to enable WDTCNT start counting.When this field is not C1,
 WDTCNT increases at the frequency defined in CLKDIV field.If this bit is 0,
 WDTCNT stops counting and stays at the same value.
 C1:Disable
 Other:Enable
 */
#define F_WDT_0008_EN 0x000000FF
#define F_WDT_0008_EN_M 0x000000FF
#define F_WDT_0008_EN_V 0xFF
#define F_WDT_0008_EN_S 0
/**
 bitpos: [15:8]
 Timer Interrupt Enable(TIEN)
 This field is used to enable Timer Interrupt function.
 When this field is not C1, the Timer Interrupt function is enabled.The WDT_INTRJ signal goes low when timer overflows.
 The WDT_INTRJ signal keeps in low until WDTCNT is reloaded with a new value that is not 0xFFFFFFFF or TIEN is clear to 0.
 C1:Disable
 Other:Enable
 */
#define F_WDT_0008_IEN 0x0000FF00
#define F_WDT_0008_IEN_M 0x0000FF00
#define F_WDT_0008_IEN_V 0xFF
#define F_WDT_0008_IEN_S 8
/**
 bitpos: [23:16]
 Watch Dog Timer Enable (WDTEN)
 This field is used to enable Watch Dog function.
 When this field is not C1,the Watch Dog function is enabled.The WDT_RSTJ signal goes low when timer overflows.
 The WDT_RSTJ signal keeps in low,until WDT module receives a reset signal and then WDTCNT becomes 0.Clearing WDTEN to 0 also clears WDT_RSTJ,too.
 C1:Disable
 Other:Enable
 */
#define F_WDT_0008_WDTEN 0x00FF0000
#define F_WDT_0008_WDTEN_M 0x00FF0000
#define F_WDT_0008_WDTEN_V 0xFF
#define F_WDT_0008_WDTEN_S 16
/**
 bitpos: [31:24]
 Watch Dog Timer to CPU Enable (WDT_2C_EN)
 This field is used to enable Watch Dog function.When this field is not C1,the Watch Dog function is enabled.
 The WDT_2C_RSTJ signal goes low when timer overflows.The WDT_2C_RSTJ signal keeps in low,
 until WDT module receives a reset signal and then WDTCNT becomes 0.Clearing WDTEN to 0 also clears WDT_2C_RSTJ,too.
 C1:Disable
 Other:Enable
 */
#define F_WDT_0008_WDT_2C_EN 0xFF000000
#define F_WDT_0008_WDT_2C_EN_M 0xFF000000
#define F_WDT_0008_WDT_2C_EN_V 0xFF
#define F_WDT_0008_WDT_2C_EN_S 24

#define R_WDT_WCLRL		( __REG_WDT_BASE + 0x1C )

/**
 bitpos: [31:0]
 Watch Dog Register Write Control (WDT_WR_EN)
 This field is used to enable Watch Dog write register function.When this field is 1ACCE551, then it is able to write watchdog register.
 Other:Disable
 1ACCE551:Enable
 */
#define F_WDT_001C_WDT_WR_EN 0xFFFFFFFF
#define F_WDT_001C_WDT_WR_EN_M 0xFFFFFFFF
#define F_WDT_001C_WDT_WR_EN_V 0xFFFFFFFF
#define F_WDT_001C_WDT_WR_EN_S 0

#ifndef __KERNEL__
#ifdef __cplusplus
}
#endif
#endif

#endif  /* __WDT_REG_H__ */
