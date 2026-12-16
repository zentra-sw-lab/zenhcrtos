#include "screens.h"
#include "actions.h"
#ifdef CONFIG_ENABLE_SCREEN_ID_IDD_NETWORK

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <pthread.h>
#include <vector>
#include <algorithm>
#include <memory>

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

#define ACTION_USER_EVENT_DEVICE_PLUGOUT                 ACTION_USER_EVENT(SCREEN_ID_IDD_NETWORK, 0)
#define ACTION_USER_EVENT_NETMGR_DEVICE_REMOVED          ACTION_USER_EVENT(SCREEN_ID_IDD_NETWORK, 1)
#define ACTION_USER_EVENT_NETMGR_DEVICE_DETECTED         ACTION_USER_EVENT(SCREEN_ID_IDD_NETWORK, 2)
#define ACTION_USER_EVENT_NETMGR_DEVICE_ACTIVATED        ACTION_USER_EVENT(SCREEN_ID_IDD_NETWORK, 3)
#define ACTION_USER_EVENT_NETMGR_WIFI_CONNECT_SUCCESS    ACTION_USER_EVENT(SCREEN_ID_IDD_NETWORK, 4)
#define ACTION_USER_EVENT_UPDATE_WIFILIST                ACTION_USER_EVENT(SCREEN_ID_IDD_NETWORK, 5)
#define ACTION_USER_EVENT_EXIT                           ACTION_USER_EVENT(SCREEN_ID_IDD_NETWORK, 6)
#define ACTION_USER_EVENT_WIFI_CONNECT_TIMEOUT           ACTION_USER_EVENT(SCREEN_ID_IDD_NETWORK, 7)
#define ACTION_USER_EVENT_WIFI_CONNECT_PWD_ERROR         ACTION_USER_EVENT(SCREEN_ID_IDD_NETWORK, 8)
#define ACTION_USER_EVENT_WIFI_CONNECT_GET_IP_FAIL       ACTION_USER_EVENT(SCREEN_ID_IDD_NETWORK, 9)
#define ACTION_USER_EVENT_WIFI_CONNECT_SSID_NOT_FOUND    ACTION_USER_EVENT(SCREEN_ID_IDD_NETWORK, 10)
#define ACTION_USER_EVENT_WIFI_SCANNING                  ACTION_USER_EVENT(SCREEN_ID_IDD_NETWORK, 11)

#define ICON_WIFI_STRENGTH_1         "\uF0B9"
#define ICON_WIFI_STRENGTH_2         "\uF0BA"
#define ICON_WIFI_STRENGTH_3         "\uF0BB"
#define ICON_WIFI_STRENGTH_4         "\uF0BC"
#define ICON_LOCK                    "\uF023"
typedef enum {
	WIFI_NO_PWD,
	WIFI_NEED_PWD,
	WIFI_CONNECTING,
} wifi_status_e;

static uint16_t kb_sel_id;
static HSVC::NetMgrApi *g_netmgr_api = nullptr;
static idv_struct_network_infoValue g_network_info;
static LvGroupMgr g_group_mgr;
static lv_group_t *g_group;
static lv_group_t *g_network_opt_group;
static int32_t g_network_opt_objs[] = {
	WIDGET_ID_IDC_NETWORK_ONOFF,
	WIDGET_ID_IDC_NETWORK_SEARCH,
	WIDGET_ID_IDC_NETWORK_ADDNET,
	WIDGET_ID_IDC_NETWORK_HOME,
};

static lv_group_t *g_wifi_group;

static lv_group_t *g_wifi_write_info_group;
static int32_t g_wifi_write_info_objs[] = {
	WIDGET_ID_IDC_NETWORK_WIFI_PASSWD,
	WIDGET_ID_IDC_NETWORK_WIFI_SHOW_PASSWD,
	WIDGET_ID_IDC_NETWORK_WIFI_CANCEL,
	WIDGET_ID_IDC_NETWORK_WIFI_CONNECT
};

static lv_group_t *g_addnet_info_group;
static int32_t g_addnet_info_objs[] = {
	WIDGET_ID_IDC_NETWORK_ADDNET_NAME,
	WIDGET_ID_IDC_NETWORK_ADDNET_PASSWD,
	WIDGET_ID_IDC_NETWORK_ADDNET_SECURITY,
	WIDGET_ID_IDC_NETWORK_ADDNET_CANCEL,
	WIDGET_ID_IDC_NETWORK_ADDNET_CONNECT
};

static lv_group_t *g_addnet_security_group;
static int32_t g_addnet_security_objs[] = {
	WIDGET_ID_IDC_NETWORK_ADDNET_SECURITY_OPT,
};

static lv_group_t *g_keyboard_group;
static int32_t g_keyboard_objs[] = {
	WIDGET_ID_IDC_NETWORK_KB
};

static lv_group_t *g_saved_wifi_opt_group;
static int32_t g_saved_wifi_opt_objs[] = {
	WIDGET_ID_IDC_NETWORK_SAVED_WIFI_CONNECT,
	WIDGET_ID_IDC_NETWORK_SAVED_WIFI_DELETE,
};

static lv_group_t *g_reenter_pwd_opt_group;
static int32_t g_reenter_pwd_opt_objs[] = {
	WIDGET_ID_IDC_NETWORK_REENTER_PWD_NO,
	WIDGET_ID_IDC_NETWORK_REENTER_PWD_YES,
};

static lv_group_t *g_reenter_pwd_group;
static int32_t g_reenter_pwd_objs[] = {
	WIDGET_ID_IDC_NETWORK_REENTER_PWD_PASSWD,
	WIDGET_ID_IDC_NETWORK_REENTER_PWD_SHOW_PASSWD,
	WIDGET_ID_IDC_NETWORK_REENTER_PWD_CANCEL,
	WIDGET_ID_IDC_NETWORK_REENTER_PWD_CONNECT,
};

static lv_group_t *g_connected_wifi_opt_group;
static int32_t g_connected_wifi_opt_objs[] = {
	WIDGET_ID_IDC_NETWORK_CONNECTED_WIFI_DISCONNECT,
	WIDGET_ID_IDC_NETWORK_CONNECTED_WIFI_DELETE,
};

static lv_group_t *g_connecting_wifi_disconnect_group;
static int32_t g_connecting_wifi_disconnect_objs[] = {
	WIDGET_ID_IDC_NETWORK_CONNECTING_DISCONNECT,
};

static lv_group_t* g_group_from_kb_return;
static std::vector<HsvcNetMgrWifiApInfo> g_ap_info_list;
static int g_request_scan_flag = 0;
static int g_wait_wifi_active_flag = 0;
static lv_timer_t *g_password_tips_timer;
static lv_timer_t *g_exit_timer = nullptr;
static lv_timer_t *g_connect_signal_timer = nullptr;
static char g_selected_saved_wifi_ssid[64] = { 0 };
static HsvcPropertyWifiEncryptMode g_selected_saved_wifi_encryption;
static uint8_t g_nearby_wifi_start_idx = 0;

static void timer_hide_password_tips(lv_timer_t *timer);
static void timer_wifi_connecting_signal_tips(lv_timer_t *timer);

static inline const char *strength_dbm_to_icon(int strength_dbm)
{
	if (strength_dbm >= 68)
		return ICON_WIFI_STRENGTH_4;
	else if (strength_dbm >= 46)
		return ICON_WIFI_STRENGTH_3;
	else if (strength_dbm >= 24)
		return ICON_WIFI_STRENGTH_2;
	return ICON_WIFI_STRENGTH_1;
}

static int strength_convert(int strength_dbm)
{
	if (strength_dbm >= 68)
		return 3;
	else if (strength_dbm >= 46)
		return 2;
	else if (strength_dbm >= 24)
		return 1;
	else
		return 0;
}

static void assign_wifilist_item(idv_struct_wifilist_itemValue &item, const char *name, int strength, int status, const char *encryption)
{
	item.empty(false);
	item.name(name);
	item.strength(strength);
	item.status(status);
	item.encryption(encryption);
}

static void init_wifilist_item(idv_struct_wifilist_itemValue &item)
{
	item.empty(true);
	item.name("");
	item.strength(0);
	item.status(0);
	item.encryption("");
}

static const char* wifi_encryptmode_map(int mode)
{
	if (mode == HSVC_PROPERTY_WIFI_ENCRYPT_MODE_NONE)
		return "NONE";
	else if (mode == HSVC_PROPERTY_WIFI_ENCRYPT_MODE_WEP)
		return "WEP";
	else if (mode == HSVC_PROPERTY_WIFI_ENCRYPT_MODE_WPA_WPA2)
		return "WPA/WPA2";
	else if (mode == HSVC_PROPERTY_WIFI_ENCRYPT_MODE_WPA3)
		return "WPA3";
	else
		return "WPA/WPA2";
}

