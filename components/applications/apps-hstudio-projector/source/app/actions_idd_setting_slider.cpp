#include "screens.h"
#include "actions.h"
#ifdef CONFIG_ENABLE_SCREEN_ID_IDD_SETTING_SLIDER

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <pthread.h>
#include <vector>
#include <hsvc/hsvc_api.hpp>
#include <getopt.h>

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

#define CONTRAST_MIN 10
#define CONTRAST_MAX 100
#define BRIGHTNESS_MIN 1
#define BRIGHTNESS_MAX 100
#define COLOR_MIN 1
#define COLOR_MAX 100
#define SHARPNESS_MIN 1
#define SHARPNESS_MAX 10
#define TREBLE_MIN -10
#define TREBLE_MAX 10
#define BASS_MIN -10
#define BASS_MAX 10
#define BALANCE_MIN -24
#define BALANCE_MAX 24
#define DELAY_MIN 0
#define DELAY_MAX 800

static HSVC::AudioPropertyApi *g_setting_audio;
static HSVC::DisplayPropertyApi *g_setting_display;
static HSVC::BtPropertyApi *g_setting_bt;
static int32_t g_previous_screen_id = 0;
static lv_group_t *g_group;
static int32_t g_setting_slider_objs[] = {
	WIDGET_ID_IDC_SETTING_SLIDER
};
static int g_slider_value = 0;
static int32_t g_bg_opacity = 255;
static int g_entry_index;
static int g_sharpness_min = SHARPNESS_MIN;
static int g_sharpness_max = SHARPNESS_MAX;
typedef enum {
	CONTRAST,
	BRIGHTNESS,
	COLOR,
	SHARPNESS,
	TREBLE,
	BASS,
	BALANCE,
	DELAY,
	FACTORY_CONTRAST,
	FACTORY_BRIGHTNESS,
	FACTORY_COLOR,
	FACTORY_SHARPNESS
} entry_type;

static void init_display_items(void)
{
	if (!g_group)
		g_group = action_lv_group_create(g_setting_slider_objs, ACTION_ARRAY_SIZE(g_setting_slider_objs));
	action_input_set_group(g_group);
	lv_obj_set_style_bg_opa(action_get_obj(WIDGET_ID_IDD_SETTING_SLIDER), (g_bg_opacity < 128 ? 0 : g_bg_opacity), 0);
}

static void update_sharpness_slider_range(void)
{
	g_sharpness_min = SHARPNESS_MIN;
	g_sharpness_max = SHARPNESS_MAX;

	if (HSVC_CHIP_ID_HC17XX == actions_get_chip_id()) {
		HSVC::DisMgrApi dis_mgr;
		uint32 count = 0;

		if (dis_mgr.GetSharpnessCount(HSVC_DIS_TYPE_HD, count) == 0 && count > 0) {
			g_sharpness_min = 0;
			g_sharpness_max = (int)count - 1;
		}
	}

	if (g_slider_value < g_sharpness_min)
		g_slider_value = g_sharpness_min;
	else if (g_slider_value > g_sharpness_max)
		g_slider_value = g_sharpness_max;

	lv_slider_set_range(action_get_obj(WIDGET_ID_IDC_SETTING_SLIDER), g_sharpness_min, g_sharpness_max);
}

