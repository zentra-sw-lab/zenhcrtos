#include <string.h>
#include <stdint.h>
#include <pthread.h>
#include <errno.h>
#include <unistd.h>

#include <hudi_log.h>
#include <hudi_snd_i2sitx.h>
#include "hudi_bluetooth_hbt_usb_audio_a2dp.h"

#ifdef HUDI_BLUETOOTH_USE_HBT_USB

#define HUDI_HBT_USB_A2DP_PERIOD_SIZE 1024U
#define HUDI_HBT_USB_MAX_FEED_RETRY   3
#define HUDI_HBT_USB_MAX_FEED_FAIL    50

typedef struct {
    hudi_handle a2dp_tx;
    int a2dp_tx_started;
    unsigned int a2dp_channels;
    unsigned int a2dp_bitdepth;
    int a2dp_feed_failures;
    int a2dp_log_count;
} hudi_bluetooth_hbt_usb_a2dp_audio_ctx_t;

static pthread_mutex_t g_hudi_bluetooth_a2dp_audio_mutex = PTHREAD_MUTEX_INITIALIZER;
static hudi_bluetooth_hbt_usb_a2dp_audio_ctx_t g_hudi_bluetooth_a2dp_audio_ctx = { 0 };
/* Last HSVC/AVRCP gain; applied on create so boot with sysdata.volume=0 is not silent. */
#ifndef HUDI_HBT_USB_A2DP_DEFAULT_VOLUME
#define HUDI_HBT_USB_A2DP_DEFAULT_VOLUME 50
#endif
static int g_hudi_bluetooth_a2dp_volume = HUDI_HBT_USB_A2DP_DEFAULT_VOLUME;

static int _hudi_bluetooth_a2dp_clamp_volume(int vol)
{
    if (vol < 0)
        return 0;
    if (vol > 100)
        return 100;
    return vol;
}

static int _hudi_bluetooth_a2dp_apply_volume_locked(void)
{
    int ret;

    if (!g_hudi_bluetooth_a2dp_audio_ctx.a2dp_tx)
        return 0;
    ret = hudi_snd_i2sitx_volume_set(g_hudi_bluetooth_a2dp_audio_ctx.a2dp_tx,
        (unsigned char)g_hudi_bluetooth_a2dp_volume);
    if (ret != 0) {
        hudi_log(HUDI_LL_WARNING, "A2DP i2sitx volume_set=%d failed ret=%d\n",
            g_hudi_bluetooth_a2dp_volume, ret);
    }
    return ret;
}

static void _hudi_bluetooth_audio_build_pcm_params(struct snd_pcm_params *params,
    unsigned int sample_rate, unsigned int channels, unsigned int bitdepth, unsigned int period_size)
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
    params->pcm_source = SND_PCM_SOURCE_AUDPAD;
}

static void _hudi_bluetooth_hbt_usb_close_a2dp_audio_locked(void)
{
    if (g_hudi_bluetooth_a2dp_audio_ctx.a2dp_tx) {
        (void)hudi_snd_i2sitx_close(g_hudi_bluetooth_a2dp_audio_ctx.a2dp_tx);
        g_hudi_bluetooth_a2dp_audio_ctx.a2dp_tx = NULL;
    }
    g_hudi_bluetooth_a2dp_audio_ctx.a2dp_tx_started = 0;
    g_hudi_bluetooth_a2dp_audio_ctx.a2dp_channels = 0;
    g_hudi_bluetooth_a2dp_audio_ctx.a2dp_bitdepth = 0;
    g_hudi_bluetooth_a2dp_audio_ctx.a2dp_feed_failures = 0;
    g_hudi_bluetooth_a2dp_audio_ctx.a2dp_log_count = 0;
}

