#include "app_config.h"

#ifdef HID_SUPPORT
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <dirent.h>
#include <poll.h>
#include <pthread.h>
#include <sys/types.h>
#include <sys/ioctl.h>
#include <hcuapi/common.h>
#include <hcuapi/dis.h>

#ifdef __HCRTOS__
#include <kernel/lib/fdt_api.h>
#endif

#ifdef __HCRTOS__
#include <hcuapi/input.h>
#else
#include <linux/input.h>
#endif

#include <com_api.h>
#include <hc_evdev.h>
#include <key_event.h>

#include <hccast/hccast_list.h>
#include <hidalgo/hccast_hid.h>
#include "cast_hid.h"
#include "cast_api.h"

typedef struct
{
    unsigned char *data;
    unsigned int len;
    unsigned int type;
} event_bo_t;

static pthread_mutex_t g_cast_hid_mutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_t g_cast_hid_tp_deq_tid = 0;
static list_t *g_tp_feed_list = NULL;
static list_t *g_proc_feed_list = NULL;
static int g_cast_hid_stop = 0;
static int g_cast_hid_running = 0;
static int g_cast_dev_type = 0;
static int g_feed_interval = 10;  /* unit: ms*/
static cast_hid_svc_type_e g_cast_svc_type = 0;
static cast_hid_channel_e g_cast_ch_type = 0;
static cast_hid_event_feed g_cast_hid_feed_cb = NULL;

static int _map_funckey(int mode)
{
    const int funcKeyMap[] = {
        [CAST_HID_CONSUMER_EVT_QUIT] = HCCAST_HID_CONSUMER_EVT_QUIT,
        [CAST_HID_CONSUMER_EVT_HELP] = HCCAST_HID_CONSUMER_EVT_HELP,
        [CAST_HID_CONSUMER_EVT_VOL_DOWN] = HCCAST_HID_CONSUMER_EVT_VOLUME_DOWN,
        [CAST_HID_CONSUMER_EVT_VOL_UP] = HCCAST_HID_CONSUMER_EVT_VOLUME_UP,
        [CAST_HID_CONSUMER_EVT_TRACK_DEC] = HCCAST_HID_CONSUMER_EVT_TRACK_DEC,
        [CAST_HID_CONSUMER_EVT_TRACK_INC] = HCCAST_HID_CONSUMER_EVT_TRACK_INC,
        [CAST_HID_CONSUMER_EVT_SCAN_PREV] = HCCAST_HID_CONSUMER_EVT_SCAN_PREV,
        [CAST_HID_CONSUMER_EVT_SCAN_NEXT] = HCCAST_HID_CONSUMER_EVT_SCAN_NEXT,
        [CAST_HID_CONSUMER_EVT_PAUSE] = HCCAST_HID_CONSUMER_EVT_PAUSE,
        [CAST_HID_CONSUMER_EVT_PLAY] = HCCAST_HID_CONSUMER_EVT_PLAY,
        [CAST_HID_CONSUMER_EVT_ZOOM_IN] = HCCAST_HID_CONSUMER_EVT_ZOOM_IN,
        [CAST_HID_CONSUMER_EVT_ZOOM_OUT] = HCCAST_HID_CONSUMER_EVT_ZOOM_OUT,
        [CAST_HID_CONSUMER_EVT_VCR_PLUS] = HCCAST_HID_CONSUMER_EVT_VCR_PLUS,
        [CAST_HID_CONSUMER_EVT_MODE_STEP] = HCCAST_HID_CONSUMER_EVT_MODE_STEP,
        [CAST_HID_CONSUMER_EVT_HOME] = HCCAST_HID_CONSUMER_EVT_HOME,
        [CAST_HID_CONSUMER_EVT_MENU] = HCCAST_HID_CONSUMER_EVT_MENU,
        [CAST_HID_CONSUMER_EVT_ZOOM_IN2] = HCCAST_HID_CONSUMER_EVT_ZOOM_IN2,
        [CAST_HID_CONSUMER_EVT_ZOOM_OUT2] = HCCAST_HID_CONSUMER_EVT_ZOOM_OUT2,
    };
    return mode <= CAST_HID_CONSUMER_EVT_ZOOM_OUT2 ? funcKeyMap[mode] : HCCAST_HID_CONSUMER_EVT_QUIT;
}

