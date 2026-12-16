#include "screens.h"
#include "actions.h"
#ifdef CONFIG_ENABLE_SCREEN_ID_IDD_FACTORY_HW_INFO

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

static lv_group_t *g_group;
static HSVC::DisMgrApi *g_dis_mgr = nullptr;
static HSVC::SysMgrApi *g_sys_mgr = nullptr;
static int32_t g_factory_hw_info_objs[] = {
	WIDGET_ID_IDD_FACTORY_HW_INFO,
};
#define FULL_COLOR_NUM_MAX 9

static void init_display_items(void)
{
	if (!g_group)
		g_group = action_lv_group_create(g_factory_hw_info_objs, ACTION_ARRAY_SIZE(g_factory_hw_info_objs));
	action_input_set_group(g_group);
}

static void __action_on_screen_load_main(const ScreenArgs &args, void *flowState, lv_event_t *e)
{
	init_display_items();
	if (!g_dis_mgr)
		g_dis_mgr = new HSVC::DisMgrApi();
	if (!g_sys_mgr)
		g_sys_mgr = new HSVC::SysMgrApi();
	idv_struct_factory_setting_dataValue factory_data = flow::getGlobalVariable(FLOW_GLOBAL_VARIABLE_IDV_FACTORY_SETTING_DATA);
	HsvcSysMgrHwInfo hwInfo;
	g_sys_mgr->GetHwInfo(hwInfo);

	HSVC::DisplayPropertyApi dis_pro;
	HsvcMultiDisSrc dis_src;
	dis_pro.GetDisplayMultiScreen(MULTI_DIS_UI1, dis_src);

	HsvcDisplayMgrFlipParam flip_param;
	memset(&flip_param, 0, sizeof(HsvcDisplayMgrFlipParam));
	g_dis_mgr->GetFlipParam(flip_param, dis_src.disType);

	char buf[256];
	memset(buf, 0, 256);
	int len = strlen(hwInfo.info);
	sprintf(buf, "%s", hwInfo.info);
	snprintf(buf + len, 32 ,"Rotate:%d\n", flip_param.fbRotate);
	
	printf("hw_info:%s\n", buf);
	factory_data.hw_info(buf);
}

void action_factory_hw_info_on_screen_load(void *flowState, lv_event_t *e)
{
	action_exec_screen_load(__action_on_screen_load_main, flowState, e);
}

void action_factory_hw_info_on_key(void *flowState, lv_event_t *e)
{
	uint32_t key = action_key_event_get_key(e);
	if (key == HVK_ESCAPE) {
        	action_transfer_session_all(SCREEN_ID_IDD_FACTORY);
		return action_replace_screen(SCREEN_ID_IDD_FACTORY, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	}
}

void action_factory_hw_info_on_click(void *flowState, lv_event_t *e)
{
	int id = FLOW_USER_DATA_ID(e->user_data);
	if (id == WIDGET_ID_IDC_FACTORY_HW_INFO_RETURN) {
        action_transfer_session_all(SCREEN_ID_IDD_FACTORY);
		return action_replace_screen(SCREEN_ID_IDD_FACTORY, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	}
}

void action_factory_hw_info_on_screen_unload(void *flowState, lv_event_t *e)
{
}
#else
void action_factory_hw_info_on_click(void *flowState, lv_event_t * e) { }
void action_factory_hw_info_on_key(void *flowState, lv_event_t * e) { }
void action_factory_hw_info_on_screen_load(void *flowState, lv_event_t * e) { }
void action_factory_hw_info_on_screen_unload(void *flowState, lv_event_t * e) { }
#endif
