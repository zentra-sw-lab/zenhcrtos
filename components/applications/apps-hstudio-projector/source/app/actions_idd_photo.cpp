#include "screens.h"
#include "actions.h"
#ifdef CONFIG_ENABLE_SCREEN_ID_IDD_PHOTO

#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <getopt.h>
#include <hsvc/hsvc_api.hpp>
#include <list>
#include <pthread.h>
#include <string>
#include <unistd.h>
#include <unordered_set>
#include <vector>

#include "actions_common.hpp"
#include "eez-flow.h"
#include "flows.h"
#include "fonts.h"
#include "images.h"
#include "music_play_list.hpp"
#include "structs.h"
#include "styles.h"
#include "ui.h"
#include "vars.h"
#include "actions_public_resource_id.h"

// clang-format off
#define ACTION_USER_EVENT_DISK_IS_REMOVED           ACTION_USER_EVENT(SCREEN_ID_IDD_PHOTO, 0)
#define ACTION_USER_EVENT_STATE_EOS                 ACTION_USER_EVENT(SCREEN_ID_IDD_PHOTO, 1)
#define ACTION_USER_EVENT_STATE_PLAYING             ACTION_USER_EVENT(SCREEN_ID_IDD_PHOTO, 2)
#define ACTION_USER_EVENT_STATE_PAUSED              ACTION_USER_EVENT(SCREEN_ID_IDD_PHOTO, 3)
#define ACTION_USER_EVENT_FIRST_VIDEO_FRAME_SHOWED  ACTION_USER_EVENT(SCREEN_ID_IDD_PHOTO, 4)
#define ACTION_USER_EVENT_STATE_MUSIC_EOS           ACTION_USER_EVENT(SCREEN_ID_IDD_PHOTO, 5)
#define ACTION_USER_EVENT_UNSUPPORT_VIDEO           ACTION_USER_EVENT(SCREEN_ID_IDD_PHOTO, 6)
#define ACTION_USER_EVENT_VIDEO_ERR                 ACTION_USER_EVENT(SCREEN_ID_IDD_PHOTO, 7)
// clang-format on

#define ICON_FOLDER "\uF114 "
namespace {
	class PlaylistInfo {
	private:
		char *file_path_; /* path of current playing file */
	public:
		int select_id; /* index of selected item in current list */
		int playing_id; /* index of playing item in current list */
		unsigned int total; /* total file/dir count in current folder */
		unsigned int dir_count; /* total sub-folder count in current folder */
		HsvcAvGetPhotoInfoResp photoinfo;

		PlaylistInfo()
			: file_path_(nullptr)
			, select_id(0)
			, playing_id(0)
			, total(0)
			, dir_count(0)
		{
		}
		~PlaylistInfo()
		{
			if (file_path_) {
				::free(file_path_);
				file_path_ = nullptr;
			}
		}
		void clear_photoinfo(void)
		{
			::memset(&photoinfo, 0, sizeof(photoinfo));
		}

		inline const char *file_path() const {
			return file_path_;
		}

		inline void file_path(const char *f) {
			if (file_path_)
				::free(file_path_);
			file_path_ = strdup(f);
		}
	};

	class PlayCtrl {
	private:
		char *file_path_;
		char *dir_path_;
	public:
		PlaylistInfo playlist;
		unsigned int type_filter;
		bool recursive;
		bool is_play_from_file;
		bool is_play_from_dir;
		bool is_play_from_filelist_session;
		bool rphotoinfoecursive;
		bool is_info_visible;
		bool is_list_visible;
		bool is_move_visible;
		bool is_music_list_visible;
		char full_path[HSVC_FMGR_MAX_PATH_LEN];
		char tmp_buf[128];
		int rotate_type = HSVC_AV_ROTATE_TYPE_0;
		lv_obj_t *list_prev_circular;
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
			, list_prev_circular(nullptr)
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

struct musiclist_info {
	char *file_path; /* path of current playing file */
	int select_id; /* index of selected item in current list */
	unsigned int total;
	bool is_root;
};

static void __action_playpause(void *flowState, lv_event_t *e);
static std::vector<musiclist_info> g_music_list_info_array;
static std::unordered_set<std::string> g_selected_music_list;
static bool g_is_fmgr_music_list_subscribed = false;
static void subscribe_fmgr_music_list_notify_topic(bool subscribe);
static HsvcPhotoEffectType g_effect_type = HSVC_PHOTO_EFFECT_RANDOM;
static bool g_swipe_effect_once;
static HsvcPhotoEffectType g_swipe_effect_type = hsvc_av_photo_switch_effect_next();
static HsvcPhotoDisplayMode g_dis_mode = HSVC_PHOTO_DIS_MODE_AUTO;
static HsvcPhotoMultiGridMode g_multi_grid_mode = HSVC_PHOTO_GRID_1;
static uint32_t g_original_aspect_mode = HSVC_DIS_TV_AUTO;
static const int g_default_img_dis_hold_time = HSVC_AV_SET_PLAYER_ARGS_REQ_DEFAULT_INITER.imgDisHoldTime;
static bool g_playback_direction_is_backward = false;

static MusicPlayList g_music_play_list{};

struct photo_session_data {
	char musiclist_curdir[HSVC_FMGR_MAX_PATH_LEN];
	struct musiclist_info musiclist;
	lv_obj_t *music_list_prev_circular;
	bool music_playing;
};

static int32_t g_session_id = INVALID_SESSION_ID;
static int32_t g_photo_session_id = INVALID_SESSION_ID;
static int32_t g_play_session_id = INVALID_SESSION_ID;
static int32_t g_music_session_id = INVALID_SESSION_ID;
static HSVC::FmgrApi *g_fmgr_photo;
static HSVC::FmgrApi *g_fmgr_music;
static HSVC::AvApi *g_photo;
static HSVC::AvApi *g_music;
static HSVC::DisMgrApi *g_dis_mgr;
static lv_timer_t *g_timer;
static lv_timer_t *g_decode_error_timer;
static lv_group_t *g_group;
static PlayCtrl *g_play_ctrl;
static photo_session_data *g_photo_data;
static lv_group_t *g_photo_group;
static bool g_skip_one_click;
static int32_t g_photo_objs[] = {
	WIDGET_ID_IDD_PHOTO,
};

/* The idv_struct variable must be accessed/used only in LVGL main loop thread */
static idv_struct_photo_playinfoValue g_playinfo;

static lv_group_t *g_vbar_group;
static int32_t g_vbar_objs[] = {
	WIDGET_ID_IDC_PHOTO_BAR_PLAYPAUSE,     WIDGET_ID_IDC_PHOTO_BAR_CLOCKWISE,
	WIDGET_ID_IDC_PHOTO_BAR_ANTICLOCKWISE, WIDGET_ID_IDC_PHOTO_BAR_PREV,
	WIDGET_ID_IDC_PHOTO_BAR_NEXT,	       WIDGET_ID_IDC_PHOTO_BAR_STOP,
	WIDGET_ID_IDC_PHOTO_BAR_REPEAT,	       WIDGET_ID_IDC_PHOTO_BAR_INFO,
	WIDGET_ID_IDC_PHOTO_BAR_LIST,	       WIDGET_ID_IDC_PHOTO_BAR_ZOOMOUT,
	WIDGET_ID_IDC_PHOTO_BAR_ZOOMIN,	       WIDGET_ID_IDC_PHOTO_BAR_MOVE,
	WIDGET_ID_IDC_PHOTO_BAR_OPEN_MUSIC,    WIDGET_ID_IDC_PHOTO_BAR_MUSIC_RESOURCE,
	WIDGET_ID_IDC_PHOTO_BAR_EFFECT,	       WIDGET_ID_IDC_PHOTO_BAR_DIS_MODE,
	WIDGET_ID_IDC_PHOTO_BAR_MULTI_GRID,
};

static lv_group_t *g_info_group;
static int32_t g_info_objs[] = {
	WIDGET_ID_IDC_PHOTO_INFO_NAME, WIDGET_ID_IDC_PHOTO_INFO_RESOLUTION, WIDGET_ID_IDC_PHOTO_INFO_SIZE,
	WIDGET_ID_IDC_PHOTO_INFO_DATE, WIDGET_ID_IDC_PHOTO_INFO_TIME,	    WIDGET_ID_IDC_PHOTO_INFO_EXIT,
};

static lv_group_t *g_list_group;

static lv_group_t *g_zoom_move_group;
static int32_t g_zoom_move_objs[] = {
	WIDGET_ID_IDC_PHOTO_ZOOM_MOVE_UP,
	WIDGET_ID_IDC_PHOTO_ZOOM_MOVE_DOWN,
	WIDGET_ID_IDC_PHOTO_ZOOM_MOVE_LEFT,
	WIDGET_ID_IDC_PHOTO_ZOOM_MOVE_RIGHT,
};

static lv_group_t *g_music_list_group;

static void timer_hide_vbar(lv_timer_t *timer);
static void hide_vbar(bool hidden);
static void hide_info(bool hidden);
static void hide_move(bool hidden);
static void hide_list(bool hidden);
static void hide_music_list(bool hidden);
static void update_pbar_seektime(void);
static void reset_playinfo(void);
static void change_screen_to_idd_filelist(void *flowState, lv_event_t *e);
static void __action_play_prev(void *flowState, lv_event_t *e, bool ignore_cyclical_mode);
static void __action_play_next(void *flowState, lv_event_t *e, bool ignore_cyclical_mode);
static void photo_on_swipe_event(lv_event_t *e);
static void photo_swipe_bind(void *flowState);
static void photo_swipe_unbind(void);

#define PHOTO_SWIPE_THRESHOLD 50
#define PHOTO_SWIPE_EDGE_PERCENT 10
#define PHOTO_SWIPE_DIR_DEADZONE 2
#define PHOTO_SWIPE_PENDING_MAX 3

static bool g_photo_swipe_down;
static bool g_photo_swipe_armed;
static bool g_photo_swipe_started;
static bool g_photo_swipe_went_next;
static int g_photo_swipe_origin_id;
static int g_photo_swipe_last_percent;
static int g_photo_swipe_last_dir;
static int g_photo_swipe_pending;
static int g_photo_swipe_screen_w;
static lv_coord_t g_photo_swipe_x;
static lv_coord_t g_photo_swipe_y;
static lv_coord_t g_photo_swipe_last_x;

typedef enum {
	PHOTO_ZOOM_OUTSIZE_3 = -3,
	PHOTO_ZOOM_OUTSIZE_2 = -2,
	PHOTO_ZOOM_OUTSIZE_1 = -1,
	PHOTO_ZOOM_NORMAL = 0,
	PHOTO_ZOOM_INSIZE_1 = 1,
	PHOTO_ZOOM_INSIZE_2 = 2,
	PHOTO_ZOOM_INSIZE_3 = 3,
} PhotoZoomSize;

static inline float map_zoom_size_to_factor(PhotoZoomSize s)
{
	switch (s) {
	case PHOTO_ZOOM_OUTSIZE_3:
		return 0.5;
		break;
	case PHOTO_ZOOM_OUTSIZE_2:
		return 0.66;
		break;
	case PHOTO_ZOOM_OUTSIZE_1:
		return 0.83;
		break;
	case PHOTO_ZOOM_NORMAL:
		return 1.0;
		break;
	case PHOTO_ZOOM_INSIZE_1:
		return 1.2;
		break;
	case PHOTO_ZOOM_INSIZE_2:
		return 1.6;
		break;
	case PHOTO_ZOOM_INSIZE_3:
		return 1.8;
		break;
	}
	return 1.0;
}

static inline void set_lv_checkbox_checked(lv_obj_t *obj, bool checked)
{
	if (checked)
		lv_obj_add_state(obj, LV_STATE_CHECKED);
	else
		lv_obj_clear_state(obj, LV_STATE_CHECKED);
}

static char *string_get_track_info(int current, int total, char *type)
{
	snprintf(g_play_ctrl->tmp_buf, sizeof(g_play_ctrl->tmp_buf), "<%d/%d> [%s]", current + 1, total, type);
	return g_play_ctrl->tmp_buf;
}

static char *string_get_vinfo(char *buf, int buf_len, int width, int height, char *type)
{
	snprintf(buf, buf_len, "%dx%d [%s]", width, height, type);
	return buf;
}

static char *ordered_name(char *name, int idx)
{
	sprintf(g_play_ctrl->tmp_buf, "[%d] %s", idx, name);
	return g_play_ctrl->tmp_buf;
}

static bool photo_vbar_visible(void)
{
	lv_obj_t *bar = action_get_obj(WIDGET_ID_IDC_PHOTO_CONTROL_AREA);

	return bar && !lv_obj_has_flag(bar, LV_OBJ_FLAG_HIDDEN);
}

static bool photo_chrome_visible(void)
{
	if (!g_play_ctrl)
		return false;
	if (g_play_ctrl->is_info_visible || g_play_ctrl->is_list_visible ||
	    g_play_ctrl->is_move_visible || g_play_ctrl->is_music_list_visible)
		return true;
	return photo_vbar_visible();
}

static void photo_dismiss_chrome(void)
{
	hide_info(true);
	hide_list(true);
	hide_move(true);
	hide_music_list(true);
	hide_vbar(true);
	g_group = action_input_set_group(g_photo_group);
	action_lv_group_focus(WIDGET_ID_IDC_PHOTO);
}

static void hide_vbar(bool hidden)
{
	if (hidden) {
		if (g_timer) {
			lv_timer_del(g_timer);
			g_timer = NULL;
		}
		flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_PHOTO_CONTROL_AREA, true);
		flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_TOP_SETTING, true);
	} else {
		if (g_timer == NULL) {
			g_timer = lv_timer_create(timer_hide_vbar, 5000, NULL);
			lv_timer_set_repeat_count(g_timer, 1);
			lv_timer_reset(g_timer);
		} else {
			lv_timer_reset(g_timer);
		}
		flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_PHOTO_CONTROL_AREA, false);
		flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_TOP_SETTING, false);
	}
}

