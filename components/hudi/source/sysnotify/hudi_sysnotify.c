	/**
 * @file
 * @brief                hudi sysnotify interface
 * @par Copyright(c):    Hichip Semiconductor (c) 2024
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <pthread.h>
#include <signal.h>
#include <time.h>
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include <fcntl.h>
#include <errno.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <sys/ioctl.h>

#include <hudi_com.h>
#include <hudi_log.h>
#include <hudi_list.h>
#include <hudi_sysnotify.h>
#include <hcuapi/sys-blocking-notify.h>
#ifdef __HCRTOS__
#include <nuttx/wqueue.h>
#include <kernel/notify.h>
#include <linux/notifier.h>
#else
#include <hcuapi/kumsgq.h>
#include <sys/epoll.h>
#include <mqueue.h>
#define MQ_QUEUE_NAME "/hotplug_mq"
#endif

#define hcontainer_of(ptr, type, member) ({                      \
        const typeof( ((type *)0)->member ) *__mptr = (ptr);    \
        (type *)( (char *)__mptr - offsetof(type,member) );})

typedef struct
{
    hudi_sysnotify_cb func;
    unsigned long event_type;
    void *user_data;
#ifdef __HCRTOS__
    int worker_key;
    struct notifier_block nb;
#else
    int fd;
    int fd_kumsg;
#endif
} hudi_sysnotify_t;

static pthread_mutex_t g_mutex = PTHREAD_MUTEX_INITIALIZER;
static hudi_list_t *g_list;

static int _hudi_result_get(char *str, const char *delim, char *key, char *val, int val_len)
{
    if (NULL == str || NULL == key || NULL == val)
    {
        hudi_log(HUDI_LL_ERROR, "param error!\n");
        return -1;
    }

    hudi_log(HUDI_LL_DEBUG, "query key = %s\n", key);
    char keys[64] = {0};
    char vals[256] = {0};
    char *token;
    char *saveptr;

    char *strs = strdup(str);
    token = strtok_r(strs, delim, &saveptr);

    while (token != NULL)
    {
        sscanf(token, "%[^=]=%[^\n]", keys, vals);

        if (!strcmp(key, keys))
        {
            hudi_log(HUDI_LL_DEBUG, "keys: %s, vals: %s.\n", keys, vals);
            strncpy(val, vals, val_len);
            break;
        }

        token = strtok_r(NULL, delim, &saveptr);
    }

    free(strs);

    return 0;
}

#ifdef __HCRTOS__
static int _hudi_storage_notification(struct notifier_block *self, unsigned long action, void *dev)
{
    if (!dev)
        return NOTIFY_OK;
    hudi_sysnotify_t *nt = hcontainer_of(self, hudi_sysnotify_t, nb);
    if (action != nt->event_type)
        return NOTIFY_OK;
    nt->func(action, dev, nt->user_data);
    return NOTIFY_OK;
}

static void _hudi_event_notifier(void *arg, unsigned long param)
{
    hudi_sysnotify_t *nt = (hudi_sysnotify_t *)arg;
    nt->func(nt->event_type, (void *)param, nt->user_data);
}

static int _hudi_sysnotify_register(hudi_sysnotify_t *nt)
{
    int type = _IOC_TYPE(nt->event_type);

    switch (type)
    {
    case USBDEVFS_IOCBASE: // fallthrough
    case SDMMC_IOCBASE:
        nt->nb.notifier_call = _hudi_storage_notification;
        sys_register_notify(&nt->nb);
        break;
    case HDMI_TX_IOCBASE:  // fallthrough
    case HDMI_RX_IOCBASE:  // fallthrough
    case VIDEO_IOCBASE:    // fallthrough
    case VINDVP_IOCBASE:   // fallthrough
    case TVDEC_IOCBASE:    // fallthrough
    case DIS_IOCBASE:
    {
        struct work_notifier_s notifier = {0};
    
        notifier.evtype = nt->event_type;
        notifier.qid = LPWORK;
        notifier.remote = 0;
        notifier.oneshot = 0;
        notifier.qualifier = NULL;
        notifier.arg = nt;
        notifier.worker2 = _hudi_event_notifier;
        nt->worker_key = work_notifier_setup(&notifier);
        if (nt->worker_key < 0)
            return -1;
        break;
    }
    default:
        break;
    }
    return -EOPNOTSUPP;
}

static int _hudi_sysnotify_unregister(hudi_sysnotify_t *nt)
{
    int type = _IOC_TYPE(nt->event_type);

    switch (type)
    {
    case USBDEVFS_IOCBASE: // fallthrough
    case SDMMC_IOCBASE:
        sys_unregister_notify(&nt->nb);
        return 0;
    case HDMI_TX_IOCBASE:  // fallthrough
    case HDMI_RX_IOCBASE:  // fallthrough
    case VIDEO_IOCBASE:    // fallthrough
    case VINDVP_IOCBASE:   // fallthrough
    case TVDEC_IOCBASE:    // fallthrough
    case DIS_IOCBASE:
        if (nt->worker_key > 0)
            work_notifier_teardown(nt->worker_key);
        return 0;
    default:
        break;
    }
    return -EOPNOTSUPP;
}
#else
static mqd_t g_mq = -1;
static pthread_t g_mq_tid;
static int g_epollfd = -1;
static pthread_t g_epoll_tid;
static mqd_t g_mqid;
static void *_hudi_epoll_thread(void *arg)
{
    struct epoll_event events[20];
    KuMsgDH *kumsg = NULL;
    unsigned char msg[MAX_KUMSG_SIZE] = {0};
    int len;

    while (1)
    {
        int n = epoll_wait(g_epollfd, events, 10, 0);
        if (n <= 0)
        {
            usleep(100 * 1000);
            continue;
        }

        for (int i = 0; i < n; i ++)
        {
            hudi_sysnotify_t *nt = (hudi_sysnotify_t *)events[i].data.ptr;
            if (read(nt->fd_kumsg, msg, sizeof(msg)) > 0)
            {
                kumsg = (KuMsgDH*)msg;
                nt = (hudi_sysnotify_t *)kumsg->user_args;
                nt->func(kumsg->type, (void *)&kumsg->params, nt->user_data);
            }
        }
    }

    return NULL;
}

static void *_hudi_mq_thread(void *arg)
{
    struct mq_attr attr;
    mq_getattr(g_mq, &attr);
    char *msg = malloc(attr.mq_msgsize);
    unsigned long event_type;
    const char *dev;
    char key[32] = {0};
    struct removable_notify_info info;

    while (1) {
        ssize_t bytes_read = mq_receive(g_mq, msg, attr.mq_msgsize, NULL);
        if (bytes_read < 0) {
            perror("mq_receive");
            break;
        }
        msg[bytes_read] = '\0';
        event_type = 0;
        memset(key, 0, sizeof(key));
        if (strstr(msg, "ACTION=wifi-add") && strstr(msg, "EXTRA=usb"))
        {
            _hudi_result_get(msg, " ", "INFO", key, sizeof(key));
            dev = key;
            event_type = USB_DEV_NOTIFY_CONNECT;
        }
        else if (strstr(msg, "ACTION=wifi-add") && strstr(msg, "EXTRA=sdio"))
        {
            _hudi_result_get(msg, " ", "INFO", key, sizeof(key));
            dev = key;
            event_type = SDIO_DEV_NOTIFY_CONNECT;
        }
        else if (strstr(msg, "ACTION=wifi-remove") && strstr(msg, "EXTRA=usb"))
        {
            _hudi_result_get(msg, " ", "INFO", key, sizeof(key));
            dev = key;
            event_type = USB_DEV_NOTIFY_DISCONNECT;
        }
        else if (strstr(msg, "ACTION=wifi-remove") && strstr(msg, "EXTRA=sdio"))
        {
            _hudi_result_get(msg, " ", "INFO", key, sizeof(key));
            dev = key;
            event_type = SDIO_DEV_NOTIFY_DISCONNECT;
        }
        else if (strstr(msg, "ACTION=mount"))
        {
            dev = strstr(msg, "INFO=/media/");
            dev += 12;
            event_type = USB_MSC_NOTIFY_MOUNT;
        }
        else if (strstr(msg, "ACTION=umount-success"))
        {
            dev = strstr(msg, "INFO=/media/");
            dev += 12;
            event_type = USB_MSC_NOTIFY_UMOUNT_SUCCESS;
        }
        else if (strstr(msg, "ACTION=umount"))
        {
            dev = strstr(msg, "INFO=/media/");
            dev += 12;
            event_type = USB_MSC_NOTIFY_UMOUNT;
        }

        if (!event_type)
            continue;
        for (int i = 0; i < g_list->len; i++)
        {
            hudi_list_node_t *node = hudi_list_at(g_list, i);
            hudi_sysnotify_t *nt = (hudi_sysnotify_t *)node->val;
            if (nt->event_type == event_type)
            {
                memset(info.devname, 0, sizeof(info.devname));
                strncpy(info.devname, dev, sizeof(info.devname));
                nt->func(event_type, (void *)&info, nt->user_data);
            }
        }
    }
}

static int _hudi_sysnotify_register(hudi_sysnotify_t *nt)
{
    int type = _IOC_TYPE(nt->event_type);

    if (type == USBDEVFS_IOCBASE || type == SDMMC_IOCBASE)
    {
        if (g_mq == (mqd_t)-1)
        {
            g_mq = mq_open(MQ_QUEUE_NAME, O_CREAT | O_RDONLY, 0644, NULL);
            if (g_mq == (mqd_t)-1) {
                perror("Failed to open message queue");
                return -1;
            }
            pthread_create(&g_mq_tid, NULL, _hudi_mq_thread, NULL);
        }
        return 0;
    }

    if (type == HDMI_TX_IOCBASE)
        nt->fd = open("/dev/hdmi", O_RDWR);
    else if (type == HDMI_RX_IOCBASE)
        nt->fd = open("/dev/hdmi_rx", O_RDWR);
    else if (type == VIDEO_IOCBASE)
        nt->fd = open("/dev/viddec", O_RDWR);
    else if (type == VINDVP_IOCBASE)
        nt->fd = open("/dev/vindvp", O_RDWR);
    else if (type == TVDEC_IOCBASE)
        nt->fd = open("/dev/tv_decoder", O_RDWR);
    else if (type == DIS_IOCBASE)
        nt->fd = open("/dev/dis", O_RDWR);
    else
        return -EFAULT;

    if (nt->fd < 0)
        return -EFAULT;
    nt->fd_kumsg = ioctl(nt->fd, KUMSGQ_FD_ACCESS, O_CLOEXEC);
    struct kumsg_event event = { 0 };
    event.evtype = nt->event_type;
    event.arg = (unsigned long)nt;
    ioctl(nt->fd, KUMSGQ_NOTIFIER_SETUP, &event);
    struct epoll_event ev;
    if (g_epollfd < 0) {
        g_epollfd = epoll_create1(0);
        pthread_create(&g_epoll_tid, NULL, _hudi_epoll_thread, NULL);
    }
    ev.events = EPOLLIN;
    ev.data.ptr = (void *)nt;
    epoll_ctl(g_epollfd, EPOLL_CTL_ADD, nt->fd_kumsg, &ev);
    return 0;
}

static int _hudi_sysnotify_unregister(hudi_sysnotify_t *nt)
{
    int type = _IOC_TYPE(nt->event_type);

    switch (type)
    {
    case USBDEVFS_IOCBASE: // fallthrough
    case SDMMC_IOCBASE:
        /* nothing todo, just remove from the g_list */
        return 0;
    case HDMI_TX_IOCBASE:  // fallthrough
    case HDMI_RX_IOCBASE:  // fallthrough
    case VIDEO_IOCBASE:    // fallthrough
    case VINDVP_IOCBASE:   // fallthrough
    case TVDEC_IOCBASE:    // fallthrough
    case DIS_IOCBASE:
        if (g_epollfd >= 0 && nt->fd_kumsg >= 0)
            epoll_ctl(g_epollfd, EPOLL_CTL_DEL, nt->fd_kumsg, NULL);
        if (nt->fd_kumsg >= 0)
            close(nt->fd_kumsg);
        if (nt->fd >= 0)
            close(nt->fd);
        return 0;
    default:
        break;
    }
    return -EOPNOTSUPP;
}
#endif

