#include <pthread.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <unistd.h>

#ifdef __linux__
#include <sys/prctl.h>
#include <hccast/miracast_api.h>
#else
#include <miracast/miracast_api.h>
#endif

#include <hccast_dsc.h>

#include "hccast_mira_avplayer.h"
#include "hccast_mira.h"
#include <hccast_log.h>

#ifdef HC_RTOS
#include <linux/interrupt.h>
#endif

int hccast_mira_get_ipaddr(void);
static int hccast_mira_get_rtsp_port();
static int hccast_mira_wfd_event_cb(const wfd_status_t event, const void *data);

typedef struct
{
    // WFD IP and port
    uint32_t ip;
    uint16_t port;
    uint8_t  started;
    pthread_mutex_t mutex;
    // Callback function to get WFD IP and port
    wfd_manage_func_t wfd_func;
} hccast_mira_t;

static hccast_mira_t g_mira =
{
    .ip = 0,
    .port = 7236,
    .started = 0,
    .mutex = PTHREAD_MUTEX_INITIALIZER,

    .wfd_func._p2p_device_get_ip = hccast_mira_get_ipaddr,
    .wfd_func._p2p_device_get_rtsp_port = hccast_mira_get_rtsp_port,
    .wfd_func._p2p_device_event = hccast_mira_wfd_event_cb,
};

// Callback function to handle mira events provided by the application.
hccast_mira_event_callback mira_callback = NULL;

int hccast_mira_service_is_started(void)
{
    int state;

    pthread_mutex_lock(&g_mira.mutex);
    state = g_mira.started;
    pthread_mutex_unlock(&g_mira.mutex);

    return state;
}

static int hccast_mira_wfd_event_cb(const wfd_status_t event, const void *data)
{
    (void)data;

    hccast_log(LL_INFO, "%s: wfd event: %d\n", __FUNCTION__, event);

    switch (event)
    {
        case WFD_SET_SSID_DONE:
            if (mira_callback)
            {
                mira_callback(HCCAST_MIRA_SSID_DONE, NULL, NULL);
            }
            break;

        case WFD_CONNECTED:
            if (mira_callback)
            {
                mira_callback(HCCAST_MIRA_CONNECTED, NULL, NULL);
            }
            break;

        case WFD_DISCONNECTED:
        {
            if (mira_callback)
            {
                mira_callback(HCCAST_MIRA_DISCONNECT, NULL, NULL);
            }
            break;
        }

        case WFD_START_PLAYER:
        {
            if (mira_callback)
            {
                mira_callback(HCCAST_MIRA_START_DISP, NULL, NULL);
            }
            break;
        }

        case WFD_STOP_PLAYER:
        {
            if (mira_callback)
            {
                mira_callback(HCCAST_MIRA_STOP_DISP, NULL, NULL);
            }
            break;
        }

        case WFD_EVENT_UIBC_ENABLE:
        {
            if (mira_callback)
            {
                mira_callback(HCCAST_MIRA_UIBC_ENABLE, NULL, NULL);
            }
            break;
        }

        case WFD_EVENT_UIBC_DISABLE:
        {
            if (mira_callback)
            {
                mira_callback(HCCAST_MIRA_UIBC_DISABLE, NULL, NULL);
            }
            break;
        }

        default:
            break;
    }

    return 0;
}

int  hccast_mira_player_init()
{
    return mira_av_player_init();
}

int hccast_mira_get_ipaddr(void)
{
    return g_mira.ip;
}

static int hccast_mira_get_rtsp_port()
{
    return g_mira.port;
}

int hccast_mira_set_ipaddr(uint32_t ip)
{
    g_mira.ip = ip;
    return 0;
}

int hccast_mira_set_rtsp_port(uint16_t port)
{
    g_mira.port = port;
    return 0;
}

static int hccast_mira_wfd_manage_init()
{
    miracast_ioctl(WFD_CMD_SET_MANAGE_FUNC, (unsigned long)&g_mira.wfd_func, (unsigned long)0);

    return 0;
}

int hccast_mira_service_disconnect()
{
    if (g_mira.started)
    {
        miracast_disconnect();
    }

    return 0;
}

int hccast_mira_service_stop()
{
    pthread_mutex_lock(&g_mira.mutex);
    if (g_mira.started == 0)
    {
        pthread_mutex_unlock(&g_mira.mutex);
        return 0;
    }

    hccast_log(LL_NOTICE, "%s mira stop begin.\n", __func__);
    miracast_stop();
    g_mira.started = 0;
    hccast_mira_video_reset();
    pthread_mutex_unlock(&g_mira.mutex);

    hccast_log(LL_NOTICE, "%s mira stop done.\n", __func__);
    return 0;
}

int hccast_mira_service_start()
{
    pthread_mutex_lock(&g_mira.mutex);
    if (g_mira.started)
    {
        pthread_mutex_unlock(&g_mira.mutex);
        return -1;
    }

    miracast_start();
    g_mira.started = 1;
    hccast_log(LL_NOTICE, "%s mira start done.\n", __func__);

EXIT:
    pthread_mutex_unlock(&g_mira.mutex);

    return 0;
}

int hccast_mira_service_init(hccast_mira_event_callback func)
{
    hccast_log(LL_NOTICE, "%s\n", miracast_get_version());

    hccast_mira_wfd_manage_init();
    hccast_mira_player_init();

    mira_callback = func;
    return 0;
}

int hccast_mira_service_set_log_level(int level)
{
    return miracast_set_log_level(level);
}

int hccast_mira_service_uninit()
{
    mira_callback = NULL;
    return 0;
}