static void decode_error_timer_callback(lv_timer_t* timer)
{
	printf("decode error, now play next\r\n");
	g_decode_error_timer = NULL;
	action_input_user_event(ACTION_USER_EVENT_STATE_EOS);
	flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_PHOTO_MSG, true);
}

static void start_decode_error_timer(void)
{
	if (g_decode_error_timer == NULL) {
		g_decode_error_timer = lv_timer_create(decode_error_timer_callback, g_default_img_dis_hold_time, NULL);
		lv_timer_set_repeat_count(g_decode_error_timer, 1);
		lv_timer_reset(g_decode_error_timer);
		flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_PHOTO_MSG, false);
	}
}

static void stop_decode_error_timer_and_hide_msg(void)
{
	if (g_decode_error_timer) {
		lv_timer_del(g_decode_error_timer);
		g_decode_error_timer = NULL;
	}
	flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_PHOTO_MSG, true);
}

static void hide_info(bool hidden)
{
	if (hidden) {
		g_play_ctrl->is_info_visible = false;
		flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_PHOTO_INFO, true);
	} else {
		g_play_ctrl->is_info_visible = true;
		flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_PHOTO_INFO, false);
	}
}

static void hide_move(bool hidden)
{
	if (hidden) {
		g_play_ctrl->is_move_visible = false;
		flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_PHOTO_ZOOM_MOVE, true);
	} else {
		g_play_ctrl->is_move_visible = true;
		flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_PHOTO_ZOOM_MOVE, false);
	}
}

static void hide_list(bool hidden)
{
	if (hidden) {
		g_play_ctrl->is_list_visible = false;
		flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_PHOTO_PLAYLIST, true);
		flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_PHOTO_LIST_CLOSE, true);
	} else {
		g_play_ctrl->is_list_visible = true;
		flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_PHOTO_PLAYLIST, false);
		flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_PHOTO_LIST_CLOSE, false);
	}
}

static void hide_music_list(bool hidden)
{
	if (hidden) {
		g_play_ctrl->is_music_list_visible = false;
		flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_PHOTO_MUSIC_LIST, true);
		flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_PHOTO_MUSIC_LIST_CLOSE, true);
	} else {
		g_play_ctrl->is_music_list_visible = true;
		flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_PHOTO_MUSIC_LIST, false);
		flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_PHOTO_MUSIC_LIST_CLOSE, false);
	}
}

static void timer_hide_vbar(lv_timer_t *timer)
{
	(void)timer;
	g_timer = NULL;
	photo_dismiss_chrome();
}

static inline void reset_playinfo_partially(void)
{
	g_playinfo.zoom_state(0);
	if (lv_group_get_focused(g_vbar_group) == action_get_obj(WIDGET_ID_IDC_PHOTO_BAR_MOVE))
		action_lv_group_focus_next(g_vbar_group);
	g_playinfo.name("");
	g_playinfo.time("");
	g_playinfo.date("");
	g_playinfo.resolution("");
	g_playinfo.file_size("");
	flow::setGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_PHOTO_PLAYINFO, g_playinfo);
}

static void reset_playinfo(void)
{
	/*
	 * 0: re-cycling play the list, LIST_REPEAT
	 * 1: repeat playing one file, SINGLE_REPEAT
	 */
	g_playinfo.repeat_mode(0);
	/*
	 * 0: realsize
	 * 1: clip
	 * 2: full screen
	 * 3: auto
	 */
	g_playinfo.dis_mode(g_dis_mode);
	/*
	 * 0: null
	 * 1: shutters
	 * 2: brush
	 * 3: slide
	 * 4: mosaic
	 * 5: fade
	 * 6: slide2
	 * 7: random
	 */
	g_playinfo.effect(g_effect_type);
	g_playinfo.music_playing(false);
	g_playinfo.playing(false);
	g_playinfo.multi_grid(g_multi_grid_mode);
	g_playinfo.in_photo_flag(false);
	reset_playinfo_partially();
}

static void init_display_items(void)
{
	hide_vbar(false);
	hide_info(true);
	hide_list(true);
	hide_move(true);
	hide_music_list(true);
	if (!g_vbar_group)
		g_vbar_group = action_lv_group_create(g_vbar_objs, ACTION_ARRAY_SIZE(g_vbar_objs));
	if (!g_info_group)
		g_info_group = action_lv_group_create(g_info_objs, ACTION_ARRAY_SIZE(g_info_objs));
	if (!g_photo_group)
		g_photo_group = action_lv_group_create(g_photo_objs, ACTION_ARRAY_SIZE(g_photo_objs));
	if (!g_list_group)
		g_list_group = action_lv_group_create(NULL, 0);
	if (!g_zoom_move_group)
		g_zoom_move_group = action_lv_group_create(g_zoom_move_objs, ACTION_ARRAY_SIZE(g_zoom_move_objs));
	if (!g_music_list_group)
		g_music_list_group = action_lv_group_create(NULL, 0);

	g_group = action_input_set_group(g_vbar_group);

	if (!g_playinfo.playing())
		reset_playinfo();
}

