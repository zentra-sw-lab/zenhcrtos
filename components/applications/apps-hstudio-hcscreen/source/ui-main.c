#include <generated/br2_autoconf.h>
#include <stdio.h>
#include "lvgl/lvgl.h"
#include "lv_drivers/display/fbdev.h"
#include <unistd.h>
#include <pthread.h>
#include <time.h>
#include <sys/time.h>
#include <signal.h>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <kernel/fb.h>
#include <kernel/module.h>
#include <kernel/lib/console.h>
#include <lvgl/hc-porting/hc_lvgl_init.h>
#include <kernel/delay.h>
#include "ui.h"
#include "actions_common.h"

extern void ui_input_pointer_init();
extern void ui_input_keypad_init();
extern lv_group_t *actions_input_set_group(lv_group_t *group);
/* Wrapper function to ensure proper execution order:
 * 1. eez_flow_tick() - process flow system
 * 2. action_process_pending_screen_change() - execute pending screen changes
 * 3. tick_screen() - tick current screen (needs to run after screen change)
 *
 * This wrapper ensures screen changes happen at the right time.
 * The key is that action_process_pending_screen_change() must be called
 * AFTER eez_flow_tick() but BEFORE tick_screen().
 */
static void ui_tick_wrapper(void)
{
	extern void eez_flow_tick(void);
	extern void tick_screen(int screen_index);
	extern int16_t g_currentScreen;

	/* Step 1: Process flow system */
	eez_flow_tick();

	/* Step 2: Process pending screen changes (must be after eez_flow_tick, before tick_screen) */
	action_process_pending_screen_change();

	/* Step 3: Tick current screen (needs to run after screen change) */
	tick_screen(g_currentScreen);
}

static void *ui_task(void *pvParameters)
{
	static lv_group_t *group;
	hc_lvgl_init();
	group = lv_group_create();
	lv_group_set_default(group);
	ui_input_pointer_init();
	ui_input_keypad_init();
	actions_input_set_group(lv_group_get_default());
	ui_init();

	while (1) {
		/* Use wrapper to ensure proper execution order */
		ui_tick_wrapper();
		uint32_t time_till_next = lv_timer_handler();
		usleep(time_till_next * 1000);
	}

	return NULL;
}

#ifdef __HCRTOS__
static int ui_auto_start(void)
{
	pthread_t thread_id;
	pthread_attr_t attr;
	pthread_attr_init(&attr);
	pthread_attr_setstacksize(&attr, 0x2000);
	pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
	assert(pthread_create(&thread_id, &attr, ui_task, NULL) == 0);
	pthread_attr_destroy(&attr);
	return 0;
}

static int ui_start(int argc, char *argv[])
{
	return ui_auto_start();
}
//__initcall(ui_auto_start)
CONSOLE_CMD(app, NULL, ui_start, CONSOLE_CMD_MODE_SELF, "app entry")
#else
int main(int argc, char *argv[])
{
	ui_task(NULL);
	return 0;
}
#endif
