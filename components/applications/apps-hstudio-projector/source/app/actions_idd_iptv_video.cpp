#include "screens.h"
#include "actions.h"
#ifdef CONFIG_ENABLE_SCREEN_ID_IDD_IPTV_VIDEO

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
#include "actions_public_resource_id.h"

#define ACTION_USER_EVENT_STATE_EOS                         ACTION_USER_EVENT(SCREEN_ID_IDD_IPTV_VIDEO, 1)
#define ACTION_USER_EVENT_STATE_PLAYING                     ACTION_USER_EVENT(SCREEN_ID_IDD_IPTV_VIDEO, 2)
#define ACTION_USER_EVENT_STATE_PAUSED                      ACTION_USER_EVENT(SCREEN_ID_IDD_IPTV_VIDEO, 3)
#define ACTION_USER_EVENT_PAGE_GET_SUCCESS                  ACTION_USER_EVENT(SCREEN_ID_IDD_IPTV_VIDEO, 4)
#define ACTION_USER_EVENT_PAGE_GET_END                      ACTION_USER_EVENT(SCREEN_ID_IDD_IPTV_VIDEO, 5)
#define ACTION_USER_EVENT_PAGE_GET_FAIL                     ACTION_USER_EVENT(SCREEN_ID_IDD_IPTV_VIDEO, 6)
#define ACTION_USER_EVENT_PAGE_GET_ABORT                    ACTION_USER_EVENT(SCREEN_ID_IDD_IPTV_VIDEO, 7)
#define ACTION_USER_EVENT_LINK_GET_SUCCESS                  ACTION_USER_EVENT(SCREEN_ID_IDD_IPTV_VIDEO, 8)
#define ACTION_USER_EVENT_LINK_GET_FAIL                     ACTION_USER_EVENT(SCREEN_ID_IDD_IPTV_VIDEO, 9)
#define ACTION_USER_EVENT_LINK_GET_UNSUPPORTED              ACTION_USER_EVENT(SCREEN_ID_IDD_IPTV_VIDEO, 10)
#define ACTION_USER_EVENT_LINK_GET_ABORT                    ACTION_USER_EVENT(SCREEN_ID_IDD_IPTV_VIDEO, 11)
#define ACTION_USER_EVENT_UPDATE_POSITION                   ACTION_USER_EVENT(SCREEN_ID_IDD_IPTV_VIDEO, 12)
#define ACTION_USER_EVENT_STATE_READY                       ACTION_USER_EVENT(SCREEN_ID_IDD_IPTV_VIDEO, 13)
#define ACTION_USER_EVENT_BUFFERING                         ACTION_USER_EVENT(SCREEN_ID_IDD_IPTV_VIDEO, 14)
#define ACTION_USER_EVENT_VIDEO_PLAY_ERROR                  ACTION_USER_EVENT(SCREEN_ID_IDD_IPTV_VIDEO, 15)
#define ACTION_USER_EVENT_IPTV_VIDEO_EXIT                   ACTION_USER_EVENT(SCREEN_ID_IDD_IPTV_VIDEO, 16)

#define KEY_REPEAT_INTERVAL 220

#define URL_VIDEO_TOKEN     "v://"
#define URL_AUDIO_TOKEN     "a://"
#define URL_SINGLE_AVTOKEN  "av://"
#define URL_LIVE_AVTOKEN    "hls://"

namespace {
	class AvInfo {
	public:
		int play_time;
		int total_time;
		int av_type;
		char title[128];

		AvInfo()
			: play_time(0)
			, total_time(1)
			, av_type(0)
		{
			::memset(title, 0, sizeof(title));
		}
	};

	class LinkInfo {
	public:
		char url[3072];
		char url2[3072];
		bool is_double_urls;

		LinkInfo()
			: is_double_urls(false)
		{
			::memset(url, 0, sizeof(url));
			::memset(url2, 0, sizeof(url2));
		}
	};

	class PageInfo {
	public:
		unsigned int total_av_num; // 1-based
		unsigned int total_page_num;
		unsigned int cur_page_av_num;
		unsigned int per_page_av_num;

		PageInfo()
			: total_av_num(0)
			, total_page_num(0)
			, cur_page_av_num(0)
			, per_page_av_num(0)
		{
		}
	};

	class PlayCtrl {
	public:
		bool is_playing;
		char tmp_buf[128];
		char buffing_str[100];
		unsigned int av_index;
		unsigned int page_index; // 1-based
		AvInfo avinfo;
		LinkInfo linkinfo;
		PageInfo pageinfo;

		PlayCtrl()
			: is_playing(false)
			, av_index(0)
			, page_index(0)
		{
			::memset(tmp_buf, 0, sizeof(tmp_buf));
			::memset(buffing_str, 0, sizeof(buffing_str));
		}
	};
}

typedef enum {
	ACTION_IDLE,
	ACTION_NEXT_LINK_REQ,
	ACTION_PREV_LINK_REQ,
} action_type;

static lv_timer_t *g_timer;
static lv_timer_t *g_pos_timer;
static PlayCtrl *g_play_ctrl;
static HSVC::AvApi *g_av;
static HSVC::IptvMgrApi *g_iptv;
static unsigned int tmp_av_index = 0;
static action_type g_action_type = ACTION_IDLE;
static action_type g_save_action_type = ACTION_IDLE;
static int32_t g_session_id = INVALID_SESSION_ID;
static int32_t g_av_session_id = INVALID_SESSION_ID;
static pthread_mutex_t g_mutex = PTHREAD_MUTEX_INITIALIZER;
static bool g_iptv_video_setting_overlay = false;

