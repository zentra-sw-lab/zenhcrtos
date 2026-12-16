#include "screens.h"
#ifdef CONFIG_ENABLE_SCREEN_ID_IDD_TOP

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <pthread.h>
#include <vector>
#include <hsvc/hsvc_api.hpp>
#include "lv_drivers/display/fbdev.h"

#include "screens.h"
#include "images.h"
#include "fonts.h"
#include "flows.h"
#include "actions.h"
#include "vars.h"
#include "styles.h"
#include "structs.h"
#include "actions_common.hpp"

#define ACTION_USER_EVENT_GOT_VOLUME                         ACTION_USER_EVENT(SCREEN_ID_IDD_TOP, 0)
#define ACTION_USER_EVENT_NETMGR_DEVICE_REMOVED              ACTION_USER_EVENT(SCREEN_ID_IDD_TOP, 1)
#define ACTION_USER_EVENT_NETMGR_DEVICE_DETECTED             ACTION_USER_EVENT(SCREEN_ID_IDD_TOP, 2)
#define ACTION_USER_EVENT_NETMGR_DEVICE_ACTIVATED            ACTION_USER_EVENT(SCREEN_ID_IDD_TOP, 3)
#define ACTION_USER_EVENT_NETMGR_DEVICE_INACTIVATED          ACTION_USER_EVENT(SCREEN_ID_IDD_TOP, 4)
#define ACTION_USER_EVENT_NETMGR_WIFI_DISCONNECTED           ACTION_USER_EVENT(SCREEN_ID_IDD_TOP, 5)
#define ACTION_USER_EVENT_NETMGR_WIFI_CONNECTING             ACTION_USER_EVENT(SCREEN_ID_IDD_TOP, 6)
#define ACTION_USER_EVENT_NETMGR_WIFI_CONNECT_SUCCESS        ACTION_USER_EVENT(SCREEN_ID_IDD_TOP, 7)
#define ACTION_USER_EVENT_NETMGR_WIFI_CONNECT_FAIL           ACTION_USER_EVENT(SCREEN_ID_IDD_TOP, 8)
#define ACTION_USER_EVENT_NETMGR_WIFI_SCANNING               ACTION_USER_EVENT(SCREEN_ID_IDD_TOP, 9)
#define ACTION_USER_EVENT_NETMGR_WIFI_SCAN_FINISH            ACTION_USER_EVENT(SCREEN_ID_IDD_TOP, 10)
#define ACTION_USER_EVENT_NETMGR_HOSTAP_UPDATE_STA_NUM       ACTION_USER_EVENT(SCREEN_ID_IDD_TOP, 11)
#define ACTION_USER_EVENT_NETMGR_AIRP2P_ENTERED              ACTION_USER_EVENT(SCREEN_ID_IDD_TOP, 12)
#define ACTION_USER_EVENT_SET_VOLUME                         ACTION_USER_EVENT(SCREEN_ID_IDD_TOP, 13)
#define ACTION_USER_EVENT_SHOW_DEMO                          ACTION_USER_EVENT(SCREEN_ID_IDD_TOP, 14)
#define ACTION_USER_EVENT_SET_FLIP                           ACTION_USER_EVENT(SCREEN_ID_IDD_TOP, 15)

struct net_ctrl {
	int ap_num;
	int sta_quality;
	bool wifi_onoff;
	char ap_ip[16];
	char sta_ip[16];
	char ap_pwd[64];
	char ap_ssid[64];
	char sta_ssid[64];
	char p2p_pin[32];
	HsvcNetMgrState state;
};

