#include "screens.h"
#include "actions.h"
#ifdef CONFIG_ENABLE_SCREEN_ID_IDD_FACTORY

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
#include "actions_public.hpp"

#define ACTION_USER_EVENT_CVBSRX_TRAINING_OK               ACTION_USER_EVENT(SCREEN_ID_IDD_FACTORY, 0)
#define ACTION_USER_EVENT_CVBSRX_TRAINING_FAIL             ACTION_USER_EVENT(SCREEN_ID_IDD_FACTORY, 1)
#define ACTION_USER_EVENT_CVBSRX_TRAINING_START            ACTION_USER_EVENT(SCREEN_ID_IDD_FACTORY, 2)

static lv_group_t *g_group;
static int g_cvgsAef = 0;
static HSVC::DisplayPropertyApi *g_display_prop_api = nullptr;
static int32_t g_factory_objs[] = {
    WIDGET_ID_IDC_FACTORY_FULL_COLOR_DISPLAY,
    WIDGET_ID_IDC_FACTORY_IMAGE_SET,
    WIDGET_ID_IDC_FACTORY_ENABLE_PQ,
    WIDGET_ID_IDC_FACTORY_DYNAMIC_CONTRAST,
    WIDGET_ID_IDC_FACTORY_CVBS_AEF,
    WIDGET_ID_IDC_FACTORY_HW_INFO,
    WIDGET_ID_IDC_FACTORY_CVBS_TRAINING,
};

static void update_factory_data_display(void)
{
	idv_struct_factory_setting_dataValue factory_data = flow::getGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_FACTORY_SETTING_DATA);
	factory_data.pq_onoff((int)g_display_prop_api->GetDisplayPqOnoff());
	factory_data.dyn_contrast_onoff((int)g_display_prop_api->GetDisplayDynContrastOnoff());

	//factory_data.cvbs_aef((int)g_display_prop_api->GetDisplayCvbsAef());
	HSVC::CvbsRxApi cvbs_rx;
	if (cvbs_rx.IsServiceValid()) {
		g_cvgsAef = (int)cvbs_rx.GetTraningVal();
		factory_data.cvbs_aef(g_cvgsAef);
	}
}

static void init_display_items(void)
{
	if (!g_group)
		g_group = action_lv_group_create(g_factory_objs, ACTION_ARRAY_SIZE(g_factory_objs));
	action_input_set_group(g_group);

	HSVC::CvbsRxApi cvbs_rx;
	if (!cvbs_rx.IsServiceValid()) {
		lv_obj_add_flag(action_get_obj(WIDGET_ID_IDC_FACTORY_CVBS_AEF), LV_OBJ_FLAG_HIDDEN);
		lv_obj_add_flag(action_get_obj(WIDGET_ID_IDC_FACTORY_CVBS_TRAINING), LV_OBJ_FLAG_HIDDEN);
	}

	if (HSVC_CHIP_ID_HC16XX != actions_get_chip_id()) {
		lv_obj_add_flag(action_get_obj(WIDGET_ID_IDC_FACTORY_ENABLE_PQ), LV_OBJ_FLAG_HIDDEN);
	}
}

static void cvbs_training_notify_callback(Consumer *consumer, const Topic *topic, const Request *request)
{
	HsvcCastUmNotifyTopic *notify = (HsvcCastUmNotifyTopic *)request->data;
	(void)consumer;
	(void)topic;

	switch (notify->notifyType) {
	case HSVC_CVBSRX_NOTIFY_STATUS_TRAINING_OK: {
		g_cvgsAef = (int)notify->value;
		action_input_user_event(ACTION_USER_EVENT_CVBSRX_TRAINING_OK);
		break;
	}
	case HSVC_CVBSRX_NOTIFY_STATUS_TRAINING_FAIL: {
		action_input_user_event(ACTION_USER_EVENT_CVBSRX_TRAINING_FAIL);
		break;
	}
	default:
		break;
	}
}

