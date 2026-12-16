/*
 * demo6/speaker_with_hid_tp.c - Composite Manager demo:
 * UAC1 Speaker-only (WAV capture) + HID multi-touch panel.
 *
 * Command:
 *   g_cm_demo6 [-p <usb_port>] [-i </dev/input/eventN>] [-n <uac_name>] [-s] <output_wav_path>
 *
 * Examples:
 *   g_cm_demo6 -p 0 /media/sda1/out.wav
 *   g_cm_demo6 -p 0 -i /dev/input/event0 /media/sda1/out.wav
 *   g_cm_demo6 -p 0 -n "YiMaiKe USB Speaker" /media/sda1/out.wav
 *   g_cm_demo6 -s
 */

#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include <getopt.h>
#include <fcntl.h>
#include <unistd.h>
#include <errno.h>
#include <pthread.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <sys/time.h>

#include <hcuapi/input.h>

#include <kernel/lib/console.h>
#include <kernel/drivers/hcusb.h>
#include <kernel/drivers/hcusb_gadget_uac.h>
#include <kernel/drivers/hcusb_gadget_composite.h>

#define WAV_HEADER_SIZE 44
#define WAV_RIFF_MAGIC  0x46464952u /* "RIFF" */
#define WAV_WAVE_MAGIC  0x45564157u /* "WAVE" */
#define WAV_FMT_MAGIC   0x20746d66u /* "fmt " */
#define WAV_DATA_MAGIC  0x61746164u /* "data" */
#define WAV_PCM_FORMAT  1

#define demo6_HIDG_PATH       "/dev/hidg-other"
#define demo6_CONTACT_TOTAL   5
#define demo6_REPORT_ID       0x91
#define demo6_FEATURE_CONTACT_MAX_ID 0x08
#define demo6_FEATURE_CERT_ID        0x0b
#define demo6_REPORT_LEN      54
#define demo6_INPUT_EVENT_NUM 256

#define demo6_TP_WIDTH        1920
#define demo6_TP_HEIGHT       1200
#define demo6_UAC_DEFAULT_NAME "USB Audio Device"

#define demo6_HID_U16_LE(v) ((uint8_t)((v) & 0xff)), ((uint8_t)(((v) >> 8) & 0xff))
#define demo6_HID_FINGER_DESC \
    0x09, 0x22,                         /* Usage (Finger) */ \
    0xA1, 0x02,                         /* Collection (Logical) */ \
    0x09, 0x42,                         /* Usage (Tip Switch) */ \
    0x15, 0x00,                         /* Logical Minimum (0) */ \
    0x25, 0x01,                         /* Logical Maximum (1) */ \
    0x75, 0x01,                         /* Report Size (1) */ \
    0x95, 0x01,                         /* Report Count (1) */ \
    0x81, 0x02,                         /* Input (Data,Var,Abs) */ \
    0x09, 0x47,                         /* Usage (Touch Valid) */ \
    0x81, 0x02,                         /* Input (Data,Var,Abs) */ \
    0x95, 0x06,                         /* Report Count (6) */ \
    0x81, 0x03,                         /* Input (Const,Var,Abs) */ \
    0x75, 0x08,                         /* Report Size (8) */ \
    0x09, 0x51,                         /* Usage (Contact Identifier) */ \
    0x26, 0xff, 0x00,                   /* Logical Maximum (255) */ \
    0x95, 0x01,                         /* Report Count (1) */ \
    0x81, 0x02,                         /* Input (Data,Var,Abs) */ \
    0x05, 0x01,                         /* Usage Page (Generic Desktop) */ \
    0x75, 0x10,                         /* Report Size (16) */ \
    0x55, 0x0e,                         /* Unit Exponent (-2) */ \
    0x65, 0x11,                         /* Unit (SI Linear, cm) */ \
    0x09, 0x30,                         /* Usage (X) */ \
    0x26, demo6_HID_U16_LE(demo6_TP_WIDTH), \
    0x35, 0x00,                         /* Physical Minimum (0) */ \
    0x46, demo6_HID_U16_LE(demo6_TP_WIDTH), \
    0x81, 0x02,                         /* Input (Data,Var,Abs) */ \
    0x09, 0x31,                         /* Usage (Y) */ \
    0x26, demo6_HID_U16_LE(demo6_TP_HEIGHT), \
    0x46, demo6_HID_U16_LE(demo6_TP_HEIGHT), \
    0x81, 0x02,                         /* Input (Data,Var,Abs) */ \
    0x05, 0x0d,                         /* Usage Page (Digitizer) */ \
    0x95, 0x02,                         /* Report Count (2) */ \
    0x75, 0x10,                         /* Report Size (16) */ \
    0x09, 0x48,                         /* Usage (Width) */ \
    0x09, 0x49,                         /* Usage (Height) */ \
    0x81, 0x02,                         /* Input (Data,Var,Abs) */ \
    0xC0                                /* End Collection */