static void get_net_info(void)
{
	HsvcNetMgrNetInfo resp;
	if (g_netmgr_api->GetNetInfo(resp) != 0) {
		printf("[Get Net Info failed]\r\n");
		return;
	}

	g_network_info.wifi_on(resp.wifiOnOff);

	if (resp.state == HSVC_NETMGR_STATE_P2PSTA_CONNECTED) {
		printf("dns:        %s\n", resp.sta.dns);
		printf("sta ip:     %s\n", resp.sta.ip);
		printf("netmask:    %s\n", resp.sta.netmask);
		printf("gateway:    %s\n", resp.sta.gateway);
		printf("quality:    %d\n", resp.sta.quality);
		printf("encMode:    %d\n", resp.sta.encryptMode);
		printf("sta freq:   %d\n", resp.sta.freq);

		g_network_info.ap_mode(false);
		g_network_info.sta_ip(resp.sta.ip);
		g_network_info.wifi_connected(true);
		g_network_info.sta_freq(resp.sta.freq);
		g_network_info.quality(resp.sta.quality);
		g_network_info.sta_encryption(wifi_encryptmode_map(resp.sta.encryptMode));
	}

	lv_dropdown_clear_options(action_get_obj(WIDGET_ID_IDC_NETWORK_ADDNET_SECURITY_OPT));
	if (resp.isWpa3Supported) {
		lv_dropdown_set_options(action_get_obj(WIDGET_ID_IDC_NETWORK_ADDNET_SECURITY_OPT), "NONE\nWEP\nWPA/WPA2\nWPA3");
	} else {
		lv_dropdown_set_options(action_get_obj(WIDGET_ID_IDC_NETWORK_ADDNET_SECURITY_OPT), "NONE\nWEP\nWPA/WPA2");
	}
}

static void hide_password_tips(bool hidden)
{
	if (hidden) {
		if (g_password_tips_timer) {
			lv_timer_del(g_password_tips_timer);
			g_password_tips_timer = nullptr;
		}
		flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_NETWORK_PASSWORD_TIPS, true);
	} else {
		if (g_password_tips_timer == nullptr) {
			g_password_tips_timer = lv_timer_create(timer_hide_password_tips, 2000, nullptr);
			lv_timer_set_repeat_count(g_password_tips_timer, 1);
			lv_timer_reset(g_password_tips_timer);
		} else {
			lv_timer_reset(g_password_tips_timer);
		}
		flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_NETWORK_PASSWORD_TIPS, false);
	}
}

static void timer_hide_password_tips(lv_timer_t *timer)
{
	g_password_tips_timer = nullptr;
	hide_password_tips(true);
}

static void wifi_connecting_signal_tips(bool start)
{
	if (start) {
		if (g_connect_signal_timer == nullptr) {
			g_connect_signal_timer = lv_timer_create(timer_wifi_connecting_signal_tips, 500, (void *)-1);
			lv_timer_set_repeat_count(g_connect_signal_timer, -1);
		}
		if (g_connect_signal_timer->paused != 0) {
			lv_timer_reset(g_connect_signal_timer);
			lv_timer_resume(g_connect_signal_timer);
			g_connect_signal_timer->user_data = 0;
		}
	} else {
		if (g_connect_signal_timer)
			lv_timer_pause(g_connect_signal_timer);
	}
}

static void timer_wifi_connecting_signal_tips(lv_timer_t *timer)
{
	static int strength = 0;
	if ((int)timer->user_data > 0)
		strength = (int)timer->user_data;
	strength = (strength + 1) % 4;
	lv_obj_t *connected_obj = lv_obj_get_child(action_get_obj(WIDGET_ID_IDC_WIFI_LIST), 0);
	if (connected_obj) {
		lv_obj_t *icon = lv_obj_get_child(connected_obj, 0);
		if (icon) {
			switch (strength) {
			case 0:
				lv_label_set_text(icon, ICON_WIFI_STRENGTH_1);
				break;
			case 1:
				lv_label_set_text(icon, ICON_WIFI_STRENGTH_2);
				break;
			case 2:
				lv_label_set_text(icon, ICON_WIFI_STRENGTH_3);
				break;
			case 3:
				lv_label_set_text(icon, ICON_WIFI_STRENGTH_4);
				break;
			default:
				break;
			}

		}
	}
}

static void request_active_device(void)
{
	g_netmgr_api->Active();
}

static void request_inactive_device(void)
{
	g_netmgr_api->Inactive();
}

static void request_scan_wifi(void)
{
	g_netmgr_api->Scan();
}

static inline void abort_wifi_scan(void)
{
	if (g_network_info.wifi_scanning()) {
		g_network_info.wifi_scanning(false);
		g_netmgr_api->ScanAbort();
	}
}

static void request_connect_wifi(const char *ssid, const char *pwd = "", bool force_update_pwd = false)
{
	HsvcNetMgrWifiConnectReq data = { 0 };
	strcpy(data.ssid, ssid);
	strcpy(data.pwd, pwd);
	data.forceUpdatePwd = force_update_pwd;
	abort_wifi_scan();
	g_netmgr_api->Connect(data);
}

static int request_connect_hidden_wifi(const char *ssid, const char *pwd, unsigned int encryptMode)
{
	HsvcNetMgrWifiConnectReq data = { 0 };
	if (strlen(ssid) == 0) {
		action_msg_popup(WIDGET_ID_IDC_NETWORK_NAME_IS_EMPTY_TIPS, true, 2000);
		return -1;
	}
	if (encryptMode != 0) {
		int pwd_len = strlen(pwd);
		if (pwd_len < 8 || pwd_len > 32) {
			action_msg_popup(WIDGET_ID_IDC_NETWORK_PASSWORD_LENGTH_TIPS, true, 2000);
			return -1;
		}
	}
	strcpy(data.ssid, ssid);
	strcpy(data.pwd, pwd);
	data.encryptMode = (HsvcPropertyWifiEncryptMode)encryptMode;
	abort_wifi_scan();
	g_netmgr_api->Connect(data);
	return 0;
}

static void request_disconnect_wifi(void)
{
	abort_wifi_scan();
	g_netmgr_api->Disconnect();
}

static void request_abort_connecting_wifi(void)
{
	if (g_network_info.wifi_connecting())
		g_netmgr_api->ConnectAbort();
}

static void request_del_wifi(const char *ssid)
{
	abort_wifi_scan();
	HsvcNetMgrWifiDelSaveApReq req = { 0 };
	strncpy(req.ssid, ssid, sizeof(req.ssid));
	g_netmgr_api->DelSaveAP(req);
}

static int get_wifi_state(HsvcNetMgrWifiApInfo &info)
{
	printf("ssid: %s, %d\n", info.ssid, info.isConnecting);
	if (info.isConnecting)
		return 2;
	else if (info.encryptMode > 0)
		return 1;
	else
		return 0;
}

static inline void update_wifilist_item_content(lv_obj_t *obj_item, const HsvcNetMgrWifiApInfo &ap_info)
{
	unsigned int i = (unsigned int)obj_item->user_data;
	lv_obj_t *icon = lv_obj_get_child(obj_item, 0);
	lv_obj_t *ssid = lv_obj_get_child(obj_item, 1);
	lv_obj_t *extra = lv_obj_get_child(obj_item, 2);
	if (ap_info.quality >= 0) {
		if (!lv_obj_has_flag(obj_item, LV_OBJ_FLAG_CLICKABLE))
			lv_obj_add_flag(obj_item, LV_OBJ_FLAG_CLICKABLE);
		if (icon)
			lv_label_set_text(icon, strength_dbm_to_icon(ap_info.quality));
		if (ssid)
			lv_label_set_text(ssid, ap_info.ssid);
		if (extra) {
			if (ap_info.isConnecting)
				lv_label_set_text(extra, get_var_ids(get_var_idv_language_id(), TEXTS_IDS_CONNECTING));
			else if (ap_info.isConnected)
				lv_label_set_text(extra, get_var_ids(get_var_idv_language_id(), TEXTS_IDS_CONNECTED));
			else if (ap_info.encryptMode > 0)
				lv_label_set_text(extra, ICON_LOCK);
			else
				lv_label_set_text(extra, "");
		}
	} else {
		lv_obj_clear_flag(obj_item, LV_OBJ_FLAG_CLICKABLE);
		if (icon)
			lv_label_set_text(icon, ap_info.ssid);
		if (ssid)
			lv_label_set_text(ssid, "");
		if (extra) {
			if (i == g_nearby_wifi_start_idx - 1) {
				char num_str[4];
				int num = g_ap_info_list.size() - g_nearby_wifi_start_idx;
				snprintf(num_str, sizeof(num_str), "%d", num);
				lv_label_set_text(extra, num_str);
			} else {
				lv_label_set_text(extra, "");
			}
		}
	}
}

