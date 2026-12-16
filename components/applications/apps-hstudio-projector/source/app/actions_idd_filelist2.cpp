#include "screens.h"
#include "actions.h"
#include <map>
#include <string>
#include <vector>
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

#define ACTION_USER_EVENT_DISK_IS_REMOVED ACTION_USER_EVENT(SCREEN_ID_IDD_FILELIST, 0)
#define ACTION_USER_EVENT_UPDATE_FILELIST ACTION_USER_EVENT(SCREEN_ID_IDD_FILELIST, 1)
#define ACTION_USER_EVENT_UPDATE_DRIVER ACTION_USER_EVENT(SCREEN_ID_IDD_FILELIST, 2)

struct filelist_display_info {
	int is_root; /* current list is the root list or not */
	int id; /* index of focused item in current list. id = -1 for the first RETURN item */
	unsigned int total; /* total file/dir count in current folder */
	unsigned int dir_count; /* total sub-folder count in current folder */
};

enum MediaType {
	MEDIA_VIDEO = HSVC_FMGR_FILE_TYPE_VIDEO,
	MEDIA_MUSIC = HSVC_FMGR_FILE_TYPE_MUSIC,
	MEDIA_PHOTO = HSVC_FMGR_FILE_TYPE_PHOTO,
	MEDIA_EBOOK = HSVC_FMGR_FILE_TYPE_TXT
};

static std::map<MediaType, std::vector<HsvcFmgrItem> > g_media_folders_map;
static std::map<MediaType, std::vector<int> > g_media_folder_index_map;
static std::vector<int> g_dir_index_map;
static unsigned int dirindex;
static std::vector<unsigned int> g_disk_hash;
static int32_t g_driver_session_id = INVALID_SESSION_ID;
static int32_t g_dir_session_id = INVALID_SESSION_ID;
static int32_t g_session_id = INVALID_SESSION_ID;
static char *g_current_dir;
static char *g_driver_dir;
static char *g_full_path;
static std::vector<HsvcFmgrItem> *g_fmgr_driveritems;
static std::vector<HsvcFmgrItem> *g_fmgr_items;
static std::vector<HsvcFmgrItem> *g_fmgr_fileitems;
static lv_group_t *g_group;
static lv_group_t *g_file_group;
static lv_group_t *g_dir_group;
static lv_group_t *g_multimedia_group;
static lv_group_t *g_driver_group;
static std::vector<filelist_display_info> g_filelist_info_array;
static filelist_display_info g_filelist_info;
static filelist_display_info g_driverlist_info;
static unsigned int g_type_filter;
static bool g_recursive = false;
static HSVC::FmgrApi *g_fmgr;
static HSVC::FmgrApi *g_dir_fmgr;
static HSVC::FmgrApi *g_driver_fmgr;
static bool isRootEmpty = true;

static int32_t g_multimedia_objs[] = { WIDGET_ID_IDC_MEDIA_VIDEO, WIDGET_ID_IDC_MEDIA_MUSIC, WIDGET_ID_IDC_MEDIA_PHOTO,
				       WIDGET_ID_IDC_MEDIA_EBOOK };

static void change_group_to_dir()
{
	g_group = action_input_set_group(g_dir_group);
	lv_event_send(lv_group_get_focused(g_file_group), LV_EVENT_DEFOCUSED, NULL);
	lv_event_send(lv_group_get_focused(g_driver_group), LV_EVENT_DEFOCUSED, NULL);
}

static void change_group_to_filelist()
{
	g_group = action_input_set_group(g_file_group);
	lv_event_send(lv_group_get_focused(g_driver_group), LV_EVENT_DEFOCUSED, NULL);
}

static void change_group_to_multimedia()
{
	g_group = action_input_set_group(g_multimedia_group);
	lv_event_send(lv_group_get_focused(g_dir_group), LV_EVENT_DEFOCUSED, NULL);
	lv_event_send(lv_group_get_focused(g_driver_group), LV_EVENT_DEFOCUSED, NULL);
}

static void change_group_to_driver()
{
	g_group = action_input_set_group(g_driver_group);
}

static void clear_filelist()
{
	lv_obj_t *file_list = action_get_obj(WIDGET_ID_IDC_FILELIST_PLAYLIST);
	if (file_list) {
		lv_obj_clean(file_list);
	}
}

static void clear_dirlist()
{
	lv_obj_t *dir_list = action_get_obj(WIDGET_ID_IDC_DIR_PLAYLIST);
	if (dir_list) {
		lv_obj_clean(dir_list);
	}
}

