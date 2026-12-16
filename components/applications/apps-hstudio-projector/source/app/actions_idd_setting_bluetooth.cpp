#include "screens.h"
#include "actions.h"
#ifdef CONFIG_ENABLE_SCREEN_ID_IDD_SETTING_BLUETOOTH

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

#define ACTION_USER_EVENT_UPDATE_DEVICE_ITEMS             ACTION_USER_EVENT(SCREEN_ID_IDD_SETTING_BLUETOOTH, 0)
#define ACTION_USER_EVENT_CONNECT_DEVICE_ITEMS            ACTION_USER_EVENT(SCREEN_ID_IDD_SETTING_BLUETOOTH, 1)
#define ACTION_USER_EVENT_DISCONNECT_DEVICE_ITEMS         ACTION_USER_EVENT(SCREEN_ID_IDD_SETTING_BLUETOOTH, 2)
#define ACTION_USER_EVENT_INQUIRY_DEVICE_COMPLITE         ACTION_USER_EVENT(SCREEN_ID_IDD_SETTING_BLUETOOTH, 3)
#define ACTION_USER_EVENT_RF_ON_COMPLETE                  ACTION_USER_EVENT(SCREEN_ID_IDD_SETTING_BLUETOOTH, 4)

#define LISTOBJ_NUM 7
#define LISTOBJ_BASE_USER_DATA 20
#define LISTOBJ_MAX_USER_DATA 26
#define ANIMATION_DEFAULT_TIMEOUT 25 * 1000 
#define ANIMATION_CONNECT_TIMEOUT 8 * 1000 

/* The idv_struct variable must be accessed/used only in LVGL main loop thread */
/* update all ; update part1 ,update part2 */
typedef enum {
	UPDATE_SECTION_PROP_SAVED_DEVICE,
	UPDATE_SECTION_INQUIRY_ITEM,
	UPDATE_SECTION_INQUIRY_LIST,
	UPDATE_SECTION_RESET_INQUIRY_LIST,
	UPDATE_SECTION_ALL,
} update_section_e;

typedef enum {
	DEVICE_LIST_TYPE_SAVED,
	DEVICE_LIST_TYPE_INQUIRIED,
} device_list_type_e;

typedef enum {
	ANIMATION_TYPE_NONE,
	ANIMATION_TYPE_RF_ON,
	ANIMATION_TYPE_SCAN,
	ANIMATION_TYPE_CONNECT,
} animation_type_e;


typedef struct {
	int32_t top; //显示对象列表在实际链表中的起点
	int32_t depth; //显示对象列表的长度
	int32_t index; //显示对象列表当前列表聚焦的位置(索引需要从0 开始)
	int32_t pos; //显示对象对应实际链表中的位置
} bluetooth_list_obj_ctrl_t;

typedef struct {
	std::vector<HsvcBtDeviceItem> device_list;
	bluetooth_list_obj_ctrl_t obj_ctrl;
} bluetooth_list_ctrl_t;

/* ui tool binding struct */
typedef struct {
	int type; // 0 其他设备 1 我的设备
	char name[128]; // 设备的名称
	int status; // 设备的状态
	bool is_title; // 1 对应为"其他设备"的标题
	bool is_dis; // 0 表示隐藏 ， 1 表示显示
	int idx; // obj 在列表中的索引
} bluetooth_device_item_t;

typedef struct {
	int onoff;
	bool searching_status_dis;
	HsvcBtDeviceItem inq_item;
	lv_timer_t *animation_timer;
	bool animation_onoff;
	char mac[6];
	char name[128];
} bluetooth_info_t;

static lv_group_t *g_group;
static lv_group_t *g_setting_bluetooth_group;
static int32_t g_setting_bluetooth_objs[] = {
	WIDGET_ID_IDC_SETTING_BLUETOOTH_TAB_BLUETOOTH, WIDGET_ID_IDC_SETTING_BLUETOOTH_MODE,
	WIDGET_ID_IDC_SETTING_BLUETOOTH_SPEAKER_SET,   WIDGET_ID_IDC_SETTING_BLUETOOTH_SEARCH,
	WIDGET_ID_IDC_SETTING_BLUETOOTH_MY_DEVICE,     WIDGET_ID_IDC_SETTING_BLUETOOTH_ITEM1,
	WIDGET_ID_IDC_SETTING_BLUETOOTH_ITEM2,	       WIDGET_ID_IDC_SETTING_BLUETOOTH_ITEM3,
	WIDGET_ID_IDC_SETTING_BLUETOOTH_ITEM4,	       WIDGET_ID_IDC_SETTING_BLUETOOTH_ITEM5,
	WIDGET_ID_IDC_SETTING_BLUETOOTH_ITEM6,	       WIDGET_ID_IDC_SETTING_BLUETOOTH_ITEM7,
};

/* add obj into */
static lv_group_t *g_device_opt_group;
static int32_t g_device_opt_objs[] = { WIDGET_ID_IDC_SETTING_BLUETOOTH_DEVICE_OPT_ITEM1,
				       WIDGET_ID_IDC_SETTING_BLUETOOTH_DEVICE_OPT_ITEM2 };

static int32_t g_bg_opacity = 255;

/* action_bluetooth request id */
static HSVC::BtApi *g_bt = nullptr;
static HSVC::BtPropertyApi *g_bt_prop = nullptr;
/* servce seeion id */
static int32_t g_bluetooth_session_id = INVALID_SESSION_ID;

/* myBtDeviceList : device_list | osd_list_item  */
static bluetooth_list_ctrl_t g_my_device_list_ctrl;
/* otherBtDeviceList: device_list | osd_list_item */
static bluetooth_list_ctrl_t g_other_device_list_ctrl;

/* binding ui display */
static bluetooth_device_item_t g_device_items[LISTOBJ_NUM] = { 0 };
static bluetooth_info_t g_bluetooth_info = { 0 };

