#include "screens.h"
#include "actions.h"
#ifdef CONFIG_ENABLE_SCREEN_ID_IDD_SETTING_SYSTEM

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <pthread.h>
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

#define ACTION_USER_EVENT_LOAD_SETTING_DATA             ACTION_USER_EVENT(SCREEN_ID_IDD_SETTING_SYSTEM, 0)
#define ACTION_USER_EVENT_UPDATE_USB_UPGRADE            ACTION_USER_EVENT(SCREEN_ID_IDD_SETTING_SYSTEM, 1)
#define ACTION_USER_EVENT_NETWORK_DISCONNETCED          ACTION_USER_EVENT(SCREEN_ID_IDD_SETTING_SYSTEM, 2)
#define ACTION_USER_EVENT_NETWORK_CONNETCED             ACTION_USER_EVENT(SCREEN_ID_IDD_SETTING_SYSTEM, 3)
#define ACTION_USER_EVENT_SET_FLIP                      ACTION_USER_EVENT(SCREEN_ID_IDD_SETTING_SYSTEM, 4)

typedef struct {
	int language;
	int flip_mode;
	int time_auto_sleep;
	int time_menu_show;
	char product_id[16];
	unsigned long version;
} system_set_items;

static HSVC::FotaApi *g_fota_api = nullptr;
static HSVC::SystemPropertyApi *g_system_prop = nullptr;
static int32_t g_bg_opacity = 255;
static system_set_items g_system_set;
static lv_group_t *g_group;
static HsvcDisplayMgrFlipParam g_flip_param;
static 	HsvcMultiDisSrc g_ui_dis_src;

static int32_t g_setting_system_objs[] = {
	WIDGET_ID_IDC_SETTING_SYSTEM_TAB_SYSTEM,
	WIDGET_ID_IDC_SETTING_SYSTEM_LANGUAGE,
	WIDGET_ID_IDC_SETTING_SYSTEM_PROJECTION_MODE,
	WIDGET_ID_IDC_SETTING_SYSTEM_RESET,
	WIDGET_ID_IDC_SETTING_SYSTEM_USB_UPGRADE,
	WIDGET_ID_IDC_SETTING_SYSTEM_NETWORK_UPGRADE,
	WIDGET_ID_IDC_SETTING_SYSTEM_AUTO_SLEEP,
	WIDGET_ID_IDC_SETTING_SYSTEM_MENU_SHOW,
	WIDGET_ID_IDC_SETTING_SYSTEM_ZOOM,
#ifdef WIDGET_ID_IDC_SETTING_SYSTEM_VIDEO_DELAY
	WIDGET_ID_IDC_SETTING_SYSTEM_VIDEO_DELAY,
#endif
#ifdef WIDGET_ID_IDC_SETTING_SYSTEM_AIRP2P_CHANNEL
	WIDGET_ID_IDC_SETTING_SYSTEM_AIRP2P_CHANNEL,
#endif
#ifdef WIDGET_ID_IDC_SETTING_SYSTEM_AIRCAST_MODE
	WIDGET_ID_IDC_SETTING_SYSTEM_AIRCAST_MODE,
#endif
};

static void subscribe_display_notify_topic(bool subscribe);
static void subscribe_fmgr_notify_topic(bool subscribe);
static void subscribe_net_notify_topic(bool subscribe);

static void __action_setting_system_on_init(void)
{

	HSVC::CastPropertyApi setting_cast;
	HSVC::BtPropertyApi setting_bt;
	idv_struct_setting_dataValue setting_data = flow::getGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_SETTING_DATA);
	set_var_idv_language_id(g_system_set.language);
	setting_data.aircast_mode(setting_cast.GetAircastMode());
	setting_data.airp2p_channel(setting_cast.GetAirP2pChannel());
	setting_data.video_delay(setting_bt.GetBtVideoDelayMs());

	g_system_set.language = g_system_prop->GetSystemLanguage();
	g_system_set.time_auto_sleep = g_system_prop->GetSystemTimeAutoSleep();
	g_system_set.time_menu_show = g_system_prop->GetSystemTimeMenuShow();
	g_system_set.version = (unsigned long)g_system_prop->GetSystemFirmwareVersion();
	std::vector<char> product_id;
	g_system_prop->GetSystemProductId(product_id);
	memcpy(g_system_set.product_id, product_id.data(),
		product_id.size() < sizeof(g_system_set.product_id) ?
		product_id.size() : sizeof(g_system_set.product_id));

	action_input_user_event(ACTION_USER_EVENT_LOAD_SETTING_DATA);
}

