#include "screens.h"
#include "actions.h"
#ifdef CONFIG_ENABLE_SCREEN_ID_IDD_SETTING_KEYSTONE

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
#include "actions_public.hpp"
#include "actions_public_resource_id.h"

// User event for angle update (thread-safe communication)
#define ACTION_USER_EVENT_KEYSTONE_ANGLE  ACTION_USER_EVENT(SCREEN_ID_IDD_SETTING_KEYSTONE, 0)

static lv_group_t *g_group = NULL;
static int32_t g_setting_keystone_objs[] = {
	WIDGET_ID_IDC_SETTING_KEYSTONE_TAB_KEYSTONE,
	WIDGET_ID_IDC_SETTING_KEYSTONE_TOP,
	WIDGET_ID_IDC_SETTING_KEYSTONE_RESET,
	WIDGET_ID_IDC_SETTING_KEYSTONE_BOTTOM,
	WIDGET_ID_IDC_SETTING_KEYSTONE_4P_MANUAL,
	WIDGET_ID_IDC_SETTING_KEYSTONE_ANGLE_YAW,
	WIDGET_ID_IDC_SETTING_KEYSTONE_ANGLE_PITCH,
	WIDGET_ID_IDC_SETTING_KEYSTONE_ANGLE_ROLL,
};
static int32_t g_bg_opacity = 255;
static HSVC::DisMgrApi *g_dis_mgr = nullptr;
static HSVC::DisplayPropertyApi *g_prop_mgr = nullptr;
static HsvcKeystoneAngleInfo g_keystoneAngleInfo;  // Global buffer for thread-safe data passing

// ============================================================================
// Utility Layer: Format conversion
// ============================================================================

// Convert angle integer (��100) to formatted string "xx.x" (1 decimal place)
// Example: 1050 �� "10.5", -530 �� "-5.3", 1000 �� "10.0"
static void format_angle_to_string(int angle_x100, char *buffer, size_t size)
{
	int integer_part = angle_x100 / 100;
	int decimal_part = angle_x100 % 100;
	
	if (decimal_part < 0) {
		decimal_part = -decimal_part;
	}
	
	// Convert to 1 decimal place (divide by 10)
	// ���磺50 �� 5, 05 �� 0
	decimal_part = decimal_part / 10;
	
	if (angle_x100 < 0 && integer_part == 0) {
		// Handle -0.x case
		snprintf(buffer, size, "-0.%01d", decimal_part);
	} else {
		snprintf(buffer, size, "%d.%01d", integer_part, decimal_part);
	}
}

// ============================================================================
// Data Layer: Query functions
// ============================================================================

// Query keystone angle information (single data source)
static bool query_keystone_angle(HsvcKeystoneAngleInfo &angleInfo)
{
	if (!g_dis_mgr) {
		return false;
	}
	
	int ret = g_dis_mgr->GetKeystoneAngle(angleInfo);
	if (ret != 0) {
		printf("[UI] Failed to get keystone angle: %d\n", ret);
		return false;
	}
	
	return true;
}

// Update angle display to global variable (must be called in LVGL main thread)
static void update_angle_display(const HsvcKeystoneAngleInfo *angleInfo)
{
	if (!angleInfo) {
		return;
	}
	
	idv_struct_keystone_infoValue keystone_info = 
		flow::getGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_KEYSTONE_INFO_DATA);
	
	// Format angles to strings
	char yaw_str[16], pitch_str[16], roll_str[16];
	format_angle_to_string(angleInfo->yaw, yaw_str, sizeof(yaw_str));
	format_angle_to_string(angleInfo->pitch, pitch_str, sizeof(pitch_str));
	format_angle_to_string(angleInfo->roll, roll_str, sizeof(roll_str));
	
	// Update all angles to global variable
	keystone_info.yaw(yaw_str);
	keystone_info.pitch(pitch_str);
	keystone_info.roll(roll_str);
	
	flow::setGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_KEYSTONE_INFO_DATA, keystone_info);
}