static lv_group_t *g_group;

static lv_group_t *g_iptv_video_group;
static int32_t g_iptv_video_objs[] = {
	WIDGET_ID_IDD_IPTV_VIDEO,
};

static idv_struct_iptv_playinfoValue g_playinfo;

static void hide_vbar(bool hidden);
static void timer_hide_vbar(lv_timer_t *timer);
static void timer_get_pos(lv_timer_t *timer);

static void init_display_items(void)
{
	hide_vbar(false);
	if (!g_iptv_video_group)
		g_iptv_video_group = action_lv_group_create(g_iptv_video_objs, ACTION_ARRAY_SIZE(g_iptv_video_objs));

	g_group = action_input_set_group(g_iptv_video_group);
}

static bool is_live_video(void)
{
	return g_play_ctrl && g_play_ctrl->avinfo.av_type == 1;
}

static void reset_playinfo(void)
{
	g_playinfo.name("");
	g_playinfo.play_time(0);
	g_playinfo.total_time(1);
	g_playinfo.playing(false);
	memset(g_play_ctrl->tmp_buf, 0, sizeof(g_play_ctrl->tmp_buf));
	g_playinfo.play_time_str(action_string_get_time(g_play_ctrl->tmp_buf, sizeof(g_play_ctrl->tmp_buf), 0));
	g_playinfo.total_time_str(action_string_get_time(g_play_ctrl->tmp_buf, sizeof(g_play_ctrl->tmp_buf), 0));
	flow::setGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_IPTV_PLAYINFO, g_playinfo);
	g_play_ctrl->is_playing = false;
}

static void update_playinfo(void)
{
	g_playinfo.play_time(0);
	g_playinfo.total_time(1);
	g_playinfo.playing(false);
	g_playinfo.name(g_play_ctrl->avinfo.title);
	g_playinfo.play_time_str(action_string_get_time(g_play_ctrl->tmp_buf, sizeof(g_play_ctrl->tmp_buf), 0));
	if (is_live_video())
		g_playinfo.total_time_str("LIVE");
	else
		g_playinfo.total_time_str(action_string_get_time(g_play_ctrl->tmp_buf, sizeof(g_play_ctrl->tmp_buf), 0));
	flow::setGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_IPTV_PLAYINFO, g_playinfo);
}

static void update_position(void)
{
	if (!g_play_ctrl->is_playing)
		return;
	g_playinfo.play_time(g_play_ctrl->avinfo.play_time);
	g_playinfo.play_time_str(action_string_get_time(g_play_ctrl->tmp_buf, sizeof(g_play_ctrl->tmp_buf), g_play_ctrl->avinfo.play_time));
	if (is_live_video())
		g_playinfo.total_time_str("LIVE");
	flow::setGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_IPTV_PLAYINFO, g_playinfo);
}

static void start_pos_timer(void)
{
	if (!g_pos_timer) {
		g_pos_timer = lv_timer_create(timer_get_pos, 1000, NULL);
		lv_timer_reset(g_pos_timer);
	}
}

static void __action_playpause(void *flowState, lv_event_t *e)
{
	if (!g_play_ctrl->is_playing)
		return;
	bool playing = g_playinfo.playing();
	if (playing)
		g_av->Pause();
	else
		g_av->Resume();
	g_playinfo.playing(!playing);
	flow::setGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_IPTV_PLAYINFO, g_playinfo);
	printf("%s() send req : %d\r\n", __func__, g_playinfo.playing());
}

static void timer_get_pos(lv_timer_t *timer)
{
	g_play_ctrl->avinfo.play_time = g_av->GetPosition();
	action_input_user_event_no_wait(ACTION_USER_EVENT_UPDATE_POSITION);
}

static void get_duration(void)
{
	if (is_live_video()) {
		g_play_ctrl->avinfo.total_time = 1;
		g_playinfo.total_time(g_play_ctrl->avinfo.total_time);
		g_playinfo.total_time_str("LIVE");
		flow::setGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_IPTV_PLAYINFO, g_playinfo);
		return;
	}

	g_play_ctrl->avinfo.total_time = g_av->GetDuration();
	g_playinfo.total_time(g_play_ctrl->avinfo.total_time);
	g_playinfo.total_time_str(action_string_get_time(g_play_ctrl->tmp_buf, sizeof(g_play_ctrl->tmp_buf), g_play_ctrl->avinfo.total_time));
	flow::setGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_IPTV_PLAYINFO, g_playinfo);
}

static void set_g_action_type(action_type type)
{
	pthread_mutex_lock(&g_mutex);
	g_action_type = type;
	if (type != ACTION_IDLE)
		g_save_action_type = type;
	pthread_mutex_unlock(&g_mutex);
}

