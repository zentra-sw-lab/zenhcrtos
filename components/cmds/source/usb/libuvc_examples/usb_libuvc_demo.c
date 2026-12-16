#define LOG_TAG "usb_cam"
#define ELOG_OUTPUT_LVL ELOG_LVL_DEBUG
#include <kernel/elog.h>
#include <cpu_func.h>

#include <stdio.h>
#include <stdint.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <stdbool.h>
#include <stdlib.h>
#include <malloc.h>
#include <string.h>
#include <unistd.h>
#include <ctype.h>
#include <dirent.h>
#include <hcuapi/common.h>
#include <hcuapi/kshm.h>
#include <hcuapi/auddec.h>
#include <hcuapi/viddec.h>
#include <hcuapi/vidmp.h>
#include <hcuapi/codec_id.h>
#include <sys/ioctl.h>
#include <hcuapi/snd.h>
#include <hcuapi/dis.h>
#include <errno.h>
#include <kernel/delay.h>
#include <pthread.h>
#include <time.h>
#include <limits.h>

#include <libuvc/libuvc.h>
#include <libusb.h>
#ifdef CONFIG_CMDS_LIBUVC_MJPEG_MP4_RECORD
#include <ffmux.h>
#include <hcuapi/videnc.h>
#endif
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

/* 声明 libuac 的函数，用于获取共享的 libusb context */
extern struct libusb_context *libuac_get_context(void);

#define ALOGI log_i
#define ALOGE log_e
#define ALOGD log_d

#ifndef MKTAG
#define MKTAG(a,b,c,d) ((a) | ((b) << 8) | ((c) << 16) | ((unsigned)(d) << 24))
#endif

struct mjpg_decoder {
    struct video_config cfg;
    int fd;
};


#define UVC_AUTOSAVE_DEFAULT_INTERVAL 30
#define UVC_AUTOSAVE_PATH_LEN 256
#define UVC_CAPTURE_TIMEOUT_SECONDS 5

struct uvc_demo_context {
    /* libuvc runtime resources */
    void *decode_hld;
    uvc_context_t *ctx;
    uvc_device_t *dev;
    uvc_device_handle_t *devh;
    uvc_stream_ctrl_t ctrl;

    /* lifecycle state */
    bool uvc_is_running;
    bool device_removed;
    bool cleanup_in_progress;
    TaskHandle_t cleanup_task;

    /* libusb hotplug registration */
    bool hotplug_registered;
    uint8_t busnum;
    uint8_t devaddr;
    libusb_hotplug_callback_handle hotplug_handle;

    /* stream and file indexes */
    int capture_index;
    int video_index;
    int current_width;
    int current_height;
    int current_fps;
    enum uvc_frame_format current_format;

    /* periodic frame autosave */
    bool autosave_enabled;
    unsigned autosave_interval;
    int autosave_index;
    char autosave_path[UVC_AUTOSAVE_PATH_LEN];

    /* protects this context from console and hotplug tasks */
    pthread_mutex_t lock;
};

static struct uvc_demo_context g_uvc = {
    .current_format = UVC_FRAME_FORMAT_UNKNOWN,
    .autosave_interval = UVC_AUTOSAVE_DEFAULT_INTERVAL,
    .autosave_path = "/media/sda1/",
    .lock = PTHREAD_MUTEX_INITIALIZER,
};

/* 拍照请求结构（简化版，统一在 frame_worker_thread 中处理） */
struct capture_request {
    char *save_path;           /* 保存路径（动态分配） */
    bool active;                /* 请求是否激活 */
    bool use_still_api;         /* 是否使用 still image API */
    uint32_t trigger_sequence;  /* 触发拍照时的 frame sequence */
    bool completed;             /* 请求是否完成 */
    int result;                 /* 请求结果 */
};

static struct capture_request capture_req = {0};
static pthread_mutex_t capture_req_mutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t capture_req_cond = PTHREAD_COND_INITIALIZER;

enum record_backend {
    RECORD_BACKEND_NONE = 0,
    RECORD_BACKEND_RAW,
    RECORD_BACKEND_MP4,
};

enum record_state {
    RECORD_STATE_IDLE = 0,
    RECORD_STATE_STARTING,
    RECORD_STATE_ACTIVE,
    RECORD_STATE_STOPPING,
};

#ifdef CONFIG_CMDS_LIBUVC_MJPEG_MP4_RECORD
struct yuyv_jpeg_encoder {
    int fd;
    bool started;
    uint8_t *plane_y;
    uint8_t *plane_u;
    uint8_t *plane_v;
    uint8_t *output;
    size_t plane_y_size;
    size_t plane_c_size;
    size_t output_size;
    size_t y_stride;
    size_t c_stride;
    int width;
    int height;
};
#endif

/* 录制请求结构（统一在 frame_worker_thread 中处理） */
struct record_request {
    char *save_path;      /* 保存路径（动态分配） */
    char *filename;       /* 完整的文件路径（动态分配） */
    FILE *file;           /* 文件句柄 */
#ifdef CONFIG_CMDS_LIBUVC_MJPEG_MP4_RECORD
    ffmux_handle *mux;    /* MJPEG/H.264 MP4 muxer */
    struct yuyv_jpeg_encoder jpeg_encoder;
#endif
    enum record_backend backend;
    enum uvc_frame_format format;
    enum record_state state;
    bool start_cancelled;
    uint32_t start_generation;
    uint32_t frame_count; /* 已写入的帧数 */
    uint32_t flush_count; /* 当前批次写入的帧数（用于批量 flush） */
    uint32_t skipped_frames;
    uint32_t write_failures;
    uint32_t encode_failures;
    uint32_t first_sequence;
    uint32_t last_pts_ms;
    uint64_t first_capture_time_ms;
    bool have_first_sequence;
    bool have_first_capture_time;
    bool mux_failed;
    int fps;
    int video_index;      /* 视频文件索引 */
};

static struct record_request record_req = {
#ifdef CONFIG_CMDS_LIBUVC_MJPEG_MP4_RECORD
    .jpeg_encoder = { .fd = -1 },
#endif
};
static pthread_mutex_t record_req_mutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t record_req_cond = PTHREAD_COND_INITIALIZER;
#define RECORD_FLUSH_INTERVAL 100  /* 每写入 100 帧后 flush 一次 */
#define RECORD_MP4_VIDEO_BUFFER_MIN (4U * 1024U * 1024U)
#define RECORD_MP4_VIDEO_BUFFER_PADDING (64U * 1024U)
#define RECORD_JPEG_OUTPUT_BUFFER_MIN (1U * 1024U * 1024U)
#define RECORD_ENCODER_BUFFER_ALIGNMENT 32U

/* ==================== 异步帧处理队列 ==================== */
#define FRAME_QUEUE_MIN_SIZE 3
#ifndef CONFIG_CMDS_LIBUVC_FRAME_QUEUE_MAX_SIZE
#define CONFIG_CMDS_LIBUVC_FRAME_QUEUE_MAX_SIZE 8
#endif
#define FRAME_QUEUE_MAX_SIZE CONFIG_CMDS_LIBUVC_FRAME_QUEUE_MAX_SIZE
#define FRAME_QUEUE_MEMORY_BUDGET (24U * 1024U * 1024U)
#define FRAME_QUEUE_FRAME_MAX_BYTES (32U * 1024U * 1024U)
#define FRAME_QUEUE_CACHE_ALIGNMENT 32U

enum frame_slot_state {
    FRAME_SLOT_FREE = 0,
    FRAME_SLOT_READY,
    FRAME_SLOT_IN_USE,
};

/* 帧队列中的一帧数据 */
struct queued_frame {
    uint8_t *data;              /* 帧数据buffer（应用层malloc） */
    size_t data_capacity;        /* data buffer capacity */
    size_t data_bytes;           /* 帧数据大小 */
    enum uvc_frame_format format; /* 帧格式 */
    uint32_t width;              /* 宽度 */
    uint32_t height;             /* 高度 */
    uint32_t sequence;           /* 序列号 */
    struct timespec capture_time_finished; /* libuvc frame completion time */
    enum frame_slot_state state; /* 该槽位当前归属 */
};

/* 帧队列结构 */
struct frame_queue {
    struct queued_frame *frames;  /* 帧缓冲区数组 */
    int slot_count;              /* 实际队列槽位数量 */
    int ready_count;            /* 当前等待 worker 处理的帧数量 */
    uint32_t latest_sequence;   /* 最新帧序列号（用于拍照功能） */
    size_t max_frame_size;      /* 协商的最大帧大小 */
    size_t allocated_bytes;     /* 当前槽位buffer总容量 */
    uint32_t allocation_failures;
    pthread_mutex_t mutex;      /* 队列互斥锁 */
    pthread_cond_t cond;       /* 条件变量：有新帧时通知 */
    bool running;               /* 队列是否运行中 */
};

static struct frame_queue *frame_queue = NULL;  /* 全局帧队列 */
static pthread_t frame_worker_thread = 0;       /* 帧处理工作线程 */
static bool frame_worker_running = false;        /* 工作线程是否运行中 */

static int uvc_demo_cleanup(bool from_hotplug);
static void uvc_demo_hotplug_cleanup_task(void *arg);

static void usb_cam_dump_libusb_config(uvc_device_handle_t *devh)
{
    struct libusb_device_handle *usb_devh;
    libusb_device *usb_dev;
    struct libusb_device_descriptor dev_desc;
    struct libusb_config_descriptor *cfg = NULL;
    int ret;
    int if_idx;

    usb_devh = uvc_get_libusb_handle(devh);
    if (!usb_devh) {
        printf("uvc descriptor dump: no libusb device handle\n");
        return;
    }

    usb_dev = libusb_get_device(usb_devh);
    if (!usb_dev) {
        printf("uvc descriptor dump: no libusb device\n");
        return;
    }

    ret = libusb_get_device_descriptor(usb_dev, &dev_desc);
    if (ret == 0) {
        printf("USB device descriptor: vid=%04x pid=%04x class=0x%02x subclass=0x%02x protocol=0x%02x configs=%u\n",
               dev_desc.idVendor, dev_desc.idProduct, dev_desc.bDeviceClass,
               dev_desc.bDeviceSubClass, dev_desc.bDeviceProtocol,
               dev_desc.bNumConfigurations);
    } else {
        printf("USB device descriptor: read failed ret=%d\n", ret);
    }

    ret = libusb_get_config_descriptor(usb_dev, 0, &cfg);
    if (ret != 0 || !cfg) {
        printf("USB config descriptor: read failed ret=%d\n", ret);
        return;
    }

    printf("USB config descriptor: value=%u interfaces=%u total_length=%u attributes=0x%02x max_power=%u\n",
           cfg->bConfigurationValue, cfg->bNumInterfaces, cfg->wTotalLength,
           cfg->bmAttributes, cfg->MaxPower);

    for (if_idx = 0; if_idx < cfg->bNumInterfaces; if_idx++) {
        const struct libusb_interface *intf = &cfg->interface[if_idx];
        int alt_idx;

        printf("  interface array[%d]: altsettings=%d\n", if_idx, intf->num_altsetting);
        for (alt_idx = 0; alt_idx < intf->num_altsetting; alt_idx++) {
            const struct libusb_interface_descriptor *alt = &intf->altsetting[alt_idx];
            int ep_idx;

            printf("    alt[%d]: ifnum=%u alt=%u class=0x%02x subclass=0x%02x protocol=0x%02x endpoints=%u extra_len=%d\n",
                   alt_idx, alt->bInterfaceNumber, alt->bAlternateSetting,
                   alt->bInterfaceClass, alt->bInterfaceSubClass,
                   alt->bInterfaceProtocol, alt->bNumEndpoints,
                   alt->extra_length);

            for (ep_idx = 0; ep_idx < alt->bNumEndpoints; ep_idx++) {
                const struct libusb_endpoint_descriptor *ep = &alt->endpoint[ep_idx];

                printf("      ep[%d]: addr=0x%02x attr=0x%02x max_packet=0x%04x interval=%u extra_len=%d\n",
                       ep_idx, ep->bEndpointAddress, ep->bmAttributes,
                       ep->wMaxPacketSize, ep->bInterval, ep->extra_length);

                if (ep->extra && ep->extra_length > 0) {
                    int off = 0;
                    int dump_len = ep->extra_length;

                    if (dump_len > 128)
                        dump_len = 128;

                    printf("        ep extra:");
                    while (off < dump_len) {
                        printf(" %02x", ep->extra[off]);
                        off++;
                    }
                    if (dump_len < ep->extra_length)
                        printf(" ...");
                    printf("\n");

                    off = 0;
                    while (off + 2 < ep->extra_length) {
                        unsigned int len = ep->extra[off];

                        if (len < 3 || off + (int)len > ep->extra_length) {
                            printf("        ep extra desc invalid at off=%d len=%u remaining=%d\n",
                                   off, len, ep->extra_length - off);
                            break;
                        }

                        printf("        ep extra desc off=%d len=%u type=0x%02x subtype=0x%02x\n",
                               off, len, ep->extra[off + 1], ep->extra[off + 2]);
                        off += len;
                    }
                }
            }

            if (alt->extra && alt->extra_length > 0) {
                int off = 0;
                int dump_len = alt->extra_length;

                if (dump_len > 128)
                    dump_len = 128;

                printf("      extra:");
                while (off < dump_len) {
                    printf(" %02x", alt->extra[off]);
                    off++;
                }
                if (dump_len < alt->extra_length)
                    printf(" ...");
                printf("\n");

                off = 0;
                while (off + 2 < alt->extra_length) {
                    unsigned int len = alt->extra[off];

                    if (len < 3 || off + (int)len > alt->extra_length) {
                        printf("      extra desc invalid at off=%d len=%u remaining=%d\n",
                               off, len, alt->extra_length - off);
                        break;
                    }

                    printf("      extra desc off=%d len=%u type=0x%02x subtype=0x%02x\n",
                           off, len, alt->extra[off + 1], alt->extra[off + 2]);
                    off += len;
                }
            }
        }
    }

    libusb_free_config_descriptor(cfg);
}

__attribute__((weak)) void set_aspect_mode(dis_tv_mode_e ratio,
                       dis_mode_e dis_mode)
{
}

