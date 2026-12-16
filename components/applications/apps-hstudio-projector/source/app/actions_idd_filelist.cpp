#include "screens.h"
#include "actions.h"
#ifdef CONFIG_ENABLE_SCREEN_ID_IDD_FILELIST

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

#define MATRIX_ROW 3
#define MATRIX_COL 4
#define MATRIX_NUM (MATRIX_ROW * MATRIX_COL)

#define ACTION_USER_EVENT_DISK_IS_REMOVED            ACTION_USER_EVENT(SCREEN_ID_IDD_FILELIST, 0)
#define ACTION_USER_EVENT_UPDATE_FILELIST_IMAGES     ACTION_USER_EVENT(SCREEN_ID_IDD_FILELIST, 1)
#define ACTION_USER_EVENT_PAGEUP                     ACTION_USER_EVENT(SCREEN_ID_IDD_FILELIST, 2)
#define ACTION_USER_EVENT_PAGEDOWN                   ACTION_USER_EVENT(SCREEN_ID_IDD_FILELIST, 3)

struct filelist_display_info {
	int is_root;   /* current list is the root list or not */
	int id;        /* index of focused item in current list. id = -1 for the first RETURN item */
	unsigned int total;     /* total file/dir count in current folder */
	unsigned int dir_count; /* total sub-folder count in current folder */
};

struct filelist_item {
	int idx;
	unsigned int hash;
	unsigned int type;
	const char *name;
	bool empty;
	bool isdir;
	bool isreturn;
	int image;
	lv_img_dsc_t *lv_img[2];
	int lv_img_idx;
};

static int32_t g_session_id = INVALID_SESSION_ID;
static int32_t g_av_session_id = INVALID_SESSION_ID;
static HSVC::FmgrApi *g_fmgr;
static HSVC::AvApi *g_av;
static unsigned int g_type_filter;
static bool g_recursive = false;
static char *g_current_dir;
static char *g_full_path;
static std::vector<filelist_display_info> g_filelist_info_array;
static filelist_display_info g_filelist_info;
static filelist_item *g_filelist_items;
static std::vector<HsvcFmgrItem> *g_fmgr_items;
static lv_group_t *g_group;

static int32_t g_filelist_objs[12] = {
	WIDGET_ID_IDC_FILELIST_ITEM_00,
	WIDGET_ID_IDC_FILELIST_ITEM_01,
	WIDGET_ID_IDC_FILELIST_ITEM_02,
	WIDGET_ID_IDC_FILELIST_ITEM_03,
	WIDGET_ID_IDC_FILELIST_ITEM_04,
	WIDGET_ID_IDC_FILELIST_ITEM_05,
	WIDGET_ID_IDC_FILELIST_ITEM_06,
	WIDGET_ID_IDC_FILELIST_ITEM_07,
	WIDGET_ID_IDC_FILELIST_ITEM_08,
	WIDGET_ID_IDC_FILELIST_ITEM_09,
	WIDGET_ID_IDC_FILELIST_ITEM_10,
	WIDGET_ID_IDC_FILELIST_ITEM_11
};

static int32_t g_label_objs[12] = {
	WIDGET_ID_IDC_FILELIST_ITEM_00_LABEL,
	WIDGET_ID_IDC_FILELIST_ITEM_01_LABEL,
	WIDGET_ID_IDC_FILELIST_ITEM_02_LABEL,
	WIDGET_ID_IDC_FILELIST_ITEM_03_LABEL,
	WIDGET_ID_IDC_FILELIST_ITEM_04_LABEL,
	WIDGET_ID_IDC_FILELIST_ITEM_05_LABEL,
	WIDGET_ID_IDC_FILELIST_ITEM_06_LABEL,
	WIDGET_ID_IDC_FILELIST_ITEM_07_LABEL,
	WIDGET_ID_IDC_FILELIST_ITEM_08_LABEL,
	WIDGET_ID_IDC_FILELIST_ITEM_09_LABEL,
	WIDGET_ID_IDC_FILELIST_ITEM_10_LABEL,
	WIDGET_ID_IDC_FILELIST_ITEM_11_LABEL
};

