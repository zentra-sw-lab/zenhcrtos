/*
 * DSF demux：WebRTC 整数比 N:1（8/16/32/64），自 libauddsp/resample_webrtc.c 抽取
 */
#include "dsd_webrtc_resample.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

/* 与 libauddsp/resample_webrtc.c 中 WebRtcSpl_DownsampleBy2 一致 */
#define WEBRTC_SPL_SCALEDIFF32(A, B, C) \
    ((C) + ((B) >> 16) * (A) + (((uint32_t)((B) & 0xffff) * (uint32_t)(A)) >> 16))

static const uint16_t kResampleAllpass1[3] = {3284, 24441, 49528};
static const uint16_t kResampleAllpass2[3] = {12199, 37471, 60255};

#define MUL_ACCUM_1(a, b, c) WEBRTC_SPL_SCALEDIFF32(a, b, c)
#define MUL_ACCUM_2(a, b, c) WEBRTC_SPL_SCALEDIFF32(a, b, c)

static inline int16_t ClipW32ToW16(int32_t value32)
{
    if (value32 > 32767)
        return 32767;
    if (value32 < -32768)
        return -32768;
    return (int16_t)value32;
}

static void WebRtcSpl_DownsampleBy2(const int16_t *in, size_t len,
                                    int16_t *out, int *filtState)
{
    int tmp1, tmp2, diff, in32, out32;
    size_t i;

    register int state0 = filtState[0];
    register int state1 = filtState[1];
    register int state2 = filtState[2];
    register int state3 = filtState[3];
    register int state4 = filtState[4];
    register int state5 = filtState[5];
    register int state6 = filtState[6];
    register int state7 = filtState[7];

    for (i = (len >> 1); i > 0; i--) {
        in32 = (int)(*in++) * (1 << 10);
        diff = in32 - state1;
        tmp1 = MUL_ACCUM_1(kResampleAllpass2[0], diff, state0);
        state0 = in32;
        diff = tmp1 - state2;
        tmp2 = MUL_ACCUM_2(kResampleAllpass2[1], diff, state1);
        state1 = tmp1;
        diff = tmp2 - state3;
        state3 = MUL_ACCUM_2(kResampleAllpass2[2], diff, state2);
        state2 = tmp2;

        in32 = (int)(*in++) * (1 << 10);
        diff = in32 - state5;
        tmp1 = MUL_ACCUM_1(kResampleAllpass1[0], diff, state4);
        state4 = in32;
        diff = tmp1 - state6;
        tmp2 = MUL_ACCUM_1(kResampleAllpass1[1], diff, state5);
        state5 = tmp1;
        diff = tmp2 - state7;
        state7 = MUL_ACCUM_2(kResampleAllpass1[2], diff, state6);
        state6 = tmp2;

        out32 = (state3 + state7 + 1024) >> 11;
        *out++ = ClipW32ToW16(out32);
    }

    filtState[0] = state0;
    filtState[1] = state1;
    filtState[2] = state2;
    filtState[3] = state3;
    filtState[4] = state4;
    filtState[5] = state5;
    filtState[6] = state6;
    filtState[7] = state7;
}

static void dsd_webrtc_chan_reset(DSDWebRtcChan *ch)
{
    ch->remains = 0;
    memset(ch->state, 0, sizeof(ch->state));
}

static int dsd_webrtc_chan_sane(DSDWebRtcChan *ch, int ratio)
{
    if (!ch || ratio <= 0)
        return 0;
    if (ch->remains < 0 || ch->remains >= ratio)
        return 0;
    if (ch->remains > DSD_WEBRTC_REMAIN_MAX)
        return 0;
    return 1;
}