static const uint8_t g_tp_report_desc[] = {
    0x05, 0x0d,                         /* Usage Page (Digitizer) */
    0x09, 0x04,                         /* Usage (Touch Screen) */
    0xA1, 0x01,                         /* Collection (Application) */
    0x85, demo6_REPORT_ID,              /* Report ID */
    demo6_HID_FINGER_DESC,
    demo6_HID_FINGER_DESC,
    demo6_HID_FINGER_DESC,
    demo6_HID_FINGER_DESC,
    demo6_HID_FINGER_DESC,
    0x05, 0x0d,                         /* Usage Page (Digitizer) */
    0x15, 0x00,                         /* Logical Minimum (0) */
    0x25, demo6_CONTACT_TOTAL,          /* Logical Maximum (5) */
    0x75, 0x08,                         /* Report Size (8) */
    0x95, 0x01,                         /* Report Count (1) */
    0x09, 0x54,                         /* Usage (Contact Count) */
    0x81, 0x02,                         /* Input (Data,Var,Abs) */
    0x27, 0xff, 0xff, 0x00, 0x00,       /* Logical Maximum (65535) */
    0x55, 0x0c,                         /* Unit Exponent (-4) */
    0x66, 0x01, 0x10,                   /* Unit (SI Linear, seconds) */
    0x75, 0x10,                         /* Report Size (16) */
    0x09, 0x56,                         /* Usage (Scan Time) */
    0x35, 0x00,                         /* Physical Minimum (0) */
    0x47, 0xff, 0xff, 0x00, 0x00,       /* Physical Maximum (65535) */
    0x81, 0x02,                         /* Input (Data,Var,Abs) */
    0x85, demo6_FEATURE_CONTACT_MAX_ID, /* Feature Report ID */
    0x09, 0x55,                         /* Usage (Contact Count Maximum) */
    0x25, demo6_CONTACT_TOTAL,          /* Logical Maximum */
    0x75, 0x08,                         /* Report Size (8) */
    0x95, 0x01,                         /* Report Count (1) */
    0xB1, 0x02,                         /* Feature (Data,Var,Abs) */
    0x85, demo6_FEATURE_CERT_ID,        /* Feature Report ID */
    0x06, 0x00, 0xff,                   /* Usage Page (Vendor Defined) */
    0x09, 0xc5,                         /* Usage (Vendor-defined cert blob) */
    0x15, 0x00,                         /* Logical Minimum (0) */
    0x26, 0xff, 0x00,                   /* Logical Maximum (255) */
    0x75, 0x08,                         /* Report Size (8) */
    0x96, 0x00, 0x01,                   /* Report Count (256) */
    0xB1, 0x02,                         /* Feature (Data,Var,Abs) */
    0xC0                                /* End Collection */
};

static struct hcusb_hid_feature_report g_tp_feature_contact_max = {
    .report_id = demo6_FEATURE_CONTACT_MAX_ID,
    .feature_length = 2,
    .feature_report = {
        demo6_FEATURE_CONTACT_MAX_ID, demo6_CONTACT_TOTAL,
    },
};