static bt_a2dp_audio_handle_t _hudi_bluetooth_a2dp_audio_create(int sample_rate, int bits_per_sample,
    int channel_type, int channel_count)
{
    struct snd_pcm_params params;
    unsigned int channels = 0;
    unsigned int bitdepth = 0;
    int ret = 0;

    (void)channel_type;
    channels = (unsigned int)((channel_count > 0) ? channel_count : 2);
    bitdepth = (unsigned int)((bits_per_sample > 0) ? bits_per_sample : 16);
    if (bitdepth != 16) {
        hudi_log(HUDI_LL_WARNING, "A2DP bitdepth %u unsupported, fallback to 16-bit\n", bitdepth);
        bitdepth = 16;
    }

    pthread_mutex_lock(&g_hudi_bluetooth_a2dp_audio_mutex);

    _hudi_bluetooth_hbt_usb_close_a2dp_audio_locked();
    ret = hudi_snd_i2sitx_open(&g_hudi_bluetooth_a2dp_audio_ctx.a2dp_tx);
    if (ret != 0) {
        hudi_log(HUDI_LL_ERROR, "A2DP audio open i2sitx failed: %d\n", ret);
        pthread_mutex_unlock(&g_hudi_bluetooth_a2dp_audio_mutex);
        return NULL;
    }

    _hudi_bluetooth_audio_build_pcm_params(&params, (unsigned int)sample_rate, channels,
        bitdepth, HUDI_HBT_USB_A2DP_PERIOD_SIZE);

    ret = hudi_snd_i2sitx_start(g_hudi_bluetooth_a2dp_audio_ctx.a2dp_tx, &params);
    if (ret != 0) {
        hudi_log(HUDI_LL_ERROR, "A2DP audio start i2sitx failed: %d\n", ret);
        _hudi_bluetooth_hbt_usb_close_a2dp_audio_locked();
        pthread_mutex_unlock(&g_hudi_bluetooth_a2dp_audio_mutex);
        return NULL;
    }

    g_hudi_bluetooth_a2dp_audio_ctx.a2dp_tx_started = 1;
    g_hudi_bluetooth_a2dp_audio_ctx.a2dp_channels = channels;
    g_hudi_bluetooth_a2dp_audio_ctx.a2dp_bitdepth = bitdepth;

    /* Re-apply cached HSVC/AVRCP volume; platform may have opened at sysdata.volume=0. */
    (void)_hudi_bluetooth_a2dp_apply_volume_locked();
    hudi_log(HUDI_LL_NOTICE,
        "A2DP audio create: rate=%d ch=%u bit=%u volume=%d\n",
        sample_rate, channels, bitdepth, g_hudi_bluetooth_a2dp_volume);

    pthread_mutex_unlock(&g_hudi_bluetooth_a2dp_audio_mutex);
    return (bt_a2dp_audio_handle_t)(uintptr_t)1U;
}

static void _hudi_bluetooth_a2dp_audio_delete(bt_a2dp_audio_handle_t handle)
{
    (void)handle;
    pthread_mutex_lock(&g_hudi_bluetooth_a2dp_audio_mutex);
    _hudi_bluetooth_hbt_usb_close_a2dp_audio_locked();
    pthread_mutex_unlock(&g_hudi_bluetooth_a2dp_audio_mutex);
}

static void _hudi_bluetooth_a2dp_audio_start(bt_a2dp_audio_handle_t handle)
{
    (void)handle;
}

static void _hudi_bluetooth_a2dp_audio_stop(bt_a2dp_audio_handle_t handle)
{
    (void)handle;
}

static void _hudi_bluetooth_a2dp_audio_pause(bt_a2dp_audio_handle_t handle)
{
    (void)handle;
}

static int _hudi_bluetooth_a2dp_audio_write_data(bt_a2dp_audio_handle_t handle, uint8_t *data, uint32_t len)
{
    struct snd_xfer xfer;
    unsigned int bytes_per_frame = 0;
    snd_pcm_uframes_t frames = 0;
    int ret = 0;
    int retry = 0;
    int saved_errno = 0;

    (void)handle;
    if (!data || len == 0U)
        return 0;

    pthread_mutex_lock(&g_hudi_bluetooth_a2dp_audio_mutex);
    if (!g_hudi_bluetooth_a2dp_audio_ctx.a2dp_tx || !g_hudi_bluetooth_a2dp_audio_ctx.a2dp_tx_started ||
        g_hudi_bluetooth_a2dp_audio_ctx.a2dp_channels == 0U || g_hudi_bluetooth_a2dp_audio_ctx.a2dp_bitdepth == 0U) {
        pthread_mutex_unlock(&g_hudi_bluetooth_a2dp_audio_mutex);
        return -1;
    }

    bytes_per_frame = (g_hudi_bluetooth_a2dp_audio_ctx.a2dp_bitdepth / 8U) *
        g_hudi_bluetooth_a2dp_audio_ctx.a2dp_channels;
    if (bytes_per_frame == 0U) {
        pthread_mutex_unlock(&g_hudi_bluetooth_a2dp_audio_mutex);
        return -1;
    }

    frames = (snd_pcm_uframes_t)(len / bytes_per_frame);
    if (frames == 0U) {
        pthread_mutex_unlock(&g_hudi_bluetooth_a2dp_audio_mutex);
        return 0;
    }

    memset(&xfer, 0, sizeof(xfer));
    xfer.data = data;
    xfer.frames = frames;
    xfer.tstamp_ms = 0;

    for (retry = 0; retry <= HUDI_HBT_USB_MAX_FEED_RETRY; retry++) {
        ret = hudi_snd_i2sitx_feed(g_hudi_bluetooth_a2dp_audio_ctx.a2dp_tx, &xfer);
        if (ret == 0) {
            g_hudi_bluetooth_a2dp_audio_ctx.a2dp_feed_failures = 0;
            if ((g_hudi_bluetooth_a2dp_audio_ctx.a2dp_log_count++ % 1000) == 0) {
                hudi_log(HUDI_LL_DEBUG, "A2DP feed ok: bytes=%u\n", (unsigned int)(frames * bytes_per_frame));
            }
            pthread_mutex_unlock(&g_hudi_bluetooth_a2dp_audio_mutex);
            return (int)(frames * bytes_per_frame);
        }

        saved_errno = errno;
        if (saved_errno == ENODEV || saved_errno == EBADF) {
            hudi_log(HUDI_LL_ERROR, "A2DP i2sitx device error, closing audio path\n");
            _hudi_bluetooth_hbt_usb_close_a2dp_audio_locked();
            pthread_mutex_unlock(&g_hudi_bluetooth_a2dp_audio_mutex);
            return -1;
        }
        if (saved_errno == EAGAIN || saved_errno == EWOULDBLOCK ||
            saved_errno == EPERM || saved_errno == EACCES) {
            if (retry < HUDI_HBT_USB_MAX_FEED_RETRY) {
                usleep(1000);
                continue;
            }
            pthread_mutex_unlock(&g_hudi_bluetooth_a2dp_audio_mutex);
            return 0;
        }
        break;
    }

    g_hudi_bluetooth_a2dp_audio_ctx.a2dp_feed_failures++;
    if ((g_hudi_bluetooth_a2dp_audio_ctx.a2dp_feed_failures % 10) == 1) {
        hudi_log(HUDI_LL_WARNING, "A2DP feed failed: errno=%d fail_cnt=%d\n",
            saved_errno, g_hudi_bluetooth_a2dp_audio_ctx.a2dp_feed_failures);
    }
    if (g_hudi_bluetooth_a2dp_audio_ctx.a2dp_feed_failures > HUDI_HBT_USB_MAX_FEED_FAIL) {
        g_hudi_bluetooth_a2dp_audio_ctx.a2dp_feed_failures = HUDI_HBT_USB_MAX_FEED_FAIL;
    }
    pthread_mutex_unlock(&g_hudi_bluetooth_a2dp_audio_mutex);
    return 0;
}

