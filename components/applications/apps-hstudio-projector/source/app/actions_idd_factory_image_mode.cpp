#include "screens.h"
#include "actions.h"
#ifdef CONFIG_ENABLE_SCREEN_ID_IDD_FACTORY_IMAGE_MODE

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <pthread.h>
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
#include "actions_public.hpp"

static lv_group_t *g_group;
static int32_t g_factory_image_mode_objs[] = {
    WIDGET_ID_IDC_FACTORY_IMAGE_MODE_STANDARD,
    WIDGET_ID_IDC_FACTORY_IMAGE_MODE_DYNAMIC,
    WIDGET_ID_IDC_FACTORY_IMAGE_MODE_MILD,
    WIDGET_ID_IDC_FACTORY_IMAGE_MODE_USER,
};

static HSVC::DisplayPropertyApi *g_dis_prop = nullptr;

static void init_display_items(void)
{
	if (!g_group)
		g_group = action_lv_group_create(g_factory_image_mode_objs, ACTION_ARRAY_SIZE(g_factory_image_mode_objs));
	action_input_set_group(g_group);
}

static void __action_on_screen_load_main(const ScreenArgs &args, void *flowState, lv_event_t *e)
{

	if (g_dis_prop == nullptr)
		g_dis_prop = new HSVC::DisplayPropertyApi();

	init_display_items();

	idv_struct_factory_setting_dataValue factory_data = flow::getGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_FACTORY_SETTING_DATA);

	if (factory_data.image_mode() == -1)
		action_lv_group_focus(g_factory_image_mode_objs[ACTION_ARRAY_SIZE(g_factory_image_mode_objs)-1]);
	else
		action_lv_group_focus(g_factory_image_mode_objs[factory_data.image_mode()]);

	init_display_items();
}

void action_factory_image_mode_on_screen_load(void *flowState, lv_event_t *e)
{
	action_exec_screen_load(__action_on_screen_load_main, flowState, e);
}

static void __action_change_image_mode(int image_mode)
{
	idv_struct_factory_setting_dataValue factory_data = flow::getGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_FACTORY_SETTING_DATA);
	Request request;

	if (image_mode < 0 || image_mode > 3)
		return;

	int display_param[][4] = {
		{ 50, 50, 50, 5 }, //Standard
		{ 60, 49, 60, 5 }, //Dynamic
		{ 45, 50, 45, 4 }, //Mild
		{ 45, 50, 45, 4 }, //User
	};

	if (HSVC_CHIP_ID_HC17XX == actions_get_chip_id()) {
		display_param[0][3] = 0; //Standard sharpness
		display_param[1][3] = 2; //Dynamic sharpness
		display_param[2][3] = 1; //Mild sharpness
		display_param[3][3] = 0; //Mild sharpness
	}
	
	HsvcPropertyDisFactoryParam params[5] = {
		{factory_data.channel(), image_mode},
		{factory_data.channel(), display_param[image_mode][0]},
		{factory_data.channel(), display_param[image_mode][1]},
		{factory_data.channel(), display_param[image_mode][2]},
		{factory_data.channel(), display_param[image_mode][3]},
	};
	factory_data.image_mode(image_mode);
	factory_data.contrast(display_param[image_mode][0]);
	factory_data.brightness(display_param[image_mode][1]);
	factory_data.color(display_param[image_mode][2]);
	factory_data.sharpness(display_param[image_mode][3]);

	g_dis_prop->SetDisplayFactoryVideoMode(params[0]);
	g_dis_prop->SetDisplayFactoryVideoContrast(params[1]);
	g_dis_prop->SetDisplayFactoryVideoBrightness(params[2]);
	g_dis_prop->SetDisplayFactoryVideoColor(params[3]);
	g_dis_prop->SetDisplayFactoryVideoSharpness(params[4]);
}

void action_factory_image_mode_on_key(void *flowState, lv_event_t *e)
{
	uint32_t key = action_key_event_get_key(e);
	if (key == HVK_UP) {
		action_lv_group_focus_prev(g_group);
	} else if (key == HVK_DOWN) {
		action_lv_group_focus_next(g_group);
	} else if (key == HVK_ESCAPE) {
		action_transfer_session_all(SCREEN_ID_IDD_FACTORY_IMAGE_SETTING);
		return action_replace_screen(SCREEN_ID_IDD_FACTORY_IMAGE_SETTING, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	}
}

void action_factory_image_mode_on_click(void *flowState, lv_event_t *e)
{
	int id = FLOW_USER_DATA_ID(e->user_data);
	int group = FLOW_USER_DATA_EXTRA(e->user_data);
	
	action_lv_group_focus(id);
	if (id == WIDGET_ID_IDC_FACTORY_IMAGE_MODE_RETURN) {
		action_transfer_session_all(SCREEN_ID_IDD_FACTORY_IMAGE_SETTING);
		return action_replace_screen(SCREEN_ID_IDD_FACTORY_IMAGE_SETTING, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	}

	int mode = 0;
	switch (id) {
	case WIDGET_ID_IDC_FACTORY_IMAGE_MODE_STANDARD:
		mode = 0;
		break;
	case WIDGET_ID_IDC_FACTORY_IMAGE_MODE_DYNAMIC:
		mode = 1;
		break;
	case WIDGET_ID_IDC_FACTORY_IMAGE_MODE_MILD:
		mode = 2;
		break;
	case WIDGET_ID_IDC_FACTORY_IMAGE_MODE_USER:
		mode = 3;
		break;
	default:
		mode = 0;
		break;
	}
	__action_change_image_mode(mode);
}

void action_factory_image_mode_on_screen_unload(void *flowState, lv_event_t *e)
{
}
#else
void action_factory_image_mode_on_click(void *flowState, lv_event_t * e) { }
void action_factory_image_mode_on_key(void *flowState, lv_event_t * e) { }
void action_factory_image_mode_on_screen_load(void *flowState, lv_event_t * e) { }
void action_factory_image_mode_on_screen_unload(void *flowState, lv_event_t * e) { }
#endif