static void __action_on_screen_load_main(const ScreenArgs &args, void *flowState, lv_event_t * e)
{
	g_bg_opacity = 255;
	
	idv_struct_setting_dataValue setting_data = flow::getGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_SETTING_DATA);
	idv_struct_factory_setting_dataValue factory_data = flow::getGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_FACTORY_SETTING_DATA);

	if (args.Pop("contrast", g_previous_screen_id)) {
		g_entry_index = CONTRAST;
		g_slider_value = setting_data.contrast();
		lv_slider_set_range(action_get_obj(WIDGET_ID_IDC_SETTING_SLIDER), CONTRAST_MIN, CONTRAST_MAX);
	}
	if (args.Pop("brightness", g_previous_screen_id)) {
		g_entry_index = BRIGHTNESS;
		g_slider_value = setting_data.brightness();
		lv_slider_set_range(action_get_obj(WIDGET_ID_IDC_SETTING_SLIDER), BRIGHTNESS_MIN, BRIGHTNESS_MAX);
	}
	if (args.Pop("color", g_previous_screen_id)) {
		g_entry_index = COLOR;
		g_slider_value = setting_data.color();
		lv_slider_set_range(action_get_obj(WIDGET_ID_IDC_SETTING_SLIDER), COLOR_MIN, COLOR_MAX);
	}
	if (args.Pop("sharpness", g_previous_screen_id)) {
		g_entry_index = SHARPNESS;
		g_slider_value = setting_data.sharpness();
		update_sharpness_slider_range();
	}
	if (args.Pop("treble", g_previous_screen_id)) {
		g_entry_index = TREBLE;
		g_slider_value = setting_data.treble();
		lv_slider_set_range(action_get_obj(WIDGET_ID_IDC_SETTING_SLIDER), TREBLE_MIN, TREBLE_MAX);
	}
	if (args.Pop("bass", g_previous_screen_id)) {
		g_entry_index = BASS;
		g_slider_value = setting_data.bass();
		lv_slider_set_range(action_get_obj(WIDGET_ID_IDC_SETTING_SLIDER), BASS_MIN, BASS_MAX);
	}
	if (args.Pop("balance", g_previous_screen_id)) {
		g_entry_index = BALANCE;
		g_slider_value = setting_data.balance();
		lv_slider_set_range(action_get_obj(WIDGET_ID_IDC_SETTING_SLIDER), BALANCE_MIN, BALANCE_MAX);
	}
	if (args.Pop("delay", g_previous_screen_id)) {
		g_entry_index = DELAY;
		g_slider_value = setting_data.video_delay();
		lv_slider_set_range(action_get_obj(WIDGET_ID_IDC_SETTING_SLIDER), DELAY_MIN, DELAY_MAX);
	}
	if (args.Pop("factory_contrast", g_previous_screen_id)) {
		g_entry_index = FACTORY_CONTRAST;
		g_slider_value = factory_data.contrast();
		lv_slider_set_range(action_get_obj(WIDGET_ID_IDC_SETTING_SLIDER), CONTRAST_MIN, CONTRAST_MAX);
	}
	if (args.Pop("factory_brightness", g_previous_screen_id)) {
		g_entry_index = FACTORY_BRIGHTNESS;
		g_slider_value = factory_data.brightness();
		lv_slider_set_range(action_get_obj(WIDGET_ID_IDC_SETTING_SLIDER), BRIGHTNESS_MIN, BRIGHTNESS_MAX);
	}
	if (args.Pop("factory_color", g_previous_screen_id)) {
		g_entry_index = FACTORY_COLOR;
		g_slider_value = factory_data.color();
		lv_slider_set_range(action_get_obj(WIDGET_ID_IDC_SETTING_SLIDER), COLOR_MIN, COLOR_MAX);
	}
	if (args.Pop("factory_sharpness", g_previous_screen_id)) {
		g_entry_index = FACTORY_SHARPNESS;
		g_slider_value = factory_data.sharpness();
		update_sharpness_slider_range();
	}
	args.Pop("opacity", g_bg_opacity);

	if (!g_setting_audio)
		g_setting_audio = new HSVC::AudioPropertyApi();
	if (!g_setting_display)
		g_setting_display = new HSVC::DisplayPropertyApi();
	if (!g_setting_bt)
		g_setting_bt = new HSVC::BtPropertyApi();

	init_display_items();

	static int g_initialized = [&]() {
		//default set balance on
		g_setting_audio->SetAudioOutputLrBalanceOnOff(true);
		return 0;
	} ();
	set_var_idv_slider_value(g_slider_value);
}

static void balance_param_slider_value_on_change(int value)
{
	idv_struct_setting_dataValue setting_data = flow::getGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_SETTING_DATA);
	set_var_idv_slider_value(value);
	setting_data.balance(value);
	g_setting_audio->SetAudioOutputLrBalanceParam(value);
}