static void update_info_items(bool force_update)
{
	if (g_play_ctrl->playlist.photoinfo.fileSize && !force_update)
		return;

	g_play_ctrl->playlist.clear_photoinfo();
	HsvcAvGetPhotoInfoResp &photoinfo = g_play_ctrl->playlist.photoinfo;
	if (g_photo->GetPhotoInfo(photoinfo))
		return;

	char tm_str[128] = { 0 };
	g_playinfo.file_size(
		action_string_get_size(g_play_ctrl->tmp_buf, sizeof(g_play_ctrl->tmp_buf), photoinfo.fileSize));
	g_playinfo.name(action_string_get_filename(g_play_ctrl->playlist.file_path()));
	snprintf(tm_str, sizeof(tm_str), "%dx%d", photoinfo.width, photoinfo.height);
	g_playinfo.resolution(tm_str);
	memset(tm_str, 0, sizeof(tm_str));
	strftime(tm_str, sizeof(tm_str), "%Y-%m-%d", localtime(&photoinfo.datetime));
	g_playinfo.date(tm_str);
	memset(tm_str, 0, sizeof(tm_str));
	strftime(tm_str, sizeof(tm_str), "%H:%M:%S", localtime(&photoinfo.datetime));
	g_playinfo.time(tm_str);

	flow::setGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_PHOTO_PLAYINFO, g_playinfo);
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

static void photo_notify_callback(Consumer *consumer, const Topic *topic, const Request *request)
{
	HsvcAvNotifyTopic *notify = (HsvcAvNotifyTopic *)request->data;
	(void)consumer;
	(void)topic;

	if (g_play_session_id == INVALID_SESSION_ID)
		return;
	if (notify->sessionId != g_photo_session_id)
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
	/* A stale first frame posted before AVCreate can make hsvc report the
	 * real one of the next photo as REPLAY. */
	case HSVC_AV_NOTIFY_FIRST_VIDEO_FRAME_SHOWED:
	case HSVC_AV_NOTIFY_REPLAY_FIRST_VIDEO_FRAME_SHOWED:
		action_input_user_event(ACTION_USER_EVENT_FIRST_VIDEO_FRAME_SHOWED);
		break;
	case HSVC_AV_NOTIFY_VIDEO_DECODE_ERR:
		action_input_user_event(ACTION_USER_EVENT_VIDEO_ERR);
		break;
	case HSVC_AV_NOTIFY_OPEN_FILE_FAILED:
	case HSVC_AV_NOTIFY_UNSUPPORT_ALL_VIDEO:
	case HSVC_AV_NOTIFY_UNSUPPORT_VIDEO_TYPE:
		action_input_user_event(ACTION_USER_EVENT_UNSUPPORT_VIDEO);
		break;
	default:
		break;
	}
}

static void photo_music_play_notify_callback(Consumer *consumer, const Topic *topic, const Request *request)
{
	HsvcAvNotifyTopic *notify = (HsvcAvNotifyTopic *)request->data;
	(void)consumer;
	(void)topic;

	if (g_music_session_id == INVALID_SESSION_ID)
		return;
	if (notify->sessionId != g_music_session_id)
		return;
	switch (notify->notifyType) {
	case HSVC_AV_NOTIFY_STATE_EOS:
		action_input_user_event(ACTION_USER_EVENT_STATE_MUSIC_EOS);
		break;
	case HSVC_AV_NOTIFY_OPEN_FILE_FAILED:
	case HSVC_AV_NOTIFY_UNSUPPORT_ALL_AUDIO:
	case HSVC_AV_NOTIFY_UNSUPPORT_AUDIO_TYPE:
		action_input_user_event(ACTION_USER_EVENT_STATE_MUSIC_EOS);
		break;
	default:
		break;
	}
}

static void subscribe_music_notify_topic(bool subscribe)
{
	Topic topic = TOPIC_HSVC_AV_NOTIFY;
	Consumer c1 = { .identity = INVALID_IDENTITY, .Notify = photo_music_play_notify_callback };
	if (subscribe)
		SAMGR_SubscribeTopic(&topic, &c1);
	else
		SAMGR_UnsubscribeTopic(&topic, &c1);
}

static void subscribe_photo_notify_topic(bool subscribe)
{
	Topic topic = TOPIC_HSVC_AV_NOTIFY;
	Consumer c1 = { .identity = INVALID_IDENTITY, .Notify = photo_notify_callback };
	if (subscribe)
		SAMGR_SubscribeTopic(&topic, &c1);
	else
		SAMGR_UnsubscribeTopic(&topic, &c1);
}

static void fmgr_music_list_notify_callback(Consumer *consumer, const Topic *topic, const Request *request)
{
	HsvcFmgrNotifyTopic *notify = (HsvcFmgrNotifyTopic *)request->data;
	(void)consumer;
	(void)topic;

	switch (notify->notifyType) {
	case HSVC_FMGR_NOTIFY_USB_UNMOUNT:
	case HSVC_FMGR_NOTIFY_SD_UNMOUNT:
		g_selected_music_list.clear();
		break;
	default:
		break;
	}
}

static void subscribe_fmgr_music_list_notify_topic(bool subscribe)
{
	Topic topic = TOPIC_HSVC_FMGR_NOTIFY;
	Consumer c1 = { .identity = INVALID_IDENTITY, .Notify = fmgr_music_list_notify_callback };
	if (subscribe)
		SAMGR_SubscribeTopic(&topic, &c1);
	else
		SAMGR_UnsubscribeTopic(&topic, &c1);
}

static void subscribe_fmgr_notify_topic(bool subscribe)
{
	Topic topic = TOPIC_HSVC_FMGR_NOTIFY;
	Consumer c1 = { .identity = INVALID_IDENTITY, .Notify = fmgr_notify_callback };
	if (subscribe)
		SAMGR_SubscribeTopic(&topic, &c1);
	else
		SAMGR_UnsubscribeTopic(&topic, &c1);
}

static void on_close_play_session(int32_t sessionId, void *cookie)
{
	g_play_session_id = INVALID_SESSION_ID;
	/* Just mark invalid if the filelist session is reused from other screen */
	if (g_play_ctrl->is_play_from_filelist_session)
		g_session_id = INVALID_SESSION_ID;
	lv_obj_clean(action_get_obj(WIDGET_ID_IDC_PHOTO_PLAYLIST));
	action_lv_group_delete(&g_vbar_group);
	action_lv_group_delete(&g_info_group);
	action_lv_group_delete(&g_list_group);
	subscribe_fmgr_notify_topic(false);
	delete g_play_ctrl;
	g_play_ctrl = NULL;

	/* resume autosleep timer when no longer play */
	action_operate_public_timer(PUBLIC_TIMER_AUTO_SLEEP, lv_timer_resume);
	printf("[Close session of playctrl]\r\n");
}

static void on_close_session(int32_t sessionId, void *cookie)
{
	g_session_id = INVALID_SESSION_ID;
	printf("[Close session of filelist]\r\n");
}

static void on_close_music_session(int32_t sessionId, void *cookie)
{
	g_music_session_id = INVALID_SESSION_ID;
	subscribe_music_notify_topic(false);
	g_music_list_info_array.clear();
	g_music_play_list.clear();
	if (g_photo_data) {
		::free(g_photo_data);
		g_photo_data = NULL;
	}
	printf("[Close session of music]\r\n");
}

static void on_close_photo_session(int32_t sessionId, void *cookie)
{
	g_photo_session_id = INVALID_SESSION_ID;
	subscribe_photo_notify_topic(false);
	reset_playinfo();
	g_dis_mgr->SetPlayerAspect(g_original_aspect_mode);
	printf("[Close session of photo]\r\n");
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
		auto num = g_fmgr_photo->GetItems(g_play_ctrl->playlist.dir_count, g_play_ctrl->playlist.total, fmgr_items);
		action_update_list_content(WIDGET_ID_IDC_PHOTO_PLAYLIST, g_list_group, fmgr_items,
					   set_playlist_item_content, UpdateListFocusMode::eReserve);
		unsigned int idx = g_play_ctrl->playlist.playing_id - g_play_ctrl->playlist.dir_count;
		lv_obj_t *focus_obj = lv_obj_get_child(action_get_obj(WIDGET_ID_IDC_PHOTO_PLAYLIST), idx);
		if (focus_obj)
			action_lv_group_focus_obj(focus_obj);
	}
}

void action_photo_list_item_on_defocus(void *flowState, lv_event_t *e)
{
	lv_obj_t *obj = (lv_obj_t *)lv_event_get_target(e);
	if (obj) {
		lv_obj_t *label = lv_obj_get_child(obj, 0);
		if (label)
			lv_label_set_long_mode(label, LV_LABEL_LONG_CLIP);
	}
}

void action_photo_list_item_on_focus(void *flowState, lv_event_t *e)
{
	lv_obj_t *obj = (lv_obj_t *)lv_event_get_target(e);
	if (obj) {
		lv_obj_t *label = lv_obj_get_child(obj, 0);
		if (label)
			lv_label_set_long_mode(label, LV_LABEL_LONG_SCROLL_CIRCULAR);
	}
}

#if defined(BR2_PACKAGE_HSVC_AV_ENABLE_PHOTO_PRELOAD)
static int photo_playlist_neighbor_id(int playing_id, bool next)
{
	unsigned int dir_count;
	unsigned int total;

	if (!g_play_ctrl)
		return -1;
	dir_count = g_play_ctrl->playlist.dir_count;
	total = g_play_ctrl->playlist.total;
	if (total <= dir_count + 1)
		return -1;
	if (next) {
		if (playing_id + 1 < (int)total)
			return playing_id + 1;
		return (int)dir_count;
	}
	if (playing_id > (int)dir_count)
		return playing_id - 1;
	return (int)total - 1;
}

