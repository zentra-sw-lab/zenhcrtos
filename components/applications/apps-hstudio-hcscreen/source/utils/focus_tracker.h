#include <lvgl/lvgl.h>

typedef struct {
    uint32_t last_time;
    lv_indev_t* indev;
#if LV_USE_LABEL
    lv_obj_t* focus_label;
#endif
}focus_monitor_t;

void focus_monitor_init(lv_indev_t* indev);