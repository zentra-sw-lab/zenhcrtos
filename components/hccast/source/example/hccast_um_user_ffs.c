#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <poll.h>
#include <pthread.h>
#include <endian.h>

#include <kernel/lib/console.h>

#if defined(USBMIRROR_SUPPORT) && defined(SUPPORT_UM_SLAVE)
#include <linux/usb/ch9.h>
#include <linux/usb/functionfs.h>
#include <linux/hid.h>
#include <hccast/hccast_um.h>

#ifndef EOPNOTSUPP
#define EOPNOTSUPP                  95
#endif

#define HID_SAMPLE_DEV_NAME        "mediahid"
#define HID_SAMPLE_INTERFACE       "User Media HID"
#define HID_SAMPLE_REPORT_ID       0x01
#define HID_SAMPLE_REPORT_LEN      3
#define HID_SAMPLE_KBD_REPORT_LEN  3
#define HID_SAMPLE_CC_REPORT_LEN   3
#define HID_SAMPLE_EP_MAX_PACKET   64
#define HID_SAMPLE_DESC_COUNT      3
#define HID_SAMPLE_CTRL_BUF_LEN    32
#define HID_SAMPLE_KEY_HOLD_MS     80

#ifndef HID_REQ_GET_REPORT
#define HID_REQ_GET_REPORT         0x01
#define HID_REQ_GET_IDLE           0x02
#define HID_REQ_GET_PROTOCOL       0x03
#define HID_REQ_SET_REPORT         0x09
#define HID_REQ_SET_IDLE           0x0A
#define HID_REQ_SET_PROTOCOL       0x0B
#endif

#ifndef HID_DT_HID
#define HID_DT_HID                 (USB_TYPE_CLASS | 0x01)
#define HID_DT_REPORT              (USB_TYPE_CLASS | 0x02)
#endif

#define HID_REPORT_TYPE_INPUT      1
#define HID_REPORT_TYPE_OUTPUT     2

struct hid_sample_ffs_interface
{
    struct usb_interface_descriptor intf;
    struct hid_descriptor hid;
    struct usb_endpoint_descriptor_no_audio in;
} __attribute__((packed));

struct hid_sample_ctx
{
    pthread_mutex_t lock;
    pthread_t thread;
    int thread_valid;
    volatile int stop;
    int usb_port;
    int ep0_fd;
    int ep1_fd;
    unsigned char idle_rate;
    unsigned char protocol;
    unsigned char report[HID_SAMPLE_REPORT_LEN];
    char dev_name[32];
    char ep0_path[64];
    char ep1_path[64];
};

typedef struct
{
    const char *name;
    unsigned int bit;
} hid_sample_key_map_t;

static struct hid_sample_ctx g_hid_sample =
{
    .lock = PTHREAD_MUTEX_INITIALIZER,
    .ep0_fd = -1,
    .ep1_fd = -1,
    .protocol = 1,
    .report = {HID_SAMPLE_REPORT_ID, 0, 0},
};

/* Based on usbmirror's built-in HID descriptor, without touch controls. */
static const unsigned char g_hid_sample_report_desc[] =
{
    0x05, 0x0C,
    0x09, 0x01,
    0xA1, 0x01,
    0x85, HID_SAMPLE_REPORT_ID,
    0x09, 0x94,
    0x09, 0x95,
    0x09, 0xEA,
    0x09, 0xE9,
    0x09, 0xCB,
    0x09, 0xCA,
    0x09, 0xB6,
    0x09, 0xB5,
    0x09, 0xB1,
    0x09, 0xB0,
    0x0A, 0x2D, 0x02,
    0x0A, 0x2E, 0x02,
    0x09, 0xA0,
    0x09, 0x82,
    0x0A, 0x23, 0x02,
    0x09, 0x40,
    0x15, 0x00,
    0x25, 0x01,
    0x75, 0x01,
    0x95, 0x10,
    0x81, 0x02,
    0xC0,

    0x05, 0x01,
    0x09, 0x06,
    0xA1, 0x01,
    0x85, 0x03,
    0x05, 0x04,
    0x19, 0xE0,
    0x29, 0xE7,
    0x15, 0x00,
    0x25, 0x01,
    0x75, 0x01,
    0x95, 0x08,
    0x81, 0x02,
    0x75, 0x08,
    0x95, 0x01,
    0x15, 0x00,
    0x25, 0xF4,
    0x05, 0x04,
    0x19, 0x00,
    0x29, 0xF4,
    0x81, 0x00,
    0xC0,

    0x05, 0x0C,
    0x09, 0x01,
    0xA1, 0x01,
    0x85, 0x04,
    0x75, 0x10,
    0x95, 0x01,
    0x15, 0x01,
    0x26, 0xFF, 0x03,
    0x19, 0x01,
    0x2A, 0xFF, 0x03,
    0x81, 0x60,
    0xC0,
};

