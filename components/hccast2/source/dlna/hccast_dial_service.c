#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>
#include <fcntl.h>
#include <string.h>
#include <stdlib.h>
#include <stdint.h>
#include <unistd.h>
#include <string.h>
#include <pthread.h>

#include <hccast_iptv.h>
#include <hccast_dial.h>
#include <hccast_dlna.h>
#include <hccast_log.h>
#include <hccast_dial_api.h>
#include <hccast_dial.h>

hccast_dial_event_callback dial_callback = NULL;
static bool g_dial_started = false;
static int g_iptv_updated = false;
static void *g_yt_inst = NULL;
static pthread_mutex_t g_dial_svr_mutex = PTHREAD_MUTEX_INITIALIZER;

void hccast_iptv_yt_event_cb(hccast_iptv_evt_e evt, void *arg);

static hccast_dial_param_t g_dial_params =
{
    .svcname = "hccast_dial",
    .quality = HCCAST_IPTV_VIDEO_1080P,
    .log_level = LL_NOTICE,
    .output = {0},
};

static int dial_service_get_uri(hccast_iptv_info_req_st *info_req, hccast_iptv_links_st *links)
{
    (void)links;

    if (!info_req)
    {
        return -1;
    }

    for (int i = 0; i < 3; i++)
    {
        int yt_ret = hccast_iptv_link_fetch(g_yt_inst, info_req, NULL);

        if (!yt_ret && g_dial_started)
        {
            return 0;
        }
        else if (!g_dial_started)
        {
            return -1;
        }

        usleep(150 * 1000);
    }

    return 1;
}

