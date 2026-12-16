#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include <unistd.h>
#include <pthread.h>
#include <time.h>
#ifdef HC_RTOS
#include <aircast/aircast_api.h>
#include <airp2p_api.h>
#include <aircast/aircast_urlplay.h>
#ifdef WIFI_AIC8800D_SUPPORT
#include "../wifi_mgr/hccast_wifi_nl80211.h"
#endif
#else
#include <hccast/aircast_api.h>
#include <airp2p_api.h>
#include <hccast/aircast_urlplay.h>
#endif
#include <hccast_air.h>
#include <stdint.h>
#include <hccast_dsc.h>
#include <hccast_av.h>
#include <hccast_dsc.h>
#include <hccast_log.h>
#include <hc_mdns.h>
#include "hccast_air_api.h"
#include <hccast_net.h>
#include <hccast_wifi_mgr.h>


typedef struct
{
    hccast_air_event_callback notifier;
    pthread_mutex_t srv_mutex;
    aircast_dsc_func_t dsc_func;
    int srv_started;
    int p2p_started;
    char p2p_ifname[32];
    int dnssd_started;
    int aircast_mode;
    int connection_cnt;
    int mirror_cnt;
    int audio_cnt;
    int audio_opened;
    int url_cid;
    int url_type;
    int url_duration;
    int url_is_ad;
    int url_need_skip;
    int url_ad_duration;
    int mp_duration;
    int mp_url;
    int mp_event;
    int mp_last_seek_pos;
    int mp_position;
    int res_width;
    int res_height;
    int res_fps;
    int quick_mode;
    int audio_decode_disable;
    char airp2p_pin[HCCAST_AIR_PIN_LEN];
    char ifname[HCCAST_AIR_IFNAME_LEN];
    char service_name[HCCAST_AIR_SERVICE_NAME_LEN];
    hccast_air_mp_func_t mp_func;
    hccast_air_mp_m3u_t m3u_info[HCCAST_AIR_MP_M3U_MAX];
    hccast_air_video_config_t video_config;
} _hccast_air_inst_t;

static _hccast_air_inst_t *g_aircast_inst = NULL;
static unsigned int g_aircast_sfaddr = 0;
static unsigned int g_aircast_sftype = 0;

extern aircast_av_func_t g_aircast_av_func;

static unsigned int _hccast_air_get_tick(void)
{
    unsigned int cur_tick;
    struct timespec time;

    clock_gettime(CLOCK_REALTIME, &time);
    cur_tick = (time.tv_sec * 1000) + (time.tv_nsec / 1000000);

    return (cur_tick);
}

static int _hccast_air_mdnssd_start()
{
    int ipv6_en = 1;
    int mdns_poll_time = 200;//ms
    int mdns_refresh_time = 200;//ms

    if (!g_aircast_inst->dnssd_started)
    {
        if (g_aircast_inst->p2p_started)
        {
            hc_mdns_ioctl(HC_MDNS_SET_IPV6_EN, (void*)ipv6_en, NULL);
            hc_mdns_ioctl(HC_MDNS_SET_POLL_TIME, (void*)mdns_poll_time, NULL);
            hc_mdns_ioctl(HC_MDNS_SET_REFRESH_TIME, (void*)mdns_refresh_time, NULL);
        }

        hc_mdns_set_devname(g_aircast_inst->ifname);
        hc_mdns_daemon_start();
        g_aircast_inst->dnssd_started = 1;
    }

    return 0;
}

static int _hccast_air_mdnssd_stop()
{
    if (g_aircast_inst->dnssd_started)
    {
        hc_mdns_daemon_stop();
        g_aircast_inst->dnssd_started = 0;
    }

    return 0;
}

static int _hccast_air_mirror_mode_get(void)
{
#ifndef AIRCAST_SUPPORT_MIRROR_ONLY
    int mirror_mode = AIRCAST_MIRROR_ONLY;

    if (g_aircast_inst->aircast_mode == HCCAST_AIR_MODE_MIRROR_STREAM)
    {
        mirror_mode = AIRCAST_MIRROR_WITH_HTTP_STREAM;
    }
    else if (g_aircast_inst->aircast_mode == HCCAST_AIR_MODE_MIRROR_ONLY)
    {
        mirror_mode = AIRCAST_MIRROR_ONLY;
    }
    else
    {
        hccast_log(LL_WARNING, "aircast mode is an invalid value: %d\n", g_aircast_inst->aircast_mode);
    }

    hccast_log(LL_INFO, "mirror_mode: %d\n", mirror_mode);
    return mirror_mode;
#else
    return AIRCAST_MIRROR_ONLY;
#endif
}

static void _hccast_air_mirror_res_set(void)
{
    int width = 0;
    int height = 0;
    int mirror_fps = 0;

    if (g_aircast_inst->res_width && g_aircast_inst->res_height)
    {
        width = g_aircast_inst->res_width;
        height = g_aircast_inst->res_height;
        mirror_fps = g_aircast_inst->res_fps;
    }
    else
    {
        width = 1920;
        height = 1080;
        g_aircast_inst->res_fps = mirror_fps = 60;
    }

    hccast_log(LL_NOTICE, "[%s][%d] %dx%dP%d \n", __func__, __LINE__, width, height, mirror_fps);
    hccast_air_api_set_resolution(width, height, mirror_fps);
}

int _hccast_air_url_skip_get(void)
{
    return g_aircast_inst->url_need_skip;
}

int _hccast_air_url_skip_set(int skip)
{
    g_aircast_inst->url_need_skip = skip;
}

int _hccast_air_media_state_set(int type, void *param)
{
    hccast_log(LL_INFO, "%s:%d\n", __FUNCTION__, type);
    g_aircast_inst->mp_event = type;
    hccast_air_api_event_notify(type, param);

    return 0;
}

int hccast_air_event_notify(int msg_type, void* in, void* out)
{
    int ret = 0;
    
    if (g_aircast_inst->notifier)
        ret = g_aircast_inst->notifier(msg_type, in, out);

    return ret;
}

int hccast_air_mirror_fps_get(void)
{
    return g_aircast_inst->res_fps;
}

