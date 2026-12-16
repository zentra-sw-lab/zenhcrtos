#include "screens.h"
#include "actions.h"

#ifdef CONFIG_ENABLE_SCREEN_ID_IDD_SETTING_KEYSTONE_4P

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

enum {
	DIR_UP = 0,
	DIR_DOWN,
	DIR_LEFT,
	DIR_RIGHT
};

#define ACTION_USER_EVENT_KEYSTONE_4P_COORD      ACTION_USER_EVENT(SCREEN_ID_IDD_SETTING_KEYSTONE_4P, 0)


// ============================================================================
// X-Macro
// X(id_index, widget_ID, id_up, id_down, id_left, id_right)
// ============================================================================
#define KEYSTONE_4P_ITEMS() \
	X(ID_LEFT_TOP,     WIDGET_ID_IDC_KEYSTONE_DIR_LEFTTOP,     ID_RESET,       ID_LEFT_BOTTOM,  ID_EXIT,         ID_RIGHT_TOP)    \
	X(ID_RIGHT_TOP,    WIDGET_ID_IDC_KEYSTONE_DIR_RIGHTTOP,    ID_EXIT,        ID_RIGHT_BOTTOM, ID_LEFT_TOP,     ID_LEFT_BOTTOM)  \
	X(ID_LEFT_BOTTOM,  WIDGET_ID_IDC_KEYSTONE_DIR_LEFTBOTTOM,  ID_LEFT_TOP,    ID_RESET,        ID_RIGHT_TOP,    ID_RIGHT_BOTTOM) \
	X(ID_RIGHT_BOTTOM, WIDGET_ID_IDC_KEYSTONE_DIR_RIGHTBOTTOM, ID_RIGHT_TOP,   ID_EXIT,         ID_LEFT_BOTTOM,  ID_RESET)        \
	X(ID_RESET,        WIDGET_ID_IDC_KEYSTONE_4P_RESET,        ID_LEFT_BOTTOM, ID_LEFT_TOP,     ID_RIGHT_BOTTOM, ID_EXIT)         \
	X(ID_EXIT,         WIDGET_ID_IDC_KEYSTONE_4P_EXIT,         ID_RIGHT_BOTTOM,ID_RIGHT_TOP,    ID_RESET,        ID_LEFT_TOP)

enum {
#define X(idx, widget_id, up, down, left, right) idx,
	KEYSTONE_4P_ITEMS()
#undef X
	ID_COUNT
};

static int32_t g_setting_keystone_4p_objs[] = {
#define X(idx, widget_id, up, down, left, right) widget_id,
	KEYSTONE_4P_ITEMS()
#undef X
};

static const int g_focus_map[ID_COUNT][4] = {
#define X(idx, widget_id, up, down, left, right) { up, down, left, right },
	KEYSTONE_4P_ITEMS()
#undef X
};

// ============================================================================

static lv_group_t *g_group = NULL;
static int32_t g_bg_opacity = 255;
static int g_current_focus = ID_LEFT_TOP;
static bool g_edit_mode = false;
static bool g_first_enter = true;
static HSVC::DisMgrApi *g_dis_mgr = nullptr;
static HSVC::DisplayPropertyApi *g_prop_mgr = nullptr;
static HsvcKeystone4pStepsInfo g_keystoneStepsInfo;
static inline bool is_direction_button(int id);

// Direction icon mapping table for each UI focus ID
// Index order matches enum: ID_LEFT_TOP(0), ID_RIGHT_TOP(1), ID_LEFT_BOTTOM(2), ID_RIGHT_BOTTOM(3)
static const struct {
	const void *right_icon;  // Icon for horizontal direction
	const void *down_icon;   // Icon for vertical direction
} g_direction_icon_map[4] = {
	{&img_idb_keystone_right, &img_idb_keystone_down},  // [0] ID_LEFT_TOP: right & down
	{&img_idb_keystone_left,  &img_idb_keystone_down},  // [1] ID_RIGHT_TOP: left & down
	{&img_idb_keystone_right, &img_idb_keystone_up},    // [2] ID_LEFT_BOTTOM: right & up
	{&img_idb_keystone_left,  &img_idb_keystone_up},    // [3] ID_RIGHT_BOTTOM: left & up
};

// Mapping from UI focus ID to steps array index
static const int g_focus_to_steps_idx[4] = {
	0,  // ID_LEFT_TOP     → steps[0] (Top-Left)
	3,  // ID_RIGHT_TOP    → steps[3] (Top-Right)
	1,  // ID_LEFT_BOTTOM  → steps[1] (Bottom-Left)
	2,  // ID_RIGHT_BOTTOM → steps[2] (Bottom-Right)
};

