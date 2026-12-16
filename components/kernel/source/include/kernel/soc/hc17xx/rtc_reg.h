#ifndef __RTC_REG_H__
#define __RTC_REG_H__

#ifndef __KERNEL__
#ifdef __cplusplus
extern "c" {
#endif
#endif


#define __REG_RTC_BASE		( REG_RTC_BASE )


#define R_RTC_RTC_CTRL_REG		( __REG_RTC_BASE + 0x0 )

/**
 bitpos: [0]
 RTC计数器使能信号
 */
#define F_RTC_0000_RTC_CNT_EN 0x00000001
#define F_RTC_0000_RTC_CNT_EN_M 0x00000001
#define F_RTC_0000_RTC_CNT_EN_V 0x1
#define F_RTC_0000_RTC_CNT_EN_S 0
/**
 bitpos: [8]
 RTC计数值更新信号，写1将RTC_CNT_LOAD寄存器的值赋给RTC_CNT，防止写过程中的进位导致写入错误；
 读回为0
 */
#define F_RTC_0000_RTC_UPDATE 0x00000100
#define F_RTC_0000_RTC_UPDATE_M 0x00000100
#define F_RTC_0000_RTC_UPDATE_V 0x1
#define F_RTC_0000_RTC_UPDATE_S 8
/**
 bitpos: [9]
 清空SNAPSHOT寄存器，读回为0
 */
#define F_RTC_0000_RTC_SNAPSHOT_CLR 0x00000200
#define F_RTC_0000_RTC_SNAPSHOT_CLR_M 0x00000200
#define F_RTC_0000_RTC_SNAPSHOT_CLR_V 0x1
#define F_RTC_0000_RTC_SNAPSHOT_CLR_S 9
/**
 bitpos: [10]
 写1将RTC计数器当前计数值更新到RTC_CNT_READ寄存器，再由软件读出RTC_CNT_READ寄存器，防止读过程中的进位导致读出错误；
 读回为0
 */
#define F_RTC_0000_RTC_CAPTURE 0x00000400
#define F_RTC_0000_RTC_CAPTURE_M 0x00000400
#define F_RTC_0000_RTC_CAPTURE_V 0x1
#define F_RTC_0000_RTC_CAPTURE_S 10
/**
 bitpos: [16]
 RTC_CNT计数溢出标志位，写1清零
 */
#define F_RTC_0000_RTC_OVERFLOW 0x00010000
#define F_RTC_0000_RTC_OVERFLOW_M 0x00010000
#define F_RTC_0000_RTC_OVERFLOW_V 0x1
#define F_RTC_0000_RTC_OVERFLOW_S 16

#define R_RTC_RTC_LOAD_L_REG		( __REG_RTC_BASE + 0x4 )

/**
 bitpos: [31:0]
 RTC软件写入值低32位，在RTC_UPDATE时更新到RTC计数器
 */
#define F_RTC_0004_RTC_LOAD_L 0xFFFFFFFF
#define F_RTC_0004_RTC_LOAD_L_M 0xFFFFFFFF
#define F_RTC_0004_RTC_LOAD_L_V 0xFFFFFFFF
#define F_RTC_0004_RTC_LOAD_L_S 0

#define R_RTC_RTC_LOAD_H_REG		( __REG_RTC_BASE + 0x8 )

/**
 bitpos: [31:0]
 RTC软件写入值高32位，在RTC_UPDATE时更新到RTC计数器
 */
#define F_RTC_0008_RTC_LOAD_H 0xFFFFFFFF
#define F_RTC_0008_RTC_LOAD_H_M 0xFFFFFFFF
#define F_RTC_0008_RTC_LOAD_H_V 0xFFFFFFFF
#define F_RTC_0008_RTC_LOAD_H_S 0

#define R_RTC_RTC_SNAPSHOT_L_REG		( __REG_RTC_BASE + 0xC )

/**
 bitpos: [31:0]
 RTC_SNAPSHOT低32位，在watchdog发出复位信号时更新，软件通过写RTC_SNAPSHOT_CLR位清零
 */
#define F_RTC_000C_RTC_SNAPSHOT_L 0xFFFFFFFF
#define F_RTC_000C_RTC_SNAPSHOT_L_M 0xFFFFFFFF
#define F_RTC_000C_RTC_SNAPSHOT_L_V 0xFFFFFFFF
#define F_RTC_000C_RTC_SNAPSHOT_L_S 0

#define R_RTC_RTC_SNAPSHOT_H_REG		( __REG_RTC_BASE + 0x10 )

/**
 bitpos: [31:0]
 RTC_SNAPSHOT高32位，在watchdog发出复位信号时更新，软件通过写RTC_SNAPSHOT_CLR位清零
 */
#define F_RTC_0010_RTC_SNAPSHOT_H 0xFFFFFFFF
#define F_RTC_0010_RTC_SNAPSHOT_H_M 0xFFFFFFFF
#define F_RTC_0010_RTC_SNAPSHOT_H_V 0xFFFFFFFF
#define F_RTC_0010_RTC_SNAPSHOT_H_S 0

#define R_RTC_RTC_CNT_READ_L_REG		( __REG_RTC_BASE + 0x14 )

/**
 bitpos: [31:0]
 RTC计数器读出值低32位，在软件将RTC_CAPTURE位写1时更新为RTC计数器当前计数值
 */
#define F_RTC_0014_RTC_CNT_READ_L 0xFFFFFFFF
#define F_RTC_0014_RTC_CNT_READ_L_M 0xFFFFFFFF
#define F_RTC_0014_RTC_CNT_READ_L_V 0xFFFFFFFF
#define F_RTC_0014_RTC_CNT_READ_L_S 0

#define R_RTC_RTC_CNT_READ_H_REG		( __REG_RTC_BASE + 0x18 )

/**
 bitpos: [31:0]
 RTC计数器读出值高32位，在软件将RTC_CAPTURE位写1时更新为RTC计数器当前计数值
 */
#define F_RTC_0018_RTC_CNT_READ_H 0xFFFFFFFF
#define F_RTC_0018_RTC_CNT_READ_H_M 0xFFFFFFFF
#define F_RTC_0018_RTC_CNT_READ_H_V 0xFFFFFFFF
#define F_RTC_0018_RTC_CNT_READ_H_S 0

#ifndef __KERNEL__
#ifdef __cplusplus
}
#endif
#endif

#endif  /* __RTC_REG_H__ */
