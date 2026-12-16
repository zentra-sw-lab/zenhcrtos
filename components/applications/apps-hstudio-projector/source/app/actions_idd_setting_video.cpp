#include "screens.h"
#include "actions.h"
#ifdef CONFIG_ENABLE_SCREEN_ID_IDD_SETTING_VIDEO

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <pthread.h>
#include <vector>
#include <getopt.h>
#include <hsvc/hsvc_api.hpp>
#include "actions_public.hpp"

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

#define ACTION_USER_EVENT_LOAD_SETTING_DATA                ACTION_USER_EVENT(SCREEN_ID_IDD_SETTING_VIDEO, 0)

static int g_img_mode;
static int g_contrast;
static int g_brightness;
static int g_color;
static int g_sharpness;
static int g_color_temperature;

static lv_group_t *g_group;
static int32_t g_setting_video_objs[] = {
	WIDGET_ID_IDC_SETTING_VIDEO_TAB_VIDEO,
	WIDGET_ID_IDC_SETTING_VIDEO_MODE,
	WIDGET_ID_IDC_SETTING_VIDEO_CONTRAST,
	WIDGET_ID_IDC_SETTING_VIDEO_BRIGHTNESS,
	WIDGET_ID_IDC_SETTING_VIDEO_COLOR,
	WIDGET_ID_IDC_SETTING_VIDEO_SHARPNESS,
	WIDGET_ID_IDC_SETTING_VIDEO_COLOR_TEMPERATURE,
};
static int32_t g_bg_opacity = 255;

static void __action_setting_video_on_init(void)
{
	HSVC::DisplayPropertyApi display_prop_api;
	g_img_mode = (int)display_prop_api.GetDisplayMode();
	g_contrast = (int)display_prop_api.GetDisplayContrast();
	g_brightness = (int)display_prop_api.GetDisplayBrightness();
	g_color = (int)display_prop_api.GetDisplayColor();
	g_sharpness = (int)display_prop_api.GetDisplaySharpness();
	g_color_temperature = (int)display_prop_api.GetDisplayColorTemp();

	action_input_user_event(ACTION_USER_EVENT_LOAD_SETTING_DATA);

	HsvcChipId chip_id;
	chip_id = actions_get_chip_id();
	if (HSVC_CHIP_ID_HC15XX == chip_id) {
		lv_obj_add_flag(action_get_obj(WIDGET_ID_IDC_SETTING_VIDEO_COLOR_TEMPERATURE), LV_OBJ_FLAG_HIDDEN);
	} else if (HSVC_CHIP_ID_HC16XX == chip_id) {
	#ifndef CONFIG_PQ_SUPPORT
		lv_obj_add_flag(action_get_obj(WIDGET_ID_IDC_SETTING_VIDEO_COLOR_TEMPERATURE), LV_OBJ_FLAG_HIDDEN);
	#endif
	}
}

static void init_display_items(void)
{
	if (!g_group)
		g_group = action_lv_group_create(g_setting_video_objs, ACTION_ARRAY_SIZE(g_setting_video_objs));
	action_input_set_group(g_group);
	lv_obj_set_style_bg_opa(action_get_obj(WIDGET_ID_IDC_SETTING_VIDEO_CONTAINER_MAIN), g_bg_opacity, 0);
}

static void __action_on_screen_load_main(const ScreenArgs &args, void *flowState, lv_event_t * e)
{
	g_bg_opacity = 255;
	args.Pop("opacity", g_bg_opacity);

	init_display_items();

	static auto once_call = [&]() {
		__action_setting_video_on_init();
		return 0;
	} ();
}

void action_setting_video_on_screen_load(void *flowState, lv_event_t * e)
{
	action_exec_screen_load(__action_on_screen_load_main, flowState, e);
}

static void update_setting_data_video_display(void)
{
	idv_struct_setting_dataValue setting_data = flow::getGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_SETTING_DATA);
	setting_data.image_mode(g_img_mode);
	setting_data.contrast(g_contrast);
	setting_data.brightness(g_brightness);
	setting_data.color(g_color);
	setting_data.sharpness(g_sharpness);
	setting_data.color_temperature(g_color_temperature);

	setting_data.user_contrast(g_contrast);
	setting_data.user_brightness(g_brightness);
	setting_data.user_color(g_color);
	setting_data.user_sharpness(g_sharpness);
}

