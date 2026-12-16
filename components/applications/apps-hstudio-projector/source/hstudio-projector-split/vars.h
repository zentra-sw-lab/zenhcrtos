#ifndef EEZ_LVGL_UI_VARS_H
#define EEZ_LVGL_UI_VARS_H

#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

// enum declarations

typedef enum {
    idv_enum_wirelesscast_msg_id_hidden = 0,
    idv_enum_wirelesscast_msg_id_youtube_connect = 1,
    idv_enum_wirelesscast_msg_id_phone_connect = 2,
    idv_enum_wirelesscast_msg_id_wifi_scanning = 3,
    idv_enum_wirelesscast_msg_id_mira_connecting = 4,
    idv_enum_wirelesscast_msg_id_mira_obtaining_ip = 5,
    idv_enum_wirelesscast_msg_id_air_play_music = 6,
    idv_enum_wirelesscast_msg_id_wifi_connecting = 7
} idv_enum_wirelesscast_msg_id;

typedef enum {
    idv_enum_p2p_msg_id_hidden = 0,
    idv_enum_p2p_msg_id_air_play_music = 1,
    idv_enum_p2p_msg_id_mira_connecting = 2,
    idv_enum_p2p_msg_id_mira_obtaining_ip = 3
} idv_enum_p2p_msg_id;

// Flow global variables

enum FlowGlobalVariables {
    FLOW_GLOBAL_VARIABLE_IDV_FILELIST_ITEM_ARRAY = 0,
    FLOW_GLOBAL_VARIABLE_IDV_PLAYINFO = 1,
    FLOW_GLOBAL_VARIABLE_IDV_EQ_FREQUENCYS_ARRAY = 2,
    FLOW_GLOBAL_VARIABLE_IDV_SETTING_DATA = 3,
    FLOW_GLOBAL_VARIABLE_IDV_FILE_SYSTEM_PAGE_TYPE = 4,
    FLOW_GLOBAL_VARIABLE_IDV_MUSICINFO = 5,
    FLOW_GLOBAL_VARIABLE_IDV_IPTV_MEDIA_INFO_ARRAY = 6,
    FLOW_GLOBAL_VARIABLE_IDV_IPTV_PLAYINFO = 7,
    FLOW_GLOBAL_VARIABLE_IDV_IPTV_CATELIST = 8,
    FLOW_GLOBAL_VARIABLE_IDV_IPTV_MENU_SELECT = 9,
    FLOW_GLOBAL_VARIABLE_IDV_WIRELESSCAST_VIDEO_PLAYINFO = 10,
    FLOW_GLOBAL_VARIABLE_IDV_EBOOK_INFO = 11,
    FLOW_GLOBAL_VARIABLE_IDV_PHOTO_PLAYINFO = 12,
    FLOW_GLOBAL_VARIABLE_IDV_TIME_AUTO_SLEEP_UNIT = 13,
    FLOW_GLOBAL_VARIABLE_IDV_TIME_MENU_SHOW_UNIT = 14,
    FLOW_GLOBAL_VARIABLE_IDV_WIFI_ITEM_SELECTED = 15,
    FLOW_GLOBAL_VARIABLE_IDV_SPECTRUM_VALUE = 16,
    FLOW_GLOBAL_VARIABLE_IDV_SETTING_BLUETOOTH_INFO = 17,
    FLOW_GLOBAL_VARIABLE_IDV_BT_DEVICE_ITEM_ARRAY = 18,
    FLOW_GLOBAL_VARIABLE_IDV_NETWORK_INFO = 19,
    FLOW_GLOBAL_VARIABLE_IDV_WIRELESSCAST_INFO = 20,
    FLOW_GLOBAL_VARIABLE_IDV_P2P_INFO = 21,
    FLOW_GLOBAL_VARIABLE_IDV_WIREDCAST_INFO = 22,
    FLOW_GLOBAL_VARIABLE_IDV_FACTORY_SETTING_DATA = 23,
    FLOW_GLOBAL_VARIABLE_IDV_KEYSTONE_INFO_DATA = 24
};

// Native global variables

extern const char *get_var_ids(int languageID, int resourceID);
extern int32_t get_var_idv_usb_available();
extern void set_var_idv_usb_available(int32_t value);
extern int32_t get_var_idv_sd_available();
extern void set_var_idv_sd_available(int32_t value);
extern int32_t get_var_idv_usb_plug_inout();
extern void set_var_idv_usb_plug_inout(int32_t value);
extern int32_t get_var_idv_sd_plug_inout();
extern void set_var_idv_sd_plug_inout(int32_t value);
extern int32_t get_var_idv_slider_value();
extern void set_var_idv_slider_value(int32_t value);
extern const char *get_var_idv_iptv_page_info();
extern void set_var_idv_iptv_page_info(const char *value);
extern const char *get_var_idv_wiredcast_apk_package();
extern void set_var_idv_wiredcast_apk_package(const char *value);
extern const char *get_var_idv_text_subtt();
extern void set_var_idv_text_subtt(const char *value);
extern int32_t get_var_idv_video_msg();
extern void set_var_idv_video_msg(int32_t value);
extern int32_t get_var_idv_img_subtt();
extern void set_var_idv_img_subtt(int32_t value);
extern bool get_var_idv_my_device_opt_dis();
extern void set_var_idv_my_device_opt_dis(bool value);
extern int32_t get_var_idv_my_device_sel_idx();
extern void set_var_idv_my_device_sel_idx(int32_t value);
extern const char *get_var_idv_top_icon_msg();
extern void set_var_idv_top_icon_msg(const char *value);
extern const char *get_var_idv_top_text_msg();
extern void set_var_idv_top_text_msg(const char *value);
extern int32_t get_var_idv_language_id();
extern void set_var_idv_language_id(int32_t value);
extern const char *get_var_idv_top_buffing_str();
extern void set_var_idv_top_buffing_str(const char *value);
extern const char *get_var_idv_p2p_msg_text();
extern void set_var_idv_p2p_msg_text(const char *value);
extern const char *get_var_idv_wirelesscast_msg_text();
extern void set_var_idv_wirelesscast_msg_text(const char *value);
extern bool get_var_idv_bluetooth_animate();
extern void set_var_idv_bluetooth_animate(bool value);
extern const char *get_var_idv_top_pop_msg_choice();
extern void set_var_idv_top_pop_msg_choice(const char *value);
extern int32_t get_var_idv_upgrade_progress();
extern void set_var_idv_upgrade_progress(int32_t value);
extern const char *get_var_idv_upgrade_text_msg();
extern void set_var_idv_upgrade_text_msg(const char *value);
extern const char *get_var_idv_top_demo_str();
extern void set_var_idv_top_demo_str(const char *value);
extern const char *get_var_idv_wirelesscast_hclink_apk_url();
extern void set_var_idv_wirelesscast_hclink_apk_url(const char *value);


#ifdef __cplusplus
}
#endif

#endif /*EEZ_LVGL_UI_VARS_H*/