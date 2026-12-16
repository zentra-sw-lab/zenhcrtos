#include "screens.h"
#include "actions.h"
#ifdef CONFIG_ENABLE_SCREEN_ID_IDD_SETTING_EQ_MODE

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <pthread.h>
#include <getopt.h>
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
#include "actions_public_resource_id.h"

#define ACTION_USER_EVENT_LOAD_EQ_MODE_DATA                        ACTION_USER_EVENT(SCREEN_ID_IDD_SETTING_EQ_MODE, 0)

static lv_group_t *g_group;

static lv_group_t *g_switch_group;
static int32_t g_switch_objs[] = {
	WIDGET_ID_IDC_EQ_MODE_SWITCH
};
static lv_group_t *g_mode_opt_group;
static int32_t g_mode_opt_objs[] = {
	WIDGET_ID_IDC_SETTING_EQ_MODE_NORMAL,
	WIDGET_ID_IDC_SETTING_EQ_MODE_ROCK,
	WIDGET_ID_IDC_SETTING_EQ_MODE_FASHION,
	WIDGET_ID_IDC_SETTING_EQ_MODE_JAZZ,
	WIDGET_ID_IDC_SETTING_EQ_MODE_CLASSICAL,
	WIDGET_ID_IDC_SETTING_EQ_MODE_VOCAL,
	WIDGET_ID_IDC_SETTING_EQ_MODE_CUSTOMER
};

static lv_group_t *g_slider_group;
static int32_t g_slider_objs[] = {
	WIDGET_ID_IDC_EQ_MODE_SLIDER_32HZ,
	WIDGET_ID_IDC_EQ_MODE_SLIDER_64HZ,
	WIDGET_ID_IDC_EQ_MODE_SLIDER_128HZ,
	WIDGET_ID_IDC_EQ_MODE_SLIDER_250HZ,
	WIDGET_ID_IDC_EQ_MODE_SLIDER_500HZ,
	WIDGET_ID_IDC_EQ_MODE_SLIDER_1KHZ,
	WIDGET_ID_IDC_EQ_MODE_SLIDER_2KHZ,
	WIDGET_ID_IDC_EQ_MODE_SLIDER_4KHZ,
	WIDGET_ID_IDC_EQ_MODE_SLIDER_8KHZ,
	WIDGET_ID_IDC_EQ_MODE_SLIDER_16KHZ
};
static int32_t g_bg_opacity = 255;
static HsvcPropertyEqParam g_eqParam;
static ArrayOfInteger g_items(10);
static int g_cur_slider_index;
static HSVC::AudioPropertyApi *g_audio_prop_api = nullptr;

static void change_group_to_g_switch(void)
{
	action_lv_group_defocus(g_mode_opt_group);
	action_lv_group_defocus(g_slider_group);
	g_group = action_input_set_group(g_switch_group);
}

static void change_group_to_g_opt(void)
{
	action_lv_group_defocus(g_switch_group);
	action_lv_group_defocus(g_slider_group);
	g_group = action_input_set_group(g_mode_opt_group);
}

static void change_group_to_g_slider(void)
{
	action_lv_group_defocus(g_switch_group);
	g_group = action_input_set_group(g_slider_group);
}

static void __action_eq_mode_on_init(void)
{
	g_audio_prop_api->GetAudioOutputEqParam(g_eqParam);
	action_input_user_event(ACTION_USER_EVENT_LOAD_EQ_MODE_DATA);
}

static void init_display_items(void)
{
	if (!g_switch_group)
		g_switch_group = action_lv_group_create(g_switch_objs, ACTION_ARRAY_SIZE(g_switch_objs));
	if (!g_mode_opt_group)
		g_mode_opt_group = action_lv_group_create(g_mode_opt_objs, ACTION_ARRAY_SIZE(g_mode_opt_objs));
	if (!g_slider_group)
		g_slider_group = action_lv_group_create(g_slider_objs, ACTION_ARRAY_SIZE(g_slider_objs));
	idv_struct_setting_dataValue setting_data = flow::getGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_SETTING_DATA);
	if (!setting_data.eq_on_off()) {
		change_group_to_g_switch();
	} else {
		change_group_to_g_opt();
		lv_group_focus_obj(action_get_obj(g_mode_opt_objs[setting_data.eq_mode()]));
	}
	lv_obj_set_style_bg_opa(action_get_obj(WIDGET_ID_IDD_SETTING_EQ_MODE), (g_bg_opacity < 128 ? 0 : g_bg_opacity), 0);
}

static void __action_on_screen_load_main(const ScreenArgs &args, void *flowState, lv_event_t * e)
{
	g_audio_prop_api = new HSVC::AudioPropertyApi();
	g_bg_opacity = 255;
	args.Pop("opacity", g_bg_opacity);

	init_display_items();
	static int g_initialized = [&]() {
		__action_eq_mode_on_init();
		return 0;
	} ();
}