// ============================================================================
// Data Layer: Query functions
// ============================================================================

// Query all 4-point steps from service (single data source)
static bool query_all_steps(HsvcKeystone4pStepsInfo &stepsInfo)
{
	if (!g_dis_mgr) {
		return false;
	}

	int ret = g_dis_mgr->GetKeystone4pSteps(stepsInfo);
	if (ret != 0) {
		printf("[UI] Failed to get keystone 4p steps: %d\n", ret);
		return false;
	}

	return true;
}

// Update single point's steps display to global variable (reuse data)
static void update_point_display(int focus_id, const HsvcKeystone4pStepsInfo *stepsInfo)
{
	if (!is_direction_button(focus_id) || !stepsInfo) {
		return;
	}

	// Map UI focus ID to steps array index
	int steps_idx = g_focus_to_steps_idx[focus_id];

	// Update global variable
	idv_struct_keystone_infoValue keystone_info = flow::getGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_KEYSTONE_INFO_DATA);
	keystone_info.x_value(stepsInfo->steps[steps_idx][0]);
	keystone_info.y_value(stepsInfo->steps[steps_idx][1]);
	flow::setGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_KEYSTONE_INFO_DATA, keystone_info);
}

// ============================================================================
// UI Control Layer: Widget state management
// ============================================================================

// Update cycle control visibility based on focus
static void update_cycle_visibility(int focus_id)
{
	lv_obj_t *cycle = action_get_obj(WIDGET_ID_IDB_KEYSTONE_CYCLE);
	if (!cycle) {
		return;
	}

	// Show cycle when focus is on one of the 4 direction buttons
	if (is_direction_button(focus_id)) {
		lv_obj_clear_flag(cycle, LV_OBJ_FLAG_HIDDEN);
	} else {
		lv_obj_add_flag(cycle, LV_OBJ_FLAG_HIDDEN);
	}
}

// Update direction icons based on current focus point
static void update_direction_icons(int focus_id)
{
	if (!is_direction_button(focus_id)) {
		return;
	}

	lv_obj_t *right_icon = action_get_obj(WIDGET_ID_IDB_KEYSTONE_RIGHT);
	lv_obj_t *down_icon = action_get_obj(WIDGET_ID_IDB_KEYSTONE_DOWN);

	if (!right_icon || !down_icon) {
		return;
	}

	// Update icons from mapping table
	lv_img_set_src(right_icon, g_direction_icon_map[focus_id].right_icon);
	lv_img_set_src(down_icon, g_direction_icon_map[focus_id].down_icon);
}

// ============================================================================
// Unified Focus Change Handler
// ============================================================================

// Handle all UI updates when focus changes (query once, use multiple times)
static void on_focus_changed(int new_focus)
{
	// Update UI controls
	update_cycle_visibility(new_focus);
	update_direction_icons(new_focus);

	// Query steps data once
	HsvcKeystone4pStepsInfo stepsInfo;
	if (query_all_steps(stepsInfo)) {
		// Use queried data to update display
		update_point_display(new_focus, &stepsInfo);
	}
}

// ============================================================================
// Callback Layer: Handle notifications
// ============================================================================

// Display manager notify callback for 4p steps (reuse notification data)
static void DisplayMgrNotifyCallback(Consumer *consumer, const Topic *topic, const Request *request)
{
	(void)consumer;
	(void)topic;

	if (!request || !request->data) {
		return;
	}

	HsvcDisplayMgrNotifyTopic *notify = (HsvcDisplayMgrNotifyTopic *)request->data;

	if (notify->msgType == HSVC_DISPLAYMGR_MSG_SET_KEYSTONE_4P) {
		memcpy(&g_keystoneStepsInfo, &notify->keystoneSteps, sizeof(HsvcKeystone4pStepsInfo));
		action_input_user_event(ACTION_USER_EVENT_KEYSTONE_4P_COORD);
	}
}

static inline bool is_direction_button(int id)
{
	return (id >= ID_LEFT_TOP && id <= ID_RIGHT_BOTTOM);
}

