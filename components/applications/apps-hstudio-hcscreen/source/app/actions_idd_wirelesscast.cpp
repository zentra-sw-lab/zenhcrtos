#include "screens.h"
#ifdef CONFIG_ENABLE_SCREEN_ID_IDD_WIRELESSCAST

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <pthread.h>
#include <vector>
#include <hsvc/hsvc_api.hpp>

#include "screens.h"
#include "images.h"
#include "fonts.h"
#include "flows.h"
#include "actions.h"
#include "vars.h"
#include "styles.h"
#include "ui.h"
#include "eez-flow.h"
#include "structs.h"
#include "actions_common.hpp"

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
#define ACTION_USER_EVENT_CAST_UPDATE_DURATION                  ACTION_USER_EVENT(SCREEN_ID_IDD_WIRELESSCAST, 10)
#define ACTION_USER_EVENT_CAST_UPDATE_POSITION                  ACTION_USER_EVENT(SCREEN_ID_IDD_WIRELESSCAST, 11)
#define ACTION_USER_EVENT_CAST_STATE_PLAYING                    ACTION_USER_EVENT(SCREEN_ID_IDD_WIRELESSCAST, 12)
#define ACTION_USER_EVENT_CAST_UPDATE_PAUSED                    ACTION_USER_EVENT(SCREEN_ID_IDD_WIRELESSCAST, 13)
#define ACTION_USER_EVENT_CAST_STATE_SEEK                       ACTION_USER_EVENT(SCREEN_ID_IDD_WIRELESSCAST, 14)
#define ACTION_USER_EVENT_CAST_DIAL_START                       ACTION_USER_EVENT(SCREEN_ID_IDD_WIRELESSCAST, 15)
#define ACTION_USER_EVENT_CAST_DLNA_MOVIE_START                 ACTION_USER_EVENT(SCREEN_ID_IDD_WIRELESSCAST, 16)
#define ACTION_USER_EVENT_CAST_DLNA_MUSIC_START                 ACTION_USER_EVENT(SCREEN_ID_IDD_WIRELESSCAST, 17)
#define ACTION_USER_EVENT_CAST_DLNA_PHOTO_START                 ACTION_USER_EVENT(SCREEN_ID_IDD_WIRELESSCAST, 18)
#define ACTION_USER_EVENT_CAST_MIRA_START                       ACTION_USER_EVENT(SCREEN_ID_IDD_WIRELESSCAST, 19)
#define ACTION_USER_EVENT_CAST_AIRCAST_START                    ACTION_USER_EVENT(SCREEN_ID_IDD_WIRELESSCAST, 20)
#define ACTION_USER_EVENT_CAST_AIRMIRROR_START                  ACTION_USER_EVENT(SCREEN_ID_IDD_WIRELESSCAST, 21)
#define ACTION_USER_EVENT_CAST_STATE_BUFFERING                  ACTION_USER_EVENT(SCREEN_ID_IDD_WIRELESSCAST, 22)
#define ACTION_USER_EVENT_CAST_PLAY_OVER                        ACTION_USER_EVENT(SCREEN_ID_IDD_WIRELESSCAST, 23)
#define ACTION_USER_EVENT_CAST_NOT_SUPPORT                      ACTION_USER_EVENT(SCREEN_ID_IDD_WIRELESSCAST, 24)
#define ACTION_USER_EVENT_CAST_UNSUPPORT_FORMAT                 ACTION_USER_EVENT(SCREEN_ID_IDD_WIRELESSCAST, 25)
#define ACTION_USER_EVENT_CAST_SERVICE_START                    ACTION_USER_EVENT(SCREEN_ID_IDD_WIRELESSCAST, 26)
#define ACTION_USER_EVENT_NETMGR_WIFI_CONNECT_SUCCESS           ACTION_USER_EVENT(SCREEN_ID_IDD_WIRELESSCAST, 27)
#define ACTION_USER_EVENT_NETMGR_HOSTAP_UPDATE_STA_NUM          ACTION_USER_EVENT(SCREEN_ID_IDD_WIRELESSCAST, 28)
#define ACTION_USER_EVENT_NETMGR_WIFI_DISCONNECTED              ACTION_USER_EVENT(SCREEN_ID_IDD_WIRELESSCAST, 29)
#define ACTION_USER_EVENT_NETMGR_DEVICE_DETECTED                ACTION_USER_EVENT(SCREEN_ID_IDD_WIRELESSCAST, 30)
#define ACTION_USER_EVENT_GET_UPLOAD_DATA_START                 ACTION_USER_EVENT(SCREEN_ID_IDD_WIRELESSCAST, 31)
#define ACTION_USER_EVENT_START_ONLINE_UPGRADE                  ACTION_USER_EVENT(SCREEN_ID_IDD_WIRELESSCAST, 32)
#define ACTION_USER_EVENT_NETMGR_DEVICE_ACTIVATED               ACTION_USER_EVENT(SCREEN_ID_IDD_WIRELESSCAST, 33)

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

struct play_ctrl {
	int play_time;
	int total_time;
	int codec_time;
	bool is_codec;
	bool is_playing;
	char name[32];
	char tmp_buf[128];
	char dlna_media[32];
	char codec_str[100];
	char buffing_str[100];
	char cast_qr_text[256];
	char wechat_qr_text[256];
};

