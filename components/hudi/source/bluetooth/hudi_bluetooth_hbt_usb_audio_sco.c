#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <pthread.h>
#include <errno.h>
#include <unistd.h>

#include <hudi_log.h>
#include <hudi_snd_i2si.h>
#include <hudi_snd_i2sitx.h>
#include "hudi_bluetooth_hbt_usb_audio_sco.h"

#ifdef HUDI_BLUETOOTH_USE_HBT_USB

#define HUDI_HBT_USB_SCO_CHANNELS     1U
#define HUDI_HBT_USB_SCO_BITDEPTH     16U
#define HUDI_HBT_USB_SCO_SOURCE_RATE  48000U
#define HUDI_HBT_USB_SCO_REC_PERIOD   1536U
#define HUDI_HBT_USB_SCO_REC_BUF_SZ   4096U
#define HUDI_HBT_USB_MAX_FEED_RETRY   3

#if defined(__GNUC__)
void *audio_resample_init(struct snd_pcm_params *params) __attribute__((weak));
void audio_resample_deinit(void *rescale) __attribute__((weak));
int audio_resample(void *handle, snd_pcm_uframes_t frames, void *in,
    void **out, int *out_format, int *out_access, int pts_in, int *pts_out) __attribute__((weak));
#endif

typedef struct {
    hudi_handle sco_tx;
    hudi_handle sco_rx;
    int sco_tx_started;
    int sco_rx_started;
    unsigned int sco_sample_rate;
    uint8_t sco_tx_pending[8192];
    size_t sco_tx_pending_len;
    uint8_t *sco_record_source_buffer;
    uint32_t sco_record_source_buffer_len;
    void *sco_resample_handle;
    int sco_feed_failures;
    int sco_log_count;
} hudi_bluetooth_hbt_usb_sco_audio_ctx_t;

static pthread_mutex_t g_hudi_bluetooth_sco_audio_mutex = PTHREAD_MUTEX_INITIALIZER;
static hudi_bluetooth_hbt_usb_sco_audio_ctx_t g_hudi_bluetooth_sco_audio_ctx = { 0 };

static unsigned int _hudi_bluetooth_hbt_usb_sco_period_bytes(unsigned int sco_sample_rate)
{
    if (sco_sample_rate >= 16000U) {
        return 1920U;
    }
    return 960U;
}

static void _hudi_bluetooth_audio_build_pcm_params(struct snd_pcm_params *params,
    unsigned int sample_rate, unsigned int channels, unsigned int bitdepth,
    unsigned int period_size, unsigned int pcm_source)
{
    memset(params, 0, sizeof(*params));
    params->access = SND_PCM_ACCESS_RW_INTERLEAVED;
    params->format = SND_PCM_FORMAT_S16_LE;
    params->align = SND_PCM_ALIGN_LEFT;
    params->rate = sample_rate;
    params->channels = channels;
    params->bitdepth = bitdepth;
    params->period_size = period_size;
    params->periods = 8;
    params->start_threshold = period_size / 2;
    params->sync_mode = AVSYNC_TYPE_FREERUN;
    params->pcm_source = pcm_source;
}

static void _hudi_bluetooth_hbt_usb_close_sco_audio_locked(void)
{
    if (g_hudi_bluetooth_sco_audio_ctx.sco_tx) {
        (void)hudi_snd_i2sitx_close(g_hudi_bluetooth_sco_audio_ctx.sco_tx);
        g_hudi_bluetooth_sco_audio_ctx.sco_tx = NULL;
    }
    if (g_hudi_bluetooth_sco_audio_ctx.sco_rx) {
        (void)hudi_snd_i2si_close(g_hudi_bluetooth_sco_audio_ctx.sco_rx);
        g_hudi_bluetooth_sco_audio_ctx.sco_rx = NULL;
    }
    if (g_hudi_bluetooth_sco_audio_ctx.sco_record_source_buffer) {
        free(g_hudi_bluetooth_sco_audio_ctx.sco_record_source_buffer);
        g_hudi_bluetooth_sco_audio_ctx.sco_record_source_buffer = NULL;
        g_hudi_bluetooth_sco_audio_ctx.sco_record_source_buffer_len = 0;
    }
    if (g_hudi_bluetooth_sco_audio_ctx.sco_resample_handle && audio_resample_deinit) {
        audio_resample_deinit(g_hudi_bluetooth_sco_audio_ctx.sco_resample_handle);
        g_hudi_bluetooth_sco_audio_ctx.sco_resample_handle = NULL;
    }
    g_hudi_bluetooth_sco_audio_ctx.sco_tx_started = 0;
    g_hudi_bluetooth_sco_audio_ctx.sco_rx_started = 0;
    g_hudi_bluetooth_sco_audio_ctx.sco_sample_rate = 0;
    g_hudi_bluetooth_sco_audio_ctx.sco_tx_pending_len = 0;
    g_hudi_bluetooth_sco_audio_ctx.sco_feed_failures = 0;
    g_hudi_bluetooth_sco_audio_ctx.sco_log_count = 0;
}

