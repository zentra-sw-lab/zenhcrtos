#include "screens.h"
#include "actions.h"
#ifdef CONFIG_ENABLE_SCREEN_ID_IDD_SETTING_BLUETOOTH_SPEAKER

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <pthread.h>
#include <vector>
#include <getopt.h>
#include <time.h>
#include <sys/time.h>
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

typedef struct {
	std::vector<char> localname;
	int mode_onoff = 0;
} bluetooth_info_t;

static lv_group_t *g_group;
static lv_group_t *g_setting_bluetooth_speaker_group;
static int32_t g_setting_bluetooth_speaker_objs[] = {
	WIDGET_ID_IDC_SETTING_BLUETOOTH_SPEAKER_ITEM_00,
	WIDGET_ID_IDC_SETTING_BLUETOOTH_SPEAKER_ITEM_01
};
static int32_t g_bg_opacity = 255;

static lv_group_t *g_setting_bluetooth_speaker_info_group;
static int32_t g_setting_bluetooth_speaker_info_objs[] = {
	WIDGET_ID_IDC_SETTING_BLUETOOTH_SPEAKER_NAME,
	WIDGET_ID_IDC_SETTING_BLUETOOTH_SPEAKER_CANCEL,
	WIDGET_ID_IDC_SETTING_BLUETOOTH_SPEAKER_ENTER
};

static lv_group_t *g_keyboard_group;
static int32_t g_keyboard_objs[] = {
	WIDGET_ID_IDC_SETTING_BLUETOOTH_SPEAKER_KB
};

static HSVC::BtApi *g_bt;
static HSVC::DisMgrApi *g_dis_mgr;

static bluetooth_info_t g_bluetooth_info;

static const uint64_t MODE_SWITCH_DEBOUNCE_MS = 1000; 
static uint64_t g_last_mode_switch_time = 0;
static bool g_backlight_onoff = 1;

static uint64_t get_time_ms(void)
{
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (uint64_t)ts.tv_sec * 1000 + (uint64_t)ts.tv_nsec / 1000000;
}

static void __action_change_backlight_status(void)
{
	g_backlight_onoff = !g_backlight_onoff;
	g_dis_mgr->SetBackLightOnOff(g_backlight_onoff);
}

static void init_display_items(void)
{
	if (!g_setting_bluetooth_speaker_group)
		g_setting_bluetooth_speaker_group = action_lv_group_create(g_setting_bluetooth_speaker_objs, ACTION_ARRAY_SIZE(g_setting_bluetooth_speaker_objs));
	if (!g_setting_bluetooth_speaker_info_group)
		g_setting_bluetooth_speaker_info_group = action_lv_group_create(g_setting_bluetooth_speaker_info_objs, ACTION_ARRAY_SIZE(g_setting_bluetooth_speaker_info_objs));
	if (!g_keyboard_group)
		g_keyboard_group = action_lv_group_create(g_keyboard_objs, ACTION_ARRAY_SIZE(g_keyboard_objs));
	g_group = action_input_set_group(g_setting_bluetooth_speaker_group);
	lv_obj_set_style_bg_opa(action_get_obj(WIDGET_ID_IDD_SETTING_BLUETOOTH_SPEAKER), (g_bg_opacity < 128 ? 0 : g_bg_opacity), 0);
}

static void bluetooth_speaker_localname_get(void)
{
	if (g_bt->GetLocalName(g_bluetooth_info.localname))
		return;

	if(g_bluetooth_info.localname.empty())
		return;
	struct idv_struct_setting_bluetooth_infoValue info = flow::getGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_SETTING_BLUETOOTH_INFO);
	info.bluetooth_name(g_bluetooth_info.localname.data());
}

static void bluetooth_speaker_mode_onoff(void)
{
	uint64_t current_time = get_time_ms();
	uint64_t time_since_last_switch = current_time - g_last_mode_switch_time;
	
	/* Debounce: ignore if called too soon after last switch */
	if (g_last_mode_switch_time > 0 && time_since_last_switch < MODE_SWITCH_DEBOUNCE_MS) {
		return;
	}
	
	g_last_mode_switch_time = current_time;
	
	idv_struct_setting_bluetooth_infoValue info = flow::getGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_SETTING_BLUETOOTH_INFO);
	bool onoff = info.mode();
	if (onoff) {
		g_bt->SetMasterMode();
		g_bt->SearchAbort();
		__action_change_backlight_status();
	} else { 
		g_bt->SetSlaveMode();
		__action_change_backlight_status();
	}
	info.mode(!onoff);
	g_bluetooth_info.mode_onoff = !g_bluetooth_info.mode_onoff;
}

static void bluetooth_speaker_localname_set(const char *name)
{
	if (!g_bluetooth_info.mode_onoff) {
		g_bt->SetLocalName(name);
	}
}

