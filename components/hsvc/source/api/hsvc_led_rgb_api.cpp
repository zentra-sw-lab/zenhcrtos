/**
 * @file hsvc_led_rgb_api.cpp
 * @brief LED RGB API 实现
 */

#include <stdio.h>
#include <cerrno>
#include <cstdint>
#include <cstring>
#include <cstdlib>
#include "hsvc_led_rgb_api.hpp"
#include "hsvc_led_rgb.h"

namespace HSVC
{

/* 本地颜色信息表（用于快速查询，避免频繁IPC） */
static const struct {
    const char *name;
    const char *name_cn;
    unsigned char r, g, b;
    unsigned int rgb_value;
} s_local_color_table[LED_COLOR_MAX] = {
    { "White",   "白色", 1, 1, 1, 0xFFFFFF },
    { "Magenta", "紫色", 1, 0, 1, 0xFF00FF },
    { "Cyan",    "青色", 0, 1, 1, 0x00FFFF },
    { "Yellow",  "黄色", 1, 1, 0, 0xFFFF00 },
    { "Red",     "红色", 1, 0, 0, 0xFF0000 },
    { "Blue",    "蓝色", 0, 0, 1, 0x0000FF },
    { "Green",   "绿色", 0, 1, 0, 0x00FF00 },
};

LedRgbApi::LedRgbApi()
{
    mIdentity = SAMGR_GetIdentity(HSVC_LED_RGB_SERVICE, NULL);
}

void LedRgbApi::EnsureIdentity()
{
    if (!IsServiceValid()) {
        mIdentity = SAMGR_GetIdentity(HSVC_LED_RGB_SERVICE, NULL);
    }
}

/* 设置颜色回调结果 */
struct SetColorCallbackResult : CallbackResult {
    int &ret_value;
    SetColorCallbackResult(int &ret, int init = -1)
        : ret_value(ret)
        , CallbackResult(init) {}
};

int LedRgbApi::SetColor(LedColor color)
{
    EnsureIdentity();
    if (color < 0 || color >= LED_COLOR_MAX) {
        return -EINVAL;
    }

    int ret_value = -1;
    SetColorCallbackResult result(ret_value);
    Handler handler = [](const Request *request, const Response *response)
    {
        auto r = static_cast<SetColorCallbackResult *>((void *)request->opaque);
        r->ret_value = (int)(intptr_t)response->data;
        r->ret = 0;
    };

    SimpleRequest(HSVC_LED_RGB_MSG_SET_COLOR, handler, result, (void *)(intptr_t)color, 0);

    return ret_value;
}

/* 获取颜色回调结果 */
struct GetColorCallbackResult : CallbackResult {
    LedColor &color;
    GetColorCallbackResult(LedColor &c, int ret = -1)
        : color(c)
        , CallbackResult(ret) {}
};

LedColor LedRgbApi::GetColor(void)
{
    EnsureIdentity();
    LedColor color = LED_COLOR_WHITE;
    GetColorCallbackResult result(color);
    Handler handler = [](const Request *request, const Response *response)
    {
        auto r = static_cast<GetColorCallbackResult *>((void *)request->opaque);
        r->color = (LedColor)(intptr_t)response->data;
        r->ret = 0;
    };

    SimpleRequest(HSVC_LED_RGB_MSG_GET_COLOR, handler, result, NULL, 0);

    return color;
}

int LedRgbApi::SaveConfig(void)
{
    EnsureIdentity();
    int ret_value = -1;
    SetColorCallbackResult result(ret_value);
    Handler handler = [](const Request *request, const Response *response)
    {
        auto r = static_cast<SetColorCallbackResult *>((void *)request->opaque);
        r->ret_value = (int)(intptr_t)response->data;
        r->ret = 0;
    };

    SimpleRequest(HSVC_LED_RGB_MSG_SAVE_CONFIG, handler, result, NULL, 0);

    return ret_value;
}

LedColor LedRgbApi::NextColor(void)
{
    EnsureIdentity();
    LedColor color = LED_COLOR_WHITE;
    GetColorCallbackResult result(color);
    Handler handler = [](const Request *request, const Response *response)
    {
        auto r = static_cast<GetColorCallbackResult *>((void *)request->opaque);
        r->color = (LedColor)(intptr_t)response->data;
        r->ret = 0;
    };

    SimpleRequest(HSVC_LED_RGB_MSG_NEXT_COLOR, handler, result, NULL, 0);

    return color;
}

LedColor LedRgbApi::PrevColor(void)
{
    EnsureIdentity();
    LedColor color = LED_COLOR_WHITE;
    GetColorCallbackResult result(color);
    Handler handler = [](const Request *request, const Response *response)
    {
        auto r = static_cast<GetColorCallbackResult *>((void *)request->opaque);
        r->color = (LedColor)(intptr_t)response->data;
        r->ret = 0;
    };

    SimpleRequest(HSVC_LED_RGB_MSG_PREV_COLOR, handler, result, NULL, 0);

    return color;
}

int LedRgbApi::StartAutoCycle(void)
{
    EnsureIdentity();
    int ret_value = -1;
    SetColorCallbackResult result(ret_value);
    Handler handler = [](const Request *request, const Response *response)
    {
        auto r = static_cast<SetColorCallbackResult *>((void *)request->opaque);
        r->ret_value = (int)(intptr_t)response->data;
        r->ret = 0;
    };

    SimpleRequest(HSVC_LED_RGB_MSG_START_AUTO_CYCLE, handler, result, NULL, 0);

    return ret_value;
}
/* 获取颜色信息回调结果 */
struct GetColorInfoCallbackResult : CallbackResult {
    LedColorInfo &info;
    GetColorInfoCallbackResult(LedColorInfo &i, int ret = -1)
        : info(i)
        , CallbackResult(ret) {}
};

int LedRgbApi::GetColorInfo(LedColor color, LedColorInfo &info)
{
    if (color < 0 || color >= LED_COLOR_MAX) {
        return -EINVAL;
    }

    /* 使用本地表快速返回 */
    info.color_id = color;
    info.name = s_local_color_table[color].name;
    info.name_cn = s_local_color_table[color].name_cn;
    info.r = s_local_color_table[color].r;
    info.g = s_local_color_table[color].g;
    info.b = s_local_color_table[color].b;
    info.rgb_value = s_local_color_table[color].rgb_value;

    return 0;
}

std::string LedRgbApi::GetColorName(LedColor color)
{
    if (color < 0 || color >= LED_COLOR_MAX) {
        return "Unknown";
    }
    return s_local_color_table[color].name;
}

std::string LedRgbApi::GetColorNameCn(LedColor color)
{
    if (color < 0 || color >= LED_COLOR_MAX) {
        return "未知";
    }
    return s_local_color_table[color].name_cn;
}

unsigned int LedRgbApi::GetColorValue(LedColor color)
{
    if (color < 0 || color >= LED_COLOR_MAX) {
        return 0x000000;
    }
    return s_local_color_table[color].rgb_value;
}

int LedRgbApi::SetRaw(unsigned char r, unsigned char g, unsigned char b)
{
	EnsureIdentity();
	/* 与 SetColor 相同：len=0，RGB 打包进 data 指针；避免 SAMGR_FreeMsg 释放 payload */
	uintptr_t packed = (r ? 1u : 0u) | ((g ? 1u : 0u) << 8) | ((b ? 1u : 0u) << 16);
	int ret_value = -1;
	SetColorCallbackResult result(ret_value);
	Handler handler = [](const Request *request, const Response *response)
	{
		auto rr = static_cast<SetColorCallbackResult *>((void *)request->opaque);
		rr->ret_value = (int)(intptr_t)response->data;
		rr->ret = 0;
	};

	SimpleRequest(HSVC_LED_RGB_MSG_SET_RAW, handler, result, (void *)(intptr_t)packed, 0);

    return ret_value;
}

} // namespace HSVC