static int _hudi_bluetooth_sco_audio_init(int sample_rate)
{
    if (sample_rate != 8000 && sample_rate != 16000) {
        hudi_log(HUDI_LL_ERROR, "SCO audio invalid sample_rate=%d\n", sample_rate);
        return -1;
    }

    pthread_mutex_lock(&g_hudi_bluetooth_sco_audio_mutex);
    _hudi_bluetooth_hbt_usb_close_sco_audio_locked();
    g_hudi_bluetooth_sco_audio_ctx.sco_sample_rate = (unsigned int)sample_rate;
    pthread_mutex_unlock(&g_hudi_bluetooth_sco_audio_mutex);
    hudi_log(HUDI_LL_INFO, "SCO audio initialized: sample_rate=%d\n", sample_rate);
    return 0;
}

static int _hudi_bluetooth_sco_audio_feed(uint8_t *data, uint32_t length)
{
    struct snd_xfer xfer;
    struct snd_pcm_params tx_params;
    snd_pcm_uframes_t period_frames = 0;
    unsigned int period_b = 0;
    int retry = 0;
    int ret = 0;
    int saved_errno = 0;

    if (!data || length == 0U)
        return 0;
    if ((length % (HUDI_HBT_USB_SCO_BITDEPTH / 8U)) != 0U)
        return -1;

    pthread_mutex_lock(&g_hudi_bluetooth_sco_audio_mutex);

    if (g_hudi_bluetooth_sco_audio_ctx.sco_tx_pending_len + length >
        sizeof(g_hudi_bluetooth_sco_audio_ctx.sco_tx_pending)) {
        hudi_log(HUDI_LL_WARNING, "SCO tx pending overflow, reset pending buffer\n");
        g_hudi_bluetooth_sco_audio_ctx.sco_tx_pending_len = 0;
    }
    memcpy(g_hudi_bluetooth_sco_audio_ctx.sco_tx_pending + g_hudi_bluetooth_sco_audio_ctx.sco_tx_pending_len,
        data, length);
    g_hudi_bluetooth_sco_audio_ctx.sco_tx_pending_len += length;

    if (!g_hudi_bluetooth_sco_audio_ctx.sco_tx || !g_hudi_bluetooth_sco_audio_ctx.sco_tx_started) {
        ret = hudi_snd_i2sitx_open(&g_hudi_bluetooth_sco_audio_ctx.sco_tx);
        if (ret != 0) {
            pthread_mutex_unlock(&g_hudi_bluetooth_sco_audio_mutex);
            return -1;
        }
        _hudi_bluetooth_audio_build_pcm_params(&tx_params, g_hudi_bluetooth_sco_audio_ctx.sco_sample_rate,
            HUDI_HBT_USB_SCO_CHANNELS, HUDI_HBT_USB_SCO_BITDEPTH,
            _hudi_bluetooth_hbt_usb_sco_period_bytes(g_hudi_bluetooth_sco_audio_ctx.sco_sample_rate),
            SND_PCM_SOURCE_AUDPAD);
        ret = hudi_snd_i2sitx_start(g_hudi_bluetooth_sco_audio_ctx.sco_tx, &tx_params);
        if (ret != 0) {
            _hudi_bluetooth_hbt_usb_close_sco_audio_locked();
            pthread_mutex_unlock(&g_hudi_bluetooth_sco_audio_mutex);
            return -1;
        }
        g_hudi_bluetooth_sco_audio_ctx.sco_tx_started = 1;
    }

    period_b = _hudi_bluetooth_hbt_usb_sco_period_bytes(g_hudi_bluetooth_sco_audio_ctx.sco_sample_rate);
    period_frames = (snd_pcm_uframes_t)(period_b /
        ((HUDI_HBT_USB_SCO_BITDEPTH / 8U) * HUDI_HBT_USB_SCO_CHANNELS));

    while (g_hudi_bluetooth_sco_audio_ctx.sco_tx_pending_len >= period_b) {
        memset(&xfer, 0, sizeof(xfer));
        xfer.data = g_hudi_bluetooth_sco_audio_ctx.sco_tx_pending;
        xfer.frames = period_frames;
        xfer.tstamp_ms = 0;

        for (retry = 0; retry <= HUDI_HBT_USB_MAX_FEED_RETRY; retry++) {
            ret = hudi_snd_i2sitx_feed(g_hudi_bluetooth_sco_audio_ctx.sco_tx, &xfer);
            if (ret == 0) {
                break;
            }
            saved_errno = errno;
            if (saved_errno == ENODEV || saved_errno == EBADF) {
                hudi_log(HUDI_LL_ERROR, "SCO i2sitx device error, closing audio path\n");
                _hudi_bluetooth_hbt_usb_close_sco_audio_locked();
                pthread_mutex_unlock(&g_hudi_bluetooth_sco_audio_mutex);
                return -1;
            }
            if (saved_errno == EAGAIN || saved_errno == EWOULDBLOCK ||
                saved_errno == EPERM || saved_errno == EACCES) {
                if (retry < HUDI_HBT_USB_MAX_FEED_RETRY) {
                    usleep(1000);
                    continue;
                }
                pthread_mutex_unlock(&g_hudi_bluetooth_sco_audio_mutex);
                return 0;
            }
            break;
        }
        if (ret != 0) {
            g_hudi_bluetooth_sco_audio_ctx.sco_feed_failures++;
            if ((g_hudi_bluetooth_sco_audio_ctx.sco_feed_failures % 10) == 1) {
                hudi_log(HUDI_LL_WARNING, "SCO feed failed: errno=%d fail_cnt=%d\n",
                    saved_errno, g_hudi_bluetooth_sco_audio_ctx.sco_feed_failures);
            }
            pthread_mutex_unlock(&g_hudi_bluetooth_sco_audio_mutex);
            return 0;
        }

        g_hudi_bluetooth_sco_audio_ctx.sco_feed_failures = 0;
        g_hudi_bluetooth_sco_audio_ctx.sco_tx_pending_len -= period_b;
        if (g_hudi_bluetooth_sco_audio_ctx.sco_tx_pending_len > 0) {
            memmove(g_hudi_bluetooth_sco_audio_ctx.sco_tx_pending,
                g_hudi_bluetooth_sco_audio_ctx.sco_tx_pending + period_b,
                g_hudi_bluetooth_sco_audio_ctx.sco_tx_pending_len);
        }
    }

    if ((g_hudi_bluetooth_sco_audio_ctx.sco_log_count++ % 128) == 0) {
        hudi_log(HUDI_LL_DEBUG, "SCO feed queued=%u pending=%u\n",
            (unsigned int)length, (unsigned int)g_hudi_bluetooth_sco_audio_ctx.sco_tx_pending_len);
    }
    pthread_mutex_unlock(&g_hudi_bluetooth_sco_audio_mutex);
    return 0;
}

