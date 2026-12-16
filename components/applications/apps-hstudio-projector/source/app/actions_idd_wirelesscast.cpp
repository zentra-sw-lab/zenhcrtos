#include "screens.h"
#include "actions.h"
#ifdef CONFIG_ENABLE_SCREEN_ID_IDD_WIRELESSCAST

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

#ifdef __linux__
#define CAST_HCLINK_APK_CONIG_URL	("http://172.16.12.81:80/hccast/linux/%s/hcprojector/HCFOTA.json")
#else
#define CAST_HCLINK_APK_CONIG_URL	("http://172.16.12.81:80/hccast/rtos/%s/hcprojector/HCFOTA.json")
#endif

#define KEY_REPEAT_INTERVAL 220

#define ACTION_USER_EVENT_MSG_YOUTUBE_CONNECT                   ACTION_USER_EVENT(SCREEN_ID_IDD_WIRELESSCAST, 0)
#define ACTION_USER_EVENT_MSG_PHONE_CONNECT                     ACTION_USER_EVENT(SCREEN_ID_IDD_WIRELESSCAST, 1)
#define ACTION_USER_EVENT_MSG_WIFI_SCANNING                     ACTION_USER_EVENT(SCREEN_ID_IDD_WIRELESSCAST, 2)
#define ACTION_USER_EVENT_MSG_MIRA_CONNECTING                   ACTION_USER_EVENT(SCREEN_ID_IDD_WIRELESSCAST, 3)
#define ACTION_USER_EVENT_MSG_MIRA_OBTAINING_IP                 ACTION_USER_EVENT(SCREEN_ID_IDD_WIRELESSCAST, 4)
#define ACTION_USER_EVENT_MSG_AIR_PLAY_MUSIC                    ACTION_USER_EVENT(SCREEN_ID_IDD_WIRELESSCAST, 5)
#define ACTION_USER_EVENT_MSG_WIFI_CONNECTING                   ACTION_USER_EVENT(SCREEN_ID_IDD_WIRELESSCAST, 6)
#define ACTION_USER_EVENT_MSG_HIDDEN                            ACTION_USER_EVENT(SCREEN_ID_IDD_WIRELESSCAST, 7)
#define ACTION_USER_EVENT_CAST_PLAY_STOP                        ACTION_USER_EVENT(SCREEN_ID_IDD_WIRELESSCAST, 8)
#define ACTION_USER_EVENT_CAST_PLAY_READY                       ACTION_USER_EVENT(SCREEN_ID_IDD_WIRELESSCAST, 9)
#define ACTION_USER_EVENT_CAST_GET_DURATION                     ACTION_USER_EVENT(SCREEN_ID_IDD_WIRELESSCAST, 10)
#define ACTION_USER_EVENT_CAST_UPDATE_DURATION                  ACTION_USER_EVENT(SCREEN_ID_IDD_WIRELESSCAST, 11)
#define ACTION_USER_EVENT_CAST_UPDATE_POSITION                  ACTION_USER_EVENT(SCREEN_ID_IDD_WIRELESSCAST, 12)
#define ACTION_USER_EVENT_CAST_STATE_PLAYING                    ACTION_USER_EVENT(SCREEN_ID_IDD_WIRELESSCAST, 13)
#define ACTION_USER_EVENT_CAST_UPDATE_PAUSED                    ACTION_USER_EVENT(SCREEN_ID_IDD_WIRELESSCAST, 14)
#define ACTION_USER_EVENT_CAST_STATE_SEEK                       ACTION_USER_EVENT(SCREEN_ID_IDD_WIRELESSCAST, 15)
#define ACTION_USER_EVENT_CAST_DIAL_START                       ACTION_USER_EVENT(SCREEN_ID_IDD_WIRELESSCAST, 16)
#define ACTION_USER_EVENT_CAST_DLNA_MOVIE_START                 ACTION_USER_EVENT(SCREEN_ID_IDD_WIRELESSCAST, 17)
#define ACTION_USER_EVENT_CAST_DLNA_MUSIC_START                 ACTION_USER_EVENT(SCREEN_ID_IDD_WIRELESSCAST, 18)
#define ACTION_USER_EVENT_CAST_DLNA_PHOTO_START                 ACTION_USER_EVENT(SCREEN_ID_IDD_WIRELESSCAST, 19)
#define ACTION_USER_EVENT_CAST_MIRA_START                       ACTION_USER_EVENT(SCREEN_ID_IDD_WIRELESSCAST, 20)
#define ACTION_USER_EVENT_CAST_AIRCAST_START                    ACTION_USER_EVENT(SCREEN_ID_IDD_WIRELESSCAST, 21)
#define ACTION_USER_EVENT_CAST_AIRMIRROR_START                  ACTION_USER_EVENT(SCREEN_ID_IDD_WIRELESSCAST, 22)
#define ACTION_USER_EVENT_CAST_STATE_BUFFERING                  ACTION_USER_EVENT(SCREEN_ID_IDD_WIRELESSCAST, 23)
#define ACTION_USER_EVENT_CAST_PLAY_OVER                        ACTION_USER_EVENT(SCREEN_ID_IDD_WIRELESSCAST, 24)
#define ACTION_USER_EVENT_CAST_NOT_SUPPORT                      ACTION_USER_EVENT(SCREEN_ID_IDD_WIRELESSCAST, 25)
#define ACTION_USER_EVENT_CAST_UNSUPPORT_FORMAT                 ACTION_USER_EVENT(SCREEN_ID_IDD_WIRELESSCAST, 26)
#define ACTION_USER_EVENT_HID_DEVICE_STATUS                     ACTION_USER_EVENT(SCREEN_ID_IDD_WIRELESSCAST, 27)
#define ACTION_USER_EVENT_CAST_LOGO_CLOSE                       ACTION_USER_EVENT(SCREEN_ID_IDD_WIRELESSCAST, 28)
#define ACTION_USER_EVENT_CAST_HCLINK_START                     ACTION_USER_EVENT(SCREEN_ID_IDD_WIRELESSCAST, 29)
#define ACTION_USER_EVENT_CAST_HCLINK_UPGRADE_START             ACTION_USER_EVENT(SCREEN_ID_IDD_WIRELESSCAST, 30)
#define ACTION_USER_EVENT_CAST_HCLINK_SCREEN_LOCK               ACTION_USER_EVENT(SCREEN_ID_IDD_WIRELESSCAST, 31)
#define ACTION_USER_EVENT_CAST_HCLINK_SCREEN_UNLOCK             ACTION_USER_EVENT(SCREEN_ID_IDD_WIRELESSCAST, 32)

static uint64_t g_last_seek_time;
static lv_group_t *g_group;
static int32_t g_wirelesscast_objs[] = {
	WIDGET_ID_IDD_WIRELESSCAST,
};

typedef enum {
	CAST_NONE = 0,
	CAST_DIAL,
	CAST_DLNA,
	CAST_MIRA,
	CAST_AIRCAST,
	CAST_AIRMIRROR,
	CAST_HCLINK,
} cast_type;

typedef enum {
	CAST_MOVIE = 0,
	CAST_MUSIC,
	CAST_PHOTO,
	CAST_INVALID,
} dlna_media_type;

struct msg_ctrl {
	int arg1;
	int arg2;
};

static bool g_wirelesscast_setting_overlay = false;

struct bt_ctrl {
	int status;
	char name[64];
};

struct play_ctrl {
	int play_time;
	int total_time;
	int codec_time;
	bool is_codec;
	bool is_playing;
	bool is_live;
	char name[32];
	char tmp_buf[128];
	char dlna_media[32];
	char codec_str[100];
	char buffing_str[100];
};