static void subscribe_cvbs_training_notify_topic(bool subscribe)
{
	Topic topic = TOPIC_HSVC_CVBSRX_NOTIFY;
	Consumer c1 = { .identity = INVALID_IDENTITY, .Notify = cvbs_training_notify_callback};
	if (subscribe)
		SAMGR_SubscribeTopic(&topic, &c1);
	else
		SAMGR_UnsubscribeTopic(&topic, &c1);
}

static void __action_on_screen_load_main(const ScreenArgs &args, void *flowState, lv_event_t *e)
{
	init_display_items();
	if (!g_display_prop_api)
		g_display_prop_api = new HSVC::DisplayPropertyApi();
	subscribe_cvbs_training_notify_topic(true);
	update_factory_data_display();
}

void action_factory_on_screen_load(void *flowState, lv_event_t *e)
{
	action_exec_screen_load(__action_on_screen_load_main, flowState, e);
}

void action_factory_on_key(void *flowState, lv_event_t *e)
{
	uint32_t key = action_key_event_get_key(e);
	if (key == HVK_UP) {
		action_lv_group_focus_prev(g_group);
	} else if (key == HVK_DOWN) {
		action_lv_group_focus_next(g_group);
	} else if (key == LV_KEY_LEFT|| key == LV_KEY_RIGHT) {
		lv_obj_t *focus_btn = lv_group_get_focused(g_group);
		if (WIDGET_ID_IDC_FACTORY_CVBS_AEF == action_get_objid(focus_btn)) {
			idv_struct_factory_setting_dataValue factory_data = flow::getGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_FACTORY_SETTING_DATA);
			int x = factory_data.cvbs_aef();
			if(key == LV_KEY_LEFT){
				x-=1;
				if(x < 10)
					x= 10;
			}
			else if(key == LV_KEY_RIGHT){
				x+=1;
				if(x > 0xf0)
					x = 0xf0;
			}
			factory_data.cvbs_aef(x);
			//g_display_prop_api->SetDisplayCvbsAef(x);
		}
	} else if (key == HVK_ESCAPE) {
		idv_struct_factory_setting_dataValue factory_data = flow::getGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_FACTORY_SETTING_DATA);
		int val = factory_data.cvbs_aef();
		if (val != g_cvgsAef) {
			HSVC::CvbsRxApi cvbs_rx;
			cvbs_rx.SetTraningVal(val);
		}

		action_transfer_session_all(SCREEN_ID_IDD_SOURCE);
		return action_replace_screen(SCREEN_ID_IDD_SOURCE, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (key == ACTION_USER_EVENT_CVBSRX_TRAINING_OK) {
		const char *msg = get_var_ids(get_var_idv_language_id(), TEXTS_IDS_CVBS_TRAINING_OK);
		set_var_idv_top_text_msg(msg);
		action_msg_popup(WIDGET_ID_IDC_TOP_MSG, true, 2000);
		idv_struct_factory_setting_dataValue factory_data = flow::getGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_FACTORY_SETTING_DATA);
		factory_data.cvbs_aef(g_cvgsAef);
		//g_display_prop_api->SetDisplayCvbsAef(g_cvgsAef);
	} else if (key == ACTION_USER_EVENT_CVBSRX_TRAINING_FAIL) {
		const char *msg = get_var_ids(get_var_idv_language_id(), TEXTS_IDS_CVBS_TRAINING_FAIL);
		set_var_idv_top_text_msg(msg);
		action_msg_popup(WIDGET_ID_IDC_TOP_MSG, true, 2000);
	} else if (key == ACTION_USER_EVENT_CVBSRX_TRAINING_START) {
		lv_refr_now(lv_disp_get_default());

		actions_set_key_disable(true);
		HSVC::CvbsRxApi cvbs_rx;
		cvbs_rx.Training();
		actions_set_key_disable(false);
	}
}

