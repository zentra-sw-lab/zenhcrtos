#include "player.h"

#include <pthread.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <lvgl/lvgl/lvgl.h>

#include <lvgl/hc-porting/hc_lvgl_init.h>
static pthread_mutex_t model_lock = PTHREAD_MUTEX_INITIALIZER;
static char device_name[32] = "CTXScreen";
static ctxscreen_phase_t phase;
static int startup_error;
static bool video_playing, show_demo;

void ctxscreen_screen_event(const ctxscreen_event_t *event)
{
    pthread_mutex_lock(&model_lock);
    switch (event->type) {
    case CTXSCREEN_EVENT_AUTH_FAILED:
        show_demo = true;
        break;
    case CTXSCREEN_EVENT_PHASE_CHANGED:
        phase = (ctxscreen_phase_t)event->value;
        break;
    case CTXSCREEN_EVENT_VIDEO_STATE:
        video_playing = event->value != 0;
        break;
    default:
        break;
    }
    pthread_mutex_unlock(&model_lock);
}

void ctxscreen_screen_update(const char *name, int error)
{
    pthread_mutex_lock(&model_lock);
    if (name) snprintf(device_name, sizeof(device_name), "%s", name);
    startup_error = error;
    pthread_mutex_unlock(&model_lock);
}

static void *draw(void *arg)
{
    (void)arg;
    if (hc_lvgl_init()) {
        puts("[CTX] status screen initialization failed");
        return NULL;
    }
    lv_obj_t *screen = lv_scr_act();
    lv_obj_set_style_bg_opa(screen, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_opa(screen, LV_OPA_TRANSP, 0);
    lv_disp_set_bg_opa(NULL, LV_OPA_TRANSP);
    lv_obj_t *label = lv_label_create(screen);
    lv_obj_set_style_text_color(label, lv_color_white(), 0);
    lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_center(label);
    lv_obj_t *demo = lv_label_create(lv_layer_top());
    lv_label_set_text(demo, "DEMO");
    lv_obj_set_style_text_color(demo, lv_color_hex(0xff2020), 0);
    lv_obj_set_style_text_font(demo, &lv_font_montserrat_32, 0);
    lv_obj_align(demo, LV_ALIGN_TOP_MID, 0, 16);
    lv_obj_add_flag(demo, LV_OBJ_FLAG_HIDDEN);
    bool demo_visible = false;
    char previous[100] = "";
    static const char *const states[] = {"Stopped", "Waiting for Wi-Fi adapter",
        "Ready for Wi-Fi Direct", "Wi-Fi Direct connected", "Authenticating",
        "Opening media channels", "Waiting for video"};
    for (;;) {
        pthread_mutex_lock(&model_lock);
        char text[100];
        if (show_demo)
            snprintf(text, sizeof(text), "%s", device_name);
        else if (startup_error)
            snprintf(text, sizeof(text), "%s\nStartup error %d", device_name, startup_error);
        else if (phase == CTXSCREEN_RECEIVING && video_playing)
            text[0] = 0;
        else
            snprintf(text, sizeof(text), "%s\n%s", device_name, states[phase]);
        bool demo_requested = show_demo;
        pthread_mutex_unlock(&model_lock);
        if (demo_requested && !demo_visible) {
            lv_obj_clear_flag(demo, LV_OBJ_FLAG_HIDDEN);
            demo_visible = true;
        }
        if (strcmp(previous, text)) {
            lv_label_set_text(label, text);
            lv_obj_center(label);
            snprintf(previous, sizeof(previous), "%s", text);
        }
        lv_task_handler();
        usleep(20000);
    }
    return NULL;
}

void ctxscreen_screen_start(void)
{
    pthread_t thread;
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, 32768);
    pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
    int err = pthread_create(&thread, &attr, draw, NULL);
    pthread_attr_destroy(&attr);
    if (err) printf("[CTX] status screen thread error=%d\n", err);
}