static lv_timer_t *g_timer;
static lv_timer_t *g_pos_timer;
static lv_timer_t *g_back_timer;
static lv_timer_t *g_cast_exit_timer;
static struct play_ctrl *g_play_ctrl;
static struct bt_ctrl g_bt_ctrl = { 0 };
static struct msg_ctrl g_msg_ctrl = { 0, 0 };
static int g_cast_type = 0;
static char g_cast_type_map[6][16] = { "None", "DIAL", "DLNA", "Mira", "Aircast", "Airmirror" };
static int g_dlna_media = 0;
static char g_dlna_media_map[4][16] = { "Movie", "Music", "Photo", "Invalid" };
static HSVC::CastAirApi *g_cast_air = nullptr;
static HSVC::CastDlnaApi *g_cast_dlna = nullptr;
static HSVC::CastDialApi *g_cast_dial = nullptr;
static HSVC::CastMiraApi *g_cast_mira = nullptr;
static HSVC::CastHclinkApi *g_cast_hclink = nullptr;
static HSVC::CastHidApi *g_cast_hid = nullptr;
static HSVC::VdecApi *g_vdec = nullptr;
static HSVC::CastPropertyApi *g_setting_cast = nullptr;
static HSVC::SystemPropertyApi *g_sys_prop = nullptr;
static int32_t g_air_session_id = INVALID_SESSION_ID;
static int32_t g_dlna_session_id = INVALID_SESSION_ID;
static int32_t g_dial_session_id = INVALID_SESSION_ID;
static int32_t g_mira_session_id = INVALID_SESSION_ID;
static int32_t g_hclink_session_id = INVALID_SESSION_ID;
static idv_struct_network_infoValue g_net_info;
static idv_struct_wirelesscast_infoValue g_wirelesscast_info;
static idv_struct_wirelesscast_video_playinfoValue g_playinfo;
static idv_struct_setting_bluetooth_infoValue g_bluetooth_info;
static char g_product_id[16] = {0};
static unsigned int g_fw_version = 0;

static void timer_hide_back(lv_timer_t *timer);

static void init_display_items(void)
{
	if (!g_group)
		g_group = action_lv_group_create(g_wirelesscast_objs, ACTION_ARRAY_SIZE(g_wirelesscast_objs));
	action_input_set_group(g_group);
}

static void cast_logo_on(HsvcVideoLogoType logo_type)
{
	if (g_vdec)
		g_vdec->LogoOn(logo_type, HSVC_DIS_TYPE_HD, HSVC_DIS_LAYER_MAIN);
}

static int cast_logo_off(int keepLogo)
{
	if (g_vdec)
		g_vdec->LogoOff(keepLogo);
	return 0;
}

static void hide_vbar(bool hidden)
{
	if (g_dlna_media == CAST_PHOTO)
		return;
	if (hidden) {
		lv_timer_pause(g_timer);
		flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_WIRELESSCAST_VIDEO_PLAY_BAR, true);
	} else {
		lv_timer_reset(g_timer);
		lv_timer_resume(g_timer);
		flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_WIRELESSCAST_VIDEO_PLAY_BAR, false);
	}
}

static void timer_hide_vbar(lv_timer_t *timer)
{
	hide_vbar(true);
}

static void hide_back(bool hidden)
{
	if (hidden) {
		if (g_back_timer)
			lv_timer_pause(g_back_timer);
		flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_WIRELESSCAST_BACK, true);
	} else {
		if (g_back_timer == NULL) {
			g_back_timer = lv_timer_create(timer_hide_back, 5000, NULL);
			lv_timer_set_repeat_count(g_back_timer, -1);
			lv_timer_reset(g_back_timer);
		}
		lv_timer_reset(g_back_timer);
		lv_timer_resume(g_back_timer);
		flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_WIRELESSCAST_BACK, false);
	}
}

static void timer_hide_back(lv_timer_t *timer)
{
	hide_back(true);
}

static int32_t __get_seektime_step(void)
{
	if (g_playinfo.total_time() < 4050)
		return 15;
	return (int32_t)(g_playinfo.total_time() / ((60 * 1000) / KEY_REPEAT_INTERVAL));
}

static void update_seektime(int32_t playtime, int32_t offset)
{
	if (!g_play_ctrl->is_playing)
		return;
	if (g_play_ctrl->is_live)
		return;

	int32_t t = playtime + offset;
	if (t < 0)
		t = 0;
	if (t > g_playinfo.total_time())
		t = g_playinfo.total_time();

	if (g_cast_type == CAST_DLNA) {
		g_cast_dlna->Seek(t);
	} else if (g_cast_type == CAST_AIRCAST) {
		g_cast_air->Seek(t);
	} else if (g_cast_type == CAST_DIAL) {
		g_cast_dial->Seek(t);
	}
	g_playinfo.play_time(t);
	printf("%s() t = %ld\r\n", __func__, t);
}

static void timer_get_pos(lv_timer_t *timer)
{
	uint32_t position = 0;
	if (g_cast_type == CAST_DLNA) {
		position = g_cast_dlna->GetPosition();
	} else if (g_cast_type == CAST_AIRCAST) {
		position = g_cast_air->GetPosition();
	} else if (g_cast_type == CAST_DIAL) {
		position = g_cast_dial->GetPosition();
	}
	g_play_ctrl->play_time = position;
	if (g_cast_type == CAST_DLNA || g_cast_type == CAST_AIRCAST || g_cast_type == CAST_DIAL)
		action_input_user_event_no_wait(ACTION_USER_EVENT_CAST_UPDATE_POSITION);
}

static void av_get_duration(void)
{
	uint32_t duration = 0;
	if (!g_pos_timer) {
		g_pos_timer = lv_timer_create(timer_get_pos, 1000, NULL);
		lv_timer_reset(g_pos_timer);
	}

	if (g_cast_type == CAST_DLNA) {
		g_play_ctrl->is_live = g_play_ctrl->is_live || g_cast_dlna->IsLive();
		if (!g_play_ctrl->is_live)
			duration = g_cast_dlna->GetDuration();
	} else if (g_cast_type == CAST_AIRCAST) {
		g_play_ctrl->is_live = g_play_ctrl->is_live || g_cast_air->IsLive();
		if (!g_play_ctrl->is_live)
			duration = g_cast_air->GetDuration();
	} else if (g_cast_type == CAST_DIAL) {
		g_play_ctrl->is_live = g_play_ctrl->is_live || g_cast_dial->IsLive();
		if (!g_play_ctrl->is_live)
			duration = g_cast_dial->GetDuration();
	}

	g_play_ctrl->total_time = duration;
	action_input_user_event_force(ACTION_USER_EVENT_CAST_UPDATE_DURATION);
}

static void set_wirelesscast_msg(int resourceID, ...)
{
	char msg_font[100] = { 0 };
	const char *msg = get_var_ids(get_var_idv_language_id(), resourceID);
	va_list args;
	va_start(args, resourceID);
	vsnprintf(msg_font, sizeof(msg_font), msg, args);
	va_end(args);
	set_var_idv_wirelesscast_msg_text(msg_font);
	flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_WIRELESSCAST_MSG, false);
}

static void hide_wirelesscast_msg(void)
{
	set_var_idv_wirelesscast_msg_text("");
	flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_WIRELESSCAST_MSG, true);
}

static void init_wirelesscast_info(void)
{
	if (!g_play_ctrl)
		g_play_ctrl = (struct play_ctrl *)::malloc(sizeof(play_ctrl));
	if (!g_play_ctrl) {
		printf("%s() %d malloc failed\n", __func__, __LINE__);
		return;
	}
	memset(g_play_ctrl, 0, sizeof(play_ctrl));

	if (g_timer == NULL) {
		g_timer = lv_timer_create(timer_hide_vbar, 5000, NULL);
		lv_timer_set_repeat_count(g_timer, -1);
		lv_timer_reset(g_timer);
		lv_timer_pause(g_timer);
	}

	hide_wirelesscast_msg();
	g_wirelesscast_info = flow::getGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_WIRELESSCAST_INFO);
	g_wirelesscast_info.wirelesscast_hide(false);
	g_wirelesscast_info.wirelesscast_video_hide(true);
	g_wirelesscast_info.wirelesscast_cast_video_hide(true);

	g_playinfo = flow::getGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_WIRELESSCAST_VIDEO_PLAYINFO);
	g_playinfo.play_time(0);
	g_playinfo.total_time(1);
	g_playinfo.playing(false);
	g_playinfo.name(g_play_ctrl->name);
	g_playinfo.media_type(g_play_ctrl->dlna_media);
	g_playinfo.play_time_str(action_string_get_time(g_play_ctrl->tmp_buf, sizeof(g_play_ctrl->tmp_buf), 0));
	g_playinfo.total_time_str(action_string_get_time(g_play_ctrl->tmp_buf, sizeof(g_play_ctrl->tmp_buf), 0));
}

static void reset_playinfo(void)
{
	if (g_cast_exit_timer) {
		lv_timer_del(g_cast_exit_timer);
		g_cast_exit_timer = NULL;
	}
	g_playinfo.play_time(0);
	g_playinfo.total_time(1);
	g_playinfo.playing(false);
	g_playinfo.name(g_play_ctrl->name);
	g_playinfo.media_type(g_play_ctrl->dlna_media);
	g_playinfo.play_time_str(action_string_get_time(g_play_ctrl->tmp_buf, sizeof(g_play_ctrl->tmp_buf), 0));
	g_playinfo.total_time_str(action_string_get_time(g_play_ctrl->tmp_buf, sizeof(g_play_ctrl->tmp_buf), 0));
	flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_WIRELESSCAST_VIDEO_MEDIA_TYPE, true);
	g_play_ctrl->is_codec = false;
	g_play_ctrl->is_playing = false;
	g_play_ctrl->is_live = false;
	action_msg_popup(WIDGET_ID_IDC_TOP_MSG, false, 0);
}

