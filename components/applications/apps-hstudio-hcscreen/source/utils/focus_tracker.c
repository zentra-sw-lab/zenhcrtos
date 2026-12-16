#include "focus_tracker.h"

extern const char* object_names[];
extern int32_t action_get_objid(lv_obj_t* obj);

static focus_monitor_t focus_monitor;

static void update_focus_info_timer() {
    lv_obj_t* focus_label = focus_monitor.focus_label;
    if (focus_label == NULL) {
        focus_label = lv_label_create(lv_layer_sys());
        lv_obj_set_style_bg_opa(focus_label, LV_OPA_50, 0);
        lv_obj_set_style_bg_color(focus_label, lv_color_black(), 0);
        lv_obj_set_style_text_color(focus_label, lv_color_white(), 0);
        lv_obj_set_style_pad_top(focus_label, 3, 0);
        lv_obj_set_style_pad_bottom(focus_label, 3, 0);
        lv_obj_set_style_pad_left(focus_label, 3, 0);
        lv_obj_set_style_pad_right(focus_label, 3, 0);
        lv_label_set_text(focus_label, "?");
        lv_obj_align(focus_label, LV_ALIGN_BOTTOM_MID, 0, 0);
        focus_monitor.focus_label = focus_label;
    }
    if (lv_tick_elaps(focus_monitor.last_time) > 300) {
        lv_indev_t* indev = focus_monitor.indev;
        if (indev != NULL && indev->driver->type == LV_INDEV_TYPE_KEYPAD) {
            focus_monitor.last_time = lv_tick_get();
            lv_group_t* current_group = indev->group;
            lv_obj_t* current_focus = lv_group_get_focused(current_group);
            int32_t id1 = action_get_objid(current_focus);
            int32_t id2 = action_get_objid(lv_group_get_focused(lv_group_get_default()));
            const char* current_focus_name = id1 ==-1 ? "?" : object_names[id1];
            const char* default_group_focus_name = id2 == -1 ? "?": object_names[id2];
            lv_label_set_text_fmt(focus_label,
                                "Current group focus obj: %s\nDefault group foucs obj: %s",
                                current_focus_name, default_group_focus_name);
        }
    }
}

void focus_monitor_init(lv_indev_t* indev) {
    LV_ASSERT_NULL(&focus_monitor);
    focus_monitor.last_time = 0;

#if LV_USE_LABEL
    focus_monitor.focus_label = NULL;
#endif
    focus_monitor.indev = indev;
    lv_timer_create(update_focus_info_timer, 50, lv_disp_get_default());
}