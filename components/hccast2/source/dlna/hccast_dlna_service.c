#include <stdio.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <string.h>
#include <stdlib.h>
#include <stdint.h>
#include <hccast_dlna.h>
#include <hccast_log.h>
#include <pthread.h>

#ifdef HC_RTOS
#include <dlna/dlna_api.h>
#else
#include <hccast/dlna_api.h>
#endif

#include <hccast_dlna.h>

static hccast_dlna_event_callback dlna_callback;
static pthread_mutex_t g_dlna_svc_mutex = PTHREAD_MUTEX_INITIALIZER;
static int g_dlna_started = 0;

static hccast_dlna_param_t g_dlna_params = {
    .output = {0},
    .output_qplay = {0},
    .ifname = DLNA_BIND_IFNAME,
    .svcname = "hccast_dlna",
    .svcport = DLNA_UPNP_PORT,
    .log_level = LL_NOTICE,
};

int hccast_dlna_service_is_started()
{
    return g_dlna_started;
}

int hccast_dlna_service_set_param(const hccast_dlna_param_t *param)
{
    if (!param)
        return -1;

    g_dlna_params.output = param->output;
    g_dlna_params.output_qplay = param->output_qplay;

    if (strlen(param->ifname))
    {
        strncpy(g_dlna_params.ifname, param->ifname, sizeof(g_dlna_params.ifname));
    }

    if (strlen(param->svcname))
    {
        strncpy(g_dlna_params.svcname, param->svcname, sizeof(g_dlna_params.svcname));
    }

    if (param->svcport > 0)
    {
        g_dlna_params.svcport = param->svcport;
    }

    return 0;
}

int hccast_dlna_service_start()
{
    pthread_mutex_lock(&g_dlna_svc_mutex);
    if (g_dlna_started)
    {
        hccast_log(LL_WARNING,"[%s]: dlna service has been start\n", __func__);
        pthread_mutex_unlock(&g_dlna_svc_mutex);
        return 0;
    }

    struct dlna_svr_param param = {
        .ifname = g_dlna_params.ifname,
        .svrname = g_dlna_params.svcname,
        .svrport = g_dlna_params.svcport,
        .output = (struct output_module *)&g_dlna_params.output,
        .output_qplay = (struct output_module_qplay *)&g_dlna_params.output_qplay,
    };
    dlna_service_start_ex(&param);
    g_dlna_started = 1;
    pthread_mutex_unlock(&g_dlna_svc_mutex);

    hccast_log(LL_NOTICE,"dlna service start\n");
    return 0;
}

int hccast_dlna_service_stop()
{
    pthread_mutex_lock(&g_dlna_svc_mutex);
    if (g_dlna_started == 0)
    {
        hccast_log(LL_WARNING,"[%s]: dlna service has been stop\n", __func__);
        pthread_mutex_unlock(&g_dlna_svc_mutex);
        return 0;
    }

    dlna_service_stop();
    g_dlna_started = 0;
    pthread_mutex_unlock(&g_dlna_svc_mutex);

    hccast_log(LL_NOTICE, "dlna service stop\n");
    return 0;
}

static void hccast_dlna_event_process(int event_type, void *param)
{
    switch (event_type)
    {
        case DLNA_EVENT_INVALID_CERT:
            dlna_callback(HCCAST_DLNA_INVALID_CERT, NULL, NULL);
            break;
        default:
            break;
    }
}

int hccast_dlna_service_init(hccast_dlna_event_callback func)
{
    hccast_log(LL_NOTICE, "%s\n", dlna_get_version());

    dlna_callback = func;

    dlna_service_init(hccast_dlna_event_process);

    return 0;
}

int hccast_dlna_mime_init(int minenum, const char list[][64])
{
    dlna_init_mime_list(minenum, (char (*)[64])list);
    return 0;
}

int hccast_dlna_service_uninit()
{
	dlna_callback = NULL;
	return 0;
}

int hccast_dlna_sfaddr_set(unsigned int addr)
{
    dlna_set_sfaddr(addr);
    return 0;
}

int hccast_dlna_sftype_set(unsigned int type)
{
    dlna_set_sftype(type);
    return 0;
}

int hccast_dlna_service_set_playback_medium(int medium)
{
    pthread_mutex_lock(&g_dlna_svc_mutex);
    if (g_dlna_started)
        dlna_service_set_playback_medium(medium);
    pthread_mutex_unlock(&g_dlna_svc_mutex);
    return 0;
}