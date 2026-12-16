/*actions_common.h for C*/

#ifdef __cplusplus
extern "C" {
#endif

#include "lvgl.h"

#if LVGL_VERSION_MAJOR >= 9
#define LV_IMG_PX_SIZE_ALPHA_BYTE (LV_COLOR_FORMAT_GET_SIZE(LV_COLOR_FORMAT_NATIVE))
#define lv_event_send lv_obj_send_event
#endif

void show_app_stack(uint32_t sp_addr);
void action_process_pending_screen_change(void);

#ifdef __cplusplus
}
#endif