/* DSF256 half-rate -> 2:1 (352800 -> 176400) */
static void resample_2_to_1(DSDWebRtcChan *ch, int samples_num, int16_t *samplesOut,
                            int16_t *samplesIn, int *outLen)
{
    int total, remain, remain_left, out_len = 0;
    int16_t *in;

    if (samples_num <= 0) {
        *outLen = 0;
        return;
    }

    total = samples_num + ch->remains;
    if (total < 2) {
        if (ch->remains + samples_num > DSD_WEBRTC_REMAIN_MAX)
            dsd_webrtc_chan_reset(ch);
        memcpy(ch->remains_buf + ch->remains, samplesIn,
               samples_num * sizeof(int16_t));
        ch->remains += samples_num;
        *outLen = 0;
        return;
    }

    remain = total % 2;
    total -= remain;
    remain_left = 2 - ch->remains;

    if (ch->remains) {
        memcpy(ch->remains_buf + ch->remains, samplesIn,
               remain_left * sizeof(int16_t));
        in = ch->remains_buf;
        WebRtcSpl_DownsampleBy2(in, 2, samplesOut, ch->state[0]);
        out_len += 1;
        if (total - 2 > 0) {
            in = samplesIn + remain_left;
            WebRtcSpl_DownsampleBy2(in, total - 2, samplesOut + 1, ch->state[0]);
            out_len += (total - 2) / 2;
        }
    } else {
        in = samplesIn;
        WebRtcSpl_DownsampleBy2(in, total, samplesOut, ch->state[0]);
        out_len += total / 2;
    }

    if (remain) {
        memcpy(ch->remains_buf, samplesIn + samples_num - remain,
               remain * sizeof(int16_t));
    }
    ch->remains = remain;
    *outLen = out_len;
}

/* DSF128 quarter-rate -> 4:1 (705600 -> 176400) */
static void resample_4_to_1(DSDWebRtcChan *ch, int samples_num, int16_t *samplesOut,
                            int16_t *samplesIn, int *outLen)
{
    int total, remain, remain_left, out_len = 0;
    int16_t *in;

    if (samples_num <= 0) {
        *outLen = 0;
        return;
    }

    total = samples_num + ch->remains;
    if (total < 4) {
        if (ch->remains + samples_num > DSD_WEBRTC_REMAIN_MAX)
            dsd_webrtc_chan_reset(ch);
        memcpy(ch->remains_buf + ch->remains, samplesIn,
               samples_num * sizeof(int16_t));
        ch->remains += samples_num;
        *outLen = 0;
        return;
    }

    remain = total % 4;
    total -= remain;
    remain_left = 4 - ch->remains;

    if (ch->remains) {
        memcpy(ch->remains_buf + ch->remains, samplesIn,
               remain_left * sizeof(int16_t));
        in = ch->remains_buf;
        WebRtcSpl_DownsampleBy2(in, 4, in, ch->state[0]);
        WebRtcSpl_DownsampleBy2(in, 2, samplesOut, ch->state[1]);
        out_len += 1;
        if (total - 4 > 0) {
            in = samplesIn + remain_left;
            WebRtcSpl_DownsampleBy2(in, total - 4, in, ch->state[0]);
            WebRtcSpl_DownsampleBy2(in, (total - 4) / 2, samplesOut + 1, ch->state[1]);
            out_len += (total - 4) / 4;
        }
    } else {
        in = samplesIn;
        WebRtcSpl_DownsampleBy2(in, total, in, ch->state[0]);
        WebRtcSpl_DownsampleBy2(in, total / 2, samplesOut, ch->state[1]);
        out_len += total / 4;
    }

    if (remain) {
        memcpy(ch->remains_buf, samplesIn + samples_num - remain,
               remain * sizeof(int16_t));
    }
    ch->remains = remain;
    *outLen = out_len;
}

