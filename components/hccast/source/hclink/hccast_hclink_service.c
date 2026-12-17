#include <pthread.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <unistd.h>
#include <stdint.h>

#ifdef __linux__
#else
#include <hclink/hclink_api.h>
#endif

#include <hccast_log.h>
#include <hccast_scene.h>
#include <hccast_hclink.h>
#include "hccast_hclink_avplayer.h"
#include "hccast_p2p_session_router.h"
#include "hccast_p2p_bearer.h"

#define HCLINK_DEF_FPS      60
#define HCLINK_DEF_BAUDRATE 8000000

hccast_hclink_evt_notifer g_hclink_evt_notifer = NULL;
hccast_hclink_param_t g_hclink_param = {0, 0, 0};
static hccast_hclink_args_t g_hclink_args = {0};
static unsigned int g_hclink_res = 0;
static int g_hclink_service_started = 0;
static pthread_mutex_t g_hclink_mutex = PTHREAD_MUTEX_INITIALIZER;

/* ---- P2P session probe state ---- */
static pthread_mutex_t g_hclink_p2p_probe_mutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t g_hclink_p2p_enable_mutex = PTHREAD_MUTEX_INITIALIZER;
static hccast_p2p_session_probe_state_e g_hclink_p2p_probe_state = HCCAST_P2P_SESSION_PROBE_NO_MATCH;
static bool g_hclink_p2p_session_active = false;
static bool g_hclink_select_match = 0;
static bool g_hclink_p2p_bearer_acquired = false;
static bool g_hclink_p2p_enable = false;
static bool g_hclink_p2p_peer_connected = false;

static int hccast_hclink_p2p_session_state_cb(hccast_p2p_state_e state, void *user_data);
static int hccast_hclink_p2p_session_probe_start_cb(const hccast_p2p_session_info_t *session, void *user_data);
static hccast_p2p_session_probe_state_e hccast_hclink_p2p_session_probe_status_cb(void *user_data);
static void hccast_hclink_p2p_session_reset_cb(void *user_data);
static int hccast_hclink_p2p_session_cb(hccast_p2p_session_event_e event,
                                        const hccast_p2p_session_info_t *session,
                                        void *user_data);

/* ---- P2P session probe helpers ---- */

static int hccast_hclink_p2p_session_probe_start_cb(const hccast_p2p_session_info_t *session,
                                                     void *user_data)
{
    (void)user_data;

    pthread_mutex_lock(&g_hclink_p2p_probe_mutex);
    g_hclink_p2p_probe_state = HCCAST_P2P_SESSION_PROBE_PENDING;
    pthread_mutex_unlock(&g_hclink_p2p_probe_mutex);

    hccast_log(LL_NOTICE, "HCLink P2P probe start, restart hclink mc service\n");
    hccast_hclink_service_mc_restart();

    return 0;
}

void hccast_hclink_p2p_on_peer_connected(void)
{
    pthread_mutex_lock(&g_hclink_p2p_probe_mutex);
    if (g_hclink_p2p_session_active && g_hclink_p2p_probe_state == HCCAST_P2P_SESSION_PROBE_PENDING)
    {
        g_hclink_p2p_probe_state = HCCAST_P2P_SESSION_PROBE_MATCH;
        hccast_log(LL_NOTICE, "HCLink P2P probe matched (peer connected)\n");
    }
    pthread_mutex_unlock(&g_hclink_p2p_probe_mutex);
}

static hccast_p2p_session_probe_state_e hccast_hclink_p2p_session_probe_status_cb(void *user_data)
{
    hccast_p2p_session_probe_state_e state;

    (void)user_data;

    pthread_mutex_lock(&g_hclink_p2p_probe_mutex);
    state = g_hclink_p2p_probe_state;
    pthread_mutex_unlock(&g_hclink_p2p_probe_mutex);

    return state;
}

static void hccast_hclink_p2p_session_reset_cb(void *user_data)
{
    (void)user_data;

    hccast_log(LL_NOTICE, "%s: %p\n", __func__, user_data);
    pthread_mutex_lock(&g_hclink_p2p_probe_mutex);
    g_hclink_p2p_probe_state = HCCAST_P2P_SESSION_PROBE_NO_MATCH;
    pthread_mutex_unlock(&g_hclink_p2p_probe_mutex);
}