static int get_other_device_title_index(void)
{
	int index = 0;
	ArrayOfidv_struct_bt_device_itemValue items =
		flow::getGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_BT_DEVICE_ITEM_ARRAY);
	for (int i = 0; i < LISTOBJ_NUM; i++) {
		idv_struct_bt_device_itemValue val = items.at(i);
		if (val.is_title())
			index = i;
	}
	return index;
}

static void bluetooth_searching_status_display(bool show)
{
	/* TODO： running animation */
	if (show) {
		flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_SETTING_BLUETOOTH_SEARCH_STATUS, false);
		g_bluetooth_info.searching_status_dis = true;
	} else {
		flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_SETTING_BLUETOOTH_SEARCH_STATUS, true);
		g_bluetooth_info.searching_status_dis = false;
	}
}
static void device_list_ctrl_update(void)
{
	int save_num = 0;
	if (g_my_device_list_ctrl.device_list.size())
		save_num = g_my_device_list_ctrl.device_list.size();
	else
		save_num = 0;

	save_num = save_num > CONFIG_HSVC_BT_MAX_SAVED_DEVICE ? CONFIG_HSVC_BT_MAX_SAVED_DEVICE : save_num;
	g_my_device_list_ctrl.obj_ctrl.top = 0;
	g_my_device_list_ctrl.obj_ctrl.depth = save_num;
	g_my_device_list_ctrl.obj_ctrl.index = 0;
	g_my_device_list_ctrl.obj_ctrl.pos = 0;

	int inq_num = 0;
	if (g_other_device_list_ctrl.device_list.size())
		inq_num = g_other_device_list_ctrl.device_list.size();
	else
		inq_num = 0;

	int obj_num = LISTOBJ_NUM - save_num - 1;
	g_other_device_list_ctrl.obj_ctrl.top = 0;
	g_other_device_list_ctrl.obj_ctrl.depth = inq_num >= obj_num ? obj_num : inq_num;
	g_other_device_list_ctrl.obj_ctrl.index = 0;
	g_other_device_list_ctrl.obj_ctrl.pos = 0;
}

static void device_list_ctrl_key_shift(int key_type, int obj_id)
{
	int title_index = get_other_device_title_index();
	int offset = title_index + 1;
	int index = obj_id - LISTOBJ_BASE_USER_DATA;
	if (obj_id >= LISTOBJ_BASE_USER_DATA && obj_id <= LISTOBJ_MAX_USER_DATA) {
		if (key_type == HVK_DOWN) {
			if (index < title_index) {
				g_my_device_list_ctrl.obj_ctrl.index = index + 1;
				g_my_device_list_ctrl.obj_ctrl.index =
					g_my_device_list_ctrl.obj_ctrl.index >=
							g_my_device_list_ctrl.obj_ctrl.depth - 1 ?
						g_my_device_list_ctrl.obj_ctrl.depth - 1 :
						g_my_device_list_ctrl.obj_ctrl.index;
			}
			if (index > title_index) {
				g_other_device_list_ctrl.obj_ctrl.index = index - offset + 1;
				g_other_device_list_ctrl.obj_ctrl.index =
					g_other_device_list_ctrl.obj_ctrl.index >=
							g_other_device_list_ctrl.obj_ctrl.depth - 1 ?
						g_other_device_list_ctrl.obj_ctrl.depth - 1 :
						g_other_device_list_ctrl.obj_ctrl.index;
			}
		} else if (key_type == HVK_UP) {
			if (index < title_index) {
				g_my_device_list_ctrl.obj_ctrl.index = index - 1;
				g_my_device_list_ctrl.obj_ctrl.index = g_my_device_list_ctrl.obj_ctrl.index <= 0 ?
									       0 :
									       g_my_device_list_ctrl.obj_ctrl.index;
			}

			if (index > title_index) {
				g_other_device_list_ctrl.obj_ctrl.index = index - offset - 1;
				g_other_device_list_ctrl.obj_ctrl.index =
					g_other_device_list_ctrl.obj_ctrl.index <= 0 ?
						0 :
						g_other_device_list_ctrl.obj_ctrl.index;
			}
		}
		g_other_device_list_ctrl.obj_ctrl.pos =
			g_other_device_list_ctrl.obj_ctrl.top + g_other_device_list_ctrl.obj_ctrl.index;
		g_my_device_list_ctrl.obj_ctrl.pos =
			g_my_device_list_ctrl.obj_ctrl.top + g_my_device_list_ctrl.obj_ctrl.index;

	} else {
		g_my_device_list_ctrl.obj_ctrl.index =
			g_my_device_list_ctrl.obj_ctrl.index != 0 ? 0 : g_my_device_list_ctrl.obj_ctrl.index;
		g_other_device_list_ctrl.obj_ctrl.index =
			g_other_device_list_ctrl.obj_ctrl.index != 0 ? 0 : g_other_device_list_ctrl.obj_ctrl.index;
		g_my_device_list_ctrl.obj_ctrl.pos =
			g_my_device_list_ctrl.obj_ctrl.pos != 0 ? 0 : g_my_device_list_ctrl.obj_ctrl.pos;
		g_other_device_list_ctrl.obj_ctrl.pos =
			g_other_device_list_ctrl.obj_ctrl.pos != 0 ? 0 : g_other_device_list_ctrl.obj_ctrl.pos;
	}
}

static void device_list_ctrl_top_update(int key_type)
{
	if (key_type == HVK_DOWN) {
		g_other_device_list_ctrl.obj_ctrl.top++;
	} else if (key_type == HVK_UP) {
		g_other_device_list_ctrl.obj_ctrl.top--;
	}
	g_other_device_list_ctrl.obj_ctrl.top =
		g_other_device_list_ctrl.obj_ctrl.top <= 0 ? 0 : g_other_device_list_ctrl.obj_ctrl.top;
}

static void device_list_ctrl_top_reset(void)
{
	g_other_device_list_ctrl.obj_ctrl.top = 0;
}

