#include "screens.h"
#include "actions.h"
#ifdef CONFIG_ENABLE_SCREEN_ID_IDD_MUSIC

#include <stdio.h>
#include <stdlib.h>
#include <cstring>
#include <unistd.h>
#include <pthread.h>
#include <string>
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
#include "actions_public_resource_id.h"

// clang-format off
#define ACTION_USER_EVENT_MUSIC_DISK_IS_REMOVED                   ACTION_USER_EVENT(SCREEN_ID_IDD_MUSIC, 0)
#define ACTION_USER_EVENT_MUSIC_STATE_EOS                         ACTION_USER_EVENT(SCREEN_ID_IDD_MUSIC, 1)
#define ACTION_USER_EVENT_MUSIC_STATE_PLAYING                     ACTION_USER_EVENT(SCREEN_ID_IDD_MUSIC, 2)
#define ACTION_USER_EVENT_MUSIC_STATE_PAUSED                      ACTION_USER_EVENT(SCREEN_ID_IDD_MUSIC, 3)
#define ACTION_USER_EVENT_MUSIC_AVINFO_RESET                      ACTION_USER_EVENT(SCREEN_ID_IDD_MUSIC, 4)
#define ACTION_USER_EVENT_MUSIC_GET_AVINFO                        ACTION_USER_EVENT(SCREEN_ID_IDD_MUSIC, 5)
#define ACTION_USER_EVENT_MUSIC_UPDATE_SPECTRUM                   ACTION_USER_EVENT(SCREEN_ID_IDD_MUSIC, 6)
#define ACTION_USER_EVENT_MUSIC_SUBTITLE_OFF                      ACTION_USER_EVENT(SCREEN_ID_IDD_MUSIC, 7)
#define ACTION_USER_EVENT_MUSIC_UPDATE_IMG_SUBTT                  ACTION_USER_EVENT(SCREEN_ID_IDD_MUSIC, 8)
#define ACTION_USER_EVENT_MUSIC_UPDATE_TEXT_SUBTT                 ACTION_USER_EVENT(SCREEN_ID_IDD_MUSIC, 9)
#define ACTION_USER_EVENT_PLAYBACK_ERR                            ACTION_USER_EVENT(SCREEN_ID_IDD_MUSIC, 10)
#define ACTION_USER_EVENT_AUDIO_ERR                               ACTION_USER_EVENT(SCREEN_ID_IDD_MUSIC, 11)
#define ACTION_USER_EVENT_UPDATE_ALBUM_AREA                       ACTION_USER_EVENT(SCREEN_ID_IDD_MUSIC, 12)

#define KEY_REPEAT_INTERVAL 220
#define MAX_SUBTT_NUM 10
#define SPECTRUM_COL 10

static idv_struct_musicinfoValue g_musicinfo;
static HsvcSpectrumData *g_spectrum_data = NULL;
static pthread_mutex_t g_spectrum_mtx = PTHREAD_MUTEX_INITIALIZER;

namespace {
	class PlaylistInfo {
	private:
		char *file_path_; /* path of current playing file */
		char *subtt_path_[MAX_SUBTT_NUM];
	public:
		int num_subtt;
		int select_id; /* index of selected item in current list */
		int playing_id; /* index of playing item in current list */
		unsigned int total; /* total file/dir count in current folder */
		unsigned int dir_count; /* total sub-folder count in current folder */
		int play_time;
		HsvcAvGetMusicMetaInfoResp musicinfo;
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
		}
		void clear_musicinfo(void)
		{
			::memset(&musicinfo, 0, sizeof(musicinfo));
		}

		inline const char* file_path() const {
			return file_path_;
		}

		inline void file_path(const char *f) {
			if (file_path_)
				::free(file_path_);
			file_path_ = strdup(f);
		}

		inline char const *const *subtt_path() const {
			return subtt_path_;
		}

		inline const char* subtt_path(size_t i) const {
			return subtt_path_[i];
		}

		inline void subtt_path(size_t i, const char *f) {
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
		char full_path[HSVC_FMGR_MAX_PATH_LEN];
		char tmp_buf[128];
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

		inline void file_path(const char *f) {
			if (file_path_)
				::free(file_path_);
			file_path_ = strdup(f);
		}

		inline const char *dir_path() const {
			return dir_path_;
		}

		inline void dir_path(const char *f) {
			if (dir_path_)
				::free(dir_path_);
			dir_path_ = strdup(f);
		}
	};
}

static lv_group_t *g_vbar_group;
static int32_t g_vbar_objs[] = {
	WIDGET_ID_IDC_MUSIC_BAR_PLAYPAUSE,
	WIDGET_ID_IDC_MUSIC_BAR_FASTBACKWARD,
	WIDGET_ID_IDC_MUSIC_BAR_FASTFORWARD,
	WIDGET_ID_IDC_MUSIC_BAR_PREV,
	WIDGET_ID_IDC_MUSIC_BAR_NEXT,
	WIDGET_ID_IDC_MUSIC_BAR_STOP,
	WIDGET_ID_IDC_MUSIC_BAR_REPEAT,
	WIDGET_ID_IDC_MUSIC_BAR_INFO,
	WIDGET_ID_IDC_MUSIC_BAR_LIST,
	WIDGET_ID_IDC_MUSIC_BAR_SCREENCLOSE,
	WIDGET_ID_IDC_MUSIC_BAR_MUTE,
};

static lv_group_t *g_info_group;
static int32_t g_info_objs[] = {
	WIDGET_ID_IDC_MUSIC_INFO_NAME,
	WIDGET_ID_IDC_MUSIC_INFO_ALBUM,
	WIDGET_ID_IDC_MUSIC_INFO_ARTIST,
	WIDGET_ID_IDC_MUSIC_INFO_SIZE,
	WIDGET_ID_IDC_MUSIC_INFO_EXIT,
};

static lv_group_t *g_list_group;

static lv_group_t *g_pbar_group;
static int32_t g_pbar_objs[] = {
	WIDGET_ID_IDC_MUSIC_PBAR_SLIDER,
};

static lv_group_t *g_music_group;
static int32_t g_music_objs[] = {
	WIDGET_ID_IDD_MUSIC,
};

static int32_t g_session_id = INVALID_SESSION_ID;
static int32_t g_av_session_id = INVALID_SESSION_ID;
static int32_t g_play_session_id = INVALID_SESSION_ID;
static HSVC::FmgrApi *g_fmgr;
static HSVC::AvApi *g_av;
static HSVC::DisMgrApi *g_dis_mgr = nullptr;
static bool g_display_notify_subscribed = false;
static lv_timer_t *g_timer;
static lv_timer_t *g_pos_timer;
static lv_timer_t *g_mute_timer;
static lv_timer_t *g_FB_timer;
static lv_group_t *g_group;
static PlayCtrl *g_play_ctrl;
static lv_img_dsc_t *g_img_subtt = nullptr;
static lv_img_dsc_t *g_img_subtt_last = nullptr;
static lv_timer_t *g_img_subtt_timer = nullptr;
static lv_timer_t *g_text_subtt_timer = nullptr;
static std::string g_text_subtt;
static bool g_skip_one_click;
static bool g_backlight_onoff = 1;
static int g_FB_seek_step = 0;
static int g_seek_speed = 0;
static bool g_playback_direction_is_backward = false;
static HsvcDisplayMgrInitRotateParam g_inited_rotate = { 0, };
static HsvcPropertyMultiDisSrc g_music_dis_src = MULTI_DIS_MP1;
static bool g_is_error_showing = false;
static lv_timer_t* g_error_flag_timer = NULL;