static void *hccast_hclink_stop_services_thread(void *arg)
{
    (void)arg;
    hccast_log(LL_NOTICE, "hccast_hclink_stop_services_thread run...\n");
    hccast_scene_mira_stop_services();
    return NULL;
}

int hccast_hclink_p2p_enable(void)
{
    hccast_p2p_session_ops_t session_ops = {0};

    pthread_mutex_lock(&g_hclink_p2p_enable_mutex);
    if (!g_hclink_service_started)
    {
        pthread_mutex_unlock(&g_hclink_p2p_enable_mutex);
        return 0;
    }

    if (g_hclink_p2p_enable)
    {
        hccast_log(LL_NOTICE, "HCLink P2P already enable\n");
        pthread_mutex_unlock(&g_hclink_p2p_enable_mutex);
        return 0;
    }

    if (hccast_p2p_bearer_is_active())
    {
        hccast_log(LL_NOTICE, "HCLink P2P bearer already active, skip acquire.\n");
    }
    else
    {
        hccast_hclink_event_args_u evt_arg = {0};

        if (g_hclink_evt_notifer)
        {
            g_hclink_evt_notifer(HCCAST_HCLINK_EVT_GET_WIFI_P2P_PARAM, &evt_arg);
        }

        hccast_wifi_p2p_param_t p2p_param = {0};
        strncpy(p2p_param.p2p_ifname, evt_arg.wifi_p2p_param.p2p_ifname, sizeof(p2p_param.p2p_ifname));
        if (strlen(evt_arg.wifi_p2p_param.device_name) > 0)
            strncpy(p2p_param.device_name, evt_arg.wifi_p2p_param.device_name, sizeof(p2p_param.device_name));
        else
            strncpy(p2p_param.device_name, g_hclink_args.service_name, sizeof(p2p_param.device_name));
        p2p_param.listen_channel = evt_arg.wifi_p2p_param.listen_channel;

        int ret = hccast_p2p_bearer_acquire(HCCAST_P2P_BEARER_OWNER_HCLINK, &p2p_param);
        if (ret == 0)
        {
            g_hclink_p2p_bearer_acquired = true;
            hccast_p2p_bearer_device_prepare(HCCAST_P2P_BEARER_OWNER_HCLINK);
            hccast_p2p_bearer_set_enable(HCCAST_P2P_BEARER_OWNER_HCLINK, true);
            hccast_log(LL_NOTICE, "HCLink P2P bearer enabled.\n");
        }
        else
        {
            hccast_log(LL_ERROR, "HCLink acquire P2P bearer failed, ret=%d.\n", ret);
        }
    }

    session_ops.proto = HCCAST_P2P_PROTO_HCLINK;
    session_ops.on_p2p_state = hccast_hclink_p2p_session_state_cb;
    session_ops.probe_start = hccast_hclink_p2p_session_probe_start_cb;
    session_ops.probe_status = hccast_hclink_p2p_session_probe_status_cb;
    session_ops.reset = hccast_hclink_p2p_session_reset_cb;
    session_ops.cb = hccast_hclink_p2p_session_cb;
    hccast_wifi_mgr_p2p_session_register(&session_ops);

    g_hclink_p2p_enable = true;
    hccast_log(LL_NOTICE, "HCLink P2P enable done.\n");
    pthread_mutex_unlock(&g_hclink_p2p_enable_mutex);

    return 0;
}

int hccast_hclink_p2p_disable(void)
{
    pthread_mutex_lock(&g_hclink_p2p_enable_mutex);
    if (!g_hclink_p2p_enable)
    {
        hccast_log(LL_NOTICE, "HCLink P2P already disable\n");
        pthread_mutex_unlock(&g_hclink_p2p_enable_mutex);
        return 0;
    }

    hccast_wifi_mgr_p2p_session_unregister(HCCAST_P2P_PROTO_HCLINK);

    if (g_hclink_p2p_bearer_acquired)
    {
        hccast_scene_set_mira_restart_flag(0);
        hccast_p2p_bearer_set_enable(HCCAST_P2P_BEARER_OWNER_HCLINK, false);
        hccast_p2p_bearer_release(HCCAST_P2P_BEARER_OWNER_HCLINK);
        g_hclink_p2p_bearer_acquired = false;
        hccast_log(LL_NOTICE, "HCLink P2P bearer disabled.\n");
    }

    g_hclink_p2p_enable = false;
    hccast_log(LL_NOTICE, "HCLink P2P disable done.\n");
    pthread_mutex_unlock(&g_hclink_p2p_enable_mutex);

    return 0;
}

