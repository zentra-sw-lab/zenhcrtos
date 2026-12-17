/*
 * wMntA3100 - wmnt business thread (temporary minimal build)
 *
 * Version:  V0.01
 * Date:     2026-12-11
 * ChangeLog:
 *   V0.01 (2026-12-11): Temporary minimal build. All BLE (AT client + UART
 *                       driver) and key (test_key) functions and files were
 *                       removed; the thread now prints one startup line and
 *                       then idles in a 1s-per-tick loop. main.c / main.h /
 *                       Makefile are cleaned of the removed dependencies.
 */

#include <stdio.h>
#include <kernel/delay.h> /* msleep() */

#include "main.h" /* WMNT_APP_VERSION */

/*
 * Business thread body, created by wmnt_main() via pthread_create().
 * Minimal version: print the startup line once, then idle forever.
 * The 1s sleep keeps the thread alive without consuming CPU.
 */
void *wmnt_thread(void *arg)
{
    printf("hello world my is wMnt! (apps-wmnt %s) \r\n", WMNT_APP_VERSION);

    /* Idle loop: nothing to do in the minimal build; sleep 1s per tick. */
    while (1) {
        msleep(1000);
    }

    return NULL; /* unreachable */
}