static inline int id2focus(int id)
{
	return (id + 1) % MATRIX_NUM;
}

static inline int id2startid(int id)
{
	int pages = (id + 1) / MATRIX_NUM;
	return pages * MATRIX_NUM - 1;
}

static inline int focus2id(int startid, int focus)
{
	return startid + focus;
}

static inline int id2startfmgrid(int id)
{
	int pages = (id + 1) / MATRIX_NUM;
	int sid = pages * MATRIX_NUM - 1;
	if (sid < 0)
		return 0;
	return sid;
}

static inline void __action_lv_label_set_circular(int32_t obj_id)
{
	static lv_obj_t * prev_obj = NULL;
	lv_obj_t *obj = action_get_obj(obj_id);
	if (prev_obj && prev_obj != obj)
		lv_label_set_long_mode(prev_obj, LV_LABEL_LONG_WRAP);
	if (lv_label_get_long_mode(obj) != LV_LABEL_LONG_SCROLL_CIRCULAR)
		lv_label_set_long_mode(obj, LV_LABEL_LONG_SCROLL_CIRCULAR);
	prev_obj = obj;
}

static void fmgr_notify_callback(Consumer *consumer, const Topic *topic, const Request *request)
{
	HsvcFmgrNotifyTopic *notify = (HsvcFmgrNotifyTopic *)request->data;
	(void)consumer;
	(void)topic;

	if (g_session_id == INVALID_SESSION_ID)
		return;
	switch (notify->notifyType) {
	case HSVC_FMGR_NOTIFY_USB_UNMOUNT:
	case HSVC_FMGR_NOTIFY_SD_UNMOUNT:
		if (action_is_path_on_drive(g_current_dir, "/media", notify->mountPoint)) {
			action_input_user_event(ACTION_USER_EVENT_DISK_IS_REMOVED);
		}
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

static void transcode_notify_callback(Consumer *consumer, const Topic *topic, const Request *request)
{
	HsvcAvNotifyTopic *notify = (HsvcAvNotifyTopic *)request->data;
	(void)consumer;
	(void)topic;

	if (action_get_current_screen_id() != SCREEN_ID_IDD_FILELIST)
		return;
	if (g_av_session_id == INVALID_SESSION_ID)
		return;
	if (notify->notifyType != HSVC_AV_NOTIFY_TRANSCODE_ASYNC_FINISHED_ONE)
		return;
	unsigned int hash = notify->transcodeResponse.opaque;
	bool found = false;
	unsigned int i;
	for (i = 0; i < MATRIX_NUM; i++) {
		if (hash == g_filelist_items[i].hash) {
			found = true;
			break;
		}
	}
	if (found == false)
		return;
	filelist_item *f = &g_filelist_items[i];
	unsigned int j = f->lv_img_idx = !f->lv_img_idx;
	if (f->lv_img[j]) {
		::free(f->lv_img[j]);
		f->lv_img[j] = NULL;
	}
	f->lv_img[j] = (lv_img_dsc_t *)::malloc(sizeof(lv_img_dsc_t) + notify->transcodeResponse.size);
	if (f->lv_img[j] == NULL)
		return;
#if LVGL_VERSION_MAJOR >= 9
	f->lv_img[j]->header.magic = LV_IMAGE_HEADER_MAGIC;
	f->lv_img[j]->header.cf = LV_COLOR_FORMAT_RAW;
#else
	f->lv_img[j]->header.cf = LV_IMG_CF_RAW;
	f->lv_img[j]->header.always_zero = 0;
	f->lv_img[j]->header.reserved = 0;
#endif
	f->lv_img[j]->header.w = notify->transcodeResponse.width;
	f->lv_img[j]->header.h = notify->transcodeResponse.height;
	f->lv_img[j]->data_size = notify->transcodeResponse.size;
	f->lv_img[j]->data = (const uint8_t *)f->lv_img[j] + sizeof(lv_img_dsc_t);
	memcpy((void *)f->lv_img[j]->data, notify->transcodeResponse.data, notify->transcodeResponse.size);
	f->image = (int)f->lv_img[j];
	action_input_user_event(ACTION_USER_EVENT_UPDATE_FILELIST_IMAGES);
}

static void subscribe_transcode_notify_topic(bool subscribe)
{
	Topic topic = TOPIC_HSVC_AV_NOTIFY;
	Consumer c1 = { .identity = INVALID_IDENTITY, .Notify = transcode_notify_callback };
	if (subscribe)
		SAMGR_SubscribeTopic(&topic, &c1);
	else
		SAMGR_UnsubscribeTopic(&topic, &c1);
}

static void on_close_session(int32_t sessionId, void *cookie)
{
	g_session_id = INVALID_SESSION_ID;
	subscribe_notify_topic(false);
	g_filelist_info_array.resize(0);
	g_filelist_info.is_root = 1;
	g_filelist_info.id = -1;
	g_filelist_info.total = 0;
	g_filelist_info.dir_count = 0;
	::free(g_current_dir);
	::free(g_full_path);
	for (int i = 0; i < MATRIX_NUM * 2; i++) {
		if (g_filelist_items[i].lv_img[0])
			::free((void *)g_filelist_items[i].lv_img[0]);
		if (g_filelist_items[i].lv_img[1])
			::free((void *)g_filelist_items[i].lv_img[1]);
	}
	::free(g_filelist_items);
	delete g_fmgr_items;
	printf("[Close session of filelist]\r\n");
}

static void on_close_av_session(int32_t sessionId, void *cookie)
{
	g_av_session_id = INVALID_SESSION_ID;
	subscribe_transcode_notify_topic(false);
}

static void init_display_items(void)
{
	if (!g_group)
		g_group = action_lv_group_create(g_filelist_objs, ACTION_ARRAY_SIZE(g_filelist_objs));
	action_input_set_group(g_group);
	flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_TOP_STATUS, false);

	ArrayOfidv_struct_filelist_itemValue items(MATRIX_NUM);

	for (unsigned i = 0; i < items.size(); i++) {
		idv_struct_filelist_itemValue val;
		if (i == 0) {
			val.isreturn(true);
			val.isdir(false);
			val.empty(false);
			val.idx(-1);
			val.image((int32_t)&img_idb_return);
			items.at(i, val);
		} else {
			val.empty(true);
			val.isdir(false);
			val.isreturn(false);
			val.idx(-1);
			val.image(0);
			items.at(i, val);
		}
	}
	flow::setGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_FILELIST_ITEM_ARRAY, items);
}