static void *mjpg_decode_init(int width, int height, int fps, uint8_t *extradata, int size,
               int8_t rotate_enable)
{
    struct mjpg_decoder *p = malloc(sizeof(struct mjpg_decoder));
    memset(&p->cfg, 0, sizeof(struct video_config));

    set_aspect_mode(DIS_TV_16_9, DIS_PILLBOX);

    p->cfg.codec_id = HC_AVCODEC_ID_MJPEG;
    p->cfg.codec_tag = MKTAG('m', 'j', 'p', 'g');
    p->cfg.sync_mode = 0;
    ALOGI("video sync_mode: %d\n", p->cfg.sync_mode);
    p->cfg.decode_mode = VDEC_WORK_MODE_KSHM;

    p->cfg.pic_width = width;
    p->cfg.pic_height = height;
    p->cfg.frame_rate = fps * 1000;
    ALOGE("frame_rate: %d\n", (int)p->cfg.frame_rate);

    p->cfg.pixel_aspect_x = 1;
    p->cfg.pixel_aspect_y = 1;
    p->cfg.preview = 0;
    p->cfg.extradata_size = size;
    memcpy(p->cfg.extra_data, extradata, size);

    p->cfg.rotate_enable = rotate_enable;
    ALOGI("video rotate_enable: %d\n", p->cfg.rotate_enable);

    p->fd = open("/dev/viddec", O_RDWR);
    if (p->fd < 0) {
        ALOGE("Open /dev/viddec error.");
        free(p);
        return NULL;
    }

    if (ioctl(p->fd, VIDDEC_INIT, &(p->cfg)) != 0) {
        ALOGE("Init viddec error.");
        close(p->fd);
        free(p);
        return NULL;
    }

    ioctl(p->fd, VIDDEC_START, 0);
    ALOGI("fd: %d\n", p->fd);
    return p;
}

static int mjpg_decode(void *phandle, uint8_t *video_frame, size_t packet_size,
        uint32_t rotate_mode)
{
    struct mjpg_decoder *p = (struct mjpg_decoder *)phandle;
    AvPktHd pkthd = { 0 };
    pkthd.pts = -1;
    pkthd.dur = 0;
    pkthd.size = packet_size;
    pkthd.flag = AV_PACKET_ES_DATA;
    pkthd.video_rotate_mode = rotate_mode;

    // ALOGI("video_frame: %p, packet_size: %d", video_frame, packet_size);
    if (write(p->fd, (uint8_t *)&pkthd, sizeof(AvPktHd)) !=
        sizeof(AvPktHd)) {
        ALOGE("Write AvPktHd fail\n");
        return -1;
    }

    int ret = write(p->fd, video_frame, packet_size);
    if(ret != (int)packet_size)
    {
        ALOGE("Write video_frame error fail (%d/%d)\n", ret, (int)packet_size);
        float tmp = 0;
        ioctl(p->fd, VIDDEC_FLUSH, &tmp);
        return -1;
    }
    return 0;
}

static void mjpg_decoder_flush(void *phandle)
{
    struct mjpg_decoder *p = (struct mjpg_decoder *)phandle;
    float tmp = 0;
    ioctl(p->fd, VIDDEC_FLUSH, &tmp);
}

static void mjpg_decoder_destroy(void *phandle)
{
    struct mjpg_decoder *p = (struct mjpg_decoder *)phandle;
    set_aspect_mode(DIS_TV_AUTO, DIS_PILLBOX);
    if (!p)
        return;

    if (p->fd > 0) {
        close(p->fd);
    }
    free(p);
}

/* This callback function runs once per frame. Use it to perform any
 * quick processing you need, or have it put the frame into your application's
 * input queue. If this function takes too long, you'll start losing frames.
 */
/* 初始化帧队列 */
static int frame_queue_choose_slot_count(size_t max_frame_size)
{
    size_t slots;

    if (max_frame_size == 0)
        return FRAME_QUEUE_MIN_SIZE;

    slots = FRAME_QUEUE_MEMORY_BUDGET / max_frame_size;
    if (slots < FRAME_QUEUE_MIN_SIZE)
        slots = FRAME_QUEUE_MIN_SIZE;
    if (slots > FRAME_QUEUE_MAX_SIZE)
        slots = FRAME_QUEUE_MAX_SIZE;

    return (int)slots;
}

static int frame_queue_init(size_t max_frame_size)
{
    if (frame_queue) {
        return 0;  /* 已经初始化 */
    }

    frame_queue = malloc(sizeof(struct frame_queue));
    if (!frame_queue) {
        printf("Failed to allocate frame queue memory\n");
        return -1;
    }

    memset(frame_queue, 0, sizeof(struct frame_queue));
    frame_queue->max_frame_size = max_frame_size;
    frame_queue->slot_count = frame_queue_choose_slot_count(max_frame_size);
    frame_queue->running = true;

    frame_queue->frames = calloc(frame_queue->slot_count, sizeof(struct queued_frame));
    if (!frame_queue->frames) {
        printf("Failed to allocate frame queue slots\n");
        free(frame_queue);
        frame_queue = NULL;
        return -1;
    }

    /* Slot buffers are allocated lazily from actual compressed frame sizes. */
    for (int i = 0; i < frame_queue->slot_count; i++) {
        frame_queue->frames[i].state = FRAME_SLOT_FREE;
    }

    pthread_mutex_init(&frame_queue->mutex, NULL);
    pthread_cond_init(&frame_queue->cond, NULL);

    printf("Frame queue initialized: size=%d, max_frame=%lu bytes, budget=%lu bytes, lazy=1\n",
           frame_queue->slot_count, max_frame_size,
           (unsigned long)FRAME_QUEUE_MEMORY_BUDGET);
    return 0;
}

/* 销毁帧队列 */
static void frame_queue_destroy(void)
{
    if (!frame_queue) {
        return;
    }

    frame_queue->running = false;
    pthread_cond_broadcast(&frame_queue->cond);  /* 唤醒等待的线程 */

    pthread_mutex_lock(&frame_queue->mutex);

    /* 释放所有buffer */
    for (int i = 0; i < frame_queue->slot_count; i++) {
        if (frame_queue->frames[i].data) {
            free(frame_queue->frames[i].data);
            frame_queue->frames[i].data = NULL;
        }
    }
    free(frame_queue->frames);
    frame_queue->frames = NULL;
    
    pthread_mutex_unlock(&frame_queue->mutex);
    
    pthread_mutex_destroy(&frame_queue->mutex);
    pthread_cond_destroy(&frame_queue->cond);
    
    free(frame_queue);
    frame_queue = NULL;
}

static bool frame_sequence_before(uint32_t a, uint32_t b)
{
    return (int32_t)(a - b) < 0;
}

/* 将帧添加到队列（在uvc_cb中调用，必须快速返回） */
static int frame_queue_enqueue(uvc_frame_t *frame)
{
    struct queued_frame *qf = NULL;
    uint8_t *new_data;
    size_t new_capacity;
    size_t growth;
    int free_idx = -1;
    int oldest_ready_idx = -1;
    uint32_t oldest_sequence = 0;

    if (!frame_queue || !frame_queue->running) {
        return -1;
    }

    if (!frame->data || frame->data_bytes == 0 ||
        frame->data_bytes > FRAME_QUEUE_FRAME_MAX_BYTES) {
        return -1;
    }

    pthread_mutex_lock(&frame_queue->mutex);

    for (int i = 0; i < frame_queue->slot_count; i++) {
        struct queued_frame *slot = &frame_queue->frames[i];

        if (slot->state == FRAME_SLOT_FREE) {
            free_idx = i;
            break;
        }

        if (slot->state == FRAME_SLOT_READY &&
            (oldest_ready_idx < 0 || frame_sequence_before(slot->sequence, oldest_sequence))) {
            oldest_ready_idx = i;
            oldest_sequence = slot->sequence;
        }
    }

    if (free_idx >= 0) {
        qf = &frame_queue->frames[free_idx];
    } else if (oldest_ready_idx >= 0) {
        qf = &frame_queue->frames[oldest_ready_idx];
        qf->state = FRAME_SLOT_FREE;
        if (frame_queue->ready_count > 0)
            frame_queue->ready_count--;
    } else {
        pthread_mutex_unlock(&frame_queue->mutex);
        return -1;
    }

    if (frame->data_bytes > qf->data_capacity) {
        if (frame->data_bytes > SIZE_MAX - (FRAME_QUEUE_CACHE_ALIGNMENT - 1U)) {
            pthread_mutex_unlock(&frame_queue->mutex);
            return -1;
        }

        new_capacity = (frame->data_bytes + FRAME_QUEUE_CACHE_ALIGNMENT - 1U) &
                       ~(FRAME_QUEUE_CACHE_ALIGNMENT - 1U);
        growth = new_capacity - qf->data_capacity;
        if (frame_queue->allocated_bytes >= FRAME_QUEUE_MEMORY_BUDGET ||
            growth > FRAME_QUEUE_MEMORY_BUDGET - frame_queue->allocated_bytes) {
            frame_queue->allocation_failures++;
            if (frame_queue->allocation_failures <= 5) {
                printf("Frame queue budget exceeded: frame=%lu allocated=%lu budget=%lu\n",
                       (unsigned long)frame->data_bytes,
                       (unsigned long)frame_queue->allocated_bytes,
                       (unsigned long)FRAME_QUEUE_MEMORY_BUDGET);
            }
            pthread_mutex_unlock(&frame_queue->mutex);
            return -1;
        }

        /* The decoder cache operation rounds to complete 32-byte lines. Give
         * every slot exclusive ownership of those lines, including the tail. */
        new_data = memalign(FRAME_QUEUE_CACHE_ALIGNMENT, new_capacity);
        if (!new_data) {
            frame_queue->allocation_failures++;
            if (frame_queue->allocation_failures <= 5) {
                printf("Frame queue allocation failed: frame=%lu capacity=%lu allocated=%lu\n",
                       (unsigned long)frame->data_bytes,
                       (unsigned long)qf->data_capacity,
                       (unsigned long)frame_queue->allocated_bytes);
            }
            pthread_mutex_unlock(&frame_queue->mutex);
            return -1;
        }

        free(qf->data);
        qf->data = new_data;
        qf->data_capacity = new_capacity;
        frame_queue->allocated_bytes += growth;
        if (frame->data_bytes > frame_queue->max_frame_size)
            frame_queue->max_frame_size = frame->data_bytes;
    }

    /* 快速复制帧数据 */
    memcpy(qf->data, frame->data, frame->data_bytes);
    qf->data_bytes = frame->data_bytes;
    qf->format = frame->frame_format;
    qf->width = frame->width;
    qf->height = frame->height;
    qf->sequence = frame->sequence;
    qf->capture_time_finished = frame->capture_time_finished;
    qf->state = FRAME_SLOT_READY;

    frame_queue->latest_sequence = frame->sequence;
    frame_queue->ready_count++;

    /* 通知工作线程 */
    pthread_cond_signal(&frame_queue->cond);
    pthread_mutex_unlock(&frame_queue->mutex);

    return 0;
}

/* 从队列取出帧（在工作线程中调用） */
static struct queued_frame *frame_queue_dequeue(void)
{
    struct queued_frame *qf = NULL;
    int oldest_ready_idx = -1;
    uint32_t oldest_sequence = 0;

    if (!frame_queue || !frame_queue->running) {
        return NULL;
    }

    pthread_mutex_lock(&frame_queue->mutex);

    /* 等待队列中有数据 */
    while (frame_queue->running && frame_queue->ready_count == 0) {
        pthread_cond_wait(&frame_queue->cond, &frame_queue->mutex);
    }

    if (!frame_queue->running) {
        pthread_mutex_unlock(&frame_queue->mutex);
        return NULL;
    }

    for (int i = 0; i < frame_queue->slot_count; i++) {
        struct queued_frame *slot = &frame_queue->frames[i];

        if (slot->state == FRAME_SLOT_READY &&
            (oldest_ready_idx < 0 || frame_sequence_before(slot->sequence, oldest_sequence))) {
            oldest_ready_idx = i;
            oldest_sequence = slot->sequence;
        }
    }

    if (oldest_ready_idx >= 0) {
        qf = &frame_queue->frames[oldest_ready_idx];
        qf->state = FRAME_SLOT_IN_USE;
        if (frame_queue->ready_count > 0)
            frame_queue->ready_count--;
    }

    pthread_mutex_unlock(&frame_queue->mutex);

    return qf;
}

static void frame_queue_release(struct queued_frame *qf)
{
    if (!frame_queue || !qf)
        return;

    pthread_mutex_lock(&frame_queue->mutex);

    if (qf->state == FRAME_SLOT_IN_USE) {
        qf->data_bytes = 0;
        qf->state = FRAME_SLOT_FREE;
    }

    pthread_mutex_unlock(&frame_queue->mutex);
}

/* 获取队列中最新帧的 sequence（用于 still image API 判断） */
static uint32_t frame_queue_get_latest_sequence(void)
{
    uint32_t sequence = 0;
    
    if (!frame_queue || !frame_queue->running) {
        return 0;
    }
    
    pthread_mutex_lock(&frame_queue->mutex);
    
    sequence = frame_queue->latest_sequence;
    
    pthread_mutex_unlock(&frame_queue->mutex);
    
    return sequence;
}

/* 保存拍照图片的辅助函数 */
static int save_capture_image(struct queued_frame *qf, const char *save_path)
{
    FILE *fp = NULL;
    char filename[256];
    const char *ext = NULL;
    int ret = -1;
    
    /* 根据格式确定扩展名 */
    switch (qf->format) {
        case UVC_FRAME_FORMAT_MJPEG:
            ext = ".jpg";
            break;
        case UVC_FRAME_FORMAT_YUYV:
            ext = ".yuv";
            break;
        case UVC_FRAME_FORMAT_H264:
            ext = ".h264";
            break;
        default:
            ext = ".bin";
            break;
    }
    
    /* 生成文件名 */
    snprintf(filename, sizeof(filename), "%s/image_%d%s",
             save_path, g_uvc.capture_index++, ext);
    
    /* 保存文件 */
    fp = fopen(filename, "wb");
    if (!fp) {
        printf("Error: Failed to open file %s\n", filename);
        return -1;
    }

    if (fwrite(qf->data, 1, qf->data_bytes, fp) != qf->data_bytes) {
        printf("Error: Failed to write file %s\n", filename);
    } else {
        printf("Image saved: %s (size: %lu bytes)\n", filename, qf->data_bytes);
        ret = 0;
    }

    fclose(fp);
    return ret;
}

/* 处理拍照请求的统一函数 */
static bool process_capture_request(struct queued_frame *qf, bool use_still_api, uint32_t trigger_sequence)
{
    bool should_capture = false;
    char *save_path_copy = NULL;
    
    pthread_mutex_lock(&capture_req_mutex);
    if (capture_req.active) {
        if (use_still_api) {
            /* 使用 still image API：只捕获 trigger 之后的新帧 */
            /* 注意：sequence 可能会回绕，所以使用 > 而不是 >= */
            /* 但如果 trigger_sequence 为 0，说明是第一次，直接捕获 */
            if (trigger_sequence == 0 || qf->sequence > trigger_sequence) {
                should_capture = true;
                capture_req.active = false;  /* 只拍一张 */
            }
        } else {
            /* 普通模式：立即拍照（第一个到达的帧） */
            should_capture = true;
            capture_req.active = false;
        }
    }
    
    if (should_capture) {
        save_path_copy = capture_req.save_path;
        capture_req.save_path = NULL;  /* 清空指针，避免重复释放 */
    }
    pthread_mutex_unlock(&capture_req_mutex);

    /* 在 mutex 外执行文件 I/O 操作，避免长时间持有锁 */
    if (should_capture && save_path_copy) {
        int result = save_capture_image(qf, save_path_copy);
        free(save_path_copy);

        pthread_mutex_lock(&capture_req_mutex);
        capture_req.completed = true;
        capture_req.result = result;
        pthread_cond_broadcast(&capture_req_cond);
        pthread_mutex_unlock(&capture_req_mutex);
    } else if (should_capture) {
        pthread_mutex_lock(&capture_req_mutex);
        capture_req.completed = true;
        capture_req.result = -1;
        pthread_cond_broadcast(&capture_req_cond);
        pthread_mutex_unlock(&capture_req_mutex);
    }
    
    return should_capture;
}

