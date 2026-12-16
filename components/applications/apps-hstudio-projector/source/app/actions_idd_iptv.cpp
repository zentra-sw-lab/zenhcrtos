#include "screens.h"
#include "actions.h"
#ifdef CONFIG_ENABLE_SCREEN_ID_IDD_IPTV

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <getopt.h>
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

#define ACTION_USER_EVENT_CATELIST_UPDATE                   ACTION_USER_EVENT(SCREEN_ID_IDD_IPTV, 0)
#define ACTION_USER_EVENT_AVINFO_UPDATE                     ACTION_USER_EVENT(SCREEN_ID_IDD_IPTV, 1)
#define ACTION_USER_EVENT_CATE_AVINFO_UPDATE                ACTION_USER_EVENT(SCREEN_ID_IDD_IPTV, 2)
#define ACTION_USER_EVENT_THUMB_UPDATE                      ACTION_USER_EVENT(SCREEN_ID_IDD_IPTV, 3)
#define ACTION_USER_EVENT_VIDEO_INFO_GET_FAIL               ACTION_USER_EVENT(SCREEN_ID_IDD_IPTV, 4)
#define ACTION_USER_EVENT_VERSION_UPDATE                    ACTION_USER_EVENT(SCREEN_ID_IDD_IPTV, 5)
#define ACTION_USER_EVENT_PAGE_GET_END                      ACTION_USER_EVENT(SCREEN_ID_IDD_IPTV, 6)
#define ACTION_USER_EVENT_CATE_GET_FAIL                     ACTION_USER_EVENT(SCREEN_ID_IDD_IPTV, 7)

#define PAGE_AV_NUM (4)
#define IPTV_CATE_FIRST_VALID_INDEX (1U)

typedef enum {
	// IPTV_CATE_ITEM_HISTORY = 0,
	IPTV_CATE_ITEM_SEARCH,
	IPTV_CATE_ITEM_CATE,
} iptv_cate_item_type;

namespace {
	class ChannelInfo {
	public:
		char id[64];
		char name[64];
		ChannelInfo() { memset(id, 0, sizeof(id)); memset(name, 0, sizeof(name)); }
	};

	class CategoryInfo {
	public:
		char name[64];
		std::vector<ChannelInfo> channels;
		CategoryInfo() { memset(name, 0, sizeof(name)); }
	};

	class RegionInfo {
	public:
		char name[8];
		std::vector<CategoryInfo> cates;
		RegionInfo() { memset(name, 0, sizeof(name)); }
	};

	class AvInfo {
	public:
		char avType;
		char title[128];
		char duration[32];
		unsigned int index;
		unsigned long viewCount;

		AvInfo()
			: avType(0)
			, index(0)
			, viewCount(0)
		{
			::memset(title, 0, sizeof(title));
			::memset(duration, 0, sizeof(duration));
		}
	};

	class PageInfo {
	public:
		unsigned int total_av_num; // 1-based
		unsigned int total_page_num;
		unsigned int cur_page_av_num;
		bool is_end;

		PageInfo()
			: total_av_num(0)
			, total_page_num(0)
			, cur_page_av_num(0)
			, is_end(false)
		{
		}
	};

	class IptvInfo {
	public:
		unsigned int av_index; // 0-based
		unsigned int page_index; // 1-based
		unsigned int cate_index; // 0-based
		unsigned int region_index; // 0-based
		unsigned int channel_index; // 0-based
		char cur_cate_id[64];
		int image[PAGE_AV_NUM];
		PageInfo pageinfo;
		std::vector<RegionInfo> regions;
		AvInfo avinfo[PAGE_AV_NUM];
		HsvcIptvMgrGetConfigResp config;
		lv_img_dsc_t *lv_img[PAGE_AV_NUM];

		IptvInfo()
			: av_index(0)
			, page_index(0)
			, cate_index(0)
			, region_index(0)
			, channel_index(0)
		{
			::memset(cur_cate_id, 0, sizeof(cur_cate_id));
			::memset(image, 0, sizeof(image));
			::memset(&config, 0, sizeof(config));
			for (auto i = 0; i < PAGE_AV_NUM; i++)
				lv_img[i] = nullptr;
		}
		~IptvInfo()
		{
			for (auto i = 0; i < PAGE_AV_NUM; i++)
				if (lv_img[i])
					::free(lv_img[i]);
			regions.clear();
		}
	};
}

typedef enum {
	ACTION_IDLE,
	ACTION_PAGE_REQ,
	ACTION_CATE_REQ,
} action_type;

static uint16_t kb_sel_id;
static IptvInfo *g_iptv_info;
static HSVC::IptvMgrApi *g_iptv;
static int32_t g_next_focus_obj_id;
static action_type g_action_type = ACTION_IDLE;
static int32_t g_session_id = INVALID_SESSION_ID;
static pthread_mutex_t g_mutex = PTHREAD_MUTEX_INITIALIZER;
static bool g_iptv_setting_overlay = false;

static void subscribe_iptv_notify_topic(bool subscribe);

static lv_group_t *g_iptv_cate_group;
static lv_group_t *g_iptv_channel_group;

static lv_group_t *g_iptv_media_group;
static int32_t g_iptv_media_objs[] = {
	WIDGET_ID_IDC_IPTV_MEDIA_0,
	WIDGET_ID_IDC_IPTV_MEDIA_1,
	WIDGET_ID_IDC_IPTV_MEDIA_2,
	WIDGET_ID_IDC_IPTV_MEDIA_3,
};

static lv_group_t *g_iptv_menu_group;
static int32_t g_iptv_menu_objs[] = {
	WIDGET_ID_IDC_IPTV_MENU_0,
	WIDGET_ID_IDC_IPTV_MENU_1,
};

static lv_group_t *g_iptv_return_group;
static int32_t g_iptv_return_objs[] = {
	WIDGET_ID_IDC_IPTV_RETURN,
};

static lv_group_t *g_iptv_region_group;
static int32_t g_iptv_region_objs[] = {
	WIDGET_ID_IDC_IPTV_MENU_DROPDOWN_0,
};

static lv_group_t *g_iptv_quality_group;
static int32_t g_iptv_quality_objs[] = {
	WIDGET_ID_IDC_IPTV_MENU_DROPDOWN_1,
};

static lv_group_t *g_iptv_search_group;
static int32_t g_iptv_search_objs[] = {
	WIDGET_ID_IDC_IPTV_SEARCH_SELECT,
};

static lv_group_t *g_iptv_keyboard_group;
static int32_t g_iptv_keyboard_objs[] = {
	WIDGET_ID_IDC_IPTV_SEARCH_KB,
};

static lv_group_t *g_group;
static lv_group_t *g_group_from_menu_return;

static HsvcIptvMgrQualityType g_quality_type_map[3] = { HSVC_IPTVMGR_QUALITY_1080P, HSVC_IPTVMGR_QUALITY_720P, HSVC_IPTVMGR_QUALITY_480P };

static inline void iptv_set_list_checked(int32_t list_id, unsigned int checked_index)
{
	lv_obj_t *list = action_get_obj(list_id);
	if (!list)
		return;

	unsigned int cnt = lv_obj_get_child_cnt(list);
	for (unsigned int i = 0; i < cnt; i++) {
		lv_obj_t *item = lv_obj_get_child(list, i);
		if (item)
			lv_obj_clear_state(item, LV_STATE_CHECKED);
	}
	if (checked_index < cnt) {
		lv_obj_t *item = lv_obj_get_child(list, checked_index);
		if (item)
			lv_obj_add_state(item, LV_STATE_CHECKED);
	}
}

static inline void iptv_set_cate_checked(unsigned int cate_index)
{
	iptv_set_list_checked(WIDGET_ID_IDC_IPTV_CATE_LIST, cate_index);
}

static inline void iptv_set_channel_checked(unsigned int channel_index)
{
	iptv_set_list_checked(WIDGET_ID_IDC_IPTV_CHANNEL_LIST, channel_index);
}

static inline lv_obj_t *iptv_get_list_item_label(lv_obj_t *item)
{
	if (!item || lv_obj_get_child_cnt(item) == 0)
		return NULL;
	return lv_obj_get_child(item, 0);
}

static inline void iptv_set_list_item_label_long_mode(lv_obj_t *item, lv_label_long_mode_t mode)
{
	lv_obj_t *label = iptv_get_list_item_label(item);
	if (label && lv_label_get_long_mode(label) != mode)
		lv_label_set_long_mode(label, mode);
}

static inline void update_iptv_cate_list_item_content(lv_obj_t *obj_item, const CategoryInfo &item)
{
	lv_obj_t *label = lv_obj_get_child(obj_item, 0);
	if (label) {
		lv_label_set_text(label, item.name);
		lv_label_set_long_mode(label, LV_LABEL_LONG_CLIP);
	}
}

static inline void update_iptv_channel_list_item_content(lv_obj_t *obj_item, const ChannelInfo &item)
{
	lv_obj_t *label = lv_obj_get_child(obj_item, 0);
	if (label) {
		lv_label_set_text(label, item.name);
		lv_label_set_long_mode(label, LV_LABEL_LONG_CLIP);
	}
}

static bool iptv_focus_list_item(int32_t list_id, unsigned int index)
{
	lv_obj_t *list = action_get_obj(list_id);
	if (!list || index >= lv_obj_get_child_cnt(list))
		return false;
	action_lv_group_focus_obj((lv_obj_t *)lv_obj_get_child(list, index));
	return true;
}

