#ifndef __HC_EVDEV_H__
#define __HC_EVDEV_H__

#include <stdint.h> //uint32_t
#include "lvgl/lvgl.h"
#include <hudi/hudi_list.h>

#ifdef __linux__
#include <linux/input.h>
#else
#include <hcuapi/input.h>
#endif

#ifdef __cplusplus
extern "C" {
#endif

#define HC_EVDEV_MAX 5

typedef void *hc_evdev_handle;

typedef int (*hc_evdev_event_cb)(hc_evdev_handle handle, struct input_event *event, void *arg, void *user_data);

typedef enum
{
    HC_EVDEV_TYPE_UNKOWN = 0,
    HC_EVDEV_TYPE_MOUSE,
    HC_EVDEV_TYPE_KEYBOARD,
    HC_EVDEV_TYPE_TOUCHPAD,
    HC_EVDEV_TYPE_MAX,
} hc_evdev_type_e;

typedef struct
{
    void *user_data;
    hc_evdev_event_cb callback;
} hc_evdev_event_t;

typedef struct
{
    int fd;
    char path[32];
    char reserve[128];
} hc_evdev_device_t;

typedef struct
{
    int root_x;
    int root_y;
    int button;
    int key_val;
    bool event_ready;
    void *dts_info;
    hc_evdev_type_e type;
    hudi_list_t *device_list;
    hudi_list_t *event_list;
} hc_evdev_instance_t;

typedef struct
{
    int w;
    int h;
    int h_invert;
    int v_invert;
} touchpad_info_t;

bool hc_evdev_touchpad_capacity_get(void);

void lv_evdev_read(lv_indev_drv_t *drv, lv_indev_data_t *data);

int hc_evdev_handle_init(hc_evdev_handle *handle, hc_evdev_type_e type);

int hc_evdev_handle_deinit(hc_evdev_handle handle);

int hc_evdev_event_cb_register(hc_evdev_handle handle, hc_evdev_event_cb func, void *user_data);

int hc_evdev_event_cb_unregister(hc_evdev_handle handle, hc_evdev_event_cb func);

int hc_evdev_device_add(hc_evdev_handle handle, const char * path);

int hc_evdev_device_remove(hc_evdev_handle handle, const char * path);

int hc_evdev_device_count_get(hc_evdev_handle handle);

int hc_evdev_handle_type_get(hc_evdev_handle handle, const char* path);

void hc_evdev_ui_set_disable(bool disable);
bool hc_evdev_ui_is_disable(void);
int hc_evdev_polling_start(hc_evdev_handle handle);
#ifdef __cplusplus
} /*extern "C"*/
#endif


#endif