/* 根据格式获取文件扩展名 */
static const char *get_format_extension(enum uvc_frame_format format)
{
    switch (format) {
        case UVC_FRAME_FORMAT_MJPEG:
            return ".jpg";
        case UVC_FRAME_FORMAT_YUYV:
            return ".yuv";
        case UVC_FRAME_FORMAT_H264:
            return ".h264";
        default:
            return ".bin";
    }
}

static void uvc_demo_join_path(char *out, size_t out_size,
                               const char *base, const char *name)
{
    size_t len;

    if (!out || out_size == 0)
        return;

    if (!base || base[0] == '\0') {
        snprintf(out, out_size, "%s", name);
        return;
    }

    len = strlen(base);
    if (base[len - 1] == '/')
        snprintf(out, out_size, "%s%s", base, name);
    else
        snprintf(out, out_size, "%s/%s", base, name);
}

static int uvc_demo_next_video_index(const char *path)
{
    struct dirent *entry;
    DIR *dir;
    int max_index = -1;

    dir = opendir(path);
    if (!dir) {
        printf("Error: Failed to open recording directory %s: %s\n",
               path, strerror(errno));
        return -1;
    }

    while ((entry = readdir(dir)) != NULL) {
        const char *number;
        char *end;
        unsigned long index;

        if (strncmp(entry->d_name, "video_", 6) != 0)
            continue;

        number = entry->d_name + 6;
        if (!isdigit((unsigned char)*number))
            continue;

        errno = 0;
        index = strtoul(number, &end, 10);
        if (errno != 0 || index > INT_MAX)
            continue;
        if (*end != '\0' && *end != '.')
            continue;
        if ((int)index > max_index)
            max_index = (int)index;
    }

    closedir(dir);
    if (max_index == INT_MAX) {
        printf("Error: No available video file index in %s\n", path);
        return -1;
    }

    return max_index + 1;
}

static void process_autosave_frame(struct queued_frame *qf)
{
    char path[UVC_AUTOSAVE_PATH_LEN];
    char name[64];
    char filename[UVC_AUTOSAVE_PATH_LEN + 64];
    bool enabled;
    unsigned interval;
    int index = 0;
    int fd;

    pthread_mutex_lock(&g_uvc.lock);
    enabled = g_uvc.autosave_enabled;
    interval = g_uvc.autosave_interval ? g_uvc.autosave_interval :
               UVC_AUTOSAVE_DEFAULT_INTERVAL;
    if (enabled && qf->sequence % interval == 0) {
        index = g_uvc.autosave_index++;
        strncpy(path, g_uvc.autosave_path, sizeof(path));
        path[sizeof(path) - 1] = '\0';
    } else {
        enabled = false;
    }
    pthread_mutex_unlock(&g_uvc.lock);

    if (!enabled)
        return;

    snprintf(name, sizeof(name), "image-%3.3d%s", index,
             get_format_extension(qf->format));
    uvc_demo_join_path(filename, sizeof(filename), path, name);

    fd = open(filename, O_RDWR | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) {
        printf("Failed to open autosave file %s: %s\n", filename, strerror(errno));
        return;
    }

    if (write(fd, qf->data, qf->data_bytes) != (ssize_t)qf->data_bytes) {
        printf("Failed to write autosave file %s: %s\n", filename, strerror(errno));
    } else {
        printf("\tcamera autosaved: %s (size: %lu KBytes)\n",
               filename, qf->data_bytes / 1024);
    }

    close(fd);
}

static size_t mjpeg_complete_size(const uint8_t *data, size_t size);

#ifdef CONFIG_CMDS_LIBUVC_MJPEG_MP4_RECORD
static void yuyv_jpeg_encoder_close(struct yuyv_jpeg_encoder *encoder)
{
    if (!encoder)
        return;

    if (encoder->started && encoder->fd >= 0)
        ioctl(encoder->fd, VIDENC_STOP, 0);
    if (encoder->fd >= 0)
        close(encoder->fd);

    free(encoder->output);
    free(encoder->plane_v);
    free(encoder->plane_u);
    free(encoder->plane_y);
    memset(encoder, 0, sizeof(*encoder));
    encoder->fd = -1;
}

static int yuyv_jpeg_encoder_open(struct yuyv_jpeg_encoder *encoder,
                                  int width, int height,
                                  size_t max_frame_size)
{
    videnc_param_t param = {0};
    size_t raw_size;

    if (!encoder || width <= 0 || height <= 0 || (width & 1) != 0)
        return -1;
    if ((size_t)width > SIZE_MAX / (size_t)height / 2U)
        return -1;

    memset(encoder, 0, sizeof(*encoder));
    encoder->fd = -1;
    encoder->width = width;
    encoder->height = height;
    encoder->y_stride = ((size_t)width + 15U) & ~15U;
    encoder->c_stride = encoder->y_stride / 2U;
    if (encoder->y_stride > SIZE_MAX / (size_t)height ||
        encoder->c_stride > SIZE_MAX / (size_t)height)
        goto fail;
    encoder->plane_y_size = encoder->y_stride * (size_t)height;
    encoder->plane_c_size = encoder->c_stride * (size_t)height;
    raw_size = (size_t)width * (size_t)height * 2U;
    encoder->output_size = max_frame_size > raw_size ? max_frame_size : raw_size;
    if (encoder->output_size > SIZE_MAX - RECORD_MP4_VIDEO_BUFFER_PADDING)
        goto fail;
    encoder->output_size += RECORD_MP4_VIDEO_BUFFER_PADDING;
    if (encoder->output_size < RECORD_JPEG_OUTPUT_BUFFER_MIN)
        encoder->output_size = RECORD_JPEG_OUTPUT_BUFFER_MIN;
    if (encoder->plane_y_size > UINT32_MAX ||
        encoder->plane_c_size > UINT32_MAX ||
        encoder->output_size > UINT32_MAX)
        goto fail;

    encoder->plane_y = memalign(RECORD_ENCODER_BUFFER_ALIGNMENT,
                                encoder->plane_y_size);
    encoder->plane_u = memalign(RECORD_ENCODER_BUFFER_ALIGNMENT,
                                encoder->plane_c_size);
    encoder->plane_v = memalign(RECORD_ENCODER_BUFFER_ALIGNMENT,
                                encoder->plane_c_size);
    encoder->output = memalign(RECORD_ENCODER_BUFFER_ALIGNMENT,
                               encoder->output_size);
    if (!encoder->plane_y || !encoder->plane_u || !encoder->plane_v ||
        !encoder->output)
        goto fail;

    memset(encoder->plane_y, 0, encoder->plane_y_size);
    memset(encoder->plane_u, 0x80, encoder->plane_c_size);
    memset(encoder->plane_v, 0x80, encoder->plane_c_size);
    memset(encoder->output, 0, encoder->output_size);

    encoder->fd = open("/dev/jpeg_enc", O_RDWR);
    if (encoder->fd < 0) {
        printf("Error: Failed to open /dev/jpeg_enc: %s\n", strerror(errno));
        goto fail;
    }

    param.jpegenc_param.width = width;
    param.jpegenc_param.height = height;
    param.jpegenc_param.src_format = JPEG_ENC_SRC_FMT_422;
    param.jpegenc_param.mapping_mode = JPEG_ENC_SRC_TILE_YUV_PLANNER;
    param.jpegenc_param.quant_type = JPEG_ENC_QUALITY_TYPE_NORMAL;
    param.jpegenc_param.b_src_from_hw = 0;
    param.jpegenc_param.pitch = (int)encoder->y_stride;
    if (ioctl(encoder->fd, VIDENC_START, &param) < 0) {
        printf("Error: VIDENC_START JPEG failed: %s\n", strerror(errno));
        goto fail;
    }
    encoder->started = true;

    printf("YUYV JPEG encoder initialized: %dx%d y_stride=%lu "
           "input=%lu output=%lu bytes\n",
           width, height, (unsigned long)encoder->y_stride,
           (unsigned long)(encoder->plane_y_size +
                           encoder->plane_c_size * 2U),
           (unsigned long)encoder->output_size);
    return 0;

fail:
    yuyv_jpeg_encoder_close(encoder);
    return -1;
}

static int yuyv_jpeg_encode(struct yuyv_jpeg_encoder *encoder,
                            const uint8_t *yuyv, size_t yuyv_size,
                            const uint8_t **jpeg, size_t *jpeg_size)
{
    struct videnc_buf_info buffer = {0};
    size_t expected_size;
    int row;

    if (!encoder || !encoder->started || encoder->fd < 0 || !yuyv ||
        !jpeg || !jpeg_size)
        return -1;

    expected_size = (size_t)encoder->width * (size_t)encoder->height * 2U;
    if (yuyv_size != expected_size)
        return -1;

    for (row = 0; row < encoder->height; row++) {
        const uint8_t *src = yuyv + (size_t)row * (size_t)encoder->width * 2U;
        uint8_t *dst_y = encoder->plane_y + (size_t)row * encoder->y_stride;
        uint8_t *dst_u = encoder->plane_u + (size_t)row * encoder->c_stride;
        uint8_t *dst_v = encoder->plane_v + (size_t)row * encoder->c_stride;
        int col;

        for (col = 0; col < encoder->width; col += 2) {
            dst_y[col] = src[0];
            dst_u[col / 2] = src[1];
            dst_y[col + 1] = src[2];
            dst_v[col / 2] = src[3];
            src += 4;
        }
    }

    cache_flush(encoder->plane_y, (uint32_t)encoder->plane_y_size);
    cache_flush(encoder->plane_u, (uint32_t)encoder->plane_c_size);
    cache_flush(encoder->plane_v, (uint32_t)encoder->plane_c_size);

    buffer.input_buf_y_addr = (uint32_t)(uintptr_t)encoder->plane_y;
    buffer.input_buf_u_addr = (uint32_t)(uintptr_t)encoder->plane_u;
    buffer.input_buf_v_addr = (uint32_t)(uintptr_t)encoder->plane_v;
    buffer.output_buf_addr = (uint32_t)(uintptr_t)encoder->output;
    buffer.output_buf_size = (uint32_t)encoder->output_size;
    if (ioctl(encoder->fd, VIDENC_ENC_FRAME, &buffer) < 0) {
        printf("Error: VIDENC_ENC_FRAME JPEG failed: %s\n", strerror(errno));
        return -1;
    }
    if (buffer.output_stream_len == 0 ||
        buffer.output_stream_len > encoder->output_size) {
        printf("Error: Invalid JPEG encoder output size %lu/%lu\n",
               (unsigned long)buffer.output_stream_len,
               (unsigned long)encoder->output_size);
        return -1;
    }

    *jpeg_size = mjpeg_complete_size(encoder->output,
                                     buffer.output_stream_len);
    if (*jpeg_size == 0) {
        printf("Error: JPEG encoder returned an incomplete JPEG frame, size=%lu\n",
               (unsigned long)buffer.output_stream_len);
        return -1;
    }

    *jpeg = encoder->output;
    return 0;
}
#endif

struct record_close_info {
    char *save_path;
    char *filename;
    FILE *file;
#ifdef CONFIG_CMDS_LIBUVC_MJPEG_MP4_RECORD
    ffmux_handle *mux;
    struct yuyv_jpeg_encoder jpeg_encoder;
#endif
    uint32_t frame_count;
    uint32_t skipped_frames;
    uint32_t write_failures;
    uint32_t encode_failures;
    uint32_t duration_ms;
    bool mux_failed;
};

static int record_request_finish(bool require_active, bool report)
{
    struct record_close_info info = {0};
    bool has_resources;
    uint32_t start_generation;
    int close_ret = 0;

#ifdef CONFIG_CMDS_LIBUVC_MJPEG_MP4_RECORD
    info.jpeg_encoder.fd = -1;
#endif

    pthread_mutex_lock(&record_req_mutex);
    if (record_req.state == RECORD_STATE_STARTING) {
        start_generation = record_req.start_generation;
        record_req.start_cancelled = true;
        while (record_req.state == RECORD_STATE_STARTING &&
               record_req.start_generation == start_generation)
            pthread_cond_wait(&record_req_cond, &record_req_mutex);

        pthread_mutex_unlock(&record_req_mutex);
        if (report)
            printf("Recording start cancelled\n");
        return 0;
    }

    while (record_req.state == RECORD_STATE_STOPPING)
        pthread_cond_wait(&record_req_cond, &record_req_mutex);

    if (require_active && record_req.state != RECORD_STATE_ACTIVE) {
        pthread_mutex_unlock(&record_req_mutex);
        return -1;
    }

    has_resources = record_req.state == RECORD_STATE_ACTIVE || record_req.file ||
                    record_req.filename || record_req.save_path;
#ifdef CONFIG_CMDS_LIBUVC_MJPEG_MP4_RECORD
    has_resources = has_resources || record_req.mux;
#endif
    if (!has_resources) {
        pthread_mutex_unlock(&record_req_mutex);
        return 0;
    }

    record_req.state = RECORD_STATE_STOPPING;

    info.save_path = record_req.save_path;
    info.filename = record_req.filename;
    info.file = record_req.file;
#ifdef CONFIG_CMDS_LIBUVC_MJPEG_MP4_RECORD
    info.mux = record_req.mux;
    record_req.mux = NULL;
    info.jpeg_encoder = record_req.jpeg_encoder;
    memset(&record_req.jpeg_encoder, 0, sizeof(record_req.jpeg_encoder));
    record_req.jpeg_encoder.fd = -1;
#endif
    info.frame_count = record_req.frame_count;
    info.skipped_frames = record_req.skipped_frames;
    info.write_failures = record_req.write_failures;
    info.encode_failures = record_req.encode_failures;
    info.duration_ms = record_req.last_pts_ms;
    info.mux_failed = record_req.mux_failed;

    record_req.save_path = NULL;
    record_req.filename = NULL;
    record_req.file = NULL;
    record_req.backend = RECORD_BACKEND_NONE;
    record_req.format = UVC_FRAME_FORMAT_UNKNOWN;
    record_req.frame_count = 0;
    record_req.flush_count = 0;
    record_req.skipped_frames = 0;
    record_req.write_failures = 0;
    record_req.encode_failures = 0;
    record_req.first_sequence = 0;
    record_req.last_pts_ms = 0;
    record_req.first_capture_time_ms = 0;
    record_req.have_first_sequence = false;
    record_req.have_first_capture_time = false;
    record_req.mux_failed = false;
    record_req.fps = 0;
    pthread_mutex_unlock(&record_req_mutex);

#ifdef CONFIG_CMDS_LIBUVC_MJPEG_MP4_RECORD
    yuyv_jpeg_encoder_close(&info.jpeg_encoder);
    if (info.mux && ffmux_close(info.mux) < 0)
        close_ret = -1;
#endif
    if (info.file && fclose(info.file) != 0)
        close_ret = -1;

    pthread_mutex_lock(&record_req_mutex);
    record_req.state = RECORD_STATE_IDLE;
    record_req.start_cancelled = false;
    pthread_cond_broadcast(&record_req_cond);
    pthread_mutex_unlock(&record_req_mutex);

    if (report && info.filename) {
        printf("Recording stopped: %s (frames=%lu duration_ms=%lu skipped=%lu "
               "encode_failures=%lu write_failures=%lu mux_failed=%d close=%d)\n",
               info.filename, (unsigned long)info.frame_count,
               (unsigned long)info.duration_ms,
               (unsigned long)info.skipped_frames,
               (unsigned long)info.encode_failures,
               (unsigned long)info.write_failures,
               info.mux_failed ? 1 : 0, close_ret);
    }

    free(info.filename);
    free(info.save_path);
    return close_ret;
}

