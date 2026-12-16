#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <pthread.h>
#include <errno.h>

#include <hccast_com.h>
#include <hccast_log.h>
#include <hccast_acar.h>
#include <hcar/acar_api.h>

#include "hccast_hcar_hotplug.h"
#include "hccast_acar_api.h"

typedef enum
{
    ACAR_MODE_IDLE = 1,
    ACAR_MODE_WIRELESS,
    ACAR_MODE_USB,
} _hccast_acar_mode_e;

typedef enum
{
    ACAR_WL_IDLE = 0,
    ACAR_WL_STARTING,
    ACAR_WL_RUNNING,
    ACAR_WL_CLEANING_UP,
} _hccast_acar_wireless_state_e;

typedef struct
{
    int (*acar_init)(acar_evt_notifer notifier, unsigned int feature);
    int (*acar_deinit)(void);
    int (*acar_usb_aoap_status_get)(void *libusb_handle);
    int (*acar_usb_aoap_switch)(void *libusb_handle);
    int (*acar_usb_aoap_ep_get)(void *libusb_handle, unsigned char *in_endpoint, unsigned char *out_endpoint);
    int (*acar_usb_start)(acar_args_t *config, void *libusb_handle,
                          unsigned char in_ep, unsigned char out_ep);
    int (*acar_usb_stop)(void);
    int (*acar_bt_start)(acar_bt_write_f write_func);
    int (*acar_bt_stop)();
    int (*acar_bt_is_running)(void);
    int (*acar_bt_feed)(unsigned char *data, unsigned int len);
    int (*acar_tcp_start)(acar_args_t *config);
    int (*acar_tcp_stop)(void);
    int (*acar_hid_touch_send)(unsigned short x, unsigned short y, int type);
    int (*acar_hid_button_send)(int code, int pressed, int longpress);
    int (*acar_video_focus_request)(hccast_acar_video_focus_mode_e mode);
    int (*acar_audio_focus_request)(acar_audio_focus_mode_e mode, acar_audio_focus_type_e type);
    int (*acar_audio_output_set)(acar_audio_output_e output);
    int (*acar_audio_output_get)(acar_audio_output_e *output);
    int (*acar_send_byebye)(acar_byebye_reason_e reason);
    int (*acar_update_video_config)(acar_video_resolution_e resolution, acar_video_fps_e fps);
    int (*acar_wireless_projection_reconfigure)(void);
    int (*acar_bt_request_projection_start)(void);
    int (*acar_log_set)(int level);
    int (*acar_log_get)(void);
} _hccast_acar_intf_t;

typedef struct
{
    pthread_mutex_t srv_mutex;
    hccast_acar_evt_notifer notifer;
    _hccast_acar_mode_e mode;
    acar_args_t acar_config;
    int wired_srv_started;
    int wired_srv_connected;
    int bt_srv_started;
    int tcp_srv_connected;
    _hccast_acar_wireless_state_e wireless_state;
    /* Cleanup thread synchronization */
    pthread_t cleanup_thread;
    volatile int cleanup_running;
} _hccast_acar_inst_t;

static _hccast_acar_inst_t *g_acar_inst = NULL;
static _hccast_acar_intf_t g_acar_intf;

static int _hccast_acar_hotplug_callback(hccast_hcar_hotplug_event_e event, void *libusb_dev, void *libusb_handle);

static int _hccast_acar_intf_init(void)
{
    memset(&g_acar_intf, 0, sizeof(g_acar_intf));

#ifdef __HCRTOS__
    g_acar_intf.acar_init                       = acar_init;
    g_acar_intf.acar_deinit                     = acar_deinit;
    g_acar_intf.acar_bt_start                   = acar_bt_start;
    g_acar_intf.acar_bt_stop                    = acar_bt_stop;
    g_acar_intf.acar_bt_is_running              = acar_bt_is_running;
    g_acar_intf.acar_bt_feed                    = acar_bt_feed;
    g_acar_intf.acar_hid_touch_send             = acar_hid_touch_send;
    g_acar_intf.acar_hid_button_send            = acar_hid_button_send;
    g_acar_intf.acar_usb_aoap_status_get        = acar_usb_aoap_status_get;
    g_acar_intf.acar_usb_aoap_switch            = acar_usb_aoap_switch;
    g_acar_intf.acar_usb_aoap_ep_get            = acar_usb_aoap_ep_get;
    g_acar_intf.acar_usb_start                  = acar_usb_start;
    g_acar_intf.acar_usb_stop                   = acar_usb_stop;
    g_acar_intf.acar_tcp_start                  = acar_tcp_start;
    g_acar_intf.acar_tcp_stop                   = acar_tcp_stop;
    g_acar_intf.acar_video_focus_request        = acar_video_focus_request;
    g_acar_intf.acar_audio_focus_request        = acar_audio_focus_request;
    g_acar_intf.acar_audio_output_set           = acar_audio_output_set;
    g_acar_intf.acar_audio_output_get           = acar_audio_output_get;
    g_acar_intf.acar_send_byebye                = acar_send_byebye;
    g_acar_intf.acar_update_video_config        = acar_update_video_config;
    g_acar_intf.acar_wireless_projection_reconfigure = acar_wireless_projection_reconfigure;
    g_acar_intf.acar_bt_request_projection_start = acar_bt_request_projection_start;
    g_acar_intf.acar_log_set                    = acar_set_log_level;
    g_acar_intf.acar_log_get                    = acar_get_log_level;
#else
    hccast_log(LL_ERROR, "ACar Linux TBD\n");
#endif

    return 0;
}

static unsigned int _hccast_acar_feature_translate(hccast_acar_feature_e feature)
{
    unsigned int acar_feature = 0;

    switch (feature)
    {
        case HCCAST_ACAR_FEATURE_WIRELESS_ONLY:
            acar_feature = ACAR_FEATURE_WIRELESS;
            break;

        case HCCAST_ACAR_FEATURE_WIRED_ONLY:
            acar_feature = ACAR_FEATURE_WIRED;
            break;

        case HCCAST_ACAR_FEATURE_WIRELESS_AND_WIRED:
            acar_feature = ACAR_FEATURE_WIRELESS | ACAR_FEATURE_WIRED;
            break;
    }

    return acar_feature;
}

