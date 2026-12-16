#include "screens.h"
#include "actions.h"
#ifdef CONFIG_ENABLE_SCREEN_ID_IDD_TOP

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
#include "structs.h"
#include "actions_common.hpp"
#include "actions_public.hpp"
#include "actions_public_resource_id.h"

#define ACTION_USER_EVENT_GOT_VOLUME                         ACTION_USER_EVENT(SCREEN_ID_IDD_TOP, 0)
#define ACTION_USER_EVENT_GOT_LANGUAGE                       ACTION_USER_EVENT(SCREEN_ID_IDD_TOP, 1)
#define ACTION_USER_EVENT_CHANGE_PREVIOUS_SCREEN             ACTION_USER_EVENT(SCREEN_ID_IDD_TOP, 2)
#define ACTION_USER_EVENT_NETMGR_DEVICE_REMOVED              ACTION_USER_EVENT(SCREEN_ID_IDD_TOP, 3)
#define ACTION_USER_EVENT_NETMGR_DEVICE_DETECTED             ACTION_USER_EVENT(SCREEN_ID_IDD_TOP, 4)
#define ACTION_USER_EVENT_NETMGR_DEVICE_ACTIVATED            ACTION_USER_EVENT(SCREEN_ID_IDD_TOP, 5)
#define ACTION_USER_EVENT_NETMGR_DEVICE_INACTIVATED          ACTION_USER_EVENT(SCREEN_ID_IDD_TOP, 6)
#define ACTION_USER_EVENT_NETMGR_WIFI_DISCONNECTED           ACTION_USER_EVENT(SCREEN_ID_IDD_TOP, 7)
#define ACTION_USER_EVENT_NETMGR_WIFI_CONNECTING             ACTION_USER_EVENT(SCREEN_ID_IDD_TOP, 8)
#define ACTION_USER_EVENT_NETMGR_WIFI_CONNECT_SUCCESS        ACTION_USER_EVENT(SCREEN_ID_IDD_TOP, 9)
#define ACTION_USER_EVENT_NETMGR_WIFI_CONNECT_FAIL           ACTION_USER_EVENT(SCREEN_ID_IDD_TOP, 10)
#define ACTION_USER_EVENT_NETMGR_WIFI_SCANNING               ACTION_USER_EVENT(SCREEN_ID_IDD_TOP, 11)
#define ACTION_USER_EVENT_NETMGR_WIFI_SCAN_FINISH            ACTION_USER_EVENT(SCREEN_ID_IDD_TOP, 12)
#define ACTION_USER_EVENT_NETMGR_HOSTAP_UPDATE_STA_NUM       ACTION_USER_EVENT(SCREEN_ID_IDD_TOP, 13)
#define ACTION_USER_EVENT_NETMGR_AIRP2P_EXITED               ACTION_USER_EVENT(SCREEN_ID_IDD_TOP, 14)
#define ACTION_USER_EVENT_NETMGR_AIRP2P_ENTERED              ACTION_USER_EVENT(SCREEN_ID_IDD_TOP, 15)
#define ACTION_USER_EVENT_SET_VOLUME                         ACTION_USER_EVENT(SCREEN_ID_IDD_TOP, 16)
#define ACTION_USER_EVENT_SHOW_DEMO                          ACTION_USER_EVENT(SCREEN_ID_IDD_TOP, 17)
#define ACTION_USER_EVENT_BT_CONNECTED                       ACTION_USER_EVENT(SCREEN_ID_IDD_TOP, 18)
#define ACTION_USER_EVENT_BT_DISCONNECT                      ACTION_USER_EVENT(SCREEN_ID_IDD_TOP, 19)
#define ACTION_USER_EVENT_SET_FLIP                           ACTION_USER_EVENT(SCREEN_ID_IDD_TOP, 20)
#define ACTION_USER_EVENT_USB_MOUNT                          ACTION_USER_EVENT(SCREEN_ID_IDD_TOP, 21)
#define ACTION_USER_EVENT_USB_UNMOUNT                        ACTION_USER_EVENT(SCREEN_ID_IDD_TOP, 22)
#define ACTION_USER_EVENT_SD_MOUNT                           ACTION_USER_EVENT(SCREEN_ID_IDD_TOP, 23)
#define ACTION_USER_EVENT_SD_UNMOUNT                         ACTION_USER_EVENT(SCREEN_ID_IDD_TOP, 24)
#define ACTION_USER_EVENT_NET_UPG_URL_CHECK_OK               ACTION_USER_EVENT(SCREEN_ID_IDD_TOP, 25)
#define ACTION_USER_EVENT_NET_UPG_URL_CHECK_FAIL             ACTION_USER_EVENT(SCREEN_ID_IDD_TOP, 26)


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

struct bt_ctrl {
	char name[128];
	char mac[6];
};

