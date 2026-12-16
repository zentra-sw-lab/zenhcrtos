/**
 * @file hsvc_led_rgb_api.hpp
 * @brief LED RGB API 头文件
 *
 * 应用端调用接口，用于控制 RGB LED 颜色。
 */

#pragma once
#include "hsvc_api.hpp"

namespace HSVC {

/**
 * @brief LED RGB 颜色枚举
 */
enum LedColor {
    LED_COLOR_WHITE   = 0,  /**< 白色 */
    LED_COLOR_MAGENTA = 1,  /**< 紫色/品红 */
    LED_COLOR_CYAN    = 2,  /**< 青色 */
    LED_COLOR_YELLOW  = 3,  /**< 黄色 */
    LED_COLOR_RED     = 4,  /**< 红色 */
    LED_COLOR_BLUE    = 5,  /**< 蓝色 */
    LED_COLOR_GREEN   = 6,  /**< 绿色 */
    LED_COLOR_MAX     = 7   /**< 颜色数量 */
};

/**
 * @brief LED RGB 颜色信息
 */
struct LedColorInfo {
    int color_id;           /**< 颜色索引 */
    std::string name;       /**< 颜色英文名称 */
    std::string name_cn;    /**< 颜色中文名称 */
    unsigned char r;        /**< R通道电平 */
    unsigned char g;        /**< G通道电平 */
    unsigned char b;        /**< B通道电平 */
    unsigned int rgb_value; /**< RGB颜色值 (0xRRGGBB) */
};

/**
 * @brief LED RGB API 类
 */
class LedRgbApi : public BaseApi {
public:
    LedRgbApi();
    ~LedRgbApi() = default;

    /**
     * @brief 设置 LED 颜色
     * @param color 颜色索引 (0-7)
     * @return 0 成功，负值表示错误
     */
    int SetColor(LedColor color);

    /**
     * @brief 获取当前 LED 颜色
     * @return 当前颜色索引
     */
    LedColor GetColor(void);

    /**
     * @brief 保存当前颜色设置到持久化存储
     * @return 0 成功，负值表示错误
     */
    int SaveConfig(void);

    /**
     * @brief 切换到下一个颜色
     * @return 新的颜色索引
     */
    LedColor NextColor(void);

    /**
     * @brief 切换到上一个颜色
     * @return 新的颜色索引
     */
    LedColor PrevColor(void);

    /**
     * @brief 启动自动颜色循环（每2秒自动切换到下一个颜色）
     * @return 0 成功，负值表示错误
     */
    int StartAutoCycle(void);

    /**
     * @brief 获取颜色信息
     * @param color 颜色索引
     * @param info 输出颜色信息
     * @return 0 成功，负值表示错误
     */
    int GetColorInfo(LedColor color, LedColorInfo &info);

    /**
     * @brief 获取颜色名称
     * @param color 颜色索引
     * @return 颜色英文名称
     */
    std::string GetColorName(LedColor color);

    /**
     * @brief 获取颜色中文名称
     * @param color 颜色索引
     * @return 颜色中文名称
     */
    std::string GetColorNameCn(LedColor color);

    /**
     * @brief 获取颜色RGB值
     * @param color 颜色索引
     * @return RGB颜色值 (0xRRGGBB格式)
     */
    unsigned int GetColorValue(LedColor color);

    /**
     * @brief 直接设置 R/G/B 引脚逻辑电平（0/1），不经过预置颜色表
     * @return 0 成功，负值为错误码
     */
    int SetRaw(unsigned char r, unsigned char g, unsigned char b);

private:
    /** 静态对象可能早于 led_rgb 服务注册，首次 IPC 前若 Identity 无效则重新获取 */
    void EnsureIdentity();
};

} // namespace HSVC