static void bluetooth_info_inq_item_set(HsvcBtDeviceItem *item)
{
	memcpy(&g_bluetooth_info.inq_item, item, sizeof(HsvcBtDeviceItem));
}

static void update_device_items(int type)
{
	if (type == UPDATE_SECTION_PROP_SAVED_DEVICE) {
		/* only update savedevice list items by prop param */
		if (g_my_device_list_ctrl.device_list.size() == 0)
			return;

		for (int i = 0; i < LISTOBJ_NUM; i++) {
			memset(&g_device_items[i], 0, sizeof(bluetooth_device_item_t));
		}

		std::vector<HsvcBtDeviceItem> &info = g_my_device_list_ctrl.device_list;
		int i = 0;
		for (i = 0; i < info.size(); i++) {
			g_device_items[i].type = 1;
			memcpy(g_device_items[i].name, info.at(i).name, sizeof(info.at(i).name));
			g_device_items[i].status = 0;
			g_device_items[i].idx = i;
			g_device_items[i].is_dis = 1;
			g_device_items[i].is_title = 0;
		}

		g_device_items[i].is_title = 1;
		g_device_items[i].idx = i;
		g_device_items[i].is_dis = 1;

	} else if (type == UPDATE_SECTION_INQUIRY_ITEM) {
		int start_id = 1;
		int title_id = get_other_device_title_index();
		g_device_items[title_id].is_title = 1;
		g_device_items[title_id].idx = title_id;
		g_device_items[title_id].is_dis = 1;

		start_id = title_id + 1;
		/* update one inquiry items */
		int index = start_id + g_bluetooth_info.inq_item.index;

		if (index + 1 > LISTOBJ_NUM) {
			/* inq num > display item , do not display it */
			return;
		}
		g_device_items[index].type = 0;
		memcpy(g_device_items[index].name, g_bluetooth_info.inq_item.name,
		       sizeof(g_bluetooth_info.inq_item.name));
		g_device_items[index].status = 0;
		g_device_items[index].idx = start_id + index;
		g_device_items[index].is_dis = 1;
		g_device_items[index].is_title = 0;
	} else if (type == UPDATE_SECTION_INQUIRY_LIST) {
		int offset = get_other_device_title_index();
		offset++;
		for (int i = 0; i < g_other_device_list_ctrl.obj_ctrl.depth; i++) {
			int index = g_other_device_list_ctrl.obj_ctrl.top + i;
			if (g_other_device_list_ctrl.device_list.size() == 0)
				break;
			HsvcBtDeviceItem &node = g_other_device_list_ctrl.device_list.at(index);
			g_device_items[offset].type = 0;
			memcpy(g_device_items[offset].name, node.name, sizeof(node.name));
			g_device_items[offset].status = node.status;
			g_device_items[offset].idx = offset;
			g_device_items[offset].is_dis = 1;
			g_device_items[offset].is_title = 0;
			offset++;
		}
	} else if (type == UPDATE_SECTION_RESET_INQUIRY_LIST) {
		int offset = get_other_device_title_index();
		g_device_items[offset].is_title = 1;
		g_device_items[offset].idx = offset;
		g_device_items[offset].is_dis = 1;

		offset++;
		for (int i = offset; i < LISTOBJ_NUM; i++) {
			memset(&g_device_items[i], 0, sizeof(bluetooth_device_item_t));
		}
	} else if (type == UPDATE_SECTION_ALL) {
		for (int i = 0; i < LISTOBJ_NUM; i++) {
			memset(&g_device_items[i], 0, sizeof(bluetooth_device_item_t));
		}

		int num = g_my_device_list_ctrl.device_list.size();
		num = num >= CONFIG_HSVC_BT_MAX_SAVED_DEVICE ? CONFIG_HSVC_BT_MAX_SAVED_DEVICE : num;
		if (num > 0) {
			for (int j = 0; j < num; j++) {
				HsvcBtDeviceItem &node = g_my_device_list_ctrl.device_list.at(j);
				g_device_items[j].type = 1;
				memcpy(g_device_items[j].name, node.name, sizeof(node.name));
				g_device_items[j].status = node.status;
				g_device_items[j].idx = j;
				g_device_items[j].is_dis = 1;
				g_device_items[j].is_title = 0;
			}
		}

		g_device_items[num].is_title = 1;
		g_device_items[num].idx = num;
		g_device_items[num].is_dis = 1;

		for (int i = 0; i < g_other_device_list_ctrl.device_list.size(); i++) {
			if (i + num + 1 >= LISTOBJ_NUM) /* array overflow, break it*/
				break;
			HsvcBtDeviceItem &node = g_other_device_list_ctrl.device_list.at(i);
			g_device_items[i + num + 1].type = 0;
			memcpy(g_device_items[i + num + 1].name, node.name, sizeof(node.name));
			g_device_items[i + num + 1].status = node.status;
			g_device_items[i + num + 1].idx = i + num + 1;
			g_device_items[i + num + 1].is_dis = 1;
			g_device_items[i + num + 1].is_title = 0;
		}
	}
}

static void update_device_list_display(void)
{
	/* ui tool struct array */
	idv_struct_setting_dataValue setting_data = flow::getGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_SETTING_DATA);
	bool onoff = setting_data.bluetooth_mode();
	if (!onoff)
		return;
	ArrayOfidv_struct_bt_device_itemValue items =
		flow::getGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_BT_DEVICE_ITEM_ARRAY);
	for (int i = 0; i < LISTOBJ_NUM; i++) {
		idv_struct_bt_device_itemValue val;
		val.type(g_device_items[i].type);
		val.name(g_device_items[i].name);
		val.status(g_device_items[i].status);
		val.idx(g_device_items[i].idx);
		val.is_dis(g_device_items[i].is_dis);
		val.is_title(g_device_items[i].is_title);
		items.at(i, val);
	}
}

