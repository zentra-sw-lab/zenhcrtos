#include "screens.h"
#include "actions.h"
#ifdef CONFIG_ENABLE_SCREEN_ID_IDD_SETTING_MENU_SHOWTIME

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
static int32_t g_menu_showtime_objs[] = {
	WIDGET_ID_IDC_SETTING_MENU_SHOWTIME_OFF,
	WIDGET_ID_IDC_SETTING_MENU_SHOWTIME_5S,
	WIDGET_ID_IDC_SETTING_MENU_SHOWTIME_10S,
	WIDGET_ID_IDC_SETTING_MENU_SHOWTIME_15S,
	WIDGET_ID_IDC_SETTING_MENU_SHOWTIME_20S,
	WIDGET_ID_IDC_SETTING_MENU_SHOWTIME_25S,
	WIDGET_ID_IDC_SETTING_MENU_SHOWTIME_30S
};
static int32_t g_bg_opacity = 255;

static unsigned int get_menu_showtime(unsigned int mode) {
	return mode * 5000;
}

static void init_display_items(void)
{
	if (!g_group)
		g_group = action_lv_group_create(g_menu_showtime_objs, ACTION_ARRAY_SIZE(g_menu_showtime_objs));
	action_input_set_group(g_group);
	lv_obj_set_style_bg_opa(action_get_obj(WIDGET_ID_IDD_SETTING_MENU_SHOWTIME), (g_bg_opacity < 128 ? 0 : g_bg_opacity), 0);
}

static void __action_on_screen_load_main(const ScreenArgs &args, void *flowState, lv_event_t * e)
{
	g_bg_opacity = 255;
	args.Pop("opacity", g_bg_opacity);

	init_display_items();

	static auto once_call = [&](){
		idv_struct_setting_dataValue setting_data = flow::getGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_SETTING_DATA);
		if (setting_data.time_menu_show() == -1)
			action_lv_group_focus(g_menu_showtime_objs[ACTION_ARRAY_SIZE(g_menu_showtime_objs)-1]);
		else
			action_lv_group_focus(g_menu_showtime_objs[setting_data.time_menu_show()]);
        return 0;
	}();
}

void action_setting_menu_showtime_on_screen_load(void *flowState, lv_event_t * e)
{
	action_exec_screen_load(__action_on_screen_load_main, flowState, e);
}

void action_setting_menu_showtime_on_screen_unload(void *flowState, lv_event_t * e)
{
	HSVC::SystemPropertyApi system_prop_api;
	system_prop_api.SaveAll();
}

void action_setting_menu_showtime_on_key(void *flowState, lv_event_t * e)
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
		action_lv_group_focus(g_menu_showtime_objs[0]);
		return action_pop_screen(LV_SCR_LOAD_ANIM_NONE, 0, 0);
	}
}

void action_setting_menu_showtime_on_click(void *flowState, lv_event_t * e)
{
	int id = FLOW_USER_DATA_ID(e->user_data);
	int group = FLOW_USER_DATA_EXTRA(e->user_data);
	action_lv_group_focus(id);

	int mode = 0;
	switch (id) {
		case WIDGET_ID_IDC_SETTING_MENU_SHOWTIME_OFF:
			mode = 0;
			break;
		case WIDGET_ID_IDC_SETTING_MENU_SHOWTIME_5S:
			mode = 1;
			break;
		case WIDGET_ID_IDC_SETTING_MENU_SHOWTIME_10S:
			mode = 2;
			break;
		case WIDGET_ID_IDC_SETTING_MENU_SHOWTIME_15S:
			mode = 3;
			break;
		case WIDGET_ID_IDC_SETTING_MENU_SHOWTIME_20S:
			mode = 4;
			break;
		case WIDGET_ID_IDC_SETTING_MENU_SHOWTIME_25S:
			mode = 5;
			break;
		case WIDGET_ID_IDC_SETTING_MENU_SHOWTIME_30S:
			mode = 6;
			break;
		default:
			mode = 0;
			break;
	}
	idv_struct_setting_dataValue setting_data = flow::getGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_SETTING_DATA);
	setting_data.time_menu_show(mode);

	HSVC::SystemPropertyApi system_prop_api;
	system_prop_api.SetSystemTimeMenuShow((unsigned char)mode);
	if (mode == 0) {
		/* Turn off auto exit setting menu */
		action_del_public_timer(PUBLIC_TIMER_SETTING_MENU_EXIT);
	} else if (mode > 0 && mode < 7) {
		/* Turn on */
		unsigned int menu_showtime = get_menu_showtime(mode);
		if (0 != action_operate_public_timer(PUBLIC_TIMER_SETTING_MENU_EXIT, lv_timer_set_period, menu_showtime)) {
			action_create_public_timer(
				PUBLIC_TIMER_SETTING_MENU_EXIT,
				[](lv_timer_t *timer) {
					action_input_user_event_force(ACTION_TIMER_USER_EVENT_SETTING_MENU_EXIT);
				},
				menu_showtime,
				nullptr
			);
		}
	}
	action_transfer_session_all(SCREEN_ID_IDD_SETTING_SYSTEM);
	action_set_screen_load_args(SCREEN_ID_IDD_SETTING_SYSTEM, ScreenArgs("opacity", g_bg_opacity));
	return action_replace_screen(SCREEN_ID_IDD_SETTING_SYSTEM, LV_SCR_LOAD_ANIM_NONE, 0, 0);
}
#else
void action_setting_menu_showtime_on_click(void *flowState, lv_event_t * e) { }
void action_setting_menu_showtime_on_key(void *flowState, lv_event_t * e) { }
void action_setting_menu_showtime_on_screen_load(void *flowState, lv_event_t * e) { }
void action_setting_menu_showtime_on_screen_unload(void *flowState, lv_event_t * e) { }
#endif
