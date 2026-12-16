#include "screens.h"
#include "actions.h"
#ifdef CONFIG_ENABLE_SCREEN_ID_IDD_START

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <pthread.h>
#include <vector>
#include <hsvc/hsvc_api.hpp>

#include "images.h"
#include "fonts.h"
#include "flows.h"
#include "vars.h"
#include "styles.h"
#include "ui.h"
#include "eez-flow.h"
#include "structs.h"
#include "actions_common.hpp"

static lv_group_t *g_group;
static int32_t g_start_objs[] = {
    WIDGET_ID_IDD_START,
};

static void init_display_items(void)
{
	if (!g_group)
		g_group = action_lv_group_create(g_start_objs, ACTION_ARRAY_SIZE(g_start_objs));
	action_input_set_group(g_group);
}

void action_start_on_screen_load(void *flowState, lv_event_t *e)
{
	init_display_items();
	HSVC::SystemPropertyApi sys_prop;

	/* Init language based on saved properties */
	int saved_lang_id = sys_prop.GetSystemLanguage();
	if (saved_lang_id >= 0) {
		set_var_idv_language_id(saved_lang_id);
		flow_of_event_handler_cb_idd_setting_language_idd_setting_language_on_language_update(flowState, e);
	}
	set_var_idv_top_buffing_str("100%");	

	HSVC::AppPropertyApi g_app_prop_api;
	int screenId = g_app_prop_api.GetAppScreenId();
	if (screenId == SCREEN_ID_IDD_MAIN) {
		return action_push_screen(SCREEN_ID_IDD_MAIN, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} 
#ifdef CONFIG_ENABLE_SCREEN_ID_IDD_MULTIMEDIA
	else if(screenId == SCREEN_ID_IDD_MULTIMEDIA) {
		return action_push_screen(SCREEN_ID_IDD_MULTIMEDIA, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	}
#endif
	else if(screenId == SCREEN_ID_IDD_HDIN) {
		int port = g_app_prop_api.GetAppHdmiPort();
		action_set_screen_load_args(SCREEN_ID_IDD_HDIN, ScreenArgs("hdin-port", port));  //0 or 1
		return action_push_screen(SCREEN_ID_IDD_HDIN, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if(screenId == SCREEN_ID_IDD_AVIN) {
		return action_push_screen(SCREEN_ID_IDD_AVIN, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	}
}

void action_start_on_screen_unload(void *flowState, lv_event_t *e)
{

}
#else
void action_start_on_screen_load(void *flowState, lv_event_t * e) { }
void action_start_on_screen_unload(void *flowState, lv_event_t * e) { }
#endif
