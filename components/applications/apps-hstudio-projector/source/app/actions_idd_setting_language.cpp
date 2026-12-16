#include "screens.h"
#include "actions.h"
#ifdef CONFIG_ENABLE_SCREEN_ID_IDD_SETTING_LANGUAGE

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <pthread.h>
#include <vector>
#include <getopt.h>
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
#include "actions_public_resource_id.h"

typedef enum {
	LANGUAGE_INVAILD = -1,
	LANGUAGE_ENGLISH = 0,
	LANGUAGE_CHINESE,
} language_id_e;

static lv_group_t *g_group;
static int32_t g_language_objs[] = {
	WIDGET_ID_IDC_SETTING_LANGUAGE_ENGLISH,
	WIDGET_ID_IDC_SETTING_LANGUAGE_CHINESE
};
static int32_t g_bg_opacity = 255;
static int g_language_id = LANGUAGE_INVAILD;

static void init_display_items(void)
{
	if (!g_group)
		g_group = action_lv_group_create(g_language_objs, ACTION_ARRAY_SIZE(g_language_objs));
	action_input_set_group(g_group);
	lv_obj_set_style_bg_opa(action_get_obj(WIDGET_ID_IDD_SETTING_LANGUAGE), (g_bg_opacity < 128 ? 0 : g_bg_opacity), 0);
}

static void __action_on_screen_load_main(const ScreenArgs &args, void *flowState, lv_event_t * e)
{
	g_bg_opacity = 255;
	args.Pop("opacity", g_bg_opacity);

	init_display_items();

	static auto once_call = [&](){
		if (get_var_idv_language_id() == LANGUAGE_INVAILD)
			action_lv_group_focus(g_language_objs[ACTION_ARRAY_SIZE(g_language_objs)-1]);
		else
			action_lv_group_focus(g_language_objs[get_var_idv_language_id()]);
        return 0;
	}();
	HSVC::SystemPropertyApi sys_prop;
	g_language_id = sys_prop.GetSystemLanguage();
}

void action_setting_language_on_screen_load(void *flowState, lv_event_t * e)
{
	action_exec_screen_load(__action_on_screen_load_main, flowState, e);
}

void action_setting_language_on_screen_unload(void *flowState, lv_event_t * e)
{
	HSVC::SystemPropertyApi sys_prop;
	if (g_language_id != LANGUAGE_INVAILD) {
		sys_prop.SetSystemLanguage(g_language_id);
		sys_prop.SaveAll();
	} else {
		int id = sys_prop.GetSystemLanguage();
		set_var_idv_language_id(id);
		flow_of_event_handler_cb_idd_setting_language_idd_setting_language_on_language_update(flowState, e);
	}
}

void action_setting_language_on_key(void *flowState, lv_event_t * e)
{
	uint32_t key = action_key_event_get_key(e);
	if (key == HVK_LEFT) {
		action_lv_group_focus_prev(g_group);
	} else if (key == HVK_RIGHT) {
		action_lv_group_focus_next(g_group);
	} else if (key == ACTION_TIMER_USER_EVENT_SETTING_MENU_EXIT) {
		return action_pop_screen(LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (key == HVK_ESCAPE) {
		g_language_id = LANGUAGE_INVAILD;
		action_transfer_session_all(SCREEN_ID_IDD_SETTING_SYSTEM);
		action_set_screen_load_args(SCREEN_ID_IDD_SETTING_SYSTEM, ScreenArgs("opacity", g_bg_opacity));
		return action_replace_screen(SCREEN_ID_IDD_SETTING_SYSTEM, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	}

	lv_obj_t *cur_focus = lv_group_get_focused(g_group);
	if (action_get_obj(WIDGET_ID_IDC_SETTING_LANGUAGE_ENGLISH) == cur_focus)
		g_language_id = LANGUAGE_ENGLISH;
	else if (action_get_obj(WIDGET_ID_IDC_SETTING_LANGUAGE_CHINESE) == cur_focus)
		g_language_id = LANGUAGE_CHINESE;
	else
		return;

	set_var_idv_language_id(g_language_id);
	flow_of_event_handler_cb_idd_setting_language_idd_setting_language_on_language_update(flowState, e);
}

void action_setting_language_on_click(void *flowState, lv_event_t * e)
{
	int id = FLOW_USER_DATA_ID(e->user_data);
	int group = FLOW_USER_DATA_EXTRA(e->user_data);
	action_lv_group_focus(id);

	switch (id) {
		case WIDGET_ID_IDC_SETTING_LANGUAGE_ENGLISH:
			g_language_id = LANGUAGE_ENGLISH;
			break;
		case WIDGET_ID_IDC_SETTING_LANGUAGE_CHINESE:
			g_language_id = LANGUAGE_CHINESE;
			break;
		default:
			break;
	}
	set_var_idv_language_id(g_language_id);
	flow_of_event_handler_cb_idd_setting_language_idd_setting_language_on_language_update(flowState, e);
	action_transfer_session_all(SCREEN_ID_IDD_SETTING_SYSTEM);
	action_set_screen_load_args(SCREEN_ID_IDD_SETTING_SYSTEM, ScreenArgs("opacity", g_bg_opacity));
	return action_replace_screen(SCREEN_ID_IDD_SETTING_SYSTEM, LV_SCR_LOAD_ANIM_NONE, 0, 0);
}

#else
void action_setting_language_on_click(void *flowState, lv_event_t * e) { }
void action_setting_language_on_key(void *flowState, lv_event_t * e) { }
void action_setting_language_on_screen_load(void *flowState, lv_event_t * e) { }
void action_setting_language_on_screen_unload(void *flowState, lv_event_t * e) { }
#endif