static int _hudi_bluetooth_sco_audio_record_data(uint8_t *output_buf, int output_buf_len)
{
    struct snd_xfer xfer;
    struct snd_pcm_params rx_params;
    struct snd_pcm_params resample_params;
    snd_pcm_uframes_t frames = 0;
    unsigned int src_need_bytes = 0;
    unsigned int source_sample_bytes = HUDI_HBT_USB_SCO_CHANNELS * (HUDI_HBT_USB_SCO_BITDEPTH / 8U);
    int retry = 0;
    int ret = 0;
    int saved_errno = 0;

    if (!output_buf || output_buf_len <= 0)
        return -1;

    pthread_mutex_lock(&g_hudi_bluetooth_sco_audio_mutex);

    if (!g_hudi_bluetooth_sco_audio_ctx.sco_rx || !g_hudi_bluetooth_sco_audio_ctx.sco_rx_started) {
        ret = hudi_snd_i2si_open(&g_hudi_bluetooth_sco_audio_ctx.sco_rx);
        if (ret != 0) {
            pthread_mutex_unlock(&g_hudi_bluetooth_sco_audio_mutex);
            return -1;
        }
        _hudi_bluetooth_audio_build_pcm_params(&rx_params, HUDI_HBT_USB_SCO_SOURCE_RATE,
            HUDI_HBT_USB_SCO_CHANNELS, HUDI_HBT_USB_SCO_BITDEPTH,
            HUDI_HBT_USB_SCO_REC_PERIOD, SND_PCM_SOURCE_AUDPAD);
        ret = hudi_snd_i2si_start(g_hudi_bluetooth_sco_audio_ctx.sco_rx, &rx_params);
        if (ret != 0) {
            _hudi_bluetooth_hbt_usb_close_sco_audio_locked();
            pthread_mutex_unlock(&g_hudi_bluetooth_sco_audio_mutex);
            return -1;
        }
        g_hudi_bluetooth_sco_audio_ctx.sco_rx_started = 1;

        if (!g_hudi_bluetooth_sco_audio_ctx.sco_record_source_buffer) {
            g_hudi_bluetooth_sco_audio_ctx.sco_record_source_buffer =
                (uint8_t *)malloc(HUDI_HBT_USB_SCO_REC_BUF_SZ);
            if (!g_hudi_bluetooth_sco_audio_ctx.sco_record_source_buffer) {
                _hudi_bluetooth_hbt_usb_close_sco_audio_locked();
                pthread_mutex_unlock(&g_hudi_bluetooth_sco_audio_mutex);
                return -1;
            }
            g_hudi_bluetooth_sco_audio_ctx.sco_record_source_buffer_len = HUDI_HBT_USB_SCO_REC_BUF_SZ;
        }

        if (!g_hudi_bluetooth_sco_audio_ctx.sco_resample_handle && audio_resample_init) {
            memset(&resample_params, 0, sizeof(resample_params));
            resample_params.access = SND_PCM_ACCESS_RW_INTERLEAVED;
            resample_params.format = SND_PCM_FORMAT_S16_LE;
            resample_params.bitdepth = HUDI_HBT_USB_SCO_BITDEPTH;
            resample_params.channels = HUDI_HBT_USB_SCO_CHANNELS;
            resample_params.align = SND_PCM_ALIGN_LEFT;
            resample_params.src_rate = HUDI_HBT_USB_SCO_SOURCE_RATE;
            resample_params.rate = g_hudi_bluetooth_sco_audio_ctx.sco_sample_rate;
            resample_params.ch_mode = SND_CH_MODE_LEFTONLY;
            g_hudi_bluetooth_sco_audio_ctx.sco_resample_handle = audio_resample_init(&resample_params);
        }
    }

    if (!g_hudi_bluetooth_sco_audio_ctx.sco_record_source_buffer ||
        g_hudi_bluetooth_sco_audio_ctx.sco_record_source_buffer_len < source_sample_bytes) {
        pthread_mutex_unlock(&g_hudi_bluetooth_sco_audio_mutex);
        return -1;
    }

    src_need_bytes = (unsigned int)(((uint64_t)HUDI_HBT_USB_SCO_SOURCE_RATE * (uint64_t)output_buf_len) /
        (g_hudi_bluetooth_sco_audio_ctx.sco_sample_rate ? g_hudi_bluetooth_sco_audio_ctx.sco_sample_rate : 8000U));
    if (src_need_bytes > g_hudi_bluetooth_sco_audio_ctx.sco_record_source_buffer_len) {
        src_need_bytes = g_hudi_bluetooth_sco_audio_ctx.sco_record_source_buffer_len;
    }
    frames = (snd_pcm_uframes_t)(src_need_bytes / source_sample_bytes);
    if (frames == 0U) {
        pthread_mutex_unlock(&g_hudi_bluetooth_sco_audio_mutex);
        return 0;
    }

    memset(&xfer, 0, sizeof(xfer));
    xfer.data = g_hudi_bluetooth_sco_audio_ctx.sco_record_source_buffer;
    xfer.frames = frames;
    xfer.tstamp_ms = 0;
    for (retry = 0; retry <= HUDI_HBT_USB_MAX_FEED_RETRY; retry++) {
        ret = hudi_snd_i2si_data_get(g_hudi_bluetooth_sco_audio_ctx.sco_rx, &xfer);
        if (ret == 0) {
            break;
        }
        saved_errno = errno;
        if (saved_errno == EAGAIN || saved_errno == EWOULDBLOCK ||
            saved_errno == EPERM || saved_errno == EACCES) {
            if (retry < HUDI_HBT_USB_MAX_FEED_RETRY) {
                usleep(1000);
                continue;
            }
            pthread_mutex_unlock(&g_hudi_bluetooth_sco_audio_mutex);
            return 0;
        }
        if (saved_errno == ENODEV || saved_errno == EBADF) {
            _hudi_bluetooth_hbt_usb_close_sco_audio_locked();
            pthread_mutex_unlock(&g_hudi_bluetooth_sco_audio_mutex);
            return -1;
        }
        pthread_mutex_unlock(&g_hudi_bluetooth_sco_audio_mutex);
        return -1;
    }
    if (ret != 0) {
        pthread_mutex_unlock(&g_hudi_bluetooth_sco_audio_mutex);
        return 0;
    }

    if (g_hudi_bluetooth_sco_audio_ctx.sco_resample_handle && audio_resample) {
        int out_pts = 0;
        int out_format = 0;
        int out_access = 0;
        void *out_tmp_buf = NULL;
        int out_frames = audio_resample(g_hudi_bluetooth_sco_audio_ctx.sco_resample_handle,
            xfer.frames, xfer.data, &out_tmp_buf, &out_format, &out_access, xfer.tstamp_ms, &out_pts);
        if (out_frames > 0 && out_tmp_buf) {
            int out_bytes = out_frames * (int)source_sample_bytes;
            int copy_len = (out_bytes < output_buf_len) ? out_bytes : output_buf_len;
            memcpy(output_buf, out_tmp_buf, (size_t)copy_len);
            pthread_mutex_unlock(&g_hudi_bluetooth_sco_audio_mutex);
            return copy_len;
        }
        pthread_mutex_unlock(&g_hudi_bluetooth_sco_audio_mutex);
        return 0;
    }

    {
        int src_bytes = (int)(xfer.frames * source_sample_bytes);
        int copy_len = (src_bytes < output_buf_len) ? src_bytes : output_buf_len;
        memcpy(output_buf, g_hudi_bluetooth_sco_audio_ctx.sco_record_source_buffer, (size_t)copy_len);
        pthread_mutex_unlock(&g_hudi_bluetooth_sco_audio_mutex);
        return copy_len;
    }
}

