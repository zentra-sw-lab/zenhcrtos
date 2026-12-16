#include "screens.h"
#include "actions.h"
#ifdef CONFIG_ENABLE_SCREEN_ID_IDD_FACTORY_FULL_COLOR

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
static HSVC::DisMgrApi *g_dis_mgr = nullptr;
static int32_t g_factory_full_color_objs[] = {
	WIDGET_ID_IDD_FACTORY_FULL_COLOR,
};

#define FULL_COLOR_NUM_MAX 9

static void init_display_items(void)
{
	if (!g_group)
		g_group = action_lv_group_create(g_factory_full_color_objs, ACTION_ARRAY_SIZE(g_factory_full_color_objs));
	action_input_set_group(g_group);
}

static void __action_on_screen_load_main(const ScreenArgs &args, void *flowState, lv_event_t *e)
{
	init_display_items();
	if (!g_dis_mgr)
		g_dis_mgr = new HSVC::DisMgrApi();
}

void action_factory_full_color_on_screen_load(void *flowState, lv_event_t *e)
{
	action_exec_screen_load(__action_on_screen_load_main, flowState, e);
}

void action_factory_full_color_on_key(void *flowState, lv_event_t *e)
{
	uint32_t key = action_key_event_get_key(e);
	static int cur_color = 0;
	g_dis_mgr->SetScreenFullColor(0);  //close full color
	if (key == HVK_RIGHT) {
		if (cur_color < FULL_COLOR_NUM_MAX-1) {
			cur_color ++;
		} else {
			cur_color = 0;
		}
		g_dis_mgr->SetScreenFullColor(cur_color);
	} else if (key == HVK_LEFT) {
		if (cur_color> 0) {
			cur_color --;
		} else {
			cur_color = FULL_COLOR_NUM_MAX - 1;
		}
		g_dis_mgr->SetScreenFullColor(cur_color);
	} else if (key == HVK_ESCAPE) {
		action_transfer_session_all(SCREEN_ID_IDD_FACTORY);
		return action_replace_screen(SCREEN_ID_IDD_FACTORY, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	}
}

void action_factory_full_color_on_click(void *flowState, lv_event_t *e)
{
	int id = FLOW_USER_DATA_ID(e->user_data);
	if (id == WIDGET_ID_IDC_FACTORY_FULL_COLOR_BACK){
		action_transfer_session_all(SCREEN_ID_IDD_FACTORY);
		return action_replace_screen(SCREEN_ID_IDD_FACTORY, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	}
}

void action_factory_full_color_on_screen_unload(void *flowState, lv_event_t *e)
{
}
#else
void action_factory_full_color_on_click(void *flowState, lv_event_t * e) { }
void action_factory_full_color_on_key(void *flowState, lv_event_t * e) { }
void action_factory_full_color_on_screen_load(void *flowState, lv_event_t * e) { }
void action_factory_full_color_on_screen_unload(void *flowState, lv_event_t * e) { }
#endif
