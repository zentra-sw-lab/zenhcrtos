#include <unistd.h>
#include <stdlib.h>
#include <poll.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <pthread.h>
#include <sys/ioctl.h>
#ifdef __linux__
#include <linux/input.h>
#else
#include <hcuapi/input.h>
#endif
#include "lvgl/lvgl.h"

extern void ui_input_keypad_set_group(lv_group_t *group);

lv_group_t *actions_input_set_group(lv_group_t *group)
{
	if (lv_group_get_focused(group)) {
		lv_group_focus_obj(lv_group_get_focused(group));
		lv_obj_add_state(lv_group_get_focused(group), (lv_state_t)(LV_STATE_FOCUSED | LV_STATE_FOCUS_KEY));
	}
	ui_input_keypad_set_group(group);
	//ui_input_enc_set_group(group);
	return group;
}

