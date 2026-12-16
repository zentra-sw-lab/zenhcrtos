#include "screens.h"
#include "actions.h"
#ifdef CONFIG_ENABLE_SCREEN_ID_IDD_VIDEO

#include <stdio.h>
#include <stdlib.h>
#include <cstring>
#include <unistd.h>
#include <pthread.h>
#include <vector>
#include <string>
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
#include "actions_public_resource_id.h"

// clang-format off
#define ACTION_USER_EVENT_DISK_IS_REMOVED                   ACTION_USER_EVENT(SCREEN_ID_IDD_VIDEO, 0)
#define ACTION_USER_EVENT_STATE_EOS                         ACTION_USER_EVENT(SCREEN_ID_IDD_VIDEO, 1)
#define ACTION_USER_EVENT_STATE_PLAYING                     ACTION_USER_EVENT(SCREEN_ID_IDD_VIDEO, 2)
#define ACTION_USER_EVENT_STATE_PAUSED                      ACTION_USER_EVENT(SCREEN_ID_IDD_VIDEO, 3)
#define ACTION_USER_EVENT_FIRST_VIDEO_FRAME_SHOWED          ACTION_USER_EVENT(SCREEN_ID_IDD_VIDEO, 4)
#define ACTION_USER_EVENT_SUBTITLE_OFF                      ACTION_USER_EVENT(SCREEN_ID_IDD_VIDEO, 5)
#define ACTION_USER_EVENT_PLAYINFO_UPDATED                  ACTION_USER_EVENT(SCREEN_ID_IDD_VIDEO, 6)
#define ACTION_USER_EVENT_STATE_BOS                         ACTION_USER_EVENT(SCREEN_ID_IDD_VIDEO, 7)
#define ACTION_USER_EVENT_UNSUPPORT_VIDEO                   ACTION_USER_EVENT(SCREEN_ID_IDD_VIDEO, 8)
#define ACTION_USER_EVENT_UPDATE_IMG_SUBTT                  ACTION_USER_EVENT(SCREEN_ID_IDD_VIDEO, 9)
#define ACTION_USER_EVENT_UPDATE_TEXT_SUBTT                 ACTION_USER_EVENT(SCREEN_ID_IDD_VIDEO, 10)
#define ACTION_USER_EVENT_PLAYBACK_ERR                      ACTION_USER_EVENT(SCREEN_ID_IDD_VIDEO, 11)
#define ACTION_USER_EVENT_UNSUPPORT_CONTAINER               ACTION_USER_EVENT(SCREEN_ID_IDD_VIDEO, 12)
#define ACTION_USER_EVENT_VIDEO_DECODE_ERR                  ACTION_USER_EVENT(SCREEN_ID_IDD_VIDEO, 13)
#define ACTION_USER_EVENT_AUDIO_DECODE_ERR                  ACTION_USER_EVENT(SCREEN_ID_IDD_VIDEO, 14)
#define ACTION_USER_EVENT_UNSUPPORT_ALL_VIDEO               ACTION_USER_EVENT(SCREEN_ID_IDD_VIDEO, 15)
#define ACTION_USER_EVENT_UNSUPPORT_ALL_AUDIO               ACTION_USER_EVENT(SCREEN_ID_IDD_VIDEO, 16)
#define ACTION_USER_EVENT_UNSUPPORT_AUDIO                   ACTION_USER_EVENT(SCREEN_ID_IDD_VIDEO, 17)
#define ACTION_USER_EVENT_STATE_READY                       ACTION_USER_EVENT(SCREEN_ID_IDD_VIDEO, 18)
// clang-format on

#define MAX_SUBTT_NUM 10
#define KEY_REPEAT_INTERVAL 220
#define SEEK_REACH_HEAD 1
#define SEEK_REACH_TAIL 2
namespace {
	class PlaylistInfo {
	private:
		char *file_path_; /* path of current playing file */
		char *subtt_path_[MAX_SUBTT_NUM];
	public:
		int num_subtt;
		int select_id;	/* index of selected item in current list */
		int playing_id; /* index of playing item in current list */
		unsigned int total;		/* total file/dir count in current folder */
		unsigned int dir_count;	/* total sub-folder count in current folder */
		HSVC::AvApi::GetAvInfoResult avinfo;
		int play_time;

		PlaylistInfo()
			: file_path_(nullptr)
			, num_subtt(0)
			, select_id(0)
			, playing_id(0)
			, total(0)
			, dir_count(0)
			, play_time(0)
		{
			for (auto i = 0; i < MAX_SUBTT_NUM; i++)
				subtt_path_[i] = nullptr;
			avinfo.clear();
		}

		~PlaylistInfo()
		{
			if (file_path_) {
				::free(file_path_);
				file_path_ = nullptr;
			}
			for (auto i = 0; i < MAX_SUBTT_NUM; i++) {
				if (subtt_path_[i]) {
					::free(subtt_path_[i]);
					subtt_path_[i] = nullptr;
				}
			}
			avinfo.clear();
		}
		inline const char *file_path() const {
			return file_path_;
		}

		inline void file_path(const char *f) {
			if (file_path_)
				::free(file_path_);
			file_path_ = strdup(f);
		}

		inline const char *subtt_path(size_t i) const {
			return subtt_path_[i];
		}

		inline const char *const *subtt_path() const {
			return subtt_path_;
		}

		inline void subtt_path(size_t i,const char* f) {
			if (subtt_path_[i])
				::free(subtt_path_[i]);
			subtt_path_[i] = strdup(f);
		}
	};

	class PlayCtrl {
	private:
		char *file_path_;
		char *dir_path_;
	public:
		PlaylistInfo playlist;
		unsigned int type_filter;
		bool is_play_from_file;
		bool is_play_from_dir;
		bool is_play_from_filelist_session;
		bool recursive;
		bool is_info_visible;
		bool is_list_visible;
		char tmp_buf[128];
		char full_path[HSVC_FMGR_MAX_PATH_LEN];
		std::vector<HsvcFmgrItem> fmgr_items;

		PlayCtrl()
			: file_path_(nullptr)
			, dir_path_(nullptr)
			, type_filter(0)
			, is_play_from_file(false)
			, is_play_from_dir(false)
			, is_play_from_filelist_session(false)
			, recursive(false)
			, is_info_visible(false)
			, is_list_visible(false)
		{
			::memset(tmp_buf, 0, sizeof(tmp_buf));
		}
		~PlayCtrl()
		{
			if (dir_path_) {
				::free(dir_path_);
				dir_path_ = nullptr;
			}
			if (file_path_) {
				::free(file_path_);
				file_path_ = nullptr;
			}
			fmgr_items.clear();
		}

		inline const char *file_path() const {
			return file_path_;
		}

		inline void file_path(const char* f) {
			if (file_path_)
				::free(file_path_);
			file_path_=strdup(f);
		}

		inline const char *dir_path() const {
			return dir_path_;
		}

		inline void dir_path(const char* f) {
			if (dir_path_)
				::free(dir_path_);
			dir_path_=strdup(f);
		}
	};
}

static int32_t g_session_id = INVALID_SESSION_ID;
static int32_t g_av_session_id = INVALID_SESSION_ID;
static int32_t g_play_session_id = INVALID_SESSION_ID;
static HSVC::FmgrApi *g_fmgr = nullptr;
static HSVC::AvApi *g_av = nullptr;
static HSVC::DisMgrApi *g_dis_mgr = nullptr;
static HSVC::DisplayPropertyApi *g_dis_prop = nullptr;
static lv_timer_t *g_timer;
static lv_timer_t *g_pos_timer;
static lv_timer_t *g_msg_timer;
static lv_group_t *g_group;
static PlayCtrl *g_play_ctrl;
static lv_img_dsc_t *g_img_subtt = nullptr;
static lv_img_dsc_t *g_img_subtt_last = nullptr;
static lv_timer_t *g_img_subtt_timer = nullptr;
static lv_timer_t *g_text_subtt_timer = nullptr;
static std::string g_text_subtt;
static lv_group_t *g_video_group;
static bool g_skip_one_click;
static bool g_seek_is_banned = false;
static float g_zoom_factors[] = {0.5f, 0.66f, 0.83f, 1.0f, 1.2f, 1.6f, 1.8f};
static uint8_t g_zoom_factors_idx = 3;
static int32_t g_video_objs[] = {
	WIDGET_ID_IDD_VIDEO,
};

typedef enum VideoDecodeErrState {
	VIDEO_DECODE_ERR_NONE = 0,
	VIDEO_DECODE_ERR_BEFORE_PLAYBACK,
	VIDEO_DECODE_ERR_AFTER_PLAYBACK,
} VideoDecodeErrState;

static bool g_playback_direction_is_backward = false;
static bool g_playpause_disable = false;
static bool g_pause_manually = false;
static bool g_is_error_showing = false;
static lv_timer_t* g_error_flag_timer = NULL;
static VideoDecodeErrState g_video_decode_err_state = VIDEO_DECODE_ERR_NONE;
static bool g_video_playback_effective = false;

/* The idv_struct variable must be accessed/used only in LVGL main loop thread */
static idv_struct_playinfoValue g_playinfo;

