#include "screens.h"
#include "actions.h"
#ifdef CONFIG_ENABLE_SCREEN_ID_IDD_DISKLIST

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <pthread.h>
#include <getopt.h>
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

// clang-format off
#define ACTION_USER_EVENT_UPDATE_DISKLIST           ACTION_USER_EVENT(SCREEN_ID_IDD_DISKLIST, 0)
// clang-format on

#define DISKITEM_NUM (6)
#define ICON_LEAVE  "\uf112"
#define ICON_FOLDER "\uf07b"

static int32_t g_session_id = INVALID_SESSION_ID;
static HSVC::FmgrApi *g_fmgr;
static unsigned int g_type_filter;
static unsigned int g_disk_num;
static char *g_full_path;
static std::vector<HsvcFmgrItem> *g_fmgr_items;
static std::vector<unsigned int> g_disk_hash;
static lv_group_t *g_group;

static void subscribe_notify_topic(bool subscribe);
static void update_disklist(void);

static void init_display_items(void)
{
	if (!g_group)
		g_group = action_lv_group_create(NULL, 0);
	action_input_set_group(g_group);
	flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_TOP_STATUS, false);
}

static void on_close_session(int32_t sessionId, void *cookie)
{
	g_session_id = INVALID_SESSION_ID;
	subscribe_notify_topic(false);
	if (g_full_path) {
		::free(g_full_path);
		g_full_path = NULL;
	}
	if (g_fmgr_items) {
		delete g_fmgr_items;
		g_fmgr_items = NULL;
	}
	printf("[Close session of disklist]\r\n");
}

static int format_disk_name(int index, char *buf, int buflen)
{
	const int base = 'Z' - 'A' + 1;
	char *begin = buf;
	char *end = buf + buflen;
	char *p;
	int unit;
	index += 2;

	p = end - 1;
	*p = '\0';
	unit = base;
	do {
		if (p == begin)
			return -1;
		*--p = 'A' + (index % unit);
		index = (index / unit) - 1;
	} while (index >= 0);

	memmove(begin, p, end - p);

	return 0;
}

static int get_disk_index(unsigned int hash)
{
	unsigned int ret;
	unsigned int i, j = -1;
	for (i = 0; i < g_disk_hash.size(); i++) {
		if (g_disk_hash[i] == 0 && j == -1)
			j = i;
		if (g_disk_hash[i] == hash)
			return i;
	}
	if (j != -1) {
		g_disk_hash[j] = hash;
		return j;
	}
	g_disk_hash.resize(i + 1);
	g_disk_hash[i] = hash;
	return (int)i;
}

static void clear_disk_hash(void)
{
	auto num = g_fmgr_items->size();
	for (auto i = 0; i < g_disk_hash.size(); i++) {
		if (g_disk_hash[i] == 0)
			continue;
		int j = 0;
		for (j = 0; j < num; j++) {
			if (g_disk_hash[i] == g_fmgr_items->at(j).hash)
				break;
		}
		if (j == num)
			g_disk_hash[i] = 0;
	}
}

static void set_disklist_item_content(lv_obj_t *obj_item, const HsvcFmgrItem &fmgr_item)
{
	uint32_t i = (uint32_t)lv_obj_get_user_data(obj_item);
	lv_obj_t *icon = lv_obj_get_child(obj_item, 0);
	if (icon)
		lv_label_set_text(icon, i == 0 ? ICON_LEAVE : ICON_FOLDER);
	lv_obj_t *button_obj = lv_obj_get_child(obj_item, 1);
	if (button_obj) {
		lv_obj_t *label = lv_obj_get_child(button_obj, 0);
		if (label) {
			if (i == 0) {
				lv_label_set_text(label, fmgr_item.name);
			} else {
				auto hash = fmgr_item.hash;
				int index = get_disk_index(hash);
				char buf[4];
				format_disk_name(index, buf, 4);
				lv_label_set_text(label, buf);
			}
		}
	}
}

static lv_obj_t *get_focus_obj_from_list_item(lv_obj_t *obj_item)
{
	// 返回container的子对象button
	return lv_obj_get_child(obj_item, 1);
}

static void update_disklist(void)
{
	int num = 0;
	unsigned int totalCount;
	int index_arr[DISKITEM_NUM];
	g_fmgr->NewFileList("/media", g_disk_num, totalCount);
	if (g_disk_num > 0)
		num = g_fmgr->GetItems(0, DISKITEM_NUM, *g_fmgr_items);
	else
		g_fmgr_items->clear();

	clear_disk_hash();
	// insert the return item to the head
	HsvcFmgrItem return_item = { 0 };
	strcpy(return_item.name, get_var_ids(get_var_idv_language_id(), TEXTS_IDS_RETURN));
	g_fmgr_items->insert(g_fmgr_items->begin(), return_item);

	action_update_list_content(WIDGET_ID_IDC_DISKLIST_LIST, g_group, *g_fmgr_items,
		set_disklist_item_content, UpdateListFocusMode::eReserve, get_focus_obj_from_list_item);
}

