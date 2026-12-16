/**
 * @file hsvc_led_rgb.c
 * @brief LED RGB 服务端实现
 *
 * 使用 PINPAD_L00/L01/L02 控制 RGB LED，通过高低电平组合实现多种颜色。
 * 从DTS读取引脚配置，支持颜色配置持久化存储。
 */

#include <errno.h>
#include <stdbool.h>
#include <unistd.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <pthread.h>

#include <log_inner.h>
#include <hsvc_led_rgb.h>
#include <hcuapi/gpio.h>
#include <hudi/hudi_persistentmem.h>

#ifdef __HCRTOS__
#include <kernel/lib/fdt_api.h>
#endif

/* 持久化存储的属性名 */
#define PROP_LED_RGB_COLOR "led.rgb.color"
#define PropNameLen(prop) (sizeof(prop) - 1)

/* 颜色映射表 */
static const HsvcLedColorInfo s_color_table[HSVC_LED_COLOR_MAX] = {
    { HSVC_LED_COLOR_WHITE,   "White",   "白色", 1, 1, 1, 0xFFFFFF },
    { HSVC_LED_COLOR_MAGENTA, "Magenta", "紫色", 1, 0, 1, 0xFF00FF },
    { HSVC_LED_COLOR_CYAN,    "Cyan",    "青色", 0, 1, 1, 0x00FFFF },
    { HSVC_LED_COLOR_YELLOW,  "Yellow",  "黄色", 1, 1, 0, 0xFFFF00 },
    { HSVC_LED_COLOR_RED,     "Red",     "红色", 1, 0, 0, 0xFF0000 },
    { HSVC_LED_COLOR_BLUE,    "Blue",    "蓝色", 0, 0, 1, 0x0000FF },
    { HSVC_LED_COLOR_GREEN,   "Green",   "绿色", 0, 1, 0, 0x00FF00 },
};

/* 模块状态 */
typedef struct {
    bool initialized;
    HsvcLedColorType current_color;
    int pin_red;
    int pin_green;
    int pin_blue;
    bool active_high;
    /** DTS 中 ignore-persisted-color：启动时不读 hudi，始终用 default-color（固定演示/忽略历史保存） */
    bool ignore_persisted_color;
    hudi_handle hudi_handle;
    bool auto_cycle_running;
    pthread_t auto_cycle_thread_id;
} LedRgbState;

static LedRgbState s_state = {
    .initialized = false,
    .current_color = HSVC_LED_COLOR_WHITE,
    .pin_red = -1,
    .pin_green = -1,
    .pin_blue = -1,
    .active_high = true,
    .ignore_persisted_color = false,
    .hudi_handle = NULL,
    .auto_cycle_running = false,
    .auto_cycle_thread_id = 0,
};

/* 内部函数：设置GPIO电平 */
static int gpio_set_level(int pin, int level)
{
    if (pin < 0) {
        return -EINVAL;
    }

    gpio_configure(pin, GPIO_DIR_OUTPUT);
    gpio_set_output(pin, level ? 1 : 0);
    return 0;
}

/* 直接按逻辑 R/G/B（0/1）输出，考虑 active-high / active-low */
static int apply_raw_rgb(uint8_t r, uint8_t g, uint8_t b)
{
    int r_level = s_state.active_high ? (r ? 1 : 0) : (r ? 0 : 1);
    int g_level = s_state.active_high ? (g ? 1 : 0) : (g ? 0 : 1);
    int b_level = s_state.active_high ? (b ? 1 : 0) : (b ? 0 : 1);
    int err = 0;

    if (gpio_set_level(s_state.pin_red, r_level) != 0)
        err = -EIO;
    if (gpio_set_level(s_state.pin_green, g_level) != 0)
        err = -EIO;
    if (gpio_set_level(s_state.pin_blue, b_level) != 0)
        err = -EIO;
    return err;
}

#ifdef __HCRTOS__
/* 未提供 fdt_node_property_exist 链接符号，用 fdt_get_property_data_by_name 判断属性是否存在 */
static bool led_rgb_fdt_prop_present(int np, const char *name)
{
    int len = 0;
    return fdt_get_property_data_by_name(np, name, &len) != NULL;
}
#endif