static const struct hid_descriptor g_hid_sample_hid_desc =
{
    .bLength = sizeof(g_hid_sample_hid_desc),
    .bDescriptorType = HID_DT_HID,
    .bcdHID = htole16(0x0111),
    .bCountryCode = 0,
    .bNumDescriptors = 1,
    .desc = {
        {
            .bDescriptorType = HID_DT_REPORT,
            .wDescriptorLength = htole16(sizeof(g_hid_sample_report_desc)),
        },
    },
};

#define HID_SAMPLE_HID_DESC_INIT { \
    .bLength = sizeof(struct hid_descriptor), \
    .bDescriptorType = HID_DT_HID, \
    .bcdHID = htole16(0x0111), \
    .bCountryCode = 0, \
    .bNumDescriptors = 1, \
    .desc = { { \
        .bDescriptorType = HID_DT_REPORT, \
        .wDescriptorLength = htole16(sizeof(g_hid_sample_report_desc)), \
    } }, \
}

#define HID_SAMPLE_FFS_INTERFACE_INIT(_desc, _name, _interval) { \
    .intf = { \
        .bLength = sizeof(_desc._name.intf), \
        .bDescriptorType = USB_DT_INTERFACE, \
        .bInterfaceNumber = 0, \
        .bAlternateSetting = 0, \
        .bNumEndpoints = 1, \
        .bInterfaceClass = USB_CLASS_HID, \
        .bInterfaceSubClass = 0, \
        .bInterfaceProtocol = 0, \
        .iInterface = 1, \
    }, \
    .hid = HID_SAMPLE_HID_DESC_INIT, \
    .in = { \
        .bLength = sizeof(_desc._name.in), \
        .bDescriptorType = USB_DT_ENDPOINT, \
        .bEndpointAddress = 1 | USB_DIR_IN, \
        .bmAttributes = USB_ENDPOINT_XFER_INT, \
        .wMaxPacketSize = htole16(HID_SAMPLE_EP_MAX_PACKET), \
        .bInterval = (_interval), \
    }, \
}

static const struct
{
    struct usb_functionfs_descs_head_v2 header;
    __le32 fs_count;
    __le32 hs_count;
    struct hid_sample_ffs_interface fs;
    struct hid_sample_ffs_interface hs;
} __attribute__((packed)) g_hid_sample_desc =
{
    .header = {
        .magic = htole32(FUNCTIONFS_DESCRIPTORS_MAGIC_V2),
        .length = htole32(sizeof(g_hid_sample_desc)),
        .flags = htole32(FUNCTIONFS_HAS_FS_DESC |
                          FUNCTIONFS_HAS_HS_DESC),
    },
    .fs_count = htole32(HID_SAMPLE_DESC_COUNT),
    .fs = HID_SAMPLE_FFS_INTERFACE_INIT(g_hid_sample_desc, fs, 10),
    .hs_count = htole32(HID_SAMPLE_DESC_COUNT),
    .hs = HID_SAMPLE_FFS_INTERFACE_INIT(g_hid_sample_desc, hs, 4),
};

