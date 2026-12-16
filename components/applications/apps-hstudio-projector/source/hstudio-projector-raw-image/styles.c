#include "styles.h"
#include "images.h"
#include "fonts.h"

#include "screens.h"

//
// Style: eq_mode_slider
//

void init_style_eq_mode_slider_MAIN_DEFAULT(lv_style_t *style) {
    lv_style_set_bg_color(style, lv_color_hex(0xff6780ea));
    lv_style_set_bg_opa(style, 255);
    lv_style_set_align(style, LV_ALIGN_TOP_MID);
};

lv_style_t *get_style_eq_mode_slider_MAIN_DEFAULT() {
    static lv_style_t *style;
    if (!style) {
        style = lv_mem_alloc(sizeof(lv_style_t));
        lv_style_init(style);
        init_style_eq_mode_slider_MAIN_DEFAULT(style);
    }
    return style;
};

void init_style_eq_mode_slider_MAIN_FOCUSED(lv_style_t *style) {
    lv_style_set_outline_width(style, 2);
    lv_style_set_outline_color(style, lv_color_hex(0xffffffff));
    lv_style_set_outline_pad(style, 2);
};

lv_style_t *get_style_eq_mode_slider_MAIN_FOCUSED() {
    static lv_style_t *style;
    if (!style) {
        style = lv_mem_alloc(sizeof(lv_style_t));
        lv_style_init(style);
        init_style_eq_mode_slider_MAIN_FOCUSED(style);
    }
    return style;
};

void init_style_eq_mode_slider_MAIN_FOCUS_KEY(lv_style_t *style) {
    lv_style_set_outline_width(style, 2);
    lv_style_set_outline_color(style, lv_color_hex(0xffffffff));
    lv_style_set_outline_pad(style, 2);
    lv_style_set_outline_opa(style, 255);
};

lv_style_t *get_style_eq_mode_slider_MAIN_FOCUS_KEY() {
    static lv_style_t *style;
    if (!style) {
        style = lv_mem_alloc(sizeof(lv_style_t));
        lv_style_init(style);
        init_style_eq_mode_slider_MAIN_FOCUS_KEY(style);
    }
    return style;
};

void init_style_eq_mode_slider_INDICATOR_DEFAULT(lv_style_t *style) {
    lv_style_set_bg_color(style, lv_color_hex(0xff16f2de));
    lv_style_set_bg_grad_dir(style, LV_GRAD_DIR_VER);
    lv_style_set_bg_grad_color(style, lv_color_hex(0xff2196f3));
};

lv_style_t *get_style_eq_mode_slider_INDICATOR_DEFAULT() {
    static lv_style_t *style;
    if (!style) {
        style = lv_mem_alloc(sizeof(lv_style_t));
        lv_style_init(style);
        init_style_eq_mode_slider_INDICATOR_DEFAULT(style);
    }
    return style;
};

void init_style_eq_mode_slider_KNOB_DEFAULT(lv_style_t *style) {
    lv_style_set_bg_opa(style, 0);
};

lv_style_t *get_style_eq_mode_slider_KNOB_DEFAULT() {
    static lv_style_t *style;
    if (!style) {
        style = lv_mem_alloc(sizeof(lv_style_t));
        lv_style_init(style);
        init_style_eq_mode_slider_KNOB_DEFAULT(style);
    }
    return style;
};

