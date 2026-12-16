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

typedef struct
{
    unsigned char *data;
    unsigned int len;
    unsigned int type;
} event_bo_t;

static pthread_mutex_t g_cast_hid_mutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_t g_cast_hid_tp_deq_tid = 0;
static list_t *g_tp_feed_list = NULL;
static int g_cast_hid_stop = 0;
static int g_cast_hid_running = 0;
static cast_hid_event_feed g_cast_hid_feed_cb = NULL;

static int _cast_hid_event_feed(unsigned int type, char *data, unsigned int len)
{
    int ret = 0;

    pthread_mutex_lock(&g_cast_hid_mutex);
    if (g_cast_hid_feed_cb)
    {
        ret = g_cast_hid_feed_cb(type, data, len);
    }
    pthread_mutex_unlock(&g_cast_hid_mutex);
    
    return ret;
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

static void *_cast_hid_event_dequeue(void *arg)
{
    event_bo_t *bo = NULL;
    list_node_t *node = NULL;
    unsigned char *buf = NULL;
    unsigned char last_report[6] = {0};
    unsigned short x, y;
    int feed;
    int hid_evt_type = HCCAST_HID_EVT_TP_MOUSE;
    int currentPolicy;
    struct sched_param newPriority;

#ifdef __HCRTOS__
    pthread_getschedparam(pthread_self(), &currentPolicy, &newPriority);
    newPriority.sched_priority = 14;
    pthread_setschedparam(pthread_self(), currentPolicy, &newPriority);
#endif

    usleep(500*1000);

    while (!g_cast_hid_stop)
    {
        pthread_mutex_lock(&g_cast_hid_mutex);

        if (g_cast_hid_feed_cb && g_tp_feed_list)
        {
            if (g_tp_feed_list->len > 0)
            {
                node = list_lpop(g_tp_feed_list);
                if (node)
                {
                    bo = (event_bo_t *)node->val;
                    buf = bo->data;
                    hid_evt_type = bo->type;
                    g_cast_hid_feed_cb(bo->type, bo->data, bo->len);
                    memcpy(last_report, bo->data, 6);
#if 0
                    x = buf[3] << 8 | buf[2];
                    y = buf[5] << 8 | buf[4];
                    printf("%.2x %.2x (%dx%d)\n", buf[0], buf[1], x, y);
#endif
                    _cast_hid_event_bo_free(bo);
                    feed = 1;
                }
            }
            else
            {
                if (HCCAST_HID_EVT_TP_MOUSE == hid_evt_type || 
                    HCCAST_HID_EVT_BLE_TP_MOUSE == hid_evt_type) {
                    if (last_report[1])
                    {
                        g_cast_hid_feed_cb(hid_evt_type, last_report, 6);
                        feed = 1;
#if 0
                        x = last_report[3] << 8 | last_report[2];
                        y = last_report[5] << 8 | last_report[4];
                        printf("%.2x %.2x (%dx%d)\n", last_report[0], last_report[1], x, y);
#endif
                    }
                }
            }
        }

        pthread_mutex_unlock(&g_cast_hid_mutex);

        if (feed)
        {
            usleep(10 * 1000);
            feed = 0;
        }
        else
        {
            usleep(1000);
        }
    }

    return NULL;
}

static int _cast_hid_queue_event_feed(unsigned int type, char *data, unsigned int len)
{
    char *buf = NULL;
    event_bo_t *bo = NULL;
    list_node_t *node = NULL;

    pthread_mutex_lock(&g_cast_hid_mutex);

    if (HCCAST_HID_EVT_TP_MOUSE == type || HCCAST_HID_EVT_BLE_TP_MOUSE == type ||
        HCCAST_HID_EVT_BLE_TP_NORMAL == type)
    {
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
    }
    else
    {
        if (g_cast_hid_feed_cb)
        {
            g_cast_hid_feed_cb(type, data, len);
        }
    }

    pthread_mutex_unlock(&g_cast_hid_mutex);

    return 0;
}

static int _cast_hid_feed_tp(void* handle, struct input_event *evt, void *arg, void *user_data)
{
    hccast_hid_event_feed(evt);

    return 0;
}

int cast_hid_start(cast_hid_type_e hid_type, cast_hid_channel_e hid_channel, cast_hid_event_feed evt_feed_cb)
{
    int ret = 0;
    int np;
    unsigned int rotate = 0;
    hccast_hid_args_t args = {1280, 800, 0, 0, CAST_HID_TYPE_TP_NORMAL, 0, 0, 0};
    hccast_hid_event_cb hid_evt_cb = NULL;

    //pthread_mutex_lock(&g_cast_hid_mutex);

    if (CAST_HID_TYPE_TP_MOUSE == hid_type)
    {
        g_tp_feed_list = list_new();
        g_tp_feed_list->free = _cast_hid_event_bo_free;
        pthread_create(&g_cast_hid_tp_deq_tid, NULL, _cast_hid_event_dequeue, NULL);
    }

#ifdef __HCRTOS__
    np = fdt_node_probe_by_path("/hcrtos/tp-info");
    if (np >= 0)
    {
        fdt_get_property_u_32_index(np, "width", 0, &args.tp_width);
        fdt_get_property_u_32_index(np, "height", 0, &args.tp_height);
        fdt_get_property_u_32_index(np, "h-invert", 0, &args.tp_h_inv);
        fdt_get_property_u_32_index(np, "v-invert", 0, &args.tp_v_inv);
        printf("TP info (%dx%d) %d %d\n", args.tp_width, args.tp_height, args.tp_h_inv, args.tp_v_inv);
    }

    np = fdt_node_probe_by_path("/hcrtos/rotate");
    if (np >= 0)
    {
        fdt_get_property_u_32_index(np, "rotate", 0, &rotate);
        args.scr_rotate = rotate / 90;
    }
#endif

    g_cast_hid_feed_cb = evt_feed_cb;
    if (CAST_HID_TYPE_TP_MOUSE == hid_type)
    {
        if(hid_channel == CAST_HID_CHANNEL_USB)
        {
            args.dev_type = HCCAST_HID_TP_MOUSE;
            hid_evt_cb = _cast_hid_queue_event_feed;
        }
        else if(hid_channel == CAST_HID_CHANNEL_BT)
        {
            args.dev_type = HCCAST_HID_BLE_TP_MOUSE;
            hid_evt_cb = _cast_hid_queue_event_feed;
        }
    }
    else if (CAST_HID_TYPE_TP_GENERIC == hid_type)
    {
        args.dev_type = HCCAST_HID_TP_GENERIC;
        hid_evt_cb = g_cast_hid_feed_cb;

        args.no_convert = 1;
    }
    else if (CAST_HID_TYPE_TP_NORMAL == hid_type)
    {
        args.dev_type = HCCAST_HID_TP_NORMAL;
        hid_evt_cb = g_cast_hid_feed_cb;

        if (CAST_HID_CHANNEL_UIBC == hid_channel)
        {
            args.no_convert = 1;
        }
        else if(CAST_HID_CHANNEL_BT == hid_channel)
        {
            g_tp_feed_list = list_new();
            g_tp_feed_list->free = _cast_hid_event_bo_free;
            pthread_create(&g_cast_hid_tp_deq_tid, NULL, _cast_hid_event_dequeue, NULL);

            args.dev_type = HCCAST_HID_BLE_TP_NORMAL;
            args.no_convert = 1;
            hid_evt_cb = _cast_hid_queue_event_feed;
        }

    }
    else if (CAST_HID_TYPE_KBD_MOUSE == hid_type)
    {
        if(CAST_HID_CHANNEL_BT == hid_channel)
        {
            g_tp_feed_list = list_new();
            g_tp_feed_list->free = _cast_hid_event_bo_free;
            pthread_create(&g_cast_hid_tp_deq_tid, NULL, _cast_hid_event_dequeue, NULL);

            args.dev_type = HCCAST_HID_BLE_KBD_MOUSE;
            hid_evt_cb = _cast_hid_queue_event_feed;
        }
    }

    hccast_hid_start(&args, hid_evt_cb);

    hc_evdev_event_cb_register(api_touchpad_evdev_handle_get(), _cast_hid_feed_tp, NULL);

    printf("HID type: %d, channel: %d\n", hid_type, hid_channel);
    g_cast_hid_running = 1;

    //pthread_mutex_unlock(&g_cast_hid_mutex);

    return 0;
}

int cast_hid_stop(void)
{
    //pthread_mutex_lock(&g_cast_hid_mutex);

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

    hc_evdev_event_cb_unregister(api_touchpad_evdev_handle_get(), _cast_hid_feed_tp);

    hccast_hid_stop();

    g_cast_hid_running = 0;
    g_cast_hid_feed_cb = NULL;
    //pthread_mutex_unlock(&g_cast_hid_mutex);

    return 0;
}

int cast_hid_feed_tp(struct input_event *evt)
{
    hccast_hid_event_feed(evt);

    return 0;
}

int cast_hid_feed_key(void* handle, struct input_event *evt, void *arg, void *user_data)
{
    hccast_hid_key_feed(evt);

    return 0;
}

int cast_hid_feed_mouse(void* handle, struct input_event *evt, void *arg, void *user_data)
{
    hccast_hid_mouse_feed(evt);

    return 0;
}

int cast_hid_feed_funckey(void* handle, struct input_event *evt, void *arg, void *user_data)
{
    hccast_hid_funckey_feed(evt);
    return 0;
}

int cast_hid_running(void)
{
    return g_cast_hid_running;
}
#endif