/* DSF64  -> 8:1  (352800 -> 44100) */
static void resample_8_to_1(DSDWebRtcChan *ch, int samples_num, int16_t *samplesOut,
                            int16_t *samplesIn, int *outLen)
{
    int total, remain, remain_left, out_len = 0;
    int16_t *in;

    if (samples_num <= 0) {
        *outLen = 0;
        return;
    }

    total = samples_num + ch->remains;
    if (total < 8) {
        if (ch->remains + samples_num > DSD_WEBRTC_REMAIN_MAX)
            dsd_webrtc_chan_reset(ch);
        memcpy(ch->remains_buf + ch->remains, samplesIn,
               samples_num * sizeof(int16_t));
        ch->remains += samples_num;
        *outLen = 0;
        return;
    }

    remain = total % 8;
    total -= remain;
    remain_left = 8 - ch->remains;

    if (ch->remains) {
        memcpy(ch->remains_buf + ch->remains, samplesIn,
               remain_left * sizeof(int16_t));
        in = ch->remains_buf;
        WebRtcSpl_DownsampleBy2(in, 8, in, ch->state[0]);
        WebRtcSpl_DownsampleBy2(in, 4, in, ch->state[1]);
        WebRtcSpl_DownsampleBy2(in, 2, samplesOut, ch->state[2]);
        out_len += 1;
        if (total - 8 > 0) {
            in = samplesIn + remain_left;
            WebRtcSpl_DownsampleBy2(in, total - 8, in, ch->state[0]);
            WebRtcSpl_DownsampleBy2(in, (total - 8) / 2, in, ch->state[1]);
            WebRtcSpl_DownsampleBy2(in, (total - 8) / 4, samplesOut + 1, ch->state[2]);
            out_len += (total - 8) / 8;
        }
    } else {
        in = samplesIn;
        WebRtcSpl_DownsampleBy2(in, total, in, ch->state[0]);
        WebRtcSpl_DownsampleBy2(in, total / 2, in, ch->state[1]);
        WebRtcSpl_DownsampleBy2(in, total / 4, samplesOut, ch->state[2]);
        out_len += total / 8;
    }

    if (remain) {
        memcpy(ch->remains_buf, samplesIn + samples_num - remain,
               remain * sizeof(int16_t));
    }
    ch->remains = remain;
    *outLen = out_len;
}

/* DSF128 -> 16:1 */
static void resample_16_to_1(DSDWebRtcChan *ch, int samples_num, int16_t *samplesOut,
                             int16_t *samplesIn, int *outLen)
{
    int total, remain, remain_left, out_len = 0;
    int16_t *in;

    if (samples_num <= 0) {
        *outLen = 0;
        return;
    }

    total = samples_num + ch->remains;
    if (total < 16) {
        if (ch->remains + samples_num > DSD_WEBRTC_REMAIN_MAX)
            dsd_webrtc_chan_reset(ch);
        memcpy(ch->remains_buf + ch->remains, samplesIn,
               samples_num * sizeof(int16_t));
        ch->remains += samples_num;
        *outLen = 0;
        return;
    }

    remain = total % 16;
    total -= remain;
    remain_left = 16 - ch->remains;

    if (ch->remains) {
        memcpy(ch->remains_buf + ch->remains, samplesIn,
               remain_left * sizeof(int16_t));
        in = ch->remains_buf;
        WebRtcSpl_DownsampleBy2(in, 16, in, ch->state[0]);
        WebRtcSpl_DownsampleBy2(in, 8, in, ch->state[1]);
        WebRtcSpl_DownsampleBy2(in, 4, in, ch->state[2]);
        WebRtcSpl_DownsampleBy2(in, 2, samplesOut, ch->state[3]);
        out_len += 1;
        if (total - 16 > 0) {
            in = samplesIn + remain_left;
            WebRtcSpl_DownsampleBy2(in, total - 16, in, ch->state[0]);
            WebRtcSpl_DownsampleBy2(in, (total - 16) / 2, in, ch->state[1]);
            WebRtcSpl_DownsampleBy2(in, (total - 16) / 4, in, ch->state[2]);
            WebRtcSpl_DownsampleBy2(in, (total - 16) / 8, samplesOut + 1, ch->state[3]);
            out_len += (total - 16) / 16;
        }
    } else {
        in = samplesIn;
        WebRtcSpl_DownsampleBy2(in, total, in, ch->state[0]);
        WebRtcSpl_DownsampleBy2(in, total / 2, in, ch->state[1]);
        WebRtcSpl_DownsampleBy2(in, total / 4, in, ch->state[2]);
        WebRtcSpl_DownsampleBy2(in, total / 8, samplesOut, ch->state[3]);
        out_len += total / 16;
    }

    if (remain) {
        memcpy(ch->remains_buf, samplesIn + samples_num - remain,
               remain * sizeof(int16_t));
    }
    ch->remains = remain;
    *outLen = out_len;
}