static net_ctrl g_net_ctrl = {};
static unsigned int g_volume;
static unsigned int g_language_sel = 0;
static lv_timer_t *g_demo_timer;
static lv_timer_t *g_wifi_timer;
static lv_timer_t *g_mute_timer;
static lv_timer_t *g_save_volume_timer;
static lv_timer_t *g_slider_timer;
static idv_struct_system_dataValue g_sys_data;
static idv_struct_network_infoValue g_net_info;
static HSVC::NetMgrApi *g_net_mgr_api = nullptr;
static HSVC::CastUmApi *g_cast_um_api = nullptr;
static HSVC::CastAirApi *g_cast_air_api = nullptr;
static HSVC::CastDlnaApi *g_cast_dlna_api = nullptr;
static HSVC::CastDialApi *g_cast_dial_api = nullptr;
static HSVC::CastMiraApi *g_cast_mira_api = nullptr;
static HSVC::SystemPropertyApi *g_sys_prop = nullptr;
static HSVC::AudioPropertyApi *g_audio_prop_api = nullptr;
static void blink_ssid(bool blink);
static void timer_blink_ssid(lv_timer_t *timer);
static void timer_hide_volume_slider(lv_timer_t *timer);
static void timer_hide_mute_icon(lv_timer_t *timer);
static int g_popup_string_id = -1;
static lv_group_t *g_group = NULL;
static lv_group_t *g_group_pre = NULL; //backup previous group
static uint64_t g_last_set_volume_time;
static HsvcDisplayMgrFlipParam g_flip_param;
static 	HsvcMultiDisSrc g_ui_dis_src;

__attribute__((weak)) void fbdev_set_rotate(int rotate, int hor_flip, int ver_flip){}

static void net_notify_callback(Consumer *consumer, const Topic *topic, const Request *request)
{
	HsvcNetMgrNotifyTopic *notify = (HsvcNetMgrNotifyTopic *)request->data;
	(void)consumer;
	(void)topic;

	printf("%s %d\n", __func__, notify->notifyType);
	switch (notify->notifyType) {
	case HSVC_NETMGR_NOTIFY_DEVICE_REMOVED:
		action_input_user_event(ACTION_USER_EVENT_NETMGR_DEVICE_REMOVED);
		break;
	case HSVC_NETMGR_NOTIFY_DEVICE_DETECTED:
		action_input_user_event(ACTION_USER_EVENT_NETMGR_DEVICE_DETECTED);
		break;
	case HSVC_NETMGR_NOTIFY_DEVICE_ACTIVATED:
		action_input_user_event(ACTION_USER_EVENT_NETMGR_DEVICE_ACTIVATED);
		break;
	case HSVC_NETMGR_NOTIFY_DEVICE_INACTIVATED:
		action_input_user_event(ACTION_USER_EVENT_NETMGR_DEVICE_INACTIVATED);
		break;
	case HSVC_NETMGR_NOTIFY_WIFI_DISCONNECTED:
		action_input_user_event(ACTION_USER_EVENT_NETMGR_WIFI_DISCONNECTED);
		break;
	case HSVC_NETMGR_NOTIFY_WIFI_CONNECTING:
		strncpy(g_net_ctrl.sta_ssid, notify->ssid, sizeof(g_net_ctrl.sta_ssid));
		action_input_user_event(ACTION_USER_EVENT_NETMGR_WIFI_CONNECTING);
		break;
	case HSVC_NETMGR_NOTIFY_WIFI_CONNECT_SUCCESS:
		strncpy(g_net_ctrl.sta_ip, notify->ip, sizeof(g_net_ctrl.sta_ip));
		action_input_user_event(ACTION_USER_EVENT_NETMGR_WIFI_CONNECT_SUCCESS);
		break;
	case HSVC_NETMGR_NOTIFY_WIFI_CONNECT_TIMEOUT:
	case HSVC_NETMGR_NOTIFY_WIFI_CONNECT_PWD_ERROR:
	case HSVC_NETMGR_NOTIFY_WIFI_CONNECT_GET_IP_FAIL:
	case HSVC_NETMGR_NOTIFY_WIFI_CONNECT_SSID_NOT_FOUND:
		action_input_user_event(ACTION_USER_EVENT_NETMGR_WIFI_CONNECT_FAIL);
		break;
	case HSVC_NETMGR_NOTIFY_WIFI_SCANNING:
		action_input_user_event(ACTION_USER_EVENT_NETMGR_WIFI_SCANNING);
		break;
	case HSVC_NETMGR_NOTIFY_WIFI_SCAN_FINISH:
		action_input_user_event(ACTION_USER_EVENT_NETMGR_WIFI_SCAN_FINISH);
		break;
	case HSVC_NETMGR_NOTIFY_HOSTAP_UPDATE_STA_NUM:
		g_net_ctrl.ap_num = notify->value;
		action_input_user_event(ACTION_USER_EVENT_NETMGR_HOSTAP_UPDATE_STA_NUM);
		break;
	case HSVC_NETMGR_NOTIFY_AIRP2P_ENTERED:
		action_input_user_event(ACTION_USER_EVENT_NETMGR_AIRP2P_ENTERED);
		break;
	default:
		break;
	}
}