/* 内部函数：从DTS读取配置 */
static int load_dts_config(void)
{
#ifdef __HCRTOS__
    int np = fdt_node_probe_by_path("/hcrtos/led-rgb");
    if (np < 0) {
        hsvc_log(HSVC_LL_WARNING, "[LED_RGB] DTS node /hcrtos/led-rgb not found");
        return -ENOENT;
    }

    uint32_t pin_val[2];

    /* 读取红色引脚 */
    if (fdt_get_property_u_32_array(np, "pinmux-red", pin_val, 2) == 0) {
        s_state.pin_red = (int)pin_val[0];
    }

    /* 读取绿色引脚 */
    if (fdt_get_property_u_32_array(np, "pinmux-green", pin_val, 2) == 0) {
        s_state.pin_green = (int)pin_val[0];
    }

    /* 读取蓝色引脚 */
    if (fdt_get_property_u_32_array(np, "pinmux-blue", pin_val, 2) == 0) {
        s_state.pin_blue = (int)pin_val[0];
    }

    /* 读取极性 */
    if (led_rgb_fdt_prop_present(np, "active-high")) {
        s_state.active_high = true;
    } else if (led_rgb_fdt_prop_present(np, "active-low")) {
        s_state.active_high = false;
    }

    /* 读取默认颜色 */
    uint32_t default_color = 0;
    if (fdt_get_property_u_32_index(np, "default-color", 0, &default_color) == 0) {
        if (default_color < HSVC_LED_COLOR_MAX) {
            s_state.current_color = (HsvcLedColorType)default_color;
        }
    }

    if (led_rgb_fdt_prop_present(np, "ignore-persisted-color")) {
        s_state.ignore_persisted_color = true;
        hsvc_log(HSVC_LL_INFO, "[LED_RGB] ignore-persisted-color: will not load led.rgb.color from storage");
    } else {
        s_state.ignore_persisted_color = false;
    }

    hsvc_log(HSVC_LL_INFO, "[LED_RGB] DTS config: R=%d, G=%d, B=%d, active_high=%d, default=%d",
           s_state.pin_red, s_state.pin_green, s_state.pin_blue,
           s_state.active_high, s_state.current_color);

    return 0;
#else
    /* Linux: 使用默认引脚配置 */
    s_state.pin_red = 0;
    s_state.pin_green = 1;
    s_state.pin_blue = 2;
    s_state.active_high = true;
    hsvc_log(HSVC_LL_INFO, "[LED_RGB] Using default pin config: R=%d, G=%d, B=%d",
           s_state.pin_red, s_state.pin_green, s_state.pin_blue);
    return 0;
#endif
}

/* 内部函数：从持久化存储加载颜色设置 */
static int load_saved_color(void)
{
    if (!s_state.hudi_handle) {
        return -ENODEV;
    }

    uint8_t saved_color = 0;
    uint16_t value_len = sizeof(saved_color);

    int ret = hudi_persistentmem_kv_get(s_state.hudi_handle, 
                                        PROP_LED_RGB_COLOR, 
                                        PropNameLen(PROP_LED_RGB_COLOR),
                                        &saved_color, &value_len);
    if (ret != 0 || value_len != sizeof(saved_color)) {
        hsvc_log(HSVC_LL_INFO, "[LED_RGB] No saved color, using default");
        return -ENOENT;
    }

    if (saved_color < HSVC_LED_COLOR_MAX) {
        s_state.current_color = (HsvcLedColorType)saved_color;
        hsvc_log(HSVC_LL_INFO, "[LED_RGB] Loaded saved color: %d (%s) — overrides DTS default-color; "
               "erase key \"%s\" or use DTS ignore-persisted-color to use default-color",
               saved_color, s_color_table[saved_color].name, PROP_LED_RGB_COLOR);
    }

    return 0;
}

/* 内部函数：保存颜色设置到持久化存储 */
static int save_color_config(void)
{
    if (!s_state.hudi_handle) {
        return -ENODEV;
    }

    uint8_t color = (uint8_t)s_state.current_color;
    int ret = hudi_persistentmem_kv_put(s_state.hudi_handle,
                                        PROP_LED_RGB_COLOR,
                                        PropNameLen(PROP_LED_RGB_COLOR),
                                        &color, sizeof(color));
    if (ret == 0) {
        hsvc_log(HSVC_LL_INFO, "[LED_RGB] Saved color config: %d", color);
    } else {
        hsvc_log(HSVC_LL_ERROR, "[LED_RGB] Failed to save color config: %d", ret);
    }

    return ret;
}

/* 内部函数：应用当前颜色到GPIO */
static int apply_color_to_gpio(HsvcLedColorType color)
{
    if (color >= HSVC_LED_COLOR_MAX) {
        return -EINVAL;
    }

    const HsvcLedColorInfo *info = &s_color_table[color];

    /* 根据极性计算实际电平 */
    int r_level = s_state.active_high ? info->r : !info->r;
    int g_level = s_state.active_high ? info->g : !info->g;
    int b_level = s_state.active_high ? info->b : !info->b;

    int err = 0;

    if (gpio_set_level(s_state.pin_red, r_level) != 0)
        err = -EIO;
    if (gpio_set_level(s_state.pin_green, g_level) != 0)
        err = -EIO;
    if (gpio_set_level(s_state.pin_blue, b_level) != 0)
        err = -EIO;

    return err;
}

