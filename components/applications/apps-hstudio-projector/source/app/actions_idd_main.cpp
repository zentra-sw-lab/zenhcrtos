#include "screens.h"
#include "actions.h"
#ifdef CONFIG_ENABLE_SCREEN_ID_IDD_MAIN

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

static int g_focus = 0;
static lv_group_t *g_group;
static int32_t g_main_objs[] = {
	WIDGET_ID_IDC_MAIN_SOURCE,
#ifdef	WIDGET_ID_IDC_MAIN_NETWORK
	WIDGET_ID_IDC_MAIN_NETWORK,
#endif
	WIDGET_ID_IDC_MAIN_MULTIMEDIA,
#ifdef	WIDGET_ID_IDC_MAIN_P2P
	WIDGET_ID_IDC_MAIN_P2P,
#endif
#ifdef	WIDGET_ID_IDC_MAIN_WIREDCAST
	WIDGET_ID_IDC_MAIN_WIREDCAST,
#endif	
#ifdef	WIDGET_ID_IDC_MAIN_WIRELESSCAST
	WIDGET_ID_IDC_MAIN_WIRELESSCAST,
#endif
	WIDGET_ID_IDC_MAIN_SETTING,
#ifdef	WIDGET_ID_IDC_MAIN_IPTV
	WIDGET_ID_IDC_MAIN_IPTV
#endif
};

#define ENTRY_CNT	sizeof(g_main_objs)/sizeof(g_main_objs[0])

static idv_struct_network_infoValue g_net_info;

static void init_display_items(void)
{
	if (!g_group)
		g_group = action_lv_group_create(g_main_objs, ACTION_ARRAY_SIZE(g_main_objs));
	action_input_set_group(g_group);
}

static void __action_on_screen_load_main(const ScreenArgs &args, void *flowState, lv_event_t * e)
{
	init_display_items();

	// restore the focus
	if (g_group && g_focus >= 0 && g_focus < ENTRY_CNT) {
		action_lv_group_focus(g_main_objs[g_focus]);
	}

	HSVC::AppPropertyApi g_app_prop_api;
	g_app_prop_api.SetAppScreenId(SCREEN_ID_IDD_MAIN);
	g_app_prop_api.SaveAll();

	g_net_info = flow::getGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_NETWORK_INFO);

	idv_struct_factory_setting_dataValue factory_data = flow::getGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_FACTORY_SETTING_DATA);
	factory_data.channel(0); //0:cvbs screen, 1:hdmi screen, 2:mp
	static int g_initialized = [&]() {
		HSVC::DisMgrApi dis_mgr;
		dis_mgr.ResetPlayerZoom();
		return 0;
	} ();
}

void action_main_on_screen_load(void *flowState, lv_event_t * e)
{
	action_exec_screen_load(__action_on_screen_load_main, flowState, e);
}

static int calculate_entry_focus(uint32_t key, int current_id, int total)
{
	if (total < 1 || current_id < 0 || current_id >= total) 
		return current_id;	

	// Calculate the count of rows.
	int up_rows = (total + 1) / 2;
	int down_rows = total - up_rows;

	// Get the row/col index of current entry
	int row = (current_id < up_rows) ? 0 : 1;
	int col = (row == 0) ? current_id : (current_id - up_rows);

	switch (key) {
		case HVK_UP:
		case HVK_DOWN: {
			// keep the col index
			int target_row = (row == 0) ? 1 : 0;
			int max_col = (target_row == 0) ? up_rows : down_rows;
			if (col < max_col) {
				return (target_row == 0) ? col : (up_rows + col);
			}
			break;
		}
		case HVK_LEFT: {
			// loop switch
			if (row == 0) {
				return (col == 0) ? (up_rows + down_rows - 1) : (current_id - 1);
			} else {
				return (col == 0) ? (up_rows - 1) : (current_id - 1);
			}
		}
		case HVK_RIGHT: {
			// loop switch
			if (row == 0) {
				return (col == up_rows - 1) ? up_rows : (current_id + 1);
			} else {
				return (col == down_rows - 1) ? 0 : (current_id + 1);
			}
		}
	}

	return current_id;
}