static void net_notify_callback(Consumer *consumer, const Topic *topic, const Request *request)
{
	HsvcNetMgrNotifyTopic *notify = (HsvcNetMgrNotifyTopic *)request->data;
	(void)consumer;
	(void)topic;

	printf("%s() %d %d\n", __func__, __LINE__, notify->notifyType);
	switch (notify->notifyType) {
	case HSVC_NETMGR_NOTIFY_WIFI_CONNECTING:
		action_input_user_event_force(ACTION_USER_EVENT_MSG_WIFI_CONNECTING);
		break;
	case HSVC_NETMGR_NOTIFY_WIFI_SCANNING:
		action_input_user_event_force(ACTION_USER_EVENT_MSG_WIFI_SCANNING);
		break;
	case HSVC_NETMGR_NOTIFY_WIFI_SCAN_FINISH:
	case HSVC_NETMGR_NOTIFY_WIFI_CONNECT_SUCCESS:
	case HSVC_NETMGR_NOTIFY_WIFI_CONNECT_TIMEOUT:
	case HSVC_NETMGR_NOTIFY_WIFI_CONNECT_PWD_ERROR:
	case HSVC_NETMGR_NOTIFY_WIFI_CONNECT_GET_IP_FAIL:
	case HSVC_NETMGR_NOTIFY_WIFI_CONNECT_SSID_NOT_FOUND:
		action_input_user_event_force(ACTION_USER_EVENT_MSG_HIDDEN);
		break;
	case HSVC_NETMGR_NOTIFY_P2P_CONNECTING:
		action_input_user_event_force(ACTION_USER_EVENT_MSG_MIRA_CONNECTING);
		break;
	case HSVC_NETMGR_NOTIFY_P2P_GOT_IP:
		g_msg_ctrl.arg1 = notify->p2p.ch;
		action_input_user_event_force(ACTION_USER_EVENT_MSG_MIRA_OBTAINING_IP);
		break;
	case HSVC_NETMGR_NOTIFY_P2P_DISCONNECTED:
		action_input_user_event_force(ACTION_USER_EVENT_MSG_HIDDEN);
		break;
	default:
		break;
	}
}

static void cast_air_notify_callback(Consumer *consumer, const Topic *topic, const Request *request)
{
	HsvcCastAirNotifyTopic *notify = (HsvcCastAirNotifyTopic *)request->data;
	(void)consumer;
	(void)topic;

	printf("%s() %d %d\n", __func__, __LINE__, notify->notifyType);
	switch (notify->notifyType) {
	case HSVC_CAST_AIR_NOTIFY_MIRROR_PREPARE_START:
		action_input_user_event_force(ACTION_USER_EVENT_CAST_AIRMIRROR_START);
		break;
	case HSVC_CAST_AIR_NOTIFY_MEDIA_PREPARE_START:
		action_input_user_event_force(ACTION_USER_EVENT_CAST_AIRCAST_START);
		break;
	case HSVC_CAST_AIR_NOTIFY_MUSIC_START:
		action_input_user_event_force(ACTION_USER_EVENT_MSG_AIR_PLAY_MUSIC);
		break;
	case HSVC_CAST_AIR_NOTIFY_MUSIC_STOP:
		action_input_user_event_force(ACTION_USER_EVENT_MSG_HIDDEN);
		break;
	case HSVC_CAST_AIR_NOTIFY_MEDIA_PREPARE_STOP:
	case HSVC_CAST_AIR_NOTIFY_MIRROR_PREPARE_STOP:
		action_input_user_event_force(ACTION_USER_EVENT_CAST_PLAY_STOP);
		break;
	case HSVC_CAST_AIR_NOTIFY_MEDIA_STATE_READY:
		action_input_user_event_force(ACTION_USER_EVENT_CAST_PLAY_READY);
		break;
	case HSVC_CAST_AIR_NOTIFY_MEDIA_STATE_SEEK:
		action_input_user_event_interval(ACTION_USER_EVENT_CAST_STATE_SEEK, &g_last_seek_time, 500);
		break;
	case HSVC_CAST_AIR_NOTIFY_MEDIA_STATE_BUFFERING:
		printf("HSVC_CAST_AIR_NOTIFY_MEDIA_BUFFERING %s\n", notify->extraInfo);
		strncpy(g_play_ctrl->buffing_str, notify->extraInfo, sizeof(g_play_ctrl->buffing_str) - 1);
		action_input_user_event_force(ACTION_USER_EVENT_CAST_STATE_BUFFERING);
		break;
	case HSVC_CAST_AIR_NOTIFY_MEDIA_STATE_PLAYING:
		action_input_user_event_force(ACTION_USER_EVENT_CAST_STATE_PLAYING);
		break;
	case HSVC_CAST_AIR_NOTIFY_MEDIA_STATE_PAUSED:
		action_input_user_event_force(ACTION_USER_EVENT_CAST_UPDATE_PAUSED);
		break;
	case HSVC_CAST_AIR_NOTIFY_MEDIA_STATE_EOS:
	case HSVC_CAST_AIR_NOTIFY_MEDIA_STATE_READ_TIMEOUT:
		action_input_user_event_force(ACTION_USER_EVENT_CAST_PLAY_OVER);
		break;
	case HSVC_CAST_AIR_NOTIFY_MEDIA_STATE_NOT_SUPPORT:
		strncpy(g_play_ctrl->codec_str, notify->extraInfo, sizeof(g_play_ctrl->codec_str) - 1);
		action_input_user_event_force(ACTION_USER_EVENT_CAST_NOT_SUPPORT);
		break;
	case HSVC_CAST_AIR_NOTIFY_MEDIA_STATE_UNSUPPORT_FORMAT:
		strncpy(g_play_ctrl->codec_str, notify->extraInfo, sizeof(g_play_ctrl->codec_str) - 1);
		action_input_user_event_force(ACTION_USER_EVENT_CAST_UNSUPPORT_FORMAT);
		break;
	default:
		break;
	}
}

static void cast_dlna_notify_callback(Consumer *consumer, const Topic *topic, const Request *request)
{
	HsvcCastDlnaNotifyTopic *notify = (HsvcCastDlnaNotifyTopic *)request->data;
	(void)consumer;
	(void)topic;

	printf("%s() %d %d\n", __func__, __LINE__, notify->notifyType);
	switch (notify->notifyType) {
	case HSVC_CAST_DLNA_NOTIFY_MEDIA_PREPARE_START:
		printf("HSVC_CAST_DLNA_NOTIFY_MEDIA_PREPARE_START media type : %d\n", notify->mediaType);
		if (notify->mediaType == HSVC_CAST_DLNA_MEDIA_MOVIE)
			action_input_user_event_force(ACTION_USER_EVENT_CAST_DLNA_MOVIE_START);
		if (notify->mediaType == HSVC_CAST_DLNA_MEDIA_MUSIC)
			action_input_user_event_force(ACTION_USER_EVENT_CAST_DLNA_MUSIC_START);
		if (notify->mediaType == HSVC_CAST_DLNA_MEDIA_PHOTO)
			action_input_user_event_force(ACTION_USER_EVENT_CAST_DLNA_PHOTO_START);
		break;
	case HSVC_CAST_DLNA_NOTIFY_MEDIA_PREPARE_STOP:
		action_input_user_event_force(ACTION_USER_EVENT_CAST_PLAY_STOP);
		break;
	case HSVC_CAST_DLNA_NOTIFY_MEDIA_STATE_READY:
		action_input_user_event_force(ACTION_USER_EVENT_CAST_PLAY_READY);
		break;
	case HSVC_CAST_DLNA_NOTIFY_MEDIA_STATE_SEEK:
		action_input_user_event_interval(ACTION_USER_EVENT_CAST_STATE_SEEK, &g_last_seek_time, 500);
		break;
	case HSVC_CAST_DLNA_NOTIFY_MEDIA_STATE_BUFFERING:
		printf("HSVC_CAST_DLNA_NOTIFY_MEDIA_BUFFERING %s\n", notify->extraInfo);
		strncpy(g_play_ctrl->buffing_str, notify->extraInfo, sizeof(g_play_ctrl->buffing_str) - 1);
		action_input_user_event_force(ACTION_USER_EVENT_CAST_STATE_BUFFERING);
		break;
	case HSVC_CAST_DLNA_NOTIFY_MEDIA_STATE_PLAYING:
		action_input_user_event_force(ACTION_USER_EVENT_CAST_STATE_PLAYING);
		break;
	case HSVC_CAST_DLNA_NOTIFY_MEDIA_STATE_PAUSED:
		action_input_user_event_force(ACTION_USER_EVENT_CAST_UPDATE_PAUSED);
		break;
	case HSVC_CAST_DLNA_NOTIFY_MEDIA_STATE_EOS:
	case HSVC_CAST_DLNA_NOTIFY_MEDIA_STATE_READ_TIMEOUT:
		action_input_user_event_force(ACTION_USER_EVENT_CAST_PLAY_OVER);
		break;
	case HSVC_CAST_DLNA_NOTIFY_MEDIA_STATE_NOT_SUPPORT:
		strncpy(g_play_ctrl->codec_str, notify->extraInfo, sizeof(g_play_ctrl->codec_str) - 1);
		action_input_user_event_force(ACTION_USER_EVENT_CAST_NOT_SUPPORT);
		break;
	case HSVC_CAST_DLNA_NOTIFY_MEDIA_STATE_UNSUPPORT_FORMAT:
		strncpy(g_play_ctrl->codec_str, notify->extraInfo, sizeof(g_play_ctrl->codec_str) - 1);
		action_input_user_event_force(ACTION_USER_EVENT_CAST_UNSUPPORT_FORMAT);
		break;
	default:
		break;
	}
}