/* 处理录制请求的函数 */
static void process_record_request(struct queued_frame *qf)
{
#ifdef CONFIG_CMDS_LIBUVC_MJPEG_MP4_RECORD
    const uint8_t *video_data = qf->data;
    size_t video_size = 0;

    if (qf->format == UVC_FRAME_FORMAT_MJPEG)
        video_size = mjpeg_complete_size(qf->data, qf->data_bytes);
    else if (qf->format == UVC_FRAME_FORMAT_H264)
        video_size = qf->data_bytes;
    else if (qf->format == UVC_FRAME_FORMAT_YUYV)
        video_size = qf->data_bytes;
#endif

    pthread_mutex_lock(&record_req_mutex);
    if (record_req.state != RECORD_STATE_ACTIVE) {
        pthread_mutex_unlock(&record_req_mutex);
        return;
    }

#ifdef CONFIG_CMDS_LIBUVC_MJPEG_MP4_RECORD
    if (record_req.backend == RECORD_BACKEND_MP4) {
        ffmux_packet packet;
        ffmux_status status;
        uint64_t capture_time_ms = 0;
        uint64_t elapsed_ms;
        uint32_t sequence_delta;
        uint32_t pts_ms;
        int status_ret;
        bool capture_time_valid;

        if (record_req.mux_failed) {
            record_req.skipped_frames++;
            pthread_mutex_unlock(&record_req_mutex);
            return;
        }

        if (!record_req.mux || qf->format != record_req.format ||
            video_size == 0) {
            record_req.skipped_frames++;
            pthread_mutex_unlock(&record_req_mutex);
            return;
        }

        if (qf->format == UVC_FRAME_FORMAT_YUYV) {
            if (yuyv_jpeg_encode(&record_req.jpeg_encoder,
                                 qf->data, qf->data_bytes,
                                 &video_data, &video_size) < 0) {
                record_req.encode_failures++;
                record_req.skipped_frames++;
                pthread_mutex_unlock(&record_req_mutex);
                return;
            }
        }
        if (video_size > INT_MAX) {
            record_req.skipped_frames++;
            pthread_mutex_unlock(&record_req_mutex);
            return;
        }

        if (!record_req.have_first_sequence) {
            record_req.first_sequence = qf->sequence;
            record_req.have_first_sequence = true;
            pts_ms = 0;
        } else {
            sequence_delta = qf->sequence - record_req.first_sequence;
            pts_ms = (uint32_t)((uint64_t)sequence_delta * 1000U /
                                (unsigned int)record_req.fps);
        }

        capture_time_valid = qf->capture_time_finished.tv_sec >= 0 &&
                             qf->capture_time_finished.tv_nsec >= 0 &&
                             qf->capture_time_finished.tv_nsec < 1000000000L &&
                             (qf->capture_time_finished.tv_sec != 0 ||
                              qf->capture_time_finished.tv_nsec != 0);
        if (capture_time_valid) {
            capture_time_ms = (uint64_t)qf->capture_time_finished.tv_sec * 1000U +
                              (uint64_t)qf->capture_time_finished.tv_nsec / 1000000U;
            if (!record_req.have_first_capture_time) {
                record_req.first_capture_time_ms = capture_time_ms;
                record_req.have_first_capture_time = true;
                pts_ms = 0;
            } else if (capture_time_ms >= record_req.first_capture_time_ms) {
                elapsed_ms = capture_time_ms - record_req.first_capture_time_ms;
                pts_ms = elapsed_ms > UINT32_MAX ? UINT32_MAX : (uint32_t)elapsed_ms;
            }
        }

        if (record_req.frame_count > 0 && pts_ms <= record_req.last_pts_ms &&
            record_req.last_pts_ms < UINT32_MAX)
            pts_ms = record_req.last_pts_ms + 1;

        packet.type = FFMUX_STREAM_VIDEO;
        packet.data = video_data;
        packet.size = (int)video_size;
        packet.pts_ms = pts_ms;
        if (ffmux_write_packet(record_req.mux, &packet) == 0) {
            record_req.frame_count++;
            record_req.last_pts_ms = pts_ms;
        } else {
            record_req.write_failures++;
            record_req.skipped_frames++;
            status_ret = ffmux_get_status(record_req.mux, &status);
            if (status_ret < 0 || !status.running) {
                record_req.mux_failed = true;
                printf("Error: ffmux stopped at frame sequence %lu status_ret=%d running=%d\n",
                       (unsigned long)qf->sequence, status_ret,
                       status_ret == 0 ? status.running : 0);
            } else if (record_req.write_failures <= 5 ||
                       record_req.write_failures % 100 == 0) {
                printf("Warning: ffmux dropped frame sequence %lu failures=%lu buffer=%lu/%lu mux_dropped=%llu\n",
                       (unsigned long)qf->sequence,
                       (unsigned long)record_req.write_failures,
                       (unsigned long)status.video_buffer_used,
                       (unsigned long)status.video_buffer_size,
                       (unsigned long long)status.video_dropped);
            }
        }
    } else
#endif
    if (record_req.backend == RECORD_BACKEND_RAW && record_req.file) {
        size_t written = fwrite(qf->data, 1, qf->data_bytes, record_req.file);

        if (written == qf->data_bytes) {
            record_req.frame_count++;
            record_req.flush_count++;
            if (record_req.flush_count >= RECORD_FLUSH_INTERVAL) {
                if (fflush(record_req.file) != 0)
                    record_req.write_failures++;
                record_req.flush_count = 0;
            }
        } else {
            record_req.write_failures++;
            printf("Warning: Incomplete write to video file (%lu/%lu bytes)\n",
                   (unsigned long)written, (unsigned long)qf->data_bytes);
        }
    }

    pthread_mutex_unlock(&record_req_mutex);
}

static size_t mjpeg_complete_size(const uint8_t *data, size_t size)
{
    if (!data || size < 4)
        return 0;

    if (data[0] != 0xff || data[1] != 0xd8)
        return 0;

    for (size_t i = size - 2; i > 1; i--) {
        if (data[i] == 0xff && data[i + 1] == 0xd9)
            return i + 2;
    }

    return 0;
}

/* 帧处理工作线程：处理队列中的帧（解码、拍照、录制等耗时操作） */
static void *frame_worker_thread_func(void *arg)
{
    struct queued_frame *qf = NULL;

    printf("Frame worker thread started\n");

    while (frame_worker_running) {
        /* 从队列取出帧 */
        qf = frame_queue_dequeue();
        if (!qf)
            break;  /* 队列已停止 */

        /* 检查是否有拍照请求 */
        pthread_mutex_lock(&capture_req_mutex);
        bool need_capture = capture_req.active;
        bool use_still_api = capture_req.use_still_api;
        uint32_t trigger_sequence = capture_req.trigger_sequence;
        pthread_mutex_unlock(&capture_req_mutex);
        
        /* 检查是否有录制请求 */
        pthread_mutex_lock(&record_req_mutex);
        bool need_record = record_req.state == RECORD_STATE_ACTIVE;
        pthread_mutex_unlock(&record_req_mutex);

        /* 处理帧（耗时操作） */
        switch (qf->format) {
        case UVC_FRAME_FORMAT_H264:
            /* H264 处理 */

            /* 处理拍照请求 */
            if (need_capture) {
                process_capture_request(qf, use_still_api, trigger_sequence);
            }

            /* 处理录制请求 */
            if (need_record) {
                process_record_request(qf);
            }
            break;

        case UVC_FRAME_FORMAT_MJPEG:
            /* 硬件解码 */
            if (g_uvc.decode_hld) {
                size_t jpeg_size = mjpeg_complete_size(qf->data, qf->data_bytes);

                if (jpeg_size > 0) {
                    cache_flush(qf->data, jpeg_size);
                    mjpg_decode(g_uvc.decode_hld, qf->data, jpeg_size, 0);
                }
            }

            /* 处理拍照请求 */
            if (need_capture) {
                process_capture_request(qf, use_still_api, trigger_sequence);
            }

            /* 处理录制请求 */
            if (need_record) {
                process_record_request(qf);
            }
            break;

        case UVC_FRAME_FORMAT_YUYV:
            /* UVC_COLOR_FORMAT_YUYV 与 UVC_FRAME_FORMAT_YUYV 相同值 */

            /* 处理拍照请求 */
            if (need_capture) {
                size_t expected_bytes = (size_t)qf->width * qf->height * 2;

                if (qf->data_bytes != expected_bytes) {
                    printf("uvc: skip incomplete YUYV capture frame got=%lu/%lu seq=%lu\n",
                           (unsigned long)qf->data_bytes,
                           (unsigned long)expected_bytes,
                           (unsigned long)qf->sequence);
                } else {
                    process_capture_request(qf, use_still_api, trigger_sequence);
                }
            }

            /* 处理录制请求 */
            if (need_record) {
                process_record_request(qf);
            }
            break;
            
        default:
            /* 未知格式，忽略 */
            break;
        }

        process_autosave_frame(qf);

        /* 定期打印统计信息 */
        if (qf->sequence % 100 == 0) {
            printf(" * Process frame #%lu (size: %lu, queue: %d)\n",
                   (unsigned long)qf->sequence, qf->data_bytes,
                   frame_queue ? frame_queue->ready_count : 0);
        }

        frame_queue_release(qf);
    }

    printf("Frame worker thread exited\n");
    return NULL;
}

/* 启动帧处理工作线程 */
static int frame_worker_start(void)
{
    if (frame_worker_running) {
        return 0;  /* 已经启动 */
    }

    frame_worker_running = true;
    int ret = pthread_create(&frame_worker_thread, NULL, frame_worker_thread_func, NULL);
    if (ret != 0) {
        printf("Failed to create frame worker thread (err: %d)\n", ret);
        frame_worker_running = false;
        return -1;
    }

    return 0;
}

/* 停止帧处理工作线程 */
static void frame_worker_stop(void)
{
    if (!frame_worker_running) {
        return;
    }

    frame_worker_running = false;

    /* 唤醒工作线程 */
    if (frame_queue) {
        pthread_mutex_lock(&frame_queue->mutex);
        frame_queue->running = false;
        pthread_mutex_unlock(&frame_queue->mutex);
        pthread_cond_broadcast(&frame_queue->cond);
    }

    /* 等待线程退出 */
    if (frame_worker_thread) {
        pthread_join(frame_worker_thread, NULL);
        frame_worker_thread = 0;
    }
}

/* 从队列中获取最新帧（用于拍照功能） */
/* UVC回调函数：快速将帧加入队列 */
static void uvc_cb(uvc_frame_t *frame, void *ptr)
{
    /* 快速将帧加入队列（异步处理：解码、录制、拍照都从队列获取） */
    if (frame_queue && frame_queue->running) {
        frame_queue_enqueue(frame);
    }
}

/* 打印USB摄像头支持的所有格式和分辨率 */
static int usb_cam_list_formats(int argc, char **argv)
{
    uvc_context_t *list_ctx = NULL;
    uvc_device_t *list_dev = NULL;
    uvc_device_handle_t *list_devh = NULL;
    uvc_error_t res;
    struct libusb_context *shared_usb_ctx = NULL;

    /* 尝试获取 libuac 的 libusb context */
    shared_usb_ctx = libuac_get_context();
    if (shared_usb_ctx) {
        printf("Using shared libusb context from libuac (ctx=%p)\n", shared_usb_ctx);
    }

    /* 初始化UVC上下文 */
    res = uvc_init(&list_ctx, shared_usb_ctx);
    if (res < 0) {
        uvc_perror(res, "uvc_init");
        return res;
    }

    /* 查找第一个UVC设备 */
    res = uvc_find_device(list_ctx, &list_dev, 0, 0, NULL);
    if (res < 0) {
        uvc_perror(res, "uvc_find_device");
        uvc_exit(list_ctx);
        return res;
    }

    /* 打开设备 */
    res = uvc_open(list_dev, &list_devh);
    if (res < 0) {
        uvc_perror(res, "uvc_open");
        uvc_unref_device(list_dev);
        uvc_exit(list_ctx);
        return res;
    }

    printf("\n========== USB Camera Supported Formats & Resolutions ==========\n\n");

    /* 遍历所有格式描述符 */
    const uvc_format_desc_t *format_desc = uvc_get_format_descs(list_devh);
    int format_idx = 0;

    if (!format_desc) {
        printf("No supported formats found\n");
        printf("\n========== libuvc parsed descriptor dump ==========\n");
        uvc_print_diag(list_devh, stderr);
        printf("========== raw USB descriptor dump ==========\n");
        usb_cam_dump_libusb_config(list_devh);
        printf("==================================================\n\n");
        uvc_close(list_devh);
        uvc_unref_device(list_dev);
        uvc_exit(list_ctx);
        return 0;
    }

    while (format_desc) {
        enum uvc_frame_format frame_format;
        const char *format_name;

        /* 根据格式类型确定frame_format和名称 */
        switch (format_desc->bDescriptorSubtype) {
        case UVC_VS_FORMAT_MJPEG:
            frame_format = UVC_COLOR_FORMAT_MJPEG;
            format_name = "MJPEG";
            break;
        case UVC_VS_FORMAT_FRAME_BASED:
            frame_format = UVC_FRAME_FORMAT_H264;
            format_name = "H264";
            break;
        case UVC_VS_FORMAT_UNCOMPRESSED:
            frame_format = UVC_FRAME_FORMAT_YUYV;
            format_name = "YUYV";
            break;
        default:
            format_desc = format_desc->next;
            continue;
        }

        printf("Format #%d: %s (%4s)\n", format_idx++, format_name, format_desc->fourccFormat);
        printf("  Format index: %d (for start command format_type)\n", (int)frame_format);

        /* 遍历该格式下的所有帧描述符（分辨率）并计数 */
        const uvc_frame_desc_t *frame_desc = format_desc->frame_descs;
        int frame_idx = 0;
        int actual_frame_count = 0;

        while (frame_desc) {
            actual_frame_count++;
            frame_desc = frame_desc->next;
        }

        /* 重新遍历以打印分辨率信息 */
        frame_desc = format_desc->frame_descs;
        frame_idx = 0;
        printf("  Frame descriptors: %d\n", actual_frame_count);

        while (frame_desc) {
            printf("  Resolution #%d: %dx%d\n", frame_idx++, 
                   frame_desc->wWidth, frame_desc->wHeight);

            /* 打印支持的帧率 */
            if (frame_desc->intervals) {
                /* 离散帧率列表 */
                uint32_t *interval_ptr;
                printf("    Frame rates: ");
                int fps_count = 0;
                for (interval_ptr = frame_desc->intervals; *interval_ptr; ++interval_ptr) {
                    int fps = 10000000 / *interval_ptr;
                    if (fps_count > 0) printf(", ");
                    printf("%d", fps);
                    fps_count++;
                }
                printf(" fps\n");
            } else {
                /* 连续帧率范围 */
                int min_fps = 10000000 / frame_desc->dwMaxFrameInterval;
                int max_fps = 10000000 / frame_desc->dwMinFrameInterval;
                int default_fps = 10000000 / frame_desc->dwDefaultFrameInterval;
                printf("    Frame rate range: %d - %d fps (default: %d fps)\n", 
                       min_fps, max_fps, default_fps);
            }

            frame_desc = frame_desc->next;
        }

        printf("\n");
        format_desc = format_desc->next;
    }

    printf("==================================================\n");
    printf("Format types (uvc_frame_format enum):\n");
    printf("  %d = UVC_FRAME_FORMAT_YUYV (uncompressed)\n", UVC_FRAME_FORMAT_YUYV);
    printf("  %d = UVC_FRAME_FORMAT_MJPEG (Motion JPEG)\n", UVC_FRAME_FORMAT_MJPEG);
    printf("  %d = UVC_FRAME_FORMAT_H264 (H.264)\n", UVC_FRAME_FORMAT_H264);
    printf("  %d = UVC_FRAME_FORMAT_UYVY\n", UVC_FRAME_FORMAT_UYVY);
    printf("==================================================\n\n");

    /* 清理资源 */
    uvc_close(list_devh);
    uvc_unref_device(list_dev);
    uvc_exit(list_ctx);

    return 0;
}