static void timer_hide_vbar(lv_timer_t *timer);
static void __action_play_next(void *flowState, lv_event_t *e, bool ignore_cyclical_mode);
static void update_pbar_seektime(void);
static void reset_playinfo(void);
static void update_playlist(bool force_update = false);
static void update_playlist_and_start_play(void);
static void timer_get_pos(lv_timer_t *timer);
static void music_notify_callback(Consumer *consumer, const Topic *topic, const Request *request);
static void __action_change_backlight_status(void);
static lv_group_t *active_pbar_input_group(bool active);
static void timer_FB_seek(lv_timer_t *timer);
static void clear_subtitle(void);
static void change_screen_to_idd_filelist(void *flowState, lv_event_t *e);
static void __action_playpause(void *flowState, lv_event_t *e);
static void __action_set_FB_play_rate(void);
static void __action_set_play_rate(float (*transform)(float));

static void get_album_area_param(HsvcDisAreaParam &param)
{
	param.maxWidth = 1280;
	param.maxHeight = 720;
	param.disArea.x = 700;
	param.disArea.y = 110;
	param.disArea.w = 500;
	param.disArea.h = 500;
}

static void convert_album_area_by_flip(HsvcDisAreaParam &area, int flip_mode)
{
	printf("%s(): inited rotate: %d, hFlip:%d, vFlip:%d\n", __func__, 
		g_inited_rotate.rotate, g_inited_rotate.hFlip, g_inited_rotate.vFlip);

	if (g_inited_rotate.rotate == 180) {
		if (flip_mode == 0 || flip_mode == 3) {
			area.disArea.x = area.maxWidth - area.disArea.x - area.disArea.w;
		}
	} else {
		if (flip_mode == 1 || flip_mode == 2) {
			area.disArea.x = area.maxWidth - area.disArea.x - area.disArea.w;
		}
	}

}

static void set_player_area_args(HsvcAvSetPlayerArgsReq &args, const HsvcPropertyDisArea &area)
{
	args.previewEnable = 1;
	args.srcArea.x = 0;
	args.srcArea.y = 0;
	args.srcArea.w = 1920;
	args.srcArea.h = 1080;
	args.dstArea.x = area.x;
	args.dstArea.y = area.y;
	args.dstArea.w = area.w;
	args.dstArea.h = area.h;
	args.multiSrc = g_music_dis_src;
}

static void update_album_area_by_flip_mode(void)
{
	/* Check if resources are still valid */
	if (!g_dis_mgr || !g_av)
		return;

	/* Check if session is still valid */
	if (g_av_session_id == INVALID_SESSION_ID || g_play_session_id == INVALID_SESSION_ID)
		return;

	HsvcPropertyDisArea area_return = { 0 };
	HsvcDisAreaParam areaParam = { 0 };
	get_album_area_param(areaParam);
	idv_struct_setting_dataValue setting_data = flow::getGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_SETTING_DATA);
	convert_album_area_by_flip(areaParam, setting_data.flip());
	g_dis_mgr->SetPlayerArea(areaParam, area_return);
	HsvcAvSetPlayerArgsReq args;
	args = HSVC_AV_SET_PLAYER_ARGS_REQ_DEFAULT_INITER;
	set_player_area_args(args, area_return);
	g_av->SetPlayerArgs(args);
}

static void update_seektime_pos(void)
{
	int pos;
	if (g_musicinfo.total_time() == 0)
		pos = 0;
	else
		pos = g_musicinfo.seek_time() * 1057 / g_musicinfo.total_time();
	lv_obj_set_x(action_get_obj(WIDGET_ID_IDC_MUSIC_PBAR_SEEKTIME), pos);
}

static void init_playinfo_for_music_scene(void)
{
	idv_struct_playinfoValue playinfo;
	playinfo.playing(g_musicinfo.playing());
	playinfo.name("");
	playinfo.audio_info("");
	playinfo.subtt_info("");
	playinfo.resolution("");
	playinfo.file_size(g_musicinfo.file_size());
	playinfo.total_time(g_musicinfo.total_time());
	playinfo.play_time(g_musicinfo.play_time());
	playinfo.seek_time(g_musicinfo.seek_time());
	playinfo.total_time_str(g_musicinfo.total_time_str());
	playinfo.play_time_str(g_musicinfo.play_time_str());
	playinfo.seek_time_str(g_musicinfo.seek_time_str());
	playinfo.play_rate(g_musicinfo.play_rate());
	playinfo.play_rate_str(g_musicinfo.play_rate_str());
	playinfo.zoom_factor(1.0f);
	flow::setGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_PLAYINFO, playinfo);
}

static void reset_playinfo(void)
{
	char tmp_buf[32];
	g_musicinfo.playing(false);
	/*
	 * 0: play the file only once, SINGLE_REPEAT_NONE
	 * 1: repeat playing one file, SINGLE_REPEAT
	 * 2: play the list, LIST_REPEAT_NONE
	 * 3: re-cycling play the list, LIST_REPEAT
	*/
	g_musicinfo.name("");
	g_musicinfo.album_name("");
	g_musicinfo.artist_name("");
	g_musicinfo.file_size("");
	g_musicinfo.total_time(1);
	g_musicinfo.play_time(0);
	g_musicinfo.seek_time(0);
	g_musicinfo.play_rate(1);
	g_musicinfo.total_time_str(action_string_get_time(tmp_buf, sizeof(tmp_buf), 0));
	g_musicinfo.play_time_str(action_string_get_time(tmp_buf, sizeof(tmp_buf), 0));
	g_musicinfo.seek_time_str(action_string_get_time(tmp_buf, sizeof(tmp_buf), 0));
	g_musicinfo.play_rate_str(action_string_get_time(tmp_buf, sizeof(tmp_buf), 0));
	flow::setGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_MUSICINFO, g_musicinfo);
	init_playinfo_for_music_scene();
}

static void hide_vbar(bool hidden)
{
	if (hidden) {
		if (g_timer) {
			lv_timer_del(g_timer);
			g_timer = NULL;
		}
		flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_MUSIC_CONTROL_AREA, true);
		flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_TOP_SETTING, true);
	} else {
		if (g_timer == NULL) {
			g_timer = lv_timer_create(timer_hide_vbar, 5000, NULL);
			lv_timer_set_repeat_count(g_timer, 1);
			lv_timer_reset(g_timer);
		} else {
			lv_timer_reset(g_timer);
		}
		flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_MUSIC_CONTROL_AREA, false);
		flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_TOP_SETTING, false);
	}
}

