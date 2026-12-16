#define LOG_TAG "libuac"
#define ELOG_OUTPUT_LVL ELOG_LVL_INFO
#include <kernel/elog.h>

#include <stdlib.h>
#include <stdio.h>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <pthread.h>
#include <string.h>
#include <unistd.h>
#include <sys/types.h>
#include <kernel/delay.h>
#include <nuttx/fs/fs.h>
#include <hcuapi/usbuac.h>
#include <stdint.h>

/* WAV文件头结构 */
typedef struct {
    char riff[4];           // "RIFF"
    uint32_t file_size;     // 文件大小 - 8
    char wave[4];           // "WAVE"
    char fmt[4];            // "fmt "
    uint32_t fmt_size;      // fmt chunk大小 (16 for PCM)
    uint16_t audio_format;  // 1 = PCM
    uint16_t num_channels;  // 声道数
    uint32_t sample_rate;   // 采样率
    uint32_t byte_rate;     // 字节率 = sample_rate * num_channels * bits_per_sample / 8
    uint16_t block_align;   // 块对齐 = num_channels * bits_per_sample / 8
    uint16_t bits_per_sample; // 位深度
    char data[4];           // "data"
    uint32_t data_size;     // PCM数据大小
} wav_header_t;

/* 传递给线程的参数结构 */
struct uac_thread_params {
    int fd;
    uint32_t sample_rate;
    uint8_t channels;
    uint32_t bits_per_coded_sample;
};

static pthread_t uac_test_pthread_hdl;
static int fd_usbmic = -1;

/* 写入WAV文件头 */
static int write_wav_header(FILE *fp, uint32_t sample_rate, uint8_t channels, uint32_t bits_per_sample)
{
    wav_header_t header;
    uint32_t byte_rate;
    uint16_t block_align;

    if (!fp) {
        return -1;
    }

    /* 初始化WAV头 */
    memcpy(header.riff, "RIFF", 4);
    header.file_size = 0;  // 稍后更新
    memcpy(header.wave, "WAVE", 4);
    memcpy(header.fmt, "fmt ", 4);
    header.fmt_size = 16;  // PCM格式固定为16
    header.audio_format = 1;  // PCM格式
    header.num_channels = channels;
    header.sample_rate = sample_rate;

    byte_rate = sample_rate * channels * bits_per_sample / 8;
    block_align = channels * bits_per_sample / 8;

    header.byte_rate = byte_rate;
    header.block_align = block_align;
    header.bits_per_sample = bits_per_sample;
    memcpy(header.data, "data", 4);
    header.data_size = 0;  // 稍后更新

    /* 写入WAV头 */
    if (fwrite(&header, sizeof(wav_header_t), 1, fp) != 1) {
        log_e("Failed to write WAV header\n");
        return -1;
    }

    return 0;
}

/* 更新WAV文件头中的文件大小和数据大小 */
static int update_wav_header(FILE *fp, uint32_t data_size)
{
    uint32_t file_size;
    long current_pos;

    if (!fp) {
        return -1;
    }

    /* 保存当前位置 */
    current_pos = ftell(fp);
    if (current_pos < 0) {
        return -1;
    }

    /* 计算文件大小 (不包括前8字节) */
    file_size = data_size + sizeof(wav_header_t) - 8;

    /* 更新RIFF文件大小 (偏移4字节) */
    if (fseek(fp, 4, SEEK_SET) != 0) {
        return -1;
    }
    if (fwrite(&file_size, sizeof(uint32_t), 1, fp) != 1) {
        return -1;
    }

    /* 更新data chunk大小 (偏移40字节) */
    if (fseek(fp, 40, SEEK_SET) != 0) {
        return -1;
    }
    if (fwrite(&data_size, sizeof(uint32_t), 1, fp) != 1) {
        return -1;
    }

    /* 恢复文件位置 */
    if (fseek(fp, current_pos, SEEK_SET) != 0) {
        return -1;
    }

    return 0;
}