static lv_group_t *g_vbar_group;
static int32_t g_vbar_objs[] = {
	WIDGET_ID_IDC_VIDEO_BAR_PLAYPAUSE,
	WIDGET_ID_IDC_VIDEO_BAR_FASTBACKWARD,
	WIDGET_ID_IDC_VIDEO_BAR_FASTFORWARD,
	WIDGET_ID_IDC_VIDEO_BAR_PREV,
	WIDGET_ID_IDC_VIDEO_BAR_NEXT,
	WIDGET_ID_IDC_VIDEO_BAR_STOP,
	WIDGET_ID_IDC_VIDEO_BAR_REPEAT,
	WIDGET_ID_IDC_VIDEO_BAR_INFO,
	WIDGET_ID_IDC_VIDEO_BAR_LIST,
	WIDGET_ID_IDC_VIDEO_BAR_ZOOMOUT,
	WIDGET_ID_IDC_VIDEO_BAR_ZOOMIN,
	WIDGET_ID_IDC_VIDEO_BAR_SLOWFORWARD,
	WIDGET_ID_IDC_VIDEO_BAR_ASPECT
};

static lv_group_t *g_info_group;
static int32_t g_info_objs[] = {
	WIDGET_ID_IDC_VIDEO_INFO_NAME,
	WIDGET_ID_IDC_VIDEO_INFO_RESOLUTION,
	WIDGET_ID_IDC_VIDEO_INFO_AUDIO,
	WIDGET_ID_IDC_VIDEO_INFO_SUBTT,
	WIDGET_ID_IDC_VIDEO_INFO_SIZE,
	WIDGET_ID_IDC_VIDEO_INFO_EXIT,
};

static lv_group_t *g_list_group;

static lv_group_t *g_pbar_group;
static int32_t g_pbar_objs[] = {
	WIDGET_ID_IDC_VIDEO_PBAR_SLIDER,
};

static void timer_hide_vbar(lv_timer_t *timer);
static void timer_hide_msg(lv_timer_t *timer);
static void __action_play_next(void *flowState, lv_event_t *e, bool ignore_cyclical_mode);
static void __action_play_prev(void *flowState, lv_event_t *e, bool ignore_cyclical_mode);
static void update_pbar_seektime(void);
static void reset_playinfo(void);
static void change_screen_to_idd_filelist(void *flowState, lv_event_t *e);
static void __action_playpause(void *flowState, lv_event_t *e);
static void __action_set_play_rate(float (*transform)(float));

static bool has_audio_track_for_video(void)
{
	if (g_av == nullptr)
		return false;

	HSVC::AvApi::GetAvInfoResult &avinfo = g_play_ctrl->playlist.avinfo;
	if (!avinfo.avInfo.size() && g_av->GetAvInfo(avinfo))
		return false;

	return avinfo.numOfAudio > 0;
}

static void zoom_param_reset(void)
{
	g_zoom_factors_idx = 3;
}

static char *string_get_track_info(int current, int total, char *type)
{
	if (strcmp(type, "") == 0)
		snprintf(g_play_ctrl->tmp_buf, sizeof(g_play_ctrl->tmp_buf), "%d/%d", current + 1, total);
	else
		snprintf(g_play_ctrl->tmp_buf, sizeof(g_play_ctrl->tmp_buf), "%d/%d[%s]", current + 1, total, type);
	return g_play_ctrl->tmp_buf;
}

char *string_get_vinfo(char *buf, int buf_len, int width, int height, char *type)
{
	snprintf(buf, buf_len, "%dx%d [%s]", width, height, type);
	return buf;
}

static void update_seektime_pos(void)
{
	int pos;
	if (g_playinfo.total_time() == 0)
		pos = 0;
	else
		pos = g_playinfo.seek_time() * 1057 / g_playinfo.total_time();
	lv_obj_set_x(action_get_obj(WIDGET_ID_IDC_VIDEO_PBAR_SEEKTIME), pos);
}

static char *ordered_name(char *name, int idx)
{
	sprintf(g_play_ctrl->tmp_buf, "[%d] %s", idx, name);
	return g_play_ctrl->tmp_buf;
}

static lv_group_t *active_pbar_input_group(bool active)
{
	if (active) {
		update_pbar_seektime();
		flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_VIDEO_PBAR_SEEKTIME, false);
		if (!g_pbar_group)
			g_pbar_group = action_lv_group_create(g_pbar_objs, ACTION_ARRAY_SIZE(g_pbar_objs));
		return action_input_set_group(g_pbar_group);
	} else {
		flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_VIDEO_PBAR_SEEKTIME, true);
		action_lv_group_delete(&g_pbar_group);
		return NULL;
	}
}

static void hide_vbar(bool hidden)
{
	if (hidden) {
		if (g_timer) {
			lv_timer_del(g_timer);
			g_timer = NULL;
		}
		flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_VIDEO_CONTROL_AREA, true);
		flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_TOP_SETTING, true);
	} else {
		if (g_timer == NULL) {
			g_timer = lv_timer_create(timer_hide_vbar, 5000, NULL);
			lv_timer_set_repeat_count(g_timer, 1);
			lv_timer_reset(g_timer);
		} else {
			lv_timer_reset(g_timer);
		}
		flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_VIDEO_CONTROL_AREA, false);
		flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_TOP_SETTING, false);
	}
}

static void hide_msg(bool hidden)
{
	if (hidden) {
		if (g_msg_timer) {
			lv_timer_del(g_msg_timer);
			g_msg_timer = NULL;
		}
		flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_VIDEO_MSG, true);
	} else {
		if (g_msg_timer == NULL) {
			g_msg_timer = lv_timer_create(timer_hide_msg, 2000, NULL);
			lv_timer_set_repeat_count(g_msg_timer, 1);
			lv_timer_reset(g_msg_timer);
		} else {
			lv_timer_reset(g_msg_timer);
		}
		flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_VIDEO_MSG, false);
	}
}

static void hide_info(bool hidden)
{
	if (hidden) {
		g_play_ctrl->is_info_visible = false;
		flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_VIDEO_INFO, true);
	} else {
		g_play_ctrl->is_info_visible = true;
		flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_VIDEO_INFO, false);
	}
}

static void hide_list(bool hidden)
{
	if (hidden) {
		g_play_ctrl->is_list_visible = false;
		flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_VIDEO_PLAYLIST, true);
		flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_VIDEO_LIST_CLOSE, true);
	} else {
		g_play_ctrl->is_list_visible = true;
		flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_VIDEO_PLAYLIST, false);
		flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_VIDEO_LIST_CLOSE, false);
	}
}

static void timer_hide_vbar(lv_timer_t *timer)
{
	g_timer = NULL;
	hide_info(true);
	hide_list(true);
	hide_vbar(true);
	active_pbar_input_group(false);
	g_group = action_input_set_group(g_video_group);
}

static void timer_hide_msg(lv_timer_t *timer)
{
	g_msg_timer = NULL;
	hide_msg(true);
}

static void timer_get_pos(lv_timer_t *timer)
{
	int duration;
	bool update_duration = false;
	g_play_ctrl->playlist.play_time = g_av->GetPosition();
	if (g_group != g_pbar_group)
		g_playinfo.play_time(g_play_ctrl->playlist.play_time);
	if (g_playpause_disable && g_playinfo.playing() && g_play_ctrl->playlist.play_time > 0)
		g_playpause_disable = false;
	g_playinfo.play_time_str(action_string_get_time(g_play_ctrl->tmp_buf, sizeof(g_play_ctrl->tmp_buf), g_play_ctrl->playlist.play_time));

	duration = g_av->GetDuration();
	if (g_play_ctrl->playlist.avinfo.duration != duration) {
		if (g_play_ctrl->playlist.avinfo.duration == 0) {
			//update in first time
			update_duration = true;
		} else {
			int duration_diff = g_play_ctrl->playlist.avinfo.duration - duration;
			if (duration_diff < 0) {
				duration_diff = -duration_diff;
			}
			//printf("%d, %d, %lu\n", duration_diff, duration, g_play_ctrl->playlist.avinfo.duration);
			if (duration_diff > 5 && duration_diff > (duration >> 6)) {
				//>5000ms || > 1.5625%
				update_duration = true;
			}
		}
		if (update_duration) {
			g_play_ctrl->playlist.avinfo.duration = duration;
			if (g_play_ctrl->playlist.avinfo.duration > 0) {
				if (g_group != g_pbar_group)
					g_playinfo.total_time(g_play_ctrl->playlist.avinfo.duration);
				g_playinfo.total_time_str(action_string_get_time(g_play_ctrl->tmp_buf,
					sizeof(g_play_ctrl->tmp_buf), g_play_ctrl->playlist.avinfo.duration));
			}
		}
	}

	flow::setGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_PLAYINFO, g_playinfo);
}