static void hide_info(bool hidden)
{
	if (hidden) {
		g_play_ctrl->is_info_visible = false;
		flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_MUSIC_INFO, true);
	} else {
		g_play_ctrl->is_info_visible = true;
		flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_MUSIC_INFO, false);
	}
}

static void hide_list(bool hidden)
{
	if (hidden) {
		g_play_ctrl->is_list_visible = false;
		flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_MUSIC_PLAYLIST, true);
		flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_MUSIC_LIST_CLOSE, true);
	} else {
		g_play_ctrl->is_list_visible = true;
		flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_MUSIC_PLAYLIST, false);
		flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_MUSIC_LIST_CLOSE, false);
	}
}

static void init_display_items(void)
{
	hide_vbar(false);
	hide_info(true);
	hide_list(true);
	if (!g_vbar_group)
		g_vbar_group = action_lv_group_create(g_vbar_objs, ACTION_ARRAY_SIZE(g_vbar_objs));
	if (!g_info_group)
		g_info_group = action_lv_group_create(g_info_objs, ACTION_ARRAY_SIZE(g_info_objs));
	if (!g_music_group)
		g_music_group = action_lv_group_create(g_music_objs, ACTION_ARRAY_SIZE(g_music_objs));
	if (!g_list_group)
		g_list_group = action_lv_group_create(NULL, 0);
	g_group = action_input_set_group(g_vbar_group);

	if (!g_musicinfo.playing() && g_play_ctrl->playlist.file_path() == nullptr)
		reset_playinfo();
	update_seektime_pos();
	flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_MUSIC_PBAR_SEEKTIME, true);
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
			action_input_user_event_force(ACTION_USER_EVENT_MUSIC_DISK_IS_REMOVED);
		}
		break;
	default:
		break;
	}
}

static void display_notify_callback(Consumer *consumer, const Topic *topic, const Request *request)
{
	HsvcDisplayMgrNotifyTopic *notify = (HsvcDisplayMgrNotifyTopic *)request->data;
	(void)consumer;
	(void)topic;

	/* Check if subscribed (should always be true when callback is called, but safety check) */
	if (!g_display_notify_subscribed)
		return;

	/* Check if music session is still valid */
	if (g_av_session_id == INVALID_SESSION_ID || g_play_session_id == INVALID_SESSION_ID)
		return;

	/* Check if resources are still valid */
	if (!g_dis_mgr || !g_av)
		return;

	switch (notify->msgType) {
	case HSVC_DISPLAYMGR_NOTIFY_SET_FLIP_PARAM: {
		action_input_user_event(ACTION_USER_EVENT_UPDATE_ALBUM_AREA);
		break;
	}
	default:
		break;
	}
}

static void subscribe_music_notify_topic(bool subscribe)
{
	Topic topic = TOPIC_HSVC_AV_NOTIFY;
	Consumer c1 = { .identity = INVALID_IDENTITY, .Notify = music_notify_callback };
	if (subscribe)
		SAMGR_SubscribeTopic(&topic, &c1);
	else
		SAMGR_UnsubscribeTopic(&topic, &c1);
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

static void subscribe_display_notify_topic(bool subscribe)
{
	Topic topic = TOPIC_HSVC_DISPLAY_NOTIFY;
	Consumer c1 = { .identity = INVALID_IDENTITY, .Notify = display_notify_callback };
	if (subscribe) {
		if (!g_display_notify_subscribed) {
			SAMGR_SubscribeTopic(&topic, &c1);
			g_display_notify_subscribed = true;
		}
	} else {
		if (g_display_notify_subscribed) {
			SAMGR_UnsubscribeTopic(&topic, &c1);
			g_display_notify_subscribed = false;
		}
	}
}

static void on_close_session(int32_t sessionId, void *cookie)
{
	g_session_id = INVALID_SESSION_ID;
	printf("[Close session of filelist]\r\n");
}

static void on_close_music_session(int32_t sessionId, void *cookie)
{
	g_av->SpectrumStop();
	g_av_session_id = INVALID_SESSION_ID;
	subscribe_music_notify_topic(false);
	g_dis_mgr->ResetPlayerZoom();
	reset_playinfo();
	clear_subtitle();
	printf("[Close session of music]\r\n");
}

static void on_close_play_session(int32_t sessionId, void *cookie)
{
	g_play_session_id = INVALID_SESSION_ID;
	/* Just mark invalid if the filelist session is reused from other screen */
	if (g_play_ctrl->is_play_from_filelist_session)
		g_session_id = INVALID_SESSION_ID;
	lv_obj_clean(action_get_obj(WIDGET_ID_IDC_MUSIC_PLAYLIST));
	action_lv_group_delete(&g_vbar_group);
	action_lv_group_delete(&g_info_group);
	action_lv_group_delete(&g_list_group);
	action_lv_group_delete(&g_pbar_group);
	subscribe_notify_topic(false);
	delete g_play_ctrl;
	g_play_ctrl = NULL;

	/* resume autosleep timer when no longer play */
	action_operate_public_timer(PUBLIC_TIMER_AUTO_SLEEP, lv_timer_resume);
	printf("[Close session of musicplayctrl]\r\n");
}

static void __action_on_screen_load_main(const ScreenArgs &args, void *flowState, lv_event_t *e)
{
	if (g_play_session_id == INVALID_SESSION_ID) {
		g_play_ctrl = new PlayCtrl;
		if (!g_play_ctrl)
			return;
		g_play_session_id = SAMGR_CreateSession("musicplayctrl");
		action_register_session(g_play_session_id);
		subscribe_notify_topic(true);
		Binder binder = { on_close_play_session, NULL };
		SAMGR_AddSessionBinder(g_play_session_id, &binder, NULL);

		/* pause autosleep timer when play music */
		action_operate_public_timer(PUBLIC_TIMER_AUTO_SLEEP, lv_timer_pause);

		//default repeat mode is LIST_REPEAT
		g_musicinfo.repeat_mode(3);

	}
	init_display_items();

	/* Subscribe display notify topic when screen loads (screen lifecycle binding) */
	subscribe_display_notify_topic(true);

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

	if (!g_fmgr)
		g_fmgr = new HSVC::FmgrApi();
	if (!g_av)
		g_av = new HSVC::AvApi();
	if (!g_dis_mgr)
		g_dis_mgr = new HSVC::DisMgrApi();

	static int g_initialized = [&]() {
		g_dis_mgr->GetDisplayInitedRotate(g_music_dis_src, g_inited_rotate);
		return 0;
	} ();

	if (g_session_id == INVALID_SESSION_ID) {
		g_session_id = SAMGR_CreateSession("filelist");
		action_register_session(g_session_id);
		Binder binder = { on_close_session, NULL };
		SAMGR_AddSessionBinder(g_session_id, &binder, NULL);
	}

	g_fmgr->SetParams(g_play_ctrl->type_filter, g_play_ctrl->recursive);
	g_fmgr->OpenSession(g_session_id);

	g_spectrum_data = (HsvcSpectrumData *)::malloc(sizeof(HsvcSpectrumData) + SPECTRUM_COL * sizeof(int));
	g_spectrum_data->numCol = SPECTRUM_COL;

	if (g_av_session_id == INVALID_SESSION_ID) {

		g_av_session_id = SAMGR_CreateSession("musicplay");
		action_register_session(g_av_session_id);
		subscribe_music_notify_topic(true);
		Binder binder = { on_close_music_session, NULL };
		SAMGR_AddSessionBinder(g_av_session_id, &binder, NULL);

		HsvcPropertyDisArea area_return = { 0 };
		HsvcDisAreaParam areaParam = { 0 };
		get_album_area_param(areaParam);
		idv_struct_setting_dataValue setting_data = flow::getGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_SETTING_DATA);
		convert_album_area_by_flip(areaParam, setting_data.flip());
		g_dis_mgr->SetPlayerArea(areaParam, area_return);
		HsvcAvSetPlayerArgsReq args;
		args = HSVC_AV_SET_PLAYER_ARGS_REQ_DEFAULT_INITER;
		set_player_area_args(args, area_return);
		g_av->OpenSession(g_av_session_id,args);
	} else {
		//restart spectrum
		g_av->SpectrumStart(SPECTRUM_COL, 100);
	}

	update_playlist();
	bool is_new_playback_request = g_play_ctrl->is_play_from_file || g_play_ctrl->is_play_from_dir;

	if (!g_musicinfo.playing()) {
		if (g_play_ctrl->playlist.file_path() != nullptr && !is_new_playback_request) {
			timer_get_pos(NULL);
			if(!g_pos_timer){
				g_pos_timer = lv_timer_create(timer_get_pos, 1000, NULL);
			}
			lv_timer_pause(g_pos_timer);
			if (!g_FB_timer) {
				g_FB_timer = lv_timer_create(timer_FB_seek, 1000, NULL);
			}
			lv_timer_reset(g_FB_timer);
		} else {
			update_playlist_and_start_play();
		}
	}
	else {
		timer_get_pos(NULL);
		if (g_pos_timer) {
			lv_timer_del(g_pos_timer);
			g_pos_timer = NULL;
		}
		g_pos_timer = lv_timer_create(timer_get_pos, 1000, NULL);
		lv_timer_reset(g_pos_timer);
		timer_FB_seek(NULL);
		if (g_FB_timer) {
			lv_timer_del(g_FB_timer);
			g_FB_timer = NULL;
		}
		g_FB_timer = lv_timer_create(timer_FB_seek, 1000, NULL);
		lv_timer_reset(g_FB_timer);
	}
}