static void __action_on_screen_load_main(const ScreenArgs &args, void *flowState, lv_event_t *e)
{
	g_bg_opacity = 255;
	args.Pop("opacity", g_bg_opacity);

	if (!g_bt)
		g_bt = new HSVC::BtApi();
	if (!g_dis_mgr)
		g_dis_mgr = new HSVC::DisMgrApi();
	
	bluetooth_speaker_localname_get();
	init_display_items();
}

void action_setting_bluetooth_speaker_on_screen_load(void *flowState, lv_event_t *e)
{
	action_exec_screen_load(__action_on_screen_load_main, flowState, e);
}

static void change_group_to_setting_bluetooth_speaker(void)
{
	flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_SETTING_BLUETOOTH_SPEAKER_NAME_SET, true);
	flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_SETTING_BLUETOOTH_SPEAKER_KB, true);
	flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_SETTING_BLUETOOTH_SPEAKER_MASK, true);
	g_group = action_input_set_group(g_setting_bluetooth_speaker_group);
}

static void change_group_to_setting_bluetooth_speaker_info(void)
{
	flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_SETTING_BLUETOOTH_SPEAKER_NAME_SET, false);
	flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_SETTING_BLUETOOTH_SPEAKER_MASK, false);
	g_group = action_input_set_group(g_setting_bluetooth_speaker_info_group);
	idv_struct_setting_bluetooth_infoValue bt_data = flow::getGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_SETTING_BLUETOOTH_INFO);
	lv_textarea_set_placeholder_text(action_get_obj(WIDGET_ID_IDC_SETTING_BLUETOOTH_SPEAKER_NAME), bt_data.bluetooth_name());
}

static void change_group_to_keyboard(void)
{
	flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_SETTING_BLUETOOTH_SPEAKER_KB, false);
	g_group = action_input_set_group(g_keyboard_group);
}

static void __action_bluetooth_speaker_opt_on_key(void *flowState, lv_event_t *e)
{
	uint32_t key = action_key_event_get_key(e);
	if (key == HVK_UP) {
		action_lv_group_focus_prev(g_group);
	} else if (key == HVK_DOWN) {
		action_lv_group_focus_next(g_group);
	} else if (key == HVK_ESCAPE) {
		if (g_bluetooth_info.mode_onoff) {
			bluetooth_speaker_mode_onoff();
		}
		action_lv_group_delete(&g_setting_bluetooth_speaker_group);
		action_transfer_session_all(SCREEN_ID_IDD_SETTING_BLUETOOTH);
		action_set_screen_load_args(SCREEN_ID_IDD_SETTING_BLUETOOTH, ScreenArgs("opacity", g_bg_opacity));
		return action_replace_screen(SCREEN_ID_IDD_SETTING_BLUETOOTH, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (key == HVK_MENU) {
		action_transfer_session_all(SCREEN_ID_IDD_SOURCE);
		return action_replace_screen(SCREEN_ID_IDD_SOURCE, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	}
}

static void __action_bluetooth_speaker_set_on_key(void *flowState, lv_event_t *e)
{
	uint32_t key = action_key_event_get_key(e);
	if (key == HVK_UP || key == HVK_LEFT) {
		action_lv_group_focus_prev(g_group);
	} else if (key == HVK_DOWN || key == HVK_RIGHT) {
		action_lv_group_focus_next(g_group);
	} else if (key == HVK_ESCAPE) {
		change_group_to_setting_bluetooth_speaker();
		action_transfer_session_all(SCREEN_ID_IDD_SETTING_BLUETOOTH_SPEAKER);
		return action_replace_screen(SCREEN_ID_IDD_SETTING_BLUETOOTH_SPEAKER, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (key == HVK_MENU) {
		flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_SETTING_BLUETOOTH_SPEAKER_NAME_SET, true);
		flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_SETTING_BLUETOOTH_SPEAKER_KB, true);
		flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_SETTING_BLUETOOTH_SPEAKER_MASK, true);
		action_transfer_session_all(SCREEN_ID_IDD_SOURCE);
		return action_replace_screen(SCREEN_ID_IDD_SOURCE, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	}
}

static void __action_keyboard_on_key(void *flowState, lv_event_t *e)
{
	uint32_t key = action_key_event_get_key(e);
	if (key == HVK_ESCAPE) {
		flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_SETTING_BLUETOOTH_SPEAKER_KB, true);
		g_group = action_input_set_group(g_setting_bluetooth_speaker_info_group);
	} else if (key == HVK_MENU) {
		flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_SETTING_BLUETOOTH_SPEAKER_NAME_SET, true);
		flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_SETTING_BLUETOOTH_SPEAKER_KB, true);
		flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_SETTING_BLUETOOTH_SPEAKER_MASK, true);
		action_transfer_session_all(SCREEN_ID_IDD_SOURCE);
		return action_replace_screen(SCREEN_ID_IDD_SOURCE, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	}
}

