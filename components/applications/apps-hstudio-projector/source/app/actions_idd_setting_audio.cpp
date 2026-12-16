#include "screens.h"
#include "actions.h"
#ifdef CONFIG_ENABLE_SCREEN_ID_IDD_SETTING_AUDIO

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

#define ACTION_USER_EVENT_LOAD_SETTING_DATA                ACTION_USER_EVENT(SCREEN_ID_IDD_SETTING_AUDIO, 0)

static lv_group_t *g_group;
static int g_eq_on_off; //1--enable 0--disable
static int g_twotone_onoff;//1--enable 0--disable
static int g_eqmode;
static int g_sound_mode;
static int g_bass;
static int g_treble;
static int g_output_format;
static int g_output_device;
static int g_audio_track;
static int g_balance;
static int32_t g_setting_audio_objs[] = {
	WIDGET_ID_IDC_SETTING_AUDIO_TAB_AUDIO,
	WIDGET_ID_IDC_SETTING_AUDIO_MODE,
	WIDGET_ID_IDC_SETTING_AUDIO_TREBLE,
	WIDGET_ID_IDC_SETTING_AUDIO_BASS,
	WIDGET_ID_IDC_SETTING_AUDIO_BALANCE,
	WIDGET_ID_IDC_SETTING_AUDIO_EQ_MODE,
	WIDGET_ID_IDC_SETTING_AUDIO_OUTPUT,
	WIDGET_ID_IDC_SETTING_AUDIO_DIGITAL_MODE,
	WIDGET_ID_IDC_SETTING_AUDIO_TRACK,
	WIDGET_ID_IDC_SETTING_AUDIO_VOLUME
};
static int32_t g_bg_opacity = 255;
static unsigned int output_dev_to_id(unsigned int device)
{
	if (7 & device == (1 << 0)) {
		return 0;
	} else if (7 & device == (1 << 1)) {
		return 1;
	} else if (7 & device == (1 << 2)) {
		return 2;
	} else {
		return -1;
	}
}

static unsigned int digital_format_to_id(unsigned int mode)
{
	switch (mode) {
	case HSVC_PROPERTY_AUDIO_DIGITAL_OUTPUT_FORMAT_RAW:
		return 0;
	case HSVC_PROPERTY_AUDIO_DIGITAL_OUTPUT_FORMAT_PCM:
		return 1;
	default:
		return 0;
	}
}

static void __action_setting_audio_on_init(void)
{
	HSVC::AudioPropertyApi audio_prop_api;
	g_twotone_onoff = (unsigned int)audio_prop_api.GetAudioOutputTwoToneOnOff();
	if (g_twotone_onoff == 0) {
		g_sound_mode = -1;
	}
	else if (g_twotone_onoff == 1) {
		HsvcPropertyTwoToneParam twoToneParam = { 0 };
		audio_prop_api.GetAudioOutputTwoToneParam(twoToneParam);
		g_sound_mode = twoToneParam.mode;
		g_bass = twoToneParam.bass;
		g_treble = twoToneParam.treble;
	}

	g_eq_on_off = (unsigned int)audio_prop_api.GetAudioOutputEqOnOff();
	if (g_eq_on_off == 1) {
		g_eqmode = (unsigned int)audio_prop_api.GetAudioOutputEqMode();
	}

	g_output_format = digital_format_to_id((unsigned int)audio_prop_api.GetAudioDigitalOutputFormat());
	g_output_device = output_dev_to_id((unsigned int)audio_prop_api.GetAudioOutputDevice());
	g_audio_track = (unsigned int)audio_prop_api.GetAudioOutputDuplicateMode();
	g_balance = audio_prop_api.GetAudioOutputLrBalanceParam();

	action_input_user_event(ACTION_USER_EVENT_LOAD_SETTING_DATA);
}

static void init_display_items(void)
{
	if (!g_group)
		g_group = action_lv_group_create(g_setting_audio_objs, ACTION_ARRAY_SIZE(g_setting_audio_objs));
	lv_obj_set_style_bg_opa(action_get_obj(WIDGET_ID_IDC_SETTING_AUDIO_CONTAINER_MAIN), g_bg_opacity, 0);
	action_input_set_group(g_group);
}

static void __action_on_screen_load_main(const ScreenArgs &args, void *flowState, lv_event_t * e)
{
	g_bg_opacity = 255;
	args.Pop("opacity", g_bg_opacity);

	init_display_items();
	static int g_initialized = [&]() {
		__action_setting_audio_on_init();
		return 0;
	} ();
}

void action_setting_audio_on_screen_load(void *flowState, lv_event_t * e)
{
	action_exec_screen_load(__action_on_screen_load_main, flowState, e);
}

static void update_setting_data_display(void)
{
	idv_struct_setting_dataValue setting_data = flow::getGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_SETTING_DATA);
	setting_data.eq_on_off(g_eq_on_off);
	setting_data.eq_mode(g_eqmode);
	setting_data.sound_mode(g_sound_mode);
	setting_data.bass(g_bass);
	setting_data.treble(g_treble);
	setting_data.digital_output(g_output_format);
	setting_data.output_device(g_output_device);
	setting_data.audio_track(g_audio_track);
	setting_data.balance(g_balance);
}