void add_style_eq_mode_slider(lv_obj_t *obj) {
    lv_obj_add_style(obj, get_style_eq_mode_slider_MAIN_DEFAULT(), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_add_style(obj, get_style_eq_mode_slider_MAIN_FOCUSED(), LV_PART_MAIN | LV_STATE_FOCUSED);
    lv_obj_add_style(obj, get_style_eq_mode_slider_MAIN_FOCUS_KEY(), LV_PART_MAIN | LV_STATE_FOCUS_KEY);
    lv_obj_add_style(obj, get_style_eq_mode_slider_INDICATOR_DEFAULT(), LV_PART_INDICATOR | LV_STATE_DEFAULT);
    lv_obj_add_style(obj, get_style_eq_mode_slider_KNOB_DEFAULT(), LV_PART_KNOB | LV_STATE_DEFAULT);
};

void remove_style_eq_mode_slider(lv_obj_t *obj) {
    lv_obj_remove_style(obj, get_style_eq_mode_slider_MAIN_DEFAULT(), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_remove_style(obj, get_style_eq_mode_slider_MAIN_FOCUSED(), LV_PART_MAIN | LV_STATE_FOCUSED);
    lv_obj_remove_style(obj, get_style_eq_mode_slider_MAIN_FOCUS_KEY(), LV_PART_MAIN | LV_STATE_FOCUS_KEY);
    lv_obj_remove_style(obj, get_style_eq_mode_slider_INDICATOR_DEFAULT(), LV_PART_INDICATOR | LV_STATE_DEFAULT);
    lv_obj_remove_style(obj, get_style_eq_mode_slider_KNOB_DEFAULT(), LV_PART_KNOB | LV_STATE_DEFAULT);
};

//
// Style: network_list_btn
//

void init_style_network_list_btn_MAIN_DEFAULT(lv_style_t *style) {
    lv_style_set_bg_opa(style, 0);
    lv_style_set_radius(style, 8);
    lv_style_set_shadow_width(style, 0);
    lv_style_set_shadow_ofs_y(style, 0);
    lv_style_set_text_font(style, &ui_font_idf_fonts_24);
};

lv_style_t *get_style_network_list_btn_MAIN_DEFAULT() {
    static lv_style_t *style;
    if (!style) {
        style = lv_mem_alloc(sizeof(lv_style_t));
        lv_style_init(style);
        init_style_network_list_btn_MAIN_DEFAULT(style);
    }
    return style;
};

void init_style_network_list_btn_MAIN_FOCUSED(lv_style_t *style) {
    lv_style_set_border_color(style, lv_color_hex(0xff4a80d2));
    lv_style_set_border_opa(style, 255);
    lv_style_set_border_width(style, 3);
};

lv_style_t *get_style_network_list_btn_MAIN_FOCUSED() {
    static lv_style_t *style;
    if (!style) {
        style = lv_mem_alloc(sizeof(lv_style_t));
        lv_style_init(style);
        init_style_network_list_btn_MAIN_FOCUSED(style);
    }
    return style;
};

void init_style_network_list_btn_MAIN_FOCUS_KEY(lv_style_t *style) {
    lv_style_set_outline_width(style, 0);
};

lv_style_t *get_style_network_list_btn_MAIN_FOCUS_KEY() {
    static lv_style_t *style;
    if (!style) {
        style = lv_mem_alloc(sizeof(lv_style_t));
        lv_style_init(style);
        init_style_network_list_btn_MAIN_FOCUS_KEY(style);
    }
    return style;
};

void add_style_network_list_btn(lv_obj_t *obj) {
    lv_obj_add_style(obj, get_style_network_list_btn_MAIN_DEFAULT(), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_add_style(obj, get_style_network_list_btn_MAIN_FOCUSED(), LV_PART_MAIN | LV_STATE_FOCUSED);
    lv_obj_add_style(obj, get_style_network_list_btn_MAIN_FOCUS_KEY(), LV_PART_MAIN | LV_STATE_FOCUS_KEY);
};

void remove_style_network_list_btn(lv_obj_t *obj) {
    lv_obj_remove_style(obj, get_style_network_list_btn_MAIN_DEFAULT(), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_remove_style(obj, get_style_network_list_btn_MAIN_FOCUSED(), LV_PART_MAIN | LV_STATE_FOCUSED);
    lv_obj_remove_style(obj, get_style_network_list_btn_MAIN_FOCUS_KEY(), LV_PART_MAIN | LV_STATE_FOCUS_KEY);
};

//
// Style: setting_icon_label
//

void init_style_setting_icon_label_MAIN_DEFAULT(lv_style_t *style) {
    lv_style_set_text_font(style, &ui_font_idf_icons_20);
};

lv_style_t *get_style_setting_icon_label_MAIN_DEFAULT() {
    static lv_style_t *style;
    if (!style) {
        style = lv_mem_alloc(sizeof(lv_style_t));
        lv_style_init(style);
        init_style_setting_icon_label_MAIN_DEFAULT(style);
    }
    return style;
};

void add_style_setting_icon_label(lv_obj_t *obj) {
    lv_obj_add_style(obj, get_style_setting_icon_label_MAIN_DEFAULT(), LV_PART_MAIN | LV_STATE_DEFAULT);
};

void remove_style_setting_icon_label(lv_obj_t *obj) {
    lv_obj_remove_style(obj, get_style_setting_icon_label_MAIN_DEFAULT(), LV_PART_MAIN | LV_STATE_DEFAULT);
};

//
// Style: player_toolbar_text
//

void init_style_player_toolbar_text_MAIN_DEFAULT(lv_style_t *style) {
    lv_style_set_text_font(style, &ui_font_idf_fonts_24);
    lv_style_set_align(style, LV_ALIGN_BOTTOM_MID);
};

lv_style_t *get_style_player_toolbar_text_MAIN_DEFAULT() {
    static lv_style_t *style;
    if (!style) {
        style = lv_mem_alloc(sizeof(lv_style_t));
        lv_style_init(style);
        init_style_player_toolbar_text_MAIN_DEFAULT(style);
    }
    return style;
};

void add_style_player_toolbar_text(lv_obj_t *obj) {
    lv_obj_add_style(obj, get_style_player_toolbar_text_MAIN_DEFAULT(), LV_PART_MAIN | LV_STATE_DEFAULT);
};

void remove_style_player_toolbar_text(lv_obj_t *obj) {
    lv_obj_remove_style(obj, get_style_player_toolbar_text_MAIN_DEFAULT(), LV_PART_MAIN | LV_STATE_DEFAULT);
};

//
// Style: source_channel_btn
//

void init_style_source_channel_btn_MAIN_DEFAULT(lv_style_t *style) {
    lv_style_set_bg_color(style, lv_color_hex(0xff707070));
    lv_style_set_radius(style, 0);
    lv_style_set_text_color(style, lv_color_hex(0xff000000));
    lv_style_set_text_font(style, &ui_font_idf_fonts_24);
    lv_style_set_shadow_width(style, 0);
    lv_style_set_border_color(style, lv_color_hex(0xff778bad));
    lv_style_set_border_side(style, LV_BORDER_SIDE_BOTTOM);
    lv_style_set_border_width(style, 1);
};

lv_style_t *get_style_source_channel_btn_MAIN_DEFAULT() {
    static lv_style_t *style;
    if (!style) {
        style = lv_mem_alloc(sizeof(lv_style_t));
        lv_style_init(style);
        init_style_source_channel_btn_MAIN_DEFAULT(style);
    }
    return style;
};

void init_style_source_channel_btn_MAIN_FOCUS_KEY(lv_style_t *style) {
    lv_style_set_bg_color(style, lv_color_hex(0xff2196f3));
    lv_style_set_shadow_width(style, 0);
    lv_style_set_shadow_ofs_y(style, 0);
    lv_style_set_pad_top(style, 0);
    lv_style_set_pad_bottom(style, 0);
    lv_style_set_pad_left(style, 0);
    lv_style_set_pad_right(style, 0);
    lv_style_set_pad_row(style, 0);
    lv_style_set_pad_column(style, 0);
    lv_style_set_text_color(style, lv_color_hex(0xffffffff));
    lv_style_set_outline_pad(style, 0);
    lv_style_set_outline_width(style, 0);
};

lv_style_t *get_style_source_channel_btn_MAIN_FOCUS_KEY() {
    static lv_style_t *style;
    if (!style) {
        style = lv_mem_alloc(sizeof(lv_style_t));
        lv_style_init(style);
        init_style_source_channel_btn_MAIN_FOCUS_KEY(style);
    }
    return style;
};

void init_style_source_channel_btn_MAIN_FOCUSED(lv_style_t *style) {
    lv_style_set_pad_top(style, 0);
    lv_style_set_pad_bottom(style, 0);
    lv_style_set_pad_left(style, 0);
    lv_style_set_pad_right(style, 0);
    lv_style_set_pad_row(style, 0);
    lv_style_set_pad_column(style, 0);
    lv_style_set_bg_color(style, lv_color_hex(0xff2196f3));
    lv_style_set_shadow_ofs_y(style, 0);
    lv_style_set_text_color(style, lv_color_hex(0xffffffff));
};

lv_style_t *get_style_source_channel_btn_MAIN_FOCUSED() {
    static lv_style_t *style;
    if (!style) {
        style = lv_mem_alloc(sizeof(lv_style_t));
        lv_style_init(style);
        init_style_source_channel_btn_MAIN_FOCUSED(style);
    }
    return style;
};

void add_style_source_channel_btn(lv_obj_t *obj) {
    lv_obj_add_style(obj, get_style_source_channel_btn_MAIN_DEFAULT(), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_add_style(obj, get_style_source_channel_btn_MAIN_FOCUS_KEY(), LV_PART_MAIN | LV_STATE_FOCUS_KEY);
    lv_obj_add_style(obj, get_style_source_channel_btn_MAIN_FOCUSED(), LV_PART_MAIN | LV_STATE_FOCUSED);
};

void remove_style_source_channel_btn(lv_obj_t *obj) {
    lv_obj_remove_style(obj, get_style_source_channel_btn_MAIN_DEFAULT(), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_remove_style(obj, get_style_source_channel_btn_MAIN_FOCUS_KEY(), LV_PART_MAIN | LV_STATE_FOCUS_KEY);
    lv_obj_remove_style(obj, get_style_source_channel_btn_MAIN_FOCUSED(), LV_PART_MAIN | LV_STATE_FOCUSED);
};

//
// Style: multimedia_playbar_btn
//

void init_style_multimedia_playbar_btn_MAIN_FOCUSED(lv_style_t *style) {
    lv_style_set_border_color(style, lv_color_hex(0xff00bfff));
    lv_style_set_border_width(style, 4);
    lv_style_set_border_opa(style, 168);
};

lv_style_t *get_style_multimedia_playbar_btn_MAIN_FOCUSED() {
    static lv_style_t *style;
    if (!style) {
        style = lv_mem_alloc(sizeof(lv_style_t));
        lv_style_init(style);
        init_style_multimedia_playbar_btn_MAIN_FOCUSED(style);
    }
    return style;
};

void init_style_multimedia_playbar_btn_MAIN_DEFAULT(lv_style_t *style) {
    lv_style_set_bg_opa(style, 0);
    lv_style_set_border_color(style, lv_color_hex(0xffe1e2e3));
    lv_style_set_border_width(style, 4);
    lv_style_set_border_opa(style, 168);
};

lv_style_t *get_style_multimedia_playbar_btn_MAIN_DEFAULT() {
    static lv_style_t *style;
    if (!style) {
        style = lv_mem_alloc(sizeof(lv_style_t));
        lv_style_init(style);
        init_style_multimedia_playbar_btn_MAIN_DEFAULT(style);
    }
    return style;
};

void init_style_multimedia_playbar_btn_MAIN_DISABLED(lv_style_t *style) {
    lv_style_set_text_color(style, lv_color_hex(0xff000000));
};

lv_style_t *get_style_multimedia_playbar_btn_MAIN_DISABLED() {
    static lv_style_t *style;
    if (!style) {
        style = lv_mem_alloc(sizeof(lv_style_t));
        lv_style_init(style);
        init_style_multimedia_playbar_btn_MAIN_DISABLED(style);
    }
    return style;
};

void add_style_multimedia_playbar_btn(lv_obj_t *obj) {
    lv_obj_add_style(obj, get_style_multimedia_playbar_btn_MAIN_FOCUSED(), LV_PART_MAIN | LV_STATE_FOCUSED);
    lv_obj_add_style(obj, get_style_multimedia_playbar_btn_MAIN_DEFAULT(), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_add_style(obj, get_style_multimedia_playbar_btn_MAIN_DISABLED(), LV_PART_MAIN | LV_STATE_DISABLED);
};

void remove_style_multimedia_playbar_btn(lv_obj_t *obj) {
    lv_obj_remove_style(obj, get_style_multimedia_playbar_btn_MAIN_FOCUSED(), LV_PART_MAIN | LV_STATE_FOCUSED);
    lv_obj_remove_style(obj, get_style_multimedia_playbar_btn_MAIN_DEFAULT(), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_remove_style(obj, get_style_multimedia_playbar_btn_MAIN_DISABLED(), LV_PART_MAIN | LV_STATE_DISABLED);
};

//
// Style: setting_tabview_btn
//

void init_style_setting_tabview_btn_MAIN_DEFAULT(lv_style_t *style) {
    lv_style_set_radius(style, 0);
    lv_style_set_bg_opa(style, 0);
    lv_style_set_shadow_width(style, 0);
    lv_style_set_text_color(style, lv_color_hex(0xff000000));
};

lv_style_t *get_style_setting_tabview_btn_MAIN_DEFAULT() {
    static lv_style_t *style;
    if (!style) {
        style = lv_mem_alloc(sizeof(lv_style_t));
        lv_style_init(style);
        init_style_setting_tabview_btn_MAIN_DEFAULT(style);
    }
    return style;
};

void add_style_setting_tabview_btn(lv_obj_t *obj) {
    lv_obj_add_style(obj, get_style_setting_tabview_btn_MAIN_DEFAULT(), LV_PART_MAIN | LV_STATE_DEFAULT);
};

void remove_style_setting_tabview_btn(lv_obj_t *obj) {
    lv_obj_remove_style(obj, get_style_setting_tabview_btn_MAIN_DEFAULT(), LV_PART_MAIN | LV_STATE_DEFAULT);
};

//
// Style: filelist_filename_label
//

void init_style_filelist_filename_label_MAIN_DEFAULT(lv_style_t *style) {
    lv_style_set_text_font(style, &ui_font_idf_fonts_ebook_24);
    lv_style_set_text_color(style, lv_color_hex(0xffffffff));
    lv_style_set_text_align(style, LV_TEXT_ALIGN_CENTER);
    lv_style_set_text_line_space(style, 6);
};

lv_style_t *get_style_filelist_filename_label_MAIN_DEFAULT() {
    static lv_style_t *style;
    if (!style) {
        style = lv_mem_alloc(sizeof(lv_style_t));
        lv_style_init(style);
        init_style_filelist_filename_label_MAIN_DEFAULT(style);
    }
    return style;
};

void add_style_filelist_filename_label(lv_obj_t *obj) {
    lv_obj_add_style(obj, get_style_filelist_filename_label_MAIN_DEFAULT(), LV_PART_MAIN | LV_STATE_DEFAULT);
};

void remove_style_filelist_filename_label(lv_obj_t *obj) {
    lv_obj_remove_style(obj, get_style_filelist_filename_label_MAIN_DEFAULT(), LV_PART_MAIN | LV_STATE_DEFAULT);
};

//
// Style: iptv_list_btn
//

void init_style_iptv_list_btn_MAIN_DEFAULT(lv_style_t *style) {
    lv_style_set_bg_opa(style, 0);
    lv_style_set_radius(style, 0);
    lv_style_set_shadow_width(style, 0);
    lv_style_set_shadow_ofs_y(style, 0);
    lv_style_set_text_font(style, &ui_font_idf_fonts_24);
};

lv_style_t *get_style_iptv_list_btn_MAIN_DEFAULT() {
    static lv_style_t *style;
    if (!style) {
        style = lv_mem_alloc(sizeof(lv_style_t));
        lv_style_init(style);
        init_style_iptv_list_btn_MAIN_DEFAULT(style);
    }
    return style;
};

void init_style_iptv_list_btn_MAIN_FOCUS_KEY(lv_style_t *style) {
    lv_style_set_border_color(style, lv_color_hex(0xffff0000));
    lv_style_set_outline_width(style, 0);
};

lv_style_t *get_style_iptv_list_btn_MAIN_FOCUS_KEY() {
    static lv_style_t *style;
    if (!style) {
        style = lv_mem_alloc(sizeof(lv_style_t));
        lv_style_init(style);
        init_style_iptv_list_btn_MAIN_FOCUS_KEY(style);
    }
    return style;
};

void init_style_iptv_list_btn_MAIN_FOCUSED(lv_style_t *style) {
    lv_style_set_border_color(style, lv_color_hex(0xffff0000));
    lv_style_set_outline_color(style, lv_color_hex(0xffff0000));
    lv_style_set_border_width(style, 3);
};

lv_style_t *get_style_iptv_list_btn_MAIN_FOCUSED() {
    static lv_style_t *style;
    if (!style) {
        style = lv_mem_alloc(sizeof(lv_style_t));
        lv_style_init(style);
        init_style_iptv_list_btn_MAIN_FOCUSED(style);
    }
    return style;
};

void init_style_iptv_list_btn_MAIN_CHECKED(lv_style_t *style) {
    lv_style_set_bg_color(style, lv_color_hex(0xffffffff));
    lv_style_set_bg_opa(style, 255);
    lv_style_set_text_color(style, lv_color_hex(0xff000000));
};

lv_style_t *get_style_iptv_list_btn_MAIN_CHECKED() {
    static lv_style_t *style;
    if (!style) {
        style = lv_mem_alloc(sizeof(lv_style_t));
        lv_style_init(style);
        init_style_iptv_list_btn_MAIN_CHECKED(style);
    }
    return style;
};

void add_style_iptv_list_btn(lv_obj_t *obj) {
    lv_obj_add_style(obj, get_style_iptv_list_btn_MAIN_DEFAULT(), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_add_style(obj, get_style_iptv_list_btn_MAIN_FOCUS_KEY(), LV_PART_MAIN | LV_STATE_FOCUS_KEY);
    lv_obj_add_style(obj, get_style_iptv_list_btn_MAIN_FOCUSED(), LV_PART_MAIN | LV_STATE_FOCUSED);
    lv_obj_add_style(obj, get_style_iptv_list_btn_MAIN_CHECKED(), LV_PART_MAIN | LV_STATE_CHECKED);
};

void remove_style_iptv_list_btn(lv_obj_t *obj) {
    lv_obj_remove_style(obj, get_style_iptv_list_btn_MAIN_DEFAULT(), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_remove_style(obj, get_style_iptv_list_btn_MAIN_FOCUS_KEY(), LV_PART_MAIN | LV_STATE_FOCUS_KEY);
    lv_obj_remove_style(obj, get_style_iptv_list_btn_MAIN_FOCUSED(), LV_PART_MAIN | LV_STATE_FOCUSED);
    lv_obj_remove_style(obj, get_style_iptv_list_btn_MAIN_CHECKED(), LV_PART_MAIN | LV_STATE_CHECKED);
};

//
// Style: ebook_playbar_btn
//

void init_style_ebook_playbar_btn_MAIN_FOCUSED(lv_style_t *style) {
    lv_style_set_border_color(style, lv_color_hex(0xff00bfff));
    lv_style_set_border_width(style, 4);
    lv_style_set_border_opa(style, 168);
};

lv_style_t *get_style_ebook_playbar_btn_MAIN_FOCUSED() {
    static lv_style_t *style;
    if (!style) {
        style = lv_mem_alloc(sizeof(lv_style_t));
        lv_style_init(style);
        init_style_ebook_playbar_btn_MAIN_FOCUSED(style);
    }
    return style;
};

void init_style_ebook_playbar_btn_MAIN_DEFAULT(lv_style_t *style) {
    lv_style_set_bg_opa(style, 160);
    lv_style_set_border_color(style, lv_color_hex(0xffe1e2e3));
    lv_style_set_border_width(style, 4);
    lv_style_set_border_opa(style, 168);
    lv_style_set_bg_color(style, lv_color_hex(0xff696969));
};

lv_style_t *get_style_ebook_playbar_btn_MAIN_DEFAULT() {
    static lv_style_t *style;
    if (!style) {
        style = lv_mem_alloc(sizeof(lv_style_t));
        lv_style_init(style);
        init_style_ebook_playbar_btn_MAIN_DEFAULT(style);
    }
    return style;
};

void init_style_ebook_playbar_btn_MAIN_DISABLED(lv_style_t *style) {
    lv_style_set_text_color(style, lv_color_hex(0xff000000));
};

lv_style_t *get_style_ebook_playbar_btn_MAIN_DISABLED() {
    static lv_style_t *style;
    if (!style) {
        style = lv_mem_alloc(sizeof(lv_style_t));
        lv_style_init(style);
        init_style_ebook_playbar_btn_MAIN_DISABLED(style);
    }
    return style;
};

void add_style_ebook_playbar_btn(lv_obj_t *obj) {
    lv_obj_add_style(obj, get_style_ebook_playbar_btn_MAIN_FOCUSED(), LV_PART_MAIN | LV_STATE_FOCUSED);
    lv_obj_add_style(obj, get_style_ebook_playbar_btn_MAIN_DEFAULT(), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_add_style(obj, get_style_ebook_playbar_btn_MAIN_DISABLED(), LV_PART_MAIN | LV_STATE_DISABLED);
};

void remove_style_ebook_playbar_btn(lv_obj_t *obj) {
    lv_obj_remove_style(obj, get_style_ebook_playbar_btn_MAIN_FOCUSED(), LV_PART_MAIN | LV_STATE_FOCUSED);
    lv_obj_remove_style(obj, get_style_ebook_playbar_btn_MAIN_DEFAULT(), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_remove_style(obj, get_style_ebook_playbar_btn_MAIN_DISABLED(), LV_PART_MAIN | LV_STATE_DISABLED);
};

//
//
//

void add_style(lv_obj_t *obj, int32_t styleIndex) {
    typedef void (*AddStyleFunc)(lv_obj_t *obj);
    static const AddStyleFunc add_style_funcs[] = {
        add_style_eq_mode_slider,
        add_style_network_list_btn,
        add_style_setting_icon_label,
        add_style_player_toolbar_text,
        add_style_source_channel_btn,
        add_style_multimedia_playbar_btn,
        add_style_setting_tabview_btn,
        add_style_filelist_filename_label,
        add_style_iptv_list_btn,
        add_style_ebook_playbar_btn,
    };
    add_style_funcs[styleIndex](obj);
}

void remove_style(lv_obj_t *obj, int32_t styleIndex) {
    typedef void (*RemoveStyleFunc)(lv_obj_t *obj);
    static const RemoveStyleFunc remove_style_funcs[] = {
        remove_style_eq_mode_slider,
        remove_style_network_list_btn,
        remove_style_setting_icon_label,
        remove_style_player_toolbar_text,
        remove_style_source_channel_btn,
        remove_style_multimedia_playbar_btn,
        remove_style_setting_tabview_btn,
        remove_style_filelist_filename_label,
        remove_style_iptv_list_btn,
        remove_style_ebook_playbar_btn,
    };
    remove_style_funcs[styleIndex](obj);
}