void action_music_on_screen_load(void *flowState, lv_event_t *e)
{
	action_exec_screen_load(__action_on_screen_load_main, flowState, e);
}

static void set_playlist_item_content(lv_obj_t *obj_item, const HsvcFmgrItem &fmgr_item)
{
	uint32_t i = (uint32_t)lv_obj_get_user_data(obj_item);
	lv_obj_t *label = lv_obj_get_child(obj_item, 0);
	if (label)
		lv_label_set_text(label, fmgr_item.name);
}

static void update_playlist(bool force_update)
{
	if (g_play_ctrl->is_list_visible || force_update) {
		std::vector<HsvcFmgrItem> &fmgr_items = g_play_ctrl->fmgr_items;
		auto num = g_fmgr->GetItems(g_play_ctrl->playlist.dir_count, g_play_ctrl->playlist.total, fmgr_items);
		action_update_list_content(WIDGET_ID_IDC_MUSIC_PLAYLIST, g_list_group, fmgr_items,
			set_playlist_item_content, UpdateListFocusMode::eReserve);
		unsigned int idx = g_play_ctrl->playlist.playing_id - g_play_ctrl->playlist.dir_count;
		lv_obj_t *focus_obj = lv_obj_get_child(action_get_obj(WIDGET_ID_IDC_MUSIC_PLAYLIST), idx);
		if (focus_obj)
			action_lv_group_focus_obj(focus_obj);
	}
}

void action_music_list_item_on_defocus(void *flowState, lv_event_t *e)
{
	lv_obj_t *obj = (lv_obj_t *)lv_event_get_target(e);
	if (obj) {
		lv_obj_t *label = lv_obj_get_child(obj, 0);
		if (label)
			lv_label_set_long_mode(label, LV_LABEL_LONG_CLIP);
	}
}

void action_music_list_item_on_focus(void *flowState, lv_event_t *e)
{
	lv_obj_t *obj = (lv_obj_t *)lv_event_get_target(e);
	if (obj) {
		lv_obj_t *label = lv_obj_get_child(obj, 0);
		if (label)
			lv_label_set_long_mode(label, LV_LABEL_LONG_SCROLL_CIRCULAR);
	}
}

static void update_spectrum(void)
{
	pthread_mutex_lock(&g_spectrum_mtx);
	if (g_spectrum_data && g_spectrum_data->numCol > 0) {
		int numCol = g_spectrum_data->numCol > SPECTRUM_COL ? SPECTRUM_COL : g_spectrum_data->numCol;
		ArrayOfInteger items = flow::getGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_SPECTRUM_VALUE);
		for (int i = 0; i < numCol; i++) {
			items.at(i, (int)g_spectrum_data->data[i]);
		}
	}
	pthread_mutex_unlock(&g_spectrum_mtx);
}

static void reset_spectrum(void)
{
	pthread_mutex_lock(&g_spectrum_mtx);	
	ArrayOfInteger items = flow::getGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_SPECTRUM_VALUE);
	int numCol = g_spectrum_data->numCol > SPECTRUM_COL ? SPECTRUM_COL : g_spectrum_data->numCol;
	for (int i = 0; i < numCol; i++) {
		items.at(i, 0);
	}
	pthread_mutex_unlock(&g_spectrum_mtx);
}

static void update_info_items(bool force_update)
{
	HsvcAvGetMusicMetaInfoResp &musicinfo = g_play_ctrl->playlist.musicinfo;
	if (musicinfo.fileSize && !force_update)
		return;
	g_play_ctrl->playlist.clear_musicinfo();
	if (g_av->GetMusicMetaInfo(musicinfo))
		return;
	g_musicinfo.total_time(musicinfo.duration);
	g_musicinfo.total_time_str(
		action_string_get_time(g_play_ctrl->tmp_buf, sizeof(g_play_ctrl->tmp_buf), musicinfo.duration));
	g_musicinfo.file_size(
		action_string_get_size(g_play_ctrl->tmp_buf, sizeof(g_play_ctrl->tmp_buf), musicinfo.fileSize));
	g_musicinfo.name(action_string_get_filename(g_play_ctrl->playlist.file_path()));
	g_musicinfo.album_name(musicinfo.album);
	g_musicinfo.artist_name(musicinfo.artist);
	flow::setGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_MUSICINFO, g_musicinfo);
}