static void uvc_demo_unregister_hotplug(void)
{
    struct libusb_context *usb_ctx = NULL;

    pthread_mutex_lock(&g_uvc.lock);
    if (!g_uvc.hotplug_registered) {
        pthread_mutex_unlock(&g_uvc.lock);
        return;
    }
    g_uvc.hotplug_registered = false;
    pthread_mutex_unlock(&g_uvc.lock);

    if (g_uvc.ctx)
        usb_ctx = uvc_get_libusb_ctx(g_uvc.ctx);

    libusb_hotplug_deregister_callback(usb_ctx, g_uvc.hotplug_handle);
    printf("uvc hotplug callback unregistered\n");
}

static void uvc_demo_schedule_hotplug_cleanup(void)
{
    BaseType_t ret;

    pthread_mutex_lock(&g_uvc.lock);
    if (g_uvc.cleanup_task || g_uvc.cleanup_in_progress) {
        pthread_mutex_unlock(&g_uvc.lock);
        return;
    }

    ret = xTaskCreate(uvc_demo_hotplug_cleanup_task,
                      (const char *)"uvc_hotplug_cleanup",
                      configTASK_STACK_DEPTH,
                      NULL,
                      portPRI_TASK_NORMAL,
                      &g_uvc.cleanup_task);
    if (ret != pdPASS) {
        g_uvc.cleanup_task = NULL;
        printf("Failed to create uvc hotplug cleanup task\n");
    }
    pthread_mutex_unlock(&g_uvc.lock);
}

static int uvc_demo_libusb_hotplug_cb(libusb_context *usb_ctx,
                                      libusb_device *usb_dev,
                                      libusb_hotplug_event event,
                                      void *user_data)
{
    uint8_t busnum = libusb_get_bus_number(usb_dev);
    uint8_t devaddr = libusb_get_device_address(usb_dev);
    bool matched;
    bool running;

    (void)usb_ctx;
    (void)user_data;

    pthread_mutex_lock(&g_uvc.lock);
    matched = (busnum == g_uvc.busnum && devaddr == g_uvc.devaddr);
    running = g_uvc.uvc_is_running;
    if (event == LIBUSB_HOTPLUG_EVENT_DEVICE_LEFT && matched && running) {
        g_uvc.device_removed = true;
        printf("uvc hotplug: camera removed bus=%u addr=%u\n", busnum, devaddr);
    }
    pthread_mutex_unlock(&g_uvc.lock);

    if (event == LIBUSB_HOTPLUG_EVENT_DEVICE_ARRIVED) {
        printf("uvc hotplug: device arrived bus=%u addr=%u\n", busnum, devaddr);
    } else if (event == LIBUSB_HOTPLUG_EVENT_DEVICE_LEFT && matched && running) {
        uvc_demo_schedule_hotplug_cleanup();
    }

    return 0;
}

static int uvc_demo_register_hotplug(void)
{
    struct libusb_context *usb_ctx = NULL;
    int ret;

    if (!g_uvc.ctx || !g_uvc.dev)
        return -1;

    if (!libusb_has_capability(LIBUSB_CAP_HAS_HOTPLUG)) {
        printf("libusb hotplug is not supported\n");
        return -1;
    }

    usb_ctx = uvc_get_libusb_ctx(g_uvc.ctx);
    g_uvc.busnum = uvc_get_bus_number(g_uvc.dev);
    g_uvc.devaddr = uvc_get_device_address(g_uvc.dev);

    ret = libusb_hotplug_register_callback(
        usb_ctx,
        LIBUSB_HOTPLUG_EVENT_DEVICE_ARRIVED |
            LIBUSB_HOTPLUG_EVENT_DEVICE_LEFT,
        0,
        LIBUSB_HOTPLUG_MATCH_ANY,
        LIBUSB_HOTPLUG_MATCH_ANY,
        LIBUSB_HOTPLUG_MATCH_ANY,
        uvc_demo_libusb_hotplug_cb,
        NULL,
        &g_uvc.hotplug_handle);
    if (ret != LIBUSB_SUCCESS) {
        printf("Failed to register uvc hotplug callback: %s\n",
               libusb_error_name(ret));
        return -1;
    }

    pthread_mutex_lock(&g_uvc.lock);
    g_uvc.hotplug_registered = true;
    pthread_mutex_unlock(&g_uvc.lock);

    printf("uvc hotplug callback registered bus=%u addr=%u\n",
           g_uvc.busnum, g_uvc.devaddr);
    return 0;
}

/*
 * Camera terminal bmControls: bit (selector - 1) set means the camera supports
 * that control (UVC 1.5 table 3-6), e.g. bit1 = Auto-Exposure Mode,
 * bit3 = Exposure Time (Absolute), bit4 = Exposure Time (Relative).
 */
static bool usb_cam_ct_has_control(uvc_device_handle_t *devh,
                                   enum uvc_ct_ctrl_selector selector)
{
    const uvc_input_terminal_t *ct;

    if (!devh)
        return false;
    ct = uvc_get_camera_terminal(devh);
    return ct && (ct->bmControls & (1ULL << (selector - 1)));
}

static bool usb_cam_check_ct_control(enum uvc_ct_ctrl_selector selector,
                                     const char *name)
{
    if (!g_uvc.devh) {
        printf("Camera not started, run \"uvc start\" first\n");
        return false;
    }
    if (!usb_cam_ct_has_control(g_uvc.devh, selector)) {
        printf("%s not supported by camera\n", name);
        return false;
    }
    return true;
}

#define USB_CAM_AE_MODE_AUTO              2
#define USB_CAM_AE_MODE_APERTURE_PRIORITY 8

/*
 * Enable auto exposure only when the camera declares the AE mode control.
 * GET_RES of the AE mode control returns a bitmap of the supported modes
 * (1 manual, 2 auto, 4 shutter priority, 8 aperture priority).
 */
static void usb_cam_enable_auto_exposure(uvc_device_handle_t *devh)
{
    uint8_t modes = 0;
    uint8_t mode = USB_CAM_AE_MODE_AUTO;
    uvc_error_t res;

    if (!usb_cam_ct_has_control(devh, UVC_CT_AE_MODE_CONTROL)) {
        puts("Auto exposure mode not supported by camera, skip");
        return;
    }

    res = uvc_get_ae_mode(devh, &modes, UVC_GET_RES);
    if (res == UVC_ERROR_TIMEOUT) {
        puts("Camera does not answer auto exposure control, skip");
        return;
    }
    if (res == UVC_SUCCESS) {
        if (modes & USB_CAM_AE_MODE_AUTO) {
            mode = USB_CAM_AE_MODE_AUTO;
        } else if (modes & USB_CAM_AE_MODE_APERTURE_PRIORITY) {
            mode = USB_CAM_AE_MODE_APERTURE_PRIORITY;
        } else {
            printf("No auto exposure mode in supported modes 0x%02x, skip\n", modes);
            return;
        }
    }

    printf("Enabling auto exposure (mode %u) ...\n", mode);
    res = uvc_set_ae_mode(devh, mode);
    if (res == UVC_ERROR_PIPE && mode == USB_CAM_AE_MODE_AUTO) {
        /* GET_RES unsupported and full AE rejected: try aperture priority */
        puts(" ... full AE not supported, trying aperture priority mode");
        mode = USB_CAM_AE_MODE_APERTURE_PRIORITY;
        res = uvc_set_ae_mode(devh, mode);
    }
    if (res < 0)
        uvc_perror(res, " ... uvc_set_ae_mode failed");
    else
        printf(" ... enabled auto exposure mode %u\n", mode);
}

static int libuvc_setup(int width, int height, int fps, enum uvc_frame_format frame_format)
{
    uvc_error_t res;
    struct libusb_context *shared_usb_ctx = NULL;

    /* 尝试获取 libuac 的 libusb context，实现共享 context
     * 这样可以避免 libuac 和 libuvc 使用不同的 context 导致的接口冲突
     */
    shared_usb_ctx = libuac_get_context();
    if (shared_usb_ctx) {
        printf("Using shared libusb context from libuac (ctx=%p)\n", shared_usb_ctx);
    } else {
        printf("libuac context not available, libuvc will create its own context\n");
    }

    /* Initialize a UVC service context.
     * 如果 libuac 已经初始化，使用它的 context；否则创建新的 context
     */
    res = uvc_init(&g_uvc.ctx, shared_usb_ctx);

    if (res < 0) {
        uvc_perror(res, "uvc_init");
        return res;
    }

    puts("UVC initialized");

    /* Locates the first attached UVC device, stores in dev */
    res = uvc_find_device(
        g_uvc.ctx, &g_uvc.dev, 0, 0,
        NULL); /* filter devices: vendor_id, product_id, "serial_num" */

    if (res < 0) {
        uvc_perror(res, "uvc_find_device"); /* no devices found */
    } else {
        puts("Device found");

        /* Try to open the device: requires exclusive access */
        res = uvc_open(g_uvc.dev, &g_uvc.devh);

        if (res < 0) {
            uvc_perror(res, "uvc_open"); /* unable to open device */
        } else {
            puts("Device opened");

            /* Print out a message containing all the information that libuvc
             * knows about the device */
            uvc_print_diag(g_uvc.devh, stderr);
            if (uvc_demo_register_hotplug() < 0) {
                res = UVC_ERROR_OTHER;
                goto __exit;
            }

            const uvc_format_desc_t *format_desc =
                uvc_get_format_descs(g_uvc.devh);
            if (!format_desc) {
                printf("No UVC format descriptor found\n");
                res = UVC_ERROR_NOT_FOUND;
                goto __exit;
            }
            const uvc_frame_desc_t *frame_desc =
                format_desc->frame_descs;
            /* 使用传入的参数，如果为0或UNKNOWN则使用默认值 */
            int actual_width = width;
            int actual_height = height;
            int actual_fps = fps;
            enum uvc_frame_format actual_frame_format = frame_format;

            /* 保存设备默认支持的格式信息，用于后续打印和回退 */
            int default_width = 1280;
            int default_height = 720;
            int default_fps = 30;
            enum uvc_frame_format default_frame_format;

            switch (format_desc->bDescriptorSubtype) {
            case UVC_VS_FORMAT_MJPEG:
                default_frame_format = UVC_COLOR_FORMAT_MJPEG;
                break;
            case UVC_VS_FORMAT_FRAME_BASED:
                default_frame_format = UVC_FRAME_FORMAT_H264;
                break;
            default:
                default_frame_format = UVC_FRAME_FORMAT_YUYV;
                break;
            }

            if (frame_desc) {
                default_width = frame_desc->wWidth;
                default_height = frame_desc->wHeight;
                default_fps = 10000000 /
                      frame_desc->dwDefaultFrameInterval;
            }

            printf("\nDevice default format: (%4s) %dx%d %dfps\n",
                   format_desc->fourccFormat, default_width, default_height, default_fps);

            /* 如果参数为0或UNKNOWN，使用默认值 */
            if (actual_width == 0 || actual_height == 0 || actual_fps == 0 || actual_frame_format == UVC_FRAME_FORMAT_UNKNOWN) {
                actual_width = default_width;
                actual_height = default_height;
                actual_fps = default_fps;
                actual_frame_format = default_frame_format;
            }

            /* 打印格式名称 */
            const char *format_name = "Unknown";
            if (actual_frame_format == UVC_FRAME_FORMAT_MJPEG || actual_frame_format == UVC_COLOR_FORMAT_MJPEG) {
                format_name = "MJPEG";
            } else if (actual_frame_format == UVC_FRAME_FORMAT_H264) {
                format_name = "H264";
            } else if (actual_frame_format == UVC_FRAME_FORMAT_YUYV || actual_frame_format == UVC_COLOR_FORMAT_YUYV) {
                format_name = "YUYV";
            }

            printf("\nRequested format: %s (%4s) %dx%d %dfps\n",
                   format_name, format_desc->fourccFormat, actual_width, actual_height, actual_fps);

            /* Try to negotiate stream profile with requested format */
            res = uvc_get_stream_ctrl_format_size(
                g_uvc.devh, &g_uvc.ctrl,
                actual_frame_format, actual_width, actual_height,
                actual_fps /* width, height, fps */
            );

            /* 如果请求的格式不支持，回退到设备默认格式 */
            if (res < 0) {
                printf("\tRequested format not supported, falling back to device default format\n");
                actual_width = default_width;
                actual_height = default_height;
                actual_fps = default_fps;
                actual_frame_format = default_frame_format;

                res = uvc_get_stream_ctrl_format_size(
                    g_uvc.devh, &g_uvc.ctrl,
                    actual_frame_format, actual_width, actual_height, actual_fps
                );

                if (res < 0) {
                    printf("\tFailed to negotiate even with default format: (%4s) %dx%d %dfps\n",
                            format_desc->fourccFormat, actual_width, actual_height, actual_fps);
                } else {
                    printf("\tUsing device default format: (%4s) %dx%d %dfps\n",
                            format_desc->fourccFormat, actual_width, actual_height, actual_fps);
                }
            } else {
                printf("\tSuccessfully negotiated requested format: (%4s) %dx%d %dfps\n",
                        format_desc->fourccFormat, actual_width, actual_height, actual_fps);
            }

            /* Print out the result */
            uvc_print_stream_ctrl(&g_uvc.ctrl, stderr);

            if (res < 0) {
                uvc_perror(res, "get_mode"); /* device doesn't provide a matching stream */
                goto __exit;
            }

            /* 保存当前流的分辨率 */
            const uvc_format_desc_t *current_format_desc = uvc_get_format_descs(g_uvc.devh);
            const uvc_frame_desc_t *current_frame_desc = NULL;

            g_uvc.current_width = actual_width;
            g_uvc.current_height = actual_height;
            while (current_format_desc &&
                   current_format_desc->bFormatIndex != g_uvc.ctrl.bFormatIndex)
                current_format_desc = current_format_desc->next;

            if (current_format_desc) {
                const uvc_frame_desc_t *fd = current_format_desc->frame_descs;
                while (fd) {
                    if (fd->bFrameIndex == g_uvc.ctrl.bFrameIndex) {
                        current_frame_desc = fd;
                        break;
                    }
                    fd = fd->next;
                }
                if (current_frame_desc) {
                    g_uvc.current_width = current_frame_desc->wWidth;
                    g_uvc.current_height = current_frame_desc->wHeight;
                }
            }

            g_uvc.current_fps = actual_fps;
            if (g_uvc.ctrl.dwFrameInterval > 0) {
                int negotiated_fps = (int)((10000000ULL +
                    g_uvc.ctrl.dwFrameInterval / 2) /
                    g_uvc.ctrl.dwFrameInterval);

                if (negotiated_fps > 0)
                    g_uvc.current_fps = negotiated_fps;
            }

            /* 保存当前流的格式 */
            g_uvc.current_format = actual_frame_format;

            if(actual_frame_format == UVC_FRAME_FORMAT_MJPEG) {
                /* 启动MJPG解码器 */
                /* 
                * init mjpg decoder
                * 配置fps为60, 是为了保证视频流畅性.
                * 因为部分摄像头帧数不稳定, 如果按照摄像头原有的帧数去配置 decoder 解码, 有可能会出现播放十几分钟后视频延时严重的问题.
                */
                g_uvc.decode_hld = mjpg_decode_init(actual_width, actual_height, 60, NULL, 0, 0);
                if (!g_uvc.decode_hld) {
                    printf("cannot init mjpg decode\n");
                    res = UVC_ERROR_NO_MEM;
                    goto __exit;
                }
                puts("mjpg display decoder init");
            }

            /* 初始化帧队列（使用最大帧大小） */
            if (frame_queue_init(g_uvc.ctrl.dwMaxVideoFrameSize) < 0) {
                printf("Failed to init frame queue\n");
                mjpg_decoder_destroy(g_uvc.decode_hld);
                g_uvc.decode_hld = NULL;
                res = UVC_ERROR_NO_MEM;
                goto __exit;
            }

            /* 启动帧处理工作线程 */
            if (frame_worker_start() < 0) {
                printf("Failed to start frame worker thread\n");
                frame_queue_destroy();
                mjpg_decoder_destroy(g_uvc.decode_hld);
                g_uvc.decode_hld = NULL;
                res = UVC_ERROR_OTHER;
                goto __exit;
            }

            /* 启动视频流 */
            res = uvc_start_streaming(g_uvc.devh, &g_uvc.ctrl, uvc_cb, NULL, 0);
            if (res < 0) {
                uvc_perror(
                    res,
                    "start_streaming"); /* unable to start stream */
            } else {
                puts("Streaming...");

                g_uvc.uvc_is_running = true;

                usb_cam_enable_auto_exposure(g_uvc.devh);
            }
        }
    }

__exit:

    if (!g_uvc.uvc_is_running) {
        uvc_demo_cleanup(false);
        return res < 0 ? res : -1;
    }

    return 0;
}