static void cast_dial_notify_callback(Consumer *consumer, const Topic *topic, const Request *request)
{
	HsvcCastDialNotifyTopic *notify = (HsvcCastDialNotifyTopic *)request->data;
	(void)consumer;
	(void)topic;

	printf("%s() %d %d\n", __func__, __LINE__, notify->notifyType);
	switch (notify->notifyType) {
	case HSVC_CAST_DIAL_NOTIFY_MEDIA_PREPARE_START:
		action_input_user_event_force(ACTION_USER_EVENT_CAST_DIAL_START);
		break;
	case HSVC_CAST_DIAL_NOTIFY_CONNECTING:
		action_input_user_event_force(ACTION_USER_EVENT_MSG_YOUTUBE_CONNECT);
		break;
	case HSVC_CAST_DIAL_NOTIFY_CONNECTED:
		action_input_user_event_force(ACTION_USER_EVENT_MSG_PHONE_CONNECT);
		break;
	case HSVC_CAST_DIAL_NOTIFY_CONNECT_FAILED:
	case HSVC_CAST_DIAL_NOTIFY_DISCONNECTED_ALL:
		action_input_user_event_force(ACTION_USER_EVENT_MSG_HIDDEN);
		break;
	case HSVC_CAST_DIAL_NOTIFY_MEDIA_PREPARE_STOP:
		action_input_user_event_force(ACTION_USER_EVENT_CAST_PLAY_STOP);
		break;
	case HSVC_CAST_DIAL_NOTIFY_MEDIA_STATE_READY:
		action_input_user_event_force(ACTION_USER_EVENT_CAST_PLAY_READY);
		break;
	case HSVC_CAST_DIAL_NOTIFY_MEDIA_STATE_SEEK:
		action_input_user_event_interval(ACTION_USER_EVENT_CAST_STATE_SEEK, &g_last_seek_time, 500);
		break;
	case HSVC_CAST_DIAL_NOTIFY_MEDIA_STATE_BUFFERING:
		printf("HSVC_CAST_DLNA_NOTIFY_MEDIA_BUFFERING %s\n", notify->extraInfo);
		strncpy(g_play_ctrl->buffing_str, notify->extraInfo, sizeof(g_play_ctrl->buffing_str) - 1);
		action_input_user_event_force(ACTION_USER_EVENT_CAST_STATE_BUFFERING);
		break;
	case HSVC_CAST_DIAL_NOTIFY_MEDIA_STATE_PLAYING:
		action_input_user_event_force(ACTION_USER_EVENT_CAST_STATE_PLAYING);
		break;
	case HSVC_CAST_DIAL_NOTIFY_MEDIA_STATE_PAUSED:
		action_input_user_event_force(ACTION_USER_EVENT_CAST_UPDATE_PAUSED);
		break;
	case HSVC_CAST_DIAL_NOTIFY_MEDIA_STATE_EOS:
	case HSVC_CAST_DIAL_NOTIFY_MEDIA_STATE_READ_TIMEOUT:
		action_input_user_event_force(ACTION_USER_EVENT_CAST_PLAY_OVER);
		break;
	case HSVC_CAST_DIAL_NOTIFY_MEDIA_STATE_NOT_SUPPORT:
		strncpy(g_play_ctrl->codec_str, notify->extraInfo, sizeof(g_play_ctrl->codec_str) - 1);
		action_input_user_event_force(ACTION_USER_EVENT_CAST_NOT_SUPPORT);
		break;
	case HSVC_CAST_DIAL_NOTIFY_MEDIA_STATE_UNSUPPORT_FORMAT:
		strncpy(g_play_ctrl->codec_str, notify->extraInfo, sizeof(g_play_ctrl->codec_str) - 1);
		action_input_user_event_force(ACTION_USER_EVENT_CAST_UNSUPPORT_FORMAT);
		break;
	default:
		break;
	}
}

static void cast_mira_notify_callback(Consumer *consumer, const Topic *topic, const Request *request)
{
	HsvcCastMiraNotifyTopic *notify = (HsvcCastMiraNotifyTopic *)request->data;
	(void)consumer;
	(void)topic;

	printf("%s() %d %d\n", __func__, __LINE__, notify->notifyType);
	switch (notify->notifyType) {
	case HSVC_CAST_MIRA_NOTIFY_MIRA_RESET:
		if (!g_net_info.wifi_connecting())
			action_input_user_event_force(ACTION_USER_EVENT_MSG_HIDDEN);
		break;
	case HSVC_CAST_MIRA_NOTIFY_MEDIA_PREPARE_START:
		action_input_user_event_force(ACTION_USER_EVENT_CAST_MIRA_START);
		break;
	case HSVC_CAST_MIRA_NOTIFY_MEDIA_PREPARE_STOP:
		action_input_user_event_force(ACTION_USER_EVENT_CAST_PLAY_STOP);
		break;
	default:
		break;
	}
}

static void hclink_notify_callback(Consumer *consumer, const Topic *topic, const Request *request)
{
	HsvcCastHclinkNotifyTopic *notify = (HsvcCastHclinkNotifyTopic *)request->data;
	(void)consumer;
	(void)topic;

	printf("%s %d\n", __func__, notify->notifyType);
	switch (notify->notifyType) {
	case HSVC_CAST_HCLINK_NOTIFY_MEDIA_PREPARE_START:
		action_input_user_event_force(ACTION_USER_EVENT_CAST_HCLINK_START);
		break;
	case HSVC_CAST_HCLINK_NOTIFY_MEDIA_PREPARE_STOP:
		action_input_user_event_force(ACTION_USER_EVENT_CAST_PLAY_STOP);
		break;
	case HSVC_CAST_HCLINK_NOTIFY_UPGRADE_START:
		action_input_user_event_force(ACTION_USER_EVENT_CAST_HCLINK_UPGRADE_START);
		break;
	case HSVC_CAST_HCLINK_NOTIFY_SCREEN_LOCK:
		action_input_user_event_force(ACTION_USER_EVENT_CAST_HCLINK_SCREEN_LOCK);
		break;
	case HSVC_CAST_HCLINK_NOTIFY_SCREEN_UNLOCK:
		action_input_user_event_force(ACTION_USER_EVENT_CAST_HCLINK_SCREEN_UNLOCK);
		break;
	case HSVC_CAST_HCLINK_NOTIFY_APK_PACKAGE_URL:
		set_var_idv_wirelesscast_hclink_apk_url(notify->apkPackageUrl);
		break;
	default:
		break;
	}
}

static void bt_notify_callback(Consumer *consumer, const Topic *topic, const Request *request)
{
	HsvcBtNotifyTopic *notify = (HsvcBtNotifyTopic *)request->data;
	(void)consumer;
	(void)topic;

	printf("%s() %d %d\n", __func__, __LINE__, notify->notifyType);
	switch (notify->notifyType) {
	case HSVC_BT_NOTIFY_HID_DEVICE_STATUS:
		g_bt_ctrl.status = notify->hidDevSta.status;
		if (strlen(notify->hidDevSta.name) > 0)
			strncpy(g_bt_ctrl.name, notify->hidDevSta.name, sizeof(g_bt_ctrl.name) - 1);
		action_input_user_event_force(ACTION_USER_EVENT_HID_DEVICE_STATUS);
		break;
	default:
		break;
	}
}