/* DSF256 -> 32:1 */
static void resample_32_to_1(DSDWebRtcChan *ch, int samples_num, int16_t *samplesOut,
                             int16_t *samplesIn, int *outLen)
{
    int total, remain, remain_left, out_len = 0;
    int16_t *in;

    if (samples_num <= 0) {
        *outLen = 0;
        return;
    }

    total = samples_num + ch->remains;
    if (total < 32) {
        if (ch->remains + samples_num > DSD_WEBRTC_REMAIN_MAX)
            dsd_webrtc_chan_reset(ch);
        memcpy(ch->remains_buf + ch->remains, samplesIn,
               samples_num * sizeof(int16_t));
        ch->remains += samples_num;
        *outLen = 0;
        return;
    }

    remain = total % 32;
    total -= remain;
    remain_left = 32 - ch->remains;

    if (ch->remains) {
        memcpy(ch->remains_buf + ch->remains, samplesIn,
               remain_left * sizeof(int16_t));
        in = ch->remains_buf;
        WebRtcSpl_DownsampleBy2(in, 32, in, ch->state[0]);
        WebRtcSpl_DownsampleBy2(in, 16, in, ch->state[1]);
        WebRtcSpl_DownsampleBy2(in, 8, in, ch->state[2]);
        WebRtcSpl_DownsampleBy2(in, 4, in, ch->state[3]);
        WebRtcSpl_DownsampleBy2(in, 2, samplesOut, ch->state[4]);
        out_len += 1;
        if (total - 32 > 0) {
            in = samplesIn + remain_left;
            WebRtcSpl_DownsampleBy2(in, total - 32, in, ch->state[0]);
            WebRtcSpl_DownsampleBy2(in, (total - 32) / 2, in, ch->state[1]);
            WebRtcSpl_DownsampleBy2(in, (total - 32) / 4, in, ch->state[2]);
            WebRtcSpl_DownsampleBy2(in, (total - 32) / 8, in, ch->state[3]);
            WebRtcSpl_DownsampleBy2(in, (total - 32) / 16, samplesOut + 1, ch->state[4]);
            out_len += (total - 32) / 32;
        }
    } else {
        in = samplesIn;
        WebRtcSpl_DownsampleBy2(in, total, in, ch->state[0]);
        WebRtcSpl_DownsampleBy2(in, total / 2, in, ch->state[1]);
        WebRtcSpl_DownsampleBy2(in, total / 4, in, ch->state[2]);
        WebRtcSpl_DownsampleBy2(in, total / 8, in, ch->state[3]);
        WebRtcSpl_DownsampleBy2(in, total / 16, samplesOut, ch->state[4]);
        out_len += total / 32;
    }

    if (remain) {
        memcpy(ch->remains_buf, samplesIn + samples_num - remain,
               remain * sizeof(int16_t));
    }
    ch->remains = remain;
    *outLen = out_len;
}

int dsd_webrtc_ratio_from_rates(int dsd_pcm_rate, int out_rate)
{
    int r;

    if (out_rate <= 0 || dsd_pcm_rate <= 0)
        return 0;
    if (dsd_pcm_rate % out_rate)
        return 0;
    r = dsd_pcm_rate / out_rate;
    if (r == DSD_WEBRTC_RATIO_2 || r == DSD_WEBRTC_RATIO_4 ||
        r == DSD_WEBRTC_RATIO_8 || r == DSD_WEBRTC_RATIO_16 ||
        r == DSD_WEBRTC_RATIO_32)
        return r;
    return 0;
}