static int avpage_get(HsvcIptvMgrPageDirection direction)
{
	if (g_action_type != ACTION_IDLE) {
		printf("action is not idle\r\n");
		return -1;
	}
	if (g_play_ctrl->page_index == 1 && direction == HSVC_IPTVMGR_PAGE_PREV) {
		printf("the first av\r\n");
		const char *msg = get_var_ids(get_var_idv_language_id(), TEXTS_IDS_FIRST_VIDEO);
		set_var_idv_top_text_msg(msg);
		action_msg_popup(WIDGET_ID_IDC_TOP_MSG, true, 2000);
		return -1;
	} else if (g_play_ctrl->page_index == g_play_ctrl->pageinfo.total_page_num && direction == HSVC_IPTVMGR_PAGE_NEXT) {
		printf("the last av\r\n");
		const char *msg = get_var_ids(get_var_idv_language_id(), TEXTS_IDS_LAST_VIDEO);
		set_var_idv_top_text_msg(msg);
		action_msg_popup(WIDGET_ID_IDC_TOP_MSG, true, 2000);
		return -1;
	}

	g_iptv->GetPageAVItems(direction);
	set_var_idv_top_buffing_str("0%");
	printf("%s() direction : %d\r\n", __func__, direction);
	return 0;
}

static int urls_optional_select(void)
{
	char url_tmp[3072] = { 0 };
	strncpy(url_tmp, g_play_ctrl->linkinfo.url, sizeof(url_tmp) - 1);
	size_t url_len;
	char *url_end = strchr(url_tmp, '\0');
	char *url_start = strstr(url_tmp, URL_VIDEO_TOKEN);
	char *url2_start = strstr(url_tmp, URL_AUDIO_TOKEN);
	memset(g_play_ctrl->linkinfo.url, 0, sizeof(g_play_ctrl->linkinfo.url));
	if (url_start && url2_start) {
		// a://...v://...
		g_play_ctrl->linkinfo.is_double_urls = true;
		url_start += strlen(URL_VIDEO_TOKEN);
		url_len = url_end - url_start;
		strncpy(g_play_ctrl->linkinfo.url, url_start, url_len); // video url
		g_play_ctrl->linkinfo.url[url_len] = '\0';
		url2_start += strlen(URL_AUDIO_TOKEN);
		url_end = strstr(url2_start, URL_VIDEO_TOKEN);
		url_len = url_end - url2_start;
		strncpy(g_play_ctrl->linkinfo.url2, url2_start, url_len); // audio url
		g_play_ctrl->linkinfo.url2[url_len] = '\0';
		printf("v_url : %s\r\n", g_play_ctrl->linkinfo.url);
		printf("a_url : %s\r\n", g_play_ctrl->linkinfo.url2);
	} else if (strstr(url_tmp, URL_SINGLE_AVTOKEN)) {
		url_start = strstr(url_tmp, URL_SINGLE_AVTOKEN);
		url_start += strlen(URL_SINGLE_AVTOKEN);
		url_len = url_end - url_start;
		strncpy(g_play_ctrl->linkinfo.url, url_start, url_len);
		g_play_ctrl->linkinfo.is_double_urls = false;
		printf("url : %s\r\n", g_play_ctrl->linkinfo.url);
	} else if (strstr(url_tmp, URL_LIVE_AVTOKEN)) {
		url_start = strstr(url_tmp, URL_LIVE_AVTOKEN);
		url_start += strlen(URL_LIVE_AVTOKEN);
		url_len = url_end - url_start;
		strncpy(g_play_ctrl->linkinfo.url, url_start, url_len);
		g_play_ctrl->linkinfo.is_double_urls = false;
		printf("url : %s\r\n", g_play_ctrl->linkinfo.url);
	} else {
		printf("%s : not support url format\r\n", __func__);
		g_play_ctrl->linkinfo.is_double_urls = false;
		return -1;
	}
	return 0;
}

static void av_create_and_play(void)
{
	if (urls_optional_select() != 0)
		return;

	start_pos_timer();

	if (g_play_ctrl->linkinfo.is_double_urls)
		g_av->CreateAndPlay(g_play_ctrl->linkinfo.url, 0, nullptr, g_play_ctrl->linkinfo.url2);
	else
		g_av->CreateAndPlay(g_play_ctrl->linkinfo.url);
}

static int avlink_get(int index)
{
	if (index < 0) {
		printf("the first av\r\n");
		const char *msg = get_var_ids(get_var_idv_language_id(), TEXTS_IDS_FIRST_VIDEO);
		set_var_idv_top_text_msg(msg);
		action_msg_popup(WIDGET_ID_IDC_TOP_MSG, true, 2000);
		return -1;
	} else if (index >= g_play_ctrl->pageinfo.total_av_num) {
		printf("the last av\r\n");
		const char *msg = get_var_ids(get_var_idv_language_id(), TEXTS_IDS_LAST_VIDEO);
		set_var_idv_top_text_msg(msg);
		action_msg_popup(WIDGET_ID_IDC_TOP_MSG, true, 2000);
		return -1;
	}

	if (index >= g_play_ctrl->page_index * g_play_ctrl->pageinfo.per_page_av_num) {
		return avpage_get(HSVC_IPTVMGR_PAGE_NEXT);
	} else if (index < (g_play_ctrl->page_index - 1) * g_play_ctrl->pageinfo.per_page_av_num) {
		return avpage_get(HSVC_IPTVMGR_PAGE_PREV);
	}

	g_iptv->GetAVLink(index);
	set_var_idv_top_buffing_str("0%");
	printf("%s() index : %d\r\n", __func__, index);
	return 0;
}