void action_main_on_key(void *flowState, lv_event_t * e)
{
	uint32_t key = action_key_event_get_key(e);
	int focus = g_focus;

	if (key == HVK_UP || key == HVK_DOWN ||
		key == HVK_LEFT || key == HVK_RIGHT) {
		focus = calculate_entry_focus(key, focus, ENTRY_CNT);
	} else if (key == HVK_MENU) {
		return action_push_screen(SCREEN_ID_IDD_SOURCE, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (key == HVK_EPG) {
		return action_push_screen(SCREEN_ID_IDD_SETTING_VIDEO, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (key == HVK_GREEN) {
		return action_push_screen(SCREEN_ID_IDD_SETTING_KEYSTONE, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	}

	if (focus != g_focus) {
		g_focus = focus;
		action_lv_group_focus(g_main_objs[focus]);
	}
}

static int get_entry_index_by_id(int32_t id)
{
	int entry_cnt = ENTRY_CNT;
	for (int i = 0; i < entry_cnt; i ++) {
		if (g_main_objs[i] == id)
			return i;
	}

	printf("[WARNING] get_entry_index_by_id: menu item id %ld not found in g_main_objs, using default index 0\n", id);
	return 0;
}

void action_main_on_click(void *flowState, lv_event_t * e)
{
	int id = FLOW_USER_DATA_ID(e->user_data);

	g_focus = get_entry_index_by_id(id);
	action_lv_group_focus(id);
	
	if (id == WIDGET_ID_IDC_MAIN_SOURCE) {
		return action_push_screen(SCREEN_ID_IDD_SOURCE, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	}
#ifdef 	WIDGET_ID_IDC_MAIN_NETWORK
	else if (id == WIDGET_ID_IDC_MAIN_NETWORK) {
		return action_push_screen(SCREEN_ID_IDD_NETWORK, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} 
#endif
	else if (id == WIDGET_ID_IDC_MAIN_MULTIMEDIA) {
#ifdef CONFIG_ENABLE_SCREEN_ID_IDD_MULTIMEDIA
		return action_push_screen(SCREEN_ID_IDD_MULTIMEDIA, LV_SCR_LOAD_ANIM_NONE, 0, 0);
#else
		return action_push_screen(SCREEN_ID_IDD_FILELIST, LV_SCR_LOAD_ANIM_NONE, 0, 0);
#endif
	} 
#ifdef 	WIDGET_ID_IDC_MAIN_P2P
	else if (id == WIDGET_ID_IDC_MAIN_P2P) {
		HsvcNetMgrNetInfo resp;
		HSVC::NetMgrApi net_mgr;
		if (net_mgr.GetNetInfo(resp) != 0) {
			printf("[Get Net Info failed]\r\n");
			return;
		}
		if (!resp.wifiOnOff) {
			const char *msg = get_var_ids(get_var_idv_language_id(), TEXTS_IDS_WIFI_IS_OFF);
			set_var_idv_top_text_msg(msg);
			action_msg_popup(WIDGET_ID_IDC_TOP_MSG, true, 2000);
		} else if (resp.state == HSVC_NETMGR_STATE_NODEVICE
					|| resp.state == HSVC_NETMGR_STATE_DEVICE_DETECTED) {
			const char *msg = get_var_ids(get_var_idv_language_id(), TEXTS_IDS_WIFI_NOT_EXIST);
			set_var_idv_top_text_msg(msg);
			action_msg_popup(WIDGET_ID_IDC_TOP_MSG, true, 1000);
		} else {
			return action_push_screen(SCREEN_ID_IDD_P2P, LV_SCR_LOAD_ANIM_NONE, 0, 0);
		}
	} 
#endif
	else if (id == WIDGET_ID_IDC_MAIN_WIREDCAST) {	
		return action_push_screen(SCREEN_ID_IDD_WIREDCAST, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	}
#ifdef 	WIDGET_ID_IDC_MAIN_WIRELESSCAST
	else if (id == WIDGET_ID_IDC_MAIN_WIRELESSCAST) {
		HsvcNetMgrNetInfo resp;
		HSVC::NetMgrApi net_mgr;
		if (net_mgr.GetNetInfo(resp) != 0) {
			printf("[Get Net Info failed]\r\n");
			return;
		}
		if (resp.wifiOnOff) {
#ifdef 	CONFIG_ENABLE_SCREEN_ID_IDD_WIRELESSCAST_SELECT
			return action_push_screen(SCREEN_ID_IDD_WIRELESSCAST_SELECT, LV_SCR_LOAD_ANIM_NONE, 0, 0);
#else
			return action_push_screen(SCREEN_ID_IDD_WIRELESSCAST, LV_SCR_LOAD_ANIM_NONE, 0, 0);
#endif
		} else {
			const char *msg = get_var_ids(get_var_idv_language_id(), TEXTS_IDS_WIFI_IS_OFF);
			set_var_idv_top_text_msg(msg);
			action_msg_popup(WIDGET_ID_IDC_TOP_MSG, true, 2000);
		}
	}
#endif
	else if (id == WIDGET_ID_IDC_MAIN_SETTING) {
		return action_push_screen(SCREEN_ID_IDD_SETTING_VIDEO, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	}
#ifdef 	WIDGET_ID_IDC_MAIN_IPTV
	else if (id == WIDGET_ID_IDC_MAIN_IPTV) {
		if (g_net_info.wifi_connected()) {
			return action_push_screen(SCREEN_ID_IDD_IPTV, LV_SCR_LOAD_ANIM_NONE, 0, 0);
		} else {
			const char *msg = get_var_ids(get_var_idv_language_id(), TEXTS_IDS_WIFI_NOT_CONNECTING);
			set_var_idv_top_text_msg(msg);
			action_msg_popup(WIDGET_ID_IDC_TOP_MSG, true, 2000);
		}
	}
#endif
}

void action_main_on_screen_unload(void *flowState, lv_event_t * e)
{
}
#else
void action_main_on_click(void *flowState, lv_event_t * e) { }
void action_main_on_key(void *flowState, lv_event_t * e) { }
void action_main_on_screen_load(void *flowState, lv_event_t * e) { }
void action_main_on_screen_unload(void *flowState, lv_event_t * e) { }
#endif