// ============================================================================
// Callback Layer: Handle notifications (thread-safe)
// ============================================================================

// Display manager notify callback for angle (runs in SAMGR service thread)
static void DisplayMgrNotifyCallback(Consumer *consumer, const Topic *topic, const Request *request)
{
	(void)consumer;
	(void)topic;
	
	if (!request || !request->data) {
		return;
	}
	
	HsvcDisplayMgrNotifyTopic *notify = (HsvcDisplayMgrNotifyTopic *)request->data;
	
	if (notify->msgType == HSVC_DISPLAYMGR_MSG_SET_KEYSTONE_ANGLE) {
		// Save notification data to global buffer (thread-safe data passing)
		memcpy(&g_keystoneAngleInfo, &notify->keystoneAngle, sizeof(HsvcKeystoneAngleInfo));
		
		// Send user event to LVGL main thread (thread-safe UI update)
		action_input_user_event(ACTION_USER_EVENT_KEYSTONE_ANGLE);
	}
}

static void subscribe_keystone_angle_notify_topic(bool subscribe)
{
	Topic topic = TOPIC_HSVC_DISPLAY_NOTIFY;
	Consumer c1 = { .identity = INVALID_IDENTITY, .Notify = DisplayMgrNotifyCallback };
	if (subscribe) {
		SAMGR_SubscribeTopic(&topic, &c1);
	} else {
		SAMGR_UnsubscribeTopic(&topic, &c1);
	}
}

static void init_display_items(void)
{
	if (!g_group)
		g_group = action_lv_group_create(g_setting_keystone_objs, ACTION_ARRAY_SIZE(g_setting_keystone_objs));
	lv_obj_set_style_bg_opa(action_get_obj(WIDGET_ID_IDC_SETTING_KEYSTONE_CONTAINER_MAIN), g_bg_opacity, 0);
	action_input_set_group(g_group);

	static auto once_call = [&](){
		HsvcChipId chipId = actions_get_chip_id(); 
		if (HSVC_CHIP_ID_HC17XX == chipId) {
			//Do not show up down keystone
			lv_obj_add_flag(action_get_obj(WIDGET_ID_IDC_SETTING_KEYSTONE_TOP), LV_OBJ_FLAG_HIDDEN);
			lv_obj_add_flag(action_get_obj(WIDGET_ID_IDC_SETTING_KEYSTONE_RESET), LV_OBJ_FLAG_HIDDEN);
			lv_obj_add_flag(action_get_obj(WIDGET_ID_IDC_SETTING_KEYSTONE_BOTTOM), LV_OBJ_FLAG_HIDDEN);

	#ifdef BR2_PACKAGE_MANUAL_4P_KEYSTONE_ANGLE_DISABLE
			lv_obj_add_flag(action_get_obj(WIDGET_ID_IDC_SETTING_KEYSTONE_ANGLE_YAW), LV_OBJ_FLAG_HIDDEN);
			lv_obj_add_flag(action_get_obj(WIDGET_ID_IDC_SETTING_KEYSTONE_ANGLE_PITCH), LV_OBJ_FLAG_HIDDEN);
			lv_obj_add_flag(action_get_obj(WIDGET_ID_IDC_SETTING_KEYSTONE_ANGLE_ROLL), LV_OBJ_FLAG_HIDDEN);
	#endif

		} else {
			// 15xx/16xx do not support keystone 4p
			lv_obj_add_flag(action_get_obj(WIDGET_ID_IDC_SETTING_KEYSTONE_4P_MANUAL), LV_OBJ_FLAG_HIDDEN);
			lv_obj_add_flag(action_get_obj(WIDGET_ID_IDC_SETTING_KEYSTONE_ANGLE_YAW), LV_OBJ_FLAG_HIDDEN);
			lv_obj_add_flag(action_get_obj(WIDGET_ID_IDC_SETTING_KEYSTONE_ANGLE_PITCH), LV_OBJ_FLAG_HIDDEN);
			lv_obj_add_flag(action_get_obj(WIDGET_ID_IDC_SETTING_KEYSTONE_ANGLE_ROLL), LV_OBJ_FLAG_HIDDEN);
		}
		return 0;
	}();

}