static acar_video_resolution_e _hccast_acar_video_res_acar_translate(hccast_acar_video_res_e res)
{
    acar_video_resolution_e acar_res = ACAR_VIDEO_RESOLUTION_1280x720;

    switch (res)
    {
        case HCCAST_ACAR_VIDEO_RES_800x480:
            acar_res = ACAR_VIDEO_RESOLUTION_800x480;
            break;
        case HCCAST_ACAR_VIDEO_RES_1280x720:
            acar_res = ACAR_VIDEO_RESOLUTION_1280x720;
            break;
        case HCCAST_ACAR_VIDEO_RES_1920x1080:
            acar_res = ACAR_VIDEO_RESOLUTION_1920x1080;
            break;
        case HCCAST_ACAR_VIDEO_RES_2560x1440:
            acar_res = ACAR_VIDEO_RESOLUTION_2560x1440;
            break;
        case HCCAST_ACAR_VIDEO_RES_3840x2160:
            acar_res = ACAR_VIDEO_RESOLUTION_3840x2160;
            break;
        case HCCAST_ACAR_VIDEO_RES_720x1280:
            acar_res = ACAR_VIDEO_RESOLUTION_720x1280;
            break;
        case HCCAST_ACAR_VIDEO_RES_1080x1920:
            acar_res = ACAR_VIDEO_RESOLUTION_1080x1920;
            break;
        case HCCAST_ACAR_VIDEO_RES_1440x2560:
            acar_res = ACAR_VIDEO_RESOLUTION_1440x2560;
            break;
        case HCCAST_ACAR_VIDEO_RES_2160x3840:
            acar_res = ACAR_VIDEO_RESOLUTION_2160x3840;
            break;
    }

    return acar_res;
}

static acar_video_fps_e _hccast_acar_video_fps_acar_translate(hccast_acar_video_fps_e fps)
{
    acar_video_fps_e acar_fps = ACAR_VIDEO_FPS_30;

    switch (fps)
    {
        case HCCAST_ACAR_VIDEO_FPS_30:
            acar_fps = ACAR_VIDEO_FPS_30;
            break;
        case HCCAST_ACAR_VIDEO_FPS_60:
            acar_fps = ACAR_VIDEO_FPS_60;
            break;
    }

    return acar_fps;
}

static void *_hccast_acar_tcp_disconnect_task(void *arg)
{
    (void)arg;

    /* Detach thread to prevent zombie state when it exits */
    pthread_detach(pthread_self());

    if (g_acar_intf.acar_tcp_stop)
    {
        hccast_log(LL_NOTICE, "[ACAR] TCP disconnect task starting cleanup\n");
        g_acar_intf.acar_tcp_stop();

        /* Full TCP cleanup in libhcar-aa also stops RFCOMM.
         * Reset the wireless service state here so the next
         * reconnect path performs a real cold start again. */
        pthread_mutex_lock(&g_acar_inst->srv_mutex);
        g_acar_inst->mode = ACAR_MODE_IDLE;
        g_acar_inst->bt_srv_started = 0;
        g_acar_inst->tcp_srv_connected = 0;
        g_acar_inst->wireless_state = ACAR_WL_IDLE;
        g_acar_inst->cleanup_running = 0;
        pthread_mutex_unlock(&g_acar_inst->srv_mutex);

        hccast_log(LL_NOTICE, "[ACAR] TCP disconnect task completed\n");
    }
    else
    {
        /* No cleanup function, just reset state */
        pthread_mutex_lock(&g_acar_inst->srv_mutex);
        g_acar_inst->cleanup_running = 0;
        pthread_mutex_unlock(&g_acar_inst->srv_mutex);
    }

    return NULL;
}

static void *_hccast_acar_tcp_reconfigure_task(void *arg)
{
    (void)arg;

    pthread_detach(pthread_self());

    if (g_acar_intf.acar_wireless_projection_reconfigure)
    {
        hccast_log(LL_NOTICE, "[ACAR] Wireless reprojection task starting\n");
        g_acar_intf.acar_wireless_projection_reconfigure();

        pthread_mutex_lock(&g_acar_inst->srv_mutex);
        g_acar_inst->mode = ACAR_MODE_IDLE;
        g_acar_inst->tcp_srv_connected = 0;
        g_acar_inst->wireless_state = ACAR_WL_IDLE;
        g_acar_inst->cleanup_running = 0;
        pthread_mutex_unlock(&g_acar_inst->srv_mutex);

        hccast_log(LL_NOTICE, "[ACAR] Wireless reprojection task completed\n");
    }
    else
    {
        pthread_mutex_lock(&g_acar_inst->srv_mutex);
        g_acar_inst->cleanup_running = 0;
        pthread_mutex_unlock(&g_acar_inst->srv_mutex);
    }

    return NULL;
}

static void _hccast_acar_mark_wpp_failed(void *arg)
{
    _hccast_acar_mode_e previous_mode;
    _hccast_acar_wireless_state_e previous_wireless_state;
    int previous_bt_srv_started;
    int previous_tcp_srv_connected;
    int schedule_cleanup = 0;
    uint32_t round_id = (uint32_t)(uintptr_t)arg;

    pthread_mutex_lock(&g_acar_inst->srv_mutex);
    previous_mode = g_acar_inst->mode;
    previous_wireless_state = g_acar_inst->wireless_state;
    previous_bt_srv_started = g_acar_inst->bt_srv_started;
    previous_tcp_srv_connected = g_acar_inst->tcp_srv_connected;
    g_acar_inst->mode = ACAR_MODE_IDLE;
    g_acar_inst->tcp_srv_connected = 0;
    g_acar_inst->bt_srv_started = 0;

    if (g_acar_intf.acar_tcp_stop && !g_acar_inst->cleanup_running &&
        g_acar_inst->wireless_state != ACAR_WL_CLEANING_UP)
    {
        g_acar_inst->wireless_state = ACAR_WL_CLEANING_UP;
        g_acar_inst->cleanup_running = 1;
        schedule_cleanup = 1;
    }
    else if (!g_acar_intf.acar_tcp_stop)
    {
        g_acar_inst->wireless_state = ACAR_WL_IDLE;
    }
    pthread_mutex_unlock(&g_acar_inst->srv_mutex);

    hccast_log(LL_WARNING,
               "[ACAR] WPP failed round=%u, wireless service marked non-reusable "
               "(mode=%d wireless=%d bt=%d tcp=%d, cleanup=%d)\n",
               round_id, previous_mode, previous_wireless_state,
               previous_bt_srv_started, previous_tcp_srv_connected,
               schedule_cleanup);

    if (schedule_cleanup)
    {
        if (pthread_create(&g_acar_inst->cleanup_thread, NULL,
                           _hccast_acar_tcp_disconnect_task, NULL) != 0)
        {
            pthread_mutex_lock(&g_acar_inst->srv_mutex);
            g_acar_inst->wireless_state = ACAR_WL_CLEANING_UP;
            g_acar_inst->cleanup_running = 0;
            pthread_mutex_unlock(&g_acar_inst->srv_mutex);
            hccast_log(LL_ERROR, "[ACAR] Failed to schedule WPP failure cleanup\n");
        }
    }
}