static bool iptv_focus_cate_item(unsigned int cate_index)
{
	return iptv_focus_list_item(WIDGET_ID_IDC_IPTV_CATE_LIST, cate_index);
}

static bool iptv_focus_channel_item(unsigned int channel_index)
{
	return iptv_focus_list_item(WIDGET_ID_IDC_IPTV_CHANNEL_LIST, channel_index);
}

static RegionInfo *iptv_get_region(unsigned int region_index)
{
	if (!g_iptv_info || region_index >= g_iptv_info->regions.size())
		return NULL;
	return &g_iptv_info->regions[region_index];
}

static ChannelInfo *iptv_get_channel(unsigned int region_index, unsigned int cate_index, unsigned int channel_index)
{
	RegionInfo *region = iptv_get_region(region_index);
	if (!region || cate_index >= region->cates.size())
		return NULL;
	CategoryInfo &cate = region->cates[cate_index];
	if (channel_index >= cate.channels.size())
		return NULL;
	return &cate.channels[channel_index];
}

static int get_cate(const char *cate_id);
static void update_channel_list(unsigned int cate_index);

static void init_display_items(bool preserve_group)
{
	if (!g_iptv_cate_group)
		g_iptv_cate_group = action_lv_group_create(NULL, 0);
	if (!g_iptv_channel_group)
		g_iptv_channel_group = action_lv_group_create(NULL, 0);
	if (!g_iptv_media_group) {
		g_iptv_media_group = action_lv_group_create(g_iptv_media_objs, ACTION_ARRAY_SIZE(g_iptv_media_objs));
		action_lv_group_defocus(g_iptv_media_group);
	}
	if (!g_iptv_region_group) {
		g_iptv_region_group = action_lv_group_create(g_iptv_region_objs, ACTION_ARRAY_SIZE(g_iptv_region_objs));
		action_lv_group_defocus(g_iptv_region_group);
	}
	if (!g_iptv_quality_group) {
		g_iptv_quality_group = action_lv_group_create(g_iptv_quality_objs, ACTION_ARRAY_SIZE(g_iptv_quality_objs));
		action_lv_group_defocus(g_iptv_quality_group);
	}
	if (!g_iptv_menu_group) {
		g_iptv_menu_group = action_lv_group_create(g_iptv_menu_objs, ACTION_ARRAY_SIZE(g_iptv_menu_objs));
		action_lv_group_defocus(g_iptv_menu_group);
		lv_obj_clear_state(action_get_obj(WIDGET_ID_IDC_IPTV_MENU_1), (lv_state_t)(LV_STATE_FOCUSED | LV_STATE_FOCUS_KEY));
	}
	if (!g_iptv_return_group) {
		g_iptv_return_group = action_lv_group_create(g_iptv_return_objs, ACTION_ARRAY_SIZE(g_iptv_return_objs));
		action_lv_group_defocus(g_iptv_return_group);
	}
	if (!g_iptv_search_group) {
		g_iptv_search_group = action_lv_group_create(g_iptv_search_objs, ACTION_ARRAY_SIZE(g_iptv_search_objs));
		action_lv_group_defocus(g_iptv_search_group);
	}
	if (!g_iptv_keyboard_group) {
		g_iptv_keyboard_group = action_lv_group_create(g_iptv_keyboard_objs, ACTION_ARRAY_SIZE(g_iptv_keyboard_objs));
		action_lv_group_defocus(g_iptv_keyboard_group);
	}
	if (preserve_group && g_group) {
		g_group = action_input_set_group(g_group);
	} else if (action_get_previous_screen_id() != SCREEN_ID_IDD_IPTV_VIDEO) {
		action_lv_group_defocus(g_iptv_media_group);
		g_group = action_input_set_group(g_iptv_return_group);
	} else {
		g_group = action_input_set_group(g_group);
	}
	lv_dropdown_set_symbol(action_get_obj(WIDGET_ID_IDC_IPTV_MENU_DROPDOWN_0), NULL);
	lv_dropdown_set_symbol(action_get_obj(WIDGET_ID_IDC_IPTV_MENU_DROPDOWN_1), NULL);
}

static void set_g_action_type(action_type type)
{
	pthread_mutex_lock(&g_mutex);
	g_action_type = type;
	pthread_mutex_unlock(&g_mutex);
}

static void on_close_session(int32_t sessionId, void *cookie)
{
	if (g_iptv) {
		g_iptv->GetAbort();
		g_iptv->GetThumbAbortAll();
	}
	subscribe_iptv_notify_topic(false);
	set_g_action_type(ACTION_IDLE);
	g_session_id = INVALID_SESSION_ID;
	delete g_iptv_info;
	g_iptv_info = NULL;
	printf("[Close session of iptv]\r\n");
}

static void get_config(void)
{
	unsigned int i = 0;
	unsigned int region_index = 0;

	for (i = 0; i < g_iptv_info->regions.size(); i++) {
		if (strcmp(g_iptv_info->config.region, g_iptv_info->regions[i].name) == 0) {
			region_index = i;
			break;
		}
	}
	if (i >= g_iptv_info->regions.size() && !g_iptv_info->regions.empty()) {
		printf("[IPTV][config] region \"%s\" not found, use default region \"%s\"\r\n",
			g_iptv_info->config.region, g_iptv_info->regions[region_index].name);
	}
	g_iptv_info->region_index = region_index;
	lv_dropdown_set_selected(action_get_obj(WIDGET_ID_IDC_IPTV_MENU_DROPDOWN_0), region_index);

	for (i = 0; i < sizeof(g_quality_type_map) / sizeof(g_quality_type_map[0]); i++) {
		if (g_iptv_info->config.qualityType == g_quality_type_map[i])
			break;
	}
	lv_dropdown_set_selected(action_get_obj(WIDGET_ID_IDC_IPTV_MENU_DROPDOWN_1), i);
}

static int get_avpage(HsvcIptvMgrPageDirection direction)
{
	if (g_action_type != ACTION_IDLE) {
		printf("action is not idle\r\n");
		return -1;
	}
	if (g_iptv_info->page_index == 1 && direction == HSVC_IPTVMGR_PAGE_PREV) {
		printf("the first page\r\n");
		return -1;
	} else if (g_iptv_info->pageinfo.cur_page_av_num < PAGE_AV_NUM && direction == HSVC_IPTVMGR_PAGE_NEXT) {
		printf("the last page\r\n");
		return -1;
	} else if (g_iptv_info->pageinfo.is_end &&
		   g_iptv_info->page_index == g_iptv_info->pageinfo.total_page_num &&
		   direction == HSVC_IPTVMGR_PAGE_NEXT) {
		return -1;
	}

	g_iptv->GetPageAVItems(direction);

	if ((g_iptv_info->page_index % 5 == 0 && direction == HSVC_IPTVMGR_PAGE_NEXT) \
		|| ((g_iptv_info->page_index - 1) % 5 == 0 && direction == HSVC_IPTVMGR_PAGE_PREV))
		set_var_idv_top_buffing_str("0%");
	set_g_action_type(ACTION_PAGE_REQ);
	printf("%s() direction : %d\r\n", __func__, direction);
	return 0;
}

static int get_page_thumbnail(unsigned int page_index)
{
	unsigned int index = (page_index - 1) * PAGE_AV_NUM;
	for (unsigned int i = 0; i < g_iptv_info->pageinfo.cur_page_av_num; i++) {
		g_iptv->GetThumb(index + i, HSVC_IPTVMGR_THUMB_DEFAULT);
	}
	return 0;
}