static void set_direction_button_image(int id, bool highlight)
{
	if (!is_direction_button(id))
		return;

	lv_obj_t *container = action_get_obj(g_setting_keystone_4p_objs[id]);
	if (container) {
		lv_obj_t *img = lv_obj_get_child(container, 0);  // 获取第一个子控件（image控件）
		if (img) {
			lv_img_set_src(img, highlight ? &img_idb_keystone_dirs_focus : &img_idb_keystone_dirs);
		}
	}
}

static void enter_edit_mode(void)
{
	if (!is_direction_button(g_current_focus))
		return;
	g_edit_mode = true;
	set_direction_button_image(g_current_focus, true);
}

static void exit_edit_mode(void)
{
	if (g_edit_mode) {
		set_direction_button_image(g_current_focus, false);
		g_edit_mode = false;
	}
}

static void update_focus(int new_focus)
{
	if (new_focus >= 0 && new_focus < ID_COUNT && new_focus != g_current_focus) {
		g_current_focus = new_focus;
		action_lv_group_focus(g_setting_keystone_4p_objs[g_current_focus]);

		// Update all UI elements when focus changes
		on_focus_changed(g_current_focus);
	}
}

static void init_display_items(void)
{
	if (!g_group)
		g_group = action_lv_group_create(g_setting_keystone_4p_objs, ACTION_ARRAY_SIZE(g_setting_keystone_4p_objs));

	// Set background opacity (same as other setting screens)
	//lv_obj_set_style_bg_opa(action_get_obj(WIDGET_ID_IDD_SETTING_KEYSTONE_4P), g_bg_opacity, 0);

	action_input_set_group(g_group);

	if (g_first_enter) {
		g_current_focus = ID_LEFT_TOP;
		g_first_enter = false;
	}
	action_lv_group_focus(g_setting_keystone_4p_objs[g_current_focus]);

	g_edit_mode = false;
}

static void subscribe_keystone_4p_notify_topic(bool subscribe)
{
	Topic topic = TOPIC_HSVC_DISPLAY_NOTIFY;
	Consumer c1 = { .identity = INVALID_IDENTITY, .Notify = DisplayMgrNotifyCallback };
	if (subscribe) {
		SAMGR_SubscribeTopic(&topic, &c1);
	} else {
		SAMGR_UnsubscribeTopic(&topic, &c1);
	}
}

static void __action_on_screen_load_main(const ScreenArgs &args, void *flowState, lv_event_t * e)
{
	g_bg_opacity = 255;
	args.Pop("opacity", g_bg_opacity);

	if (!g_dis_mgr) {
		g_dis_mgr = new HSVC::DisMgrApi();
	}
	if (!g_prop_mgr) {
		g_prop_mgr = new HSVC::DisplayPropertyApi();
	}

	subscribe_keystone_4p_notify_topic(true);

	init_display_items();

	// Query once and use for both print and UI update
	HsvcKeystone4pStepsInfo stepsInfo;
	if (query_all_steps(stepsInfo)) {
		// Initialize UI state (reuse queried data)
		update_cycle_visibility(g_current_focus);
		update_direction_icons(g_current_focus);
		update_point_display(g_current_focus, &stepsInfo);
	} else {
		// Fallback: update UI without steps data
		update_cycle_visibility(g_current_focus);
		update_direction_icons(g_current_focus);
	}
}

void action_setting_keystone_4p_on_screen_load(void *flowState, lv_event_t * e)
{
	action_exec_screen_load(__action_on_screen_load_main, flowState, e);
}