static void init_display_items(void)
{
	if (!g_setting_bluetooth_group)
		g_setting_bluetooth_group =
			action_lv_group_create(g_setting_bluetooth_objs, ACTION_ARRAY_SIZE(g_setting_bluetooth_objs));
	if (!g_device_opt_group)
		g_device_opt_group = action_lv_group_create(g_device_opt_objs, ACTION_ARRAY_SIZE(g_device_opt_objs));
	g_group = action_input_set_group(g_setting_bluetooth_group);

	lv_obj_set_style_bg_opa(action_get_obj(WIDGET_ID_IDC_SETTING_BLUETOOTH_CONTAINER_MAIN), g_bg_opacity, 0);
}

/* hit str : bt connected / connect timeout / disconnect */
static void bluetooth_event_msg_hint_display(int str_id)
{
	const char *msg = get_var_ids(get_var_idv_language_id(), str_id);
	set_var_idv_top_text_msg(msg);
	action_msg_popup(WIDGET_ID_IDC_TOP_MSG, true, 2000);
}

static int bluetooth_loading_animation_close(void)
{
	set_var_idv_bluetooth_animate(false);
	flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_BLUETOOTH_ANMATE, true);
	if (g_bluetooth_info.animation_onoff) {
		lv_timer_del(g_bluetooth_info.animation_timer);
		g_bluetooth_info.animation_timer = NULL;
		g_bluetooth_info.animation_onoff = false;
	}
	return 0;
}

static void animation_timeout_callback(lv_timer_t *timer)
{
	bluetooth_loading_animation_close();
	int user_data = (int)timer->user_data;
	if (user_data == ANIMATION_TYPE_CONNECT) {
		/* connect timeout */
		bluetooth_event_msg_hint_display(TEXTS_IDS_UNCONNECT);
	} 
	else if (user_data == ANIMATION_TYPE_RF_ON || user_data == ANIMATION_TYPE_SCAN) {
		g_bt->SearchAbort();
	}
	return ;
}
/* timeout auto close or user manual close */
static int bluetooth_loading_animation_open(void *flowState, lv_event_t *e, animation_type_e type)
{
	/* TODO : animation start */
	flow_of_event_handler_cb_idd_setting_bluetooth_idd_setting_bluetooth_bluetooth_animation_start(flowState, e);
	set_var_idv_bluetooth_animate(true);
	flow_of_event_handler_cb_change_hidden(WIDGET_ID_IDC_BLUETOOTH_ANMATE, false);
	if (!g_bluetooth_info.animation_timer) {
		int timeout = type == ANIMATION_TYPE_CONNECT ? ANIMATION_CONNECT_TIMEOUT : ANIMATION_DEFAULT_TIMEOUT; 
		g_bluetooth_info.animation_timer = lv_timer_create(animation_timeout_callback, timeout, (void*)type);
		lv_timer_reset(g_bluetooth_info.animation_timer);
		g_bluetooth_info.animation_onoff = true;
	}
	return 0;
}

static bool bluetooth_loading_animation_is_running(void)
{
	return g_bluetooth_info.animation_onoff;
}

static int bluetooth_connected_device_info_get(char *name, char *mac)
{
	for (int i = 0; i < g_my_device_list_ctrl.device_list.size(); i++)
	{
		HsvcBtDeviceItem &node = g_my_device_list_ctrl.device_list.at(i);
		if (node.status != HSVC_BT_DEVICE_STATUS_CONNECTED)
			continue;
		memcpy(name, node.name, 128);
		memcpy(mac, node.mac, 6);
	}
	return 0;
}

static int bluetooth_connected_device_display(char *name)
{
	idv_struct_setting_dataValue setting_data = flow::getGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_SETTING_DATA);
	setting_data.connected_device(name);
	return 0;
}



static void bt_notify_callback(Consumer *consumer, const Topic *topic, const Request *request)
{
	HsvcBtNotifyTopic *notify = (HsvcBtNotifyTopic *)request->data;
	(void)consumer;
	(void)topic;

	switch (notify->notifyType) {
	case HSVC_BT_NOTIFY_CONNECT_RES: {
		action_input_user_event(ACTION_USER_EVENT_CONNECT_DEVICE_ITEMS);
		break;
	}

	case HSVC_BT_NOTIFY_DISCONNECT_RES: {
		action_input_user_event(ACTION_USER_EVENT_DISCONNECT_DEVICE_ITEMS);
		break;
	}

	case HSVC_BT_NOTIFY_INQUIRY_COMPLETE: {
		action_input_user_event(ACTION_USER_EVENT_INQUIRY_DEVICE_COMPLITE);
		break;
	}

	case HSVC_BT_NOTIFY_INQUIRY_RES: {
		bluetooth_info_inq_item_set(&notify->deviceItem);
		update_device_items(UPDATE_SECTION_INQUIRY_ITEM);
		action_input_user_event(ACTION_USER_EVENT_UPDATE_DEVICE_ITEMS);
		break;
	}

	case HSVC_BT_NOTIFY_DEV_STATUS_ACTIVE: {
		action_input_user_event(ACTION_USER_EVENT_RF_ON_COMPLETE);
		break;
	}
	case HSVC_BT_NOTIFY_INQUIRING:
	case HSVC_BT_NOTIFY_DEV_STATUS_CONNECTED:
	case HSVC_BT_NOTIFY_DEV_STATUS_DISCONNECTED:
	case HSVC_BT_NOTIFY_CONNECT_TIMEOUT:
	case HSVC_BT_NOTIFY_RECONNECTING:
	case HSVC_BT_NOTIFY_RECONNECTED:
	default:
		break;
	}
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

static void on_close_bluetooth_session(int32_t sessionId, void *cookie)
{
	g_bluetooth_session_id = INVALID_SESSION_ID;
	subscribe_bt_notify_topic(false);
	printf("[Close session of BT]\r\n");
}

static void __action_bluetooth_device_list_request(void)
{
	g_my_device_list_ctrl.device_list.resize(0);
	g_bt->GetSavedDeviceList(g_my_device_list_ctrl.device_list);
	g_other_device_list_ctrl.device_list.resize(0);
	g_bt->GetInquiryDeviceList(g_other_device_list_ctrl.device_list);

	device_list_ctrl_update();
	update_device_items(UPDATE_SECTION_ALL);
	update_device_list_display();
}

static void __action_bluetooth_rf_onoff(void *flowState, lv_event_t *e)
{
	idv_struct_setting_dataValue setting_data = flow::getGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_SETTING_DATA);
	bool onoff = setting_data.bluetooth_mode();
	if (onoff) {
		g_bt->Disconnect();
		g_bt->CloseRadioFreq();
		g_bt->SetAudioOutputCtrl(HSVC_BT_AUDIO_CTRL_UNMUTE);
	} else {
		g_bt->OpenRadioFreq();
		bluetooth_loading_animation_open(flowState, e, ANIMATION_TYPE_RF_ON);
	}
	__action_bluetooth_device_list_request();
	setting_data.bluetooth_mode(!onoff);
	g_bluetooth_info.onoff = !onoff;
}