static void iptv_notify_callback(Consumer *consumer, const Topic *topic, const Request *request)
{
	HsvcIptvMgrNotifyTopic *notify = (HsvcIptvMgrNotifyTopic *)request->data;
	(void)consumer;
	(void)topic;
	unsigned int i = 0;

	if (g_session_id == INVALID_SESSION_ID)
		return;
	if (notify->sessionId != g_session_id)
		return;
	switch (notify->notifyType) {
	case HSVC_IPTVMGR_NOTIFY_GET_CATE_ITEMS_SUCCESS:
		printf("[Notify get cate items success]\r\n");
		g_iptv_info->regions.clear();
		for (unsigned int r = 0; r < notify->cateItems.regionCnt; r++) {
			HsvcIptvMgrRegion *src_region = &notify->cateItems.regions[r];
			RegionInfo region_info;
			snprintf(region_info.name, sizeof(region_info.name), "%s", src_region->reg);

			// Add "Search" category at the beginning of each region
			CategoryInfo search_cate;
			snprintf(search_cate.name, sizeof(search_cate.name), "Search");
			region_info.cates.push_back(search_cate);

			for (unsigned int c = 0; c < src_region->cateCnt; c++) {
				HsvcIptvMgrCategory *src_cate = &src_region->cates[c];
				CategoryInfo cate_info;
				snprintf(cate_info.name, sizeof(cate_info.name), "%s", src_cate->name);
				for (unsigned int ch = 0; ch < src_cate->channelCnt; ch++) {
					HsvcIptvMgrChannel *src_channel = &src_cate->channels[ch];
					ChannelInfo channel_info;
					snprintf(channel_info.id, sizeof(channel_info.id), "%s", src_channel->id);
					snprintf(channel_info.name, sizeof(channel_info.name), "%s", src_channel->name);
					cate_info.channels.push_back(channel_info);
				}
				region_info.cates.push_back(cate_info);
			}
			g_iptv_info->regions.push_back(region_info);
		}
		action_input_user_event(ACTION_USER_EVENT_CATELIST_UPDATE);
		break;
	case HSVC_IPTVMGR_NOTIFY_GET_CATE_ITEMS_FAIL:
		printf("[Notify get cate items fail]\r\n");
		action_input_user_event(ACTION_USER_EVENT_CATE_GET_FAIL);
		break;
	case HSVC_IPTVMGR_NOTIFY_GET_CATE_AV_ITEMS_SUCCESS:
	case HSVC_IPTVMGR_NOTIFY_GET_SEARCH_AV_ITEMS_SUCCESS:
		printf("[Notify get av items success]\r\n");
		printf("totalNum : %d, num : %d\r\n", notify->cateAVItems.totalNum, notify->cateAVItems.num);
		g_iptv_info->pageinfo.total_av_num = notify->cateAVItems.totalNum;
		g_iptv_info->pageinfo.is_end = notify->cateAVItems.isEnd ? true : false;
		g_iptv_info->pageinfo.total_page_num = (notify->cateAVItems.totalNum + PAGE_AV_NUM - 1) / PAGE_AV_NUM;
		if (notify->cateAVItems.isEnd || notify->cateAVItems.num == 0) {
			set_g_action_type(ACTION_IDLE);
			action_input_user_event(ACTION_USER_EVENT_PAGE_GET_END);
			break;
		}
		g_iptv_info->pageinfo.cur_page_av_num = notify->cateAVItems.num;
		g_iptv_info->page_index = notify->cateAVItems.AVItems[0].index / PAGE_AV_NUM + 1;
		memset(g_iptv_info->avinfo, 0, sizeof(g_iptv_info->avinfo));
		for (unsigned int i = 0; i < notify->cateAVItems.num; i++) {
			printf("title : %s, duration : %s, avType : %d, index : %d, viewCount : %ld\r\n", \
			notify->cateAVItems.AVItems[i].title, notify->cateAVItems.AVItems[i].duration, \
			notify->cateAVItems.AVItems[i].avType, notify->cateAVItems.AVItems[i].index, notify->cateAVItems.AVItems[i].viewCount);
			g_iptv_info->avinfo[i].index = notify->cateAVItems.AVItems[i].index;
			g_iptv_info->avinfo[i].avType = notify->cateAVItems.AVItems[i].avType;
			g_iptv_info->avinfo[i].viewCount = notify->cateAVItems.AVItems[i].viewCount;
			snprintf(g_iptv_info->avinfo[i].title, sizeof(g_iptv_info->avinfo[i].title), "%s", notify->cateAVItems.AVItems[i].title);
			snprintf(g_iptv_info->avinfo[i].duration, sizeof(g_iptv_info->avinfo[i].duration), "%s", notify->cateAVItems.AVItems[i].duration);
		}
		action_input_user_event(ACTION_USER_EVENT_CATE_AVINFO_UPDATE);
		break;
	case HSVC_IPTVMGR_NOTIFY_GET_PAGE_AV_ITEMS_SUCCESS:
		printf("[Notify get av items success]\r\n");
		printf("totalNum : %d, num : %d\r\n", notify->pageAVItems.totalNum, notify->pageAVItems.num);
		g_iptv_info->pageinfo.total_av_num = notify->pageAVItems.totalNum;
		g_iptv_info->pageinfo.is_end = notify->pageAVItems.isEnd ? true : false;
		g_iptv_info->pageinfo.total_page_num = (notify->pageAVItems.totalNum + PAGE_AV_NUM - 1) / PAGE_AV_NUM;
		if (notify->pageAVItems.isEnd || notify->pageAVItems.num == 0) {
			set_g_action_type(ACTION_IDLE);
			action_input_user_event(ACTION_USER_EVENT_PAGE_GET_END);
			break;
		}
		g_iptv_info->pageinfo.cur_page_av_num = notify->pageAVItems.num;
		g_iptv_info->page_index = notify->pageAVItems.AVItems[0].index / PAGE_AV_NUM + 1;
		memset(g_iptv_info->avinfo, 0, sizeof(g_iptv_info->avinfo));
		for (unsigned int i = 0; i < notify->pageAVItems.num; i++) {
			printf("title : %s, duration : %s, avType : %d, index : %d, viewCount : %ld\r\n", \
			notify->pageAVItems.AVItems[i].title, notify->pageAVItems.AVItems[i].duration, \
			notify->pageAVItems.AVItems[i].avType, notify->pageAVItems.AVItems[i].index, notify->pageAVItems.AVItems[i].viewCount);
			g_iptv_info->avinfo[i].index = notify->pageAVItems.AVItems[i].index;
			g_iptv_info->avinfo[i].avType = notify->pageAVItems.AVItems[i].avType;
			g_iptv_info->avinfo[i].viewCount = notify->pageAVItems.AVItems[i].viewCount;
			snprintf(g_iptv_info->avinfo[i].title, sizeof(g_iptv_info->avinfo[i].title), "%s", notify->pageAVItems.AVItems[i].title);
			snprintf(g_iptv_info->avinfo[i].duration, sizeof(g_iptv_info->avinfo[i].duration), "%s", notify->pageAVItems.AVItems[i].duration);
		}
		action_input_user_event(ACTION_USER_EVENT_AVINFO_UPDATE);
		break;
	case HSVC_IPTVMGR_NOTIFY_GET_CATE_AV_ITEMS_ABORT:
	case HSVC_IPTVMGR_NOTIFY_GET_PAGE_AV_ITEMS_ABORT:
	case HSVC_IPTVMGR_NOTIFY_GET_SEARCH_AV_ITEMS_ABORT:
		set_g_action_type(ACTION_IDLE);
		printf("[Notify get av items abort. type : %d]\r\n", notify->notifyType);
		break;
	case HSVC_IPTVMGR_NOTIFY_GET_CATE_AV_ITEMS_FAIL:
	case HSVC_IPTVMGR_NOTIFY_GET_PAGE_AV_ITEMS_FAIL:
	case HSVC_IPTVMGR_NOTIFY_GET_SEARCH_AV_ITEMS_FAIL:
		set_g_action_type(ACTION_IDLE);
		action_input_user_event(ACTION_USER_EVENT_VIDEO_INFO_GET_FAIL);
		printf("[Notify get av items fail. type : %d]\r\n", notify->notifyType);
		break;
	case HSVC_IPTVMGR_NOTIFY_GET_THUMB_SUCCESS:
		printf("[Notify get thumb success, index : %d]\r\n", notify->thumbnail.index);
		i = notify->thumbnail.index % PAGE_AV_NUM;
		if (g_iptv_info->lv_img[i]) {
			::free(g_iptv_info->lv_img[i]);
			g_iptv_info->lv_img[i] = NULL;
		}
		g_iptv_info->lv_img[i] = (lv_img_dsc_t *)::malloc(sizeof(lv_img_dsc_t) + notify->thumbnail.dataSize);
		if (g_iptv_info->lv_img[i] == NULL)
			break;
#if LVGL_VERSION_MAJOR >= 9
		g_iptv_info->lv_img[i]->header.magic = LV_IMAGE_HEADER_MAGIC;
		g_iptv_info->lv_img[i]->header.cf = LV_COLOR_FORMAT_RAW;
#else
		g_iptv_info->lv_img[i]->header.cf = LV_IMG_CF_RAW;
		g_iptv_info->lv_img[i]->header.always_zero = 0;
		g_iptv_info->lv_img[i]->header.reserved = 0;
#endif
		g_iptv_info->lv_img[i]->header.w = notify->thumbnail.width;
		g_iptv_info->lv_img[i]->header.h = notify->thumbnail.height;
		g_iptv_info->lv_img[i]->data_size = notify->thumbnail.dataSize;
		g_iptv_info->lv_img[i]->data = (const uint8_t *)g_iptv_info->lv_img[i] + sizeof(lv_img_dsc_t);
		memcpy((void *)g_iptv_info->lv_img[i]->data, notify->thumbnail.data, notify->thumbnail.dataSize);
		g_iptv_info->image[i] = (int)g_iptv_info->lv_img[i];
		action_input_user_event(ACTION_USER_EVENT_THUMB_UPDATE);
		break;
	case HSVC_IPTVMGR_NOTIFY_GET_THUMB_ABORT:
		printf("[Notify get thumb abort]\r\n");
		break;
	case HSVC_IPTVMGR_NOTIFY_GET_THUMB_FAIL:
		printf("[Notify get thumb fail]\r\n");
		break;
	case HSVC_IPTVMGR_NOTIFY_VERSION_UPDATE_SUCCESS:
	case HSVC_IPTVMGR_NOTIFY_VERSION_UPDATE_FAILED:
		action_input_user_event(ACTION_USER_EVENT_VERSION_UPDATE);
		break;
	default:
		break;
	}
}

static void clear_avinfo(void)
{
	int i = 0;
	memset(g_iptv_info->avinfo, 0, sizeof(g_iptv_info->avinfo));
	memset(&g_iptv_info->pageinfo, 0, sizeof(g_iptv_info->pageinfo));
	ArrayOfidv_struct_iptv_media_infoValue items = flow::getGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_IPTV_MEDIA_INFO_ARRAY);
	for (i = 0; i < PAGE_AV_NUM; i++) {
		idv_struct_iptv_media_infoValue val;
		val.hidden(true);
		val.view_hidden(true);
		val.is_live(false);
		val.title(g_iptv_info->avinfo[i].title);
		val.view(g_iptv_info->avinfo[i].viewCount);
		val.duration(g_iptv_info->avinfo[i].duration);
		val.image((int32_t)&img_idb_youtube_thumbnail);
		items.at(i, val);
	}
	set_var_idv_iptv_page_info("");
	flow::setGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_IPTV_MEDIA_INFO_ARRAY, items);
}

