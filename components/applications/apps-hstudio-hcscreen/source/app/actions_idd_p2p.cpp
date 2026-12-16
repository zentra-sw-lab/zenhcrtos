#include "screens.h"
#ifdef CONFIG_ENABLE_SCREEN_ID_IDD_P2P

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <stdarg.h>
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

#define ACTION_USER_EVENT_P2P_AIR_PLAY_START               ACTION_USER_EVENT(SCREEN_ID_IDD_P2P, 0)
#define ACTION_USER_EVENT_P2P_MIRA_PLAY_START              ACTION_USER_EVENT(SCREEN_ID_IDD_P2P, 1)
#define ACTION_USER_EVENT_P2P_PLAY_STOP                    ACTION_USER_EVENT(SCREEN_ID_IDD_P2P, 2)
#define ACTION_USER_EVENT_MSG_AIR_PLAY_MUSIC               ACTION_USER_EVENT(SCREEN_ID_IDD_P2P, 3)
#define ACTION_USER_EVENT_MSG_MIRA_CONNECTING              ACTION_USER_EVENT(SCREEN_ID_IDD_P2P, 4)
#define ACTION_USER_EVENT_MSG_MIRA_OBTAINING_IP            ACTION_USER_EVENT(SCREEN_ID_IDD_P2P, 5)
#define ACTION_USER_EVENT_MSG_HIDDEN                       ACTION_USER_EVENT(SCREEN_ID_IDD_P2P, 6)
#define ACTION_USER_EVENT_NETMGR_DEVICE_ACTIVATED          ACTION_USER_EVENT(SCREEN_ID_IDD_P2P, 7)
#define ACTION_USER_EVENT_NETMGR_AIRP2P_ENTERED            ACTION_USER_EVENT(SCREEN_ID_IDD_P2P, 8)
#define ACTION_USER_EVENT_P2P_SERVICE_START                ACTION_USER_EVENT(SCREEN_ID_IDD_P2P, 9)

static lv_group_t *g_group;
static int32_t g_p2p_objs[] = {
	WIDGET_ID_IDD_P2P, 
};

typedef enum {
	P2P_NONE = 0,
	P2P_AIR,
	P2P_MIRA,
} p2p_type;

struct msg_ctrl {
	int arg1;
	int arg2;
};

static int g_p2p_type = 0;
static int g_notify_p2p_type = 0;
static bool g_key_rotate_en = false;
static lv_timer_t *g_back_timer;
static char g_p2p_type_map[2][16] = { "Airp2p", "Miracast" };
static struct msg_ctrl g_msg_ctrl = {0, 0};
static idv_struct_p2p_infoValue g_p2p_info;
static idv_struct_network_infoValue g_net_info;
static HSVC::NetMgrApi *g_net_mgr_api = nullptr;
static HSVC::CastAirApi *g_cast_airp2p = nullptr;
static HSVC::CastMiraApi *g_cast_mira_p2p = nullptr;
static HSVC::CastPropertyApi *g_setting_cast = nullptr;
static HSVC::SystemPropertyApi *g_system_prop = nullptr;
static int32_t g_airp2p_session_id = INVALID_SESSION_ID;
static int32_t g_mira_p2p_session_id = INVALID_SESSION_ID;

static void airp2p_notify_callback(Consumer *consumer, const Topic *topic, const Request *request)
{
	HsvcCastAirNotifyTopic *notify = (HsvcCastAirNotifyTopic *)request->data;
	(void)consumer;
	(void)topic;

	printf("%s %d\n", __func__, notify->notifyType);
	switch (notify->notifyType) {
	case HSVC_CAST_AIR_NOTIFY_MIRROR_PREPARE_START:
		action_input_user_event(ACTION_USER_EVENT_P2P_AIR_PLAY_START);
		break;
	case HSVC_CAST_AIR_NOTIFY_MUSIC_START:
		action_input_user_event(ACTION_USER_EVENT_MSG_AIR_PLAY_MUSIC);
		break;
	case HSVC_CAST_AIR_NOTIFY_MUSIC_STOP:
		action_input_user_event(ACTION_USER_EVENT_MSG_HIDDEN);
		break;
	case HSVC_CAST_AIR_NOTIFY_MIRROR_PREPARE_STOP:
		action_input_user_event(ACTION_USER_EVENT_P2P_PLAY_STOP);
		break;
	default:
		break;
	}
}

static void subscribe_airp2p_notify_topic(bool subscribe)
{
	Topic topic = TOPIC_HSVC_CAST_AIR_NOTIFY;
	Consumer c1 = { .identity = INVALID_IDENTITY, .Notify = airp2p_notify_callback };
	if (subscribe) {
		SAMGR_SubscribeTopic(&topic, &c1);
	} else {
		SAMGR_UnsubscribeTopic(&topic, &c1);
	}
}