static const struct
{
    struct usb_functionfs_strings_head header;
    struct
    {
        __le16 code;
        const char str1[sizeof HID_SAMPLE_INTERFACE];
    } __attribute__((packed)) lang0;
} __attribute__((packed)) g_hid_sample_strings =
{
    .header = {
        .magic = htole32(FUNCTIONFS_STRINGS_MAGIC),
        .length = htole32(sizeof(g_hid_sample_strings)),
        .str_count = htole32(1),
        .lang_count = htole32(1),
    },
    .lang0 = {
        htole16(0x0409),
        HID_SAMPLE_INTERFACE,
    },
};

static const hid_sample_key_map_t g_hid_sample_keys[] =
{
    {"quit", 0},
    {"help", 1},
    {"voldown", 2},
    {"vol-", 2},
    {"volup", 3},
    {"vol+", 3},
    {"trackdec", 4},
    {"track-", 4},
    {"trackinc", 5},
    {"track+", 5},
    {"prev", 6},
    {"next", 7},
    {"pause", 8},
    {"play", 9},
    {"zoomin", 10},
    {"zoom+", 10},
    {"zoomout", 11},
    {"zoom-", 11},
    {"vcrplus", 12},
    {"mode", 13},
    {"home", 14},
    {"menu", 15},
};

static void hid_sample_close_fd(int *fd)
{
    if (*fd >= 0)
    {
        close(*fd);
        *fd = -1;
    }
}

static int hid_sample_write_all(int fd, const void *buf, size_t len)
{
    const unsigned char *p = (const unsigned char *)buf;
    size_t done = 0;

    while (done < len)
    {
        ssize_t n = write(fd, p + done, len - done);

        if (n < 0)
        {
            if (errno == EINTR)
            {
                continue;
            }
            if (errno == EAGAIN || errno == EWOULDBLOCK)
            {
                return -EAGAIN;
            }
            return -errno;
        }

        if (n == 0)
        {
            continue;
        }

        done += (size_t)n;
    }

    return 0;
}

static unsigned short hid_sample_le16(__le16 value)
{
    return (unsigned short)value;
}

static void hid_sample_format_paths(struct hid_sample_ctx *ctx,
                                    const char *dev_name)
{
    if (!strcmp(dev_name, "ffs"))
    {
        snprintf(ctx->ep0_path, sizeof(ctx->ep0_path), "/dev/ffs/ep0");
        snprintf(ctx->ep1_path, sizeof(ctx->ep1_path), "/dev/ffs/ep1");
    }
    else
    {
        snprintf(ctx->ep0_path, sizeof(ctx->ep0_path),
                 "/dev/ffs-%s/ep0", dev_name);
        snprintf(ctx->ep1_path, sizeof(ctx->ep1_path),
                 "/dev/ffs-%s/ep1", dev_name);
    }
}

static int hid_sample_open_wait(const char *path, int flags, int retry_ms)
{
    int fd;
    int retry = retry_ms / 20;

    if (retry <= 0)
    {
        retry = 1;
    }

    while (!g_hid_sample.stop && retry-- > 0)
    {
        fd = open(path, flags);
        if (fd >= 0)
        {
            return fd;
        }

        usleep(20 * 1000);
    }

    return -1;
}

static int hid_sample_ep0_write_data(int ep0, const void *buf,
                                     size_t len, unsigned short w_length)
{
    size_t n = len;

    if (n > w_length)
    {
        n = w_length;
    }

    if (write(ep0, buf, n) < 0)
    {
        return -errno;
    }

    return 0;
}

static int hid_sample_ep0_ack_out(int ep0)
{
    if (read(ep0, NULL, 0) < 0)
    {
        return -errno;
    }

    return 0;
}

static int hid_sample_get_report(struct hid_sample_ctx *ctx, int ep0,
                                 unsigned char report_type,
                                 unsigned char report_id,
                                 unsigned short w_length)
{
    unsigned char buf[HID_SAMPLE_CTRL_BUF_LEN];
    size_t len = 0;

    memset(buf, 0, sizeof(buf));

    if (report_type != HID_REPORT_TYPE_INPUT)
    {
        return hid_sample_ep0_write_data(ep0, buf, len, w_length);
    }

    switch (report_id)
    {
    case 0:
    case HID_SAMPLE_REPORT_ID:
        pthread_mutex_lock(&ctx->lock);
        memcpy(buf, ctx->report, sizeof(ctx->report));
        pthread_mutex_unlock(&ctx->lock);
        len = HID_SAMPLE_REPORT_LEN;
        break;
    case 3:
        buf[0] = 3;
        len = HID_SAMPLE_KBD_REPORT_LEN;
        break;
    case 4:
        buf[0] = 4;
        len = HID_SAMPLE_CC_REPORT_LEN;
        break;
    default:
        break;
    }

    return hid_sample_ep0_write_data(ep0, buf, len, w_length);
}