static struct hcusb_hid_feature_report g_tp_feature_cert = {
    .report_id = demo6_FEATURE_CERT_ID,
    .feature_length = 257,
    .feature_report = {
        demo6_FEATURE_CERT_ID,
        0xFC, 0x28, 0xFE, 0x84, 0x40, 0xCB, 0x9A,
        0x87, 0x0D, 0xBE, 0x57, 0x3C, 0xB6, 0x70, 0x09,
        0x88, 0x07, 0x97, 0x2D, 0x2B, 0xE3, 0x38, 0x34,
        0xB6, 0x6C, 0xED, 0xB0, 0xF7, 0xE5, 0x9C, 0xF6,
        0xC2, 0x2E, 0x84, 0x1B, 0xE8, 0xB4, 0x51, 0x78,
        0x43, 0x1F, 0x28, 0x4B, 0x7C, 0x2D, 0x53, 0xAF,
        0xFC, 0x47, 0x70, 0x1B, 0x59, 0x6F, 0x74, 0x43,
        0xC4, 0xF3, 0x47, 0x18, 0x53, 0x1A, 0xA2, 0xA1,
        0x71, 0xC7, 0x95, 0x0E, 0x31, 0x55, 0x21, 0xD3,
        0xB5, 0x1E, 0xE9, 0x0C, 0xBA, 0xEC, 0xB8, 0x89,
        0x19, 0x3E, 0xB3, 0xAF, 0x75, 0x81, 0x9D, 0x53,
        0xB9, 0x41, 0x57, 0xF4, 0x6D, 0x39, 0x25, 0x29,
        0x7C, 0x87, 0xD9, 0xB4, 0x98, 0x45, 0x7D, 0xA7,
        0x26, 0x9C, 0x65, 0x3B, 0x85, 0x68, 0x89, 0xD7,
        0x3B, 0xBD, 0xFF, 0x14, 0x67, 0xF2, 0x2B, 0xF0,
        0x2A, 0x41, 0x54, 0xF0, 0xFD, 0x2C, 0x66, 0x7C,
        0xF8, 0xC0, 0x8F, 0x33, 0x13, 0x03, 0xF1, 0xD3,
        0xC1, 0x0B, 0x89, 0xD9, 0x1B, 0x62, 0xCD, 0x51,
        0xB7, 0x80, 0xB8, 0xAF, 0x3A, 0x10, 0xC1, 0x8A,
        0x5B, 0xE8, 0x8A, 0x56, 0xF0, 0x8C, 0xAA, 0xFA,
        0x35, 0xE9, 0x42, 0xC4, 0xD8, 0x55, 0xC3, 0x38,
        0xCC, 0x2B, 0x53, 0x5C, 0x69, 0x52, 0xD5, 0xC8,
        0x73, 0x02, 0x38, 0x7C, 0x73, 0xB6, 0x41, 0xE7,
        0xFF, 0x05, 0xD8, 0x2B, 0x79, 0x9A, 0xE2, 0x34,
        0x60, 0x8F, 0xA3, 0x32, 0x1F, 0x09, 0x78, 0x62,
        0xBC, 0x80, 0xE3, 0x0F, 0xBD, 0x65, 0x20, 0x08,
        0x13, 0xC1, 0xE2, 0xEE, 0x53, 0x2D, 0x86, 0x7E,
        0xA7, 0x5A, 0xC5, 0xD3, 0x7D, 0x98, 0xBE, 0x31,
        0x48, 0x1F, 0xFB, 0xDA, 0xAF, 0xA2, 0xA8, 0x6A,
        0x89, 0xD6, 0xBF, 0xF2, 0xD3, 0x32, 0x2A, 0x9A,
        0xE4, 0xCF, 0x17, 0xB7, 0xB8, 0xF4, 0xE1, 0x33,
        0x08, 0x24, 0x8B, 0xC4, 0x43, 0xA5, 0xE5, 0x24,
        0xC2,
    },
};

static struct hcusb_hid_feature_report *g_tp_feature_reports[] = {
    &g_tp_feature_contact_max,
    &g_tp_feature_cert,
};

struct wav_header {
    uint32_t riff_magic;
    uint32_t file_size;
    uint32_t wave_magic;
    uint32_t fmt_magic;
    uint32_t fmt_size;
    uint16_t audio_format;
    uint16_t num_channels;
    uint32_t sample_rate;
    uint32_t byte_rate;
    uint16_t block_align;
    uint16_t bits_per_sample;
    uint32_t data_magic;
    uint32_t data_size;
} __attribute__((packed));

struct demo_spk_ctx {
    struct uac_speaker_context ctx;
    int                        fd;
    uint32_t                   sample_rate;
    uint8_t                    channels;
    uint8_t                    bits_per_sample;
    size_t                     pcm_written;
    size_t                     total_pcm;
    bool                       header_written;
};

struct tp_contact_report {
    union {
        struct {
            uint8_t tip_switch : 1;
            uint8_t touch_valid : 1;
            uint8_t reserved : 6;
        };
        uint8_t flags;
    };
    uint8_t contact_identifier;
    uint16_t x;
    uint16_t y;
    uint16_t width;
    uint16_t height;
} __attribute__((packed));

struct tp_report {
    uint8_t report_id;
    struct tp_contact_report contact[demo6_CONTACT_TOTAL];
    uint8_t contact_count;
    uint16_t scan_time;
} __attribute__((packed));

struct contact_handle {
    uint16_t x;
    uint16_t y;
    int8_t slot;
    int32_t id;
    bool down;
};

struct contact_ctl {
    struct contact_handle contact_pool[demo6_CONTACT_TOTAL];
    uint32_t rtos_time;
    uint32_t last_time;
    int8_t cur_slot;
};