static void subscribe_air_notify_topic(bool subscribe)
{
	Topic topic = TOPIC_HSVC_CAST_AIR_NOTIFY;
	Consumer c1 = { .identity = INVALID_IDENTITY, .Notify = cast_air_notify_callback };
	if (subscribe)
		SAMGR_SubscribeTopic(&topic, &c1);
	else
		SAMGR_UnsubscribeTopic(&topic, &c1);
}

static void subscribe_mira_notify_topic(bool subscribe)
{
	Topic topic = TOPIC_HSVC_CAST_MIRA_NOTIFY;
	Consumer c1 = { .identity = INVALID_IDENTITY, .Notify = cast_mira_notify_callback };
	if (subscribe)
		SAMGR_SubscribeTopic(&topic, &c1);
	else
		SAMGR_UnsubscribeTopic(&topic, &c1);
}

static void subscribe_hclink_notify_topic(bool subscribe)
{
	Topic topic = TOPIC_HSVC_CAST_HCLINK_NOTIFY;
	Consumer c1 = { .identity = INVALID_IDENTITY, .Notify = hclink_notify_callback };
	if (subscribe) {
		SAMGR_SubscribeTopic(&topic, &c1);
	} else {
		SAMGR_UnsubscribeTopic(&topic, &c1);
	}
}

static void subscribe_dial_notify_topic(bool subscribe)
{
	Topic topic = TOPIC_HSVC_CAST_DIAL_NOTIFY;
	Consumer c1 = { .identity = INVALID_IDENTITY, .Notify = cast_dial_notify_callback };
	if (subscribe)
		SAMGR_SubscribeTopic(&topic, &c1);
	else
		SAMGR_UnsubscribeTopic(&topic, &c1);
}

static void subscribe_dlna_notify_topic(bool subscribe)
{
	Topic topic = TOPIC_HSVC_CAST_DLNA_NOTIFY;
	Consumer c1 = { .identity = INVALID_IDENTITY, .Notify = cast_dlna_notify_callback };
	if (subscribe)
		SAMGR_SubscribeTopic(&topic, &c1);
	else
		SAMGR_UnsubscribeTopic(&topic, &c1);
}

static void subscribe_net_notify_topic(bool subscribe)
{
	Topic topic = TOPIC_HSVC_NETMGR_NOTIFY;
	Consumer c1 = { .identity = INVALID_IDENTITY, .Notify = net_notify_callback };
	if (subscribe)
		SAMGR_SubscribeTopic(&topic, &c1);
	else
		SAMGR_UnsubscribeTopic(&topic, &c1);
}

static void subscribe_bt_notify_topic(bool subscribe)
{
	Topic topic = TOPIC_HSVC_BT_NOTIFY;
	Consumer c1 = { .identity = INVALID_IDENTITY, .Notify = bt_notify_callback };
	if (subscribe)
		SAMGR_SubscribeTopic(&topic, &c1);
	else
		SAMGR_UnsubscribeTopic(&topic, &c1);
}

static void on_close_dlna_session(int32_t sessionId, void *cookie)
{
	(void)sessionId;
	(void)cookie;

	g_dlna_session_id = INVALID_SESSION_ID;
	subscribe_dlna_notify_topic(false);
}

static void on_close_air_session(int32_t sessionId, void *cookie)
{
	(void)sessionId;
	(void)cookie;

	g_air_session_id = INVALID_SESSION_ID;
	subscribe_air_notify_topic(false);
}

static void on_close_mira_session(int32_t sessionId, void *cookie)
{
	(void)sessionId;
	(void)cookie;

	g_mira_session_id = INVALID_SESSION_ID;
	subscribe_mira_notify_topic(false);
}

static void on_close_hclink_session(int32_t sessionId, void *cookie)
{
	(void)sessionId;
	(void)cookie;

	g_hclink_session_id = INVALID_SESSION_ID;
	subscribe_hclink_notify_topic(false);
}

static void on_close_dial_session(int32_t sessionId, void *cookie)
{
	(void)sessionId;
	(void)cookie;

	g_dial_session_id = INVALID_SESSION_ID;
	subscribe_dial_notify_topic(false);
}

static void __action_on_screen_load_main(const ScreenArgs &args, void *flowState, lv_event_t * e)
{
	bool setting_overlay = g_wirelesscast_setting_overlay;
	g_wirelesscast_setting_overlay = false;

	init_display_items();
	if (!setting_overlay) {
		init_wirelesscast_info();
		cast_logo_on(HSVC_LOGO_TYPE_CAST_ENTRY);
	}

	g_net_info = flow::getGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_NETWORK_INFO);
	g_bluetooth_info = flow::getGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_SETTING_BLUETOOTH_INFO);
	subscribe_net_notify_topic(true);
	subscribe_bt_notify_topic(true);

	if (!g_sys_prop) {
		g_sys_prop = new HSVC::SystemPropertyApi();

		g_fw_version = g_sys_prop->GetSystemFirmwareVersion();
		std::vector<char> product_id;
		g_sys_prop->GetSystemProductId(product_id);
		memcpy(g_product_id, product_id.data(),
			product_id.size() < sizeof(g_product_id) ?
			product_id.size() : sizeof(g_product_id));
	}

	if (g_air_session_id == INVALID_SESSION_ID) {
		g_air_session_id = SAMGR_CreateSession("CastAir");
		action_register_session(g_air_session_id);
		subscribe_air_notify_topic(true);
		Binder binder = { on_close_air_session, NULL };
		SAMGR_AddSessionBinder(g_air_session_id, &binder, NULL);

		if (!g_cast_air)
			g_cast_air = new HSVC::CastAirApi();
		if (g_cast_air->IsServiceValid()) {
			g_cast_air->OpenSession(g_air_session_id);
			g_cast_air->StartAirService();
		}
	}

	if (g_dlna_session_id == INVALID_SESSION_ID) {
		g_dlna_session_id = SAMGR_CreateSession("CastDlna");
		action_register_session(g_dlna_session_id);
		subscribe_dlna_notify_topic(true);
		Binder binder = { on_close_dlna_session, NULL };
		SAMGR_AddSessionBinder(g_dlna_session_id, &binder, NULL);

		if (!g_cast_dlna)
			g_cast_dlna = new HSVC::CastDlnaApi();
		if (g_cast_dlna->IsServiceValid()) {
			g_cast_dlna->OpenSession(g_dlna_session_id);
			g_cast_dlna->StartService();
		}
	}

	if (g_dial_session_id == INVALID_SESSION_ID) {
		g_dial_session_id = SAMGR_CreateSession("CastDial");
		action_register_session(g_dial_session_id);
		subscribe_dial_notify_topic(true);
		Binder binder = { on_close_dial_session, NULL };
		SAMGR_AddSessionBinder(g_dial_session_id, &binder, NULL);

		if (!g_cast_dial)
			g_cast_dial = new HSVC::CastDialApi();
		if (g_cast_dial->IsServiceValid()) {
			g_cast_dial->OpenSession(g_dial_session_id);
			g_cast_dial->StartService();
		}
	}

	if (g_mira_session_id == INVALID_SESSION_ID) {
		g_mira_session_id = SAMGR_CreateSession("CastMira");
		action_register_session(g_mira_session_id);
		subscribe_mira_notify_topic(true);
		Binder binder = { on_close_mira_session, NULL };
		SAMGR_AddSessionBinder(g_mira_session_id, &binder, NULL);

		if (!g_cast_mira)
			g_cast_mira = new HSVC::CastMiraApi();
		if (g_cast_mira->IsServiceValid()) {
			g_cast_mira->OpenSession(g_mira_session_id);
			g_cast_mira->StartService();
		}
		
	}

	if (g_hclink_session_id == INVALID_SESSION_ID) {
		g_hclink_session_id = SAMGR_CreateSession("CastHclink");
		action_register_session(g_hclink_session_id);
		subscribe_hclink_notify_topic(true);
		Binder binder = { on_close_hclink_session, NULL };
		SAMGR_AddSessionBinder(g_mira_session_id, &binder, NULL);

		if (!g_cast_hclink)
			g_cast_hclink = new HSVC::CastHclinkApi();
		if (g_cast_hclink->IsServiceValid()) {
			HsvcCastHclinkSetArgsReq req = {0};
			HsvcCastHclinkSetArgsReq &args = req;

			req.firmwareVer = g_fw_version;
			strncpy(req.productId, g_product_id, sizeof(req.productId));
			snprintf(req.upgConfigUrl, sizeof(req.upgConfigUrl), CAST_HCLINK_APK_CONIG_URL, g_product_id);
			g_cast_hclink->OpenSession(g_hclink_session_id);
			g_cast_hclink->SetArgs(args);
			g_cast_hclink->StartService();
		}
	}

	if (!g_setting_cast)
		g_setting_cast = new HSVC::CastPropertyApi();
}