static void photo_set_neighbors(void)
{
	int playing_id;
	int next_id;
	int prev_id;
	unsigned int numSubtt = 0;
	char next_path[HSVC_FMGR_MAX_PATH_LEN];
	char prev_path[HSVC_FMGR_MAX_PATH_LEN];
	const char *next_uri = NULL;
	const char *prev_uri = NULL;

	if (!g_photo)
		return;
	if (g_multi_grid_mode != HSVC_PHOTO_GRID_1 || !g_play_ctrl || !g_fmgr_photo) {
		g_photo->SetPhotoNeighbors(NULL, NULL);
		return;
	}

	playing_id = g_play_ctrl->playlist.playing_id;
	next_id = photo_playlist_neighbor_id(playing_id, true);
	prev_id = photo_playlist_neighbor_id(playing_id, false);
	next_path[0] = '\0';
	prev_path[0] = '\0';
	if (next_id >= 0 && g_fmgr_photo->GetItemFullPath((unsigned int)next_id, numSubtt, next_path) == 0 &&
	    next_path[0] != '\0') {
		next_uri = next_path;
	}
	if (prev_id >= 0 && prev_id == next_id) {
		prev_uri = next_uri;
	} else if (prev_id >= 0 &&
		   g_fmgr_photo->GetItemFullPath((unsigned int)prev_id, numSubtt, prev_path) == 0 &&
		   prev_path[0] != '\0') {
		prev_uri = prev_path;
	}
	g_photo->SetPhotoNeighbors(prev_uri, next_uri);
}
#else
static void photo_set_neighbors(void)
{
}
#endif

static void get_full_path_and_start_play(void)
{
	bool swipe_effect = g_swipe_effect_once;
	HsvcPhotoEffectType swipe_type = g_swipe_effect_type;
	/* Interactive swipe blocks the player until FinishPhotoSwipe(), which is
	 * only sent on RELEASED; never enable it without a finger down. */
	bool swipe_interactive = swipe_effect && g_multi_grid_mode == HSVC_PHOTO_GRID_1 && g_photo_swipe_down;

	g_swipe_effect_once = false;
	stop_decode_error_timer_and_hide_msg();
	auto itemId = g_play_ctrl->playlist.playing_id;
	unsigned int numSubtt = 0;
	if (g_fmgr_photo->GetItemFullPath(itemId, numSubtt, g_play_ctrl->full_path))
		return;
	bool different_file = g_play_ctrl->playlist.file_path() == nullptr ||
			      std::strcmp(g_play_ctrl->playlist.file_path(), g_play_ctrl->full_path);
	g_play_ctrl->playlist.file_path(g_play_ctrl->full_path);

	if (different_file)
		g_dis_mgr->ResetPlayerZoom();
	g_playinfo.zoom_state(0);
	flow::setGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_PHOTO_PLAYINFO, g_playinfo);

	g_photo->SetEffect(swipe_effect ? swipe_type : g_effect_type);
	if (swipe_interactive)
		g_photo->SetPhotoSwipeInteractive(true);

	/* Update the playing uri before announcing neighbours. Otherwise the
	 * preload cache drops the photo that was just decoded for this swipe. */
	if (g_photo->Create(g_play_ctrl->playlist.file_path(), 0, NULL, NULL, HSVC_AV_TYPE_PHOTO) == 0) {
		photo_set_neighbors();
		g_photo->Play();
	}
	if (swipe_interactive)
		g_photo_swipe_started = true;
}

static void update_playlist_and_start_play(void)
{
	if (g_play_ctrl->is_play_from_filelist_session) {
		g_fmgr_photo->GetListInfo(g_play_ctrl->playlist.dir_count, g_play_ctrl->playlist.total);
		if (g_play_ctrl->playlist.total == g_play_ctrl->playlist.dir_count || !g_play_ctrl->playlist.total)
			return;
		update_playlist();
		get_full_path_and_start_play();
	} else {
		/* play a file first */
		if (g_play_ctrl->is_play_from_file) {
			g_play_ctrl->playlist.file_path(g_play_ctrl->file_path());
			g_play_ctrl->playlist.playing_id = g_play_ctrl->playlist.select_id = 0;
			g_play_ctrl->playlist.total = 1;
			g_play_ctrl->playlist.dir_count = 0;
			get_full_path_and_start_play();
		}
		/* and then update playlist from specified dir*/
		if (g_play_ctrl->is_play_from_dir) {
			/* and then update playlist from specified dir */
			g_fmgr_photo->NewFileList(g_play_ctrl->dir_path(), g_play_ctrl->playlist.dir_count,
						  g_play_ctrl->playlist.total);
			if (g_play_ctrl->playlist.total == g_play_ctrl->playlist.dir_count ||
			    !g_play_ctrl->playlist.total)
				return;
			update_playlist();
			if (!g_play_ctrl->is_play_from_file) {
				get_full_path_and_start_play();
			}
		}
	}
}

static inline void update_music_list_select_state(void)
{
	std::string curdir = g_photo_data->musiclist_curdir;
	curdir += '/';
	// step the return item
	int index = 1;
	FOR_EACH_ITEM_OF_LIST_IDC_PHOTO_MUSIC_LIST_IN_SCREEN_IDD_PHOTO(obj, index) {
		std::string full_file_name = curdir + g_play_ctrl->fmgr_items.at(index).name;
		auto it = g_selected_music_list.find(full_file_name);
		set_lv_checkbox_checked(obj, it != g_selected_music_list.end());
	}
}

static inline void clear_music_list_select_state(void)
{
	int index = 0;
	FOR_EACH_ITEM_OF_LIST_IDC_PHOTO_MUSIC_LIST_IN_SCREEN_IDD_PHOTO(obj, index) {
		set_lv_checkbox_checked(obj, false);
	}
}

static void set_music_list_item_content(lv_obj_t *obj_item, const HsvcFmgrItem &fmgr_item)
{
	uint32_t i = (uint32_t)lv_obj_get_user_data(obj_item);
	lv_obj_t *label = lv_obj_get_child(obj_item, 0);
	if (label) {
		if (fmgr_item.type == HSVC_FMGR_FILE_TYPE_DIR) {
			char name[sizeof(ICON_FOLDER) + sizeof(fmgr_item.name)];
			snprintf(name, sizeof(name), "%s%s", ICON_FOLDER, fmgr_item.name);
			lv_label_set_text(label, name);
		} else {
			lv_label_set_text(label, fmgr_item.name);
		}
	}
}

static void update_music_list(void)
{
	std::vector<HsvcFmgrItem> &fmgr_items = g_play_ctrl->fmgr_items;
	auto num = g_fmgr_music->GetItems(0, g_photo_data->musiclist.total, fmgr_items);

	// insert the return item to the head
	HsvcFmgrItem return_item = { 0 };
	return_item.type = HSVC_FMGR_FILE_TYPE_DIR;
	strcpy(return_item.name, "..");
	fmgr_items.insert(fmgr_items.begin(), return_item);

	action_update_list_content(WIDGET_ID_IDC_PHOTO_MUSIC_LIST, g_music_list_group, fmgr_items,
		set_music_list_item_content, UpdateListFocusMode::eReserve);
}

static void new_musiclist(const char *dir)
{
	printf("[new musiclist from %s]\r\n", dir);
	unsigned int dirCount;
	g_fmgr_music->NewFileList(dir, dirCount, g_photo_data->musiclist.total);
	// add return entry
	++g_photo_data->musiclist.total;
	update_music_list();
	update_music_list_select_state();
	lv_obj_t *obj_focus = lv_obj_get_child(action_get_obj(WIDGET_ID_IDC_PHOTO_MUSIC_LIST),
		g_photo_data->musiclist.select_id);
	if (obj_focus)
		action_lv_group_focus_obj(obj_focus);
}

static inline void music_list_open_session(void)
{
	g_fmgr_music->SetParams(HSVC_FMGR_FILE_TYPE_MUSIC | HSVC_FMGR_FILE_TYPE_DIR, false);
	g_fmgr_music->OpenSession(g_music_session_id);
	g_photo_data->musiclist_curdir[0] = '\0';
	strcat(g_photo_data->musiclist_curdir, "/media");
	new_musiclist(g_photo_data->musiclist_curdir);
}

