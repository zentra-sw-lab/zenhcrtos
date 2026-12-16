#include "screens.h"
#ifdef CONFIG_ENABLE_SCREEN_ID_IDD_UPGRADE

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <pthread.h>
#include <vector>
#include <getopt.h>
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

#define ACTION_USER_EVENT_FOTA_DOWNLOAD_PROGRESS      ACTION_USER_EVENT(SCREEN_ID_IDD_UPGRADE, 0)
#define ACTION_USER_EVENT_FOTA_UPGRADE_PROGRESS       ACTION_USER_EVENT(SCREEN_ID_IDD_UPGRADE, 1)
#define ACTION_USER_EVENT_NET_DOWNLOAD_PROGRESS       ACTION_USER_EVENT(SCREEN_ID_IDD_UPGRADE, 2)
#define ACTION_USER_EVENT_NETWORK_ERR                 ACTION_USER_EVENT(SCREEN_ID_IDD_UPGRADE, 3)
#define ACTION_USER_EVENT_CONFIG_ERR                  ACTION_USER_EVENT(SCREEN_ID_IDD_UPGRADE, 4)
#define ACTION_USER_EVENT_VERSION_IS_OLD              ACTION_USER_EVENT(SCREEN_ID_IDD_UPGRADE, 5)
#define ACTION_USER_EVENT_PRODUCT_ID_MISMATCH         ACTION_USER_EVENT(SCREEN_ID_IDD_UPGRADE, 6)
#define ACTION_USER_EVENT_SERVER_FAIL                 ACTION_USER_EVENT(SCREEN_ID_IDD_UPGRADE, 7)
#define ACTION_USER_EVENT_USER_STOP_DOWNLOAD          ACTION_USER_EVENT(SCREEN_ID_IDD_UPGRADE, 8)
#define ACTION_USER_EVENT_NET_DOWNLOAD_FINISH         ACTION_USER_EVENT(SCREEN_ID_IDD_UPGRADE, 9)
#define ACTION_USER_EVENT_GET_UPLOAD_DATA_FAIL        ACTION_USER_EVENT(SCREEN_ID_IDD_UPGRADE, 10)
#define ACTION_USER_EVENT_UPLOAD_DATA_SUC             ACTION_USER_EVENT(SCREEN_ID_IDD_UPGRADE, 11)
#define ACTION_USER_EVENT_UPLOAD_DATA_FAIL            ACTION_USER_EVENT(SCREEN_ID_IDD_UPGRADE, 12)

static lv_group_t *g_group;
static int32_t g_bg_opacity = 255;
// 0: usb manual upgrade; 1: usb auto upgrade; 2: http manual upgrade; 3:http auto upgrade; 4: get upload data
static int32_t g_upgrade_type = 0;
static HSVC::FotaApi *g_fota = nullptr;
static HSVC::NetUpgApi *g_netupg = nullptr;
static int g_progress = 0;
static HsvcNetUpgNotifyTopic g_upg_notify;
static char g_upg_save_file[256];

static int32_t g_upgrade_objs[] = {
	WIDGET_ID_IDD_UPGRADE,
};

static void init_display_items(void)
{
	if (!g_group)
		g_group = action_lv_group_create(g_upgrade_objs, ACTION_ARRAY_SIZE(g_upgrade_objs));
	action_input_set_group(g_group);

	lv_obj_set_style_bg_opa(action_get_obj(WIDGET_ID_IDD_UPGRADE), (g_bg_opacity < 128 ? 0 : g_bg_opacity), 0);
	set_var_idv_upgrade_progress(0);
}