static int hid_sample_set_report(struct hid_sample_ctx *ctx, int ep0,
                                 unsigned char report_type,
                                 unsigned short w_length)
{
    unsigned char buf[HID_SAMPLE_CTRL_BUF_LEN];
    size_t want = w_length;
    int ret;

    (void)ctx;

    if (want > sizeof(buf))
    {
        want = sizeof(buf);
    }

    ret = read(ep0, buf, want);
    if (ret < 0)
    {
        return -errno;
    }

    if (report_type == HID_REPORT_TYPE_OUTPUT)
    {
        printf("hid sample: SET_REPORT output len=%d\n", ret);
    }

    return 0;
}

static int hid_sample_handle_setup(struct hid_sample_ctx *ctx,
                                   const struct usb_ctrlrequest *ctrl)
{
    unsigned char req_type = ctrl->bRequestType;
    unsigned char req = ctrl->bRequest;
    unsigned short value = hid_sample_le16(ctrl->wValue);
    unsigned short length = hid_sample_le16(ctrl->wLength);
    unsigned char report_type = value >> 8;
    unsigned char report_id = value & 0xff;
    unsigned char one;

    printf("hid sample: SETUP type=0x%02x req=0x%02x value=0x%04x len=%u\n",
           req_type, req, value, length);

    if ((req_type & USB_TYPE_MASK) == USB_TYPE_STANDARD &&
        (req_type & USB_DIR_IN) && req == USB_REQ_GET_DESCRIPTOR)
    {
        switch (value >> 8)
        {
        case HID_DT_HID:
            return hid_sample_ep0_write_data(ctx->ep0_fd,
                                             &g_hid_sample_hid_desc,
                                             sizeof(g_hid_sample_hid_desc),
                                             length);
        case HID_DT_REPORT:
            return hid_sample_ep0_write_data(ctx->ep0_fd,
                                             g_hid_sample_report_desc,
                                             sizeof(g_hid_sample_report_desc),
                                             length);
        default:
            break;
        }
    }

    if ((req_type & USB_TYPE_MASK) == USB_TYPE_CLASS)
    {
        switch (req)
        {
        case HID_REQ_GET_REPORT:
            return hid_sample_get_report(ctx, ctx->ep0_fd, report_type,
                                         report_id, length);
        case HID_REQ_SET_REPORT:
            return hid_sample_set_report(ctx, ctx->ep0_fd, report_type,
                                         length);
        case HID_REQ_GET_IDLE:
            one = ctx->idle_rate;
            return hid_sample_ep0_write_data(ctx->ep0_fd, &one,
                                             sizeof(one), length);
        case HID_REQ_SET_IDLE:
            ctx->idle_rate = value >> 8;
            return hid_sample_ep0_ack_out(ctx->ep0_fd);
        case HID_REQ_GET_PROTOCOL:
            one = ctx->protocol;
            return hid_sample_ep0_write_data(ctx->ep0_fd, &one,
                                             sizeof(one), length);
        case HID_REQ_SET_PROTOCOL:
            ctx->protocol = value & 0xff;
            return hid_sample_ep0_ack_out(ctx->ep0_fd);
        default:
            break;
        }
    }

    if (req_type & USB_DIR_IN)
    {
        write(ctx->ep0_fd, NULL, 0);
    }
    else
    {
        read(ctx->ep0_fd, NULL, 0);
    }

    return -EOPNOTSUPP;
}

static const char *hid_sample_event_name(unsigned int type)
{
    static const char * const names[] =
    {
        "BIND",
        "UNBIND",
        "ENABLE",
        "DISABLE",
        "SETUP",
        "SUSPEND",
        "RESUME",
    };

    if (type < sizeof(names) / sizeof(names[0]))
    {
        return names[type];
    }

    return "UNKNOWN";
}