int hccast_dial_ui_handle(dial_event_t *event, ...)
{
    if (!event)
    {
        return DIALR_PARAM_ERR;
    }

    switch (event->act)
    {
        case DIAL_EVENT_CONN_CONNECTING:
            hccast_log(LL_NOTICE, "dial has device connecting\n");

            if (dial_callback)
            {
                dial_callback(HCCAST_DIAL_CONN_CONNECTING, NULL, NULL);
            }

            break;

        case DIAL_EVENT_CONN_CONNECTED:
            if (event->out)
            {
                const dial_device_conn_st *pDev = (dial_device_conn_st *)event->out;

                hccast_dial_device_conn_st dev = {0};
                snprintf(dev.device_name, sizeof(dev.device_name), "%s", pDev->device_name);
                snprintf(dev.device_id, sizeof(dev.device_id), "%s", pDev->device_id);
                dev.userAvatarUri = pDev->userAvatarUri;
                dev.userName      = pDev->userName;

                hccast_log(LL_NOTICE, "device connected success!\n");
                hccast_log(LL_NOTICE, "device name  : %s\n", dev.device_name);
                hccast_log(LL_INFO,   "device id    : %s\n", dev.device_id);
                hccast_log(LL_NOTICE, "user name    : %s\n", dev.userName ? dev.userName : "NULL");
                hccast_log(LL_INFO,   "userAvatarUri: %s\n", dev.userAvatarUri ? dev.userAvatarUri : "NULL");

                if (dial_callback)
                {
                    dial_callback(HCCAST_DIAL_CONN_CONNECTED, NULL, (void *)&dev);
                }
            }

            break;

        case DIAL_EVENT_CONN_CONNECTED_FAILED:
            if (dial_callback)
            {
                dial_callback(HCCAST_DIAL_CONN_CONNECTED_FAILED, NULL, NULL);
            }

            break;

        case DIAL_EVENT_CONN_DISCONNECTING:
            break;

        case DIAL_EVENT_CONN_DISCONNECTED:
            if (event->out)
            {
                const dial_device_conn_st *pDev = (dial_device_conn_st *)event->out;

                hccast_dial_device_conn_st dev = {0};
                snprintf(dev.device_name, sizeof(dev.device_name), "%s", pDev->device_name);
                snprintf(dev.device_id, sizeof(dev.device_id), "%s", pDev->device_id);
                dev.userAvatarUri = pDev->userAvatarUri;
                dev.userName      = pDev->userName;

                hccast_log(LL_NOTICE, "device disconnected success!\n");
                hccast_log(LL_NOTICE, "device name  : %s\n", dev.device_name);
                hccast_log(LL_INFO,   "device id    : %s\n", dev.device_id);
                hccast_log(LL_NOTICE, "user name    : %s\n", dev.userName ? dev.userName : "NULL");
                hccast_log(LL_INFO,   "userAvatarUri: %s\n", dev.userAvatarUri ? dev.userAvatarUri : "NULL");

                if (dial_callback)
                {
                    dial_callback(HCCAST_DIAL_CONN_DISCONNECTED, NULL, (void *)&dev);
                }
            }

            break;

        case DIAL_EVENT_CONN_DISCONNECTED_FAILED:
            break;

        case DIAL_EVENT_CONN_DISCONNECTED_ALL:
        {
            if (dial_callback)
            {
                dial_callback(HCCAST_DIAL_CONN_DISCONNECTED_ALL, NULL, event->out);
            }

            break;
        }
        case DIAL_EVENT_CONN_UNSUPPORTED:
            hccast_log(LL_WARNING, "DIAL_EVENT_CONN_UNSUPPORTED!\n");
            break;

        case DIAL_EVENT_USER_ADD_VIDEO:
            if (event->out)
            {
                const dial_device_conn_st *pDev = (dial_device_conn_st *)event->out;
                hccast_dial_device_conn_st dev = {0};
                snprintf(dev.device_name, sizeof(dev.device_name), "%s", pDev->device_name);
                snprintf(dev.device_id, sizeof(dev.device_id), "%s", pDev->device_id);
                dev.userAvatarUri = pDev->userAvatarUri;
                dev.userName      = pDev->userName;

                hccast_log(LL_NOTICE, "User add video!\n");
                hccast_log(LL_NOTICE, "user name    : %s\n", dev.userName ? dev.userName : "NULL");
                hccast_log(LL_INFO,   "userAvatarUri: %s\n", dev.userAvatarUri ? dev.userAvatarUri : "NULL");

                if (dial_callback)
                {
                    dial_callback(HCCAST_DIAL_USER_ADD_VIDEO, NULL, (void *)&dev);
                }
            }

            break;

        case DIAL_EVENT_USER_DEL_VIDEO:
            if (event->out)
            {
                const dial_device_conn_st *pDev = (dial_device_conn_st *)event->out;
                hccast_dial_device_conn_st dev = {0};
                snprintf(dev.device_name, sizeof(dev.device_name), "%s", pDev->device_name);
                snprintf(dev.device_id, sizeof(dev.device_id), "%s", pDev->device_id);
                dev.userAvatarUri = pDev->userAvatarUri;
                dev.userName      = pDev->userName;

                hccast_log(LL_NOTICE, "User delete video!\n");
                hccast_log(LL_NOTICE, "user name    : %s\n", dev.userName ? dev.userName : "NULL");
                hccast_log(LL_INFO,   "userAvatarUri: %s\n", dev.userAvatarUri ? dev.userAvatarUri : "NULL");

                if (dial_callback)
                {
                    dial_callback(HCCAST_DIAL_USER_DEL_VIDEO, NULL, (void *)&dev);
                }
            }

            break;

        case DIAL_EVENT_USER_ADD_PLAYLIST:
            if (event->out)
            {
                const dial_device_conn_st *pDev = (dial_device_conn_st *)event->out;
                hccast_dial_device_conn_st dev = {0};
                snprintf(dev.device_name, sizeof(dev.device_name), "%s", pDev->device_name);
                snprintf(dev.device_id, sizeof(dev.device_id), "%s", pDev->device_id);
                dev.userAvatarUri = pDev->userAvatarUri;
                dev.userName      = pDev->userName;

                hccast_log(LL_NOTICE, "User add playlist!\n");
                hccast_log(LL_NOTICE, "user name    : %s\n", dev.userName ? dev.userName : "NULL");
                hccast_log(LL_INFO,   "userAvatarUri: %s\n", dev.userAvatarUri ? dev.userAvatarUri : "NULL");

                if (dial_callback)
                {
                    dial_callback(HCCAST_DIAL_USER_ADD_PLAYLIST, NULL, (void *)&dev);
                }
            }

            break;

        case DIAL_EVENT_USER_DEL_PLAYLIST:
            if (event->out)
            {
                const dial_device_conn_st *pDev = (dial_device_conn_st *)event->out;
                hccast_dial_device_conn_st dev = {0};
                snprintf(dev.device_name, sizeof(dev.device_name), "%s", pDev->device_name);
                snprintf(dev.device_id, sizeof(dev.device_id), "%s", pDev->device_id);
                dev.userAvatarUri = pDev->userAvatarUri;
                dev.userName      = pDev->userName;

                hccast_log(LL_NOTICE, "User delete playlist!\n");
                hccast_log(LL_NOTICE, "user name    : %s\n", dev.userName ? dev.userName : "NULL");
                hccast_log(LL_INFO,   "userAvatarUri: %s\n", dev.userAvatarUri ? dev.userAvatarUri : "NULL");

                if (dial_callback)
                {
                    dial_callback(HCCAST_DIAL_USER_DEL_PLAYLIST, NULL, (void *)&dev);
                }
            }

            break;

        default:
            break;
    }

    return 0;
}