static int _hccast_acar_evt_notifer(acar_event_e evt, void *arg)
{
    hccast_acar_event_e event = 0;
    hccast_acar_event_args_u *parg = NULL;
    hccast_acar_event_args_u m_evt_arg = {0};
    pthread_t tid;
    int ret = 0;

    if (!g_acar_inst || !g_acar_inst->notifer)
    {
        hccast_log(LL_ERROR, "ACar already inited\n");
        return -1;
    }

    switch (evt)
    {
        case ACAR_EVT_INVALID_CERT_WIRED:
            hccast_log(LL_NOTICE, "ACAR_EVT_INVALID_CERT_WIRED(%d)\n", evt);
            event = HCCAST_ACAR_EVT_INVALID_CERT_WIRED;
            parg = NULL;
            break;
        case ACAR_EVT_INVALID_CERT_WIRELESS:
            hccast_log(LL_NOTICE, "ACAR_EVT_INVALID_CERT_WIRELESS(%d)\n", evt);
            event = HCCAST_ACAR_EVT_INVALID_CERT_WIRELESS;
            parg = NULL;
            break;
        case ACAR_EVT_USB_SESSION_START:
            hccast_acar_avplayer_reset();
            g_acar_inst->mode = ACAR_MODE_USB;
            event = HCCAST_ACAR_EVT_USB_SESSION_START;
            parg = NULL;
            break;
        case ACAR_EVT_USB_SESSION_STOP:
            break;
        case ACAR_EVT_USB_CONNECT_FAIL:
            break;
        case ACAR_EVT_BT_RFCOMM_ERROR:
        {
            bool need_tcp_cleanup = false;
            pthread_mutex_lock(&g_acar_inst->srv_mutex);
            if (!g_acar_inst->tcp_srv_connected &&
                g_acar_inst->wireless_state != ACAR_WL_CLEANING_UP)
            {
                need_tcp_cleanup = true;
                g_acar_inst->wireless_state = ACAR_WL_CLEANING_UP;
                g_acar_inst->bt_srv_started = 0;
            }
            pthread_mutex_unlock(&g_acar_inst->srv_mutex);

            if (need_tcp_cleanup && g_acar_intf.acar_tcp_stop)
            {
                hccast_log(LL_WARNING, "[ACAR] RFCOMM error without active TCP session, "
                           "cleaning up TCP listener\n");
                g_acar_intf.acar_tcp_stop();

                pthread_mutex_lock(&g_acar_inst->srv_mutex);
                g_acar_inst->wireless_state = ACAR_WL_IDLE;
                pthread_mutex_unlock(&g_acar_inst->srv_mutex);
            }
            break;
        }
        case ACAR_EVT_WPP_START_SENT:
            event = HCCAST_ACAR_EVT_WPP_START_SENT;
            parg = NULL;
            break;
        case ACAR_EVT_WPP_START_ACCEPTED:
            event = HCCAST_ACAR_EVT_WPP_START_ACCEPTED;
            parg = NULL;
            break;
        case ACAR_EVT_WPP_WIFI_CONNECTED:
            event = HCCAST_ACAR_EVT_WPP_WIFI_CONNECTED;
            parg = NULL;
            break;
        case ACAR_EVT_REPROJECT_TCP_CANDIDATE:
            event = HCCAST_ACAR_EVT_REPROJECT_TCP_CANDIDATE;
            parg = NULL;
            break;
        case ACAR_EVT_REPROJECT_SESSION_ESTABLISHING:
            event = HCCAST_ACAR_EVT_REPROJECT_SESSION_ESTABLISHING;
            parg = NULL;
            break;
        case ACAR_EVT_REPROJECT_SESSION_ESTABLISHED:
            event = HCCAST_ACAR_EVT_REPROJECT_SESSION_ESTABLISHED;
            parg = NULL;
            break;
        case ACAR_EVT_WPP_FAILED:
            _hccast_acar_mark_wpp_failed(arg);
            event = HCCAST_ACAR_EVT_WPP_FAILED;
            parg = NULL;
            break;
        case ACAR_EVT_RECONFIGURE_FAILED:
            event = HCCAST_ACAR_EVT_RECONFIGURE_FAILED;
            parg = NULL;
            break;
        case ACAR_EVT_TCP_SESSION_START:
        {
            int stop_hotplug = 0;

            pthread_mutex_lock(&g_acar_inst->srv_mutex);
            if (g_acar_inst->wired_srv_started && hccast_hcar_hotplug_is_running())
            {
                stop_hotplug = 1;
            }
            g_acar_inst->mode = ACAR_MODE_WIRELESS;
            g_acar_inst->tcp_srv_connected = 1;
            g_acar_inst->wireless_state = ACAR_WL_RUNNING;
            pthread_mutex_unlock(&g_acar_inst->srv_mutex);

            if (stop_hotplug)
            {
                hccast_hcar_hotplug_stop(HCCAST_HCAR_DEV_TYPE_AA);
            }
            hccast_acar_avplayer_reset();
            event = HCCAST_ACAR_EVT_TCP_SESSION_START;
            if (arg)
            {
                strncpy(m_evt_arg.client_ip.ip, (const char *)arg, sizeof(m_evt_arg.client_ip.ip) - 1);
                m_evt_arg.client_ip.ip[sizeof(m_evt_arg.client_ip.ip) - 1] = '\0';
                parg = &m_evt_arg;
            }
            else
            {
                parg = NULL;
            }
            break;
        }
        case ACAR_EVT_TCP_SESSION_STOP:
        case ACAR_EVT_TCP_TRANSPORT_ERROR:
            if (g_acar_inst->mode == ACAR_MODE_WIRELESS)
            {
                if (g_acar_inst->wired_srv_started && !hccast_hcar_hotplug_is_running())
                {
                    hccast_hcar_hotplug_start(HCCAST_HCAR_DEV_TYPE_AA, _hccast_acar_hotplug_callback);
                }
            }
            event = HCCAST_ACAR_EVT_TCP_DISCONNECT;
            break;
        case ACAR_EVT_TCP_CONNECT_FAIL:
        {
            bool need_tcp_cleanup = false;
            pthread_mutex_lock(&g_acar_inst->srv_mutex);
            if (!g_acar_inst->tcp_srv_connected &&
                g_acar_inst->wireless_state != ACAR_WL_CLEANING_UP)
            {
                need_tcp_cleanup = true;
                g_acar_inst->wireless_state = ACAR_WL_CLEANING_UP;
                g_acar_inst->bt_srv_started = 0;
            }
            pthread_mutex_unlock(&g_acar_inst->srv_mutex);

            if (need_tcp_cleanup && g_acar_intf.acar_tcp_stop)
            {
                hccast_log(LL_WARNING, "[ACAR] TCP connect failed without active session, "
                           "cleaning up TCP listener\n");
                g_acar_intf.acar_tcp_stop();

                pthread_mutex_lock(&g_acar_inst->srv_mutex);
                g_acar_inst->wireless_state = ACAR_WL_IDLE;
                pthread_mutex_unlock(&g_acar_inst->srv_mutex);
            }
            break;
        }
        case ACAR_EVT_PROJECTION_START:
            event = HCCAST_ACAR_EVT_MIRROR_START;
            parg = NULL;
            break;
        case ACAR_EVT_PROJECTION_STOP:
            event = HCCAST_ACAR_EVT_MIRROR_STOP;
            parg = NULL;
            break;
        case ACAR_EVT_USB_TRANSPORT_ERROR:
            parg = NULL;
            break;
        case ACAR_EVT_BACK_TO_HOME:
            event = HCCAST_ACAR_EVT_BACK_TO_HOME_MENU;
            parg = NULL;
            break;
    }

    ret = g_acar_inst->notifer(event, parg);

    return ret;
}