static void towtone_param_slider_value_on_change(int value)
{
	idv_struct_setting_dataValue setting_data = flow::getGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_SETTING_DATA);
	HsvcPropertyTwoToneParam twoToneParam = { 0 };
	HsvcPropertyTwoToneParam twoToneParam_put = { 0 };

	if (g_entry_index == TREBLE) {
		twoToneParam.mode = setting_data.sound_mode();
		twoToneParam.bass = setting_data.bass();
		twoToneParam.treble = value;
		setting_data.treble(value);
		set_var_idv_slider_value(value);
	} else {
		twoToneParam.mode = setting_data.sound_mode();
		twoToneParam.treble = setting_data.treble();
		twoToneParam.bass = value;
		setting_data.bass(value);
		set_var_idv_slider_value(value);
	}
	twoToneParam_put = twoToneParam;
	g_setting_audio->SetAudioOutputTwoToneParam(twoToneParam);

	//save user_mode treble and bass in propertyservice in case of poweroff 
	int valueLen = sizeof(twoToneParam_put);
	if (valueLen > 0)
		g_setting_audio->PutProperty("TwoToneParam", (void *)&twoToneParam_put, valueLen);

}

static void twotone_param_on_key(uint32_t key)
{
	if (!(key == HVK_LEFT || key == HVK_DOWN || key == HVK_RIGHT || key == HVK_UP))
		return;
	idv_struct_setting_dataValue setting_data = flow::getGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_SETTING_DATA);
	int value = 0;
	if (key == HVK_LEFT || key == HVK_DOWN) { 
		if (g_entry_index == TREBLE) {
			if ((setting_data.treble() - 1) < TREBLE_MIN)
				value = TREBLE_MIN;
			else
				value = setting_data.treble() - 1;
		} else {
			if ((setting_data.bass() - 1) < BASS_MIN)
				value = BASS_MIN;
			else
				value = setting_data.bass() - 1;
		}
	} else if (key == HVK_RIGHT || key == HVK_UP) {
		if (g_entry_index == TREBLE) {
			if ((setting_data.treble() + 1) > TREBLE_MAX)
				value = TREBLE_MAX;
			else
				value = setting_data.treble() + 1;
		} else {
			if ((setting_data.bass() + 1) > BASS_MAX)
				value = BASS_MAX;
			else
				value = setting_data.bass() + 1;
		}
	}
	towtone_param_slider_value_on_change(value);		
}

static void balance_param_on_key(uint32_t key)
{
	if (!(key == HVK_LEFT || key == HVK_DOWN || key == HVK_RIGHT || key == HVK_UP))
		return;

	idv_struct_setting_dataValue setting_data = flow::getGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_SETTING_DATA);
	int lrBalanceParam = 0;
	if (key == HVK_LEFT || key == HVK_DOWN) { 
		if ((setting_data.balance() - 1) < BALANCE_MIN)
			lrBalanceParam = BALANCE_MIN;
		else 
			lrBalanceParam = setting_data.balance() - 1;
	} else if (key == HVK_RIGHT || key == HVK_UP) {
		if ((setting_data.balance() + 1) > BALANCE_MAX)
			lrBalanceParam = BALANCE_MAX;
		else 
			lrBalanceParam = setting_data.balance() + 1;
	}
	balance_param_slider_value_on_change(lrBalanceParam);		
}

static void display_param_slider_value_on_change(int value)
{
	idv_struct_setting_dataValue setting_data = flow::getGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_SETTING_DATA);
	Request	request;

	switch (g_entry_index){
	case CONTRAST:
		setting_data.contrast(value);
		setting_data.user_contrast(value);
		set_var_idv_slider_value(value);
		g_setting_display->SetDisplayContrast(value);
		break;
	case BRIGHTNESS:
		setting_data.brightness(value);
		setting_data.user_brightness(value);
		set_var_idv_slider_value(value);
		g_setting_display->SetDisplayBrightness(value);
		break;
	case COLOR:
		setting_data.color(value);
		setting_data.user_color(value);
		set_var_idv_slider_value(value);
		g_setting_display->SetDisplayColor(value);
		break;
	case SHARPNESS:
		setting_data.sharpness(value);
		setting_data.user_sharpness(value);
		set_var_idv_slider_value(value);
		g_setting_display->SetDisplaySharpness(value);
		break;
	case DELAY:
		setting_data.video_delay(value);
		set_var_idv_slider_value(value);
		g_setting_bt->SetBtVideoDelayMs(value);
		break;
	default:
		return;
	}
}