int hccast_hclink_p2p_is_enable(void)
{
    pthread_mutex_lock(&g_hclink_p2p_enable_mutex);
    int enable = g_hclink_p2p_enable;
    pthread_mutex_unlock(&g_hclink_p2p_enable_mutex);
    return enable;
}

static int hccast_hclink_p2p_session_state_cb(hccast_p2p_state_e state, void *user_data)
{
    (void)user_data;
    hccast_hclink_event_args_u *parg = NULL;
    hccast_hclink_event_args_u m_evt_arg = {0};

    hccast_log(LL_NOTICE, "%s: %d\n", __func__, state);

    pthread_mutex_lock(&g_hclink_p2p_probe_mutex);
    switch (state)
    {
        case HCCAST_P2P_STATE_CONNECTING:
        {
            pthread_t tid = 0;
            pthread_attr_t thread_attr;

            if (!g_hclink_p2p_session_active)
            {
                g_hclink_p2p_session_active = true;

                if (g_hclink_evt_notifer)
                    g_hclink_evt_notifer(HCCAST_HCLINK_EVT_WIFI_P2P_CONNECTING, NULL);

                pthread_attr_init(&thread_attr);
                pthread_attr_setdetachstate(&thread_attr, PTHREAD_CREATE_DETACHED);
                if (pthread_create(&tid, &thread_attr, (void *)hccast_hclink_stop_services_thread, NULL) != 0)
                {
                    hccast_log(LL_ERROR, "create hccast_hclink_stop_services_thread failed!\n");
                }

                pthread_attr_destroy(&thread_attr);
            }
            break;
        }

        case HCCAST_P2P_STATE_CONNECTED:
            if (g_hclink_evt_notifer)
                g_hclink_evt_notifer(HCCAST_HCLINK_EVT_WIFI_P2P_CONNECTED, NULL);
            break;

        case HCCAST_P2P_STATE_CONNECT_FAILED:
        case HCCAST_P2P_STATE_DISCONNECTED:
            if (g_hclink_select_match)
            {
                hccast_hclink_stream_stop();
            }
            else
            {
                if (g_hclink_p2p_bearer_acquired && g_hclink_evt_notifer)
                {
                    m_evt_arg.wifi_direct_connect = 1;
                    g_hclink_p2p_session_active = false;
                    parg = &m_evt_arg;
                    g_hclink_evt_notifer(HCCAST_HCLINK_EVT_WIFI_P2P_DISCONNECT, NULL);
                    g_hclink_evt_notifer(HCCAST_HCLINK_EVT_PEER_DISCONNECTED, parg);
                }
            }
            break;

        default:
            break;
    }
    pthread_mutex_unlock(&g_hclink_p2p_probe_mutex);

    return 0;
}

static int hccast_hclink_p2p_session_cb(hccast_p2p_session_event_e event,
                                        const hccast_p2p_session_info_t *session,
                                        void *user_data)
{
    (void)user_data;
    hccast_hclink_event_args_u *parg = NULL;
    hccast_hclink_event_args_u m_evt_arg = {0};

    switch (event)
    {
        case HCCAST_P2P_SESSION_EVENT_SELECTED:
            hccast_log(LL_NOTICE, "HCLink P2P session selected\n");
            g_hclink_select_match = true;
            if (g_hclink_evt_notifer)
                g_hclink_evt_notifer(HCCAST_HCLINK_EVT_WIFI_P2P_GOTIP, NULL);
            if (hccast_get_current_scene() != HCCAST_SCENE_HCLINK_P2P)
            {
                hccast_scene_switch(HCCAST_SCENE_HCLINK_P2P);
            }
            break;

        case HCCAST_P2P_SESSION_EVENT_PROBE_TIMEOUT:
            hccast_log(LL_NOTICE, "HCLink P2P session probe timeout\n");
            if (g_hclink_p2p_bearer_acquired && g_hclink_evt_notifer)
            {
                m_evt_arg.wifi_direct_connect = 1;
                g_hclink_p2p_session_active = false;
                parg = &m_evt_arg;
                g_hclink_evt_notifer(HCCAST_HCLINK_EVT_WIFI_P2P_DISCONNECT, NULL);
                g_hclink_evt_notifer(HCCAST_HCLINK_EVT_PEER_DISCONNECTED, parg);
            }
            break;

        default:
            break;
    }

    return 0;
}