static void fmgr_notify_callback(Consumer *consumer, const Topic *topic, const Request *request)
{
	HsvcFmgrNotifyTopic *notify = (HsvcFmgrNotifyTopic *)request->data;
	(void)consumer;
	(void)topic;

	if (action_get_current_screen_id() != SCREEN_ID_IDD_FILELIST)
		return;
	if (g_session_id == INVALID_SESSION_ID)
		return;
	switch (notify->notifyType) {
	case HSVC_FMGR_NOTIFY_USB_MOUNT:
	case HSVC_FMGR_NOTIFY_SD_MOUNT: {
		if (g_fmgr_driveritems->size() <= 0) {
			action_lv_group_focus(g_multimedia_objs[0]);
			action_input_user_event(ACTION_USER_EVENT_UPDATE_FILELIST);
		} else {
			action_input_user_event(ACTION_USER_EVENT_UPDATE_DRIVER);
		}

		break;
	}
	case HSVC_FMGR_NOTIFY_USB_UNMOUNT:
	case HSVC_FMGR_NOTIFY_SD_UNMOUNT: {
		if (g_fmgr_driveritems->size() == 1) {
			action_input_user_event(ACTION_USER_EVENT_UPDATE_DRIVER);
		} else {
			char *driver_basename = strrchr(g_driver_dir, '/');
			if (driver_basename != NULL) {
				driver_basename++;
			} else {
				driver_basename = g_driver_dir;
			}

			if (strcmp(driver_basename, notify->mountPoint) == 0) {
				change_group_to_multimedia();
				action_lv_group_focus(g_multimedia_objs[0]);
				clear_dirlist();
				clear_filelist();
				action_input_user_event(ACTION_USER_EVENT_UPDATE_FILELIST);
			} else {
				action_input_user_event(ACTION_USER_EVENT_UPDATE_DRIVER);
			}
		}

		break;
	}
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

static void on_close_session(int32_t sessionId, void *cookie)
{
	g_session_id = INVALID_SESSION_ID;
	subscribe_notify_topic(false);
	g_disk_hash.clear();
	g_filelist_info_array.resize(0);
	g_filelist_info.is_root = 1;
	g_filelist_info.id = -1;
	g_filelist_info.total = 0;
	g_filelist_info.dir_count = 0;
	delete g_fmgr_items;
	delete g_fmgr_driveritems;
	delete g_fmgr_fileitems;
	if (g_fmgr)
		delete g_fmgr;
	if (g_dir_fmgr)
		delete g_dir_fmgr;
	if (g_driver_fmgr)
		delete g_driver_fmgr;
	g_fmgr_items = nullptr;
	g_fmgr_driveritems = nullptr;
	g_fmgr_fileitems = nullptr;
	g_fmgr = nullptr;
	g_dir_fmgr = nullptr;
	g_driver_fmgr = nullptr;
	if (g_full_path) {
		::free(g_full_path);
		g_full_path = nullptr;
	}
	if (g_driver_dir) {
		::free(g_driver_dir);
		g_driver_dir = nullptr;
	}
	if (g_current_dir) {
		::free(g_current_dir);
		g_current_dir = nullptr;
	}

	g_media_folders_map.clear();
	g_media_folder_index_map.clear();
	printf("[Close session of filelist]\r\n");
}

static void on_close_dir_session(int32_t sessionId, void *cookie)
{
	g_dir_session_id = INVALID_SESSION_ID;
	::free(g_current_dir);
	g_current_dir = nullptr;
	printf("[Close dir session of filelist]\r\n");
}

static void on_close_driver_session(int32_t sessionId, void *cookie)
{
	g_driver_session_id = INVALID_SESSION_ID;
	::free(g_driver_dir);
	g_driver_dir = nullptr;
	printf("[Close dir session of driverlist]\r\n");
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

static void set_driver_item_content(lv_obj_t *obj_item, const HsvcFmgrItem &fmgr_item)
{
	uint32_t i = (uint32_t)lv_obj_get_user_data(obj_item);
	lv_obj_t *label = lv_obj_get_child(obj_item, 0);
	if (label) {
		auto hash = fmgr_item.hash;
		int index = get_disk_index(hash);
		char buf[4];
		format_disk_name(index, buf, 4);
		strcat(buf, ":");
		lv_label_set_text(label, buf);
	}
}

static void init_display_items(void)
{
	if (!g_file_group)
		g_file_group = action_lv_group_create(NULL, 0);
	if (!g_dir_group)
		g_dir_group = action_lv_group_create(NULL, 0);
	if (!g_multimedia_group)
		g_multimedia_group = action_lv_group_create(g_multimedia_objs, ACTION_ARRAY_SIZE(g_multimedia_objs));
	if (!g_driver_group)
		g_driver_group = action_lv_group_create(NULL, 0);
}

static inline void __action_lv_label_set_circular(int32_t obj_id)
{
	static lv_obj_t *prev_obj = NULL;
	lv_obj_t *obj = action_get_obj(obj_id);
	if (prev_obj && prev_obj != obj)
		lv_label_set_long_mode(prev_obj, LV_LABEL_LONG_WRAP);
	if (lv_label_get_long_mode(obj) != LV_LABEL_LONG_SCROLL_CIRCULAR)
		lv_label_set_long_mode(obj, LV_LABEL_LONG_SCROLL_CIRCULAR);
	prev_obj = obj;
}

static void fmgr_get_parent_path(const char *path)
{
	char *lastSlash = strrchr(path, '/');
	*lastSlash = '\0';
}

static void set_playlist_item_content(lv_obj_t *obj_item, const HsvcFmgrItem &fmgr_item)
{
	uint32_t i = (uint32_t)lv_obj_get_user_data(obj_item);
	lv_obj_t *label = lv_obj_get_child(obj_item, 0);
	if (label)
		lv_label_set_text(label, fmgr_item.name);
}

static void update_dirlist(void)
{
	g_dir_index_map.clear();

	std::vector<HsvcFmgrItem> validItems;
	unsigned int validDirCount = 0;

	std::vector<std::string> itemPaths;
	std::vector<unsigned int> itemSubttCounts;

	for (size_t i = 0; i < g_fmgr_items->size(); i++) {
		char path[HSVC_FMGR_MAX_PATH_LEN] = { 0 };
		unsigned int numSubtt = 0;

		if (g_dir_fmgr->GetItemFullPath(i, numSubtt, path) == 0) {
			itemPaths.emplace_back(path);
			itemSubttCounts.push_back(numSubtt);
		} else {
			itemPaths.emplace_back("");
			itemSubttCounts.push_back(0);
			printf("Warning: Failed to get path for item %zu\n", i);
		}
	}

	std::string originalPath = g_current_dir;
	unsigned int originalDirCount = g_filelist_info.dir_count;
	unsigned int originalTotal = g_filelist_info.total;

	for (size_t i = 0; i < g_fmgr_items->size(); i++) {
		const auto &item = (*g_fmgr_items)[i];

		if (itemPaths[i].empty()) {
			continue;
		}

		if (strcmp(item.name, "System Volume Information") == 0) {
			continue;
		}

		if (item.type == HSVC_FMGR_FILE_TYPE_DIR) {
			char backupPath[HSVC_FMGR_MAX_PATH_LEN];
			strcpy(backupPath, g_current_dir);
			unsigned int backupDirCount = g_filelist_info.dir_count;
			unsigned int backupTotal = g_filelist_info.total;

			unsigned int tempCount = 0, tempTotal = 0;
			int ret = g_fmgr->NewFileList(itemPaths[i].c_str(), tempCount, tempTotal);
			printf("%s: %u\n", itemPaths[i].c_str(), tempTotal);
			strcpy(g_current_dir, backupPath);
			g_filelist_info.dir_count = backupDirCount;
			g_filelist_info.total = backupTotal;

			if (ret == 0 && tempTotal > 0) {
				validItems.push_back(item);
				g_dir_index_map.push_back(i);
				validDirCount++;
			}
		}
	}

	strcpy(g_current_dir, originalPath.c_str());
	g_filelist_info.dir_count = originalDirCount;
	g_filelist_info.total = originalTotal;

	g_filelist_info.dir_count = validDirCount;

	std::vector<HsvcFmgrItem> fmgr_items;
	g_fmgr->NewFileList(g_driver_dir, g_filelist_info.dir_count, g_filelist_info.total);
	isRootEmpty = (g_filelist_info.total == 0);

	if (!isRootEmpty) {
		HsvcFmgrItem rootDir;
		memset(&rootDir, 0, sizeof(rootDir));
		rootDir.type = HSVC_FMGR_FILE_TYPE_DIR;
		strncpy(rootDir.name, "/", 5);
		fmgr_items.push_back(rootDir);
	}

	for (auto item : g_dir_index_map) {
		fmgr_items.emplace_back(g_fmgr_items->at(item));
	}
	action_update_list_content(WIDGET_ID_IDC_DIR_PLAYLIST, g_dir_group, fmgr_items, set_playlist_item_content,
				   UpdateListFocusMode::eFirst);
}

static void update_dirlist_with_prefiltered(MediaType media_type)
{
	if (g_media_folders_map.find(media_type) == g_media_folders_map.end() ||
	    g_media_folder_index_map.find(media_type) == g_media_folder_index_map.end()) {
		printf("No pre-filtered data for media type %d, falling back to normal update\n", media_type);
		update_dirlist();
		return;
	}

	const auto &filtered_items = g_media_folders_map[media_type];
	const auto &filtered_indices = g_media_folder_index_map[media_type];

	g_dir_index_map = filtered_indices;
	g_filelist_info.dir_count = filtered_items.size();

	action_update_list_content(WIDGET_ID_IDC_DIR_PLAYLIST, g_dir_group, filtered_items, set_playlist_item_content,
				   UpdateListFocusMode::eFirst);

	printf("Using pre-filtered %zu folders for media type %d\n", filtered_items.size(), media_type);
}

static void update_filelist(bool newlist = 0)
{
	int count = 0;
	if (g_filelist_info.total == 0 || newlist)
		g_fmgr->NewFileList(g_current_dir, g_filelist_info.dir_count, g_filelist_info.total);
	if (g_filelist_info.total > 0)
		count = g_fmgr->GetItems(0, g_filelist_info.total, *g_fmgr_fileitems);

	action_update_list_content(WIDGET_ID_IDC_FILELIST_PLAYLIST, g_file_group, *g_fmgr_fileitems,
				   set_playlist_item_content, UpdateListFocusMode::eFirst);

	lv_event_send(lv_group_get_focused(g_file_group), LV_EVENT_DEFOCUSED, NULL);
}

static void update_driver()
{
	int count = 0;
	g_driver_fmgr->NewFileList("/media", g_driverlist_info.dir_count, g_driverlist_info.total);
	if (g_driverlist_info.total == 0) {
		g_fmgr_driveritems->clear();
		g_media_folders_map.clear();
		g_media_folder_index_map.clear();
		clear_dirlist();
		clear_filelist();
		change_group_to_multimedia();
	}
	if (g_driverlist_info.total > 0)
		count = g_driver_fmgr->GetItems(0, g_driverlist_info.total, *g_fmgr_driveritems);

	clear_disk_hash();

	action_update_list_content(WIDGET_ID_IDC_DRIVER_PLAYLIST, g_driver_group, *g_fmgr_driveritems,
				   set_driver_item_content, UpdateListFocusMode::eFirst);

	lv_event_send(lv_group_get_focused(g_driver_group), LV_EVENT_DEFOCUSED, NULL);
}

static void prefilter_media_folders()
{
	MediaType media_types[] = { MEDIA_VIDEO, MEDIA_MUSIC, MEDIA_PHOTO, MEDIA_EBOOK };

	std::string originalPath = g_current_dir;
	unsigned int originalDirCount = g_filelist_info.dir_count;
	unsigned int originalTotal = g_filelist_info.total;

	std::vector<std::string> itemPaths;
	for (size_t i = 0; i < g_fmgr_items->size(); i++) {
		char path[HSVC_FMGR_MAX_PATH_LEN] = { 0 };
		unsigned int numSubtt = 0;
		if (g_dir_fmgr->GetItemFullPath(i, numSubtt, path) == 0) {
			itemPaths.emplace_back(path);
		} else {
			itemPaths.emplace_back("");
		}
	}

	for (auto media_type : media_types) {
		std::vector<HsvcFmgrItem> validItems;
		std::vector<int> validIndices;

		HSVC::FmgrApi temp_fmgr;
		temp_fmgr.SetParams(media_type, false);
		int32_t tempSessionId = temp_fmgr.OpenSession(SAMGR_CreateSession("temp_root_filter"));

		unsigned int tempCount = 0, tempTotal = 0;
		int ret = temp_fmgr.NewFileList(g_driver_dir, tempCount, tempTotal);

		if (ret == 0 && tempTotal > 0) {
			HsvcFmgrItem rootDir;
			memset(&rootDir, 0, sizeof(rootDir));
			rootDir.type = HSVC_FMGR_FILE_TYPE_DIR;
			strncpy(rootDir.name, "/", 5);
			validItems.push_back(rootDir);
			validIndices.push_back(-1);
		}

		for (size_t i = 0; i < g_fmgr_items->size(); i++) {
			const auto &item = (*g_fmgr_items)[i];

			if (strcmp(item.name, "System Volume Information") == 0) {
				continue;
			}

			if (item.type != HSVC_FMGR_FILE_TYPE_DIR || itemPaths[i].empty())
				continue;

			unsigned int tempCount = 0, tempTotal = 0;

			int ret = temp_fmgr.NewFileList(itemPaths[i].c_str(), tempCount, tempTotal);

			if (ret == 0 && tempTotal > 0) {
				validItems.push_back(item);
				validIndices.push_back(i);
			}
		}

		SAMGR_CloseSession(tempSessionId);

		g_media_folders_map[media_type] = std::move(validItems);
		g_media_folder_index_map[media_type] = std::move(validIndices);
	}

	strcpy(g_current_dir, originalPath.c_str());
	g_filelist_info.dir_count = originalDirCount;
	g_filelist_info.total = originalTotal;
}

static void idc_loading_create(lv_obj_t *label)
{
	lv_label_set_text(label, "Loading...");
	lv_obj_center(label);
	lv_obj_set_style_text_color(label, lv_color_hex(0xFFFFFF), LV_STATE_DEFAULT);
	lv_obj_set_style_text_font(label, &lv_font_montserrat_32, LV_STATE_DEFAULT);

	lv_refr_now(NULL);
}

static void idc_loading_delete(lv_obj_t *label)
{
	lv_obj_del(label);
}

static void __action_on_screen_load_main(const ScreenArgs &args, void *flowState, lv_event_t *e)
{
	init_display_items();

	args.Pop("recursive", g_recursive);

	if (!g_fmgr)
		g_fmgr = new HSVC::FmgrApi();
	if (!g_dir_fmgr)
		g_dir_fmgr = new HSVC::FmgrApi();
	if (!g_driver_fmgr)
		g_driver_fmgr = new HSVC::FmgrApi();

	if (g_session_id == INVALID_SESSION_ID) {
		g_full_path = (char *)::malloc(HSVC_FMGR_MAX_PATH_LEN);
		if (!g_full_path) {
			return;
		}

		g_fmgr_driveritems = new std::vector<HsvcFmgrItem>;
		if (!g_fmgr_driveritems) {
			::free(g_full_path);
			return;
		}

		g_fmgr_items = new std::vector<HsvcFmgrItem>;
		if (!g_fmgr_items) {
			::free(g_full_path);
			return;
		}

		g_fmgr_fileitems = new std::vector<HsvcFmgrItem>;
		if (!g_fmgr_fileitems) {
			::free(g_full_path);
			return;
		}

		g_full_path[0] = '\0';
		g_session_id = SAMGR_CreateSession("filelist");
		action_register_session(g_session_id);
		Binder binder = { on_close_session, NULL };
		SAMGR_AddSessionBinder(g_session_id, &binder, NULL);
		subscribe_notify_topic(true);

		g_type_filter = HSVC_FMGR_FILE_TYPE_VIDEO;
		g_fmgr->SetParams(g_type_filter, g_recursive);
		g_fmgr->OpenSession(g_session_id);
	}

	if (g_dir_session_id == INVALID_SESSION_ID) {
		g_current_dir = (char *)::malloc(HSVC_FMGR_MAX_PATH_LEN);
		if (!g_current_dir) {
			::free(g_full_path);
			return;
		}
		strcpy(g_current_dir, "/media");

		g_dir_session_id = SAMGR_CreateSession("filelist");
		action_register_session(g_dir_session_id);
		Binder binder = { on_close_dir_session, NULL };
		SAMGR_AddSessionBinder(g_dir_session_id, &binder, NULL);
	}

	if (g_driver_session_id == INVALID_SESSION_ID) {
		g_driver_dir = (char *)::malloc(HSVC_FMGR_MAX_PATH_LEN);
		if (!g_driver_dir) {
			::free(g_current_dir);
			::free(g_full_path);
			return;
		}

		g_driver_dir[0] = '\0';
		g_driver_session_id = SAMGR_CreateSession("filelist");
		action_register_session(g_driver_session_id);
		Binder binder = { on_close_driver_session, NULL };
		SAMGR_AddSessionBinder(g_driver_session_id, &binder, NULL);
		g_driver_fmgr->SetParams(HSVC_FMGR_FILE_TYPE_DIR, 0);
		g_driver_fmgr->OpenSession(g_driver_session_id);

		update_driver();
		unsigned int numSubtt;
		g_driver_fmgr->GetItemFullPath(0, numSubtt, g_driver_dir);

		change_group_to_multimedia();

		lv_obj_t *label = lv_label_create(lv_scr_act());

		idc_loading_create(label);

		clear_filelist();
		g_dir_fmgr->SetParams(HSVC_FMGR_FILE_TYPE_DIR, 1);
		g_dir_fmgr->OpenSession(g_dir_session_id);
		g_dir_fmgr->NewFileList(g_driver_dir, g_filelist_info.dir_count, g_filelist_info.total);
		auto num = g_dir_fmgr->GetItems(0, g_filelist_info.dir_count, *g_fmgr_items);
		prefilter_media_folders();
		update_dirlist_with_prefiltered(MEDIA_VIDEO);

		action_lv_group_focus(g_multimedia_objs[0]);
		lv_event_send(lv_group_get_focused(g_dir_group), LV_EVENT_DEFOCUSED, NULL);

		idc_loading_delete(label);
	} else {
		change_group_to_filelist();
		g_fmgr->NewFileList(g_current_dir, g_filelist_info.dir_count, g_filelist_info.total);
	}

	lv_event_send(lv_group_get_focused(g_driver_group), LV_EVENT_DEFOCUSED, NULL);
}

void action_filelist_on_focus(void *flowState, lv_event_t *e)
{
	lv_obj_t *obj = (lv_obj_t *)lv_event_get_target(e);
	if (obj) {
		lv_obj_t *label = lv_obj_get_child(obj, 0);
		if (label)
			lv_label_set_long_mode(label, LV_LABEL_LONG_SCROLL_CIRCULAR);
	}
}

void action_filelist_on_defocus(void *flowState, lv_event_t *e)
{
	lv_obj_t *obj = (lv_obj_t *)lv_event_get_target(e);
	if (obj) {
		lv_obj_t *label = lv_obj_get_child(obj, 0);
		if (label)
			lv_label_set_long_mode(label, LV_LABEL_LONG_CLIP);
	}
}

void action_filelist_on_screen_load(void *flowState, lv_event_t *e)
{
	action_exec_screen_load(__action_on_screen_load_main, flowState, e);
}

void action_filelist_on_screen_unload(void *flowState, lv_event_t *e)
{
	int32_t new_screen_id = action_get_current_screen_id();
	if (new_screen_id != SCREEN_ID_IDD_FILELIST)
		flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_TOP_STATUS, true);
}

static void handle_dirlist_click(unsigned int filtered_idx)
{
	int original_idx = 0;
	unsigned int numSubtt;

	if (filtered_idx >= g_dir_index_map.size() + 1) {
		printf("Filtered index %u out of bounds (max: %zu)\n", filtered_idx, g_dir_index_map.size());
		return;
	}

	original_idx = g_dir_index_map[filtered_idx];

	if (original_idx == -1) {
		strncpy(g_current_dir, g_driver_dir, HSVC_FMGR_MAX_PATH_LEN);
	} else {
		g_dir_fmgr->GetItemFullPath(original_idx, numSubtt, g_current_dir);
	}

	update_filelist(true);

	printf("Clicked item - Filtered index: %u, Original index: %d, Path: %s\n", filtered_idx, original_idx,
	       g_current_dir);
}

static void handle_multimedia_selection(MediaType media_type)
{
	if (g_driverlist_info.total <= 0) {
		printf("No drivers available, skipping multimedia selection\n");
		return;
	}

	lv_obj_t *file_list = action_get_obj(WIDGET_ID_IDC_FILELIST_PLAYLIST);
	if (file_list) {
		lv_obj_clean(file_list);
	}

	g_type_filter = media_type;

	update_dirlist_with_prefiltered(media_type);

	g_fmgr->SetParams(g_type_filter, 0);

	lv_event_send(lv_group_get_focused(g_dir_group), LV_EVENT_DEFOCUSED, NULL);

	printf("Multimedia type selected: %d, filter set to: %u\n", media_type, g_type_filter);
}

static MediaType get_media_type_from_widget_id(int widget_id)
{
	switch (widget_id) {
	case WIDGET_ID_IDC_MEDIA_VIDEO:
		return MEDIA_VIDEO;
	case WIDGET_ID_IDC_MEDIA_MUSIC:
		return MEDIA_MUSIC;
	case WIDGET_ID_IDC_MEDIA_PHOTO:
		return MEDIA_PHOTO;
	case WIDGET_ID_IDC_MEDIA_EBOOK:
		return MEDIA_EBOOK;
	default:
		return MEDIA_VIDEO;
	}
}

static void handle_dir_group_key(uint32_t key, int &isfgtodg)
{
	lv_obj_t *focused = lv_group_get_focused(g_group);

	switch (key) {
	case HVK_UP:
		if (lv_obj_get_index(focused) == 0) {
			change_group_to_driver();
			lv_event_send(lv_group_get_focused(g_dir_group), LV_EVENT_DEFOCUSED, NULL);
			clear_filelist();
			isfgtodg = 0;
		} else {
			action_lv_group_focus_prev(g_group);
			lv_event_send(lv_group_get_focused(g_group), LV_EVENT_CLICKED, NULL);
		}
		break;

	case HVK_DOWN:
		action_lv_group_focus_next(g_group);
		lv_event_send(lv_group_get_focused(g_group), LV_EVENT_CLICKED, NULL);
		break;

	case HVK_LEFT: {
		lv_obj_t *file_list = action_get_obj(WIDGET_ID_IDC_FILELIST_PLAYLIST);
		if (file_list) {
			lv_obj_clean(file_list);
		}
		change_group_to_multimedia();
	} break;

	case HVK_RIGHT:
		if (g_dir_index_map.empty() || g_fmgr_items->empty()) {
			printf("Folder list is empty, skip group switching\n");
			return;
		}
		change_group_to_filelist();
		break;

	default:
		break;
	}
}

static void handle_file_group_key(uint32_t key, int &isfgtodg)
{
	lv_obj_t *focused = lv_group_get_focused(g_group);

	switch (key) {
	case HVK_UP:
		if (lv_obj_get_index(focused) == 0) {
			change_group_to_driver();
			lv_event_send(lv_group_get_focused(g_file_group), LV_EVENT_DEFOCUSED, NULL);
			isfgtodg = 1;
		} else {
			action_lv_group_focus_prev(g_group);
		}
		break;

	case HVK_DOWN:
		action_lv_group_focus_next(g_group);
		break;

	case HVK_LEFT:
		change_group_to_dir();
		break;

	case HVK_RIGHT:
		break;

	default:
		break;
	}
}

static void handle_multimedia_group_key(uint32_t key)
{
	switch (key) {
	case HVK_UP:
		action_lv_group_focus_prev(g_group);
		lv_event_send(lv_group_get_focused(g_group), LV_EVENT_CLICKED, NULL);
		break;

	case HVK_DOWN:
		action_lv_group_focus_next(g_group);
		lv_event_send(lv_group_get_focused(g_group), LV_EVENT_CLICKED, NULL);
		break;

	case HVK_LEFT:
		break;

	case HVK_RIGHT:
		if (g_dir_index_map.empty() || g_fmgr_items->empty()) {
			printf("Folder list is empty, skip group switching\n");
			return;
		}
		change_group_to_dir();
		{
			lv_obj_t *focused = lv_group_get_focused(g_group);
			if (focused) {
				unsigned int filtered_idx = (unsigned int)lv_obj_get_user_data(focused);
				handle_dirlist_click(filtered_idx);
			}
		}
		break;

	default:
		break;
	}
}

static void handle_driver_group_key(uint32_t key, int &isfgtodg)
{
	switch (key) {
	case HVK_UP:
		break;

	case HVK_DOWN:
		if (isfgtodg) {
			change_group_to_filelist();
			lv_event_send(lv_group_get_focused(g_driver_group), LV_EVENT_DEFOCUSED, NULL);
		} else {
			change_group_to_dir();
			lv_event_send(lv_group_get_focused(g_driver_group), LV_EVENT_DEFOCUSED, NULL);
			update_filelist();
		}
		break;

	case HVK_LEFT:
		action_lv_group_focus_prev(g_group);
		break;

	case HVK_RIGHT:
		action_lv_group_focus_next(g_group);
		break;

	default:
		break;
	}
}

void action_filelist_on_key(void *flowState, lv_event_t *e)
{
	uint32_t key = action_key_event_get_key(e);
	static int isfgtodg = 0;
	if (key == HVK_ESCAPE)
		return action_push_screen(SCREEN_ID_IDD_MAIN, LV_SCR_LOAD_ANIM_NONE, 0, 0);

	int id = dirindex;
	int total = g_filelist_info.total;
	if (key == ACTION_USER_EVENT_DISK_IS_REMOVED) {
		return action_push_screen(SCREEN_ID_IDD_MAIN, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (key == HVK_EPG) {
		action_transfer_session_all(SCREEN_ID_IDD_SETTING_VIDEO);
		return action_push_screen(SCREEN_ID_IDD_SETTING_VIDEO, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (key == HVK_GREEN) {
		action_transfer_session_all(SCREEN_ID_IDD_SETTING_KEYSTONE);
		return action_push_screen(SCREEN_ID_IDD_SETTING_KEYSTONE, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (key == HVK_MENU) {
		action_transfer_session_all(SCREEN_ID_IDD_SOURCE);
		return action_push_screen(SCREEN_ID_IDD_SOURCE, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (key == HVK_UP || key == HVK_DOWN || key == HVK_LEFT || key == HVK_RIGHT) {
		if (g_group == g_dir_group) {
			handle_dir_group_key(key, isfgtodg);
		} else if (g_group == g_file_group) {
			handle_file_group_key(key, isfgtodg);
		} else if (g_group == g_multimedia_group) {
			handle_multimedia_group_key(key);
		} else if (g_group == g_driver_group) {
			handle_driver_group_key(key, isfgtodg);
		}
	} else if (key == ACTION_USER_EVENT_UPDATE_FILELIST) {
		lv_obj_t *label = lv_label_create(lv_scr_act());
		idc_loading_create(label);

		update_driver();
		unsigned int numSubtt;
		g_driver_fmgr->GetItemFullPath(0, numSubtt, g_driver_dir);
		g_dir_fmgr->NewFileList(g_driver_dir, g_filelist_info.dir_count, g_filelist_info.total);
		auto num = g_dir_fmgr->GetItems(0, g_filelist_info.dir_count, *g_fmgr_items);
		prefilter_media_folders();
		update_dirlist_with_prefiltered(MEDIA_VIDEO);
		lv_event_send(lv_group_get_focused(g_dir_group), LV_EVENT_DEFOCUSED, NULL);

		idc_loading_delete(label);
		if (g_group != g_driver_group)
			action_lv_group_defocus(g_driver_group);
	} else if (key == ACTION_USER_EVENT_UPDATE_DRIVER) {
		update_driver();
	}

	dirindex = id;
}

static void __action_file_on_click(void *flowState, lv_event_t *e)
{
	unsigned int un = 0;
	unsigned int index = (unsigned int)e->user_data;
	int idx = index;
	ScreenArgs args;
	args.Push("start-id", idx);
	args.Push("filelist-session", g_session_id);
	if (g_type_filter & HSVC_FMGR_FILE_TYPE_VIDEO) {
		action_transfer_session_all(SCREEN_ID_IDD_VIDEO);
		action_set_screen_load_args(SCREEN_ID_IDD_FILELIST, args);
		return action_push_screen(SCREEN_ID_IDD_VIDEO, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (g_type_filter & HSVC_FMGR_FILE_TYPE_MUSIC) {
		action_transfer_session_all(SCREEN_ID_IDD_MUSIC);
		action_set_screen_load_args(SCREEN_ID_IDD_FILELIST, args);
		return action_push_screen(SCREEN_ID_IDD_MUSIC, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (g_type_filter & HSVC_FMGR_FILE_TYPE_PHOTO) {
		action_transfer_session_all(SCREEN_ID_IDD_PHOTO);
		action_set_screen_load_args(SCREEN_ID_IDD_FILELIST, args);
		return action_push_screen(SCREEN_ID_IDD_PHOTO, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (g_type_filter & HSVC_FMGR_FILE_TYPE_TXT) {
		action_transfer_session_all(SCREEN_ID_IDD_EBOOK);
		args.Push("dir-path", (const char *)g_current_dir);
		action_set_screen_load_args(SCREEN_ID_IDD_FILELIST, args);
		return action_push_screen(SCREEN_ID_IDD_EBOOK, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	}
}

static void __action_dirlist_on_click(void *flowState, lv_event_t *e)
{
	change_group_to_dir();
	lv_obj_t *obj_focus = (lv_obj_t *)lv_event_get_target(e);
	action_lv_group_focus_obj(obj_focus);

	unsigned int filtered_idx = (unsigned int)e->user_data;
	handle_dirlist_click(filtered_idx);
}

static void __action_multimedia_on_click(void *flowState, lv_event_t *e)
{
	change_group_to_multimedia();

	int id = FLOW_USER_DATA_ID(e->user_data);

	if (id == WIDGET_ID_IDC_MEDIA_BACK) {
		return action_push_screen(SCREEN_ID_IDD_MAIN, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	}

	MediaType media_type = get_media_type_from_widget_id(id);
	handle_multimedia_selection(media_type);
}

static void __action_driver_on_click(void *flowState, lv_event_t *e)
{
	lv_obj_t *label = lv_label_create(lv_scr_act());
	idc_loading_create(label);

	change_group_to_multimedia();
	action_lv_group_focus(g_multimedia_objs[0]);
	unsigned int numSubtt;
	clear_filelist();
	clear_dirlist();
	int id = FLOW_USER_DATA_ID(e->user_data);

	if (id < 0 || id >= g_fmgr_driveritems->size()) {
		printf("Invalid driver index: %d\n", id);
		idc_loading_delete(label);
		lv_obj_clear_flag(lv_scr_act(), LV_OBJ_FLAG_CLICKABLE);
		return;
	}

	if (g_driver_fmgr->GetItemFullPath(id, numSubtt, g_driver_dir) != 0) {
		printf("Failed to get driver path for index %d\n", id);
		g_driver_dir[0] = '\0';
		idc_loading_delete(label);
		lv_obj_clear_flag(lv_scr_act(), LV_OBJ_FLAG_CLICKABLE);
		return;
	}

	g_fmgr->SetParams(HSVC_FMGR_FILE_TYPE_VIDEO, 0);
	g_dir_fmgr->NewFileList(g_driver_dir, g_filelist_info.dir_count, g_filelist_info.total);
	auto num = g_dir_fmgr->GetItems(0, g_filelist_info.dir_count, *g_fmgr_items);
	prefilter_media_folders();
	update_dirlist_with_prefiltered(MEDIA_VIDEO);
	lv_event_send(lv_group_get_focused(g_dir_group), LV_EVENT_DEFOCUSED, NULL);

	idc_loading_delete(label);
}

void action_filelist_on_click(void *flowState, lv_event_t *e)
{
	if (g_group == g_multimedia_group) {
		__action_multimedia_on_click(flowState, e);
	} else if (g_group == g_dir_group) {
		__action_dirlist_on_click(flowState, e);
	} else if (g_group == g_file_group) {
		__action_file_on_click(flowState, e);
	} else if (g_group == g_driver_group) {
		__action_driver_on_click(flowState, e);
	}
}

#else
void action_filelist_on_click(void *flowState, lv_event_t * e) { }
void action_filelist_on_key(void *flowState, lv_event_t * e) { }
void action_filelist_on_screen_load(void *flowState, lv_event_t * e) { }
void action_filelist_on_screen_unload(void *flowState, lv_event_t * e) { }
#endif