static void factory_display_param_slider_value_on_change(int value)
{
	idv_struct_factory_setting_dataValue factory_data = flow::getGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_FACTORY_SETTING_DATA);

	HsvcPropertyDisFactoryParam param = {factory_data.channel(), 0};
	switch (g_entry_index){
	case FACTORY_CONTRAST:
		factory_data.contrast(value);
		set_var_idv_slider_value(value);
		param.value = value;
		g_setting_display->SetDisplayFactoryVideoContrast(param);
		break;
	case FACTORY_BRIGHTNESS:
		factory_data.brightness(value);
		set_var_idv_slider_value(value);
		param.value = value;
		g_setting_display->SetDisplayFactoryVideoBrightness(param);
		break;
	case FACTORY_COLOR:
		factory_data.color(value);
		set_var_idv_slider_value(value);
		param.value = value;
		g_setting_display->SetDisplayFactoryVideoColor(param);
		break;
	case FACTORY_SHARPNESS:
		factory_data.sharpness(value);
		set_var_idv_slider_value(value);
		param.value = value;
		g_setting_display->SetDisplayFactoryVideoSharpness(param);
		break;
	default:
		return;
	}
}

static int slider_value_get(uint32_t key, int min, int max, int setVal)
{
	int value = 0;
	if (key == HVK_LEFT || key == HVK_DOWN) { 
		if (g_entry_index == DELAY) {
			if ((setVal - 20) < min)
				value = min;
			else
				value = setVal - 20;
		} else {
			if ((setVal - 1) < min)
				value = min;
			else
				value = setVal - 1;
		}
		
	} else if (key == HVK_RIGHT || key == HVK_UP) {
		if (g_entry_index == DELAY) {
			if ((setVal + 20) > max)
				value = max;
			else
				value = setVal + 20;
		} else {
			if ((setVal + 1) > max)
				value = max;
			else
				value = setVal + 1;
		}
	}
	return value;
}

static void display_param_on_key(uint32_t key)
{
	if (!(key == HVK_LEFT || key == HVK_DOWN || key == HVK_RIGHT || key == HVK_UP))
		return;
	int value = 0;
	idv_struct_setting_dataValue setting_data = flow::getGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_SETTING_DATA);

	switch (g_entry_index){
	case CONTRAST:
		value = slider_value_get(key, CONTRAST_MIN, CONTRAST_MAX, setting_data.contrast());
		break;
	case BRIGHTNESS:
		value = slider_value_get(key, BRIGHTNESS_MIN, BRIGHTNESS_MAX, setting_data.brightness());
		break;
	case COLOR:
		value = slider_value_get(key, COLOR_MIN, COLOR_MAX, setting_data.color());
		break;
	case SHARPNESS:
		value = slider_value_get(key, g_sharpness_min, g_sharpness_max, setting_data.sharpness());
		break;
	case DELAY:
		value = slider_value_get(key, DELAY_MIN, DELAY_MAX, setting_data.video_delay());
		break;
	default:
		return;
	}
	display_param_slider_value_on_change(value);
}