static void av_notify_callback(Consumer *consumer, const Topic *topic, const Request *request)
{
	HsvcAvNotifyTopic *notify = (HsvcAvNotifyTopic *)request->data;
	(void)consumer;
	(void)topic;

	printf("%s() %d %d\n", __func__, __LINE__, notify->notifyType);
	if (g_av_session_id == INVALID_SESSION_ID)
		return;
	switch (notify->notifyType) {
	case HSVC_AV_NOTIFY_STATE_EOS:
		action_input_user_event(ACTION_USER_EVENT_STATE_EOS);
		break;
	case HSVC_AV_NOTIFY_STATE_PLAYING:
		action_input_user_event(ACTION_USER_EVENT_STATE_PLAYING);
		break;
	case HSVC_AV_NOTIFY_STATE_PAUSED:
		action_input_user_event(ACTION_USER_EVENT_STATE_PAUSED);
		break;
	case HSVC_AV_NOTIFY_STATE_READY:
		action_input_user_event(ACTION_USER_EVENT_STATE_READY);
		break;
	case HSVC_AV_NOTIFY_BUFFERING:
		printf("HSVC_AV_NOTIFY_BUFFERING %s\n", notify->extraInfo);
		strncpy(g_play_ctrl->buffing_str, notify->extraInfo, sizeof(g_play_ctrl->buffing_str) - 1);
		action_input_user_event(ACTION_USER_EVENT_BUFFERING);
		break;
	case HSVC_AV_NOTIFY_ERR_UNDEFINED:
	case HSVC_AV_NOTIFY_HTTP_FORBIDDEN:
	case HSVC_AV_NOTIFY_OPEN_FILE_FAILED:
	case HSVC_AV_NOTIFY_UNSUPPORT_FORMAT:
	case HSVC_AV_NOTIFY_AUDIO_DECODE_ERR:
	case HSVC_AV_NOTIFY_VIDEO_DECODE_ERR:
	case HSVC_AV_NOTIFY_UNSUPPORT_ALL_AUDIO:
	case HSVC_AV_NOTIFY_UNSUPPORT_ALL_VIDEO:
	case HSVC_AV_NOTIFY_UNSUPPORT_VIDEO_TYPE:
	case HSVC_AV_NOTIFY_UNSUPPORT_AUDIO_TYPE:
		action_input_user_event(ACTION_USER_EVENT_VIDEO_PLAY_ERROR);
		break;
	default:
		break;
	}
}

static void iptvmgr_notify_callback(Consumer *consumer, const Topic *topic, const Request *request)
{
	HsvcIptvMgrNotifyTopic *notify = (HsvcIptvMgrNotifyTopic *)request->data;
	(void)consumer;
	(void)topic;

	if (g_session_id == INVALID_SESSION_ID)
		return;
	switch (notify->notifyType) {
	case HSVC_IPTVMGR_NOTIFY_GET_AV_LINK_SUCCESS:
		g_play_ctrl->av_index = tmp_av_index;
		snprintf(g_play_ctrl->linkinfo.url, sizeof(g_play_ctrl->linkinfo.url), "%s", notify->avLink.url);
		snprintf(g_play_ctrl->avinfo.title, sizeof(g_play_ctrl->avinfo.title), "%s", notify->avLink.AVItems.title);
		g_play_ctrl->avinfo.av_type = notify->avLink.AVItems.avType;
		action_input_user_event(ACTION_USER_EVENT_LINK_GET_SUCCESS);
		break;
	case HSVC_IPTVMGR_NOTIFY_GET_AV_LINK_ABORT:
		printf("[Notify get av link abort. type : %d]\r\n", notify->notifyType);
		action_input_user_event(ACTION_USER_EVENT_LINK_GET_ABORT);
		break;
	case HSVC_IPTVMGR_NOTIFY_GET_AV_LINK_FAIL:
		printf("[Notify get av link fail. type : %d]\r\n", notify->notifyType);
		if (notify && notify->avLink.AVItems.avType == 2)
			action_input_user_event(ACTION_USER_EVENT_LINK_GET_UNSUPPORTED);
		else
			action_input_user_event(ACTION_USER_EVENT_LINK_GET_FAIL);
		break;
	case HSVC_IPTVMGR_NOTIFY_GET_PAGE_AV_ITEMS_SUCCESS:
		printf("[Notify get page av items success]\r\n");
		printf("totalNum : %d\r\n", notify->pageAVItems.totalNum);
		g_play_ctrl->pageinfo.total_av_num = notify->pageAVItems.totalNum;
		g_play_ctrl->pageinfo.total_page_num = notify->pageAVItems.totalNum / g_play_ctrl->pageinfo.per_page_av_num;
		if (notify->pageAVItems.num == 0) {
			action_input_user_event(ACTION_USER_EVENT_PAGE_GET_END);
			break;
		}
		g_play_ctrl->pageinfo.cur_page_av_num = notify->pageAVItems.num;
		g_play_ctrl->page_index = notify->pageAVItems.AVItems[0].index / g_play_ctrl->pageinfo.per_page_av_num + 1;
		action_input_user_event(ACTION_USER_EVENT_PAGE_GET_SUCCESS);
		break;
	case HSVC_IPTVMGR_NOTIFY_GET_PAGE_AV_ITEMS_ABORT:
		printf("[Notify get av items abort. type : %d]\r\n", notify->notifyType);
		action_input_user_event(ACTION_USER_EVENT_PAGE_GET_ABORT);
		break;
	case HSVC_IPTVMGR_NOTIFY_GET_PAGE_AV_ITEMS_FAIL:
		printf("[Notify get av items fail. type : %d]\r\n", notify->notifyType);
		action_input_user_event(ACTION_USER_EVENT_PAGE_GET_FAIL);
		break;
	default:
		break;
	}
}

