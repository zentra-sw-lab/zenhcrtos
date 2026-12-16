#include "screens.h"
#include "actions.h"
#ifdef CONFIG_ENABLE_SCREEN_ID_IDD_SETTING_FACTORYRESET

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
#include "actions_public_resource_id.h"

static lv_group_t *g_group;
static int32_t g_factoryreset_objs[] = {
    WIDGET_ID_IDC_SETTING_FACTORYRESET_ENTER,
	WIDGET_ID_IDC_SETTING_FACTORYRESET_CLOSE
};

static int32_t g_bg_opacity = 255;

static HSVC::IptvMgrApi *g_iptv = nullptr;
static HSVC::CastUmApi *g_cast_um = nullptr;
static HSVC::SystemPropertyApi *g_system_prop = nullptr;

static void init_display_items(void)
{
	if (!g_group)
		g_group = action_lv_group_create(g_factoryreset_objs, ACTION_ARRAY_SIZE(g_factoryreset_objs));
	action_input_set_group(g_group);
	lv_obj_set_style_bg_opa(action_get_obj(WIDGET_ID_IDD_SETTING_FACTORYRESET), (g_bg_opacity < 128 ? 0 : g_bg_opacity), 0);
}

static void __action_on_screen_load_main(const ScreenArgs &args, void *flowState, lv_event_t *e)
{
	g_bg_opacity = 255;
	args.Pop("opacity", g_bg_opacity);

	if (g_iptv == nullptr)
		g_iptv = new HSVC::IptvMgrApi();

	if (g_cast_um == nullptr)
		g_cast_um = new HSVC::CastUmApi();

	if (g_system_prop == nullptr)
		g_system_prop = new HSVC::SystemPropertyApi();

	init_display_items();
	action_lv_group_focus(g_factoryreset_objs[0]);
}

void action_setting_factoryreset_on_screen_load(void *flowState, lv_event_t *e)
{
	action_exec_screen_load(__action_on_screen_load_main, flowState, e);
}


void action_setting_factoryreset_on_key(void *flowState, lv_event_t *e)
{
	unsigned int i = 0;
	uint32_t key = action_key_event_get_key(e);

	if (key == HVK_ESCAPE) {
		action_transfer_session_all(SCREEN_ID_IDD_SETTING_SYSTEM);
		action_set_screen_load_args(SCREEN_ID_IDD_SETTING_SYSTEM, ScreenArgs("opacity", g_bg_opacity));
		return action_replace_screen(SCREEN_ID_IDD_SETTING_SYSTEM, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (key == HVK_LEFT) {
		action_lv_group_focus_prev(g_group);
	} else if (key == HVK_RIGHT) {
		action_lv_group_focus_next(g_group);
	} else if (key == HVK_MENU) {
		action_transfer_session_all(SCREEN_ID_IDD_SOURCE);
		return action_replace_screen(SCREEN_ID_IDD_SOURCE, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (key == ACTION_TIMER_USER_EVENT_SETTING_MENU_EXIT) {
		return action_pop_screen(LV_SCR_LOAD_ANIM_NONE, 0, 0);
	}
}

void action_setting_factoryreset_on_click(void *flowState, lv_event_t *e)
{
	int id = FLOW_USER_DATA_ID(e->user_data);
	int group = FLOW_USER_DATA_EXTRA(e->user_data);

	if (id == WIDGET_ID_IDC_SETTING_FACTORYRESET_ENTER) {
		g_iptv->FactoryReset();
		g_cast_um->FactoryReset();
		g_system_prop->FactoryReset();
		HSVC::SysMgrApi sys_mgr;
		sys_mgr.Reboot();
	} else if (id == WIDGET_ID_IDC_SETTING_FACTORYRESET_CLOSE) {
		action_transfer_session_all(SCREEN_ID_IDD_SETTING_SYSTEM);
		action_set_screen_load_args(SCREEN_ID_IDD_SETTING_SYSTEM, ScreenArgs("opacity", g_bg_opacity));
		return action_replace_screen(SCREEN_ID_IDD_SETTING_SYSTEM, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	}
}

void action_setting_factoryreset_on_screen_unload(void *flowState, lv_event_t * e)
{
	action_lv_group_delete(&g_group);
}
#else
void action_setting_factoryreset_on_click(void *flowState, lv_event_t * e) { }
void action_setting_factoryreset_on_key(void *flowState, lv_event_t * e) { }
void action_setting_factoryreset_on_screen_load(void *flowState, lv_event_t * e) { }
void action_setting_factoryreset_on_screen_unload(void *flowState, lv_event_t * e) { }
#endif