static struct demo_spk_ctx *g_spk_ctx;
static struct hcusb_composite_gadget g_gadget;
static int g_usb_port;
static int g_active_usb_port = -1;
static bool g_started;

static volatile bool g_tp_stop;
static pthread_t g_tp_tid;
static bool g_tp_tid_valid;
static char g_tp_path[128];
static char g_uac_function_name[64];

static void write_wav_header(int fd, uint32_t rate, uint8_t ch,
                             uint8_t bits, uint32_t data_size)
{
    struct wav_header hdr;

    memset(&hdr, 0, sizeof(hdr));
    hdr.riff_magic      = WAV_RIFF_MAGIC;
    hdr.file_size       = (uint32_t)(sizeof(hdr) + data_size) - 8;
    hdr.wave_magic      = WAV_WAVE_MAGIC;
    hdr.fmt_magic       = WAV_FMT_MAGIC;
    hdr.fmt_size        = 16;
    hdr.audio_format    = WAV_PCM_FORMAT;
    hdr.num_channels    = ch;
    hdr.sample_rate     = rate;
    hdr.bits_per_sample = bits;
    hdr.byte_rate       = rate * ch * (bits / 8);
    hdr.block_align     = (uint16_t)(ch * (bits / 8));
    hdr.data_magic      = WAV_DATA_MAGIC;
    hdr.data_size       = data_size;

    lseek(fd, 0, SEEK_SET);
    write(fd, &hdr, sizeof(hdr));
}

static int spk_put_frame(struct uac_speaker_context *ctx,
                         uint8_t *frame, int frame_sz)
{
    struct demo_spk_ctx *c = (struct demo_spk_ctx *)ctx;

    if (!c || c->fd < 0 || frame_sz <= 0)
        return -1;

    if (write(c->fd, frame, (size_t)frame_sz) != frame_sz) {
        printf("g_cm_demo6: write speaker PCM failed\n");
        return -1;
    }

    c->pcm_written += (size_t)frame_sz;
    return 0;
}

static int spk_on_config_changed(struct uac_speaker_context *ctx,
                                 const uac_speaker_config_t *cfg)
{
    struct demo_spk_ctx *c = (struct demo_spk_ctx *)ctx;

    if (c) {
        c->sample_rate = cfg->sample_rate ? cfg->sample_rate : c->sample_rate;
        c->channels = cfg->channels ? cfg->channels : c->channels;
        c->bits_per_sample = cfg->bits_per_sample ? cfg->bits_per_sample : c->bits_per_sample;
    }

    printf("[cm-demo6] UAC config: %u Hz, %u ch, %u bit, streaming=%d\n",
           (unsigned)cfg->sample_rate, (unsigned)cfg->channels,
           (unsigned)cfg->bits_per_sample, cfg->is_streaming ? 1 : 0);
    return 0;
}

static int spk_on_stream_switch(struct uac_speaker_context *ctx, bool is_on)
{
    struct demo_spk_ctx *c = (struct demo_spk_ctx *)ctx;

    printf("[cm-demo6] UAC stream %s\n", is_on ? "ON" : "OFF");
    if (!c)
        return 0;

    if (is_on) {
        c->pcm_written = 0;
        c->header_written = true;
        write_wav_header(c->fd, c->sample_rate, c->channels,
                         c->bits_per_sample, (uint32_t)c->total_pcm);
        lseek(c->fd, WAV_HEADER_SIZE + c->total_pcm, SEEK_SET);
    } else {
        c->total_pcm += c->pcm_written;
        write_wav_header(c->fd, c->sample_rate, c->channels,
                         c->bits_per_sample, (uint32_t)c->total_pcm);
    }

    return 0;
}

static uint32_t get_scan_time_100us(void)
{
    struct timeval cur;

    gettimeofday(&cur, NULL);
    return (uint32_t)cur.tv_sec * 10000U + (uint32_t)cur.tv_usec / 100U;
}

static void init_contact_control(struct contact_ctl *ctl)
{
    int i;

    memset(ctl, 0, sizeof(*ctl));
    ctl->cur_slot = 0;
    for (i = 0; i < demo6_CONTACT_TOTAL; i++) {
        ctl->contact_pool[i].id = -1;
        ctl->contact_pool[i].slot = -1;
    }
}

static bool is_none_valid_contact(struct contact_ctl *ctl)
{
    int i;

    for (i = 0; i < demo6_CONTACT_TOTAL; i++) {
        if (ctl->contact_pool[i].slot >= 0)
            return false;
    }

    return true;
}