static void update_subtitle(HsvcAvNotifyTopic *notify)
{
	if (notify == NULL || notify->subtt.size <= 0)
		return;
	int type = notify->subtt.type;
	if (type == HSVC_SUBTITLE_BITMAP) {
		if (g_img_subtt_last != g_img_subtt)
			return;
		HsvcAvSubtitle &subtt = notify->subtt;
		g_img_subtt = (lv_img_dsc_t *)::malloc(sizeof(lv_img_dsc_t) + subtt.size);
#if LVGL_VERSION_MAJOR >= 9
		g_img_subtt->header.cf = LV_COLOR_FORMAT_RGB888;
#else
		g_img_subtt->header.cf = LV_IMG_CF_TRUE_COLOR;
#endif
		g_img_subtt->header.h = subtt.height;
		g_img_subtt->header.w = subtt.width;
		g_img_subtt->data_size = subtt.width * subtt.height * LV_IMG_PX_SIZE_ALPHA_BYTE;
		g_img_subtt->data = (const uint8_t *)g_img_subtt + sizeof(lv_img_dsc_t);
		memcpy((void *)(g_img_subtt->data), subtt.data, subtt.size);
		action_input_user_event(ACTION_USER_EVENT_MUSIC_UPDATE_IMG_SUBTT);
	} else if (type == HSVC_SUBTITLE_TEXT || type == HSVC_SUBTITLE_ASS) {
		if ((char*)notify->subtt.data != NULL) {
			g_text_subtt.assign((char*)notify->subtt.data, notify->subtt.size);
			action_input_user_event(ACTION_USER_EVENT_MUSIC_UPDATE_TEXT_SUBTT);
		}
	}
}

static void clear_subtitle(void)
{
	lv_img_set_src(action_get_obj(WIDGET_ID_IDC_MUSIC_IMG_SUBTT), nullptr);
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
	flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_MUSIC_IMG_SUBTT, true);
	flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_MUSIC_TEXT_SUBTT, true);
}

static void __action_on_update_img_subtt(void)
{
	if (g_img_subtt_timer) {
		lv_timer_del(g_img_subtt_timer);
		g_img_subtt_timer = nullptr;
	}
	if (g_img_subtt_last != g_img_subtt) {
		lv_img_set_src(action_get_obj(WIDGET_ID_IDC_MUSIC_IMG_SUBTT), (const void *)g_img_subtt);
		if (g_img_subtt_last)
			::free((void *)g_img_subtt_last);
		g_img_subtt_last = g_img_subtt;
	}
	flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_MUSIC_IMG_SUBTT, false);
}

static void __action_on_update_text_subtt(void)
{
	if (g_text_subtt_timer) {
		lv_timer_del(g_text_subtt_timer);
		g_text_subtt_timer = nullptr;
	}
	set_var_idv_text_subtt(g_text_subtt.c_str());
	flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_MUSIC_TEXT_SUBTT, false);
}

static void __action_on_subtt_off(void)
{
	// Close subtitles after 1 second delay
	if (g_img_subtt_timer) {
		lv_timer_reset(g_img_subtt_timer);
	} else {
		g_img_subtt_timer = lv_timer_create(
			[](lv_timer_t *timer) {
				flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_MUSIC_IMG_SUBTT, true);
				lv_timer_del(g_img_subtt_timer);
				g_img_subtt_timer = nullptr;
			},
			1000,
			NULL
		);
	}
	if (g_text_subtt_timer) {
		lv_timer_reset(g_text_subtt_timer);
	} else {
		g_text_subtt_timer = lv_timer_create(
			[](lv_timer_t *timer) {
				flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_MUSIC_TEXT_SUBTT, true);
				lv_timer_del(g_text_subtt_timer);
				g_text_subtt_timer = nullptr;
			},
			1000,
			NULL
		);
	}
}

static void music_notify_callback(Consumer *consumer, const Topic *topic, const Request *request)
{
	HsvcAvNotifyTopic *notify = (HsvcAvNotifyTopic *)request->data;
	(void)consumer;
	(void)topic;
	if (g_play_session_id == INVALID_SESSION_ID)
		return;
	if (notify->sessionId != g_av_session_id)
		return;
	switch (notify->notifyType) {
	case HSVC_AV_NOTIFY_STATE_TRICK_EOS:
	case HSVC_AV_NOTIFY_STATE_EOS: {
		action_input_user_event(ACTION_USER_EVENT_MUSIC_STATE_EOS);
		break;
	}
	case HSVC_AV_NOTIFY_STATE_PLAYING: {
		g_playback_direction_is_backward = false;
		action_input_user_event(ACTION_USER_EVENT_MUSIC_STATE_PLAYING);
		break;
	}
	case HSVC_AV_NOTIFY_STATE_PAUSED: {
		action_input_user_event(ACTION_USER_EVENT_MUSIC_STATE_PAUSED);
		break;
	}
	case HSVC_AV_NOTIFY_STATE_READY: {
		action_input_user_event(ACTION_USER_EVENT_MUSIC_GET_AVINFO);
		break;
	}
	case HSVC_AV_NOTIFY_SPECTRUM_GET_DATA_DONE: {
		pthread_mutex_lock(&g_spectrum_mtx);
		if (g_spectrum_data) {
			memcpy(g_spectrum_data->data, &notify->spectrum_data.data, notify->spectrum_data.numCol*(sizeof(int)));
			g_spectrum_data->numCol = notify->spectrum_data.numCol;
			action_input_user_event_no_wait(ACTION_USER_EVENT_MUSIC_UPDATE_SPECTRUM);
		}
		pthread_mutex_unlock(&g_spectrum_mtx);
		break;
	}
	case HSVC_AV_NOTIFY_SUBTITLE_OFF: {
		action_input_user_event_no_wait(ACTION_USER_EVENT_MUSIC_SUBTITLE_OFF);
		break;
	}
	case HSVC_AV_NOTIFY_SUBTITLE_ON: {
		update_subtitle((HsvcAvNotifyTopic *)request->data);
		break;
	}
	case HSVC_AV_NOTIFY_UNSUPPORT_ALL_AUDIO:
	case HSVC_AV_NOTIFY_AUDIO_DECODE_ERR: {
		action_input_user_event(ACTION_USER_EVENT_AUDIO_ERR);
		break;
	}
	case HSVC_AV_NOTIFY_OPEN_FILE_FAILED:
	case HSVC_AV_NOTIFY_HTTP_FORBIDDEN:
	case HSVC_AV_NOTIFY_ERR_UNDEFINED:
		action_input_user_event(ACTION_USER_EVENT_PLAYBACK_ERR);
		break;
	default:
		break;
	}
}

static void get_full_path_and_start_play(void)
{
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

	g_play_ctrl->playlist.clear_musicinfo();
	reset_playinfo();
	action_input_user_event(ACTION_USER_EVENT_MUSIC_SUBTITLE_OFF);

	flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_MUSIC_IMG_SUBTT, true);
	flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_MUSIC_TEXT_SUBTT, true);

	if (!g_pos_timer) {
		g_pos_timer = lv_timer_create(timer_get_pos, 1000, NULL);
		lv_timer_reset(g_pos_timer);
	}
	if (!g_FB_timer) {
		g_FB_timer = lv_timer_create(timer_FB_seek, 1000, NULL);
		lv_timer_reset(g_FB_timer);
	}

	printf("Play %s\r\n", g_play_ctrl->playlist.file_path());
	g_av->Create(g_play_ctrl->playlist.file_path(), numSubtt, g_play_ctrl->playlist.subtt_path(), nullptr, HSVC_AV_TYPE_MUSIC);
	g_av->Play();
	g_av->SpectrumStart(SPECTRUM_COL, 100);
}