static int _hccast_acar_hotplug_callback(hccast_hcar_hotplug_event_e event, void *libusb_dev, void *libusb_handle)
{
    int ret = -1;
    unsigned char in_ep, out_ep;

    if (event == HCCAST_HCAR_HOTPLUG_EVENT_DEVICE_ARRIVED)
    {
        if (g_acar_inst->notifer)
        {
            g_acar_inst->notifer(HCCAST_ACAR_EVT_USB_DEVICE_ADD, NULL);
        }

        if (!g_acar_intf.acar_usb_aoap_status_get(libusb_handle))
        {
            g_acar_intf.acar_usb_aoap_switch(libusb_handle);
            return 0;
        }

        if (0 != g_acar_intf.acar_usb_aoap_ep_get(libusb_handle, &in_ep, &out_ep))
        {
            return 0;
        }

        printf("AOAP EP in(%.2x) out(%.2x)\n", in_ep, out_ep);

        ret = g_acar_intf.acar_usb_start(&g_acar_inst->acar_config, libusb_handle, in_ep, out_ep);
        if (0 == ret)
        {
            g_acar_inst->wired_srv_connected = 1;
            g_acar_inst->mode = ACAR_MODE_USB;
        }

        return 0;
    }

    if (event == HCCAST_HCAR_HOTPLUG_EVENT_DEVICE_LEFT)
    {
        if (g_acar_inst->wired_srv_connected)
        {
            g_acar_intf.acar_usb_stop();
            g_acar_inst->wired_srv_connected = 0;
            g_acar_inst->mode = ACAR_MODE_IDLE;
        }

        if (g_acar_inst->notifer)
        {
            g_acar_inst->notifer(HCCAST_ACAR_EVT_USB_DEVICE_REMOVE, NULL);
        }
    }

    return 0;
}

static int _hccast_acar_args_store(acar_args_t *args, hccast_acar_args_t *config)
{
    memset(args, 0, sizeof(acar_args_t));
    memcpy(args->netif_name, config->netif_name, 16);
    memcpy(args->bt_mac, config->bt_mac, 6);
    memcpy(args->wifi_ssid, config->wifi_ssid, 64);
    memcpy(args->wifi_passwd, config->wifi_passwd, 64);
    memcpy(args->wifi_bssid, config->wifi_bssid, 18);
    memcpy(args->wifi_ip_address, config->wifi_ip_address, 64);

    args->wifi_ch = config->wifi_ch;
    args->video_resolution = config->video_resolution;
    args->video_fps = config->video_fps;
    args->driver_postion = config->driver_postion;
    args->video_density = config->video_density;

    // audio_output is sticky state, not connection parameter, so we need to keep the existing value
    args->audio_output = g_acar_inst->acar_config.audio_output;

    args->av_func._video_open   = hccast_acar_avplayer_video_open;
    args->av_func._video_close  = hccast_acar_avplayer_video_close;
    args->av_func._video_feed   = hccast_acar_avplayer_video_feed;
    args->av_func._audio_open   = hccast_acar_avplayer_audio_open;
    args->av_func._audio_close  = hccast_acar_avplayer_audio_close;
    args->av_func._audio_pause  = hccast_acar_avplayer_audio_pause;
    args->av_func._audio_resume = hccast_acar_avplayer_audio_resume;
    args->av_func._audio_feed   = hccast_acar_avplayer_audio_feed;
    args->av_func._mic_open     = hccast_acar_avplayer_mic_open;
    args->av_func._mic_close    = hccast_acar_avplayer_mic_close;
    args->av_func._mic_read     = hccast_acar_avplayer_mic_read;

    return 0;
}

