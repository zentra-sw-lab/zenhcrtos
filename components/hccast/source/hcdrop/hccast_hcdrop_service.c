#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>
#include <hcdrop/hcdrop_api.h>
#include <hc_mdns.h>
#include <hccast_log.h>
#include <hccast_hcdrop.h>
#include <airp2p_api.h>
#include <hccast_wifi_mgr.h>
#include <hccast_net.h>

typedef struct
{
    pthread_mutex_t srv_mutex;
    int srv_started;
    int p2p_started;
    char p2p_ifname[32];
} _hccast_hcdrop_inst_t;

static _hccast_hcdrop_inst_t *g_hcdrop_inst = NULL;
static hccast_hcdrop_evt_notifer g_hccast_event_cb = NULL;

static void _hccast_hcdrop_fill_file_list(hccast_hcdrop_file_list_t *dst, hcdrop_upload_file_t *src)
{
    if (!dst)
        return;
    memset(dst, 0, sizeof(*dst));
    dst->file_list = (hccast_hcdrop_file_info_t *)(src ? src->file_list : NULL);
    dst->num_file_list = src ? src->num_file_list : 0;
    if (src)
        strncpy(dst->sender_name, src->sender_name, sizeof(dst->sender_name) - 1);
}

static int _hccast_hcdrop_event_handler(hcdrop_event_e event_type, void *param)
{
    hccast_hcdrop_event_args_u args;
    memset(&args, 0, sizeof(args));

    switch (event_type)
    {
        case HCDROP_UPLOAD_FILE_DONE:
            hccast_log(LL_NOTICE, "[HCDROP] upload file done\n");
            _hccast_hcdrop_fill_file_list(&args.upload_file, (hcdrop_upload_file_t *)param);
            if (g_hccast_event_cb) return g_hccast_event_cb(HCCAST_HCDROP_EVENT_UPLOAD_FILE_DONE, &args);
            break;
        case HCDROP_UPLOAD_STORAGE_LOW:
        {
            hcdrop_storage_info_t *si = (hcdrop_storage_info_t *)param;
            hccast_log(LL_WARNING, "[HCDROP] storage low\n");
            args.storage.required_bytes = si ? si->required_bytes : 0;
            args.storage.free_bytes = si ? si->free_bytes : 0;
            if (g_hccast_event_cb) return g_hccast_event_cb(HCCAST_HCDROP_EVENT_UPLOAD_STORAGE_LOW, &args);
            break;
        }
        case HCDROP_ASK_PERMISSION:
            hccast_log(LL_NOTICE, "[HCDROP] ask permission\n");
            _hccast_hcdrop_fill_file_list(&args.upload_file, (hcdrop_upload_file_t *)param);
            if (g_hccast_event_cb) return g_hccast_event_cb(HCCAST_HCDROP_EVENT_ASK_PERMISSION, &args);
            break;
        case HCDROP_CLIENT_CONNECTED:
            //hccast_log(LL_NOTICE, "[HCDROP] client connected\n");
            if (g_hccast_event_cb) return g_hccast_event_cb(HCCAST_HCDROP_EVENT_CLIENT_CONNECTED, &args);
            break;
        case HCDROP_CLIENT_DISCONNECTED:
            //hccast_log(LL_NOTICE, "[HCDROP] client disconnected\n");
            if (g_hccast_event_cb) return g_hccast_event_cb(HCCAST_HCDROP_EVENT_CLIENT_DISCONNECTED, &args);
            break;
        case HCDROP_SESSION_START:
            hccast_log(LL_NOTICE, "[HCDROP] session start\n");
            if (g_hccast_event_cb) return g_hccast_event_cb(HCCAST_HCDROP_EVENT_SESSION_START, &args);
            break;
        case HCDROP_SESSION_END:
            hccast_log(LL_NOTICE, "[HCDROP] session end\n");
            if (g_hccast_event_cb) return g_hccast_event_cb(HCCAST_HCDROP_EVENT_SESSION_END, &args);
            break;
        case HCDROP_INVALID_CERT:
            hccast_log(LL_NOTICE, "[HCDROP] HCDROP_INVALID_CERT\n");
            if (g_hccast_event_cb) return g_hccast_event_cb(HCCAST_HCDROP_EVENT_CERT_INVALID, &args);
            break;
        case HCDROP_STORAGE_NOT_READY:
            hccast_log(LL_WARNING, "[HCDROP] storage not ready: please insert USB disk\n");
            if (g_hccast_event_cb) return g_hccast_event_cb(HCCAST_HCDROP_EVENT_STORAGE_NOT_READY, &args);
            break;
        case HCDROP_UPLOAD_PROGRESS:
        {
            hcdrop_upload_progress_t *p = (hcdrop_upload_progress_t *)param;
            args.progress.percent = p ? p->percent : 0;
            hccast_log(LL_INFO, "[HCDROP] upload progress: %d%%\n", args.progress.percent);
            if (g_hccast_event_cb) return g_hccast_event_cb(HCCAST_HCDROP_EVENT_UPLOAD_PROGRESS, &args);
            break;
        }
        case HCDROP_UPLOAD_EXTRACTING:
            hccast_log(LL_NOTICE, "[HCDROP] extracting\n");
            if (g_hccast_event_cb) return g_hccast_event_cb(HCCAST_HCDROP_EVENT_UPLOAD_EXTRACTING, &args);
            break;
        case HCDROP_UPLOAD_EXTRACTING_PROGRESS:
        {
            hcdrop_upload_progress_t *p = (hcdrop_upload_progress_t *)param;
            args.progress.percent = p ? p->percent : 0;
            hccast_log(LL_INFO, "[HCDROP] extracting progress: %d%%\n", args.progress.percent);
            if (g_hccast_event_cb) return g_hccast_event_cb(HCCAST_HCDROP_EVENT_UPLOAD_EXTRACTING_PROGRESS, &args);
            break;
        }
        default:
            hccast_log(LL_NOTICE, "[HCDROP] event: %d\n", event_type);
            break;
    }
    return 0;  /* default: accept */
}