static void __action_bluetooth_property_param_display(void)
{
	/* bt inst load default saved bt devices param when ui entry into */
	g_bluetooth_info.onoff = g_bt_prop->GetBtOnOff();
	if (g_bluetooth_info.onoff) {
		idv_struct_setting_dataValue setting_data =
			flow::getGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_SETTING_DATA);
		setting_data.bluetooth_mode(g_bluetooth_info.onoff);

		g_bt->GetSavedDeviceList(g_my_device_list_ctrl.device_list);
		device_list_ctrl_update();
		update_device_items(UPDATE_SECTION_ALL);
		update_device_list_display();
	}
}

static void __action_bluetooth_search_device(void *flowState, lv_event_t *e)
{
	g_bt->Search();
	/* TODO list ctrl need reset */
	device_list_ctrl_update();
	update_device_items(UPDATE_SECTION_RESET_INQUIRY_LIST);
	update_device_list_display();
}

static void __action_bluetooth_stop_search_device(void *flowState, lv_event_t *e)
{
	g_bt->SearchAbort();
}

static void __action_bluetooth_connect(void *flowState, lv_event_t *e, int list_type)
{
	int index = 0;

	if (list_type == DEVICE_LIST_TYPE_INQUIRIED) {
		index = g_other_device_list_ctrl.obj_ctrl.pos;
		HsvcBtDeviceItem &node = g_other_device_list_ctrl.device_list.at(index);
		g_bt->Connect(node.name, node.mac);
	} else {
		index = get_var_idv_my_device_sel_idx();
		HsvcBtDeviceItem &node = g_my_device_list_ctrl.device_list.at(index);
		g_bt->Connect(node.name, node.mac);
	}
}

static void __action_bluetooth_disconnect(void *flowState, lv_event_t *e)
{
	g_bt->Disconnect();
}

static void __action_bluetooth_ignore(void *flowState, lv_event_t *e)
{
	int index = get_var_idv_my_device_sel_idx();
	HsvcBtDeviceItem &node = g_my_device_list_ctrl.device_list.at(index);
	/* ignore device that was connected need to disconnect itself 
	 * otherwise just ignore it */
	//g_bt->Disconnect();
	g_bt->Ignore(node.name, node.mac);

}

static void __action_bluetooth_speaker_mode_entry(void *flowState, lv_event_t *e)
{
	HsvcBtModuleStatus mode_status = g_bt->GetStatus();
	if (mode_status != HSVC_BT_MODULE_STATUS_CONNECTED)
		return;

	for (int i = 0; i < g_my_device_list_ctrl.device_list.size(); i++) {
		HsvcBtDeviceItem &node = g_my_device_list_ctrl.device_list.at(i);
		if (node.status != HSVC_BT_DEVICE_STATUS_CONNECTED)
			continue;

		g_bt->Disconnect();
		//g_bt->Ignore(node.name, node.mac);

		int obj_id = WIDGET_ID_IDC_SETTING_BLUETOOTH_SEARCH;
		action_lv_group_focus(obj_id);
		__action_bluetooth_device_list_request();
		return;
	}
}

static int get_select_device_item_status(void)
{
	int index = get_var_idv_my_device_sel_idx();
	HsvcBtDeviceItem &node = g_my_device_list_ctrl.device_list.at(index);
	return node.status;
}

static void show_device_item_opt(bool flag)
{
	set_var_idv_my_device_opt_dis(flag);
}

static int device_list_ctrl_scroll_down(int obj_id)
{
	int ret = 0;
	if (g_other_device_list_ctrl.device_list.size() == 0)
		return ret;

	int num = g_other_device_list_ctrl.device_list.size();
	if (obj_id == LISTOBJ_MAX_USER_DATA && g_other_device_list_ctrl.obj_ctrl.pos < num - 1) {
		ret = 1;
	} else if (obj_id == LISTOBJ_MAX_USER_DATA && g_other_device_list_ctrl.obj_ctrl.pos == num - 1) {
		ret = 2;
	}
	return ret;
}

static int device_list_ctrl_scroll_up(int obj_id)
{
	int ret = 0;
	int title_id = get_other_device_title_index();
	int id = obj_id - LISTOBJ_BASE_USER_DATA;
	if (id == title_id + 1 && g_other_device_list_ctrl.obj_ctrl.pos > 0) {
		ret = 1;
	} else if (id == title_id + 1 && g_other_device_list_ctrl.obj_ctrl.pos == 0) {
		ret = 2;
	}
	return ret;
}

static void __action_bluetooth_device_opt_entry(int index)
{
	/*get which obj is on click */
	set_var_idv_my_device_sel_idx(index);

	show_device_item_opt(true);

	action_lv_group_defocus(g_group);
	g_group = action_input_set_group(g_device_opt_group);
	action_lv_group_focus(g_device_opt_objs[0]);
}

