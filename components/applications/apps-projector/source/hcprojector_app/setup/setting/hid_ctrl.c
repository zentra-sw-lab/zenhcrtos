#include "app_config.h"
#include "screen.h"
#include "setup.h"
#include <stdio.h>
#include <unistd.h>
#include <stdlib.h>
#include "lvgl/lvgl.h"
#include "factory_setting.h"
#include "mul_lang_text.h"
#include "com_api.h"
#include "osd_com.h"

#ifdef HID_SUPPORT
int hid_type_vec[] = {STR_HID_CTRL_TYPE_IR, LINE_BREAK_STR, STR_HID_CTRL_TYPE_TP, LINE_BREAK_STR, \
                      BLANK_SPACE_STR, BTNS_VEC_END};
static int hid_type_map[] = {HID_CTRL_TYPE_IR, HID_CTRL_TYPE_TP};

int cast_backctrl_vec[] = {STR_BLE, LINE_BREAK_STR, STR_UIBC, LINE_BREAK_STR, STR_ASPECT_AUTO, LINE_BREAK_STR \
                      BLANK_SPACE_STR, BTNS_VEC_END};
static int cast_backctrl_map[] = {CAST_BACKCTRL_METHOD_BLE, CAST_BACKCTRL_METHOD_UIBC,CAST_BACKCTRL_METHOD_AUTO};

extern void btnmatrix_event(lv_event_t* e, btn_matrix_func f);
extern lv_obj_t *new_widget_(lv_obj_t*, int title, int *,uint32_t index, int len, int w, int h);

int hid_type_translate_to_index(int type)
{
    int index = 0;
    
    switch(type)
    {
        case HID_CTRL_TYPE_IR:
            index = 0;
            break;
        case HID_CTRL_TYPE_TP:
            index = 1;
            break;
        default:
            index = 0;
            break;
    }

    return index;
}

int cast_backctrl_method_translate_to_index(int type)
{
    int index = 0;
    
    switch(type)
    {
        case CAST_BACKCTRL_METHOD_BLE:
            index = 0;
            break;
        case CAST_BACKCTRL_METHOD_UIBC:
            index = 1;
            break;
        case CAST_BACKCTRL_METHOD_AUTO:
            index = 2;
            break;
        default:
            index = 0;
            break;
    }

    return index;
}

static int hid_type_set(int index)
{
    projector_set_some_sys_param(P_CAST_HID_CTRL_TYPE, hid_type_map[index]);
    return 0;
}

static int cast_backctrl_method_set(int index)
{
    projector_set_some_sys_param(P_CAST_BACKCTRL_METHOD, cast_backctrl_map[index]);
    return 0;
}

static void hid_type_btnsmatrix_event(lv_event_t *e)
{
    btnmatrix_event(e, hid_type_set);
}

static void cast_backctrl_method_btnsmatrix_event(lv_event_t *e)
{
    btnmatrix_event(e, cast_backctrl_method_set);
}

void hid_type_setup_widget(lv_obj_t *btn)
{
    lv_obj_t * obj = new_widget_(btn, STR_HID_CTRL_TYPE, hid_type_vec, \
        hid_type_translate_to_index(projector_get_some_sys_param(P_CAST_HID_CTRL_TYPE)), \
        HC_ARRAY_SIZE(hid_type_vec),0,0);
    lv_obj_add_event_cb(lv_obj_get_child(obj, 1), hid_type_btnsmatrix_event, LV_EVENT_ALL, btn);
}

void cast_backctrl_method_setup_widget(lv_obj_t *btn)
{
    lv_obj_t * obj = new_widget_(btn, STR_CAST_BACKCTRL_METHOD, cast_backctrl_vec, \
        cast_backctrl_method_translate_to_index(projector_get_some_sys_param(P_CAST_BACKCTRL_METHOD)), \
        HC_ARRAY_SIZE(cast_backctrl_vec),0,0);
    lv_obj_add_event_cb(lv_obj_get_child(obj, 1), cast_backctrl_method_btnsmatrix_event, LV_EVENT_ALL, btn);
}


#endif