static int _hccast_air_player_status_translate(int status)
{
    int air_state;

    switch (status)
    {
        case HCCAST_AIR_MP_STATUS_PAUSED:
            air_state = AIRCAST_MEDIA_STATUS_PAUSED;
            break;
        case HCCAST_AIR_MP_STATUS_PLAYING:
            air_state = AIRCAST_MEDIA_STATUS_PLAYING ;
            break;
        case HCCAST_AIR_MP_STATUS_STOP:
        case HCCAST_AIR_MP_STATUS_BUFFERING:
        default:
            air_state = AIRCAST_MEDIA_STATUS_STOPPED ;
            break;
    }

    return air_state;
}

static void _hccast_air_get_player_state(AircastPlayerState_T *pplayerStat)
{
    hccast_air_mp_status_e status;
    unsigned int duration;
    unsigned int position;

    memset(pplayerStat, 0, sizeof(*pplayerStat));

    g_aircast_inst->mp_func.mp_position_get(&position);
    g_aircast_inst->mp_func.mp_duration_get(&duration);
    g_aircast_inst->mp_func.mp_status_get(&status);
    
    if (g_aircast_inst->url_is_ad)
    {
        pplayerStat->totalTime = g_aircast_inst->url_ad_duration;
    }
    else
    {
        pplayerStat->totalTime = (duration / 1000);
    }

    pplayerStat->currTime = (position / 1000);
    pplayerStat->status = _hccast_air_player_status_translate(status);
}

static void _hccast_air_m3u_buf_free()
{
    int i = 0;

    for (i = 0; i < HCCAST_AIR_MP_M3U_MAX; i++)
    {
        if (g_aircast_inst->m3u_info[i].m3u_data)
        {
            hccast_log(LL_DEBUG, "%s free num:%d\n", __func__, i);
            free(g_aircast_inst->m3u_info[i].m3u_data);
            g_aircast_inst->m3u_info[i].m3u_data = NULL;
            g_aircast_inst->m3u_info[i].size = 0;
        }
    }
}

static void _hccast_air_m3u_url_set(int idx, struct mlhls_m3u8_info* play_info)
{
    int m3u8_len;
    int m3u8_buf_size;

    //we should free at before.
    if (g_aircast_inst->m3u_info[idx].m3u_data)
    {
        free(g_aircast_inst->m3u_info[idx].m3u_data);
        g_aircast_inst->m3u_info[idx].m3u_data = NULL;
        g_aircast_inst->m3u_info[idx].size = 0;
    }

    m3u8_len = strlen(play_info->m3u8);
    m3u8_buf_size = m3u8_len + 1;

    g_aircast_inst->m3u_info[idx].m3u_data = malloc(m3u8_buf_size);
    if (g_aircast_inst->m3u_info[idx].m3u_data == NULL)
    {
        hccast_log(LL_ERROR, "[%s]: g_aircast_inst->m3u_info[%d].data malloc fail\n", __func__, idx);
    }
    else
    {
        g_aircast_inst->m3u_info[idx].media_type = idx;
        g_aircast_inst->m3u_info[idx].size = m3u8_buf_size;
        memcpy(g_aircast_inst->m3u_info[idx].m3u_data, play_info->m3u8, m3u8_len);
        g_aircast_inst->m3u_info[idx].m3u_data[m3u8_len] = '\0';
        hccast_log(LL_NOTICE, "[%s]: g_aircast_inst->m3u_info[%d].data size :%d\n", __func__, idx, g_aircast_inst->m3u_info[idx].size);
    }
}

static void _hccast_air_m3u_url_update(int idx, char *data, int len)
{
    hccast_air_mp_m3u_t m3u_info;
    
    m3u_info.media_type = idx;
    m3u_info.size = len;
    m3u_info.m3u_data = data;
    g_aircast_inst->mp_func.mp_m3u_info_update(&m3u_info);
}

static void _hccast_air_m3u_info_set(struct mlhls_m3u8_info* play_info)
{
    static int last_live_cid;
    static int live_set_play_info_cnt = 0;
    int cid = play_info->id >> 8;

    if (g_aircast_inst->url_type == 2)
    {
        if (cid != last_live_cid)
        {
            last_live_cid = cid;
            live_set_play_info_cnt = 1;
        }
        else
        {
            live_set_play_info_cnt++;
        }
    }
    else
    {
        live_set_play_info_cnt = 0;
    }

    if (live_set_play_info_cnt >= 2)
    { 
        if (play_info->type == 2)
        {
            _hccast_air_m3u_url_update(HCCAST_AIR_MP_M3U_VIDEO, play_info->m3u8, strlen(play_info->m3u8));
            g_aircast_inst->url_duration = play_info->total_time;
            g_aircast_inst->url_type = play_info->url_type;
        }
        else if (play_info->type == 1)
        {
            _hccast_air_m3u_url_update(HCCAST_AIR_MP_M3U_AUDIO, play_info->m3u8, strlen(play_info->m3u8));
        }
        else
        {
            hccast_log(LL_WARNING, "%s: unknown type.\n", __FUNCTION__);
        }
    }
    else  
    {
        if (play_info->type == 2)
        {
            _hccast_air_m3u_url_set(HCCAST_AIR_MP_M3U_VIDEO, play_info);
            hccast_log(LL_INFO, "[%s]:V: id = %d, total_len = %d, g_aircast_inst->mp_duration = %d \n", __func__, play_info->id, play_info->total_len, play_info->total_time);
            g_aircast_inst->url_duration = play_info->total_time;
            g_aircast_inst->url_type = play_info->url_type;
        }
        else if (play_info->type == 1)
        {
            _hccast_air_m3u_url_set(HCCAST_AIR_MP_M3U_AUDIO, play_info);
            hccast_log(LL_INFO, "[%s]:A: id = %d, total_len = %d, g_aircast_inst->mp_duration = %d \n", __func__, play_info->id, play_info->total_len, play_info->total_time);
        }
        else
        {
            hccast_log(LL_WARNING, "%s: unknown type.\n", __FUNCTION__);
        }
    }

    g_aircast_inst->url_ad_duration = play_info->total_time;
}