void action_setting_audio_on_key(void *flowState, lv_event_t * e)
{
	uint32_t key = action_key_event_get_key(e);
	if (key == HVK_UP) {
		action_lv_group_focus_prev(g_group);
	} else if (key == HVK_DOWN) {
		action_lv_group_focus_next(g_group);
	} else if (key == HVK_ESCAPE || key == ACTION_TIMER_USER_EVENT_SETTING_MENU_EXIT) {
		if (key == HVK_ESCAPE && lv_group_get_focused(g_group) != action_get_obj(WIDGET_ID_IDC_SETTING_AUDIO_TAB_AUDIO)) {
			return action_lv_group_focus(WIDGET_ID_IDC_SETTING_AUDIO_TAB_AUDIO);
		}
		action_lv_group_focus(g_setting_audio_objs[0]);
		return action_pop_screen(LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (key == HVK_LEFT) {
		if (lv_group_get_focused(g_group) == action_get_obj(WIDGET_ID_IDC_SETTING_AUDIO_TAB_AUDIO)) {
			action_transfer_session_all(SCREEN_ID_IDD_SETTING_VIDEO);
			action_set_screen_load_args(SCREEN_ID_IDD_SETTING_VIDEO, ScreenArgs("opacity", g_bg_opacity));
			return action_replace_screen(SCREEN_ID_IDD_SETTING_VIDEO, LV_SCR_LOAD_ANIM_NONE, 0, 0);
		} else if (lv_group_get_focused(g_group) == action_get_obj(WIDGET_ID_IDC_SETTING_AUDIO_VOLUME)) {
			uint32_t volume_key = HVK_V_DOWN;
			lv_event_send(action_get_obj(WIDGET_ID_IDD_TOP), LV_EVENT_KEY, (void *)&volume_key);
		}
	} else if (key == HVK_RIGHT) {
		if (lv_group_get_focused(g_group) == action_get_obj(WIDGET_ID_IDC_SETTING_AUDIO_TAB_AUDIO)) {
			action_transfer_session_all(SCREEN_ID_IDD_SETTING_SYSTEM);
			action_set_screen_load_args(SCREEN_ID_IDD_SETTING_SYSTEM, ScreenArgs("opacity", g_bg_opacity));
			return action_replace_screen(SCREEN_ID_IDD_SETTING_SYSTEM, LV_SCR_LOAD_ANIM_NONE, 0, 0);
		} else if (lv_group_get_focused(g_group) == action_get_obj(WIDGET_ID_IDC_SETTING_AUDIO_VOLUME)) {
			uint32_t volume_key = HVK_V_UP;
			lv_event_send(action_get_obj(WIDGET_ID_IDD_TOP), LV_EVENT_KEY, (void *)&volume_key);
		}
	} else if (key == HVK_MENU) {
		action_transfer_session_all(SCREEN_ID_IDD_SOURCE);
		action_lv_group_focus(g_setting_audio_objs[0]);
		return action_replace_screen(SCREEN_ID_IDD_SOURCE, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (key == ACTION_USER_EVENT_LOAD_SETTING_DATA) {
		update_setting_data_display();
	}
}

void action_setting_audio_on_click(void *flowState, lv_event_t * e)
{
	int id = FLOW_USER_DATA_ID(e->user_data);
	int group = FLOW_USER_DATA_EXTRA(e->user_data);
	if (id == WIDGET_ID_IDC_SETTING_AUDIO_RETURN || group == 3) {
		action_lv_group_delete(&g_group);
		return action_pop_screen(LV_SCR_LOAD_ANIM_NONE, 0, 0);
	}
	ScreenArgs args("opacity", g_bg_opacity);
	if (group == 2 || id == WIDGET_ID_IDC_SETTING_AUDIO_TAB_AUDIO && group == 1)
		action_lv_group_focus(id);
	if (id == WIDGET_ID_IDC_SETTING_AUDIO_MODE) {
		action_transfer_session_all(SCREEN_ID_IDD_SETTING_SOUND_MODE);
		action_set_screen_load_args(SCREEN_ID_IDD_SETTING_SOUND_MODE, args);
		return action_replace_screen(SCREEN_ID_IDD_SETTING_SOUND_MODE, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (id == WIDGET_ID_IDC_SETTING_AUDIO_TREBLE) {
		args.Push("treble", (int)SCREEN_ID_IDD_SETTING_AUDIO);
		action_transfer_session_all(SCREEN_ID_IDD_SETTING_SLIDER);
		action_set_screen_load_args(SCREEN_ID_IDD_SETTING_SLIDER, args);
		return action_replace_screen(SCREEN_ID_IDD_SETTING_SLIDER, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (id == WIDGET_ID_IDC_SETTING_AUDIO_BASS) {
		args.Push("bass", (int)SCREEN_ID_IDD_SETTING_AUDIO);
		action_transfer_session_all(SCREEN_ID_IDD_SETTING_SLIDER);
		action_set_screen_load_args(SCREEN_ID_IDD_SETTING_SLIDER, args);
		return action_replace_screen(SCREEN_ID_IDD_SETTING_SLIDER, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (id == WIDGET_ID_IDC_SETTING_AUDIO_BALANCE) {
		args.Push("balance", (int)SCREEN_ID_IDD_SETTING_AUDIO);
		action_transfer_session_all(SCREEN_ID_IDD_SETTING_SLIDER);
		action_set_screen_load_args(SCREEN_ID_IDD_SETTING_SLIDER, args);
		return action_replace_screen(SCREEN_ID_IDD_SETTING_SLIDER, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (id == WIDGET_ID_IDC_SETTING_AUDIO_EQ_MODE) {
		action_transfer_session_all(SCREEN_ID_IDD_SETTING_EQ_MODE);
		action_set_screen_load_args(SCREEN_ID_IDD_SETTING_EQ_MODE, args);
		return action_replace_screen(SCREEN_ID_IDD_SETTING_EQ_MODE, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (id == WIDGET_ID_IDC_SETTING_AUDIO_OUTPUT) {
		action_transfer_session_all(SCREEN_ID_IDD_SETTING_OUTPUT_MODE);
		action_set_screen_load_args(SCREEN_ID_IDD_SETTING_OUTPUT_MODE, args);
		return action_replace_screen(SCREEN_ID_IDD_SETTING_OUTPUT_MODE, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (id == WIDGET_ID_IDC_SETTING_AUDIO_DIGITAL_MODE) {
		action_transfer_session_all(SCREEN_ID_IDD_SETTING_DIGITAL_OUTPUT);
		action_set_screen_load_args(SCREEN_ID_IDD_SETTING_DIGITAL_OUTPUT, args);
		return action_replace_screen(SCREEN_ID_IDD_SETTING_DIGITAL_OUTPUT, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (id == WIDGET_ID_IDC_SETTING_AUDIO_TRACK) {
		action_transfer_session_all(SCREEN_ID_IDD_SETTING_AUDIO_TRACK);
		action_set_screen_load_args(SCREEN_ID_IDD_SETTING_AUDIO_TRACK, args);
		return action_replace_screen(SCREEN_ID_IDD_SETTING_AUDIO_TRACK, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (id == WIDGET_ID_IDC_SETTING_AUDIO_VOLUME) {
		if (lv_obj_has_flag(action_get_obj(WIDGET_ID_IDC_TOP_CONTAINER_VOLUME), LV_OBJ_FLAG_HIDDEN))
			return flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_TOP_CONTAINER_VOLUME, false);
		else
			return flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_TOP_CONTAINER_VOLUME, true);
	} else if (id == WIDGET_ID_IDC_SETTING_AUDIO_TAB_VIDEO) {
		action_lv_group_delete(&g_group);
		action_transfer_session_all(SCREEN_ID_IDD_SETTING_VIDEO);
		action_set_screen_load_args(SCREEN_ID_IDD_SETTING_VIDEO, args);
		return action_replace_screen(SCREEN_ID_IDD_SETTING_VIDEO, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (id == WIDGET_ID_IDC_SETTING_AUDIO_TAB_SYSTEM) {
		action_lv_group_delete(&g_group);
		action_transfer_session_all(SCREEN_ID_IDD_SETTING_SYSTEM);
		action_set_screen_load_args(SCREEN_ID_IDD_SETTING_SYSTEM, args);
		return action_replace_screen(SCREEN_ID_IDD_SETTING_SYSTEM, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (id == WIDGET_ID_IDC_SETTING_AUDIO_TAB_BLUETOOTH) {
		action_lv_group_delete(&g_group);
		action_transfer_session_all(SCREEN_ID_IDD_SETTING_BLUETOOTH);
		action_set_screen_load_args(SCREEN_ID_IDD_SETTING_BLUETOOTH, args);
		return action_replace_screen(SCREEN_ID_IDD_SETTING_BLUETOOTH, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (id == WIDGET_ID_IDC_SETTING_AUDIO_TAB_KEYSTONE) {
		action_lv_group_delete(&g_group);
		action_transfer_session_all(SCREEN_ID_IDD_SETTING_KEYSTONE);
		action_set_screen_load_args(SCREEN_ID_IDD_SETTING_KEYSTONE, args);
		return action_replace_screen(SCREEN_ID_IDD_SETTING_KEYSTONE, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	}
}

void action_setting_audio_on_screen_unload(void *flowState, lv_event_t * e)
{
	HSVC::AudioPropertyApi audio_prop_api;
	audio_prop_api.SaveAll();
	flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_TOP_CONTAINER_VOLUME, true);
}
#else
void action_setting_audio_on_click(void *flowState, lv_event_t * e) { }
void action_setting_audio_on_key(void *flowState, lv_event_t * e) { }
void action_setting_audio_on_screen_load(void *flowState, lv_event_t * e) { }
void action_setting_audio_on_screen_unload(void *flowState, lv_event_t * e) { }
#endif