static net_ctrl g_net_ctrl = {};
static bt_ctrl g_bt_ctrl = {0};
static unsigned int g_volume;
static unsigned int g_language_sel = 0;
static lv_timer_t *g_demo_timer;
static lv_timer_t *g_wifi_timer;
static lv_timer_t *g_mute_timer;
static lv_timer_t *g_save_volume_timer;
static lv_timer_t *g_slider_timer;
static idv_struct_network_infoValue g_net_info;
static HSVC::IptvMgrApi *g_iptv_api = nullptr;
static HSVC::CastUmApi *g_cast_um_api = nullptr;
static HSVC::CastAirApi *g_cast_air_api = nullptr;
static HSVC::CastDlnaApi *g_cast_dlna_api = nullptr;
static HSVC::CastDialApi *g_cast_dial_api = nullptr;
static HSVC::CastMiraApi *g_cast_mira_api = nullptr;
static HSVC::CastHidApi *g_cast_hid_api = nullptr;
static HSVC::SystemPropertyApi *g_sys_prop = nullptr;
static HSVC::AudioPropertyApi *g_audio_prop_api = nullptr;
static HSVC::BtPropertyApi *g_bt_prop = nullptr;
static HSVC::SysMgrApi *g_sys_api = nullptr;
static void blink_ssid(bool blink);
static void timer_blink_ssid(lv_timer_t *timer);
static void timer_hide_volume_slider(lv_timer_t *timer);
static void timer_hide_mute_icon(lv_timer_t *timer);
static int g_popup_string_id = -1;
static lv_group_t *g_group = NULL;
static lv_group_t *g_group_pre = NULL; //backup previous group
static HsvcDisplayMgrFlipParam g_flip_param;
static idv_struct_photo_playinfoValue g_photo_multi_info;
static uint64_t g_last_set_volume_time;
static 	HsvcMultiDisSrc g_ui_dis_src;

static bool g_wdt_enable = false;
static lv_timer_t *g_wdt_timer = NULL;
#ifdef CONFIG_WDT_TIMEOUT
	static uint32_t g_wdt_feed_time = CONFIG_WDT_TIMEOUT / 5;
#else
	static uint32_t g_wdt_feed_time = 3000;
#endif
static int g_http_upgrade_check_first = 0;

static int32_t g_idd_top_objs[] = {
	WIDGET_ID_IDC_TOP_MSG_BTN_YES,
	WIDGET_ID_IDC_TOP_MSG_BTN_NO,
};

#ifdef __cplusplus
extern "C" {
#endif
__attribute__((weak)) void fbdev_set_rotate(int rotate, int hor_flip, int ver_flip){}
#ifdef __cplusplus
}
#endif

static bool choose_pop_msg_is_open(void)
{
	return !lv_obj_has_flag(action_get_obj(WIDGET_ID_IDC_TOP_MSG_BACKGROUND), LV_OBJ_FLAG_HIDDEN);
}

static void choose_pop_msg_open(int str_id)
{
	if (choose_pop_msg_is_open())
		return;

	//backup former group
	lv_indev_t *indev = lv_indev_get_act();
	if (indev)
		g_group_pre = indev->group;

	if (!g_group) {
		g_group = action_lv_group_create(g_idd_top_objs, ACTION_ARRAY_SIZE(g_idd_top_objs));
		lv_group_set_wrap(g_group, true);

		//Clear LV_OBJ_FLAG_EVENT_BUBBLE, to avoid the left/right keys pass over to top
		//screen by the two buttons.
		lv_obj_clear_flag(action_get_obj(WIDGET_ID_IDC_TOP_MSG_BTN_YES), LV_OBJ_FLAG_EVENT_BUBBLE);
		lv_obj_clear_flag(action_get_obj(WIDGET_ID_IDC_TOP_MSG_BTN_NO), LV_OBJ_FLAG_EVENT_BUBBLE);
	}
	action_input_set_group(g_group);

	//set default button
	action_lv_group_focus(WIDGET_ID_IDC_TOP_MSG_BTN_NO);

	if (str_id > 0) {
		g_popup_string_id = str_id;
		const char *msg = get_var_ids(get_var_idv_language_id(), str_id);
		set_var_idv_top_pop_msg_choice(msg);
	}

	flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_TOP_MSG_BACKGROUND, false);
}

static void choose_pop_msg_close(void)
{
	if (!choose_pop_msg_is_open())
		return;

	//set default button
	action_lv_group_focus(WIDGET_ID_IDC_TOP_MSG_BTN_NO);

	flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_TOP_MSG_BACKGROUND, true);

	//restore former group and focus object
	if (g_group_pre)
		action_input_set_group(g_group_pre);
}