static inline void request_get_aplist(void)
{
	g_ap_info_list.resize(0);
	g_netmgr_api->GetAPLIST(g_ap_info_list);

	if (g_ap_info_list.size() <= 0) {
		printf("[Get ApList failed]\r\n");
	}

	// Insert a text item with saved wifi
	HsvcNetMgrWifiApInfo saved_text = {0};
	strcpy(saved_text.ssid, get_var_ids(get_var_idv_language_id(), TEXTS_IDS_SAVE_WIFI));
	saved_text.quality = -1;
	g_ap_info_list.insert(g_ap_info_list.begin(), saved_text);

	printf("\r\n%s()\r\nssid  isSaved  isConnected  isConnecting  isAutoConnect\r\n", __func__);
	auto it = g_ap_info_list.begin() + 1;
	for (; it != g_ap_info_list.end(); ++it) {
		printf("%s %d %d %d %d\r\n", it->ssid, it->isSaved, it->isConnected, it->isConnecting, it->isAutoConnect);
		if (it->isConnected || it->isConnecting) {
			std::swap(*g_ap_info_list.begin(), *it);
		} else if (((it - 1)->quality < 0 || (it - 1)->isSaved) && !it->isSaved) {
			break;
		}
	}
	printf("\r\n");
	// Insert a text item with nearby wifi
	HsvcNetMgrWifiApInfo nearby_text = {0};
	strcpy(nearby_text.ssid, get_var_ids(get_var_idv_language_id(), TEXTS_IDS_WIFI_NEARBY));
	nearby_text.quality = -1;
	g_nearby_wifi_start_idx = it - g_ap_info_list.begin() + 1;
	g_ap_info_list.insert(it, nearby_text);

	if (g_ap_info_list[0].isConnecting)
		wifi_connecting_signal_tips(true);
	else
		wifi_connecting_signal_tips(false);

	action_update_list_content(WIDGET_ID_IDC_WIFI_LIST, g_wifi_group, g_ap_info_list,
		update_wifilist_item_content, UpdateListFocusMode::eFirst);
	int cnt = g_wifi_group->obj_ll.n_size;
	while (!lv_obj_has_flag(lv_group_get_focused(g_wifi_group), LV_OBJ_FLAG_CLICKABLE) && cnt--) {
		action_lv_group_focus_next(g_wifi_group);
	}
	if (g_group != g_wifi_group)
		action_lv_group_defocus(g_wifi_group);
}

static bool isWifiAvailable(void)
{
	return !g_network_info.wifi_not_exist() && g_network_info.wifi_on();
}

static const char *__get_selected_wifi_pwd(void)
{
	const char *pwd = lv_textarea_get_text(action_get_obj(WIDGET_ID_IDC_NETWORK_WIFI_PASSWD));
	return pwd;
}

static void __action_on_device_remove(void)
{
	if (!g_exit_timer) {
		g_exit_timer = lv_timer_create(
			[](lv_timer_t *timer) {
				action_input_user_event(ACTION_USER_EVENT_EXIT);
				if (g_exit_timer) {
					lv_timer_del(g_exit_timer);
					g_exit_timer = nullptr;
				}
			},
			1000,
			NULL
		);
	}
	lv_timer_set_repeat_count(g_exit_timer, 1);
}

static void netmgr_notify_callback(Consumer *consumer, const Topic *topic, const Request *request)
{
	HsvcNetMgrNotifyTopic *notify = (HsvcNetMgrNotifyTopic *)request->data;
	(void)consumer;
	(void)topic;

	switch (notify->notifyType) {
	case HSVC_NETMGR_NOTIFY_WIFI_SCAN_FINISH:
		printf("[SCAN_FINISHED]\r\n");
		action_input_user_event(ACTION_USER_EVENT_UPDATE_WIFILIST);
		break;
	case HSVC_NETMGR_NOTIFY_DEVICE_DETECTED:
		printf("[wifi detected %s]\r\n", notify->wifiModelName);
		action_input_user_event(ACTION_USER_EVENT_NETMGR_DEVICE_DETECTED);
		break;
	case HSVC_NETMGR_NOTIFY_DEVICE_REMOVED:
		printf("[wifi removed %s]\r\n", notify->wifiModelName);
		action_input_user_event(ACTION_USER_EVENT_NETMGR_DEVICE_REMOVED);
		break;
	case HSVC_NETMGR_NOTIFY_DEVICE_ACTIVATED:
		printf("[wifi activated %s]\r\n", notify->wifiModelName);
		action_input_user_event(ACTION_USER_EVENT_UPDATE_WIFILIST);
		if (g_request_scan_flag || g_wait_wifi_active_flag)
			action_input_user_event(ACTION_USER_EVENT_NETMGR_DEVICE_ACTIVATED);
		break;
	case HSVC_NETMGR_NOTIFY_DEVICE_INACTIVATED:
		printf("[wifi in-activated %s]\r\n", notify->wifiModelName);
		break;
	case HSVC_NETMGR_NOTIFY_WIFI_DISCONNECTED:
		printf("[wifi ap disconnected]\r\n");
		action_input_user_event(ACTION_USER_EVENT_UPDATE_WIFILIST);
		break;
	case HSVC_NETMGR_NOTIFY_WIFI_CONNECT_TIMEOUT:
		printf("[wifi ap connect ssid [%s] timeout]\r\n", notify->ssid);
		action_input_user_event(ACTION_USER_EVENT_WIFI_CONNECT_TIMEOUT);
		break;
	case HSVC_NETMGR_NOTIFY_WIFI_CONNECT_SUCCESS:
		printf("[wifi ap connect success, ip %s]\r\n", notify->ip);
		action_input_user_event(ACTION_USER_EVENT_UPDATE_WIFILIST);
		if (g_request_scan_flag)
			action_input_user_event(ACTION_USER_EVENT_NETMGR_WIFI_CONNECT_SUCCESS);
		break;
	case HSVC_NETMGR_NOTIFY_WIFI_CONNECTING:
		printf("[wifi ap connecting ssid [%s]\r\n", notify->ssid);
		action_input_user_event(ACTION_USER_EVENT_UPDATE_WIFILIST);
		break;
	case HSVC_NETMGR_NOTIFY_WIFI_SCANNING:
		action_input_user_event(ACTION_USER_EVENT_WIFI_SCANNING);
		break;
	case HSVC_NETMGR_NOTIFY_WIFI_CONNECT_GET_IP_FAIL:
		printf("[wifi ap connect ssid [%s] got ip failed]\r\n", notify->ssid);
		action_input_user_event(ACTION_USER_EVENT_WIFI_CONNECT_GET_IP_FAIL);
		break;
	case HSVC_NETMGR_NOTIFY_WIFI_CONNECT_PWD_ERROR:
		printf("[wifi ap connect ssid [%s] password error]\r\n", notify->ssid);
		action_input_user_event(ACTION_USER_EVENT_WIFI_CONNECT_PWD_ERROR);
		break;
	case HSVC_NETMGR_NOTIFY_WIFI_CONNECT_SSID_NOT_FOUND:
		printf("[wifi ap connect ssid [%s] ssid not found]\r\n", notify->ssid);
		action_input_user_event(ACTION_USER_EVENT_WIFI_CONNECT_SSID_NOT_FOUND);
		break;
	case HSVC_NETMGR_NOTIFY_WIFI_DEL_SAVE_AP:
		printf("[wifi del save ap]\r\n");
		action_input_user_event(ACTION_USER_EVENT_UPDATE_WIFILIST);
		break;
	default:
		break;
	}
}

static void subscribe_notify_topic(bool subscribe)
{
	Topic topic = TOPIC_HSVC_NETMGR_NOTIFY;
	Consumer c1 = { .identity = INVALID_IDENTITY, .Notify = netmgr_notify_callback };
	if (subscribe)
		SAMGR_SubscribeTopic(&topic, &c1);
	else
		SAMGR_UnsubscribeTopic(&topic, &c1);
}

static inline void exit_wifi_write_group(void)
{
	flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_NETWORK_WIFI_INFO, true);
	flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_NETWORK_MASK, true);
}

