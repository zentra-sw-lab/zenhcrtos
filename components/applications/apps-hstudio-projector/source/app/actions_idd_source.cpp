#include "screens.h"
#include "actions.h"
#ifdef CONFIG_ENABLE_SCREEN_ID_IDD_SOURCE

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

#define ACTION_USER_EVENT_EXIT                   ACTION_USER_EVENT(SCREEN_ID_IDD_SOURCE, 0)

static lv_timer_t *g_timer;
static lv_group_t *g_group;
static bool g_enter_factory = false;
static int32_t g_source_objs[] = {
	WIDGET_ID_IDC_SOURCE_AV,
	WIDGET_ID_IDC_SOURCE_HD1,
	WIDGET_ID_IDC_SOURCE_HD2,
	WIDGET_ID_IDC_SOURCE_MULTIMEDIA,
	WIDGET_ID_IDC_SOURCE_MAINPAGE,
};

static void init_display_items(void)
{
	if (!g_group)
		g_group = action_lv_group_create(g_source_objs, ACTION_ARRAY_SIZE(g_source_objs));
	action_input_set_group(g_group);

	HSVC::AppPropertyApi g_app_prop_api;
	int screenId = g_app_prop_api.GetAppScreenId();
	if(screenId == SCREEN_ID_IDD_AVIN) {
		lv_group_focus_obj(action_get_obj(WIDGET_ID_IDC_SOURCE_AV));
	} 
	else if(screenId == SCREEN_ID_IDD_HDIN) {
		int port = g_app_prop_api.GetAppHdmiPort();
		if(port == 0) {
			lv_group_focus_obj(action_get_obj(WIDGET_ID_IDC_SOURCE_HD1));
		} else {
			lv_group_focus_obj(action_get_obj(WIDGET_ID_IDC_SOURCE_HD2));
		}
	}
#ifdef CONFIG_ENABLE_SCREEN_ID_IDD_MULTIMEDIA
	else if(screenId == SCREEN_ID_IDD_MULTIMEDIA) {
		lv_group_focus_obj(action_get_obj(WIDGET_ID_IDC_SOURCE_MULTIMEDIA));
	}
#endif
	else if(screenId == SCREEN_ID_IDD_MAIN) {
		lv_group_focus_obj(action_get_obj(WIDGET_ID_IDC_SOURCE_MAINPAGE));
	}

	static auto once_call = [&](){
		lv_obj_t *obj = NULL;
		HSVC::CvbsRxApi cvbs_rx;
		HSVC::HdmiRxApi hdmi_rx;

		if (!cvbs_rx.IsServiceValid()) {
			obj = action_get_obj(WIDGET_ID_IDC_SOURCE_AV);
			lv_obj_add_flag(obj, LV_OBJ_FLAG_HIDDEN);
		}

		if (hdmi_rx.IsServiceValid()) {
			HsvcHdmiRxStatus hd_status = { 0, };
			if (0 == hdmi_rx.GetStatus(hd_status)) {
				if (HSVC_HDMIRX_SWITCH_TYPE_NONE == hd_status.switchType) {
					obj = action_get_obj(WIDGET_ID_IDC_SOURCE_HD2);
					lv_obj_add_flag(obj, LV_OBJ_FLAG_HIDDEN);
				}
			}
		} else {
			obj = action_get_obj(WIDGET_ID_IDC_SOURCE_HD1);
			lv_obj_add_flag(obj, LV_OBJ_FLAG_HIDDEN);
			obj = action_get_obj(WIDGET_ID_IDC_SOURCE_HD2);
			lv_obj_add_flag(obj, LV_OBJ_FLAG_HIDDEN);
		}

		return 0;
	}();
}

static void timer_handler(lv_timer_t *timer)
{
	action_input_user_event(ACTION_USER_EVENT_EXIT);
	g_timer = NULL;
}

static void source_screen_start()
{
	if (!g_timer) {
		g_timer = lv_timer_create(timer_handler, 15000, NULL);
		lv_timer_set_repeat_count(g_timer, 1);
		lv_timer_reset(g_timer);
	}
}

static void __action_on_screen_load_main(const ScreenArgs &args, void *flowState, lv_event_t *e)
{
	init_display_items();
}

void action_source_on_screen_load(void *flowState, lv_event_t *e)
{
	action_exec_screen_load(__action_on_screen_load_main, flowState, e);
}

static void __action_factory_enter_check(uint32_t key)
{
	static uint8_t cur_status = 0;
	switch(cur_status) {
		case 0:
			if(key == HVK_UP)
				cur_status = 1;
			break;
		case 1:
			if(key == HVK_DOWN)
				cur_status = 2;
			else
				cur_status = 0;
			break;
		case 2:
			if(key == HVK_LEFT)
				cur_status = 3;
			else
				cur_status = 0;
			break;
		case 3:
			cur_status = 0;
			if(key == HVK_RIGHT) {
				g_enter_factory = true;
			}
			break;
		default:
			cur_status = 0;
			printf("reset state...\n");
			break;
	}
}

