#include "screens.h"
#include "actions.h"
#ifdef CONFIG_ENABLE_SCREEN_ID_IDD_SETTING_AUTO_SLEEP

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

static lv_group_t *g_group;
static int32_t g_auto_sleep_objs[] = {
	WIDGET_ID_IDC_SETTING_AUTO_SLEEP_OFF,
	WIDGET_ID_IDC_SETTING_AUTO_SLEEP_60M,
	WIDGET_ID_IDC_SETTING_AUTO_SLEEP_120M,
	WIDGET_ID_IDC_SETTING_AUTO_SLEEP_180M
};
static int32_t g_bg_opacity = 255;

static uint32_t get_autosleep_time(unsigned int id)
{
	return id * 3600000;
}

static void init_display_items(void)
{
	if (!g_group)
		g_group = action_lv_group_create(g_auto_sleep_objs, ACTION_ARRAY_SIZE(g_auto_sleep_objs));
	lv_obj_set_style_bg_opa(action_get_obj(WIDGET_ID_IDD_SETTING_AUTO_SLEEP), (g_bg_opacity < 128 ? 0 : g_bg_opacity), 0);
	action_input_set_group(g_group);
}

static void __action_on_screen_load_main(const ScreenArgs &args, void *flowState, lv_event_t * e)
{
	g_bg_opacity = 255;
	args.Pop("opacity", g_bg_opacity);

	init_display_items();

	static auto once_call = [&](){
		idv_struct_setting_dataValue setting_data = flow::getGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_SETTING_DATA);
		if (setting_data.time_auto_sleep() == -1)
			action_lv_group_focus(g_auto_sleep_objs[ACTION_ARRAY_SIZE(g_auto_sleep_objs)-1]);
		else
			action_lv_group_focus(g_auto_sleep_objs[setting_data.time_auto_sleep()]);
        return 0;
	}();

}

void action_setting_auto_sleep_on_screen_load(void *flowState, lv_event_t * e)
{
	action_exec_screen_load(__action_on_screen_load_main, flowState, e);
}

void action_setting_auto_sleep_on_screen_unload(void *flowState, lv_event_t * e)
{
	HSVC::SystemPropertyApi system_prop_api;
	system_prop_api.SaveAll();
}

void action_setting_auto_sleep_on_key(void *flowState, lv_event_t * e)
{
	uint32_t key = action_key_event_get_key(e);
	if (key == HVK_UP) {
		action_lv_group_focus_prev(g_group);
	} else if (key == HVK_DOWN) {
		action_lv_group_focus_next(g_group);
	} else if (key == HVK_ESCAPE) {
		action_transfer_session_all(SCREEN_ID_IDD_SETTING_SYSTEM);
		action_set_screen_load_args(SCREEN_ID_IDD_SETTING_SYSTEM, ScreenArgs("opacity", g_bg_opacity));
		return action_replace_screen(SCREEN_ID_IDD_SETTING_SYSTEM, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (key == ACTION_TIMER_USER_EVENT_SETTING_MENU_EXIT) {
		return action_pop_screen(LV_SCR_LOAD_ANIM_NONE, 0, 0);
	}
}

void action_setting_auto_sleep_on_click(void *flowState, lv_event_t * e)
{
	int id = FLOW_USER_DATA_ID(e->user_data);
	int group = FLOW_USER_DATA_EXTRA(e->user_data);
	action_lv_group_focus(id);

	idv_struct_setting_dataValue setting_data = flow::getGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_SETTING_DATA);
	int mode = 0;
	switch (id) {
	case WIDGET_ID_IDC_SETTING_AUTO_SLEEP_OFF:
		mode = 0;
		break;
	case WIDGET_ID_IDC_SETTING_AUTO_SLEEP_60M:
		mode = 1;
		break;
	case WIDGET_ID_IDC_SETTING_AUTO_SLEEP_120M:
		mode = 2;
		break;
	case WIDGET_ID_IDC_SETTING_AUTO_SLEEP_180M:
		mode = 3;
		break;
	default:
		mode = 0;
		break;
	}
	setting_data.time_auto_sleep(mode);

	HSVC::SystemPropertyApi system_prop_api;
	system_prop_api.SetSystemTimeAutoSleep(mode);

	if (mode == 0) {
		/* Turn off auto sleep */
		action_del_public_timer(PUBLIC_TIMER_AUTO_SLEEP);
	} else if (mode > 0 && mode < 4) {
		/* Turn on */
		unsigned int autosleep_time = get_autosleep_time(mode);
		if (0 != action_operate_public_timer(PUBLIC_TIMER_AUTO_SLEEP, lv_timer_set_period, autosleep_time)) {
			action_create_public_timer(
				PUBLIC_TIMER_AUTO_SLEEP,
				[](lv_timer_t *timer) {
					action_input_user_event_force(ACTION_TIMER_USER_EVENT_AUTO_SLEEP);
				},
				autosleep_time,
				nullptr
			);
		}
	}

	action_transfer_session_all(SCREEN_ID_IDD_SETTING_SYSTEM);
	action_set_screen_load_args(SCREEN_ID_IDD_SETTING_SYSTEM, ScreenArgs("opacity", g_bg_opacity));
	return action_replace_screen(SCREEN_ID_IDD_SETTING_SYSTEM, LV_SCR_LOAD_ANIM_NONE, 0, 0);
}
#else
void action_setting_auto_sleep_on_click(void *flowState, lv_event_t * e) { }
void action_setting_auto_sleep_on_key(void *flowState, lv_event_t * e) { }
void action_setting_auto_sleep_on_screen_load(void *flowState, lv_event_t * e) { }
void action_setting_auto_sleep_on_screen_unload(void *flowState, lv_event_t * e) { }
#endif
