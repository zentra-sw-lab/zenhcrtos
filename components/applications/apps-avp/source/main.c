
#include <generated/br2_autoconf.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/unistd.h>
#include <fcntl.h>
#include <kernel/elog.h>
#include <sys/poll.h>
#include <kernel/module.h>
#include <kernel/io.h>
#include <kernel/lib/console.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

extern int hdmi_net_display_go(int argc, char **argv);

static void app_main(void *pvParameters);
int main(void)
{
	xTaskCreate(app_main, (const char *)"app_main", configTASK_STACK_DEPTH,
		    NULL, portPRI_TASK_NORMAL, NULL);

	vTaskStartScheduler();

	abort();
	return 0;
}

// 新增包装函数
//static int hdmi_net_display_go_cmd(int argc, char **argv)
//{
    // 你原来函数需要的 void* 参数，这里按需传 NULL 或者自己定义
//    return hdmi_net_display_go(NULL);
//}

static void app_main(void *pvParameters)
{
	assert(module_init("all") == 0);

	/* Set default time zone is GMT+8 */
	setenv("TZ", CONFIG_APP_TIMEZONE, 1);
	tzset();

	console_init(); 

	//console_register_cmd(NULL, "wmnt", hdmi_net_display_go, CONSOLE_CMD_MODE_SELF, "wmnt");
	/* Console loop */
	console_start();

	/* Program should not run to here. */
	for (;;);

	/* Delete current thread. */
	vTaskDelete(NULL);
}
