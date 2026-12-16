#include "screens.h"
#include "actions.h"
#ifdef CONFIG_ENABLE_SCREEN_ID_IDD_WIRELESSCAST_SELECT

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

static int g_focus;
static lv_group_t *g_group;
static int32_t g_wirelesscast_select_objs[] = {
	WIDGET_ID_IDC_WIRELESSCAST_SELECT_MIRACAST,
	WIDGET_ID_IDC_WIRELESSCAST_SELECT_DLNA,
	WIDGET_ID_IDC_WIRELESSCAST_SELECT_AIRCAST,
};

typedef enum {
	CAST_EN_NONE = 0,
	CAST_EN_MIRACAST,
	CAST_EN_DLNA,
	CAST_EN_AIRCAST,
} cast_en_type;

#define WIRELESSCAST_SELECT_ENTRY_CNT	sizeof(g_wirelesscast_select_objs)/sizeof(g_wirelesscast_select_objs[0])

static void init_display_items(void)
{
	if (!g_group)
		g_group = action_lv_group_create(g_wirelesscast_select_objs, ACTION_ARRAY_SIZE(g_wirelesscast_select_objs));
	action_input_set_group(g_group);
}

static void __action_on_screen_load_wirelesscast_select(const ScreenArgs &args, void *flowState, lv_event_t * e)
{
	init_display_items();
}

void action_wirelesscast_select_on_screen_load(void *flowState, lv_event_t * e)
{
	action_exec_screen_load(__action_on_screen_load_wirelesscast_select, flowState, e);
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

void action_wirelesscast_select_on_key(void *flowState, lv_event_t * e)
{
	uint32_t key = action_key_event_get_key(e);
	int focus = g_focus;

	if (key == HVK_UP || key == HVK_DOWN ||
		key == HVK_LEFT || key == HVK_RIGHT) {
		focus = calculate_entry_focus(key, focus, WIRELESSCAST_SELECT_ENTRY_CNT);
	} else if (key == HVK_MENU) {
		return action_push_screen(SCREEN_ID_IDD_SOURCE, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (key == HVK_EPG) {
		return action_push_screen(SCREEN_ID_IDD_SETTING_VIDEO, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (key == HVK_GREEN) {
		return action_push_screen(SCREEN_ID_IDD_SETTING_KEYSTONE, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (key == HVK_ESCAPE) {
		return action_push_screen(SCREEN_ID_IDD_MAIN, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	}

	if (focus != g_focus) {
		g_focus = focus;
		action_lv_group_focus(g_wirelesscast_select_objs[focus]);
	}
}

static int get_cur_entry_index(void)
{
	lv_obj_t *obj = lv_group_get_focused(g_group);
	if (NULL == obj)
		return 0;

	int focus_id = action_get_objid(obj);
	int entry_cnt = WIRELESSCAST_SELECT_ENTRY_CNT;
	for (int i = 0; i < entry_cnt; i ++) {
		if (g_wirelesscast_select_objs[i] == focus_id)
			return i;
	}

	return 0;
}

void action_wirelesscast_select_on_click(void *flowState, lv_event_t * e)
{
	int id = FLOW_USER_DATA_ID(e->user_data);
	g_focus = get_cur_entry_index();
	action_lv_group_focus(id);

	if (id == WIDGET_ID_IDC_WIRELESSCAST_SELECT_MIRACAST) {
		ScreenArgs args;
		args.Push("cast_en_type", CAST_EN_MIRACAST);
		action_set_screen_load_args(SCREEN_ID_IDD_IPTV_VIDEO, args);
		return action_push_screen(SCREEN_ID_IDD_WIRELESSCAST_SPLIT, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (id == WIDGET_ID_IDC_WIRELESSCAST_SELECT_DLNA) {
		ScreenArgs args;
		args.Push("cast_en_type", CAST_EN_DLNA);
		action_set_screen_load_args(SCREEN_ID_IDD_IPTV_VIDEO, args);
		return action_push_screen(SCREEN_ID_IDD_WIRELESSCAST_SPLIT, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (id == WIDGET_ID_IDC_WIRELESSCAST_SELECT_AIRCAST) {
		ScreenArgs args;
		args.Push("cast_en_type", CAST_EN_AIRCAST);
		action_set_screen_load_args(SCREEN_ID_IDD_IPTV_VIDEO, args);
		return action_push_screen(SCREEN_ID_IDD_WIRELESSCAST_SPLIT, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (id == WIDGET_ID_IDC_WIRELESSCAST_SELECT_BACK) {
		return action_push_screen(SCREEN_ID_IDD_MAIN, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	}
}

void action_wirelesscast_select_on_screen_unloaded(void *flowState, lv_event_t * e)
{
}

void action_wirelesscast_select_on_screen_unload(void *flowState, lv_event_t * e)
{
}

#else
void action_wirelesscast_select_on_screen_load(void *flowState, lv_event_t * e) { }
void action_wirelesscast_select_on_key(void *flowState, lv_event_t * e) { }
void action_wirelesscast_select_on_click(void *flowState, lv_event_t * e) { }
void action_wirelesscast_select_on_screen_unload(void *flowState, lv_event_t * e) { }
void action_wirelesscast_select_on_screen_unloaded(void *flowState, lv_event_t * e) { }
#endif