int hccast_dial_ctrl_handle(dial_event_t *event, ...)
{
    dialr_code_e rc = DIALR_OK;

    if (!event)
    {
        return DIALR_PARAM_ERR;
    }

    switch (event->act)
    {
        case DIAL_EVENT_CTRL_SET_WATCH_ID:
        {
            if (!event->out)
            {
                hccast_log(LL_ERROR, "set watch id is null!\n");
                rc = DIALR_PARAM_ERR;
                goto EXIT;
            }

            if (g_iptv_updated <= 0)
            {
                hccast_log(LL_ERROR, "wait iptv update!\n");
                rc = DIALR_PARAM_ERR;
                goto EXIT;
            }

            hccast_iptv_info_req_st info_req = {0};
            snprintf(info_req.id, sizeof(info_req.id), "%s", (char *)event->out);

            if (!dial_service_get_uri(&info_req, NULL) && strlen(info_req.url))
            {
                hccast_log(LL_NOTICE, "parser url quality: (%d/%d)\n", info_req.cur_option, info_req.option);

                if (g_dial_params.output.set_uri)
                    g_dial_params.output.set_uri(info_req.url, NULL, NULL);
            }
            else
            {
                hccast_log(LL_ERROR, "parser watch url failed!\n");
                rc = DIALR_PARAM_ERR;
            }
        }
        break;

        case DIAL_EVENT_CTRL_SET_VOL:
        {
            int *vol = event->out;
            if (vol && g_dial_params.output.set_volume)
                g_dial_params.output.set_volume(*vol);
        }
        break;

        case DIAL_EVENT_CTRL_GET_VOL:
        {
            if (event->in && g_dial_params.output.get_volume)
                g_dial_params.output.get_volume(event->in);
        }
        break;

        case DIAL_EVENT_CTRL_GET_POS:
        {
            if (event->in && g_dial_params.output.get_volume)
                g_dial_params.output.get_position(NULL, event->in);
        }
        break;

        case DIAL_EVENT_CTRL_GET_DUR:
        {
            if (event->in && g_dial_params.output.get_position)
                g_dial_params.output.get_position(event->in, NULL);
        }
        break;

        case DIAL_EVENT_CTRL_GET_STAT:
        {
            if (event->in && g_dial_params.output.get_status)
                g_dial_params.output.get_status(event->in);
        }
        break;

        case DIAL_EVENT_CTRL_SEEK:
        {
            int64_t *seek_tm = event->out;

            if (seek_tm && g_dial_params.output.seek)
                g_dial_params.output.seek(*seek_tm);
        }
        break;

        case DIAL_EVENT_CTRL_STOP:
            if (g_dial_params.output.stop)
                g_dial_params.output.stop();
            break;

        case DIAL_EVENT_CTRL_PLAY:
            if (g_dial_params.output.play)
                g_dial_params.output.play(NULL);
            break;

        case DIAL_EVENT_CTRL_PAUSE:
            if (g_dial_params.output.pause)
                g_dial_params.output.pause();
            break;

        case DIAL_EVENT_CTRL_UNSUPPORTED:
            hccast_log(LL_WARNING, "DIAL_EVENT_CTRL_UNSUPPORTED!\n");
            break;

        case DIAL_EVENT_CTRL_INVALID_CERT:
            if (dial_callback)
            {
                dial_callback(HCCAST_DIAL_CTRL_INVALID_CERT, NULL, NULL);
            }
            break;
    }

EXIT:
    return rc;
}