void action_wirelesscast_on_screen_load(void *flowState, lv_event_t * e)
{
	if (!g_vdec)
		g_vdec = new HSVC::VdecApi();

	action_exec_screen_load(__action_on_screen_load_main, flowState, e);
}

static void cast_set_rotate(void)
{
	HsvcPropertyCastMirrorRotate cur_rotate = (HsvcPropertyCastMirrorRotate)g_setting_cast->GetMirrorRotate();
	HsvcPropertyCastMirrorRotate next_rotate;
	
	if (cur_rotate == HSVC_PROPERTY_CAST_MIRROR_ROTATE_0)
		next_rotate = HSVC_PROPERTY_CAST_MIRROR_ROTATE_270;
	else if (cur_rotate == HSVC_PROPERTY_CAST_MIRROR_ROTATE_270)
		next_rotate = HSVC_PROPERTY_CAST_MIRROR_ROTATE_0;

	g_setting_cast->SetMirrorRotate(next_rotate);
	g_setting_cast->SaveAll();
}

static void av_trigger_start_play(void)
{
	if (g_cast_type == CAST_DIAL)
		g_cast_dial->TrigerStartPlay();
	else if (g_cast_type == CAST_DLNA)
		g_cast_dlna->TrigerStartPlay();
	else if (g_cast_type == CAST_MIRA)
		g_cast_mira->TrigerStartPlay();
	else if (g_cast_type == CAST_AIRCAST)
		g_cast_air->TrigerStartPlay();
	else if (g_cast_type == CAST_AIRMIRROR)
		g_cast_air->TrigerStartPlay();
	else if (g_cast_type == CAST_HCLINK)
		g_cast_hclink->TrigerStartPlay();
	printf("%s()\r\n", __func__);
}

static void av_stop_playing(void)
{
	if (g_cast_type == CAST_DIAL)
		g_cast_dial->Stop();
	else if (g_cast_type == CAST_DLNA)
		g_cast_dlna->Stop();
	else if (g_cast_type == CAST_MIRA)
		g_cast_mira->Stop();
	else if (g_cast_type == CAST_AIRCAST)
		g_cast_air->Stop();
	else if (g_cast_type == CAST_AIRMIRROR)
		g_cast_air->Stop();
	else if (g_cast_type == CAST_HCLINK)
		g_cast_hclink->Stop();	
	printf("%s()\r\n", __func__);
}

static void av_trigger_stop_play(void)
{
	if (g_cast_type == CAST_DIAL)
		g_cast_dial->TrigerStopPlay();
	else if (g_cast_type == CAST_DLNA)
		g_cast_dlna->TrigerStopPlay();
	else if (g_cast_type == CAST_MIRA)
		g_cast_mira->TrigerStopPlay();
	else if (g_cast_type == CAST_AIRCAST)
		g_cast_air->TrigerStopPlay();
	else if (g_cast_type == CAST_AIRMIRROR)
		g_cast_air->TrigerStopPlay();
	else if (g_cast_type == CAST_HCLINK)
		g_cast_hclink->TrigerStopPlay();
	printf("%s()\r\n", __func__);
}

static void av_playpause(void)
{
	if (!g_play_ctrl->is_playing)
		return;
	if (g_play_ctrl->is_live)
		return;

	bool playing = g_playinfo.playing();
	if (playing) {
		if (g_cast_type == CAST_DIAL)
			g_cast_dial->Pause();
		else if (g_cast_type == CAST_DLNA)
			g_cast_dlna->Pause();
		else if (g_cast_type == CAST_AIRCAST)
			g_cast_air->Pause();
	} else {
		if (g_cast_type == CAST_DIAL)
			g_cast_dial->Resume();
		else if (g_cast_type == CAST_DLNA)
			g_cast_dlna->Resume();
		else if (g_cast_type == CAST_AIRCAST)
			g_cast_air->Resume();
	}
	g_playinfo.playing(!playing);
	printf("%s() playing = %d\r\n", __func__, playing);
}

static void update_duration(void)
{
	if (g_play_ctrl->is_live) {
		g_playinfo.total_time(1);
		g_playinfo.total_time_str("LIVE");
	} else {
		g_playinfo.total_time(g_play_ctrl->total_time);
		g_playinfo.total_time_str(action_string_get_time(g_play_ctrl->tmp_buf, sizeof(g_play_ctrl->tmp_buf), g_play_ctrl->total_time));
	}
	flow::setGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_WIRELESSCAST_VIDEO_PLAYINFO, g_playinfo);
}

static void update_position(void)
{
	if (!g_play_ctrl->is_playing)
		return;
	g_playinfo.play_time(g_play_ctrl->play_time);
	g_playinfo.play_time_str(action_string_get_time(g_play_ctrl->tmp_buf, sizeof(g_play_ctrl->tmp_buf), g_play_ctrl->play_time));
	flow::setGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_WIRELESSCAST_VIDEO_PLAYINFO, g_playinfo);
}

static void __action_cast_play_over(void)
{
	cast_logo_off(0);
	cast_logo_on(HSVC_LOGO_TYPE_CAST_ENTRY);
	g_wirelesscast_info.wirelesscast_hide(false);
	g_wirelesscast_info.wirelesscast_video_hide(true);
	g_wirelesscast_info.wirelesscast_cast_video_hide(true);
	g_cast_type = CAST_NONE;
	set_var_idv_top_buffing_str("100%");
	hide_back(true);
	action_msg_popup(WIDGET_ID_IDC_TOP_MSG, false, 0);
	flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_WIRELESSCAST_BACK, false);
}

