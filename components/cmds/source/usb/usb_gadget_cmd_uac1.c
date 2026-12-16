#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <getopt.h>
#include <string.h>
#include <unistd.h>
#include <stdbool.h>
#include <kernel/lib/console.h>
#include <linux/bitops.h>
#include <linux/bits.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <nuttx/fs/dirent.h>
#include <nuttx/fs/fs.h>
#include <nuttx/mtd/mtd.h>
#include <string.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <kernel/elog.h>
#include <kernel/drivers/hcusb.h>
#include <sys/ioctl.h>

#include <hcuapi/common.h>
#include <hcuapi/kshm.h>

#define UAC_SPK_WAV_HEADER_SIZE 44
#define UAC_SPK_WAV_RIFF_MAGIC  0x46464952 /* "RIFF" */
#define UAC_SPK_WAV_WAVE_MAGIC  0x45564157 /* "WAVE" */
#define UAC_SPK_WAV_FMT_MAGIC   0x20746d66 /* "fmt " */
#define UAC_SPK_WAV_DATA_MAGIC  0x61746164 /* "data" */
#define UAC_SPK_WAV_PCM_FORMAT  1

struct uac_spk_wav_header {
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

static struct __uac_demo_st {
    uint8_t *buf_mircophone;
} g_uac_demo;

static char g_uac_spk_wav_path[256];
static int g_uac_spk_fd = -1;
static size_t g_uac_spk_pcm_bytes;
static size_t g_uac_spk_total_pcm_bytes;
static bool g_uac_spk_header_written;

/* 与 UAC 设备当前配置一致：1ms 字节数整数倍发往驱动；由 g_uac 的 -r/-c 指定 */
static int g_uac_rate = 48000;      /* 采样率，如 48000/44100/16000 */
static int g_uac_channels = 2;       /* 通道数 1 或 2 */

/* pattern 模式：每帧按 1ms 字节数整数倍填充递增 16-bit 样本，便于 PC 端比对 */
static uint32_t g_pattern_frame_idx;

static void uac_spk_write_wav_header(int wav_fd, uint32_t sample_rate,
                     uint16_t channels, uint16_t bits,
                     uint32_t data_size)
{
    struct uac_spk_wav_header hdr;
    uint32_t file_size = (uint32_t)(sizeof(hdr) + data_size);

    memset(&hdr, 0, sizeof(hdr));
    hdr.riff_magic = UAC_SPK_WAV_RIFF_MAGIC;
    hdr.file_size = file_size - 8;
    hdr.wave_magic = UAC_SPK_WAV_WAVE_MAGIC;
    hdr.fmt_magic = UAC_SPK_WAV_FMT_MAGIC;
    hdr.fmt_size = 16;
    hdr.audio_format = UAC_SPK_WAV_PCM_FORMAT;
    hdr.num_channels = channels;
    hdr.sample_rate = sample_rate;
    hdr.bits_per_sample = bits;
    hdr.byte_rate = sample_rate * channels * (bits / 8);
    hdr.block_align = channels * (bits / 8);
    hdr.data_magic = UAC_SPK_WAV_DATA_MAGIC;
    hdr.data_size = data_size;

    if (lseek(wav_fd, 0, SEEK_SET) != 0) {
        return;
    }
    write(wav_fd, &hdr, sizeof(hdr));
}

static void uac_spk_start_stream(void)
{
    int fd;

    if (g_uac_spk_wav_path[0] == '\0') {
        printf("[g_uac] wav path is empty, return\n");
        return;
    }

    printf("[g_uac] start_stream: save wav file: %s\n", g_uac_spk_wav_path);

    fd = open(g_uac_spk_wav_path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) {
        printf("[g_uac] cannot create speaker wav file: %s\n",
               g_uac_spk_wav_path);
        return;
    }

    g_uac_spk_fd = fd;
    g_uac_spk_pcm_bytes = 0;
    g_uac_spk_total_pcm_bytes = 0;
    g_uac_spk_header_written = true;

    uac_spk_write_wav_header(g_uac_spk_fd,
                 (uint32_t)g_uac_rate,
                 (uint16_t)g_uac_channels,
                 16,
                 0);

    if (lseek(g_uac_spk_fd, UAC_SPK_WAV_HEADER_SIZE, SEEK_SET) !=
        (off_t)UAC_SPK_WAV_HEADER_SIZE) {
        printf("[g_uac] seek speaker wav data offset failed\n");
    }

    printf("[g_uac] speaker wav recording to %s "
           "(rate=%d, ch=%d, bits=16)\n",
           g_uac_spk_wav_path, g_uac_rate, g_uac_channels);
}

static void uac_spk_stop_stream(void)
{
    if (g_uac_spk_fd < 0) {
        return;
    }

    uac_spk_write_wav_header(g_uac_spk_fd,
                 (uint32_t)g_uac_rate,
                 (uint16_t)g_uac_channels,
                 16,
                 (uint32_t)g_uac_spk_pcm_bytes);
    close(g_uac_spk_fd);
    printf("[g_uac] stop_stream: data_bytes=%u (file=%s)\n",
           (unsigned int)g_uac_spk_pcm_bytes, g_uac_spk_wav_path);
    g_uac_spk_fd = -1;
    g_uac_spk_pcm_bytes = 0;
    g_uac_spk_total_pcm_bytes = 0;
    g_uac_spk_header_written = false;
}

static int uac_mircophone_hook(uint8_t **frame, int *frame_sz)
{
    uint8_t *buf = g_uac_demo.buf_mircophone;
    /* 1ms 字节数 = (rate/1000) * channels * 2(16bit)；2ms 一帧，须为驱动 1ms 的整数倍 */
    const int bytes_per_ms = (g_uac_rate / 1000) * g_uac_channels * 2;
    const int chunk = bytes_per_ms * 2; /* 2ms */
    const int nsamples = chunk / 2;    /* 16-bit 样本数（单声道或 L/R 交错） */
    uint16_t *buf16 = (uint16_t *)buf;
    int i;

    if (!buf || bytes_per_ms <= 0) {
        *frame = NULL;
        *frame_sz = 0;
        return -1;
    }

    /* 每帧 nsamples 个连续递增值；立体声时主机按 [L,R] 解析为 L=偶 R=奇 */
    for (i = 0; i < nsamples; i++) {
        buf16[i] = (uint16_t)((g_pattern_frame_idx * nsamples + i) & 0xFFFFU);
    }
    g_pattern_frame_idx++;

    *frame = buf;
    *frame_sz = chunk;
    return 0;
}


static int uac_speaker_hook(uint8_t *frame, int frame_sz)
{
    ssize_t n;

    if (g_uac_spk_fd < 0 || !frame || frame_sz <= 0) {
        printf("[g_uac] speaker_hook: fd=%d frame=%p frame_sz=%d, skip\n",
               g_uac_spk_fd, frame, frame_sz);
        return 0;
    }

    // printf("[g_uac] speaker_hook: write frame_sz=%d\n", frame_sz);
    n = write(g_uac_spk_fd, frame, (size_t)frame_sz);
    if (n > 0) {
        g_uac_spk_pcm_bytes += (size_t)n;
        // printf("[g_uac] speaker_hook: wrote=%d, pcm_bytes=%u\n",
        //        (int)n, (unsigned int)g_uac_spk_pcm_bytes);
    } else {
        printf("[g_uac] write speaker wav failed\n");
        return -1;
    }

    return 0;
}


static int av_switch_hook(usb_av_dev_t dev, bool is_on)
{
    switch(dev) {
        case uvc_cam_dev:
            printf("[av demo] camera %s\n", is_on ? "power on" : "power off");
            break;
        case uac_speaker_dev:
            printf("[av demo] speaker %s\n", is_on ? "power on" : "power off");
            if (is_on)
                uac_spk_start_stream();
            else
                uac_spk_stop_stream();
            break;
        case uac_mic_dev:
            printf("[av demo] microphone %s\n", is_on ? "power on" : "power off");
            if (is_on)
                g_pattern_frame_idx = 0; /* pattern 模式：每次开流从 0 开始 */
            break;
    }
    return 0;
}


static void usbd_uac_help_info(void)
{
    printf("usb device mode : uac (mic pattern for PC recording test)\n");
    printf("  -p <port>   usb port (e.g. 0)\n");
    printf("  <spk.wav>  output wav path for speaker (default /media/sda1/spk.wav)\n");
    printf("  -s         stop uac gadget\n");
    printf("  -h         this help\n");
    printf("Example: usb g_uac -p 0 /media/sda1/spk.wav\n");
}


int setup_usbd_uac1(int argc, char **argv)
{
    char ch;
    const char *udc_name = NULL;
    int usb_port = 0;

    opterr = 0;
    optind = 0;

    /* 默认与常见 build 一致：48k 立体声 */
    g_uac_rate = 48000;
    g_uac_channels = 2;

    memset(g_uac_spk_wav_path, 0, sizeof(g_uac_spk_wav_path));
    strncpy(g_uac_spk_wav_path, "/media/sda1/spk.wav",
        sizeof(g_uac_spk_wav_path) - 1);
    g_uac_spk_fd = -1;
    g_uac_spk_pcm_bytes = 0;
    g_uac_spk_total_pcm_bytes = 0;
    g_uac_spk_header_written = false;

    while ((ch = getopt(argc, argv, "hHsSp:P:")) != EOF) {
        switch(ch) {
            case 'h' :
            case 'H' :
                usbd_uac_help_info();
                return 0;
            case 'p' :
            case 'P' :
                usb_port = atoi(optarg);
                udc_name = get_udc_name(usb_port);
                if(udc_name == NULL){
                    printf("[error] parameter(-p {usb_port}) error, "
                        "please check for help information(cmd: g_uac -h)\n");
                    return -1;
                }
                printf("==> set usb#%u as uac1 demo gadget (mic pattern)\n", usb_port);
                break;
            case 's' :
            case 'S' :
                uac_spk_stop_stream();
                hcusb_gadget_uac_deinit();
                free(g_uac_demo.buf_mircophone);
                g_uac_demo.buf_mircophone = NULL;
                printf(" exit uac gadget demo\n");
                return 0;
            default:
                break;
        }
    }

    if (optind < argc) {
        memset(g_uac_spk_wav_path, 0, sizeof(g_uac_spk_wav_path));
        strncpy(g_uac_spk_wav_path, argv[optind],
            sizeof(g_uac_spk_wav_path) - 1);
    }

    printf("==> UAC mic: rate=%d channels=%d (chunk 2ms, must match menuconfig UAC config)\n",
           g_uac_rate, g_uac_channels);
    printf("==> UAC spk: wav path=%s (fixed 16bit PCM)\n", g_uac_spk_wav_path);

    g_uac_demo.buf_mircophone = malloc(10 * 1024);
    if (!g_uac_demo.buf_mircophone) {
        printf(" ==> Cannot malloc buf_mircophone\n");
        return -1;
    }

    if(!udc_name)
        hcusb_gadget_uac_init(av_switch_hook,
                            uac_mircophone_hook,
                            uac_speaker_hook);
    else
        hcusb_gadget_uac_specified_init(udc_name,
                            av_switch_hook,
                            uac_mircophone_hook,
                            uac_speaker_hook);

    hcusb_set_mode(usb_port, MUSB_PERIPHERAL);

    return 0;
}

CONSOLE_CMD(g_uac, "usb", setup_usbd_uac1, CONSOLE_CMD_MODE_SELF,
	    "setup USB as UAC device (mic pattern); -p port -r rate -c channels, see g_uac -h")