void action_source_on_key(void *flowState, lv_event_t *e)
{
	uint32_t key = action_key_event_get_key(e);
	__action_factory_enter_check(key);
	if (g_enter_factory) {
		g_enter_factory = false;
		printf("\t\tEnter factory test mode...\n");	
		action_transfer_session_all(SCREEN_ID_IDD_FACTORY);
		return action_push_screen(SCREEN_ID_IDD_FACTORY, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	}
	if (key == HVK_UP) {
		action_lv_group_focus_prev(g_group);
	} else if (key == HVK_DOWN) {
		action_lv_group_focus_next(g_group);
	} else if (key == HVK_ESCAPE) {
		return action_pop_screen(LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (key == HVK_EPG) {
		action_transfer_session_all(SCREEN_ID_IDD_SETTING_VIDEO);
		return action_replace_screen(SCREEN_ID_IDD_SETTING_VIDEO, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (key == HVK_GREEN) {
		action_transfer_session_all(SCREEN_ID_IDD_SETTING_KEYSTONE);
		return action_replace_screen(SCREEN_ID_IDD_SETTING_KEYSTONE, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	}
}

static void __action_set_factory_video_param(int channel)
{
	idv_struct_factory_setting_dataValue factory_data = flow::getGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_FACTORY_SETTING_DATA);
	factory_data.channel(channel); //0:cvbs screen, 1:hdmi screen, 2:mp
	HSVC::DisplayPropertyApi display_prop_api;

	HsvcPropertyDisFactoryParam params[5] = {
		{factory_data.channel(), display_prop_api.GetDisplayFactoryVideoContrast(factory_data.channel())},
		{factory_data.channel(), display_prop_api.GetDisplayFactoryVideoBrightness(factory_data.channel())},
		{factory_data.channel(), display_prop_api.GetDisplayFactoryVideoColor(factory_data.channel())},
		{factory_data.channel(), display_prop_api.GetDisplayFactoryVideoSharpness(factory_data.channel())},
		{factory_data.channel(), display_prop_api.GetDisplayFactoryVideoColorTemp(factory_data.channel())},

	};
	display_prop_api.SetDisplayFactoryVideoContrast(params[0]);
	display_prop_api.SetDisplayFactoryVideoBrightness(params[1]);
	display_prop_api.SetDisplayFactoryVideoColor(params[2]);
	display_prop_api.SetDisplayFactoryVideoSharpness(params[3]);
	display_prop_api.SetDisplayFactoryVideoColorTemp(params[4]);
}

static void __action_set_app_screen_id_and_hdmi_port(int screenId, int id)
{
	HSVC::AppPropertyApi g_app_prop_api;
	g_app_prop_api.SetAppScreenId(screenId);
	if (id == WIDGET_ID_IDC_SOURCE_HD1)
		g_app_prop_api.SetAppHdmiPort(0);
	else if (id == WIDGET_ID_IDC_SOURCE_HD2)
		g_app_prop_api.SetAppHdmiPort(1);
	g_app_prop_api.SaveAll();
}

void action_source_on_click(void *flowState, lv_event_t *e)
{
	int id = FLOW_USER_DATA_ID(e->user_data);
	action_lv_group_focus(id);
	if (id == WIDGET_ID_IDC_SOURCE_AV) {
		__action_set_factory_video_param(0);
		__action_set_app_screen_id_and_hdmi_port(SCREEN_ID_IDD_AVIN, id);
		return action_push_screen(SCREEN_ID_IDD_AVIN, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (id == WIDGET_ID_IDC_SOURCE_HD1) {
		__action_set_factory_video_param(1);
		__action_set_app_screen_id_and_hdmi_port(SCREEN_ID_IDD_HDIN, id);
		action_set_screen_load_args(SCREEN_ID_IDD_HDIN, ScreenArgs("hdin-port", 0));  //port 0
		return action_push_screen(SCREEN_ID_IDD_HDIN, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (id == WIDGET_ID_IDC_SOURCE_HD2) {
		__action_set_factory_video_param(1);
		__action_set_app_screen_id_and_hdmi_port(SCREEN_ID_IDD_HDIN, id);
		action_set_screen_load_args(SCREEN_ID_IDD_HDIN, ScreenArgs("hdin-port", 1));  //port 1
		return action_push_screen(SCREEN_ID_IDD_HDIN, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (id == WIDGET_ID_IDC_SOURCE_MULTIMEDIA) {
		__action_set_factory_video_param(2);
		int16_t prev_screen = action_get_previous_screen_id();
		if (
#ifdef CONFIG_ENABLE_SCREEN_ID_IDD_DISKLIST
			prev_screen == SCREEN_ID_IDD_DISKLIST ||
#endif
		    	prev_screen == SCREEN_ID_IDD_FILELIST ||
		    	prev_screen == SCREEN_ID_IDD_VIDEO) {
			return action_pop_screen(LV_SCR_LOAD_ANIM_NONE, 0, 0);
		} else {
#ifdef CONFIG_ENABLE_SCREEN_ID_IDD_MULTIMEDIA
			return action_push_screen(SCREEN_ID_IDD_MULTIMEDIA, LV_SCR_LOAD_ANIM_NONE, 0, 0);
#else
			return action_push_screen(SCREEN_ID_IDD_FILELIST, LV_SCR_LOAD_ANIM_NONE, 0, 0);
#endif
		}
	} else if (id == WIDGET_ID_IDC_SOURCE_MAINPAGE) {
		__action_set_factory_video_param(0);
		return action_push_screen(SCREEN_ID_IDD_MAIN, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	}
}

void action_source_on_screen_unload(void *flowState, lv_event_t *e)
{
	if (g_timer) {
		lv_timer_del(g_timer);
		g_timer = NULL;
	}
	action_lv_group_delete(&g_group);
}
#else
void action_source_on_click(void *flowState, lv_event_t * e) { }
void action_source_on_key(void *flowState, lv_event_t * e) { }
void action_source_on_screen_load(void *flowState, lv_event_t * e) { }
void action_source_on_screen_unload(void *flowState, lv_event_t * e) { }
#endif