static int open_tp_device(const char *path)
{
    char devname[64];
    int fd;

    fd = open(path, O_RDWR);
    if (fd < 0) {
        printf("g_cm_demo6: cannot open touch input %s, errno=%d\n", path, errno);
        return -1;
    }

    memset(devname, 0, sizeof(devname));
    if (ioctl(fd, EVIOCGNAME(sizeof(devname)), devname) >= 0) {
        printf("g_cm_demo6: touch input: %s (%s)\n", path, devname);
    } else {
        printf("g_cm_demo6: touch input: %s (EVIOCGNAME failed, errno=%d)\n",
               path, errno);
    }

    return fd;
}

static void update_contact_status(struct contact_ctl *ctl,
                                  struct input_event *events, int event_cnt)
{
    struct contact_handle *handle = &ctl->contact_pool[0];
    uint32_t now;
    int i;

    if (is_none_valid_contact(ctl))
        ctl->rtos_time = 0;

    for (i = 0; i < event_cnt; i++) {
        struct input_event *event = &events[i];

        if (event->type == EV_SYN && event->code == SYN_REPORT && event->value == 0)
            break;

        if (event->type != EV_ABS)
            continue;

        switch (event->code) {
        case ABS_MT_SLOT:
            if (event->value >= 0 && event->value < demo6_CONTACT_TOTAL)
                ctl->cur_slot = (int8_t)event->value;
            handle = &ctl->contact_pool[ctl->cur_slot];
            break;
        case ABS_MT_TRACKING_ID:
            handle = &ctl->contact_pool[ctl->cur_slot];
            handle->id = event->value;
            handle->slot = (event->value != -1) ? ctl->cur_slot : -1;
            handle->down = (event->value != -1);
            break;
        case ABS_MT_POSITION_X:
            handle = &ctl->contact_pool[ctl->cur_slot];
            handle->x = (uint16_t)event->value;
            break;
        case ABS_MT_POSITION_Y:
            handle = &ctl->contact_pool[ctl->cur_slot];
            handle->y = (uint16_t)event->value;
            break;
        default:
            break;
        }
    }

    now = get_scan_time_100us();
    if (ctl->rtos_time == 0)
        ctl->rtos_time = 130;
    else
        ctl->rtos_time += now - ctl->last_time;
    ctl->last_time = now;
}

static void fill_hid_report(struct contact_ctl *ctl, struct tp_report *report)
{
    int i;
    uint8_t contact_count = 0;

    memset(report, 0, sizeof(*report));
    report->report_id = demo6_REPORT_ID;

    for (i = 0; i < demo6_CONTACT_TOTAL; i++) {
        struct contact_handle *handle = &ctl->contact_pool[i];

        report->contact[i].tip_switch = handle->down ? 1 : 0;
        report->contact[i].touch_valid = (handle->slot >= 0) ? 1 : 0;
        report->contact[i].contact_identifier = (uint8_t)i;
        report->contact[i].x = handle->x;
        report->contact[i].y = handle->y;
        report->contact[i].width = 1;
        report->contact[i].height = 1;
        if (handle->down)
            contact_count++;
    }

    report->contact_count = contact_count;
    report->scan_time = (uint16_t)ctl->rtos_time;
}

static void cleanup_contact_status(struct contact_ctl *ctl)
{
    int i;

    for (i = 0; i < demo6_CONTACT_TOTAL; i++) {
        struct contact_handle *handle = &ctl->contact_pool[i];

        if (handle->slot >= 0 && handle->id == -1)
            handle->slot = -1;
    }
}

static int read_input_frame(int fd, struct input_event *events, int *event_cnt)
{
    struct pollfd pfd = {
        .fd = fd,
        .events = POLLIN | POLLRDNORM,
    };
    int count = 0;
    int ret;

    while (!g_tp_stop) {
        ret = poll(&pfd, 1, 100);
        if (ret == 0)
            continue;
        if (ret < 0)
            return -errno;
        break;
    }

    while (!g_tp_stop && count < demo6_INPUT_EVENT_NUM) {
        ret = read(fd, &events[count], sizeof(events[count]));
        if (ret != (int)sizeof(events[count]))
            return -EIO;

        count++;
        if (events[count - 1].type == EV_SYN &&
            events[count - 1].code == SYN_REPORT &&
            events[count - 1].value == 0)
            break;

        ret = poll(&pfd, 1, 0);
        if (ret <= 0)
            break;
    }

    *event_cnt = count;
    return g_tp_stop ? -ECANCELED : 0;
}

static int open_hidg_device(void)
{
    int fd;

    while (!g_tp_stop) {
        fd = open(demo6_HIDG_PATH, O_RDWR);
        if (fd >= 0)
            return fd;
        usleep(20 * 1000);
    }

    return -1;
}