static int _hccast_air_url_set(struct air_url_info *puri_info)
{
    int ret = 0;
    int m3u_uri = 0;
    hccast_air_mp_uri_t mp_uri = {0};

    if (puri_info == NULL)
    {
        return -1;
    }

    if ((strstr(puri_info->url, "Advertisement")) && (strstr(puri_info->url, "V://")) && (strstr(puri_info->url, "A://")) )
    {
        hccast_log(LL_NOTICE, "%s()This is Advertisement url.\n", __func__);

        if ((strstr(puri_info->url, "V://")) && (strstr(puri_info->url, "A://")))
        {
            mp_uri.uri_type = HCCAST_AIR_MP_URI_M3U;
            mp_uri.m3u_info[HCCAST_AIR_MP_M3U_VIDEO].size = g_aircast_inst->m3u_info[HCCAST_AIR_MP_M3U_VIDEO].size;
            mp_uri.m3u_info[HCCAST_AIR_MP_M3U_VIDEO].m3u_data = g_aircast_inst->m3u_info[HCCAST_AIR_MP_M3U_VIDEO].m3u_data;
            mp_uri.m3u_info[HCCAST_AIR_MP_M3U_VIDEO].media_type = g_aircast_inst->m3u_info[HCCAST_AIR_MP_M3U_VIDEO].media_type;
            mp_uri.m3u_info[HCCAST_AIR_MP_M3U_AUDIO].size = g_aircast_inst->m3u_info[HCCAST_AIR_MP_M3U_AUDIO].size;
            mp_uri.m3u_info[HCCAST_AIR_MP_M3U_AUDIO].m3u_data = g_aircast_inst->m3u_info[HCCAST_AIR_MP_M3U_AUDIO].m3u_data;
            mp_uri.m3u_info[HCCAST_AIR_MP_M3U_AUDIO].media_type = g_aircast_inst->m3u_info[HCCAST_AIR_MP_M3U_AUDIO].media_type;
            g_aircast_inst->url_is_ad = 1;
            m3u_uri = 1;
        }
    }
    else if ((strstr(puri_info->url, "V://")) && (strstr(puri_info->url, "A://")) ) //double url
    {
        hccast_log(LL_NOTICE, "%s()This is multi aircast url.\n", __func__);
        
        mp_uri.uri_type = HCCAST_AIR_MP_URI_M3U;
        mp_uri.m3u_info[HCCAST_AIR_MP_M3U_VIDEO].size = g_aircast_inst->m3u_info[HCCAST_AIR_MP_M3U_VIDEO].size;
        mp_uri.m3u_info[HCCAST_AIR_MP_M3U_VIDEO].m3u_data = g_aircast_inst->m3u_info[HCCAST_AIR_MP_M3U_VIDEO].m3u_data;
        mp_uri.m3u_info[HCCAST_AIR_MP_M3U_VIDEO].media_type = g_aircast_inst->m3u_info[HCCAST_AIR_MP_M3U_VIDEO].media_type;
        mp_uri.m3u_info[HCCAST_AIR_MP_M3U_AUDIO].size = g_aircast_inst->m3u_info[HCCAST_AIR_MP_M3U_AUDIO].size;
        mp_uri.m3u_info[HCCAST_AIR_MP_M3U_AUDIO].m3u_data = g_aircast_inst->m3u_info[HCCAST_AIR_MP_M3U_AUDIO].m3u_data;
        mp_uri.m3u_info[HCCAST_AIR_MP_M3U_AUDIO].media_type = g_aircast_inst->m3u_info[HCCAST_AIR_MP_M3U_AUDIO].media_type;
        g_aircast_inst->url_is_ad = 0;
        m3u_uri = 1;
    }
    else
    {
        mp_uri.uri = puri_info->url;
        mp_uri.uri_type = HCCAST_AIR_MP_URI_SINGLE;
        g_aircast_inst->url_is_ad = 0;
        hccast_log(LL_NOTICE, "video+audio:%s\n", mp_uri.uri);
    }

    ret = g_aircast_inst->mp_func.mp_uri_set(&mp_uri);
    if (m3u_uri)
    {
        _hccast_air_m3u_buf_free();
    }

    return ret;
}

static void _hccast_air_url_play(void *param)
{
    struct air_url_info *puri_info = param;

    hccast_log(LL_NOTICE, "[%s][%d]: AIRCAST_SET_URL \n", __func__, __LINE__);

    //This case for aircast mirror callback.
    if (strstr(puri_info->url, "music.tc.qq"))
    {
        g_aircast_inst->url_need_skip = 1;
        hccast_log(LL_NOTICE, "AIRCAST_SET_URL---mark special url, need ignore\n");
        return ;
    }
    else if (strstr(puri_info->url, "https://adsmind.gdtimg.com/") || strstr(puri_info->url, "GDTMediaCache+")) //skip can not play advertisment.
    {
        hccast_log(LL_NOTICE, "AIRCAST_SET_URL---mark special url, need ignore\n");
        return ;
    }

    g_aircast_inst->url_need_skip = 0;

    if (g_aircast_av_func._video_close)
    {
        g_aircast_av_func._video_close();
    }

    if (g_aircast_av_func._audio_close)
    {
        g_aircast_av_func._audio_close();
    }

    if (hccast_air_mirror_state_get())
    {
        hccast_air_event_notify(HCCAST_AIR_MIRROR_STOP, NULL, NULL);
    }

    if (_hccast_air_url_set(puri_info) < 0)
    {
        return; 
    }

    g_aircast_inst->url_cid = puri_info->cid;
    g_aircast_inst->mp_url = 1;
    g_aircast_inst->mp_duration = 0;
    g_aircast_inst->mp_position = 0;

    _hccast_air_media_state_set(AIRCAST_VIDEO_LOADING, (void *)g_aircast_inst->url_cid);
}