static void miracast_notify_callback(Consumer *consumer, const Topic *topic, const Request *request)
{
	HsvcCastAirNotifyTopic *notify = (HsvcCastAirNotifyTopic *)request->data;
	(void)consumer;
	(void)topic;

	printf("%s %d\n", __func__, notify->notifyType);
	switch (notify->notifyType) {
	case HSVC_CAST_MIRA_NOTIFY_MIRA_RESET:
		action_input_user_event(ACTION_USER_EVENT_MSG_HIDDEN);
		break;
	case HSVC_CAST_MIRA_NOTIFY_MEDIA_PREPARE_START:
		action_input_user_event(ACTION_USER_EVENT_P2P_MIRA_PLAY_START);
		break;
	case HSVC_CAST_MIRA_NOTIFY_MEDIA_PREPARE_STOP:
		action_input_user_event(ACTION_USER_EVENT_P2P_PLAY_STOP);
		break;
	default:
		break;
	}
}

static void subscribe_miracast_notify_topic(bool subscribe)
{
	Topic topic = TOPIC_HSVC_CAST_MIRA_NOTIFY;
	Consumer c1 = { .identity = INVALID_IDENTITY, .Notify = miracast_notify_callback };
	if (subscribe) {
		SAMGR_SubscribeTopic(&topic, &c1);
	} else {
		SAMGR_UnsubscribeTopic(&topic, &c1);
	}
}

static void net_notify_callback(Consumer *consumer, const Topic *topic, const Request *request)
{
	HsvcNetMgrNotifyTopic *notify = (HsvcNetMgrNotifyTopic *)request->data;
	(void)consumer;
	(void)topic;

	printf("%s() %d %d\n", __func__, __LINE__, notify->notifyType);
	switch (notify->notifyType) {
	case HSVC_NETMGR_NOTIFY_DEVICE_ACTIVATED:
		action_input_user_event(ACTION_USER_EVENT_NETMGR_DEVICE_ACTIVATED);
		break;
	case HSVC_NETMGR_NOTIFY_AIRP2P_ENTERED:
		action_input_user_event(ACTION_USER_EVENT_NETMGR_AIRP2P_ENTERED);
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
	default:
		break;
	}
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

static void init_display_items(void)
{
	if (!g_group)
		g_group = action_lv_group_create(g_p2p_objs, ACTION_ARRAY_SIZE(g_p2p_objs));
	g_group = action_input_set_group(g_group);
}

static void on_close_airp2p_session(int32_t sessionId, void *cookie)
{
	(void)sessionId;
	(void)cookie;

	g_airp2p_session_id = INVALID_SESSION_ID;
	subscribe_airp2p_notify_topic(false);
}

static void on_close_mira_p2p_session(int32_t sessionId, void *cookie)
{
	(void)sessionId;
	(void)cookie;

	g_mira_p2p_session_id = INVALID_SESSION_ID;
	subscribe_miracast_notify_topic(false);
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
	if (g_p2p_type == P2P_AIR)
		g_cast_airp2p->TrigerStartPlay();
	else if (g_p2p_type == P2P_MIRA)
		g_cast_mira_p2p->TrigerStartPlay();
	printf("%s()\r\n", __func__);
}

static void av_stop_playing(void)
{
	if (g_p2p_type == P2P_AIR)
		g_cast_airp2p->Stop();
	else if (g_p2p_type == P2P_MIRA)
		g_cast_mira_p2p->Stop();
	printf("%s()\r\n", __func__);
}

static void av_trigger_stop_play(void)
{
	if (g_p2p_type == P2P_AIR)
		g_cast_airp2p->TrigerStopPlay();
	else if (g_p2p_type == P2P_MIRA)
		g_cast_mira_p2p->TrigerStopPlay();
	printf("%s()\r\n", __func__);
}

static void set_p2p_msg(const char *msg, ...)
{
	char msg_font[100] = { 0 };
	va_list args;
	va_start(args, msg);
	vsnprintf(msg_font, sizeof(msg_font), msg, args);
	va_end(args);
	set_var_idv_p2p_msg_text(msg_font);
	flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_P2P_MSG, false);
}

static void hide_p2p_msg(void)
{
	set_var_idv_p2p_msg_text("");
	flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_P2P_MSG, true);
}

static void action_p2p_service_start(void)
{
	printf("%s() %d\r\n", __func__, __LINE__);
	if (g_cast_airp2p->IsServiceValid()) {
		g_cast_airp2p->OpenSession(g_airp2p_session_id);
		g_cast_airp2p->StartAirp2pService();
	}
	if (g_cast_mira_p2p->IsServiceValid()) {
		g_cast_mira_p2p->OpenSession(g_mira_p2p_session_id);
		g_cast_mira_p2p->WaitStartService();
		g_cast_mira_p2p->StartService();
	}
}

