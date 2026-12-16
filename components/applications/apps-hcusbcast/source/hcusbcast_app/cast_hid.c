#ifdef SUPPORT_HID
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
#include <kernel/io.h>
#include <hcuapi/input.h>
#include <hcuapi/usbhid.h>
#include <hcuapi/common.h>
#include <hcuapi/dis.h>
#include <kernel/lib/fdt_api.h>

#include <hccast/hccast_list.h>
#include <hccast/hccast_um.h>
#include <hidalgo/hccast_hid.h>
#include "cast_hid.h"

typedef struct
{
    unsigned char *data;
    unsigned int len;
} event_bo_t;

static pthread_mutex_t g_cast_hid_mutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_t g_cast_hid_tid = 0;
static int g_cast_hid_input_fd = -1;
static int g_cast_hid_gadget_fd = -1;
static int g_cast_hid_src_type = 0;
static int g_cast_hid_dst_type = 0;
static int g_cast_hid_stop = 0;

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

static int _cast_hid_event_feed(unsigned int type, char *data, unsigned int len)
{
    char *buf = NULL;
    event_bo_t *bo = NULL;
    list_node_t *node = NULL;

    pthread_mutex_lock(&g_cast_hid_mutex);

    if (CAST_HID_CHANNEL_IUM == g_cast_hid_dst_type || CAST_HID_CHANNEL_AUMD == g_cast_hid_dst_type)
    {
        if (g_cast_hid_gadget_fd >= 0)
        {
            write(g_cast_hid_gadget_fd, data, len);
        }
    }
    else if (CAST_HID_CHANNEL_AUMH == g_cast_hid_dst_type)
    {
        if (HCCAST_HID_EVT_TP_MULTI == type || HCCAST_HID_EVT_FUNCKEY == type)
        {
            hccast_aum_hid_feed(HCCAST_UM_HID_TP, data, len);
        }
        else if (HCCAST_HID_EVT_KEYBOARD == type)
        {
            hccast_aum_hid_feed(HCCAST_UM_HID_KEYBOARD, data, len);
        }
        else if (HCCAST_HID_EVT_MOUSE == type)
        {
            hccast_aum_hid_feed(HCCAST_UM_HID_MOUSE, data, len);
        }
    }

    pthread_mutex_unlock(&g_cast_hid_mutex);

    return 0;
}

static void *_cast_hid_input_thread(void *arg)
{
    struct pollfd pfd = {0};
    struct input_event evt;
    int np;
    unsigned int rotate = 0;
    hccast_hid_tp_info_t args;
    hccast_hid_serv_type_e serv_type = 0;

    if (g_cast_hid_input_fd < 0)
    {
        return NULL;
    }

    memset(&args, 0, sizeof(args));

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

    args.tp_type = HCCAST_HID_TP_MULTI;
    if (CAST_HID_CHANNEL_IUM == g_cast_hid_dst_type)
    {
        serv_type = HCCAST_HID_SERV_IUM;
    }
    else
    {
        serv_type = HCCAST_HID_SERV_AUM;
    }

    hccast_hid_start(serv_type, _cast_hid_event_feed);
#if defined(SUPPORT_HID_SINGLE_TOUCH) || defined(SUPPORT_HID_MULTI_TOUCH)
    hccast_hid_tp_init(&args);
#endif

    pfd.fd = g_cast_hid_input_fd;
    pfd.events = POLLIN | POLLRDNORM;

    while (!g_cast_hid_stop)
    {
        if (poll(&pfd, 1, 10) <= 0)
        {
            usleep(5 * 1000);
            continue;
        }

        while (read(g_cast_hid_input_fd, &evt, sizeof(struct input_event)) == sizeof(struct input_event))
        {
#if 0
            printf("\t [type]%.4x [code]%.4x [value]%.8x\n", evt.type, evt.code, evt.value);
#endif
            hccast_hid_tp_feed(&evt);
        }
    }

    return NULL;
}