static inline void enter_wifi_write_group(void)
{
	flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_NETWORK_WIFI_INFO, false);
	flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_NETWORK_MASK, false);
}

static inline void exit_keyboard_group(void)
{
	flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_NETWORK_KB, true);
}

static inline void enter_keyboard_group(void)
{
	flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_NETWORK_KB, false);
}

static inline void exit_addnet_info_group(void)
{
	flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_NETWORK_ADDNET_INFO, true);
	flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_NETWORK_MASK, true);
}

static inline void enter_addnet_info_group(void)
{
	flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_NETWORK_ADDNET_INFO, false);
	flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_NETWORK_MASK, false);
}

static inline void exit_addnet_security_group(void)
{
	lv_dropdown_close(action_get_obj(WIDGET_ID_IDC_NETWORK_ADDNET_SECURITY_OPT));
}

static inline void enter_addnet_security_group(void)
{
	lv_dropdown_open(action_get_obj(WIDGET_ID_IDC_NETWORK_ADDNET_SECURITY_OPT));
}

static inline void exit_saved_wifi_opt_group(void)
{
	flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_NETWORK_SAVED_WIFI_OPT, true);
	flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_NETWORK_MASK, true);
}

static inline void enter_saved_wifi_opt_group(void)
{
	flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_NETWORK_SAVED_WIFI_OPT, false);
	flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_NETWORK_MASK, false);
}

static inline void exit_reenter_pwd_opt_group(void)
{
	flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_NETWORK_MASK, true);
	flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_NETWORK_REENTER_PWD_OPT, true);
}

static inline void enter_reenter_pwd_opt_group(void)
{
	flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_NETWORK_MASK, false);
	flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_NETWORK_REENTER_PWD_OPT, false);
	action_lv_group_focus(g_reenter_pwd_objs[0]);
}

static inline void exit_reenter_pwd_group(void)
{
	flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_NETWORK_REENTER_PWD, true);
}

static inline void enter_reenter_pwd_group(void)
{
	flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_NETWORK_REENTER_PWD, false);
}

static inline void exit_connected_wifi_opt_group(void)
{
	flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_NETWORK_MASK, true);
	flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_NETWORK_CONNECTED_INFO, true);
}

static inline void enter_connected_wifi_opt_group(void)
{
	flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_NETWORK_MASK, false);
	flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_NETWORK_CONNECTED_INFO, false);
}

static inline void exit_connecting_wifi_disconnect_group(void)
{
	flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_NETWORK_MASK, true);
	flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_NETWORK_CONNECTING_DISCONNECT_BOX, true);
}

static inline void enter_connecting_wifi_disconnect_group(void)
{
	flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_NETWORK_MASK, false);
	flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_NETWORK_CONNECTING_DISCONNECT_BOX, false);
}

static void init_display_items(void)
{
	g_group_mgr.Init();
	if (!g_network_opt_group)
		g_network_opt_group = action_lv_group_create(g_network_opt_objs, ACTION_ARRAY_SIZE(g_network_opt_objs));
	g_group_mgr.Add(g_network_opt_group);

	if (!g_wifi_group)
		g_wifi_group = action_lv_group_create(NULL, 0);
	g_group_mgr.Add(g_wifi_group);

	if (!g_wifi_write_info_group)
		g_wifi_write_info_group = action_lv_group_create(g_wifi_write_info_objs, ACTION_ARRAY_SIZE(g_wifi_write_info_objs));
	g_group_mgr.Add(g_wifi_write_info_group, enter_wifi_write_group, exit_wifi_write_group);

	if (!g_keyboard_group)
		g_keyboard_group = action_lv_group_create(g_keyboard_objs, ACTION_ARRAY_SIZE(g_keyboard_objs));
	g_group_mgr.Add(g_keyboard_group, enter_keyboard_group, exit_keyboard_group);

	if (!g_addnet_info_group)
		g_addnet_info_group = action_lv_group_create(g_addnet_info_objs, ACTION_ARRAY_SIZE(g_addnet_info_objs));
	g_group_mgr.Add(g_addnet_info_group, enter_addnet_info_group, exit_addnet_info_group);

	if (!g_addnet_security_group)
		g_addnet_security_group = action_lv_group_create(g_addnet_security_objs, ACTION_ARRAY_SIZE(g_addnet_security_objs));
	g_group_mgr.Add(g_addnet_security_group, enter_addnet_security_group, exit_addnet_security_group);

	if (!g_saved_wifi_opt_group)
		g_saved_wifi_opt_group = action_lv_group_create(g_saved_wifi_opt_objs, ACTION_ARRAY_SIZE(g_saved_wifi_opt_objs));
	g_group_mgr.Add(g_saved_wifi_opt_group, enter_saved_wifi_opt_group, exit_saved_wifi_opt_group);

	if (!g_reenter_pwd_opt_group)
		g_reenter_pwd_opt_group = action_lv_group_create(g_reenter_pwd_opt_objs, ACTION_ARRAY_SIZE(g_reenter_pwd_opt_objs));
	g_group_mgr.Add(g_reenter_pwd_opt_group, enter_reenter_pwd_opt_group, exit_reenter_pwd_opt_group);

	if (!g_reenter_pwd_group)
		g_reenter_pwd_group = action_lv_group_create(g_reenter_pwd_objs, ACTION_ARRAY_SIZE(g_reenter_pwd_objs));
	g_group_mgr.Add(g_reenter_pwd_group, enter_reenter_pwd_group, exit_reenter_pwd_group);

	if (!g_connected_wifi_opt_group)
		g_connected_wifi_opt_group = action_lv_group_create(g_connected_wifi_opt_objs, ACTION_ARRAY_SIZE(g_connected_wifi_opt_objs));
	g_group_mgr.Add(g_connected_wifi_opt_group, enter_connected_wifi_opt_group, exit_connected_wifi_opt_group);

	if (!g_connecting_wifi_disconnect_group)
		g_connecting_wifi_disconnect_group = action_lv_group_create(g_connecting_wifi_disconnect_objs, ACTION_ARRAY_SIZE(g_connecting_wifi_disconnect_objs));
	g_group_mgr.Add(g_connecting_wifi_disconnect_group, enter_connecting_wifi_disconnect_group, exit_connecting_wifi_disconnect_group);

	g_group = g_group_mgr.ChangeGroup(g_network_opt_group);
	action_lv_group_focus(g_network_opt_objs[0]);
	g_network_info = flow::getGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_NETWORK_INFO);
}

static void __action_on_screen_load_main(const ScreenArgs &args, void *flowState, lv_event_t * e)
{
	init_display_items();

	subscribe_notify_topic(true);

	if (!g_netmgr_api)
		g_netmgr_api = new HSVC::NetMgrApi();

	get_net_info();

	if (isWifiAvailable()) {
		request_get_aplist();
		if (!g_network_info.wifi_connecting()) {
			request_scan_wifi();
		} else {
			g_request_scan_flag = true;
		}
		flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_WIFI_LIST, false);
	} else if (g_network_info.wifi_on()) { // wait wifi active
		g_wait_wifi_active_flag = true;
		flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_WIFI_LIST, true);
	}
}

void action_network_on_screen_load(void *flowState, lv_event_t * e)
{
	action_exec_screen_load(__action_on_screen_load_main, flowState, e);
}