static void FmgrNotifyCallback(Consumer *consumer, const Topic *topic, const Request *request)
{
	HsvcFmgrNotifyTopic *notify = (HsvcFmgrNotifyTopic *)request->data;
	(void)consumer;
	(void)topic;

	switch (notify->notifyType) {
	case HSVC_FMGR_NOTIFY_USB_MOUNT: {
		printf("[Notify usb mount at %s]\r\n", notify->mountPoint);
		if (HSVC_CHIP_ID_HC17XX == actions_get_chip_id()) {
			action_import_pq_data_from_mount(notify->mountPoint);
		}
		action_input_user_event(ACTION_USER_EVENT_USB_MOUNT);
		break;
	}
	case HSVC_FMGR_NOTIFY_USB_UNMOUNT: {
		printf("[Notify usb unmount from %s]\r\n", notify->mountPoint);
		action_input_user_event(ACTION_USER_EVENT_USB_UNMOUNT);
		break;
	}
	case HSVC_FMGR_NOTIFY_USB_MOUNT_FAIL:
		printf("[Notify usb mount fail at %s]\r\n", notify->mountPoint);
		break;
	case HSVC_FMGR_NOTIFY_USB_UNMOUNT_FAIL:
		printf("[Notify usb unmount fail from %s]\r\n", notify->mountPoint);
		break;
	case HSVC_FMGR_NOTIFY_SD_MOUNT: {
		printf("[Notify sd mount at %s]\r\n", notify->mountPoint);
		if (HSVC_CHIP_ID_HC17XX == actions_get_chip_id()) {
			action_import_pq_data_from_mount(notify->mountPoint);
		}
		action_input_user_event(ACTION_USER_EVENT_SD_MOUNT);
		break;
	}
	case HSVC_FMGR_NOTIFY_SD_UNMOUNT: {
		printf("[Notify sd unmount from %s]\r\n", notify->mountPoint);
		action_input_user_event(ACTION_USER_EVENT_SD_UNMOUNT);
		break;
	}
	case HSVC_FMGR_NOTIFY_SD_MOUNT_FAIL:
		printf("[Notify sd mount fail at %s]\r\n", notify->mountPoint);
		break;
	case HSVC_FMGR_NOTIFY_SD_UNMOUNT_FAIL:
		printf("[Notify sd unmount fail from %s]\r\n", notify->mountPoint);
		break;
	default:
		break;
	}
}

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
	case HSVC_NETMGR_NOTIFY_AIRP2P_EXITED: // wait DEVICE_ACTIVATED
		action_input_user_event(ACTION_USER_EVENT_NETMGR_AIRP2P_EXITED);
		break;
	case HSVC_NETMGR_NOTIFY_AIRP2P_ENTERED:
		action_input_user_event(ACTION_USER_EVENT_NETMGR_AIRP2P_ENTERED);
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
	case HSVC_PROPERTY_MSG_SET_CAST_AUDIO_OUTPUT_VOLUME:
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

