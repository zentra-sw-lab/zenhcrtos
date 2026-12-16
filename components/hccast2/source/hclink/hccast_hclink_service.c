#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <unistd.h>
#include <stdint.h>

#ifdef __linux__
#include <sys/prctl.h>
#include <hccast/hcp2p_api.h>
#else
#include <miracast/hcp2p_api.h>
#endif

#include <hccast_log.h>
#include <hccast_mira.h>
#include <hccast_hclink.h>
#include "hccast_hclink_avplayer.h"

hccast_hclink_evt_notifer g_hclink_evt_notifer = NULL;
hccast_hclink_param_t g_hclink_param = {0, 0, 0};
static hccast_hclink_args_t g_hclink_args = {0};
static unsigned int g_hclink_res = 0;
static int g_hclink_service_started = 0;
extern hccast_mira_event_callback mira_callback;

static int hccast_hclink_event_process(hcp2p_event_e evt, void *param)
{
    int ret = 0;
    hcp2p_screen_mode_t *screen_mode = NULL;
    hcp2p_upg_buf_t *pbi;
    hccast_hclink_param_t *p2p_param = &g_hclink_param;
    hccast_hclink_event_args_u *parg = NULL;
    hccast_hclink_event_args_u m_evt_arg = {0};

    if (!g_hclink_evt_notifer)
    {
        hccast_log(LL_WARNING, "No HCP2P event process function register\n");
        return -1;
    }

    switch (evt)
    {
        case HCP2P_EVT_MIRROR_START:
            hccast_log(LL_NOTICE, "HCP2P_EVT_MIRROR_START\n");
            ret = g_hclink_evt_notifer(HCCAST_HCLINK_EVT_MIRROR_START, NULL);
            break;
        case HCP2P_EVT_MIRROR_STOP:
            hccast_log(LL_NOTICE, "HCP2P_EVT_MIRROR_STOP\n");
            ret = g_hclink_evt_notifer(HCCAST_HCLINK_EVT_MIRROR_STOP, NULL);
            break;
        case HCP2P_EVT_STREAM_DONE:
            hccast_log(LL_NOTICE, "HCP2P_EVT_STREAM_DONE\n");
            if (mira_callback)
                mira_callback(HCCAST_MIRA_SSID_DONE, NULL, NULL);
            break;
        case HCP2P_EVT_SET_SCREEN_ROTATE:
            hccast_log(LL_DEBUG, "[Screen rotate] %d\n", (unsigned int)param);
            m_evt_arg.screen_rotate = (unsigned int)param;
            parg = &m_evt_arg;
            ret = g_hclink_evt_notifer(HCCAST_HCLINK_EVT_SET_SCREEN_ROTATE, parg);
            p2p_param->screen_rotate = (unsigned int)param;
            break;
        case HCP2P_EVT_SET_AUTO_ROTATE:
            hccast_log(LL_DEBUG, "[Auto rotate] %d\n", (unsigned int)param);
            m_evt_arg.auto_rotate = (unsigned int)param;
            parg = &m_evt_arg;
            ret = g_hclink_evt_notifer(HCCAST_HCLINK_EVT_SET_AUTO_ROTATE, parg);
            p2p_param->screen_rotate_auto = (unsigned int)param;
            break;
        case HCP2P_EVT_SET_FULL_SCREEN:
            hccast_log(LL_DEBUG, "[Full screen] %d\n", (unsigned int)param);
            m_evt_arg.full_screen = (unsigned int)param;
            parg = &m_evt_arg;
            ret = g_hclink_evt_notifer(HCCAST_HCLINK_EVT_SET_FULL_SCREEN, parg);
            p2p_param->full_screen_en = (unsigned int)param;
            hccast_hclink_video_mode_set();
            break;
        case HCP2P_EVT_SET_SCREEN_MODE:
            screen_mode = (hcp2p_screen_mode_t *)param;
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
        case HCP2P_EVT_GET_UPGRADE_BUF:
            pbi = (hcp2p_upg_buf_t *)param;
            m_evt_arg.upgrade_buf.fw_len = pbi->len;
            parg = &m_evt_arg;
            ret = g_hclink_evt_notifer(HCCAST_HCLINK_EVT_GET_UPGRADE_BUF, parg);
            pbi->buf = m_evt_arg.upgrade_buf.buf;
            break;
        case HCP2P_EVT_UPG_DOWNLOAD_PROGRESS:
            m_evt_arg.upg_progress = (unsigned int)param;
            parg = &m_evt_arg;
            ret = g_hclink_evt_notifer(HCCAST_HCLINK_EVT_UPG_DOWNLOAD_PROGRESS, parg);
            break;
        case HCP2P_EVT_GET_UPGRADE_DATA:
            ret = g_hclink_evt_notifer(HCCAST_HCLINK_EVT_UPG_DOWNLOAD_COMPLETED, NULL);
            break;
        case HCP2P_EVT_SCREEN_LOCK:
            ret = g_hclink_evt_notifer(HCCAST_HCLINK_EVT_SCREEN_LOCK, NULL);
            break;
        default:
            hccast_log(LL_DEBUG, "Unknown p2p event %d\n", evt);
            break;
    }

    return ret;
}