static void update_subtitle(HsvcAvNotifyTopic *notify)
{
	if (notify == NULL || notify->subtt.size <= 0)
		return ;
	int type = notify->subtt.type;
	if (type == HSVC_SUBTITLE_BITMAP) {
		if (g_img_subtt_last != g_img_subtt)
			return ;
		HsvcAvSubtitle &subtt = notify->subtt;
		g_img_subtt = (lv_img_dsc_t *)::malloc(sizeof(lv_img_dsc_t) + subtt.size);
		if (!g_img_subtt) {
			printf("update subtitle failed\n");
			return ;
		}
#if LVGL_VERSION_MAJOR >= 9
		g_img_subtt->header.cf = LV_COLOR_FORMAT_RGB888;
#else
		g_img_subtt->header.cf = LV_IMG_CF_TRUE_COLOR;
		g_img_subtt->header.always_zero = 0;
#endif
		g_img_subtt->header.h = subtt.height;
		g_img_subtt->header.w = subtt.width;
		g_img_subtt->data_size = subtt.width * subtt.height * LV_IMG_PX_SIZE_ALPHA_BYTE;
		g_img_subtt->data = (const uint8_t *)g_img_subtt + sizeof(lv_img_dsc_t);
		memcpy((void *)(g_img_subtt->data), subtt.data, subtt.size);
		action_input_user_event(ACTION_USER_EVENT_UPDATE_IMG_SUBTT);
	} else if (type == HSVC_SUBTITLE_TEXT || type == HSVC_SUBTITLE_ASS) {
		if ((char*)notify->subtt.data != NULL) {
			g_text_subtt.assign((char*)notify->subtt.data, notify->subtt.size);
			action_input_user_event(ACTION_USER_EVENT_UPDATE_TEXT_SUBTT);
		}
	}
}

static void clear_subtitle(void)
{
	lv_img_set_src(action_get_obj(WIDGET_ID_IDC_VIDEO_IMG_SUBTT), nullptr);
	if (g_img_subtt_last) {
		::free((void *)g_img_subtt_last);
		if (g_img_subtt && g_img_subtt_last != g_img_subtt)
			::free((void *)g_img_subtt);
		g_img_subtt = nullptr;
		g_img_subtt_last = nullptr;
	}
	std::string().swap(g_text_subtt);
	if (g_img_subtt_timer)
		lv_timer_del(g_img_subtt_timer);
	g_img_subtt_timer = nullptr;
	if (g_text_subtt_timer)
		lv_timer_del(g_text_subtt_timer);
	g_text_subtt_timer = nullptr;
	flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_VIDEO_IMG_SUBTT, true);
	flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_VIDEO_TEXT_SUBTT, true);
}

static void __action_on_update_img_subtt(void)
{
	if (g_img_subtt_timer) {
		lv_timer_del(g_img_subtt_timer);
		g_img_subtt_timer = nullptr;
	}
	if (g_img_subtt_last != g_img_subtt) {
		lv_img_set_src(action_get_obj(WIDGET_ID_IDC_VIDEO_IMG_SUBTT), (const void *)g_img_subtt);
		if (g_img_subtt_last)
			::free((void *)g_img_subtt_last);
		g_img_subtt_last = g_img_subtt;
	}
	flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_VIDEO_IMG_SUBTT, false);
}

static void __action_on_update_text_subtt(void)
{
	if (g_text_subtt_timer) {
		lv_timer_del(g_text_subtt_timer);
		g_text_subtt_timer = nullptr;
	}
	set_var_idv_text_subtt(g_text_subtt.c_str());
	flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_VIDEO_TEXT_SUBTT, false);
}

static void __action_on_subtt_off(void)
{
	// Close subtitles after 1 second delay
	if (g_img_subtt_timer) {
		lv_timer_reset(g_img_subtt_timer);
	} else {
		g_img_subtt_timer = lv_timer_create(
			[](lv_timer_t *timer) {
				flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_VIDEO_IMG_SUBTT, true);
				lv_timer_del(g_img_subtt_timer);
				g_img_subtt_timer = nullptr;
			},
			2000,
			NULL
		);
	}
	if (g_text_subtt_timer) {
		lv_timer_reset(g_text_subtt_timer);
	} else {
		g_text_subtt_timer = lv_timer_create(
			[](lv_timer_t *timer) {
				flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_VIDEO_TEXT_SUBTT, true);
				lv_timer_del(g_text_subtt_timer);
				g_text_subtt_timer = nullptr;
			},
			2000,
			NULL
		);
	}
}