#include <hcuapi/dis.h>
#include <hcuapi/fb.h>
#include <kernel/fb.h>
static void osd_onoff(bool is_on)
{
    int fd;
    fd = open("/dev/fb0", O_RDWR);
    if(fd < 0) {
        printf("Cannot open /dev/fb0\n");
        return;
    }

    if(is_on == true) {
        if (ioctl(fd, FBIOBLANK, FB_BLANK_UNBLANK) != 0) {
            printf("fb0 ioctrl FBIOBLANK error\n");
            goto __osd_exit;
        }
    } else {
        if (ioctl(fd, FBIOBLANK, FB_BLANK_NORMAL) != 0) {
            printf("fb0 ioctrl FBIOBLANK error\n");
            goto __osd_exit;
        }
    }
__osd_exit:
    close(fd);
    return;
}

static int uvc_demo_cleanup(bool from_hotplug)
{
    bool stream_was_running;

    pthread_mutex_lock(&g_uvc.lock);
    if (g_uvc.cleanup_in_progress) {
        pthread_mutex_unlock(&g_uvc.lock);
        printf("uvc cleanup is already in progress\n");
        return 0;
    }

    stream_was_running = g_uvc.uvc_is_running;
    if (!stream_was_running && !g_uvc.devh && !g_uvc.dev && !g_uvc.ctx) {
        pthread_mutex_unlock(&g_uvc.lock);
        printf(" usb camera is not working now !!!\n");
        return -1;
    }

    g_uvc.cleanup_in_progress = true;
    g_uvc.uvc_is_running = false;
    pthread_mutex_unlock(&g_uvc.lock);

    printf("uvc cleanup start (from_hotplug=%d, removed=%d)\n",
           from_hotplug ? 1 : 0, g_uvc.device_removed ? 1 : 0);

    uvc_demo_unregister_hotplug();
    frame_worker_stop();

    if (g_uvc.devh && stream_was_running) {
        uvc_stop_streaming(g_uvc.devh);
    }

    if (g_uvc.devh) {
        uvc_close(g_uvc.devh);
        g_uvc.devh = NULL;
    }

    if (g_uvc.dev) {
        uvc_unref_device(g_uvc.dev);
        g_uvc.dev = NULL;
    }

    if (g_uvc.ctx) {
        uvc_exit(g_uvc.ctx);
        g_uvc.ctx = NULL;
    }

    mjpg_decoder_destroy(g_uvc.decode_hld);
    g_uvc.decode_hld = NULL;
    frame_queue_destroy();

    pthread_mutex_lock(&capture_req_mutex);
    if (capture_req.save_path) {
        free(capture_req.save_path);
        capture_req.save_path = NULL;
    }
    capture_req.active = false;
    capture_req.completed = true;
    capture_req.result = -1;
    pthread_cond_broadcast(&capture_req_cond);
    pthread_mutex_unlock(&capture_req_mutex);

    record_request_finish(false, true);

    osd_onoff(true);

    pthread_mutex_lock(&g_uvc.lock);
    g_uvc.device_removed = false;
    g_uvc.cleanup_in_progress = false;
    g_uvc.hotplug_registered = false;
    g_uvc.busnum = 0;
    g_uvc.devaddr = 0;
    g_uvc.current_width = 0;
    g_uvc.current_height = 0;
    g_uvc.current_fps = 0;
    g_uvc.current_format = UVC_FRAME_FORMAT_UNKNOWN;
    g_uvc.autosave_enabled = false;
    pthread_mutex_unlock(&g_uvc.lock);

    printf("uvc cleanup done\n");
    return 0;
}

static void uvc_demo_hotplug_cleanup_task(void *arg)
{
    (void)arg;

    uvc_demo_cleanup(true);

    pthread_mutex_lock(&g_uvc.lock);
    g_uvc.cleanup_task = NULL;
    pthread_mutex_unlock(&g_uvc.lock);

    vTaskDelete(NULL);
}

static bool uvc_demo_is_help_arg(const char *arg)
{
    return arg && (!strcmp(arg, "-h") || !strcmp(arg, "--help") ||
                   !strcmp(arg, "help"));
}

static bool uvc_demo_is_integer_arg(const char *arg)
{
    if (!arg || arg[0] == '\0')
        return false;

    if (*arg == '-' || *arg == '+')
        arg++;

    if (*arg == '\0')
        return false;

    while (*arg) {
        if (!isdigit((unsigned char)*arg))
            return false;
        arg++;
    }

    return true;
}

static void uvc_demo_print_start_help(void)
{
    printf("Usage:\n");
    printf("  uvc start\n");
    printf("  uvc start <save_path>\n");
    printf("  uvc start <width> <height> <fps> <format_type>\n");
    printf("  uvc start <width> <height> <fps> <format_type> <save_path>\n");
    printf("\n");
    printf("Notes:\n");
    printf("  No args: use the first format/frame from camera descriptors.\n");
    printf("  <save_path>: autosave one frame every %d frames.\n",
           UVC_AUTOSAVE_DEFAULT_INTERVAL);
    printf("  Common format_type: %d=YUYV, %d=MJPEG, %d=H264\n",
           UVC_FRAME_FORMAT_YUYV, UVC_FRAME_FORMAT_MJPEG,
           UVC_FRAME_FORMAT_H264);
    printf("\n");
    printf("Examples:\n");
    printf("  uvc start\n");
    printf("  uvc start /media/sda1/\n");
    printf("  uvc start 1920 1080 30 %d\n", UVC_FRAME_FORMAT_MJPEG);
    printf("  uvc start 1920 1080 30 %d /media/sda1/\n",
           UVC_FRAME_FORMAT_MJPEG);
}

static int usb_cam_help(int argc, char **argv)
{
    (void)argc;
    (void)argv;

    printf("USB camera demo commands:\n");
    printf("  uvc start [-h]\n");
    printf("  uvc stop\n");
    printf("  uvc list\n");
    printf("  uvc capture <save_path>\n");
    printf("  uvc record <save_path>\n");
    printf("  uvc record_stop\n");
    printf("\n");
    uvc_demo_print_start_help();
    return 0;
}

static int uvc_demo_set_autosave_path(const char *path)
{
    if (path && path[0] != '\0' && strlen(path) >= sizeof(g_uvc.autosave_path)) {
        printf("Error: autosave path too long (max %lu characters)\n",
               (unsigned long)sizeof(g_uvc.autosave_path) - 1);
        return -1;
    }

    pthread_mutex_lock(&g_uvc.lock);
    g_uvc.autosave_enabled = path && path[0] != '\0';
    g_uvc.autosave_index = 0;
    g_uvc.autosave_interval = UVC_AUTOSAVE_DEFAULT_INTERVAL;
    if (g_uvc.autosave_enabled) {
        strncpy(g_uvc.autosave_path, path, sizeof(g_uvc.autosave_path));
        g_uvc.autosave_path[sizeof(g_uvc.autosave_path) - 1] = '\0';
    }
    pthread_mutex_unlock(&g_uvc.lock);

    if (path && path[0] != '\0')
        printf("uvc autosave enabled: path=%s interval=%d frames\n",
               path, UVC_AUTOSAVE_DEFAULT_INTERVAL);

    return 0;
}

static int usb_cam_player(int argc, char **argv)
{
    int width = 0, height = 0, fps = 0;
    enum uvc_frame_format frame_format = UVC_FRAME_FORMAT_UNKNOWN;
    const char *autosave_path = NULL;

    if (argc >= 2 && uvc_demo_is_help_arg(argv[1])) {
        uvc_demo_print_start_help();
        return 0;
    }

    if (g_uvc.uvc_is_running == true) {
        printf(" usb camera is working now !!!\n");
        return -1;
    }

    pthread_mutex_lock(&g_uvc.lock);
    bool cleanup_busy = g_uvc.cleanup_in_progress || g_uvc.cleanup_task;
    pthread_mutex_unlock(&g_uvc.lock);
    if (cleanup_busy) {
        printf("uvc cleanup is still running, please retry later\n");
        return -1;
    }

    if (argc == 2 && !uvc_demo_is_integer_arg(argv[1])) {
        autosave_path = argv[1];
    } else if (argc == 5 || argc == 6) {
        for (int i = 1; i <= 4; i++) {
            if (!uvc_demo_is_integer_arg(argv[i])) {
                printf("Invalid numeric arg: %s\n", argv[i]);
                uvc_demo_print_start_help();
                return -1;
            }
        }

        width = atoi(argv[1]);
        height = atoi(argv[2]);
        fps = atoi(argv[3]);
        int format_type = atoi(argv[4]);
        if (format_type >= UVC_FRAME_FORMAT_UNKNOWN && format_type < UVC_FRAME_FORMAT_COUNT) {
            frame_format = (enum uvc_frame_format)format_type;
        } else {
            printf("Invalid format type: %d\n", format_type);
            uvc_demo_print_start_help();
            return -1;
        }
        if (argc == 6)
            autosave_path = argv[5];
    } else if (argc != 1) {
        printf("Invalid args.\n");
        uvc_demo_print_start_help();
        return -1;
    }

    if (uvc_demo_set_autosave_path(autosave_path) < 0)
        return -1;

    osd_onoff(false);  /* close OSD */
    int ret = libuvc_setup(width, height, fps, frame_format);
    if (ret < 0)
        osd_onoff(true);

    return ret;
}
static int usb_cam_player_stop(int argc, char **argv)
{
    pthread_mutex_lock(&g_uvc.lock);
    bool cleanup_busy = g_uvc.cleanup_in_progress || g_uvc.cleanup_task;
    pthread_mutex_unlock(&g_uvc.lock);

    if (cleanup_busy) {
        printf("uvc cleanup is already running\n");
        return 0;
    }

    if(g_uvc.uvc_is_running == false) {
        printf(" usb camera is not working now !!!\n");
        return -1;
    }

    return uvc_demo_cleanup(false);
}