static void _cast_hid_event_bo_free(void *val)
{
    event_bo_t *bo = (event_bo_t *)val;

    if (!val)
    {
        return ;
    }

    if (bo->data)
    {
        free(bo->data);
    }

    free(val);
}

/*  To TP_MULTI : 
 *  retain release hid report ,retain last(updte to data) pressed hid report
 *  and abandon older pressed hid report in this time 
 * */
static int _cast_hid_event_dequeue_preprocess(list_t **deq_list)
{
    int index = 0;
    int new_index = 0;
    list_node_t *node = NULL;
    event_bo_t *report = NULL;
    *deq_list = g_tp_feed_list;

    if (g_cast_dev_type != HCCAST_HID_TP_MULTI)
        return 0;

    if (g_cast_ch_type != CAST_HID_CHANNEL_BT)
        return 0;

    if (g_cast_svc_type == CAST_HID_SVC_TYPE_AIR ||
        g_cast_svc_type == CAST_HID_SVC_TYPE_MIRA ||
        g_cast_svc_type == CAST_HID_SVC_TYPE_MIRA2)
    {
        for (int i = 0; i < g_tp_feed_list->len; i++)
        {
            node = list_at(g_tp_feed_list, i);
            report = (event_bo_t *)node->val;
            if (report->type == HCCAST_HID_EVT_FUNCKEY)
                return 0;

            if (report->data[1] == 0x83 || report->data[6] == 0x87)
            {
                /* lastest pressed hid report node */
                new_index = i;
            }
        }

        while (g_tp_feed_list->len)
        {
            node = list_lpop(g_tp_feed_list);
            report = (event_bo_t *)node->val;
            if (report->data[1] == 0x83 || report->data[6] == 0x87)
            {
                if (index == new_index)
                {
                    list_rpush(g_proc_feed_list, node);
                }
                else
                {
                    _cast_hid_event_bo_free(report);
                    free(node);
                }
            }
            else
            {
                list_rpush(g_proc_feed_list, node);
            }

            index++;
        }
        *deq_list = g_proc_feed_list;

    }

    return 0;
}

static void *_cast_hid_event_dequeue(void *arg)
{
    event_bo_t *bo = NULL;
    list_node_t *node = NULL;
    list_t *deq_list = NULL;
    unsigned char *buf = NULL;
    unsigned char last_report[6] = {0};
    unsigned short x, y;
    int feed;

    usleep(500*1000);

    while (!g_cast_hid_stop)
    {
        pthread_mutex_lock(&g_cast_hid_mutex);
        _cast_hid_event_dequeue_preprocess(&deq_list);

        if (g_cast_hid_feed_cb && deq_list)
        {
            if (deq_list->len > 0)
            {
                node = list_lpop(deq_list);
                if (node)
                {
                    bo = (event_bo_t *)node->val;
                    buf = bo->data;
                    g_cast_hid_feed_cb(bo->type, bo->data, bo->len);
                    memcpy(last_report, bo->data, 6);
                    _cast_hid_event_bo_free(bo);
                    free(node);
                    feed = 1;
                }
            }
        }

        pthread_mutex_unlock(&g_cast_hid_mutex);

        if (feed)
        {
            usleep(g_feed_interval * 1000);
            feed = 0;
        }
        else
        {
            usleep(1000);
        }
    }

    return NULL;
}

