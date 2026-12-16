#include "screens.h"
#include "actions.h"
#ifdef CONFIG_ENABLE_SCREEN_ID_IDD_FACTORY_IMAGE_SETTING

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

static lv_group_t *g_group;
static int32_t g_factory_image_setting_objs[] = {
    WIDGET_ID_IDC_FACTORY_SETTING_IMAGE_MODE,
    WIDGET_ID_IDC_FACTORY_SETTING_IMAGE_CONTRAST,
    WIDGET_ID_IDC_FACTORY_SETTING_IMAGE_BRIGHTNESS,
    WIDGET_ID_IDC_FACTORY_SETTING_IMAGE_COLOR,
    WIDGET_ID_IDC_FACTORY_SETTING_IMAGE_SHARPNESS,
    WIDGET_ID_IDC_FACTORY_SETTING_IMAGE_COLOR_TEMPERATURE,
};

static void update_factory_video_data_display(void)
{
	HSVC::DisplayPropertyApi g_display_prop_api;
	idv_struct_factory_setting_dataValue factory_data = flow::getGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_FACTORY_SETTING_DATA);
	factory_data.image_mode((int)g_display_prop_api.GetDisplayFactoryVideoMode(factory_data.channel()));
	factory_data.contrast((int)g_display_prop_api.GetDisplayFactoryVideoContrast(factory_data.channel()));
	factory_data.brightness((int)g_display_prop_api.GetDisplayFactoryVideoBrightness(factory_data.channel()));
	factory_data.color((int)g_display_prop_api.GetDisplayFactoryVideoColor(factory_data.channel()));
	factory_data.sharpness((int)g_display_prop_api.GetDisplayFactoryVideoSharpness(factory_data.channel()));
	factory_data.color_temperature((int)g_display_prop_api.GetDisplayFactoryVideoColorTemp(factory_data.channel()));

}

static void init_display_items(void)
{
	if (!g_group)
		g_group = action_lv_group_create(g_factory_image_setting_objs, ACTION_ARRAY_SIZE(g_factory_image_setting_objs));
	action_input_set_group(g_group);
}

static void __action_on_screen_load_main(const ScreenArgs &args, void *flowState, lv_event_t *e)
{

	init_display_items();
	update_factory_video_data_display();
}

void action_factory_image_setting_on_screen_load(void *flowState, lv_event_t *e)
{
	action_exec_screen_load(__action_on_screen_load_main, flowState, e);
}

void action_factory_image_setting_on_key(void *flowState, lv_event_t *e)
{
	uint32_t key = action_key_event_get_key(e);
	if (key == HVK_UP) {
		action_lv_group_focus_prev(g_group);
	} else if (key == HVK_DOWN) {
		action_lv_group_focus_next(g_group);
	} else if (key == HVK_ESCAPE) {
		action_transfer_session_all(SCREEN_ID_IDD_FACTORY);
		return action_replace_screen(SCREEN_ID_IDD_FACTORY, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	}
}

void action_factory_image_setting_on_click(void *flowState, lv_event_t *e)
{
	int id = FLOW_USER_DATA_ID(e->user_data);
	action_lv_group_focus(id);
	if (id == WIDGET_ID_IDC_FACTORY_SETTING_IMAGE_RETURN) {
		action_transfer_session_all(SCREEN_ID_IDD_FACTORY);
		return action_replace_screen(SCREEN_ID_IDD_FACTORY, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (id == WIDGET_ID_IDC_FACTORY_SETTING_IMAGE_MODE) {
		action_transfer_session_all(SCREEN_ID_IDD_FACTORY_IMAGE_MODE);
		return action_replace_screen(SCREEN_ID_IDD_FACTORY_IMAGE_MODE, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (id == WIDGET_ID_IDC_FACTORY_SETTING_IMAGE_CONTRAST) {
		action_transfer_session_all(SCREEN_ID_IDD_SETTING_SLIDER);
		ScreenArgs args;
		args.Push("factory_contrast", (int)SCREEN_ID_IDD_FACTORY_IMAGE_SETTING);
		args.Push("opacity", 100);
		action_set_screen_load_args(SCREEN_ID_IDD_SETTING_SLIDER, args);
		return action_replace_screen(SCREEN_ID_IDD_SETTING_SLIDER, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (id == WIDGET_ID_IDC_FACTORY_SETTING_IMAGE_BRIGHTNESS) {
		action_transfer_session_all(SCREEN_ID_IDD_SETTING_SLIDER);
		ScreenArgs args;
		args.Push("factory_brightness", (int)SCREEN_ID_IDD_FACTORY_IMAGE_SETTING);
		args.Push("opacity", 100);
		action_set_screen_load_args(SCREEN_ID_IDD_SETTING_SLIDER, args);
		return action_replace_screen(SCREEN_ID_IDD_SETTING_SLIDER, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (id == WIDGET_ID_IDC_FACTORY_SETTING_IMAGE_COLOR) {
		action_transfer_session_all(SCREEN_ID_IDD_SETTING_SLIDER);
		ScreenArgs args;
		args.Push("factory_color", (int)SCREEN_ID_IDD_FACTORY_IMAGE_SETTING);
		args.Push("opacity", 100);
		action_set_screen_load_args(SCREEN_ID_IDD_SETTING_SLIDER, args);
		return action_replace_screen(SCREEN_ID_IDD_SETTING_SLIDER, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (id == WIDGET_ID_IDC_FACTORY_SETTING_IMAGE_SHARPNESS) {
		action_transfer_session_all(SCREEN_ID_IDD_SETTING_SLIDER);
		ScreenArgs args;
		args.Push("factory_sharpness", (int)SCREEN_ID_IDD_FACTORY_IMAGE_SETTING);
		args.Push("opacity", 100);
		action_set_screen_load_args(SCREEN_ID_IDD_SETTING_SLIDER, args);
		return action_replace_screen(SCREEN_ID_IDD_SETTING_SLIDER, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (id == WIDGET_ID_IDC_FACTORY_SETTING_IMAGE_COLOR_TEMPERATURE) {
		action_transfer_session_all(SCREEN_ID_IDD_FACTORY_IMAGE_COLOR_TEMP);
		return action_replace_screen(SCREEN_ID_IDD_FACTORY_IMAGE_COLOR_TEMP, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	}
}

void action_factory_image_setting_on_screen_unload(void *flowState, lv_event_t *e)
{
}
#else
void action_factory_image_setting_on_click(void *flowState, lv_event_t * e) { }
void action_factory_image_setting_on_key(void *flowState, lv_event_t * e) { }
void action_factory_image_setting_on_screen_load(void *flowState, lv_event_t * e) { }
void action_factory_image_setting_on_screen_unload(void *flowState, lv_event_t * e) { }
#endif