static void subscribe_av_notify_topic(bool subscribe)
{
	Topic topic = TOPIC_HSVC_AV_NOTIFY;
	Consumer c1 = { .identity = INVALID_IDENTITY, .Notify = av_notify_callback };
	if (subscribe)
		SAMGR_SubscribeTopic(&topic, &c1);
	else
		SAMGR_UnsubscribeTopic(&topic, &c1);
}

static void subscribe_notify_topic(bool subscribe)
{
	Topic topic = TOPIC_HSVC_IPTVMGR_NOTIFY;
	Consumer c1 = { .identity = INVALID_IDENTITY, .Notify = iptvmgr_notify_callback };
	if (subscribe)
		SAMGR_SubscribeTopic(&topic, &c1);
	else
		SAMGR_UnsubscribeTopic(&topic, &c1);
}


static void on_close_av_session(int32_t sessionId, void *cookie)
{
	reset_playinfo();
	g_iptv->GetAbort();
	set_g_action_type(ACTION_IDLE);
	subscribe_notify_topic(false);
	subscribe_av_notify_topic(false);
	g_session_id = INVALID_SESSION_ID;
	g_av_session_id = INVALID_SESSION_ID;
	delete g_play_ctrl;
	g_play_ctrl = NULL;
	printf("[Close session of av]\r\n");
}

static void on_close_session(int32_t sessionId, void *cookie)
{
	g_session_id = INVALID_SESSION_ID;
	printf("[Close session of iptv video]\r\n");
}

static HsvcAvSetPlayerArgsReq __action_set_area_args(void)
{
	HsvcAvSetPlayerArgsReq av_init_args;
	av_init_args = HSVC_AV_SET_PLAYER_ARGS_REQ_DEFAULT_INITER;
	av_init_args.previewEnable = 1;
	HsvcZoomInfo zoomInfo;
	HSVC::DisMgrApi dis_mgr;
	dis_mgr.GetSystemZoom(zoomInfo);
	av_init_args.srcArea = zoomInfo.srcRect;
	av_init_args.dstArea = zoomInfo.dstRect;
	av_init_args.multiSrc = MULTI_DIS_IPTV;

	return av_init_args;
}

static void __action_on_screen_load_main(const ScreenArgs &args, void *flowState, lv_event_t * e)
{
	bool setting_overlay = g_iptv_video_setting_overlay;
	g_iptv_video_setting_overlay = false;

	if (!g_av)
		g_av = new HSVC::AvApi();
	if (!g_iptv)
		g_iptv = new HSVC::IptvMgrApi();

	HSVC::DisMgrApi dis_mgr;
	dis_mgr.ResetPlayerZoom();

	if (g_av_session_id == INVALID_SESSION_ID) {
		g_play_ctrl = new PlayCtrl;
		if (!g_play_ctrl)
			return;
		g_av_session_id = SAMGR_CreateSession("avplay");
		action_register_session(g_av_session_id);
		subscribe_av_notify_topic(true);
		Binder binder = { on_close_av_session, NULL };
		SAMGR_AddSessionBinder(g_av_session_id, &binder, NULL);
		HsvcAvSetPlayerArgsReq av_init_args = __action_set_area_args();
		g_av->OpenSession(g_av_session_id, av_init_args);
	}

	init_display_items();
	if (setting_overlay) {
		start_pos_timer();
		return;
	}

	reset_playinfo();

	if (args.Pop("iptv-session", g_session_id))
		action_reuse_session(g_session_id);
	args.Pop("page-avnum", g_play_ctrl->pageinfo.per_page_av_num);
	args.Pop("total-avnum", g_play_ctrl->pageinfo.total_av_num);
	args.Pop("page-index", g_play_ctrl->page_index);
	args.Pop("start-index", g_play_ctrl->av_index);

	if (g_session_id == INVALID_SESSION_ID) {
		g_session_id = SAMGR_CreateSession("iptv");
		action_register_session(g_session_id);
		Binder binder = { on_close_session, NULL };
		SAMGR_AddSessionBinder(g_session_id, &binder, NULL);
	}
	subscribe_notify_topic(true);
	g_iptv->OpenSession(g_session_id);

	avlink_get(g_play_ctrl->av_index);
	tmp_av_index = g_play_ctrl->av_index;
	set_g_action_type(ACTION_NEXT_LINK_REQ);
}

static void hide_vbar(bool hidden)
{
	if (hidden) {
		if (g_timer) {
			lv_timer_del(g_timer);
			g_timer = NULL;
		}
		flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_IPTV_VIDEO_BAR, true);
		flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_IPTV_VIDEO_TITLE, true);
	} else {
		if (g_timer == NULL) {
			g_timer = lv_timer_create(timer_hide_vbar, 5000, NULL);
			lv_timer_set_repeat_count(g_timer, 1);
			lv_timer_reset(g_timer);
		} else {
			lv_timer_reset(g_timer);
		}
		flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_IPTV_VIDEO_BAR, false);
		flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_IPTV_VIDEO_TITLE, false);
	}
}

static void timer_hide_vbar(lv_timer_t *timer)
{
	g_timer = NULL;
	hide_vbar(true);
}

