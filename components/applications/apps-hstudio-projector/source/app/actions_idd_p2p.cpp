#include "screens.h"
#include "actions.h"
#ifdef CONFIG_ENABLE_SCREEN_ID_IDD_P2P

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <stdarg.h>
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

#define ACTION_USER_EVENT_P2P_AIR_PLAY_START               ACTION_USER_EVENT(SCREEN_ID_IDD_P2P, 0)
#define ACTION_USER_EVENT_P2P_MIRA_PLAY_START              ACTION_USER_EVENT(SCREEN_ID_IDD_P2P, 1)
#define ACTION_USER_EVENT_P2P_PLAY_STOP                    ACTION_USER_EVENT(SCREEN_ID_IDD_P2P, 2)
#define ACTION_USER_EVENT_MSG_AIR_PLAY_MUSIC               ACTION_USER_EVENT(SCREEN_ID_IDD_P2P, 3)
#define ACTION_USER_EVENT_MSG_MIRA_CONNECTING              ACTION_USER_EVENT(SCREEN_ID_IDD_P2P, 4)
#define ACTION_USER_EVENT_MSG_MIRA_OBTAINING_IP            ACTION_USER_EVENT(SCREEN_ID_IDD_P2P, 5)
#define ACTION_USER_EVENT_MSG_HIDDEN                       ACTION_USER_EVENT(SCREEN_ID_IDD_P2P, 6)
#define ACTION_USER_EVENT_HID_DEVICE_STATUS                ACTION_USER_EVENT(SCREEN_ID_IDD_P2P, 7)
#define ACTION_USER_EVENT_P2P_HCLINK_PLAY_START            ACTION_USER_EVENT(SCREEN_ID_IDD_P2P, 8)
#define ACTION_USER_EVENT_P2P_HCLINK_UPG_START             ACTION_USER_EVENT(SCREEN_ID_IDD_P2P, 9)
#define ACTION_USER_EVENT_P2P_HCLINK_SCREEN_LOCK           ACTION_USER_EVENT(SCREEN_ID_IDD_P2P, 10)
#define ACTION_USER_EVENT_P2P_HCLINK_SCREEN_UNLOCK         ACTION_USER_EVENT(SCREEN_ID_IDD_P2P, 11)

static lv_group_t *g_group;
static int32_t g_p2p_objs[] = {
	WIDGET_ID_IDD_P2P, 
};

typedef enum {
	P2P_NONE = 0,
	P2P_AIR,
	P2P_MIRA,
	P2P_HCLINK,
} p2p_type;

struct msg_ctrl {
	int arg1;
	int arg2;
};

struct bt_ctrl {
	int status;
	char name[64];
};

static int g_p2p_type = 0;
static int g_notify_p2p_type = 0;
static lv_timer_t *g_back_timer;
static bool g_p2p_setting_overlay = false;
static char g_p2p_type_map[2][16] = { "Airp2p", "Miracast" };
static struct bt_ctrl g_bt_ctrl = { 0 };
static struct msg_ctrl g_msg_ctrl = {0, 0};
static idv_struct_p2p_infoValue g_p2p_info;
static idv_struct_setting_bluetooth_infoValue g_bluetooth_info;
static HSVC::CastAirApi *g_cast_airp2p = nullptr;
static HSVC::CastMiraApi *g_cast_mira_p2p = nullptr;
static HSVC::CastHclinkApi *g_cast_hclink = nullptr;
static HSVC::CastHidApi *g_cast_hid = nullptr;
static HSVC::CastPropertyApi *g_setting_cast = nullptr;
static HSVC::SystemPropertyApi *g_sys_prop = nullptr;
static int32_t g_airp2p_session_id = INVALID_SESSION_ID;
static int32_t g_mira_p2p_session_id = INVALID_SESSION_ID;
static int32_t g_hclink_session_id = INVALID_SESSION_ID;
static char g_product_id[16] = {0};
static unsigned int g_fw_version = 0;

static void timer_hide_back(lv_timer_t *timer);

static void hide_back(bool hidden)
{
	if (hidden) {
		if (g_back_timer)
			lv_timer_pause(g_back_timer);
		flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_P2P_BACK, true);
	} else {
		if (g_back_timer == NULL) {
			g_back_timer = lv_timer_create(timer_hide_back, 5000, NULL);
			lv_timer_set_repeat_count(g_back_timer, -1);
			lv_timer_reset(g_back_timer);
		}
		lv_timer_reset(g_back_timer);
		lv_timer_resume(g_back_timer);
		flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_P2P_BACK, false);
	}
}