void action_wirelesscast_on_key(void *flowState, lv_event_t * e)
{
	uint32_t key = action_key_event_get_key(e);
	if (key == HVK_ESCAPE) {
		if (g_cast_type == CAST_NONE) {
			return action_push_screen(SCREEN_ID_IDD_MAIN, LV_SCR_LOAD_ANIM_NONE, 0, 0);
		} else if (g_play_ctrl->is_codec){
			__action_cast_play_over();
			if (g_cast_exit_timer) {
				lv_timer_del(g_cast_exit_timer);
				g_cast_exit_timer = NULL;
			}
		} else {
			av_stop_playing();
		}
	} else if (key == HVK_EPG) {
		action_transfer_session_all(SCREEN_ID_IDD_SETTING_VIDEO);
		action_set_screen_load_args(SCREEN_ID_IDD_SETTING_VIDEO, ScreenArgs("opacity", 100));
		g_wirelesscast_setting_overlay = true;
		return action_push_screen(SCREEN_ID_IDD_SETTING_VIDEO, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (key == HVK_GREEN) {
		if (g_cast_type == CAST_NONE) {
			action_transfer_session_all(SCREEN_ID_IDD_SETTING_KEYSTONE);
			return action_push_screen(SCREEN_ID_IDD_SETTING_KEYSTONE, LV_SCR_LOAD_ANIM_NONE, 0, 0);
		}
	} else if (key == HVK_MENU) {
		if (g_cast_type == CAST_NONE) {
			action_transfer_session_all(SCREEN_ID_IDD_SOURCE);
			return action_push_screen(SCREEN_ID_IDD_SOURCE, LV_SCR_LOAD_ANIM_NONE, 0, 0);
		}
	} else if (key == HVK_ENTER) {
		if (g_cast_type == CAST_MIRA || g_cast_type == CAST_AIRMIRROR || g_cast_type == CAST_HCLINK) {
			cast_set_rotate();
		} else if ((g_cast_type == CAST_DIAL || g_cast_type == CAST_DLNA || g_cast_type == CAST_AIRCAST) && g_dlna_media != CAST_PHOTO) {
			if (g_playinfo.playing() && !g_play_ctrl->is_live)
				lv_timer_pause(g_timer);
			av_playpause();
			hide_vbar(false);
		}
	} else if (key == HVK_LEFT) {
		if (g_cast_type == CAST_DIAL || g_cast_type == CAST_DLNA || g_cast_type == CAST_AIRCAST) {
			if (g_dlna_media != CAST_PHOTO) {
				int32_t offset = __get_seektime_step();
				update_seektime(g_playinfo.play_time(), -offset);
				hide_vbar(false);
			}
		}
	} else if (key == HVK_RIGHT) {
		if (g_cast_type == CAST_DIAL || g_cast_type == CAST_DLNA || g_cast_type == CAST_AIRCAST) {
			if (g_dlna_media != CAST_PHOTO) {
				int32_t offset = __get_seektime_step();
				update_seektime(g_playinfo.play_time(), offset);
				hide_vbar(false);
			}
		}
	} else if (key == ACTION_USER_EVENT_CAST_MIRA_START) {
		hide_back(false);
		g_cast_type = CAST_MIRA;
		cast_logo_off(0);
		reset_playinfo();
		g_wirelesscast_info.wirelesscast_hide(true);
		g_wirelesscast_info.wirelesscast_video_hide(true);
		g_wirelesscast_info.wirelesscast_cast_video_hide(false);
		flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_WIRELESSCAST_VIDEO_MEDIA_TYPE, true);
		av_trigger_start_play();
		hide_wirelesscast_msg();
	} else if (key == ACTION_USER_EVENT_CAST_HCLINK_START) {
		hide_back(false);
		g_cast_type = CAST_HCLINK;
		cast_logo_off(0);
		reset_playinfo();
		g_wirelesscast_info.wirelesscast_hide(true);
		g_wirelesscast_info.wirelesscast_video_hide(true);
		g_wirelesscast_info.wirelesscast_cast_video_hide(false);
		flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_WIRELESSCAST_VIDEO_MEDIA_TYPE, true);
		av_trigger_start_play();
		hide_wirelesscast_msg();
	} else if (key == ACTION_USER_EVENT_CAST_AIRMIRROR_START) {
		hide_back(false);
		g_cast_type = CAST_AIRMIRROR;
		cast_logo_off(0);
		reset_playinfo();
		g_wirelesscast_info.wirelesscast_hide(true);
		g_wirelesscast_info.wirelesscast_video_hide(true);
		g_wirelesscast_info.wirelesscast_cast_video_hide(false);
		flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_WIRELESSCAST_VIDEO_MEDIA_TYPE, true);
		av_trigger_start_play();
		hide_wirelesscast_msg();
	} else if (key == ACTION_USER_EVENT_CAST_AIRCAST_START) {
		hide_back(false);
		g_cast_type = CAST_AIRCAST;
		action_input_user_event_force(ACTION_USER_EVENT_CAST_LOGO_CLOSE);
		strncpy(g_play_ctrl->name, g_cast_type_map[g_cast_type], sizeof(g_play_ctrl->name));
		reset_playinfo();
		g_wirelesscast_info.wirelesscast_hide(true);
		g_wirelesscast_info.wirelesscast_video_hide(false);
		g_wirelesscast_info.wirelesscast_cast_video_hide(true);
		flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_WIRELESSCAST_VIDEO_MEDIA_TYPE, true);
		av_trigger_start_play();
		hide_wirelesscast_msg();
		set_var_idv_top_buffing_str("0%");
	} else if (key == ACTION_USER_EVENT_CAST_DIAL_START) {
		hide_back(false);
		g_cast_type = CAST_DIAL;
		action_input_user_event_force(ACTION_USER_EVENT_CAST_LOGO_CLOSE);
		strncpy(g_play_ctrl->name, g_cast_type_map[g_cast_type], sizeof(g_play_ctrl->name));
		reset_playinfo();
		g_wirelesscast_info.wirelesscast_hide(true);
		g_wirelesscast_info.wirelesscast_video_hide(false);
		g_wirelesscast_info.wirelesscast_cast_video_hide(true);
		flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_WIRELESSCAST_VIDEO_MEDIA_TYPE, true);
		av_trigger_start_play();
		set_var_idv_top_buffing_str("0%");
	} else if (key == ACTION_USER_EVENT_CAST_DLNA_MOVIE_START) {
		hide_back(false);
		g_cast_type = CAST_DLNA;
		g_dlna_media = CAST_MOVIE;
		cast_logo_off(0);
		strncpy(g_play_ctrl->name, g_cast_type_map[g_cast_type], sizeof(g_play_ctrl->name));
		strncpy(g_play_ctrl->dlna_media, g_dlna_media_map[g_dlna_media], sizeof(g_play_ctrl->dlna_media));
		reset_playinfo();
		g_wirelesscast_info.wirelesscast_hide(true);
		g_wirelesscast_info.wirelesscast_video_hide(false);
		g_wirelesscast_info.wirelesscast_cast_video_hide(true);
		flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_WIRELESSCAST_VIDEO_MEDIA_TYPE, true);
		av_trigger_start_play();
		hide_wirelesscast_msg();
		set_var_idv_top_buffing_str("0%");
	} else if (key == ACTION_USER_EVENT_CAST_DLNA_MUSIC_START) {
		hide_back(false);
		g_cast_type = CAST_DLNA;
		g_dlna_media = CAST_MUSIC;
		cast_logo_off(0);
		strncpy(g_play_ctrl->name, g_cast_type_map[g_cast_type], sizeof(g_play_ctrl->name));
		strncpy(g_play_ctrl->dlna_media, g_dlna_media_map[g_dlna_media], sizeof(g_play_ctrl->dlna_media));
		reset_playinfo();
		g_wirelesscast_info.wirelesscast_hide(true);
		g_wirelesscast_info.wirelesscast_video_hide(false);
		g_wirelesscast_info.wirelesscast_cast_video_hide(true);
		hide_wirelesscast_msg();
		flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_WIRELESSCAST_VIDEO_MEDIA_TYPE, false);
		av_trigger_start_play();
		set_var_idv_top_buffing_str("0%");
	} else if (key == ACTION_USER_EVENT_CAST_DLNA_PHOTO_START) {
		hide_back(false);
		g_cast_type = CAST_DLNA;
		g_dlna_media = CAST_PHOTO;
		cast_logo_off(0);
		strncpy(g_play_ctrl->name, g_cast_type_map[g_cast_type], sizeof(g_play_ctrl->name));
		strncpy(g_play_ctrl->dlna_media, g_dlna_media_map[g_dlna_media], sizeof(g_play_ctrl->dlna_media));
		reset_playinfo();
		g_wirelesscast_info.wirelesscast_hide(true);
		g_wirelesscast_info.wirelesscast_video_hide(false);
		g_wirelesscast_info.wirelesscast_cast_video_hide(true);
		hide_wirelesscast_msg();
		flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_WIRELESSCAST_VIDEO_MEDIA_TYPE, false);
		av_trigger_start_play();
		set_var_idv_top_buffing_str("0%");
		flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_WIRELESSCAST_VIDEO_PLAY_BAR, true);
	} else if (key == ACTION_USER_EVENT_CAST_PLAY_READY) {
		hide_vbar(false);
		av_get_duration();
		g_playinfo.playing(true);
		g_play_ctrl->codec_time = 0;
		g_play_ctrl->is_playing = true;
		if (g_cast_type == CAST_DLNA && g_dlna_media == CAST_MUSIC)
			cast_logo_on(HSVC_LOGO_TYPE_MUSIC);
		flow::setGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_WIRELESSCAST_VIDEO_PLAYINFO, g_playinfo);
		set_var_idv_top_buffing_str("100%");
	} else if (key == ACTION_USER_EVENT_CAST_UPDATE_DURATION) {
		update_duration();
	} else if (key == ACTION_USER_EVENT_CAST_UPDATE_POSITION) {
		update_position();
	} else if (key == ACTION_USER_EVENT_CAST_STATE_PLAYING) {
		hide_vbar(false);
		g_playinfo.playing(true);
		flow::setGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_WIRELESSCAST_VIDEO_PLAYINFO, g_playinfo);
	} else if (key == ACTION_USER_EVENT_CAST_UPDATE_PAUSED) {
		hide_vbar(false);
		lv_timer_pause(g_timer);
		g_playinfo.playing(false);
		flow::setGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_WIRELESSCAST_VIDEO_PLAYINFO, g_playinfo);
	} else if (key == ACTION_USER_EVENT_CAST_STATE_BUFFERING) {
		set_var_idv_top_buffing_str(g_play_ctrl->buffing_str);
	} else if (key == ACTION_USER_EVENT_CAST_STATE_SEEK) {
		hide_vbar(false);
	} else if (key == ACTION_USER_EVENT_CAST_PLAY_STOP) {
		av_trigger_stop_play();
		__action_cast_play_over();
	} else if (key == ACTION_USER_EVENT_CAST_PLAY_OVER) {
		__action_cast_play_over();
	} else if (key == ACTION_USER_EVENT_CAST_UNSUPPORT_FORMAT) {
		const char *msg = NULL;
		char msg_str[256] = { 0 };
		if (g_play_ctrl->codec_time <= 3) {
			g_play_ctrl->codec_time++;
			msg = get_var_ids(get_var_idv_language_id(), TEXTS_IDS_PLAYBACK_ERROR_RETRY);
		} else {
			msg = get_var_ids(get_var_idv_language_id(), TEXTS_IDS_PLAYBACK_ERROR);
		}
		snprintf(msg_str, sizeof(msg_str), msg, g_play_ctrl->codec_str);
		set_var_idv_top_text_msg(msg_str);
		action_msg_popup(WIDGET_ID_IDC_TOP_MSG, true, 0);
	} else if (key == ACTION_USER_EVENT_CAST_NOT_SUPPORT) {
		const char *msg = NULL;
		char msg_str[256] = { 0 };
		g_play_ctrl->is_codec = true;
		if (g_play_ctrl->codec_time <= 3) {
			g_play_ctrl->codec_time++;
			msg = get_var_ids(get_var_idv_language_id(), TEXTS_IDS_PLAYBACK_ERROR_RETRY);
		} else {
			msg = get_var_ids(get_var_idv_language_id(), TEXTS_IDS_PLAYBACK_ERROR);
		}
		snprintf(msg_str, sizeof(msg_str), msg, g_play_ctrl->codec_str);
		set_var_idv_top_text_msg(msg_str);
		action_msg_popup(WIDGET_ID_IDC_TOP_MSG, true, 5000);
		g_cast_exit_timer = lv_timer_create(
			[](lv_timer_t *timer) {
				action_input_user_event_force(ACTION_USER_EVENT_CAST_PLAY_OVER);
				lv_timer_del(timer);
				g_cast_exit_timer = NULL;
			},
			5000,
			NULL
		);
	} else if (key == ACTION_USER_EVENT_HID_DEVICE_STATUS) {
		g_bluetooth_info.hid_enable(true);
		g_bluetooth_info.status(g_bt_ctrl.status);
		g_bluetooth_info.bluetooth_name(g_bt_ctrl.name);
	} else if (key == ACTION_USER_EVENT_CAST_LOGO_CLOSE) {
		cast_logo_off(0);
	} else if (key == ACTION_USER_EVENT_MSG_YOUTUBE_CONNECT) {
		set_wirelesscast_msg(TEXTS_IDS_YTB_CONNECTING);
	} else if (key == ACTION_USER_EVENT_MSG_PHONE_CONNECT) {
		set_wirelesscast_msg(TEXTS_IDS_PHONE_CONNECTED);
	} else if (key == ACTION_USER_EVENT_MSG_WIFI_SCANNING) {
		set_wirelesscast_msg(TEXTS_IDS_WIFI_SCANNING);
	} else if (key == ACTION_USER_EVENT_MSG_MIRA_CONNECTING) {
		set_wirelesscast_msg(TEXTS_IDS_MIRA_CONNECTING);
	} else if (key == ACTION_USER_EVENT_MSG_MIRA_OBTAINING_IP) {
		set_wirelesscast_msg(TEXTS_IDS_MIRA_OBTAINING_IP, g_msg_ctrl.arg1);
	} else if (key == ACTION_USER_EVENT_MSG_AIR_PLAY_MUSIC) {
		set_wirelesscast_msg(TEXTS_IDS_AIR_PLAY_MUSIC);
	} else if (key == ACTION_USER_EVENT_MSG_WIFI_CONNECTING) {
		set_wirelesscast_msg(TEXTS_IDS_WIFI_CONNECTING);
	} else if (key == ACTION_USER_EVENT_MSG_HIDDEN) {
		hide_wirelesscast_msg();
		action_msg_popup(WIDGET_ID_IDC_TOP_MSG, false, 0);
	} else if (key == ACTION_USER_EVENT_CAST_HCLINK_SCREEN_LOCK) {
		const char *msg = get_var_ids(get_var_idv_language_id(), TEXTS_IDS_CAST_SCREEN_UNLOCK);
		set_var_idv_top_text_msg(msg);
		action_msg_popup(WIDGET_ID_IDC_TOP_MSG, true, 0);
	} else if (key == ACTION_USER_EVENT_CAST_HCLINK_SCREEN_UNLOCK) {
		action_msg_popup(WIDGET_ID_IDC_TOP_MSG, false, 0);
	} else if (key == ACTION_USER_EVENT_CAST_HCLINK_UPGRADE_START) {
		action_transfer_session_all(SCREEN_ID_IDD_UPGRADE);
		ScreenArgs args;
		args.Push("upg_type", 5);
		action_set_screen_load_args(SCREEN_ID_IDD_UPGRADE, args);
		return action_push_screen(SCREEN_ID_IDD_UPGRADE, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	}
}

