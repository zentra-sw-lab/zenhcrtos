#ifndef EEZ_LVGL_UI_SCREENS_H
#define EEZ_LVGL_UI_SCREENS_H

#include <lvgl/lvgl.h>

#ifdef __cplusplus
extern "C" {
#endif


#define FLOW_USER_DATA_ID(x) ((unsigned int)(x) & 0xffffUL)
#define FLOW_USER_DATA_EXTRA(x) ((unsigned int)(x) >> 16)

#define MAX_LANGUAGE_COUNT 0

#define MAX_TEXTS_COUNT 0

#define WIDGET_ID_IDD_MAIN 0
#define WIDGET_ID_IDD_WIRELESSCAST 1
#define WIDGET_ID_IDD_P2P 2
#define WIDGET_ID_IDD_UPGRADE 3
#define WIDGET_ID_IDD_TOP 4
#define WIDGET_ID_IDC_WIRELESSCAST_VIDEO_SLIDER 5
#define WIDGET_ID_OBJ0 6
#define WIDGET_ID_IDC_WIRELESSCAST 7
#define WIDGET_ID_IDC_WIRELESSCAST_MSG 8
#define WIDGET_ID_IDL_WIRELESSCAST_CONNECT_STATE 9
#define WIDGET_ID_IDC_WIRELESSCAST_IP 10
#define WIDGET_ID_IDL_WIRELESSCAST_AP_PWD 11
#define WIDGET_ID_IDL_WIRELESSCAST_AP_SSID 12
#define WIDGET_ID_IDC_WIRELESSCAST_LABEL_SSID 13
#define WIDGET_ID_IDL_WIRELESSCAST_SSID_LEVEL 14
#define WIDGET_ID_IDC_WIRELESSCAST_SSID 15
#define WIDGET_ID_IDC_WIRELESSCAST_DEMO 16
#define WIDGET_ID_IDC_WIRELESSCAST_VERSION 17
#define WIDGET_ID_IDC_CAST_QR 18
#define WIDGET_ID_IDC_WECHAT_QR 19
#define WIDGET_ID_IDC_GUIDE_QR 20
#define WIDGET_ID_IDC_WIRELESSCAST_VIDEO 21
#define WIDGET_ID_IDC_WIRELESSCAST_VIDEO_MEDIA_TYPE 22
#define WIDGET_ID_IDC_WIRELESSCAST_VIDEO_PLAY_BAR 23
#define WIDGET_ID_IDC_WIRELESSCAST_VIDEO_PLAY_NAME 24
#define WIDGET_ID_IDC_WIRELESSCAST_VIDEO_PLAYPAUSE 25
#define WIDGET_ID_IDC_WIRELESSCAST_CAST_VIDEO 26
#define WIDGET_ID_OBJ1 27
#define WIDGET_ID_OBJ2 28
#define WIDGET_ID_OBJ3 29
#define WIDGET_ID_OBJ4 30
#define WIDGET_ID_IDC_P2P_MSG 31
#define WIDGET_ID_IDC_WIRELESSCAST_DEMO_1 32
#define WIDGET_ID_IDC_WIRELESSCAST_VERSION_1 33
#define WIDGET_ID_OBJ5 34
#define WIDGET_ID_OBJ6 35
#define WIDGET_ID_OBJ7 36
#define WIDGET_ID_IDC_UPGRADE_INFO 37
#define WIDGET_ID_OBJ8 38
#define WIDGET_ID_IDC_TOP_CONTAINER_VOLUME 39
#define WIDGET_ID_IDC_TOP_SLIDER_VOLUME 40
#define WIDGET_ID_IDC_TOP_MUTE 41
#define WIDGET_ID_IDC_TOP_MSG 42
#define WIDGET_ID_IDC_TOP_ICON_MSG 43
#define WIDGET_ID_IDC_TOP_TEXT_MSG 44
#define WIDGET_ID_IDC_TOP_BUFFING 45
#define WIDGET_ID_IDC_TOP_BUFFING_STR 46
#define WIDGET_ID_OBJ9 47
#define WIDGET_ID_OBJ10 48
#define WIDGET_ID_OBJ11 49
#define WIDGET_ID_OBJ12 50
#define WIDGET_ID_OBJ13 51
#define WIDGET_ID_OBJ14 52
#define WIDGET_ID_OBJ15 53
#define WIDGET_ID_OBJ16 54
#define WIDGET_ID_OBJ17 55
#define WIDGET_ID_OBJ18 56
#define WIDGET_ID_OBJ19 57
#define WIDGET_ID_OBJ20 58
#define WIDGET_ID_OBJ21 59
#define WIDGET_ID_OBJ22 60
#define WIDGET_ID_OBJ23 61
#define WIDGET_ID_OBJ24 62
#define WIDGET_ID_OBJ25 63
#define WIDGET_ID_OBJ26 64
#define WIDGET_ID_OBJ27 65
#define WIDGET_ID_OBJ28 66
#define WIDGET_ID_OBJ29 67
#define WIDGET_ID_OBJ30 68
#define WIDGET_ID_OBJ31 69
#define WIDGET_ID_OBJ32 70
#define WIDGET_ID_OBJ33 71
#define WIDGET_ID_OBJ34 72
#define WIDGET_ID_OBJ35 73
#define WIDGET_ID_OBJ36 74
#define WIDGET_ID_OBJ37 75
#define WIDGET_ID_OBJ38 76
#define WIDGET_ID_OBJ39 77
#define WIDGET_ID_OBJ40 78
#define WIDGET_ID_OBJ41 79
#define WIDGET_ID_OBJ42 80

typedef struct _objects_t {
    lv_obj_t *idd_main;
    lv_obj_t *idd_wirelesscast;
    lv_obj_t *idd_p2p;
    lv_obj_t *idd_upgrade;
    lv_obj_t *idd_top;
    lv_obj_t *idc_wirelesscast_video_slider;
    lv_obj_t *obj0;
    lv_obj_t *idc_wirelesscast;
    lv_obj_t *idc_wirelesscast_msg;
    lv_obj_t *idl_wirelesscast_connect_state;
    lv_obj_t *idc_wirelesscast_ip;
    lv_obj_t *idl_wirelesscast_ap_pwd;
    lv_obj_t *idl_wirelesscast_ap_ssid;
    lv_obj_t *idc_wirelesscast_label_ssid;
    lv_obj_t *idl_wirelesscast_ssid_level;
    lv_obj_t *idc_wirelesscast_ssid;
    lv_obj_t *idc_wirelesscast_demo;
    lv_obj_t *idc_wirelesscast_version;
    lv_obj_t *idc_cast_qr;
    lv_obj_t *idc_wechat_qr;
    lv_obj_t *idc_guide_qr;
    lv_obj_t *idc_wirelesscast_video;
    lv_obj_t *idc_wirelesscast_video_media_type;
    lv_obj_t *idc_wirelesscast_video_play_bar;
    lv_obj_t *idc_wirelesscast_video_play_name;
    lv_obj_t *idc_wirelesscast_video_playpause;
    lv_obj_t *idc_wirelesscast_cast_video;
    lv_obj_t *obj1;
    lv_obj_t *obj2;
    lv_obj_t *obj3;
    lv_obj_t *obj4;
    lv_obj_t *idc_p2p_msg;
    lv_obj_t *idc_wirelesscast_demo_1;
    lv_obj_t *idc_wirelesscast_version_1;
    lv_obj_t *obj5;
    lv_obj_t *obj6;
    lv_obj_t *obj7;
    lv_obj_t *idc_upgrade_info;
    lv_obj_t *obj8;
    lv_obj_t *idc_top_container_volume;
    lv_obj_t *idc_top_slider_volume;
    lv_obj_t *idc_top_mute;
    lv_obj_t *idc_top_msg;
    lv_obj_t *idc_top_icon_msg;
    lv_obj_t *idc_top_text_msg;
    lv_obj_t *idc_top_buffing;
    lv_obj_t *idc_top_buffing_str;
    lv_obj_t *obj9;
    lv_obj_t *obj10;
    lv_obj_t *obj11;
    lv_obj_t *obj12;
    lv_obj_t *obj13;
    lv_obj_t *obj14;
    lv_obj_t *obj15;
    lv_obj_t *obj16;
    lv_obj_t *obj17;
    lv_obj_t *obj18;
    lv_obj_t *obj19;
    lv_obj_t *obj20;
    lv_obj_t *obj21;
    lv_obj_t *obj22;
    lv_obj_t *obj23;
    lv_obj_t *obj24;
    lv_obj_t *obj25;
    lv_obj_t *obj26;
    lv_obj_t *obj27;
    lv_obj_t *obj28;
    lv_obj_t *obj29;
    lv_obj_t *obj30;
    lv_obj_t *obj31;
    lv_obj_t *obj32;
    lv_obj_t *obj33;
    lv_obj_t *obj34;
    lv_obj_t *obj35;
    lv_obj_t *obj36;
    lv_obj_t *obj37;
    lv_obj_t *obj38;
    lv_obj_t *obj39;
    lv_obj_t *obj40;
    lv_obj_t *obj41;
    lv_obj_t *obj42;
} objects_t;

extern objects_t objects;
extern const char* object_names[];

#define CONFIG_ENABLE_SCREEN_ID_IDD_MAIN 1
#define CONFIG_ENABLE_SCREEN_ID_IDD_WIRELESSCAST 1
#define CONFIG_ENABLE_SCREEN_ID_IDD_P2P 1
#define CONFIG_ENABLE_SCREEN_ID_IDD_UPGRADE 1
#define CONFIG_ENABLE_SCREEN_ID_IDD_TOP 1

enum ScreensEnum {
    SCREEN_ID_IDD_MAIN = 1,
    SCREEN_ID_IDD_WIRELESSCAST = 2,
    SCREEN_ID_IDD_P2P = 3,
    SCREEN_ID_IDD_UPGRADE = 4,
    SCREEN_ID_IDD_TOP = 5,
};

void flow_of_event_handler_cb_change_focus(int32_t OBJ_ID, bool booleanValue);
void flow_of_event_handler_cb_change_hidden(int32_t OBJ_ID, bool booleanValue);

void create_screen_idd_main();
void tick_screen_idd_main();

void create_screen_idd_wirelesscast();
void tick_screen_idd_wirelesscast();

void create_screen_idd_p2p();
void tick_screen_idd_p2p();

void create_screen_idd_upgrade();
void tick_screen_idd_upgrade();

void create_screen_idd_top();
void tick_screen_idd_top();

typedef struct {
    lv_obj_t *(*create)(intptr_t);
    void (*remove)(intptr_t);
} DynContainerMethodTable;

const DynContainerMethodTable *get_dyn_container_method_table(uint32_t idx);

void create_screens();
void tick_screen(int screen_index);
extern lv_font_t *lv_vft_font_load_from_file(const char *vft_path);


#ifdef __cplusplus
}
#endif

#endif /*EEZ_LVGL_UI_SCREENS_H*/