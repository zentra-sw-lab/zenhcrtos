#include "screens.h"
#include "actions.h"
#ifdef CONFIG_ENABLE_SCREEN_ID_IDD_SETTING_COLOR_TEMPERATURE

#include <stdlib.h>
#include <stdio.h>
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
#include "actions_public.hpp"
#include "actions_public_resource_id.h"

static lv_group_t *g_group;
static int32_t g_color_temperature_objs[] = {
	WIDGET_ID_IDC_SETTING_COLOR_TEMPERATURE_COLD,
	WIDGET_ID_IDC_SETTING_COLOR_TEMPERATURE_STANDARD,
	WIDGET_ID_IDC_SETTING_COLOR_TEMPERATURE_WARM
};
static int32_t g_bg_opacity = 255;
static HSVC::DisplayPropertyApi *g_prop_mgr = nullptr;

static void init_display_items(void)
{
	if (!g_group)
		g_group = action_lv_group_create(g_color_temperature_objs, ACTION_ARRAY_SIZE(g_color_temperature_objs));
	lv_obj_set_style_bg_opa(action_get_obj(WIDGET_ID_IDD_SETTING_COLOR_TEMPERATURE), (g_bg_opacity < 128 ? 0 : g_bg_opacity), 0);
	action_input_set_group(g_group);
}

static void __action_on_screen_load_main(const ScreenArgs &args, void *flowState, lv_event_t * e)
{
	g_bg_opacity = 255;
	args.Pop("opacity", g_bg_opacity);

	if (!g_prop_mgr)
		g_prop_mgr = new HSVC::DisplayPropertyApi();

	init_display_items();

	static auto once_call = [&](){
		idv_struct_setting_dataValue setting_data = flow::getGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_SETTING_DATA);
		if (setting_data.color_temperature() == -1)
			action_lv_group_focus(g_color_temperature_objs[ACTION_ARRAY_SIZE(g_color_temperature_objs)-1]);
		else
			action_lv_group_focus(g_color_temperature_objs[setting_data.color_temperature()]);
		return 0;
	}();

}

void action_setting_color_temperature_on_screen_load(void *flowState, lv_event_t *e)
{
	action_exec_screen_load(__action_on_screen_load_main, flowState, e);
}

void action_setting_color_temperature_on_screen_unload(void *flowState, lv_event_t *e)
{
}

static int __action_get_color_index(lv_obj_t *obj)
{
	int i;
	for (i = 0; i < ACTION_ARRAY_SIZE(g_color_temperature_objs); i ++) {
		if (obj == action_get_obj(g_color_temperature_objs[i]))
			return i;
	}
	return -1;
}

void action_setting_color_temperature_on_key(void *flowState, lv_event_t * e)
{
	uint32_t key = action_key_event_get_key(e);
	if (key == HVK_UP) {
		action_lv_group_focus_prev(g_group);
		int sel = __action_get_color_index(lv_group_get_focused(g_group));
		if (sel >= 0)
			action_set_pq(sel);
	} else if (key == HVK_DOWN) {
		action_lv_group_focus_next(g_group);
		int sel = __action_get_color_index(lv_group_get_focused(g_group));
		if (sel >= 0)
			action_set_pq(sel);
	} else if (key == HVK_ESCAPE) {
		idv_struct_setting_dataValue setting_data = flow::getGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_SETTING_DATA);
		int sel = __action_get_color_index(lv_group_get_focused(g_group));
		if (sel != setting_data.color_temperature()) {
			//recover the former color temp
			action_set_pq((int)setting_data.color_temperature());
			action_lv_group_focus(g_color_temperature_objs[setting_data.color_temperature()]);
		}
		
		action_transfer_session_all(SCREEN_ID_IDD_SETTING_VIDEO);
		action_set_screen_load_args(SCREEN_ID_IDD_SETTING_VIDEO, ScreenArgs("opacity", g_bg_opacity));
		return action_replace_screen(SCREEN_ID_IDD_SETTING_VIDEO, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (key == HVK_LEFT) {
		/* TODO */
	} else if (key == HVK_RIGHT) {
		/* TODO */
	} else if (key == HVK_MENU) {
		idv_struct_setting_dataValue setting_data = flow::getGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_SETTING_DATA);
		int sel = __action_get_color_index(lv_group_get_focused(g_group));
		if (sel != setting_data.color_temperature()){
			//recover the former color temp
			action_set_pq((int)setting_data.color_temperature());
			action_lv_group_focus(g_color_temperature_objs[setting_data.color_temperature()]);
		}			

		action_transfer_session_all(SCREEN_ID_IDD_SOURCE);
		return action_replace_screen(SCREEN_ID_IDD_SOURCE, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (key == ACTION_TIMER_USER_EVENT_SETTING_MENU_EXIT) {
		return action_pop_screen(LV_SCR_LOAD_ANIM_NONE, 0, 0);
	}
}

void action_setting_color_temperature_on_click(void *flowState, lv_event_t * e)
{
	int id = FLOW_USER_DATA_ID(e->user_data);
	int group = FLOW_USER_DATA_EXTRA(e->user_data);
	action_lv_group_focus(id);
	
	unsigned char mode = 0;
	switch (id) {
		case WIDGET_ID_IDC_SETTING_COLOR_TEMPERATURE_COLD:
		mode = 0;
		break;
		case WIDGET_ID_IDC_SETTING_COLOR_TEMPERATURE_STANDARD:
		mode = 1;
		break;
		case WIDGET_ID_IDC_SETTING_COLOR_TEMPERATURE_WARM:
		mode = 2;
		break;
		default:
		mode = 0;
		break;
	}

	idv_struct_setting_dataValue setting_data = flow::getGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_SETTING_DATA);

	if ((int)mode != setting_data.color_temperature()){
		action_set_pq((int)mode);
		g_prop_mgr->SetDisplayColorTemp(mode);
	}
	
	setting_data.color_temperature(mode);

	action_transfer_session_all(SCREEN_ID_IDD_SETTING_VIDEO);
	action_set_screen_load_args(SCREEN_ID_IDD_SETTING_VIDEO, ScreenArgs("opacity", g_bg_opacity));
	return action_replace_screen(SCREEN_ID_IDD_SETTING_VIDEO, LV_SCR_LOAD_ANIM_NONE, 0, 0);
}
#else
void action_setting_color_temperature_on_click(void *flowState, lv_event_t * e) { }
void action_setting_color_temperature_on_key(void *flowState, lv_event_t * e) { }
void action_setting_color_temperature_on_screen_load(void *flowState, lv_event_t * e) { }
void action_setting_color_temperature_on_screen_unload(void *flowState, lv_event_t * e) { }
#endif