static void iptv_notify_callback(Consumer *consumer, const Topic *topic, const Request *request)
{
	HsvcIptvMgrNotifyTopic *notify = (HsvcIptvMgrNotifyTopic *)request->data;
	(void)consumer;
	(void)topic;

	switch (notify->notifyType) {
	case HSVC_IPTVMGR_NOTIFY_INVALID_CERT:
		action_input_user_event(ACTION_USER_EVENT_SHOW_DEMO);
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

	switch (notify->notifyType) {
	case HSVC_CAST_AIR_NOTIFY_INVALID_CERT:
	case HSVC_CAST_AIR_NOTIFY_P2P_INVALID_CERT:
	case HSVC_CAST_AIR_NOTIFY_HID_INVALID_CERT:
	case HSVC_CAST_AIR_NOTIFY_HIDM_INVALID_CERT:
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
	case HSVC_CAST_UM_NOTIFY_IUM_HID_INVALID_CERT:
	case HSVC_CAST_UM_NOTIFY_AUM_HID_INVALID_CERT:
	case HSVC_CAST_UM_NOTIFY_IUM_HIDM_INVALID_CERT:
	case HSVC_CAST_UM_NOTIFY_AUM_HIDM_INVALID_CERT:
		action_input_user_event(ACTION_USER_EVENT_SHOW_DEMO);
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

	switch (notify->notifyType) {
	case HSVC_BT_NOTIFY_CONNECT_RES:
		memset(&g_bt_ctrl, 0, sizeof(struct bt_ctrl));
		memcpy(g_bt_ctrl.name, notify->deviceItem.name, sizeof(g_bt_ctrl.name));
		memcpy(g_bt_ctrl.mac, notify->deviceItem.mac, sizeof(g_bt_ctrl.mac));
		action_input_user_event(ACTION_USER_EVENT_BT_CONNECTED);
		break;
	case HSVC_BT_NOTIFY_DISCONNECT_RES:
		memset(&g_bt_ctrl, 0, sizeof(struct bt_ctrl));
		action_input_user_event(ACTION_USER_EVENT_BT_DISCONNECT);
		break;
	default:
		break;
	}

}

static void netupg_notify_callback(Consumer *consumer, const Topic *topic, const Request *request)
{
	(void)consumer;
	HsvcNetUpgNotifyTopic *notify = (HsvcNetUpgNotifyTopic *)request->data;

	switch (notify->notifyType) {
	case HSVC_NETUPG_NOTIFY_UPG_URL_CHECK_OK:
		action_input_user_event(ACTION_USER_EVENT_NET_UPG_URL_CHECK_OK);
		break;
	case HSVC_NETUPG_NOTIFY_UPG_URL_CHECK_FAIL:
		action_input_user_event(ACTION_USER_EVENT_NET_UPG_URL_CHECK_FAIL);
		break;
	default:
		break;
	}
}

static void hid_notify_callback(Consumer *consumer, const Topic *topic, const Request *request)
{
	(void)consumer;
	HsvcCastHidNotifyTopic *notify = (HsvcCastHidNotifyTopic *)request->data;

	switch (notify->notifyType) {
	case HSVC_CAST_HID_NOTIFY_TP_INVALID_CERT:
	case HSVC_CAST_HID_NOTIFY_TPM_INVALID_CERT:
		action_input_user_event(ACTION_USER_EVENT_SHOW_DEMO);
		break;
	default:
		break;
	}
}

static void detect_storage(void)
{
	int32_t session_id;
	session_id = SAMGR_CreateSession("detect-store");
	HSVC::FmgrApi fmgr(HSVC_FMGR_FILE_TYPE_DIR);
	fmgr.OpenSession(session_id);
	unsigned int num = 0, total = 0;
	fmgr.NewFileList("/media", num, total);
	if (num > 0) {
		std::vector<HsvcFmgrItem> items;
		num = fmgr.GetItems(0, num, items);
		for (int i = 0; i < num; i++) {
			if (strstr(items.at(i).name, "mmc")) {
				set_var_idv_sd_available(get_var_idv_sd_available() + 1);
				printf("[Detect mmc storage %s!]\r\n", items.at(i).name);
			} else {
				set_var_idv_usb_available(get_var_idv_usb_available() + 1);
				printf("[Detect usb storage %s!]\r\n", items.at(i).name);
			}
		}
	}
	SAMGR_CloseSession(session_id);
}

static void get_volume(void)
{
	g_volume = (unsigned int)g_audio_prop_api->GetAudioOutputVolume() * 33 / 99;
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
	unsigned int sel = (unsigned int)dis_prop.GetDisplayColorTemp();
	action_set_pq(sel);
	if (HSVC_CHIP_ID_HC17XX == actions_get_chip_id()) {
		sel = (unsigned int)dis_prop.GetDisplaySharpness();
		action_set_pq_sharpness(sel);
		action_import_pq_data(NULL);
		uint32 sharpness_count = 0;
		dis_mgr.GetSharpnessCount(HSVC_DIS_TYPE_HD, sharpness_count);
		if (sel > (sharpness_count-1)) {
			sel = (sharpness_count-1);
			dis_prop.SetDisplaySharpness(sel);
		}
	}

	idv_struct_setting_dataValue setting_data = flow::getGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_SETTING_DATA);
	float factor = dis_prop.GetDisplaySystemZoomFactor();
	setting_data.zoomout_cnt(100 * (1.0f - factor));
}

static void system_setting_init(void)
{
	idv_struct_setting_dataValue setting_data = flow::getGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_SETTING_DATA);
	/* Init menu show time based on saved properties */
	unsigned char menu_showtime = (unsigned char)g_sys_prop->GetSystemTimeMenuShow();
	setting_data.time_menu_show(menu_showtime);
	if (menu_showtime > 0) {
		action_create_public_timer(
			PUBLIC_TIMER_SETTING_MENU_EXIT,
			[](lv_timer_t *timer) {
				action_input_user_event_force(ACTION_TIMER_USER_EVENT_SETTING_MENU_EXIT);
			},
			menu_showtime * 5000,
			nullptr
		);
	}
	/* Init auto sleep based on saved properties */
	unsigned char auto_sleep = (unsigned char)g_sys_prop->GetSystemTimeAutoSleep();
	setting_data.time_auto_sleep(auto_sleep);
	if (auto_sleep > 0) {
		action_create_public_timer(
			PUBLIC_TIMER_AUTO_SLEEP,
			[](lv_timer_t *timer) {
				action_input_user_event_force(ACTION_TIMER_USER_EVENT_AUTO_SLEEP);
			},
			auto_sleep * 3600 * 1000,
			nullptr
		);
	}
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

static void subscribe_iptv_notify_topic(bool subscribe)
{
	Topic topic = TOPIC_HSVC_IPTVMGR_NOTIFY;
	Consumer c1 = { .identity = INVALID_IDENTITY, .Notify = iptv_notify_callback };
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

static void subscribe_bt_notify_topic(bool subscribe)
{
	Topic topic = TOPIC_HSVC_BT_NOTIFY;
	Consumer c1 = { .identity = INVALID_IDENTITY, .Notify = bt_notify_callback };
	if (subscribe)
		SAMGR_SubscribeTopic(&topic, &c1);
	else
		SAMGR_UnsubscribeTopic(&topic, &c1);
}

static void subscribe_netupg_notify_topic(bool subscribe)
{
	Topic topic = TOPIC_HSVC_NETUPG_NOTIFY;
	Consumer c1 = { .identity = INVALID_IDENTITY, .Notify = netupg_notify_callback };
	if (subscribe)
		SAMGR_SubscribeTopic(&topic, &c1);
	else
		SAMGR_UnsubscribeTopic(&topic, &c1);
}

static void subscribe_hid_notify_topic(bool subscribe)
{
	Topic topic = TOPIC_HSVC_CAST_HID_NOTIFY;
	Consumer c1 = { .identity = INVALID_IDENTITY, .Notify = hid_notify_callback };
	if (subscribe)
		SAMGR_SubscribeTopic(&topic, &c1);
	else
		SAMGR_UnsubscribeTopic(&topic, &c1);
}

static void reset_net_info(void)
{
	g_net_info.wifi_not_exist(false);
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
	HSVC::NetMgrApi net_mgr;
	if (net_mgr.GetNetInfo(resp) != 0) {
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
		if (strlen(g_net_ctrl.sta_ip) > 0)
			g_net_info.wifi_connected(true);
	} else if (g_net_ctrl.state == HSVC_NETMGR_STATE_NODEVICE) {
		g_net_info.wifi_not_exist(true);
	}
	g_net_info.ap_ip(g_net_ctrl.ap_ip);
	g_net_info.ap_pwd(g_net_ctrl.ap_pwd);
	g_net_info.ap_ssid(g_net_ctrl.ap_ssid);
	g_net_info.sta_ssid(g_net_ctrl.sta_ssid);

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

	if (g_iptv_api->IsServiceValid() && g_iptv_api->IsDemo() == true) {
		is_demo = true;
		strncat(demo_content, "y", sizeof(demo_content));
	}

	if ((g_cast_air_api->IsServiceValid() && g_cast_air_api->IsHidDemo() == true) || \
	    (g_cast_um_api->IsServiceValid() && g_cast_um_api->IsHidDemo() == true) || \
	    (g_cast_hid_api->IsServiceValid() && g_cast_hid_api->IsTpDemo() == true)) {
		is_demo = true;
		strncat(demo_content, "h", sizeof(demo_content));
	}

	if ((g_cast_air_api->IsServiceValid() && g_cast_air_api->IsHidmDemo() == true) || \
	    (g_cast_um_api->IsServiceValid() && g_cast_um_api->IsHidmDemo() == true) || \
	    (g_cast_hid_api->IsServiceValid() && g_cast_hid_api->IsTpmDemo() == true)) {
		is_demo = true;
		strncat(demo_content, "m", sizeof(demo_content));
	}

	if (is_demo) {
		snprintf(demo_str, sizeof(demo_str), "demo(%s)", demo_content);
		set_var_idv_top_demo_str(demo_str);
	} else {
		set_var_idv_top_demo_str("");
	}
}

static void timer_demo_check(lv_timer_t *timer)
{
	if (g_iptv_api->IsServiceValid()) {
		subscribe_iptv_notify_topic(false);
	}
	if (g_cast_um_api->IsServiceValid()) {
		subscribe_um_notify_topic(false);
	}
	if (g_cast_air_api->IsServiceValid()) {
		subscribe_air_notify_topic(false);
	}
	if (g_cast_dial_api->IsServiceValid()) {
		subscribe_dial_notify_topic(false);
	}
	if (g_cast_hid_api->IsServiceValid()) {
		subscribe_hid_notify_topic(false);
	}
	show_demo();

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

static void get_bt_connect_device_info()
{
	std:: vector<HsvcBtDeviceItem> save_list;
	HSVC::BtApi btapi;

	int ret = btapi.GetSavedDeviceList(save_list);
	if (ret != 0) {
		return ;
	}

	for (int i = 0; i < save_list.size(); i++) {
		if (save_list.at(i).status == HSVC_BT_DEVICE_STATUS_CONNECTED) {
			memset(&g_bt_ctrl, 0, sizeof(bt_ctrl));
			memcpy(g_bt_ctrl.name, save_list.at(i).name, sizeof(save_list.at(i).name));
			memcpy(g_bt_ctrl.mac, save_list.at(i).mac, sizeof(save_list.at(i).mac));
			break;
		}
	}

	return ;
}

static int bt_connected_device_display(char *name)
{
	int onoff = g_bt_prop->GetBtOnOff();
	idv_struct_setting_dataValue setting_data = flow::getGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_SETTING_DATA);
	if (onoff) {
		setting_data.bluetooth_mode(onoff);
	}

	//idv_struct_setting_dataValue setting_data = flow::getGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_SETTING_DATA);
	setting_data.connected_device(name);
	return 0;
}

static void __action_wd_feed(void)
{
	if (nullptr == g_sys_api || false == g_wdt_enable)
		return;

	g_sys_api->WatchdogFeed();
}

static void timer_wdt_feed(lv_timer_t *timer)
{
	__action_wd_feed();
}

static void __action_wd_start(void)
{
#ifdef BR2_PACKAGE_APP_WATCHDOG_DISABLE
	return;
#endif

	if (g_wdt_enable)
		return;

	if (nullptr != g_sys_api) {
		if (!g_sys_api->WatchdogStart())
			g_wdt_enable = true;
	}

	if (g_wdt_enable) {
		g_wdt_timer = lv_timer_create(timer_wdt_feed, g_wdt_feed_time, NULL);
		lv_timer_set_repeat_count(g_wdt_timer, -1);
	}
}

void action_top_on_screen_load(void *flowState, lv_event_t *e)
{
	set_var_idv_top_buffing_str("100%");

	if (g_iptv_api == nullptr)
		g_iptv_api = new HSVC::IptvMgrApi();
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
	if (g_bt_prop == nullptr)
		g_bt_prop = new HSVC::BtPropertyApi();
	if (g_sys_api == nullptr)
		g_sys_api = new HSVC::SysMgrApi();
	if (g_cast_hid_api == nullptr)
		g_cast_hid_api = new HSVC::CastHidApi();

	HSVC::DisplayPropertyApi dis_pro;
	dis_pro.GetDisplayMultiScreen(MULTI_DIS_UI1, g_ui_dis_src);

	if (g_iptv_api->IsServiceValid()) {
		subscribe_iptv_notify_topic(true);
	}
	if (g_cast_um_api->IsServiceValid()) {
		subscribe_um_notify_topic(true);
	}
	if (g_cast_air_api->IsServiceValid()) {
		subscribe_air_notify_topic(true);
	}
	if (g_cast_dial_api->IsServiceValid()) {
		subscribe_dial_notify_topic(true);
	}
	if (g_cast_hid_api->IsServiceValid()) {
		subscribe_hid_notify_topic(true);
	}
	show_demo();
	demo_check(30 * 1000);

	detect_storage();

	Topic topic = TOPIC_HSVC_FMGR_NOTIFY;
	Consumer c1 = { .identity = INVALID_IDENTITY, .Notify = FmgrNotifyCallback };
	SAMGR_SubscribeTopic(&topic, &c1);
	subscribe_property_notify_topic(true);

	volume_init();
	system_setting_init();
	display_setting_init();

	g_net_info = flow::getGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_NETWORK_INFO);
	subscribe_net_notify_topic(true);
	get_net_info();

	subscribe_display_notify_topic(true);
	get_bt_connect_device_info();
	bt_connected_device_display(g_bt_ctrl.name);
	subscribe_bt_notify_topic(true);

	static auto once_call = [&](){
		__action_wd_start();
		HSVC::DisMgrApi dis_mgr;
		dis_mgr.SetDisplayOnoff(false);
		return 0;
	}();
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

static void timer_hide_mute_icon(lv_timer_t *timer)
{
	idv_struct_setting_dataValue setting_data = flow::getGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_SETTING_DATA);
	if (!setting_data.ismute())
		flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_TOP_MUTE, true);
	lv_timer_del(g_mute_timer);
	g_mute_timer = NULL;
}