static void _hudi_bluetooth_sco_audio_close(void)
{
    pthread_mutex_lock(&g_hudi_bluetooth_sco_audio_mutex);
    _hudi_bluetooth_hbt_usb_close_sco_audio_locked();
    pthread_mutex_unlock(&g_hudi_bluetooth_sco_audio_mutex);
}

int hudi_bluetooth_hbt_usb_sco_audio_callbacks_get(const bt_sco_audio_callbacks_t **callbacks)
{
    static bt_sco_audio_callbacks_t sco_audio_callbacks = {
        .sco_audio_init = _hudi_bluetooth_sco_audio_init,
        .sco_audio_feed = _hudi_bluetooth_sco_audio_feed,
        .sco_audio_record_data = _hudi_bluetooth_sco_audio_record_data,
        .sco_audio_close = _hudi_bluetooth_sco_audio_close,
    };

    if (!callbacks)
        return -1;
    *callbacks = &sco_audio_callbacks;
    return 0;
}

void hudi_bluetooth_hbt_usb_sco_audio_cleanup(void)
{
    pthread_mutex_lock(&g_hudi_bluetooth_sco_audio_mutex);
    _hudi_bluetooth_hbt_usb_close_sco_audio_locked();
    pthread_mutex_unlock(&g_hudi_bluetooth_sco_audio_mutex);
}

#else

void hudi_bluetooth_hbt_usb_sco_audio_cleanup(void)
{
}

#endif
