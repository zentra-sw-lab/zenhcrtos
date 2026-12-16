/*
 * demo1/speaker_with_ffs.c - Composite Manager demo:
 * UAC1 speaker-only WAV capture + FunctionFS bulk loopback.
 *
 * Command: g_cm_demo1 [-p <usb_port>] [-r [chunk]] [-s] <output_wav_path>
 *   -p <port>   USB port number, default 0.
 *   -r [chunk]  Enable FFS split-read, default chunk is 64 bytes.
 *   -s          Stop and deinit.
 *   <wav_path>  WAV output path, for example /media/sda1/out.wav.
 *
 * Architecture:
 *   This demo uses hcusb_composite_init() to combine two USB functions:
 *   1. UAC1 speaker-only: saves PCM audio from the Host to a WAV file.
 *   2. FunctionFS bulk loopback: one bulk-in and one bulk-out endpoint.
 *
 * Startup flow:
 *   1. Main thread creates the WAV context, starts the FFS task, then calls composite_init.
 *   2. The FFS task waits for /dev/ffs-loopback/ep0, then writes descriptors and strings.
 *   3. func_ffs.c marks the function ready, composite_init continues, and enumeration starts.
 *   4. The FFS task opens ep1/ep2 and echoes bulk-out data back through bulk-in.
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
#include <poll.h>
#include <pthread.h>
#include <sys/stat.h>
#include <endian.h>

#include <linux/usb/functionfs.h>

#include <kernel/lib/console.h>
#include <kernel/drivers/hcusb.h>
#include <kernel/drivers/hcusb_gadget_uac.h>
#include <kernel/drivers/hcusb_gadget_composite.h>

/* =========================================================================
 * WAV definitions, kept compatible with usb_gadget_cmd_uac_speaker_wav.c.
 * ========================================================================= */

#define WAV_HEADER_SIZE 44
#define WAV_RIFF_MAGIC  0x46464952u /* "RIFF" */
#define WAV_WAVE_MAGIC  0x45564157u /* "WAVE" */
#define WAV_FMT_MAGIC   0x20746d66u /* "fmt " */
#define WAV_DATA_MAGIC  0x61746164u /* "data" */
#define WAV_PCM_FORMAT  1
#define DEMO1_UAC_DEFAULT_NAME "USB Audio Device"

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

/* =========================================================================
 * UAC speaker WAV context.
 * ========================================================================= */

struct demo_spk_ctx {
    struct uac_speaker_context ctx;      /* Must be the first member for container_of(). */
    int                        fd;
    uint32_t                   sample_rate;
    uint8_t                    channels;
    uint8_t                    bits_per_sample;
    size_t                     pcm_written;   /* Bytes written in the current stream segment. */
    size_t                     total_pcm;     /* Total PCM bytes across multiple stream-on periods. */
    bool                       header_written;
};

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

    if (write(c->fd, frame, (size_t)frame_sz) != frame_sz)
        return -1;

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

    printf("[cm-demo1] UAC config: %u Hz, %u ch, %u bit, streaming=%d\n",
           (unsigned)cfg->sample_rate, (unsigned)cfg->channels,
           (unsigned)cfg->bits_per_sample, cfg->is_streaming ? 1 : 0);
    return 0;
}