static int hccast_hclink_event_process(hclink_event_e evt, void *param)
{
    int ret = 0;
    int wifi_direct_connect = 0;
    hclink_screen_mode_t *screen_mode = NULL;
    hclink_upg_buf_t *pbi;
    hccast_hclink_param_t *p2p_param = &g_hclink_param;
    hccast_hclink_event_args_u *parg = NULL;
    hccast_hclink_event_args_u m_evt_arg = {0};

    if (!g_hclink_evt_notifer)
    {
        hccast_log(LL_WARNING, "No HCLINK event process function register\n");
        return -1;
    }

    switch (evt)
    {
        case HCLINK_EVT_MIRROR_START:
            hccast_log(LL_NOTICE, "HCLINK_EVT_MIRROR_START\n");
            ret = g_hclink_evt_notifer(HCCAST_HCLINK_EVT_MIRROR_START, NULL);
            break;
        case HCLINK_EVT_MIRROR_STOP:
            hccast_log(LL_NOTICE, "HCLINK_EVT_MIRROR_STOP\n");
            ret = g_hclink_evt_notifer(HCCAST_HCLINK_EVT_MIRROR_STOP, NULL);
            break;
        case HCLINK_EVT_PEER_CONNECTED:
            hccast_log(LL_NOTICE, "HCLINK_EVT_PEER_CONNECTED\n");
            hccast_hclink_p2p_on_peer_connected();

            if (g_hclink_p2p_session_active)
            {
                m_evt_arg.wifi_direct_connect = 1;
            }
            else
            {
                m_evt_arg.wifi_direct_connect = 0;
            }

            parg = &m_evt_arg;
            ret = g_hclink_evt_notifer(HCCAST_HCLINK_EVT_PEER_CONNECTED, parg);
            if (!m_evt_arg.wifi_direct_connect)
                hccast_scene_switch(HCCAST_SCENE_HCLINK);
            break;
        case HCLINK_EVT_PEER_DISCONNECTED:
            hccast_log(LL_NOTICE, "HCLINK_EVT_PEER_DISCONNECTED\n");

            if (g_hclink_p2p_session_active)
            {
                m_evt_arg.wifi_direct_connect = 1;
                g_hclink_p2p_session_active = false;
                g_hclink_evt_notifer(HCCAST_HCLINK_EVT_WIFI_P2P_DISCONNECT, NULL);
                hccast_scene_reset(HCCAST_SCENE_HCLINK_P2P, HCCAST_SCENE_NONE);
            }
            else
            {
                m_evt_arg.wifi_direct_connect = 0;
                hccast_scene_reset(HCCAST_SCENE_HCLINK, HCCAST_SCENE_NONE);
            }

            parg = &m_evt_arg;
            ret = g_hclink_evt_notifer(HCCAST_HCLINK_EVT_PEER_DISCONNECTED, parg);
            break;
        case HCLINK_EVT_SET_SCREEN_ROTATE:
            hccast_log(LL_DEBUG, "[Screen rotate] %d\n", (unsigned int)param);
            m_evt_arg.screen_rotate = (unsigned int)param;
            parg = &m_evt_arg;
            ret = g_hclink_evt_notifer(HCCAST_HCLINK_EVT_SET_SCREEN_ROTATE, parg);
            p2p_param->screen_rotate = (unsigned int)param;
            break;
        case HCLINK_EVT_SET_AUTO_ROTATE:
            hccast_log(LL_DEBUG, "[Auto rotate] %d\n", (unsigned int)param);
            m_evt_arg.auto_rotate = (unsigned int)param;
            parg = &m_evt_arg;
            ret = g_hclink_evt_notifer(HCCAST_HCLINK_EVT_SET_AUTO_ROTATE, parg);
            p2p_param->screen_rotate_auto = (unsigned int)param;
            break;
        case HCLINK_EVT_SET_FULL_SCREEN:
            hccast_log(LL_DEBUG, "[Full screen] %d\n", (unsigned int)param);
            m_evt_arg.full_screen = (unsigned int)param;
            parg = &m_evt_arg;
            ret = g_hclink_evt_notifer(HCCAST_HCLINK_EVT_SET_FULL_SCREEN, parg);
            p2p_param->full_screen_en = (unsigned int)param;
            hccast_hclink_video_mode_set();
            break;
        case HCLINK_EVT_SET_SCREEN_MODE:
            screen_mode = (hclink_screen_mode_t *)param;
            hccast_log(LL_NOTICE, "[Screen mode] %d %dX%d -> %dX%d\n", screen_mode->mode, screen_mode->screen_width,
                       screen_mode->screen_height, screen_mode->video_width, screen_mode->video_height);
            {
                hccast_hclink_screen_mode_t mode;
                mode.mode = screen_mode->mode;
                mode.video_width = screen_mode->video_width;
                mode.video_height = screen_mode->video_height;
                mode.screen_width = screen_mode->screen_width;
                mode.screen_height = screen_mode->screen_height;
                hccast_hclink_screen_mode_set(&mode);
            }
            break;
        case HCLINK_EVT_GET_UPGRADE_BUF:
            pbi = (hclink_upg_buf_t *)param;
            m_evt_arg.upgrade_buf.fw_len = pbi->len;
            parg = &m_evt_arg;
            ret = g_hclink_evt_notifer(HCCAST_HCLINK_EVT_GET_UPGRADE_BUF, parg);
            pbi->buf = m_evt_arg.upgrade_buf.buf;
            break;
        case HCLINK_EVT_UPG_DOWNLOAD_PROGRESS:
            m_evt_arg.upg_progress = (unsigned int)param;
            parg = &m_evt_arg;
            ret = g_hclink_evt_notifer(HCCAST_HCLINK_EVT_UPG_DOWNLOAD_PROGRESS, parg);
            break;
        case HCLINK_EVT_GET_UPGRADE_DATA:
            ret = g_hclink_evt_notifer(HCCAST_HCLINK_EVT_UPG_DOWNLOAD_COMPLETED, NULL);
            break;
        case HCLINK_EVT_SCREEN_LOCK:
            m_evt_arg.screen_lock = (unsigned int)param;
            parg = &m_evt_arg;
            ret = g_hclink_evt_notifer(HCCAST_HCLINK_EVT_SCREEN_LOCK, parg);
            break;
        case HCLINK_EVT_INVALID_CERT:
            hccast_log(LL_NOTICE, "HCLINK_EVT_INVALID_CERT\n");
            ret = g_hclink_evt_notifer(HCCAST_HCLINK_EVT_INVALID_CERT, NULL);
            break;
        default:
            hccast_log(LL_DEBUG, "Unknown hclink event %d\n", evt);
            break;
    }

    return ret;
}