int cast_hid_queue_event_feed(unsigned int type, char *data, unsigned int len)
{
    char *buf = NULL;
    event_bo_t *bo = NULL;
    list_node_t *node = NULL;

    pthread_mutex_lock(&g_cast_hid_mutex);

    if (g_tp_feed_list)
    {
        buf = (unsigned char *)malloc(len);
        memcpy(buf, data, len);
        bo = malloc(sizeof(event_bo_t));
        bo->type = type;
        bo->data = buf;
        bo->len = len;
        node = list_node_new(bo);
        list_rpush(g_tp_feed_list, node);
    }

    pthread_mutex_unlock(&g_cast_hid_mutex);

    return 0;
}

static int _cast_hid_feed_tp(void* handle, struct input_event *evt, void *arg, void *user_data)
{
    hccast_hid_tp_feed(evt);

    return 0;
}

int cast_hid_start(cast_hid_svc_type_e svc_type, cast_hid_type_e hid_type, cast_hid_channel_e hid_channel, cast_hid_event_feed evt_feed_cb)
{
    int ret = 0;
    int np;
    unsigned int rotate = 0;
    hccast_hid_tp_info_t arg = {0};
    hccast_hid_serv_type_e serv_type = 0;
    hccast_hid_event_cb hid_evt_cb = evt_feed_cb;
    g_cast_hid_feed_cb = evt_feed_cb;
    g_cast_svc_type = svc_type;
    g_cast_ch_type = hid_channel;
    g_feed_interval = 10;

    if (svc_type == CAST_HID_SVC_TYPE_AIR || hid_channel == CAST_HID_CHANNEL_BT ||
        hid_channel == CAST_HID_CHANNEL_UIBC)
    {
        g_tp_feed_list = list_new();
        g_tp_feed_list->free = _cast_hid_event_bo_free;
        g_proc_feed_list = list_new();
        g_proc_feed_list->free = _cast_hid_event_bo_free;
        pthread_attr_t attr;
        pthread_attr_init(&attr);
#ifdef __HCRTOS__
        struct sched_param params = {.sched_priority = 16};
        pthread_attr_setschedparam(&attr, &params);
#endif
        pthread_create(&g_cast_hid_tp_deq_tid, &attr, _cast_hid_event_dequeue, NULL);
        pthread_attr_destroy(&attr);
        if (svc_type == CAST_HID_SVC_TYPE_AIR || hid_channel == CAST_HID_CHANNEL_BT)
        {
            hid_evt_cb = cast_hid_queue_event_feed;
        }
        else if (hid_channel == CAST_HID_CHANNEL_UIBC)
        {
#ifdef BLUETOOTH_HID_SUPPORT
            g_cast_hid_feed_cb = cast_ble_hid_event_feed;
#endif
        }
    }

#ifdef __HCRTOS__
    np = fdt_node_probe_by_path("/hcrtos/tp-info");
    if (np >= 0)
    {
        fdt_get_property_u_32_index(np, "width", 0, &arg.tp_width);
        fdt_get_property_u_32_index(np, "height", 0, &arg.tp_height);
        fdt_get_property_u_32_index(np, "h-invert", 0, &arg.tp_h_inv);
        fdt_get_property_u_32_index(np, "v-invert", 0, &arg.tp_v_inv);
        printf("TP info (%dx%d) %d %d\n", arg.tp_width, arg.tp_height, arg.tp_h_inv, arg.tp_v_inv);
    }

    np = fdt_node_probe_by_path("/hcrtos/rotate");
    if (np >= 0)
    {
        fdt_get_property_u_32_index(np, "rotate", 0, &rotate);
        arg.scr_rotate = rotate / 90;
    }
#else
    arg.tp_width = api_dts_uint32_get("/proc/device-tree/tp-info/width");
    arg.tp_height = api_dts_uint32_get("/proc/device-tree/tp-info/height");
    arg.tp_h_inv = api_dts_uint32_get("/proc/device-tree/tp-info/h-invert");
    arg.tp_v_inv = api_dts_uint32_get("/proc/device-tree/tp-info/v-invert");
    arg.scr_rotate = api_dts_uint32_get("/proc/device-tree/hcrtos/rotate/rotate");
    arg.scr_rotate /= 90;
    printf("TP info (%dx%d) %d %d\n", arg.tp_width, arg.tp_height, arg.tp_h_inv, arg.tp_v_inv);
#endif

    if (svc_type == CAST_HID_SVC_TYPE_IUM)
    {
        serv_type = HCCAST_HID_SERV_IUM;
        arg.tp_type = HCCAST_HID_TP_MULTI;
    }
    else if (svc_type == CAST_HID_SVC_TYPE_AUM)
    {
        serv_type = HCCAST_HID_SERV_AUM;
        arg.tp_type = HCCAST_HID_TP_MULTI;
    }
    else if (svc_type == CAST_HID_SVC_TYPE_MIRA)
    {
        arg.no_convert = 1;
        serv_type = HCCAST_HID_SERV_MIRA;
        if (hid_channel == CAST_HID_CHANNEL_BT)
        {
            arg.tp_type = HCCAST_HID_TP_MULTI;
        }
        else if (hid_channel == CAST_HID_CHANNEL_UIBC)
        {
            if (hid_type == CAST_HID_TYPE_TP_GENERIC)
                arg.tp_type = HCCAST_HID_TP_GENERIC;
            else if (hid_type == CAST_HID_TYPE_TP_GENERIC2)
                arg.tp_type = HCCAST_HID_TP_GENERIC2;
            else
                arg.tp_type = HCCAST_HID_TP_UIBC;
        }
    }
    else if (svc_type == CAST_HID_SVC_TYPE_MIRA2)
    {
        serv_type = HCCAST_HID_SERV_MIRA2;
        arg.tp_type = HCCAST_HID_TP_MULTI;
    }
    else if (svc_type == CAST_HID_SVC_TYPE_AIR)
    {
        serv_type = HCCAST_HID_SERV_AIR;
        arg.tp_type = HCCAST_HID_TP_MULTI;
    }
    g_cast_dev_type = arg.tp_type;

    hccast_hid_start(serv_type, hid_evt_cb);
#if defined(HID_SINGLE_TOUCH_SUPPORT) || defined(HID_MULTI_TOUCH_SUPPORT)
    hccast_hid_tp_init(&arg);
#endif

    hc_evdev_event_cb_register(api_touchpad_evdev_handle_get(), _cast_hid_feed_tp, NULL);

    printf("HID type: %d, channel: %d\n", hid_type, hid_channel);
    g_cast_hid_running = 1;

    return 0;
}