static void __action_enable_network_btn(bool enable)
{
	lv_obj_t *obj = action_get_obj(WIDGET_ID_IDC_SETTING_SYSTEM_NETWORK_UPGRADE);

	if (enable) {
		if (lv_obj_has_state(obj, LV_STATE_DISABLED))
			lv_obj_clear_state(obj, LV_STATE_DISABLED);
	} else {
		if (!lv_obj_has_state(obj, LV_STATE_DISABLED)) {
			lv_obj_t *obj_focused = lv_group_get_focused(g_group);
			if (obj == obj_focused)
				lv_group_focus_obj(action_get_obj(WIDGET_ID_IDC_SETTING_SYSTEM_TAB_SYSTEM));
			lv_obj_add_state(obj, LV_STATE_DISABLED);
		}
	}
}

static void init_display_items(void)
{
	if (!g_group)
		g_group = action_lv_group_create(g_setting_system_objs, ACTION_ARRAY_SIZE(g_setting_system_objs));
	lv_obj_set_style_bg_opa(action_get_obj(WIDGET_ID_IDC_SETTING_SYSTEM_CONTAINER_MAIN), g_bg_opacity, 0);
	action_input_set_group(g_group);

	static auto once_call = [&](){
		__action_setting_system_on_init();
		return 0;
	}();
	g_system_set.flip_mode = g_system_prop->GetSystemFlipMode();
	idv_struct_setting_dataValue setting_data = flow::getGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_SETTING_DATA);
	setting_data.flip(g_system_set.flip_mode);
	action_input_user_event(ACTION_USER_EVENT_UPDATE_USB_UPGRADE);

	HsvcNetMgrNetInfo resp;
	HSVC::NetMgrApi net_mgr;
	if (0 == net_mgr.GetNetInfo(resp)) {
		if (resp.state == HSVC_NETMGR_STATE_P2PSTA_CONNECTED
			&& strlen(resp.sta.ip) > 0) {
			__action_enable_network_btn(true);
		} else {
			__action_enable_network_btn(false);
		}
	}
}

static void __action_on_screen_load_main(const ScreenArgs &args, void *flowState, lv_event_t *e)
{
	g_bg_opacity = 255;
	args.Pop("opacity", g_bg_opacity);

	HSVC::DisplayPropertyApi dis_pro;
	dis_pro.GetDisplayMultiScreen(MULTI_DIS_UI1, g_ui_dis_src);

	if (!g_system_prop)
		g_system_prop = new HSVC::SystemPropertyApi();
	if (!g_fota_api)
		g_fota_api = new HSVC::FotaApi();

	init_display_items();

	subscribe_display_notify_topic(true);
	subscribe_fmgr_notify_topic(true);
	subscribe_net_notify_topic(true);
}

void action_setting_system_on_screen_load(void *flowState, lv_event_t *e)
{
	action_exec_screen_load(__action_on_screen_load_main, flowState, e);
}

static void update_setting_data_system_display(void)
{
	idv_struct_setting_dataValue setting_data = flow::getGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_SETTING_DATA);
	set_var_idv_language_id(g_system_set.language);
	setting_data.flip(g_system_set.flip_mode);
	setting_data.time_auto_sleep(g_system_set.time_auto_sleep);
	setting_data.time_menu_show(g_system_set.time_menu_show);

	char sys_ver[64];
	snprintf(sys_ver, sizeof(sys_ver), "%s-%u", g_system_set.product_id, (unsigned int)g_system_set.version);
	lv_obj_t *version = action_get_obj(WIDGET_ID_IDC_SETTING_SYSTEM_VERSION);
	lv_label_set_text(version, sys_ver);

}

static int __action_get_disk_count(void)
{
	if (nullptr == g_fota_api)
		return 0;

	int disk_count = g_fota_api->UpgradeGetDiskCount();
	printf("%s: %d\n", __func__, (int)disk_count);

	return (disk_count > 0 ? disk_count : 0);
}