static void hid_sample_open_ep1(struct hid_sample_ctx *ctx)
{
    int fd;

    pthread_mutex_lock(&ctx->lock);
    if (ctx->ep1_fd >= 0)
    {
        pthread_mutex_unlock(&ctx->lock);
        return;
    }
    pthread_mutex_unlock(&ctx->lock);

    fd = hid_sample_open_wait(ctx->ep1_path, O_RDWR | O_NONBLOCK, 2000);
    if (fd < 0)
    {
        printf("hid sample: open %s failed\n", ctx->ep1_path);
        return;
    }

    pthread_mutex_lock(&ctx->lock);
    if (ctx->ep1_fd >= 0)
    {
        close(fd);
    }
    else
    {
        ctx->ep1_fd = fd;
        printf("hid sample: endpoint ready %s fd=%d\n",
               ctx->ep1_path, ctx->ep1_fd);
    }
    pthread_mutex_unlock(&ctx->lock);
}

static void *hid_sample_thread(void *arg)
{
    struct hid_sample_ctx *ctx = (struct hid_sample_ctx *)arg;
    struct pollfd pfd;

    ctx->ep0_fd = hid_sample_open_wait(ctx->ep0_path, O_RDWR, 5000);
    if (ctx->ep0_fd < 0)
    {
        printf("hid sample: open %s timeout\n", ctx->ep0_path);
        return NULL;
    }

    printf("hid sample: ep0 ready %s fd=%d\n", ctx->ep0_path, ctx->ep0_fd);

    if (hid_sample_write_all(ctx->ep0_fd, &g_hid_sample_desc,
                             sizeof(g_hid_sample_desc)) < 0 ||
        hid_sample_write_all(ctx->ep0_fd, &g_hid_sample_strings,
                             sizeof(g_hid_sample_strings)) < 0)
    {
        printf("hid sample: write descriptors failed\n");
        pthread_mutex_lock(&ctx->lock);
        hid_sample_close_fd(&ctx->ep0_fd);
        pthread_mutex_unlock(&ctx->lock);
        return NULL;
    }

    printf("hid sample: descriptors accepted desc=%u strings=%u\n",
           (unsigned int)sizeof(g_hid_sample_desc),
           (unsigned int)sizeof(g_hid_sample_strings));

    pfd.fd = ctx->ep0_fd;
    pfd.events = POLLIN;

    while (!ctx->stop)
    {
        struct usb_functionfs_event event;
        int ret = poll(&pfd, 1, 50);

        if (ret <= 0)
        {
            continue;
        }

        ret = read(ctx->ep0_fd, &event, sizeof(event));
        if (ret < (int)sizeof(event))
        {
            if (!ctx->stop)
            {
                printf("hid sample: ep0 event read failed ret=%d\n", ret);
            }
            break;
        }

        printf("hid sample: event %s\n", hid_sample_event_name(event.type));

        switch (event.type)
        {
        case FUNCTIONFS_SETUP:
            hid_sample_handle_setup(ctx, &event.u.setup);
            break;
        case FUNCTIONFS_ENABLE:
            hid_sample_open_ep1(ctx);
            break;
        case FUNCTIONFS_DISABLE:
            pthread_mutex_lock(&ctx->lock);
            hid_sample_close_fd(&ctx->ep1_fd);
            pthread_mutex_unlock(&ctx->lock);
            break;
        case FUNCTIONFS_UNBIND:
            ctx->stop = 1;
            break;
        default:
            break;
        }
    }

    pthread_mutex_lock(&ctx->lock);
    hid_sample_close_fd(&ctx->ep1_fd);
    hid_sample_close_fd(&ctx->ep0_fd);
    pthread_mutex_unlock(&ctx->lock);

    return NULL;
}