static void *tp_thread(void *arg)
{
    struct input_event *events = NULL;
    struct contact_ctl ctl;
    struct tp_report report;
    int input_fd = -1;
    int hid_fd = -1;
    int warn_count = 0;

    (void)arg;

    events = calloc(demo6_INPUT_EVENT_NUM, sizeof(*events));
    if (!events) {
        printf("g_cm_demo6: alloc input event buffer failed\n");
        goto out;
    }

    input_fd = open_tp_device(g_tp_path);
    if (input_fd < 0)
        goto out;

    hid_fd = open_hidg_device();
    if (hid_fd < 0)
        goto out;

    init_contact_control(&ctl);
    printf("g_cm_demo6: HID TP thread started, writing %s\n", demo6_HIDG_PATH);

    while (!g_tp_stop) {
        int event_cnt = 0;
        int ret;

        ret = read_input_frame(input_fd, events, &event_cnt);
        if (ret || event_cnt <= 0)
            continue;

        update_contact_status(&ctl, events, event_cnt);
        fill_hid_report(&ctl, &report);
        cleanup_contact_status(&ctl);

        ret = write(hid_fd, &report, sizeof(report));
        if (ret != (int)sizeof(report)) {
            if ((warn_count++ % 50) == 0) {
                printf("g_cm_demo6: write %s failed: ret=%d errno=%d\n",
                       demo6_HIDG_PATH, ret, errno);
            }
            usleep(20 * 1000);
        }
    }

out:
    if (hid_fd >= 0)
        close(hid_fd);
    if (input_fd >= 0)
        close(input_fd);
    free(events);
    printf("g_cm_demo6: HID TP thread exited\n");
    return NULL;
}

static int demo6_prepare_spk(const char *wav_path)
{
    g_spk_ctx = calloc(1, sizeof(*g_spk_ctx));
    if (!g_spk_ctx) {
        printf("g_cm_demo6: out of memory\n");
        return -ENOMEM;
    }

    g_spk_ctx->fd = open(wav_path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (g_spk_ctx->fd < 0) {
        printf("g_cm_demo6: cannot create %s\n", wav_path);
        free(g_spk_ctx);
        g_spk_ctx = NULL;
        return -errno;
    }

    g_spk_ctx->sample_rate = 48000;
    g_spk_ctx->channels = 2;
    g_spk_ctx->bits_per_sample = 16;
    g_spk_ctx->ctx.put_frame = spk_put_frame;
    g_spk_ctx->ctx.on_config_changed = spk_on_config_changed;
    g_spk_ctx->ctx.on_stream_switch = spk_on_stream_switch;
    return 0;
}

static void demo6_cleanup_spk(void)
{
    if (!g_spk_ctx)
        return;

    if (g_spk_ctx->fd >= 0) {
        size_t total = g_spk_ctx->total_pcm + g_spk_ctx->pcm_written;

        if (g_spk_ctx->header_written) {
            write_wav_header(g_spk_ctx->fd,
                             g_spk_ctx->sample_rate,
                             g_spk_ctx->channels,
                             g_spk_ctx->bits_per_sample,
                             (uint32_t)total);
        }
        close(g_spk_ctx->fd);
    }

    free(g_spk_ctx);
    g_spk_ctx = NULL;
}

static int demo6_start_tp_thread(void)
{
    pthread_attr_t attr;
    int ret;

    g_tp_stop = false;
    g_tp_tid_valid = false;

    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, 128 * 1024);
    ret = pthread_create(&g_tp_tid, &attr, tp_thread, NULL);
    pthread_attr_destroy(&attr);
    if (ret) {
        printf("g_cm_demo6: pthread_create failed: %d\n", ret);
        return ret;
    }

    g_tp_tid_valid = true;
    return 0;
}

static void demo6_stop_tp_thread(void)
{
    g_tp_stop = true;

    if (g_tp_tid_valid) {
        pthread_join(g_tp_tid, NULL);
        g_tp_tid_valid = false;
    }
}

static void demo6_stop_running(void)
{
    int port = (g_active_usb_port >= 0) ? g_active_usb_port : g_usb_port;

    demo6_stop_tp_thread();

    if (g_started) {
        hcusb_composite_deinit(&g_gadget);
        g_started = false;
    }

    hcusb_set_mode((uint8_t)port, MUSB_HOST);
    g_active_usb_port = -1;
}