int hudi_sysnotify_event_register(unsigned long event_type, hudi_sysnotify_cb func, void *user_data)
{
    hudi_list_node_t *node = NULL;
    pthread_mutex_lock(&g_mutex);
    if (!g_list)
        g_list = hudi_list_new();
    for (int i = 0; i < g_list->len; i++)
    {
        node = hudi_list_at(g_list, i);
        hudi_sysnotify_t *nt = (hudi_sysnotify_t *)node->val;
        if (nt->event_type == event_type && nt->func == func && nt->user_data == user_data)
        {
            pthread_mutex_unlock(&g_mutex);
            return 0;
        }
    }

    hudi_sysnotify_t *newnt = calloc(1, sizeof(hudi_sysnotify_t));
    newnt->event_type = event_type;
    newnt->func = func;
    newnt->user_data = user_data;
#ifndef __HCRTOS__
    newnt->fd = -1;
    newnt->fd_kumsg = -1;
#endif
    node = hudi_list_node_new(newnt);
    hudi_list_rpush(g_list, node);
    int ret = _hudi_sysnotify_register(newnt);
    pthread_mutex_unlock(&g_mutex);

    return ret;
}

int hudi_sysnotify_event_unregister(unsigned long event_type, hudi_sysnotify_cb func, void *user_data)
{
    hudi_list_node_t *node = NULL;
    hudi_sysnotify_t *nt = NULL;
    int found = 0;

    pthread_mutex_lock(&g_mutex);

    for (int i = 0; i < g_list->len; i++)
    {
        node = hudi_list_at(g_list, i);
        nt = (hudi_sysnotify_t *)node->val;
        if (nt->event_type == event_type && nt->func == func && nt->user_data == user_data)
        {
            found = 1;
            break;
        }
    }

    if (!found)
    {
        pthread_mutex_unlock(&g_mutex);
        return -ENOENT;
    }

    _hudi_sysnotify_unregister(nt);

    hudi_list_remove(g_list, (hudi_list_node_t *)node);
    free(nt);

    pthread_mutex_unlock(&g_mutex);

    return 0;
}