static void _hccast_air_url_stop(void *param)
{
    unsigned int stop_param = (unsigned int)param;
    unsigned short cid = stop_param & 0xffff;
    unsigned short abnormal_disconnect = (stop_param & 0xffff0000) >> 16;
    int stop_play = 1;

    hccast_log(LL_NOTICE, "[%s][%d]: AIRCAST_STOP_PLAY %d, %d\n", __FUNCTION__, __LINE__, cid, abnormal_disconnect);
    g_aircast_inst->url_duration = 0;
    g_aircast_inst->url_type = 0;

    if (g_aircast_inst->mp_url)
    {
        if (abnormal_disconnect)
        {
            if (stop_play)
            {
                g_aircast_inst->mp_url = 0;
                g_aircast_inst->mp_func.mp_stop();
                g_aircast_inst->url_is_ad = 0;
            }
            else
            {
                hccast_log(LL_NOTICE, "Not stop play for abdisconnect.\n");
            }

        }
        else
        {
            g_aircast_inst->mp_url = 0;
            g_aircast_inst->mp_func.mp_stop();
            g_aircast_inst->url_is_ad = 0;
        }

    }

    hccast_log(LL_NOTICE, "%s: AIRCAST_STOP_PLAY done\n", __FUNCTION__);

    g_aircast_inst->mp_duration = 0;
}

static void _hccast_air_url_seek(void *param)
{
    int64_t seek_time_ms = 0;

    if (g_aircast_inst->url_type == 1 || g_aircast_inst->url_type == 2)
    {
        hccast_log(LL_WARNING, "[%s][%d]:ignore seek, url_type = %d \n", __func__, __LINE__, g_aircast_inst->url_type);
        return;
    }

    hccast_log(LL_NOTICE, "[%s][%d]:seek position = %d\n", __func__, __LINE__, (unsigned int)param);
    seek_time_ms = (int)param * 1000;
    g_aircast_inst->mp_func.mp_seek(seek_time_ms);//need to change to ms.

    AircastPlayerState_T playerStat;
    _hccast_air_get_player_state(&playerStat);
    if (playerStat.ret == 0)
    {
        g_aircast_inst->mp_last_seek_pos = playerStat.currTime;
    }

    _hccast_air_media_state_set(AIRCAST_VIDEO_LOADING, (void *)g_aircast_inst->url_cid);
}

static void _hccast_air_url_play_info_get(AircastPlayerState_T *pplayerStat)
{
    int cid = pplayerStat->ret;
    char *fix_str = "";
    int diff = 0;

    _hccast_air_get_player_state(pplayerStat);
    if (pplayerStat->status == AIRCAST_MEDIA_STATUS_PLAYING \
        && !pplayerStat->totalTime \
        && pplayerStat->currTime > pplayerStat->totalTime)
    {
        pplayerStat->totalTime = g_aircast_inst->url_duration;
        fix_str = "f1";
    }
    pplayerStat->volume = g_aircast_inst->url_cid;
    if (!g_aircast_inst->mp_duration && pplayerStat->status == AIRCAST_MEDIA_STATUS_PLAYING)
        g_aircast_inst->mp_duration = pplayerStat->totalTime;

    if ((g_aircast_inst->mp_event == AIRCAST_VIDEO_LOADING) && (pplayerStat->status != AIRCAST_MEDIA_STATUS_PAUSED))
    {
        diff = pplayerStat->currTime > g_aircast_inst->mp_last_seek_pos ? pplayerStat->currTime - g_aircast_inst->mp_last_seek_pos : g_aircast_inst->mp_last_seek_pos - pplayerStat->currTime;
        if (diff > 1)
        {
            _hccast_air_media_state_set(AIRCAST_VIDEO_PLAY, 0);
        }
    }
    if ((pplayerStat->ret == 0) && (pplayerStat->status == AIRCAST_MEDIA_STATUS_STOPPED))
    {
        if (cid > g_aircast_inst->url_cid)
        {
            pplayerStat->currTime = 0;//g_aircast_inst->mp_duration;
            pplayerStat->totalTime = 0;//g_aircast_inst->mp_duration;
            fix_str = "f2";
        }
        else if (g_aircast_inst->mp_duration)
        {

            pplayerStat->currTime = g_aircast_inst->mp_duration;
            pplayerStat->totalTime = g_aircast_inst->mp_duration;
            fix_str = "f3";
        }
    }

    if (g_aircast_inst->url_type == 2 && pplayerStat->currTime > pplayerStat->totalTime)
    {
        pplayerStat->totalTime = pplayerStat->currTime + 10;
        fix_str = "f4";
    }

    if (g_aircast_inst->url_is_ad)
    {
        if ((g_aircast_inst->mp_position > pplayerStat->currTime) && (pplayerStat->status == AIRCAST_MEDIA_STATUS_PLAYING))
        {
            pplayerStat->currTime = g_aircast_inst->mp_position;
            fix_str = "f5";
        }
    }

    g_aircast_inst->mp_position = pplayerStat->currTime;
}

static void _hccast_air_mirror_start()
{
    g_aircast_inst->mirror_cnt ++;
    g_aircast_inst->url_need_skip = 0;

    hccast_log(LL_NOTICE, "[%s][%d]:AIRCAST_MIRROR_START (%d)\n", __func__, __LINE__, g_aircast_inst->mirror_cnt);
    
    if (g_aircast_inst->mp_url)
    {
        g_aircast_inst->mp_func.mp_stop();
        g_aircast_inst->mp_url = 0;
    }       
    
    if (hccast_air_event_notify(HCCAST_AIR_MIRROR_START, NULL, NULL) < 0)
    {
        hccast_log(LL_NOTICE, "[%s][%d]: App condition not allow to open video and audio.\n", __func__, __LINE__);
        g_aircast_inst->mirror_cnt--;
        return;
    }
    else
    {
        /* video_open is now called from video_codec_detect callback in libaircast */
        if (g_aircast_av_func._audio_open)
        {
            g_aircast_av_func._audio_open();
        }
    }
}