static void fmgr_notify_callback(Consumer *consumer, const Topic *topic, const Request *request)
{
	HsvcFmgrNotifyTopic *notify = (HsvcFmgrNotifyTopic *)request->data;
	(void)consumer;
	(void)topic;

	if (g_play_session_id == INVALID_SESSION_ID)
		return;
	switch (notify->notifyType) {
	case HSVC_FMGR_NOTIFY_USB_UNMOUNT:
	case HSVC_FMGR_NOTIFY_SD_UNMOUNT:
		if (action_is_path_on_drive(g_play_ctrl->playlist.file_path(), "/media", notify->mountPoint)) {
			action_input_user_event_force(ACTION_USER_EVENT_DISK_IS_REMOVED);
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

static void av_notify_callback(Consumer *consumer, const Topic *topic, const Request *request)
{
	HsvcAvNotifyTopic *notify = (HsvcAvNotifyTopic *)request->data;
	if (notify == NULL) {
		printf("%s:%d, notify is NULL\n", __func__, __LINE__);
		return;
	}
	(void)consumer;
	(void)topic;
	if (g_play_session_id == INVALID_SESSION_ID)
		return;
	if (notify->sessionId != g_av_session_id)
		return;
	switch (notify->notifyType) {
	case HSVC_AV_NOTIFY_STATE_TRICK_EOS:
	case HSVC_AV_NOTIFY_STATE_EOS: {
		action_input_user_event(ACTION_USER_EVENT_STATE_EOS);
		break;
	}
	case HSVC_AV_NOTIFY_STATE_TRICK_BOS: {
		action_input_user_event(ACTION_USER_EVENT_STATE_BOS);
		break;
	}
	case HSVC_AV_NOTIFY_STATE_PLAYING: {
		action_input_user_event(ACTION_USER_EVENT_STATE_PLAYING);
		break;
	}
	case HSVC_AV_NOTIFY_STATE_PAUSED: {
		action_input_user_event(ACTION_USER_EVENT_STATE_PAUSED);
		break;
	}
	case HSVC_AV_NOTIFY_FIRST_VIDEO_FRAME_SHOWED: {
		g_playback_direction_is_backward = false;
		action_input_user_event(ACTION_USER_EVENT_FIRST_VIDEO_FRAME_SHOWED);
		g_seek_is_banned = false;
		break;
	}
	case HSVC_AV_NOTIFY_REPLAY_FIRST_VIDEO_FRAME_SHOWED: {
		g_seek_is_banned = false;
		break;
	}
	case HSVC_AV_NOTIFY_STATE_READY: {
		action_input_user_event(ACTION_USER_EVENT_STATE_READY);
		g_seek_is_banned = false;
		break;
	}
	case HSVC_AV_NOTIFY_SUBTITLE_OFF: {
		printf("[Subtitle off]\r\n");
		action_input_user_event(ACTION_USER_EVENT_SUBTITLE_OFF);
		break;
	}
	case HSVC_AV_NOTIFY_SUBTITLE_ON: {
		printf("[Subtitle on]\r\n");
		update_subtitle((HsvcAvNotifyTopic *)request->data);
		break;
	}
	case HSVC_AV_NOTIFY_OPEN_FILE_FAILED:
	case HSVC_AV_NOTIFY_HTTP_FORBIDDEN:
	case HSVC_AV_NOTIFY_ERR_UNDEFINED:
		action_input_user_event(ACTION_USER_EVENT_PLAYBACK_ERR);
		break;
	case HSVC_AV_NOTIFY_UNSUPPORT_FORMAT:
		action_input_user_event(ACTION_USER_EVENT_UNSUPPORT_CONTAINER);
		break;
	case HSVC_AV_NOTIFY_VIDEO_DECODE_ERR:
		action_input_user_event(ACTION_USER_EVENT_VIDEO_DECODE_ERR);
		break;
	case HSVC_AV_NOTIFY_AUDIO_DECODE_ERR:
		action_input_user_event(ACTION_USER_EVENT_AUDIO_DECODE_ERR);
		break;
	case HSVC_AV_NOTIFY_UNSUPPORT_ALL_VIDEO:
		action_input_user_event(ACTION_USER_EVENT_UNSUPPORT_ALL_VIDEO);
		break;
	case HSVC_AV_NOTIFY_UNSUPPORT_ALL_AUDIO:
		action_input_user_event(ACTION_USER_EVENT_UNSUPPORT_ALL_AUDIO);
		break;
	case HSVC_AV_NOTIFY_UNSUPPORT_VIDEO_TYPE:
		action_input_user_event(ACTION_USER_EVENT_UNSUPPORT_VIDEO);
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

static void on_close_session(int32_t sessionId, void *cookie)
{
	g_session_id = INVALID_SESSION_ID;
	printf("[Close session of filelist]\r\n");
}

static void on_close_av_session(int32_t sessionId, void *cookie)
{
	g_av_session_id = INVALID_SESSION_ID;
	subscribe_av_notify_topic(false);
	reset_playinfo();
	clear_subtitle();
	printf("[Close session of av]\r\n");
}

static void on_close_play_session(int32_t sessionId, void *cookie)
{
	g_play_session_id = INVALID_SESSION_ID;
	/* Just mark invalid if the filelist session is reused from other screen */
	if (g_play_ctrl->is_play_from_filelist_session)
		g_session_id = INVALID_SESSION_ID;
	lv_obj_clean(action_get_obj(WIDGET_ID_IDC_VIDEO_PLAYLIST));
	action_lv_group_delete(&g_vbar_group);
	action_lv_group_delete(&g_info_group);
	action_lv_group_delete(&g_list_group);
	action_lv_group_delete(&g_pbar_group);
	subscribe_notify_topic(false);
	delete g_play_ctrl;
	g_play_ctrl = NULL;

	/* resume autosleep timer when no longer play */
	action_operate_public_timer(PUBLIC_TIMER_AUTO_SLEEP, lv_timer_resume);
	printf("[Close session of playctrl]\r\n");
}

static void reset_playinfo(void)
{
	g_playinfo.playing(false);
	/*
	 * 0: play the file only once, SINGLE_REPEAT_NONE
	 * 1: repeat playing one file, SINGLE_REPEAT
	 * 2: play the list, LIST_REPEAT_NONE
	 * 3: re-cycling play the list, LIST_REPEAT
	*/
	g_playinfo.name("");
	g_playinfo.audio_info("");
	g_playinfo.subtt_info("");
	g_playinfo.resolution("");
	g_playinfo.file_size("");
	g_playinfo.total_time(1);
	g_playinfo.play_time(0);
	g_playinfo.seek_time(0);
	g_playinfo.total_time_str(action_string_get_time(g_play_ctrl->tmp_buf, sizeof(g_play_ctrl->tmp_buf), 0));
	g_playinfo.play_time_str(action_string_get_time(g_play_ctrl->tmp_buf, sizeof(g_play_ctrl->tmp_buf), 0));
	g_playinfo.seek_time_str(action_string_get_time(g_play_ctrl->tmp_buf, sizeof(g_play_ctrl->tmp_buf), 0));
	g_playinfo.play_rate(1);
	g_playinfo.zoom_factor(1.0f);
	g_zoom_factors_idx = 3;
	g_pause_manually = false;
	flow::setGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_PLAYINFO, g_playinfo);
}

static void init_display_items(void)
{
	static int g_initialized = [&]() {
		g_playinfo.aspect_mode(g_dis_prop->GetDisplayAvAspect());
		action_input_user_event(ACTION_USER_EVENT_PLAYINFO_UPDATED);
		return 0;
	} ();
	hide_vbar(false);
	action_msg_popup(WIDGET_ID_IDC_VIDEO_MSG, false, 0);
	hide_info(true);
	hide_list(true);
	if (!g_vbar_group)
		g_vbar_group = action_lv_group_create(g_vbar_objs, ACTION_ARRAY_SIZE(g_vbar_objs));
	if (!g_info_group)
		g_info_group = action_lv_group_create(g_info_objs, ACTION_ARRAY_SIZE(g_info_objs));
	if (!g_video_group)
		g_video_group = action_lv_group_create(g_video_objs, ACTION_ARRAY_SIZE(g_video_objs));
	if (!g_list_group)
		g_list_group = action_lv_group_create(NULL, 0);
	g_group = action_input_set_group(g_vbar_group);

	if (!g_playinfo.playing() && !g_pause_manually)
		reset_playinfo();
	update_seektime_pos();
	flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_VIDEO_PBAR_SEEKTIME, true);
}

static void __action_set_av_aspect(void)
{
	int aspect_mode = (g_playinfo.aspect_mode() + 1) % 3;
	g_dis_prop->SetDisplayAvAspect(aspect_mode);
	g_dis_prop->SaveAll();
	g_playinfo.aspect_mode(aspect_mode);
	flow::setGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_PLAYINFO, g_playinfo);
}

static HsvcAvSetPlayerArgsReq __action_set_area_args(void)
{
	HsvcAvSetPlayerArgsReq av_init_args;
	av_init_args = HSVC_AV_SET_PLAYER_ARGS_REQ_DEFAULT_INITER;
	av_init_args.previewEnable = 1;
	HsvcZoomInfo zoomInfo;
	g_dis_mgr->GetSystemZoom(zoomInfo);
	av_init_args.srcArea = zoomInfo.srcRect;
	av_init_args.dstArea = zoomInfo.dstRect;
	av_init_args.multiSrc = MULTI_DIS_MP1; //MULTI_DIS_MP2
	return av_init_args;
}

static void get_full_path_and_start_play(void)
{
	g_dis_mgr->ResetPlayerZoom();
	auto itemId = g_play_ctrl->playlist.playing_id;
	unsigned int numSubtt = 0;
	if (g_fmgr->GetItemFullPath(itemId, numSubtt, g_play_ctrl->full_path))
		return;
	g_play_ctrl->playlist.file_path(g_play_ctrl->full_path);
	g_play_ctrl->playlist.num_subtt = numSubtt;
	for (auto i = 0; i < numSubtt; i++) {
		g_fmgr->GetSubttItemFullPath(itemId, i, g_play_ctrl->full_path);
		g_play_ctrl->playlist.subtt_path(i, g_play_ctrl->full_path);
	}

	g_play_ctrl->playlist.avinfo.clear();
	g_play_ctrl->playlist.play_time = 0;
	reset_playinfo();

	flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_VIDEO_IMG_SUBTT, true);
	flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_VIDEO_TEXT_SUBTT, true);

	if (!g_pos_timer) {
		g_pos_timer = lv_timer_create(timer_get_pos, 1000, NULL);
		lv_timer_reset(g_pos_timer);
	}

	g_video_decode_err_state = VIDEO_DECODE_ERR_NONE;
	g_video_playback_effective = false;

	printf("play from %s\r\n", g_play_ctrl->playlist.file_path());
	// Disable play/pause first; recover after first frame or playback progress.
	g_playpause_disable = true;
	HsvcAvSetPlayerArgsReq req = __action_set_area_args();
	g_av->SetPlayerArgs(req);
	g_av->CreateAndPlay(g_play_ctrl->playlist.file_path(), numSubtt, g_play_ctrl->playlist.subtt_path(), nullptr, HSVC_AV_TYPE_VIDEO);
}

static void set_playlist_item_content(lv_obj_t *obj_item, const HsvcFmgrItem &fmgr_item)
{
	uint32_t i = (uint32_t)lv_obj_get_user_data(obj_item);
	lv_obj_t *label = lv_obj_get_child(obj_item, 0);
	if (label)
		lv_label_set_text(label, fmgr_item.name);
}

static void update_playlist(bool force_update = false)
{
	if (g_play_ctrl->is_list_visible || force_update) {
		std::vector<HsvcFmgrItem> &fmgr_items = g_play_ctrl->fmgr_items;
		auto num = g_fmgr->GetItems(g_play_ctrl->playlist.dir_count, g_play_ctrl->playlist.total, fmgr_items);
		action_update_list_content(WIDGET_ID_IDC_VIDEO_PLAYLIST, g_list_group, fmgr_items,
			set_playlist_item_content, UpdateListFocusMode::eReserve);
		unsigned int idx = g_play_ctrl->playlist.playing_id - g_play_ctrl->playlist.dir_count;
		lv_obj_t *focus_obj = lv_obj_get_child(action_get_obj(WIDGET_ID_IDC_VIDEO_PLAYLIST), idx);
		if (focus_obj)
			action_lv_group_focus_obj(focus_obj);
	}
}

void action_video_list_item_on_defocus(void *flowState, lv_event_t *e)
{
	lv_obj_t *obj = (lv_obj_t *)lv_event_get_target(e);
	if (obj) {
		lv_obj_t *label = lv_obj_get_child(obj, 0);
		if (label)
			lv_label_set_long_mode(label, LV_LABEL_LONG_CLIP);
	}
}

void action_video_list_item_on_focus(void *flowState, lv_event_t *e)
{
	lv_obj_t *obj = (lv_obj_t *)lv_event_get_target(e);
	if (obj) {
		lv_obj_t *label = lv_obj_get_child(obj, 0);
		if (label)
			lv_label_set_long_mode(label, LV_LABEL_LONG_SCROLL_CIRCULAR);
	}
}

static HsvcAvInfo *get_current_avinfo_item(HSVC::AvApi::GetAvInfoResult &avinfo,
	int offset, int count, int current)
{
	if (current < 0 || current >= count)
		return nullptr;

	size_t index = (size_t)offset + (size_t)current;
	if (index >= avinfo.avInfo.size())
		return nullptr;

	return &avinfo.avInfo[index];
}

static void update_info_items(bool force_update = false)
{
	if (g_play_ctrl->playlist.avinfo.avInfo.size() && !force_update)
		return;

	HSVC::AvApi::GetAvInfoResult &avinfo = g_play_ctrl->playlist.avinfo;
	avinfo.clear();
	if (g_av->GetAvInfo(avinfo))
		return;

	g_playinfo.total_time(avinfo.duration);
	g_playinfo.total_time_str(
		action_string_get_time(g_play_ctrl->tmp_buf, sizeof(g_play_ctrl->tmp_buf), avinfo.duration));
	g_playinfo.file_size(
		action_string_get_size(g_play_ctrl->tmp_buf, sizeof(g_play_ctrl->tmp_buf), avinfo.fileSize));
	g_playinfo.name(action_string_get_filename(g_play_ctrl->playlist.file_path()));
	if (avinfo.numOfVideo) {
		HsvcAvInfo *info = get_current_avinfo_item(avinfo, 0,
			avinfo.numOfVideo, avinfo.currVideo);
		if (info)
			g_playinfo.resolution(string_get_vinfo(g_play_ctrl->tmp_buf,
				sizeof(g_play_ctrl->tmp_buf), info->width, info->height, info->type));
	}
	if (avinfo.numOfAudio) {
		HsvcAvInfo *info = get_current_avinfo_item(avinfo, avinfo.numOfVideo,
			avinfo.numOfAudio, avinfo.currAudio);
		if (info)
			g_playinfo.audio_info(string_get_track_info(avinfo.currAudio,
				avinfo.numOfAudio, info->type));
	}
	if (avinfo.numOfSubtt) {
		HsvcAvInfo *info = get_current_avinfo_item(avinfo,
			avinfo.numOfVideo + avinfo.numOfAudio,
			avinfo.numOfSubtt, avinfo.currSubtt);
		if (info)
			g_playinfo.subtt_info(string_get_track_info(avinfo.currSubtt,
				avinfo.numOfSubtt, info->type));
	}
	flow::setGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_PLAYINFO, g_playinfo);
}