static void update_seektime(int32_t playtime, int32_t offset)
{
	if (!g_play_ctrl->is_playing)
		return;
	if (is_live_video())
		return;
	int32_t t = playtime + offset;
	if (t < 0)
		t = 0;
	if (t > g_playinfo.total_time())
		t = g_playinfo.total_time();
	g_av->Seek(t);
	g_playinfo.play_time(t);
	printf("%s() t = %ld\r\n", __func__, t);
}

void action_iptv_video_on_screen_load(void *flowState, lv_event_t * e)
{
	action_exec_screen_load(__action_on_screen_load_main, flowState, e);
}

void action_iptv_video_on_screen_unload(void *flowState, lv_event_t * e)
{
	if (g_timer) {
		lv_timer_del(g_timer);
		g_timer = NULL;
	}
	if (g_pos_timer) {
		lv_timer_del(g_pos_timer);
		g_pos_timer = NULL;
	}
}

static int32_t __get_seektime_step(void)
{
	if (g_playinfo.total_time() < 4050)
		return 15;
	return (int32_t)(g_playinfo.total_time() / ((60 * 1000) / KEY_REPEAT_INTERVAL));
}

void action_iptv_video_on_key(void *flowState, lv_event_t * e)
{
	uint32_t key = action_key_event_get_key(e);

	switch (key) {
	case ACTION_USER_EVENT_STATE_EOS:
		g_play_ctrl->is_playing = false;
		if (g_action_type != ACTION_IDLE)
			break;
		if (avlink_get(g_play_ctrl->av_index + 1) == 0) {
			g_av->Stop();
			reset_playinfo();
			tmp_av_index = g_play_ctrl->av_index + 1;
			set_g_action_type(ACTION_NEXT_LINK_REQ);
		} else {
			set_var_idv_top_buffing_str("100%");
			action_create_public_timer(
				PUBLIC_TIMER_IPTV_VIDEO_EXIT,
				[](lv_timer_t *timer) {
					action_input_user_event(ACTION_USER_EVENT_IPTV_VIDEO_EXIT);
				},
				2000,
				nullptr
			);
		}
		break;
	case ACTION_USER_EVENT_STATE_PLAYING:
		g_playinfo.playing(true);
		flow::setGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_IPTV_PLAYINFO, g_playinfo);
		break;
	case ACTION_USER_EVENT_STATE_PAUSED:
		g_playinfo.playing(false);
		flow::setGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_IPTV_PLAYINFO, g_playinfo);
		break;
	case ACTION_USER_EVENT_UPDATE_POSITION:
		update_position();
		break;
	case ACTION_USER_EVENT_STATE_READY:
		get_duration();
		g_playinfo.playing(true);
		g_play_ctrl->is_playing = true;
		flow::setGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_IPTV_PLAYINFO, g_playinfo);
		set_var_idv_top_buffing_str("100%");
		break;
	case ACTION_USER_EVENT_PAGE_GET_SUCCESS:
		if (avlink_get(tmp_av_index) != 0)
			set_g_action_type(ACTION_IDLE);
		break;
	case ACTION_USER_EVENT_PAGE_GET_END: {
		set_g_action_type(ACTION_IDLE);
		set_var_idv_top_buffing_str("100%");
		const char *msg = get_var_ids(get_var_idv_language_id(), TEXTS_IDS_LAST_VIDEO);
		set_var_idv_top_text_msg(msg);
		action_msg_popup(WIDGET_ID_IDC_TOP_MSG, true, 2000);

		action_create_public_timer(
			PUBLIC_TIMER_IPTV_VIDEO_EXIT,
			[](lv_timer_t *timer) {
				action_input_user_event(ACTION_USER_EVENT_IPTV_VIDEO_EXIT);
			},
			2000,
			nullptr
		);
		break;
	}
	case ACTION_USER_EVENT_LINK_GET_ABORT:
		set_g_action_type(ACTION_IDLE);
		break;
	case ACTION_USER_EVENT_PAGE_GET_ABORT:
		set_g_action_type(ACTION_IDLE);
		break;
	case ACTION_USER_EVENT_PAGE_GET_FAIL: {
		g_play_ctrl->av_index = tmp_av_index;
		set_g_action_type(ACTION_IDLE);
		set_var_idv_top_buffing_str("100%");
		const char *msg = get_var_ids(get_var_idv_language_id(), TEXTS_IDS_VIDEO_INFO_ERROR_RETRY_AGAIN);
		set_var_idv_top_text_msg(msg);
		action_msg_popup(WIDGET_ID_IDC_TOP_MSG, true, 2000);
		break;
	}
	case ACTION_USER_EVENT_BUFFERING:
		set_var_idv_top_buffing_str(g_play_ctrl->buffing_str);
		break;
	case ACTION_USER_EVENT_LINK_GET_SUCCESS:
		av_create_and_play();
		update_playinfo();
		set_g_action_type(ACTION_IDLE);
		break;
	case ACTION_USER_EVENT_LINK_GET_FAIL:
		if (g_action_type == ACTION_PREV_LINK_REQ) {
			tmp_av_index--;
			set_g_action_type(ACTION_IDLE);
			set_var_idv_top_buffing_str("100%");
			if (avlink_get((int)tmp_av_index) == 0) {
				set_g_action_type(ACTION_PREV_LINK_REQ);
				const char *msg = get_var_ids(get_var_idv_language_id(), TEXTS_IDS_VIDEO_LINK_ERROR_PLAY_PREV);
				set_var_idv_top_text_msg(msg);
				action_msg_popup(WIDGET_ID_IDC_TOP_MSG, true, 2000);
			} else {
				const char *msg = get_var_ids(get_var_idv_language_id(), TEXTS_IDS_VIDEO_LINK_ERROR);
				set_var_idv_top_text_msg(msg);
				action_msg_popup(WIDGET_ID_IDC_TOP_MSG, true, 2000);
			}
		} else if (g_action_type == ACTION_NEXT_LINK_REQ) {
			tmp_av_index++;
			set_g_action_type(ACTION_IDLE);
			set_var_idv_top_buffing_str("100%");
			if (avlink_get(tmp_av_index) == 0) {
				set_g_action_type(ACTION_NEXT_LINK_REQ);
				const char *msg = get_var_ids(get_var_idv_language_id(), TEXTS_IDS_VIDEO_LINK_ERROR_PLAY_NEXT);
				set_var_idv_top_text_msg(msg);
				action_msg_popup(WIDGET_ID_IDC_TOP_MSG, true, 2000);
			} else {
				const char *msg = get_var_ids(get_var_idv_language_id(), TEXTS_IDS_VIDEO_LINK_ERROR);
				set_var_idv_top_text_msg(msg);
				action_msg_popup(WIDGET_ID_IDC_TOP_MSG, true, 2000);

				action_create_public_timer(
					PUBLIC_TIMER_IPTV_VIDEO_EXIT,
					[](lv_timer_t *timer) {
						action_input_user_event(ACTION_USER_EVENT_IPTV_VIDEO_EXIT);
					},
					2000,
					nullptr
				);
			}
		}
		break;
	case ACTION_USER_EVENT_LINK_GET_UNSUPPORTED:
		if (g_action_type == ACTION_PREV_LINK_REQ) {
			tmp_av_index--;
			set_g_action_type(ACTION_IDLE);
			set_var_idv_top_buffing_str("100%");
			if (avlink_get((int)tmp_av_index) == 0) {
				set_g_action_type(ACTION_PREV_LINK_REQ);
				const char *msg = get_var_ids(get_var_idv_language_id(), TEXTS_IDS_UPCOMING_VIDEO_NO_PLAY_PREV);
				set_var_idv_top_text_msg(msg);
				action_msg_popup(WIDGET_ID_IDC_TOP_MSG, true, 2000);
			} else {
				const char *msg = get_var_ids(get_var_idv_language_id(), TEXTS_IDS_UPCOMING_VIDEO_NO_PLAY);
				set_var_idv_top_text_msg(msg);
				action_msg_popup(WIDGET_ID_IDC_TOP_MSG, true, 2000);
			}
		} else if (g_action_type == ACTION_NEXT_LINK_REQ) {
			tmp_av_index++;
			set_g_action_type(ACTION_IDLE);
			set_var_idv_top_buffing_str("100%");
			if (avlink_get(tmp_av_index) == 0) {
				set_g_action_type(ACTION_NEXT_LINK_REQ);
				const char *msg = get_var_ids(get_var_idv_language_id(), TEXTS_IDS_UPCOMING_VIDEO_NO_PLAY_NEXT);
				set_var_idv_top_text_msg(msg);
				action_msg_popup(WIDGET_ID_IDC_TOP_MSG, true, 2000);
			} else {
				const char *msg = get_var_ids(get_var_idv_language_id(), TEXTS_IDS_UPCOMING_VIDEO_NO_PLAY);
				set_var_idv_top_text_msg(msg);
				action_msg_popup(WIDGET_ID_IDC_TOP_MSG, true, 2000);

				action_create_public_timer(
					PUBLIC_TIMER_IPTV_VIDEO_EXIT,
					[](lv_timer_t *timer) {
						action_input_user_event(ACTION_USER_EVENT_IPTV_VIDEO_EXIT);
					},
					2000,
					nullptr
				);
			}
		}
		break;
	case ACTION_USER_EVENT_VIDEO_PLAY_ERROR:
		printf("%s() %d\n", __func__, __LINE__);
		if (g_save_action_type == ACTION_PREV_LINK_REQ) {
			tmp_av_index--;
			set_g_action_type(ACTION_IDLE);
			set_var_idv_top_buffing_str("100%");
			if (avlink_get((int)tmp_av_index) == 0) {
				set_g_action_type(ACTION_PREV_LINK_REQ);
				const char *msg = get_var_ids(get_var_idv_language_id(), TEXTS_IDS_VIDEO_NO_PLAY_PREV);
				set_var_idv_top_text_msg(msg);
				action_msg_popup(WIDGET_ID_IDC_TOP_MSG, true, 2000);
			} else {
				const char *msg = get_var_ids(get_var_idv_language_id(), TEXTS_IDS_VIDEO_NO_PLAY);
				set_var_idv_top_text_msg(msg);
				action_msg_popup(WIDGET_ID_IDC_TOP_MSG, true, 2000);
			}
		} else if (g_save_action_type == ACTION_NEXT_LINK_REQ) {
			printf("%s() %d\n", __func__, __LINE__);
			tmp_av_index++;
			set_g_action_type(ACTION_IDLE);
			set_var_idv_top_buffing_str("100%");
			if (avlink_get(tmp_av_index) == 0) {
				set_g_action_type(ACTION_NEXT_LINK_REQ);
				const char *msg = get_var_ids(get_var_idv_language_id(), TEXTS_IDS_VIDEO_NO_PLAY_NEXT);
				set_var_idv_top_text_msg(msg);
				action_msg_popup(WIDGET_ID_IDC_TOP_MSG, true, 2000);
			} else {
				const char *msg = get_var_ids(get_var_idv_language_id(), TEXTS_IDS_VIDEO_NO_PLAY);
				set_var_idv_top_text_msg(msg);
				action_msg_popup(WIDGET_ID_IDC_TOP_MSG, true, 2000);

				action_create_public_timer(
					PUBLIC_TIMER_IPTV_VIDEO_EXIT,
					[](lv_timer_t *timer) {
						action_input_user_event(ACTION_USER_EVENT_IPTV_VIDEO_EXIT);
					},
					2000,
					nullptr
				);
			}
		}
		break;
	case ACTION_USER_EVENT_IPTV_VIDEO_EXIT:
		set_var_idv_top_buffing_str("100%");
		action_del_public_timer(PUBLIC_TIMER_IPTV_VIDEO_EXIT);
		action_set_screen_load_args(SCREEN_ID_IDD_IPTV, ScreenArgs("av-index", g_play_ctrl->av_index));
		action_push_screen(SCREEN_ID_IDD_IPTV, LV_SCR_LOAD_ANIM_NONE, 0, 0);
		break;
	case HVK_ESCAPE:
		if (!lv_obj_has_flag(action_get_obj(WIDGET_ID_IDC_IPTV_VIDEO_BAR), LV_OBJ_FLAG_HIDDEN)) {
			hide_vbar(true);
		} else {
			set_var_idv_top_buffing_str("100%");
			action_set_screen_load_args(SCREEN_ID_IDD_IPTV, ScreenArgs("av-index", g_play_ctrl->av_index));
			action_push_screen(SCREEN_ID_IDD_IPTV, LV_SCR_LOAD_ANIM_NONE, 0, 0);
		}
		break;
	case HVK_EPG:
		g_iptv_video_setting_overlay = true;
		action_transfer_session_all(SCREEN_ID_IDD_SETTING_VIDEO);
		action_set_screen_load_args(SCREEN_ID_IDD_SETTING_VIDEO, ScreenArgs("opacity", 100));
		return action_push_screen(SCREEN_ID_IDD_SETTING_VIDEO, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	case HVK_UP:
		if (g_action_type == ACTION_IDLE) {
			if (avlink_get((int)g_play_ctrl->av_index - 1) == 0) {
				action_del_public_timer(PUBLIC_TIMER_IPTV_VIDEO_EXIT);
				g_av->Stop();
				reset_playinfo();
				tmp_av_index = g_play_ctrl->av_index - 1;
				set_g_action_type(ACTION_PREV_LINK_REQ);
			}
			hide_vbar(false);
		}
		break;
	case HVK_DOWN:
		if (g_action_type == ACTION_IDLE) {
			if (avlink_get(g_play_ctrl->av_index + 1) == 0) {
				g_av->Stop();
				reset_playinfo();
				tmp_av_index = g_play_ctrl->av_index + 1;
				set_g_action_type(ACTION_NEXT_LINK_REQ);
			}
			hide_vbar(false);
		}
		break;
	case HVK_LEFT: {
		if (is_live_video())
			break;
		int32_t offset = __get_seektime_step();
		update_seektime(g_playinfo.play_time(), -offset);
		hide_vbar(false);
		break;
	}
	case HVK_RIGHT: {
		if (is_live_video())
			break;
		int32_t offset = __get_seektime_step();
		update_seektime(g_playinfo.play_time(), offset);
		hide_vbar(false);
		break;
	}
	case HVK_ENTER:
		__action_playpause(flowState, e);
		hide_vbar(false);
		break;
	default:
		hide_vbar(false);
		break;
	}
}