static void property_notify_callback(Consumer *consumer, const Topic *topic, const Request *request)
{
	HsvcNetMgrNotifyTopic *notify = (HsvcNetMgrNotifyTopic *)request->data;
	(void)consumer;
	(void)topic;

	switch (notify->notifyType) {
	case HSVC_PROPERTY_MSG_SET_AUDIO_OUTPUT_VOLUME:
		g_volume = (unsigned int)notify->value * 33 / 99;
		action_input_user_event_interval(ACTION_USER_EVENT_SET_VOLUME, &g_last_set_volume_time, 200);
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

	switch (notify->msgType) {
	case HSVC_DISPLAYMGR_NOTIFY_SET_FLIP_PARAM: {
		if (HSVC_DIS_TYPE_HD == g_ui_dis_src.disType)
			g_flip_param = notify->flipInfo.params[0];
		else
			g_flip_param = notify->flipInfo.params[1];

		action_input_user_event(ACTION_USER_EVENT_SET_FLIP);
		break;
	}
	default:
		break;
	}
}

static void cast_air_notify_callback(Consumer *consumer, const Topic *topic, const Request *request)
{
	HsvcCastAirNotifyTopic *notify = (HsvcCastAirNotifyTopic *)request->data;
	(void)consumer;
	(void)topic;

	switch (notify->notifyType) {
	case HSVC_CAST_AIR_NOTIFY_INVALID_CERT:
	case HSVC_CAST_AIR_NOTIFY_P2P_INVALID_CERT:
		action_input_user_event(ACTION_USER_EVENT_SHOW_DEMO);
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

	switch (notify->notifyType) {
	case HSVC_CAST_DIAL_NOTIFY_INVALID_CERT:
		action_input_user_event(ACTION_USER_EVENT_SHOW_DEMO);
		break;
	default:
		break;
	}
}

static void cast_um_notify_callback(Consumer *consumer, const Topic *topic, const Request *request)
{
	HsvcCastUmNotifyTopic *notify = (HsvcCastUmNotifyTopic *)request->data;
	(void)consumer;
	(void)topic;

	switch (notify->notifyType) {
	case HSVC_CAST_UM_NOTIFY_IUM_INVALID_CERT:
	case HSVC_CAST_UM_NOTIFY_AUM_INVALID_CERT:
		action_input_user_event(ACTION_USER_EVENT_SHOW_DEMO);
		break;
	default:
		break;
	}
}

static void get_volume(void)
{
	g_volume = (unsigned int)g_audio_prop_api->GetAudioOutputVolume() * 33 / 100;
	action_input_user_event(ACTION_USER_EVENT_GOT_VOLUME);
}

static void volume_init()
{
	get_volume();
}

static void display_setting_init(void)
{
	HSVC::DisMgrApi dis_mgr;
	HsvcDisplayMgrFlipParam flip_param;
	memset(&flip_param, 0, sizeof(HsvcDisplayMgrFlipParam));
	if (0 == dis_mgr.GetFlipParam(flip_param, g_ui_dis_src.disType))
		fbdev_set_rotate(flip_param.fbRotate,flip_param.horizontalMirror,flip_param.verticalMirror);

	HSVC::DisplayPropertyApi dis_prop;
	unsigned int pq_sel = (unsigned int)dis_prop.GetDisplayColorTemp();
	action_set_pq(pq_sel);
}

static void subscribe_property_notify_topic(bool subscribe)
{
	Topic topic = TOPIC_HSVC_PROPERTY_NOTIFY;
	Consumer c1 = { .identity = INVALID_IDENTITY, .Notify = property_notify_callback };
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

static void subscribe_display_notify_topic(bool subscribe)
{
	Topic topic = TOPIC_HSVC_DISPLAY_NOTIFY;
	Consumer c1 = { .identity = INVALID_IDENTITY, .Notify = display_notify_callback };
	if (subscribe)
		SAMGR_SubscribeTopic(&topic, &c1);
	else
		SAMGR_UnsubscribeTopic(&topic, &c1);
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

static void subscribe_dial_notify_topic(bool subscribe)
{
	Topic topic = TOPIC_HSVC_CAST_DIAL_NOTIFY;
	Consumer c1 = { .identity = INVALID_IDENTITY, .Notify = cast_dial_notify_callback };
	if (subscribe)
		SAMGR_SubscribeTopic(&topic, &c1);
	else
		SAMGR_UnsubscribeTopic(&topic, &c1);
}

static void subscribe_um_notify_topic(bool subscribe)
{
	Topic topic = TOPIC_HSVC_CAST_UM_NOTIFY;
	Consumer c1 = { .identity = INVALID_IDENTITY, .Notify = cast_um_notify_callback };
	if (subscribe)
		SAMGR_SubscribeTopic(&topic, &c1);
	else
		SAMGR_UnsubscribeTopic(&topic, &c1);
}

static void reset_net_info(void)
{
	g_net_info.wifi_detecting(false);
	g_net_info.wifi_on(false);
	g_net_info.ap_mode(false);
	g_net_info.ap_pwd("");
	g_net_info.sta_ssid("");
	g_net_info.quality(0);
	g_net_info.sta_ip("");
	g_net_info.ap_ip("");
	g_net_info.ap_ssid("");
	g_net_info.ap_num(0);
	g_net_info.wifi_scanning(false);
	g_net_info.wifi_connected(false);
	g_net_info.wifi_connecting(false);
	g_net_info.wifi_show(false);
}

static void get_net_info(void)
{
	reset_net_info();
	HsvcNetMgrNetInfo resp;
	if (g_net_mgr_api->GetNetInfo(resp) != 0) {
		printf("[Get Net Info failed]\r\n");
		return;
	}

	g_net_ctrl.state = resp.state;
	g_net_ctrl.wifi_onoff = resp.wifiOnOff;
	if (resp.state == HSVC_NETMGR_STATE_P2PSTA_CONNECTED) {
		g_net_ctrl.sta_quality = resp.sta.quality;
		strncpy(g_net_ctrl.sta_ip, resp.sta.ip, sizeof(g_net_ctrl.sta_ip));
	}
	strncpy(g_net_ctrl.ap_ip, resp.ap.ip, sizeof(g_net_ctrl.ap_ip));
	strncpy(g_net_ctrl.ap_pwd, resp.ap.passwd, sizeof(g_net_ctrl.ap_pwd));
	strncpy(g_net_ctrl.ap_ssid, resp.ap.ssid, sizeof(g_net_ctrl.ap_ssid));
	strncpy(g_net_ctrl.sta_ssid, resp.sta.ssid, sizeof(g_net_ctrl.sta_ssid));

	printf("\r\n");
	printf("mac:        %s\n", resp.mac);
	printf("state:      %d\n", resp.state);
	printf("devName:    %s\n", resp.devName);
	printf("wifiOnOff:  %d\n", resp.wifiOnOff);

	if (resp.state == HSVC_NETMGR_STATE_P2PSTA_CONNECTED) {
		printf("dns:        %s\n", resp.sta.dns);
		printf("sta ip:     %s\n", resp.sta.ip);
		printf("sta pwd:    %s\n", resp.sta.passwd);
		printf("netmask:    %s\n", resp.sta.netmask);
		printf("gateway:    %s\n", resp.sta.gateway);
		printf("quality:    %d\n", resp.sta.quality);
		printf("encMode:    %d\n", resp.sta.encryptMode);
		printf("sta freq:   %d\n", resp.sta.freq);
	}

	printf("sta ssid:   %s\n", resp.sta.ssid);
	printf("ap freq:    %d\n", resp.ap.freq);
	printf("ap ssid:    %s\n", resp.ap.ssid);
	printf("ap ip:      %s\n", resp.ap.ip);
	printf("netmask:    %s\n", resp.ap.netmask);
	printf("passwd:     %s\n", resp.ap.passwd);
	printf("p2p freq:   %d\n", resp.p2p.freq);

	g_net_info.p2p_pin("1234");
	g_net_info.wifi_scanning(false);
	g_net_info.wifi_connected(false);
	g_net_info.wifi_connecting(false);
	g_net_info.mac((const char *)resp.mac);
	g_net_info.wifi_on(g_net_ctrl.wifi_onoff);
	if (g_net_ctrl.state == HSVC_NETMGR_STATE_P2PSTA_CONNECTING) {
		g_net_info.wifi_connecting(true);
	} else if (g_net_ctrl.state == HSVC_NETMGR_STATE_P2PSTA_CONNECTED) {
		g_net_info.ap_mode(false);
		g_net_info.sta_ip(g_net_ctrl.sta_ip);
		g_net_info.quality(g_net_ctrl.sta_quality);
		g_net_info.sta_pwd(resp.sta.passwd);
		if (strlen(g_net_ctrl.sta_ip) > 0)
			g_net_info.wifi_connected(true);
	} else if (g_net_ctrl.state == HSVC_NETMGR_STATE_NODEVICE) {
		g_net_info.wifi_detecting(true);
	}
	if (g_net_ctrl.state != HSVC_NETMGR_STATE_NODEVICE && g_net_ctrl.state != HSVC_NETMGR_STATE_DEVICE_DETECTED)
		set_var_idv_wifi_is_ready(true);
	g_net_info.ap_ip(g_net_ctrl.ap_ip);
	g_net_info.ap_pwd(g_net_ctrl.ap_pwd);
	g_net_info.ap_ssid(g_net_ctrl.ap_ssid);
	g_net_info.sta_ssid(g_net_ctrl.sta_ssid);
	g_net_info.is_5g_supported(resp.is5GSupported);

	if (g_net_info.wifi_connecting())
		blink_ssid(true);
}

static void show_demo(void)
{
	int is_demo = false;
	char demo_str[100] = {0};
	char demo_content[32] = {0};

	if (g_cast_air_api->IsServiceValid() && g_cast_air_api->IsDemo() == true) {
		is_demo = true;
		strncat(demo_content, "a", sizeof(demo_content));
	}

	if (g_cast_dial_api->IsServiceValid() && g_cast_dial_api->IsDemo() == true) {
		is_demo = true;
		strncat(demo_content, "d", sizeof(demo_content));
	}

	if (g_cast_um_api->IsServiceValid() && g_cast_um_api->IsDemo() == true) {
		is_demo = true;
		strncat(demo_content, "u", sizeof(demo_content));
	}

	if (g_cast_air_api->IsServiceValid() && g_cast_air_api->IsP2pDemo() == true) {
		is_demo = true;
		strncat(demo_content, "p", sizeof(demo_content));
	}

	if (is_demo) {
		snprintf(demo_str, sizeof(demo_str), "demo(%s)", demo_content);
		set_var_idv_demo_str(demo_str);
	} else {
		set_var_idv_demo_str("");
	}
}

static void timer_demo_check(lv_timer_t *timer)
{
	if (g_cast_um_api->IsServiceValid()) {
		subscribe_um_notify_topic(false);
	}
	if (g_cast_air_api->IsServiceValid()) {
		subscribe_air_notify_topic(false);
	}
	if (g_cast_dial_api->IsServiceValid()) {
		subscribe_dial_notify_topic(false);
	}

	lv_timer_del(g_demo_timer);
	g_demo_timer = NULL;
	printf("%s() %d\r\n", __func__, __LINE__);
}

static void demo_check(unsigned int timeout_ms)
{
	if (g_demo_timer == NULL) {
		g_demo_timer = lv_timer_create(timer_demo_check, timeout_ms, NULL);
		lv_timer_set_repeat_count(g_demo_timer, 1);
	}
	lv_timer_reset(g_demo_timer);
}

void action_top_on_screen_load(void *flowState, lv_event_t *e)
{
	if (g_net_mgr_api == nullptr)
		g_net_mgr_api = new HSVC::NetMgrApi();
	if (g_cast_um_api == nullptr)
		g_cast_um_api = new HSVC::CastUmApi();
	if (g_cast_air_api == nullptr)
		g_cast_air_api = new HSVC::CastAirApi();
	if (g_cast_dial_api == nullptr)
		g_cast_dial_api = new HSVC::CastDialApi();
	if (g_audio_prop_api == nullptr)
		g_audio_prop_api = new HSVC::AudioPropertyApi();
	if (g_sys_prop == nullptr)
		g_sys_prop = new HSVC::SystemPropertyApi();

	HSVC::DisplayPropertyApi dis_pro;
	dis_pro.GetDisplayMultiScreen(MULTI_DIS_UI1, g_ui_dis_src);

	if (g_cast_um_api->IsServiceValid()) {
		subscribe_um_notify_topic(true);
	}
	if (g_cast_air_api->IsServiceValid()) {
		subscribe_air_notify_topic(true);
	}
	if (g_cast_dial_api->IsServiceValid()) {
		subscribe_dial_notify_topic(true);
	}
	show_demo();
	demo_check(30 * 1000);

	volume_init();
	display_setting_init();
	set_var_idv_top_buffing_str("100%");

	g_net_info = flow::getGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_NETWORK_INFO);
	subscribe_net_notify_topic(true);
	get_net_info();

	subscribe_display_notify_topic(true);

	g_sys_data = flow::getGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_SYSTEM_DATA);
	std::vector<char> product_id;
	char firmware_ver[32] = { 0 };
	g_sys_prop->GetSystemProductId(product_id);
	g_sys_data.product_id(product_id.data());
	snprintf(firmware_ver, sizeof(firmware_ver), "%lu", (unsigned long)g_sys_prop->GetSystemFirmwareVersion());
	g_sys_data.firmware_ver(firmware_ver);
}

static void timer_save_volume(lv_timer_t *timer)
{
	if (g_save_volume_timer) {
		lv_timer_del(g_save_volume_timer);
		g_save_volume_timer = NULL;
	}
	g_audio_prop_api->SaveAll();
	printf("[save volume]\r\n");
}

static void update_mute_icon(bool ismute)
{
	if (ismute) {
		if (g_mute_timer) {
			lv_timer_del(g_mute_timer);
			g_mute_timer = NULL;
		}
	} else {
		if (g_mute_timer == NULL) {
			g_mute_timer = lv_timer_create(timer_hide_mute_icon, 2000, NULL);
		}
	}
	flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_TOP_MUTE, false);
}

static void update_mute_status(bool ismute)
{
	update_mute_icon(!ismute);
	HSVC::AudioMgrApi audio_mgr;
	audio_mgr.SetOutputMute(!ismute);
}

static void change_mute_status(void)
{
	idv_struct_setting_dataValue setting_data = flow::getGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_SETTING_DATA);
	update_mute_status(setting_data.ismute());
	setting_data.ismute(!setting_data.ismute());
	flow::setGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_SETTING_DATA, setting_data);
}

