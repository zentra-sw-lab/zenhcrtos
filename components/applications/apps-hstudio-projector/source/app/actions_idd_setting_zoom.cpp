#include "screens.h"
#include "actions.h"
#ifdef CONFIG_ENABLE_SCREEN_ID_IDD_SETTING_ZOOM

#include <getopt.h>
#include <hsvc/hsvc_api.hpp>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <vector>

#include "actions_common.hpp"
#include "eez-flow.h"
#include "flows.h"
#include "fonts.h"
#include "images.h"
#include "structs.h"
#include "styles.h"
#include "ui.h"
#include "vars.h"
#include "actions_public_resource_id.h"

#define MAX_ZOOM_OUT_COUNT 25//40

static HSVC::DisplayPropertyApi *g_prop_mgr = nullptr;
static lv_group_t *g_group;
static int32_t g_zoom_objs[] = {WIDGET_ID_IDC_SETTING_ZOOM_BTNMAT};
static int32_t g_bg_opacity = 255;
static idv_struct_setting_dataValue setting_data;
static const char *g_zoom_btnmap[] = {
	"Btn", "4 : 3", "Btn", "\n",
	"", "", "", "\n",
	"Btn", "16 : 9", "Btn", ""
};

static void setting_zoom_btnmat_update_texts(void)
{
	lv_obj_t *btnm = action_get_obj(WIDGET_ID_IDC_SETTING_ZOOM_BTNMAT);
	g_zoom_btnmap[4] = get_var_ids(get_var_idv_language_id(), TEXTS_IDS_ZOOM_OUT);
	g_zoom_btnmap[5] = get_var_ids(get_var_idv_language_id(), TEXTS_IDS_RESET);
	g_zoom_btnmap[6] = get_var_ids(get_var_idv_language_id(), TEXTS_IDS_ZOOM_IN);
	lv_btnmatrix_set_map(btnm, g_zoom_btnmap);
	lv_btnmatrix_set_btn_ctrl(btnm, 0, (lv_btnmatrix_ctrl_t)(LV_BTNMATRIX_CTRL_HIDDEN | LV_BTNMATRIX_CTRL_DISABLED));
	lv_btnmatrix_set_btn_ctrl(btnm, 2, (lv_btnmatrix_ctrl_t)(LV_BTNMATRIX_CTRL_HIDDEN | LV_BTNMATRIX_CTRL_DISABLED));
	lv_btnmatrix_set_btn_ctrl(btnm, 6, (lv_btnmatrix_ctrl_t)(LV_BTNMATRIX_CTRL_HIDDEN | LV_BTNMATRIX_CTRL_DISABLED));
	lv_btnmatrix_set_btn_ctrl(btnm, 8, (lv_btnmatrix_ctrl_t)(LV_BTNMATRIX_CTRL_HIDDEN | LV_BTNMATRIX_CTRL_DISABLED));
}

static void init_display_items(void)
{
	static int g_initialized = [&]() {
		setting_data = flow::getGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_SETTING_DATA);
		return 0;
	} ();

	if (!g_group)
		g_group = action_lv_group_create(g_zoom_objs, ACTION_ARRAY_SIZE(g_zoom_objs));
	lv_obj_set_style_bg_opa(action_get_obj(WIDGET_ID_IDD_SETTING_ZOOM), (g_bg_opacity < 128 ? 0 : g_bg_opacity), 0);
	action_input_set_group(g_group);
}

static void __action_on_screen_load_main(const ScreenArgs &args, void *flowState, lv_event_t *e)
{
	if (!g_prop_mgr)
		g_prop_mgr = new HSVC::DisplayPropertyApi();
	g_bg_opacity = 255;
	args.Pop("opacity", g_bg_opacity);
	init_display_items();
	setting_zoom_btnmat_update_texts();
}

void action_setting_zoom_on_screen_load(void *flowState, lv_event_t *e)
{
	action_exec_screen_load(__action_on_screen_load_main, flowState, e);
}

void action_setting_zoom_on_screen_unload(void *flowState, lv_event_t *e)
{
	if (g_prop_mgr)
		g_prop_mgr->SaveAll();
}

void action_setting_zoom_on_key(void *flowState, lv_event_t *e)
{
	uint32_t key = action_key_event_get_key(e);
	if (key == HVK_UP) {
		action_lv_group_focus_prev(g_group);
	} else if (key == HVK_DOWN) {
		action_lv_group_focus_next(g_group);
	} else if (key == HVK_ESCAPE) {
		action_transfer_session_all(SCREEN_ID_IDD_SETTING_SYSTEM);
		action_set_screen_load_args(SCREEN_ID_IDD_SETTING_SYSTEM, ScreenArgs("opacity", g_bg_opacity));
		return action_replace_screen(SCREEN_ID_IDD_SETTING_SYSTEM, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (key == ACTION_TIMER_USER_EVENT_SETTING_MENU_EXIT) {
		return action_pop_screen(LV_SCR_LOAD_ANIM_NONE, 0, 0);
	}
}

static void __action_zoom_on_click(void *flowState, lv_event_t *e)
{
	lv_obj_t *obj = (lv_obj_t *)lv_event_get_target(e);
	lv_btnmatrix_t *btnms = (lv_btnmatrix_t *)obj;
	switch (btnms->btn_id_sel) {
	case 1: {
		g_prop_mgr->SetDisplaySystemDisAspect(HSVC_DIS_TV_4_3);
		break;
	}
	case 3: {
		if (setting_data.zoomout_cnt() < MAX_ZOOM_OUT_COUNT) {
			setting_data.zoomout_cnt(setting_data.zoomout_cnt() + 1);
			g_prop_mgr->SetDisplaySystemZoomFactor((100 - setting_data.zoomout_cnt()) / 100.0f);
		}
		break;
	}
	case 4: {
		setting_data.zoomout_cnt(0);
		g_prop_mgr->ResetSystemScale();
		break;
	}
	case 5: {
		if (setting_data.zoomout_cnt() > 0) {
			setting_data.zoomout_cnt(setting_data.zoomout_cnt() - 1);
			g_prop_mgr->SetDisplaySystemZoomFactor((100 - setting_data.zoomout_cnt()) / 100.0f);
		}
		break;
	}
	case 7: {
		g_prop_mgr->SetDisplaySystemDisAspect(HSVC_DIS_TV_16_9);
		break;
	}
	default:
		break;
	}
}

void action_setting_zoom_on_click(void *flowState, lv_event_t *e)
{
	int id = FLOW_USER_DATA_ID(e->user_data);
	if (id == WIDGET_ID_IDC_SETTING_ZOOM_BACK) {
		action_transfer_session_all(SCREEN_ID_IDD_SETTING_SYSTEM);
		action_set_screen_load_args(SCREEN_ID_IDD_SETTING_SYSTEM, ScreenArgs("opacity", g_bg_opacity));
		return action_replace_screen(SCREEN_ID_IDD_SETTING_SYSTEM, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (id == WIDGET_ID_IDC_SETTING_ZOOM_BTNMAT) {
		__action_zoom_on_click(flowState, e);
	}
}
#else
void action_setting_zoom_on_click(void *flowState, lv_event_t * e) { }
void action_setting_zoom_on_key(void *flowState, lv_event_t * e) { }
void action_setting_zoom_on_screen_load(void *flowState, lv_event_t * e) { }
void action_setting_zoom_on_screen_unload(void *flowState, lv_event_t * e) { }
#endif