static void update_volume_display(bool unmute_if_muted)
{
	idv_struct_setting_dataValue setting_data = flow::getGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_SETTING_DATA);
	setting_data.volume((int)g_volume);
	if (unmute_if_muted && setting_data.ismute())
		change_mute_status();
}

static void timer_hide_volume_slider(lv_timer_t *timer)
{
	hide_volume_slider(true);
	update_volume_display(false);
}

static void update_language_select(void *flowState, lv_event_t *e)
{
	set_var_idv_language_id(g_language_sel);
	flow_of_event_handler_cb_idd_setting_language_idd_setting_language_on_language_update(flowState, e);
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

static void __action_top_change_flip_mode(void)
{
	unsigned char flip = g_sys_prop->GetSystemFlipMode();
	flip = (++ flip) % 4;
	idv_struct_setting_dataValue setting_data = flow::getGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_SETTING_DATA);
	setting_data.flip(flip);
	g_sys_prop->SetSystemFlipMode(flip);
	g_sys_prop->SaveAll();
}

static bool __action_is_hdmirx_cec_key(void)
{
#ifdef CONFIG_ENABLE_SCREEN_ID_IDD_HDIN
	if (SCREEN_ID_IDD_HDIN != action_get_current_screen_id())
		return false;
#else
	return false;
#endif

	HSVC::HdmiRxApi hdmi_rx_api;
	if (hdmi_rx_api.IsServiceValid()) {
		static volatile int get_flag = 0;
		HsvcHdmiRxStatus hdmi_rx_status;
		if (!get_flag && !hdmi_rx_api.GetStatus(hdmi_rx_status))
			get_flag = 1;
		//In dual hdmi rx solution(D7xxx), there is only one SOC CEC pin, dual hdmi rx
		// connect to one SOC CEC pin, so system can not know which hdmi rx CEC is connected
		//If one hdmi rx has CEC, the other one has no CEC, system always think CEC is connected(actived).
		//that may result in volume and mute can not showed in hdmir rx without CEC(system think has CEC)
		//So only in SOC single hdmi rx solution, CEC process volume and mute hotkey.
		if (hdmi_rx_status.switchType != HSVC_HDMIRX_SWITCH_TYPE_NONE)
			return false;

		if (hdmi_rx_api.CecIsActive())
			return true;
		else
			return false;
	} else {
		return false;
	}
}

