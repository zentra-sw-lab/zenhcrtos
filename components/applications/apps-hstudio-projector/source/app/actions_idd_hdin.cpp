#include "screens.h"
#include "actions.h"
#ifdef CONFIG_ENABLE_SCREEN_ID_IDD_HDIN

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

#define ACTION_USER_EVENT_UPDATE_PLUGIN_STATUS                ACTION_USER_EVENT(SCREEN_ID_IDD_HDIN, 0)

static int x_dir = 1;
static int y_dir = 1;
static lv_group_t *g_group;
static lv_timer_t *g_bar_timer;
static lv_timer_t *g_signal_timer;
static int32_t g_hdin_session_id = INVALID_SESSION_ID;
static int g_plugIn = 0;
static HSVC::HdmiRxApi *g_hdin = nullptr;
static int32_t g_hdin_objs[] = {
	WIDGET_ID_IDD_HDIN,
};

static HsvcHdmiRxStatus g_hdmi_rx_status = {0,};

static void init_display_items(void)
{
	if (!g_group)
		g_group = action_lv_group_create(g_hdin_objs, ACTION_ARRAY_SIZE(g_hdin_objs));
	action_input_set_group(g_group);
}

static void timer_check_signal(lv_timer_t *timer)
{
	if (lv_obj_has_flag(action_get_obj(WIDGET_ID_IDC_HDIN_NO_SIGNAL), LV_OBJ_FLAG_HIDDEN))
		lv_obj_clear_flag(action_get_obj(WIDGET_ID_IDC_HDIN_NO_SIGNAL), LV_OBJ_FLAG_HIDDEN);

	static int max_h = lv_disp_get_ver_res(lv_disp_get_default()) - lv_obj_get_height(action_get_obj(WIDGET_ID_IDC_HDIN_NO_SIGNAL));
	static int max_w = lv_disp_get_hor_res(lv_disp_get_default()) - lv_obj_get_width(action_get_obj(WIDGET_ID_IDC_HDIN_NO_SIGNAL));
	lv_coord_t p_x = lv_obj_get_x(action_get_obj(WIDGET_ID_IDC_HDIN_NO_SIGNAL));
	lv_coord_t p_y = lv_obj_get_y(action_get_obj(WIDGET_ID_IDC_HDIN_NO_SIGNAL));

	p_x += x_dir * 20;
	p_y += y_dir * 10;

	if (p_x >= max_w || p_x <= 0) {
		x_dir = -x_dir;
		p_x = (p_x > max_w) ? max_w : (p_x < 0 ? 0 : p_x);
	}
	if (p_y >= max_h || p_y <= 0) {
		y_dir = -y_dir;
		p_y = (p_y > max_h) ? max_h : (p_y < 0 ? 0 : p_y);
	}

	lv_obj_set_pos(action_get_obj(WIDGET_ID_IDC_HDIN_NO_SIGNAL), p_x, p_y);
}

static void timer_bar(lv_timer_t *timer)
{
	g_bar_timer = NULL;
	lv_obj_add_flag(action_get_obj(WIDGET_ID_IDC_HDIN_BAR), LV_OBJ_FLAG_HIDDEN);
	if (!g_signal_timer) {
 		g_signal_timer = lv_timer_create(timer_check_signal, 1000, NULL);
		lv_timer_set_repeat_count(g_signal_timer, -1);
		lv_timer_reset(g_signal_timer);
	}
	lv_obj_clear_flag(action_get_obj(WIDGET_ID_IDC_HDIN_NO_SIGNAL), LV_OBJ_FLAG_HIDDEN);
}

static void hdin_show_no_signal(bool show)
{
	int i;
	int transp;
	lv_obj_t *obj;

	if (show)
		transp = LV_OPA_100;
	else
		transp = LV_OPA_TRANSP;

	lv_obj_set_style_bg_opa(action_get_obj(WIDGET_ID_IDD_HDIN), transp, LV_PART_MAIN);
	obj = action_get_obj(WIDGET_ID_IDC_HDIN_NO_SIGNAL);
	lv_obj_set_style_bg_opa(obj, transp, LV_PART_MAIN);
	lv_obj_set_style_border_opa(obj, transp, LV_PART_MAIN);
	for (i = 0; i < (int)obj->spec_attr->child_cnt; i++) {
		if (obj->spec_attr->children[i]) {
			lv_obj_set_style_bg_opa(obj->spec_attr->children[i], transp, LV_PART_MAIN);
			lv_obj_set_style_text_opa(obj->spec_attr->children[i], transp, LV_PART_MAIN);
		}
	}
}

