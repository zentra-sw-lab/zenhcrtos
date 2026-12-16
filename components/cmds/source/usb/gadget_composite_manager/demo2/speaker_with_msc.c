/*
 * demo2/speaker_with_msc.c - Composite Manager demo:
 * UAC1 speaker-only WAV capture + MSC single LUN.
 *
 * Command:
 *   g_cm_demo2 [-p <usb_port>] [-s] <output_wav_path>
 *
 * Examples:
 *   g_cm_demo2 -p 0 /media/sda1/out.wav
 *   g_cm_demo2 -s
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

#include <nuttx/drivers/ramdisk.h>
#include <fsutils/mkfatfs.h>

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
#define DEMO2_UAC_DEFAULT_NAME "USB Audio Device"

#define DEMO2_RAMDISK_MINOR      11
#define DEMO2_RAMDISK_SECTSIZE   512U
#define DEMO2_RAMDISK_SIZE_BYTES (10U * 1024U * 1024U)
#define DEMO2_RAMDISK_NSECTORS   (DEMO2_RAMDISK_SIZE_BYTES / DEMO2_RAMDISK_SECTSIZE)
#define DEMO2_RAMDISK_PATH       "/dev/ram11"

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
    uint32_t                   frame_count;
    size_t                     pcm_written;
    size_t                     total_pcm;
    bool                       header_written;
};

static struct demo_spk_ctx *g_spk_ctx;
static struct hcusb_composite_gadget g_gadget;
static int g_usb_port;
static bool g_started;
static uint8_t *g_ramdisk_buf;
static int g_active_usb_port = -1;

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
        printf("g_cm_demo2: put frame into wave file failed !\n");
        return -1;
    }

    c->frame_count++;
    c->pcm_written += (size_t)frame_sz;
    // if ((c->frame_count % 50U) == 0U) {
    //     printf("[cm-demo2] spk_put_frame: frames=%u, period_bytes=%u\n",
    //            (unsigned)c->frame_count, (unsigned)c->pcm_written);
    // }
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

    printf("[cm-demo2] UAC config: %u Hz, %u ch, %u bit, streaming=%d\n",
           (unsigned)cfg->sample_rate, (unsigned)cfg->channels,
           (unsigned)cfg->bits_per_sample, cfg->is_streaming ? 1 : 0);
    return 0;
}

static int spk_on_stream_switch(struct uac_speaker_context *ctx, bool is_on)
{
    struct demo_spk_ctx *c = (struct demo_spk_ctx *)ctx;

    printf("[cm-demo2] UAC stream %s\n", is_on ? "ON" : "OFF");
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

static void demo2_help(void)
{
    printf("g_cm_demo2: Composite USB gadget demo â€?UAC1 Speaker (WAV) + MSC\n");
    printf("  Usage: g_cm_demo2 [-p <port>] [-s] <output_wav_path>\n");
    printf("  -p <port>    USB port number (default 0)\n");
    printf("  -s           Stop and deinit\n");
    printf("  <wav_path>   Output WAV file path (e.g. /media/sda1/out.wav)\n");
}

static void demo2_cleanup_spk(void)
{
    if (!g_spk_ctx)
        return;

    if (g_spk_ctx->fd >= 0) {
        off_t file_size = -1;
        size_t total = g_spk_ctx->total_pcm + g_spk_ctx->pcm_written;
        if (g_spk_ctx->header_written) {
            write_wav_header(g_spk_ctx->fd,
                             g_spk_ctx->sample_rate,
                             g_spk_ctx->channels,
                             g_spk_ctx->bits_per_sample,
                             (uint32_t)total);
        }
        file_size = lseek(g_spk_ctx->fd, 0, SEEK_END);
        if (file_size >= 0) {
            printf("g_cm_demo2: wav bytes before close = %lld\n", (long long)file_size);
        } else {
            printf("g_cm_demo2: get wav size failed before close\n");
        }
        close(g_spk_ctx->fd);
        printf("g_cm_demo2: cleanup speaker wav\n");
    }

    free(g_spk_ctx);
    g_spk_ctx = NULL;
}

static int demo2_prepare_ramdisk(void)
{
    struct fat_format_s fmt = FAT_FORMAT_INITIALIZER;
    int ret;

    if (g_ramdisk_buf)
        return 0;

    g_ramdisk_buf = malloc(DEMO2_RAMDISK_SIZE_BYTES);
    if (!g_ramdisk_buf) {
        printf("g_cm_demo2: alloc ramdisk buffer failed, size=%u\n",
               (unsigned)DEMO2_RAMDISK_SIZE_BYTES);
        return -ENOMEM;
    }

    memset(g_ramdisk_buf, 0, DEMO2_RAMDISK_SIZE_BYTES);

    ret = ramdisk_register(DEMO2_RAMDISK_MINOR, g_ramdisk_buf,
                           DEMO2_RAMDISK_NSECTORS, DEMO2_RAMDISK_SECTSIZE,
                           RDFLAG_WRENABLED | RDFLAG_FUNLINK);
    if (ret < 0) {
        printf("g_cm_demo2: ramdisk_register(%s) failed: %d\n",
               DEMO2_RAMDISK_PATH, ret);
        free(g_ramdisk_buf);
        g_ramdisk_buf = NULL;
        return ret;
    }

    ret = mkfatfs(DEMO2_RAMDISK_PATH, &fmt);
    if (ret < 0) {
        printf("g_cm_demo2: mkfatfs(%s) failed: %d\n",
               DEMO2_RAMDISK_PATH, ret);
        unlink(DEMO2_RAMDISK_PATH);
        g_ramdisk_buf = NULL;
        return ret;
    }

    printf("g_cm_demo2: ramdisk ready: %s (%u bytes FAT)\n",
           DEMO2_RAMDISK_PATH, (unsigned)DEMO2_RAMDISK_SIZE_BYTES);
    return 0;
}

static void demo2_cleanup_ramdisk(void)
{
    if (!g_ramdisk_buf)
        return;

    if (unlink(DEMO2_RAMDISK_PATH) < 0)
        printf("g_cm_demo2: unlink(%s) failed: %d\n",
               DEMO2_RAMDISK_PATH, errno);
    else
        printf("g_cm_demo2: ramdisk released: %s\n", DEMO2_RAMDISK_PATH);

    g_ramdisk_buf = NULL;
}

static int demo2_setup(int argc, char **argv)
{
    int ch;
    const char *udc_name = NULL;
    const char *wav_path = NULL;
    int ret;

    g_usb_port = 0;
    opterr = 0;
    optind = 0;

    while ((ch = getopt(argc, argv, "hHsSp:P:")) != -1) {
        switch (ch) {
        case 'h':
        case 'H':
            demo2_help();
            return 0;
        case 'p':
        case 'P':
            g_usb_port = atoi(optarg);
            udc_name = get_udc_name((uint8_t)g_usb_port);
            if (!udc_name) {
                printf("g_cm_demo2: invalid port %s\n", optarg);
                return -1;
            }
            break;
        case 's':
        case 'S':
            if (g_started) {
                int port = (g_active_usb_port >= 0) ? g_active_usb_port : g_usb_port;

                hcusb_composite_deinit(&g_gadget);
                hcusb_set_mode((uint8_t)port, MUSB_HOST);
                g_started = false;
                g_active_usb_port = -1;
            }
            demo2_cleanup_spk();
            demo2_cleanup_ramdisk();
            printf("g_cm_demo2: stopped\n");
            return 0;
        default:
            break;
        }
    }

    if (optind >= argc) {
        demo2_help();
        return -1;
    }
    wav_path = argv[optind];

    if (!udc_name)
        udc_name = get_udc_name((uint8_t)g_usb_port);

    if (g_started || g_spk_ctx || g_ramdisk_buf) {
        printf("g_cm_demo2: already running, use 'g_cm_demo2 -s' to stop first\n");
        return -EBUSY;
    }

    g_spk_ctx = calloc(1, sizeof(*g_spk_ctx));
    if (!g_spk_ctx) {
        printf("g_cm_demo2: out of memory\n");
        return -1;
    }

    g_spk_ctx->fd = open(wav_path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (g_spk_ctx->fd < 0) {
        printf("g_cm_demo2: cannot create %s\n", wav_path);
        demo2_cleanup_spk();
        return -1;
    }

    ret = demo2_prepare_ramdisk();
    if (ret) {
        demo2_cleanup_spk();
        return ret;
    }

    g_spk_ctx->sample_rate = 48000;
    g_spk_ctx->channels = 2;
    g_spk_ctx->bits_per_sample = 16;
    g_spk_ctx->ctx.put_frame = spk_put_frame;
    g_spk_ctx->ctx.on_config_changed = spk_on_config_changed;
    g_spk_ctx->ctx.on_stream_switch = spk_on_stream_switch;

    static struct hcusb_uac1_cfg uac_cfg;
    static struct hcusb_msc_cfg msc_cfg;

    memset(&uac_cfg, 0, sizeof(uac_cfg));
    /* Speaker-only: keep mic_ctx NULL and set spk_ctx. */
    uac_cfg.spk_ctx = &g_spk_ctx->ctx;
    uac_cfg.function_name = DEMO2_UAC_DEFAULT_NAME;

    memset(&msc_cfg, 0, sizeof(msc_cfg));
    msc_cfg.lun_paths[0] = DEMO2_RAMDISK_PATH;
    msc_cfg.num_luns = 1;
    /* removable/cdrom/ro use CM defaults; user space only needs to set the LUN path. */

    memset(&g_gadget, 0, sizeof(g_gadget));
    g_gadget.idVendor = 0xABCD;
    g_gadget.idProduct = 0x0003;
    g_gadget.manufacturer = "HiChip";
    g_gadget.product = "HC Composite Demo2: speaker + msc";
    g_gadget.serial = "20260403";
    /*
     * Configuration descriptor example:
     * - config_label is used as the configuration string and internal label.
     * - config_bmAttributes selects bus-powered/self-powered/remote wakeup.
     * - config_max_power_ma is in mA; the composite core converts it to bMaxPower.
     */
    g_gadget.config_label = "CM Demo2 Config";
    g_gadget.config_bmAttributes = USB_CONFIG_ATT_ONE;
    g_gadget.config_max_power_ma = 250;
    g_gadget.functions[0].type = &hcusb_func_uac1;
    g_gadget.functions[0].cfg = &uac_cfg;
    g_gadget.functions[1].type = &hcusb_func_msc;
    g_gadget.functions[1].cfg = &msc_cfg;
    g_gadget.num_functions = 2;

    ret = hcusb_composite_init(udc_name, &g_gadget);
    if (ret) {
        printf("g_cm_demo2: composite_init failed: %d\n", ret);
        demo2_cleanup_spk();
        demo2_cleanup_ramdisk();
        hcusb_set_mode((uint8_t)g_usb_port, MUSB_HOST);
        g_active_usb_port = -1;
        return ret;
    }

    hcusb_set_mode((uint8_t)g_usb_port, MUSB_PERIPHERAL);
    g_started = true;
    g_active_usb_port = g_usb_port;

    printf("g_cm_demo2: running.\n"
           "  UAC1 speaker -> %s\n"
           "  MSC LUN0 -> %s (10MB FAT ramdisk)\n"
           "  Use 'g_cm_demo2 -s' to stop.\n",
           wav_path, DEMO2_RAMDISK_PATH);
    return 0;
}

CONSOLE_CMD(g_cm_demo2, "usb", demo2_setup, CONSOLE_CMD_MODE_SELF,
            "Composite demo2: UAC1 speaker (WAV) + MSC")