void action_iptv_video_on_click(void *flowState, lv_event_t * e)
{
	int id = FLOW_USER_DATA_ID(e->user_data);
	int group = FLOW_USER_DATA_EXTRA(e->user_data);
	if (id == WIDGET_ID_IDC_IPTV_VIDEO_BACK) {
		set_var_idv_top_buffing_str("100%");
		action_set_screen_load_args(SCREEN_ID_IDD_IPTV, ScreenArgs("av-index", g_play_ctrl->av_index));
		return action_push_screen(SCREEN_ID_IDD_IPTV, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	}
	if (lv_obj_has_flag(action_get_obj(WIDGET_ID_IDC_IPTV_VIDEO_BAR), LV_OBJ_FLAG_HIDDEN)) {
		hide_vbar(false);
		return;
	}
	if (!g_play_ctrl->is_playing)
		return;
	if (id == WIDGET_ID_IDC_IPTV_VIDEO_SLIDER) {
		if (is_live_video())
			return;
		update_seektime(g_playinfo.play_time(), 0);
	} else if (id == WIDGET_ID_IDC_IPTV_VIDEO_PLAYPAUSE) {
		__action_playpause(flowState, e);
	}
	hide_vbar(false);
}
#else
void action_iptv_video_on_click(void *flowState, lv_event_t * e) { }
void action_iptv_video_on_key(void *flowState, lv_event_t * e) { }
void action_iptv_video_on_screen_load(void *flowState, lv_event_t * e) { }
void action_iptv_video_on_screen_unload(void *flowState, lv_event_t * e) { }
#endif