static void action_on_screen_load_main(const ScreenArgs &args, void *flowState, lv_event_t * e)
{
	init_display_items();

	g_p2p_info = flow::getGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_P2P_INFO);
	g_p2p_info.p2p_hide(false);
	g_p2p_info.p2p_entered(false);
	hide_p2p_msg();

	if (!g_system_prop)
		g_system_prop = new HSVC::SystemPropertyApi();
	g_system_prop->SetAirP2pEn(true);
	g_system_prop->SaveAll();

	if (g_net_mgr_api == nullptr)
		g_net_mgr_api = new HSVC::NetMgrApi();
	subscribe_net_notify_topic(true);

	if (g_airp2p_session_id == INVALID_SESSION_ID) {
		g_airp2p_session_id = SAMGR_CreateSession("CastAir");
		action_register_session(g_airp2p_session_id);
		subscribe_airp2p_notify_topic(true);
		Binder binder = { on_close_airp2p_session, NULL };
		SAMGR_AddSessionBinder(g_airp2p_session_id, &binder, NULL);

		if (!g_cast_airp2p)
			g_cast_airp2p = new HSVC::CastAirApi();
	}

	if (g_mira_p2p_session_id == INVALID_SESSION_ID) {
		g_mira_p2p_session_id = SAMGR_CreateSession("CastMira");
		action_register_session(g_mira_p2p_session_id);
		subscribe_miracast_notify_topic(true);
		Binder binder = { on_close_mira_p2p_session, NULL };
		SAMGR_AddSessionBinder(g_mira_p2p_session_id, &binder, NULL);

		if (!g_cast_mira_p2p)
			g_cast_mira_p2p = new HSVC::CastMiraApi();
	}

	if (!g_setting_cast)
		g_setting_cast = new HSVC::CastPropertyApi();

	lv_refr_now(NULL);
	g_key_rotate_en = false;
	action_input_user_event(ACTION_USER_EVENT_P2P_SERVICE_START);
}

void action_p2p_on_screen_load(void *flowState, lv_event_t * e)
{
	action_exec_screen_load(action_on_screen_load_main, flowState, e);
}

void action_p2p_on_screen_unload(void *flowState, lv_event_t * e)
{
	if (g_back_timer) {
		lv_timer_del(g_back_timer);
		g_back_timer = NULL;
	}
	hide_p2p_msg();
}

void action_p2p_on_key(void *flowState, lv_event_t * e)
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
			action_push_screen(SCREEN_ID_IDD_WIRELESSCAST, LV_SCR_LOAD_ANIM_NONE, 0, 0);
		} else {
			printf("%s(), line:%d. switch rotate!\n", __func__, __LINE__);
			cast_set_rotate();
		}
		break;
	case ACTION_USER_EVENT_P2P_SERVICE_START:
	case ACTION_USER_EVENT_NETMGR_DEVICE_ACTIVATED:
		action_p2p_service_start();
		break;
	case ACTION_USER_EVENT_P2P_AIR_PLAY_START:
		g_key_rotate_en = true;
		g_p2p_type = P2P_AIR;
		av_trigger_start_play();
		g_p2p_info.p2p_hide(true);
		hide_p2p_msg();
		break;
	case ACTION_USER_EVENT_P2P_MIRA_PLAY_START:
		g_key_rotate_en = true;
		g_p2p_type = P2P_MIRA;
		av_trigger_start_play();
		g_p2p_info.p2p_hide(true);
		hide_p2p_msg();
		break;
	case ACTION_USER_EVENT_P2P_PLAY_STOP:
		av_trigger_stop_play();
		g_p2p_info.p2p_hide(false);
		g_p2p_type = P2P_NONE;
		g_key_rotate_en = false;
		break;
	case ACTION_USER_EVENT_MSG_AIR_PLAY_MUSIC:
		set_p2p_msg("Aircast is playing music");
		break;
	case ACTION_USER_EVENT_MSG_MIRA_CONNECTING:
		set_p2p_msg("Miracast is connecting ...");
		break;
	case ACTION_USER_EVENT_MSG_MIRA_OBTAINING_IP:
		set_p2p_msg("Miracast is obtaining IP (%d) ...", g_msg_ctrl.arg1);
		break;
	case ACTION_USER_EVENT_MSG_HIDDEN:
		hide_p2p_msg();
		break;
	case ACTION_USER_EVENT_NETMGR_AIRP2P_ENTERED:
		g_p2p_info.p2p_entered(true);
		break;
	default:
		break;
	}
}

#endif