static int spk_on_stream_switch(struct uac_speaker_context *ctx, bool is_on)
{
    struct demo_spk_ctx *c = (struct demo_spk_ctx *)ctx;

    printf("[cm-demo1] UAC stream %s\n", is_on ? "ON" : "OFF");
    if (!c)
        return 0;

    if (is_on) {
        c->pcm_written      = 0;
        c->header_written   = true;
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

/* =========================================================================
 * FunctionFS bulk loopback descriptors.
 * ========================================================================= */

#define FFS_BULK_MAXPACKET  512
#define FFS_LOOPBACK_BUF_SZ (32 * 1024)
#define FFS_DEFAULT_SPLIT_READ_CHUNK 64
#define FFS_EP0_PATH        "/dev/ffs-loopback/ep0"
#define FFS_EP1_PATH        "/dev/ffs-loopback/ep1"   /* bulk-in, device to host. */
#define FFS_EP2_PATH        "/dev/ffs-loopback/ep2"   /* bulk-out, host to device. */

#define STR_INTERFACE "HcRTOS Bulk Loopback"

static const struct {
    struct usb_functionfs_descs_head_v2 header;
    __le32 fs_count;
    __le32 hs_count;
    struct {
        struct usb_interface_descriptor     intf;
        struct usb_endpoint_descriptor_no_audio bulk_in;
        struct usb_endpoint_descriptor_no_audio bulk_out;
    } __attribute__((__packed__)) fs_descs, hs_descs;
} __attribute__((__packed__)) ffs_descriptors = {
    .header = {
        .magic  = htole32(FUNCTIONFS_DESCRIPTORS_MAGIC_V2),
        .flags  = htole32(FUNCTIONFS_HAS_FS_DESC | FUNCTIONFS_HAS_HS_DESC),
        .length = htole32(sizeof(ffs_descriptors)),
    },
    .fs_count = htole32(3),
    .fs_descs = {
        .intf = {
            .bLength            = sizeof(ffs_descriptors.fs_descs.intf),
            .bDescriptorType    = USB_DT_INTERFACE,
            .bNumEndpoints      = 2,
            .bInterfaceClass    = USB_CLASS_VENDOR_SPEC,
            .iInterface         = 1,
        },
        .bulk_in = {
            .bLength            = sizeof(ffs_descriptors.fs_descs.bulk_in),
            .bDescriptorType    = USB_DT_ENDPOINT,
            .bEndpointAddress   = 1 | USB_DIR_IN,
            .bmAttributes       = USB_ENDPOINT_XFER_BULK,
        },
        .bulk_out = {
            .bLength            = sizeof(ffs_descriptors.fs_descs.bulk_out),
            .bDescriptorType    = USB_DT_ENDPOINT,
            .bEndpointAddress   = 2 | USB_DIR_OUT,
            .bmAttributes       = USB_ENDPOINT_XFER_BULK,
        },
    },
    .hs_count = htole32(3),
    .hs_descs = {
        .intf = {
            .bLength            = sizeof(ffs_descriptors.hs_descs.intf),
            .bDescriptorType    = USB_DT_INTERFACE,
            .bNumEndpoints      = 2,
            .bInterfaceClass    = USB_CLASS_VENDOR_SPEC,
            .iInterface         = 1,
        },
        .bulk_in = {
            .bLength            = sizeof(ffs_descriptors.hs_descs.bulk_in),
            .bDescriptorType    = USB_DT_ENDPOINT,
            .bEndpointAddress   = 1 | USB_DIR_IN,
            .bmAttributes       = USB_ENDPOINT_XFER_BULK,
            .wMaxPacketSize     = htole16(FFS_BULK_MAXPACKET),
        },
        .bulk_out = {
            .bLength            = sizeof(ffs_descriptors.hs_descs.bulk_out),
            .bDescriptorType    = USB_DT_ENDPOINT,
            .bEndpointAddress   = 2 | USB_DIR_OUT,
            .bmAttributes       = USB_ENDPOINT_XFER_BULK,
            .wMaxPacketSize     = htole16(FFS_BULK_MAXPACKET),
        },
    },
};

static const struct {
    struct usb_functionfs_strings_head header;
    struct {
        __le16      code;
        const char  str1[sizeof(STR_INTERFACE)];
    } __attribute__((__packed__)) lang0;
} __attribute__((__packed__)) ffs_strings = {
    .header = {
        .magic      = htole32(FUNCTIONFS_STRINGS_MAGIC),
        .length     = htole32(sizeof(ffs_strings)),
        .str_count  = htole32(1),
        .lang_count = htole32(1),
    },
    .lang0 = {
        htole16(0x0409),
        STR_INTERFACE,
    },
};

/* =========================================================================
 * Global state.
 * ========================================================================= */

static struct demo_spk_ctx       *g_spk_ctx;
static struct hcusb_composite_gadget g_gadget;
static int                        g_usb_port;
static volatile bool              g_ffs_stop;
static pthread_t                  g_ffs_tid;
static bool                       g_ffs_tid_valid;
static int                        g_ffs_ep0_fd = -1;
static bool                       g_started;
static size_t                     g_ffs_split_read_len;
static int                        g_active_usb_port = -1;

/* =========================================================================
 * FFS loopback thread.
 *
 * Flow:
 *   1. Wait for /dev/ffs-loopback/ep0, created by composite_init pre_bind.
 *   2. Write descriptors and strings to trigger func_ffs.c ffs_ready_callback.
 *   3. Open ep1/ep2 after composite bind creates endpoint files.
 *   4. Poll ep0 events and run bulk loopback after the function is enabled.
 * ========================================================================= */

static int ffs_handle_ep0_event(int ep0, bool *connected)
{
    struct usb_functionfs_event ev;
    int ret;

    ret = read(ep0, &ev, sizeof(ev));
    if (ret < (int)sizeof(ev))
        return -EIO;

    switch (ev.type) {
    case FUNCTIONFS_SETUP:
        /* Stall all setup requests; this demo does not handle custom control transfers. */
        if (ev.u.setup.bRequestType & USB_DIR_IN)
            write(ep0, NULL, 0);
        else
            read(ep0, NULL, 0);
        break;
    case FUNCTIONFS_ENABLE:
        printf("[cm-demo1][ffs] bulk loopback enabled\n");
        *connected = true;
        break;
    case FUNCTIONFS_DISABLE:
        printf("[cm-demo1][ffs] bulk loopback disabled\n");
        *connected = false;
        break;
    default:
        break;
    }
    return 0;
}

static int ffs_wait_fd_event(int fd, short events, short *revents, const char *tag)
{
    struct pollfd pfd = {
        .fd = fd,
        .events = events,
    };
    int ret;

    ret = poll(&pfd, 1, -1);
    if (ret < 0) {
        int e = errno;
        printf("[cm-demo1][ffs] %s: poll ret=%d errno=%d\n", tag, ret, e);
        return -e;
    }
    if (ret == 0) {
        printf("[cm-demo1][ffs] %s: poll timeout ret=0\n", tag);
        return -ETIMEDOUT;
    }

    if (revents)
        *revents = pfd.revents;
    return 0;
}

static int ffs_read_out_frame(int ep_out, uint8_t *buf, size_t *total_out)
{
    size_t total = 0;

    while (!g_ffs_stop) {
        size_t read_len = g_ffs_split_read_len ? g_ffs_split_read_len : FFS_LOOPBACK_BUF_SZ;
        int n;

        if (read_len > (FFS_LOOPBACK_BUF_SZ - total))
            read_len = FFS_LOOPBACK_BUF_SZ - total;

        n = read(ep_out, buf + total, read_len);
        if (n < 0) {
            if (errno == EINTR)
                continue;
            return -errno;
        }

        if (n == 0)
            break;

        total += (size_t)n;

        if (!g_ffs_split_read_len)
            break;

        if ((size_t)n < read_len || total >= FFS_LOOPBACK_BUF_SZ)
            break;
    }

    *total_out = total;
    return 0;
}

static int ffs_write_in_frame(int ep_in, const uint8_t *buf, size_t total)
{
    size_t written = 0;

    while (!g_ffs_stop && written < total) {
        ssize_t n = write(ep_in, buf + written, total - written);

        if (n < 0) {
            if (errno == EINTR)
                continue;
            return -errno;
        }

        if (n == 0)
            continue;

        written += (size_t)n;
    }

    return 0;
}

static void *ffs_loopback_thread(void *arg)
{
    uint8_t *buf = NULL;
    int ep[3] = { -1, -1, -1 };
    bool connected = false;
    short revents = 0;
    int ret, i;

    (void)arg;

    buf = malloc(FFS_LOOPBACK_BUF_SZ);
    if (!buf) {
        printf("[cm-demo1][ffs] alloc loopback buf failed, size=%u\n",
               (unsigned int)FFS_LOOPBACK_BUF_SZ);
        goto out;
    }

    /* Step 1: wait for ep0, created by composite_init pre_bind. */
    while (!g_ffs_stop) {
        ep[0] = open(FFS_EP0_PATH, O_RDWR);
        if (ep[0] >= 0)
            break;
        usleep(20 * 1000); /* 20 ms */
    }
    if (g_ffs_stop)
        goto out;
    g_ffs_ep0_fd = ep[0];

    /* Step 2: write descriptors and strings to trigger ffs_ready_callback. */
    if (write(ep[0], &ffs_descriptors, sizeof(ffs_descriptors)) < 0) {
        printf("[cm-demo1][ffs] write descriptors failed: %d\n", errno);
        goto cleanup;
    }
    if (write(ep[0], &ffs_strings, sizeof(ffs_strings)) < 0) {
        printf("[cm-demo1][ffs] write strings failed: %d\n", errno);
        goto cleanup;
    }
    /* Step 3: wait for ep1/ep2, created after composite bind. */
    const char *ep_paths[2] = { FFS_EP1_PATH, FFS_EP2_PATH };
    for (i = 1; i <= 2; i++) {
        int retry = 100; /* Wait up to 2 seconds. */

        while (!g_ffs_stop && retry-- > 0) {
            ep[i] = open(ep_paths[i - 1], O_RDWR);
            if (ep[i] >= 0)
                break;
            usleep(20 * 1000);
        }
        if (ep[i] < 0) {
            printf("[cm-demo1][ffs] cannot open %s\n", ep_paths[i - 1]);
            goto cleanup;
        }
    }

    /* Step 4: event loop and loopback.
     *
     * poll() waits for ep0 and bulk endpoint events before read/write.
     * This matches a blocking I/O model and also verifies stop/deinit/disconnect wakeups.
     */
    while (!g_ffs_stop) {

        /* ep0 events, such as ENABLE, DISABLE, and SETUP. */
        ret = ffs_wait_fd_event(ep[0], POLLIN | POLLERR | POLLHUP, &revents, "ep0");
        if (ret < 0) {
            if (g_ffs_stop)
                break;
            goto cleanup;
        }

        ret = ffs_handle_ep0_event(ep[0], &connected);
        if (ret < 0) {
            if (ret != -EIO || errno != EAGAIN)
                break;
        }

        /* bulk loopback: read host-to-device data from ep2 and echo it to ep1. */
        if (connected) {
            size_t total = 0;

            ret = ffs_wait_fd_event(ep[2], POLLIN | POLLERR | POLLHUP, &revents, "bulk_out");
            if (ret < 0) {
                if (g_ffs_stop)
                    break;
                goto cleanup;
            }

            ret = ffs_read_out_frame(ep[2], buf, &total);
            if (ret < 0) {
                if (g_ffs_stop)
                    break;
                printf("[cm-demo1][ffs] bulk-out read error: %d\n", -ret);
                connected = false;
            } else if (total > 0) {
                ret = ffs_wait_fd_event(ep[1], POLLOUT | POLLERR | POLLHUP, &revents, "bulk_in");
                if (ret < 0) {
                    if (g_ffs_stop)
                        break;
                    goto cleanup;
                }

                ret = ffs_write_in_frame(ep[1], buf, total);
                if (ret < 0) {
                    printf("[cm-demo1][ffs] bulk-in write error: %d\n", -ret);
                    connected = false;
                }
            }
        }
    }

cleanup:
    /* Close order matters: close data endpoints first, then ep0.
     * Closing ep0 may trigger ffs_data_reset/clear; closing it too early can make
     * later endpoint closes hit driver assertions.
     */
    for (i = 2; i >= 0; i--) {
        if (g_ffs_stop && i == 0)
            continue;
        if (ep[i] >= 0) {
            close(ep[i]);
            if (i == 0)
                g_ffs_ep0_fd = -1;
            ep[i] = -1;
        }
    }
    if (buf) {
        free(buf);
        buf = NULL;
    }
out:
    printf("[cm-demo1][ffs] loopback thread exited\n");
    return NULL;
}

/* =========================================================================
 * Command entry.
 * ========================================================================= */

static void demo1_close_ffs_ep0(void)
{
    if (g_ffs_ep0_fd < 0)
        return;

    printf("g_cm_demo1: closing ep0 in main thread...\n");
    close(g_ffs_ep0_fd);
    g_ffs_ep0_fd = -1;
}

static void demo1_stop_ffs_thread(void)
{
    g_ffs_stop = true;

    if (g_ffs_tid_valid) {
        printf("g_cm_demo1: joining ffs thread...\n");
        pthread_join(g_ffs_tid, NULL);
        g_ffs_tid_valid = false;
        printf("g_cm_demo1: ffs thread joined.\n");
    }

    demo1_close_ffs_ep0();
}

static void demo1_cleanup_spk(void)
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
        g_spk_ctx->fd = -1;
    }

    free(g_spk_ctx);
    g_spk_ctx = NULL;
}