void action_setting_video_on_key(void *flowState, lv_event_t * e)
{
	uint32_t key = action_key_event_get_key(e);
	if (key == HVK_UP) {
		action_lv_group_focus_prev(g_group);
	} else if (key == HVK_DOWN) {
		action_lv_group_focus_next(g_group);
	} else if (key == HVK_ESCAPE || key == ACTION_TIMER_USER_EVENT_SETTING_MENU_EXIT) {
		if (key == HVK_ESCAPE && lv_group_get_focused(g_group) != action_get_obj(WIDGET_ID_IDC_SETTING_VIDEO_TAB_VIDEO)) {
			return action_lv_group_focus(WIDGET_ID_IDC_SETTING_VIDEO_TAB_VIDEO);
		}
		action_lv_group_focus(g_setting_video_objs[0]);
		return action_pop_screen(LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (key == HVK_LEFT) {
		if (lv_group_get_focused(g_group) == action_get_obj(WIDGET_ID_IDC_SETTING_VIDEO_TAB_VIDEO)) {
			action_transfer_session_all(SCREEN_ID_IDD_SETTING_KEYSTONE);
			action_set_screen_load_args(SCREEN_ID_IDD_SETTING_KEYSTONE, ScreenArgs("opacity", g_bg_opacity));
			return action_replace_screen(SCREEN_ID_IDD_SETTING_KEYSTONE, LV_SCR_LOAD_ANIM_NONE, 0, 0);
		}
	} else if (key == HVK_RIGHT) {
		if (lv_group_get_focused(g_group) == action_get_obj(WIDGET_ID_IDC_SETTING_VIDEO_TAB_VIDEO)) {
			action_transfer_session_all(SCREEN_ID_IDD_SETTING_AUDIO);
			action_set_screen_load_args(SCREEN_ID_IDD_SETTING_AUDIO, ScreenArgs("opacity", g_bg_opacity));
			return action_replace_screen(SCREEN_ID_IDD_SETTING_AUDIO, LV_SCR_LOAD_ANIM_NONE, 0, 0);
		}
	} else if (key == HVK_MENU) {
		action_transfer_session_all(SCREEN_ID_IDD_SOURCE);
		action_lv_group_focus(g_setting_video_objs[0]);
		return action_replace_screen(SCREEN_ID_IDD_SOURCE, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (key == ACTION_USER_EVENT_LOAD_SETTING_DATA) {
		update_setting_data_video_display();
	}
}

void action_setting_video_on_click(void *flowState, lv_event_t * e)
{
	int id = FLOW_USER_DATA_ID(e->user_data);
	int group = FLOW_USER_DATA_EXTRA(e->user_data);
	if (id == WIDGET_ID_IDC_SETTING_VIDEO_RETURN && group == 3) {
		action_lv_group_delete(&g_group);
		return action_pop_screen(LV_SCR_LOAD_ANIM_NONE, 0, 0);
	}
	ScreenArgs args("opacity", g_bg_opacity);
	if (group == 2 || id == WIDGET_ID_IDC_SETTING_VIDEO_TAB_VIDEO && group == 1)
		action_lv_group_focus(id);
	if (id == WIDGET_ID_IDC_SETTING_VIDEO_MODE) {
		action_transfer_session_all(SCREEN_ID_IDD_SETTING_IMAGE_MODE);
		action_set_screen_load_args(SCREEN_ID_IDD_SETTING_IMAGE_MODE, args);
		return action_replace_screen(SCREEN_ID_IDD_SETTING_IMAGE_MODE, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (id == WIDGET_ID_IDC_SETTING_VIDEO_CONTRAST) {
		action_transfer_session_all(SCREEN_ID_IDD_SETTING_SLIDER);
		args.Push("contrast", (int)SCREEN_ID_IDD_SETTING_VIDEO);
		action_set_screen_load_args(SCREEN_ID_IDD_SETTING_SLIDER, args);
		return action_replace_screen(SCREEN_ID_IDD_SETTING_SLIDER, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (id == WIDGET_ID_IDC_SETTING_VIDEO_BRIGHTNESS) {
		args.Push("brightness", (int)SCREEN_ID_IDD_SETTING_VIDEO);
		action_transfer_session_all(SCREEN_ID_IDD_SETTING_SLIDER);
		action_set_screen_load_args(SCREEN_ID_IDD_SETTING_SLIDER, args);
		return action_replace_screen(SCREEN_ID_IDD_SETTING_SLIDER, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (id == WIDGET_ID_IDC_SETTING_VIDEO_COLOR) {
		args.Push("color", (int)SCREEN_ID_IDD_SETTING_VIDEO);
		action_transfer_session_all(SCREEN_ID_IDD_SETTING_SLIDER);
		action_set_screen_load_args(SCREEN_ID_IDD_SETTING_SLIDER, args);
		return action_replace_screen(SCREEN_ID_IDD_SETTING_SLIDER, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (id == WIDGET_ID_IDC_SETTING_VIDEO_SHARPNESS) {
		args.Push("sharpness", (int)SCREEN_ID_IDD_SETTING_VIDEO);
		action_transfer_session_all(SCREEN_ID_IDD_SETTING_SLIDER);
		action_set_screen_load_args(SCREEN_ID_IDD_SETTING_SLIDER, args);
		return action_replace_screen(SCREEN_ID_IDD_SETTING_SLIDER, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (id == WIDGET_ID_IDC_SETTING_VIDEO_COLOR_TEMPERATURE) {
		action_transfer_session_all(SCREEN_ID_IDD_SETTING_COLOR_TEMPERATURE);
		action_set_screen_load_args(SCREEN_ID_IDD_SETTING_COLOR_TEMPERATURE, args);
		return action_replace_screen(SCREEN_ID_IDD_SETTING_COLOR_TEMPERATURE, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (id == WIDGET_ID_IDC_SETTING_VIDEO_TAB_AUDIO) {
		action_lv_group_delete(&g_group);
		action_transfer_session_all(SCREEN_ID_IDD_SETTING_AUDIO);
		action_set_screen_load_args(SCREEN_ID_IDD_SETTING_AUDIO, args);
		return action_replace_screen(SCREEN_ID_IDD_SETTING_AUDIO, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (id == WIDGET_ID_IDC_SETTING_VIDEO_TAB_SYSTEM) {
		action_lv_group_delete(&g_group);
		action_transfer_session_all(SCREEN_ID_IDD_SETTING_SYSTEM);
		action_set_screen_load_args(SCREEN_ID_IDD_SETTING_SYSTEM, args);
		return action_replace_screen(SCREEN_ID_IDD_SETTING_SYSTEM, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (id == WIDGET_ID_IDC_SETTING_VIDEO_TAB_BLUETOOTH) {
		action_lv_group_delete(&g_group);
		action_transfer_session_all(SCREEN_ID_IDD_SETTING_BLUETOOTH);
		action_set_screen_load_args(SCREEN_ID_IDD_SETTING_BLUETOOTH, args);
		return action_replace_screen(SCREEN_ID_IDD_SETTING_BLUETOOTH, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (id == WIDGET_ID_IDC_SETTING_VIDEO_TAB_KEYSTONE) {
		action_lv_group_delete(&g_group);
		action_transfer_session_all(SCREEN_ID_IDD_SETTING_KEYSTONE);
		action_set_screen_load_args(SCREEN_ID_IDD_SETTING_KEYSTONE, args);
		return action_replace_screen(SCREEN_ID_IDD_SETTING_KEYSTONE, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	}
}

void action_setting_video_on_screen_unload(void *flowState, lv_event_t * e)
{
	HSVC::DisplayPropertyApi display_prop_api;
	display_prop_api.SaveAll();
}
#else
void action_setting_video_on_click(void *flowState, lv_event_t * e) { }
void action_setting_video_on_key(void *flowState, lv_event_t * e) { }
void action_setting_video_on_screen_load(void *flowState, lv_event_t * e) { }
void action_setting_video_on_screen_unload(void *flowState, lv_event_t * e) { }
#endif