void action_top_on_key(void *flowState, lv_event_t *e)
{
	unsigned int volume = g_volume;
	uint32_t key = action_key_event_get_key(e);
	uint32_t flags = action_key_event_get_flags(e);
	HSVC::HdmiRxApi hdmi_rx_api;

	uint16_t screen_id = ACTION_USER_EVENT_TO_SCREEN_ID(key);
	// 物理按键触发
	if (0 == screen_id) {
		action_operate_public_timer(PUBLIC_TIMER_SETTING_MENU_EXIT, lv_timer_reset);
		action_operate_public_timer(PUBLIC_TIMER_AUTO_SLEEP, lv_timer_reset);
	} else if (action_get_current_screen_id() != screen_id && screen_id > 0 && screen_id < SCREEN_ID_IDD_TOP) {
		// 由非活动页面且非top的页面触发，判断flags是否有force，转发到对应窗口处理
		if (flags & USER_EVENT_FLAG_FORCE) {
			uint32_t key_with_flags = ACTION_USER_EVENT_ADD_FLAGS(ACTION_USER_EVENT(screen_id, key), flags);
			lv_event_send(action_get_obj(ACTION_SCREEN_ID_TO_WIDGET_ID(screen_id)), LV_EVENT_KEY, &key_with_flags);
		}
		return;
	}
	switch (key) {
	case HVK_V_UP:
		if (__action_is_hdmirx_cec_key())
			return;

		hide_volume_slider(false);
		if (volume < 33) {
			volume += 1;
		}
		update_volume(volume);
		g_volume = volume;
		update_volume_display(true);
		break;
	case HVK_V_DOWN:
		if (__action_is_hdmirx_cec_key())
			return;

		hide_volume_slider(false);
		if (volume > 0) {
			volume -= 1;
			update_volume(volume);
			g_volume = volume;
			update_volume_display(true);
		}
		break;
	case HVK_LEFT:
		if (choose_pop_msg_is_open() && g_group)
			action_lv_group_focus_prev(g_group);
		break;
	case HVK_RIGHT:
		if (choose_pop_msg_is_open() && g_group)
			action_lv_group_focus_next(g_group);
		break;
	case HVK_ESCAPE:
		if (choose_pop_msg_is_open()) {
			choose_pop_msg_close();
			g_popup_string_id = -1;
		}
		break;
	case HVK_MUTE:
		if (__action_is_hdmirx_cec_key())
			return;

		change_mute_status();
		break;
	case HVK_POWER:
		if (TEXTS_IDS_SURE_ENTER_STANDBY != g_popup_string_id) {
			choose_pop_msg_open(TEXTS_IDS_SURE_ENTER_STANDBY);
		}
		else {
			if (nullptr != g_sys_api) {
				HSVC::PropertyApiCommon property_api;
				property_api.SaveAll();
				g_sys_api->Standby();
			}
		}
		break;
	case HVK_RED: //projector mode switch
		g_photo_multi_info = flow::getGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_PHOTO_PLAYINFO);
		if (g_photo_multi_info.in_photo_flag() == false || g_photo_multi_info.multi_grid() == 0) {
			__action_top_change_flip_mode();
		}
		break;
	case ACTION_USER_EVENT_GOT_VOLUME:
		update_volume_display(false);
		break;
	case ACTION_USER_EVENT_SET_VOLUME:
		update_volume_display(false);
		hide_volume_slider(false);
		break;
	case ACTION_USER_EVENT_GOT_LANGUAGE:
		update_language_select(flowState, e);
		break;
	case ACTION_USER_EVENT_NETMGR_AIRP2P_EXITED:
		g_net_info.ap_num(0);
		g_net_info.sta_ssid("");
		g_net_info.wifi_scanning(false);
		g_net_info.wifi_not_exist(true);
		g_net_info.wifi_detecting(true);
		g_net_info.wifi_connected(false);
		blink_ssid(false);
		break;
	case ACTION_USER_EVENT_NETMGR_DEVICE_REMOVED:
		g_net_info.ap_num(0);
		g_net_info.sta_ssid("");
		g_net_info.wifi_scanning(false);
		g_net_info.wifi_not_exist(true);
		g_net_info.wifi_connected(false);
		blink_ssid(false);
		break;
	case ACTION_USER_EVENT_NETMGR_AIRP2P_ENTERED:
		g_net_info.wifi_not_exist(false);
		break;
	case ACTION_USER_EVENT_NETMGR_DEVICE_DETECTED:
		get_net_info();
		break;
	case ACTION_USER_EVENT_NETMGR_DEVICE_ACTIVATED:
	case ACTION_USER_EVENT_NETMGR_DEVICE_INACTIVATED:
		blink_ssid(false);
		g_net_info.sta_ip("");
		g_net_info.sta_ssid("");
		g_net_info.wifi_scanning(false);
		g_net_info.wifi_connected(false);
		g_net_info.wifi_not_exist(false);
		g_net_info.wifi_detecting(false);
		g_net_info.wifi_connecting(false);
		break;
	case ACTION_USER_EVENT_NETMGR_WIFI_DISCONNECTED:
		g_net_info.sta_ip("");
		g_net_info.sta_ssid("");
		g_net_info.wifi_connected(false);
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
		//auto network upgrade
		if (g_http_upgrade_check_first == 0) {
			int rc = -1;
			g_http_upgrade_check_first = 1;
			HSVC::NetUpgApi g_netupg;
			rc = g_netupg.NetUpgStart(HSVC_NETUPG_URL_REQ_TYPE_URL_CHECK, NULL);
			if (0 == rc) {
				subscribe_netupg_notify_topic(true);
			}
		}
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
	case ACTION_TIMER_USER_EVENT_AUTO_SLEEP: {
		if (nullptr != g_sys_api)
			g_sys_api->Standby();
		break;
	}
	case ACTION_USER_EVENT_SET_FLIP:
		fbdev_set_rotate(g_flip_param.fbRotate,g_flip_param.horizontalMirror,g_flip_param.verticalMirror);
		break;
	case ACTION_USER_EVENT_SHOW_DEMO:
		show_demo();
		break;
	case ACTION_USER_EVENT_BT_CONNECTED:
	case ACTION_USER_EVENT_BT_DISCONNECT:
		bt_connected_device_display(g_bt_ctrl.name);
		break;
	case ACTION_USER_EVENT_USB_MOUNT: {
		set_var_idv_usb_available(get_var_idv_usb_available() + 1);
		set_var_idv_usb_plug_inout(true);
		const char *msg = get_var_ids(get_var_idv_language_id(), TEXTS_IDS_USB_PLUGIN);
		set_var_idv_top_text_msg(msg);
		action_msg_popup(WIDGET_ID_IDC_TOP_MSG, true, 1000);
		break;
	}
	case ACTION_USER_EVENT_USB_UNMOUNT: {
		int n = get_var_idv_usb_available();
		if (n > 0)
			n--;
		set_var_idv_usb_available(n);
		set_var_idv_usb_plug_inout(false);
		const char *msg = get_var_ids(get_var_idv_language_id(), TEXTS_IDS_USB_PLUGOUT);
		set_var_idv_top_text_msg(msg);
		action_msg_popup(WIDGET_ID_IDC_TOP_MSG, true, 1000);
		uint16_t current_screen_id = action_get_current_screen_id();
        if (current_screen_id == SCREEN_ID_IDD_FILELIST) {
            uint32_t event_disk_removed = ACTION_USER_EVENT(current_screen_id, 0);
            lv_event_send(action_get_obj(ACTION_SCREEN_ID_TO_WIDGET_ID(current_screen_id)), LV_EVENT_KEY, &event_disk_removed);
		}
		break;
	}
	case ACTION_USER_EVENT_SD_MOUNT: {
		set_var_idv_sd_available(get_var_idv_sd_available() + 1);
		set_var_idv_sd_plug_inout(true);
		const char *msg = get_var_ids(get_var_idv_language_id(), TEXTS_IDS_SD_PLUGIN);
		set_var_idv_top_text_msg(msg);
		action_msg_popup(WIDGET_ID_IDC_TOP_MSG, true, 1000);
		break;
	}

	case ACTION_USER_EVENT_SD_UNMOUNT: {
		int n = get_var_idv_sd_available();
		if (n > 0)
			n--;
		set_var_idv_sd_available(n);
		set_var_idv_sd_plug_inout(false);
		const char *msg = get_var_ids(get_var_idv_language_id(), TEXTS_IDS_SD_PLUGOUT);
		set_var_idv_top_text_msg(msg);
		action_msg_popup(WIDGET_ID_IDC_TOP_MSG, true, 1000);
		break;
	}

	case ACTION_USER_EVENT_NET_UPG_URL_CHECK_OK: {
		subscribe_netupg_notify_topic(false);
		ScreenArgs args;
		args.Push("upg_type", 3); //0: usb manual upgrade; 1: usb auto upgrade; 2: http manual upgrade; 3:http auto upgrade
		action_set_screen_load_args(SCREEN_ID_IDD_UPGRADE, args);
		return action_push_screen(SCREEN_ID_IDD_UPGRADE, LV_SCR_LOAD_ANIM_NONE, 0, 0);
		break;
	}

	case ACTION_USER_EVENT_NET_UPG_URL_CHECK_FAIL:
		subscribe_netupg_notify_topic(false);
		break;
	default:
		break;
	}
}