static void _hudi_bluetooth_a2dp_audio_set_gain(bt_a2dp_audio_handle_t handle, float gain)
{
    (void)handle;

    if (gain < 0.0f)
        gain = 0.0f;
    if (gain > 1.0f)
        gain = 1.0f;

    pthread_mutex_lock(&g_hudi_bluetooth_a2dp_audio_mutex);
    g_hudi_bluetooth_a2dp_volume = _hudi_bluetooth_a2dp_clamp_volume((int)(gain * 100.0f));
    (void)_hudi_bluetooth_a2dp_apply_volume_locked();
    pthread_mutex_unlock(&g_hudi_bluetooth_a2dp_audio_mutex);
}

int hudi_bluetooth_hbt_usb_a2dp_volume_set(int vol)
{
    int ret;

    pthread_mutex_lock(&g_hudi_bluetooth_a2dp_audio_mutex);
    g_hudi_bluetooth_a2dp_volume = _hudi_bluetooth_a2dp_clamp_volume(vol);
    ret = _hudi_bluetooth_a2dp_apply_volume_locked();
    hudi_log(HUDI_LL_NOTICE, "A2DP volume_set=%d (i2sitx %s) ret=%d\n",
        g_hudi_bluetooth_a2dp_volume,
        g_hudi_bluetooth_a2dp_audio_ctx.a2dp_tx ? "applied" : "cached",
        ret);
    pthread_mutex_unlock(&g_hudi_bluetooth_a2dp_audio_mutex);
    return ret;
}

int hudi_bluetooth_hbt_usb_a2dp_volume_get(int *vol)
{
    if (!vol)
        return -1;
    pthread_mutex_lock(&g_hudi_bluetooth_a2dp_audio_mutex);
    *vol = g_hudi_bluetooth_a2dp_volume;
    pthread_mutex_unlock(&g_hudi_bluetooth_a2dp_audio_mutex);
    return 0;
}

int hudi_bluetooth_hbt_usb_a2dp_audio_callbacks_get(const bt_a2dp_audio_callbacks_t **callbacks)
{
    static bt_a2dp_audio_callbacks_t a2dp_audio_callbacks = {
        .audio_create = _hudi_bluetooth_a2dp_audio_create,
        .audio_delete = _hudi_bluetooth_a2dp_audio_delete,
        .audio_start = _hudi_bluetooth_a2dp_audio_start,
        .audio_stop = _hudi_bluetooth_a2dp_audio_stop,
        .audio_pause = _hudi_bluetooth_a2dp_audio_pause,
        .audio_write_data = _hudi_bluetooth_a2dp_audio_write_data,
        .audio_set_gain = _hudi_bluetooth_a2dp_audio_set_gain,
    };

    if (!callbacks)
        return -1;
    *callbacks = &a2dp_audio_callbacks;
    return 0;
}

void hudi_bluetooth_hbt_usb_a2dp_audio_cleanup(void)
{
    pthread_mutex_lock(&g_hudi_bluetooth_a2dp_audio_mutex);
    _hudi_bluetooth_hbt_usb_close_a2dp_audio_locked();
    pthread_mutex_unlock(&g_hudi_bluetooth_a2dp_audio_mutex);
}

#else

void hudi_bluetooth_hbt_usb_a2dp_audio_cleanup(void)
{
}

int hudi_bluetooth_hbt_usb_a2dp_volume_set(int vol)
{
    (void)vol;
    return -1;
}

int hudi_bluetooth_hbt_usb_a2dp_volume_get(int *vol)
{
    if (!vol)
        return -1;
    *vol = 0;
    return -1;
}

#endif
