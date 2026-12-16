#include "screens.h"
#include "actions.h"
#ifdef CONFIG_ENABLE_SCREEN_ID_IDD_MULTIMEDIA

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
static unsigned int g_type_filter;
static int32_t g_multimedia_objs[] = {
	WIDGET_ID_IDC_MEDIA_VIDEO,
	WIDGET_ID_IDC_MEDIA_MUSIC,
	WIDGET_ID_IDC_MEDIA_PHOTO,
	WIDGET_ID_IDC_MEDIA_EBOOK,
};

static void init_display_items(void)
{
	flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_TOP_STATUS, false);
	if (!g_group)
		g_group = action_lv_group_create(g_multimedia_objs, ACTION_ARRAY_SIZE(g_multimedia_objs));
	action_input_set_group(g_group);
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

static void __action_on_screen_load_main(const ScreenArgs &args, void *flowState, lv_event_t * e)
{
	HSVC::AppPropertyApi g_app_prop_api;
	g_app_prop_api.SetAppScreenId(SCREEN_ID_IDD_MULTIMEDIA);
	g_app_prop_api.SaveAll();
	init_display_items();
	__action_set_factory_video_param(2);
}

void action_multimedia_on_screen_load(void *flowState, lv_event_t * e)
{
	action_exec_screen_load(__action_on_screen_load_main, flowState, e);
}

void action_multimedia_on_key(void *flowState, lv_event_t * e)
{
	uint32_t key = action_key_event_get_key(e);
	if (key == HVK_LEFT) {
		action_lv_group_focus_prev(g_group);
	} else if (key == HVK_RIGHT) {
		action_lv_group_focus_next(g_group);
	} else if (key == HVK_ESCAPE) {
		return action_push_screen(SCREEN_ID_IDD_MAIN, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (key == HVK_EPG) {
		return action_push_screen(SCREEN_ID_IDD_SETTING_VIDEO, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (key == HVK_GREEN) {
		return action_push_screen(SCREEN_ID_IDD_SETTING_KEYSTONE, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (key == HVK_MENU) {
		return action_push_screen(SCREEN_ID_IDD_SOURCE, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	}
}

int widget_id_to_type(int widget_id)
{
	switch (widget_id) {
	case WIDGET_ID_IDC_MEDIA_VIDEO:
		return 0;
	case WIDGET_ID_IDC_MEDIA_MUSIC:
		return 1;
	case WIDGET_ID_IDC_MEDIA_PHOTO:
		return 2;
	case WIDGET_ID_IDC_MEDIA_EBOOK:
		return 3;
	default:
		return -1;
	}
}

void action_multimedia_on_click(void *flowState, lv_event_t * e)
{
	int id = FLOW_USER_DATA_ID(e->user_data);
	int group = FLOW_USER_DATA_EXTRA(e->user_data);
	if (id == WIDGET_ID_IDC_MEDIA_BACK)
		return action_push_screen(SCREEN_ID_IDD_MAIN, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	else if (id == WIDGET_ID_IDC_MEDIA_VIDEO || id == WIDGET_ID_IDC_MEDIA_MUSIC || id == WIDGET_ID_IDC_MEDIA_PHOTO || id == WIDGET_ID_IDC_MEDIA_EBOOK) {
		action_lv_group_focus(id);

		int type = -1;
		switch (id) {
		case WIDGET_ID_IDC_MEDIA_VIDEO: {
			type = 0;
			g_type_filter = HSVC_FMGR_FILE_TYPE_VIDEO | HSVC_FMGR_FILE_TYPE_DIR;
			break;
		}
		case WIDGET_ID_IDC_MEDIA_MUSIC: {
			type = 1;
			g_type_filter = HSVC_FMGR_FILE_TYPE_MUSIC | HSVC_FMGR_FILE_TYPE_DIR;
			break;
		}
		case WIDGET_ID_IDC_MEDIA_PHOTO: {
			type = 2;
			g_type_filter = HSVC_FMGR_FILE_TYPE_PHOTO | HSVC_FMGR_FILE_TYPE_DIR;
			break;
		}
		case WIDGET_ID_IDC_MEDIA_EBOOK: {
			type = 3;
			g_type_filter = HSVC_FMGR_FILE_TYPE_TXT | HSVC_FMGR_FILE_TYPE_DIR;
			break;
		}
		default: {
			type = -1;
			g_type_filter = HSVC_FMGR_FILE_TYPE_ALL;
			break;
		}
		}
		//change disk_list title
		Value file_system_type(type);
		flow::setGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_FILE_SYSTEM_PAGE_TYPE, file_system_type);

		int32_t session_id = SAMGR_CreateSession("multimedia");
		HSVC::FmgrApi fmgr(HSVC_FMGR_FILE_TYPE_DIR);
		fmgr.OpenSession(session_id);
		unsigned int num = 0, total = 0;
		fmgr.NewFileList("/media", num, total);
		SAMGR_CloseSession(session_id);

		if (num == 0)
			return;

		action_set_screen_load_args(SCREEN_ID_IDD_DISKLIST, ScreenArgs("type-filter", g_type_filter));
		return action_push_screen(SCREEN_ID_IDD_DISKLIST, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	}
}

void action_multimedia_on_screen_unload(void *flowState, lv_event_t * e)
{
	int32_t new_screen_id = action_get_current_screen_id();
	if (new_screen_id != SCREEN_ID_IDD_DISKLIST && new_screen_id != SCREEN_ID_IDD_MULTIMEDIA && new_screen_id != SCREEN_ID_IDD_FILELIST)
		flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_TOP_STATUS, true);
}
#else
void action_multimedia_on_click(void *flowState, lv_event_t * e) { }
void action_multimedia_on_key(void *flowState, lv_event_t * e) { }
void action_multimedia_on_screen_load(void *flowState, lv_event_t * e) { }
void action_multimedia_on_screen_unload(void *flowState, lv_event_t * e) { }
#endif