static void _hccast_air_mirror_stop()
{
    hccast_log(LL_NOTICE, "[%s][%d]:AIRCAST_MIRROR_STOP (%d)\n", __func__, __LINE__, g_aircast_inst->mirror_cnt);

    if (g_aircast_inst->mirror_cnt > 1)
    {
        hccast_log(LL_NOTICE, "mirror not need close.\n");
        g_aircast_inst->mirror_cnt--;
        return ;
    }

    if (g_aircast_av_func._video_close)
    {
        g_aircast_av_func._video_close();
    }

    if (g_aircast_inst->audio_opened == 0)
    {
        hccast_log(LL_NOTICE, "[%s][%d]:audio need close.\n", __func__, __LINE__);
        if (g_aircast_av_func._audio_close)
        {
            g_aircast_av_func._audio_close();
        }
    }

    hccast_air_av_take_reset();

    //for air-mirror change for aircast stream.
    if (g_aircast_inst->mp_url == 0 && hccast_air_mirror_state_get())
    {
        g_aircast_inst->mirror_cnt--;
        hccast_air_event_notify(HCCAST_AIR_MIRROR_STOP, NULL, NULL);
    }
}

static void _hccast_air_volume_set(void *param)
{
    int volume = (int)param;
    int vol_cid = -1;
    hccast_air_api_ioctl(AIRCAST_GET_VOL_ID, &vol_cid, 0);
    int vol = 0;

    hccast_log(LL_DEBUG, "[%s][%d]AIRCAST_SET_VOLUME:vol=%d\n", __func__, __LINE__, volume);

    //range[-30 ~ 0]
    if (volume < -30)
    {
        hccast_log(LL_NOTICE, "[%s][%d]AIRCAST_SET_VOLUME: inval volume\n", __func__, __LINE__);
        return ;
    }
    else if (volume <= -29)
    {
        vol = 0;
    }
    else
    {
        vol = (30 + volume) * 100 / 30;
    }

    //set volume
    if ((g_aircast_inst->mp_url) && (vol == 0))
    {
        hccast_log(LL_NOTICE, "Aircast skip this time setting vol.\n");
    }
    else
    {
        if (g_aircast_inst->mp_url)
        {
            g_aircast_inst->mp_func.mp_volume_set(vol);
        }
        else
        {
            hccast_air_event_notify(HCCAST_AIR_SET_AUDIO_VOL, (void*)vol, NULL);
        }      
    }
}

static void _hccast_air_audio_start()
{
    hccast_air_mp_status_e mp_status;
    g_aircast_inst->audio_cnt ++;
    hccast_log(LL_NOTICE, "[%s][%d]:AIRCAST_AUDIO_START %d\n", __func__, __LINE__, g_aircast_inst->audio_cnt);

    g_aircast_inst->mp_func.mp_status_get(&mp_status);
    if (g_aircast_inst->mp_url && (mp_status != HCCAST_AIR_MP_STATUS_STOP))
    {
        hccast_log(LL_NOTICE, "[%s][%d] AIRCAST_AUDIO_START: now just skip audio open operation.\n", __func__, __LINE__);
        return;
    }

    if (!hccast_air_mirror_state_get() && !g_aircast_inst->mp_url)
    {
        if (hccast_air_event_notify(HCCAST_AIR_AUDIO_START, NULL, NULL) < 0)
        {
            hccast_log(LL_NOTICE, "[%s][%d]: App condition not allow to open audio.\n", __func__, __LINE__);
            return;
        }
        else
        {
            if (g_aircast_av_func._audio_open)
            {
                g_aircast_av_func._audio_open();
                g_aircast_inst->audio_opened = 1;
            }
        }
    }
    else
    {
        if (g_aircast_av_func._audio_open)
        {
            if (g_aircast_inst->mp_url)
                g_aircast_inst->mp_func.mp_stop();
            g_aircast_av_func._audio_open();
            g_aircast_inst->audio_opened = 1;
        }
    }
}

static void _hccast_air_audio_stop()
{
    hccast_log(LL_NOTICE, "[%s][%d]:AIRCAST_AUDIO_STOP %d\n", __func__, __LINE__, g_aircast_inst->audio_cnt);
    if (g_aircast_av_func._audio_close)
    {
        g_aircast_av_func._audio_close();
    }
    
    g_aircast_inst->audio_cnt --;
    g_aircast_inst->audio_opened = 0;

    if (!hccast_air_mirror_state_get() && !g_aircast_inst->mp_url)
    {
        hccast_air_event_notify(HCCAST_AIR_AUDIO_STOP, NULL, NULL);
    }
}

static void _hccast_air_wifi_func_set(void)
{
#ifdef __HCRTOS__
#ifdef WIFI_AIC8800D_SUPPORT
	if (HCCAST_NET_WIFI_8800D == hccast_wifi_mgr_get_wifi_model())
	{
		airp2p_wifi_func wifi_func;
		memset(&wifi_func, 0, sizeof(airp2p_wifi_func));
		wifi_func.airp2p_netutils_init = hccast_nl80211_socket_init;
		wifi_func.airp2p_netutils_cleanup = hccast_nl80211_socket_cleanup;;
		wifi_func.airp2p_set_monitor_mode = hccast_nl80211_set_monitor_mode;
		wifi_func.airp2p_set_managed_mode = hccast_nl80211_set_managed_mode;
		wifi_func.airp2p_set_channel = hccast_nl80211_set_channel;
		airp2p_set_wifi_func(&wifi_func);
	}
#endif
#endif
}