static void fmgr_notify_callback(Consumer *consumer, const Topic *topic, const Request *request)
{
	HsvcFmgrNotifyTopic *notify = (HsvcFmgrNotifyTopic *)request->data;
	(void)consumer;
	(void)topic;

	if (action_get_current_screen_id() != SCREEN_ID_IDD_DISKLIST)
		return;
	if (g_session_id == INVALID_SESSION_ID)
		return;
	switch (notify->notifyType) {
	case HSVC_FMGR_NOTIFY_USB_MOUNT:
	case HSVC_FMGR_NOTIFY_SD_MOUNT:
	case HSVC_FMGR_NOTIFY_USB_UNMOUNT:
	case HSVC_FMGR_NOTIFY_SD_UNMOUNT:
		action_input_user_event(ACTION_USER_EVENT_UPDATE_DISKLIST);
		break;
	default:
		break;
	}
}

static void subscribe_notify_topic(bool subscribe)
{
	Topic topic = TOPIC_HSVC_FMGR_NOTIFY;
	Consumer c1 = { .identity = INVALID_IDENTITY, .Notify = fmgr_notify_callback };
	if (subscribe)
		SAMGR_SubscribeTopic(&topic, &c1);
	else
		SAMGR_UnsubscribeTopic(&topic, &c1);
}

static void __action_on_screen_load_main(const ScreenArgs &args, void *flowState, lv_event_t * e)
{
	init_display_items();

	g_disk_num = 0;

	args.Pop("type-filter", g_type_filter);

	if (!g_fmgr)
		g_fmgr = new HSVC::FmgrApi(HSVC_FMGR_FILE_TYPE_DIR, 0);

	if (g_session_id == INVALID_SESSION_ID) {
		g_full_path = (char *)::malloc(HSVC_FMGR_MAX_PATH_LEN);
		if (!g_full_path)
			return;
		g_fmgr_items = new std::vector<HsvcFmgrItem>;
		if (!g_fmgr_items) {
			::free(g_full_path);
			return;
		}
		g_session_id = SAMGR_CreateSession("disklist");
		action_register_session(g_session_id);
		Binder binder = {on_close_session, NULL};
		SAMGR_AddSessionBinder(g_session_id, &binder, NULL);
		subscribe_notify_topic(true);
	}

	g_fmgr->OpenSession(g_session_id);
	update_disklist();
}

void action_disklist_on_screen_load(void *flowState, lv_event_t * e)
{
	action_exec_screen_load(__action_on_screen_load_main, flowState, e);
}

void action_disklist_on_key(void *flowState, lv_event_t * e)
{
	uint32_t key = action_key_event_get_key(e);

	if (key == HVK_LEFT) {
		action_lv_group_focus_prev(g_group);
	} else if (key == HVK_RIGHT) {
		action_lv_group_focus_next(g_group);
	} else if (key == HVK_ESCAPE) {
		return action_push_screen(SCREEN_ID_IDD_MULTIMEDIA, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (key == HVK_EPG) {
		return action_push_screen(SCREEN_ID_IDD_SETTING_VIDEO, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (key == HVK_GREEN) {
		return action_push_screen(SCREEN_ID_IDD_SETTING_KEYSTONE, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (key == HVK_MENU) {
		return action_push_screen(SCREEN_ID_IDD_SOURCE, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (key == ACTION_USER_EVENT_UPDATE_DISKLIST) {
		update_disklist();
	}
}

void action_disklist_on_click(void *flowState, lv_event_t * e)
{
	unsigned int i = (unsigned int)e->user_data;
	lv_obj_t *obj = (lv_obj_t *)lv_event_get_target(e);
	lv_obj_t *obj_focus = get_focus_obj_from_list_item(obj);

	if (obj_focus)
		action_lv_group_focus_obj(obj_focus);
	if (i == 0) {
		return action_push_screen(SCREEN_ID_IDD_MULTIMEDIA, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else {
		unsigned int numSubtt = 0;
		if (g_fmgr->GetItemFullPath(i - 1, numSubtt, g_full_path))
			return;
		ScreenArgs args;
		args.Push("type-filter", g_type_filter);
		args.Push("start-path", g_full_path);
		action_set_screen_load_args(SCREEN_ID_IDD_FILELIST, args);
		return action_push_screen(SCREEN_ID_IDD_FILELIST, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	}
}

void action_disklist_on_screen_unload(void *flowState, lv_event_t * e)
{
	int32_t new_screen_id = action_get_current_screen_id();
	if (new_screen_id != SCREEN_ID_IDD_DISKLIST && new_screen_id != SCREEN_ID_IDD_MULTIMEDIA && new_screen_id != SCREEN_ID_IDD_FILELIST)
		flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_TOP_STATUS, true);
}
#else
void action_disklist_on_click(void *flowState, lv_event_t * e) { }
void action_disklist_on_key(void *flowState, lv_event_t * e) { }
void action_disklist_on_screen_load(void *flowState, lv_event_t * e) { }
void action_disklist_on_screen_unload(void *flowState, lv_event_t * e) { }
#endif
