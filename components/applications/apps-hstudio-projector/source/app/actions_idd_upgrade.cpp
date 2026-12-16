#include "screens.h"
#include "actions.h"
#ifdef CONFIG_ENABLE_SCREEN_ID_IDD_UPGRADE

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
#include "actions_public.hpp"

#define ACTION_USER_EVENT_FOTA_DOWNLOAD_PROGRESS      ACTION_USER_EVENT(SCREEN_ID_IDD_UPGRADE, 0)
#define ACTION_USER_EVENT_FOTA_UPGRADE_PROGRESS       ACTION_USER_EVENT(SCREEN_ID_IDD_UPGRADE, 1)
#define ACTION_USER_EVENT_NET_DOWNLOAD_PROGRESS       ACTION_USER_EVENT(SCREEN_ID_IDD_UPGRADE, 2)
#define ACTION_USER_EVENT_NETWORK_ERR				  ACTION_USER_EVENT(SCREEN_ID_IDD_UPGRADE, 3)
#define ACTION_USER_EVENT_CONFIG_ERR                  ACTION_USER_EVENT(SCREEN_ID_IDD_UPGRADE, 4)
#define ACTION_USER_EVENT_VERSION_IS_OLD              ACTION_USER_EVENT(SCREEN_ID_IDD_UPGRADE, 5)
#define ACTION_USER_EVENT_PRODUCT_ID_MISMATCH         ACTION_USER_EVENT(SCREEN_ID_IDD_UPGRADE, 6)
#define ACTION_USER_EVENT_SERVER_FAIL                 ACTION_USER_EVENT(SCREEN_ID_IDD_UPGRADE, 7)
#define ACTION_USER_EVENT_USER_STOP_DOWNLOAD          ACTION_USER_EVENT(SCREEN_ID_IDD_UPGRADE, 8)
#define ACTION_USER_EVENT_NET_DOWNLOAD_FINISH         ACTION_USER_EVENT(SCREEN_ID_IDD_UPGRADE, 9)
#define ACTION_USER_EVENT_UM_DOWNLOAD_PROGRESS        ACTION_USER_EVENT(SCREEN_ID_IDD_UPGRADE, 10)
#define ACTION_USER_EVENT_UM_STOP_UPGRADE             ACTION_USER_EVENT(SCREEN_ID_IDD_UPGRADE, 11)
#define ACTION_USER_EVENT_UM_PREPARE_STOP             ACTION_USER_EVENT(SCREEN_ID_IDD_UPGRADE, 12)
#define ACTION_USER_EVENT_AUM_UPLOAD_DATA_FINISH	  ACTION_USER_EVENT(SCREEN_ID_IDD_UPGRADE, 13)
#define ACTION_USER_EVENT_HCLINK_DOWNLOAD_PROGRESS    ACTION_USER_EVENT(SCREEN_ID_IDD_UPGRADE, 14)
#define ACTION_USER_EVENT_HCLINK_DOWNLOAD_FINISH	  ACTION_USER_EVENT(SCREEN_ID_IDD_UPGRADE, 15)
#define ACTION_USER_EVENT_HCLINK_PREPARE_STOP         ACTION_USER_EVENT(SCREEN_ID_IDD_UPGRADE, 16)

#define UPGRADE_TYPE_USB_MANUAL        0
#define UPGRADE_TYPE_USB_AUTO          1
#define UPGRADE_TYPE_HTTP_MANUAL       2
#define UPGRADE_TYPE_HTTP_AUTO         3
#define UPGRADE_TYPE_UM_APK            4
#define UPGRADE_TYPE_HCLINK             5