int hccast_hclink_service_init(hccast_hclink_evt_notifer notifier)
{
    g_hclink_evt_notifer = notifier;
    hclink_init(hccast_hclink_event_process);
    return 0;
}

int hccast_hclink_service_start(hccast_hclink_args_t *config)
{
    hclink_args_t args = {0};

    pthread_mutex_lock(&g_hclink_mutex);

    if (g_hclink_service_started)
    {
        pthread_mutex_unlock(&g_hclink_mutex);
        return 0;
    }

    memcpy(&g_hclink_args, config, sizeof(g_hclink_args));
    strncpy(args.fw_url, config->fw_url, sizeof(args.fw_url));
    strncpy(args.product_id, config->product_id, sizeof(args.product_id));
    strncpy(args.service_name, config->service_name, sizeof(args.service_name));
    strncpy(args.ifname, config->ifname, sizeof(args.ifname));

    args.resolution = g_hclink_res;
    args.sw_version = config->fw_version;
    args.support_audio = 1;
    args.screen_rotate = g_hclink_param.screen_rotate;
    args.auto_rotate = g_hclink_param.screen_rotate_auto;
    args.full_screen = g_hclink_param.full_screen_en;
    args.video_format = config->video_format;
    args.mode = config->mode;
    args.ipv6_en = config->ipv6_en;

    if (config->fps == 0)
    {
        args.fps = HCLINK_DEF_FPS;
    }
    else
    {
        args.fps = config->fps;
    }

    if (config->baudrate == 0)
    {
        args.baudrate = HCLINK_DEF_BAUDRATE;
    }
    else
    {
        args.baudrate = config->baudrate;
    }

    args.av_func._video_open = hccast_hclink_video_open;
    args.av_func._video_feed = hccast_hclink_video_feed;
    args.av_func._video_close = hccast_hclink_video_close;
    args.av_func._audio_open = hccast_hclink_audio_open;
    args.av_func._audio_feed = hccast_hclink_audio_feed;
    args.av_func._audio_close = hccast_hclink_audio_close;

	g_hclink_service_started = 1;

    if (g_hclink_args.mode == HCCAST_HCLINK_MODE_P2P)
    {
        hccast_hclink_p2p_enable();
    }

    hclink_start(&args);

    hccast_log(LL_NOTICE, "%s format: %d, fps: %d, baudrate: %d.\n", __func__, args.video_format, args.fps, args.baudrate);
    hccast_log(LL_NOTICE, "%s hclink start done.\n", __func__);

    pthread_mutex_unlock(&g_hclink_mutex);

    return 0;
}

