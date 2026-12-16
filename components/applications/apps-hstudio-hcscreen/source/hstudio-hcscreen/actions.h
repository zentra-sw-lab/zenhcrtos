#ifndef EEZ_LVGL_UI_EVENTS_H
#define EEZ_LVGL_UI_EVENTS_H

#include <lvgl/lvgl.h>

#ifdef __cplusplus
extern "C" {
#endif

extern void action_wirelesscast_on_key(void *flowState, lv_event_t *e);
extern void action_wirelesscast_on_screen_load(void *flowState, lv_event_t *e);
extern void action_wirelesscast_on_screen_unload(void *flowState, lv_event_t *e);
extern void action_top_on_screen_load(void *flowState, lv_event_t *e);
extern void action_top_on_key(void *flowState, lv_event_t *e);
extern void action_p2p_on_key(void *flowState, lv_event_t *e);
extern void action_p2p_on_screen_load(void *flowState, lv_event_t *e);
extern void action_p2p_on_screen_unload(void *flowState, lv_event_t *e);
extern void action_main_on_key(void *flowState, lv_event_t *e);
extern void action_main_on_screen_load(void *flowState, lv_event_t *e);
extern void action_main_on_screen_unload(void *flowState, lv_event_t *e);
extern void action_upgrade_on_key(void *flowState, lv_event_t *e);
extern void action_upgrade_on_screen_load(void *flowState, lv_event_t *e);
extern void action_upgrade_on_screen_unload(void *flowState, lv_event_t *e);


#ifdef __cplusplus
}
#endif

#endif /*EEZ_LVGL_UI_EVENTS_H*/