int hccast_dial_event_cb(dial_event_t *event, ...)
{
    (void)event;
    dialr_code_e rc = DIALR_OK;

    if (!event)
    {
        hccast_log(LL_ERROR, "dial event param error!\n");
        return DIALR_PARAM_ERR;
    }

    hccast_log(LL_INFO, "hccast_dial_event_cb type: %d, act: %d.\n", event->type, event->act);

    switch (event->type)
    {
        case DIAL_EVENT_UI:
        {
            rc = hccast_dial_ui_handle(event);      // case DIAL EVENT UI
        }
        break;

        case DIAL_EVENT_CTRL:
        {
            rc = hccast_dial_ctrl_handle(event);    // case DIAL CTRL CALLBACK
        }

        case DIAL_EVENT_NOTIFY:
            break;

        default:
            break;
    }

    return rc;
}

static void *hccast_iptv_version_load_thread(void *arg)
{
    void *inst = hccast_iptv_app_open(HCCAST_IPTV_APP_YT);
    hccast_iptv_app_deinit(inst);
    hccast_iptv_service_app_deinit(HCCAST_IPTV_APP_YT);
    hccast_iptv_service_app_init(HCCAST_IPTV_APP_YT);

    hccast_iptv_app_config_st conf = {0};
    hccast_iptv_config_get(inst, &conf);
    conf.quality_option = g_dial_params.quality;
    conf.log_level = g_dial_params.log_level;
    hccast_iptv_app_init(inst, &conf, hccast_iptv_yt_event_cb);
    g_iptv_updated = true;
}

void hccast_iptv_yt_event_cb(hccast_iptv_evt_e evt, void *arg)
{
    (void)arg;

    switch (evt)
    {
        case HCCAST_IPTV_EVT_UPDATE_DOWNLOAD_SUCCESS:
        {
            hccast_iptv_version_update_set(HCCAST_IPTV_APP_YT, (hccast_iptv_update_st *)arg);
            printf("%s(), line:%d. HCCAST_IPTV_EVT_UPDATE_DOWNLOAD_SUCCESS\n", __func__, __LINE__);

            pthread_attr_t attr;
			pthread_t tid;
			pthread_attr_init(&attr);
			pthread_attr_setstacksize(&attr, 0x2000);
			pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
			pthread_create(&tid, &attr, hccast_iptv_version_load_thread, NULL);
			pthread_attr_destroy(&attr);
            break;
        }

        case HCCAST_IPTV_EVT_UPDATE_DOWNLOAD_FAILED:
        {
            g_iptv_updated = true;
            printf("%s(), line:%d. HCCAST_IPTV_EVT_UPDATE_DOWNLOAD_FAILED\n", __func__, __LINE__);
            break;
        }

        case HCCAST_IPTV_EVT_ALREADY_LATEST_VERSION:
        {
            hccast_iptv_version_update_set(HCCAST_IPTV_APP_YT, NULL);
            g_iptv_updated = true;
            printf("%s(), line:%d. HCCAST_IPTV_EVT_ALREADY_LATEST_VERSION\n", __func__, __LINE__);
            break;
        }

        default:
            break;
    }

    return;
}

int _hccast_dial_video_quality_transformation(unsigned char q)
{
    hccast_iptv_video_quality_e quality = HCCAST_IPTV_VIDEO_NONE;
    switch (q)
    {
        case HCCAST_DIAL_VIDEO_240P:
            quality = HCCAST_IPTV_VIDEO_240P;
            break;

        case HCCAST_DIAL_VIDEO_360P:
            quality = HCCAST_IPTV_VIDEO_360P;
            break;

        case HCCAST_DIAL_VIDEO_480P:
            quality = HCCAST_IPTV_VIDEO_480P;
            break;

        case HCCAST_DIAL_VIDEO_720P:
            quality = HCCAST_IPTV_VIDEO_720P;
            break;

        case HCCAST_DIAL_VIDEO_1080P:
            quality = HCCAST_IPTV_VIDEO_1080P;
            break;

        default:
            quality = HCCAST_IPTV_VIDEO_720P;
    }

    return quality;
}