static bool cvbs_training_start(void)
{
	HSVC::HdmiRxApi g_hdmi_rx;
	HsvcHdmiRxStatus hd_status = { 0, };
	g_hdmi_rx.GetStatus(hd_status);
	if (hd_status.playStatus != 0) {   //HSVC_HDMIRX_STATUS_STOP
		const char *msg = get_var_ids(get_var_idv_language_id(), TEXTS_IDS_EXIT_HDMI_IN_FIRST);
		set_var_idv_top_text_msg(msg);
		action_msg_popup(WIDGET_ID_IDC_TOP_MSG, true, 3000);
		return false;
	}
	HSVC::AvApi g_av;
	if (g_av.GetlistIsEmpty() == 0) {  //非空时
		const char *msg = get_var_ids(get_var_idv_language_id(), TEXTS_IDS_EXIT_PLAY_FIRST);
		set_var_idv_top_text_msg(msg);
		action_msg_popup(WIDGET_ID_IDC_TOP_MSG, true, 3000);
		return false;
	}

	HSVC::CvbsRxApi cvbs_rx;
	if (cvbs_rx.GetTvDecStatus()) {
		const char *msg = get_var_ids(get_var_idv_language_id(), TEXTS_IDS_CVBS_RUNNING);
		set_var_idv_top_text_msg(msg);
		action_msg_popup(WIDGET_ID_IDC_TOP_MSG, true, 3000);
		return false;
	} else {
		const char *msg = get_var_ids(get_var_idv_language_id(), TEXTS_IDS_CVBS_TRAINING);
		set_var_idv_top_text_msg(msg);
		action_msg_popup(WIDGET_ID_IDC_TOP_MSG, true, 0);

		return true;
	}

	return true;
}

void action_factory_on_click(void *flowState, lv_event_t *e)
{
	int id = FLOW_USER_DATA_ID(e->user_data);
	action_lv_group_focus(id);
	if (id == WIDGET_ID_IDC_FACTORY_RETURN) {
		action_transfer_session_all(SCREEN_ID_IDD_SOURCE);
		return action_replace_screen(SCREEN_ID_IDD_SOURCE, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (id == WIDGET_ID_IDC_FACTORY_FULL_COLOR_DISPLAY) {
		action_transfer_session_all(SCREEN_ID_IDD_FACTORY_FULL_COLOR);
		return action_replace_screen(SCREEN_ID_IDD_FACTORY_FULL_COLOR, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (id == WIDGET_ID_IDC_FACTORY_IMAGE_SET) {
		action_transfer_session_all(SCREEN_ID_IDD_FACTORY_IMAGE_SETTING);
		return action_replace_screen(SCREEN_ID_IDD_FACTORY_IMAGE_SETTING, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (id == WIDGET_ID_IDC_FACTORY_ENABLE_PQ) {
		idv_struct_factory_setting_dataValue factory_data = flow::getGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_FACTORY_SETTING_DATA);
		factory_data.pq_onoff(!(factory_data.pq_onoff()));
		g_display_prop_api->SetDisplayPqOnoff(factory_data.pq_onoff());
	} else if (id == WIDGET_ID_IDC_FACTORY_DYNAMIC_CONTRAST) {
		idv_struct_factory_setting_dataValue factory_data = flow::getGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_FACTORY_SETTING_DATA);
		factory_data.dyn_contrast_onoff(!(factory_data.dyn_contrast_onoff()));
		g_display_prop_api->SetDisplayDynContrastOnoff(factory_data.dyn_contrast_onoff());
	} else if (id == WIDGET_ID_IDC_FACTORY_CVBS_AEF) {

	} else if (id == WIDGET_ID_IDC_FACTORY_HW_INFO) {
		action_transfer_session_all(SCREEN_ID_IDD_FACTORY_HW_INFO);
		return action_replace_screen(SCREEN_ID_IDD_FACTORY_HW_INFO, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (id == WIDGET_ID_IDC_FACTORY_CVBS_TRAINING) {
		if (cvbs_training_start())
			action_input_user_event(ACTION_USER_EVENT_CVBSRX_TRAINING_START);
	}
}

void action_factory_on_screen_unload(void *flowState, lv_event_t *e)
{
	g_display_prop_api->SaveAll();
	subscribe_cvbs_training_notify_topic(false);
}
#else
void action_factory_on_click(void *flowState, lv_event_t * e) { }
void action_factory_on_key(void *flowState, lv_event_t * e) { }
void action_factory_on_screen_load(void *flowState, lv_event_t * e) { }
void action_factory_on_screen_unload(void *flowState, lv_event_t * e) { }
#endif
