#include "screens.h"
#include "actions.h"
#ifdef CONFIG_ENABLE_SCREEN_ID_IDD_SETTING_IMAGE_MODE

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
#include "actions_public.hpp"
#include "actions_public_resource_id.h"

static lv_group_t *g_group;
static int32_t g_image_mode_objs[] = {
	WIDGET_ID_IDC_SETTING_IMAGE_MODE_STANDARD,
	WIDGET_ID_IDC_SETTING_IMAGE_MODE_DYNAMIC,
	WIDGET_ID_IDC_SETTING_IMAGE_MODE_MILD,
	WIDGET_ID_IDC_SETTING_IMAGE_MODE_USER
};

static int32_t g_bg_opacity = 255;

static HSVC::DisplayPropertyApi *g_dis_prop = nullptr;

#define DISPLAY_PARAM_BACKUP_SIZE 5 
static int g_user_dis_bak[DISPLAY_PARAM_BACKUP_SIZE] = {0};

static void init_display_items(void)
{
	if (!g_group)
		g_group = action_lv_group_create(g_image_mode_objs, ACTION_ARRAY_SIZE(g_image_mode_objs));
	action_input_set_group(g_group);
	lv_obj_set_style_bg_opa(action_get_obj(WIDGET_ID_IDD_SETTING_IMAGE_MODE), (g_bg_opacity < 128 ? 0 : g_bg_opacity), 0);
}

static void __action_on_screen_load_main(const ScreenArgs &args, void *flowState, lv_event_t *e)
{
	g_bg_opacity = 255;
	args.Pop("opacity", g_bg_opacity);

	if (g_dis_prop == nullptr)
		g_dis_prop = new HSVC::DisplayPropertyApi();

	init_display_items();

	idv_struct_setting_dataValue setting_data = flow::getGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_SETTING_DATA);
	g_user_dis_bak[0] = setting_data.image_mode();
	g_user_dis_bak[1] = setting_data.contrast();
	g_user_dis_bak[2] = setting_data.brightness();
	g_user_dis_bak[3] = setting_data.color();
	g_user_dis_bak[4] = setting_data.sharpness();

	if (setting_data.image_mode() == -1)
		action_lv_group_focus(g_image_mode_objs[ACTION_ARRAY_SIZE(g_image_mode_objs)-1]);
	else
		action_lv_group_focus(g_image_mode_objs[setting_data.image_mode()]);
}

void action_setting_image_mode_on_screen_load(void *flowState, lv_event_t *e)
{
	action_exec_screen_load(__action_on_screen_load_main, flowState, e);
}


static void __action_change_image_mode(int image_mode, bool is_ok)
{
	idv_struct_setting_dataValue setting_data = flow::getGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_SETTING_DATA);
	Request request;
	int contrast = setting_data.user_contrast();
	int brightness = setting_data.user_brightness();
	int color = setting_data.user_color();;
	int sharpness = setting_data.user_sharpness();

	if (image_mode < 0 || image_mode > 3)
		return;

	int display_param[][4] = {
		{ 50, 50, 50, 5 }, //Standard
		{ 60, 49, 60, 5 }, //Dynamic
		{ 45, 50, 45, 4 }, //Mild
		{ contrast, brightness, color, sharpness }, //User
	};

	if (HSVC_CHIP_ID_HC17XX == actions_get_chip_id()) {
		display_param[0][3] = 0; //Standard sharpness
		display_param[1][3] = 2; //Dynamic sharpness
		display_param[2][3] = 1; //Mild sharpness
	}
	
	if(is_ok) {
		setting_data.image_mode(image_mode);
		setting_data.contrast(display_param[image_mode][0]);
		setting_data.brightness(display_param[image_mode][1]);
		setting_data.color(display_param[image_mode][2]);
		setting_data.sharpness(display_param[image_mode][3]);

	}

	g_dis_prop->SetDisplayMode((unsigned char)image_mode);
	g_dis_prop->SetDisplayContrast((unsigned char)display_param[image_mode][0]);
	g_dis_prop->SetDisplayBrightness((unsigned char)display_param[image_mode][1]);
	g_dis_prop->SetDisplayColor((unsigned char)display_param[image_mode][2]);
	g_dis_prop->SetDisplaySharpness((unsigned char)display_param[image_mode][3]);
}