int cast_hid_stop(void)
{
    if (g_cast_hid_tp_deq_tid)
    {
        g_cast_hid_stop = 1;
        pthread_join(g_cast_hid_tp_deq_tid, NULL);
        g_cast_hid_tp_deq_tid = 0;
        g_cast_hid_stop = 0;
    }
        
    if (g_tp_feed_list)
    {
        list_destroy(g_tp_feed_list);
        g_tp_feed_list = NULL;
    }

    if (g_proc_feed_list)
    {
        list_destroy(g_proc_feed_list);
        g_proc_feed_list = NULL;
    }

    hc_evdev_event_cb_unregister(api_touchpad_evdev_handle_get(), _cast_hid_feed_tp);

    hccast_hid_stop();

    g_cast_hid_running = 0;
    g_cast_hid_feed_cb = NULL;

    return 0;
}

int cast_hid_feed_tp(struct input_event *evt)
{
    hccast_hid_tp_feed(evt);

    return 0;
}

int cast_hid_feed_kdb(void* handle, struct input_event *evt, void *arg, void *user_data)
{
    hccast_hid_kbd_feed(evt);

    return 0;
}

int cast_hid_feed_mouse(void* handle, struct input_event *evt, void *arg, void *user_data)
{
    hccast_hid_mouse_feed(evt);

    return 0;
}

int cast_hid_feed_funckey(void* handle, cast_hid_funckey_evt_e evt, int status)
{
    int mapped_evt = _map_funckey(evt);
    return hccast_hid_funckey_feed(mapped_evt, status);
}

int cast_hid_running(void)
{
    return g_cast_hid_running;
}

#endif