static void __action_bluetooth_device_opt_exit(void *flowState, lv_event_t *e)
{
	/* hide ui | setup group */
	show_device_item_opt(false);

	action_lv_group_defocus(g_group);
	g_group = action_input_set_group(g_setting_bluetooth_group);

	int index = get_var_idv_my_device_sel_idx();
	index += WIDGET_ID_IDC_SETTING_BLUETOOTH_ITEM1;
	action_lv_group_focus(index);

	/*exit device opt menu reset var_idv_my_device_sel_idx */
	set_var_idv_my_device_sel_idx(0);
}

static void __action_on_screen_load_main(const ScreenArgs &args, void *flowState, lv_event_t *e)
{
	g_bg_opacity = 255;
	args.Pop("opacity", g_bg_opacity);

	/* bluetooth server  : init action bluetooth request id */
	if (!g_bt)
		g_bt = new HSVC::BtApi();

	if (!g_bt_prop)
		g_bt_prop = new HSVC::BtPropertyApi();

	/* bluetooth session : create bluetooth session and add close binder */
	if (g_bluetooth_session_id == INVALID_SESSION_ID) {
		g_bluetooth_session_id = SAMGR_CreateSession("bluetooth");
		Binder binder = { on_close_bluetooth_session, NULL };
		SAMGR_AddSessionBinder(g_bluetooth_session_id, &binder, NULL);
		subscribe_bt_notify_topic(true);
		g_bt->OpenSession();
	}

	__action_bluetooth_property_param_display();

	init_display_items();
}

void action_setting_bluetooth_on_screen_load(void *flowState, lv_event_t *e)
{
	action_exec_screen_load(__action_on_screen_load_main, flowState, e);
}

static int __action_bluetooth_connected_id2focus(void)
{
	HsvcBtDeviceItem item = {0};
	int id = WIDGET_ID_IDC_SETTING_BLUETOOTH_SEARCH;
	int len = g_my_device_list_ctrl.device_list.size();
	for (int i = 0; i < len; i++) {
		item = g_my_device_list_ctrl.device_list.at(i); 
		if (item.status == HSVC_BT_DEVICE_STATUS_CONNECTED) {
			id = WIDGET_ID_IDC_SETTING_BLUETOOTH_ITEM1 + i;
			break;
		}
	}
	return id;
}

static int __action_bluetooth_disconnect_id2focus(void)
{
	int id = get_var_idv_my_device_sel_idx();
	int device_num = g_my_device_list_ctrl.device_list.size();
	if (device_num == 0) {
		id = WIDGET_ID_IDC_SETTING_BLUETOOTH_SEARCH;
	} else {
		id += WIDGET_ID_IDC_SETTING_BLUETOOTH_ITEM1;
	}
	return id;
}

static int __action_bluetooth_ignore_id2focus(void)
{
	int id = WIDGET_ID_IDC_SETTING_BLUETOOTH_SEARCH;
	int len = g_my_device_list_ctrl.device_list.size();
	if (len > 0) {
		id = WIDGET_ID_IDC_SETTING_BLUETOOTH_ITEM1;
	}
	return id;
}

static void delete_groups(void)
{
    if (g_setting_bluetooth_group) {
        action_lv_group_delete(&g_setting_bluetooth_group);
    }
    if (g_device_opt_group) {
        action_lv_group_delete(&g_device_opt_group);
    }
}