int hccast_acar_init(hccast_acar_evt_notifer notifier, hccast_acar_feature_e feature)
{
    int ret = -1;

    if (g_acar_inst)
    {
        hccast_log(LL_ERROR, "ACar already inited\n");
        return -1;
    }

    g_acar_inst = (_hccast_acar_inst_t *)malloc(sizeof(_hccast_acar_inst_t));
    memset(g_acar_inst, 0, sizeof(_hccast_acar_inst_t));

    pthread_mutex_init(&g_acar_inst->srv_mutex, NULL);
    g_acar_inst->notifer = notifier;
    g_acar_inst->mode = ACAR_MODE_IDLE;
    g_acar_inst->wireless_state = ACAR_WL_IDLE;

    _hccast_acar_intf_init();

    pthread_mutex_lock(&g_acar_inst->srv_mutex);

    if (g_acar_intf.acar_init)
    {
        ret = g_acar_intf.acar_init(_hccast_acar_evt_notifer, _hccast_acar_feature_translate(feature));
    }

    pthread_mutex_unlock(&g_acar_inst->srv_mutex);

    return ret;
}

int hccast_acar_deinit()
{
    int ret = -1;
    int wait_count = 0;

    if (!g_acar_inst)
    {
        hccast_log(LL_ERROR, "ACar not inited\n");
        return -1;
    }

    /* Wait for cleanup thread to complete (polling) */
    /* Accessing cleanup_running under mutex */
    while (1)
    {
        int running = 0;
        pthread_mutex_lock(&g_acar_inst->srv_mutex);
        running = g_acar_inst->cleanup_running;
        pthread_mutex_unlock(&g_acar_inst->srv_mutex);

        if (!running)
        {
            break;
        }

        if (wait_count == 0)
        {
            hccast_log(LL_NOTICE, "[ACAR] Waiting for cleanup thread to complete before deinit...\n");
        }

        wait_count++;
        if (wait_count % 100 == 0) /* Log every 1 second (approx) */
        {
            hccast_log(LL_WARNING, "[ACAR] Still waiting for cleanup (%d ms)...\n", wait_count * 10);
        }

        usleep(10000); /* 10ms wait */
    }

    if (wait_count > 0)
    {
        hccast_log(LL_NOTICE, "[ACAR] Cleanup thread finished after %d ms\n", wait_count * 10);
    }

    pthread_mutex_lock(&g_acar_inst->srv_mutex);

    if (g_acar_intf.acar_deinit)
    {
        ret = g_acar_intf.acar_deinit();
    }

    pthread_mutex_unlock(&g_acar_inst->srv_mutex);

    return ret;
}

int hccast_acar_usb_start(hccast_acar_args_t *config)
{
    int ret = -1;
    acar_args_t args;
    int need_start = 0;

    if (!g_acar_inst)
    {
        hccast_log(LL_ERROR, "ACar not inited\n");
        return -1;
    }

    pthread_mutex_lock(&g_acar_inst->srv_mutex);

    if (g_acar_intf.acar_usb_start && !g_acar_inst->wired_srv_started)
    {
        _hccast_acar_args_store(&args, config);
        memcpy(&g_acar_inst->acar_config, &args, sizeof(acar_args_t));
        g_acar_inst->wired_srv_started = 1;
        need_start = 1;
    }

    pthread_mutex_unlock(&g_acar_inst->srv_mutex);

    if (need_start)
    {
        ret = hccast_hcar_hotplug_start(HCCAST_HCAR_DEV_TYPE_AA, _hccast_acar_hotplug_callback);
    }

    return ret;
}

int hccast_acar_usb_stop()
{
    int ret = -1;
    int need_stop = 0;

    if (!g_acar_inst)
    {
        hccast_log(LL_ERROR, "ACar not inited\n");
        return -1;
    }

    pthread_mutex_lock(&g_acar_inst->srv_mutex);

    if (g_acar_intf.acar_usb_stop && g_acar_inst->wired_srv_started)
    {
        g_acar_inst->wired_srv_connected = 0;
        g_acar_inst->wired_srv_started = 0;
        if (g_acar_inst->mode == ACAR_MODE_USB)
        {
            g_acar_inst->mode = ACAR_MODE_IDLE;
        }
        need_stop = 1;
    }

    pthread_mutex_unlock(&g_acar_inst->srv_mutex);

    if (need_stop)
    {
        ret = g_acar_intf.acar_usb_stop();
        hccast_hcar_hotplug_stop(HCCAST_HCAR_DEV_TYPE_AA);
    }

    return ret;
}

