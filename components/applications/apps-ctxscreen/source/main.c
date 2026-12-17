/*
 * CTXScreen wireless extended display - application entry.
 *
 * Version:  V0.01
 * Date:     2026-12-13
 * ChangeLog:
 *   V0.01 (2026-12-13): Merged the temporary minimal wmnt business thread
 *                       (wmnt_thread.c / main.h, V0.01) into this app so both
 *                       CTXScreen and wmnt run in one image. Added the "wmnt"
 *                       console command and its pthread start callback; the
 *                       wmnt main()/entry framework is intentionally NOT copied
 *                       (single app: one main(), one scheduler, one console).
 */

#include "player.h"
#include "receiver_module.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h> /* wmnt_main() creates the wmnt business thread */
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <kernel/module.h>
#include <kernel/lib/console.h>
#include <kernel/lib/fdt_api.h>
#include <hudi/hudi_com.h>
#include <hudi/hudi_flash.h>

static ctxscreen_context_t *receiver;

static ctxscreen_display_config_t read_display_config(void)
{
    ctxscreen_display_config_t display = {
        .resolution = CTXSCREEN_DISPLAY_1920X1080,
        .fps = 60,
        .bitrate_bps = 12000000
    };
    int node = fdt_node_probe_by_path("/hcrtos/ctxscreen");
    if (node >= 0) {
        u32 value;
        if (!fdt_get_property_u_32_index(node, "resolution", 0, &value))
            display.resolution = value;
        if (!fdt_get_property_u_32_index(node, "fps", 0, &value))
            display.fps = value;
        if (!fdt_get_property_u_32_index(node, "bitrate", 0, &value))
            display.bitrate_bps = value;
    }
    printf("[CTX] display config: source=%s resolution=%u fps=%u bitrate=%u bps\n",
           node >= 0 ? "/hcrtos/ctxscreen" : "defaults", (unsigned)display.resolution,
           (unsigned)display.fps, (unsigned)display.bitrate_bps);
    return display;
}

static void receiver_event(void *user, const ctxscreen_event_t *event)
{
    (void)user;
    ctxscreen_player_event(event);
    ctxscreen_screen_event(event);
}

static int prepare_receiver(void)
{
    int err = ctxscreen_load_module();
    if (err)
        return err;

    hudi_handle flash = NULL;
    unsigned char uid[16] = {0};
    unsigned length = 0;
    if (hudi_flash_open(&flash, HUDI_FLASH_TYPE_NOR))
        return ENODEV;
    err = hudi_flash_uid_read(flash, uid, &length);
    hudi_flash_close(flash);
    if (err || length < 8) return ENODEV;
    char serial[17];
    for (unsigned i = 0; i < 8; ++i)
        snprintf(serial + 2 * i, 3, "%02x", uid[i]);
    ctxscreen_config_t cfg = {0};
    memcpy(cfg.device_id, serial, sizeof(cfg.device_id));
    snprintf(cfg.display_name, sizeof(cfg.display_name), "CTXScreen-%.6s", serial + 10);
    cfg.display = read_display_config();
    cfg.media_transport = CTXSCREEN_APP_MEDIA_TRANSPORT;
    cfg.audio_codec = CTXSCREEN_APP_AUDIO_CODEC;
    cfg.event_notify = receiver_event;
    printf("[CTX] receiver %s A/V transport=%s\n", cfg.display_name,
           cfg.media_transport == CTXSCREEN_MEDIA_TRANSPORT_TCP ? "TCP" : "UDP");
    err = ctxscreen_api->create(&cfg, &receiver);
    if (!err) {
        err = ctxscreen_api->set_av_callbacks(receiver, &ctxscreen_player, NULL);
        if (err) {
            ctxscreen_api->destroy(receiver);
            receiver = NULL;
        } else {
            ctxscreen_player_start_stats();
        }
    }
    ctxscreen_screen_update(cfg.display_name, err);
    return err;
}

static int start_receiver(void)
{
    int err = receiver ? 0 : prepare_receiver();
    if (!err) err = ctxscreen_api->start(receiver);
    ctxscreen_screen_update(NULL, err == EBUSY ? 0 : err);
    return err;
}

static int command(int argc, char **argv)
{
    ctxscreen_status_t status = {0};
    int err = 0;
    if (argc >= 2 && !strcmp(argv[1], "volume")) {
        if (argc == 2) return ctxscreen_player_volume(-1) ? -1 : 0;
        if (argc == 3) {
            char *end;
            long value = strtol(argv[2], &end, 10);
            if (end != argv[2] && !*end && value >= 0 && value <= 100)
                return ctxscreen_player_volume((int)value) ? -1 : 0;
        }
        puts("ctxscreen volume [0-100]");
        return -1;
    }
    if (argc == 2 && !strcmp(argv[1], "tone")) {
        if (receiver && !ctxscreen_api->get_status(receiver, &status) && status.session_id) {
            puts("[CTX] Disconnect the display session before running the I2SO tone test.");
            return -1;
        }
        return ctxscreen_player_tone() ? -1 : 0;
    }
    if (argc != 2) {
        puts("ctxscreen status|start|stop|disconnect|volume [0-100]|tone");
        return -1;
    }
    if (!strcmp(argv[1], "start"))
        err = start_receiver();
    else if (!receiver)
        err = ENODEV;
    else if (!strcmp(argv[1], "stop"))
        err = ctxscreen_api->stop(receiver, 5000);
    else if (!strcmp(argv[1], "status")) {
        ctxscreen_api->get_status(receiver, &status);
        printf("[CTX] phase=%d session=%llu video=%llu audio=%llu error=%d\n",
               status.phase, (unsigned long long)status.session_id, (unsigned long long)status.video_frames,
               (unsigned long long)status.audio_packets, status.last_error);
        ctxscreen_player_status();
    } else if (!strcmp(argv[1], "disconnect")) {
        ctxscreen_api->get_status(receiver, &status);
        err = ctxscreen_api->disconnect(receiver, status.session_id);
    } else {
        err = EINVAL;
    }
    if (err) printf("[CTX] %s error=%d\n", argv[1], err);
    return err ? -1 : 0;
}

/* wmnt business thread, merged from apps-wmnt (minimal build V0.01). */
extern void *wmnt_thread(void *arg);

/*
 * Console command callback for "wmnt": creates the wmnt business thread.
 * Copied from apps-wmnt/source/main.c. Only the thread creation is kept;
 * module_init/console_init/console_start belong to this app's app_main().
 */
static int wmnt_main(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    pthread_t pid;
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, 0x10000);
    pthread_create(&pid, &attr, wmnt_thread, NULL);
    pthread_attr_destroy(&attr);
    return 0;
}

static void app_main(void *arg)
{
    (void)arg;
    int init = module_init("all");
    console_init();
    //console_register_cmd(NULL, "ctxscreen", command, CONSOLE_CMD_MODE_SELF, "CTXScreen receiver");
    console_register_cmd(NULL, "wmnt", wmnt_main, CONSOLE_CMD_MODE_SELF, "wmnt");
    int err = init ? EIO : start_receiver();
    if (err) printf("[CTX] startup error=%d\n", err);
    ctxscreen_screen_start();
    console_start();
    vTaskDelete(NULL);
}

int main(void)
{
    xTaskCreate(app_main, "ctxscreen-main", 4096, NULL, portPRI_TASK_NORMAL, NULL);
    vTaskStartScheduler();
    abort();
}