int hccast_mira_update_p2p_state(hccast_mira_p2p_state_e state)
{
    if (HCCAST_MIRA_STATE_LISTEN == state)
    {
        miracast_update_p2p_status(P2P_STATE_LISTEN);
    }
    else if (HCCAST_MIRA_STATE_CONNECTING == state)
    {
        miracast_update_p2p_status(P2P_STATE_GONEGO_OK);
    }
    else if (HCCAST_MIRA_STATE_CONNECT_SUCCESS == state)
    {
        miracast_update_p2p_status(P2P_STATE_PROVISIONING_DONE);
    }
    else if (HCCAST_MIRA_STATE_DISCONNECT == state \
             || HCCAST_MIRA_STATE_CONNECT_FAILED == state)
    {
        miracast_update_p2p_status(P2P_STATE_IDLE);
    }

    return 0;
}

int hccast_mira_service_set_resolution(hccast_mira_res_e res)
{
    if (HCCAST_MIRA_RES_1080P30 == res)
    {
        hccast_mira_set_default_resolution(WFD_1080P30);
    }
    else if (HCCAST_MIRA_RES_720P30 == res)
    {
        hccast_mira_set_default_resolution(WFD_720P30);
    }
    else if (HCCAST_MIRA_RES_480P60 == res)
    {
        hccast_mira_set_default_resolution(WFD_480P60);
    }
    else if (HCCAST_MIRA_RES_VESA1400 == res)
    {
        hccast_mira_set_default_resolution(WFD_VESA_1400);
    }
    else if (HCCAST_MIRA_RES_1080P60 == res)
    {
        hccast_mira_set_default_resolution(WFD_1080P60);
    }
    else if (HCCAST_MIRA_RES_1080F30 == res)
    {
        hccast_mira_set_default_resolution(WFD_1080F30);
    }
    else if (HCCAST_MIRA_RES_2160P30 == res)
    {
        hccast_mira_set_default_resolution(WFD_2160P30);
    }

    return 0;
}

int hccast_mira_service_set_resolution_bitmap(hccast_mira_res_t *res)
{
    wfd_video_resolution_t resolution = {0};
    if (res)
    {
        resolution.native                  = res->native;
        resolution.cea_resolution          = res->cea_resolution;
        resolution.vesa_resolution         = res->vesa_resolution;
        resolution.hh_resolution           = res->hh_resolution;
        resolution.s3d_resolution          = res->s3d_resolution;
        miracast_ioctl(WFD_CMD_SET_RESOLUTION, (unsigned long)&resolution, (unsigned long)0);
    }

    return -1;
}

int hccast_mira_service_get_resolution_bitmap(hccast_mira_res_t *res)
{
    wfd_video_resolution_t resolution = {0};
    miracast_ioctl(WFD_CMD_GET_RESOLUTION, (unsigned long)0, (unsigned long)&resolution);
    if (res)
    {
        res->native                        = resolution.native;
        res->cea_resolution                = resolution.cea_resolution;
        res->vesa_resolution               = resolution.vesa_resolution;
        res->hh_resolution                 = resolution.hh_resolution;
        res->s3d_resolution                = resolution.s3d_resolution;
        return 0;
    }

    return -1;
}

int hccast_mira_uibc_get_port()
{
    return miracast_uibc_get_port();
}

int hccast_mira_uibc_get_supported(hccast_mira_cat_t *cat)
{
    int ret = miracast_uibc_get_supported();
    if (cat)
    {
        *cat = ret;
    }

    return ret;
}

int hccast_mira_uibc_add_device(hccast_mira_dev_t *dev)
{
    if (!dev)
        return -1;

    uibc_device_t uibc_device;

    uibc_device.cat = dev->cat;
    uibc_device.path = dev->path;
    uibc_device.type = dev->type;
    uibc_device.valid = dev->valid;

    return miracast_uibc_add_device(&uibc_device);
}

int hccast_mira_uibc_get_device(hccast_mira_dev_t *dev, int id)
{
    if (!dev || (id > UIBC_DEVICE_NUM_MAX && id < 0))
        return -1;

    uibc_capability_t caps;
    int ret = miracast_uibc_get_device(&caps);
    if (ret)
    {
        return -1;
    }

    dev->cat  = caps.uibc_devices[id].cat;
    dev->path = caps.uibc_devices[id].path;
    dev->type = caps.uibc_devices[id].type;
    dev->valid = caps.uibc_devices[id].valid;

    return 0;
}

int hccast_mira_uibc_get_device_cat(int dev)
{
    uibc_capability_t caps;
    int ret = miracast_uibc_get_device(&caps);
    if (ret)
    {
        return 0;
    }

    for (int i = 0; i < UIBC_DEVICE_NUM_MAX; i++)
    {
        uibc_device_t  *devs = &caps.uibc_devices[i];
        if (devs->valid && devs->type == dev)
        {
            return devs->cat;
        }
    }

    return 0;
}

int hccast_mira_uibc_disable_set(int *en)
{
    miracast_ioctl(WFD_CMD_SET_DISABLE_UIBC, (unsigned long)en, NULL);
    return 0;
}

int hccast_mira_uibc_disable_get(int *en)
{
    miracast_ioctl(WFD_CMD_GET_DISABLE_UIBC, NULL, (unsigned long)en);
    return 0;
}

int hccast_mira_uibc_is_supported_device(int cat, int dev)
{
    return miracast_uibc_is_supported_device(cat, dev);
}

int hccast_mira_get_useragent(char *buf, int len)
{
    return miracast_get_useragent(buf, len);
}