void action_setting_eq_mode_on_screen_load(void *flowState, lv_event_t * e)
{
	action_exec_screen_load(__action_on_screen_load_main, flowState, e);
}

void action_setting_eq_mode_on_screen_unload(void *flowState, lv_event_t * e)
{
	g_audio_prop_api->SaveAll();
}

static void update_eq_mode_display(void)
{
	idv_struct_setting_dataValue setting_data = flow::getGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_SETTING_DATA);
	idv_struct_int_arrayValue array_value = flow::getGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_EQ_FREQUENCYS_ARRAY);
	for (int i = 0; i < 10; ++i) {
		g_items.at(i, g_eqParam.bandInfo[setting_data.eq_mode()][i].gain);
	}
	array_value.items(g_items);
}

static void __action_switch_on_key(void *flowState, lv_event_t * e)
{
	uint32_t key = action_key_event_get_key(e);
	idv_struct_setting_dataValue setting_data = flow::getGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_SETTING_DATA);
	if (key == HVK_RIGHT && setting_data.eq_on_off()) {
		change_group_to_g_opt();
	}
}

static void change_opt_eq_mode(unsigned int cur_eq_mode)
{
	idv_struct_setting_dataValue setting_data = flow::getGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_SETTING_DATA);
	idv_struct_int_arrayValue array_value = flow::getGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_EQ_FREQUENCYS_ARRAY);
	setting_data.eq_mode(cur_eq_mode);
	for (int i = 0; i < 10; ++i) {
		g_items.at(i, g_eqParam.bandInfo[setting_data.eq_mode()][i].gain);
	}
	array_value.items(g_items);
	g_audio_prop_api->SetAudioOutputEqMode(cur_eq_mode);
}

static void change_gain(int gain)
{
	HsvcPropertyEqParam eqParam_bak = g_eqParam;
	idv_struct_setting_dataValue setting_data = flow::getGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_SETTING_DATA);
	idv_struct_int_arrayValue array_value = flow::getGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_EQ_FREQUENCYS_ARRAY);	
	g_items.at(g_cur_slider_index,gain);
	g_eqParam.bandInfo[setting_data.eq_mode()][g_cur_slider_index].gain = eqParam_bak.bandInfo[setting_data.eq_mode()][g_cur_slider_index].gain = gain;
	array_value.items(g_items);

	g_audio_prop_api->SetAudioOutputEqParam(eqParam_bak);
}


static void __action_opt_on_key(void *flowState, lv_event_t * e)
{
	uint32_t key = action_key_event_get_key(e);
	idv_struct_setting_dataValue setting_data = flow::getGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_SETTING_DATA);
	idv_struct_int_arrayValue array_value = flow::getGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_EQ_FREQUENCYS_ARRAY);
	if (key == HVK_UP) {
		action_lv_group_focus_prev(g_mode_opt_group);
		unsigned int cur_eq_mode = 0;
		cur_eq_mode = (setting_data.eq_mode() - 1 + 7) % 7;	
		change_opt_eq_mode(cur_eq_mode);
	} else if (key == HVK_DOWN) {
		action_lv_group_focus_next(g_mode_opt_group);
		unsigned int cur_eq_mode = 0;
		cur_eq_mode = (setting_data.eq_mode() + 1 + 7) % 7;
		change_opt_eq_mode(cur_eq_mode);
	} else if (key == HVK_LEFT) {
		change_group_to_g_switch();
	} else if (key == HVK_RIGHT) {
		change_group_to_g_slider();
	}
}

static void __action_slider_on_key(void *flowState, lv_event_t * e)
{
	uint32_t key = action_key_event_get_key(e);
	if (key == HVK_UP) {
		if ((g_items.at(g_cur_slider_index) + 1) < 120 ) {
			int gain = g_items.at(g_cur_slider_index) + 1;
			change_gain(gain);
		} 
	} else if (key == HVK_DOWN) {
		if ((g_items.at(g_cur_slider_index) - 1) > -120 ) {
			int gain = g_items.at(g_cur_slider_index) - 1;
			change_gain(gain);
		} 
	} else if (key == HVK_LEFT) {
		lv_obj_t* obj = lv_group_get_focused(g_slider_group);
		if (obj == action_get_obj(g_slider_objs[0])) {
			change_group_to_g_opt();
			g_cur_slider_index = 0;
		} else {
			action_lv_group_focus_prev(g_slider_group);
			g_cur_slider_index = (g_cur_slider_index -1 + 10) % 10 ;
		}
	} else if (key == HVK_RIGHT) {
		action_lv_group_focus_next(g_slider_group);
		g_cur_slider_index = (g_cur_slider_index + 1 + 10) % 10 ;
	}
}

