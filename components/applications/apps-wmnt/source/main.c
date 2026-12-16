/*
 * wMntA3100 application skeleton for hcrtos.
 *
 * Version:  V0.01
 * Date:     2026-12-11
 * ChangeLog:
 *   V0.01 (2026-12-11): Temporary minimal build. Removed the redundant
 *                       bluetooth/ble_drv.h include (no ble_drv call here).
 *                       Startup/console-command flow unchanged.
 *   V3.13 (2026-12-11): Version synced with app V3.13 (test_key V1.3: 500ms
 *                       global scan freeze after a click); logic unchanged.
 *   V3.12 (2026-12-11): Version synced with app V3.12 (BLE moved to bluetooth/
 *                       + UP/DOWN TXPOWER logic); include path updated.
 *   V3.11 (2026-12-11): Version synced with app V3.11 (click display names
 *                       now "UP"/"DOWN"); logic unchanged.
 *   V3.10 (2026-12-11): Version synced with app V3.10 (key-id macros renamed
 *                       to TEST_KEY_UP/DOWN); logic unchanged.
 *   V3.9 (2026-12-10): Version synced with app V3.9 (test_key click queue,
 *                      10ms loop, ble_at SRDATA); logic unchanged.
 *   V3.8 (2026-12-10): Version synced with app V3.8 (L2/L5 key polling thread
 *                      added via new wmnt_key module); logic unchanged.
 *   V3.7 (2026-12-09): Version synced with app V3.7 (startup local-name print
 *                      + periodic TXPOWER refresh in wmnt_thread); logic unchanged.
 *   V3.6 (2026-12-09): Version synced with ble_at V3.6; logic unchanged.
 *   V3.5 (2026-12-08): Version synced with ble_at V3.5; logic unchanged.
 *   V3.2 (2026-12-07): Version synced with local-name auto-config; logic unchanged.
 *   V1.5 (2026-12-02): Include main.h for shared WMNT_APP_VERSION. main.c
 *                      itself does not print the version; logic unchanged.
 *   V1.4 (2026-12-02): Keep app version in sync with wmnt_thread.c V1.4
 *                      (delay switched to msleep). main.c logic unchanged.
 *   V1.3 (2026-12-02): Keep app version in sync with wmnt_thread.c V1.3
 *                      (periodic numbered print). main.c logic unchanged.
 *   V1.2 (2026-12-02): Fully follow apps-hcscreen/source/main.rtos.c:
 *                      console callback wmnt_main() creates a pthread
 *                      running wmnt_thread() with stack 0x10000, and the
 *                      business entity is moved out to wmnt_thread.c.
 *   V1.1 (2026-12-02): Startup print is now triggered by console command
 *                      "wmnt" instead of running automatically at power-on.
 *   V1.0 (2026-12-01): First skeleton. app_main framework copied from apps-avp;
 *                      print one line on startup to verify the app is loaded.
 */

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
#include <kernel/delay.h> /* msleep() */
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include <pthread.h>

#include "main.h" /* shared WMNT_APP_VERSION */

static void app_main(void *pvParameters);
extern void *wmnt_thread(void *arg);

int main(void)
{
    xTaskCreate(app_main, (const char *)"app_main", configTASK_STACK_DEPTH,
                NULL, portPRI_TASK_NORMAL, NULL);

    vTaskStartScheduler();

    abort();
    return 0;
}

/*
 * Console command callback for "wmnt": creates the wmnt business thread.
 * Reference: apps-hcscreen/source/main.rtos.c -> hcscreenapp_main().
 */
int wmnt_main(int argc, char **argv)
{
    pthread_t pid;
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, 0x10000);
    pthread_create(&pid, &attr, wmnt_thread, NULL);
    pthread_attr_destroy(&attr);
    return 0;
}

/* 新增：照 hcscreen 范例，用 __initcall 自启线程 */
// static int wmnt_auto_start(void)
// {
//     msleep(5000);
//     wmnt_main(0, NULL);
//     return 0;
// }
// __initcall(wmnt_auto_start)

static void app_main(void *pvParameters)
{
    assert(module_init("all") == 0);

    /* Set default time zone is GMT+8 */
    setenv("TZ", CONFIG_APP_TIMEZONE, 1);
    tzset();

    console_init();
    /* Power-on will NOT run wmnt: it runs only when "wmnt" is typed.
     * hcscreen registers here and relies on __initcall for auto-start;
     * we enable the command registration and omit __initcall on purpose. */
    console_register_cmd(NULL, "wmnt", wmnt_main, CONSOLE_CMD_MODE_SELF, "wmnt");
    /* Console loop */
    console_start();

    /* Program should not run to here. */
    for (;;)
    {
        msleep(1000);
    }

    /* Delete current thread. */
    vTaskDelete(NULL);
}