void action_top_on_volume_change(void *flowState, lv_event_t *e)
{
	unsigned int volume = lv_slider_get_value(action_get_obj(WIDGET_ID_IDC_TOP_SLIDER_VOLUME));
	update_volume(volume);
	g_volume = volume;
	update_volume_display(true);
}

void action_top_on_touch_volume_bar(void *flowState, lv_event_t *e)
{
	hide_volume_slider(false);
}

void action_top_on_click(void *flowState, lv_event_t *e)
{
	int id = FLOW_USER_DATA_ID(e->user_data);
	if (id == WIDGET_ID_IDD_TOP) {
		action_operate_public_timer(PUBLIC_TIMER_SETTING_MENU_EXIT, lv_timer_reset);
		action_operate_public_timer(PUBLIC_TIMER_AUTO_SLEEP, lv_timer_reset);
	} else if (id == WIDGET_ID_IDC_TOP_SETTING) {
		uint32_t key = HVK_EPG;
		lv_event_send(action_get_obj(ACTION_SCREEN_ID_TO_WIDGET_ID(action_get_current_screen_id())), LV_EVENT_KEY, &key);
	}
	if (-1 == g_popup_string_id)
		return;

	lv_obj_t *focus_btn = lv_group_get_focused(g_group);
	if (WIDGET_ID_IDC_TOP_MSG_BTN_YES == action_get_objid(focus_btn)) {
		if (TEXTS_IDS_SURE_ENTER_STANDBY == g_popup_string_id) {
			if (nullptr != g_sys_api)
				g_sys_api->Standby();
		} else if (TEXTS_IDS_SURE_UPGRADE == g_popup_string_id) {
			//To be done: auto uprade
		}
	}

	choose_pop_msg_close();

	g_popup_string_id = -1;
}
#else
void action_top_on_click(void *flowState, lv_event_t * e) { }
void action_top_on_key(void *flowState, lv_event_t * e) { }
void action_top_on_screen_load(void *flowState, lv_event_t * e) { }
void action_top_on_touch_volume_bar(void *flowState, lv_event_t * e) { }
void action_top_on_volume_change(void *flowState, lv_event_t * e) { }
#endif