/* 拍照功能：统一在 frame_worker_thread 中处理 */
static int usb_cam_capture(int argc, char **argv)
{
    struct timespec deadline;
    int wait_ret;
    int capture_result;

    /* 检查参数 */
    if (argc < 2) {
        printf("Usage: capture <save_path>\n");
        printf("Example: capture /media/sda1/\n");
        return -1;
    }

    /* 确保流正在运行 */
    if (!g_uvc.uvc_is_running || !g_uvc.devh || !g_uvc.ctx) {
        printf("Error: Please run 'uvc start' first\n");
        return -1;
    }

    pthread_mutex_lock(&capture_req_mutex);
    
    /* 检查是否已有拍照请求 */
    if (capture_req.active) {
        printf("Error: Previous capture still in progress\n");
        pthread_mutex_unlock(&capture_req_mutex);
        return -1;
    }

    /* 分配并设置保存路径 */
    size_t path_len = strlen(argv[1]) + 1;
    capture_req.save_path = malloc(path_len);
    if (!capture_req.save_path) {
        printf("Error: Failed to allocate memory\n");
        pthread_mutex_unlock(&capture_req_mutex);
        return -1;
    }
    strncpy(capture_req.save_path, argv[1], path_len);
    capture_req.save_path[path_len - 1] = '\0';
    
    /* 尝试使用 still image API */
    uvc_still_ctrl_t still_ctrl;
    int still_width = g_uvc.current_width > 0 ? g_uvc.current_width : 1920;
    int still_height = g_uvc.current_height > 0 ? g_uvc.current_height : 1080;
    uvc_error_t res = uvc_get_still_ctrl_format_size(g_uvc.devh, &g_uvc.ctrl, &still_ctrl,
                                                     still_width, still_height);
    capture_req.use_still_api = (res == UVC_SUCCESS);
    
    /* 如果使用 still image API，在 trigger 之前记录当前最新的 frame sequence */
    /* 这样可以确保只捕获 trigger 之后的新帧，而不是队列中已存在的旧帧 */
    if (capture_req.use_still_api) {
        /* 记录 trigger 之前的 sequence */
        capture_req.trigger_sequence = frame_queue_get_latest_sequence();
        
        /* 触发 still image capture */
        res = uvc_trigger_still(g_uvc.devh, &still_ctrl);
        if (res < 0) {
            uvc_perror(res, "uvc_trigger_still");
            capture_req.use_still_api = false;
            capture_req.trigger_sequence = 0;
        }
    } else {
        /* 普通模式：不需要 sequence 判断 */
        capture_req.trigger_sequence = 0;
    }
    
    /* 激活拍照请求 */
    capture_req.active = true;
    capture_req.completed = false;
    capture_req.result = -1;

    if (clock_gettime(CLOCK_REALTIME, &deadline) != 0) {
        printf("Error: Failed to start capture timeout: %s\n", strerror(errno));
        capture_req.active = false;
        free(capture_req.save_path);
        capture_req.save_path = NULL;
        pthread_mutex_unlock(&capture_req_mutex);
        return -1;
    }
    deadline.tv_sec += UVC_CAPTURE_TIMEOUT_SECONDS;

    printf("Capture request queued, waiting for frame...\n");
    while (!capture_req.completed) {
        wait_ret = pthread_cond_timedwait(&capture_req_cond, &capture_req_mutex, &deadline);
        if (wait_ret == ETIMEDOUT) {
            capture_req.active = false;
            capture_req.completed = true;
            capture_req.result = -1;
            if (capture_req.save_path) {
                free(capture_req.save_path);
                capture_req.save_path = NULL;
            }
            printf("uvc: capture timed out after %d seconds waiting for a complete frame\n",
                   UVC_CAPTURE_TIMEOUT_SECONDS);
            break;
        }
        if (wait_ret != 0) {
            capture_req.active = false;
            capture_req.completed = true;
            capture_req.result = -1;
            if (capture_req.save_path) {
                free(capture_req.save_path);
                capture_req.save_path = NULL;
            }
            printf("uvc: capture wait failed: %d\n", wait_ret);
            break;
        }
    }

    capture_result = capture_req.result;
    pthread_mutex_unlock(&capture_req_mutex);
    return capture_result;
}

/* 录制功能：统一在 frame_worker_thread 中处理 */
static int usb_cam_record(int argc, char **argv)
{
    char video_name[64];
    char *save_path = NULL;
    char *filename = NULL;
    const char *ext;
    FILE *file = NULL;
    enum record_backend backend = RECORD_BACKEND_RAW;
    enum uvc_frame_format format;
    size_t path_len;
    size_t filename_len;
    size_t max_frame_size;
    int width;
    int height;
    int fps;
    int video_index;
    bool is_running;
    bool start_reserved = false;
    uint32_t start_generation = 0;
#ifdef CONFIG_CMDS_LIBUVC_MJPEG_MP4_RECORD
    ffmux_handle *mux = NULL;
    ffmux_config mux_config = {0};
    struct yuyv_jpeg_encoder jpeg_encoder = { .fd = -1 };
    size_t video_buffer_size;
#endif

    if (argc < 2) {
        printf("Usage: record <save_path>\n");
        printf("Example: record /media/sda1/\n");
        return -1;
    }

    pthread_mutex_lock(&g_uvc.lock);
    is_running = g_uvc.uvc_is_running && !g_uvc.cleanup_in_progress &&
                 g_uvc.devh && g_uvc.ctx;
    format = g_uvc.current_format;
    width = g_uvc.current_width;
    height = g_uvc.current_height;
    fps = g_uvc.current_fps;
    max_frame_size = g_uvc.ctrl.dwMaxVideoFrameSize;
    if (!is_running) {
        pthread_mutex_unlock(&g_uvc.lock);
        printf("Error: Please run 'uvc start' first\n");
        return -1;
    }

    pthread_mutex_lock(&record_req_mutex);
    if (record_req.state != RECORD_STATE_IDLE) {
        printf("Error: Recording already in progress\n");
        pthread_mutex_unlock(&record_req_mutex);
        pthread_mutex_unlock(&g_uvc.lock);
        return -1;
    }
    record_req.state = RECORD_STATE_STARTING;
    record_req.start_cancelled = false;
    record_req.start_generation++;
    if (record_req.start_generation == 0)
        record_req.start_generation++;
    start_generation = record_req.start_generation;
    start_reserved = true;
    pthread_mutex_unlock(&record_req_mutex);
    pthread_mutex_unlock(&g_uvc.lock);

#ifdef CONFIG_CMDS_LIBUVC_MJPEG_MP4_RECORD
    if (format == UVC_FRAME_FORMAT_MJPEG || format == UVC_FRAME_FORMAT_H264 ||
        format == UVC_FRAME_FORMAT_YUYV) {
        if (width <= 0 || height <= 0 || fps <= 0 || max_frame_size == 0) {
            printf("Error: Invalid stream metadata %dx%d %dfps max_frame=%lu\n",
                   width, height, fps, (unsigned long)max_frame_size);
            goto fail;
        }
        backend = RECORD_BACKEND_MP4;
        ext = ".mp4";
    } else
#endif
    {
        ext = get_format_extension(format);
    }

    path_len = strlen(argv[1]) + 1;
    save_path = malloc(path_len);
    if (!save_path) {
        printf("Error: Failed to allocate memory\n");
        goto fail;
    }
    memcpy(save_path, argv[1], path_len);

    video_index = uvc_demo_next_video_index(save_path);
    if (video_index < 0)
        goto fail;

    snprintf(video_name, sizeof(video_name), "video_%d%s", video_index, ext);
    filename_len = strlen(save_path) + strlen(video_name) + 2;
    filename = malloc(filename_len);
    if (!filename) {
        printf("Error: Failed to allocate filename memory\n");
        goto fail;
    }
    uvc_demo_join_path(filename, filename_len, save_path, video_name);

#ifdef CONFIG_CMDS_LIBUVC_MJPEG_MP4_RECORD
    if (backend == RECORD_BACKEND_MP4) {
        if (max_frame_size > SIZE_MAX - RECORD_MP4_VIDEO_BUFFER_PADDING) {
            printf("Error: Compressed frame size is too large\n");
            goto fail;
        }
        video_buffer_size = max_frame_size + RECORD_MP4_VIDEO_BUFFER_PADDING;
        if (video_buffer_size < RECORD_MP4_VIDEO_BUFFER_MIN)
            video_buffer_size = RECORD_MP4_VIDEO_BUFFER_MIN;
        if (video_buffer_size > INT_MAX) {
            printf("Error: MP4 mux buffer is too large: %lu\n",
                   (unsigned long)video_buffer_size);
            goto fail;
        }

        if (format == UVC_FRAME_FORMAT_YUYV &&
            yuyv_jpeg_encoder_open(&jpeg_encoder, width, height,
                                   max_frame_size) < 0)
            goto fail;

        mux_config.audio_codec_id = CODEC_ID_NONE;
        mux_config.video_codec_id = format == UVC_FRAME_FORMAT_H264 ?
                                    CODEC_ID_H264 : CODEC_ID_MJPEG;
        mux_config.out_filename = filename;
        mux_config.width = width;
        mux_config.height = height;
        mux_config.video_fps = fps;
        mux_config.video_buffer_size = (int)video_buffer_size;
        mux_config.fragmented_mp4 = 0;
        if (ffmux_open(&mux_config, &mux) < 0) {
            printf("Error: Failed to create %s MP4 file %s\n",
                   format == UVC_FRAME_FORMAT_H264 ? "H.264" : "MJPEG",
                   filename);
            goto fail;
        }
    } else
#endif
    {
        file = fopen(filename, "wb");
        if (!file) {
            printf("Error: Failed to open file %s\n", filename);
            goto fail;
        }
    }

    pthread_mutex_lock(&g_uvc.lock);
    is_running = g_uvc.uvc_is_running && !g_uvc.cleanup_in_progress &&
                 g_uvc.devh && g_uvc.ctx;
    pthread_mutex_lock(&record_req_mutex);
    if (!is_running || record_req.state != RECORD_STATE_STARTING ||
        record_req.start_generation != start_generation ||
        record_req.start_cancelled) {
        pthread_mutex_unlock(&record_req_mutex);
        pthread_mutex_unlock(&g_uvc.lock);
        printf("Error: Recording start cancelled\n");
        goto fail;
    }
    record_req.save_path = save_path;
    record_req.filename = filename;
    record_req.file = file;
#ifdef CONFIG_CMDS_LIBUVC_MJPEG_MP4_RECORD
    record_req.mux = mux;
    mux = NULL;
    record_req.jpeg_encoder = jpeg_encoder;
    memset(&jpeg_encoder, 0, sizeof(jpeg_encoder));
    jpeg_encoder.fd = -1;
#endif
    record_req.backend = backend;
    record_req.format = format;
    record_req.state = RECORD_STATE_ACTIVE;
    record_req.start_cancelled = false;
    record_req.frame_count = 0;
    record_req.flush_count = 0;
    record_req.skipped_frames = 0;
    record_req.write_failures = 0;
    record_req.encode_failures = 0;
    record_req.first_sequence = 0;
    record_req.last_pts_ms = 0;
    record_req.first_capture_time_ms = 0;
    record_req.have_first_sequence = false;
    record_req.have_first_capture_time = false;
    record_req.mux_failed = false;
    record_req.fps = fps;
    record_req.video_index = video_index;
    save_path = NULL;
    filename = NULL;
    file = NULL;
    start_reserved = false;
    pthread_cond_broadcast(&record_req_cond);
    pthread_mutex_unlock(&g_uvc.lock);
    printf("Recording started: %s (%s %dx%d %dfps)\n",
           record_req.filename,
           backend == RECORD_BACKEND_MP4 ?
               (format == UVC_FRAME_FORMAT_H264 ? "H.264 MP4" :
                format == UVC_FRAME_FORMAT_YUYV ? "YUYV->MJPEG MP4" :
                                                  "MJPEG MP4") :
               "raw",
           width, height, fps);
    pthread_mutex_unlock(&record_req_mutex);
    return 0;

fail:
#ifdef CONFIG_CMDS_LIBUVC_MJPEG_MP4_RECORD
    yuyv_jpeg_encoder_close(&jpeg_encoder);
    if (mux)
        ffmux_close(mux);
#endif
    if (file)
        fclose(file);
    free(filename);
    free(save_path);
    if (start_reserved) {
        pthread_mutex_lock(&record_req_mutex);
        if (record_req.state == RECORD_STATE_STARTING &&
            record_req.start_generation == start_generation) {
            record_req.state = RECORD_STATE_IDLE;
            record_req.start_cancelled = false;
            pthread_cond_broadcast(&record_req_cond);
        }
        pthread_mutex_unlock(&record_req_mutex);
    }
    return -1;
}

/* 停止录制功能 */
static int usb_cam_record_stop(int argc, char **argv)
{
    bool in_progress;

    (void)argc;
    (void)argv;

    pthread_mutex_lock(&record_req_mutex);
    in_progress = record_req.state == RECORD_STATE_STARTING ||
                  record_req.state == RECORD_STATE_ACTIVE;
    pthread_mutex_unlock(&record_req_mutex);

    if (!in_progress) {
        printf("Error: No recording in progress\n");
        return -1;
    }

    return record_request_finish(true, true);
}



//亮度   [-64,64]
static int SetBrightness(int argc , char *argv[])
{
    uvc_set_brightness(g_uvc.devh,(int16_t)(atoi(argv[1])));
    int16_t val;
    uvc_get_brightness(g_uvc.devh,&val,UVC_GET_CUR);
    printf("val :%d \n",val);
    return 0;
}
static int GetBrightness(int argc , char *argv[])
{
    int16_t val;
    uvc_get_brightness(g_uvc.devh,&val,UVC_GET_CUR);
    printf("val :%d \n",val);

    uvc_get_brightness(g_uvc.devh,&val,UVC_GET_MIN);
    printf("min val :%d \n",val);

    uvc_get_brightness(g_uvc.devh,&val,UVC_GET_MAX);
    printf("max val :%d \n",val);

    uvc_get_brightness(g_uvc.devh,&val,UVC_GET_RES);
    printf("res val :%d \n",val);

    uvc_get_brightness(g_uvc.devh,&val,UVC_GET_LEN);
    printf("len val :%d \n",val);

    uvc_get_brightness(g_uvc.devh,&val,UVC_GET_INFO);
    printf("info val :%d \n",val);

    uvc_get_brightness(g_uvc.devh,&val,UVC_GET_DEF);
    printf("def val :%d \n",val);
    return 0;
}

//对比度  [0,95]
static int SetContrast(int argc , char *argv[])
{
    uvc_set_contrast(g_uvc.devh,(int16_t)(atoi(argv[1])));
    int16_t val;
    uvc_get_contrast(g_uvc.devh,&val,UVC_GET_CUR);
    printf("val :%d \n",val);
    return 0;
}
static int GetContrast(int argc , char *argv[])
{
    int16_t val;
    uvc_get_contrast(g_uvc.devh,&val,UVC_GET_CUR);
    printf("val :%d \n",val);
    return 0;
}

//饱和度 [0,100]
static int SetSaturation(int argc , char *argv[])
{
    uvc_set_saturation(g_uvc.devh,(int16_t)(atoi(argv[1])));
    int16_t val;
    uvc_get_saturation(g_uvc.devh,&val,UVC_GET_CUR);
    printf("val :%d \n",val);
    return 0;
}
static int GetSaturation(int argc , char *argv[])
{
    int16_t val;
    uvc_get_saturation(g_uvc.devh,&val,UVC_GET_CUR);
    printf("val :%d \n",val);
    return 0;
}