static void update_playlist_and_start_play(void)
{
	if (g_play_ctrl->is_play_from_filelist_session) {
		g_fmgr->GetListInfo(g_play_ctrl->playlist.dir_count, g_play_ctrl->playlist.total);
		if (g_play_ctrl->playlist.total == g_play_ctrl->playlist.dir_count || !g_play_ctrl->playlist.total)
			return;
		update_playlist();
		zoom_param_reset();
		get_full_path_and_start_play();
	} else {
		/* play a file first */
		if (g_play_ctrl->is_play_from_file) {
			g_play_ctrl->playlist.file_path(g_play_ctrl->file_path());
			g_play_ctrl->playlist.playing_id = g_play_ctrl->playlist.select_id = 0;
			g_play_ctrl->playlist.total = 1;
			g_play_ctrl->playlist.dir_count = 0;
			zoom_param_reset();
			get_full_path_and_start_play();
		}
		if (g_play_ctrl->is_play_from_dir) {
			/* and then update playlist from specified dir */
			g_fmgr->NewFileList(g_play_ctrl->dir_path(), g_play_ctrl->playlist.dir_count, g_play_ctrl->playlist.total);
			if (g_play_ctrl->playlist.total == g_play_ctrl->playlist.dir_count || !g_play_ctrl->playlist.total)
				return;
			update_playlist();
			if (!g_play_ctrl->is_play_from_file) {
				zoom_param_reset();
				get_full_path_and_start_play();
			}
		}
	}
}

static void error_flag_reset_callback(lv_timer_t* timer) {
    g_is_error_showing = false;
    g_error_flag_timer = NULL;
}

static void show_error_message(const char* msg, uint32_t event)
{
    if (g_is_error_showing) {
        return;
    }

    g_is_error_showing = true;
    set_var_idv_top_text_msg(msg);

    action_msg_popup(WIDGET_ID_IDC_TOP_MSG, true, 1000, event);

    if (g_error_flag_timer) {
        lv_timer_del(g_error_flag_timer);
    }
    g_error_flag_timer = lv_timer_create(error_flag_reset_callback, 1000, NULL);
    lv_timer_set_repeat_count(g_error_flag_timer, 1);
}

static bool __has_effective_video_playback(void)
{
	return g_video_playback_effective || (g_play_ctrl && g_play_ctrl->playlist.play_time > 0);
}

static void __mark_video_decode_err(void)
{
	g_video_decode_err_state = __has_effective_video_playback() ?
		VIDEO_DECODE_ERR_AFTER_PLAYBACK : VIDEO_DECODE_ERR_BEFORE_PLAYBACK;
}

static void __mark_video_decode_playback_started(void)
{
	if (g_video_decode_err_state == VIDEO_DECODE_ERR_BEFORE_PLAYBACK)
		g_video_decode_err_state = VIDEO_DECODE_ERR_AFTER_PLAYBACK;
}

static void __finish_video_decode_err_before_playback(void)
{
	if (g_pos_timer) {
		lv_timer_del(g_pos_timer);
		g_pos_timer = NULL;
	}
	g_video_decode_err_state = VIDEO_DECODE_ERR_NONE;
	g_video_playback_effective = false;
	g_playpause_disable = true;
	g_pause_manually = false;
	g_playinfo.playing(false);
	g_playinfo.play_rate(1);
	flow::setGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_PLAYINFO, g_playinfo);
}


static void __action_on_unsupport_file()
{
	const char *msg = get_var_ids(get_var_idv_language_id(), TEXTS_IDS_FILE_UNSUPPORT);
	show_error_message(msg, ACTION_USER_EVENT_STATE_EOS);
	printf("playback err, play next after 1s\r\n");
}

static void __action_on_unsupport_container()
{
	const char *msg = get_var_ids(get_var_idv_language_id(), TEXTS_IDS_MEDIA_CONTAINER_NOT_SUPPORT);
	show_error_message(msg, ACTION_USER_EVENT_STATE_EOS);
	printf("format not supported, play next after 1s\r\n");
}

static void __action_on_video_decode_err()
{
	const char *msg = get_var_ids(get_var_idv_language_id(), TEXTS_IDS_VIDEO_FORMAT_NOT_SUPPORT);
	set_var_idv_top_text_msg(msg);
	__mark_video_decode_err();
	action_msg_popup(WIDGET_ID_IDC_TOP_MSG, true, 1000);
}

static void __action_on_audio_decode_err()
{
	const char *msg = get_var_ids(get_var_idv_language_id(), TEXTS_IDS_AUDIO_FORMAT_NOT_SUPPORT);
	set_var_idv_top_text_msg(msg);
	action_msg_popup(WIDGET_ID_IDC_TOP_MSG, true, 1000);
}

static void __action_on_unsupport_all_video()
{
	const char *msg = get_var_ids(get_var_idv_language_id(), TEXTS_IDS_VIDEO_FORMAT_NOT_SUPPORT);
	bool has_audio = has_audio_track_for_video();
	if (has_audio)
		g_playpause_disable = false;
	show_error_message(msg, has_audio ? -1U : ACTION_USER_EVENT_STATE_EOS);
}

static void __action_on_unsupport_all_audio()
{
	const char *msg = get_var_ids(get_var_idv_language_id(), TEXTS_IDS_AUDIO_FORMAT_NOT_SUPPORT);
	set_var_idv_top_text_msg(msg);
	action_msg_popup(WIDGET_ID_IDC_TOP_MSG, true, 1000);
}

static void __action_on_unsupport_video()
{
	const char *msg = get_var_ids(get_var_idv_language_id(), TEXTS_IDS_VIDEO_FORMAT_NOT_SUPPORT);
	set_var_idv_top_text_msg(msg);
	action_msg_popup(WIDGET_ID_IDC_TOP_MSG, true, 1000);
}

static void __action_on_unsupport_audio()
{
	const char *msg = get_var_ids(get_var_idv_language_id(), TEXTS_IDS_AUDIO_FORMAT_NOT_SUPPORT);
	set_var_idv_top_text_msg(msg);
	action_msg_popup(WIDGET_ID_IDC_TOP_MSG, true, 1000);
}

static void __action_on_screen_load_main(const ScreenArgs &args, void *flowState, lv_event_t *e)
{
	if (!g_fmgr)
		g_fmgr = new HSVC::FmgrApi();
	if (!g_av)
		g_av = new HSVC::AvApi();
	if (!g_dis_mgr)
		g_dis_mgr = new HSVC::DisMgrApi();
	if (!g_dis_prop)
		g_dis_prop = new HSVC::DisplayPropertyApi();

	if (g_play_session_id == INVALID_SESSION_ID) {
		g_play_ctrl = new PlayCtrl;
		if (!g_play_ctrl)
			return;
		g_play_session_id = SAMGR_CreateSession("playctrl");
		action_register_session(g_play_session_id);
		subscribe_notify_topic(true);
		Binder binder = { on_close_play_session, NULL };
		SAMGR_AddSessionBinder(g_play_session_id, &binder, NULL);
		/* pause autosleep timer when play video */
		action_operate_public_timer(PUBLIC_TIMER_AUTO_SLEEP, lv_timer_pause);

		//default repeat mode is LIST_REPEAT
		g_playinfo.repeat_mode(3);
	}

	init_display_items();

	args.Pop("type-filter", g_play_ctrl->type_filter);
	args.Pop("recursive", g_play_ctrl->recursive);
	const char *str;
	if (args.Pop("file-path", str)) {
		g_play_ctrl->file_path(str);
		g_play_ctrl->is_play_from_file = true;
	}
	if (args.Pop("dir-path", str)) {
		g_play_ctrl->dir_path(str);
		g_play_ctrl->is_play_from_dir = true;
	}
	int id;
	if (args.Pop("start-id", id)) {
		g_play_ctrl->playlist.select_id =
		g_play_ctrl->playlist.playing_id = id;
	}
	if (args.Pop("filelist-session", g_session_id)) {
		action_reuse_session(g_session_id);
		g_play_ctrl->is_play_from_filelist_session = true;
	}

	if (g_session_id == INVALID_SESSION_ID) {
		g_session_id = SAMGR_CreateSession("filelist");
		action_register_session(g_session_id);
		Binder binder = { on_close_session, NULL };
		SAMGR_AddSessionBinder(g_session_id, &binder, NULL);
	}

	if (g_av_session_id == INVALID_SESSION_ID) {
		g_av_session_id = SAMGR_CreateSession("avplay");
		action_register_session(g_av_session_id);
		subscribe_av_notify_topic(true);
		Binder binder = { on_close_av_session, NULL };
		SAMGR_AddSessionBinder(g_av_session_id, &binder, NULL);
	}

	g_fmgr->SetParams(g_play_ctrl->type_filter, g_play_ctrl->recursive);
	g_fmgr->OpenSession(g_session_id);

	HsvcAvSetPlayerArgsReq av_init_args = __action_set_area_args();
	g_av->OpenSession(g_av_session_id, av_init_args);

	lv_obj_clean(action_get_obj(WIDGET_ID_IDC_VIDEO_PLAYLIST));
	update_playlist();
	if (!g_playinfo.playing() && !g_pause_manually)
		update_playlist_and_start_play();
	else {
		timer_get_pos(NULL);
		g_pos_timer = lv_timer_create(timer_get_pos, 1000, NULL);
		lv_timer_reset(g_pos_timer);
	}
}

