#include "screens.h"
#include "actions.h"
#ifdef CONFIG_ENABLE_SCREEN_ID_IDD_WIREDCAST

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
#include "actions_public_resource_id.h"


#define ACTION_USER_EVENT_UM_START                       ACTION_USER_EVENT(SCREEN_ID_IDD_WIREDCAST, 0)
#define ACTION_USER_EVENT_UM_STOP                        ACTION_USER_EVENT(SCREEN_ID_IDD_WIREDCAST, 1)
#define ACTION_USER_EVENT_UM_NO_DATA                     ACTION_USER_EVENT(SCREEN_ID_IDD_WIREDCAST, 2)
#define ACTION_USER_EVENT_UM_DISCONNECTED                ACTION_USER_EVENT(SCREEN_ID_IDD_WIREDCAST, 3)
#define ACTION_USER_EVENT_UM_COPYRIGHT_PROTECTION        ACTION_USER_EVENT(SCREEN_ID_IDD_WIREDCAST, 4)
#define ACTION_USER_EVENT_UM_START_UPGRADE               ACTION_USER_EVENT(SCREEN_ID_IDD_WIREDCAST, 5)
#define ACTION_USER_EVENT_UM_SCREEN_LOCK                 ACTION_USER_EVENT(SCREEN_ID_IDD_WIREDCAST, 6)
#define ACTION_USER_EVENT_UM_SCREEN_UNLOCK               ACTION_USER_EVENT(SCREEN_ID_IDD_WIREDCAST, 7)

#ifdef __linux__
#define CAST_UM_APK_CONIG_URL	("http://172.16.12.81:80/hccast/linux/%s/hcprojector/HCFOTA.json")
#else
#define CAST_UM_APK_CONIG_URL	("http://172.16.12.81:80/hccast/rtos/%s/hcprojector/HCFOTA.json")
#endif

static lv_group_t *g_group;
static int32_t g_wiredcast_objs[] = {
	WIDGET_ID_IDD_WIREDCAST,
};

typedef enum {
	CAST_NONE = 0,
	CAST_UM,
} p2p_type;

static int g_cast_type = 0;
static bool g_skip_aum_restart_on_load = false;
static lv_timer_t *g_back_timer;
static HSVC::CastUmApi *g_cast_um = nullptr;
static HSVC::CastPropertyApi *g_setting_cast = nullptr;
static HSVC::SystemPropertyApi *g_sys_prop = nullptr;
static HSVC::CastHidApi *g_cast_hid = nullptr;
static int32_t g_cast_um_session_id = INVALID_SESSION_ID;
static idv_struct_wiredcast_infoValue g_wiredcast_info;
static char g_product_id[16] = {0};
static unsigned int g_fw_version = 0;

static void timer_hide_back(lv_timer_t *timer);

static void init_display_items(void)
{
	if (!g_group)
		g_group = action_lv_group_create(g_wiredcast_objs, ACTION_ARRAY_SIZE(g_wiredcast_objs));
	action_input_set_group(g_group);
}

static void cast_um_trigger_start_play(void)
{
	g_cast_um->TrigerStartPlay();
	printf("%s()\r\n", __func__);
}

static void cast_um_trigger_stop_play(void)
{
	g_cast_um->TrigerStopPlay();
	printf("%s()\r\n", __func__);
}

static void cast_um_stop_playing(void)
{
	g_cast_um->Stop();
	printf("%s()\r\n", __func__);
}

static void hide_back(bool hidden)
{
	if (hidden) {
		if (g_back_timer)
			lv_timer_pause(g_back_timer);
		flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_WIREDCAST_BACK, true);
	} else {
		if (g_back_timer == NULL) {
			g_back_timer = lv_timer_create(timer_hide_back, 5000, NULL);
			lv_timer_set_repeat_count(g_back_timer, -1);
			lv_timer_reset(g_back_timer);
		}
		lv_timer_reset(g_back_timer);
		lv_timer_resume(g_back_timer);
		flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_WIREDCAST_BACK, false);
	}
}

static void timer_hide_back(lv_timer_t *timer)
{
	hide_back(true);
}

static void cast_um_set_rotate(void)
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