static void __action_on_screen_load_main(const ScreenArgs &args, void *flowState, lv_event_t *e)
{
	g_bg_opacity = 255;
	args.Pop("opacity", g_bg_opacity);

	if (!g_dis_mgr)
		g_dis_mgr = new HSVC::DisMgrApi();
	if (!g_prop_mgr)
		g_prop_mgr = new HSVC::DisplayPropertyApi();

	// Subscribe to angle notifications
	subscribe_keystone_angle_notify_topic(true);
	
	// Query once and use for both print and UI update
	HsvcKeystoneAngleInfo angleInfo;
	if (query_keystone_angle(angleInfo)) {
		// Update UI display
		update_angle_display(&angleInfo);
	}

	init_display_items();
}

void action_setting_keystone_on_screen_load(void *flowState, lv_event_t *e)
{
	action_exec_screen_load(__action_on_screen_load_main, flowState, e);
}

void action_setting_keystone_on_key(void *flowState, lv_event_t *e)
{
	uint32_t key = action_key_event_get_key(e);
	
	// Handle angle update event from notification (in LVGL main thread, thread-safe)
	if (key == ACTION_USER_EVENT_KEYSTONE_ANGLE) {
		update_angle_display(&g_keystoneAngleInfo);
		return;
	}
	
	if (key == HVK_ESCAPE || key == ACTION_TIMER_USER_EVENT_SETTING_MENU_EXIT) {
		if (key == HVK_ESCAPE && lv_group_get_focused(g_group) != action_get_obj(WIDGET_ID_IDC_SETTING_KEYSTONE_TAB_KEYSTONE)) {
			return action_lv_group_focus(WIDGET_ID_IDC_SETTING_KEYSTONE_TAB_KEYSTONE);
		}
		action_lv_group_focus(g_setting_keystone_objs[0]);
		return action_pop_screen(LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} if (key == HVK_UP) {
		action_lv_group_focus_prev(g_group);
	} else if (key == HVK_DOWN) {
		action_lv_group_focus_next(g_group);
	} else if (key == HVK_LEFT) {
		if(lv_group_get_focused(g_group) == action_get_obj(WIDGET_ID_IDC_SETTING_KEYSTONE_TAB_KEYSTONE)) {
		#ifdef CONFIG_ENABLE_SCREEN_ID_IDD_SETTING_BLUETOOTH
			action_transfer_session_all(SCREEN_ID_IDD_SETTING_BLUETOOTH);
			action_set_screen_load_args(SCREEN_ID_IDD_SETTING_BLUETOOTH, ScreenArgs("opacity", g_bg_opacity));
			return action_replace_screen(SCREEN_ID_IDD_SETTING_BLUETOOTH, LV_SCR_LOAD_ANIM_NONE, 0, 0);
		#endif
			action_transfer_session_all(SCREEN_ID_IDD_SETTING_SYSTEM);
			action_set_screen_load_args(SCREEN_ID_IDD_SETTING_SYSTEM, ScreenArgs("opacity", g_bg_opacity));
			return action_replace_screen(SCREEN_ID_IDD_SETTING_SYSTEM, LV_SCR_LOAD_ANIM_NONE, 0, 0);
		} else if (lv_group_get_focused(g_group) == action_get_obj(WIDGET_ID_IDC_SETTING_KEYSTONE_ANGLE_YAW)) {
			HsvcKeystoneAngleAdjustParam param = {HSVC_KEYSTONE_ANGLE_YAW, HSVC_KEYSTONE_ANGLE_DOWN};
			g_dis_mgr->SetKeystoneAngle(param);
		} else if (lv_group_get_focused(g_group) == action_get_obj(WIDGET_ID_IDC_SETTING_KEYSTONE_ANGLE_PITCH)) {
			HsvcKeystoneAngleAdjustParam param = {HSVC_KEYSTONE_ANGLE_PITCH, HSVC_KEYSTONE_ANGLE_DOWN};
			g_dis_mgr->SetKeystoneAngle(param);
		} else if (lv_group_get_focused(g_group) == action_get_obj(WIDGET_ID_IDC_SETTING_KEYSTONE_ANGLE_ROLL)) {
			HsvcKeystoneAngleAdjustParam param = {HSVC_KEYSTONE_ANGLE_ROLL, HSVC_KEYSTONE_ANGLE_DOWN};
			g_dis_mgr->SetKeystoneAngle(param);
		}
	} else if (key == HVK_RIGHT) {
		if(lv_group_get_focused(g_group) == action_get_obj(WIDGET_ID_IDC_SETTING_KEYSTONE_TAB_KEYSTONE)) {
			action_transfer_session_all(SCREEN_ID_IDD_SETTING_VIDEO);
			action_set_screen_load_args(SCREEN_ID_IDD_SETTING_VIDEO, ScreenArgs("opacity", g_bg_opacity));
			return action_replace_screen(SCREEN_ID_IDD_SETTING_VIDEO, LV_SCR_LOAD_ANIM_NONE, 0, 0);
		} else if (lv_group_get_focused(g_group) == action_get_obj(WIDGET_ID_IDC_SETTING_KEYSTONE_ANGLE_YAW)) {
			HsvcKeystoneAngleAdjustParam param = {HSVC_KEYSTONE_ANGLE_YAW, HSVC_KEYSTONE_ANGLE_UP};
			g_dis_mgr->SetKeystoneAngle(param);
		} else if (lv_group_get_focused(g_group) == action_get_obj(WIDGET_ID_IDC_SETTING_KEYSTONE_ANGLE_PITCH)) {
			HsvcKeystoneAngleAdjustParam param = {HSVC_KEYSTONE_ANGLE_PITCH, HSVC_KEYSTONE_ANGLE_UP};
			g_dis_mgr->SetKeystoneAngle(param);
		} else if (lv_group_get_focused(g_group) == action_get_obj(WIDGET_ID_IDC_SETTING_KEYSTONE_ANGLE_ROLL)) {
			HsvcKeystoneAngleAdjustParam param = {HSVC_KEYSTONE_ANGLE_ROLL, HSVC_KEYSTONE_ANGLE_UP};
			g_dis_mgr->SetKeystoneAngle(param);
		}
	} else if (key == HVK_MENU) {
		action_transfer_session_all(SCREEN_ID_IDD_SOURCE);
		action_lv_group_focus(g_setting_keystone_objs[0]);
		return action_replace_screen(SCREEN_ID_IDD_SOURCE, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	}
}

static void set_keystone(HsvcKeystoneDir dir)
{
	if (g_dis_mgr)
		g_dis_mgr->SetKeystone(dir);
}

static void reset_keystone(void)
{
	if (g_dis_mgr)
		g_dis_mgr->ResetKeystone();
}

void action_setting_keystone_on_click(void *flowState, lv_event_t *e)
{
	int id = FLOW_USER_DATA_ID(e->user_data);
	int group = FLOW_USER_DATA_EXTRA(e->user_data);

	if (id == WIDGET_ID_IDC_SETTING_KEYSTONE_RETURN || group == 3) {
		return action_pop_screen(LV_SCR_LOAD_ANIM_NONE, 0, 0);
	}

	if (group == 2 || id == WIDGET_ID_IDC_SETTING_KEYSTONE_TAB_KEYSTONE || group == 1)
		action_lv_group_focus(id);
	
	ScreenArgs args("opacity", g_bg_opacity);
	if (id == WIDGET_ID_IDC_SETTING_KEYSTONE_TOP) {
		set_keystone(HSVC_KEYSTONE_TOP);
	} else if (id == WIDGET_ID_IDC_SETTING_KEYSTONE_RESET) {
		reset_keystone();
	} else if (id == WIDGET_ID_IDC_SETTING_KEYSTONE_BOTTOM) {
		set_keystone(HSVC_KEYSTONE_BOTTOM);
#ifdef CONFIG_ENABLE_SCREEN_ID_IDD_SETTING_KEYSTONE_4P
	} else if (id == WIDGET_ID_IDC_SETTING_KEYSTONE_4P_MANUAL) {
		action_transfer_session_all(SCREEN_ID_IDD_SETTING_KEYSTONE_4P);
		action_set_screen_load_args(SCREEN_ID_IDD_SETTING_KEYSTONE_4P, args);
		return action_replace_screen(SCREEN_ID_IDD_SETTING_KEYSTONE_4P, LV_SCR_LOAD_ANIM_NONE, 0, 0);
#endif
	} else if (id == WIDGET_ID_IDC_SETTING_KEYSTONE_ANGLE_YAW) {
		HsvcKeystoneAngleAdjustParam param = {HSVC_KEYSTONE_ANGLE_YAW, HSVC_KEYSTONE_ANGLE_RESET};
		g_dis_mgr->SetKeystoneAngle(param);
	} else if (id == WIDGET_ID_IDC_SETTING_KEYSTONE_ANGLE_PITCH) {
		HsvcKeystoneAngleAdjustParam param = {HSVC_KEYSTONE_ANGLE_PITCH, HSVC_KEYSTONE_ANGLE_RESET};
		g_dis_mgr->SetKeystoneAngle(param);
	} else if (id == WIDGET_ID_IDC_SETTING_KEYSTONE_ANGLE_ROLL) {
		HsvcKeystoneAngleAdjustParam param = {HSVC_KEYSTONE_ANGLE_ROLL, HSVC_KEYSTONE_ANGLE_RESET};
		g_dis_mgr->SetKeystoneAngle(param);
	} 
	else if (id == WIDGET_ID_IDC_SETTING_KEYSTONE_TAB_VIDEO) {
		action_transfer_session_all(SCREEN_ID_IDD_SETTING_VIDEO);
		action_set_screen_load_args(SCREEN_ID_IDD_SETTING_VIDEO, args);
		return action_replace_screen(SCREEN_ID_IDD_SETTING_VIDEO, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (id == WIDGET_ID_IDC_SETTING_KEYSTONE_TAB_AUDIO) {
		action_transfer_session_all(SCREEN_ID_IDD_SETTING_AUDIO);
		action_set_screen_load_args(SCREEN_ID_IDD_SETTING_AUDIO, args);
		return action_replace_screen(SCREEN_ID_IDD_SETTING_AUDIO, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (id == WIDGET_ID_IDC_SETTING_KEYSTONE_TAB_SYSTEM) {
		action_transfer_session_all(SCREEN_ID_IDD_SETTING_SYSTEM);
		action_set_screen_load_args(SCREEN_ID_IDD_SETTING_SYSTEM, args);
		return action_replace_screen(SCREEN_ID_IDD_SETTING_SYSTEM, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (id == WIDGET_ID_IDC_SETTING_KEYSTONE_TAB_BLUETOOTH) {
		action_transfer_session_all(SCREEN_ID_IDD_SETTING_BLUETOOTH);
		action_set_screen_load_args(SCREEN_ID_IDD_SETTING_BLUETOOTH, args);
		return action_replace_screen(SCREEN_ID_IDD_SETTING_BLUETOOTH, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	}
}

void action_setting_keystone_on_screen_unload(void *flowState, lv_event_t *e)
{
	// Unsubscribe from angle notifications
	subscribe_keystone_angle_notify_topic(false);
	
	//do not delete g_group, so it can focus former item while return for submenu
	//action_lv_group_delete(&g_group);
	g_prop_mgr->SaveAll();
}
#else
void action_setting_keystone_on_click(void *flowState, lv_event_t * e) { }
void action_setting_keystone_on_key(void *flowState, lv_event_t * e) { }
void action_setting_keystone_on_screen_load(void *flowState, lv_event_t * e) { }
void action_setting_keystone_on_screen_unload(void *flowState, lv_event_t * e) { }
#endif