static void update_filelist_image_display(void)
{
	ArrayOfidv_struct_filelist_itemValue items = flow::getGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_FILELIST_ITEM_ARRAY);
	for (unsigned i = 0; i < MATRIX_NUM; i++) {
		idv_struct_filelist_itemValue val = items.at(i);
		if (val.image() != g_filelist_items[i].image && g_filelist_items[i].idx != -1) {
			val.image(g_filelist_items[i].image);
			items.at(i, val);
		}
	}
}

static void update_filelist(bool newlist = 0)
{
	int count = 0;
	auto sid = id2startfmgrid(g_filelist_info.id);
	if (g_filelist_info.total == 0 || newlist)
		g_fmgr->NewFileList(g_current_dir, g_filelist_info.dir_count, g_filelist_info.total);
	if (g_filelist_info.total > 0)
		count = g_fmgr->GetItems(sid, MATRIX_NUM * 2, *g_fmgr_items);

	for (unsigned i = 0; i < MATRIX_NUM * 2; i++) {
		g_filelist_items[i].name = NULL;
		if (sid == 0 && i == 0) {
			g_filelist_items[i].isreturn = true;
			g_filelist_items[i].empty = false;
			g_filelist_items[i].idx = -1;
			g_filelist_items[i].image = (int32_t)&img_idb_return;
			g_filelist_items[i].type = 0;
		} else if (sid == 0 && (int)i <= count) {
			g_filelist_items[i].isreturn = false;
			g_filelist_items[i].empty = false;
			g_filelist_items[i].idx = sid + i - 1;
			g_filelist_items[i].hash = g_fmgr_items->at(i - 1).hash;
			g_filelist_items[i].type = g_fmgr_items->at(i - 1).type;
			g_filelist_items[i].name = g_fmgr_items->at(i - 1).name;
		} else if ((int)i < count) {
			g_filelist_items[i].isreturn = false;
			g_filelist_items[i].empty = false;
			g_filelist_items[i].idx = sid + i;
			g_filelist_items[i].hash = g_fmgr_items->at(i).hash;
			g_filelist_items[i].type = g_fmgr_items->at(i).type;
			g_filelist_items[i].name = g_fmgr_items->at(i).name;
		} else {
			g_filelist_items[i].empty = true;
			g_filelist_items[i].isreturn = false;
			g_filelist_items[i].idx = -1;
			g_filelist_items[i].image = 0;
			g_filelist_items[i].type = 0;
		}

		if (g_filelist_items[i].type == HSVC_FMGR_FILE_TYPE_DIR)
			g_filelist_items[i].isdir = true;
		else
			g_filelist_items[i].isdir = false;

		if (g_filelist_items[i].type == HSVC_FMGR_FILE_TYPE_DIR) {
			g_filelist_items[i].image = (int32_t)&img_idb_dir;
		} else if (g_filelist_items[i].type == HSVC_FMGR_FILE_TYPE_VIDEO) {
			g_filelist_items[i].image = (int32_t)&img_idb_filelist_video;
		} else if (g_filelist_items[i].type == HSVC_FMGR_FILE_TYPE_PHOTO) {
			g_filelist_items[i].image = (int32_t)&img_idb_filelist_photo;
		} else if (g_filelist_items[i].type == HSVC_FMGR_FILE_TYPE_MUSIC) {
			g_filelist_items[i].image = (int32_t)&img_idb_filelist_music;
		} else if (g_filelist_items[i].type == HSVC_FMGR_FILE_TYPE_TXT || g_filelist_items[i].type == HSVC_FMGR_FILE_TYPE_EBOOK) {
			g_filelist_items[i].image = (int32_t)&img_idb_filelist_ebook;
		} else if (g_filelist_items[i].type) {
			g_filelist_items[i].image = (int32_t)&img_idb_filelist_video;
		}
	}

	ArrayOfidv_struct_filelist_itemValue items = flow::getGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_FILELIST_ITEM_ARRAY);
	int total_pages = (g_filelist_info.total + MATRIX_NUM) / MATRIX_NUM;
	int current_page = ((g_filelist_info.id + 1) / MATRIX_NUM) + 1;
	char page_text[32];
	sprintf(page_text, "%d / %d", current_page, total_pages);
	for (unsigned i = 0; i < MATRIX_NUM; i++) {
		idv_struct_filelist_itemValue val;
		val.isreturn(g_filelist_items[i].isreturn);
		val.isdir(g_filelist_items[i].isdir);
		val.empty(g_filelist_items[i].empty);
		if (g_filelist_items[i].name != NULL)
			val.name(g_filelist_items[i].name);
		else
			val.name("");
		val.idx(g_filelist_items[i].idx);
		val.image(g_filelist_items[i].image);
		items.at(i, val);
	}
	action_lv_group_focus(g_filelist_objs[id2focus(g_filelist_info.id)]);
	__action_lv_label_set_circular(g_label_objs[id2focus(g_filelist_info.id)]);
	lv_label_set_text(action_get_obj(WIDGET_ID_IDC_BAR_LABEL_1), g_current_dir);
	lv_label_set_text(action_get_obj(WIDGET_ID_IDC_BAR_LABEL_2), page_text);

	unsigned int numSubtt;
	bool first = true;
	HsvcAvTranscodeReq *req = (HsvcAvTranscodeReq *)::malloc(sizeof(*req));
	if (!req)
		return;
	::memset(req, 0, sizeof(*req));
	for (unsigned i = 0; i < MATRIX_NUM * 2; i++) {
		if ((g_filelist_items[i].type & (HSVC_FMGR_FILE_TYPE_VIDEO | HSVC_FMGR_FILE_TYPE_PHOTO | HSVC_FMGR_FILE_TYPE_MUSIC)) == 0)
			continue;
		if (g_fmgr->GetItemFullPath(g_filelist_items[i].idx, numSubtt, g_full_path))
			continue;
		req->uri[0] = '\0';
		strcat(req->uri, g_full_path);
		req->width = 160;
		req->height = 160;
		req->explicit_start_time = 0.3;
		req->mode = (g_filelist_items[i].type & HSVC_FMGR_FILE_TYPE_PHOTO) ? AV_TRANSCODE_MODE_FIT : AV_TRANSCODE_MODE_CENTER;
		req->format = AV_TRANSCODE_FORMAT_JPG;
		req->opaque = g_filelist_items[i].hash;
		if (first) {
			g_av->TranscodeAsyncWithPrio(*req);
			first = false;
		} else {
			g_av->TranscodeAsync(*req);
		}
	}
	::free(req);
}