int _hccast_hcdrop_mdnssd_start()
{
    int ipv6_en = 1;
    int mdns_poll_time = 200;//ms
    int mdns_refresh_time = 200;//ms

    hc_mdns_ioctl(HC_MDNS_SET_IPV6_EN, (void*)ipv6_en, NULL);
    hc_mdns_ioctl(HC_MDNS_SET_POLL_TIME, (void*)mdns_poll_time, NULL);
    hc_mdns_ioctl(HC_MDNS_SET_REFRESH_TIME, (void*)mdns_refresh_time, NULL);
    hc_mdns_daemon_start();

    return 0;
}

int _hccast_hcdrop_mdnssd_stop()
{
    hc_mdns_daemon_stop();
    return 0;
}

int hccast_hcdrop_service_init(hccast_hcdrop_evt_notifer notifier)
{
    if (!g_hcdrop_inst)
    {
        g_hcdrop_inst = (_hccast_hcdrop_inst_t *)malloc(sizeof(_hccast_hcdrop_inst_t));
        if (!g_hcdrop_inst)
        {
            return -1;
        }
        memset(g_hcdrop_inst, 0, sizeof(_hccast_hcdrop_inst_t));
        pthread_mutex_init(&g_hcdrop_inst->srv_mutex, NULL);
    }

    hcdrop_server_service_init();
    hcdrop_event_callback_set(_hccast_hcdrop_event_handler);
    g_hccast_event_cb = notifier;

    hccast_log(LL_NOTICE, "[HCDROP] service init done\n");
    return 0;
}

int hccast_hcdrop_service_start(hccast_hcdrop_config_t *config)
{
    int ret;

    if (!g_hcdrop_inst)
    {
        hccast_log(LL_ERROR, "[HCDROP] service not initialized\n");
        return -1;
    }

    if (!config)
    {
        hccast_log(LL_ERROR, "[HCDROP] config is NULL\n");
        return -1;
    }

    pthread_mutex_lock(&g_hcdrop_inst->srv_mutex);
    if (g_hcdrop_inst->srv_started)
    {
        hccast_log(LL_WARNING, "[HCDROP] service already started\n");
        pthread_mutex_unlock(&g_hcdrop_inst->srv_mutex);
        return 0;
    }

    hcdrop_server_config_t srv_cfg;
    memset(&srv_cfg, 0, sizeof(srv_cfg));
    snprintf(srv_cfg.service_name, sizeof(srv_cfg.service_name), "%s", config->service_name);
    snprintf(srv_cfg.ifname, sizeof(srv_cfg.ifname), "%s", config->ifname);

    ret = hcdrop_server_service_start(&srv_cfg);
    if (ret == 0)
    {
        g_hcdrop_inst->srv_started = 1;
        _hccast_hcdrop_mdnssd_start();
        hccast_log(LL_NOTICE, "[HCDROP] service started (name=%s, if=%s)\n",
                   config->service_name, config->ifname);
    }
    else
    {
        hccast_log(LL_ERROR, "[HCDROP] service start failed (%d)\n", ret);
    }

    pthread_mutex_unlock(&g_hcdrop_inst->srv_mutex);
    return ret;
}