void dsd_webrtc_gain_for_ratio(int ratio, int *gain_num, int *gain_den)
{
    int num = 1, den = 1;

    switch (ratio) {
    case DSD_WEBRTC_RATIO_2:  num = 10; den = 9;  break;
    case DSD_WEBRTC_RATIO_4:  num = 5;  den = 4;  break;
    case DSD_WEBRTC_RATIO_8:  num = 4;  den = 3;  break;
    case DSD_WEBRTC_RATIO_16: num = 3;  den = 2;  break;
    case DSD_WEBRTC_RATIO_32: num = 2;  den = 1;  break;
    default:                  num = 1;  den = 1;  break;
    }

    if (gain_num)
        *gain_num = num;
    if (gain_den)
        *gain_den = den;
}

int dsd_webrtc_resample(DSDWebRtcChan *ch, int ratio,
                        int16_t *in, int insamples,
                        int16_t *out, int *outsamples)
{
    int out_len = 0;

    if (!ch || !in || !out || !outsamples || insamples <= 0)
        return -1;

    if (!dsd_webrtc_chan_sane(ch, ratio))
        dsd_webrtc_chan_reset(ch);

    switch (ratio) {
    case DSD_WEBRTC_RATIO_2:
        resample_2_to_1(ch, insamples, out, in, &out_len);
        break;
    case DSD_WEBRTC_RATIO_4:
        resample_4_to_1(ch, insamples, out, in, &out_len);
        break;
    case DSD_WEBRTC_RATIO_8:
        resample_8_to_1(ch, insamples, out, in, &out_len);
        break;
    case DSD_WEBRTC_RATIO_16:
        resample_16_to_1(ch, insamples, out, in, &out_len);
        break;
    case DSD_WEBRTC_RATIO_32:
        resample_32_to_1(ch, insamples, out, in, &out_len);
        break;
    default:
        return -1;
    }

    *outsamples = out_len;
    return 0;
}

#define DSD_WEBRTC_STACK_MONO_MAX 512

/* DSD256->44100 等 32:1 路径：增益固定 ×2 */
static inline int16_t dsd_webrtc_apply_gain_x2(int16_t v)
{
    return ClipW32ToW16((int32_t)v << 1);
}

static inline int16_t dsd_webrtc_apply_gain(int16_t v, int gain_num, int gain_den)
{
    int s = (v * gain_num) / gain_den;
    return ClipW32ToW16((int32_t)s);
}

int dsd_webrtc_scatter_interleave(int16_t *dst, int ch_index, int channels,
                                  int gain_num, int gain_den,
                                  const int16_t *mono, int out_len)
{
    int i;
    const int gain_x2 = (gain_num == 2 && gain_den == 1);

    if (channels == 2) {
        int16_t *d = dst + ch_index;

        if (gain_x2) {
            for (i = 0; i < out_len; i++, d += 2)
                *d = dsd_webrtc_apply_gain_x2(mono[i]);
        } else {
            for (i = 0; i < out_len; i++, d += 2)
                *d = dsd_webrtc_apply_gain(mono[i], gain_num, gain_den);
        }
    } else {
        if (gain_x2) {
            for (i = 0; i < out_len; i++)
                dst[(size_t)i * channels + ch_index] = dsd_webrtc_apply_gain_x2(mono[i]);
        } else {
            for (i = 0; i < out_len; i++)
                dst[(size_t)i * channels + ch_index] = dsd_webrtc_apply_gain(mono[i], gain_num, gain_den);
        }
    }
    return 0;
}