//曝光度
static void usb_cam_print_exposure_abs(enum uvc_req_code req, const char *label)
{
    uint32_t val;
    uvc_error_t res = uvc_get_exposure_abs(g_uvc.devh, &val, req);

    if (res < 0)
        printf("Failed to read %s (err: %d)\n", label, res);
    else
        printf("%s :%lu \n", label, (unsigned long)val);
}

static void usb_cam_print_exposure_rel(enum uvc_req_code req, const char *label)
{
    int8_t val;
    uvc_error_t res = uvc_get_exposure_rel(g_uvc.devh, &val, req);

    if (res < 0)
        printf("Failed to read %s (err: %d)\n", label, res);
    else
        printf("%s :%d \n", label, val);
}

/*
 * Console commands return 0 even on failure: a non-zero return makes the
 * console retry in ALL mode and print a misleading 'Invalid command "uvc"'.
 */
static int SetExposureAbs(int argc , char *argv[])  //[3,2047]
{
    if (argc < 2) {
        printf("Usage: SetExposureAbs <value>\n");
        return 0;
    }
    if (!usb_cam_check_ct_control(UVC_CT_EXPOSURE_TIME_ABSOLUTE_CONTROL,
                                  "Exposure time (absolute)"))
        return 0;

    uint32_t exposure_time = (uint32_t)(atoi(argv[1]));
    int ret=uvc_set_exposure_abs(g_uvc.devh,exposure_time);
    if (ret<0) {
        printf("Failed to set exposure time (err: %d)\n", ret);
        if (ret == UVC_ERROR_PIPE)
            printf("Camera rejected it, auto exposure mode may need to be manual\n");
        return 0;
    }

    usb_cam_print_exposure_abs(UVC_GET_CUR, "val");
    return 0;
}
static int GetExposureAbs(int argc , char *argv[])
{
    if (!usb_cam_check_ct_control(UVC_CT_EXPOSURE_TIME_ABSOLUTE_CONTROL,
                                  "Exposure time (absolute)"))
        return 0;

    usb_cam_print_exposure_abs(UVC_GET_CUR, "val");
    usb_cam_print_exposure_abs(UVC_GET_MIN, "min val");
    usb_cam_print_exposure_abs(UVC_GET_MAX, "max val");
    return 0;
}
static int SetExposureRel(int argc , char *argv[])
{
    if (argc < 2) {
        printf("Usage: SetExposureRel <value>\n");
        return 0;
    }
    if (!usb_cam_check_ct_control(UVC_CT_EXPOSURE_TIME_RELATIVE_CONTROL,
                                  "Exposure time (relative)"))
        return 0;

    int ret = uvc_set_exposure_rel(g_uvc.devh,(int8_t)(atoi(argv[1])));
    if (ret < 0) {
        printf("Failed to set relative exposure (err: %d)\n", ret);
        return 0;
    }
    usb_cam_print_exposure_rel(UVC_GET_CUR, "val");
    return 0;
}
static int GetExposureRel(int argc , char *argv[])
{
    if (!usb_cam_check_ct_control(UVC_CT_EXPOSURE_TIME_RELATIVE_CONTROL,
                                  "Exposure time (relative)"))
        return 0;

    usb_cam_print_exposure_rel(UVC_GET_CUR, "val");
    usb_cam_print_exposure_rel(UVC_GET_MIN, "min val");
    usb_cam_print_exposure_rel(UVC_GET_MAX, "max val");
    return 0;
}
/* 检查USB摄像头是否可用 */
static bool check_camera_available(void)
{
    if (!g_uvc.devh) {
        printf("Error: USB camera not opened. Please run 'uvc start' first\n");
        return false;
    }
    return true;
}

/* 对焦相关函数 */
static int SetFocusAbs(int argc, char *argv[])  // [0,1023]
{
    if (!check_camera_available()) {
        return -1;
    }
    
    if (argc < 2) {
        printf("Usage: SetFocusAbs <value>\n");
        return -1;
    }
    
    uint16_t focus_val = (uint16_t)(atoi(argv[1]));
    int ret = uvc_set_focus_abs(g_uvc.devh, focus_val);
    if (ret < 0) {
        printf("Failed to set focus absolute (err: %d)\n", ret);
        uvc_perror(ret, "uvc_set_focus_abs");
        return ret;
    }
    
    uint16_t val;
    ret = uvc_get_focus_abs(g_uvc.devh, &val, UVC_GET_CUR);
    if (ret == UVC_SUCCESS) {
        printf("Current focus: %d\n", val);
    }
    return 0;
}

static int GetFocusAbs(int argc, char *argv[])
{
    if (!check_camera_available()) {
        return -1;
    }
    
    uint16_t val;
    int ret;
    
    ret = uvc_get_focus_abs(g_uvc.devh, &val, UVC_GET_CUR);
    if (ret == UVC_SUCCESS) {
        printf("Current: %d\n", val);
    } else {
        printf("Failed to get current focus (err: %d)\n", ret);
    }
    
    ret = uvc_get_focus_abs(g_uvc.devh, &val, UVC_GET_MIN);
    if (ret == UVC_SUCCESS) {
        printf("Min: %d\n", val);
    }
    
    ret = uvc_get_focus_abs(g_uvc.devh, &val, UVC_GET_MAX);
    if (ret == UVC_SUCCESS) {
        printf("Max: %d\n", val);
    }
    
    return 0;
}

static int SetFocusRel(int argc, char *argv[])
{
    if (!check_camera_available()) {
        return -1;
    }
    
    if (argc < 3) {
        printf("Usage: SetFocusRel <focus_rel> <speed>\n");
        return -1;
    }
    
    int8_t focus_rel = (int8_t)(atoi(argv[1]));
    uint8_t speed = (uint8_t)(atoi(argv[2]));
    int ret = uvc_set_focus_rel(g_uvc.devh, focus_rel, speed);
    if (ret < 0) {
        printf("Failed to set focus relative (err: %d)\n", ret);
        uvc_perror(ret, "uvc_set_focus_rel");
        return ret;
    }
    
    int8_t focus_rel_val;
    uint8_t speed_val;
    ret = uvc_get_focus_rel(g_uvc.devh, &focus_rel_val, &speed_val, UVC_GET_CUR);
    if (ret == UVC_SUCCESS) {
        printf("Current focus_rel: %d, speed: %d\n", focus_rel_val, speed_val);
    }
    return 0;
}

static int GetFocusRel(int argc, char *argv[])
{
    if (!check_camera_available()) {
        return -1;
    }
    
    int8_t focus_rel;
    uint8_t speed;
    int ret;
    
    ret = uvc_get_focus_rel(g_uvc.devh, &focus_rel, &speed, UVC_GET_CUR);
    if (ret == UVC_SUCCESS) {
        printf("Current - focus_rel: %d, speed: %d\n", focus_rel, speed);
    } else {
        printf("Failed to get current focus_rel (err: %d)\n", ret);
    }
    
    ret = uvc_get_focus_rel(g_uvc.devh, &focus_rel, &speed, UVC_GET_MIN);
    if (ret == UVC_SUCCESS) {
        printf("Min - focus_rel: %d, speed: %d\n", focus_rel, speed);
    }
    
    ret = uvc_get_focus_rel(g_uvc.devh, &focus_rel, &speed, UVC_GET_MAX);
    if (ret == UVC_SUCCESS) {
        printf("Max - focus_rel: %d, speed: %d\n", focus_rel, speed);
    }
    
    return 0;
}

static int SetFocusSimpleRange(int argc, char *argv[])
{
    if (!check_camera_available()) {
        return -1;
    }
    
    if (argc < 2) {
        printf("Usage: SetFocusSimpleRange <value>\n");
        return -1;
    }
    
    uint8_t focus_val = (uint8_t)(atoi(argv[1]));
    int ret = uvc_set_focus_simple_range(g_uvc.devh, focus_val);
    if (ret < 0) {
        printf("Failed to set focus simple range (err: %d)\n", ret);
        uvc_perror(ret, "uvc_set_focus_simple_range");
        return ret;
    }
    
    uint8_t val;
    ret = uvc_get_focus_simple_range(g_uvc.devh, &val, UVC_GET_CUR);
    if (ret == UVC_SUCCESS) {
        printf("Current focus simple range: %d\n", val);
    }
    return 0;
}

static int GetFocusSimpleRange(int argc, char *argv[])
{
    if (!check_camera_available()) {
        return -1;
    }
    
    uint8_t val;
    int ret;
    
    ret = uvc_get_focus_simple_range(g_uvc.devh, &val, UVC_GET_CUR);
    if (ret == UVC_SUCCESS) {
        printf("Current: %d\n", val);
    } else {
        printf("Failed to get current focus simple range (err: %d)\n", ret);
    }
    
    ret = uvc_get_focus_simple_range(g_uvc.devh, &val, UVC_GET_MIN);
    if (ret == UVC_SUCCESS) {
        printf("Min: %d\n", val);
    }
    
    ret = uvc_get_focus_simple_range(g_uvc.devh, &val, UVC_GET_MAX);
    if (ret == UVC_SUCCESS) {
        printf("Max: %d\n", val);
    }
    
    return 0;
}

static int SetFocusAuto(int argc, char *argv[])
{
    if (!check_camera_available()) {
        return -1;
    }
    
    if (argc < 2) {
        printf("Usage: SetFocusAuto <state>\n");
        return -1;
    }
    
    uint8_t state = (uint8_t)(atoi(argv[1]));
    int ret = uvc_set_focus_auto(g_uvc.devh, state);
    if (ret < 0) {
        printf("Failed to set focus auto (err: %d)\n", ret);
        uvc_perror(ret, "uvc_set_focus_auto");
        return ret;
    }
    
    uint8_t val;
    ret = uvc_get_focus_auto(g_uvc.devh, &val, UVC_GET_CUR);
    if (ret == UVC_SUCCESS) {
        printf("Current focus auto: %d\n", val);
    }
    return 0;
}

static int GetFocusAuto(int argc, char *argv[])
{
    if (!check_camera_available()) {
        return -1;
    }
    
    uint8_t val;
    int ret;
    
    ret = uvc_get_focus_auto(g_uvc.devh, &val, UVC_GET_CUR);
    if (ret == UVC_SUCCESS) {
        printf("Current: %d\n", val);
    } else {
        printf("Failed to get current focus auto (err: %d)\n", ret);
    }
    
    ret = uvc_get_focus_auto(g_uvc.devh, &val, UVC_GET_MIN);
    if (ret == UVC_SUCCESS) {
        printf("Min: %d\n", val);
    }
    
    ret = uvc_get_focus_auto(g_uvc.devh, &val, UVC_GET_MAX);
    if (ret == UVC_SUCCESS) {
        printf("Max: %d\n", val);
    }
    
    return 0;
}

#include <kernel/lib/console.h>

CONSOLE_CMD(SetBrightness , "uvc" , SetBrightness, CONSOLE_CMD_MODE_SELF , "SetBrightness")                 //√
CONSOLE_CMD(GetBrightness , "uvc" , GetBrightness, CONSOLE_CMD_MODE_SELF , "GetBrightness")                 //√
CONSOLE_CMD(SetContrast ,  "uvc" , SetContrast, CONSOLE_CMD_MODE_SELF , "SetContrast")                      //√
CONSOLE_CMD(GetContrast ,  "uvc" , GetContrast, CONSOLE_CMD_MODE_SELF , "GetContrast")                      //√
CONSOLE_CMD(SetSaturation ,  "uvc" , SetSaturation, CONSOLE_CMD_MODE_SELF , "SetSaturation")                //√
CONSOLE_CMD(GetSaturation ,  "uvc" , GetSaturation, CONSOLE_CMD_MODE_SELF , "GetSaturation")                //√
CONSOLE_CMD(SetExposureAbs ,  "uvc" , SetExposureAbs, CONSOLE_CMD_MODE_SELF , "SetExposureAbs")             //×
CONSOLE_CMD(GetExposureAbs ,  "uvc" , GetExposureAbs, CONSOLE_CMD_MODE_SELF , "GetExposureAbs")             //√
CONSOLE_CMD(SetExposureRel ,  "uvc" , SetExposureRel, CONSOLE_CMD_MODE_SELF , "SetExposureRel")             //×
CONSOLE_CMD(GetExposureRel ,  "uvc" , GetExposureRel, CONSOLE_CMD_MODE_SELF , "GetExposureRel")             //×
CONSOLE_CMD(SetFocusAbs ,  "uvc" , SetFocusAbs, CONSOLE_CMD_MODE_SELF , "SetFocusAbs")                      //×
CONSOLE_CMD(GetFocusAbs ,  "uvc" , GetFocusAbs, CONSOLE_CMD_MODE_SELF , "GetFocusAbs")                      //√
CONSOLE_CMD(SetFocusRel ,  "uvc" , SetFocusRel, CONSOLE_CMD_MODE_SELF , "SetFocusRel")                      //×
CONSOLE_CMD(GetFocusRel ,  "uvc" , GetFocusRel, CONSOLE_CMD_MODE_SELF , "GetFocusRel")                      //×
CONSOLE_CMD(SetFocusSimpleRange ,  "uvc" , SetFocusSimpleRange, CONSOLE_CMD_MODE_SELF , "SetFocusSimpleRange")  //×
CONSOLE_CMD(GetFocusSimpleRange ,  "uvc" , GetFocusSimpleRange, CONSOLE_CMD_MODE_SELF , "GetFocusSimpleRange")  //×
CONSOLE_CMD(SetFocusAuto ,  "uvc" , SetFocusAuto, CONSOLE_CMD_MODE_SELF , "SetFocusAuto")                   //×
CONSOLE_CMD(GetFocusAuto ,  "uvc" , GetFocusAuto, CONSOLE_CMD_MODE_SELF , "GetFocusAuto")                   //×


CONSOLE_CMD(uvc, NULL, usb_cam_help, CONSOLE_CMD_MODE_SELF, "uvc demo")
CONSOLE_CMD(help, "uvc", usb_cam_help, CONSOLE_CMD_MODE_SELF, "Show USB camera help")
CONSOLE_CMD(start, "uvc", usb_cam_player, CONSOLE_CMD_MODE_SELF, "Start USB camera [width height fps format_type] [save_path]")
CONSOLE_CMD(stop, "uvc", usb_cam_player_stop, CONSOLE_CMD_MODE_SELF, "Stop USB camera")
CONSOLE_CMD(list, "uvc", usb_cam_list_formats, CONSOLE_CMD_MODE_SELF, "List all supported formats and resolutions")
CONSOLE_CMD(capture, "uvc", usb_cam_capture, CONSOLE_CMD_MODE_SELF, "Capture image and save to specified path: capture <path>")
CONSOLE_CMD(record, "uvc", usb_cam_record, CONSOLE_CMD_MODE_SELF, "Start recording video: record <path>")
CONSOLE_CMD(record_stop, "uvc", usb_cam_record_stop, CONSOLE_CMD_MODE_SELF, "Stop recording video")