static void update_playlist_and_start_play(void)
{
	if (g_play_ctrl->is_play_from_filelist_session) {
		g_fmgr->GetListInfo(g_play_ctrl->playlist.dir_count, g_play_ctrl->playlist.total);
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
			g_fmgr->NewFileList(g_play_ctrl->dir_path(), g_play_ctrl->playlist.dir_count, g_play_ctrl->playlist.total);
			if (g_play_ctrl->playlist.total == g_play_ctrl->playlist.dir_count || !g_play_ctrl->playlist.total)
				return;
			update_playlist();
			if (!g_play_ctrl->is_play_from_file) {
				get_full_path_and_start_play();
			}
		}
	}
}

static void update_FB_info(float step)
{
	g_musicinfo.play_rate(step);
	char rate_str[8];
	sprintf(rate_str, "x %0.1f", fabs(step));
	g_musicinfo.play_rate_str(rate_str);
}

static void timer_FB_seek(lv_timer_t *timer)
{
	if (g_FB_seek_step == 0)
		return;
	if (!g_av || g_av_session_id == INVALID_SESSION_ID || g_play_session_id == INVALID_SESSION_ID)
		return;
	int32_t m_tims = g_musicinfo.play_time();
	int32_t total_tims = g_musicinfo.total_time();
	if (m_tims >= total_tims)
		return ;
	int64_t tims_ms = m_tims + g_FB_seek_step;
	if (tims_ms <= 0) {
		tims_ms=0;
		g_seek_speed = 0;
		g_FB_seek_step = 0;
		//回到开头也要恢复正常速度和显示正常倍速
		update_FB_info(1.0);
	} else {
		if(tims_ms>=total_tims)
			tims_ms=total_tims;
	}
	g_av->Seek(tims_ms);
}

static void timer_get_pos(lv_timer_t *timer)
{
	if (!g_play_ctrl || !g_av || g_av_session_id == INVALID_SESSION_ID || g_play_session_id == INVALID_SESSION_ID)
		return;
	g_play_ctrl->playlist.play_time = g_av->GetPosition();
	if (g_group != g_pbar_group)
		g_musicinfo.play_time(g_play_ctrl->playlist.play_time);
	g_musicinfo.play_time_str(action_string_get_time(g_play_ctrl->tmp_buf, sizeof(g_play_ctrl->tmp_buf), g_play_ctrl->playlist.play_time));
	flow::setGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_MUSICINFO, g_musicinfo);
}

static void timer_hide_vbar(lv_timer_t *timer)
{
	g_timer = NULL;
	hide_info(true);
	hide_list(true);
	hide_vbar(true);
	active_pbar_input_group(false);
	g_group = action_input_set_group(g_music_group);
}

static void update_pbar_seektime(void)
{
	g_musicinfo.seek_time(g_musicinfo.play_time());
	g_musicinfo.seek_time_str(
		action_string_get_time(g_play_ctrl->tmp_buf, sizeof(g_play_ctrl->tmp_buf), g_musicinfo.seek_time()));
	update_seektime_pos();
}

static lv_group_t *active_pbar_input_group(bool active)
{
	if (active) {
		update_pbar_seektime();
		flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_MUSIC_PBAR_SEEKTIME, false);
		if (!g_pbar_group)
			g_pbar_group = action_lv_group_create(g_pbar_objs, ACTION_ARRAY_SIZE(g_pbar_objs));
		return action_input_set_group(g_pbar_group);
	} else {
		flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_MUSIC_PBAR_SEEKTIME, true);
		action_lv_group_delete(&g_pbar_group);
		return NULL;
	}
}

static void change_screen_to_idd_filelist(void *flowState, lv_event_t *e)
{
	action_set_screen_load_args(SCREEN_ID_IDD_FILELIST, ScreenArgs("start-id", g_play_ctrl->playlist.playing_id));
	action_push_screen(SCREEN_ID_IDD_FILELIST, LV_SCR_LOAD_ANIM_NONE, 0, 0);
}

static void __action_playpause(void *flowState, lv_event_t *e)
{
	bool playing = g_musicinfo.playing();
	if (playing) {
		g_av->Pause();
		lv_timer_pause(g_pos_timer);
		if (g_FB_timer) {
			lv_timer_del(g_FB_timer);
			g_FB_timer = NULL;
		}
	} else {
		g_av->Resume();
		lv_timer_resume(g_pos_timer);
	}
	g_musicinfo.playing(!playing);
	g_musicinfo.play_rate(1);
	flow::setGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_MUSICINFO, g_musicinfo);
}

static void __action_play_prev(void *flowState, lv_event_t *e, bool ignore_cyclical_mode)
{
	int repeat = g_musicinfo.repeat_mode();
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
	get_full_path_and_start_play();
}

static void __action_play_next(void *flowState, lv_event_t *e, bool ignore_cyclical_mode)
{
	int repeat = g_musicinfo.repeat_mode();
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
	get_full_path_and_start_play();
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
		g_group = action_input_set_group(g_music_group);
	}
}

static int32_t __get_seektime_step(void)
{
	if (g_musicinfo.total_time() < 4050)
		return 15;
	return (int32_t)(g_musicinfo.total_time() / ((60 * 1000) / KEY_REPEAT_INTERVAL));
}