int hccast_acar_bt_start(hccast_acar_args_t *config, hccast_acar_bt_write_f write_func)
{
    acar_args_t args;
    int bt_running = 0;
    int need_start = 0;
    int ret = 0;

    if (!g_acar_inst)
    {
        hccast_log(LL_ERROR, "ACar not inited\n");
        return -1;
    }

    pthread_mutex_lock(&g_acar_inst->srv_mutex);

    if (g_acar_inst->mode == ACAR_MODE_USB)
    {
        hccast_log(LL_ERROR, "ACar usb connecting\n");
        pthread_mutex_unlock(&g_acar_inst->srv_mutex);
        return -1;
    }

    if (g_acar_inst->wireless_state == ACAR_WL_CLEANING_UP)
    {
        hccast_log(LL_WARNING, "[ACAR] wireless cleanup in progress, rejecting cold start\n");
        pthread_mutex_unlock(&g_acar_inst->srv_mutex);
        return -EBUSY;
    }

    if (g_acar_inst->wireless_state == ACAR_WL_STARTING)
    {
        hccast_log(LL_NOTICE, "[ACAR] wireless BT service start already in progress\n");
        pthread_mutex_unlock(&g_acar_inst->srv_mutex);
        return 0;
    }

    if (g_acar_intf.acar_bt_is_running)
    {
        bt_running = g_acar_intf.acar_bt_is_running();
    }

    if (g_acar_inst->bt_srv_started && !bt_running)
    {
        hccast_log(LL_WARNING,
                   "[ACAR] bt_srv_started is stale while RFCOMM is stopped, forcing cold start\n");
        g_acar_inst->bt_srv_started = 0;
    }

    if (g_acar_intf.acar_bt_start && !g_acar_inst->bt_srv_started)
    {
        _hccast_acar_args_store(&args, config);
        memcpy(&g_acar_inst->acar_config, &args, sizeof(acar_args_t));
        g_acar_inst->wireless_state = ACAR_WL_STARTING;
        need_start = 1;
    }
    else if (g_acar_inst->bt_srv_started)
    {
        hccast_log(LL_NOTICE, "[ACAR] wireless BT service already started, skipping cold start\n");
    }

    pthread_mutex_unlock(&g_acar_inst->srv_mutex);

    if (!need_start)
    {
        return 0;
    }

    ret = g_acar_intf.acar_tcp_start(&args);
    if (0 != ret)
    {
        hccast_log(LL_ERROR, "[ACAR] acar_tcp_start failed\n");
        pthread_mutex_lock(&g_acar_inst->srv_mutex);
        if (g_acar_inst->wireless_state == ACAR_WL_STARTING)
        {
            g_acar_inst->wireless_state = ACAR_WL_IDLE;
        }
        pthread_mutex_unlock(&g_acar_inst->srv_mutex);
        return -1;
    }

    ret = g_acar_intf.acar_bt_start(write_func);
    if (0 != ret)
    {
        hccast_log(LL_ERROR, "[ACAR] acar_bt_start failed\n");
        if (g_acar_intf.acar_tcp_stop)
        {
            g_acar_intf.acar_tcp_stop();
        }
        pthread_mutex_lock(&g_acar_inst->srv_mutex);
        g_acar_inst->bt_srv_started = 0;
        g_acar_inst->tcp_srv_connected = 0;
        g_acar_inst->wireless_state = ACAR_WL_IDLE;
        pthread_mutex_unlock(&g_acar_inst->srv_mutex);
        return -1;
    }

    pthread_mutex_lock(&g_acar_inst->srv_mutex);
    g_acar_inst->bt_srv_started = 1;
    if (g_acar_inst->wireless_state == ACAR_WL_STARTING)
    {
        g_acar_inst->wireless_state = ACAR_WL_RUNNING;
    }
    pthread_mutex_unlock(&g_acar_inst->srv_mutex);

    hccast_log(LL_NOTICE, "[ACAR] wireless BT service cold-started\n");
    return 0;
}

int hccast_acar_bt_stop()
{
    int ret = -1;
    int bt_running = 0;

    if (!g_acar_inst)
    {
        hccast_log(LL_ERROR, "ACar not inited\n");
        return -1;
    }

    pthread_mutex_lock(&g_acar_inst->srv_mutex);

    if (g_acar_intf.acar_bt_is_running)
    {
        bt_running = g_acar_intf.acar_bt_is_running();
    }

    if (g_acar_intf.acar_bt_stop && (g_acar_inst->bt_srv_started || bt_running))
    {
        ret = g_acar_intf.acar_bt_stop();
        g_acar_inst->bt_srv_started = 0;
        g_acar_inst->wireless_state = ACAR_WL_IDLE;
    }

    pthread_mutex_unlock(&g_acar_inst->srv_mutex);

    return ret;
}

int hccast_acar_bt_is_started(void)
{
    int ret = 0;

    if (!g_acar_inst)
    {
        hccast_log(LL_ERROR, "ACar not inited\n");
        return 0;
    }

    pthread_mutex_lock(&g_acar_inst->srv_mutex);

    if (g_acar_intf.acar_bt_is_running)
    {
        ret = g_acar_intf.acar_bt_is_running();
    }
    else
    {
        ret = g_acar_inst->bt_srv_started;
    }

    pthread_mutex_unlock(&g_acar_inst->srv_mutex);

    return ret ? 1 : 0;
}

int hccast_acar_wireless_connect(hccast_acar_args_t *config, hccast_acar_bt_write_f write_func)
{
    int bt_running = 0;
    int should_retrigger = 0;
    int stale_rfcomm = 0;
    int retry_cleanup = 0;

    if (!g_acar_inst)
    {
        hccast_log(LL_ERROR, "ACar not inited\n");
        return -1;
    }

    pthread_mutex_lock(&g_acar_inst->srv_mutex);

    if (g_acar_inst->mode == ACAR_MODE_USB)
    {
        pthread_mutex_unlock(&g_acar_inst->srv_mutex);
        hccast_log(LL_ERROR, "ACar usb connecting\n");
        return -1;
    }

    if (g_acar_inst->wireless_state == ACAR_WL_CLEANING_UP)
    {
        if (!g_acar_inst->cleanup_running && g_acar_intf.acar_tcp_stop)
        {
            g_acar_inst->cleanup_running = 1;
            retry_cleanup = 1;
        }
        pthread_mutex_unlock(&g_acar_inst->srv_mutex);

        if (retry_cleanup && pthread_create(&g_acar_inst->cleanup_thread, NULL,
                                             _hccast_acar_tcp_disconnect_task, NULL) != 0)
        {
            pthread_mutex_lock(&g_acar_inst->srv_mutex);
            g_acar_inst->cleanup_running = 0;
            pthread_mutex_unlock(&g_acar_inst->srv_mutex);
            hccast_log(LL_ERROR, "[ACAR] Failed to retry wireless cleanup\n");
        }

        hccast_log(LL_WARNING, "[ACAR] wireless cleanup in progress, rejecting connect request\n");
        return -EBUSY;
    }

    if (g_acar_inst->wireless_state == ACAR_WL_STARTING)
    {
        pthread_mutex_unlock(&g_acar_inst->srv_mutex);
        hccast_log(LL_NOTICE, "[ACAR] wireless connect already in progress\n");
        return 0;
    }

    if (g_acar_intf.acar_bt_is_running)
    {
        bt_running = g_acar_intf.acar_bt_is_running();
    }
    else
    {
        bt_running = g_acar_inst->bt_srv_started;
    }

    should_retrigger = bt_running &&
                       g_acar_inst->bt_srv_started &&
                       g_acar_inst->wireless_state == ACAR_WL_RUNNING;
    stale_rfcomm = bt_running && !should_retrigger;

    pthread_mutex_unlock(&g_acar_inst->srv_mutex);

    if (stale_rfcomm)
    {
        hccast_log(LL_WARNING,
                   "[ACAR] RFCOMM is active without a reusable wireless session, "
                   "stopping it before cold start\n");
        hccast_acar_bt_stop();
    }

    if (should_retrigger)
    {
        int ret = hccast_acar_bt_request_projection_start();
        if (ret == 0)
        {
            hccast_log(LL_NOTICE, "[ACAR] wireless connect reused RFCOMM to retrigger WPP\n");
            return 0;
        }

        hccast_log(LL_WARNING, "[ACAR] wireless connect retrigger failed, fallback to cold start\n");
    }
    else
    {
        hccast_log(LL_NOTICE, "[ACAR] wireless connect using cold start path\n");
    }

    hccast_acar_log_set(1); // error:0, wan:1, info:2, debug:3 verb:4
    return hccast_acar_bt_start(config, write_func);
}