static void subscribe_iptv_notify_topic(bool subscribe)
{
	Topic topic = TOPIC_HSVC_IPTVMGR_NOTIFY;
	Consumer c1 = {};
	c1.identity = INVALID_IDENTITY;
	c1.Notify = iptv_notify_callback;
	if (subscribe)
		SAMGR_SubscribeTopic(&topic, &c1);
	else
		SAMGR_UnsubscribeTopic(&topic, &c1);
}

static void __action_on_screen_load_main(const ScreenArgs &args, void *flowState, lv_event_t * e)
{
	unsigned int tmp_av_index = 0;
	bool setting_overlay = g_iptv_setting_overlay;
	g_iptv_setting_overlay = false;

	init_display_items(setting_overlay);

	args.Pop("av-index", tmp_av_index);

	if (!g_iptv)
		g_iptv = new HSVC::IptvMgrApi();

	if (g_session_id == INVALID_SESSION_ID) {
		g_iptv_info = new IptvInfo;
		if (!g_iptv_info)
			return;
		g_session_id = SAMGR_CreateSession("iptv");
		action_register_session(g_session_id);
		subscribe_iptv_notify_topic(true);
		Binder binder = { on_close_session, NULL };
			SAMGR_AddSessionBinder(g_session_id, &binder, NULL);
			g_iptv->OpenSession(g_session_id);
			if (g_iptv_info->regions.empty()) {
				g_iptv->GetCateItems();
			}
			HsvcIptvMgrGetConfigResp &config = g_iptv_info->config;
			g_iptv->GetConfig(config);
			set_var_idv_top_buffing_str("0%");
		}

	if (setting_overlay) {
		if (g_group == g_iptv_media_group)
			action_lv_group_focus(g_next_focus_obj_id);
	} else if (action_get_previous_screen_id() != SCREEN_ID_IDD_IPTV_VIDEO) {
		clear_avinfo();
	} else if (tmp_av_index != g_iptv_info->av_index) {
		int obj = (tmp_av_index % PAGE_AV_NUM == 0) ? WIDGET_ID_IDC_IPTV_MEDIA_0 :
				(tmp_av_index % PAGE_AV_NUM == 1) ? WIDGET_ID_IDC_IPTV_MEDIA_1 :
				(tmp_av_index % PAGE_AV_NUM == 2) ? WIDGET_ID_IDC_IPTV_MEDIA_2 :
				(tmp_av_index % PAGE_AV_NUM == 3) ? WIDGET_ID_IDC_IPTV_MEDIA_3 : WIDGET_ID_IDC_IPTV_MEDIA_0;
		action_lv_group_focus(obj);
		if ((g_iptv_info->av_index / PAGE_AV_NUM + 1) != (tmp_av_index / PAGE_AV_NUM + 1)) {
			get_avpage(HSVC_IPTVMGR_PAGE_CURR);
		}
		g_iptv_info->av_index = tmp_av_index;
	}
}

void action_iptv_on_screen_load(void *flowState, lv_event_t * e)
{
	action_exec_screen_load(__action_on_screen_load_main, flowState, e);
}

static void hide_group_for_group_g_iptv_menu(void)
{
	lv_dropdown_close(action_get_obj(WIDGET_ID_IDC_IPTV_MENU_DROPDOWN_0));
	lv_dropdown_close(action_get_obj(WIDGET_ID_IDC_IPTV_MENU_DROPDOWN_1));
	flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_IPTV_MENU_INFO, true);
}

static void change_group_to_g_iptv_cate(void)
{
	lv_dropdown_close(action_get_obj(WIDGET_ID_IDC_IPTV_MENU_DROPDOWN_0));
	lv_dropdown_close(action_get_obj(WIDGET_ID_IDC_IPTV_MENU_DROPDOWN_1));
	flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_IPTV_MENU_INFO, true);
	flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_IPTV_SEARCH_KB, true);
	flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_IPTV_SEARCH_TEXT, true);
	g_group = action_input_set_group(g_iptv_cate_group);
}

static void change_group_to_g_iptv_channel(void)
{
	lv_dropdown_close(action_get_obj(WIDGET_ID_IDC_IPTV_MENU_DROPDOWN_0));
	lv_dropdown_close(action_get_obj(WIDGET_ID_IDC_IPTV_MENU_DROPDOWN_1));
	flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_IPTV_MENU_INFO, true);
	flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_IPTV_SEARCH_KB, true);
	flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_IPTV_SEARCH_TEXT, true);
	g_group = action_input_set_group(g_iptv_channel_group);
}

static void change_group_to_g_iptv_media(void)
{
	flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_IPTV_SEARCH_KB, true);
	flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_IPTV_SEARCH_TEXT, true);
	g_group = action_input_set_group(g_iptv_media_group);
}

static void change_group_to_g_iptv_menu(void)
{
	lv_dropdown_close(action_get_obj(WIDGET_ID_IDC_IPTV_MENU_DROPDOWN_0));
	lv_dropdown_close(action_get_obj(WIDGET_ID_IDC_IPTV_MENU_DROPDOWN_1));
	flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_IPTV_MENU_INFO, false);
	flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_IPTV_SEARCH_KB, true);
	flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_IPTV_SEARCH_TEXT, true);
	g_group = action_input_set_group(g_iptv_menu_group);
}

static void change_group_to_g_iptv_return(void)
{
	lv_dropdown_close(action_get_obj(WIDGET_ID_IDC_IPTV_MENU_DROPDOWN_0));
	lv_dropdown_close(action_get_obj(WIDGET_ID_IDC_IPTV_MENU_DROPDOWN_1));
	flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_IPTV_MENU_INFO, true);
	flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_IPTV_SEARCH_KB, true);
	flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_IPTV_SEARCH_TEXT, true);
	g_group = action_input_set_group(g_iptv_return_group);
	action_lv_group_focus(WIDGET_ID_IDC_IPTV_RETURN);
}

static void change_group_to_g_group_from_menu_return(void)
{
	hide_group_for_group_g_iptv_menu();
	g_group = action_input_set_group(g_group_from_menu_return);
	if (g_group_from_menu_return == g_iptv_cate_group)
		iptv_focus_cate_item(g_iptv_info->cate_index);
	else if (g_group_from_menu_return == g_iptv_channel_group)
		iptv_focus_channel_item(g_iptv_info->channel_index);
}

static void change_group_to_g_iptv_region(void)
{
	flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_IPTV_MENU_INFO, false);
	g_group = action_input_set_group(g_iptv_region_group);
}

static void change_group_to_g_iptv_quality(void)
{
	flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_IPTV_MENU_INFO, false);
	g_group = action_input_set_group(g_iptv_quality_group);
}

static void change_group_to_search(void)
{
	flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_IPTV_SEARCH_KB, false);
	flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_IPTV_SEARCH_TEXT, false);
	action_lv_group_defocus(g_iptv_search_group);
	g_group = action_input_set_group(g_iptv_keyboard_group);
	lv_btnmatrix_set_selected_btn(action_get_obj(WIDGET_ID_IDC_IPTV_SEARCH_KB), 0);
	kb_sel_id = 0;
}

static void close_search_panel_to_cate(void)
{
	action_lv_group_defocus(g_group);
	flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_IPTV_SEARCH_KB, true);
	flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_IPTV_SEARCH_TEXT, true);
	g_iptv_info->cate_index = IPTV_CATE_ITEM_SEARCH;
	g_iptv_info->channel_index = 0;
	update_channel_list(g_iptv_info->cate_index);
	iptv_set_cate_checked(g_iptv_info->cate_index);
	change_group_to_g_iptv_cate();
	iptv_focus_cate_item(g_iptv_info->cate_index);
}