static void __action_on_screen_load_main(const ScreenArgs &args, void *flowState, lv_event_t *e)
{
	clear_music_list_select_state();
	if (!g_fmgr_photo)
		g_fmgr_photo = new HSVC::FmgrApi();
	if (!g_fmgr_music)
		g_fmgr_music = new HSVC::FmgrApi();
	if (!g_music)
		g_music = new HSVC::AvApi();
	if (!g_photo)
		g_photo = new HSVC::AvApi();
	if (!g_dis_mgr)
		g_dis_mgr = new HSVC::DisMgrApi();
	if (g_play_session_id == INVALID_SESSION_ID) {
		g_play_ctrl = new PlayCtrl;
		if (!g_play_ctrl)
			return;
		g_play_session_id = SAMGR_CreateSession("playctrl");
		action_register_session(g_play_session_id);
		subscribe_fmgr_notify_topic(true);
		Binder binder = { on_close_play_session, NULL };
		SAMGR_AddSessionBinder(g_play_session_id, &binder, NULL);
		/* pause autosleep timer when play photo */
		action_operate_public_timer(PUBLIC_TIMER_AUTO_SLEEP, lv_timer_pause);
	}
	if (!g_is_fmgr_music_list_subscribed) {
		subscribe_fmgr_music_list_notify_topic(true);
		g_is_fmgr_music_list_subscribed = true;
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

	if (g_music_session_id == INVALID_SESSION_ID) {
		g_music_session_id = SAMGR_CreateSession("musicplay");
		action_register_session(g_music_session_id);
		g_photo_data = (photo_session_data *)::malloc(sizeof(photo_session_data));
		if (!g_photo_data)
			return;
		memset(g_photo_data, 0, sizeof(photo_session_data));
		g_photo_data->musiclist.is_root = true;
		subscribe_music_notify_topic(true);
		Binder binder = { on_close_music_session, NULL };
		SAMGR_AddSessionBinder(g_music_session_id, &binder, NULL);
	}

	if (g_photo_session_id == INVALID_SESSION_ID) {
		g_photo_session_id = SAMGR_CreateSession("photoplay");
		action_register_session(g_photo_session_id);
		subscribe_photo_notify_topic(true);
		Binder binder = { on_close_photo_session, NULL };
		SAMGR_AddSessionBinder(g_photo_session_id, &binder, NULL);
		g_original_aspect_mode = g_dis_mgr->GetPlayerAspect();
		/*
		 * Follow the system display window (4:3/16:9). Forcing 16:9 here
		 * makes DisplayMgr SetPlayerZoom letterbox a 4:3 window to 16:9
		 * on UI+picture flip, until the next photo remaps the original dst.
		 */
		g_dis_mgr->SetPlayerAspect(HSVC_DIS_TV_AUTO);
		g_dis_mgr->ResetPlayerZoom();
	}

	g_fmgr_photo->SetParams(g_play_ctrl->type_filter, g_play_ctrl->recursive);
	g_fmgr_photo->OpenSession(g_session_id);

	HsvcAvSetPlayerArgsReq req;
	req = HSVC_AV_SET_PLAYER_ARGS_REQ_DEFAULT_INITER;
	req.closeVp = 0;
	req.playAttachedFile = 0;
	req.backstagePlay = 1;
	req.multiSrc = MULTI_DIS_MP1;
	req.disableAudio = false;
	req.disableVideo = true;
	g_music->OpenSession(g_music_session_id, req);

	HsvcZoomInfo zoomInfo;
	g_dis_mgr->GetSystemZoom(zoomInfo);

	req = HSVC_AV_SET_PLAYER_ARGS_REQ_DEFAULT_INITER;
	req.closeVp = 0;
	req.previewEnable = true;
	req.disableAudio = true;
	req.disableVideo = false;
	req.srcArea.x=zoomInfo.srcRect.x;
	req.srcArea.y=zoomInfo.srcRect.y;
	req.srcArea.w=zoomInfo.srcRect.w;
	req.srcArea.h=zoomInfo.srcRect.h;

	req.dstArea.x=zoomInfo.dstRect.x;
	req.dstArea.y=zoomInfo.dstRect.y;
	req.dstArea.w=zoomInfo.dstRect.w;
	req.dstArea.h=zoomInfo.dstRect.h;
	req.multiSrc = MULTI_DIS_MP1;

	g_photo->OpenSession(g_photo_session_id, req);
	g_photo->SetDisplayMode(g_dis_mode);
	g_photo->SetEffect(g_effect_type);
	g_photo->SetMultiGridMode(g_multi_grid_mode);

	update_playlist();
	bool is_new_playback_request = g_play_ctrl->is_play_from_file || g_play_ctrl->is_play_from_dir;
	bool has_current_file = g_play_ctrl->playlist.file_path() != nullptr;
	if (!g_playinfo.playing() && (!has_current_file || is_new_playback_request))
		update_playlist_and_start_play();

	music_list_open_session();

	g_playinfo.in_photo_flag(true);
	flow::setGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_PHOTO_PLAYINFO, g_playinfo);
	photo_swipe_bind(flowState);
}

void action_photo_on_screen_load(void *flowState, lv_event_t *e)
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
	} else if (key == HVK_ESCAPE) {
		hide_vbar(true);
		g_group = action_input_set_group(g_photo_group);
		action_lv_group_focus(WIDGET_ID_IDC_PHOTO);
	}
}

