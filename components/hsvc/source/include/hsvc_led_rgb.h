/**
 * @file hsvc_led_rgb.h
 * @brief LED RGB 服务端头文件
 *
 * 使用 PINPAD_L00/L01/L02 控制 RGB LED，通过高低电平组合实现多种颜色。
 */

#ifndef __HSVC_LED_RGB_H__
#define __HSVC_LED_RGB_H__

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define HSVC_LED_RGB_SERVICE "led_rgb"

/**
 * @brief LED RGB 颜色索引枚举
 */
typedef enum {
    HSVC_LED_COLOR_WHITE   = 0,  /**< 白色 (1,1,1) */
    HSVC_LED_COLOR_MAGENTA = 1,  /**< 紫色/品红 (1,0,1) */
    HSVC_LED_COLOR_CYAN    = 2,  /**< 青色 (0,1,1) */
    HSVC_LED_COLOR_YELLOW  = 3,  /**< 黄色 (1,1,0) */
    HSVC_LED_COLOR_RED     = 4,  /**< 红色 (1,0,0) */
    HSVC_LED_COLOR_BLUE    = 5,  /**< 蓝色 (0,0,1) */
    HSVC_LED_COLOR_GREEN   = 6,  /**< 绿色 (0,1,0) */
    HSVC_LED_COLOR_MAX     = 7   /**< 颜色数量 */
} HsvcLedColorType;

/**
 * @brief LED RGB 消息类型
 */
typedef enum {
    HSVC_LED_RGB_MSG_SET_COLOR,      /**< 设置颜色 */
    HSVC_LED_RGB_MSG_GET_COLOR,      /**< 获取当前颜色 */
    HSVC_LED_RGB_MSG_SAVE_CONFIG,    /**< 保存配置到持久化存储 */
    HSVC_LED_RGB_MSG_NEXT_COLOR,     /**< 切换到下一个颜色 */
    HSVC_LED_RGB_MSG_PREV_COLOR,     /**< 切换到上一个颜色 */
    HSVC_LED_RGB_MSG_GET_COLOR_INFO, /**< 获取颜色信息（可选，应用侧建议用本地映射表） */
    HSVC_LED_RGB_MSG_SET_RAW,        /**< 直接设置 R/G/B 引脚逻辑电平 0/1 */
    HSVC_LED_RGB_MSG_START_AUTO_CYCLE, /**< 启动自动颜色循环（每2秒切换一次） */
} HsvcLedRgbMsgType;

/**
 * @brief LED RGB 颜色信息结构
 */
typedef struct {
    HsvcLedColorType color_id;   /**< 颜色索引 */
    char name[16];               /**< 颜色英文名称 */
    char name_cn[16];            /**< 颜色中文名称 */
    unsigned char r;             /**< R通道电平 (0或1) */
    unsigned char g;             /**< G通道电平 (0或1) */
    unsigned char b;             /**< B通道电平 (0或1) */
    unsigned int rgb_value;      /**< RGB颜色值 (0xRRGGBB格式) */
} HsvcLedColorInfo;

/**
 * @brief 设置颜色请求
 */
typedef struct {
    HsvcLedColorType color;
} HsvcLedRgbSetColorReq;

/**
 * @brief 获取颜色信息请求
 */
typedef struct {
    HsvcLedColorType color;
} HsvcLedRgbGetColorInfoReq;

/** 直接驱动三路 GPIO 逻辑电平（0/1），受 DTS active-high / active-low 影响 */
typedef struct {
    uint8_t r;
    uint8_t g;
    uint8_t b;
} HsvcLedRgbRawReq;

#ifdef __cplusplus
}
#endif

#endif /* __HSVC_LED_RGB_H__ */