static lv_group_t *g_group;
static int32_t g_bg_opacity = 255;
//0: usb manual upgrade; 1: usb auto upgrade; 2: http manual upgrade; 3:http auto upgrade
static int32_t g_upgrade_type = UPGRADE_TYPE_USB_MANUAL; 
static HSVC::FotaApi *g_fota = nullptr;
static HSVC::NetUpgApi *g_netupg = nullptr;
static HSVC::CastUmApi *g_apkupg = nullptr;
static HSVC::CastHclinkApi *g_hclinkupg = nullptr;
static int g_progress = 0;
static HsvcNetUpgNotifyTopic g_upg_notify;
static HsvcCastUmNotifyTopic g_aum_upg_notify;
static HsvcCastHclinkNotifyTopic g_hclink_upg_notify;
static char g_upg_save_file[256] = { 0, };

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

	switch (notify->notifyType) {
	case HSVC_NETUPG_NOTIFY_DOWNLOAD_FINISH:
		memcpy(&g_upg_notify, notify, sizeof(HsvcNetUpgNotifyTopic));
		if (g_upg_notify.length) {
			strncpy(g_upg_save_file, notify->saveFile, sizeof(g_upg_save_file));
		}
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

static void __action_ota_timer_cb(lv_timer_t *timer)
{
	HSVC::SysMgrApi sys_mgr;
	sys_mgr.Reboot();
}

static void cast_um_notify_callback(Consumer *consumer, const Topic *topic, const Request *request)
{
	HsvcCastUmNotifyTopic *notify = (HsvcCastUmNotifyTopic *)request->data;
	(void)consumer;
	(void)topic;

	switch (notify->notifyType) {
	case HSVC_CAST_UM_NOTIFY_AUM_PREPARE_STOP: 
		action_input_user_event(ACTION_USER_EVENT_UM_PREPARE_STOP);
		break;
	case HSVC_CAST_UM_NOTIFY_AUM_UPG_DOWNLOAD_PROGRESS:
		g_progress = (int)(notify->value);
		action_input_user_event(ACTION_USER_EVENT_UM_DOWNLOAD_PROGRESS);
		break;
	case HSVC_CAST_UM_NOTIFY_AUM_UPLOAD_DATA_FAIL:
		action_input_user_event(ACTION_USER_EVENT_UM_STOP_UPGRADE);
		break;
	case HSVC_CAST_UM_NOTIFY_AUM_UPLOAD_DATA_FINISH:
		memcpy(&g_aum_upg_notify, notify, sizeof(HsvcCastUmNotifyTopic));
		if (g_aum_upg_notify.length) {
			strncpy(g_upg_save_file, notify->saveFile, sizeof(g_upg_save_file));
		}
		action_input_user_event(ACTION_USER_EVENT_AUM_UPLOAD_DATA_FINISH);
		break;
	default:
		break;
	}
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

static void cast_hclink_notify_callback(Consumer *consumer, const Topic *topic, const Request *request)
{
	HsvcCastHclinkNotifyTopic *notify = (HsvcCastHclinkNotifyTopic *)request->data;
	(void)consumer;
	(void)topic;

	switch (notify->notifyType) {
	case HSVC_CAST_HCLINK_NOTIFY_MEDIA_PREPARE_STOP: 
		action_input_user_event(ACTION_USER_EVENT_HCLINK_PREPARE_STOP);
		break;
	case HSVC_CAST_HCLINK_NOTIFY_UPGRADE_DOWNLOAD_PROGRESS:
		g_progress = (int)(notify->value);
		action_input_user_event(ACTION_USER_EVENT_HCLINK_DOWNLOAD_PROGRESS);
		break;
	case HSVC_CAST_HCLINK_NOTIFY_UPGRADE_DOWNLOAD_FINISH:
		memcpy(&g_hclink_upg_notify, notify, sizeof(HsvcCastHclinkNotifyTopic));
		if (g_hclink_upg_notify.length) {
			strncpy(g_upg_save_file, notify->saveFile, sizeof(g_upg_save_file));
		}
		action_input_user_event(ACTION_USER_EVENT_HCLINK_DOWNLOAD_FINISH);
		break;
	default:
		break;
	}
}

static void subscribe_hclink_notify_topic(bool subscribe)
{
	Topic topic = TOPIC_HSVC_CAST_HCLINK_NOTIFY;
	Consumer c1 = { .identity = INVALID_IDENTITY, .Notify = cast_hclink_notify_callback };
	if (subscribe)
		SAMGR_SubscribeTopic(&topic, &c1);
	else
		SAMGR_UnsubscribeTopic(&topic, &c1);
}

static inline void __action_exit(void *flowState, lv_event_t * e)
{
	if (UPGRADE_TYPE_USB_MANUAL == g_upgrade_type ||
		UPGRADE_TYPE_HTTP_MANUAL == g_upgrade_type) {
		return action_replace_screen(SCREEN_ID_IDD_SETTING_SYSTEM, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (UPGRADE_TYPE_UM_APK == g_upgrade_type) {
		return action_replace_screen(SCREEN_ID_IDD_WIREDCAST, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (UPGRADE_TYPE_HCLINK == g_upgrade_type) {
		g_hclinkupg->UpgStop();
		return action_pop_screen(LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else {
		return action_replace_screen(SCREEN_ID_IDD_MAIN, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	}
}

static void __action_on_screen_load_main(const ScreenArgs &args, void *flowState, lv_event_t * e)
{
	g_bg_opacity = 255;
	int rc = -1;
	args.Pop("opacity", g_bg_opacity);
	args.Pop("upg_type", g_upgrade_type);

	init_display_items();

	subscribe_fota_notify_topic(true);

	if (!g_fota)
		g_fota = new HSVC::FotaApi();

	if (!g_netupg)
		g_netupg = new HSVC::NetUpgApi();

	if (!g_apkupg)
		g_apkupg = new HSVC::CastUmApi();

	if (!g_hclinkupg)
		g_hclinkupg = new HSVC::CastHclinkApi();

	if (UPGRADE_TYPE_USB_MANUAL == g_upgrade_type ||
		UPGRADE_TYPE_USB_AUTO == g_upgrade_type) {
		actions_set_key_disable(true);

		const char *msg = get_var_ids(get_var_idv_language_id(), TEXTS_IDS_UPGRADING_PLEASE_DO_NOT_POWER_OFF);
		set_var_idv_upgrade_text_msg(msg);

#ifdef BR2_PACKAGE_APPMANAGER
		char urlPathName[128] = { 0, };
		rc = g_fota->UpgradeUrlPathNameGet(urlPathName);
		if (0 == rc) {
			rc = actions_app_command_upgrade(urlPathName);
			if (0 == rc) {
				while(1);
					sleep(1);
			}
		}
#else
		rc = g_fota->UpgradeStart(NULL, 0);
#endif		

		if (rc) {
			msg = get_var_ids(get_var_idv_language_id(), TEXTS_IDS_UPGRADE_ERR);
			set_var_idv_top_text_msg(msg);
			action_msg_popup(WIDGET_ID_IDC_TOP_MSG, true, 2000);

			if (UPGRADE_TYPE_USB_MANUAL == g_upgrade_type) {
				return action_replace_screen(SCREEN_ID_IDD_SETTING_SYSTEM, LV_SCR_LOAD_ANIM_NONE, 0, 0);
			} else {
				return action_replace_screen(SCREEN_ID_IDD_MAIN, LV_SCR_LOAD_ANIM_NONE, 0, 0);
			}
		}

	} else if (UPGRADE_TYPE_HTTP_MANUAL == g_upgrade_type ||
		UPGRADE_TYPE_HTTP_AUTO == g_upgrade_type) {
		const char *msg = get_var_ids(get_var_idv_language_id(), TEXTS_IDS_NETWORK_UPGRADE_DOWNLOADING);
		set_var_idv_upgrade_text_msg(msg);

		subscribe_netupg_notify_topic(true);

#ifdef BR2_PACKAGE_APPMANAGER
		rc = g_netupg->NetUpgStart(HSVC_NETUPG_URL_REQ_TYPE_CONFIG, NULL, "/tmp/hcfota.bin");
#else
		rc = g_netupg->NetUpgStart(HSVC_NETUPG_URL_REQ_TYPE_CONFIG, NULL);
#endif		

		if (rc) {
			msg = get_var_ids(get_var_idv_language_id(), TEXTS_IDS_UPGRADE_ERR);
			set_var_idv_top_text_msg(msg);
			action_msg_popup(WIDGET_ID_IDC_TOP_MSG, true, 2000);

			if (UPGRADE_TYPE_HTTP_MANUAL == g_upgrade_type) {
				return action_replace_screen(SCREEN_ID_IDD_SETTING_SYSTEM, LV_SCR_LOAD_ANIM_NONE, 0, 0);
			} else {
				return action_replace_screen(SCREEN_ID_IDD_MAIN, LV_SCR_LOAD_ANIM_NONE, 0, 0);
			}
		}
	} else if (UPGRADE_TYPE_UM_APK == g_upgrade_type) {
		//actions_set_key_disable(true);
		const char *msg = get_var_ids(get_var_idv_language_id(), TEXTS_IDS_USB_UPGRADE_READING);
		set_var_idv_upgrade_text_msg(msg);

		subscribe_um_notify_topic(true);
#ifdef BR2_PACKAGE_APPMANAGER
		g_apkupg->ApkUpgStart("/tmp/hcfota.bin");
#else
		g_apkupg->ApkUpgStart(NULL);
#endif	
	} else if (UPGRADE_TYPE_HCLINK == g_upgrade_type) {
		//actions_set_key_disable(true);
		const char *msg = get_var_ids(get_var_idv_language_id(), TEXTS_IDS_NETWORK_UPGRADE_DOWNLOADING);
		set_var_idv_upgrade_text_msg(msg);

		subscribe_hclink_notify_topic(true);
#ifdef BR2_PACKAGE_APPMANAGER
		g_hclinkupg->UpgStart("/tmp/hcfota.bin");
#else
		g_hclinkupg->UpgStart(NULL);
#endif	
	}
}

void action_upgrade_on_screen_load(void *flowState, lv_event_t *e)
{
	action_exec_screen_load(__action_on_screen_load_main, flowState, e);
}

void action_upgrade_on_screen_unload(void *flowState, lv_event_t *e)
{
	subscribe_fota_notify_topic(false);

	if (UPGRADE_TYPE_HTTP_MANUAL == g_upgrade_type ||
		UPGRADE_TYPE_HTTP_AUTO == g_upgrade_type) {
		subscribe_netupg_notify_topic(false);
		g_netupg->NetUpgStop();
	} else if (UPGRADE_TYPE_UM_APK == g_upgrade_type) {
		subscribe_um_notify_topic(false);
	} else if (UPGRADE_TYPE_HCLINK == g_upgrade_type) {
		subscribe_hclink_notify_topic(false);
	}
	
	actions_set_key_disable(false);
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

static void ota_err_exit(void)
{}

void action_upgrade_on_key(void *flowState, lv_event_t *e)
{
	uint32_t key = action_key_event_get_key(e);

	if (key == HVK_ESCAPE || key == ACTION_USER_EVENT_UM_PREPARE_STOP || key == ACTION_USER_EVENT_HCLINK_PREPARE_STOP) {
		__action_exit(flowState, e);
	} else if (key == ACTION_USER_EVENT_FOTA_DOWNLOAD_PROGRESS) {

	} else if (key == ACTION_USER_EVENT_FOTA_UPGRADE_PROGRESS) {
		if (100 == g_progress) {
			if (UPGRADE_TYPE_USB_MANUAL == g_upgrade_type ||
				UPGRADE_TYPE_USB_AUTO == g_upgrade_type) {
				const char *msg = get_var_ids(get_var_idv_language_id(),
					TEXTS_IDS_UPGRADE_SUCCESSFUL_PLUGOUT_U_DISK_THEN_REBOOT);
				set_var_idv_upgrade_text_msg(msg);
			} else {
				const char *msg = get_var_ids(get_var_idv_language_id(),
					TEXTS_IDS_UPGRADE_SUCCESSFUL_REBOOT_NOW);
				set_var_idv_upgrade_text_msg(msg);
			}

			lv_timer_t *timer = lv_timer_create(__action_ota_timer_cb, 2000, NULL);
			lv_timer_set_repeat_count(timer, 1);
		}
		set_var_idv_upgrade_progress(g_progress);
	} else if (key == ACTION_USER_EVENT_NET_DOWNLOAD_PROGRESS) {
		set_var_idv_upgrade_progress(g_progress);
	} else if (key == ACTION_USER_EVENT_NETWORK_ERR) {
		const char *msg = get_var_ids(get_var_idv_language_id(),
			TEXTS_IDS_UPGRADE_ERR);
		set_var_idv_upgrade_text_msg(msg);
	} else if (key == ACTION_USER_EVENT_CONFIG_ERR) {
		const char *msg = get_var_ids(get_var_idv_language_id(),
			TEXTS_IDS_UPGRADE_ERR);
		set_var_idv_upgrade_text_msg(msg);
	} else if (key == ACTION_USER_EVENT_VERSION_IS_OLD) {
		const char *msg = get_var_ids(get_var_idv_language_id(),
			TEXTS_IDS_SOFTWARE_VERSION_IS_NEW_DO_NOT_NEED_UPGRADE);
		set_var_idv_upgrade_text_msg(msg);
	} else if (key == ACTION_USER_EVENT_PRODUCT_ID_MISMATCH) {
		const char *msg = get_var_ids(get_var_idv_language_id(),
			TEXTS_IDS_UPGRADE_PRODUCT_NUMBER_ERR);
		set_var_idv_upgrade_text_msg(msg);
	} else if (key == ACTION_USER_EVENT_SERVER_FAIL) {
		const char *msg = get_var_ids(get_var_idv_language_id(),
			TEXTS_IDS_UPGRADE_ERR);
		set_var_idv_upgrade_text_msg(msg);
	} else if (key == ACTION_USER_EVENT_USER_STOP_DOWNLOAD) {
		const char *msg = get_var_ids(get_var_idv_language_id(),
			TEXTS_IDS_UPGRADE_ERR);
		set_var_idv_upgrade_text_msg(msg);
	} else if (key == ACTION_USER_EVENT_NET_DOWNLOAD_FINISH){
		actions_set_key_disable(true);

		int rc = -1;
		const char *msg = get_var_ids(get_var_idv_language_id(), TEXTS_IDS_UPGRADING_PLEASE_DO_NOT_POWER_OFF);
		set_var_idv_upgrade_text_msg(msg);

		if (g_upg_notify.saveBuff.data && g_upg_notify.saveBuff.size) {
			rc = g_fota->UpgradeCheck(g_upg_notify.saveBuff.data, g_upg_notify.saveBuff.size,0);
			if (0 == rc) {
				rc = g_fota->UpgradeStart(g_upg_notify.saveBuff.data, g_upg_notify.saveBuff.size, 0);
			}
		}
		else if (g_upg_notify.length) {
			rc = g_fota->UpgradeCheck(g_upg_save_file, 0);
			if (0 == rc) {
	#ifdef BR2_PACKAGE_APPMANAGER
				rc = actions_app_command_upgrade(g_upg_save_file);
	#else				
				rc = g_fota->UpgradeStart(g_upg_save_file, 0);
	#endif
			}
		}
		if (rc) {
			__action_show_ota_err(rc);
			if (UPGRADE_TYPE_HTTP_MANUAL == g_upgrade_type) {
				return action_replace_screen(SCREEN_ID_IDD_SETTING_SYSTEM, LV_SCR_LOAD_ANIM_NONE, 0, 0);
			} else {
				return action_replace_screen(SCREEN_ID_IDD_MAIN, LV_SCR_LOAD_ANIM_NONE, 0, 0);
			}

		} 
	} else if ((key == ACTION_USER_EVENT_UM_DOWNLOAD_PROGRESS) || (key == ACTION_USER_EVENT_HCLINK_DOWNLOAD_PROGRESS)) {
		if (100 == g_progress) {
			actions_set_key_disable(true);
			const char *msg = get_var_ids(get_var_idv_language_id(),
				TEXTS_IDS_UPGRADING_PLEASE_DO_NOT_POWER_OFF);
			set_var_idv_upgrade_text_msg(msg);
		}
		set_var_idv_upgrade_progress(g_progress);
	} else if (key == ACTION_USER_EVENT_UM_STOP_UPGRADE) {
		actions_set_key_disable(false);
		return action_replace_screen(SCREEN_ID_IDD_WIREDCAST, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (key == ACTION_USER_EVENT_AUM_UPLOAD_DATA_FINISH) {
		int rc = -1;
		const char *msg = get_var_ids(get_var_idv_language_id(), TEXTS_IDS_UPGRADING_PLEASE_DO_NOT_POWER_OFF);
		set_var_idv_upgrade_text_msg(msg);
		if (g_aum_upg_notify.saveBuff.data && g_aum_upg_notify.saveBuff.size) {
			rc = g_fota->UpgradeCheck(g_aum_upg_notify.saveBuff.data, g_aum_upg_notify.saveBuff.size,0);
			if (0 == rc) {
				rc = g_fota->UpgradeStart(g_aum_upg_notify.saveBuff.data, g_aum_upg_notify.saveBuff.size, 0);
			}
		}
		else if (g_aum_upg_notify.length) {
			rc = g_fota->UpgradeCheck(g_upg_save_file, 0);
			if (0 == rc) {
			#ifdef BR2_PACKAGE_APPMANAGER
				rc = actions_app_command_upgrade(g_upg_save_file);
			#else				
				rc = g_fota->UpgradeStart(g_upg_save_file, 0);
			#endif
			}
		}

		if (rc) {
			__action_show_ota_err(rc);
			g_apkupg->ApkUpgStop();
			__action_exit(flowState, e);
		} 

	} else if (key == ACTION_USER_EVENT_HCLINK_DOWNLOAD_FINISH) {
		int rc = -1;
		const char *msg = get_var_ids(get_var_idv_language_id(), TEXTS_IDS_UPGRADING_PLEASE_DO_NOT_POWER_OFF);
		set_var_idv_upgrade_text_msg(msg);
		if (g_hclink_upg_notify.saveBuff.data && g_hclink_upg_notify.saveBuff.size) {
			rc = g_fota->UpgradeCheck(g_hclink_upg_notify.saveBuff.data, g_hclink_upg_notify.saveBuff.size,0);
			if (0 == rc) {
				rc = g_fota->UpgradeStart(g_hclink_upg_notify.saveBuff.data, g_hclink_upg_notify.saveBuff.size, 0);
			}
		}
		else if (g_hclink_upg_notify.length) {
			rc = g_fota->UpgradeCheck(g_upg_save_file, 0);
			if (0 == rc) {
			#ifdef BR2_PACKAGE_APPMANAGER
				rc = actions_app_command_upgrade(g_upg_save_file);
			#else				
				rc = g_fota->UpgradeStart(g_upg_save_file, 0);
			#endif
			}
		}

		if (rc) {
			__action_show_ota_err(rc);
			__action_exit(flowState, e);
		} 

	}

}

void action_upgrade_on_click(void *flowState, lv_event_t *e)
{
	int id = FLOW_USER_DATA_ID(e->user_data);

	if (id == WIDGET_ID_IDC_UPGRADE_BACK) {
		__action_exit(flowState, e);
	}
}
#else
void action_upgrade_on_click(void *flowState, lv_event_t * e) { }
void action_upgrade_on_key(void *flowState, lv_event_t * e) { }
void action_upgrade_on_screen_load(void *flowState, lv_event_t * e) { }
void action_upgrade_on_screen_unload(void *flowState, lv_event_t * e) { }
#endif