static void _hccast_air_event_handler(int event_type, void *param)
{
    struct mlhls_m3u8_info play_info;

    switch (event_type)
    {
        case AIRCAST_SET_URL:
            _hccast_air_url_play(param);
            break;
        case AIRCAST_STOP_PLAY:
            _hccast_air_url_stop(param);
            break;
        case AIRCAST_GET_PLAY_INFO:
            _hccast_air_url_play_info_get(param);
            break;
        case AIRCAST_URL_SEEK:
            _hccast_air_url_seek(param);
            break;
        case AIRCAST_URL_PAUSE:
            hccast_log(LL_NOTICE, "[%s][%d]:AIRCAST_URL_PAUSE \n", __func__, __LINE__);
            g_aircast_inst->mp_func.mp_pause();
            break;
        case AIRCAST_URL_RESUME_PLAY:
            hccast_log(LL_NOTICE, "[%s][%d]:AIRCAST_URL_RESUME_PLAY \n", __func__, __LINE__);
            g_aircast_inst->mp_func.mp_play();
            break;
        case AIRCAST_MIRROR_START:
            _hccast_air_mirror_start();
            break;
        case AIRCAST_MIRROR_STOP:
            _hccast_air_mirror_stop();
            break;
        case AIRCAST_SET_VOLUME:
            _hccast_air_volume_set(param);
            break;
        case AIRCAST_AUDIO_START:
            _hccast_air_audio_start();
            break;
        case AIRCAST_AUDIO_STOP:
            _hccast_air_audio_stop();
            break;
        case AIRCAST_SET_PLAY_INFO:
            memcpy(&play_info, param, sizeof(play_info));
            _hccast_air_m3u_info_set(&play_info);
            break;
        case AIRCAST_INVALID_CERT:
            hccast_air_event_notify(HCCAST_AIR_INVALID_CERT, NULL, NULL);
            break;
        case AIRCAST_CONNRESET:
            hccast_air_event_notify(HCCAST_AIR_BAD_NETWORK, NULL, NULL);
            break;
        case AIRCAST_FAKE_LIB:
            hccast_air_event_notify(HCCAST_AIR_FAKE_LIB, NULL, NULL);
            break;
        case AIRCAST_CONNECTIONS_ADD:
            g_aircast_inst->connection_cnt++;
            hccast_air_event_notify(HCCAST_AIR_PHONE_CONNECT, NULL, NULL);
            break;
        case AIRCAST_CONNECTIONS_REMOVE:
            g_aircast_inst->connection_cnt--;
            if (g_aircast_inst->connection_cnt == 0)
            {
                hccast_air_event_notify(HCCAST_AIR_PHONE_DISCONNECT, NULL, NULL);
            }     
            break;
        case AIRCAST_PHONE_MODEL:
            hccast_air_event_notify(HCCAST_AIR_PHONE_MODEL, (void*)param, NULL);
            break;
        case AIRCAST_P2P_INVALID_CERT:
            hccast_log(LL_NOTICE, "AIRCAST_P2P_INVALID_CERT(%d)\n", event_type);
            hccast_air_event_notify(HCCAST_AIR_P2P_INVALID_CERT, NULL, NULL);
            break;
        case AIRCAST_HID_INVALID_CERT:
            hccast_log(LL_NOTICE, "HCCAST_AIR_HID_INVALID_CERT(%d)\n", event_type);
            hccast_air_event_notify(HCCAST_AIR_HID_INVALID_CERT, NULL, NULL);
            break;
        case AIRCAST_PIN_AUTH_START:
            hccast_air_event_notify(HCCAST_AIR_PIN_AUTH_START, NULL, NULL);
            break;
        case AIRCAST_PIN_AUTH_FAIL:
            hccast_air_event_notify(HCCAST_AIR_PIN_AUTH_FAIL, NULL, NULL);
            break;
        case AIRCAST_PIN_AUTH_SUCCESS:
            hccast_air_event_notify(HCCAST_AIR_PIN_AUTH_SUCCESS, NULL, NULL);
            break;
        case AIRCAST_HIDM_INVALID_CERT:
            hccast_log(LL_NOTICE, "AIRCAST_HIDM_INVALID_CERT(%d)\n", event_type);
            hccast_air_event_notify(HCCAST_AIR_HIDM_INVALID_CERT, NULL, NULL);
            break;
        case AIRCAST_GET_VOLUME:
            hccast_air_event_notify(HCCAST_AIR_GET_AUDIO_VOL, (void*)param, NULL);
            break;
        case AIRCAST_DEVICE_ID:
            hccast_air_event_notify(HCCAST_AIR_DEVICE_ID, (void*)param, NULL);
            break;
        default:
            hccast_log(LL_NOTICE, "[%s][%d]event: %d\n", __func__, __LINE__, event_type);
            break;
    }
}

int hccast_air_service_init(hccast_air_event_callback aircast_cb)
{
    if (!g_aircast_inst)
    {
        g_aircast_inst = (_hccast_air_inst_t *)malloc(sizeof(_hccast_air_inst_t));
        memset(g_aircast_inst, 0, sizeof(_hccast_air_inst_t));
        pthread_mutex_init(&g_aircast_inst->srv_mutex, NULL);
    }
    g_aircast_inst->url_cid = -1;
    g_aircast_inst->quick_mode = 2;
    g_aircast_inst->dsc_func.dsc_aes_ctr_open = hccast_dsc_aes_ctr_open;
    g_aircast_inst->dsc_func.dsc_aes_cbc_open = hccast_dsc_aes_cbc_open;
    g_aircast_inst->dsc_func.dsc_ctx_destroy = hccast_dsc_ctx_destroy;
    g_aircast_inst->dsc_func.dsc_aes_decrypt = hccast_dsc_decrypt;
    g_aircast_inst->dsc_func.dsc_aes_encrypt = hccast_dsc_encrypt;

    if (aircast_cb)
    {
        g_aircast_inst->notifier = aircast_cb;
    }

    hccast_air_api_init();
    memset(g_aircast_inst->m3u_info, 0, sizeof(g_aircast_inst->m3u_info));

    if (g_aircast_sfaddr)
    {
        hccast_air_api_ioctl(AIRCAST_SET_SFADDR, (void *)g_aircast_sfaddr, NULL);
    }

    if (g_aircast_sftype)
    {
        hccast_air_api_ioctl(AIRCAST_SET_SFTYPE, (void *)g_aircast_sftype, NULL);
    }

    hccast_air_api_set_notifier(_hccast_air_event_handler);
    hccast_air_api_service_init();
#ifdef SUPPORT_AIRP2P    
    hccast_air_api_p2p_service_init();
#endif
    return 0;
}

