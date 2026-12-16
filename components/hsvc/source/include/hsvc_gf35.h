#ifndef _HSVC_GF35_H_
#define _HSVC_GF35_H_

typedef unsigned char   u8;
typedef unsigned short  u16;
typedef unsigned int    u32;

#define HSVC_GF35_SERVICE           "GF35"

/* GF35 I2C 地址 */
#define GF35_I2C_ADRW               0x60    /* 写地址 */
#define GF35_I2C_ADRR               0x61    /* 读地址 */

/* 音量范围 */
#define GF35_VOLUME_MAX             47      /* 最大音量 */
#define GF35_VOLUME_DEFAULT         23      /* 默认音量 */
#define GF35_VOLUME_MIN             0       /* 最小音量(静音) */

/* 频点范围 (10kHz为单位) */
#define GF35_FREQ_MIN               5000    /* 50.00MHz (MIN_BASE) */
#define GF35_FREQ_MED               6000    /* 60.00MHz (MED_BASE) */
#define GF35_FREQ_MAX               10800   /* 108.00MHz */
#define GF35_FREQ_DEFAULT           8750    /* 87.50MHz */

/* RSSI范围 */
#define GF35_RSSI_MIN               0
#define GF35_RSSI_MAX               127

/* 芯片ID */
#define GF35_CHIP_ID                0x5808

/* 晶振类型 (配置用) */
#define GF35_XTAL_32K768            0
#define GF35_XTAL_12M               1
#define GF35_XTAL_13M               2
#define GF35_XTAL_19M2              3
#define GF35_XTAL_15M2              4
#define GF35_XTAL_24M               5
#define GF35_XTAL_26M               6
#define GF35_XTAL_38M4              7

/* GF35 控制状态结构体 */
typedef struct {
    u16     FreqVal;            /* 当前频率 (10kHz) */
    u8      VolumeVal;          /* 当前音量 */
    u8      MuteSta;            /* 静音状态 (1=静音, 0=非静音) */
    u16     RSSIVal;            /* RSSI值 */
    u8      StereoSta;          /* 立体声状态 */
    u8      PowerSta;           /* 电源状态 */
} GF35_type;

extern GF35_type GF35_ctl;

/* I2C ID 枚举 */
typedef enum {
    HSVC_GF35_I2C_ID_NONE,
    HSVC_GF35_I2C_ID_0,
    HSVC_GF35_I2C_ID_1,
    HSVC_GF35_I2C_ID_2,
    HSVC_GF35_I2C_ID_3,
} HSVC_GF35_I2C_ID;

/* 消息类型 */
typedef enum {
    HSVC_GF35_MSG_INIT,             /* 初始化(上电) */
    HSVC_GF35_MSG_DEINIT,           /* 去初始化(掉电) */
    HSVC_GF35_MSG_SET_FREQ,         /* 设置频率 */
    HSVC_GF35_MSG_SEEK,             /* 搜台(valid stop) */
    HSVC_GF35_MSG_GET_RSSI,         /* 获取RSSI */
    HSVC_GF35_MSG_SET_VOLUME,       /* 设置音量 */
    HSVC_GF35_MSG_SET_MUTE,         /* 设置静音 */
    HSVC_GF35_MSG_SET_STEREO,       /* 设置立体声 */
} HsvcGf35MsgType;

#endif /* _HSVC_GF35_H_ */