void action_video_on_screen_load(void *flowState, lv_event_t *e)
{
	action_exec_screen_load(__action_on_screen_load_main, flowState, e);
}

static void __action_vbar_on_key(void *flowState, lv_event_t *e)
{
	uint32_t key = action_key_event_get_key(e);
	if (key == HVK_LEFT) {
		action_lv_group_focus_prev(g_group);
	} else if (key == HVK_RIGHT) {
		action_lv_group_focus_next(g_group);
	} else if (key == HVK_UP) {
		action_lv_group_defocus(g_group);
		g_group = active_pbar_input_group(true);
	} else if (key == HVK_ESCAPE) {
		hide_vbar(true);
		g_group = action_input_set_group(g_video_group);
	}
}

static void __action_on_change_subtt(uint32_t key)
{
	if (key != HVK_LEFT && key != HVK_RIGHT)
		return;
	HSVC::AvApi::GetAvInfoResult &avinfo = g_play_ctrl->playlist.avinfo;
	if (avinfo.numOfSubtt < 2)
		return;
	if (key == HVK_LEFT)
		avinfo.currSubtt = (avinfo.currSubtt + avinfo.numOfSubtt - 1) % avinfo.numOfSubtt;
	else if (key == HVK_RIGHT)
		avinfo.currSubtt = (avinfo.currSubtt + 1) % avinfo.numOfSubtt;

	int ret = g_av->SetSubttTrack(avinfo.currSubtt);
	if (ret != 0) {
		const char *msg = get_var_ids(get_var_idv_language_id(), TEXTS_IDS_SUBTITLE_UNSUPPORT);
		set_var_idv_top_text_msg(msg);
		action_msg_popup(WIDGET_ID_IDC_TOP_MSG, true, 2000);
	}

	printf("subtt index: %d\n", avinfo.currSubtt);

	auto i = avinfo.numOfVideo + avinfo.numOfAudio + avinfo.currSubtt;
	HsvcAvInfo &info = avinfo.avInfo.at(i);
	g_playinfo.subtt_info(string_get_track_info(avinfo.currSubtt, avinfo.numOfSubtt, info.type));
	flow::setGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_PLAYINFO, g_playinfo);
}

static void __action_on_change_audio_track(uint32_t key)
{
	if (key != HVK_LEFT && key != HVK_RIGHT)
		return;
	HSVC::AvApi::GetAvInfoResult &avinfo = g_play_ctrl->playlist.avinfo;
	if (avinfo.numOfAudio < 2)
		return;
	if (key == HVK_LEFT)
		avinfo.currAudio = (avinfo.currAudio + avinfo.numOfAudio - 1) % avinfo.numOfAudio;
	else if (key == HVK_RIGHT)
		avinfo.currAudio = (avinfo.currAudio + 1) % avinfo.numOfAudio;

	int ret = g_av->SetAudioTrack(avinfo.currAudio);
	if (ret != 0) {
		const char *msg = get_var_ids(get_var_idv_language_id(), TEXTS_IDS_AUDIO_FORMAT_NOT_SUPPORT);
		set_var_idv_top_text_msg(msg);
		action_msg_popup(WIDGET_ID_IDC_TOP_MSG, true, 2000);
	}

	auto i = avinfo.numOfVideo + avinfo.currAudio;
	HsvcAvInfo &info = avinfo.avInfo.at(i);
	g_playinfo.audio_info(string_get_track_info(avinfo.currAudio, avinfo.numOfAudio, info.type));
	flow::setGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_PLAYINFO, g_playinfo);
}

static void __action_info_on_key(void *flowState, lv_event_t *e)
{
	uint32_t key = action_key_event_get_key(e);
	if (action_get_obj(WIDGET_ID_IDC_VIDEO_INFO_SUBTT) == lv_group_get_focused(g_info_group)) {
		__action_on_change_subtt(key);
	} else if (action_get_obj(WIDGET_ID_IDC_VIDEO_INFO_AUDIO) == lv_group_get_focused(g_info_group)) {
		__action_on_change_audio_track(key);
	}
	if (key == HVK_UP) {
		action_lv_group_focus_prev(g_group);
	} else if (key == HVK_DOWN) {
		action_lv_group_focus_next(g_group);
	} else if (key == HVK_ESCAPE) {
		hide_info(true);
		hide_vbar(false);
		g_group = action_input_set_group(g_vbar_group);
	}
}

static void __action_list_on_key(void *flowState, lv_event_t *e)
{
	uint32_t key = action_key_event_get_key(e);
	if (key == HVK_UP) {
		action_lv_group_focus_prev(g_group);
	} else if (key == HVK_DOWN) {
		action_lv_group_focus_next(g_group);
	} else if (key == HVK_ESCAPE) {
		hide_list(true);
		hide_vbar(false);
		g_group = action_input_set_group(g_vbar_group);
	}
}

static void update_pbar_seektime(void)
{
	g_playinfo.seek_time(g_playinfo.play_time());
	g_playinfo.seek_time_str(
		action_string_get_time(g_play_ctrl->tmp_buf, sizeof(g_play_ctrl->tmp_buf), g_playinfo.seek_time()));
	update_seektime_pos();
}

static int32_t __get_seektime_step(void)
{
	if (g_playinfo.total_time() < 4050)
		return 15;
	return (int32_t)(g_playinfo.total_time() / ((60 * 1000) / KEY_REPEAT_INTERVAL));
}

static int update_seektime(int32_t playtime, int32_t offset)
{
	int32_t t = playtime + offset;

	if (g_playinfo.total_time() == 0)
		return 0;

	if (t < 0)
		t = 0;
	if (t > g_playinfo.total_time()) {
		return SEEK_REACH_TAIL;
	}

	if (!g_seek_is_banned) {
		g_av->Seek(t);
		g_seek_is_banned = true;
	}
	g_playinfo.play_time(t);
	return 0;
}

static void __action_pbar_on_key(void *flowState, lv_event_t *e)
{
	printf("[video key pressed on pbar]\r\n");
	uint32_t key = action_key_event_get_key(e);
	if (key == HVK_LEFT) {
		int32_t offset = __get_seektime_step();
		update_seektime(g_playinfo.play_time(), -offset);
		update_pbar_seektime();
	} else if (key == HVK_RIGHT) {
		int32_t offset = __get_seektime_step();
		if (update_seektime(g_playinfo.play_time(), offset) == SEEK_REACH_TAIL) {
			__action_play_next(flowState, e, false);
		}
		update_pbar_seektime();
	} else if (key == HVK_DOWN) {
		active_pbar_input_group(false);
		g_group = action_input_set_group(g_vbar_group);
	} else if (key == HVK_ESCAPE) {
		hide_vbar(true);
		active_pbar_input_group(false);
		g_group = action_input_set_group(g_video_group);
	}
}

static void change_screen_to_idd_filelist(void *flowState, lv_event_t *e)
{
	action_set_screen_load_args(SCREEN_ID_IDD_FILELIST, ScreenArgs("start-id", g_play_ctrl->playlist.playing_id));
	action_push_screen(SCREEN_ID_IDD_FILELIST, LV_SCR_LOAD_ANIM_NONE, 0, 0);
}

static void __action_playpause(void *flowState, lv_event_t *e)
{
	if (g_playpause_disable)
		return;
	bool playing = g_playinfo.playing();
	if (playing)
		g_av->Pause();
	else
		g_av->Resume();
	g_playinfo.playing(!playing);
	g_playinfo.play_rate(1);
	g_pause_manually = playing;
	flow::setGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_PLAYINFO, g_playinfo);
}