static void __action_on_screen_load_main(const ScreenArgs &args, void *flowState, lv_event_t * e)
{
	init_display_items();

	if (g_session_id == INVALID_SESSION_ID) {
		g_current_dir = (char *)::malloc(HSVC_FMGR_MAX_PATH_LEN);
		if (!g_current_dir)
			return;
		g_full_path = (char *)::malloc(HSVC_FMGR_MAX_PATH_LEN);
		if (!g_full_path) {
			::free(g_current_dir);
			return;
		}
		g_filelist_items = (filelist_item *)::malloc(sizeof(filelist_item) * MATRIX_NUM * 2);
		if (!g_filelist_items) {
			::free(g_current_dir);
			::free(g_full_path);
			return;
		}
		g_fmgr_items = new std::vector<HsvcFmgrItem>;
		if (!g_fmgr_items) {
			::free(g_current_dir);
			::free(g_full_path);
			::free(g_filelist_items);
			return;
		}
		memset(g_filelist_items, 0, sizeof(filelist_item) * MATRIX_NUM * 2);
		g_current_dir[0] = '\0';
		g_full_path[0] = '\0';
		g_session_id = SAMGR_CreateSession("filelist");
		action_register_session(g_session_id);
		Binder binder = {on_close_session, NULL};
		SAMGR_AddSessionBinder(g_session_id, &binder, NULL);
		subscribe_notify_topic(true);
	}

	if (g_av_session_id == INVALID_SESSION_ID) {
		g_av_session_id = SAMGR_CreateSession("transcode");
		action_register_session(g_av_session_id);
		Binder binder = {on_close_av_session, NULL};
		SAMGR_AddSessionBinder(g_av_session_id, &binder, NULL);
		subscribe_transcode_notify_topic(true);
	}

	args.Pop("type-filter", g_type_filter);
	args.Pop("recursive", g_recursive);
	args.Pop("start-id", g_filelist_info.id);
	const char *str;
	if (args.Pop("start-path", str)) {
		g_current_dir[0] = '\0';
		strncat(g_current_dir, str, HSVC_FMGR_MAX_PATH_LEN - 1);
		g_filelist_info.is_root = 1;
		g_filelist_info.id = -1;
		g_filelist_info.total = 0;
		g_filelist_info.dir_count = 0;
		g_filelist_info_array.resize(0);
	}

	if (g_current_dir[0] == '\0')
		return;

	if (!g_fmgr)
		g_fmgr = new HSVC::FmgrApi();
	if (!g_av)
		g_av = new HSVC::AvApi();

	g_fmgr->SetParams(g_type_filter, g_recursive);
	g_fmgr->OpenSession(g_session_id);
	g_av->OpenSession(g_av_session_id);

	update_filelist();
}