int hccast_air_service_start()
{
    int aircast_mode;

    pthread_mutex_lock(&g_aircast_inst->srv_mutex);
    if (g_aircast_inst->srv_started)
    {
        hccast_log(LL_WARNING, "[%s]: aircast service has been start\n", __func__);
        pthread_mutex_unlock(&g_aircast_inst->srv_mutex);
        return 0;
    }

    _hccast_air_mdnssd_start();//just need start once time.
    _hccast_air_mirror_res_set();

    if (g_aircast_inst->p2p_started)
    {
        aircast_mode = AIRCAST_MIRROR_ONLY;
    }
    else
    {
        aircast_mode = _hccast_air_mirror_mode_get();
    }
    
    hccast_air_api_ioctl(AIRCAST_SET_AV_FUNC, &g_aircast_av_func, 0);
    hccast_air_api_ioctl(AIRCAST_SET_AES_FUNC, &g_aircast_inst->dsc_func, 0);      
    hccast_air_api_ioctl(AIRCAST_SET_MIRROR_MODE, (void *)aircast_mode, NULL);
    hccast_air_api_service_start(g_aircast_inst->service_name, g_aircast_inst->ifname);

    g_aircast_inst->srv_started = 1;
    pthread_mutex_unlock(&g_aircast_inst->srv_mutex);
    hccast_log(LL_NOTICE, "[Aircast]: hc_aircast_service_start done\n");

    return 0;
}

int hccast_air_service_stop()
{
    if (!g_aircast_inst)
    {
        return 0;
    }

    pthread_mutex_lock(&g_aircast_inst->srv_mutex);
    if (g_aircast_inst->srv_started == 0)
    {
        hccast_log(LL_WARNING, "[%s]: aircast service has been stop\n", __func__);
        pthread_mutex_unlock(&g_aircast_inst->srv_mutex);
        return 0;
    }

    hccast_air_api_service_stop();
    _hccast_air_mdnssd_stop();

    g_aircast_inst->srv_started = 0;
    g_aircast_inst->connection_cnt = 0;
    pthread_mutex_unlock(&g_aircast_inst->srv_mutex);

    hccast_log(LL_NOTICE, "[Aircast]: hc_aircast_service_stop done\n");

    return 0;
}

int hccast_air_service_is_started()
{
    int started = 0;

    pthread_mutex_lock(&g_aircast_inst->srv_mutex);
    started = g_aircast_inst->srv_started;
    pthread_mutex_unlock(&g_aircast_inst->srv_mutex);

    return started;
}

int hccast_air_p2p_start(char *if_name, int ch, char *pin)
{
#ifdef SUPPORT_AIRP2P
    pthread_mutex_lock(&g_aircast_inst->srv_mutex);
    if (g_aircast_inst->p2p_started)
    {
        hccast_log(LL_WARNING, "[%s]: airp2p has been start\n", __func__);
        pthread_mutex_unlock(&g_aircast_inst->srv_mutex);
        return 0;
    }

    _hccast_air_wifi_func_set();
    hccast_air_api_ioctl(AIRCAST_SET_AIRP2P_EN, (void *)1, NULL);
    if (if_name)
        strncpy(g_aircast_inst->p2p_ifname, if_name, sizeof(g_aircast_inst->p2p_ifname) - 1);
    airp2p_start(if_name, ch);
    if (hccast_wifi_mgr_get_wifi_model() == HCCAST_NET_WIFI_8800D && if_name)
        hccast_net_mac_filter_set_wide(if_name);
    g_aircast_inst->p2p_started = 1;
    hccast_air_api_ioctl(AIRCAST_SET_AIRP2P_PIN, (void *)pin, 0);
    pthread_mutex_unlock(&g_aircast_inst->srv_mutex);
#endif
    return 0;
}

int hccast_air_p2p_stop(void)
{
#ifdef SUPPORT_AIRP2P
    pthread_mutex_lock(&g_aircast_inst->srv_mutex);
    if (!g_aircast_inst->p2p_started)
    {
        hccast_log(LL_WARNING, "[%s]: airp2p has been stop\n", __func__);
        pthread_mutex_unlock(&g_aircast_inst->srv_mutex);
        return 0;
    }

    airp2p_stop();
    hccast_air_api_ioctl(AIRCAST_SET_AIRP2P_EN, (void *)0, NULL);
    if (hccast_wifi_mgr_get_wifi_model() == HCCAST_NET_WIFI_8800D && g_aircast_inst->p2p_ifname[0])
        hccast_net_mac_filter_cast_leave(g_aircast_inst->p2p_ifname);
    g_aircast_inst->p2p_started = 0;
    g_aircast_inst->p2p_ifname[0] = '\0';
    pthread_mutex_unlock(&g_aircast_inst->srv_mutex);
#endif
    return 0;
}

int hccast_air_stop_playing(void)
{
    unsigned int wait_time;
    unsigned int tick = _hccast_air_get_tick();

    if (hccast_air_mirror_state_get())
    {
        wait_time = 5000;
        hccast_log(LL_NOTICE, "[%s:%u] begin stop air-mirror.\n", __func__, tick);
        hccast_air_api_event_notify(AIRCAST_USER_MIRROR_STOP, 0);
        while (hccast_air_mirror_state_get() && ((_hccast_air_get_tick() - tick) < wait_time))
        {
            usleep(20 * 1000);
        }
    }
    else if (hccast_air_audio_state_get())
    {
        wait_time = 2000;
        hccast_log(LL_NOTICE, "[%s:%u] begin stop air-music.\n", __func__, tick);
        if (_hccast_air_url_skip_get())
        {
            hccast_air_api_event_notify(AIRCAST_USER_AUDIO_STOP, 0);
            hccast_air_api_event_notify(AIRCAST_USER_MIRROR_STOP, 0);
            _hccast_air_url_skip_set(0);
        }
        else
        {
            hccast_air_api_event_notify(AIRCAST_USER_AUDIO_STOP, 0);
        }
        
        while (hccast_air_audio_state_get() && (_hccast_air_get_tick() - tick) < wait_time)
        {
            usleep(20 * 1000);
        }
    }
    else if (g_aircast_inst->mp_url)
    {
        wait_time = 5000;
        int last_time = _hccast_air_get_tick();
        int cur_time = 0;
        hccast_log(LL_NOTICE, "[%s:%u] begin stop air-media.\n", __func__, tick);
        hccast_air_api_event_notify(AIRCAST_VIDEO_USEREXIT, 0);
        while (g_aircast_inst->mp_url)
        {
            cur_time = _hccast_air_get_tick();

            if ((cur_time - tick) > wait_time)
            {
                hccast_log(LL_NOTICE, "Timeout: %d %d\n", cur_time, tick);
                break;
            }

            if ((cur_time - last_time) > 1000)
            {
                hccast_air_api_event_notify(AIRCAST_VIDEO_USEREXIT, 0);
                last_time = cur_time;
            }

            usleep(20 * 1000);
        }
    }
    else
    {
        hccast_log(LL_INFO, "%s nothing to do.\n", __func__);
    }

    hccast_log(LL_NOTICE, "[%s:%u] done.\n", __func__, _hccast_air_get_tick());

    return 0;
}