static int hid_sample_ffs_start(unsigned char usb_port, const char *dev_name,
                                void *priv)
{
    struct hid_sample_ctx *ctx = &g_hid_sample;
    pthread_attr_t attr;
    int ret;

    (void)priv;

    if (!dev_name)
    {
        return -EINVAL;
    }

    pthread_mutex_lock(&ctx->lock);
    if (ctx->thread_valid)
    {
        pthread_mutex_unlock(&ctx->lock);
        return 0;
    }

    ctx->usb_port = usb_port;
    ctx->stop = 0;
    ctx->idle_rate = 0;
    ctx->protocol = 1;
    ctx->report[0] = HID_SAMPLE_REPORT_ID;
    ctx->report[1] = 0;
    ctx->report[2] = 0;
    hid_sample_close_fd(&ctx->ep0_fd);
    hid_sample_close_fd(&ctx->ep1_fd);
    snprintf(ctx->dev_name, sizeof(ctx->dev_name), "%s", dev_name);
    hid_sample_format_paths(ctx, ctx->dev_name);
    ctx->thread_valid = 1;
    pthread_mutex_unlock(&ctx->lock);

    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, 0x4000);
    ret = pthread_create(&ctx->thread, &attr, hid_sample_thread, ctx);
    pthread_attr_destroy(&attr);
    if (ret)
    {
        pthread_mutex_lock(&ctx->lock);
        ctx->thread_valid = 0;
        ctx->thread = 0;
        pthread_mutex_unlock(&ctx->lock);
        return -ret;
    }

    printf("hid sample: start port=%u dev=%s ep0=%s ep1=%s\n",
           usb_port, ctx->dev_name, ctx->ep0_path, ctx->ep1_path);
    return 0;
}

static void hid_sample_stop_thread(struct hid_sample_ctx *ctx)
{
    pthread_t thread;
    int thread_valid;

    pthread_mutex_lock(&ctx->lock);
    ctx->stop = 1;
    thread = ctx->thread;
    thread_valid = ctx->thread_valid;
    hid_sample_close_fd(&ctx->ep0_fd);
    hid_sample_close_fd(&ctx->ep1_fd);
    pthread_mutex_unlock(&ctx->lock);

    if (thread_valid)
    {
        pthread_join(thread, NULL);
    }

    pthread_mutex_lock(&ctx->lock);
    ctx->thread_valid = 0;
    ctx->thread = 0;
    ctx->stop = 0;
    pthread_mutex_unlock(&ctx->lock);
}

static void hid_sample_ffs_stop(unsigned char usb_port, const char *dev_name,
                                void *priv)
{
    (void)usb_port;
    (void)dev_name;
    (void)priv;

    hid_sample_stop_thread(&g_hid_sample);
    printf("hid sample: ffs stopped\n");
}

int hid_sample_start(void)
{
    hccast_um_user_ffs_func_t func =
    {
        .dev_name = HID_SAMPLE_DEV_NAME,
        .start = hid_sample_ffs_start,
        .stop = hid_sample_ffs_stop,
        .priv = NULL,
    };
    int ret;

    /*
     * Register before hccast_ium_slave_start()/hccast_aum_slave_start().
     * usbmirror will call hid_sample_ffs_start() when it builds gadget.
     */
    ret = hccast_um_user_ffs_register(&func, 1);
    printf("hid sample: register %s ret=%d\n", HID_SAMPLE_DEV_NAME, ret);
    return ret;
}

int hid_sample_stop(void)
{
    int ret = hccast_um_user_ffs_unregister_all();

    if (ret == 0)
    {
        hid_sample_stop_thread(&g_hid_sample);
    }

    printf("hid sample: unregister ret=%d\n", ret);
    return ret;
}