void action_filelist_on_screen_load(void *flowState, lv_event_t * e)
{
	action_exec_screen_load(__action_on_screen_load_main, flowState, e);
}

static void fmgr_get_parent_path(char *path)
{
	char *lastSlash = strrchr(path, '/');
	*lastSlash = '\0';
}

static void __action_filelist_on_return(void *flowState, lv_event_t * e)
{
	if (g_filelist_info.is_root) {
		return action_push_screen(SCREEN_ID_IDD_DISKLIST, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else {
		g_filelist_info = g_filelist_info_array.back();
		g_filelist_info_array.pop_back();
		action_lv_group_focus(g_filelist_objs[id2focus(g_filelist_info.id)]);
		__action_lv_label_set_circular(g_label_objs[id2focus(g_filelist_info.id)]);
		fmgr_get_parent_path(g_current_dir);
		update_filelist(true);
	}
}

void action_filelist_on_key(void *flowState, lv_event_t * e)
{
	uint32_t key = action_key_event_get_key(e);
	if (key == HVK_ESCAPE)
		return __action_filelist_on_return(flowState, e);

	int id = g_filelist_info.id;
	int total = g_filelist_info.total;
	int pages = (total + MATRIX_NUM - 1) / MATRIX_NUM;
	int sid = id2startfmgrid(g_filelist_info.id);
	if (key == ACTION_USER_EVENT_DISK_IS_REMOVED) {
		return action_push_screen(SCREEN_ID_IDD_MULTIMEDIA, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (key == ACTION_USER_EVENT_UPDATE_FILELIST_IMAGES) {
		update_filelist_image_display();
	} else if (key == HVK_EPG) {
		action_transfer_session_all(SCREEN_ID_IDD_SETTING_VIDEO);
		return action_push_screen(SCREEN_ID_IDD_SETTING_VIDEO, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (key == HVK_GREEN) {
		action_transfer_session_all(SCREEN_ID_IDD_SETTING_KEYSTONE);
		return action_push_screen(SCREEN_ID_IDD_SETTING_KEYSTONE, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (key == HVK_MENU) {
		action_transfer_session_all(SCREEN_ID_IDD_SOURCE);
		return action_push_screen(SCREEN_ID_IDD_SOURCE, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (key == HVK_UP) {
		id -= MATRIX_COL;
		if (id < -1) {
			id += pages * MATRIX_NUM;
			while (id > (total - 1))
				id -= 4;
			if (id < -1)
				id = -1;
		}
	} else if (key == HVK_DOWN) {
		id += MATRIX_COL;
		if (id >= total) {
			id -= pages * MATRIX_NUM;
			while (id < -1)
				id += 4;
			while (id >= total)
				id--;
		}
	} else if (key == HVK_LEFT) {
		id--;
		if (id < -1)
			id = total - 1;
	} else if (key == HVK_RIGHT) {
		id++;
		if (id >= total)
			id = -1;
	} else if (key == HVK_P_UP || key == ACTION_USER_EVENT_PAGEUP) {
		if (pages > 0) {
			id = id2startid(id);
			id -= MATRIX_NUM;
			if (id < -1)
				id += pages * MATRIX_NUM;
		}
	} else if (key == HVK_P_DOWN || key == ACTION_USER_EVENT_PAGEDOWN) {
		if (pages > 0) {
			id = id2startid(id);
			id += MATRIX_NUM;
			if (id >= total)
				id -= pages * MATRIX_NUM;
		}
	}

	g_filelist_info.id = id;

	if (id2startfmgrid(g_filelist_info.id) != sid)
		update_filelist();
	action_lv_group_focus(g_filelist_objs[id2focus(g_filelist_info.id)]);
	__action_lv_label_set_circular(g_label_objs[id2focus(g_filelist_info.id)]);
}

void action_filelist_on_click(void *flowState, lv_event_t * e)
{
	int id = FLOW_USER_DATA_ID(e->user_data);
	int i = FLOW_USER_DATA_EXTRA(e->user_data);

	int pages = (g_filelist_info.total + MATRIX_NUM - 1) / MATRIX_NUM;
	if (i == 12) {
		if (id == WIDGET_ID_IDC_FILELIST_PREV_PAGE)
			return action_input_user_event(ACTION_USER_EVENT_PAGEUP);
		else if (id == WIDGET_ID_IDC_FILELIST_NEXT_PAGE)
			return action_input_user_event(ACTION_USER_EVENT_PAGEDOWN);
		else if (id == WIDGET_ID_IDC_FILELIST_BACK)
			return __action_filelist_on_return(flowState, e);
		else
			return;
	}
	ArrayOfidv_struct_filelist_itemValue items = flow::getGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_FILELIST_ITEM_ARRAY);
	int idx = items.at(i).idx();
	int old_id = g_filelist_info.id;
	g_filelist_info.id = focus2id(id2startid(g_filelist_info.id), i);

	if (items.at(i).isreturn()) {
		__action_filelist_on_return(flowState, e);
	} else if (items.at(i).isdir()) {
		g_filelist_info_array.push_back(g_filelist_info);
		g_filelist_info.is_root = 0;
		g_filelist_info.id = -1;
		g_filelist_info.total = 0;
		g_filelist_info.dir_count = 0;
		init_display_items();
		action_lv_group_focus(g_filelist_objs[0]);
		__action_lv_label_set_circular(g_label_objs[0]);
		unsigned int numSubtt;
		if (g_fmgr->GetItemFullPath(idx, numSubtt, g_current_dir) == 0)
			update_filelist(true);
	} else {
		ScreenArgs args;
		args.Push("start-id", idx);
		args.Push("filelist-session", g_session_id);
		if (g_type_filter & HSVC_FMGR_FILE_TYPE_VIDEO) {
			action_transfer_session(g_session_id, SCREEN_ID_IDD_VIDEO);
			action_set_screen_load_args(SCREEN_ID_IDD_FILELIST, args);
			return action_push_screen(SCREEN_ID_IDD_VIDEO, LV_SCR_LOAD_ANIM_NONE, 0, 0);
		} else if (g_type_filter & HSVC_FMGR_FILE_TYPE_MUSIC) {
			action_transfer_session(g_session_id, SCREEN_ID_IDD_MUSIC);
			action_set_screen_load_args(SCREEN_ID_IDD_FILELIST, args);
			return action_push_screen(SCREEN_ID_IDD_MUSIC, LV_SCR_LOAD_ANIM_NONE, 0, 0);
		} else if (g_type_filter & HSVC_FMGR_FILE_TYPE_PHOTO) {
			action_transfer_session(g_session_id, SCREEN_ID_IDD_PHOTO);
			action_set_screen_load_args(SCREEN_ID_IDD_FILELIST, args);
			return action_push_screen(SCREEN_ID_IDD_PHOTO, LV_SCR_LOAD_ANIM_NONE, 0, 0);
		} else if (g_type_filter & HSVC_FMGR_FILE_TYPE_TXT) {
			action_transfer_session(g_session_id, SCREEN_ID_IDD_EBOOK);
			args.Push("dir-path", (const char *)g_current_dir);
			action_set_screen_load_args(SCREEN_ID_IDD_FILELIST, args);
			return action_push_screen(SCREEN_ID_IDD_EBOOK, LV_SCR_LOAD_ANIM_NONE, 0, 0);
		}
	}
}

void action_filelist_on_screen_unload(void *flowState, lv_event_t * e)
{
	int32_t new_screen_id = action_get_current_screen_id();
	if (new_screen_id != SCREEN_ID_IDD_DISKLIST && new_screen_id != SCREEN_ID_IDD_MULTIMEDIA && new_screen_id != SCREEN_ID_IDD_FILELIST)
		flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_TOP_STATUS, true);
}
#else
void action_filelist_on_screen_load(void *flowState, lv_event_t * e) { }
void action_filelist_on_screen_unload(void *flowState, lv_event_t * e) { }
void action_filelist_on_click(void *flowState, lv_event_t * e) { }
void action_filelist_on_key(void *flowState, lv_event_t * e) { }
#endif