static lv_timer_t *g_timer;
static lv_timer_t *g_pos_timer;
static lv_timer_t *g_cast_exit_timer;
static struct play_ctrl *g_play_ctrl;
static struct msg_ctrl g_msg_ctrl = { 0, 0 };
static int g_cast_type = 0;
static char g_cast_type_map[6][16] = { "None", "DIAL", "DLNA", "Mira", "Aircast", "Airmirror" };
static int g_dlna_media = 0;
static char g_dlna_media_map[4][16] = { "Movie", "Music", "Photo", "Invalid" };
static bool g_key_rotate_en = false;
static HSVC::VdecApi *g_vdec = nullptr;
static HSVC::NetMgrApi *g_net = nullptr;
static HSVC::HttpdApi *g_httpd = nullptr;
static HSVC::CastAirApi *g_cast_air = nullptr;
static HSVC::CastDlnaApi *g_cast_dlna = nullptr;
static HSVC::CastDialApi *g_cast_dial = nullptr;
static HSVC::CastMiraApi *g_cast_mira = nullptr;
static HSVC::CastPropertyApi *g_setting_cast = nullptr;
static HSVC::SystemPropertyApi *g_system_prop = nullptr;
static int32_t g_air_session_id = INVALID_SESSION_ID;
static int32_t g_dlna_session_id = INVALID_SESSION_ID;
static int32_t g_dial_session_id = INVALID_SESSION_ID;
static int32_t g_mira_session_id = INVALID_SESSION_ID;
static int32_t g_httpd_session_id = INVALID_SESSION_ID;
static idv_struct_network_infoValue g_net_info;
static idv_struct_wirelesscast_infoValue g_wirelesscast_info;
static idv_struct_wirelesscast_video_playinfoValue g_playinfo;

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

static void update_seektime(int32_t playtime, int32_t offset)
{
	if (!g_play_ctrl->is_playing)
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
	action_input_user_event(ACTION_USER_EVENT_CAST_UPDATE_POSITION);
}

static void av_get_duration(void)
{
	uint32_t duration = 0;
	if (!g_pos_timer) {
		g_pos_timer = lv_timer_create(timer_get_pos, 1000, NULL);
		lv_timer_reset(g_pos_timer);
	}

	if (g_cast_type == CAST_DLNA) {
		duration = g_cast_dlna->GetDuration();
	} else if (g_cast_type == CAST_AIRCAST) {
		duration = g_cast_air->GetDuration();
	} else if (g_cast_type == CAST_DIAL) {
		duration = g_cast_dial->GetDuration();
	}

	g_play_ctrl->total_time = duration;
	action_input_user_event(ACTION_USER_EVENT_CAST_UPDATE_DURATION);
}

static void set_wirelesscast_msg(const char *msg, ...)
{
	char msg_font[100] = { 0 };
	va_list args;
	va_start(args, msg);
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
	action_msg_popup(WIDGET_ID_IDC_TOP_MSG, false, 0);
}

static void get_net_info(void)
{
	HsvcNetMgrNetInfo resp;
	if (g_net->GetNetInfo(resp) != 0) {
		printf("[Get Net Info failed]\r\n");
		return;
	}

	if (resp.state == HSVC_NETMGR_STATE_P2PSTA_CONNECTING) {
		g_net_info.wifi_connecting(true);
	} else if (resp.state == HSVC_NETMGR_STATE_P2PSTA_CONNECTED) {
		g_net_info.ap_mode(false);
		g_net_info.sta_ip(resp.sta.ip);
		g_net_info.quality(resp.sta.quality);
		g_net_info.sta_pwd(resp.sta.passwd);
		g_net_info.sta_ssid(resp.sta.ssid);
		g_net_info.wifi_connected(true);
	} else if (resp.state == HSVC_NETMGR_STATE_NODEVICE) {
		g_net_info.wifi_detecting(true);
	}
	g_net_info.ap_ip(resp.ap.ip);
	g_net_info.ap_pwd(resp.ap.passwd);
	g_net_info.ap_ssid(resp.ap.ssid);
	g_net_info.is_5g_supported(resp.is5GSupported);
}