static void netupg_notify_callback(Consumer *consumer, const Topic *topic, const Request *request)
{
	(void)consumer;
	HsvcNetUpgNotifyTopic *notify = (HsvcNetUpgNotifyTopic *)request->data;

	printf("%s() %d %d\n", __func__, __LINE__, notify->notifyType);
	switch (notify->notifyType) {
	case HSVC_NETUPG_NOTIFY_DOWNLOAD_FINISH:
		g_upg_notify = *notify;
		if (g_upg_notify.length)
			strncpy(g_upg_save_file, g_upg_notify.saveFile, sizeof(g_upg_save_file));

		action_input_user_event(ACTION_USER_EVENT_NET_DOWNLOAD_FINISH);
		break;
	case HSVC_NETUPG_NOTIFY_UPG_PROGRESS:
		g_progress = (int)(notify->value);
		action_input_user_event(ACTION_USER_EVENT_NET_DOWNLOAD_PROGRESS);
		break;
	case HSVC_NETUPG_NOTIFY_UPG_NETWORK_ERR:
		action_input_user_event(ACTION_USER_EVENT_NETWORK_ERR);
		break;
	case HSVC_NETUPG_NOTIFY_UPG_CONFIG_ERR:
		action_input_user_event(ACTION_USER_EVENT_CONFIG_ERR);
		break;
	case HSVC_NETUPG_NOTIFY_UPG_VERSION_IS_OLD:
		action_input_user_event(ACTION_USER_EVENT_VERSION_IS_OLD);
		break;
	case HSVC_NETUPG_NOTIFY_UPG_PRODUCT_ID_MISMATCH:
		action_input_user_event(ACTION_USER_EVENT_PRODUCT_ID_MISMATCH);
		break;
	case HSVC_NETUPG_NOTIFY_UPG_SERVER_FAIL:
		action_input_user_event(ACTION_USER_EVENT_SERVER_FAIL);
		break;
	case HSVC_NETUPG_NOTIFY_UPG_USER_STOP_DOWNLOAD:
		action_input_user_event(ACTION_USER_EVENT_USER_STOP_DOWNLOAD);
		break;
	default:
		break;
	}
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

static void fota_notify_callback(Consumer *consumer, const Topic *topic, const Request *request)
{
	(void)consumer;
	HsvcFotaNotifyTopic *notify = (HsvcFotaNotifyTopic *)request->data;

	printf("%s() %d %d\n", __func__, __LINE__, notify->notifyType);
	switch (notify->notifyType) {
	case HSVC_FOTA_NOTIFY_DOWNLOAD_PROGRESS:
		g_progress = (int)notify->value;
		printf("down %d%%\n", g_progress);
		action_input_user_event(ACTION_USER_EVENT_FOTA_DOWNLOAD_PROGRESS);
		break;
	case HSVC_FOTA_NOTIFY_UPGRADE_PROGRESS:
		g_progress = (int)notify->value;
		printf("burn %d%%\n", g_progress);
		action_input_user_event(ACTION_USER_EVENT_FOTA_UPGRADE_PROGRESS);
		break;
	default:
		break;
	}
}
static void subscribe_fota_notify_topic(bool subscribe)
{
	Topic topic = TOPIC_HSVC_FOTA_NOTIFY;
	Consumer c1 = { .identity = INVALID_IDENTITY, .Notify = fota_notify_callback };
	if (subscribe)
		SAMGR_SubscribeTopic(&topic, &c1);
	else
		SAMGR_UnsubscribeTopic(&topic, &c1);
}

static void httpd_notify_callback(Consumer *consumer, const Topic *topic, const Request *request)
{
	HsvcHttpdMgrNotifyTopic *notify = (HsvcHttpdMgrNotifyTopic *)request->data;
	(void)consumer;
	(void)topic;

	printf("%s() %d %d\n", __func__, __LINE__, notify->notifyType);
	switch (notify->notifyType) {
	case HSVC_HTTPDMGR_GET_UPLOAD_DATA_FAIL:
		action_input_user_event(ACTION_USER_EVENT_GET_UPLOAD_DATA_FAIL);
		break;
	case HSVC_HTTPDMGR_NOTIFY_SHOW_PROGRESS:
		g_progress = (int)(notify->value);
		printf("%s() g_progress: %d\n", __func__, g_progress);
		action_input_user_event(ACTION_USER_EVENT_NET_DOWNLOAD_PROGRESS);
		break;
	case HSVC_HTTPDMGR_NOTIFY_UPLOAD_DATA_SUC:
		action_input_user_event(ACTION_USER_EVENT_UPLOAD_DATA_SUC);
		break;
	case HSVC_HTTPDMGR_NOTIFY_UPLOAD_DATA_FAIL:
		action_input_user_event(ACTION_USER_EVENT_UPLOAD_DATA_FAIL);
		break;
	default:
		break;
	}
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

static void action_ota_timer_cb(lv_timer_t *timer)
{
	HSVC::SysMgrApi sys_mgr;
	sys_mgr.Reboot();
}

static void action_on_screen_load_main(const ScreenArgs &args, void *flowState, lv_event_t * e)
{
	g_bg_opacity = 255;
	int rc = 0;
	args.Pop("opacity", g_bg_opacity);
	args.Pop("upg_type", g_upgrade_type);

	init_display_items();

	subscribe_fota_notify_topic(true);

	if (!g_fota)
		g_fota = new HSVC::FotaApi();

	if (!g_netupg)
		g_netupg = new HSVC::NetUpgApi();

	if (0 == g_upgrade_type || 1 == g_upgrade_type) {
		set_var_idv_upgrade_text_msg("Upgrading please do not power off");

		rc = g_fota->UpgradeStart(NULL, 0);

		if (rc) {
			set_var_idv_top_text_msg("upgrade err!");
			action_msg_popup(WIDGET_ID_IDC_TOP_MSG, true, 2000);
		}
		action_push_screen(SCREEN_ID_IDD_WIRELESSCAST, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (2 == g_upgrade_type || 3 == g_upgrade_type) {
		set_var_idv_upgrade_text_msg("Network upgrade, downloading ...");

		subscribe_netupg_notify_topic(true);

		rc = g_netupg->NetUpgStart(HSVC_NETUPG_URL_REQ_TYPE_CONFIG, NULL);

		if (rc) {
			set_var_idv_top_text_msg("upgrade err!");

			action_push_screen(SCREEN_ID_IDD_WIRELESSCAST, LV_SCR_LOAD_ANIM_NONE, 0, 0);
		}
	} else if (4 == g_upgrade_type) {
		set_var_idv_upgrade_text_msg("Network upgrade, downloading ...");

		subscribe_httpd_notify_topic(true);
		subscribe_netupg_notify_topic(true);
	}
}

void action_upgrade_on_screen_load(void *flowState, lv_event_t *e)
{
	action_exec_screen_load(action_on_screen_load_main, flowState, e);
}

void action_upgrade_on_screen_unload(void *flowState, lv_event_t *e)
{
	subscribe_fota_notify_topic(false);

	if (2 == g_upgrade_type || 3 == g_upgrade_type) {
		subscribe_netupg_notify_topic(false);
		g_netupg->NetUpgStop();
	} else if (4 == g_upgrade_type) {
		subscribe_netupg_notify_topic(false);
	}
}

void action_upgrade_on_key(void *flowState, lv_event_t *e)
{
	uint32_t key = action_key_event_get_key(e);

	switch (key) {
	case ACTION_USER_EVENT_FOTA_DOWNLOAD_PROGRESS:
		break;
	case ACTION_USER_EVENT_FOTA_UPGRADE_PROGRESS:
		if (100 == g_progress) {
			if (0 == g_upgrade_type || 1 == g_upgrade_type) {
			} else {
				set_var_idv_upgrade_text_msg("Upgrade successful, reboot now ...");
			}

			lv_timer_t *timer = lv_timer_create(action_ota_timer_cb, 2000, NULL);
			lv_timer_set_repeat_count(timer, 1);
		}

		set_var_idv_upgrade_progress(g_progress);
		printf("burn %d%%\n", g_progress);
		break;
	case ACTION_USER_EVENT_NET_DOWNLOAD_PROGRESS:
		set_var_idv_upgrade_progress(g_progress);
		break;
	case ACTION_USER_EVENT_CONFIG_ERR:
	case ACTION_USER_EVENT_NETWORK_ERR:
	case ACTION_USER_EVENT_SERVER_FAIL:
	case ACTION_USER_EVENT_USER_STOP_DOWNLOAD:
		set_var_idv_upgrade_text_msg("upgrade err!");
		break;
	case ACTION_USER_EVENT_VERSION_IS_OLD:
		set_var_idv_upgrade_text_msg("Software version is new, do not need upgrade!");
		break;
	case ACTION_USER_EVENT_PRODUCT_ID_MISMATCH:
		set_var_idv_upgrade_text_msg("upgrade product number err!");
		break;
	case ACTION_USER_EVENT_NET_DOWNLOAD_FINISH: {
		int rc;
		set_var_idv_upgrade_text_msg("Upgrading please do not power off");

		rc = g_fota->UpgradeStart(g_upg_notify.saveBuff.data, g_upg_notify.saveBuff.size, 0);

		if (rc) {
			set_var_idv_upgrade_text_msg("upgrade err!");
			action_msg_popup(WIDGET_ID_IDC_TOP_MSG, true, 2000);

			action_push_screen(SCREEN_ID_IDD_WIRELESSCAST, LV_SCR_LOAD_ANIM_NONE, 0, 0);
		}
		break;
	}
	case ACTION_USER_EVENT_UPLOAD_DATA_SUC:
		set_var_idv_upgrade_text_msg("Upgrading please do not power off");
		break;
	case ACTION_USER_EVENT_UPLOAD_DATA_FAIL:
		set_var_idv_upgrade_text_msg("Software version is new, do not need upgrade!");
		action_msg_popup(WIDGET_ID_IDC_TOP_MSG, true, 2000);
		action_push_screen(SCREEN_ID_IDD_WIRELESSCAST, LV_SCR_LOAD_ANIM_NONE, 0, 0);
		break;
	default:
		break;
	}
}

#endif