static void factory_display_param_on_key(uint32_t key)
{
	if (!(key == HVK_LEFT || key == HVK_DOWN || key == HVK_RIGHT || key == HVK_UP))
		return;
	int value = 0;
	idv_struct_factory_setting_dataValue factory_data = flow::getGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_FACTORY_SETTING_DATA);

	switch (g_entry_index){
	case FACTORY_CONTRAST:
		value = slider_value_get(key, CONTRAST_MIN, CONTRAST_MAX, factory_data.contrast());	
		break;
	case FACTORY_BRIGHTNESS:
		value = slider_value_get(key, BRIGHTNESS_MIN, BRIGHTNESS_MAX, factory_data.brightness());	
		break;
	case FACTORY_COLOR:
		value = slider_value_get(key, COLOR_MIN, COLOR_MAX, factory_data.color());	
		break;
	case FACTORY_SHARPNESS:
		value = slider_value_get(key, g_sharpness_min, g_sharpness_max, factory_data.sharpness());	
		break;
	default:
		return;
	}
	factory_display_param_slider_value_on_change(value);		
}

void action_setting_slider_on_screen_load(void *flowState, lv_event_t * e)
{
	action_exec_screen_load(__action_on_screen_load_main, flowState, e);
}

void action_setting_slider_on_key(void *flowState, lv_event_t * e)
{
	uint32_t key = action_key_event_get_key(e);
	idv_struct_setting_dataValue setting_data = flow::getGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_SETTING_DATA);
	if (key == HVK_ESCAPE) {
		if (g_previous_screen_id == SCREEN_ID_IDD_SETTING_VIDEO) {
			action_transfer_session_all(SCREEN_ID_IDD_SETTING_VIDEO);
			action_set_screen_load_args(SCREEN_ID_IDD_SETTING_VIDEO, ScreenArgs("opacity", g_bg_opacity));
			return action_replace_screen(SCREEN_ID_IDD_SETTING_VIDEO, LV_SCR_LOAD_ANIM_NONE, 0, 0);
		} else if (g_previous_screen_id == SCREEN_ID_IDD_SETTING_AUDIO) {
			action_transfer_session_all(SCREEN_ID_IDD_SETTING_AUDIO);
			action_set_screen_load_args(SCREEN_ID_IDD_SETTING_AUDIO, ScreenArgs("opacity", g_bg_opacity));
			return action_replace_screen(SCREEN_ID_IDD_SETTING_AUDIO, LV_SCR_LOAD_ANIM_NONE, 0, 0);
		} else if (g_previous_screen_id == SCREEN_ID_IDD_SETTING_SYSTEM) {
			action_transfer_session_all(SCREEN_ID_IDD_SETTING_SYSTEM);
			action_set_screen_load_args(SCREEN_ID_IDD_SETTING_SYSTEM, ScreenArgs("opacity", g_bg_opacity));
			return action_replace_screen(SCREEN_ID_IDD_SETTING_SYSTEM, LV_SCR_LOAD_ANIM_NONE, 0, 0);
		} else if (g_previous_screen_id == SCREEN_ID_IDD_FACTORY_IMAGE_SETTING) {
			action_transfer_session_all(SCREEN_ID_IDD_FACTORY_IMAGE_SETTING);
			return action_replace_screen(SCREEN_ID_IDD_FACTORY_IMAGE_SETTING, LV_SCR_LOAD_ANIM_NONE, 0, 0);
		}
	} else if (key == HVK_MENU) {
		action_transfer_session_all(SCREEN_ID_IDD_SOURCE);
		return action_replace_screen(SCREEN_ID_IDD_SOURCE, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (key == ACTION_TIMER_USER_EVENT_SETTING_MENU_EXIT) {
		return action_pop_screen(LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else {
		switch (g_entry_index) {
		case CONTRAST:
		case BRIGHTNESS:
		case COLOR:
		case SHARPNESS: 
		case DELAY: {
			display_param_on_key(key);
			break;
		}
		case TREBLE:
		case BASS: {
			twotone_param_on_key(key);
			break;
		}
		case BALANCE: {
			balance_param_on_key(key);
			break;
		}
		case FACTORY_CONTRAST:
		case FACTORY_BRIGHTNESS:
		case FACTORY_COLOR:
		case FACTORY_SHARPNESS: {
			factory_display_param_on_key(key);
			break;
		}
		default:
			break;
		}
	}
}

void action_setting_slider_on_click(void *flowState, lv_event_t * e)
{
	int id = FLOW_USER_DATA_ID(e->user_data);
	int group = FLOW_USER_DATA_EXTRA(e->user_data);
	if (id == WIDGET_ID_IDC_SETTING_SLIDER_BACK) {
		if (g_previous_screen_id == SCREEN_ID_IDD_SETTING_VIDEO) {
			action_transfer_session_all(SCREEN_ID_IDD_SETTING_VIDEO);
			action_set_screen_load_args(SCREEN_ID_IDD_SETTING_VIDEO, ScreenArgs("opacity", g_bg_opacity));
			return action_replace_screen(SCREEN_ID_IDD_SETTING_VIDEO, LV_SCR_LOAD_ANIM_NONE, 0, 0);
		} else if (g_previous_screen_id == SCREEN_ID_IDD_SETTING_AUDIO) {
			action_transfer_session_all(SCREEN_ID_IDD_SETTING_AUDIO);
			action_set_screen_load_args(SCREEN_ID_IDD_SETTING_AUDIO, ScreenArgs("opacity", g_bg_opacity));
			return action_replace_screen(SCREEN_ID_IDD_SETTING_AUDIO, LV_SCR_LOAD_ANIM_NONE, 0, 0);
		} else if (g_previous_screen_id == SCREEN_ID_IDD_SETTING_SYSTEM) {
			action_transfer_session_all(SCREEN_ID_IDD_SETTING_SYSTEM);
			action_set_screen_load_args(SCREEN_ID_IDD_SETTING_SYSTEM, ScreenArgs("opacity", g_bg_opacity));
			return action_replace_screen(SCREEN_ID_IDD_SETTING_SYSTEM, LV_SCR_LOAD_ANIM_NONE, 0, 0);
		} else if (g_previous_screen_id == SCREEN_ID_IDD_FACTORY_IMAGE_SETTING) {
			action_transfer_session_all(SCREEN_ID_IDD_FACTORY_IMAGE_SETTING);
			return action_replace_screen(SCREEN_ID_IDD_FACTORY_IMAGE_SETTING, LV_SCR_LOAD_ANIM_NONE, 0, 0);
		}
	}
}

void action_setting_slider_on_value_changed(void *flowState, lv_event_t * e)
{
	idv_struct_setting_dataValue setting_data = flow::getGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_SETTING_DATA);
	switch (g_entry_index) {
	case CONTRAST:
	case BRIGHTNESS:
	case COLOR:
	case SHARPNESS: 
	case DELAY: {
		int value = get_var_idv_slider_value();
		display_param_slider_value_on_change(value);
		break;
	}
	case TREBLE:
	case BASS: {
		int value = get_var_idv_slider_value();
		towtone_param_slider_value_on_change(value);
		break;
	}
	case BALANCE: {
		int lrBalanceParam = lv_slider_get_value(action_get_obj(WIDGET_ID_IDC_SETTING_SLIDER));
		balance_param_slider_value_on_change(lrBalanceParam);
		break;				
	}
	case FACTORY_CONTRAST:
	case FACTORY_BRIGHTNESS:
	case FACTORY_COLOR:
	case FACTORY_SHARPNESS: {
		int value = get_var_idv_slider_value();
		factory_display_param_slider_value_on_change(value);
		break;
	}
	default:
		break;
	}	
}

void action_setting_slider_on_screen_unload(void *flowState, lv_event_t * e)
{
	g_setting_audio->SaveAll();
	g_setting_display->SaveAll();
	delete g_setting_display;
	g_setting_display = NULL;
	delete g_setting_audio;
	g_setting_audio = NULL;
}
#else
void action_setting_slider_on_click(void *flowState, lv_event_t * e) { }
void action_setting_slider_on_key(void *flowState, lv_event_t * e) { }
void action_setting_slider_on_screen_load(void *flowState, lv_event_t * e) { }
void action_setting_slider_on_screen_unload(void *flowState, lv_event_t * e) { }
void action_setting_slider_on_value_changed(void *flowState, lv_event_t * e) { }
#endif