static void net_notify_callback(Consumer *consumer, const Topic *topic, const Request *request)
{
	HsvcNetMgrNotifyTopic *notify = (HsvcNetMgrNotifyTopic *)request->data;
	(void)consumer;
	(void)topic;

	printf("%s() %d %d\n", __func__, __LINE__, notify->notifyType);
	switch (notify->notifyType) {
	case HSVC_NETMGR_NOTIFY_DEVICE_DETECTED:
		action_input_user_event(ACTION_USER_EVENT_NETMGR_DEVICE_DETECTED);
		break;
	case HSVC_NETMGR_NOTIFY_DEVICE_ACTIVATED:
		action_input_user_event(ACTION_USER_EVENT_NETMGR_DEVICE_ACTIVATED);
		break;
	case HSVC_NETMGR_NOTIFY_WIFI_CONNECTING:
		action_input_user_event(ACTION_USER_EVENT_MSG_WIFI_CONNECTING);
		break;
	case HSVC_NETMGR_NOTIFY_WIFI_SCANNING:
		action_input_user_event(ACTION_USER_EVENT_MSG_WIFI_SCANNING);
		break;
	case HSVC_NETMGR_NOTIFY_WIFI_DISCONNECTED:
		action_input_user_event(ACTION_USER_EVENT_NETMGR_WIFI_DISCONNECTED);
		break;
	case HSVC_NETMGR_NOTIFY_WIFI_SCAN_FINISH:
	case HSVC_NETMGR_NOTIFY_WIFI_CONNECT_TIMEOUT:
	case HSVC_NETMGR_NOTIFY_WIFI_CONNECT_PWD_ERROR:
	case HSVC_NETMGR_NOTIFY_WIFI_CONNECT_GET_IP_FAIL:
	case HSVC_NETMGR_NOTIFY_WIFI_CONNECT_SSID_NOT_FOUND:
		action_input_user_event(ACTION_USER_EVENT_MSG_HIDDEN);
		break;
	case HSVC_NETMGR_NOTIFY_WIFI_CONNECT_SUCCESS:
		action_input_user_event(ACTION_USER_EVENT_MSG_HIDDEN);
		action_input_user_event(ACTION_USER_EVENT_NETMGR_WIFI_CONNECT_SUCCESS);
		break;
	case HSVC_NETMGR_NOTIFY_P2P_CONNECTING:
		action_input_user_event(ACTION_USER_EVENT_MSG_MIRA_CONNECTING);
		break;
	case HSVC_NETMGR_NOTIFY_P2P_GOT_IP:
		g_msg_ctrl.arg1 = notify->p2p.ch;
		action_input_user_event(ACTION_USER_EVENT_MSG_MIRA_OBTAINING_IP);
		break;
	case HSVC_NETMGR_NOTIFY_P2P_DISCONNECTED:
		action_input_user_event(ACTION_USER_EVENT_MSG_HIDDEN);
		break;
	case HSVC_NETMGR_NOTIFY_HOSTAP_UPDATE_STA_NUM:
		printf("ap_num = %d\n", notify->value);
		g_net_info.ap_num(notify->value);
		action_input_user_event(ACTION_USER_EVENT_NETMGR_HOSTAP_UPDATE_STA_NUM);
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
		action_input_user_event(ACTION_USER_EVENT_CAST_AIRMIRROR_START);
		break;
	case HSVC_CAST_AIR_NOTIFY_MEDIA_PREPARE_START:
		action_input_user_event(ACTION_USER_EVENT_CAST_AIRCAST_START);
		break;
	case HSVC_CAST_AIR_NOTIFY_MUSIC_START:
		action_input_user_event(ACTION_USER_EVENT_MSG_AIR_PLAY_MUSIC);
		break;
	case HSVC_CAST_AIR_NOTIFY_MUSIC_STOP:
		action_input_user_event(ACTION_USER_EVENT_MSG_HIDDEN);
		break;
	case HSVC_CAST_AIR_NOTIFY_MEDIA_PREPARE_STOP:
	case HSVC_CAST_AIR_NOTIFY_MIRROR_PREPARE_STOP:
		action_input_user_event(ACTION_USER_EVENT_CAST_PLAY_STOP);
		break;
	case HSVC_CAST_AIR_NOTIFY_MEDIA_STATE_READY:
		action_input_user_event(ACTION_USER_EVENT_CAST_PLAY_READY);
		break;
	case HSVC_CAST_AIR_NOTIFY_MEDIA_STATE_SEEK:
		action_input_user_event_interval(ACTION_USER_EVENT_CAST_STATE_SEEK, &g_last_seek_time, 500);
		break;
	case HSVC_CAST_AIR_NOTIFY_MEDIA_STATE_BUFFERING:
		printf("HSVC_CAST_AIR_NOTIFY_MEDIA_BUFFERING %s\n", notify->extraInfo);
		strncpy(g_play_ctrl->buffing_str, notify->extraInfo, sizeof(g_play_ctrl->buffing_str) - 1);
		action_input_user_event(ACTION_USER_EVENT_CAST_STATE_BUFFERING);
		break;
	case HSVC_CAST_AIR_NOTIFY_MEDIA_STATE_PLAYING:
		action_input_user_event(ACTION_USER_EVENT_CAST_STATE_PLAYING);
		break;
	case HSVC_CAST_AIR_NOTIFY_MEDIA_STATE_PAUSED:
		action_input_user_event(ACTION_USER_EVENT_CAST_UPDATE_PAUSED);
		break;
	case HSVC_CAST_AIR_NOTIFY_MEDIA_STATE_EOS:
	case HSVC_CAST_AIR_NOTIFY_MEDIA_STATE_READ_TIMEOUT:
		action_input_user_event(ACTION_USER_EVENT_CAST_PLAY_OVER);
		break;
	case HSVC_CAST_AIR_NOTIFY_MEDIA_STATE_NOT_SUPPORT:
		strncpy(g_play_ctrl->codec_str, notify->extraInfo, sizeof(g_play_ctrl->codec_str) - 1);
		action_input_user_event(ACTION_USER_EVENT_CAST_NOT_SUPPORT);
		break;
	case HSVC_CAST_AIR_NOTIFY_MEDIA_STATE_UNSUPPORT_FORMAT:
		strncpy(g_play_ctrl->codec_str, notify->extraInfo, sizeof(g_play_ctrl->codec_str) - 1);
		action_input_user_event(ACTION_USER_EVENT_CAST_UNSUPPORT_FORMAT);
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
			action_input_user_event(ACTION_USER_EVENT_CAST_DLNA_MOVIE_START);
		if (notify->mediaType == HSVC_CAST_DLNA_MEDIA_MUSIC)
			action_input_user_event(ACTION_USER_EVENT_CAST_DLNA_MUSIC_START);
		if (notify->mediaType == HSVC_CAST_DLNA_MEDIA_PHOTO)
			action_input_user_event(ACTION_USER_EVENT_CAST_DLNA_PHOTO_START);
		break;
	case HSVC_CAST_DLNA_NOTIFY_MEDIA_PREPARE_STOP:
		action_input_user_event(ACTION_USER_EVENT_CAST_PLAY_STOP);
		break;
	case HSVC_CAST_DLNA_NOTIFY_MEDIA_STATE_READY:
		action_input_user_event(ACTION_USER_EVENT_CAST_PLAY_READY);
		break;
	case HSVC_CAST_DLNA_NOTIFY_MEDIA_STATE_SEEK:
		action_input_user_event_interval(ACTION_USER_EVENT_CAST_STATE_SEEK, &g_last_seek_time, 500);
		break;
	case HSVC_CAST_DLNA_NOTIFY_MEDIA_STATE_BUFFERING:
		printf("HSVC_CAST_DLNA_NOTIFY_MEDIA_BUFFERING %s\n", notify->extraInfo);
		strncpy(g_play_ctrl->buffing_str, notify->extraInfo, sizeof(g_play_ctrl->buffing_str) - 1);
		action_input_user_event(ACTION_USER_EVENT_CAST_STATE_BUFFERING);
		break;
	case HSVC_CAST_DLNA_NOTIFY_MEDIA_STATE_PLAYING:
		action_input_user_event(ACTION_USER_EVENT_CAST_STATE_PLAYING);
		break;
	case HSVC_CAST_DLNA_NOTIFY_MEDIA_STATE_PAUSED:
		action_input_user_event(ACTION_USER_EVENT_CAST_UPDATE_PAUSED);
		break;
	case HSVC_CAST_DLNA_NOTIFY_MEDIA_STATE_EOS:
	case HSVC_CAST_DLNA_NOTIFY_MEDIA_STATE_READ_TIMEOUT:
		action_input_user_event(ACTION_USER_EVENT_CAST_PLAY_OVER);
		break;
	case HSVC_CAST_DLNA_NOTIFY_MEDIA_STATE_NOT_SUPPORT:
		strncpy(g_play_ctrl->codec_str, notify->extraInfo, sizeof(g_play_ctrl->codec_str) - 1);
		action_input_user_event(ACTION_USER_EVENT_CAST_NOT_SUPPORT);
		break;
	case HSVC_CAST_DLNA_NOTIFY_MEDIA_STATE_UNSUPPORT_FORMAT:
		strncpy(g_play_ctrl->codec_str, notify->extraInfo, sizeof(g_play_ctrl->codec_str) - 1);
		action_input_user_event(ACTION_USER_EVENT_CAST_UNSUPPORT_FORMAT);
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
		action_input_user_event(ACTION_USER_EVENT_CAST_DIAL_START);
		break;
	case HSVC_CAST_DIAL_NOTIFY_CONNECTING:
		action_input_user_event(ACTION_USER_EVENT_MSG_YOUTUBE_CONNECT);
		break;
	case HSVC_CAST_DIAL_NOTIFY_CONNECTED:
		action_input_user_event(ACTION_USER_EVENT_MSG_PHONE_CONNECT);
		break;
	case HSVC_CAST_DIAL_NOTIFY_CONNECT_FAILED:
	case HSVC_CAST_DIAL_NOTIFY_DISCONNECTED_ALL:
		action_input_user_event(ACTION_USER_EVENT_MSG_HIDDEN);
		break;
	case HSVC_CAST_DIAL_NOTIFY_MEDIA_PREPARE_STOP:
		action_input_user_event(ACTION_USER_EVENT_CAST_PLAY_STOP);
		break;
	case HSVC_CAST_DIAL_NOTIFY_MEDIA_STATE_READY:
		action_input_user_event(ACTION_USER_EVENT_CAST_PLAY_READY);
		break;
	case HSVC_CAST_DIAL_NOTIFY_MEDIA_STATE_SEEK:
		action_input_user_event_interval(ACTION_USER_EVENT_CAST_STATE_SEEK, &g_last_seek_time, 500);
		break;
	case HSVC_CAST_DIAL_NOTIFY_MEDIA_STATE_BUFFERING:
		printf("HSVC_CAST_DLNA_NOTIFY_MEDIA_BUFFERING %s\n", notify->extraInfo);
		strncpy(g_play_ctrl->buffing_str, notify->extraInfo, sizeof(g_play_ctrl->buffing_str) - 1);
		action_input_user_event(ACTION_USER_EVENT_CAST_STATE_BUFFERING);
		break;
	case HSVC_CAST_DIAL_NOTIFY_MEDIA_STATE_PLAYING:
		action_input_user_event(ACTION_USER_EVENT_CAST_STATE_PLAYING);
		break;
	case HSVC_CAST_DIAL_NOTIFY_MEDIA_STATE_PAUSED:
		action_input_user_event(ACTION_USER_EVENT_CAST_UPDATE_PAUSED);
		break;
	case HSVC_CAST_DIAL_NOTIFY_MEDIA_STATE_EOS:
	case HSVC_CAST_DIAL_NOTIFY_MEDIA_STATE_READ_TIMEOUT:
		action_input_user_event(ACTION_USER_EVENT_CAST_PLAY_OVER);
		break;
	case HSVC_CAST_DIAL_NOTIFY_MEDIA_STATE_NOT_SUPPORT:
		strncpy(g_play_ctrl->codec_str, notify->extraInfo, sizeof(g_play_ctrl->codec_str) - 1);
		action_input_user_event(ACTION_USER_EVENT_CAST_NOT_SUPPORT);
		break;
	case HSVC_CAST_DIAL_NOTIFY_MEDIA_STATE_UNSUPPORT_FORMAT:
		strncpy(g_play_ctrl->codec_str, notify->extraInfo, sizeof(g_play_ctrl->codec_str) - 1);
		action_input_user_event(ACTION_USER_EVENT_CAST_UNSUPPORT_FORMAT);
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
			action_input_user_event(ACTION_USER_EVENT_MSG_HIDDEN);
		break;
	case HSVC_CAST_MIRA_NOTIFY_MEDIA_PREPARE_START:
		action_input_user_event(ACTION_USER_EVENT_CAST_MIRA_START);
		break;
	case HSVC_CAST_MIRA_NOTIFY_MEDIA_PREPARE_STOP:
		action_input_user_event(ACTION_USER_EVENT_CAST_PLAY_STOP);
		break;
	default:
		break;
	}
}