/* 内部应用颜色（不影响自动循环状态） */
static int led_rgb_apply_color(HsvcLedColorType color)
{
    if (color >= HSVC_LED_COLOR_MAX) {
        return -EINVAL;
    }

    int ret = apply_color_to_gpio(color);
    if (ret == 0) {
        s_state.current_color = color;
        hsvc_log(HSVC_LL_INFO, "[LED_RGB] Set color: %d (%s)", color, s_color_table[color].name);
    }

    return ret;
}

/* 设置颜色（外部调用，停止自动循环） */
static int led_rgb_set_color(HsvcLedColorType color)
{
    if (color >= HSVC_LED_COLOR_MAX) {
        return -EINVAL;
    }

    /* 手动设置颜色时停止自动循环 */
    if (s_state.auto_cycle_running) {
        s_state.auto_cycle_running = false;
        hsvc_log(HSVC_LL_INFO, "[LED_RGB] Auto cycle stopped by manual set");
    }

    return led_rgb_apply_color(color);
}

/* 获取当前颜色 */
static HsvcLedColorType led_rgb_get_color(void)
{
    return s_state.current_color;
}

/* 切换到下一个颜色（内部使用，不停止自动循环） */
static HsvcLedColorType led_rgb_next_color(void)
{
    HsvcLedColorType next = (HsvcLedColorType)((s_state.current_color + 1) % HSVC_LED_COLOR_MAX);
    led_rgb_apply_color(next);
    return next;
}

/* 切换到上一个颜色（内部使用，不停止自动循环） */
static HsvcLedColorType led_rgb_prev_color(void)
{
    HsvcLedColorType prev = (HsvcLedColorType)((s_state.current_color + HSVC_LED_COLOR_MAX - 1) % HSVC_LED_COLOR_MAX);
    led_rgb_apply_color(prev);
    return prev;
}

/* 自动循环线程：每2秒切换一次颜色 */
static void *led_rgb_auto_cycle_thread(void *arg)
{
    (void)arg;
    while (s_state.auto_cycle_running) {
        usleep(2000000); /* 2秒 */
        if (s_state.auto_cycle_running) {
            led_rgb_next_color();
        }
    }
    return NULL;
}

/* 启动自动循环 */
static int led_rgb_start_auto_cycle(void)
{
    if (s_state.auto_cycle_running) {
        return 0; /* 已在运行 */
    }
    s_state.auto_cycle_running = true;
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
    if (pthread_create(&s_state.auto_cycle_thread_id, &attr, led_rgb_auto_cycle_thread, NULL) != 0) {
        s_state.auto_cycle_running = false;
        pthread_attr_destroy(&attr);
        return -EIO;
    }
    pthread_attr_destroy(&attr);
    hsvc_log(HSVC_LL_INFO, "[LED_RGB] Auto cycle started (2s interval)");
    return 0;
}

/* 获取颜色信息 */
static const HsvcLedColorInfo *led_rgb_get_color_info(HsvcLedColorType color)
{
    if (color >= HSVC_LED_COLOR_MAX) {
        return NULL;
    }
    return &s_color_table[color];
}

/* ============== SAMGR 服务接口 ============== */

static const char *GetName(Service *service)
{
    (void)service;
    return HSVC_LED_RGB_SERVICE;
}

static BOOL Initialize(Service *service, Identity identity)
{
    (void)service;
    (void)identity;

    /* 打开持久化存储 */
    hudi_persistentmem_open(&s_state.hudi_handle);

    /* 从DTS加载引脚配置 */
    int ret = load_dts_config();
    if (ret < 0) {
        hsvc_log(HSVC_LL_WARNING, "[LED_RGB] Failed to load DTS config: %d", ret);
        /* 继续使用默认配置 */
    }

    /* 持久化 led.rgb.color 会覆盖 DTS default-color；ignore-persisted-color 时跳过 */
    if (!s_state.ignore_persisted_color) {
        load_saved_color();
    } else {
        hsvc_log(HSVC_LL_INFO, "[LED_RGB] Using DTS default color %d only (persisted not loaded)",
               (int)s_state.current_color);
    }

    /* 应用当前颜色 */
    ret = apply_color_to_gpio(s_state.current_color);
    if (ret < 0) {
        hsvc_log(HSVC_LL_ERROR, "[LED_RGB] Failed to apply initial color: %d", ret);
    }

    s_state.initialized = true;
    hsvc_log(HSVC_LL_INFO, "[LED_RGB] Service initialized, current color: %s",
           s_color_table[s_state.current_color].name);

    return TRUE;
}