static void hdin_screen_start(void)
{
	lv_obj_clear_flag(action_get_obj(WIDGET_ID_IDC_HDIN_BAR), LV_OBJ_FLAG_HIDDEN);
	lv_obj_add_flag(action_get_obj(WIDGET_ID_IDC_HDIN_NO_SIGNAL), LV_OBJ_FLAG_HIDDEN);
	lv_obj_set_pos(action_get_obj(WIDGET_ID_IDC_HDIN_NO_SIGNAL), 0, 0);
	if (!g_bar_timer) {
 		g_bar_timer = lv_timer_create(timer_bar, 3000, NULL);
		lv_timer_set_repeat_count(g_bar_timer, 1);
		lv_timer_reset(g_bar_timer);
	}
	if (g_plugIn)
		hdin_show_no_signal(false);
	else
		hdin_show_no_signal(true);

}

static void hdin_notify_callback(Consumer *consumer, const Topic *topic, const Request *request)
{
	HsvcHdmiRxNotifyTopic *notify = (HsvcHdmiRxNotifyTopic *)request->data;
	(void)consumer;
	(void)topic;

	switch (notify->notifyType) {
	case HSVC_HDMIRX_NOTIFY_STATUS_PLUGIN:
		g_plugIn = 1;
		action_input_user_event(ACTION_USER_EVENT_UPDATE_PLUGIN_STATUS);
		break;
	case HSVC_HDMIRX_NOTIFY_STATUS_PLUGOUT:
		g_plugIn = 0;
		action_input_user_event(ACTION_USER_EVENT_UPDATE_PLUGIN_STATUS);
		break;
	default:
		break;
	}
}

static void subscribe_hdin_notify_topic(bool subscribe)
{
	Topic topic = TOPIC_HSVC_HDMIRX_NOTIFY;
	Consumer c1 = { .identity = INVALID_IDENTITY, .Notify = hdin_notify_callback };
	if (subscribe)
		SAMGR_SubscribeTopic(&topic, &c1);
	else
		SAMGR_UnsubscribeTopic(&topic, &c1);
}

static void on_close_hdin_session(int32_t sessionId, void *cookie)
{
	(void)sessionId;
	(void)cookie;

	g_hdin_session_id = INVALID_SESSION_ID;
	subscribe_hdin_notify_topic(false);
	/* resume autosleep timer when no longer play */
	action_operate_public_timer(PUBLIC_TIMER_AUTO_SLEEP, lv_timer_resume);
}

static void __action_on_screen_load_main(const ScreenArgs &args, void *flowState, lv_event_t * e)
{
	int hdmiSwitchPort = -1;
	args.Pop("hdin-port", hdmiSwitchPort);
	printf("hdmiSwitchPort=%d\n", hdmiSwitchPort);

	if (!g_hdin) {
		g_hdin = new HSVC::HdmiRxApi();
		if (!g_hdin->IsServiceValid())
			printf("Error: HDMI rx service is not exist!\n");
	}

	init_display_items();
	hdin_screen_start();

	if (g_hdin_session_id == INVALID_SESSION_ID) {
		g_hdin_session_id = SAMGR_CreateSession("hdin");
		action_register_session(g_hdin_session_id);
		Binder binder = { on_close_hdin_session, NULL };
		SAMGR_AddSessionBinder(g_hdin_session_id, &binder, NULL);

		subscribe_hdin_notify_topic(true);

		g_hdin->OpenSession(g_hdin_session_id);

		HsvcHdmiRxInitArgs init_args;
		::memset(&init_args, 0, sizeof(HsvcHdmiRxInitArgs));
		init_args.hdmiSwitchPort = hdmiSwitchPort;
		HsvcHdmiRxInitArgs &start_args = init_args;

		g_hdin->Start(start_args);

		/* pause autosleep timer when play */
		action_operate_public_timer(PUBLIC_TIMER_AUTO_SLEEP, lv_timer_pause);
	}

	g_hdin->GetStatus(g_hdmi_rx_status);

	if ( (g_hdmi_rx_status.switchType != HSVC_HDMIRX_SWITCH_TYPE_NONE) &&
		(g_hdmi_rx_status.hdmiRxPort != hdmiSwitchPort) &&
		(hdmiSwitchPort != -1))
	{
		//In hdmi rx switch mode, while change port, stop hdmi rx first, the start hdmi rx again.
		g_hdin->Stop();

		HsvcHdmiRxInitArgs init_args;
		::memset(&init_args, 0, sizeof(HsvcHdmiRxInitArgs));
		init_args.hdmiSwitchPort = hdmiSwitchPort;
		HsvcHdmiRxInitArgs &start_args = init_args;
		g_hdin->Start(start_args);

		//restart hdmi rx, plug in status is 0
		g_plugIn = 0;
		action_input_user_event(ACTION_USER_EVENT_UPDATE_PLUGIN_STATUS);
	} else {
		//This case, do not need restar hdmirx.
		if (0 == g_hdmi_rx_status.plugIn || HSVC_HDMIRX_STATUS_STOP == g_hdmi_rx_status.playStatus) {
			g_plugIn = 0;
			action_input_user_event(ACTION_USER_EVENT_UPDATE_PLUGIN_STATUS);
		} else {
			g_plugIn = 1;
			action_input_user_event(ACTION_USER_EVENT_UPDATE_PLUGIN_STATUS);
		}
	}
}