void action_setting_keystone_4p_on_key(void *flowState, lv_event_t * e)
{
	uint32_t key = action_key_event_get_key(e);

	if (is_direction_button(g_current_focus)) {
		if (key == ACTION_USER_EVENT_KEYSTONE_4P_COORD) {
			// Reuse notification data (no redundant query)
			update_point_display(g_current_focus, &g_keystoneStepsInfo);
			return;
		}
	}

	if (g_edit_mode) {
		if (key == HVK_ESCAPE) {
			exit_edit_mode();
		} else if (key == HVK_UP || key == HVK_DOWN || key == HVK_LEFT || key == HVK_RIGHT) {
			// Map current focus to keystone point
			HsvcKeystone4pPoint point;
			switch (g_current_focus) {
			case ID_LEFT_TOP:
				point = HSVC_KEYSTONE_POINT_TOP_LEFT;
				break;
			case ID_RIGHT_TOP:
				point = HSVC_KEYSTONE_POINT_TOP_RIGHT;
				break;
			case ID_LEFT_BOTTOM:
				point = HSVC_KEYSTONE_POINT_BOTTOM_LEFT;
				break;
			case ID_RIGHT_BOTTOM:
				point = HSVC_KEYSTONE_POINT_BOTTOM_RIGHT;
				break;
			default:
				return;
			}

			// Map key to direction
			HsvcKeystone4pDir direction;
			switch (key) {
			case HVK_UP:
				direction = HSVC_KEYSTONE_DIR_UP;
				break;
			case HVK_DOWN:
				direction = HSVC_KEYSTONE_DIR_DOWN;
				break;
			case HVK_LEFT:
				direction = HSVC_KEYSTONE_DIR_LEFT;
				break;
			case HVK_RIGHT:
				direction = HSVC_KEYSTONE_DIR_RIGHT;
				break;
			default:
				return;
			}

			// Call keystone 4p adjustment API
			HsvcKeystone4pParam param;
			param.point = point;
			param.direction = direction;
			int ret = g_dis_mgr->SetKeystone4p(param);

			if (ret != 0) {
				printf("[UI] Keystone 4p adjust failed: %d\n", ret);
			}
		}
		return;
	}

	if (key == HVK_UP) {
		update_focus(g_focus_map[g_current_focus][DIR_UP]);
	} else if (key == HVK_DOWN) {
		update_focus(g_focus_map[g_current_focus][DIR_DOWN]);
	} else if (key == HVK_LEFT) {
		update_focus(g_focus_map[g_current_focus][DIR_LEFT]);
	} else if (key == HVK_RIGHT) {
		update_focus(g_focus_map[g_current_focus][DIR_RIGHT]);
	} else if (key == HVK_ENTER) {
		if (is_direction_button(g_current_focus)) {
			enter_edit_mode();
		}
	} else if (key == HVK_ESCAPE) {
		action_transfer_session_all(SCREEN_ID_IDD_SETTING_KEYSTONE);
		action_set_screen_load_args(SCREEN_ID_IDD_SETTING_KEYSTONE, ScreenArgs("opacity", g_bg_opacity));
		return action_replace_screen(SCREEN_ID_IDD_SETTING_KEYSTONE, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (key == HVK_EPG) {
		return action_replace_screen(SCREEN_ID_IDD_SETTING_VIDEO, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (key == HVK_GREEN) {
		return action_replace_screen(SCREEN_ID_IDD_SETTING_KEYSTONE, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (key == HVK_MENU) {
		return action_replace_screen(SCREEN_ID_IDD_SOURCE, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	}
}

void action_setting_keystone_4p_on_click(void *flowState, lv_event_t * e)
{
	int id = FLOW_USER_DATA_ID(e->user_data);
	int group = FLOW_USER_DATA_EXTRA(e->user_data);

	if (id == WIDGET_ID_IDC_KEYSTONE_DIR_LEFTTOP) {
	} else if (id == WIDGET_ID_IDC_KEYSTONE_DIR_LEFTBOTTOM) {
	} else if (id == WIDGET_ID_IDC_KEYSTONE_DIR_RIGHTTOP) {
	} else if (id == WIDGET_ID_IDC_KEYSTONE_DIR_RIGHTBOTTOM) {
	} else if (id == WIDGET_ID_IDC_KEYSTONE_4P_RESET) {
		if (g_dis_mgr) {
			int ret = g_dis_mgr->ResetKeystone4p();
			if (ret != 0) {
				printf("[UI] Keystone 4p reset failed: %d\n", ret);
			}
		}
	} else if (id == WIDGET_ID_IDC_KEYSTONE_4P_EXIT) {
		printf("preset keystone EIXT!\n");
		action_transfer_session_all(SCREEN_ID_IDD_SETTING_KEYSTONE);
		action_set_screen_load_args(SCREEN_ID_IDD_SETTING_KEYSTONE, ScreenArgs("opacity", g_bg_opacity));
		return action_replace_screen(SCREEN_ID_IDD_SETTING_KEYSTONE, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	}

}

void action_setting_keystone_4p_on_screen_unload(void *flowState, lv_event_t * e)
{
	subscribe_keystone_4p_notify_topic(false);

	action_lv_group_delete(&g_group);
	g_prop_mgr->SaveAll();
}

#else
void action_setting_keystone_4p_on_click(void *flowState, lv_event_t * e) { }
void action_setting_keystone_4p_on_key(void *flowState, lv_event_t * e) { }
void action_setting_keystone_4p_on_screen_load(void *flowState, lv_event_t * e) { }
void action_setting_keystone_4p_on_screen_unload(void *flowState, lv_event_t * e) { }
#endif