int hccast_hclink_stream_start(unsigned int ip)
{
    hcp2p_args_t args = {0};

    strncpy(args.fw_url, g_hclink_args.fw_url, sizeof(args.fw_url));
    strncpy(args.product_id, g_hclink_args.product_id, sizeof(args.product_id));

    args.tvsys = 1;
    args.resolution = g_hclink_res;
    args.sw_version = g_hclink_args.fw_version;
    args.support_audio = 1;
    args.screen_rotate = g_hclink_param.screen_rotate;
    args.auto_rotate = g_hclink_param.screen_rotate_auto;
    args.full_screen = g_hclink_param.full_screen_en;
    args.connect_ip = ip;
    args.av_func._video_open = hccast_hclink_video_open;
    args.av_func._video_feed = hccast_hclink_video_feed;
    args.av_func._video_close = hccast_hclink_video_close;
    args.av_func._audio_open = hccast_hclink_audio_open;
    args.av_func._audio_feed = hccast_hclink_audio_feed;
    args.av_func._audio_close = hccast_hclink_audio_close;
    hcp2p_start(&args);

    return 0;
}

int hccast_hclink_stream_stop(void)
{
    hcp2p_stop();
    hccast_log(LL_NOTICE, "%s hcp2p stream stop done.\n", __func__);
    return 0;
}

int hccast_hclink_service_init(hccast_hclink_evt_notifer notifier)
{
    g_hclink_evt_notifer = notifier;
    hcp2p_init(hccast_hclink_event_process);
    return 0;
}

int hccast_hclink_service_start(hccast_hclink_args_t *config)
{
    if (g_hclink_service_started == 0)
    {
        memcpy(&g_hclink_args, config, sizeof(g_hclink_args));
        g_hclink_service_started = 1;
        hccast_wifi_mgr_p2p_add_bonjour_service("HCLink", "_hclink._tcp", 8988);
        hccast_log(LL_NOTICE, "%s hclink start done.\n", __func__);
    }
    return 0;
}

int hccast_hclink_service_is_started(void)
{
    return g_hclink_service_started;
}


int hccast_hclink_service_stop(void)
{
    if (g_hclink_service_started)
    {
        hcp2p_stop();
        g_hclink_service_started = 0;
        hccast_wifi_mgr_p2p_del_bonjour_service("HCLink", "_hclink._tcp", 8988);
        hccast_log(LL_NOTICE, "%s hclink stop done.\n", __func__);
    }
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
    if ((res >= HCCAST_HCLINK_RES_AUTO) && (res <= HCCAST_HCLINK_RES_480P60))
    {
        g_hclink_res = res;
    }

    return 0;
}