static int demo1_prepare_spk(const char *wav_path)
{
    g_spk_ctx = calloc(1, sizeof(*g_spk_ctx));
    if (!g_spk_ctx) {
        printf("g_cm_demo1: out of memory\n");
        return -ENOMEM;
    }

    g_spk_ctx->fd = open(wav_path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (g_spk_ctx->fd < 0) {
        printf("g_cm_demo1: cannot create %s\n", wav_path);
        demo1_cleanup_spk();
        return -errno;
    }

    g_spk_ctx->sample_rate     = 48000;
    g_spk_ctx->channels        = 2;
    g_spk_ctx->bits_per_sample = 16;
    g_spk_ctx->header_written  = false;

    g_spk_ctx->ctx.put_frame         = spk_put_frame;
    g_spk_ctx->ctx.on_config_changed = spk_on_config_changed;
    g_spk_ctx->ctx.on_stream_switch  = spk_on_stream_switch;
    return 0;
}

static int demo1_start_ffs_thread(void)
{
    pthread_attr_t attr;
    int ret;

    g_ffs_stop = false;
    g_ffs_tid_valid = false;
    g_ffs_ep0_fd = -1;

    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, 8192);
    ret = pthread_create(&g_ffs_tid, &attr, ffs_loopback_thread, NULL);
    pthread_attr_destroy(&attr);
    if (ret) {
        printf("g_cm_demo1: pthread_create failed: %d\n", ret);
        return ret;
    }

    g_ffs_tid_valid = true;
    return 0;
}