static void __action_iptv_channel_on_key(void *flowState, lv_event_t * e)
{
	uint32_t key = action_key_event_get_key(e);
	if (key == HVK_UP) {
		action_lv_group_focus_prev(g_iptv_channel_group);
	} else if (key == HVK_DOWN) {
		action_lv_group_focus_next(g_iptv_channel_group);
	} else if (key == HVK_ENTER) {
		unsigned int cate_index = g_iptv_info->cate_index;
		unsigned int channel_index = g_iptv_info->channel_index;
		const RegionInfo &region = g_iptv_info->regions[g_iptv_info->region_index];
		const ChannelInfo &channel = region.cates[cate_index].channels[channel_index];
		get_cate(channel.id);
	} else if (key == HVK_LEFT) {
		action_lv_group_defocus(g_group);
		change_group_to_g_iptv_cate();
		iptv_focus_cate_item(g_iptv_info->cate_index);
	} else if (key == HVK_RIGHT && g_iptv_info->pageinfo.total_av_num > 0) {
		action_lv_group_defocus(g_group);
		change_group_to_g_iptv_media();
	} else if (key == HVK_ESCAPE) {
		set_var_idv_top_buffing_str("100%");
		return action_push_screen(SCREEN_ID_IDD_MAIN, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	}
}

static void __action_iptv_cate_on_key(void *flowState, lv_event_t * e)
{
	(void)flowState;
	uint32_t key = action_key_event_get_key(e);
	if (key == HVK_UP) {
		action_lv_group_focus_prev(g_iptv_cate_group);
		update_channel_list(g_iptv_info->cate_index);
	} else if (key == HVK_DOWN) {
		action_lv_group_focus_next(g_iptv_cate_group);
		update_channel_list(g_iptv_info->cate_index);
	} else if (key == HVK_ENTER) {
		if (g_iptv_info->cate_index == IPTV_CATE_ITEM_SEARCH) {
			if (g_action_type == ACTION_IDLE) {
				change_group_to_search();
				lv_textarea_set_text(action_get_obj(WIDGET_ID_IDC_IPTV_SEARCH_KEY), "");
			}
		} else {
			change_group_to_g_iptv_channel();
			iptv_focus_channel_item(g_iptv_info->channel_index);
		}
	} else if (key == HVK_RIGHT) {
		if (g_iptv_info->cate_index == IPTV_CATE_ITEM_SEARCH) {
			if (g_iptv_info->pageinfo.total_av_num > 0) {
				action_lv_group_defocus(g_group);
				change_group_to_g_iptv_media();
				return;
			}
			return;
		}
		action_lv_group_defocus(g_group);
		change_group_to_g_iptv_channel();
		iptv_focus_channel_item(g_iptv_info->channel_index);
	} else if (key == HVK_ESCAPE) {
		set_var_idv_top_buffing_str("100%");
		return action_push_screen(SCREEN_ID_IDD_MAIN, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	}
}

static void __action_iptv_media_on_key(void *flowState, lv_event_t *e)
{
	uint32_t key  = action_key_event_get_key(e);
	int cur_index = (g_iptv_info->page_index - 1) * PAGE_AV_NUM;
	if (lv_group_get_focused(g_group) == action_get_obj(WIDGET_ID_IDC_IPTV_MEDIA_0))
		cur_index += 0;
	else if (lv_group_get_focused(g_group) == action_get_obj(WIDGET_ID_IDC_IPTV_MEDIA_1))
		cur_index += 1;
	else if (lv_group_get_focused(g_group) == action_get_obj(WIDGET_ID_IDC_IPTV_MEDIA_2))
		cur_index += 2;
	else if (lv_group_get_focused(g_group) == action_get_obj(WIDGET_ID_IDC_IPTV_MEDIA_3))
		cur_index += 3;
	if (key == HVK_UP) {
		cur_index -= 2;
	} else if (key == HVK_DOWN) {
		cur_index += 2;
	} else if (key == HVK_RIGHT) {
		cur_index += 1;
	} else if (key == HVK_LEFT) {
		if (lv_group_get_focused(g_group) == action_get_obj(WIDGET_ID_IDC_IPTV_MEDIA_1)
			|| lv_group_get_focused(g_group) == action_get_obj(WIDGET_ID_IDC_IPTV_MEDIA_3))
			cur_index -= 1;
	} else if (key == HVK_P_UP) {
		cur_index = cur_index - PAGE_AV_NUM - cur_index % PAGE_AV_NUM;
	} else if (key == HVK_P_DOWN) {
		cur_index = cur_index + PAGE_AV_NUM - cur_index % PAGE_AV_NUM;
	}
	if (cur_index < 0 || (cur_index >= g_iptv_info->pageinfo.total_av_num && g_iptv_info->pageinfo.is_end))
		return;
	else
		g_iptv_info->av_index = cur_index;

	if (lv_group_get_focused(g_group) == action_get_obj(WIDGET_ID_IDC_IPTV_MEDIA_0)) {
		if (key == HVK_UP) {
			if (get_avpage(HSVC_IPTVMGR_PAGE_PREV) == 0) {
				g_iptv->GetThumbAbortAll();
				g_next_focus_obj_id = WIDGET_ID_IDC_IPTV_MEDIA_2;
			}
		} else if (key == HVK_DOWN) {
			action_lv_group_focus(WIDGET_ID_IDC_IPTV_MEDIA_2);
		} else if (key == HVK_RIGHT) {
			action_lv_group_focus(WIDGET_ID_IDC_IPTV_MEDIA_1);
		} else if (key == HVK_LEFT) {
			action_lv_group_defocus(g_group);
			if (g_iptv_info->cate_index == IPTV_CATE_ITEM_SEARCH) {
				change_group_to_g_iptv_cate();
				iptv_focus_cate_item(g_iptv_info->cate_index);
			} else {
				change_group_to_g_iptv_channel();
			}
		}
	} else if (lv_group_get_focused(g_group) == action_get_obj(WIDGET_ID_IDC_IPTV_MEDIA_1)) {
		if (key == HVK_UP) {
			if (get_avpage(HSVC_IPTVMGR_PAGE_PREV) == 0) {
				g_iptv->GetThumbAbortAll();
				g_next_focus_obj_id = WIDGET_ID_IDC_IPTV_MEDIA_3;
			}
		} else if (key == HVK_DOWN) {
			action_lv_group_focus(WIDGET_ID_IDC_IPTV_MEDIA_3);
		} else if (key == HVK_RIGHT) {
			action_lv_group_focus(WIDGET_ID_IDC_IPTV_MEDIA_2);
		} else if (key == HVK_LEFT) {
			action_lv_group_focus(WIDGET_ID_IDC_IPTV_MEDIA_0);
		}
	} else if (lv_group_get_focused(g_group) == action_get_obj(WIDGET_ID_IDC_IPTV_MEDIA_2)) {
		if (key == HVK_UP) {
			action_lv_group_focus(WIDGET_ID_IDC_IPTV_MEDIA_0);
		} else if (key == HVK_DOWN) {
			if (get_avpage(HSVC_IPTVMGR_PAGE_NEXT) == 0) {
				g_iptv->GetThumbAbortAll();
				g_next_focus_obj_id = WIDGET_ID_IDC_IPTV_MEDIA_0;
			}
		} else if (key == HVK_RIGHT) {
			action_lv_group_focus(WIDGET_ID_IDC_IPTV_MEDIA_3);
		} else if (key == HVK_LEFT) {
			action_lv_group_defocus(g_group);
			if (g_iptv_info->cate_index == IPTV_CATE_ITEM_SEARCH) {
				change_group_to_g_iptv_cate();
				iptv_focus_cate_item(g_iptv_info->cate_index);
			} else {
				change_group_to_g_iptv_channel();
			}
		}
	} else if (lv_group_get_focused(g_group) == action_get_obj(WIDGET_ID_IDC_IPTV_MEDIA_3)) {
		if (key == HVK_UP) {
			action_lv_group_focus(WIDGET_ID_IDC_IPTV_MEDIA_1);
		} else if (key == HVK_DOWN) {
			if (get_avpage(HSVC_IPTVMGR_PAGE_NEXT) == 0) {
				g_iptv->GetThumbAbortAll();
				g_next_focus_obj_id = WIDGET_ID_IDC_IPTV_MEDIA_1;
			}
		} else if (key == HVK_RIGHT) {
			if (get_avpage(HSVC_IPTVMGR_PAGE_NEXT) == 0) {
				g_iptv->GetThumbAbortAll();
				g_next_focus_obj_id = WIDGET_ID_IDC_IPTV_MEDIA_0;
			}
		} else if (key == HVK_LEFT) {
			action_lv_group_focus(WIDGET_ID_IDC_IPTV_MEDIA_2);
		}
	}
	if (key == HVK_P_UP) {
		if (get_avpage(HSVC_IPTVMGR_PAGE_PREV) == 0) {
			g_iptv->GetThumbAbortAll();
			g_next_focus_obj_id = WIDGET_ID_IDC_IPTV_MEDIA_0;
		}
	} else if (key == HVK_P_DOWN) {
		if (get_avpage(HSVC_IPTVMGR_PAGE_NEXT) == 0) {
			g_iptv->GetThumbAbortAll();
			g_next_focus_obj_id = WIDGET_ID_IDC_IPTV_MEDIA_0;
		}
	} else if (key == HVK_ESCAPE) {
		set_var_idv_top_buffing_str("100%");
		return action_push_screen(SCREEN_ID_IDD_MAIN, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	}
}

static void __action_iptv_menu_on_key(void *flowState, lv_event_t * e)
{
	uint32_t key = action_key_event_get_key(e);
	if (key == HVK_UP) {
		action_lv_group_focus_prev(g_iptv_menu_group);
	} else if (key == HVK_DOWN) {
		action_lv_group_focus_next(g_iptv_menu_group);
	} else if (key == HVK_ESCAPE || key == HVK_MENU) {
		action_lv_group_defocus(g_group);
		change_group_to_g_group_from_menu_return();
	}
}

static void __action_iptv_entry_on_key(void *flowState, lv_event_t * e)
{
	(void)flowState;
	uint32_t key = action_key_event_get_key(e);
	if (key == HVK_ESCAPE) {
		set_var_idv_top_buffing_str("100%");
		action_push_screen(SCREEN_ID_IDD_MAIN, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	}
}

static void __action_iptv_region_on_key(void *flowState, lv_event_t * e)
{
	uint32_t key = action_key_event_get_key(e);
	if (key == HVK_ESCAPE) {
		change_group_to_g_iptv_menu();
	}
}

static void __action_iptv_quality_on_key(void *flowState, lv_event_t * e)
{
	uint32_t key = action_key_event_get_key(e);
	if (key == HVK_ESCAPE) {
		change_group_to_g_iptv_menu();
	}
}

static void update_avinfo(void)
{
	unsigned int i = 0;
	char page_info[32] = { 0 };
	ArrayOfidv_struct_iptv_media_infoValue items = flow::getGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_IPTV_MEDIA_INFO_ARRAY);
	for (i = 0; i < g_iptv_info->pageinfo.cur_page_av_num; i++) {
		idv_struct_iptv_media_infoValue val;
		if (g_iptv_info->avinfo[i].avType == 0) {
			val.is_live(false);
			val.is_upcoming(false);
			val.duration(g_iptv_info->avinfo[i].duration);
		} else if (g_iptv_info->avinfo[i].avType == 1) {
			val.is_live(true);
			val.is_upcoming(false);
		} else if (g_iptv_info->avinfo[i].avType == 2) {
			val.is_live(false);
			val.is_upcoming(true);
		}
		val.hidden(false);
		val.title(g_iptv_info->avinfo[i].title);
		val.view(g_iptv_info->avinfo[i].viewCount);
		val.view_hidden(g_iptv_info->avinfo[i].viewCount == 0);
		val.image((int32_t)&img_idb_youtube_thumbnail);
		items.at(i, val);
	}
	for (i = g_iptv_info->pageinfo.cur_page_av_num; i < PAGE_AV_NUM; i++) {
		idv_struct_iptv_media_infoValue val;
		val.view(0);
		val.view_hidden(true);
		val.title("");
		val.duration("");
		val.hidden(true);
		val.is_live(false);
		val.image((int32_t)&img_idb_youtube_thumbnail);
		items.at(i, val);
	}
	snprintf(page_info, sizeof(page_info), "[%d / %d]", g_iptv_info->page_index, g_iptv_info->pageinfo.total_page_num);
	set_var_idv_iptv_page_info(page_info);
	flow::setGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_IPTV_MEDIA_INFO_ARRAY, items);
	if (g_group == g_iptv_media_group)
		action_lv_group_focus(g_next_focus_obj_id);
	set_g_action_type(ACTION_IDLE);
}

static void update_thumbnail(void)
{
	int i = 0;
	ArrayOfidv_struct_iptv_media_infoValue items = flow::getGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_IPTV_MEDIA_INFO_ARRAY);
	for (i = 0; i < PAGE_AV_NUM; i++) {
		if (g_iptv_info->image[i]) {
			idv_struct_iptv_media_infoValue val = items.at(i);
			val.image(g_iptv_info->image[i]);
			items.at(i, val);
			g_iptv_info->image[i] = 0;
		}
	}
	flow::setGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_IPTV_MEDIA_INFO_ARRAY, items);
}

