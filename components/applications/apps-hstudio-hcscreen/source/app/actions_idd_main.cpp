#include "screens.h"
#ifdef CONFIG_ENABLE_SCREEN_ID_IDD_MAIN

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <stdarg.h>
#include <pthread.h>
#include <vector>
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

static lv_group_t *g_group;
static int32_t g_main_objs[] = {
	WIDGET_ID_IDD_MAIN, 
};

static HSVC::SystemPropertyApi *g_system_prop = nullptr;

static void init_display_items(void)
{
	if (!g_group)
		g_group = action_lv_group_create(g_main_objs, ACTION_ARRAY_SIZE(g_main_objs));
	g_group = action_input_set_group(g_group);
}

static void action_on_screen_load_main(const ScreenArgs &args, void *flowState, lv_event_t * e)
{
	init_display_items();

	if (!g_system_prop)
		g_system_prop = new HSVC::SystemPropertyApi();

	int airp2p_en = g_system_prop->GetAirP2pEn();
	if (airp2p_en)
		action_push_screen(SCREEN_ID_IDD_P2P, LV_SCR_LOAD_ANIM_NONE, 0, 0);
	else
		action_push_screen(SCREEN_ID_IDD_WIRELESSCAST, LV_SCR_LOAD_ANIM_NONE, 0, 0);
}

void action_main_on_screen_load(void *flowState, lv_event_t * e)
{
	action_exec_screen_load(action_on_screen_load_main, flowState, e);
}

void action_main_on_screen_unload(void *flowState, lv_event_t * e)
{
}

void action_main_on_key(void *flowState, lv_event_t * e)
{
	uint32_t key = action_key_event_get_key(e);
}

#endif