static void update_seektime(int32_t playtime, int32_t offset)
{
	int32_t t = playtime + offset;
	if (t < 0)
		t = 0;
	if (t > g_musicinfo.total_time())
		t = g_musicinfo.total_time();
	g_av->Seek(t);
	g_musicinfo.play_time(t);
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

static void __action_on_unsupport_file()
{
	const char *msg = get_var_ids(get_var_idv_language_id(), TEXTS_IDS_FILE_UNSUPPORT);
	show_error_message(msg, ACTION_USER_EVENT_MUSIC_STATE_EOS);
	printf("playback err, play next after 1s\r\n");
}

static void __action_on_unsupport_audio()
{
	const char *msg = get_var_ids(get_var_idv_language_id(), TEXTS_IDS_AUDIO_FORMAT_NOT_SUPPORT);
	show_error_message(msg, ACTION_USER_EVENT_MUSIC_STATE_EOS);
	printf("audio err, play next after 1s\r\n");
}

static void __action_pbar_on_key(void *flowState, lv_event_t *e)
{
	uint32_t key = action_key_event_get_key(e);
	if (key == HVK_LEFT) {
		int32_t offset = __get_seektime_step();
		update_seektime(g_musicinfo.play_time(), -offset);
		update_pbar_seektime();
	} else if (key == HVK_RIGHT) {
		int32_t offset = __get_seektime_step();
		update_seektime(g_musicinfo.play_time(), offset);
		update_pbar_seektime();
	} else if (key == HVK_DOWN) {
		active_pbar_input_group(false);
		g_group = action_input_set_group(g_vbar_group);
	} else if (key == HVK_ESCAPE) {
		hide_vbar(true);
		active_pbar_input_group(false);
		g_group = action_input_set_group(g_music_group);
	}
}

void action_music_on_key(void *flowState, lv_event_t *e)
{
	uint32_t key = action_key_event_get_key(e);
	if (!g_backlight_onoff && key != HVK_ENTER && ACTION_USER_EVENT_TO_SCREEN_ID(key) != SCREEN_ID_IDD_MUSIC)
		return __action_change_backlight_status();
	if (0 == ACTION_USER_EVENT_TO_SCREEN_ID(key) && key != HVK_V_UP && key != HVK_V_DOWN)
		hide_vbar(false);
	if (key == HVK_MENU) {
		action_transfer_session_all(SCREEN_ID_IDD_SOURCE);
		return action_push_screen(SCREEN_ID_IDD_SOURCE, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (key == HVK_PAUSE) {
		if (g_musicinfo.playing())
			__action_playpause(flowState, e);
		return;
	} else if (key == HVK_PLAY) {
		if (!g_musicinfo.playing())
			__action_playpause(flowState, e);
		return;
	} else if (key == HVK_STOP) {
		change_screen_to_idd_filelist(flowState, e);
		return;
	} else if (key == HVK_FF) {
		if (g_FB_seek_step < 0) {
			g_FB_seek_step = 0;
			g_seek_speed = 0;
			update_FB_info(1.0);
		} else {
			__action_set_play_rate([](float v) { return v; });
		}
		return;
	} else if (key == HVK_FB) {
		__action_set_FB_play_rate();
		if (!g_FB_timer) {
			g_FB_timer = lv_timer_create(timer_FB_seek, 1000, NULL);
			lv_timer_reset(g_FB_timer);
		}
		return;
	} else if (key == HVK_EPG) {
		action_transfer_session_all(SCREEN_ID_IDD_SETTING_VIDEO);
		action_set_screen_load_args(SCREEN_ID_IDD_SETTING_VIDEO, ScreenArgs("opacity", 100));
		return action_push_screen(SCREEN_ID_IDD_SETTING_VIDEO, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (key == HVK_GREEN) {
		action_transfer_session_all(SCREEN_ID_IDD_SETTING_KEYSTONE);
		action_set_screen_load_args(SCREEN_ID_IDD_SETTING_KEYSTONE, ScreenArgs("opacity", 100));
		return action_push_screen(SCREEN_ID_IDD_SETTING_KEYSTONE, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (key == ACTION_USER_EVENT_MUSIC_DISK_IS_REMOVED) {
#ifdef CONFIG_ENABLE_SCREEN_ID_IDD_MULTIMEDIA
		return action_push_screen(SCREEN_ID_IDD_MULTIMEDIA, LV_SCR_LOAD_ANIM_NONE, 0, 0);
#else
		return action_push_screen(SCREEN_ID_IDD_FILELIST, LV_SCR_LOAD_ANIM_NONE, 0, 0);
#endif
	} else if (key == ACTION_USER_EVENT_MUSIC_STATE_EOS) {
		if (g_playback_direction_is_backward)
			__action_play_prev(flowState, e, false);
		else
			__action_play_next(flowState, e, false);
	} else if (key == ACTION_USER_EVENT_MUSIC_STATE_PLAYING) {
		g_musicinfo.playing(true);
		flow::setGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_MUSICINFO, g_musicinfo);
		lv_timer_resume(g_pos_timer);
	} else if (key == ACTION_USER_EVENT_MUSIC_STATE_PAUSED) {
		g_musicinfo.playing(false);
		flow::setGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_MUSICINFO, g_musicinfo);
		lv_timer_pause(g_pos_timer);
	} else if (key == ACTION_USER_EVENT_MUSIC_AVINFO_RESET) {
		reset_playinfo();
	} else if (key == ACTION_USER_EVENT_MUSIC_GET_AVINFO) {
		update_info_items(true);
	} else if (key == ACTION_USER_EVENT_MUSIC_UPDATE_SPECTRUM) {
		update_spectrum();
	} else if (key == ACTION_USER_EVENT_UPDATE_ALBUM_AREA) {
		update_album_area_by_flip_mode();
	} else if (key == ACTION_USER_EVENT_PLAYBACK_ERR) {
		__action_on_unsupport_file();
	} else if (key == ACTION_USER_EVENT_AUDIO_ERR) {
		__action_on_unsupport_audio();
	} else if (key == ACTION_USER_EVENT_MUSIC_SUBTITLE_OFF) {
		return __action_on_subtt_off();
	} else if (key == ACTION_USER_EVENT_MUSIC_UPDATE_IMG_SUBTT) {
		return __action_on_update_img_subtt();
	} else if (key == ACTION_USER_EVENT_MUSIC_UPDATE_TEXT_SUBTT) {
		return __action_on_update_text_subtt();
	} else if (g_group == g_vbar_group) {
		return __action_vbar_on_key(flowState, e);
	} else if (g_group == g_info_group) {
		return __action_info_on_key(flowState, e);
	} else if (g_group == g_list_group) {
		return __action_list_on_key(flowState, e);
	} else if (g_group == g_pbar_group) {
		return __action_pbar_on_key(flowState, e);
	} else if (key == HVK_ESCAPE && g_group == g_music_group) {
		change_screen_to_idd_filelist(flowState, e);
	} else {
		g_skip_one_click = (key == HVK_ENTER);
		g_group = action_input_set_group(g_vbar_group);
	}
}

static void __action_set_FB_play_rate(void)
{
	float rate = g_musicinfo.play_rate();
	float epsilon = 0.00001f;
	int seek_step[] = {0, -2, -4, -8, -16, -24, -32};
	int speed_cnt = 7;
	//先前一个状态是FF
	if (rate > 0 && fabs(rate - 1.0) >= epsilon) {
		update_FB_info(1.0);
		g_av->SetPlayRate(1.0);
		return;
	}
	g_seek_speed += 1;
	g_seek_speed = g_seek_speed % speed_cnt;
	g_FB_seek_step = seek_step[g_seek_speed];

	if (!g_FB_seek_step) {
		update_FB_info(1.0);
		return;
	} else {
		update_FB_info((float)g_FB_seek_step);
	}
}

static void __action_set_play_rate(float (*transform)(float))
{
	static float values[] = {0.5, 0.7, 1.0, 1.3, 1.5, 1.7, 2.0};
	int num_values = sizeof(values) / sizeof(values[0]);
	float epsilon = 0.00001f;
	float rate = g_musicinfo.play_rate();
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
	sprintf(rate_str, "x %0.1f", rate);
	g_musicinfo.play_rate_str(rate_str);

	rate = transform(rate);
	g_musicinfo.play_rate(rate);

	g_av->SetPlayRate(rate);
}

static void timer_hide_mute_icon(lv_timer_t *timer)
{
	idv_struct_setting_dataValue setting_data = flow::getGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_SETTING_DATA);
	if (!setting_data.ismute())
		flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_TOP_MUTE, true);
	lv_timer_del(g_mute_timer);
	g_mute_timer = NULL;
}

static void update_mute_icon(bool ismute)
{
	if (ismute) {
		if (g_mute_timer) {
			lv_timer_del(g_mute_timer);
			g_mute_timer = NULL;
		}
		flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_TOP_MUTE, false);
	} else {
		if (g_mute_timer == NULL) {
			g_mute_timer = lv_timer_create(timer_hide_mute_icon, 2000, NULL);
		}
		flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_TOP_MUTE, false);
	}
}

static void update_mute_status(bool ismute)
{
	update_mute_icon(!ismute);
	HSVC::AudioMgrApi audio_mgr;
	audio_mgr.SetOutputMute(!ismute);
}

static void __action_change_mute_status(void)
{
	idv_struct_setting_dataValue setting_data = flow::getGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_SETTING_DATA);
	update_mute_status(setting_data.ismute());
	setting_data.ismute(!setting_data.ismute());
}