static void demo1_stop_running(void)
{
    int port = (g_active_usb_port >= 0) ? g_active_usb_port : g_usb_port;

    if (g_started) {
        printf("g_cm_demo1: hcusb_composite_deinit...\n");
        hcusb_composite_deinit(&g_gadget);
        printf("g_cm_demo1: hcusb_composite_deinit done.\n");
        g_started = false;
    }

    demo1_stop_ffs_thread();

    printf("g_cm_demo1: hcusb_set_mode(HOST)...\n");
    hcusb_set_mode((uint8_t)port, MUSB_HOST);
    printf("g_cm_demo1: hcusb_set_mode(HOST) done.\n");
    g_active_usb_port = -1;
}

static void demo1_help(void)
{
    printf("g_cm_demo1: Composite USB gadget demo ¡ª UAC1 Speaker (WAV) + FunctionFS Bulk Loopback\n");
    printf("  Usage: g_cm_demo1 [-p <port>] [-r [chunk]] [-s] <output_wav_path>\n");
    printf("  -p <port>    USB port number (default 0)\n");
    printf("  -r [chunk]   Enable FFS split-read; default chunk=%d bytes\n",
           FFS_DEFAULT_SPLIT_READ_CHUNK);
    printf("  -s           Stop and deinit\n");
    printf("  <wav_path>   Output WAV file path (e.g. /media/sda1/out.wav)\n");
    printf("\nHost side (Linux): open /dev/ttyUSBx or use bulk transfer tool.\n");
}