int cast_hid_probe(void)
{
    DIR *dir = NULL;
    struct dirent *dp = NULL;
    char path[512] = {0};
    char devname[128] = {0};
    int fd = -1;

    pthread_mutex_lock(&g_cast_hid_mutex);

    dir = opendir("/dev/input");
    if (!dir)
    {
        pthread_mutex_unlock(&g_cast_hid_mutex);
        return -1;
    }

    while ((dp = readdir(dir)) != NULL)
    {
        if (DT_DIR == dp->d_type)
        {
            continue;
        }

        memset(path, 0, 512);
        snprintf(path, 512, "/dev/input/%s", dp->d_name);
        fd = open(path, O_RDWR);
        if (fd < 0)
        {
            continue;
        }

        memset(devname, 0, 128);
        ioctl(fd, EVIOCGNAME(sizeof(devname)), devname);

        printf("HID dev (%s)\n", devname);
        if (strstr(devname, "tp"))
        {
            g_cast_hid_input_fd = fd;
            g_cast_hid_src_type = CAST_HID_TYPE_TOUCHPAD;
            g_cast_hid_stop = 0;
            break;
        }

        close(fd);
    }

    closedir(dir);

    pthread_mutex_unlock(&g_cast_hid_mutex);

    return g_cast_hid_src_type;
}

int cast_hid_release(void)
{
    pthread_mutex_lock(&g_cast_hid_mutex);

    if (g_cast_hid_input_fd >= 0)
    {
        close(g_cast_hid_input_fd);
        g_cast_hid_input_fd = -1;
    }

    g_cast_hid_src_type = 0;

    pthread_mutex_unlock(&g_cast_hid_mutex);

    return 0;
}

int cast_hid_start(unsigned int channel)
{
    int ret = 0;

    pthread_mutex_lock(&g_cast_hid_mutex);

    if (g_cast_hid_src_type <= 0)
    {
        pthread_mutex_unlock(&g_cast_hid_mutex);
        return 0;
    }

    if (CAST_HID_CHANNEL_IUM == channel || CAST_HID_CHANNEL_AUMD == channel)
    {
        g_cast_hid_gadget_fd = open("/dev/ffs-hid/ep1", O_RDWR);
        if (g_cast_hid_gadget_fd < 0)
        {
            printf("Open /dev/ffs-hid/ep1 fail\n");
            pthread_mutex_unlock(&g_cast_hid_mutex);
            return -1;
        }
    }

    g_cast_hid_dst_type = channel;

    printf("HID gadget type %d\n", g_cast_hid_dst_type);

    pthread_attr_t attr;
    pthread_attr_init(&attr);
#ifdef __HCRTOS__
    struct sched_param params = {.sched_priority = 16};
    pthread_attr_setschedparam(&attr, &params);
#endif
    pthread_create(&g_cast_hid_tid, &attr, _cast_hid_input_thread, NULL);
    pthread_attr_destroy(&attr);

    pthread_mutex_unlock(&g_cast_hid_mutex);

    return 0;
}

int cast_hid_stop(void)
{
    //pthread_mutex_lock(&g_cast_hid_mutex);

    if (g_cast_hid_tid)
    {
        g_cast_hid_stop = 1;
        pthread_join(g_cast_hid_tid, NULL);
        g_cast_hid_tid = 0;
        g_cast_hid_stop = 0;
    }

    if (g_cast_hid_gadget_fd > 0)
    {
        close(g_cast_hid_gadget_fd);
        g_cast_hid_gadget_fd = -1;
    }

    hccast_hid_stop();

    //pthread_mutex_unlock(&g_cast_hid_mutex);

    return 0;
}

int cast_hid_feed_funckey(void* handle, cast_hid_funckey_evt_e evt, int status)
{
    int mapped_evt = _map_funckey(evt);
    return hccast_hid_funckey_feed(mapped_evt, status);
}


#ifdef __HCRTOS__
#include <kernel/lib/console.h>

static const char ctrlcmd_help[] = "hid media ctrl function, such as : vol+/- ; next/prev track ... ... ";

static int cast_hid_funckey_cb(int argc, char *argv[])
{
    int opt;
    int ctrl_event = 0;
    while ((opt = getopt(argc, &argv[0], "t:")) != EOF)
    {
        switch (opt)
        {
            case 't' :
                ctrl_event = atoi(optarg);
                cast_hid_feed_funckey(NULL, ctrl_event, 1); /* function pressed */
                cast_hid_feed_funckey(NULL, ctrl_event, 0); /* function release */
                break;

            default :
                printf("usage: hid_consumer_sim -t 13 \n"
                       "-t, int, type,consumer ctrl event type\n");
                break;
        }
    }

    return 0;
}

CONSOLE_CMD(hid_consumer_ctrl, NULL, cast_hid_funckey_cb, CONSOLE_CMD_MODE_SELF, ctrlcmd_help)
#endif

#endif
