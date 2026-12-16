#include "screens.h"
#include "actions.h"
#ifdef CONFIG_ENABLE_SCREEN_ID_IDD_SETTING_AUDIO_TRACK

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
#include "actions_public_resource_id.h"

static lv_group_t *g_group;
static int32_t g_audio_track_objs[] = {
	WIDGET_ID_IDC_SETTING_AUDIO_TRACK_STEREO,
	WIDGET_ID_IDC_SETTING_AUDIO_TRACK_LEFT_CHANNEL,
	WIDGET_ID_IDC_SETTING_AUDIO_TRACK_RIGHT_CHANNEL,
	WIDGET_ID_IDC_SETTING_AUDIO_TRACK_MIXED_MONO
};
static int32_t g_bg_opacity = 255;
static int g_init_focused = 1;

static void init_display_items(void)
{
	if (!g_group)
		g_group = action_lv_group_create(g_audio_track_objs, ACTION_ARRAY_SIZE(g_audio_track_objs));
	lv_obj_set_style_bg_opa(action_get_obj(WIDGET_ID_IDD_SETTING_AUDIO_TRACK), (g_bg_opacity < 128 ? 0 : g_bg_opacity), 0);
	action_input_set_group(g_group);
}

static void __action_on_screen_load_main(const ScreenArgs &args, void *flowState, lv_event_t * e)
{
	g_bg_opacity = 255;
	args.Pop("opacity", g_bg_opacity);

	init_display_items();
	if (g_init_focused == 1) {
		idv_struct_setting_dataValue setting_data = flow::getGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_SETTING_DATA);
		lv_group_focus_obj(action_get_obj(g_audio_track_objs[setting_data.audio_track()]));
		g_init_focused = 0;
	}
}

void action_setting_audio_track_on_screen_load(void *flowState, lv_event_t * e)
{
	action_exec_screen_load(__action_on_screen_load_main, flowState, e);
}

void action_setting_audio_track_on_screen_unload(void *flowState, lv_event_t * e)
{
	HSVC::AudioPropertyApi audio_prop_api;
	audio_prop_api.SaveAll();
}

void action_setting_audio_track_on_key(void *flowState, lv_event_t * e)
{
	uint32_t key = action_key_event_get_key(e);
	if (key == HVK_UP) {
		action_lv_group_focus_prev(g_group);
	} else if (key == HVK_DOWN) {
		action_lv_group_focus_next(g_group);
	}else if (key == HVK_ESCAPE) {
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

void action_setting_audio_track_on_click(void *flowState, lv_event_t * e)
{
	int id = FLOW_USER_DATA_ID(e->user_data);
	int group = FLOW_USER_DATA_EXTRA(e->user_data);
	action_lv_group_focus(id);

	int mode = 0;
	switch (id) {
	case WIDGET_ID_IDC_SETTING_AUDIO_TRACK_STEREO:
		mode = 0;
		break;
	case WIDGET_ID_IDC_SETTING_AUDIO_TRACK_LEFT_CHANNEL:
		mode = 1;
		break;
	case WIDGET_ID_IDC_SETTING_AUDIO_TRACK_RIGHT_CHANNEL:
		mode = 2;
		break;
	case WIDGET_ID_IDC_SETTING_AUDIO_TRACK_MIXED_MONO:
		mode = 3;
		break;
	default:
		break;
	}
	idv_struct_setting_dataValue setting_data = flow::getGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_SETTING_DATA);
	setting_data.audio_track(mode);

	HSVC::AudioPropertyApi audio_prop_api;
	audio_prop_api.SetAudioOutputDuplicateMode(mode);

	action_transfer_session_all(SCREEN_ID_IDD_SETTING_AUDIO);
	action_set_screen_load_args(SCREEN_ID_IDD_SETTING_AUDIO, ScreenArgs("opacity", g_bg_opacity));
	return action_replace_screen(SCREEN_ID_IDD_SETTING_AUDIO, LV_SCR_LOAD_ANIM_NONE, 0, 0);
}
#else
void action_setting_audio_track_on_click(void *flowState, lv_event_t * e) { }
void action_setting_audio_track_on_key(void *flowState, lv_event_t * e) { }
void action_setting_audio_track_on_screen_load(void *flowState, lv_event_t * e) { }
void action_setting_audio_track_on_screen_unload(void *flowState, lv_event_t * e) { }
#endif