static void httpd_notify_callback(Consumer *consumer, const Topic *topic, const Request *request)
{
	HsvcCastMiraNotifyTopic *notify = (HsvcCastMiraNotifyTopic *)request->data;
	(void)consumer;
	(void)topic;

	printf("%s() %d %d\n", __func__, __LINE__, notify->notifyType);
	switch (notify->notifyType) {
	case HSVC_HTTPDMGR_GET_UPLOAD_DATA_START:
		action_input_user_event(ACTION_USER_EVENT_GET_UPLOAD_DATA_START);
		break;
	case HSVC_HTTPDMGR_START_ONLINE_UPGRADE:
		action_input_user_event(ACTION_USER_EVENT_START_ONLINE_UPGRADE);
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

static void subscribe_httpd_notify_topic(bool subscribe)
{
	Topic topic = TOPIC_HSVC_HTTPDMGR_NOTIFY;
	Consumer c1 = { .identity = INVALID_IDENTITY, .Notify = httpd_notify_callback };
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

static void on_close_dial_session(int32_t sessionId, void *cookie)
{
	(void)sessionId;
	(void)cookie;

	g_dial_session_id = INVALID_SESSION_ID;
	subscribe_dial_notify_topic(false);
}

static void on_close_httpd_session(int32_t sessionId, void *cookie)
{
	(void)sessionId;
	(void)cookie;

	g_httpd_session_id = INVALID_SESSION_ID;
	subscribe_httpd_notify_topic(false);
}

static void action_cast_service_start(void)
{
	printf("%s() %d\r\n", __func__, __LINE__);
	if (g_cast_air->IsServiceValid()) {
		g_cast_air->OpenSession(g_air_session_id);
		g_cast_air->StartAirService();
	}
	if (g_cast_dlna->IsServiceValid()) {
		g_cast_dlna->OpenSession(g_dlna_session_id);
		g_cast_dlna->StartService();
	}
	if (g_cast_dial->IsServiceValid()) {
		g_cast_dial->OpenSession(g_dial_session_id);
		g_cast_dial->StartService();
	}
	if (g_cast_mira->IsServiceValid()) {
		g_cast_mira->OpenSession(g_mira_session_id);
		g_cast_mira->StartService();
	}
}

static void action_on_screen_load_main(const ScreenArgs &args, void *flowState, lv_event_t * e)
{
	init_display_items();
	init_wirelesscast_info();
	cast_logo_on(HSVC_LOGO_TYPE_CAST_ENTRY);

	g_net_info = flow::getGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_NETWORK_INFO);
	subscribe_net_notify_topic(true);

	if (!g_system_prop)
		g_system_prop = new HSVC::SystemPropertyApi();
	g_system_prop->SetAirP2pEn(false);
	g_system_prop->SaveAll();

    if (g_air_session_id == INVALID_SESSION_ID) {
		g_air_session_id = SAMGR_CreateSession("CastAir");
		action_register_session(g_air_session_id);
		subscribe_air_notify_topic(true);
		Binder binder = { on_close_air_session, NULL };
		SAMGR_AddSessionBinder(g_air_session_id, &binder, NULL);

		if (!g_cast_air)
			g_cast_air = new HSVC::CastAirApi();
	}

	if (g_dlna_session_id == INVALID_SESSION_ID) {
		g_dlna_session_id = SAMGR_CreateSession("CastDlna");
		action_register_session(g_dlna_session_id);
		subscribe_dlna_notify_topic(true);
		Binder binder = { on_close_dlna_session, NULL };
		SAMGR_AddSessionBinder(g_dlna_session_id, &binder, NULL);

		if (!g_cast_dlna)
			g_cast_dlna = new HSVC::CastDlnaApi();
	}

	if (g_dial_session_id == INVALID_SESSION_ID) {
		g_dial_session_id = SAMGR_CreateSession("CastDial");
		action_register_session(g_dial_session_id);
		subscribe_dial_notify_topic(true);
		Binder binder = { on_close_dial_session, NULL };
		SAMGR_AddSessionBinder(g_dial_session_id, &binder, NULL);

		if (!g_cast_dial)
			g_cast_dial = new HSVC::CastDialApi();
	}

	if (g_mira_session_id == INVALID_SESSION_ID) {
		g_mira_session_id = SAMGR_CreateSession("CastMira");
		action_register_session(g_mira_session_id);
		subscribe_mira_notify_topic(true);
		Binder binder = { on_close_mira_session, NULL };
		SAMGR_AddSessionBinder(g_mira_session_id, &binder, NULL);

		if (!g_cast_mira)
			g_cast_mira = new HSVC::CastMiraApi();
	}

	if (g_httpd_session_id == INVALID_SESSION_ID) {
		g_httpd_session_id = SAMGR_CreateSession("Httpd");
		action_register_session(g_httpd_session_id);
		subscribe_httpd_notify_topic(true);
		Binder binder = { on_close_httpd_session, NULL };
		SAMGR_AddSessionBinder(g_httpd_session_id, &binder, NULL);

		if (!g_httpd)
			g_httpd = new HSVC::HttpdApi();
		g_httpd->OpenSession(g_httpd_session_id);
		g_httpd->StartService();

		g_wirelesscast_info.guide_qr_text("http://hccast.hichiptech.com/doc/cn");
	}

	if (!g_net)
		g_net = new HSVC::NetMgrApi();
	if (!g_setting_cast)
		g_setting_cast = new HSVC::CastPropertyApi();

	g_key_rotate_en = false;
	action_input_user_event(ACTION_USER_EVENT_CAST_SERVICE_START);
}

void action_wirelesscast_on_screen_load(void *flowState, lv_event_t * e)
{
	if (!g_vdec)
		g_vdec = new HSVC::VdecApi();

	action_exec_screen_load(action_on_screen_load_main, flowState, e);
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
	printf("%s()\r\n", __func__);
}

static void av_playpause(void)
{
	if (!g_play_ctrl->is_playing)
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
	g_playinfo.total_time(g_play_ctrl->total_time);
	g_playinfo.total_time_str(action_string_get_time(g_play_ctrl->tmp_buf, sizeof(g_play_ctrl->tmp_buf), g_play_ctrl->total_time));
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

static void action_cast_play_over(void)
{
	cast_logo_off(0);
	cast_logo_on(HSVC_LOGO_TYPE_CAST_ENTRY);
	g_wirelesscast_info.wirelesscast_hide(false);
	g_wirelesscast_info.wirelesscast_video_hide(true);
	g_wirelesscast_info.wirelesscast_cast_video_hide(true);
	g_cast_type = CAST_NONE;
	set_var_idv_top_buffing_str("100%");
	action_msg_popup(WIDGET_ID_IDC_TOP_MSG, false, 0);
}

void action_wirelesscast_on_key(void *flowState, lv_event_t * e)
{
	uint32_t key = action_key_event_get_key(e);

	switch (key) {
	case HVK_RIGHT: // 106
		if (!get_var_idv_wifi_is_ready()) {
			printf("%s(), line:%d. skip key rotate!\n", __func__, __LINE__);
			return;
		}
		if (!g_key_rotate_en) {
			set_var_idv_wifi_is_ready(false);
			printf("%s(), line:%d. switch mode!\n", __func__, __LINE__);
			action_push_screen(SCREEN_ID_IDD_P2P, LV_SCR_LOAD_ANIM_NONE, 0, 0);
		} else {
			printf("%s(), line:%d. switch rotate!\n", __func__, __LINE__);
			cast_set_rotate();
		}
		break;
	case ACTION_USER_EVENT_CAST_SERVICE_START:
		printf("%s(), line:%d. start service!\n", __func__, __LINE__);
		action_cast_service_start();
		break;
	case ACTION_USER_EVENT_CAST_MIRA_START:
		g_key_rotate_en = true;
		g_cast_type = CAST_MIRA;
		cast_logo_off(0);
		reset_playinfo();
		g_wirelesscast_info.wirelesscast_hide(true);
		g_wirelesscast_info.wirelesscast_video_hide(true);
		g_wirelesscast_info.wirelesscast_cast_video_hide(false);
		flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_WIRELESSCAST_VIDEO_MEDIA_TYPE, true);
		av_trigger_start_play();
		hide_wirelesscast_msg();
		break;
	case ACTION_USER_EVENT_CAST_AIRMIRROR_START:
		g_key_rotate_en = true;
		g_cast_type = CAST_AIRMIRROR;
		cast_logo_off(0);
		reset_playinfo();
		g_wirelesscast_info.wirelesscast_hide(true);
		g_wirelesscast_info.wirelesscast_video_hide(true);
		g_wirelesscast_info.wirelesscast_cast_video_hide(false);
		flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_WIRELESSCAST_VIDEO_MEDIA_TYPE, true);
		av_trigger_start_play();
		hide_wirelesscast_msg();
		break;
	case ACTION_USER_EVENT_CAST_AIRCAST_START:
		g_cast_type = CAST_AIRCAST;
		cast_logo_off(0);
		strncpy(g_play_ctrl->name, g_cast_type_map[g_cast_type], sizeof(g_play_ctrl->name));
		reset_playinfo();
		g_wirelesscast_info.wirelesscast_hide(true);
		g_wirelesscast_info.wirelesscast_video_hide(false);
		g_wirelesscast_info.wirelesscast_cast_video_hide(true);
		flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_WIRELESSCAST_VIDEO_MEDIA_TYPE, true);
		av_trigger_start_play();
		hide_wirelesscast_msg();
		set_var_idv_top_buffing_str("0%");
		break;
	case ACTION_USER_EVENT_CAST_DIAL_START:
		g_cast_type = CAST_DIAL;
		cast_logo_off(0);
		strncpy(g_play_ctrl->name, g_cast_type_map[g_cast_type], sizeof(g_play_ctrl->name));
		reset_playinfo();
		g_wirelesscast_info.wirelesscast_hide(true);
		g_wirelesscast_info.wirelesscast_video_hide(false);
		g_wirelesscast_info.wirelesscast_cast_video_hide(true);
		flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_WIRELESSCAST_VIDEO_MEDIA_TYPE, true);
		av_trigger_start_play();
		set_var_idv_top_buffing_str("0%");
		break;
	case ACTION_USER_EVENT_CAST_DLNA_MOVIE_START:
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
		break;
	case ACTION_USER_EVENT_CAST_DLNA_MUSIC_START:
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
		break;
	case ACTION_USER_EVENT_CAST_DLNA_PHOTO_START:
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
		break;
	case ACTION_USER_EVENT_CAST_PLAY_READY:
		hide_vbar(false);
		av_get_duration();
		g_playinfo.playing(true);
		g_play_ctrl->codec_time = 0;
		g_play_ctrl->is_playing = true;
		if (g_cast_type == CAST_DLNA && g_dlna_media == CAST_MUSIC)
			cast_logo_on(HSVC_LOGO_TYPE_MUSIC);
		flow::setGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_WIRELESSCAST_VIDEO_PLAYINFO, g_playinfo);
		set_var_idv_top_buffing_str("100%");
		break;
	case ACTION_USER_EVENT_CAST_UPDATE_DURATION:
		update_duration();
		break;
	case ACTION_USER_EVENT_CAST_UPDATE_POSITION:
		update_position();
		break;
	case ACTION_USER_EVENT_CAST_STATE_PLAYING:
		hide_vbar(false);
		g_playinfo.playing(true);
		flow::setGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_WIRELESSCAST_VIDEO_PLAYINFO, g_playinfo);
		break;
	case ACTION_USER_EVENT_CAST_UPDATE_PAUSED:
		hide_vbar(false);
		lv_timer_pause(g_timer);
		g_playinfo.playing(false);
		flow::setGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_WIRELESSCAST_VIDEO_PLAYINFO, g_playinfo);
		break;
	case ACTION_USER_EVENT_CAST_STATE_BUFFERING:
		set_var_idv_top_buffing_str(g_play_ctrl->buffing_str);
		break;
	case ACTION_USER_EVENT_CAST_STATE_SEEK:
		hide_vbar(false);
		break;
	case ACTION_USER_EVENT_CAST_PLAY_STOP:
		g_key_rotate_en = false;
		av_trigger_stop_play();
		action_cast_play_over();
		break;
	case ACTION_USER_EVENT_CAST_PLAY_OVER:
		g_key_rotate_en = false;
		action_cast_play_over();
		break;
	case ACTION_USER_EVENT_CAST_UNSUPPORT_FORMAT: {
		char msg_str[256] = { 0 };
		if (g_play_ctrl->codec_time <= 3) {
			g_play_ctrl->codec_time++;
			snprintf(msg_str, sizeof(msg_str), "Playback Error, try again (Code: %s)", g_play_ctrl->codec_str);
		} else {
			snprintf(msg_str, sizeof(msg_str), "Playback Error (Code: %s)", g_play_ctrl->codec_str);
		}
		set_var_idv_top_text_msg(msg_str);
		action_msg_popup(WIDGET_ID_IDC_TOP_MSG, true, 0);
		break;
	}
	case ACTION_USER_EVENT_CAST_NOT_SUPPORT: {
		char msg_str[256] = { 0 };
		g_play_ctrl->is_codec = true;
		if (g_play_ctrl->codec_time <= 3) {
			g_play_ctrl->codec_time++;
			snprintf(msg_str, sizeof(msg_str), "Playback Error, try again (Code: %s)", g_play_ctrl->codec_str);
		} else {
			snprintf(msg_str, sizeof(msg_str), "Playback Error (Code: %s)", g_play_ctrl->codec_str);
		}
		set_var_idv_top_text_msg(msg_str);
		action_msg_popup(WIDGET_ID_IDC_TOP_MSG, true, 5000);
		g_cast_exit_timer = lv_timer_create(
			[](lv_timer_t *timer) {
				action_input_user_event(ACTION_USER_EVENT_CAST_PLAY_OVER);
				lv_timer_del(timer);
				g_cast_exit_timer = NULL;
			},
			5000,
			NULL
		);
		break;
	}
	case ACTION_USER_EVENT_MSG_YOUTUBE_CONNECT:
		set_wirelesscast_msg("YouTube connecting ...");
		break;
	case ACTION_USER_EVENT_MSG_PHONE_CONNECT:
		set_wirelesscast_msg("Your phone have connected!");
		break;
	case ACTION_USER_EVENT_MSG_WIFI_SCANNING:
		set_wirelesscast_msg("WiFi is scanning ...");
		break;
	case ACTION_USER_EVENT_MSG_MIRA_CONNECTING:
		set_wirelesscast_msg("Miracast is connecting ...");
		break;
	case ACTION_USER_EVENT_MSG_MIRA_OBTAINING_IP:
		set_wirelesscast_msg("Miracast is obtaining IP (%d) ...", g_msg_ctrl.arg1);
		break;
	case ACTION_USER_EVENT_MSG_AIR_PLAY_MUSIC:
		set_wirelesscast_msg("Aircast is playing music");
		break;
	case ACTION_USER_EVENT_MSG_WIFI_CONNECTING:
		set_wirelesscast_msg("WiFi is connecting ...");
		break;
	case ACTION_USER_EVENT_MSG_HIDDEN:
		hide_wirelesscast_msg();
		break;
	case ACTION_USER_EVENT_NETMGR_WIFI_CONNECT_SUCCESS:
		get_net_info();
		sprintf(g_play_ctrl->cast_qr_text, "http://%s", g_net_info.sta_ip());
		sprintf(g_play_ctrl->wechat_qr_text, "http://wx.hichiptech.com?s=%s&p=%s&ip=%s&st=1&s5g=%d", g_net_info.sta_ssid(), g_net_info.sta_pwd(), g_net_info.sta_ip(), g_net_info.is_5g_supported());
		g_wirelesscast_info.cast_qr_text(g_play_ctrl->cast_qr_text);
		g_wirelesscast_info.wechat_qr_text(g_play_ctrl->wechat_qr_text);
		break;
	case ACTION_USER_EVENT_NETMGR_WIFI_DISCONNECTED:
	case ACTION_USER_EVENT_NETMGR_HOSTAP_UPDATE_STA_NUM:
		if (g_net_info.ap_num() == 0) {
			sprintf(g_play_ctrl->cast_qr_text, "WIFI:T:WPA;S:%s;P:%s;", g_net_info.ap_ssid(), g_net_info.ap_pwd());
			sprintf(g_play_ctrl->wechat_qr_text, "http://wx.hichiptech.com?s=%s&p=%s&ip=%s&st=0&s5g=%d", g_net_info.ap_ssid(), g_net_info.ap_pwd(), g_net_info.ap_ip(), g_net_info.is_5g_supported());
			g_wirelesscast_info.cast_qr_text(g_play_ctrl->cast_qr_text);
			g_wirelesscast_info.wechat_qr_text(g_play_ctrl->wechat_qr_text);
		} else {
			sprintf(g_play_ctrl->cast_qr_text, "http://%s", g_net_info.ap_ip());
			sprintf(g_play_ctrl->wechat_qr_text, "http://wx.hichiptech.com?s=%s&p=%s&ip=%s&st=0&s5g=%d", g_net_info.ap_ssid(), g_net_info.ap_pwd(), g_net_info.ap_ip(), g_net_info.is_5g_supported());
			g_wirelesscast_info.cast_qr_text(g_play_ctrl->cast_qr_text);
			g_wirelesscast_info.wechat_qr_text(g_play_ctrl->wechat_qr_text);
		}
		break;
	case ACTION_USER_EVENT_NETMGR_DEVICE_DETECTED:
	case ACTION_USER_EVENT_NETMGR_DEVICE_ACTIVATED:
		get_net_info();
		sprintf(g_play_ctrl->cast_qr_text, "WIFI:T:WPA;S:%s;P:%s;", g_net_info.ap_ssid(), g_net_info.ap_pwd());
		sprintf(g_play_ctrl->wechat_qr_text, "http://wx.hichiptech.com?s=%s&p=%s&ip=%s&st=0&s5g=%d", g_net_info.ap_ssid(), g_net_info.ap_pwd(), g_net_info.ap_ip(), g_net_info.is_5g_supported());
		g_wirelesscast_info.cast_qr_text(g_play_ctrl->cast_qr_text);
		g_wirelesscast_info.wechat_qr_text(g_play_ctrl->wechat_qr_text);
		break;
	case ACTION_USER_EVENT_GET_UPLOAD_DATA_START: {
		action_transfer_session_all(SCREEN_ID_IDD_UPGRADE);
		ScreenArgs args;
		args.Push("opacity", 255);
		args.Push("upg_type", 4); // 0: usb manual upgrade; 1: usb auto upgrade; 2: http manual upgrade; 3:http auto upgrade; 4: get upload data
		action_set_screen_load_args(SCREEN_ID_IDD_UPGRADE, args);
		action_push_screen(SCREEN_ID_IDD_UPGRADE, LV_SCR_LOAD_ANIM_NONE, 0, 0);
		break;
	}
	case ACTION_USER_EVENT_START_ONLINE_UPGRADE: {
		action_transfer_session_all(SCREEN_ID_IDD_UPGRADE);
		ScreenArgs args;
		args.Push("opacity", 255);
		args.Push("upg_type", 2); // 0: usb manual upgrade; 1: usb auto upgrade; 2: http manual upgrade; 3:http auto upgrade; 4: get upload data
		action_set_screen_load_args(SCREEN_ID_IDD_UPGRADE, args);
		action_push_screen(SCREEN_ID_IDD_UPGRADE, LV_SCR_LOAD_ANIM_NONE, 0, 0);
		break;
	}
	default:
		break;
	}
}

void action_wirelesscast_on_screen_unload(void *flowState, lv_event_t * e)
{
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
	if (g_play_ctrl) {
		::free(g_play_ctrl);
		g_play_ctrl = NULL;	
	}

	cast_logo_off(0);
}

#endif