static void demo6_help(void)
{
    printf("g_cm_demo6: Composite USB gadget demo - UAC1 Speaker (WAV) + HID multi-touch panel\n");
    printf("  Usage: g_cm_demo6 [-p <port>] [-i </dev/input/eventN>] [-n <uac_name>] [-s] <output_wav_path>\n");
    printf("  -p <port>              USB port number (default 0)\n");
    printf("  -i </dev/input/eventN> Touch input event device path\n");
    printf("                         If omitted, HID reports are not sent by this demo\n");
    printf("  -n <uac_name>          UAC speaker name shown on PC (default %s)\n",
           demo6_UAC_DEFAULT_NAME);
    printf("  -s                     Stop and deinit\n");
    printf("  <wav_path>             Output WAV file path (e.g. /media/sda1/out.wav)\n");
    printf("  HID endpoint           %s\n", demo6_HIDG_PATH);
    printf("  Debug sender           g_cm_demo6_hid_debug\n");
}

static int demo6_setup(int argc, char **argv)
{
    /*
     * These config structures are still referenced by Composite Manager after
     * hcusb_composite_init(), so they must remain valid while the gadget runs.
     * static storage keeps UAC/HID function config available for the full lifetime.
     */
    static struct hcusb_uac1_cfg uac_cfg;
    static struct hcusb_hid_cfg hid_cfg;
    int ch;
    bool stop_only = false;
    const char *udc_name = NULL;
    const char *wav_path = NULL;
    int ret;

    /*
     * Restore default settings for each start command:
     * - USB0 is used by default.
     * - No real touch input device is bound by default. The HID function still enumerates,
     *   but it does not send touch reports unless g_cm_demo6_hid_debug is used.
     * - The default UAC function name is "USB Audio Device" and can be overridden by -n.
     */
    g_usb_port = 0;
    g_tp_path[0] = '\0';
    strncpy(g_uac_function_name, demo6_UAC_DEFAULT_NAME,
            sizeof(g_uac_function_name) - 1);
    g_uac_function_name[sizeof(g_uac_function_name) - 1] = '\0';

    opterr = 0;
    optind = 0;

    /*
     * Command line options:
     * -p selects the USB gadget port and maps it to the matching UDC name.
     * -i selects a real touch input node, for example /dev/input/event0. This demo reads
     *   input_event data from that node and converts it to HID touch reports.
     * -n sets the UAC AudioControl interface/function string. Windows usually shows it
     *   in the playback device list as "Speaker (<name>)".
     * -s stops the current demo, releases the composite gadget, and returns to Host mode.
     */
    while ((ch = getopt(argc, argv, "hHsSp:P:i:I:n:N:")) != -1) {
        switch (ch) {
        case 'h':
        case 'H':
            demo6_help();
            return 0;
        case 'p':
        case 'P':
            g_usb_port = atoi(optarg);
            udc_name = get_udc_name((uint8_t)g_usb_port);
            if (!udc_name) {
                printf("g_cm_demo6: invalid port %s\n", optarg);
                return -EINVAL;
            }
            break;
        case 'i':
        case 'I':
            strncpy(g_tp_path, optarg, sizeof(g_tp_path) - 1);
            g_tp_path[sizeof(g_tp_path) - 1] = '\0';
            break;
        case 'n':
        case 'N':
            strncpy(g_uac_function_name, optarg, sizeof(g_uac_function_name) - 1);
            g_uac_function_name[sizeof(g_uac_function_name) - 1] = '\0';
            break;
        case 's':
        case 'S':
            stop_only = true;
            break;
        default:
            demo6_help();
            return -EINVAL;
        }
    }

    if (stop_only) {
        demo6_stop_running();
        demo6_cleanup_spk();
        printf("g_cm_demo6: stopped\n");
        return 0;
    }

    if (optind >= argc) {
        demo6_help();
        return -EINVAL;
    }
    /*
     * The positional argument is the output WAV file path. PCM data played by the PC to
     * the USB speaker is written there by the speaker callbacks, which makes the UAC
     * speaker data path easy to verify.
     */
    wav_path = argv[optind];

    if (!udc_name)
        udc_name = get_udc_name((uint8_t)g_usb_port);

    if (g_started || g_tp_tid_valid || g_spk_ctx) {
        printf("g_cm_demo6: already running, use 'g_cm_demo6 -s' to stop first\n");
        return -EBUSY;
    }

    ret = demo6_prepare_spk(wav_path);
    if (ret)
        return ret;

    /*
     * UAC1 function configuration:
     * - spk_ctx enables the speaker path, so the PC sees a playback device.
     * - mic_ctx is not configured in this demo, so microphone is disabled.
     * - function_name is used by the UAC function/interface string.
     *   Keep the string buffer valid while the gadget is running.
     */
    memset(&uac_cfg, 0, sizeof(uac_cfg));
    uac_cfg.spk_ctx = &g_spk_ctx->ctx;
    uac_cfg.function_name = g_uac_function_name;

    /*
     * HID function configuration:
     * - report_desc describes the multi-touch device and report layout.
     * - report_desc_length is the descriptor length read by the Host.
     * - report_length is the input report size written to /dev/hidg-other.
     *   It must match the report format defined by g_tp_report_desc.
     */
    memset(&hid_cfg, 0, sizeof(hid_cfg));
    hid_cfg.report_desc = g_tp_report_desc;
    hid_cfg.report_desc_length = sizeof(g_tp_report_desc);
    hid_cfg.report_length = demo6_REPORT_LEN;
    hid_cfg.feature_cnt = sizeof(g_tp_feature_reports) / sizeof(g_tp_feature_reports[0]);
    hid_cfg.features = g_tp_feature_reports;

    /*
     * Top-level composite gadget descriptor:
     * - idVendor/idProduct/manufacturer/product/serial are device fields.
     * - config_label/config_bmAttributes/config_max_power_ma are
     *   configuration descriptor fields. config_max_power_ma is in mA,
     *   and the composite core converts it to bMaxPower.
     * - functions[] defines which USB functions are included and their order.
     *   functions[0] is UAC1 speaker, functions[1] is HID touch panel.
     * - Each function cfg points to the function-specific config above.
     */
    memset(&g_gadget, 0, sizeof(g_gadget));
    g_gadget.idVendor = 0xABCD;
    g_gadget.idProduct = 0x0006;
    g_gadget.manufacturer = "HiChip";
    g_gadget.product = "HC Composite demo6: speaker + hid touch";
    g_gadget.serial = "20260711";
    g_gadget.config_label = "CM Demo6 Config";
    g_gadget.config_bmAttributes = USB_CONFIG_ATT_ONE;
    g_gadget.config_max_power_ma = 250;
    g_gadget.functions[0].type = &hcusb_func_uac1;
    g_gadget.functions[0].cfg = &uac_cfg;
    g_gadget.functions[1].type = &hcusb_func_hid;
    g_gadget.functions[1].cfg = &hid_cfg;
    g_gadget.num_functions = 2;

    printf("g_cm_demo6: starting composite gadget on %s...\n",
           udc_name ? udc_name : "(default)");
    /*
     * hcusb_composite_init() creates the composite gadget from g_gadget, binds each
     * function, and prepares descriptors needed before switching to Peripheral mode.
     */
    ret = hcusb_composite_init(udc_name, &g_gadget);
    if (ret) {
        printf("g_cm_demo6: composite_init failed: %d\n", ret);
        demo6_cleanup_spk();
        hcusb_set_mode((uint8_t)g_usb_port, MUSB_HOST);
        return ret;
    }

    /*
     * Switch the controller to Peripheral mode only after init succeeds, so the PC can
     * start USB enumeration. demo6_stop_running() later deinitializes the composite
     * gadget and switches the controller back to Host mode.
     */
    hcusb_set_mode((uint8_t)g_usb_port, MUSB_PERIPHERAL);
    g_started = true;
    g_active_usb_port = g_usb_port;

    /*
     * Start the real touch forwarding thread only when -i /dev/input/eventN is given.
     * Without -i, the HID function still exists; use g_cm_demo6_hid_debug to send
     * synthetic touch reports and quickly verify PC-side HID touch behavior.
     */
    if (g_tp_path[0] != '\0') {
        ret = demo6_start_tp_thread();
        if (ret) {
            demo6_stop_running();
            demo6_cleanup_spk();
            return ret;
        }
    }

    printf("g_cm_demo6: running.\n"
           "  UAC1 speaker -> %s\n"
           "  UAC1 PC name -> %s\n"
           "  HID multi-touch endpoint -> %s\n"
           "  Touch input -> %s\n"
           "  Report ID=0x%02x, report_len=%u, desc_len=%u, feature_cnt=%u\n"
           "  Use 'g_cm_demo6 -s' to stop.\n",
           wav_path, g_uac_function_name, demo6_HIDG_PATH,
           g_tp_path[0] ? g_tp_path : "disabled, use g_cm_demo6_hid_debug for synthetic reports",
           demo6_REPORT_ID, demo6_REPORT_LEN,
           (unsigned)sizeof(g_tp_report_desc), hid_cfg.feature_cnt);
    return 0;
}

CONSOLE_CMD(g_cm_demo6, "usb", demo6_setup, CONSOLE_CMD_MODE_SELF,
            "Composite demo6: UAC1 speaker (WAV) + HID touch panel")
