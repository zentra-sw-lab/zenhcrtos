#include "screens.h"
#include "actions.h"
#ifdef CONFIG_ENABLE_SCREEN_ID_IDD_FACTORY_IMAGE_COLOR_TEMP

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
static int32_t g_factory_image_color_temp_objs[] = {
    WIDGET_ID_IDC_FACTORY_IMAGE_COLOR_TEMP_COLD,
    WIDGET_ID_IDC_FACTORY_IMAGE_COLOR_TEMP_STANDARD,
    WIDGET_ID_IDC_FACTORY_IMAGE_COLOR_TEMP_WARM,
};
static HSVC::DisplayPropertyApi *g_prop_mgr = nullptr;

static void init_display_items(void)
{
	if (!g_group)
		g_group = action_lv_group_create(g_factory_image_color_temp_objs, ACTION_ARRAY_SIZE(g_factory_image_color_temp_objs));
	action_input_set_group(g_group);
}

static void __action_on_screen_load_main(const ScreenArgs &args, void *flowState, lv_event_t *e)
{
	if (!g_prop_mgr)
		g_prop_mgr = new HSVC::DisplayPropertyApi();

	init_display_items();

	static auto once_call = [&](){
		idv_struct_factory_setting_dataValue factory_data = flow::getGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_FACTORY_SETTING_DATA);
		if (factory_data.color_temperature() == -1)
			action_lv_group_focus(g_factory_image_color_temp_objs[ACTION_ARRAY_SIZE(g_factory_image_color_temp_objs)-1]);
		else
			action_lv_group_focus(g_factory_image_color_temp_objs[factory_data.color_temperature()]);
		return 0;
	}();
}

void action_factory_image_color_temp_on_screen_load(void *flowState, lv_event_t *e)
{
	action_exec_screen_load(__action_on_screen_load_main, flowState, e);
}

void action_factory_image_color_temp_on_key(void *flowState, lv_event_t *e)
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

void action_factory_image_color_temp_on_click(void *flowState, lv_event_t *e)
{
	int id = FLOW_USER_DATA_ID(e->user_data);
	action_lv_group_focus(id);
	if (id == WIDGET_ID_IDC_FACTORY_IMAGE_COLOR_TEMP_RETURN) {
		action_transfer_session_all(SCREEN_ID_IDD_FACTORY_IMAGE_SETTING);
		return action_replace_screen(SCREEN_ID_IDD_FACTORY_IMAGE_SETTING, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	}
	unsigned char mode = 0;
	switch (id) {
		case WIDGET_ID_IDC_FACTORY_IMAGE_COLOR_TEMP_COLD:
		mode = 0;
		break;
		case WIDGET_ID_IDC_FACTORY_IMAGE_COLOR_TEMP_STANDARD:
		mode = 1;
		break;
		case WIDGET_ID_IDC_FACTORY_IMAGE_COLOR_TEMP_WARM:
		mode = 2;
		break;
		default:
		mode = 0;
		break;
	}

	action_set_pq((int)mode);
	idv_struct_factory_setting_dataValue factory_data = flow::getGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_FACTORY_SETTING_DATA);
	factory_data.color_temperature((int)mode);

	HsvcPropertyDisFactoryParam param = {factory_data.channel(), mode};
	g_prop_mgr->SetDisplayFactoryVideoColorTemp(param);
}
void action_factory_image_color_temp_on_screen_unload(void *flowState, lv_event_t *e)
{
}
#else
void action_factory_image_color_temp_on_click(void *flowState, lv_event_t * e) { }
void action_factory_image_color_temp_on_key(void *flowState, lv_event_t * e) { }
void action_factory_image_color_temp_on_screen_load(void *flowState, lv_event_t * e) { }
void action_factory_image_color_temp_on_screen_unload(void *flowState, lv_event_t * e) { }
#endif
