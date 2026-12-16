#ifndef EEZ_LVGL_UI_STYLES_H
#define EEZ_LVGL_UI_STYLES_H

#include <lvgl/lvgl.h>

#ifdef __cplusplus
extern "C" {
#endif

// Style: eq_mode_slider
lv_style_t *get_style_eq_mode_slider_MAIN_DEFAULT();
lv_style_t *get_style_eq_mode_slider_MAIN_FOCUSED();
lv_style_t *get_style_eq_mode_slider_MAIN_FOCUS_KEY();
lv_style_t *get_style_eq_mode_slider_INDICATOR_DEFAULT();
lv_style_t *get_style_eq_mode_slider_KNOB_DEFAULT();
void add_style_eq_mode_slider(lv_obj_t *obj);
void remove_style_eq_mode_slider(lv_obj_t *obj);

// Style: network_list_btn
lv_style_t *get_style_network_list_btn_MAIN_DEFAULT();
lv_style_t *get_style_network_list_btn_MAIN_FOCUSED();
lv_style_t *get_style_network_list_btn_MAIN_FOCUS_KEY();
void add_style_network_list_btn(lv_obj_t *obj);
void remove_style_network_list_btn(lv_obj_t *obj);

// Style: setting_icon_label
lv_style_t *get_style_setting_icon_label_MAIN_DEFAULT();
void add_style_setting_icon_label(lv_obj_t *obj);
void remove_style_setting_icon_label(lv_obj_t *obj);

// Style: player_toolbar_text
lv_style_t *get_style_player_toolbar_text_MAIN_DEFAULT();
void add_style_player_toolbar_text(lv_obj_t *obj);
void remove_style_player_toolbar_text(lv_obj_t *obj);

// Style: source_channel_btn
lv_style_t *get_style_source_channel_btn_MAIN_DEFAULT();
lv_style_t *get_style_source_channel_btn_MAIN_FOCUS_KEY();
lv_style_t *get_style_source_channel_btn_MAIN_FOCUSED();
void add_style_source_channel_btn(lv_obj_t *obj);
void remove_style_source_channel_btn(lv_obj_t *obj);

// Style: multimedia_playbar_btn
lv_style_t *get_style_multimedia_playbar_btn_MAIN_FOCUSED();
lv_style_t *get_style_multimedia_playbar_btn_MAIN_DEFAULT();
lv_style_t *get_style_multimedia_playbar_btn_MAIN_DISABLED();
void add_style_multimedia_playbar_btn(lv_obj_t *obj);
void remove_style_multimedia_playbar_btn(lv_obj_t *obj);

// Style: setting_tabview_btn
lv_style_t *get_style_setting_tabview_btn_MAIN_DEFAULT();
void add_style_setting_tabview_btn(lv_obj_t *obj);
void remove_style_setting_tabview_btn(lv_obj_t *obj);

// Style: filelist_filename_label
lv_style_t *get_style_filelist_filename_label_MAIN_DEFAULT();
void add_style_filelist_filename_label(lv_obj_t *obj);
void remove_style_filelist_filename_label(lv_obj_t *obj);

// Style: iptv_list_btn
lv_style_t *get_style_iptv_list_btn_MAIN_DEFAULT();
lv_style_t *get_style_iptv_list_btn_MAIN_FOCUS_KEY();
lv_style_t *get_style_iptv_list_btn_MAIN_FOCUSED();
lv_style_t *get_style_iptv_list_btn_MAIN_CHECKED();
void add_style_iptv_list_btn(lv_obj_t *obj);
void remove_style_iptv_list_btn(lv_obj_t *obj);

// Style: ebook_playbar_btn
lv_style_t *get_style_ebook_playbar_btn_MAIN_FOCUSED();
lv_style_t *get_style_ebook_playbar_btn_MAIN_DEFAULT();
lv_style_t *get_style_ebook_playbar_btn_MAIN_DISABLED();
void add_style_ebook_playbar_btn(lv_obj_t *obj);
void remove_style_ebook_playbar_btn(lv_obj_t *obj);



#ifdef __cplusplus
}
#endif

#endif /*EEZ_LVGL_UI_STYLES_H*/