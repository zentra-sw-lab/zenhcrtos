#include <stdbool.h>
#include <stdio.h>

#include <hccast_iptv.h>
#include <hccast_log.h>
#include <string.h>

#ifdef HC_RTOS
#include <kernel/dlfcn.h>
#define IPTV_YT_LIBRARY   "/hcdemo_files/libiptv-yt.cmod"
#else
#include <dlfcn.h>
#define IPTV_YT_LIBRARY   "/usr/lib/libiptv-yt.so"
#define IPTV_YT_UPDATE_LIBRARY   "/tmp/libiptv-yt.so"
#endif

struct hccast_iptv_api_st
{
    bool initialized;
    char res[7];
    void *handle;
    int (*attach)(void *handle);
    int (*detach)(void);
};

struct hccast_iptv_load_st
{
    bool updated;
    hccast_iptv_update_st info;
};

static struct hccast_iptv_api_st g_iptv_api[HCCAST_IPTV_APP_MAX] = {0};
static struct hccast_iptv_load_st g_iptv_load[HCCAST_IPTV_APP_MAX] = {0};

#if defined(HC_RTOS) && !defined(IPTV_HMODULE)
/* weak functions for external sdk without specified library */
int __attribute__((weak)) hccast_iptv_attach_yt(void *handle)
{
    hccast_log(LL_NOTICE, "[YT] Weak\n");
    return -1;
}
#endif

int hccast_iptv_update_load_set(int app_id, hccast_iptv_update_st *st)
{
    if (app_id >= HCCAST_IPTV_APP_MAX)
    {
        return -1;
    }

    if (st)
    {
        memcpy(&g_iptv_load[app_id].info, st, sizeof(hccast_iptv_update_st));
    }
    g_iptv_load[app_id].updated = true;
    return 0;
}

int hccast_iptv_updated_flag_get(int app_id)
{
    if (app_id >= HCCAST_IPTV_APP_MAX)
    {
        return -1;
    }

    return g_iptv_load[app_id].updated;
}

int hccast_iptv_api_init(int app_id)
{
    int ret = 0;

    if (g_iptv_api[app_id].initialized)
    {
        ret = -1;
        goto EXIT;
    }

    memset(&g_iptv_api[app_id], 0, sizeof(g_iptv_api[app_id]));

    switch (app_id)
    {
        case HCCAST_IPTV_APP_YT:
        {
#if defined(IPTV_HMODULE) || defined(__linux__)
#ifdef IPTV_HMODULE
            if (g_iptv_load[app_id].updated && g_iptv_load[app_id].info.memory && g_iptv_load[app_id].info.size > 0)
            {
                g_iptv_api[app_id].handle = dlopen2(g_iptv_load[app_id].info.memory, g_iptv_load[app_id].info.size, RTLD_LAZY);
                free(g_iptv_load[app_id].info.memory);
            }
            else
#endif
#ifdef __linux__
            if (g_iptv_load[app_id].updated)
            {
                g_iptv_api[app_id].handle = dlopen(IPTV_YT_UPDATE_LIBRARY, RTLD_LAZY);
            }
            else
#endif
            {
                g_iptv_api[app_id].handle = dlopen(IPTV_YT_LIBRARY, RTLD_LAZY);
            }
            if (!g_iptv_api[app_id].handle)
            {
                hccast_log(LL_ERROR, "%s() %d:dlopen failed\n", __func__, __LINE__);
                g_iptv_load[app_id].updated = false;
                return -1;
            }

            g_iptv_api[app_id].attach = dlsym(g_iptv_api[app_id].handle, "hccast_iptv_attach_yt");
            if (!g_iptv_api[app_id].attach)
            {
                hccast_log(LL_ERROR, "dlsym hccast_iptv_attach_yt failed\n");
            }
#else
            g_iptv_api[app_id].attach = hccast_iptv_attach_yt;
#endif
            break;
        }

        case HCCAST_IPTV_APP_YP:
        case HCCAST_IPTV_APP_MAX:
        default:
            break;
    }

    g_iptv_api[app_id].initialized = true;

EXIT:

    return ret;
}

int hccast_iptv_api_deinit(int app_id)
{
    if (g_iptv_api[app_id].initialized)
    {
        switch (app_id)
        {
            case HCCAST_IPTV_APP_YT:
            {
#if defined(IPTV_HMODULE) || defined(__linux__)
                if (g_iptv_api[app_id].handle)
                {
                    dlclose(g_iptv_api[app_id].handle);
                }
#endif
                break;
            }

            case HCCAST_IPTV_APP_YP:
            case HCCAST_IPTV_APP_MAX:
            default:
                break;
        }

        memset(&g_iptv_api[app_id], 0, sizeof(g_iptv_api[app_id]));
    }

    return 0;
}

int hccast_iptv_api_attach(int app_id)
{
    int ret = -1;

    if (g_iptv_api[app_id].initialized && g_iptv_api[app_id].attach)
        ret = g_iptv_api[app_id].attach(g_iptv_api[app_id].handle);
    else
        hccast_log(LL_NOTICE, "api: iptv[%d] attach is null!\n", app_id);

    return ret;
}

int hccast_iptv_api_detach(int app_id)
{
    int ret = -1;

    if (g_iptv_api[app_id].initialized && g_iptv_api[app_id].detach)
        ret = g_iptv_api[app_id].detach();
    else
        hccast_log(LL_NOTICE, "api: iptv[%d] detach is null!\n", app_id);

    return ret;
}