void action_setting_bluetooth_on_key(void *flowState, lv_event_t *e)
{
	uint32_t key = action_key_event_get_key(e);
	int user_data = (int)e->user_data;

	if (key == HVK_UP) {
		if (bluetooth_loading_animation_is_running()) {
			/* searching do not action by key */
			return;
		}
		int res = device_list_ctrl_scroll_up(user_data);
		if (res == 0) {
			action_lv_group_focus_prev(g_group);
		} else if (res == 1) {
			/* 列表需要向上滚动，*/
			device_list_ctrl_top_update(HVK_UP);
			update_device_items(UPDATE_SECTION_INQUIRY_LIST);
			lv_obj_t *obj = lv_group_get_focused(g_group);
			action_input_user_event(ACTION_USER_EVENT_UPDATE_DEVICE_ITEMS);
		} else if (res == 2) {
			/* 列表滚动到最上方 */
			action_lv_group_focus_prev(g_group);
		}
		device_list_ctrl_key_shift(HVK_UP, user_data);
	} else if (key == HVK_DOWN) {
		if (bluetooth_loading_animation_is_running()) {
			/* searching do not action by key */
			return;
		}
		int res = device_list_ctrl_scroll_down(user_data);
		if (res == 0) {
			/* 未滚动到最下方, 正常聚焦显示*/
			action_lv_group_focus_next(g_group);
		} else if (res == 1) {
			/* 为滚动到最下方但需要更新列表显示 */
			device_list_ctrl_top_update(HVK_DOWN);
			update_device_items(UPDATE_SECTION_INQUIRY_LIST);
			action_input_user_event(ACTION_USER_EVENT_UPDATE_DEVICE_ITEMS);
		} else if (res == 2) {
			/* 已滚动显示到了最下方了，列表从头显示*/
			device_list_ctrl_top_reset();
			update_device_items(UPDATE_SECTION_ALL);
			action_input_user_event(ACTION_USER_EVENT_UPDATE_DEVICE_ITEMS);
			action_lv_group_focus_next(g_group);
		}
		device_list_ctrl_key_shift(HVK_DOWN, user_data);
	} else if (key == HVK_ESCAPE) {
		if (g_group == g_setting_bluetooth_group) {
			//if (g_bluetooth_info.searching_status_dis) {
			if (bluetooth_loading_animation_is_running()) {
				__action_bluetooth_stop_search_device(flowState, e);
				bluetooth_loading_animation_close();
			} else {
				if (lv_group_get_focused(g_group) != action_get_obj(WIDGET_ID_IDC_SETTING_BLUETOOTH_TAB_BLUETOOTH)) {
					return action_lv_group_focus(WIDGET_ID_IDC_SETTING_BLUETOOTH_TAB_BLUETOOTH);
				}
				action_lv_group_focus(g_setting_bluetooth_objs[0]);
				action_pop_screen(LV_SCR_LOAD_ANIM_NONE, 0, 0);
			}
		} else if (g_group == g_device_opt_group) {
			__action_bluetooth_device_opt_exit(flowState, e);
		}
	} else if (key == HVK_LEFT) {
		if (lv_group_get_focused(g_group) == action_get_obj(WIDGET_ID_IDC_SETTING_BLUETOOTH_TAB_BLUETOOTH)) {
			action_transfer_session_all(SCREEN_ID_IDD_SETTING_SYSTEM);
			action_set_screen_load_args(SCREEN_ID_IDD_SETTING_SYSTEM, ScreenArgs("opacity", g_bg_opacity));
			return action_replace_screen(SCREEN_ID_IDD_SETTING_SYSTEM, LV_SCR_LOAD_ANIM_NONE, 0, 0);
		}
	} else if (key == HVK_RIGHT) {
		if (lv_group_get_focused(g_group) == action_get_obj(WIDGET_ID_IDC_SETTING_BLUETOOTH_TAB_BLUETOOTH)) {
	#ifdef CONFIG_ENABLE_SCREEN_ID_IDD_SETTING_KEYSTONE
			action_transfer_session_all(SCREEN_ID_IDD_SETTING_KEYSTONE);
			action_set_screen_load_args(SCREEN_ID_IDD_SETTING_KEYSTONE, ScreenArgs("opacity", g_bg_opacity));
			return action_replace_screen(SCREEN_ID_IDD_SETTING_KEYSTONE, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	#endif
			action_transfer_session_all(SCREEN_ID_IDD_SETTING_VIDEO);
			action_set_screen_load_args(SCREEN_ID_IDD_SETTING_VIDEO, ScreenArgs("opacity", g_bg_opacity));
			return action_replace_screen(SCREEN_ID_IDD_SETTING_VIDEO, LV_SCR_LOAD_ANIM_NONE, 0, 0);
		}
	} else if (key == HVK_MENU) {
		action_transfer_session_all(SCREEN_ID_IDD_SOURCE);
		action_lv_group_focus(g_setting_bluetooth_objs[0]);
		return action_replace_screen(SCREEN_ID_IDD_SOURCE, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (key == ACTION_USER_EVENT_UPDATE_DEVICE_ITEMS) {
		update_device_list_display();
	} else if (key == ACTION_USER_EVENT_CONNECT_DEVICE_ITEMS) {
		__action_bluetooth_device_list_request();
		int id = __action_bluetooth_connected_id2focus();
		action_lv_group_focus(id);
		//bluetooth_event_msg_hint_display(TEXTS_IDS_CONNECTED);
		bluetooth_loading_animation_close();
		//bluetooth_connected_device_info_get(g_bluetooth_info.name, g_bluetooth_info.mac);
		//bluetooth_connected_device_display(g_bluetooth_info.name);
	} else if (key == ACTION_USER_EVENT_DISCONNECT_DEVICE_ITEMS) {
		__action_bluetooth_device_list_request();
		int id = __action_bluetooth_disconnect_id2focus();
		action_lv_group_focus(id);
		//memset(g_bluetooth_info.name, 0, sizeof(g_bluetooth_info.name));
		//bluetooth_connected_device_display(g_bluetooth_info.name);
	} else if (key == ACTION_USER_EVENT_INQUIRY_DEVICE_COMPLITE) {
		__action_bluetooth_device_list_request();
		bluetooth_loading_animation_close();
	} else if (key == ACTION_USER_EVENT_RF_ON_COMPLETE) {
		bluetooth_loading_animation_close();
	} else if (key == ACTION_TIMER_USER_EVENT_SETTING_MENU_EXIT) {
		if (bluetooth_loading_animation_is_running())
			return ;
		action_lv_group_focus(g_setting_bluetooth_objs[0]);
		return action_pop_screen(LV_SCR_LOAD_ANIM_NONE, 0, 0);
	}
}

void action_setting_bluetooth_on_screen_unload(void *flowState, lv_event_t *e)
{
}

static void __action_handle_bluetooth_device_list(void *flowState, lv_event_t *e)
{
	int id = FLOW_USER_DATA_ID(e->user_data);
	int i = 0;
	switch (id) {
	case WIDGET_ID_IDC_SETTING_BLUETOOTH_ITEM1:
		i = 0;
		break;
	case WIDGET_ID_IDC_SETTING_BLUETOOTH_ITEM2:
		i = 1;
		break;
	case WIDGET_ID_IDC_SETTING_BLUETOOTH_ITEM3:
		i = 2;
		break;
	case WIDGET_ID_IDC_SETTING_BLUETOOTH_ITEM4:
		i = 3;
		break;
	case WIDGET_ID_IDC_SETTING_BLUETOOTH_ITEM5:
		i = 4;
		break;
	case WIDGET_ID_IDC_SETTING_BLUETOOTH_ITEM6:
		i = 5;
		break;
	case WIDGET_ID_IDC_SETTING_BLUETOOTH_ITEM7:
		i = 6;
		break;
	default:
		break;
	}
	int title_index = get_other_device_title_index();
	if (i < title_index) {
		__action_bluetooth_device_opt_entry(i);
	} else if (i > title_index) {
	/* Map clicked list item to inquiry list index and sync selection */
		int visible_idx = i - (title_index + 1);
		if (visible_idx < 0)
			visible_idx = 0;
		if (visible_idx >= g_other_device_list_ctrl.obj_ctrl.depth)
			visible_idx = g_other_device_list_ctrl.obj_ctrl.depth - 1;

		int index = g_other_device_list_ctrl.obj_ctrl.top + visible_idx;
		if (index >= 0 && index < (int)g_other_device_list_ctrl.device_list.size()) {
			g_other_device_list_ctrl.obj_ctrl.index = visible_idx;
			g_other_device_list_ctrl.obj_ctrl.pos = index;
			__action_bluetooth_connect(flowState, e, DEVICE_LIST_TYPE_INQUIRIED);
			bluetooth_loading_animation_open(flowState, e, ANIMATION_TYPE_CONNECT);
		}
	}
}

void action_setting_bluetooth_on_click(void *flowState, lv_event_t *e)
{
	int id = FLOW_USER_DATA_ID(e->user_data);
	int group = FLOW_USER_DATA_EXTRA(e->user_data);
	if (id == WIDGET_ID_IDC_SETTING_BLUETOOTH_RETURN) {
		delete_groups();
		return action_pop_screen(LV_SCR_LOAD_ANIM_NONE, 0, 0);
	}
	if (group == 2 || group == 3 || group == 1 && id == WIDGET_ID_IDC_SETTING_BLUETOOTH_TAB_BLUETOOTH)
		action_lv_group_focus(id);
	if (group == 3) {
		return __action_handle_bluetooth_device_list(flowState, e);
	} else if (id == WIDGET_ID_IDC_SETTING_BLUETOOTH_MODE) {
		/* bluetooth radio freq on / off */
		__action_bluetooth_rf_onoff(flowState, e);
		return;
	} else if (id == WIDGET_ID_IDC_SETTING_BLUETOOTH_SPEAKER_SET) {
		/* bluetooth speaker entry */
		__action_bluetooth_speaker_mode_entry(flowState, e);
		action_transfer_session_all(SCREEN_ID_IDD_SETTING_BLUETOOTH_SPEAKER);
		ScreenArgs args;
		args.Push("opacity", g_bg_opacity);
		args.Push("session_id", g_bluetooth_session_id);
		action_set_screen_load_args(SCREEN_ID_IDD_SETTING_BLUETOOTH_SPEAKER, args);
		return action_replace_screen(SCREEN_ID_IDD_SETTING_BLUETOOTH_SPEAKER, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (id == WIDGET_ID_IDC_SETTING_BLUETOOTH_SEARCH) {
		__action_bluetooth_search_device(flowState, e);
		bluetooth_loading_animation_open(flowState, e, ANIMATION_TYPE_SCAN);
		return;
	} else if (id == WIDGET_ID_IDC_SETTING_BLUETOOTH_TAB_VIDEO) {
		delete_groups();
		action_transfer_session_all(SCREEN_ID_IDD_SETTING_VIDEO);
		action_set_screen_load_args(SCREEN_ID_IDD_SETTING_VIDEO, ScreenArgs("opacity", g_bg_opacity));
		return action_replace_screen(SCREEN_ID_IDD_SETTING_VIDEO, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (id == WIDGET_ID_IDC_SETTING_BLUETOOTH_TAB_AUDIO) {
		delete_groups();
		action_transfer_session_all(SCREEN_ID_IDD_SETTING_AUDIO);
		action_set_screen_load_args(SCREEN_ID_IDD_SETTING_AUDIO, ScreenArgs("opacity", g_bg_opacity));
		return action_replace_screen(SCREEN_ID_IDD_SETTING_AUDIO, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (id == WIDGET_ID_IDC_SETTING_BLUETOOTH_TAB_SYSTEM) {
		delete_groups();
		action_transfer_session_all(SCREEN_ID_IDD_SETTING_SYSTEM);
		action_set_screen_load_args(SCREEN_ID_IDD_SETTING_SYSTEM, ScreenArgs("opacity", g_bg_opacity));
		return action_replace_screen(SCREEN_ID_IDD_SETTING_SYSTEM, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (id == WIDGET_ID_IDC_SETTING_BLUETOOTH_TAB_KEYSTONE) {
		delete_groups();
		action_transfer_session_all(SCREEN_ID_IDD_SETTING_KEYSTONE);
		action_set_screen_load_args(SCREEN_ID_IDD_SETTING_KEYSTONE, ScreenArgs("opacity", g_bg_opacity));
		return action_replace_screen(SCREEN_ID_IDD_SETTING_KEYSTONE, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	} else if (id == WIDGET_ID_IDC_SETTING_BLUETOOTH_DEVICE_OPT_ITEM1) {
		__action_bluetooth_ignore(flowState, e);
		__action_bluetooth_device_list_request();

		show_device_item_opt(false);
		action_lv_group_defocus(g_group);
		g_group = action_input_set_group(g_setting_bluetooth_group);

		/*exit device opt menu reset var_idv_my_device_sel_idx */
		set_var_idv_my_device_sel_idx(0);

		int id = __action_bluetooth_ignore_id2focus();
		action_lv_group_focus(id);
		memset(g_bluetooth_info.name, 0, sizeof(g_bluetooth_info.name));
		bluetooth_connected_device_display(g_bluetooth_info.name);
	} else if (id == WIDGET_ID_IDC_SETTING_BLUETOOTH_DEVICE_OPT_ITEM2) {
		/* click on my device connect / disconnect opt */
		if (get_select_device_item_status() == HSVC_BT_DEVICE_STATUS_CONNECTED) {
			__action_bluetooth_disconnect(flowState, e);
		} else {
			__action_bluetooth_connect(flowState, e, DEVICE_LIST_TYPE_SAVED);
			bluetooth_loading_animation_open(flowState, e, ANIMATION_TYPE_CONNECT);
		}
		show_device_item_opt(false);
		action_lv_group_defocus(g_group);
		g_group = action_input_set_group(g_setting_bluetooth_group);
	}
}
#else
void action_setting_bluetooth_on_click(void *flowState, lv_event_t * e) { }
void action_setting_bluetooth_on_key(void *flowState, lv_event_t * e) { }
void action_setting_bluetooth_on_screen_load(void *flowState, lv_event_t * e) { }
void action_setting_bluetooth_on_screen_unload(void *flowState, lv_event_t * e) { }
#endif