static BOOL MessageHandle(Service *service, Request *msg)
{
    (void)service;

    switch (msg->msgId) {
    case HSVC_LED_RGB_MSG_SET_COLOR: {
        HsvcLedColorType color = (HsvcLedColorType)(intptr_t)msg->data;
        int ret = led_rgb_set_color(color);
        Response response = { .data = (void *)(intptr_t)ret, .len = 0 };
        SAMGR_SendResponse(msg, &response);
        break;
    }

    case HSVC_LED_RGB_MSG_GET_COLOR: {
        HsvcLedColorType color = led_rgb_get_color();
        Response response = { .data = (void *)(intptr_t)color, .len = 0 };
        SAMGR_SendResponse(msg, &response);
        break;
    }

    case HSVC_LED_RGB_MSG_SAVE_CONFIG: {
        int ret = save_color_config();
        Response response = { .data = (void *)(intptr_t)ret, .len = 0 };
        SAMGR_SendResponse(msg, &response);
        break;
    }

    case HSVC_LED_RGB_MSG_NEXT_COLOR: {
        HsvcLedColorType color = led_rgb_next_color();
        Response response = { .data = (void *)(intptr_t)color, .len = 0 };
        SAMGR_SendResponse(msg, &response);
        break;
    }

    case HSVC_LED_RGB_MSG_PREV_COLOR: {
        HsvcLedColorType color = led_rgb_prev_color();
        Response response = { .data = (void *)(intptr_t)color, .len = 0 };
        SAMGR_SendResponse(msg, &response);
        break;
    }

    case HSVC_LED_RGB_MSG_GET_COLOR_INFO: {
        HsvcLedColorType color = (HsvcLedColorType)(intptr_t)msg->data;
        const HsvcLedColorInfo *info = led_rgb_get_color_info(color);
        static HsvcLedColorInfo s_color_info_copy;

        if (info)
            memcpy(&s_color_info_copy, info, sizeof(s_color_info_copy));
        Response response = {
            .data = info ? (void *)&s_color_info_copy : NULL,
            .len = info ? sizeof(s_color_info_copy) : 0,
        };
        SAMGR_SendResponse(msg, &response);
        break;
    }

    case HSVC_LED_RGB_MSG_SET_RAW: {
        int ret = -EINVAL;
        if (msg->len >= (uint32_t)sizeof(HsvcLedRgbRawReq) && msg->data) {
            HsvcLedRgbRawReq *raw = (HsvcLedRgbRawReq *)msg->data;
            ret = apply_raw_rgb(raw->r ? 1u : 0u, raw->g ? 1u : 0u, raw->b ? 1u : 0u);
        } else if (msg->len == 0) {
            /* packed 全 0 时 data 为 NULL，表示 r=g=b=0 */
            uintptr_t packed = (uintptr_t)(intptr_t)msg->data;
            uint8_t rv = (packed & 1u) ? 1u : 0u;
            uint8_t gv = ((packed >> 8) & 1u) ? 1u : 0u;
            uint8_t bv = ((packed >> 16) & 1u) ? 1u : 0u;
            ret = apply_raw_rgb(rv, gv, bv);
        }
        Response response = { .data = (void *)(intptr_t)ret, .len = 0 };
        SAMGR_SendResponse(msg, &response);
        break;
    }

    case HSVC_LED_RGB_MSG_START_AUTO_CYCLE: {
        int ret = led_rgb_start_auto_cycle();
        Response response = { .data = (void *)(intptr_t)ret, .len = 0 };
        SAMGR_SendResponse(msg, &response);
        break;
    }

    default:
        hsvc_log(HSVC_LL_WARNING, "[LED_RGB] Unknown message: %d", msg->msgId);
        break;
    }

    return TRUE;
}

static TaskConfig GetTaskConfig(Service *service)
{
    (void)service;
    /* 独立任务：避免 LVGL 线程 SendRequestSync 与 SHARED_TASK 上 BT 回调互相阻塞 */
    TaskConfig config = { LEVEL_HIGH, PRI_NORMAL, 0x800, 20, SINGLE_TASK };
    return config;
}

static Service g_ledRgbService = { GetName, Initialize, MessageHandle, GetTaskConfig };

static void Init(void)
{
    SAMGR_GetInstance()->RegisterService(&g_ledRgbService);
    hsvc_log(HSVC_LL_INFO, "Register LED RGB Service");
}

SYSEX_SERVICE_INIT(Init);