static void cast_um_notify_callback(Consumer *consumer, const Topic *topic, const Request *request)
{
	HsvcCastUmNotifyTopic *notify = (HsvcCastUmNotifyTopic *)request->data;
	(void)consumer;
	(void)topic;

	printf("%s() %d %d\n", __func__, __LINE__, notify->notifyType);
	switch (notify->notifyType) {
	case HSVC_CAST_UM_NOTIFY_IUM_PREPARE_START:
	case HSVC_CAST_UM_NOTIFY_AUM_PREPARE_START:
		action_input_user_event_force(ACTION_USER_EVENT_UM_START);
		break;
	case HSVC_CAST_UM_NOTIFY_IUM_PREPARE_STOP:
	case HSVC_CAST_UM_NOTIFY_AUM_PREPARE_STOP:
		action_input_user_event_force(ACTION_USER_EVENT_UM_STOP);
		break;
	case HSVC_CAST_UM_NOTIFY_IUM_NO_DATA:
		action_input_user_event_force(ACTION_USER_EVENT_UM_NO_DATA);
		break;
	case HSVC_CAST_UM_NOTIFY_IUM_DISCONNECTED:
	case HSVC_CAST_UM_NOTIFY_AUM_DISCONNECTED:
		action_input_user_event_force(ACTION_USER_EVENT_UM_DISCONNECTED);
		break;
	case HSVC_CAST_UM_NOTIFY_IUM_COPYRIGHT_PROTECTION:
		action_input_user_event_force(ACTION_USER_EVENT_UM_COPYRIGHT_PROTECTION);
		break;
	case HSVC_CAST_UM_NOTIFY_AUM_START_UPGRADE:
		action_input_user_event_force(ACTION_USER_EVENT_UM_START_UPGRADE);
		break;
	case HSVC_CAST_UM_NOTIFY_AUM_SCREEN_LOCK:
		action_input_user_event_force(ACTION_USER_EVENT_UM_SCREEN_LOCK);
		break;
	case HSVC_CAST_UM_NOTIFY_AUM_SCREEN_UNLOCK:
		action_input_user_event_force(ACTION_USER_EVENT_UM_SCREEN_UNLOCK);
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

static void on_close_cast_um_session(int32_t sessionId, void *cookie)
{
	(void)sessionId;
	(void)cookie;

	g_cast_um_session_id = INVALID_SESSION_ID;
	subscribe_um_notify_topic(false);
	/* resume autosleep timer when no longer play */
	action_operate_public_timer(PUBLIC_TIMER_AUTO_SLEEP, lv_timer_resume);
}

static void __action_on_screen_load_main(const ScreenArgs &args, void *flowState, lv_event_t * e)
{
	init_display_items();

	g_wiredcast_info = flow::getGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_WIREDCAST_INFO);
	g_wiredcast_info.wiredcast_hide(false);

	if (!g_setting_cast) {
		g_setting_cast = new HSVC::CastPropertyApi();
	}

	if (!g_sys_prop) {
		g_sys_prop = new HSVC::SystemPropertyApi();

		g_fw_version = g_sys_prop->GetSystemFirmwareVersion();
		std::vector<char> product_id;
		g_sys_prop->GetSystemProductId(product_id);
		memcpy(g_product_id, product_id.data(),
			product_id.size() < sizeof(g_product_id) ?
			product_id.size() : sizeof(g_product_id));
	}
	
	if (g_cast_um_session_id == INVALID_SESSION_ID) {
		g_cast_um_session_id = SAMGR_CreateSession("CastUm");
		action_register_session(g_cast_um_session_id);
		subscribe_um_notify_topic(true);
		Binder binder = { on_close_cast_um_session, NULL };
		SAMGR_AddSessionBinder(g_cast_um_session_id, &binder, NULL);

		if (!g_cast_um)
			g_cast_um = new HSVC::CastUmApi();
		if (g_cast_um->IsServiceValid()) {
			HsvcCastUmSetAumArgsReq req;
			HsvcCastUmSetAumArgsReq &args = req;
			HsvcCastUmGetAumArgsResp resp;
			HsvcCastUmGetAumArgsResp &resp_args = resp;
			req.firmwareVer = g_fw_version;
			strncpy(req.productId, g_product_id, sizeof(req.productId));
			snprintf(req.apkConfigUrl, sizeof(req.apkConfigUrl), CAST_UM_APK_CONIG_URL, g_product_id);

			g_cast_um->OpenSession(g_cast_um_session_id);
			g_cast_um->StartIumService();
			g_cast_um->SetAumArgs(args);
			g_cast_um->GetAumArgs(resp_args);
			g_cast_um->StartAumService();
			set_var_idv_wiredcast_apk_package(resp.apkPackageUrl);
		}
		/* pause autosleep timer when play */
		action_operate_public_timer(PUBLIC_TIMER_AUTO_SLEEP, lv_timer_pause);
	} else {
		if (g_skip_aum_restart_on_load) {
			g_skip_aum_restart_on_load = false;
			g_wiredcast_info.wiredcast_hide(true);
			return;
		}
		g_cast_um->StopAumService();
		g_cast_um->StartAumService();
	}
}

void action_wiredcast_on_screen_load(void *flowState, lv_event_t * e)
{
	action_exec_screen_load(__action_on_screen_load_main, flowState, e);
}

void action_wiredcast_on_key(void *flowState, lv_event_t * e)
{
	uint32_t key = action_key_event_get_key(e);
	if (key == HVK_ESCAPE) {
		if (g_cast_type == CAST_NONE) {
			action_push_screen(SCREEN_ID_IDD_MAIN, LV_SCR_LOAD_ANIM_NONE, 0, 0);
		} else if (g_cast_type == CAST_UM) {
			cast_um_stop_playing();
		}
	} else if (key == HVK_ENTER) {
		if (g_cast_type == CAST_UM)
			cast_um_set_rotate();
	} else if (key == HVK_EPG) {
		action_transfer_session(g_cast_um_session_id, SCREEN_ID_IDD_SETTING_VIDEO);
		action_set_screen_load_args(SCREEN_ID_IDD_SETTING_VIDEO, ScreenArgs("opacity", 100));
		g_skip_aum_restart_on_load = true;
		return action_push_screen(SCREEN_ID_IDD_SETTING_VIDEO, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (key == HVK_GREEN) {
		if (g_cast_type == CAST_NONE) {
			action_transfer_session(g_cast_um_session_id, SCREEN_ID_IDD_SETTING_KEYSTONE);
			return action_push_screen(SCREEN_ID_IDD_SETTING_KEYSTONE, LV_SCR_LOAD_ANIM_NONE, 0, 0);
		}
	} else if (key == HVK_MENU) {
		if (g_cast_type == CAST_NONE) {
			action_transfer_session(g_cast_um_session_id, SCREEN_ID_IDD_SOURCE);
			return action_push_screen(SCREEN_ID_IDD_SOURCE, LV_SCR_LOAD_ANIM_NONE, 0, 0);
		}
	} else if (key == ACTION_USER_EVENT_UM_START) {
		hide_back(false);
		g_cast_type = CAST_UM;
		cast_um_trigger_start_play();
		g_wiredcast_info.wiredcast_hide(true);
	} else if (key == ACTION_USER_EVENT_UM_STOP) {
		cast_um_trigger_stop_play();
		g_wiredcast_info.wiredcast_hide(false);
		g_cast_type = CAST_NONE;
		hide_back(true);
		flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_WIREDCAST_BACK, false);
	} else if (key == ACTION_USER_EVENT_UM_NO_DATA) {
		const char *msg = get_var_ids(get_var_idv_language_id(), TEXTS_IDS_IUSB_NO_DATA);
		set_var_idv_top_text_msg(msg);
		action_msg_popup(WIDGET_ID_IDC_TOP_MSG, true, 0);
	} else if (key == ACTION_USER_EVENT_UM_DISCONNECTED) {
		action_msg_popup(WIDGET_ID_IDC_TOP_MSG, false, 0);
	} else if (key == ACTION_USER_EVENT_UM_COPYRIGHT_PROTECTION) {
		const char *msg = get_var_ids(get_var_idv_language_id(), TEXTS_IDS_COPYRIGHT_LIMITED);
		set_var_idv_top_text_msg(msg);
		action_msg_popup(WIDGET_ID_IDC_TOP_MSG, true, 3000);
	} else if (key == ACTION_USER_EVENT_UM_SCREEN_LOCK) {
		const char *msg = get_var_ids(get_var_idv_language_id(), TEXTS_IDS_CAST_SCREEN_UNLOCK);
		set_var_idv_top_text_msg(msg);
		action_msg_popup(WIDGET_ID_IDC_TOP_MSG, true, 0);
	} else if (key == ACTION_USER_EVENT_UM_SCREEN_UNLOCK) {
		action_msg_popup(WIDGET_ID_IDC_TOP_MSG, false, 0);
	} else if (key == ACTION_USER_EVENT_UM_START_UPGRADE) {
		action_transfer_session_all(SCREEN_ID_IDD_UPGRADE);
		ScreenArgs args;
		args.Push("upg_type", 4); //0: usb manual upgrade; 1: usb auto upgrade; 2: http manual upgrade; 3:http auto upgrade 4:um apk upgrade
		action_set_screen_load_args(SCREEN_ID_IDD_UPGRADE, args);
		return action_push_screen(SCREEN_ID_IDD_UPGRADE, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	}
}

void action_wiredcast_on_click(void *flowState, lv_event_t * e)
{
	int id = FLOW_USER_DATA_ID(e->user_data);
	if (g_cast_type == CAST_NONE) {
		if (id == WIDGET_ID_IDC_WIREDCAST_BACK) {
			return action_push_screen(SCREEN_ID_IDD_MAIN, LV_SCR_LOAD_ANIM_NONE, 0, 0);
		}
	} else if (g_cast_type == CAST_UM) {
		hide_back(false);
		if (id == WIDGET_ID_IDC_WIREDCAST_BACK) {
			cast_um_stop_playing();
		}
	}
}

void action_wiredcast_on_screen_unload(void *flowState, lv_event_t * e)
{
	if (g_back_timer) {
		lv_timer_del(g_back_timer);
		g_back_timer = NULL;
	}
}
#else
void action_wiredcast_on_click(void *flowState, lv_event_t * e) { }
void action_wiredcast_on_key(void *flowState, lv_event_t * e) { }
void action_wiredcast_on_screen_load(void *flowState, lv_event_t * e) { }
void action_wiredcast_on_screen_unload(void *flowState, lv_event_t * e) { }
#endif