static void update_volume(unsigned int volume)
{
	volume = volume * 99 / 33;
	g_audio_prop_api->SetAudioOutputVolume(volume);
	if (g_save_volume_timer)
		lv_timer_reset(g_save_volume_timer);
	else {
		g_save_volume_timer = lv_timer_create(timer_save_volume, 2000, NULL);
		lv_timer_set_repeat_count(g_save_volume_timer, 1);
		lv_timer_reset(g_save_volume_timer);
	}
}

static void hide_volume_slider(bool hidden)
{
	if (hidden) {
		if (g_slider_timer) {
			lv_timer_del(g_slider_timer);
			g_slider_timer = NULL;
		}
		flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_TOP_CONTAINER_VOLUME, true);
	} else {
		if (g_slider_timer == NULL) {
			g_slider_timer = lv_timer_create(timer_hide_volume_slider, 2000, NULL);
			lv_timer_set_repeat_count(g_slider_timer, 1);
			lv_timer_reset(g_slider_timer);
		} else {
			lv_timer_reset(g_slider_timer);
		}
		flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_TOP_CONTAINER_VOLUME, false);
	}
}

static void timer_hide_volume_slider(lv_timer_t *timer)
{
	hide_volume_slider(true);
}

static void timer_hide_mute_icon(lv_timer_t *timer)
{
	flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_TOP_MUTE, true);
	lv_timer_del(g_mute_timer);
	g_mute_timer = NULL;
}

