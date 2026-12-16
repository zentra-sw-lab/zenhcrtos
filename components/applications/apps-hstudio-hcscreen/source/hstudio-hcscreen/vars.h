#ifndef EEZ_LVGL_UI_VARS_H
#define EEZ_LVGL_UI_VARS_H

#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

// enum declarations



// Flow global variables

enum FlowGlobalVariables {
    FLOW_GLOBAL_VARIABLE_IDV_NETWORK_INFO = 0,
    FLOW_GLOBAL_VARIABLE_IDV_WIRELESSCAST_INFO = 1,
    FLOW_GLOBAL_VARIABLE_IDV_WIRELESSCAST_VIDEO_PLAYINFO = 2,
    FLOW_GLOBAL_VARIABLE_IDV_SETTING_DATA = 3,
    FLOW_GLOBAL_VARIABLE_IDV_SYSTEM_DATA = 4,
    FLOW_GLOBAL_VARIABLE_IDV_P2P_INFO = 5
};

// Native global variables

extern const char *get_var_ids(int languageID, int resourceID);
extern const char *get_var_idv_wirelesscast_msg_text();
extern void set_var_idv_wirelesscast_msg_text(const char *value);
extern const char *get_var_idv_demo_str();
extern void set_var_idv_demo_str(const char *value);
extern const char *get_var_idv_top_text_msg();
extern void set_var_idv_top_text_msg(const char *value);
extern const char *get_var_idv_top_buffing_str();
extern void set_var_idv_top_buffing_str(const char *value);
extern const char *get_var_idv_top_icon_msg();
extern void set_var_idv_top_icon_msg(const char *value);
extern const char *get_var_idv_p2p_msg_text();
extern void set_var_idv_p2p_msg_text(const char *value);
extern bool get_var_idv_wifi_is_ready();
extern void set_var_idv_wifi_is_ready(bool value);
extern int32_t get_var_idv_upgrade_progress();
extern void set_var_idv_upgrade_progress(int32_t value);
extern const char *get_var_idv_upgrade_text_msg();
extern void set_var_idv_upgrade_text_msg(const char *value);


#ifdef __cplusplus
}
#endif

#endif /*EEZ_LVGL_UI_VARS_H*/