int dsd_webrtc_resample_interleave(DSDWebRtcChan *ch, int ratio,
                                   int16_t *in, int insamples,
                                   int16_t *dst, int ch_index, int channels,
                                   int gain_num, int gain_den, int *outsamples)
{
    int16_t stack_mono[DSD_WEBRTC_STACK_MONO_MAX];
    int16_t *mono = stack_mono;
    int mono_cap, out_len = 0, ret = 0;

    if (!ch || !in || !dst || !outsamples || insamples <= 0 || channels <= 0 ||
        ch_index < 0 || ch_index >= channels)
        return -1;

    mono_cap = insamples / ratio + 4;
    if (mono_cap > DSD_WEBRTC_STACK_MONO_MAX) {
        mono = (int16_t *)malloc((size_t)mono_cap * sizeof(int16_t));
        if (!mono)
            return -1;
    }

    ret = dsd_webrtc_resample(ch, ratio, in, insamples, mono, &out_len);
    if (ret == 0 && out_len > 0)
        dsd_webrtc_scatter_interleave(dst, ch_index, channels, gain_num, gain_den,
                                      mono, out_len);

    if (mono != stack_mono)
        free(mono);

    *outsamples = out_len;
    return ret;
}

int dsd_webrtc_resample_flush_interleave(DSDWebRtcChan *ch, int ratio,
                                         int16_t *dst, int ch_index, int channels,
                                         int gain_num, int gain_den, int *outsamples)
{
    int16_t stack_mono[DSD_WEBRTC_STACK_MONO_MAX];
    int16_t *mono = stack_mono;
    int out_len = 0, ret;

    if (!ch || !dst || !outsamples || ratio <= 0 || channels <= 0 ||
        ch_index < 0 || ch_index >= channels)
        return -1;

    if (ratio > DSD_WEBRTC_STACK_MONO_MAX) {
        mono = (int16_t *)malloc((size_t)ratio * sizeof(int16_t));
        if (!mono)
            return -1;
    }

    ret = dsd_webrtc_resample_flush(ch, ratio, mono, &out_len);
    if (ret == 0 && out_len > 0)
        dsd_webrtc_scatter_interleave(dst, ch_index, channels, gain_num, gain_den,
                                      mono, out_len);

    if (mono != stack_mono)
        free(mono);

    *outsamples = out_len;
    return ret;
}

int dsd_webrtc_resample_flush(DSDWebRtcChan *ch, int ratio,
                              int16_t *out, int *outsamples)
{
    int16_t pad_in[DSD_WEBRTC_REMAIN_MAX];
    int out_len = 0;

    if (!ch || !out || !outsamples || ratio <= 0)
        return -1;

    *outsamples = 0;
    if (ch->remains <= 0)
        return 0;

    if (!dsd_webrtc_chan_sane(ch, ratio))
        dsd_webrtc_chan_reset(ch);

    if (ch->remains >= ratio)
        return 0;

    memcpy(pad_in, ch->remains_buf, (size_t)ch->remains * sizeof(int16_t));
    memset(pad_in + ch->remains, 0,
           (size_t)(ratio - ch->remains) * sizeof(int16_t));
    ch->remains = 0;

    switch (ratio) {
    case DSD_WEBRTC_RATIO_2:
        resample_2_to_1(ch, ratio, out, pad_in, &out_len);
        break;
    case DSD_WEBRTC_RATIO_4:
        resample_4_to_1(ch, ratio, out, pad_in, &out_len);
        break;
    case DSD_WEBRTC_RATIO_8:
        resample_8_to_1(ch, ratio, out, pad_in, &out_len);
        break;
    case DSD_WEBRTC_RATIO_16:
        resample_16_to_1(ch, ratio, out, pad_in, &out_len);
        break;
    case DSD_WEBRTC_RATIO_32:
        resample_32_to_1(ch, ratio, out, pad_in, &out_len);
        break;
    default:
        return -1;
    }

    *outsamples = out_len;
    return 0;
}