void action_setting_eq_mode_on_key(void *flowState, lv_event_t * e)
{
	uint32_t key = action_key_event_get_key(e);
	if (key == HVK_ESCAPE) {
		action_transfer_session_all(SCREEN_ID_IDD_SETTING_AUDIO);
		action_set_screen_load_args(SCREEN_ID_IDD_SETTING_AUDIO, ScreenArgs("opacity", g_bg_opacity));
		return action_replace_screen(SCREEN_ID_IDD_SETTING_AUDIO, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (key == ACTION_USER_EVENT_LOAD_EQ_MODE_DATA) {
		update_eq_mode_display();
	} else if (key == ACTION_TIMER_USER_EVENT_SETTING_MENU_EXIT) {
		return action_pop_screen(LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (g_group == g_switch_group) {
		__action_switch_on_key(flowState, e);
	} else if (g_group == g_mode_opt_group) {
		__action_opt_on_key(flowState, e);
	} else if (g_group == g_slider_group) {
		__action_slider_on_key(flowState, e);
	}
}

static void __action_switch_on_click(void *flowState, lv_event_t * e)
{
	idv_struct_setting_dataValue setting_data = flow::getGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_SETTING_DATA);
	if (setting_data.eq_on_off()) {
		setting_data.eq_on_off(false);
	}
	else {
		setting_data.eq_on_off(true);
	}
	g_audio_prop_api->SetAudioOutputEqOnOff(setting_data.eq_on_off());
}

static void __action_opt_on_click(void *flowState, lv_event_t * e)
{
	int id = FLOW_USER_DATA_ID(e->user_data);
	idv_struct_setting_dataValue setting_data = flow::getGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_SETTING_DATA);
	unsigned int cur_eq_mode = 0;
	switch (id) {
	case WIDGET_ID_IDC_SETTING_EQ_MODE_NORMAL:
		cur_eq_mode = 0;
		break;
	case WIDGET_ID_IDC_SETTING_EQ_MODE_ROCK:
		cur_eq_mode = 1;
		break;
	case WIDGET_ID_IDC_SETTING_EQ_MODE_FASHION:
		cur_eq_mode = 2;
		break;
	case WIDGET_ID_IDC_SETTING_EQ_MODE_JAZZ:
		cur_eq_mode = 3;
		break;
	case WIDGET_ID_IDC_SETTING_EQ_MODE_CLASSICAL:
		cur_eq_mode = 4;
		break;
	case WIDGET_ID_IDC_SETTING_EQ_MODE_VOCAL:
		cur_eq_mode = 5;
		break;
	case WIDGET_ID_IDC_SETTING_EQ_MODE_CUSTOMER:
		cur_eq_mode = 6;
		break;
	default:
		break;
	}
	change_opt_eq_mode(cur_eq_mode);
}

static void __action_slider_on_click(void *flowState, lv_event_t * e)
{
	int idx = FLOW_USER_DATA_EXTRA(e->user_data);
	g_cur_slider_index = idx;
}

void action_setting_eq_mode_on_click(void *flowState, lv_event_t * e)
{
	int id = FLOW_USER_DATA_ID(e->user_data);
	int group = FLOW_USER_DATA_EXTRA(e->user_data);
	if (group == 11 && id == WIDGET_ID_IDC_EQ_MODE_SWITCH) {
		change_group_to_g_switch();
		__action_switch_on_click(flowState, e);
	} else if (group == 12) {
		change_group_to_g_opt();
		__action_opt_on_click(flowState, e);
	} else if (group == 13 && id == WIDGET_ID_IDC_SETTING_EQ_MODE_BACK) {
		action_transfer_session_all(SCREEN_ID_IDD_SETTING_AUDIO);
		action_set_screen_load_args(SCREEN_ID_IDD_SETTING_AUDIO, ScreenArgs("opacity", g_bg_opacity));
		return action_replace_screen(SCREEN_ID_IDD_SETTING_AUDIO, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (group >= 0 && group < 10) {
		change_group_to_g_slider();
		__action_slider_on_click(flowState, e);
	}
}

void action_setting_eq_mode_on_value_changed(void *flowState, lv_event_t * e)
{
	int id = FLOW_USER_DATA_ID(e->user_data);
	int idx = FLOW_USER_DATA_EXTRA(e->user_data);
	g_cur_slider_index = idx;
	int gain = lv_slider_get_value(action_get_obj(id));
	change_gain(gain);
}
#else
void action_setting_eq_mode_on_click(void *flowState, lv_event_t * e) { }
void action_setting_eq_mode_on_key(void *flowState, lv_event_t * e) { }
void action_setting_eq_mode_on_screen_load(void *flowState, lv_event_t * e) { }
void action_setting_eq_mode_on_screen_unload(void *flowState, lv_event_t * e) { }
void action_setting_eq_mode_on_value_changed(void *flowState, lv_event_t * e) { }
#endif