static int get_cate(const char *cate_id)
{
	if (g_action_type != ACTION_IDLE) {
		printf("action_type is not idle\n");
		return -1;
	}
	if (!cate_id || !cate_id[0]) {
		return -1;
	}
	clear_avinfo();

	g_iptv->GetThumbAbortAll();
	g_iptv->GetCateAVItems((char *)cate_id, PAGE_AV_NUM);

	set_var_idv_top_buffing_str("0%");
	set_g_action_type(ACTION_CATE_REQ);
	printf("%s() cate_id : %s\r\n", __func__, cate_id);
	return 0;
}

static int get_search(const char *key)
{
	if (g_action_type != ACTION_IDLE) {
		printf("action_type is not idle\n");
		return -1;
	}
	clear_avinfo();

	g_iptv->GetSearchAVItems(key, PAGE_AV_NUM);

	set_var_idv_top_buffing_str("0%");
	set_g_action_type(ACTION_CATE_REQ);
	printf("%s() key : %s\r\n", __func__, key);
	return 0;
}

static void update_channel_list(unsigned int cate_index)
{
	RegionInfo *region = iptv_get_region(g_iptv_info->region_index);
	if (!region || cate_index >= region->cates.size())
		return;
	CategoryInfo &cate = region->cates[cate_index];

	action_update_list_content(
		WIDGET_ID_IDC_IPTV_CHANNEL_LIST,
		g_iptv_channel_group,
		cate.channels,
		update_iptv_channel_list_item_content,
		UpdateListFocusMode::eFirst
	);
	g_iptv_info->channel_index = 0;
	iptv_set_channel_checked(g_iptv_info->channel_index);
	if (g_group != g_iptv_channel_group)
		action_lv_group_defocus(g_iptv_channel_group);
}

static void update_cate_list(void)
{
	RegionInfo *region = iptv_get_region(g_iptv_info->region_index);
	if (!region)
		return;

	action_update_list_content(
		WIDGET_ID_IDC_IPTV_CATE_LIST,
		g_iptv_cate_group,
		region->cates,
		update_iptv_cate_list_item_content,
		UpdateListFocusMode::eReserve
	);

}

static void iptv_list_item_on_focus(lv_obj_t *item)
{
	iptv_set_list_item_label_long_mode(item, LV_LABEL_LONG_SCROLL_CIRCULAR);
}

static void iptv_list_item_on_defocus(lv_obj_t *item)
{
	iptv_set_list_item_label_long_mode(item, LV_LABEL_LONG_CLIP);
}

void action_iptv_cate_list_on_focused(void *flowState, lv_event_t *e)
{
	(void)flowState;
	lv_obj_t *item = (lv_obj_t *)lv_event_get_target(e);
	unsigned int index = (unsigned int)e->user_data;
	if (!item)
		return;

	g_iptv_info->cate_index = index;
	iptv_set_cate_checked(index);
	iptv_list_item_on_focus(item);
}

void action_iptv_cate_list_on_defocused(void *flowState, lv_event_t *e)
{
	(void)flowState;
	lv_obj_t *item = (lv_obj_t *)lv_event_get_target(e);
	if (item)
		iptv_list_item_on_defocus(item);
}

void action_iptv_channel_list_on_focused(void *flowState, lv_event_t *e)
{
	(void)flowState;
	lv_obj_t *item = (lv_obj_t *)lv_event_get_target(e);
	unsigned int index = (unsigned int)e->user_data;
	if (!item)
		return;

	lv_obj_scroll_to_view_recursive(item, LV_ANIM_OFF);
	g_iptv_info->channel_index = index;
	iptv_set_channel_checked(index);
	iptv_list_item_on_focus(item);
}

void action_iptv_channel_list_on_defocused(void *flowState, lv_event_t *e)
{
	(void)flowState;
	lv_obj_t *item = (lv_obj_t *)lv_event_get_target(e);
	if (item)
		iptv_list_item_on_defocus(item);
}

static void __action_search_on_key(void *flowState, lv_event_t * e)
{
	uint32_t key = action_key_event_get_key(e);
	if (key == HVK_ESCAPE) {
		close_search_panel_to_cate();
	} else if (key == HVK_DOWN) {
		action_lv_group_defocus(g_group);
		change_group_to_search();
	}
}

static void __action_keyboard_on_key(void *flowState, lv_event_t * e)
{
	uint32_t key = action_key_event_get_key(e);
	if (key == HVK_ESCAPE) {
		close_search_panel_to_cate();
	} else if (key == HVK_UP) {
		lv_btnmatrix_t *btnm = &((lv_keyboard_t *)action_get_obj(WIDGET_ID_IDC_IPTV_SEARCH_KB))->btnm;
		if(btnm->button_areas[kb_sel_id].y1 == btnm->button_areas[0].y1) {
			action_lv_group_defocus(g_group);
			g_group = action_input_set_group(g_iptv_search_group);
		}
	}
	kb_sel_id = ((lv_keyboard_t *)action_get_obj(WIDGET_ID_IDC_IPTV_SEARCH_KB))->btnm.btn_id_sel;
}