void action_wirelesscast_on_click(void *flowState, lv_event_t * e)
{
	int id = FLOW_USER_DATA_ID(e->user_data);
	int group = FLOW_USER_DATA_EXTRA(e->user_data);
	if (g_cast_type == CAST_NONE) {
		if (id == WIDGET_ID_IDC_WIRELESSCAST_BACK) {
			return action_push_screen(SCREEN_ID_IDD_MAIN, LV_SCR_LOAD_ANIM_NONE, 0, 0);
		}
	} else if (g_cast_type == CAST_MIRA || g_cast_type == CAST_AIRMIRROR || g_cast_type == CAST_HCLINK) {
		hide_back(false);
		if (id == WIDGET_ID_IDC_WIRELESSCAST_BACK) {
			if (g_play_ctrl->is_codec)
				__action_cast_play_over();
			else
				return av_stop_playing();
		}
	}else if (g_cast_type == CAST_DIAL || g_cast_type == CAST_DLNA || g_cast_type == CAST_AIRCAST) {
		hide_back(false);
		if (id == WIDGET_ID_IDC_WIRELESSCAST_BACK) {
			if (g_play_ctrl->is_codec)
				__action_cast_play_over();
			else
				return av_stop_playing();
		}
		if (lv_obj_has_flag(action_get_obj(WIDGET_ID_IDC_WIRELESSCAST_VIDEO_PLAY_BAR), LV_OBJ_FLAG_HIDDEN)) {
			hide_vbar(false);
			return;
		}
		if (!g_play_ctrl->is_playing)
			return;
		if (id == WIDGET_ID_IDC_WIRELESSCAST_VIDEO_SLIDER) {
			if (g_play_ctrl->is_live) {
				update_position();
				update_duration();
				hide_vbar(false);
				return;
			}
			update_seektime(g_playinfo.play_time(), 0);
		} else if (id == WIDGET_ID_IDC_WIRELESSCAST_VIDEO_PLAYPAUSE) {
			if (g_play_ctrl->is_live) {
				update_position();
				update_duration();
				hide_vbar(false);
				return;
			}
			av_playpause();
		}
		hide_vbar(false);
	}
}

void action_wirelesscast_on_screen_unload(void *flowState, lv_event_t * e)
{
	if (g_wirelesscast_setting_overlay)
		return;

	subscribe_net_notify_topic(false);
	hide_wirelesscast_msg();

	if (g_timer) {
		lv_timer_del(g_timer);
		g_timer = NULL;
	}
	if (g_pos_timer) {
		lv_timer_del(g_pos_timer);
		g_pos_timer = NULL;
	}
	if (g_back_timer) {
		lv_timer_del(g_back_timer);
		g_back_timer = NULL;
	}
	if (g_play_ctrl) {
		::free(g_play_ctrl);
		g_play_ctrl = NULL;
	}
}

void action_wirelesscast_on_screen_unloaded(void *flowState, lv_event_t *e)
{
	if (g_wirelesscast_setting_overlay)
		return;

	cast_logo_off(0);
}
#else
void action_wirelesscast_on_click(void *flowState, lv_event_t * e) { }
void action_wirelesscast_on_key(void *flowState, lv_event_t * e) { }
void action_wirelesscast_on_screen_load(void *flowState, lv_event_t * e) { }
void action_wirelesscast_on_screen_unload(void *flowState, lv_event_t * e) { }
void action_wirelesscast_on_screen_unloaded(void *flowState, lv_event_t * e) { }
#endif