int hccast_acar_projected_stop()
{
    int ret = -1;

    if (!g_acar_inst)
    {
        hccast_log(LL_ERROR, "ACar not inited\n");
        return -1;
    }

    pthread_mutex_lock(&g_acar_inst->srv_mutex);
    if (g_acar_inst->wireless_state == ACAR_WL_CLEANING_UP)
    {
        pthread_mutex_unlock(&g_acar_inst->srv_mutex);
        return 0;
    }
    // bt_srv_started status is inaccurate, don`t use g_acar_inst->bt_srv_started
    if (g_acar_intf.acar_tcp_stop && g_acar_inst->tcp_srv_connected)
    {
        if (!g_acar_inst->cleanup_running)
        {
            g_acar_inst->wireless_state = ACAR_WL_CLEANING_UP;
            g_acar_inst->cleanup_running = 1;
            if (pthread_create(&g_acar_inst->cleanup_thread, NULL,
                            _hccast_acar_tcp_disconnect_task, NULL) != 0)
            {
                g_acar_inst->wireless_state = ACAR_WL_RUNNING;
                g_acar_inst->cleanup_running = 0;
            }
        }
    }
    else if (g_acar_intf.acar_usb_stop && g_acar_inst->wired_srv_connected)
    {
        // ret = g_acar_intf.acar_usb_stop();
        // hccast_hcar_hotplug_stop(HCCAST_HCAR_DEV_TYPE_AA);
        // g_acar_inst->wired_srv_connected = 0;
    }

    if (g_acar_inst->mode == ACAR_MODE_WIRELESS)
    {
        if (g_acar_inst->wired_srv_started && !hccast_hcar_hotplug_is_running())
        {
            hccast_hcar_hotplug_start(HCCAST_HCAR_DEV_TYPE_AA, _hccast_acar_hotplug_callback);
        }
    }

    pthread_mutex_unlock(&g_acar_inst->srv_mutex);

    return ret;
}

int hccast_acar_bt_feed(unsigned char *data, unsigned int len)
{
    int ret = -1;

    if (!g_acar_inst)
    {
        hccast_log(LL_ERROR, "ACar not inited\n");
        return -1;
    }

    pthread_mutex_lock(&g_acar_inst->srv_mutex);

    if (g_acar_intf.acar_bt_feed)
    {
        ret = g_acar_intf.acar_bt_feed(data, len);
    }

    pthread_mutex_unlock(&g_acar_inst->srv_mutex);

    return ret;
}

int hccast_acar_hid_touch_send(unsigned short x, unsigned short y, int type)
{
    int ret = -1;

    if (!g_acar_inst)
    {
        hccast_log(LL_ERROR, "ACar not inited\n");
        return -1;
    }

    pthread_mutex_lock(&g_acar_inst->srv_mutex);

    if (g_acar_intf.acar_hid_touch_send)
    {
        ret = g_acar_intf.acar_hid_touch_send(x, y, type);
    }

    pthread_mutex_unlock(&g_acar_inst->srv_mutex);

    return ret;
}

int hccast_acar_hid_button_send(hccast_acar_key_e key, bool pressed)
{
    return hccast_acar_hid_button_send_ex(key, pressed, false);
}

int hccast_acar_hid_button_send_ex(hccast_acar_key_e key, bool pressed, bool longpress)
{
    int ret = -1;

    if (!g_acar_inst)
    {
        hccast_log(LL_ERROR, "ACar not inited\n");
        return -1;
    }

    if (key <= HCCAST_ACAR_KEY_NONE || key > HCCAST_ACAR_KEY_MAX)
    {
        hccast_log(LL_ERROR, "Invalid acar key: %d\n", key);
        return -1;
    }

    pthread_mutex_lock(&g_acar_inst->srv_mutex);

    if (g_acar_intf.acar_hid_button_send)
    {
        ret = g_acar_intf.acar_hid_button_send((int)key, pressed ? 1 : 0, longpress ? 1 : 0);
    }

    pthread_mutex_unlock(&g_acar_inst->srv_mutex);

    return ret;
}

int hccast_acar_video_focus_request(hccast_acar_video_focus_mode_e mode)
{
    int ret = -1;

    if (!g_acar_inst)
    {
        hccast_log(LL_ERROR, "ACar not inited\n");
        return -1;
    }

    pthread_mutex_lock(&g_acar_inst->srv_mutex);

    hccast_acar_audio_output_e audio_output = HCCAST_ACAR_AUDIO_OUTPUT_HU;
    if (g_acar_intf.acar_audio_output_get)
    {
        g_acar_intf.acar_audio_output_get(&audio_output);
    }
    else
    {
        audio_output = g_acar_inst->acar_config.audio_output;
    }

    printf("ACAR_VIDEO_FOCUS_REQUEST: %d, audio_output: %d\n", mode, audio_output);
    hccast_acar_avplayer_take_video_set(mode);

    if (g_acar_intf.acar_video_focus_request)
    {
        ret = g_acar_intf.acar_video_focus_request(mode);
    }

    pthread_mutex_unlock(&g_acar_inst->srv_mutex);

    return ret;
}

