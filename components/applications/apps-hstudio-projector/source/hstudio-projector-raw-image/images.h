#ifndef EEZ_LVGL_UI_IMAGES_H
#define EEZ_LVGL_UI_IMAGES_H

#include <lvgl/lvgl.h>

#ifdef __cplusplus
extern "C" {
#endif

extern const lv_img_dsc_t img_idb_dir;
extern const lv_img_dsc_t img_idb_return;
extern const lv_img_dsc_t img_idb_youtube_thumbnail;
extern const lv_img_dsc_t img_idb_filelist_video;
extern const lv_img_dsc_t img_idb_filelist_music;
extern const lv_img_dsc_t img_idb_filelist_photo;
extern const lv_img_dsc_t img_idb_filelist_ebook;
extern const lv_img_dsc_t img_idb_keystone_dirs;
extern const lv_img_dsc_t img_idb_keystone_dirs_focus;
extern const lv_img_dsc_t img_idb_keystone_down;
extern const lv_img_dsc_t img_idb_keystone_left;
extern const lv_img_dsc_t img_idb_keystone_right;
extern const lv_img_dsc_t img_idb_keystone_up;
extern const lv_img_dsc_t img_idb_movie;
extern const lv_img_dsc_t img_idb_music;
extern const lv_img_dsc_t img_idb_photo;
extern const lv_img_dsc_t img_idb_ebook;
extern const lv_img_dsc_t img_idb_left_arrow;
extern const lv_img_dsc_t img_idb_right_arrow;
extern const lv_img_dsc_t img_idb_keystone_degree;
extern const lv_img_dsc_t img_idb_speaker;
extern const lv_img_dsc_t img_idb_bluetooth;
extern const lv_img_dsc_t img_idb_youtube_logo;
extern const lv_img_dsc_t img_idb_keystone_cycle;
extern const lv_img_dsc_t img_idb_volume_bg;

#ifndef EXT_IMG_DESC_T
#define EXT_IMG_DESC_T
typedef struct _ext_img_desc_t {
    const char *name;
    const lv_img_dsc_t *img_dsc;
} ext_img_desc_t;
#endif

extern const ext_img_desc_t images[25];


#ifdef __cplusplus
}
#endif

#endif /*EEZ_LVGL_UI_IMAGES_H*/