int hccast_dial_service_set_param(const hccast_dial_param_t *param)
{
    if (!param)
        return -1;

    if (strlen(param->svcname))
    {
        strncpy(g_dial_params.svcname, param->svcname, DIAL_SERVICE_NAME_LEN);
    }
	else
	{
        strncpy(g_dial_params.svcname, "hccast_dial", DIAL_SERVICE_NAME_LEN);
	}

    memcpy(&g_dial_params.output, &param->output, sizeof(g_dial_params.output));

    if (param->quality)
    {
        g_dial_params.quality = _hccast_dial_video_quality_transformation(param->quality);
    }

    if (param->log_level)
    {
        g_dial_params.log_level = param->log_level;
    }

    return 0;
}

int hccast_dial_service_start()
{
    int ret = -1;

    pthread_mutex_lock(&g_dial_svr_mutex);

    if (g_dial_started)
    {
        hccast_log(LL_WARNING, "dial service has been started\n");
        goto EXIT;
    }

    if (g_yt_inst)
    {
        hccast_iptv_app_config_st conf = {0};
        hccast_iptv_config_get(g_yt_inst, &conf);
        conf.quality_option = g_dial_params.quality;
        conf.log_level = g_dial_params.log_level;
        hccast_iptv_app_init(g_yt_inst, &conf, hccast_iptv_yt_event_cb);
        g_iptv_updated = hccast_iptv_version_update(HCCAST_IPTV_APP_YT);
    }
    else
    {
        hccast_log(LL_ERROR, "hccast_iptv_app_open no open or open failed!");
        goto EXIT;
    }

    struct dial_svr_param param =
    {
        .svrname = g_dial_params.svcname,
        .event_cb = &hccast_dial_event_cb,
    };

    ret = hccast_dial_api_service_start(&param);

    if (!ret)
    {
        g_dial_started = true;
        hccast_log(LL_NOTICE, "dial service started\n");
    }
    else
    {
        hccast_log(LL_NOTICE, "dial service start failed\n");
    }

EXIT:
    pthread_mutex_unlock(&g_dial_svr_mutex);
    return ret;
}

int hccast_dial_set_video_quality(hccast_dial_video_quality_e quality)
{
    hccast_iptv_app_config_st conf = {0};
    hccast_iptv_config_get(g_yt_inst, &conf);

    conf.quality_option = _hccast_dial_video_quality_transformation(quality);

    return hccast_iptv_config_set(g_yt_inst, &conf);
}

int hccast_dial_set_log_level(unsigned char level)
{
    hccast_iptv_app_config_st conf = {0};
    hccast_iptv_config_get(g_yt_inst, &conf);

    conf.log_level = level;
    hccast_iptv_config_set(g_yt_inst, &conf);

    hccast_dial_api_service_set_log_level(level);

    return 0;
}

int hccast_dial_service_stop()
{
    pthread_mutex_lock(&g_dial_svr_mutex);

    if (g_dial_started)
    {
        g_dial_started = false;
        hccast_iptv_handle_abort(g_yt_inst);
        hccast_dial_api_service_stop();
        hccast_iptv_app_deinit(g_yt_inst);
    }

    pthread_mutex_unlock(&g_dial_svr_mutex);
    return 0;
}

int hccast_dial_service_is_started()
{
    return g_dial_started;
}

int hccast_dial_service_init(hccast_dial_event_callback func)
{
    dial_callback = func;
    hccast_iptv_service_init(); // init all iptv service.
    hccast_iptv_service_app_init(HCCAST_IPTV_APP_YT); // init yt iptv service.
    g_yt_inst = hccast_iptv_app_open(HCCAST_IPTV_APP_YT);

    hccast_dial_api_init();
    hccast_dial_api_service_init(hccast_dial_event_cb);
    return 0;
}

int hccast_dial_service_uninit(void)
{
    dial_callback = NULL;
    hccast_iptv_app_deinit(g_yt_inst);
    return 0;
}