static void update_volume_display(void)
{
	idv_struct_setting_dataValue setting_data = flow::getGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_SETTING_DATA);
	setting_data.volume((int)g_volume);
	if (setting_data.ismute())
		change_mute_status();
	flow::setGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_SETTING_DATA, setting_data);
}

static void blink_ssid(bool blink)
{
	if (blink) {
		if (g_wifi_timer == NULL) {
			g_wifi_timer = lv_timer_create(timer_blink_ssid, 800, NULL);
			lv_timer_set_repeat_count(g_wifi_timer, -1);
		}
		lv_timer_reset(g_wifi_timer);
		lv_timer_resume(g_wifi_timer);
		g_net_info.wifi_show(false);
	} else {
		if (g_wifi_timer) {
			lv_timer_pause(g_wifi_timer);
		}
		g_net_info.wifi_show(false);
	}
}

static void timer_blink_ssid(lv_timer_t *timer)
{
	if (g_net_info.wifi_show())
		g_net_info.wifi_show(false);
	else
		g_net_info.wifi_show(true);
}

void action_top_on_key(void *flowState, lv_event_t *e)
{
	unsigned int volume = g_volume;
	uint32_t key = action_key_event_get_key(e);

	switch (key) {
	case ACTION_USER_EVENT_GOT_VOLUME:
		update_volume_display();
		break;
	case ACTION_USER_EVENT_SET_VOLUME:
		update_volume_display();
		hide_volume_slider(false);
		break;
	case ACTION_USER_EVENT_NETMGR_DEVICE_REMOVED:
		// TODO: device removed
		g_net_info.ap_num(0);
		g_net_info.sta_ssid("");
		g_net_info.wifi_scanning(false);
		g_net_info.wifi_detecting(true);
		g_net_info.wifi_connected(false);
		set_var_idv_wifi_is_ready(false);
		break;
	case ACTION_USER_EVENT_NETMGR_DEVICE_DETECTED:
		get_net_info();
		break;
	case ACTION_USER_EVENT_NETMGR_DEVICE_ACTIVATED:
		blink_ssid(false);
		g_net_info.sta_ip("");
		g_net_info.sta_ssid("");
		g_net_info.wifi_scanning(false);
		g_net_info.wifi_connected(false);
		g_net_info.wifi_connecting(false);
		set_var_idv_wifi_is_ready(true);
		break;
	case ACTION_USER_EVENT_NETMGR_DEVICE_INACTIVATED:
		blink_ssid(false);
		g_net_info.sta_ip("");
		g_net_info.sta_ssid("");
		g_net_info.wifi_scanning(false);
		g_net_info.wifi_connected(false);
		g_net_info.wifi_connecting(false);
		break;
	case ACTION_USER_EVENT_NETMGR_WIFI_DISCONNECTED:
		g_net_info.sta_ip("");
		g_net_info.sta_ssid("");
		g_net_info.wifi_connected(false);
		set_var_idv_wifi_is_ready(true);
		break;
	case ACTION_USER_EVENT_NETMGR_WIFI_CONNECTING:
		blink_ssid(true);
		g_net_info.ap_num(0);
		g_net_info.wifi_connecting(true);
		g_net_info.sta_ssid(g_net_ctrl.sta_ssid);
		break;
	case ACTION_USER_EVENT_NETMGR_WIFI_CONNECT_SUCCESS:
		blink_ssid(false);
		g_net_info.wifi_connected(true);
		g_net_info.wifi_connecting(false);
		g_net_info.sta_ip(g_net_ctrl.sta_ip);
		break;
	case ACTION_USER_EVENT_NETMGR_WIFI_CONNECT_FAIL:
		blink_ssid(false);
		g_net_info.sta_ip("");
		g_net_info.sta_ssid("");
		g_net_info.wifi_connecting(false);
		break;
	case ACTION_USER_EVENT_NETMGR_WIFI_SCANNING:
		g_net_info.wifi_scanning(true);
		break;
	case ACTION_USER_EVENT_NETMGR_WIFI_SCAN_FINISH:
		g_net_info.wifi_scanning(false);
		break;
	case ACTION_USER_EVENT_NETMGR_HOSTAP_UPDATE_STA_NUM:
		g_net_info.ap_num(g_net_ctrl.ap_num);
		break;
	case ACTION_USER_EVENT_NETMGR_AIRP2P_ENTERED:
		set_var_idv_wifi_is_ready(true);
		break;
	case ACTION_USER_EVENT_SHOW_DEMO:
		show_demo();
		break;
	case ACTION_USER_EVENT_SET_FLIP:
		fbdev_set_rotate(g_flip_param.fbRotate,g_flip_param.horizontalMirror,g_flip_param.verticalMirror);
		break;
	default:
		break;
	}
}

void action_top_on_volume_change(void *flowState, lv_event_t *e)
{
	unsigned int volume = lv_slider_get_value(action_get_obj(WIDGET_ID_IDC_TOP_SLIDER_VOLUME));
	update_volume(volume);
}

void action_top_on_touch_volume_bar(void *flowState, lv_event_t *e)
{
	hide_volume_slider(false);
}

#endif