static void __action_info_on_key(void *flowState, lv_event_t *e)
{
	uint32_t key = action_key_event_get_key(e);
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

static const HsvcDisZoomMoveDirect rotate_dir_map[HSVC_AV_ROTATE_TYPE_270+1][HSVC_DIS_ZOOM_MOVE_RIGHT+1] = {
	{   HSVC_DIS_ZOOM_MOVE_UP,  HSVC_DIS_ZOOM_MOVE_DOWN,  HSVC_DIS_ZOOM_MOVE_LEFT, HSVC_DIS_ZOOM_MOVE_RIGHT},
	{HSVC_DIS_ZOOM_MOVE_RIGHT,  HSVC_DIS_ZOOM_MOVE_LEFT,    HSVC_DIS_ZOOM_MOVE_UP,  HSVC_DIS_ZOOM_MOVE_DOWN},
	{ HSVC_DIS_ZOOM_MOVE_DOWN,    HSVC_DIS_ZOOM_MOVE_UP, HSVC_DIS_ZOOM_MOVE_RIGHT,  HSVC_DIS_ZOOM_MOVE_LEFT},
	{ HSVC_DIS_ZOOM_MOVE_LEFT, HSVC_DIS_ZOOM_MOVE_RIGHT,  HSVC_DIS_ZOOM_MOVE_DOWN,    HSVC_DIS_ZOOM_MOVE_UP},
};

static inline HsvcDisZoomMoveDirect move_direct_remap(HsvcAvRotateType rot, HsvcDisZoomMoveDirect dir)
{
	return rotate_dir_map[rot][dir];
}

static void zoom_move(unsigned int dir)
{
	g_dis_mgr->PlayerZoomMove(move_direct_remap(static_cast<HsvcAvRotateType>(g_play_ctrl->rotate_type)
		, static_cast<HsvcDisZoomMoveDirect>(dir)));
	g_group = action_input_set_group(g_zoom_move_group);
	action_lv_group_focus(g_zoom_move_objs[dir]);
}

static void __action_zoom_move_on_key(void *flowState, lv_event_t *e)
{
	uint32_t key = action_key_event_get_key(e);
	if (key == HVK_UP) {
		zoom_move(HSVC_DIS_ZOOM_MOVE_UP);
	} else if (key == HVK_DOWN) {
		zoom_move(HSVC_DIS_ZOOM_MOVE_DOWN);
	} else if (key == HVK_LEFT) {
		zoom_move(HSVC_DIS_ZOOM_MOVE_LEFT);
	} else if (key == HVK_RIGHT) {
		zoom_move(HSVC_DIS_ZOOM_MOVE_RIGHT);
	} else if (key == HVK_ESCAPE) {
		hide_move(true);
		hide_vbar(false);
		g_group = action_input_set_group(g_vbar_group);
	}
}

static void music_list_on_return(void *flowState, lv_event_t *e)
{
	clear_music_list_select_state();
	if (g_photo_data->musiclist.is_root)
		return;
	g_photo_data->musiclist = g_music_list_info_array.back();
	g_music_list_info_array.pop_back();

	// get parent dir
	char *lastSlash = strrchr(g_photo_data->musiclist_curdir, '/');
	if (lastSlash)
		*lastSlash = '\0';
	new_musiclist(g_photo_data->musiclist_curdir);
}

static void music_list_enter_dir(int item_id)
{
	clear_music_list_select_state();
	g_music_list_info_array.push_back(g_photo_data->musiclist);
	g_photo_data->musiclist.is_root = false;
	g_photo_data->musiclist.select_id = 0;
	g_photo_data->musiclist.total = 0;

	unsigned int numSubtt;
	g_fmgr_music->GetItemFullPath(item_id, numSubtt, g_photo_data->musiclist_curdir);
	new_musiclist(g_photo_data->musiclist_curdir);
}

static void __action_music_list_on_key(void *flowState, lv_event_t *e)
{
	uint32_t key = action_key_event_get_key(e);
	unsigned int index = (unsigned int)lv_event_get_user_data(e);
	if (key == HVK_UP) {
		action_lv_group_focus_prev(g_group);
	} else if (key == HVK_DOWN) {
		action_lv_group_focus_next(g_group);
	} else if (key == HVK_LEFT) {
		music_list_on_return(flowState, e);
	} else if (key == HVK_RIGHT) {
		std::vector<HsvcFmgrItem> &fmgr_items = g_play_ctrl->fmgr_items;
		if (strcmp(fmgr_items.at(index).name, "..") == 0)
			music_list_on_return(flowState, e);
		else if (fmgr_items.at(index).type == HSVC_FMGR_FILE_TYPE_DIR)
			// index-1 is used to subtract the return entry to get the real id
			music_list_enter_dir(index - 1);
	} else if (key == HVK_ESCAPE) {
		hide_music_list(true);
		hide_vbar(false);
		g_group = action_input_set_group(g_vbar_group);
	}
}

static void change_screen_to_idd_filelist(void *flowState, lv_event_t *e)
{
	action_set_screen_load_args(WIDGET_ID_IDD_FILELIST, ScreenArgs("start-id", g_play_ctrl->playlist.playing_id));
	action_push_screen(SCREEN_ID_IDD_FILELIST, LV_SCR_LOAD_ANIM_NONE, 0, 0);
}

typedef enum RepeatMode {
	REPEAT_MODE_LIST_REPEAT = 0,
	REPEAT_MODE_SINGLE_REPEAT,
} RepeatMode;

static void __action_play_prev(void *flowState, lv_event_t *e, bool ignore_cyclical_mode)
{
	RepeatMode repeat_mode = (RepeatMode)g_playinfo.repeat_mode();
	if (ignore_cyclical_mode)
		repeat_mode = REPEAT_MODE_LIST_REPEAT;
	switch (repeat_mode) {
	case REPEAT_MODE_LIST_REPEAT: {
		/* play the next file and loop back at the list end */
		if (g_play_ctrl->playlist.playing_id > g_play_ctrl->playlist.dir_count) {
			g_play_ctrl->playlist.select_id = g_play_ctrl->playlist.playing_id =
				g_play_ctrl->playlist.playing_id - 1;
		} else {
			g_play_ctrl->playlist.select_id = g_play_ctrl->playlist.playing_id =
				g_play_ctrl->playlist.total - 1;
		}
		if (g_play_ctrl->is_list_visible) {
			action_lv_group_focus_prev(g_list_group);
		}
	} break;
	case REPEAT_MODE_SINGLE_REPEAT:
		/* re-play the file */
		break;
	}
	get_full_path_and_start_play();
}

static void __action_play_next(void *flowState, lv_event_t *e, bool ignore_cyclical_mode)
{
	RepeatMode repeat_mode = (RepeatMode)g_playinfo.repeat_mode();
	if (ignore_cyclical_mode)
		repeat_mode = REPEAT_MODE_LIST_REPEAT;
	switch (repeat_mode) {
	case REPEAT_MODE_LIST_REPEAT: {
		/* play the next file and loop back at the list end */
		if (g_play_ctrl->playlist.playing_id + 1 < g_play_ctrl->playlist.total) {
			g_play_ctrl->playlist.select_id = g_play_ctrl->playlist.playing_id =
				g_play_ctrl->playlist.playing_id + 1;
		} else {
			g_play_ctrl->playlist.select_id = g_play_ctrl->playlist.playing_id =
				g_play_ctrl->playlist.dir_count;
		}
		if (g_play_ctrl->is_list_visible) {
			action_lv_group_focus_next(g_list_group);
		}
	} break;
	case REPEAT_MODE_SINGLE_REPEAT:
		/* re-play the file */
		break;
	}
	get_full_path_and_start_play();
}

static void photo_swipe_revert_playlist(void)
{
	unsigned int numSubtt = 0;

	if (!g_play_ctrl || !g_fmgr_photo)
		return;
	g_play_ctrl->playlist.select_id = g_play_ctrl->playlist.playing_id = g_photo_swipe_origin_id;
	if (!g_fmgr_photo->GetItemFullPath(g_photo_swipe_origin_id, numSubtt, g_play_ctrl->full_path))
		g_play_ctrl->playlist.file_path(g_play_ctrl->full_path);
	if (g_play_ctrl->is_list_visible) {
		if (g_photo_swipe_went_next)
			action_lv_group_focus_prev(g_list_group);
		else
			action_lv_group_focus_next(g_list_group);
	}
	/* The swipe target was already announced as playing; restore the neighbours
	 * of the photo that stays on screen so the next swipe still hits the cache.
	 */
	photo_set_neighbors();
}

static void photo_swipe_unbind(void)
{
	lv_obj_t *scr = action_get_obj(WIDGET_ID_IDD_PHOTO);

	if (g_photo_swipe_started && g_photo) {
#if defined(BR2_PACKAGE_HSVC_AV_ENABLE_PHOTO_PRELOAD)
		photo_swipe_revert_playlist();
		g_photo->FinishPhotoSwipe(false);
#else
		g_photo->FinishPhotoSwipe(false);
		photo_swipe_revert_playlist();
#endif
		g_photo->SetPhotoSwipeInteractive(false);
	}
	g_photo_swipe_down = false;
	g_photo_swipe_armed = false;
	g_photo_swipe_started = false;
	g_photo_swipe_pending = 0;
	g_swipe_effect_once = false;
	if (!scr)
		return;
	while (lv_obj_remove_event_cb(scr, photo_on_swipe_event))
		;
}

static void photo_swipe_bind(void *flowState)
{
	lv_obj_t *scr = action_get_obj(WIDGET_ID_IDD_PHOTO);

	if (!scr)
		return;
	photo_swipe_unbind();
	lv_obj_add_event_cb(scr, photo_on_swipe_event, LV_EVENT_PRESSED, flowState);
	lv_obj_add_event_cb(scr, photo_on_swipe_event, LV_EVENT_PRESSING, flowState);
	lv_obj_add_event_cb(scr, photo_on_swipe_event, LV_EVENT_RELEASED, flowState);
}

static int photo_swipe_screen_width(lv_indev_t *indev)
{
	int width = 0;
#if LVGL_VERSION_MAJOR >= 9
	lv_display_t *disp = indev ? lv_indev_get_display(indev) : NULL;
	if (!disp)
		disp = lv_display_get_default();
	if (disp)
		width = lv_display_get_horizontal_resolution(disp);
#else
	lv_disp_t *disp = NULL;
	if (indev && indev->driver)
		disp = indev->driver->disp;
	if (!disp)
		disp = lv_disp_get_default();
	if (disp)
		width = lv_disp_get_hor_res(disp);
#endif
	return width > 1 ? width : 1920;
}

static int photo_swipe_percent_from_x(lv_coord_t x)
{
	int width = g_photo_swipe_screen_w > 1 ? g_photo_swipe_screen_w : photo_swipe_screen_width(NULL);
	int max_x = width > 1 ? width - 1 : 1;
	int clamped = x;
	int span = 100 - 2 * PHOTO_SWIPE_EDGE_PERCENT;
	int t;
	int percent;

	if (clamped < 0)
		clamped = 0;
	if (clamped > max_x)
		clamped = max_x;
	/* Next (swipe left): left edge 90%, center 50%, right edge 10%. Prev is mirrored. */
	if (g_photo_swipe_went_next)
		t = (max_x - clamped) * 1000 / max_x;
	else
		t = clamped * 1000 / max_x;
	percent = PHOTO_SWIPE_EDGE_PERCENT + (t * span) / 1000;
	if (percent < PHOTO_SWIPE_EDGE_PERCENT)
		percent = PHOTO_SWIPE_EDGE_PERCENT;
	if (percent > 100 - PHOTO_SWIPE_EDGE_PERCENT)
		percent = 100 - PHOTO_SWIPE_EDGE_PERCENT;
	return percent;
}

static void photo_swipe_note_dir(lv_coord_t x)
{
	lv_coord_t d = x - g_photo_swipe_last_x;

	if (LV_ABS(d) >= PHOTO_SWIPE_DIR_DEADZONE) {
		g_photo_swipe_last_dir = d > 0 ? 1 : -1;
		g_photo_swipe_last_x = x;
	}
}

static void photo_swipe_send_progress(lv_coord_t x)
{
	int percent;

	if (!g_photo || !g_photo_swipe_started)
		return;
	percent = photo_swipe_percent_from_x(x);
	if (percent == g_photo_swipe_last_percent)
		return;
	g_photo_swipe_last_percent = percent;
	g_photo->SetPhotoSwipeProgress(percent);
}

static void photo_swipe_queue_step(int step)
{
	if (LV_ABS(g_photo_swipe_pending) >= PHOTO_SWIPE_PENDING_MAX)
		return;
	g_photo_swipe_pending += step;
}

static void photo_swipe_try_switch(void *flowState, lv_event_t *e, lv_coord_t x, lv_coord_t y)
{
	lv_coord_t dx;
	lv_coord_t dy;
	int step;

	if (!g_photo_swipe_down)
		return;

	photo_swipe_note_dir(x);
	if (g_photo_swipe_armed) {
		photo_swipe_send_progress(x);
		return;
	}

	dx = x - g_photo_swipe_x;
	dy = y - g_photo_swipe_y;
	if (LV_ABS(dx) < PHOTO_SWIPE_THRESHOLD || LV_ABS(dx) <= LV_ABS(dy))
		return;

	step = dx < 0 ? 1 : -1;
	{
		bool going_next = !g_playback_direction_is_backward;

		if (g_photo_swipe_pending != 0)
			going_next = g_photo_swipe_pending > 0;
		/*
		 * Same direction waits for the current photo. Reverse drops the queue
		 * and starts now, so this decode may be interrupted.
		 */
		if ((step > 0) != going_next) {
			g_photo_swipe_pending = 0;
		} else if (g_photo->PhotoForegroundDecoding() > 0) {
			g_skip_one_click = true;
			g_photo_swipe_armed = true;
			photo_swipe_queue_step(step);
			return;
		}
	}

	g_skip_one_click = true;
	g_photo_swipe_armed = true;
	g_photo_swipe_origin_id = g_play_ctrl->playlist.playing_id;
	g_photo_swipe_went_next = dx < 0;
	g_photo_swipe_last_dir = dx < 0 ? -1 : 1;
	g_photo_swipe_last_x = x;
	g_photo_swipe_last_percent = -1;
	g_swipe_effect_once = true;
	if (g_photo_swipe_went_next) {
		g_playback_direction_is_backward = false;
		g_swipe_effect_type = hsvc_av_photo_switch_effect_next();
		__action_play_next(flowState, e, true);
	} else {
		g_playback_direction_is_backward = true;
		g_swipe_effect_type = hsvc_av_photo_switch_effect_prev();
		__action_play_prev(flowState, e, true);
	}
	if (g_photo_swipe_started)
		photo_swipe_send_progress(x);
}

static void photo_on_swipe_event(lv_event_t *e)
{
	lv_indev_t *indev = lv_indev_get_act();
	lv_point_t p;
	lv_event_code_t code;
	void *flowState;

	if (!e || !g_play_ctrl || !g_photo || !indev)
		return;

	code = lv_event_get_code(e);
	flowState = lv_event_get_user_data(e);
	lv_indev_get_point(indev, &p);
	if (code == LV_EVENT_PRESSED) {
		g_photo_swipe_down = true;
		g_photo_swipe_armed = false;
		g_photo_swipe_x = p.x;
		g_photo_swipe_y = p.y;
		g_photo_swipe_last_x = p.x;
		g_photo_swipe_last_dir = 0;
		g_photo_swipe_last_percent = -1;
		g_photo_swipe_screen_w = photo_swipe_screen_width(indev);
		return;
	}
	if (code == LV_EVENT_PRESSING) {
		photo_swipe_try_switch(flowState, e, p.x, p.y);
		return;
	}
	if (code != LV_EVENT_RELEASED || !g_photo_swipe_down)
		return;

	photo_swipe_try_switch(flowState, e, p.x, p.y);
	if (g_photo_swipe_started) {
		int original_dir = g_photo_swipe_went_next ? -1 : 1;
		bool commit = g_photo_swipe_last_dir == original_dir;

		if (g_photo_swipe_last_dir == 0)
			commit = true;
#if defined(BR2_PACKAGE_HSVC_AV_ENABLE_PHOTO_PRELOAD)
		if (!commit)
			photo_swipe_revert_playlist();
		g_photo->FinishPhotoSwipe(commit);
#else
		g_photo->FinishPhotoSwipe(commit);
		if (!commit)
			photo_swipe_revert_playlist();
#endif
		g_photo->SetPhotoSwipeInteractive(false);
		g_photo_swipe_started = false;
	}
	g_photo_swipe_down = false;
	g_photo_swipe_armed = false;
}

static void music_start_play()
{
	if (g_play_session_id == INVALID_SESSION_ID)
		return;
	std::string file_path = g_music_play_list.get_next_music();
	printf("start play music: %s\r\n", file_path.c_str());
	g_music->CreateAndPlay(file_path.c_str(), 0, NULL, NULL, HSVC_AV_TYPE_MUSIC);
	printf("session id: %ld, play music from \"%s\"\r\n", g_music_session_id, file_path.c_str());
}

void action_photo_on_key(void *flowState, lv_event_t *e)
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
		if (g_decode_error_timer)
			return;
		if (g_playback_direction_is_backward)
			__action_play_prev(flowState, e, false);
		else
			__action_play_next(flowState, e, false);
	} else if (key == ACTION_USER_EVENT_STATE_PLAYING) {
		g_playinfo.playing(true);
		flow::setGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_PHOTO_PLAYINFO, g_playinfo);
	} else if (key == ACTION_USER_EVENT_STATE_PAUSED) {
		g_playinfo.playing(false);
		flow::setGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_PHOTO_PLAYINFO, g_playinfo);
	} else if (key == ACTION_USER_EVENT_FIRST_VIDEO_FRAME_SHOWED) {
		/* Notifications carry no photo id: if the current play has not shown
		 * its first frame yet, this one belongs to a play that was replaced. */
		if (g_photo->PhotoForegroundDecoding() > 0)
			return;
		update_info_items(true);
		if (g_photo_swipe_pending == 0) {
			g_playback_direction_is_backward = false;
		} else {
			bool play_next = g_photo_swipe_pending > 0;

			g_photo_swipe_pending += play_next ? -1 : 1;
			g_playback_direction_is_backward = !play_next;
			if (g_photo_swipe_down) {
				g_photo_swipe_origin_id = g_play_ctrl->playlist.playing_id;
				g_photo_swipe_went_next = play_next;
				g_photo_swipe_last_percent = -1;
			}
			g_swipe_effect_once = true;
			g_swipe_effect_type = play_next ? hsvc_av_photo_switch_effect_next() :
							      hsvc_av_photo_switch_effect_prev();
			if (play_next)
				__action_play_next(flowState, e, true);
			else
				__action_play_prev(flowState, e, true);
		}
	} else if (key == ACTION_USER_EVENT_STATE_MUSIC_EOS) {
		if (g_selected_music_list.size())
			music_start_play();
		else {
			g_photo_data->music_playing = false;
			g_playinfo.music_playing(g_photo_data->music_playing);
			flow::setGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_PHOTO_PLAYINFO, g_playinfo);
		}
	} else if (key == ACTION_USER_EVENT_UNSUPPORT_VIDEO || key == ACTION_USER_EVENT_VIDEO_ERR) {
		reset_playinfo_partially();
		g_playinfo.name(action_string_get_filename(g_play_ctrl->playlist.file_path()));
		g_playinfo.playing(false);
		g_photo->Stop({.closeVp = 1, .fillBlack = 0});
		flow::setGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_PHOTO_PLAYINFO, g_playinfo);
		start_decode_error_timer();
	} else if (g_group == g_vbar_group) {
		return __action_vbar_on_key(flowState, e);
	} else if (g_group == g_info_group) {
		return __action_info_on_key(flowState, e);
	} else if (g_group == g_list_group) {
		return __action_list_on_key(flowState, e);
	} else if (g_group == g_zoom_move_group) {
		return __action_zoom_move_on_key(flowState, e);
	} else if (g_group == g_music_list_group) {
		return __action_music_list_on_key(flowState, e);
	} else if (key == HVK_ESCAPE && g_group == g_photo_group) {
		if (g_decode_error_timer != NULL) {
			lv_timer_del(g_decode_error_timer);
			g_decode_error_timer = NULL;
    	}
		change_screen_to_idd_filelist(flowState, e);
	} else {
		g_skip_one_click = (key == HVK_ENTER);
		g_group = action_input_set_group(g_vbar_group);
	}
}

