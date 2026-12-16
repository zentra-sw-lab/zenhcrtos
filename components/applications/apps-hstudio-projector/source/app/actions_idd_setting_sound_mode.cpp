#include "screens.h"
#include "actions.h"
#ifdef CONFIG_ENABLE_SCREEN_ID_IDD_SETTING_SOUND_MODE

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

static HSVC::AudioPropertyApi *g_setting_audio;
static lv_group_t *g_group;
static int32_t g_sound_mode_objs[] = {
	WIDGET_ID_IDC_SETTING_SOUND_MODE_STANDARD,
	WIDGET_ID_IDC_SETTING_SOUND_MODE_MUSIC,
	WIDGET_ID_IDC_SETTING_SOUND_MODE_MOVIE,
	WIDGET_ID_IDC_SETTING_SOUND_MODE_SPORTS,
	WIDGET_ID_IDC_SETTING_SOUND_MODE_USER,
	WIDGET_ID_IDC_SETTING_SOUND_MODE_OFF
};
static int32_t g_bg_opacity = 255;
static int g_init_focused = 1;
static int g_userbass;
static int g_usertreble;
static void init_display_items(void)
{
	if (!g_group)
		g_group = action_lv_group_create(g_sound_mode_objs, ACTION_ARRAY_SIZE(g_sound_mode_objs));
	action_input_set_group(g_group);
	lv_obj_set_style_bg_opa(action_get_obj(WIDGET_ID_IDD_SETTING_SOUND_MODE), (g_bg_opacity < 128 ? 0 : g_bg_opacity), 0);
}

static void __action_on_screen_load_main(const ScreenArgs &args, void *flowState, lv_event_t *e)
{
	g_bg_opacity = 255;
	args.Pop("opacity", g_bg_opacity);

	if (!g_setting_audio)
		g_setting_audio = new HSVC::AudioPropertyApi();
	
	init_display_items();
	if (g_init_focused == 1) {
		idv_struct_setting_dataValue setting_data = flow::getGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_SETTING_DATA);
		if (setting_data.sound_mode() == -1)
			action_lv_group_focus(WIDGET_ID_IDC_SETTING_SOUND_MODE_OFF);
		else
			action_lv_group_focus(g_sound_mode_objs[setting_data.sound_mode()]);
		g_init_focused = 0;
	}
}

void action_setting_sound_mode_on_screen_load(void *flowState, lv_event_t *e)
{
	action_exec_screen_load(__action_on_screen_load_main, flowState, e);
}

void action_setting_sound_mode_on_key(void *flowState, lv_event_t *e)
{
	uint32_t key = action_key_event_get_key(e);
	if (key == HVK_UP) {
		action_lv_group_focus_prev(g_group);
	} else if (key == HVK_DOWN) {
		action_lv_group_focus_next(g_group);
	} else if (key == HVK_ESCAPE) {
		action_transfer_session_all(SCREEN_ID_IDD_SETTING_AUDIO);
		action_set_screen_load_args(SCREEN_ID_IDD_SETTING_AUDIO, ScreenArgs("opacity", g_bg_opacity));
		return action_replace_screen(SCREEN_ID_IDD_SETTING_AUDIO, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (key == HVK_LEFT) {
		/* TODO */
	} else if (key == HVK_RIGHT) {
		/* TODO */
	} else if (key == HVK_MENU) {
		action_transfer_session_all(SCREEN_ID_IDD_SOURCE);
		return action_replace_screen(SCREEN_ID_IDD_SOURCE, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (key == ACTION_TIMER_USER_EVENT_SETTING_MENU_EXIT) {
		return action_pop_screen(LV_SCR_LOAD_ANIM_NONE, 0, 0);
	}
}

void action_setting_sound_mode_on_click(void *flowState, lv_event_t *e)
{
	int id = FLOW_USER_DATA_ID(e->user_data);
	int group = FLOW_USER_DATA_EXTRA(e->user_data);
	idv_struct_setting_dataValue setting_data = flow::getGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_SETTING_DATA);
	action_lv_group_focus(id);
	if (id == WIDGET_ID_IDC_SETTING_SOUND_MODE_OFF) {
		g_setting_audio->SetAudioOutputTwoToneOnOff(0);
		setting_data.sound_mode(-1);
		setting_data.bass(0);
		setting_data.treble(0);
	} else {
		g_setting_audio->SetAudioOutputTwoToneOnOff(1);
		HsvcPropertyTwoToneParam twoToneParam = { 0 };
		switch (id) {
		case WIDGET_ID_IDC_SETTING_SOUND_MODE_STANDARD: {
			twoToneParam.mode = 0;
			twoToneParam.treble = 0;
			twoToneParam.bass = 0;
			break;
		}
		case WIDGET_ID_IDC_SETTING_SOUND_MODE_MUSIC: {
			twoToneParam.mode = 1;
			twoToneParam.treble = 5;
			twoToneParam.bass = -5;
			break;
		}
		case WIDGET_ID_IDC_SETTING_SOUND_MODE_MOVIE: {
			twoToneParam.mode = 2;
			twoToneParam.treble = 6;
			twoToneParam.bass = 5;
			break;
		}
		case WIDGET_ID_IDC_SETTING_SOUND_MODE_SPORTS: {
			twoToneParam.mode = 3;
			twoToneParam.treble = -3;
			twoToneParam.bass = -3;
			break;
		}
		case WIDGET_ID_IDC_SETTING_SOUND_MODE_USER: {
			twoToneParam.mode = 4;
			std::vector<char> n;
			if (g_setting_audio->GetProperty("TwoToneParam", n) == -1) {
				printf("GetProperty failed!\r\n");
				twoToneParam.treble = g_usertreble = 0;
				twoToneParam.bass = g_userbass = 0;
			} else {
				twoToneParam.treble = g_usertreble = ((HsvcPropertyTwoToneParam *)(n.data()))->treble;
				twoToneParam.bass = g_userbass =((HsvcPropertyTwoToneParam *)(n.data()))->bass;
			}
			break;
		}
		default:
			break;
		}
		setting_data.sound_mode(twoToneParam.mode);
		setting_data.bass(twoToneParam.bass);
		setting_data.treble(twoToneParam.treble);
		g_setting_audio->SetAudioOutputTwoToneParam(twoToneParam);
	}
	action_transfer_session_all(SCREEN_ID_IDD_SETTING_AUDIO);
	action_set_screen_load_args(SCREEN_ID_IDD_SETTING_AUDIO, ScreenArgs("opacity", g_bg_opacity));
	return action_replace_screen(SCREEN_ID_IDD_SETTING_AUDIO, LV_SCR_LOAD_ANIM_NONE, 0, 0);
}

void action_setting_sound_mode_on_screen_unload(void *flowState, lv_event_t *e)
{
	delete g_setting_audio;
	g_setting_audio = NULL;
}
#else
void action_setting_sound_mode_on_click(void *flowState, lv_event_t * e) { }
void action_setting_sound_mode_on_key(void *flowState, lv_event_t * e) { }
void action_setting_sound_mode_on_screen_load(void *flowState, lv_event_t * e) { }
void action_setting_sound_mode_on_screen_unload(void *flowState, lv_event_t * e) { }
#endif