void action_hdin_on_screen_load(void *flowState, lv_event_t * e)
{
	action_exec_screen_load(__action_on_screen_load_main, flowState, e);
}

void action_hdin_on_key(void *flowState, lv_event_t * e)
{
	uint32_t key = action_key_event_get_key(e);

	if (key == HVK_ESCAPE) {
		if (g_hdin->CecIsActive()) {
			g_hdin->CecKeyExit();
		} else {
			return action_push_screen(SCREEN_ID_IDD_MAIN, LV_SCR_LOAD_ANIM_NONE, 0, 0);
		}
	} else if (key == HVK_EPG) {
		action_transfer_session_all(SCREEN_ID_IDD_SETTING_VIDEO);
		action_set_screen_load_args(SCREEN_ID_IDD_SETTING_VIDEO, ScreenArgs("opacity", 100));
		return action_push_screen(SCREEN_ID_IDD_SETTING_VIDEO, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (key == HVK_GREEN) {
		action_transfer_session_all(SCREEN_ID_IDD_SETTING_KEYSTONE);
		action_set_screen_load_args(SCREEN_ID_IDD_SETTING_KEYSTONE, ScreenArgs("opacity", 100));
		return action_push_screen(SCREEN_ID_IDD_SETTING_KEYSTONE, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (key == HVK_MENU) {
		action_transfer_session_all(SCREEN_ID_IDD_SOURCE);
		return action_push_screen(SCREEN_ID_IDD_SOURCE, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (key == ACTION_USER_EVENT_UPDATE_PLUGIN_STATUS) {
		if (g_plugIn)
			hdin_show_no_signal(false);
		else
			hdin_show_no_signal(true);
	} else if (key == HVK_V_UP) {
		if (g_hdmi_rx_status.switchType == HSVC_HDMIRX_SWITCH_TYPE_NONE
				&& g_hdin->CecIsActive()) {
			g_hdin->CecKeyVolUP();
		}
	} else if (key == HVK_V_DOWN) {
		if (g_hdmi_rx_status.switchType == HSVC_HDMIRX_SWITCH_TYPE_NONE
				&& g_hdin->CecIsActive()) {
			g_hdin->CecKeyVolDown();
		}
	} else if (key == HVK_MUTE) {
		if (g_hdmi_rx_status.switchType == HSVC_HDMIRX_SWITCH_TYPE_NONE
				&& g_hdin->CecIsActive()) {
			g_hdin->CecKeyMute();
		}
	} else if (key == HVK_UP) {
		if (g_hdin->CecIsActive())
			g_hdin->CecKeyUp();
	} else if (key == HVK_DOWN) {
		if (g_hdin->CecIsActive())
			g_hdin->CecKeyDown();
	} else if (key == HVK_LEFT) {
		if (g_hdin->CecIsActive())
			g_hdin->CecKeyLeft();
	} else if (key == HVK_RIGHT) {
		if (g_hdin->CecIsActive())
			g_hdin->CecKeyRight();
	} else if (key == HVK_ENTER) {
		if (g_hdin->CecIsActive())
			g_hdin->CecKeyEnter();
	}
}

void action_hdin_on_click(void *flowState, lv_event_t * e)
{
	int id = FLOW_USER_DATA_ID(e->user_data);

	if (id == WIDGET_ID_IDC_HDIN_BACK)
		return action_push_screen(SCREEN_ID_IDD_MAIN, LV_SCR_LOAD_ANIM_NONE, 0, 0);
}

void action_hdin_on_screen_unload(void *flowState, lv_event_t * e)
{
	if (g_bar_timer) {
		lv_timer_del(g_bar_timer);
		g_bar_timer = NULL;
	}
	if (g_signal_timer) {
		lv_timer_del(g_signal_timer);
		g_signal_timer = NULL;
	}
}
#else
void action_hdin_on_click(void *flowState, lv_event_t * e) { }
void action_hdin_on_key(void *flowState, lv_event_t * e) { }
void action_hdin_on_screen_load(void *flowState, lv_event_t * e) { }
void action_hdin_on_screen_unload(void *flowState, lv_event_t * e) { }
#endif