static void __action_playpause(void *flowState, lv_event_t *e)
{
	bool playing = g_playinfo.playing();
	if (playing)
		g_photo->Pause();
	else
		g_photo->Resume();
	g_playinfo.playing(!playing);
	flow::setGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_PHOTO_PLAYINFO, g_playinfo);
}

static inline PhotoZoomSize zoom_in_size_next(PhotoZoomSize prev)
{
	return PhotoZoomSize(prev < PHOTO_ZOOM_INSIZE_3 ? prev + 1 : 0);
}

static inline PhotoZoomSize zoom_out_size_next(PhotoZoomSize prev)
{
	return PhotoZoomSize(prev > PHOTO_ZOOM_OUTSIZE_3 ? prev - 1 : 0);
}

static void __action_zoomin(void *flowState, lv_event_t *e)
{
	bool playing = g_playinfo.playing();
	if (playing)
		__action_playpause(flowState, e);
	int32_t zoom_size = g_playinfo.zoom_state();
	zoom_size = static_cast<int32_t>(zoom_in_size_next(PhotoZoomSize(zoom_size)));
	g_dis_mgr->SetPlayerZoom(map_zoom_size_to_factor(PhotoZoomSize(zoom_size)));
	g_playinfo.zoom_state(zoom_size);
	flow::setGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_PHOTO_PLAYINFO, g_playinfo);
}

static void __action_zoomout(void *flowState, lv_event_t *e)
{
	bool playing = g_playinfo.playing();
	if (playing)
		__action_playpause(flowState, e);
	int32_t zoom_size = g_playinfo.zoom_state();
	zoom_size = static_cast<int32_t>(zoom_out_size_next(PhotoZoomSize(zoom_size)));
	g_dis_mgr->SetPlayerZoom(map_zoom_size_to_factor(PhotoZoomSize(zoom_size)));
	g_playinfo.zoom_state(zoom_size);
	flow::setGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_PHOTO_PLAYINFO, g_playinfo);
}

static void __action_clockwise(void *flowState, lv_event_t *e)
{
	bool playing = g_playinfo.playing();
	if (playing)
		__action_playpause(flowState, e);
	g_photo->PhotoClockwise();
	g_playinfo.zoom_state(PHOTO_ZOOM_NORMAL);
}

static void __action_anticlockwise(void *flowState, lv_event_t *e)
{
	bool playing = g_playinfo.playing();
	if (playing)
		__action_playpause(flowState, e);
	g_photo->PhotoAntiClockwise();
	g_playinfo.zoom_state(PHOTO_ZOOM_NORMAL);
}

static void zoom_move_init(void)
{
	int rotate_type = g_photo->GetRotateType();
	if (rotate_type < 0)
		rotate_type = HSVC_AV_ROTATE_TYPE_0;
	g_play_ctrl->rotate_type = rotate_type;
}

static void music_stop()
{
	g_music->Stop();
	g_music_play_list.clear();
}

static void __action_music_open_close(void *flowState, lv_event_t *e)
{
	if (g_photo_data->music_playing) {
		g_photo_data->music_playing = !g_photo_data->music_playing;
		music_stop();
	} else {
		if (g_selected_music_list.size()) {
			g_photo_data->music_playing = !g_photo_data->music_playing;
			g_music_play_list.update_music_list(g_selected_music_list);
			music_start_play();
		}
	}
	g_playinfo.music_playing(g_photo_data->music_playing);
	flow::setGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_PHOTO_PLAYINFO, g_playinfo);
}

static void __action_set_photo_effect(void *flowState, lv_event_t *e)
{
	g_photo->SetEffect((HsvcPhotoEffectType)g_playinfo.effect());
}

static void __action_set_photo_display_mode(void *flowState, lv_event_t *e)
{
	g_photo->SetDisplayMode((HsvcPhotoDisplayMode)g_playinfo.dis_mode());
}

static void __action_set_photo_multi_grid(void *flowState, lv_event_t *e)
{
	g_photo->SetMultiGridMode((HsvcPhotoMultiGridMode)g_playinfo.multi_grid());
}