void action_setting_system_on_key(void *flowState, lv_event_t *e)
{
	uint32_t key = action_key_event_get_key(e);

	switch (key) {
	case HVK_UP: {
		action_lv_group_focus_prev(g_group);
		break;
	}
	case HVK_DOWN: {
		action_lv_group_focus_next(g_group);
		break;
	}
	case HVK_ESCAPE:
	case ACTION_TIMER_USER_EVENT_SETTING_MENU_EXIT: {
		if (key == HVK_ESCAPE && lv_group_get_focused(g_group) != action_get_obj(WIDGET_ID_IDC_SETTING_SYSTEM_TAB_SYSTEM)) {
			return action_lv_group_focus(WIDGET_ID_IDC_SETTING_SYSTEM_TAB_SYSTEM);
		}
		action_lv_group_focus(g_setting_system_objs[0]);
		return action_pop_screen(LV_SCR_LOAD_ANIM_NONE, 0, 0);
		break;
	}
	case HVK_LEFT: {
		if (lv_group_get_focused(g_group) == action_get_obj(WIDGET_ID_IDC_SETTING_SYSTEM_TAB_SYSTEM)) {
			action_transfer_session_all(SCREEN_ID_IDD_SETTING_AUDIO);
			action_set_screen_load_args(SCREEN_ID_IDD_SETTING_AUDIO, ScreenArgs("opacity", g_bg_opacity));
			return action_replace_screen(SCREEN_ID_IDD_SETTING_AUDIO, LV_SCR_LOAD_ANIM_NONE, 0, 0);
		}
		break;
	}
	case HVK_RIGHT: {
		if (lv_group_get_focused(g_group) == action_get_obj(WIDGET_ID_IDC_SETTING_SYSTEM_TAB_SYSTEM)) {
		#ifdef CONFIG_ENABLE_SCREEN_ID_IDD_SETTING_BLUETOOTH
			action_transfer_session_all(SCREEN_ID_IDD_SETTING_BLUETOOTH);
			action_set_screen_load_args(SCREEN_ID_IDD_SETTING_BLUETOOTH, ScreenArgs("opacity", g_bg_opacity));
			return action_replace_screen(SCREEN_ID_IDD_SETTING_BLUETOOTH, LV_SCR_LOAD_ANIM_NONE, 0, 0);
		#endif
		#ifdef CONFIG_ENABLE_SCREEN_ID_IDD_SETTING_KEYSTONE
			action_transfer_session_all(SCREEN_ID_IDD_SETTING_KEYSTONE);
			action_set_screen_load_args(SCREEN_ID_IDD_SETTING_KEYSTONE, ScreenArgs("opacity", g_bg_opacity));
			return action_replace_screen(SCREEN_ID_IDD_SETTING_KEYSTONE, LV_SCR_LOAD_ANIM_NONE, 0, 0);
		#endif
			action_transfer_session_all(SCREEN_ID_IDD_SETTING_VIDEO);
			action_set_screen_load_args(SCREEN_ID_IDD_SETTING_VIDEO, ScreenArgs("opacity", g_bg_opacity));
			return action_replace_screen(SCREEN_ID_IDD_SETTING_VIDEO, LV_SCR_LOAD_ANIM_NONE, 0, 0);
		}
		break;
	}
	case HVK_MENU: {
		action_transfer_session_all(SCREEN_ID_IDD_SOURCE);
		action_lv_group_focus(g_setting_system_objs[0]);
		return action_replace_screen(SCREEN_ID_IDD_SOURCE, LV_SCR_LOAD_ANIM_NONE, 0, 0);
		break;
	}
	case ACTION_USER_EVENT_LOAD_SETTING_DATA: {
		update_setting_data_system_display();
		break;
	}
	case ACTION_USER_EVENT_UPDATE_USB_UPGRADE: {
		lv_obj_t *obj = action_get_obj(WIDGET_ID_IDC_SETTING_SYSTEM_USB_UPGRADE);
		if (__action_get_disk_count() > 0) {
			if (lv_obj_has_state(obj, LV_STATE_DISABLED))
				lv_obj_clear_state(obj, LV_STATE_DISABLED);
		} else {
			if (!lv_obj_has_state(obj, LV_STATE_DISABLED)) {
				lv_obj_t *obj_focused = lv_group_get_focused(g_group);
				if (obj == obj_focused)
					lv_group_focus_obj(action_get_obj(WIDGET_ID_IDC_SETTING_SYSTEM_TAB_SYSTEM));
				lv_obj_add_state(obj, LV_STATE_DISABLED);
			}
		}
		break;
	} 
	case ACTION_USER_EVENT_NETWORK_DISCONNETCED: {
		__action_enable_network_btn(false);
		break;
	}
	case ACTION_USER_EVENT_NETWORK_CONNETCED: {
		__action_enable_network_btn(true);
		break;
	}
	case ACTION_USER_EVENT_SET_FLIP: {
		g_system_set.flip_mode = g_flip_param.flipMode; 

		idv_struct_setting_dataValue setting_data = flow::getGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_SETTING_DATA);
		setting_data.flip(g_system_set.flip_mode);

		//move to top screen for filp hotkey(HVK_RED)
		//fbdev_set_rotate(g_flip_param.fbRotate,g_flip_param.horizontalMirror,g_flip_param.verticalMirror);
		break;
	}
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

static void net_notify_callback(Consumer *consumer, const Topic *topic, const Request *request)
{
	HsvcNetMgrNotifyTopic *notify = (HsvcNetMgrNotifyTopic *)request->data;
	(void)consumer;
	(void)topic;

	printf("%s %d\n", __func__, notify->notifyType);
	switch (notify->notifyType) {
	case HSVC_NETMGR_NOTIFY_DEVICE_REMOVED:
	case HSVC_NETMGR_NOTIFY_AIRP2P_EXITED: // wait DEVICE_ACTIVATED
	case HSVC_NETMGR_NOTIFY_DEVICE_ACTIVATED:
	case HSVC_NETMGR_NOTIFY_DEVICE_INACTIVATED:
	case HSVC_NETMGR_NOTIFY_WIFI_DISCONNECTED:
		action_input_user_event(ACTION_USER_EVENT_NETWORK_DISCONNETCED);
		break;
	case HSVC_NETMGR_NOTIFY_WIFI_CONNECT_SUCCESS:
		action_input_user_event(ACTION_USER_EVENT_NETWORK_CONNETCED);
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


static void fmgr_notify_callback(Consumer *consumer, const Topic *topic, const Request *request)
{
	HsvcFmgrNotifyTopic *notify = (HsvcFmgrNotifyTopic *)request->data;
	(void)consumer;
	(void)topic;

	if (action_get_current_screen_id() != SCREEN_ID_IDD_SETTING_SYSTEM)
		return;

	switch (notify->notifyType) {
	case HSVC_FMGR_NOTIFY_USB_MOUNT:
	case HSVC_FMGR_NOTIFY_SD_MOUNT:
	case HSVC_FMGR_NOTIFY_USB_UNMOUNT:
	case HSVC_FMGR_NOTIFY_SD_UNMOUNT:
		action_input_user_event(ACTION_USER_EVENT_UPDATE_USB_UPGRADE);
		break;
	default:
		break;
	}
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

static void subscribe_display_notify_topic(bool subscribe)
{
	Topic topic = TOPIC_HSVC_DISPLAY_NOTIFY;
	Consumer c1 = { .identity = INVALID_IDENTITY, .Notify = display_notify_callback };
	if (subscribe)
		SAMGR_SubscribeTopic(&topic, &c1);
	else
		SAMGR_UnsubscribeTopic(&topic, &c1);
}

static void __action_setting_change_flip_mode()
{
	g_system_set.flip_mode = (++ g_system_set.flip_mode) % 4;
	g_system_prop->SetSystemFlipMode(g_system_set.flip_mode);
	g_system_prop->SaveAll();
}

static void __action_show_ota_err(int rc)
{
	if (!rc)
		return;

	int string_id = 0;
	switch (rc) {
	case HSVC_FOTA_ERR_HEADER_CRC:
		string_id = TEXTS_IDS_CRC_ERR;
		break;
	case HSVC_FOTA_ERR_PAYLOAD_CRC:
		string_id = TEXTS_IDS_CRC_ERR;
		break;
	case HSVC_FOTA_ERR_DOWNLOAD:
		string_id = TEXTS_IDS_LOAD_FILE_ERR;
		break;
	case HSVC_FOTA_ERR_LOADFOTA:
		string_id = TEXTS_IDS_LOAD_FILE_ERR;
		break;
	case HSVC_FOTA_ERR_UPGRADE:
		string_id = TEXTS_IDS_UPGRADE_ERR;
		break;
	case HSVC_FOTA_ERR_DECOMPRESSS:
		string_id = TEXTS_IDS_DECOMPRESS_ERR;
		break;
	case HSVC_FOTA_ERR_VERSION:
		string_id = TEXTS_IDS_VERSION_ERR;
		break;
	case HSVC_FOTA_ERR_UPGRADING:
		string_id = TEXTS_IDS_UPGRADE;
		break;
	default:
		string_id = TEXTS_IDS_UPGRADE_ERR;	
		break;
	}

	if (string_id) {
		const char *msg = get_var_ids(get_var_idv_language_id(), string_id);
		set_var_idv_top_text_msg(msg);
		action_msg_popup(WIDGET_ID_IDC_TOP_MSG, true, 3000);
	}
}

void action_setting_system_on_click(void *flowState, lv_event_t *e)
{
	int id = FLOW_USER_DATA_ID(e->user_data);
	int group = FLOW_USER_DATA_EXTRA(e->user_data);
	if (id == WIDGET_ID_IDC_SETTING_SYSTEM_RETURN || group == 3) {
		action_lv_group_delete(&g_group);
		return action_pop_screen(LV_SCR_LOAD_ANIM_NONE, 0, 0);
	}
	if (group == 2 || id == WIDGET_ID_IDC_SETTING_SYSTEM_TAB_SYSTEM || group == 1)
		action_lv_group_focus(id);
	if (id == WIDGET_ID_IDC_SETTING_SYSTEM_LANGUAGE) {
		action_transfer_session_all(SCREEN_ID_IDD_SETTING_LANGUAGE);
		action_set_screen_load_args(SCREEN_ID_IDD_SETTING_LANGUAGE, ScreenArgs("opacity", g_bg_opacity));
		return action_replace_screen(SCREEN_ID_IDD_SETTING_LANGUAGE, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (id == WIDGET_ID_IDC_SETTING_SYSTEM_PROJECTION_MODE) {
		__action_setting_change_flip_mode();
	} else if (id == WIDGET_ID_IDC_SETTING_SYSTEM_RESET) {
		action_transfer_session_all(SCREEN_ID_IDD_SETTING_FACTORYRESET);
		action_set_screen_load_args(SCREEN_ID_IDD_SETTING_FACTORYRESET, ScreenArgs("opacity", g_bg_opacity));
		return action_replace_screen(SCREEN_ID_IDD_SETTING_FACTORYRESET, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (id == WIDGET_ID_IDC_SETTING_SYSTEM_USB_UPGRADE) {
		int rc = g_fota_api->UpgradeCheck(NULL, 0);
		if (rc) {
			__action_show_ota_err(rc);
			return;
		}

		action_transfer_session_all(SCREEN_ID_IDD_UPGRADE);
		ScreenArgs args;
		args.Push("opacity", g_bg_opacity);
		args.Push("upg_type", 0); //0: usb manual upgrade; 1: usb auto upgrade; 2: http manual upgrade; 3:http auto upgrade
		action_set_screen_load_args(SCREEN_ID_IDD_UPGRADE, args);
		return action_replace_screen(SCREEN_ID_IDD_UPGRADE, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (id == WIDGET_ID_IDC_SETTING_SYSTEM_NETWORK_UPGRADE) {
		action_transfer_session_all(SCREEN_ID_IDD_UPGRADE);
		ScreenArgs args;
		args.Push("opacity", g_bg_opacity);
		args.Push("upg_type", 2); //0: usb manual upgrade; 1: usb auto upgrade; 2: http manual upgrade; 3:http auto upgrade
		action_set_screen_load_args(SCREEN_ID_IDD_UPGRADE, args);
		return action_replace_screen(SCREEN_ID_IDD_UPGRADE, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (id == WIDGET_ID_IDC_SETTING_SYSTEM_AUTO_SLEEP) {
		action_transfer_session_all(SCREEN_ID_IDD_SETTING_AUTO_SLEEP);
		action_set_screen_load_args(SCREEN_ID_IDD_SETTING_AUTO_SLEEP, ScreenArgs("opacity", g_bg_opacity));
		return action_replace_screen(SCREEN_ID_IDD_SETTING_AUTO_SLEEP, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (id == WIDGET_ID_IDC_SETTING_SYSTEM_MENU_SHOW) {
		action_transfer_session_all(SCREEN_ID_IDD_SETTING_MENU_SHOWTIME);
		action_set_screen_load_args(SCREEN_ID_IDD_SETTING_MENU_SHOWTIME, ScreenArgs("opacity", g_bg_opacity));
		return action_replace_screen(SCREEN_ID_IDD_SETTING_MENU_SHOWTIME, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (id == WIDGET_ID_IDC_SETTING_SYSTEM_ZOOM) {
		action_transfer_session_all(SCREEN_ID_IDD_SETTING_ZOOM);
		action_set_screen_load_args(SCREEN_ID_IDD_SETTING_ZOOM, ScreenArgs("opacity", g_bg_opacity));
		return action_replace_screen(SCREEN_ID_IDD_SETTING_ZOOM, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (id == WIDGET_ID_IDC_SETTING_SYSTEM_TAB_VIDEO) {
		action_lv_group_delete(&g_group);
		action_transfer_session_all(SCREEN_ID_IDD_SETTING_VIDEO);
		action_set_screen_load_args(SCREEN_ID_IDD_SETTING_VIDEO, ScreenArgs("opacity", g_bg_opacity));
		return action_replace_screen(SCREEN_ID_IDD_SETTING_VIDEO, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (id == WIDGET_ID_IDC_SETTING_SYSTEM_TAB_AUDIO) {
		action_lv_group_delete(&g_group);
		action_transfer_session_all(SCREEN_ID_IDD_SETTING_AUDIO);
		action_set_screen_load_args(SCREEN_ID_IDD_SETTING_AUDIO, ScreenArgs("opacity", g_bg_opacity));
		return action_replace_screen(SCREEN_ID_IDD_SETTING_AUDIO, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (id == WIDGET_ID_IDC_SETTING_SYSTEM_TAB_BLUETOOTH) {
		action_lv_group_delete(&g_group);
		action_transfer_session_all(SCREEN_ID_IDD_SETTING_BLUETOOTH);
		action_set_screen_load_args(SCREEN_ID_IDD_SETTING_BLUETOOTH, ScreenArgs("opacity", g_bg_opacity));
		return action_replace_screen(SCREEN_ID_IDD_SETTING_BLUETOOTH, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (id == WIDGET_ID_IDC_SETTING_SYSTEM_TAB_KEYSTONE) {
		action_lv_group_delete(&g_group);
		action_transfer_session_all(SCREEN_ID_IDD_SETTING_KEYSTONE);
		action_set_screen_load_args(SCREEN_ID_IDD_SETTING_KEYSTONE, ScreenArgs("opacity", g_bg_opacity));
		return action_replace_screen(SCREEN_ID_IDD_SETTING_KEYSTONE, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} 
#ifdef WIDGET_ID_IDC_SETTING_SYSTEM_VIDEO_DELAY
	else if (id == WIDGET_ID_IDC_SETTING_SYSTEM_VIDEO_DELAY) {
		action_transfer_session_all(SCREEN_ID_IDD_SETTING_SLIDER);
		ScreenArgs args;
		args.Push("delay", (int)SCREEN_ID_IDD_SETTING_SYSTEM);
		args.Push("opacity", g_bg_opacity);
		action_set_screen_load_args(SCREEN_ID_IDD_SETTING_SLIDER, args);
		return action_replace_screen(SCREEN_ID_IDD_SETTING_SLIDER, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	}
#endif
#ifdef WIDGET_ID_IDC_SETTING_SYSTEM_AIRP2P_CHANNEL
	else if (id == WIDGET_ID_IDC_SETTING_SYSTEM_AIRP2P_CHANNEL) {
		action_transfer_session_all(SCREEN_ID_IDD_SETTING_AIRP2P_CHANNEL);
		action_set_screen_load_args(SCREEN_ID_IDD_SETTING_AIRP2P_CHANNEL, ScreenArgs("opacity", g_bg_opacity));
		return action_replace_screen(SCREEN_ID_IDD_SETTING_AIRP2P_CHANNEL, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	}
#endif
#ifdef WIDGET_ID_IDC_SETTING_SYSTEM_AIRCAST_MODE
	else if (id == WIDGET_ID_IDC_SETTING_SYSTEM_AIRCAST_MODE) {
		action_transfer_session_all(SCREEN_ID_IDD_SETTING_AIRCAST_MODE);
		action_set_screen_load_args(SCREEN_ID_IDD_SETTING_AIRCAST_MODE, ScreenArgs("opacity", g_bg_opacity));
		return action_replace_screen(SCREEN_ID_IDD_SETTING_AIRCAST_MODE, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	}
#endif
}

void action_setting_system_on_screen_unload(void *flowState, lv_event_t *e)
{
	g_system_prop->SaveAll();
	subscribe_display_notify_topic(false);
	subscribe_fmgr_notify_topic(false);
	subscribe_net_notify_topic(false);
}
#else
void action_setting_system_on_click(void *flowState, lv_event_t * e) { }
void action_setting_system_on_key(void *flowState, lv_event_t * e) { }
void action_setting_system_on_screen_load(void *flowState, lv_event_t * e) { }
void action_setting_system_on_screen_unload(void *flowState, lv_event_t * e) { }
#endif