void action_video_on_key(void *flowState, lv_event_t *e)
{
	uint32_t key = action_key_event_get_key(e);

	if (0 == ACTION_USER_EVENT_TO_SCREEN_ID(key) && key != HVK_V_UP && key != HVK_V_DOWN)
		hide_vbar(false);
	if (key == HVK_MENU) {
		action_transfer_session_all(SCREEN_ID_IDD_SOURCE);
		return action_push_screen(SCREEN_ID_IDD_SOURCE, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (key == HVK_PAUSE) {
		if (g_playinfo.playing())
			__action_playpause(flowState, e);
		return;
	} else if (key == HVK_PLAY) {
		if (!g_playinfo.playing())
			__action_playpause(flowState, e);
		return;
	} else if (key == HVK_STOP) {
		change_screen_to_idd_filelist(flowState, e);
		return;
	} else if (key == HVK_FF) {
		__action_set_play_rate([](float v) { return v; });
		return;
	} else if (key == HVK_FB) {
		__action_set_play_rate([](float v) { return -v; });
		return;
	} else if (key == HVK_EPG) {
		action_transfer_session_all(SCREEN_ID_IDD_SETTING_VIDEO);
		action_set_screen_load_args(SCREEN_ID_IDD_SETTING_VIDEO, ScreenArgs("opacity", 100));
		return action_push_screen(SCREEN_ID_IDD_SETTING_VIDEO, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (key == HVK_GREEN) {
		action_transfer_session_all(SCREEN_ID_IDD_SETTING_KEYSTONE);
		action_set_screen_load_args(SCREEN_ID_IDD_SETTING_KEYSTONE, ScreenArgs("opacity", 100));
		return action_push_screen(SCREEN_ID_IDD_SETTING_KEYSTONE, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (key == ACTION_USER_EVENT_DISK_IS_REMOVED) {
#ifdef CONFIG_ENABLE_SCREEN_ID_IDD_MULTIMEDIA
		return action_push_screen(SCREEN_ID_IDD_MULTIMEDIA, LV_SCR_LOAD_ANIM_NONE, 0, 0);
#else
		return action_push_screen(SCREEN_ID_IDD_FILELIST, LV_SCR_LOAD_ANIM_NONE, 0, 0);
#endif
	} else if (key == ACTION_USER_EVENT_STATE_EOS) {
		bool decode_err_before_playback = (g_video_decode_err_state == VIDEO_DECODE_ERR_BEFORE_PLAYBACK);
		if (decode_err_before_playback && __has_effective_video_playback())
			decode_err_before_playback = false;
		if (g_video_decode_err_state != VIDEO_DECODE_ERR_NONE)
			g_video_decode_err_state = VIDEO_DECODE_ERR_NONE;
		if (decode_err_before_playback) {
			int repeat = g_playinfo.repeat_mode();
			if (repeat == 1 || repeat == 0) {
				__finish_video_decode_err_before_playback();
				return;
			}
		}
		if (g_playback_direction_is_backward)
			__action_play_prev(flowState, e, false);
		else
			__action_play_next(flowState, e, false);
	} else if (key == ACTION_USER_EVENT_STATE_BOS) {
		//__action_play_prev(flowState, e);
		__action_playpause(flowState, e);
		__action_playpause(flowState, e);
	} else if (key == ACTION_USER_EVENT_STATE_PLAYING) {
		g_playback_direction_is_backward = false;
		g_playinfo.playing(true);
		g_pause_manually = false;
		flow::setGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_PLAYINFO, g_playinfo);
	} else if (key == ACTION_USER_EVENT_STATE_PAUSED) {
		g_playinfo.playing(false);
		g_pause_manually = false;
		flow::setGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_PLAYINFO, g_playinfo);
	} else if (key == ACTION_USER_EVENT_FIRST_VIDEO_FRAME_SHOWED) {
		g_video_playback_effective = true;
		__mark_video_decode_playback_started();
		g_playpause_disable = false;
		update_info_items(true);
		if (g_zoom_factors_idx != 3)
			g_dis_mgr->SetPlayerZoom(g_zoom_factors[g_zoom_factors_idx]);
	} else if (key == ACTION_USER_EVENT_STATE_READY) {
		update_info_items(true);
	} else if (key == ACTION_USER_EVENT_SUBTITLE_OFF) {
		return __action_on_subtt_off();
	} else if (key == ACTION_USER_EVENT_UPDATE_IMG_SUBTT) {
		return __action_on_update_img_subtt();
	} else if (key == ACTION_USER_EVENT_UPDATE_TEXT_SUBTT) {
		return __action_on_update_text_subtt();
	} else if (key == ACTION_USER_EVENT_PLAYINFO_UPDATED) {
		flow::setGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_PLAYINFO, g_playinfo);
	} else if (key == ACTION_USER_EVENT_PLAYBACK_ERR) {
		__action_on_unsupport_file();
	} else if (key == ACTION_USER_EVENT_UNSUPPORT_CONTAINER) {
		__action_on_unsupport_container();
	} else if (key == ACTION_USER_EVENT_VIDEO_DECODE_ERR) {
		__action_on_video_decode_err();
	} else if (key == ACTION_USER_EVENT_AUDIO_DECODE_ERR) {
		__action_on_audio_decode_err();
	} else if (key == ACTION_USER_EVENT_UNSUPPORT_ALL_VIDEO) {
		__action_on_unsupport_all_video();
	} else if (key == ACTION_USER_EVENT_UNSUPPORT_ALL_AUDIO) {
		__action_on_unsupport_all_audio();
	} else if (key == ACTION_USER_EVENT_UNSUPPORT_VIDEO) {
		__action_on_unsupport_video();
	} else if (key == ACTION_USER_EVENT_UNSUPPORT_AUDIO) {
		__action_on_unsupport_audio();
	} else if (g_group == g_vbar_group) {
		return __action_vbar_on_key(flowState, e);
	} else if (g_group == g_info_group) {
		return __action_info_on_key(flowState, e);
	} else if (g_group == g_list_group) {
		return __action_list_on_key(flowState, e);
	} else if (g_group == g_pbar_group) {
		return __action_pbar_on_key(flowState, e);
	} else if (key == HVK_ESCAPE && g_group == g_video_group) {
		action_msg_popup(0, false, 0, 0, 1);
		change_screen_to_idd_filelist(flowState, e);
	} else {
		g_skip_one_click = (key == HVK_ENTER);
		g_group = action_input_set_group(g_vbar_group);
	}
}

static void __action_set_play_rate(float (*transform)(float))
{
	static int values[] = {1, 2, 4, 8, 16, 24, 32};
	int num_values = sizeof(values) / sizeof(values[0]);
	float epsilon = 0.00001f;
	float rate = g_playinfo.play_rate();
	int i;
	for (i = 0; i < num_values; ++i) {
		if (fabs(rate - transform(values[i])) < epsilon) {
			rate = values[(i + 1) % num_values];
			break;
		}
	}
	if (i == num_values)
		rate = values[1];

	char rate_str[8];
	sprintf(rate_str, "x%d", (int)rate);
	g_playinfo.play_rate_str(rate_str);

	if (!(fabs(rate - 1.0f) < epsilon))
		rate = transform(rate);
	g_playinfo.play_rate(rate);
	flow::setGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_PLAYINFO, g_playinfo);

	g_av->SetPlayRate(rate);
}

static void __action_play_next(void *flowState, lv_event_t *e, bool ignore_cyclical_mode)
{
	int repeat = g_playinfo.repeat_mode();
	if (ignore_cyclical_mode)
		repeat = 3;
	if (repeat == 0) {
		/* SINGLE_REPEAT_NONE */
		change_screen_to_idd_filelist(flowState, e);
	} else if (repeat == 1) {
		/* SINGLE_REPEAT, re-play the file */
	} else if (repeat == 2) {
		/* LIST_REPEAT_NONE, play the next file until the list end */
		if (g_play_ctrl->playlist.playing_id + 1 < g_play_ctrl->playlist.total) {
			g_play_ctrl->playlist.select_id =
			g_play_ctrl->playlist.playing_id = g_play_ctrl->playlist.playing_id + 1;
			if (g_play_ctrl->is_list_visible) {
				action_lv_group_focus_next(g_list_group);
			}
		} else {
			change_screen_to_idd_filelist(flowState, e);
		}
	} else {
		/* LIST_REPEAT, play the next file and loop back at the list end */
		if (g_play_ctrl->playlist.playing_id + 1 < g_play_ctrl->playlist.total) {
			g_play_ctrl->playlist.select_id =
			g_play_ctrl->playlist.playing_id = g_play_ctrl->playlist.playing_id + 1;
		} else {
			g_play_ctrl->playlist.select_id =
			g_play_ctrl->playlist.playing_id = g_play_ctrl->playlist.dir_count;
		}
		if (g_play_ctrl->is_list_visible) {
			action_lv_group_focus_next(g_list_group);
		}
	}
	zoom_param_reset();
	get_full_path_and_start_play();
}

static void __action_play_prev(void *flowState, lv_event_t *e, bool ignore_cyclical_mode)
{
	int repeat = g_playinfo.repeat_mode();
	if (ignore_cyclical_mode)
		repeat = 3;
	if (repeat == 0) {
		/* SINGLE_REPEAT_NONE */
		change_screen_to_idd_filelist(flowState, e);
	} else if (repeat == 1) {
		/* SINGLE_REPEAT, re-play the file */
	} else if (repeat == 2) {
		/* LIST_REPEAT_NONE, play the next file until the list end */
		if (g_play_ctrl->playlist.playing_id > g_play_ctrl->playlist.dir_count) {
			g_play_ctrl->playlist.select_id =
			g_play_ctrl->playlist.playing_id = g_play_ctrl->playlist.playing_id - 1;
			if (g_play_ctrl->is_list_visible) {
				action_lv_group_focus_prev(g_list_group);
			}
		} else {
			change_screen_to_idd_filelist(flowState, e);
		}
	} else {
		/* LIST_REPEAT, play the next file and loop back at the list end */
		if (g_play_ctrl->playlist.playing_id > g_play_ctrl->playlist.dir_count) {
			g_play_ctrl->playlist.select_id =
			g_play_ctrl->playlist.playing_id = g_play_ctrl->playlist.playing_id - 1;
		} else {
			g_play_ctrl->playlist.select_id =
			g_play_ctrl->playlist.playing_id = g_play_ctrl->playlist.total - 1;
		}
		if (g_play_ctrl->is_list_visible) {
			action_lv_group_focus_prev(g_list_group);
		}
	}
	zoom_param_reset();
	get_full_path_and_start_play();
}

static void __action_set_zoom(float zoom_factor)
{
	g_dis_mgr->SetPlayerZoom(zoom_factor);
	g_playinfo.zoom_factor(zoom_factor);
}

static void __action_vbar_on_click(void *flowState, lv_event_t *e)
{
	int id = FLOW_USER_DATA_ID(e->user_data);

	active_pbar_input_group(false);
	g_group = action_input_set_group(g_vbar_group);
	action_lv_group_focus(id);

	if (id == WIDGET_ID_IDC_VIDEO_BAR_PLAYPAUSE) {
		/* playpause */
		__action_playpause(flowState, e);
	} else if (id == WIDGET_ID_IDC_VIDEO_BAR_FASTBACKWARD) {
		/* fast backword */
		__action_set_play_rate([](float v) { return -v; });
	} else if (id == WIDGET_ID_IDC_VIDEO_BAR_FASTFORWARD) {
		/* fast forward */
		__action_set_play_rate([](float v) { return v; });
	} else if (id == WIDGET_ID_IDC_VIDEO_BAR_PREV) {
		/* prev */
		g_playback_direction_is_backward = true;
		__action_play_prev(flowState, e, true);
	} else if (id == WIDGET_ID_IDC_VIDEO_BAR_NEXT) {
		/* next */
		__action_play_next(flowState, e, true);
	} else if (id == WIDGET_ID_IDC_VIDEO_BAR_STOP) {
		/* stop */
		change_screen_to_idd_filelist(flowState, e);
	} else if (id == WIDGET_ID_IDC_VIDEO_BAR_REPEAT) {
		/* repeat */
		int repeat = g_playinfo.repeat_mode();
		repeat = (repeat + 1) % 4;
		g_playinfo.repeat_mode(repeat);
		flow::setGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_PLAYINFO, g_playinfo);
	} else if (id == WIDGET_ID_IDC_VIDEO_BAR_INFO) {
		/* info */
		if (g_play_ctrl->is_info_visible) {
			hide_info(true);
			hide_vbar(false);
			g_group = action_input_set_group(g_vbar_group);
		} else {
			hide_list(true);
			hide_info(false);
			g_group = action_input_set_group(g_info_group);
			update_info_items(false);
		}
	} else if (id == WIDGET_ID_IDC_VIDEO_BAR_LIST) {
		/* list */
		if (g_play_ctrl->is_list_visible) {
			hide_list(true);
			hide_vbar(false);
			g_group = action_input_set_group(g_vbar_group);
		} else {
			update_playlist(true);
			g_group = action_input_set_group(g_list_group);
			int list_idx = g_play_ctrl->playlist.select_id - g_play_ctrl->playlist.dir_count;
			if (list_idx >= 0) {
				lv_obj_t *obj_focus = lv_obj_get_child(action_get_obj(WIDGET_ID_IDC_VIDEO_PLAYLIST), list_idx);
				action_lv_group_focus_obj(obj_focus);
			}
			hide_info(true);
			hide_list(false);
		}
	} else if (id == WIDGET_ID_IDC_VIDEO_BAR_ZOOMOUT) {
		/* zoom out */
		g_zoom_factors_idx = g_zoom_factors_idx > 0 ? g_zoom_factors_idx - 1 : 3;
		__action_set_zoom(g_zoom_factors[g_zoom_factors_idx]);
	} else if (id == WIDGET_ID_IDC_VIDEO_BAR_ZOOMIN) {
		/* zoom in */
		g_zoom_factors_idx = g_zoom_factors_idx < 6 ? g_zoom_factors_idx + 1 : 3;
		__action_set_zoom(g_zoom_factors[g_zoom_factors_idx]);
	} else if (id == WIDGET_ID_IDC_VIDEO_BAR_SLOWFORWARD) {
		/* slow forward */
		__action_set_play_rate([](float v) { return 1 / v; });
	} else if (id == WIDGET_ID_IDC_VIDEO_BAR_ASPECT) {
		/* aspect ratio */
		__action_set_av_aspect();
	}
}

static void __action_info_on_click(void *flowState, lv_event_t *e)
{
	int id = FLOW_USER_DATA_ID(e->user_data);

	g_group = action_input_set_group(g_info_group);
	action_lv_group_focus(id);
	if (id == WIDGET_ID_IDC_VIDEO_INFO_AUDIO) {
		/* audio track */
	} else if (id == WIDGET_ID_IDC_VIDEO_INFO_SUBTT) {
		/* subtitle track */
	} else if (id == WIDGET_ID_IDC_VIDEO_INFO_EXIT) {
		/* exit info */
		hide_info(true);
		g_group = action_input_set_group(g_vbar_group);
	} else if (id == WIDGET_ID_IDC_VIDEO_PREV_AUDIO) {
		__action_on_change_audio_track(HVK_LEFT);
	} else if (id == WIDGET_ID_IDC_VIDEO_NEXT_AUDIO) {
		__action_on_change_audio_track(HVK_RIGHT);
	} else if (id == WIDGET_ID_IDC_VIDEO_PREV_SUBTT) {
		__action_on_change_subtt(HVK_LEFT);
	} else if (id == WIDGET_ID_IDC_VIDEO_NEXT_SUBTT) {
		__action_on_change_subtt(HVK_RIGHT);
	}
}

static void __action_list_on_click(void *flowState, lv_event_t *e)
{
	unsigned int index = (unsigned int)e->user_data;
	if (index >= g_play_ctrl->playlist.total - g_play_ctrl->playlist.dir_count)
		return;
	active_pbar_input_group(false);
	g_group = action_input_set_group(g_list_group);
	lv_obj_t *obj_selected = (lv_obj_t *)lv_event_get_target(e);
	action_lv_group_focus_obj(obj_selected);
	g_play_ctrl->playlist.select_id =
		g_play_ctrl->playlist.playing_id = g_play_ctrl->playlist.dir_count + index;
	zoom_param_reset();
	action_msg_popup(0, false, 0, 0, 1);
	get_full_path_and_start_play();
}

static void __action_pbar_on_click(void *flowState, lv_event_t *e)
{
	int id = FLOW_USER_DATA_ID(e->user_data);
	action_lv_group_focus(id);
	g_group = active_pbar_input_group(true);
	update_seektime(g_playinfo.play_time(), 0);
	update_pbar_seektime();
}

void action_video_on_click(void *flowState, lv_event_t *e)
{
	int id = FLOW_USER_DATA_ID(e->user_data);
	int group = FLOW_USER_DATA_EXTRA(e->user_data);
	hide_vbar(false);
	if (g_skip_one_click) {
		g_skip_one_click = false;
		return;
	}
	if (group == 1) {
		return __action_vbar_on_click(flowState, e);
	} else if (group == 2) {
		return __action_info_on_click(flowState, e);
	} else if (group == 3) {
		return __action_pbar_on_click(flowState, e);
	} else if (group == 4) {
		if (id == WIDGET_ID_IDC_VIDEO_LIST_CLOSE) {
			/* exit list */
			hide_list(true);
			g_group = action_input_set_group(g_vbar_group);
		}
	} else if (g_group == g_list_group) {
		__action_list_on_click(flowState, e);
	} else {
		g_group = action_input_set_group(g_vbar_group);
	}
}

void action_video_on_screen_unload(void *flowState, lv_event_t *e)
{
	if (g_timer) {
		lv_timer_del(g_timer);
		g_timer = NULL;
	}
	if (g_pos_timer) {
		lv_timer_del(g_pos_timer);
		g_pos_timer = NULL;
	}
	if (g_msg_timer) {
		lv_timer_del(g_msg_timer);
		g_msg_timer = NULL;
	}
	action_msg_popup(0, false, 0, 0, 1);
	flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_TOP_SETTING, true);
}

void action_video_on_playlist_scroll(void *flowState, lv_event_t *e)
{
	if (lv_event_get_code(e) == LV_EVENT_SCROLL_BEGIN) {
		if (g_timer)
			lv_timer_pause(g_timer);
	} else if (lv_event_get_code(e) == LV_EVENT_SCROLL_END) {
		if (g_timer) {
			lv_timer_reset(g_timer);
			lv_timer_resume(g_timer);
		}
	}
}
#else
void action_video_list_item_on_defocus(void *flowState, lv_event_t * e) { }
void action_video_list_item_on_focus(void *flowState, lv_event_t * e) { }
void action_video_on_click(void *flowState, lv_event_t * e) { }
void action_video_on_key(void *flowState, lv_event_t * e) { }
void action_video_on_playlist_scroll(void *flowState, lv_event_t * e) { }
void action_video_on_screen_load(void *flowState, lv_event_t * e) { }
void action_video_on_screen_unload(void *flowState, lv_event_t * e) { }
#endif