static void *uac_test_pthread(void *arg)
{
    // #define TEST_WAV_FILE   "/media/sda1/tt.wav"
    #define TEST_WAV_FILE   "/media/mmcblk0/tt.wav"

    struct uac_thread_params *params = (struct uac_thread_params *)arg;
    AvPktHd pkthd = { 0 };
    int index, ret;
    int fd = params->fd;
    uint8_t *pkg = NULL;
    uint32_t pkg_maxlen = 300 * 1024;
    uint32_t pkg_len;
    uint32_t total_len;
    uint32_t total_pcm_size = 0;  // 累计PCM数据大小
    struct pollfd events;
    int wav_header_written = 0;  // 标记是否已写入WAV头

    FILE *fp = fopen(TEST_WAV_FILE, "w+");
    if (!fp) {
        log_e("Failed to open %s\n", TEST_WAV_FILE);
        goto __uac_pthread_exit;
    }

    /* 写入WAV文件头 */
    if (write_wav_header(fp, params->sample_rate, params->channels, params->bits_per_coded_sample) < 0) {
        log_e("Failed to write WAV header\n");
        fclose(fp);
        fp = NULL;
        goto __uac_pthread_exit;
    }
    wav_header_written = 1;
    log_i("WAV header written: rate=%lu, channels=%u, bits=%lu\n",
          (unsigned long)params->sample_rate, params->channels, (unsigned long)params->bits_per_coded_sample);

    pkg = malloc(pkg_maxlen);
    if(!pkg) {
        log_e("uac_test_pthread: Failed to malloc %lu memory !!\n", pkg_maxlen);
        goto __uac_pthread_exit;
    }

    index = 0;
    total_len = 0;

    events.fd = fd;
    events.events = POLLIN | POLLRDNORM | POLLHUP;

    while(1) {
        if(poll(&events, 1, -1) < 0) {
            log_e("[Error] poll timeout !!\n");
            goto __uac_pthread_exit;
        }

        if(events.revents & POLLHUP) {
            log_i(" shut down /dev/usbmic0 \n");
            goto __uac_pthread_exit;
        }

        ret = read(fd, &pkthd, sizeof(AvPktHd));
        if(ret != sizeof(AvPktHd)) {
            log_e(" read kshm header error (%d/%lu)\n", ret, sizeof(AvPktHd));
            continue;
        }

        ret = read(fd, pkg + total_len, pkthd.size);
        if(ret != pkthd.size) {
            log_e(" read kshm data error (%d/%d)\n", ret, pkthd.size);
            continue;
        }

        total_len += pkthd.size;
        if(total_len > pkg_maxlen * 0.8) {
            if(fp) {
                printf(" write %s %lu bytes (total PCM: %lu bytes)\n", TEST_WAV_FILE, (unsigned long)total_len, (unsigned long)(total_pcm_size + total_len));
                fwrite(pkg, total_len, 1, fp);
                total_pcm_size += total_len;
                fflush(fp);
                /* 注意：这里不关闭文件，保持追加模式 */
            }
            total_len = 0;
        }
    }

__uac_pthread_exit:
    /* 写入剩余的PCM数据 */
    if(fp && total_len > 0 && pkg) {
        printf(" write remaining %lu bytes to %s\n", (unsigned long)total_len, TEST_WAV_FILE);
        fwrite(pkg, total_len, 1, fp);
        total_pcm_size += total_len;
    }

    /* 更新WAV文件头中的文件大小和数据大小 */
    if(fp && wav_header_written) {
        if (update_wav_header(fp, total_pcm_size) < 0) {
            log_e("Failed to update WAV header\n");
        } else {
            log_i("WAV file completed: total PCM size = %lu bytes\n", (unsigned long)total_pcm_size);
        }
        fclose(fp);
    }

    if(pkg)
        free(pkg);

    /* 释放参数结构 */
    if(params)
        free(params);

    return NULL;
}

int uac_test_start(int argc, char **argv)
{
    struct usbuac_config config;
    int fd, ret = 0;

    fd = open("/dev/usbmic0", O_RDWR);
    if(fd < 0) {
        log_e("Cannot open /dev/usbmic0\n");
        ret = -1;
        goto __uac_exit;
    }

    // config.channels = 1;
    // config.bits_per_coded_sample = 16;
    // config.sample_rate = 44100;
    // ret = ioctl(fd, USBUAC_MIC_SET_CONFIG, &config);
    // if(ret) {
    //     log_e("Fail to access ioctl cmd USBUAC_MIC_GET_CONFIG\n");
    //     goto __uac_exit;
    // }

    memset(&config, 0, sizeof(config));
    ret = ioctl(fd, USBUAC_MIC_GET_CONFIG, &config);
    if(ret) {
        log_e("Fail to access ioctl cmd USBUAC_MIC_GET_CONFIG\n");
        goto __uac_exit;
    }
    printf("usb microphone -- rate:%u, channels:%u, bits:%u \n",
        (unsigned int)config.sample_rate, config.channels, (unsigned int)config.bits_per_coded_sample);

    /* 分配参数结构并传递给线程 */
    struct uac_thread_params *params = malloc(sizeof(struct uac_thread_params));
    if (!params) {
        log_e("Failed to allocate thread parameters\n");
        ret = -1;
        goto __uac_exit;
    }
    params->fd = fd;
    params->sample_rate = config.sample_rate;
    params->channels = config.channels;
    params->bits_per_coded_sample = config.bits_per_coded_sample;

    ret = ioctl(fd, USBUAC_MIC_START, NULL);
    if(ret) {
        log_e("Fail to start usb microphone\n");
        free(params);
        goto __uac_exit;
    }

    printf("usb microphone pthread create\n");
    if (pthread_create(&uac_test_pthread_hdl, NULL, uac_test_pthread, (void *)params) != 0) {
        log_e("Failed to create uac libusb pthread\n");
        free(params);
        goto __uac_exit;
    }

    printf("usb microphone start\n");

    fd_usbmic = fd;
    return 0;

__uac_exit:
    if(fd > 0)
        close(fd);
    return ret;
}

int uac_test_stop(int argc, char **argv)
{
    int ret;

    if(fd_usbmic < 0)
        return 0;

    printf(" stop usb microphone\n");
    ret = ioctl(fd_usbmic, USBUAC_MIC_STOP, NULL);
    if(ret) {
        log_e("Fail to start usb microphone\n");
        return -1;
    }

    printf(" wait for usb mic pthread exit\n");
    pthread_join(uac_test_pthread_hdl, NULL);

    printf(" close /dev/usbmic0\n");
    close(fd_usbmic);
    fd_usbmic = -1;
    return 0;
}

#include <kernel/lib/console.h>
CONSOLE_CMD(uac_start, NULL, uac_test_start, CONSOLE_CMD_MODE_SELF, "libuac example")
CONSOLE_CMD(uac_stop, NULL, uac_test_stop, CONSOLE_CMD_MODE_SELF, "libuac example")