int hccast_air_mirror_state_get(void)
{
    return g_aircast_inst->mirror_cnt;
}

int hccast_air_audio_state_get(void)
{
    return g_aircast_inst->audio_cnt;
}

int hccast_air_connect_state_get(void)
{
    return ((g_aircast_inst->connection_cnt == 0) ? 0 : 1);
}

int hccast_air_is_playing_music(void)
{
    if (g_aircast_inst->mirror_cnt == 0)
    {
        return g_aircast_inst->audio_opened && g_aircast_inst->audio_cnt;
    }
    else
    {
        return 0;
    }
}

int hccast_air_p2p_channel_set(int channel)
{
    return airp2p_channel_set(channel);       
}

int hccast_air_set_resolution(unsigned int width, unsigned int height, unsigned int fps)
{
    if (width && height && fps)
    {
        g_aircast_inst->res_width = width;
        g_aircast_inst->res_height = height;
        g_aircast_inst->res_fps = fps;
        return 0;
    }

    return -1;
}

int hccast_air_preemption_set(int enable)
{
    hccast_air_api_ioctl(AIRCAST_SET_PREEMPTION, (void *)enable, NULL);
    return 0;
}

int hccast_air_h265_enable_set(int enable)
{
    hccast_air_api_ioctl(AIRCAST_SET_H265_EN, (void *)enable, NULL);
    return 0;
}

int hccast_air_p2p_pin_set(char *pin, int pk_random)
{
    if (pin)
    {
        memset(g_aircast_inst->airp2p_pin, 0, sizeof(g_aircast_inst->airp2p_pin));
        snprintf(g_aircast_inst->airp2p_pin, sizeof(g_aircast_inst->airp2p_pin), "%s", pin);
        hccast_air_api_ioctl(AIRCAST_SET_AIRP2P_PIN, (void *)g_aircast_inst->airp2p_pin, pk_random);
    }

    return 0;
}

int hccast_air_service_name_set(char *service_name)
{
    if (g_aircast_inst)
    {
        strncpy(g_aircast_inst->service_name, service_name, sizeof(g_aircast_inst->service_name));
    }
    
    return 0;
}

int hccast_air_param_set(hccast_air_param_t *param)
{
    if (param && g_aircast_inst)
    {
        g_aircast_inst->aircast_mode = param->aircast_mode;
        strncpy(g_aircast_inst->service_name, param->service_name, sizeof(g_aircast_inst->service_name));
        strncpy(g_aircast_inst->ifname, param->ifname, sizeof(g_aircast_inst->ifname));
        
        if (param->mp_func)
        {
            memcpy(&g_aircast_inst->mp_func, param->mp_func, sizeof(hccast_air_mp_func_t));
        }
    }

    return 0;
}

int hccast_air_mp_status_update(hccast_air_mp_status_e status)
{
     switch (status)
    {
        case HCCAST_AIR_MP_STATUS_STOP:
            g_aircast_inst->mp_url = false;
            _hccast_air_media_state_set(AIRCAST_VIDEO_ENDED, NULL);
            break;
        case HCCAST_AIR_MP_STATUS_PAUSED:
            _hccast_air_media_state_set(AIRCAST_VIDEO_PAUSED, NULL);
            break;
        case HCCAST_AIR_MP_STATUS_PLAYING:
            _hccast_air_media_state_set(AIRCAST_VIDEO_PLAY, NULL);
            break;
        case HCCAST_AIR_MP_STATUS_BUFFERING:
            _hccast_air_media_state_set(AIRCAST_VIDEO_LOADING, NULL);
            break;
        default :
            break;
    }   

    return 0;
}

int hccast_air_mirror_mode_set(hccast_air_mode_e mode)
{
    if (g_aircast_inst)
    {
        g_aircast_inst->aircast_mode = mode;
    } 
   
    return 0;
}

int hccast_air_quick_mode_set(int quick_mode)
{
    if (g_aircast_inst)
    {
        g_aircast_inst->quick_mode = quick_mode;
    }

    return 0;
}

int hccast_air_quick_mode_get(int *quick_mode)
{
    if (quick_mode)
    {
        *quick_mode = g_aircast_inst->quick_mode;
    }
    
    return 0;
}

int hccast_air_video_config_set(hccast_air_video_config_t *video_config)
{
    if (video_config)
    {
        memcpy(&g_aircast_inst->video_config, video_config, sizeof(hccast_air_video_config_t));
    }

    return 0;
}

int hccast_air_video_config_get(hccast_air_video_config_t *video_config)
{
    if (video_config)
    {
        memcpy(video_config, &g_aircast_inst->video_config, sizeof(hccast_air_video_config_t));
    }

    return 0;
}

int hccast_air_audio_decode_set(int disable)
{
    g_aircast_inst->audio_decode_disable = disable;
    return 0;
}

int hccast_air_audio_decode_disabled(void)
{
    return g_aircast_inst->audio_decode_disable;
}

int hccast_air_hid_service_init(void)
{
    hccast_air_api_hid_service_init();
    return 0;
}

int hccast_air_hidm_service_init(void)
{
    hccast_air_api_hidm_service_init();
    return 0;
}

int hccast_air_sfaddr_set(unsigned int addr)
{
    g_aircast_sfaddr = addr;

    return 0;
}

int hccast_air_sftype_set(unsigned int type)
{
    g_aircast_sftype = type;

    return 0;
}

int hccast_air_p2p_country_code_get(char *ifname, char *code_str, int en_bc_req)
{
#ifdef HCRTOS
    _hccast_air_wifi_func_set();
    return airp2p_country_code_get(ifname, code_str, en_bc_req);
#else
    return -1;
#endif
}

int hccast_air_idr_request(void)
{
    hccast_air_api_event_notify(AIRCAST_REQUEST_KEYFRAME, NULL);
    return 0;
}