static void __action_setting_image_mode_backspace(void)
{
	g_dis_prop->SetDisplayMode((unsigned char)g_user_dis_bak[0]);
	g_dis_prop->SetDisplayContrast((unsigned char)g_user_dis_bak[1]);
	g_dis_prop->SetDisplayBrightness((unsigned char)g_user_dis_bak[2]);
	g_dis_prop->SetDisplayColor((unsigned char)g_user_dis_bak[3]);
	g_dis_prop->SetDisplaySharpness((unsigned char)g_user_dis_bak[4]);
}

void action_setting_image_mode_on_key(void *flowState, lv_event_t *e)
{
	unsigned int i = 0;
	uint32_t key = action_key_event_get_key(e);
	if (key == HVK_UP || key == HVK_LEFT) {
		action_lv_group_focus_prev(g_group);
		for (i; i < ACTION_ARRAY_SIZE(g_image_mode_objs); i++) {
			if (action_get_obj(g_image_mode_objs[i]) == lv_group_get_focused(g_group)) {
				break;
			}
		}
		__action_change_image_mode(i, false);
	} else if (key == HVK_DOWN || key == HVK_RIGHT) {
		action_lv_group_focus_next(g_group);
		for (i; i < ACTION_ARRAY_SIZE(g_image_mode_objs); i++) {
			if (action_get_obj(g_image_mode_objs[i]) == lv_group_get_focused(g_group)) {
				break;
			}
		}
		__action_change_image_mode(i, false);
	} else if (key == HVK_ESCAPE) {
		__action_setting_image_mode_backspace();
		action_transfer_session_all(SCREEN_ID_IDD_SETTING_VIDEO);
		action_set_screen_load_args(SCREEN_ID_IDD_SETTING_VIDEO, ScreenArgs("opacity", g_bg_opacity));
		return action_replace_screen(SCREEN_ID_IDD_SETTING_VIDEO, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (key == HVK_MENU) {
		__action_setting_image_mode_backspace();
		action_transfer_session_all(SCREEN_ID_IDD_SOURCE);
		return action_replace_screen(SCREEN_ID_IDD_SOURCE, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (key == ACTION_TIMER_USER_EVENT_SETTING_MENU_EXIT) {
		return action_pop_screen(LV_SCR_LOAD_ANIM_NONE, 0, 0);
	}
}

void action_setting_image_mode_on_click(void *flowState, lv_event_t *e)
{
	int id = FLOW_USER_DATA_ID(e->user_data);
	int group = FLOW_USER_DATA_EXTRA(e->user_data);
	
	action_lv_group_focus(id);
	int mode = 0;
	switch (id) {
	case WIDGET_ID_IDC_SETTING_IMAGE_MODE_STANDARD:
		mode = 0;
		break;
	case WIDGET_ID_IDC_SETTING_IMAGE_MODE_DYNAMIC:
		mode = 1;
		break;
	case WIDGET_ID_IDC_SETTING_IMAGE_MODE_MILD:
		mode = 2;
		break;
	case WIDGET_ID_IDC_SETTING_IMAGE_MODE_USER:
		mode = 3;
		break;
	default:
		mode = 0;
		break;
	}
	__action_change_image_mode(mode, true);
	action_transfer_session_all(SCREEN_ID_IDD_SETTING_VIDEO);
	action_set_screen_load_args(SCREEN_ID_IDD_SETTING_VIDEO, ScreenArgs("opacity", g_bg_opacity));
	return action_replace_screen(SCREEN_ID_IDD_SETTING_VIDEO, LV_SCR_LOAD_ANIM_NONE, 0, 0);
}

void action_setting_image_mode_on_screen_unload(void *flowState, lv_event_t * e)
{
	action_lv_group_delete(&g_group);
}
#else
void action_setting_image_mode_on_click(void *flowState, lv_event_t * e) { }
void action_setting_image_mode_on_key(void *flowState, lv_event_t * e) { }
void action_setting_image_mode_on_screen_load(void *flowState, lv_event_t * e) { }
void action_setting_image_mode_on_screen_unload(void *flowState, lv_event_t * e) { }
#endif