void action_setting_bluetooth_speaker_on_key(void *flowState, lv_event_t *e)
{
	uint32_t key = action_key_event_get_key(e);
	if (!g_backlight_onoff && key != HVK_ENTER && ACTION_USER_EVENT_TO_SCREEN_ID(key) != SCREEN_ID_IDD_SETTING_BLUETOOTH_SPEAKER){
		return bluetooth_speaker_mode_onoff();
	}

	if (g_group == g_setting_bluetooth_speaker_group) {
		__action_bluetooth_speaker_opt_on_key(flowState, e);
	} else if (g_group == g_setting_bluetooth_speaker_info_group) {
		__action_bluetooth_speaker_set_on_key(flowState, e);
	} else if (g_group == g_keyboard_group) {
		__action_keyboard_on_key(flowState, e);
	}
}

void action_setting_bluetooth_speaker_on_screen_unload(void *flowState, lv_event_t *e)
{

}


static void __action_bluetooth_speaker_opt_on_click(void *flowState, lv_event_t *e)
{
	int id = FLOW_USER_DATA_ID(e->user_data);
	action_lv_group_focus(id);
	if (id == WIDGET_ID_IDC_SETTING_BLUETOOTH_SPEAKER_ITEM_00) {
		change_group_to_setting_bluetooth_speaker_info();
	} else if (id == WIDGET_ID_IDC_SETTING_BLUETOOTH_SPEAKER_ITEM_01) {
		bluetooth_speaker_mode_onoff();
	} else if (id == WIDGET_ID_IDC_SETTING_BLUETOOTH_SPEAKER_BACK) {
		if (g_bluetooth_info.mode_onoff) {
			bluetooth_speaker_mode_onoff();
		}
		action_lv_group_delete(&g_setting_bluetooth_speaker_group);
		action_transfer_session_all(SCREEN_ID_IDD_SETTING_BLUETOOTH);
		action_set_screen_load_args(SCREEN_ID_IDD_SETTING_BLUETOOTH, ScreenArgs("opacity", g_bg_opacity));
		return action_replace_screen(SCREEN_ID_IDD_SETTING_BLUETOOTH, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	}
}

static void __action_bluetooth_speaker_set_on_click(void *flowState, lv_event_t *e)
{
	int id = FLOW_USER_DATA_ID(e->user_data);
	const char *area_str = NULL;
	action_lv_group_focus(id);
	if (id == WIDGET_ID_IDC_SETTING_BLUETOOTH_SPEAKER_NAME) {
		if (g_bluetooth_info.localname.size())
			lv_textarea_set_placeholder_text(action_get_obj(WIDGET_ID_IDC_SETTING_BLUETOOTH_SPEAKER_NAME),
										 g_bluetooth_info.localname.data());
		change_group_to_keyboard();
	} else if (id == WIDGET_ID_IDC_SETTING_BLUETOOTH_SPEAKER_CANCEL) {
		change_group_to_setting_bluetooth_speaker();
	} else if (id == WIDGET_ID_IDC_SETTING_BLUETOOTH_SPEAKER_ENTER) {
		area_str = lv_textarea_get_text(action_get_obj(WIDGET_ID_IDC_SETTING_BLUETOOTH_SPEAKER_NAME));
		if (strlen(area_str) > 0 && strlen(area_str) < 32) {
			idv_struct_setting_bluetooth_infoValue bt_data =
				flow::getGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_SETTING_BLUETOOTH_INFO);
			bt_data.bluetooth_name(
				lv_textarea_get_text(action_get_obj(WIDGET_ID_IDC_SETTING_BLUETOOTH_SPEAKER_NAME)));
			change_group_to_setting_bluetooth_speaker();
			lv_label_set_text(action_get_obj(WIDGET_ID_IDC_BT_NAME_DISPLAY), bt_data.bluetooth_name());
			bluetooth_speaker_localname_set(area_str);
		} else if (strlen(area_str) > 32) {
			printf("Setting localname too long \n");
		}
	}
}

void action_setting_bluetooth_speaker_on_click(void *flowState, lv_event_t *e)
{
	int id = FLOW_USER_DATA_ID(e->user_data);
	int group = FLOW_USER_DATA_EXTRA(e->user_data);
	if (!g_backlight_onoff) {
		return bluetooth_speaker_mode_onoff();
	}
	if (group == 1)
		__action_bluetooth_speaker_opt_on_click(flowState, e);
	else if (group == 2)
		__action_bluetooth_speaker_set_on_click(flowState, e);
}
#else
void action_setting_bluetooth_speaker_on_click(void *flowState, lv_event_t * e) { }
void action_setting_bluetooth_speaker_on_key(void *flowState, lv_event_t * e) { }
void action_setting_bluetooth_speaker_on_screen_load(void *flowState, lv_event_t * e) { }
void action_setting_bluetooth_speaker_on_screen_unload(void *flowState, lv_event_t * e) { }
#endif