int hccast_hclink_service_is_started(void)
{
    int ret = 0;

    pthread_mutex_lock(&g_hclink_mutex);
    ret = g_hclink_service_started;
    pthread_mutex_unlock(&g_hclink_mutex);

    return ret;
}

int hccast_hclink_service_stop(void)
{
    pthread_mutex_lock(&g_hclink_mutex);

    if (!g_hclink_service_started)
    {
        pthread_mutex_unlock(&g_hclink_mutex);
        return 0;
    }

    hclink_stop();

    if (g_hclink_args.mode == HCCAST_HCLINK_MODE_P2P)
    {
        hccast_hclink_p2p_disable();
        hccast_scene_set_mira_restart_flag(0);
    }

    g_hclink_select_match = false;
    g_hclink_p2p_session_active = false;
    g_hclink_service_started = 0;
    hccast_log(LL_NOTICE, "%s hclink stop done.\n", __func__);

    pthread_mutex_unlock(&g_hclink_mutex);

    return 0;
}

int hccast_hclink_service_mc_restart(void)
{
    pthread_mutex_lock(&g_hclink_mutex);

    if (g_hclink_service_started)
    {
        hccast_log(LL_NOTICE, "%s hclink restart mc.\n", __func__);
        hclink_mc_restart();
        hccast_log(LL_NOTICE, "%s hclink restart mc done.\n", __func__);
    }

    pthread_mutex_unlock(&g_hclink_mutex);

    return 0;
}

int hccast_hclink_service_mc_stop(void)
{
    pthread_mutex_lock(&g_hclink_mutex);

    if (g_hclink_service_started)
    {
        hccast_log(LL_NOTICE, "%s hclink stop mc.\n", __func__);
        hclink_mc_stop();
        hccast_log(LL_NOTICE, "%s hclink stop mc done.\n", __func__);
    }

    pthread_mutex_unlock(&g_hclink_mutex);

    return 0;
}

int hccast_hclink_stream_stop(void)
{
    hclink_disconnect();
    return 0;
}

int hccast_hclink_param_get(hccast_hclink_param_t *param)
{
    if (!param)
    {
        return -1;
    }

    memcpy(param, &g_hclink_param, sizeof(hccast_hclink_param_t));

    return 0;
}

int hccast_hclink_param_set(hccast_hclink_param_t *param)
{
    if (!param)
    {
        return -1;
    }

    memcpy(&g_hclink_param, param, sizeof(hccast_hclink_param_t));

    return 0;
}

int hccast_hclink_resolution_set(hccast_hclink_res_e res)
{
    if ((res >= HCCAST_HCLINK_RES_AUTO) && (res <= HCCAST_HCLINK_RES_1024X768))
    {
        g_hclink_res = res;
    }

    return 0;
}

int hccast_hclink_sfaddr_set(unsigned int addr)
{
    hclink_sfaddr_set(addr);

    return 0;
}

int hccast_hclink_sftype_set(unsigned int type)
{
    hclink_sfnand_set(type);

    return 0;
}