int hid_sample_send_key(unsigned int bit)
{
    struct hid_sample_ctx *ctx = &g_hid_sample;
    unsigned char report[HID_SAMPLE_REPORT_LEN] = {HID_SAMPLE_REPORT_ID, 0, 0};
    int fd;
    int ret;

    if (bit >= 16)
    {
        return -EINVAL;
    }

    pthread_mutex_lock(&ctx->lock);
    fd = ctx->ep1_fd;
    if (fd < 0)
    {
        pthread_mutex_unlock(&ctx->lock);
        printf("hid sample: endpoint is not ready\n");
        return -ENODEV;
    }

    report[1] = (unsigned char)(1U << bit);
    report[2] = (unsigned char)((1U << bit) >> 8);
    memcpy(ctx->report, report, sizeof(ctx->report));
    ret = hid_sample_write_all(fd, report, sizeof(report));
    pthread_mutex_unlock(&ctx->lock);
    if (ret < 0)
    {
        return ret;
    }

    usleep(HID_SAMPLE_KEY_HOLD_MS * 1000);

    pthread_mutex_lock(&ctx->lock);
    fd = ctx->ep1_fd;
    if (fd < 0)
    {
        pthread_mutex_unlock(&ctx->lock);
        return -ENODEV;
    }

    report[1] = 0;
    report[2] = 0;
    memcpy(ctx->report, report, sizeof(ctx->report));
    ret = hid_sample_write_all(fd, report, sizeof(report));
    pthread_mutex_unlock(&ctx->lock);

    printf("hid sample: send key bit=%u ret=%d\n", bit, ret);
    return ret;
}

static int hid_sample_key_from_arg(const char *arg)
{
    char *end = NULL;
    long key;
    unsigned int i;

    if (!arg)
    {
        return -1;
    }

    for (i = 0; i < sizeof(g_hid_sample_keys) / sizeof(g_hid_sample_keys[0]); i++)
    {
        if (!strcmp(arg, g_hid_sample_keys[i].name))
        {
            return (int)g_hid_sample_keys[i].bit;
        }
    }

    key = strtol(arg, &end, 0);
    if (end && *end == '\0' && key >= 0 && key < 16)
    {
        return (int)key;
    }

    return -1;
}

static void hid_sample_print_keys(void)
{
    unsigned int i;

    printf("hid sample keys:");
    for (i = 0; i < sizeof(g_hid_sample_keys) / sizeof(g_hid_sample_keys[0]); i++)
    {
        printf(" %s", g_hid_sample_keys[i].name);
    }
    printf("\n");
}

#else

int hid_sample_start(void)
{
    printf("hid sample: unsupported, enable USBMIRROR_SUPPORT and SUPPORT_UM_SLAVE\n");
    return -1;
}

int hid_sample_stop(void)
{
    printf("hid sample: unsupported, enable USBMIRROR_SUPPORT and SUPPORT_UM_SLAVE\n");
    return -1;
}

int hid_sample_send_key(unsigned int bit)
{
    (void)bit;
    printf("hid sample: unsupported, enable USBMIRROR_SUPPORT and SUPPORT_UM_SLAVE\n");
    return -1;
}

static int hid_sample_key_from_arg(const char *arg)
{
    (void)arg;
    return -1;
}

static void hid_sample_print_keys(void)
{
}

#endif

static int hid_sample_start_cmd(int argc, char *argv[])
{
    (void)argc;
    (void)argv;
    return hid_sample_start();
}

static int hid_sample_stop_cmd(int argc, char *argv[])
{
    (void)argc;
    (void)argv;
    return hid_sample_stop();
}

static int hid_sample_key_cmd(int argc, char *argv[])
{
    int key;

    if (argc < 2)
    {
        printf("usage: hid_sample_key <name|0-15>\n");
        hid_sample_print_keys();
        return -1;
    }

    key = hid_sample_key_from_arg(argv[1]);
    if (key < 0)
    {
        printf("unknown key: %s\n", argv[1]);
        hid_sample_print_keys();
        return -1;
    }

    return hid_sample_send_key((unsigned int)key);
}

CONSOLE_CMD(hid_sample_start, NULL, hid_sample_start_cmd,
            CONSOLE_CMD_MODE_SELF,
            "register user FFS media HID before starting usbmirror slave")
CONSOLE_CMD(hid_sample_stop, NULL, hid_sample_stop_cmd,
            CONSOLE_CMD_MODE_SELF,
            "unregister user FFS media HID after usbmirror slave stops")
CONSOLE_CMD(hid_sample_key, NULL, hid_sample_key_cmd,
            CONSOLE_CMD_MODE_SELF,
            "send user FFS media HID key, such as vol+/vol-/next/prev/play")