static void __action_network_opt_on_key(void *flowState, lv_event_t * e)
{
	uint32_t key = action_key_event_get_key(e);
	if (key == HVK_UP) {
		action_lv_group_focus_prev(g_network_opt_group);
	} else if (key == HVK_DOWN) {
		action_lv_group_focus_next(g_network_opt_group);
	} else if (key == HVK_RIGHT) {
		if (lv_obj_has_state(action_get_obj(WIDGET_ID_IDC_NETWORK_SWITCH), LV_STATE_CHECKED)) {
			if (g_ap_info_list.size() > 2)
				g_group = g_group_mgr.ChangeGroup(g_wifi_group);
		}
	} else if (key == HVK_ESCAPE) {
		return action_push_screen(SCREEN_ID_IDD_MAIN, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	}
}

static void __action_wifi_on_key(void *flowState, lv_event_t * e)
{
	uint32_t key = action_key_event_get_key(e);
	if (key == HVK_UP) {
		int cnt = g_wifi_group->obj_ll.n_size;
		do {
			action_lv_group_focus_prev(g_group);
		} while (!lv_obj_has_flag(lv_group_get_focused(g_group), LV_OBJ_FLAG_CLICKABLE) && cnt--);
	} else if (key == HVK_DOWN) {
		int cnt = g_wifi_group->obj_ll.n_size;
		do {
			action_lv_group_focus_next(g_group);
		} while (!lv_obj_has_flag(lv_group_get_focused(g_group), LV_OBJ_FLAG_CLICKABLE) && cnt--);
	} else if (key == HVK_LEFT) {
		g_group = g_group_mgr.ChangeGroup(g_network_opt_group);
	} else if (key == HVK_ESCAPE) {
		return action_push_screen(SCREEN_ID_IDD_MAIN, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	}
}

static void __action_wifi_write_info_on_key(void *flowState, lv_event_t * e)
{
	uint32_t key = action_key_event_get_key(e);
	if (key == HVK_ESCAPE) {
		g_group = g_group_mgr.ChangeGroup(g_wifi_group);
	} else if (lv_group_get_focused(g_group) == action_get_obj(WIDGET_ID_IDC_NETWORK_WIFI_CANCEL)) {
		if (key == HVK_LEFT || key == HVK_RIGHT)
			action_lv_group_focus_next(g_group);
		else if (key == HVK_UP)
			action_lv_group_focus_prev(g_group);
	} else if (lv_group_get_focused(g_group) == action_get_obj(WIDGET_ID_IDC_NETWORK_WIFI_CONNECT)) {
		if (key == HVK_LEFT || key == HVK_RIGHT)
			action_lv_group_focus_prev(g_group);
		else if (key == HVK_UP)
			action_lv_group_focus(WIDGET_ID_IDC_NETWORK_WIFI_SHOW_PASSWD);
		else if (key == HVK_DOWN)
			action_lv_group_focus(WIDGET_ID_IDC_NETWORK_WIFI_PASSWD);
	} else if (lv_group_get_focused(g_group) == action_get_obj(WIDGET_ID_IDC_NETWORK_WIFI_SHOW_PASSWD)) {
		if (key == HVK_UP)
			action_lv_group_focus_prev(g_group);
		else if (key == HVK_DOWN)
			action_lv_group_focus(WIDGET_ID_IDC_NETWORK_WIFI_CONNECT);
	} else if (lv_group_get_focused(g_group) == action_get_obj(WIDGET_ID_IDC_NETWORK_WIFI_PASSWD)) {
		if (key == HVK_UP)
			action_lv_group_focus_prev(g_group);
		else if (key == HVK_DOWN)
			action_lv_group_focus_next(g_group);
	}
}

static void __action_connected_wifi_opt_on_key(void *flowState, lv_event_t * e)
{
	uint32_t key = action_key_event_get_key(e);
	if (key == HVK_LEFT || key == HVK_UP) {
		action_lv_group_focus_prev(g_group);
	} else if (key == HVK_RIGHT || key == HVK_DOWN) {
		action_lv_group_focus_next(g_group);
	} else if (key == HVK_ESCAPE) {
		g_group = g_group_mgr.ChangeGroup(g_wifi_group);
	}
}

static void __action_saved_wifi_opt_on_key(void *flowState, lv_event_t * e)
{
	uint32_t key = action_key_event_get_key(e);
	if (key == HVK_LEFT || key == HVK_UP) {
		action_lv_group_focus_prev(g_group);
	} else if (key == HVK_RIGHT || key == HVK_DOWN) {
		action_lv_group_focus_next(g_group);
	} else if (key == HVK_ESCAPE) {
		g_group = g_group_mgr.ChangeGroup(g_wifi_group);
	}
}

static void __action_reenter_pwd_opt_on_key(void *flowState, lv_event_t * e)
{
	uint32_t key = action_key_event_get_key(e);
	if (key == HVK_LEFT || key == HVK_UP) {
		action_lv_group_focus_prev(g_group);
	} else if (key == HVK_RIGHT || key == HVK_DOWN) {
		action_lv_group_focus_next(g_group);
	} else if (key == HVK_ESCAPE) {
		g_group = g_group_mgr.ChangeGroup(g_wifi_group);
	}
}

static void __action_reenter_pwd_on_key(void *flowState, lv_event_t * e)
{
	uint32_t key = action_key_event_get_key(e);
	if (key == HVK_ESCAPE) {
		g_group = g_group_mgr.ChangeGroup(g_wifi_group);
	} else if (lv_group_get_focused(g_group) == action_get_obj(WIDGET_ID_IDC_NETWORK_REENTER_PWD_CANCEL)) {
		if (key == HVK_LEFT || key == HVK_RIGHT)
			action_lv_group_focus_next(g_group);
		else if (key == HVK_UP)
			action_lv_group_focus_prev(g_group);
	} else if (lv_group_get_focused(g_group) == action_get_obj(WIDGET_ID_IDC_NETWORK_REENTER_PWD_CONNECT)) {
		if (key == HVK_LEFT || key == HVK_RIGHT)
			action_lv_group_focus_prev(g_group);
		else if (key == HVK_UP)
			action_lv_group_focus(WIDGET_ID_IDC_NETWORK_REENTER_PWD_SHOW_PASSWD);
		else if (key == HVK_DOWN)
			action_lv_group_focus(WIDGET_ID_IDC_NETWORK_REENTER_PWD_PASSWD);
	} else if (lv_group_get_focused(g_group) == action_get_obj(WIDGET_ID_IDC_NETWORK_REENTER_PWD_SHOW_PASSWD)) {
		if (key == HVK_UP)
			action_lv_group_focus_prev(g_group);
		else if (key == HVK_DOWN)
			action_lv_group_focus(WIDGET_ID_IDC_NETWORK_REENTER_PWD_CONNECT);
	} else if (lv_group_get_focused(g_group) == action_get_obj(WIDGET_ID_IDC_NETWORK_REENTER_PWD_PASSWD)) {
		if (key == HVK_UP)
			action_lv_group_focus_prev(g_group);
		else if (key == HVK_DOWN)
			action_lv_group_focus_next(g_group);
	}
}

static void __action_connecting_wifi_disconnect_on_key(void *flowState, lv_event_t * e)
{
	uint32_t key = action_key_event_get_key(e);
	if (key == HVK_ESCAPE) {
		g_group = g_group_mgr.ChangeGroup(g_wifi_group);
	}
}

static void __action_addnet_security_on_key(void *flowState, lv_event_t * e)
{
	uint32_t key = action_key_event_get_key(e);
	if (key == HVK_ESCAPE) {
		g_group = g_group_mgr.ChangeGroup(g_addnet_info_group);
	}
}

static void __action_addnet_info_on_key(void *flowState, lv_event_t * e)
{
	uint32_t key = action_key_event_get_key(e);
	if (key == HVK_ESCAPE) {
		g_group = g_group_mgr.ChangeGroup(g_network_opt_group);
	} else if (lv_group_get_focused(g_group) == action_get_obj(WIDGET_ID_IDC_NETWORK_ADDNET_NAME)) {
		if (key == HVK_UP) {
			action_lv_group_focus_prev(g_group);
		} else if (key == HVK_DOWN) {
			if (lv_dropdown_get_selected(action_get_obj(WIDGET_ID_IDC_NETWORK_ADDNET_SECURITY_OPT)) == 0)
				action_lv_group_focus(WIDGET_ID_IDC_NETWORK_ADDNET_SECURITY);
			else
				action_lv_group_focus_next(g_group);
		}
	} else if (lv_group_get_focused(g_group) == action_get_obj(WIDGET_ID_IDC_NETWORK_ADDNET_PASSWD)) {
		if (key == HVK_UP)
			action_lv_group_focus_prev(g_group);
		else if (key == HVK_DOWN)
			action_lv_group_focus_next(g_group);
	} else if (lv_group_get_focused(g_group) == action_get_obj(WIDGET_ID_IDC_NETWORK_ADDNET_SECURITY)) {
		if (key == HVK_UP) {
			if (lv_dropdown_get_selected(action_get_obj(WIDGET_ID_IDC_NETWORK_ADDNET_SECURITY_OPT)) == 0)
				action_lv_group_focus(WIDGET_ID_IDC_NETWORK_ADDNET_NAME);
			else
				action_lv_group_focus_prev(g_group);
		} else if (key == HVK_DOWN) {
			action_lv_group_focus(WIDGET_ID_IDC_NETWORK_ADDNET_CONNECT);
		}
	} else if (lv_group_get_focused(g_group) == action_get_obj(WIDGET_ID_IDC_NETWORK_ADDNET_CANCEL)) {
		if (key == HVK_LEFT || key == HVK_RIGHT)
			action_lv_group_focus_next(g_group);
		else if (key == HVK_UP)
			action_lv_group_focus_prev(g_group);
	} else if (lv_group_get_focused(g_group) == action_get_obj(WIDGET_ID_IDC_NETWORK_ADDNET_CONNECT)) {
		if (key == HVK_LEFT || key == HVK_RIGHT)
			action_lv_group_focus_prev(g_group);
		else if (key == HVK_UP)
			action_lv_group_focus(WIDGET_ID_IDC_NETWORK_ADDNET_SECURITY);
		else if (key == HVK_DOWN)
			action_lv_group_focus(WIDGET_ID_IDC_NETWORK_ADDNET_NAME);
	}
}

static void __action_keyboard_on_key(void *flowState, lv_event_t * e)
{
	uint32_t key = action_key_event_get_key(e);
	if (key == HVK_ESCAPE) {
		flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_NETWORK_KB, true);
		if (g_group_from_kb_return == g_wifi_write_info_group) {
			g_group = g_group_mgr.ChangeGroup(g_wifi_write_info_group);
		} else if (g_group_from_kb_return == g_addnet_info_group) {
			g_group = g_group_mgr.ChangeGroup(g_addnet_info_group);
		} else if (g_group_from_kb_return == g_reenter_pwd_group) {
			g_group = g_group_mgr.ChangeGroup(g_reenter_pwd_group);
		}
	} else if (key == HVK_UP) {
		lv_btnmatrix_t *btnm = &((lv_keyboard_t *)action_get_obj(WIDGET_ID_IDC_NETWORK_KB))->btnm;
		if(btnm->button_areas[kb_sel_id].y1 == btnm->button_areas[0].y1) {
			if (g_group_from_kb_return == g_wifi_write_info_group) {
				g_group = g_group_mgr.ChangeGroup(g_wifi_write_info_group);
				action_lv_group_focus(g_wifi_write_info_objs[3]);
			} else if (g_group_from_kb_return == g_addnet_info_group) {
				g_group = g_group_mgr.ChangeGroup(g_addnet_info_group);
			} else if (g_group_from_kb_return == g_reenter_pwd_group) {
				g_group = g_group_mgr.ChangeGroup(g_reenter_pwd_group);
				action_lv_group_focus(g_reenter_pwd_objs[3]);
			}
		}
	}
	kb_sel_id = ((lv_keyboard_t *)action_get_obj(WIDGET_ID_IDC_NETWORK_KB))->btnm.btn_id_sel;
}

void action_network_on_key(void *flowState, lv_event_t * e)
{
	uint32_t key = action_key_event_get_key(e);
	if (key == ACTION_USER_EVENT_UPDATE_WIFILIST) {
		request_get_aplist();
	} else if (key == ACTION_USER_EVENT_NETMGR_WIFI_CONNECT_SUCCESS) {
		if (g_request_scan_flag) {
			request_scan_wifi();
			g_request_scan_flag = false;
			g_wait_wifi_active_flag = false;
		}
	} else if (key == ACTION_USER_EVENT_NETMGR_DEVICE_ACTIVATED) {
		if (g_request_scan_flag) {
			request_scan_wifi();
			g_request_scan_flag = false;
		}
		if (g_network_info.wifi_connecting() && g_wait_wifi_active_flag) {
			g_request_scan_flag = true;
			g_wait_wifi_active_flag = false;
			flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_WIFI_LIST, false);
		} else if (g_wait_wifi_active_flag) {
			request_scan_wifi();
			g_request_scan_flag = false;
			g_wait_wifi_active_flag = false;
			flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_WIFI_LIST, false);
		}
	} else if (key == ACTION_USER_EVENT_WIFI_SCANNING) {
		g_request_scan_flag = false;
		g_wait_wifi_active_flag = false;
		request_get_aplist();
	} else if (key == ACTION_USER_EVENT_EXIT) {
		action_push_screen(SCREEN_ID_IDD_MAIN, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (key == ACTION_USER_EVENT_WIFI_CONNECT_TIMEOUT) {
		const char *msg = get_var_ids(get_var_idv_language_id(), TEXTS_IDS_CONNECT_TIMEOUT);
		set_var_idv_top_text_msg(msg);
		action_msg_popup(WIDGET_ID_IDC_TOP_MSG, true, 3000);
		request_get_aplist();
	} else if (key == ACTION_USER_EVENT_WIFI_CONNECT_PWD_ERROR) {
		const char *msg = get_var_ids(get_var_idv_language_id(), TEXTS_IDS_PASSWORD_ERROR);
		set_var_idv_top_text_msg(msg);
		action_msg_popup(WIDGET_ID_IDC_TOP_MSG, true, 3000);
		request_get_aplist();
	} else if (key == ACTION_USER_EVENT_WIFI_CONNECT_GET_IP_FAIL) {
		const char *msg = get_var_ids(get_var_idv_language_id(), TEXTS_IDS_IP_GET_FAIL);
		set_var_idv_top_text_msg(msg);
		action_msg_popup(WIDGET_ID_IDC_TOP_MSG, true, 3000);
		request_get_aplist();
	} else if (key == ACTION_USER_EVENT_WIFI_CONNECT_SSID_NOT_FOUND) {
		const char *msg = get_var_ids(get_var_idv_language_id(), TEXTS_IDS_WIFI_NOT_EXIST);
		set_var_idv_top_text_msg(msg);
		action_msg_popup(WIDGET_ID_IDC_TOP_MSG, true, 3000);
		request_get_aplist();
	} else if (key == ACTION_USER_EVENT_NETMGR_DEVICE_REMOVED) {
		__action_on_device_remove();
		flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_WIFI_LIST, true);
	} else if (key == ACTION_USER_EVENT_NETMGR_DEVICE_DETECTED) {
		lv_obj_clean(action_get_obj(WIDGET_ID_IDC_WIFI_LIST));
		flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_WIFI_LIST, false);
	} else if (key == HVK_EPG) {
		return action_push_screen(SCREEN_ID_IDD_SETTING_VIDEO, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (key == HVK_GREEN) {
		return action_push_screen(SCREEN_ID_IDD_SETTING_KEYSTONE, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (key == HVK_MENU) {
		return action_push_screen(SCREEN_ID_IDD_SOURCE, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (g_group == g_network_opt_group) {
		__action_network_opt_on_key(flowState, e);
	} else if (g_group == g_wifi_group) {
		__action_wifi_on_key(flowState, e);
	} else if (g_group == g_wifi_write_info_group) {
		__action_wifi_write_info_on_key(flowState, e);
	} else if (g_group == g_keyboard_group) {
		__action_keyboard_on_key(flowState, e);
	} else if (g_group == g_addnet_info_group) {
		__action_addnet_info_on_key(flowState, e);
	} else if (g_group == g_addnet_security_group) {
		__action_addnet_security_on_key(flowState, e);
	} else if (g_group == g_connected_wifi_opt_group) {
		__action_connected_wifi_opt_on_key(flowState, e);
	} else if (g_group == g_saved_wifi_opt_group) {
		__action_saved_wifi_opt_on_key(flowState, e);
	} else if (g_group == g_reenter_pwd_opt_group) {
		__action_reenter_pwd_opt_on_key(flowState, e);
	} else if (g_group == g_reenter_pwd_group) {
		__action_reenter_pwd_on_key(flowState, e);
	} else if (g_group == g_connecting_wifi_disconnect_group) {
		__action_connecting_wifi_disconnect_on_key(flowState, e);
	}
}

static void __action_network_opt_on_click(void *flowState, lv_event_t * e)
{
	int id = FLOW_USER_DATA_ID(e->user_data);
	g_group = g_group_mgr.ChangeGroup(g_network_opt_group);
	action_lv_group_focus(id);
	if (id == WIDGET_ID_IDC_NETWORK_ONOFF) {
		printf("[network on/off]\r\n");
		if (!g_network_info.wifi_not_exist()) {
			if (g_network_info.wifi_on()) {
				g_network_info.wifi_on(false);
				g_network_info.wifi_scanning(false);
				flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_WIFI_LIST, true);
				request_inactive_device();
				g_request_scan_flag = false;
				g_wait_wifi_active_flag = false;
			} else {
				g_network_info.wifi_on(true);
				flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_WIFI_LIST, false);
				request_active_device();
			}
		}
	} else if (id == WIDGET_ID_IDC_NETWORK_SEARCH) {
		printf("[network search]\r\n");
		if (isWifiAvailable())
			request_scan_wifi();
	} else if (id == WIDGET_ID_IDC_NETWORK_ADDNET) {
		if (isWifiAvailable()) {
			lv_textarea_set_text(action_get_obj(WIDGET_ID_IDC_NETWORK_ADDNET_NAME), "");
			lv_textarea_set_text(action_get_obj(WIDGET_ID_IDC_NETWORK_ADDNET_PASSWD), "");
			lv_dropdown_set_selected(action_get_obj(WIDGET_ID_IDC_NETWORK_ADDNET_SECURITY_OPT), 2);
			g_group = g_group_mgr.ChangeGroup(g_addnet_info_group);
			action_lv_group_focus(WIDGET_ID_IDC_NETWORK_ADDNET_NAME);
			abort_wifi_scan();
		}
		printf("[network addnet]\r\n");
	} else if (id == WIDGET_ID_IDC_NETWORK_HOME) {
		return action_push_screen(SCREEN_ID_IDD_MAIN, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	}
}

void action_network_wifilist_on_click(void *flowState, lv_event_t * e)
{
	int selected_wifi_id = 0;
	unsigned int index = (unsigned int)e->user_data;
	g_group = g_group_mgr.ChangeGroup(g_wifi_group);
	action_lv_group_focus_obj((lv_obj_t *)lv_event_get_target(e));
	HsvcNetMgrWifiApInfo &item = g_ap_info_list[index];
	if (item.isConnected) {
		get_net_info();
		g_group = g_group_mgr.ChangeGroup(g_connected_wifi_opt_group);
	} else if (item.isConnecting) {
		g_group = g_group_mgr.ChangeGroup(g_connecting_wifi_disconnect_group);
	} else if (item.isSaved) {
		snprintf(g_selected_saved_wifi_ssid, sizeof(g_selected_saved_wifi_ssid), "%s", item.ssid);
		g_selected_saved_wifi_encryption = item.encryptMode;
		g_group = g_group_mgr.ChangeGroup(g_saved_wifi_opt_group);
	} else if (item.quality > 0) {
		if (item.encryptMode == HSVC_PROPERTY_WIFI_ENCRYPT_MODE_NONE) {
			request_connect_wifi(item.ssid);
		} else {
			lv_textarea_set_text(action_get_obj(WIDGET_ID_IDC_NETWORK_WIFI_PASSWD), "");
			g_group = g_group_mgr.ChangeGroup(g_wifi_write_info_group);
		}
	}
	idv_struct_wifilist_itemValue selected_item = flow::getGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_WIFI_ITEM_SELECTED);
	assign_wifilist_item(selected_item, item.ssid, strength_convert(item.quality),
		0, wifi_encryptmode_map(item.encryptMode));
}

static void __action_wifi_write_info_on_click(void *flowState, lv_event_t * e)
{
	int id = FLOW_USER_DATA_ID(e->user_data);
	action_lv_group_focus(id);
	if (id == WIDGET_ID_IDC_NETWORK_WIFI_PASSWD) {
		lv_keyboard_set_textarea(action_get_obj(WIDGET_ID_IDC_NETWORK_KB), action_get_obj(WIDGET_ID_IDC_NETWORK_WIFI_PASSWD));
		g_group_from_kb_return = g_wifi_write_info_group;
		g_group = g_group_mgr.ChangeGroup(g_keyboard_group, g_group_from_kb_return);
	} else if (id == WIDGET_ID_IDC_NETWORK_WIFI_SHOW_PASSWD) {
		/* show/hidden password */
		if (lv_obj_has_state(action_get_obj(WIDGET_ID_IDC_NETWORK_WIFI_SHOW_PASSWD), LV_STATE_CHECKED)) {
			lv_obj_clear_state(action_get_obj(WIDGET_ID_IDC_NETWORK_WIFI_SHOW_PASSWD), LV_STATE_CHECKED);
			lv_textarea_set_password_mode(action_get_obj(WIDGET_ID_IDC_NETWORK_WIFI_PASSWD), true);
		} else {
			lv_obj_add_state(action_get_obj(WIDGET_ID_IDC_NETWORK_WIFI_SHOW_PASSWD), LV_STATE_CHECKED);
			lv_textarea_set_password_mode(action_get_obj(WIDGET_ID_IDC_NETWORK_WIFI_PASSWD), false);
		}
	} else if (id == WIDGET_ID_IDC_NETWORK_WIFI_CANCEL) {
		g_group = g_group_mgr.ChangeGroup(g_wifi_group);
	} else if (id == WIDGET_ID_IDC_NETWORK_WIFI_CONNECT) {
		if (strcmp(__get_selected_wifi_pwd(), "") == 0) {
			action_msg_popup(WIDGET_ID_IDC_NETWORK_PASSWORD_TIPS, true, 2000);
			return;
		}
		int pwd_len = strlen(__get_selected_wifi_pwd());
		if (pwd_len < 8 || pwd_len > 32) {
			action_msg_popup(WIDGET_ID_IDC_NETWORK_PASSWORD_LENGTH_TIPS, true, 2000);
			return;
		}
		idv_struct_wifilist_itemValue selected_item = flow::getGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_WIFI_ITEM_SELECTED);
		request_connect_wifi(selected_item.name(), __get_selected_wifi_pwd());
		g_group = g_group_mgr.ChangeGroup(g_wifi_group);
	}
}

static void __action_reenter_pwd_on_click(void *flowState, lv_event_t * e)
{
	int id = FLOW_USER_DATA_ID(e->user_data);
	action_lv_group_focus(id);
	if (id == WIDGET_ID_IDC_NETWORK_REENTER_PWD_PASSWD) {
		lv_keyboard_set_textarea(action_get_obj(WIDGET_ID_IDC_NETWORK_KB), action_get_obj(WIDGET_ID_IDC_NETWORK_REENTER_PWD_PASSWD));
		g_group_from_kb_return = g_reenter_pwd_group;
		g_group = g_group_mgr.ChangeGroup(g_keyboard_group, g_group_from_kb_return);
	} else if (id == WIDGET_ID_IDC_NETWORK_REENTER_PWD_SHOW_PASSWD) {
		/* show/hidden password */
		if (lv_obj_has_state(action_get_obj(WIDGET_ID_IDC_NETWORK_REENTER_PWD_SHOW_PASSWD), LV_STATE_CHECKED)) {
			lv_obj_clear_state(action_get_obj(WIDGET_ID_IDC_NETWORK_REENTER_PWD_SHOW_PASSWD), LV_STATE_CHECKED);
			lv_textarea_set_password_mode(action_get_obj(WIDGET_ID_IDC_NETWORK_REENTER_PWD_PASSWD), true);
		} else {
			lv_obj_add_state(action_get_obj(WIDGET_ID_IDC_NETWORK_REENTER_PWD_SHOW_PASSWD), LV_STATE_CHECKED);
			lv_textarea_set_password_mode(action_get_obj(WIDGET_ID_IDC_NETWORK_REENTER_PWD_PASSWD), false);
		}
	} else if (id == WIDGET_ID_IDC_NETWORK_REENTER_PWD_CANCEL) {
		g_group = g_group_mgr.ChangeGroup(g_wifi_group);
	} else if (id == WIDGET_ID_IDC_NETWORK_REENTER_PWD_CONNECT) {
		if (strcmp(lv_textarea_get_text(action_get_obj(WIDGET_ID_IDC_NETWORK_REENTER_PWD_PASSWD)), "") == 0) {
			action_msg_popup(WIDGET_ID_IDC_NETWORK_PASSWORD_TIPS, true, 2000);
			return;
		}
		int pwd_len = strlen(lv_textarea_get_text(action_get_obj(WIDGET_ID_IDC_NETWORK_REENTER_PWD_PASSWD)));
		if (pwd_len < 8 || pwd_len > 32) {
			action_msg_popup(WIDGET_ID_IDC_NETWORK_PASSWORD_LENGTH_TIPS, true, 2000);
			return;
		}
		request_connect_wifi(g_selected_saved_wifi_ssid, lv_textarea_get_text(action_get_obj(WIDGET_ID_IDC_NETWORK_REENTER_PWD_PASSWD)), true);
		g_group = g_group_mgr.ChangeGroup(g_wifi_group);
	}
}

static void __action_connected_wifi_opt_on_click(void *flowState, lv_event_t * e)
{
	int id = FLOW_USER_DATA_ID(e->user_data);
	HsvcNetMgrWifiApInfo &item = g_ap_info_list[0];
	if (id == WIDGET_ID_IDC_NETWORK_CONNECTED_WIFI_DISCONNECT) {
		request_disconnect_wifi();
	} else if (id == WIDGET_ID_IDC_NETWORK_CONNECTED_WIFI_DELETE) {
		request_disconnect_wifi();
		request_del_wifi(item.ssid);
	}
	g_group = g_group_mgr.ChangeGroup(g_wifi_group);
}

static void __action_connecting_wifi_disconnect_on_click(void *flowState, lv_event_t * e)
{
	int id = FLOW_USER_DATA_ID(e->user_data);
	if (id == WIDGET_ID_IDC_NETWORK_CONNECTING_DISCONNECT) {
		request_abort_connecting_wifi();
	}
	g_group = g_group_mgr.ChangeGroup(g_wifi_group);
}

static void __action_saved_wifi_opt_on_click(void *flowState, lv_event_t * e)
{
	int id = FLOW_USER_DATA_ID(e->user_data);
	if (id == WIDGET_ID_IDC_NETWORK_SAVED_WIFI_CONNECT) {
		if (g_selected_saved_wifi_encryption == HSVC_PROPERTY_WIFI_ENCRYPT_MODE_NONE) {
			request_connect_wifi(g_selected_saved_wifi_ssid);
		} else {
			g_group = g_group_mgr.ChangeGroup(g_reenter_pwd_opt_group);
			action_lv_group_focus(g_reenter_pwd_opt_objs[0]);
			return;
 		}
	} else if (id == WIDGET_ID_IDC_NETWORK_SAVED_WIFI_DELETE) {
		request_del_wifi(g_selected_saved_wifi_ssid);
	}
	g_group = g_group_mgr.ChangeGroup(g_wifi_group);
}

static void __action_reenter_pwd_opt_on_click(void *flowState, lv_event_t * e)
{
	int id = FLOW_USER_DATA_ID(e->user_data);
	if (id == WIDGET_ID_IDC_NETWORK_REENTER_PWD_YES) {
		g_group = g_group_mgr.ChangeGroup(g_reenter_pwd_group);
		lv_textarea_set_text(action_get_obj(WIDGET_ID_IDC_NETWORK_REENTER_PWD_PASSWD), "");
		g_group_from_kb_return = g_reenter_pwd_group;
		g_group = g_group_mgr.ChangeGroup(g_keyboard_group, g_group_from_kb_return);
		lv_keyboard_set_textarea(action_get_obj(WIDGET_ID_IDC_NETWORK_KB), action_get_obj(WIDGET_ID_IDC_NETWORK_REENTER_PWD_PASSWD));
		return;
	} else if (id == WIDGET_ID_IDC_NETWORK_REENTER_PWD_NO) {
		request_connect_wifi(g_selected_saved_wifi_ssid);
	}
	g_group = g_group_mgr.ChangeGroup(g_wifi_group);
}

static void __action_addnet_info_on_click(void *flowState, lv_event_t * e)
{
	int id = FLOW_USER_DATA_ID(e->user_data);
	action_lv_group_focus(id);
	if (id == WIDGET_ID_IDC_NETWORK_ADDNET_NAME) {
		lv_keyboard_set_textarea(action_get_obj(WIDGET_ID_IDC_NETWORK_KB), action_get_obj(WIDGET_ID_IDC_NETWORK_ADDNET_NAME));
		g_group_from_kb_return = g_addnet_info_group;
		g_group = g_group_mgr.ChangeGroup(g_keyboard_group, g_group_from_kb_return);
	} else if (id == WIDGET_ID_IDC_NETWORK_ADDNET_PASSWD) {
		lv_keyboard_set_textarea(action_get_obj(WIDGET_ID_IDC_NETWORK_KB), action_get_obj(WIDGET_ID_IDC_NETWORK_ADDNET_PASSWD));
		g_group_from_kb_return = g_addnet_info_group;
		g_group = g_group_mgr.ChangeGroup(g_keyboard_group, g_group_from_kb_return);
	} else if (id == WIDGET_ID_IDC_NETWORK_ADDNET_SECURITY) {
		g_group = g_group_mgr.ChangeGroup(g_addnet_security_group, g_addnet_info_group);
		lv_dropdown_open(action_get_obj(WIDGET_ID_IDC_NETWORK_ADDNET_SECURITY_OPT));
	} else if (id == WIDGET_ID_IDC_NETWORK_ADDNET_SECURITY_OPT || id == WIDGET_ID_IDC_NETWORK_ADDNET_SECURITY_LIST) {
		g_group = g_group_mgr.ChangeGroup(g_addnet_info_group);
		lv_event_stop_processing(e);
	} else if (id == WIDGET_ID_IDC_NETWORK_ADDNET_CANCEL) {
		g_group = g_group_mgr.ChangeGroup(g_network_opt_group);
	} else if (id == WIDGET_ID_IDC_NETWORK_ADDNET_CONNECT) {
		if (request_connect_hidden_wifi(
			lv_textarea_get_text(action_get_obj(WIDGET_ID_IDC_NETWORK_ADDNET_NAME)),
			lv_textarea_get_text(action_get_obj(WIDGET_ID_IDC_NETWORK_ADDNET_PASSWD)),
			lv_dropdown_get_selected(action_get_obj(WIDGET_ID_IDC_NETWORK_ADDNET_SECURITY_OPT))) == 0)
			g_group = g_group_mgr.ChangeGroup(g_network_opt_group);
	}
}

void action_network_on_keyboard_click_ok(void *flowState, lv_event_t * e)
{
	if (g_group_from_kb_return == g_wifi_write_info_group) {
		g_group = g_group_mgr.ChangeGroup(g_wifi_write_info_group);
		action_lv_group_focus(g_wifi_write_info_objs[3]);
	} else if (g_group_from_kb_return == g_addnet_info_group) {
		g_group = g_group_mgr.ChangeGroup(g_addnet_info_group);
	} else if (g_group_from_kb_return == g_reenter_pwd_group) {
		g_group = g_group_mgr.ChangeGroup(g_reenter_pwd_group);
		action_lv_group_focus(g_reenter_pwd_objs[3]);
	}
}

void action_network_on_click(void *flowState, lv_event_t * e)
{
	int id = FLOW_USER_DATA_ID(e->user_data);
	int group = FLOW_USER_DATA_EXTRA(e->user_data);
	if (group == 1)
		__action_network_opt_on_click(flowState, e);
	else if (group == 2)
		__action_addnet_info_on_click(flowState, e);
	else if (group == 3)
		__action_wifi_write_info_on_click(flowState, e);
	else if (group == 4)
		__action_connected_wifi_opt_on_click(flowState, e);
	else if (group == 5)
		__action_saved_wifi_opt_on_click(flowState, e);
	else if (group == 6)
		__action_reenter_pwd_opt_on_click(flowState, e);
	else if (group == 7)
		__action_reenter_pwd_on_click(flowState, e);
	else if (group == 8)
		__action_connecting_wifi_disconnect_on_click(flowState, e);
}

void action_network_on_wifilist_item_focus(void *flowState, lv_event_t * e)
{
	lv_obj_t *obj = (lv_obj_t *)lv_event_get_target(e);
	if (obj) {
		lv_obj_scroll_to_view_recursive(obj, LV_ANIM_OFF);
	}
}

static void deinit_display_item()
{
	if (lv_obj_has_state(action_get_obj(WIDGET_ID_IDC_NETWORK_SWITCH), LV_STATE_CHECKED)) {
		lv_obj_clear_state(action_get_obj(WIDGET_ID_IDC_NETWORK_SWITCH), LV_STATE_CHECKED);
		flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_WIFI_LIST, true);
	}
}

void action_network_on_screen_unload(void *flowState, lv_event_t * e)
{
	g_group = g_group_mgr.ChangeGroup(g_network_opt_group);
	abort_wifi_scan();
	request_abort_connecting_wifi();
	subscribe_notify_topic(false);
	if (g_password_tips_timer)
		g_password_tips_timer = NULL;
	if (g_connect_signal_timer) {
		lv_timer_del(g_connect_signal_timer);
		g_connect_signal_timer = NULL;
	}
}
#else
void action_network_on_click(void *flowState, lv_event_t * e) { }
void action_network_on_key(void *flowState, lv_event_t * e) { }
void action_network_on_keyboard_click_ok(void *flowState, lv_event_t * e) { }
void action_network_on_screen_load(void *flowState, lv_event_t * e) { }
void action_network_on_screen_unload(void *flowState, lv_event_t * e) { }
void action_network_on_wifilist_item_focus(void *flowState, lv_event_t * e) { }
void action_network_wifilist_on_click(void *flowState, lv_event_t * e) { }
#endif