void action_iptv_on_key(void *flowState, lv_event_t * e)
{
	uint32_t key = action_key_event_get_key(e);
	if (key == HVK_MENU && (g_group == g_iptv_cate_group || g_group == g_iptv_channel_group || g_group == g_iptv_media_group)) {
		action_lv_group_defocus(g_group);
		g_group_from_menu_return = g_group;
		change_group_to_g_iptv_menu();
	} else if (key == HVK_EPG) {
		g_iptv_setting_overlay = true;
		action_transfer_session_all(SCREEN_ID_IDD_SETTING_VIDEO);
		return action_push_screen(SCREEN_ID_IDD_SETTING_VIDEO, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (key == ACTION_USER_EVENT_CATELIST_UPDATE) {
		get_config();
		update_cate_list();
		const RegionInfo &region = g_iptv_info->regions[g_iptv_info->region_index];
		if (region.cates.size() <= IPTV_CATE_FIRST_VALID_INDEX) {
			g_iptv_info->cate_index = IPTV_CATE_ITEM_SEARCH;
			change_group_to_g_iptv_cate();
			return;
		}
		g_iptv_info->cate_index = IPTV_CATE_FIRST_VALID_INDEX;
		update_channel_list(g_iptv_info->cate_index);
		iptv_set_cate_checked(g_iptv_info->cate_index);
		const ChannelInfo &channel = region.cates[g_iptv_info->cate_index].channels[g_iptv_info->channel_index];
		get_cate(channel.id);
		iptv_focus_cate_item(g_iptv_info->cate_index);
		change_group_to_g_iptv_cate();
	} else if (key == ACTION_USER_EVENT_AVINFO_UPDATE) {
		update_avinfo();
		get_page_thumbnail(g_iptv_info->page_index);
		set_var_idv_top_buffing_str("100%");
	} else if (key == ACTION_USER_EVENT_CATE_AVINFO_UPDATE) {
		lv_group_focus_obj(action_get_obj(WIDGET_ID_IDC_IPTV_MEDIA_0));
		action_lv_group_defocus(g_iptv_media_group);
		update_avinfo();
		get_page_thumbnail(g_iptv_info->page_index);
		set_var_idv_top_buffing_str("100%");
	} else if (key == ACTION_USER_EVENT_THUMB_UPDATE) {
		update_thumbnail();
	} else if (key == ACTION_USER_EVENT_CATE_GET_FAIL) {
		set_var_idv_top_buffing_str("100%");
		const char *msg = get_var_ids(get_var_idv_language_id(), TEXTS_IDS_VIDEO_INFO_ERROR_RETRY_AGAIN);
		set_var_idv_top_text_msg(msg);
		action_msg_popup(WIDGET_ID_IDC_TOP_MSG, true, 2000);
		action_lv_group_defocus(g_group);
		change_group_to_g_iptv_return();
	} else if (key == ACTION_USER_EVENT_VIDEO_INFO_GET_FAIL) {
		set_var_idv_top_buffing_str("100%");
		const char *msg = get_var_ids(get_var_idv_language_id(), TEXTS_IDS_VIDEO_INFO_ERROR_RETRY_AGAIN);
		set_var_idv_top_text_msg(msg);
		action_msg_popup(WIDGET_ID_IDC_TOP_MSG, true, 2000);
	} else if (key == ACTION_USER_EVENT_PAGE_GET_END) {
		char page_info[32] = { 0 };
		set_var_idv_top_buffing_str("100%");
		if (g_iptv_info->pageinfo.total_page_num == 0) {
			snprintf(page_info, sizeof(page_info), "[1 / 1]");
		} else {
			snprintf(page_info, sizeof(page_info), "[%d / %d]", g_iptv_info->page_index, g_iptv_info->pageinfo.total_page_num);
		}
		set_var_idv_iptv_page_info(page_info);
	} else if (key == ACTION_USER_EVENT_VERSION_UPDATE) {
		int ret = g_iptv->GetCateItems();
	} else if (g_group == g_iptv_return_group) {
		__action_iptv_entry_on_key(flowState, e);
	} else if (g_group == g_iptv_cate_group) {
		__action_iptv_cate_on_key(flowState, e);
	} else if (g_group == g_iptv_channel_group) {
		__action_iptv_channel_on_key(flowState, e);
	} else if (g_group == g_iptv_media_group) {
		__action_iptv_media_on_key(flowState, e);
	} else if (g_group == g_iptv_menu_group) {
		__action_iptv_menu_on_key(flowState, e);
	} else if (g_group == g_iptv_region_group) {
		__action_iptv_region_on_key(flowState, e);
	} else if (g_group == g_iptv_quality_group) {
		__action_iptv_quality_on_key(flowState, e);
	} else if (g_group == g_iptv_search_group) {
		__action_search_on_key(flowState, e);
	} else if (g_group == g_iptv_keyboard_group) {
		__action_keyboard_on_key(flowState, e);
	}
}

void action_iptv_cate_list_on_click(void *flowState, lv_event_t *e)
{
	(void)flowState;
	unsigned int index = (unsigned int)e->user_data;
	if (g_group != g_iptv_cate_group) {
		action_lv_group_defocus(g_group);
		hide_group_for_group_g_iptv_menu();
		change_group_to_g_iptv_cate();
	}

	g_group = action_input_set_group(g_iptv_cate_group);
	action_lv_group_focus_obj((lv_obj_t *)lv_event_get_target(e));

	g_iptv_info->cate_index = index;
	iptv_set_cate_checked(index);
	update_channel_list(index);

	if (index == IPTV_CATE_ITEM_SEARCH) {
		if (g_action_type == ACTION_IDLE) {
			change_group_to_search();
			lv_textarea_set_text(action_get_obj(WIDGET_ID_IDC_IPTV_SEARCH_KEY), "");
		}
	}
}

void action_iptv_channel_list_on_click(void *flowState, lv_event_t *e)
{
	(void)flowState;
	unsigned int index = (unsigned int)e->user_data;
	unsigned int cate_index = g_iptv_info->cate_index;
	if (g_group != g_iptv_channel_group) {
		action_lv_group_defocus(g_group);
		hide_group_for_group_g_iptv_menu();
		change_group_to_g_iptv_channel();
	}

	g_group = action_input_set_group(g_iptv_channel_group);
	action_lv_group_focus_obj((lv_obj_t *)lv_event_get_target(e));
	g_iptv_info->channel_index = index;
	iptv_set_channel_checked(index);

	const RegionInfo &region = g_iptv_info->regions[g_iptv_info->region_index];
	const ChannelInfo &channel = region.cates[cate_index].channels[index];
	get_cate(channel.id);
}

static void __action_iptv_media_on_click(void *flowState, lv_event_t * e)
{
	unsigned int i = (unsigned int)e->user_data - 15;
	if (i >= g_iptv_info->pageinfo.cur_page_av_num) {
		action_lv_group_defocus(g_iptv_media_group);
		return;
	}
	if (g_group != g_iptv_media_group) {
		action_lv_group_defocus(g_group);
		hide_group_for_group_g_iptv_menu();
		change_group_to_g_iptv_media();
	}
	action_lv_group_defocus(g_group);
	action_lv_group_focus(g_iptv_media_objs[i]);

	g_iptv->GetAbort();
	g_iptv->GetThumbAbortAll();
	g_iptv_info->av_index = g_iptv_info->avinfo[i].index;
	action_transfer_session(g_session_id, SCREEN_ID_IDD_IPTV_VIDEO);
	ScreenArgs args;
	args.Push("iptv-session", g_session_id);
	args.Push("page-avnum", (int)PAGE_AV_NUM);
	args.Push("total-avnum", g_iptv_info->pageinfo.total_av_num);
	args.Push("page-index", g_iptv_info->page_index);
	args.Push("start-index", g_iptv_info->avinfo[i].index);
	action_set_screen_load_args(SCREEN_ID_IDD_IPTV_VIDEO, args);
	action_push_screen(SCREEN_ID_IDD_IPTV_VIDEO, LV_SCR_LOAD_ANIM_NONE, 0, 0);
}

static void __action_iptv_menu_on_click(void *flowState, lv_event_t * e)
{
	int id = FLOW_USER_DATA_ID(e->user_data);
	if (id == WIDGET_ID_IDC_IPTV_BOTTOM_MENU) {
		if (lv_obj_has_flag(action_get_obj(WIDGET_ID_IDC_IPTV_MENU_INFO), LV_OBJ_FLAG_HIDDEN))
			g_group_from_menu_return = g_group;
		else
			return change_group_to_g_group_from_menu_return();
	}
	if (g_group != g_iptv_menu_group) {
		action_lv_group_defocus(g_group);
		change_group_to_g_iptv_menu();
	}

	switch (id) {
	case WIDGET_ID_IDC_IPTV_MENU_0: {
		lv_dropdown_open(action_get_obj(WIDGET_ID_IDC_IPTV_MENU_DROPDOWN_0));
		g_group = action_input_set_group(g_iptv_region_group);
		break;
	}
	case WIDGET_ID_IDC_IPTV_MENU_1: {
		lv_dropdown_open(action_get_obj(WIDGET_ID_IDC_IPTV_MENU_DROPDOWN_1));
		g_group = action_input_set_group(g_iptv_quality_group);
		break;
	}
	default:
		break;
	}
}

static void __action_iptv_region_on_click(void *flowState, lv_event_t * e)
{
	if (lv_dropdown_is_open(action_get_obj(WIDGET_ID_IDC_IPTV_MENU_DROPDOWN_0))) {
		lv_dropdown_open(action_get_obj(WIDGET_ID_IDC_IPTV_MENU_DROPDOWN_0));
		g_group = action_input_set_group(g_iptv_region_group);
		return;
	}
	if (g_group != g_iptv_region_group) {
		action_lv_group_defocus(g_group);
		change_group_to_g_iptv_region();
	}
	int id = FLOW_USER_DATA_ID(e->user_data);
	if (id == WIDGET_ID_IDC_IPTV_MENU_DROPDOWN_LIST_0 || id == WIDGET_ID_IDC_IPTV_MENU_DROPDOWN_0) {
		unsigned int selected0 = lv_dropdown_get_selected(action_get_obj(WIDGET_ID_IDC_IPTV_MENU_DROPDOWN_0));
		unsigned int prev_cate_index = g_iptv_info->cate_index;
		RegionInfo *region = iptv_get_region(selected0);
		if (!region) {
			change_group_to_g_iptv_menu();
			lv_event_stop_processing(e);
			return;
		}
		const char *region_name = region->name;

		if (strcmp(g_iptv_info->config.region, region_name) != 0 ||
			g_iptv_info->region_index != selected0) {
			int ret = g_iptv->SetRegion((char *)region_name);
			if (ret == 0) {
				snprintf(g_iptv_info->config.region, sizeof(g_iptv_info->config.region), "%s",
					region_name);
				g_iptv_info->region_index = selected0;
				g_iptv->GetAbort();
				g_iptv->GetThumbAbortAll();
				clear_avinfo();
				set_g_action_type(ACTION_IDLE);
				update_cate_list();
				g_iptv_info->cate_index = prev_cate_index;
				update_channel_list(g_iptv_info->cate_index);
				iptv_set_cate_checked(g_iptv_info->cate_index);
				ChannelInfo *channel = iptv_get_channel(g_iptv_info->region_index,
					g_iptv_info->cate_index, g_iptv_info->channel_index);
				if (channel)
					get_cate(channel->id);
			}
		}
		change_group_to_g_iptv_menu();
		lv_event_stop_processing(e);
	}
}

static void __action_iptv_quality_on_click(void *flowState, lv_event_t * e)
{
	if (lv_dropdown_is_open(action_get_obj(WIDGET_ID_IDC_IPTV_MENU_DROPDOWN_1))) {
		lv_dropdown_open(action_get_obj(WIDGET_ID_IDC_IPTV_MENU_DROPDOWN_1));
		g_group = action_input_set_group(g_iptv_quality_group);
		return;
	}
	if (g_group != g_iptv_quality_group) {
		action_lv_group_defocus(g_group);
		change_group_to_g_iptv_quality();
	}
	int id = FLOW_USER_DATA_ID(e->user_data);
	if (id == WIDGET_ID_IDC_IPTV_MENU_DROPDOWN_LIST_1 || WIDGET_ID_IDC_IPTV_MENU_DROPDOWN_1) {
		int selected1 = lv_dropdown_get_selected(action_get_obj(WIDGET_ID_IDC_IPTV_MENU_DROPDOWN_1));
		if (g_iptv_info->config.qualityType != g_quality_type_map[selected1]) {
			g_iptv->SetQualityType(g_quality_type_map[selected1]);
			g_iptv_info->config.qualityType = g_quality_type_map[selected1];
		}
		change_group_to_g_iptv_menu();
		lv_event_stop_processing(e);
	}
}

static void __action_iptv_keyboard_key_on_click(void *flowState, lv_event_t * e)
{
	const char *txt = lv_btnmatrix_get_btn_text(action_get_obj(WIDGET_ID_IDC_IPTV_SEARCH_KB), \
						lv_btnmatrix_get_selected_btn(action_get_obj(WIDGET_ID_IDC_IPTV_SEARCH_KB)));
	if (txt && strcmp(txt, LV_SYMBOL_OK) == 0) {
		g_iptv->GetThumbAbortAll();
		get_search(lv_textarea_get_text(action_get_obj(WIDGET_ID_IDC_IPTV_SEARCH_KEY)));
		close_search_panel_to_cate();
	}
	kb_sel_id = ((lv_keyboard_t *)action_get_obj(WIDGET_ID_IDC_IPTV_SEARCH_KB))->btnm.btn_id_sel;
}

static void __action_iptv_menu_opt_on_click(void *flowState, lv_event_t * e)
{
	int id = FLOW_USER_DATA_ID(e->user_data);
	switch (id) {
	case WIDGET_ID_IDC_IPTV_MENU_DROPDOWN_0:
	case WIDGET_ID_IDC_IPTV_MENU_DROPDOWN_LIST_0:
		return __action_iptv_region_on_click(flowState, e);
	case WIDGET_ID_IDC_IPTV_MENU_DROPDOWN_1:
	case WIDGET_ID_IDC_IPTV_MENU_DROPDOWN_LIST_1:
		return __action_iptv_quality_on_click(flowState, e);
	default:
		break;
	}
}

static void __action_iptv_bottom_panel_on_click(void *flowState, lv_event_t * e)
{
	int id = FLOW_USER_DATA_ID(e->user_data);
	switch (id) {
	case WIDGET_ID_IDC_IPTV_BOTTOM_MENU:
		return __action_iptv_menu_on_click(flowState, e);
	case WIDGET_ID_IDC_IPTV_RETURN:
		set_var_idv_top_buffing_str("100%");
		return action_push_screen(SCREEN_ID_IDD_MAIN, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	}
}

static void __action_iptv_search_on_click(void *flowState, lv_event_t * e)
{
	int id = FLOW_USER_DATA_ID(e->user_data);
	switch (id) {
	case WIDGET_ID_IDC_IPTV_SEARCH_SELECT: {
		if (g_group != g_iptv_search_group) {
			action_lv_group_defocus(g_group);
			g_group = action_input_set_group(g_iptv_search_group);
		}
		g_iptv->GetThumbAbortAll();
		get_search(lv_textarea_get_text(action_get_obj(WIDGET_ID_IDC_IPTV_SEARCH_KEY)));
		close_search_panel_to_cate();
		break;
	}
	case WIDGET_ID_IDC_IPTV_SEARCH_KB: {
		if (g_group != g_iptv_keyboard_group) {
			action_lv_group_defocus(g_group);
			change_group_to_search();
		}
		const char *txt = lv_btnmatrix_get_btn_text(action_get_obj(WIDGET_ID_IDC_IPTV_SEARCH_KB), \
		lv_btnmatrix_get_selected_btn(action_get_obj(WIDGET_ID_IDC_IPTV_SEARCH_KB)));
		if (txt && strcmp(txt, LV_SYMBOL_OK) == 0) {
			g_iptv->GetThumbAbortAll();
			get_search(lv_textarea_get_text(action_get_obj(WIDGET_ID_IDC_IPTV_SEARCH_KEY)));
			close_search_panel_to_cate();
		}
		break;
	}
	default:
		break;
	}
}

static void __action_iptv_page_on_click(void *flowState, lv_event_t * e)
{
	int id = FLOW_USER_DATA_ID(e->user_data);
	int cur_index = (g_iptv_info->page_index - 1) * PAGE_AV_NUM;
	if (lv_group_get_focused(g_iptv_media_group) == action_get_obj(WIDGET_ID_IDC_IPTV_MEDIA_0))
		cur_index += 0;
	else if (lv_group_get_focused(g_iptv_media_group) == action_get_obj(WIDGET_ID_IDC_IPTV_MEDIA_1))
		cur_index += 1;
	else if (lv_group_get_focused(g_iptv_media_group) == action_get_obj(WIDGET_ID_IDC_IPTV_MEDIA_2))
		cur_index += 2;
	else if (lv_group_get_focused(g_iptv_media_group) == action_get_obj(WIDGET_ID_IDC_IPTV_MEDIA_3))
		cur_index += 3;

	if (id == WIDGET_ID_IDC_IPTV_PREV_PAGE)
		cur_index = cur_index - PAGE_AV_NUM - cur_index % PAGE_AV_NUM;
	else if (id == WIDGET_ID_IDC_IPTV_NEXT_PAGE)
		cur_index = cur_index + PAGE_AV_NUM - cur_index % PAGE_AV_NUM;
	else
		return;

	if (cur_index < 0 || (cur_index >= g_iptv_info->pageinfo.total_av_num && g_iptv_info->pageinfo.is_end))
		return;
	else
		g_iptv_info->av_index = cur_index;

	if (id == WIDGET_ID_IDC_IPTV_PREV_PAGE) {
		if (get_avpage(HSVC_IPTVMGR_PAGE_PREV) == 0) {
			g_iptv->GetThumbAbortAll();
			g_next_focus_obj_id = WIDGET_ID_IDC_IPTV_MEDIA_0;
		}
	} else if (id == WIDGET_ID_IDC_IPTV_NEXT_PAGE) {
		if (get_avpage(HSVC_IPTVMGR_PAGE_NEXT) == 0) {
			g_iptv->GetThumbAbortAll();
			g_next_focus_obj_id = WIDGET_ID_IDC_IPTV_MEDIA_0;
		}
	}
}

void action_iptv_on_click(void *flowState, lv_event_t * e)
{
	int id = FLOW_USER_DATA_ID(e->user_data);
	int group = FLOW_USER_DATA_EXTRA(e->user_data);
	if (group == 1)
		__action_iptv_menu_on_click(flowState, e);
	else if (group == 2)
		__action_iptv_menu_opt_on_click(flowState, e);
	else if (group == 3)
		__action_iptv_bottom_panel_on_click(flowState, e);
	else if (group == 4)
		__action_iptv_search_on_click(flowState, e);
	else if (group == 5)
		__action_iptv_page_on_click(flowState, e);
	else if (id >= 15 && id <= 18)
		__action_iptv_media_on_click(flowState, e);
}

void action_iptv_on_screen_unload(void *flowState, lv_event_t * e)
{
	if (g_iptv_setting_overlay)
		return;

	lv_dropdown_close(action_get_obj(WIDGET_ID_IDC_IPTV_MENU_DROPDOWN_0));
	lv_dropdown_close(action_get_obj(WIDGET_ID_IDC_IPTV_MENU_DROPDOWN_1));
	flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_IPTV_MENU_INFO, true);
	flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_IPTV_SEARCH_KB, true);
	flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_IPTV_SEARCH_TEXT, true);
}
#else
void action_iptv_on_click(void *flowState, lv_event_t * e) { }
void action_iptv_on_key(void *flowState, lv_event_t * e) { }
void action_iptv_on_screen_load(void *flowState, lv_event_t * e) { }
void action_iptv_on_screen_unload(void *flowState, lv_event_t * e) { }
void action_iptv_cate_list_on_focused(void *flowState, lv_event_t *e) { }
void action_iptv_cate_list_on_defocused(void *flowState, lv_event_t *e) { }
void action_iptv_cate_list_on_click(void *flowState, lv_event_t *e) { }
void action_iptv_channel_list_on_click(void *flowState, lv_event_t *e) { }
void action_iptv_channel_list_on_defocused(void *flowState, lv_event_t *e) { }
void action_iptv_channel_list_on_focused(void *flowState, lv_event_t *e) { }
#endif