int hccast_hcdrop_storage_path_set(const char *path)
{
    int ret;

    if (!g_hcdrop_inst)
    {
        hccast_log(LL_ERROR, "[HCDROP] service not initialized\n");
        return -1;
    }

    pthread_mutex_lock(&g_hcdrop_inst->srv_mutex);

    ret = hcdrop_storage_path_set(path);

    pthread_mutex_unlock(&g_hcdrop_inst->srv_mutex);
    return ret;
}

int hccast_hcdrop_service_stop(void)
{
    if (!g_hcdrop_inst)
    {
        return 0;
    }

    pthread_mutex_lock(&g_hcdrop_inst->srv_mutex);
    if (!g_hcdrop_inst->srv_started)
    {
        hccast_log(LL_WARNING, "[HCDROP] service not started\n");
        pthread_mutex_unlock(&g_hcdrop_inst->srv_mutex);
        return 0;
    }

    hcdrop_server_service_stop();
    _hccast_hcdrop_mdnssd_stop();
    g_hcdrop_inst->srv_started = 0;

    pthread_mutex_unlock(&g_hcdrop_inst->srv_mutex);
    hccast_log(LL_NOTICE, "[HCDROP] service stopped\n");
    return 0;
}

int hccast_hcdrop_transfer_abort(void)
{
    int ret;

    if (!g_hcdrop_inst)
    {
        hccast_log(LL_ERROR, "[HCDROP] service not initialized\n");
        return -1;
    }

    /* Purely a cooperative flag on the libhcdrop side (no socket/file touched
     * here), so no srv_mutex is needed and it is safe to call from any thread. */
    ret = hcdrop_transfer_abort();
    hccast_log(LL_NOTICE, "[HCDROP] transfer abort requested (%d)\n", ret);

    return ret;
}

int hccast_hcdrop_p2p_start(char *if_name, int ch)
{
    if (!g_hcdrop_inst)
    {
        hccast_log(LL_ERROR, "[HCDROP] service not initialized\n");
        return -1;
    }

    pthread_mutex_lock(&g_hcdrop_inst->srv_mutex);
    if (g_hcdrop_inst->p2p_started)
    {
        hccast_log(LL_WARNING, "[%s]: hcdrop p2p has been start\n", __func__);
        pthread_mutex_unlock(&g_hcdrop_inst->srv_mutex);
        return 0;
    }

    if (if_name)
        strncpy(g_hcdrop_inst->p2p_ifname, if_name, sizeof(g_hcdrop_inst->p2p_ifname) - 1);
    airp2p_start(if_name, ch);
    if (hccast_wifi_mgr_get_wifi_model() == HCCAST_NET_WIFI_8800D && if_name)
        hccast_net_mac_filter_set_wide(if_name);
    g_hcdrop_inst->p2p_started = 1;
    pthread_mutex_unlock(&g_hcdrop_inst->srv_mutex);

    return 0;
}

int hccast_hcdrop_p2p_stop(void)
{
    if (!g_hcdrop_inst)
    {
        return 0;
    }

    pthread_mutex_lock(&g_hcdrop_inst->srv_mutex);
    if (!g_hcdrop_inst->p2p_started)
    {
        hccast_log(LL_WARNING, "[%s]: hcdrop p2p has been stop\n", __func__);
        pthread_mutex_unlock(&g_hcdrop_inst->srv_mutex);
        return 0;
    }

    airp2p_stop();
    if (hccast_wifi_mgr_get_wifi_model() == HCCAST_NET_WIFI_8800D && g_hcdrop_inst->p2p_ifname[0])
        hccast_net_mac_filter_cast_leave(g_hcdrop_inst->p2p_ifname);
    g_hcdrop_inst->p2p_started = 0;
    g_hcdrop_inst->p2p_ifname[0] = '\0';
    pthread_mutex_unlock(&g_hcdrop_inst->srv_mutex);

    return 0;
}

int hccast_hcdrop_p2p_channel_set(int channel)
{
    int ret = 0;

    ret = airp2p_channel_set(channel);
    return ret;
}

int hccast_hcdrop_p2p_country_code_get(char *ifname, char *code_str, int en_bc_req)
{
#ifdef HCRTOS
    return airp2p_country_code_get(ifname, code_str, en_bc_req);
#else
    return 0;
#endif
}

int hccast_hcdrop_sfaddr_set(unsigned int addr)
{
    hcdrop_sfaddr_set(addr);

    return 0;
}

int hccast_hcdrop_sftype_set(unsigned int type)
{
    hcdrop_sfnand_set(type);

    return 0;
}