int hccast_acar_audio_focus_request(hccast_acar_audio_focus_mode_e mode, hccast_acar_audio_focus_type_e type)
{
    int ret = -1;

    if (!g_acar_inst)
    {
        hccast_log(LL_ERROR, "ACar not inited\n");
        return -1;
    }

    pthread_mutex_lock(&g_acar_inst->srv_mutex);

    if (g_acar_intf.acar_audio_focus_request)
    {
        ret = g_acar_intf.acar_audio_focus_request((acar_audio_focus_mode_e)mode, (acar_audio_focus_type_e)type);
    }

    pthread_mutex_unlock(&g_acar_inst->srv_mutex);

    return ret;
}

int hccast_acar_audio_output_set(hccast_acar_audio_output_e output)
{
    int ret = -1;

    if (!g_acar_inst)
    {
        hccast_log(LL_ERROR, "ACar not inited\n");
        return -1;
    }

    pthread_mutex_lock(&g_acar_inst->srv_mutex);

    if (g_acar_intf.acar_audio_output_set)
    {
        g_acar_inst->acar_config.audio_output = (acar_audio_output_e)output;
        ret = g_acar_intf.acar_audio_output_set((acar_audio_output_e)output);
    }

    pthread_mutex_unlock(&g_acar_inst->srv_mutex);

    return ret;
}

int hccast_acar_audio_output_get(hccast_acar_audio_output_e *output)
{
    int ret = -1;
    acar_audio_output_e local = ACAR_AUDIO_OUTPUT_HU;

    if (!output)
    {
        return -1;
    }

    if (!g_acar_inst)
    {
        *output = HCCAST_ACAR_AUDIO_OUTPUT_HU;
        hccast_log(LL_ERROR, "ACar not inited\n");
        return -1;
    }

    pthread_mutex_lock(&g_acar_inst->srv_mutex);

    if (g_acar_intf.acar_audio_output_get)
    {
        ret = g_acar_intf.acar_audio_output_get(&local);
        *output = (hccast_acar_audio_output_e)local;
    }
    else
    {
        *output = HCCAST_ACAR_AUDIO_OUTPUT_HU;
    }

    pthread_mutex_unlock(&g_acar_inst->srv_mutex);

    return ret;
}

int hccast_acar_send_byebye(hccast_acar_byebye_reason_e reason)
{
    int ret = -1;

    if (!g_acar_inst)
    {
        hccast_log(LL_ERROR, "ACar not inited\n");
        return -1;
    }

    pthread_mutex_lock(&g_acar_inst->srv_mutex);

    if (g_acar_intf.acar_send_byebye)
    {
        ret = g_acar_intf.acar_send_byebye(reason);
    }

    pthread_mutex_unlock(&g_acar_inst->srv_mutex);

    return ret;
}

int hccast_acar_update_display_config(hccast_acar_args_t *config)
{
    acar_args_t args;
    int ret = -1;

    if (!g_acar_inst || !config)
    {
        hccast_log(LL_ERROR, "ACar not inited or invalid config\n");
        return -1;
    }

    pthread_mutex_lock(&g_acar_inst->srv_mutex);

    _hccast_acar_args_store(&args, config);
    memcpy(&g_acar_inst->acar_config, &args, sizeof(acar_args_t));

    if (g_acar_intf.acar_update_video_config)
    {
        ret = g_acar_intf.acar_update_video_config(args.video_resolution, args.video_fps);
    }
    else
    {
        ret = 0;
    }

    pthread_mutex_unlock(&g_acar_inst->srv_mutex);

    return ret;
}

int hccast_acar_wireless_projection_reconfigure(void)
{
    if (!g_acar_inst)
    {
        hccast_log(LL_ERROR, "ACar not inited\n");
        return -1;
    }

    pthread_mutex_lock(&g_acar_inst->srv_mutex);

    if (!g_acar_inst->tcp_srv_connected || !g_acar_intf.acar_wireless_projection_reconfigure)
    {
        pthread_mutex_unlock(&g_acar_inst->srv_mutex);
        return -1;
    }

    if (!g_acar_inst->cleanup_running)
    {
        g_acar_inst->cleanup_running = 1;
        if (pthread_create(&g_acar_inst->cleanup_thread, NULL,
                           _hccast_acar_tcp_reconfigure_task, NULL) != 0)
        {
            g_acar_inst->cleanup_running = 0;
            pthread_mutex_unlock(&g_acar_inst->srv_mutex);
            return -1;
        }
    }

    pthread_mutex_unlock(&g_acar_inst->srv_mutex);

    return 0;
}

int hccast_acar_bt_request_projection_start(void)
{
    int ret = -1;

    if (!g_acar_inst)
    {
        hccast_log(LL_ERROR, "ACar not inited\n");
        return -1;
    }

    pthread_mutex_lock(&g_acar_inst->srv_mutex);

    if (g_acar_inst->wireless_state == ACAR_WL_CLEANING_UP)
    {
        pthread_mutex_unlock(&g_acar_inst->srv_mutex);
        return -EBUSY;
    }

    if (g_acar_intf.acar_bt_request_projection_start)
    {
        ret = g_acar_intf.acar_bt_request_projection_start();
    }

    pthread_mutex_unlock(&g_acar_inst->srv_mutex);

    return ret;
}

int hccast_acar_log_set(int level)
{
    int ret = -1;

    if (!g_acar_inst)
    {
        hccast_log(LL_ERROR, "ACar not inited\n");
        return -1;
    }

    pthread_mutex_lock(&g_acar_inst->srv_mutex);

    if (g_acar_intf.acar_log_set)
    {
        ret = g_acar_intf.acar_log_set(level);
    }

    pthread_mutex_unlock(&g_acar_inst->srv_mutex);

    return ret;
}

int hccast_acar_log_get()
{
    int ret = -1;

    if (!g_acar_inst)
    {
        hccast_log(LL_ERROR, "ACar not inited\n");
        return -1;
    }

    pthread_mutex_lock(&g_acar_inst->srv_mutex);

    if (g_acar_intf.acar_log_get)
    {
        ret = g_acar_intf.acar_log_get();
    }

    pthread_mutex_unlock(&g_acar_inst->srv_mutex);

    return ret;
}

int hccast_acar_event_notify(hccast_acar_event_e evt, hccast_acar_event_args_u *arg)
{
    if (g_acar_inst->notifer)
        g_acar_inst->notifer(evt, arg);

    return 0;
}