static void __action_vbar_on_click(void *flowState, lv_event_t *e)
{
	int id = FLOW_USER_DATA_ID(e->user_data);
	int group = FLOW_USER_DATA_EXTRA(e->user_data);

	g_group = action_input_set_group(g_vbar_group);
	action_lv_group_focus(id);

	switch (id) {
	case WIDGET_ID_IDC_PHOTO_BAR_PLAYPAUSE:
		__action_playpause(flowState, e);
		break;
	case WIDGET_ID_IDC_PHOTO_BAR_CLOCKWISE:
		__action_clockwise(flowState, e);
		break;
	case WIDGET_ID_IDC_PHOTO_BAR_ANTICLOCKWISE:
		__action_anticlockwise(flowState, e);
		break;
	case WIDGET_ID_IDC_PHOTO_BAR_PREV:
		g_playback_direction_is_backward = true;
		__action_play_prev(flowState, e, true);
		break;
	case WIDGET_ID_IDC_PHOTO_BAR_NEXT:
		__action_play_next(flowState, e, true);
		break;
	case WIDGET_ID_IDC_PHOTO_BAR_STOP:
		change_screen_to_idd_filelist(flowState, e);
		break;
	case WIDGET_ID_IDC_PHOTO_BAR_REPEAT: {
		int repeat = g_playinfo.repeat_mode();
		repeat = (repeat + 1) % 2;
		g_playinfo.repeat_mode(repeat);
		flow::setGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_PHOTO_PLAYINFO, g_playinfo);
	} break;
	case WIDGET_ID_IDC_PHOTO_BAR_INFO:
		if (g_play_ctrl->is_info_visible) {
			hide_info(true);
			hide_vbar(false);
			g_group = action_input_set_group(g_vbar_group);
			update_info_items(false);
		} else {
			hide_music_list(true);
			hide_list(true);
			hide_move(true);
			hide_info(false);
			g_group = action_input_set_group(g_info_group);
		}
		break;
	case WIDGET_ID_IDC_PHOTO_BAR_LIST:
		if (g_play_ctrl->is_list_visible) {
			hide_list(true);
			hide_vbar(false);
			g_group = action_input_set_group(g_vbar_group);
		} else {
			update_playlist(true);
			g_group = action_input_set_group(g_list_group);
			int list_idx = g_play_ctrl->playlist.select_id - g_play_ctrl->playlist.dir_count;
			if (list_idx >= 0) {
				lv_obj_t *obj_focus = lv_obj_get_child(action_get_obj(WIDGET_ID_IDC_PHOTO_PLAYLIST), list_idx);
				action_lv_group_focus_obj(obj_focus);
			}
			hide_music_list(true);
			hide_info(true);
			hide_move(true);
			hide_list(false);
		}
		break;
	case WIDGET_ID_IDC_PHOTO_BAR_ZOOMOUT:
		hide_move(true);
		__action_zoomout(flowState, e);
		break;
	case WIDGET_ID_IDC_PHOTO_BAR_ZOOMIN:
		hide_move(true);
		__action_zoomin(flowState, e);
		break;
	case WIDGET_ID_IDC_PHOTO_BAR_MOVE:
		if (g_play_ctrl->is_move_visible) {
			hide_move(true);
			hide_vbar(false);
			g_group = action_input_set_group(g_vbar_group);
		} else if (g_playinfo.zoom_state() > static_cast<int32_t>(PHOTO_ZOOM_NORMAL)) {
			hide_music_list(true);
			hide_info(true);
			hide_list(true);
			hide_move(false);
			zoom_move_init();
			g_group = action_input_set_group(g_zoom_move_group);
		}
		break;
	case WIDGET_ID_IDC_PHOTO_BAR_OPEN_MUSIC: {
		__action_music_open_close(flowState, e);
		break;
	}
	case WIDGET_ID_IDC_PHOTO_BAR_MUSIC_RESOURCE:
		if (g_play_ctrl->is_music_list_visible) {
			hide_music_list(true);
			hide_vbar(false);
			g_group = action_input_set_group(g_vbar_group);
		} else {
			hide_info(true);
			hide_list(true);
			hide_move(true);
			hide_music_list(false);
			g_group = action_input_set_group(g_music_list_group);
			update_music_list();
			lv_obj_t *obj_focus = lv_obj_get_child(action_get_obj(WIDGET_ID_IDC_PHOTO_MUSIC_LIST),
				g_photo_data->musiclist.select_id);
			if (obj_focus)
				action_lv_group_focus_obj(obj_focus);
		}
		break;
	case WIDGET_ID_IDC_PHOTO_BAR_EFFECT: {
		int effect = g_playinfo.effect();
		effect = (effect + 1) % (HSVC_PHOTO_EFFECT_RANDOM + 1);
		g_playinfo.effect(effect);
		g_effect_type = static_cast<HsvcPhotoEffectType>(effect);
		flow::setGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_PHOTO_PLAYINFO, g_playinfo);
		__action_set_photo_effect(flowState, e);
		break;
	}
	case WIDGET_ID_IDC_PHOTO_BAR_DIS_MODE: {
		int dis_mode = g_playinfo.dis_mode();
		dis_mode = (dis_mode + 1) % (HSVC_PHOTO_DIS_MODE_REALSIZE_BG + 1);
		g_playinfo.dis_mode(dis_mode);
		g_dis_mode = static_cast<HsvcPhotoDisplayMode>(dis_mode);
		flow::setGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_PHOTO_PLAYINFO, g_playinfo);
		__action_set_photo_display_mode(flowState, e);
		break;
	}
	case WIDGET_ID_IDC_PHOTO_BAR_MULTI_GRID: {
		int multi_grid_mode = g_playinfo.multi_grid();
		multi_grid_mode = (multi_grid_mode + 1) % (HSVC_PHOTO_GRID_9 + 1);
		g_playinfo.multi_grid(multi_grid_mode);
		g_multi_grid_mode = static_cast<HsvcPhotoMultiGridMode>(multi_grid_mode);
		flow::setGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_PHOTO_PLAYINFO, g_playinfo);
		__action_set_photo_multi_grid(flowState, e);
		break;
	}
	}
}

static void __action_info_on_click(void *flowState, lv_event_t *e)
{
	int id = FLOW_USER_DATA_ID(e->user_data);

	g_group = action_input_set_group(g_info_group);
	action_lv_group_focus(id);
	switch (id) {
	case WIDGET_ID_IDC_PHOTO_INFO_EXIT:
		hide_info(true);
		g_group = action_input_set_group(g_vbar_group);
		break;
	}
}

static void __action_zoom_move_on_click(void *flowState, lv_event_t *e)
{
	int id = FLOW_USER_DATA_ID(e->user_data);
	int index = 0;
	switch (id) {
	case WIDGET_ID_IDC_PHOTO_ZOOM_MOVE_UP:
		index = 0;
		break;
	case WIDGET_ID_IDC_PHOTO_ZOOM_MOVE_DOWN:
		index = 1;
		break;
	case WIDGET_ID_IDC_PHOTO_ZOOM_MOVE_LEFT:
		index = 2;
		break;
	case WIDGET_ID_IDC_PHOTO_ZOOM_MOVE_RIGHT:
		index = 3;
		break;
	default:
		index = 0;
		break;
	}
	zoom_move(index);
}

static void __action_photo_list_on_click(void *flowState, lv_event_t *e)
{
	unsigned int index = (unsigned int)e->user_data;
	if (index >= g_play_ctrl->playlist.total - g_play_ctrl->playlist.dir_count)
		return;
	g_group = action_input_set_group(g_list_group);
	lv_obj_t *obj_selected = (lv_obj_t *)lv_event_get_target(e);
	action_lv_group_focus_obj(obj_selected);
	g_play_ctrl->playlist.select_id = g_play_ctrl->playlist.playing_id =
		g_play_ctrl->playlist.dir_count + index;
	get_full_path_and_start_play();
}

static void __action_music_list_on_click(void *flowState, lv_event_t *e)
{
	unsigned int index = (unsigned int)e->user_data;
	if (index >= g_photo_data->musiclist.total) {
		return;
	}
	
	g_photo_data->musiclist.select_id = index;
	g_group = action_input_set_group(g_music_list_group);
	lv_obj_t *obj_selected = (lv_obj_t *)lv_event_get_target(e);
	action_lv_group_focus_obj(obj_selected);
	std::vector<HsvcFmgrItem> &fmgr_items = g_play_ctrl->fmgr_items;

	if (strcmp(fmgr_items.at(index).name, "..") == 0) {
		music_list_on_return(flowState, e);
	} else if (fmgr_items.at(index).type == HSVC_FMGR_FILE_TYPE_DIR) {
		// index-1 is used to subtract the return entry to get the real id
		music_list_enter_dir(index - 1);
	} else {
		action_lv_group_focus_obj(obj_selected);
		std::string file_full_name = g_photo_data->musiclist_curdir;
		file_full_name += "/";
		file_full_name += fmgr_items.at(index).name;
		auto it = g_selected_music_list.find(file_full_name);
		if (it == g_selected_music_list.end()) {
			g_selected_music_list.insert(file_full_name);
			set_lv_checkbox_checked(obj_selected, true);
		} else {
			g_selected_music_list.erase(it);
			set_lv_checkbox_checked(obj_selected, false);
		}
		if (g_photo_data->music_playing)
			g_music_play_list.update_music_list(g_selected_music_list);
	}
}

void action_photo_on_click(void *flowState, lv_event_t *e)
{
	int id;
	int group;

	if (g_skip_one_click) {
		g_skip_one_click = false;
		return;
	}

	id = FLOW_USER_DATA_ID(e->user_data);
	group = FLOW_USER_DATA_EXTRA(e->user_data);

	if (group == 1) {
		hide_vbar(false);
		return __action_vbar_on_click(flowState, e);
	} else if (group == 2) {
		hide_vbar(false);
		return __action_zoom_move_on_click(flowState, e);
	} else if (group == 3) {	
		hide_vbar(false);
		return __action_info_on_click(flowState, e);
	} else if (group == 4 && id == WIDGET_ID_IDC_PHOTO_LIST_CLOSE) {
		/* exit list */
		hide_list(true);
		hide_vbar(false);
		g_group = action_input_set_group(g_vbar_group);
		return;
	} else if (group == 5 && id == WIDGET_ID_IDC_PHOTO_MUSIC_LIST_CLOSE) {
		hide_music_list(true);
		hide_vbar(false);
		g_group = action_input_set_group(g_vbar_group);
		return;
	} else if (g_group == g_list_group) {
		hide_vbar(false);
		return __action_photo_list_on_click(flowState, e);
	} else if (g_group == g_music_list_group) {
		hide_vbar(false);
		return __action_music_list_on_click(flowState, e);
	}

	if (photo_chrome_visible()) {
		photo_dismiss_chrome();
		return;
	}
	hide_vbar(false);
	g_group = action_input_set_group(g_vbar_group);
}

void action_photo_on_screen_unload(void *flowState, lv_event_t *e)
{
	(void)flowState;
	(void)e;
	photo_swipe_unbind();
	if (g_timer) {
		lv_timer_del(g_timer);
		g_timer = NULL;
	}
	flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_TOP_SETTING, true);
}

void action_photo_on_playlist_scroll(void *flowState, lv_event_t *e)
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
void action_photo_list_item_on_defocus(void *flowState, lv_event_t * e) { }
void action_photo_list_item_on_focus(void *flowState, lv_event_t * e) { }
void action_photo_on_click(void *flowState, lv_event_t * e) { }
void action_photo_on_key(void *flowState, lv_event_t * e) { }
void action_photo_on_playlist_scroll(void *flowState, lv_event_t * e) { }
void action_photo_on_screen_load(void *flowState, lv_event_t * e) { }
void action_photo_on_screen_unload(void *flowState, lv_event_t * e) { }
#endif