static void __action_change_backlight_status(void)
{
	g_backlight_onoff = !g_backlight_onoff;
	g_dis_mgr->SetBackLightOnOff(g_backlight_onoff);
}

static void __action_vbar_on_click(void *flowState, lv_event_t *e)
{
	int id = FLOW_USER_DATA_ID(e->user_data);

	active_pbar_input_group(false);
	g_group = action_input_set_group(g_vbar_group);
	action_lv_group_focus(id);

	if (id == WIDGET_ID_IDC_MUSIC_BAR_PLAYPAUSE) {
		/* playpause */
		__action_playpause(flowState, e);
	} else if (id == WIDGET_ID_IDC_MUSIC_BAR_FASTBACKWARD) {
		__action_set_FB_play_rate();
		if (!g_FB_timer) {
			g_FB_timer = lv_timer_create(timer_FB_seek, 1000, NULL);
			lv_timer_reset(g_FB_timer);
		}
	} else if (id == WIDGET_ID_IDC_MUSIC_BAR_FASTFORWARD) {
		if (g_FB_seek_step < 0) {
			g_FB_seek_step = 0;
			g_seek_speed = 0;
			update_FB_info(1.0);
		} else {
			__action_set_play_rate([](float v) { return v; });
		}
	} else if (id == WIDGET_ID_IDC_MUSIC_BAR_PREV) {
		/* prev */
		g_playback_direction_is_backward = true;
		__action_play_prev(flowState, e, true);
	} else if (id == WIDGET_ID_IDC_MUSIC_BAR_NEXT) {
		/* next */
		__action_play_next(flowState, e, true);
	} else if (id == WIDGET_ID_IDC_MUSIC_BAR_STOP) {
		/* stop */
		change_screen_to_idd_filelist(flowState, e);
	} else if (id == WIDGET_ID_IDC_MUSIC_BAR_REPEAT) {
		/* repeat */
		int repeat = g_musicinfo.repeat_mode();
		repeat = (repeat + 1) % 4;
		g_musicinfo.repeat_mode(repeat);
		flow::setGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_MUSICINFO, g_musicinfo);
	} else if (id == WIDGET_ID_IDC_MUSIC_BAR_INFO) {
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
	} else if (id == WIDGET_ID_IDC_MUSIC_BAR_LIST) {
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
				lv_obj_t *obj_focus = lv_obj_get_child(action_get_obj(WIDGET_ID_IDC_MUSIC_PLAYLIST), list_idx);
				action_lv_group_focus_obj(obj_focus);
			}
			hide_info(true);
			hide_list(false);
		}
	} else if (id == WIDGET_ID_IDC_MUSIC_BAR_SCREENCLOSE) {
		/* screen close */
		__action_change_backlight_status();
	} else if (id == WIDGET_ID_IDC_MUSIC_BAR_MUTE) {
		/* mute */
		__action_change_mute_status();
	}
}

static void __action_info_on_click(void *flowState, lv_event_t *e)
{
	int id = FLOW_USER_DATA_ID(e->user_data);

	g_group = action_input_set_group(g_info_group);
	action_lv_group_focus(WIDGET_ID_IDC_MUSIC_INFO_EXIT);
	if (id == WIDGET_ID_IDC_MUSIC_INFO_EXIT) {
		/* exit info */
		hide_info(true);
		g_group = action_input_set_group(g_vbar_group);
	}
}

static void __action_pbar_on_click(void *flowState, lv_event_t *e)
{
	int id = FLOW_USER_DATA_ID(e->user_data);
	action_lv_group_focus(id);
	g_group = active_pbar_input_group(true);
	update_seektime(g_musicinfo.play_time(), 0);
	update_pbar_seektime();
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
	g_play_ctrl->playlist.select_id = g_play_ctrl->playlist.playing_id =
			g_play_ctrl->playlist.dir_count + index;
	action_msg_popup(0, false, 0, 0, 1);
	get_full_path_and_start_play();
}

void action_music_on_click(void *flowState, lv_event_t *e)
{
	int id = FLOW_USER_DATA_ID(e->user_data);
	int group = FLOW_USER_DATA_EXTRA(e->user_data);
	if (!g_backlight_onoff) {
		return __action_change_backlight_status();
	}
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
	} else if (group == 4 && id == WIDGET_ID_IDC_MUSIC_LIST_CLOSE) {
		hide_list(true);
		g_group = action_input_set_group(g_vbar_group);
	} else if (g_group == g_list_group) {
		return __action_list_on_click(flowState, e);
	} else {
		g_group = action_input_set_group(g_vbar_group);
	}
}

void action_music_on_screen_unload(void *flowState, lv_event_t *e)
{
	/* Unsubscribe display notify topic when screen unloads (screen lifecycle binding) */
	subscribe_display_notify_topic(false);

	if (g_timer) {
		lv_timer_del(g_timer);
		g_timer = NULL;
	}
	if (g_pos_timer) {
		lv_timer_del(g_pos_timer);
		g_pos_timer = NULL;
	}
	if (g_FB_timer) {
		lv_timer_del(g_FB_timer);
		g_FB_timer = NULL;
	}
	action_msg_popup(0, false, 0, 0, 1);
	if (g_av) {
		g_av->SpectrumStop();
	}
	reset_spectrum();
	pthread_mutex_lock(&g_spectrum_mtx);
	if (g_spectrum_data) {
		::free(g_spectrum_data);
		g_spectrum_data = NULL;
	}
	pthread_mutex_unlock(&g_spectrum_mtx);
	
	flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_TOP_SETTING, true);
}

void action_music_on_playlist_scroll(void *flowState, lv_event_t *e)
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
void action_music_list_item_on_defocus(void *flowState, lv_event_t * e) { }
void action_music_list_item_on_focus(void *flowState, lv_event_t * e) { }
void action_music_on_click(void *flowState, lv_event_t * e) { }
void action_music_on_key(void *flowState, lv_event_t * e) { }
void action_music_on_playlist_scroll(void *flowState, lv_event_t * e) { }
void action_music_on_screen_load(void *flowState, lv_event_t * e) { }
void action_music_on_screen_unload(void *flowState, lv_event_t * e) { }
#endif