static void timer_hide_back(lv_timer_t *timer)
{
	hide_back(true);
}

static void airp2p_notify_callback(Consumer *consumer, const Topic *topic, const Request *request)
{
	HsvcCastAirNotifyTopic *notify = (HsvcCastAirNotifyTopic *)request->data;
	(void)consumer;
	(void)topic;

	printf("%s %d\n", __func__, notify->notifyType);
	switch (notify->notifyType) {
	case HSVC_CAST_AIR_NOTIFY_MIRROR_PREPARE_START:
		action_input_user_event_force(ACTION_USER_EVENT_P2P_AIR_PLAY_START);
		break;
	case HSVC_CAST_AIR_NOTIFY_MUSIC_START:
		action_input_user_event_force(ACTION_USER_EVENT_MSG_AIR_PLAY_MUSIC);
		break;
	case HSVC_CAST_AIR_NOTIFY_MUSIC_STOP:
		action_input_user_event_force(ACTION_USER_EVENT_MSG_HIDDEN);
		break;
	case HSVC_CAST_AIR_NOTIFY_MIRROR_PREPARE_STOP:
		action_input_user_event_force(ACTION_USER_EVENT_P2P_PLAY_STOP);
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
		action_input_user_event_force(ACTION_USER_EVENT_MSG_HIDDEN);
		break;
	case HSVC_CAST_MIRA_NOTIFY_MEDIA_PREPARE_START:
		action_input_user_event_force(ACTION_USER_EVENT_P2P_MIRA_PLAY_START);
		break;
	case HSVC_CAST_MIRA_NOTIFY_MEDIA_PREPARE_STOP:
		action_input_user_event_force(ACTION_USER_EVENT_P2P_PLAY_STOP);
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
		action_input_user_event_force(ACTION_USER_EVENT_P2P_HCLINK_PLAY_START);
		break;
	case HSVC_CAST_HCLINK_NOTIFY_MEDIA_PREPARE_STOP:
		action_input_user_event_force(ACTION_USER_EVENT_P2P_PLAY_STOP);
		break;
	case HSVC_CAST_HCLINK_NOTIFY_UPGRADE_START:
		action_input_user_event_force(ACTION_USER_EVENT_P2P_HCLINK_UPG_START);
		break;
	case HSVC_CAST_HCLINK_NOTIFY_SCREEN_LOCK:
		action_input_user_event_force(ACTION_USER_EVENT_P2P_HCLINK_SCREEN_LOCK);
		break;
	case HSVC_CAST_HCLINK_NOTIFY_SCREEN_UNLOCK:
		action_input_user_event_force(ACTION_USER_EVENT_P2P_HCLINK_SCREEN_UNLOCK);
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

static void net_notify_callback(Consumer *consumer, const Topic *topic, const Request *request)
{
	HsvcNetMgrNotifyTopic *notify = (HsvcNetMgrNotifyTopic *)request->data;
	(void)consumer;
	(void)topic;

	printf("%s() %d %d\n", __func__, __LINE__, notify->notifyType);
	switch (notify->notifyType) {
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

static void on_close_hclink_session(int32_t sessionId, void *cookie)
{
	(void)sessionId;
	(void)cookie;

	g_hclink_session_id = INVALID_SESSION_ID;
	subscribe_hclink_notify_topic(false);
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
	else if (g_p2p_type == P2P_HCLINK)
		g_cast_hclink->TrigerStartPlay();
	printf("%s()\r\n", __func__);
}

static void av_stop_playing(void)
{
	if (g_p2p_type == P2P_AIR)
		g_cast_airp2p->Stop();
	else if (g_p2p_type == P2P_MIRA)
		g_cast_mira_p2p->Stop();
	else if (g_p2p_type == P2P_HCLINK)
		g_cast_hclink->Stop();
	printf("%s()\r\n", __func__);
}

static void av_trigger_stop_play(void)
{
	if (g_p2p_type == P2P_AIR)
		g_cast_airp2p->TrigerStopPlay();
	else if (g_p2p_type == P2P_MIRA)
		g_cast_mira_p2p->TrigerStopPlay();
	else if (g_p2p_type == P2P_HCLINK)
		g_cast_hclink->TrigerStopPlay();
	printf("%s()\r\n", __func__);
}

static void set_p2p_msg(int resourceID, ...)
{
	char msg_font[100] = { 0 };
	const char *msg = get_var_ids(get_var_idv_language_id(), resourceID);
	va_list args;
	va_start(args, resourceID);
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

static void __action_on_screen_load_main(const ScreenArgs &args, void *flowState, lv_event_t * e)
{
	bool setting_overlay = g_p2p_setting_overlay;
	g_p2p_setting_overlay = false;

	init_display_items();

	if (setting_overlay)
		return;

	g_bluetooth_info = flow::getGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_SETTING_BLUETOOTH_INFO);
	g_p2p_info = flow::getGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_P2P_INFO);
	g_p2p_info.p2p_hide(false);
	hide_p2p_msg();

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

	if (g_airp2p_session_id == INVALID_SESSION_ID) {
		g_airp2p_session_id = SAMGR_CreateSession("CastAir");
		action_register_session(g_airp2p_session_id);
		subscribe_airp2p_notify_topic(true);
		Binder binder = { on_close_airp2p_session, NULL };
		SAMGR_AddSessionBinder(g_airp2p_session_id, &binder, NULL);

		if (!g_cast_airp2p)
			g_cast_airp2p = new HSVC::CastAirApi();
		if (g_cast_airp2p->IsServiceValid()) {
			g_cast_airp2p->OpenSession(g_airp2p_session_id);
			g_cast_airp2p->StartAirp2pService();
		}
	}

	if (g_mira_p2p_session_id == INVALID_SESSION_ID) {
		g_mira_p2p_session_id = SAMGR_CreateSession("CastMira");
		action_register_session(g_mira_p2p_session_id);
		subscribe_miracast_notify_topic(true);
		Binder binder = { on_close_mira_p2p_session, NULL };
		SAMGR_AddSessionBinder(g_mira_p2p_session_id, &binder, NULL);

		if (!g_cast_mira_p2p)
			g_cast_mira_p2p = new HSVC::CastMiraApi();
		if (g_cast_mira_p2p->IsServiceValid()) {
			g_cast_mira_p2p->OpenSession(g_mira_p2p_session_id);
			g_cast_mira_p2p->WaitStartService();
			g_cast_mira_p2p->StartService();
		}

	}

	if (g_hclink_session_id == INVALID_SESSION_ID) {
		g_hclink_session_id = SAMGR_CreateSession("CastHclink");
		action_register_session(g_hclink_session_id);
		subscribe_hclink_notify_topic(true);
		Binder binder = { on_close_hclink_session, NULL };
		SAMGR_AddSessionBinder(g_hclink_session_id, &binder, NULL);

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
			g_cast_hclink->WaitStartService();
			g_cast_hclink->StartService();
		}

	}

	if (!g_setting_cast)
		g_setting_cast = new HSVC::CastPropertyApi();
}

void action_p2p_on_screen_load(void *flowState, lv_event_t * e)
{
	action_exec_screen_load(__action_on_screen_load_main, flowState, e);
}

void action_p2p_on_screen_unload(void *flowState, lv_event_t * e)
{
	if (g_p2p_setting_overlay)
		return;

	subscribe_net_notify_topic(false);
	subscribe_bt_notify_topic(false);

	if (g_back_timer) {
		lv_timer_del(g_back_timer);
		g_back_timer = NULL;
	}
	hide_p2p_msg();
}

void action_p2p_on_key(void *flowState, lv_event_t * e)
{
	uint32_t key = action_key_event_get_key(e);
	if (key == HVK_ESCAPE) {
		if (g_p2p_type == P2P_NONE) {
			action_push_screen(SCREEN_ID_IDD_MAIN, LV_SCR_LOAD_ANIM_NONE, 0, 0);
		} else if (g_p2p_type == P2P_AIR || g_p2p_type == P2P_MIRA || g_p2p_type == P2P_HCLINK) {
			av_stop_playing();
		}
	} else if (key == HVK_EPG) {
		g_p2p_setting_overlay = true;
		action_transfer_session_all(SCREEN_ID_IDD_SETTING_VIDEO);
		action_set_screen_load_args(SCREEN_ID_IDD_SETTING_VIDEO, ScreenArgs("opacity", 100));
		return action_push_screen(SCREEN_ID_IDD_SETTING_VIDEO, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (key == HVK_GREEN) {
		if (g_p2p_type == P2P_NONE) {
			action_transfer_session_all(SCREEN_ID_IDD_SETTING_KEYSTONE);
			return action_push_screen(SCREEN_ID_IDD_SETTING_KEYSTONE, LV_SCR_LOAD_ANIM_NONE, 0, 0);
		}
	} else if (key == HVK_MENU) {
		if (g_p2p_type == P2P_NONE) {
			action_transfer_session_all(SCREEN_ID_IDD_SOURCE);
			return action_push_screen(SCREEN_ID_IDD_SOURCE, LV_SCR_LOAD_ANIM_NONE, 0, 0);
		}
	} else if (key == HVK_ENTER) {
		if (g_p2p_type == P2P_AIR || g_p2p_type == P2P_MIRA || g_p2p_type == P2P_HCLINK)
			cast_set_rotate();
	} else if (key == ACTION_USER_EVENT_P2P_AIR_PLAY_START) {
		hide_back(false);
		g_p2p_type = P2P_AIR;
		av_trigger_start_play();
		g_p2p_info.p2p_hide(true);
		hide_p2p_msg();
	} else if (key == ACTION_USER_EVENT_P2P_MIRA_PLAY_START) {
		hide_back(false);
		g_p2p_type = P2P_MIRA;
		av_trigger_start_play();
		g_p2p_info.p2p_hide(true);
		hide_p2p_msg();
	} else if (key == ACTION_USER_EVENT_P2P_HCLINK_PLAY_START) {
		hide_back(false);
		g_p2p_type = P2P_HCLINK;
		av_trigger_start_play();
		g_p2p_info.p2p_hide(true);
		hide_p2p_msg();
	} else if (key == ACTION_USER_EVENT_P2P_PLAY_STOP) {
		av_trigger_stop_play();
		g_p2p_info.p2p_hide(false);
		g_p2p_type = P2P_NONE;
		hide_back(true);
		flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_P2P_BACK, false);
	} else if (key == ACTION_USER_EVENT_HID_DEVICE_STATUS) {
		g_bluetooth_info.hid_enable(true);
		g_bluetooth_info.status(g_bt_ctrl.status);
		g_bluetooth_info.bluetooth_name(g_bt_ctrl.name);
	} else if (key == ACTION_USER_EVENT_MSG_AIR_PLAY_MUSIC) {
		set_p2p_msg(TEXTS_IDS_AIR_PLAY_MUSIC);
	} else if (key == ACTION_USER_EVENT_MSG_MIRA_CONNECTING) {
		set_p2p_msg(TEXTS_IDS_MIRA_CONNECTING);
	} else if (key == ACTION_USER_EVENT_MSG_MIRA_OBTAINING_IP) {
		set_p2p_msg(TEXTS_IDS_MIRA_OBTAINING_IP, g_msg_ctrl.arg1);
	} else if (key == ACTION_USER_EVENT_MSG_HIDDEN) {
		hide_p2p_msg();
		action_msg_popup(WIDGET_ID_IDC_TOP_MSG, false, 0);
	} else if (key == ACTION_USER_EVENT_P2P_HCLINK_SCREEN_LOCK) {
		const char *msg = get_var_ids(get_var_idv_language_id(), TEXTS_IDS_CAST_SCREEN_UNLOCK);
		set_var_idv_top_text_msg(msg);
		action_msg_popup(WIDGET_ID_IDC_TOP_MSG, true, 0);
	} else if (key == ACTION_USER_EVENT_P2P_HCLINK_SCREEN_UNLOCK) {
		action_msg_popup(WIDGET_ID_IDC_TOP_MSG, false, 0);
	} else if (key == ACTION_USER_EVENT_P2P_HCLINK_UPG_START) {
		action_transfer_session_all(SCREEN_ID_IDD_UPGRADE);
		ScreenArgs args;
		args.Push("upg_type", 5);
		action_set_screen_load_args(SCREEN_ID_IDD_UPGRADE, args);
		return action_push_screen(SCREEN_ID_IDD_UPGRADE, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	}
}

void action_p2p_on_click(void *flowState, lv_event_t * e)
{
	int id = FLOW_USER_DATA_ID(e->user_data);
	int group = FLOW_USER_DATA_EXTRA(e->user_data);
	if (g_p2p_type == P2P_NONE) {
		if (id == WIDGET_ID_IDC_P2P_BACK) {
			return action_push_screen(SCREEN_ID_IDD_MAIN, LV_SCR_LOAD_ANIM_NONE, 0, 0);
		}
	} else if (g_p2p_type == P2P_AIR || g_p2p_type == P2P_MIRA) {
		hide_back(false);
		if (id == WIDGET_ID_IDC_P2P_BACK) {
			av_stop_playing();
		}
	}
}
#else
void action_p2p_on_click(void *flowState, lv_event_t * e) { }
void action_p2p_on_key(void *flowState, lv_event_t * e) { }
void action_p2p_on_screen_load(void *flowState, lv_event_t * e) { }
void action_p2p_on_screen_unload(void *flowState, lv_event_t * e) { }
#endif