static int demo1_setup(int argc, char **argv)
{
    int argi;
    bool stop_only = false;
    const char *udc_name = NULL;
    const char *wav_path = NULL;
    int ret;

    g_usb_port = 0;
    g_ffs_split_read_len = 0;

    for (argi = 1; argi < argc; argi++) {
        const char *arg = argv[argi];

        if (!arg)
            continue;

        if (!strcmp(arg, "-h") || !strcmp(arg, "-H")) {
            demo1_help();
            return 0;
        }

        if (!strcmp(arg, "-p") || !strcmp(arg, "-P")) {
            if (argi + 1 >= argc) {
                demo1_help();
                return -EINVAL;
            }
            g_usb_port = atoi(argv[++argi]);
            udc_name = get_udc_name((uint8_t)g_usb_port);
            if (!udc_name) {
                printf("g_cm_demo1: invalid port %s\n", argv[argi]);
                return -EINVAL;
            }
            continue;
        }

        if (!strcmp(arg, "-r")) {
            g_ffs_split_read_len = FFS_DEFAULT_SPLIT_READ_CHUNK;
            if (argi + 1 < argc && argv[argi + 1] && argv[argi + 1][0] != '-') {
                char *end = NULL;
                unsigned long parsed = strtoul(argv[argi + 1], &end, 0);

                if (!end || *end != '\0' || parsed == 0 || parsed > FFS_LOOPBACK_BUF_SZ) {
                    printf("g_cm_demo1: invalid split-read chunk '%s'\n", argv[argi + 1]);
                    return -EINVAL;
                }
                g_ffs_split_read_len = (size_t)parsed;
                argi++;
            }
            continue;
        }

        if (!strcmp(arg, "-s") || !strcmp(arg, "-S")) {
            stop_only = true;
            continue;
        }

        if (arg[0] == '-') {
            demo1_help();
            return -EINVAL;
        }

        if (wav_path) {
            demo1_help();
            return -EINVAL;
        }
        wav_path = arg;
    }

    if (stop_only) {
        if (g_ffs_split_read_len) {
            printf("g_cm_demo1: ignore split-read option on stop path\n");
        }
        printf("g_cm_demo1: stopping...\n");
        demo1_stop_running();
        demo1_cleanup_spk();
        printf("g_cm_demo1: stopped\n");
        return 0;
    }

    if (!wav_path) {
        demo1_help();
        return -EINVAL;
    }

    if (!udc_name)
        udc_name = get_udc_name((uint8_t)g_usb_port);

    if (g_started || g_ffs_tid_valid || g_spk_ctx) {
        printf("g_cm_demo1: already running, use 'g_cm_demo1 -s' to stop first\n");
        return -EBUSY;
    }

    ret = demo1_prepare_spk(wav_path);
    if (ret)
        return ret;

    {
        static struct hcusb_uac1_cfg uac_cfg;
        static struct hcusb_ffs_cfg ffs_cfg;

        memset(&uac_cfg, 0, sizeof(uac_cfg));
        uac_cfg.spk_ctx = &g_spk_ctx->ctx;
        uac_cfg.function_name = DEMO1_UAC_DEFAULT_NAME;

        memset(&ffs_cfg, 0, sizeof(ffs_cfg));
        ffs_cfg.dev_name = "loopback";

        memset(&g_gadget, 0, sizeof(g_gadget));
        g_gadget.idVendor = 0xABCD;
        g_gadget.idProduct = 0x0002;
        g_gadget.manufacturer = "HiChip";
        g_gadget.product = "HC Composite Demo1: speaker + ffs loop back";
        g_gadget.serial = "20260319";
        /*
         * Configuration descriptor example:
         * - config_label is used as the configuration string and internal label.
         * - config_bmAttributes selects bus-powered/self-powered/remote wakeup.
         * - config_max_power_ma is in mA; the composite core converts it to bMaxPower.
         */
        g_gadget.config_label = "CM Demo1 Config";
        g_gadget.config_bmAttributes = USB_CONFIG_ATT_ONE;
        g_gadget.config_max_power_ma = 250;
        g_gadget.functions[0].type = &hcusb_func_uac1;
        g_gadget.functions[0].cfg = &uac_cfg;
        g_gadget.functions[1].type = &hcusb_func_ffs;
        g_gadget.functions[1].cfg = &ffs_cfg;
        g_gadget.num_functions = 2;
    }

    ret = demo1_start_ffs_thread();
    if (ret)
        goto err_close;

    printf("g_cm_demo1: starting composite gadget on %s...\n",
           udc_name ? udc_name : "(default)");
    ret = hcusb_composite_init(udc_name, &g_gadget);
    if (ret) {
        printf("g_cm_demo1: composite_init failed: %d\n", ret);
        goto err_close;
    }

    hcusb_set_mode((uint8_t)g_usb_port, MUSB_PERIPHERAL);
    g_started = true;
    g_active_usb_port = g_usb_port;

    printf("g_cm_demo1: running.\n"
           "  UAC1 speaker -> %s (48kHz, stereo, 16bit)\n"
           "  FunctionFS bulk loopback on /dev/ffs-loopback/ep1 / ep2\n"
           "  FFS split-read: %s (chunk=%lu)\n"
           "  Use 'g_cm_demo1 -s' to stop.\n",
           wav_path,
           g_ffs_split_read_len ? "enabled" : "disabled",
           (unsigned long)(g_ffs_split_read_len ? g_ffs_split_read_len : FFS_LOOPBACK_BUF_SZ));
    return 0;

err_close:
    demo1_stop_ffs_thread();
    demo1_cleanup_spk();
    hcusb_set_mode((uint8_t)g_usb_port, MUSB_HOST);
    g_active_usb_port = -1;
    return ret;
}

CONSOLE_CMD(g_cm_demo1, "usb", demo1_setup, CONSOLE_CMD_MODE_SELF,
            "Composite demo: UAC1 speaker (WAV) + FunctionFS bulk loopback")
