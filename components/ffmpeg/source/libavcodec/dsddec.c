/*
 * Direct Stream Digital (DSD) decoder
 * based on BSD licensed dsd2pcm by Sebastian Gesemann
 * Copyright (c) 2009, 2011 Sebastian Gesemann. All rights reserved.
 * Copyright (c) 2014 Peter Ross
 *
 * HC: decode_frame 内 DSD->PCM 后立即 WebRTC N:1（S16 交织输出）
 *     目标 PCM 采样率由 ffplayer 通过 out_pcm_rate 配置
 */

#include "libavutil/log.h"
#include "libavutil/mem.h"
#include "libavutil/opt.h"
#include "libavcodec/internal.h"
#include "avcodec.h"
#include "decode.h"
#include "dsd.h"
#include "dsd_webrtc_resample.h"

#define DSD_SILENCE 0x69
#define DSD_SILENCE_REVERSED 0x96

typedef struct DSDDecContext {
    const AVClass *class;
    DSDContext    *dsd;
    DSDWebRtcChan *webrtc;
    int16_t      **dsd_buf;
    int            dsd_buf_cap;
    int            out_frame_cap; /* DR1 池按此样点数分配，只增不减 */
    int            dsd_rate;
    int            out_rate;
    int            out_pcm_rate; /* AVOption：0 表示自动 */
    int            ratio;
    int            gain_num;
    int            gain_den;
} DSDDecContext;

#define OFFSET(x) offsetof(DSDDecContext, x)

static const AVOption dsddec_options[] = {
    { "out_pcm_rate", "target PCM sample rate in Hz (0=auto)",
      OFFSET(out_pcm_rate), AV_OPT_TYPE_INT,
      { .i64 = 0 }, 0, DSD_PCM_RATE_MAX,
      AV_OPT_FLAG_AUDIO_PARAM | AV_OPT_FLAG_DECODING_PARAM },
    { NULL }
};

static const AVClass dsddec_class = {
    .class_name = "dsddec",
    .item_name  = av_default_item_name,
    .option     = dsddec_options,
    .version    = LIBAVUTIL_VERSION_INT,
};

static int dsd_choose_out_rate(int dsd_pcm_rate)
{
    if (dsd_pcm_rate > 0 && (dsd_pcm_rate % 48000) == 0)
        return 48000;
    return 44100;
}

static int dsddec_ensure_buf(AVCodecContext *avctx, DSDDecContext *dc, int nb_in)
{
    int ch, ret;

    if (dc->dsd_buf_cap >= nb_in)
        return 0;

    for (ch = 0; ch < avctx->channels; ch++) {
        ret = av_reallocp(&dc->dsd_buf[ch], (size_t)nb_in * sizeof(int16_t));
        if (ret < 0)
            return ret;
    }
    dc->dsd_buf_cap = nb_in;
    return 0;
}

static av_cold int decode_init(AVCodecContext *avctx)
{
    DSDDecContext *dc = avctx->priv_data;
    int i;
    uint8_t silence;

    if (!avctx->channels)
        return AVERROR_INVALIDDATA;

    ff_init_dsd_data();

    dc->dsd = av_malloc_array(avctx->channels, sizeof(DSDContext));
    dc->webrtc = av_mallocz_array(avctx->channels, sizeof(DSDWebRtcChan));
    dc->dsd_buf = av_mallocz_array(avctx->channels, sizeof(int16_t *));
    if (!dc->dsd || !dc->webrtc || !dc->dsd_buf) {
        av_freep(&dc->dsd);
        av_freep(&dc->webrtc);
        av_freep(&dc->dsd_buf);
        return AVERROR(ENOMEM);
    }

    silence = avctx->codec_id == AV_CODEC_ID_DSD_LSBF ||
              avctx->codec_id == AV_CODEC_ID_DSD_LSBF_PLANAR ?
              DSD_SILENCE_REVERSED : DSD_SILENCE;
    for (i = 0; i < avctx->channels; i++) {
        dc->dsd[i].pos = 0;
        memset(dc->dsd[i].buf, silence, sizeof(dc->dsd[i].buf));
    }

    dc->dsd_rate = avctx->sample_rate;
    if (dc->dsd_rate > DSD_PCM_RATE_MAX) {
        av_log(avctx, AV_LOG_ERROR,
               "dsd: sample rate %d exceeds max %d (DSD512 not supported)\n",
               dc->dsd_rate, DSD_PCM_RATE_MAX);
        return AVERROR(ENOTSUP);
    }
    if (dc->out_pcm_rate > 0)
        dc->out_rate = dc->out_pcm_rate;
    else
        dc->out_rate = dsd_choose_out_rate(dc->dsd_rate);
    dc->ratio = dsd_webrtc_ratio_from_rates(dc->dsd_rate, dc->out_rate);

    if (dc->ratio) {
        dsd_webrtc_gain_for_ratio(dc->ratio, &dc->gain_num, &dc->gain_den);
        avctx->sample_fmt = AV_SAMPLE_FMT_S16;
        avctx->sample_rate = dc->out_rate;
        av_log(avctx, AV_LOG_INFO,
               "dsd: %d Hz -> PCM S16 %d Hz (%d:1), gain %d/%d, ch %d\n",
               dc->dsd_rate, dc->out_rate, dc->ratio,
               dc->gain_num, dc->gain_den, avctx->channels);
    } else {
        avctx->sample_fmt = AV_SAMPLE_FMT_S16P;
        av_log(avctx, AV_LOG_WARNING,
               "dsd: no WebRTC ratio for %d -> %d, output S16P at DSD rate\n",
               dc->dsd_rate, dc->out_rate);
    }

    return 0;
}

static av_cold int decode_close(AVCodecContext *avctx)
{
    DSDDecContext *dc = avctx->priv_data;
    int ch;

    if (!dc)
        return 0;

    if (dc->dsd_buf) {
        for (ch = 0; ch < avctx->channels; ch++)
            av_freep(&dc->dsd_buf[ch]);
    }
    av_freep(&dc->dsd_buf);
    av_freep(&dc->dsd);
    av_freep(&dc->webrtc);
    return 0;
}

typedef struct ThreadData {
    int16_t **planes;
    int         nb_samples;
    const AVPacket *avpkt;
} ThreadData;

static int dsd_channel(AVCodecContext *avctx, void *tdata, int j, int threadnr)
{
    int lsbf = avctx->codec_id == AV_CODEC_ID_DSD_LSBF ||
               avctx->codec_id == AV_CODEC_ID_DSD_LSBF_PLANAR;
    DSDDecContext *dc = avctx->priv_data;
    ThreadData *td = tdata;
    const AVPacket *avpkt = td->avpkt;
    int src_next, src_stride;
    int16_t *dst = td->planes[j];

    if (avctx->codec_id == AV_CODEC_ID_DSD_LSBF_PLANAR ||
        avctx->codec_id == AV_CODEC_ID_DSD_MSBF_PLANAR) {
        src_next   = td->nb_samples;
        src_stride = 1;
    } else {
        src_next   = 1;
        src_stride = avctx->channels;
    }

    ff_dsd2pcm_translate(&dc->dsd[j], td->nb_samples, lsbf,
                         avpkt->data + j * src_next, src_stride,
                         dst, 1);

    return 0;
}

static void dsd_decode_channels(AVCodecContext *avctx, ThreadData *td)
{
    int ch;

    if (avctx->channels <= 2) {
        for (ch = 0; ch < avctx->channels; ch++)
            dsd_channel(avctx, td, ch, 0);
    } else {
        avctx->execute2(avctx, dsd_channel, td, NULL, avctx->channels);
    }
}

static int dsddec_prepare_out_frame(AVCodecContext *avctx, DSDDecContext *dc,
                                    AVFrame *frame, int nb_out)
{
    int ret, alloc_samples;

    if (nb_out <= 0)
        return AVERROR_INVALIDDATA;

    if (nb_out > dc->out_frame_cap) {
        dc->out_frame_cap = nb_out;
        av_frame_unref(frame);
    }

    if (frame->buf[0] &&
        frame->format == AV_SAMPLE_FMT_S16 &&
        frame->sample_rate == dc->out_rate &&
        dc->out_frame_cap >= nb_out) {
        ret = av_frame_make_writable(frame);
        if (ret >= 0) {
            frame->nb_samples     = nb_out;
            frame->channel_layout = avctx->channel_layout;
            return 0;
        }
        av_frame_unref(frame);
    }

    alloc_samples = dc->out_frame_cap > 0 ? dc->out_frame_cap : nb_out;
    if (!frame->buf[0])
        ;
    else
        av_frame_unref(frame);

    frame->format         = AV_SAMPLE_FMT_S16;
    frame->nb_samples     = alloc_samples;
    frame->sample_rate    = dc->out_rate;
    frame->channel_layout = avctx->channel_layout;
    ret = ff_get_buffer(avctx, frame, 0);
    if (ret < 0) {
        dc->out_frame_cap = 0;
        return ret;
    }
    frame->nb_samples = nb_out;
    return 0;
}

#define DSD_WEBRTC_STACK_MONO_MAX 512

static int dsddec_flush_webrtc(AVCodecContext *avctx, AVFrame *frame,
                               int *got_frame_ptr)
{
    DSDDecContext *dc = avctx->priv_data;
    int16_t stack_mono[DSD_WEBRTC_STACK_MONO_MAX];
    int16_t *mono = stack_mono;
    int ch, nb_out = 0, ch_out, ret;
    int16_t *dst;

    *got_frame_ptr = 0;
    if (!dc->ratio)
        return 0;

    if (dc->ratio > DSD_WEBRTC_STACK_MONO_MAX) {
        mono = av_malloc_array(dc->ratio, sizeof(int16_t));
        if (!mono)
            return AVERROR(ENOMEM);
    }

    ret = dsd_webrtc_resample_flush(&dc->webrtc[0], dc->ratio, mono, &nb_out);
    if (ret < 0)
        goto done;
    if (nb_out <= 0)
        goto done;

    ret = dsddec_prepare_out_frame(avctx, dc, frame, nb_out);
    if (ret < 0)
        goto done;
    dst = (int16_t *)frame->data[0];
    dsd_webrtc_scatter_interleave(dst, 0, avctx->channels,
                                  dc->gain_num, dc->gain_den, mono, nb_out);

    for (ch = 1; ch < avctx->channels; ch++) {
        ch_out = 0;
        ret = dsd_webrtc_resample_flush_interleave(&dc->webrtc[ch], dc->ratio,
                                                   dst, ch, avctx->channels,
                                                   dc->gain_num, dc->gain_den,
                                                   &ch_out);
        if (ret < 0)
            goto done;
        if (ch_out != nb_out) {
            ret = AVERROR_INVALIDDATA;
            goto done;
        }
    }

    *got_frame_ptr = 1;
    ret = 0;

done:
    if (mono != stack_mono)
        av_free(mono);
    return ret;
}

static int decode_frame(AVCodecContext *avctx, AVFrame *frame,
                        int *got_frame_ptr, AVPacket *avpkt)
{
    DSDDecContext *dc = avctx->priv_data;
    ThreadData td;
    int16_t stack_mono[DSD_WEBRTC_STACK_MONO_MAX];
    int16_t *mono = stack_mono;
    int mono_cap, nb_in, nb_out = 0, ret, ch;
    int16_t *dst;

    *got_frame_ptr = 0;

    if (!avpkt->data || avpkt->size == 0) {
        if (dc->ratio)
            return dsddec_flush_webrtc(avctx, frame, got_frame_ptr);
        return 0;
    }

    nb_in = avpkt->size / avctx->channels;
    if (nb_in <= 0)
        return AVERROR_INVALIDDATA;

    if (!dc->ratio) {
        frame->nb_samples = nb_in;
        if (frame->buf[0]) {
            if (frame->format != avctx->sample_fmt ||
                frame->nb_samples < nb_in) {
                av_frame_unref(frame);
            } else if (av_frame_make_writable(frame) < 0) {
                av_frame_unref(frame);
            }
        }
        if (!frame->buf[0]) {
            if ((ret = ff_get_buffer(avctx, frame, 0)) < 0)
                return ret;
        }
        frame->nb_samples = nb_in;
        td.planes     = (int16_t **)frame->extended_data;
        td.nb_samples = nb_in;
        td.avpkt      = avpkt;
        dsd_decode_channels(avctx, &td);
        *got_frame_ptr = 1;
        return avpkt->size;
    }

    ret = dsddec_ensure_buf(avctx, dc, nb_in);
    if (ret < 0)
        return ret;

    td.planes     = dc->dsd_buf;
    td.nb_samples = nb_in;
    td.avpkt      = avpkt;
    dsd_decode_channels(avctx, &td);

    mono_cap = nb_in / dc->ratio + 4;
    if (mono_cap > DSD_WEBRTC_STACK_MONO_MAX) {
        mono = av_malloc_array(mono_cap, sizeof(int16_t));
        if (!mono)
            return AVERROR(ENOMEM);
    }

    ret = dsd_webrtc_resample(&dc->webrtc[0], dc->ratio,
                              dc->dsd_buf[0], nb_in, mono, &nb_out);
    if (ret < 0) {
        if (mono != stack_mono)
            av_free(mono);
        return ret;
    }
    if (nb_out <= 0) {
        if (mono != stack_mono)
            av_free(mono);
        return avpkt->size;
    }

    ret = dsddec_prepare_out_frame(avctx, dc, frame, nb_out);
    if (ret < 0) {
        if (mono != stack_mono)
            av_free(mono);
        return ret;
    }
    dst = (int16_t *)frame->data[0];
    dsd_webrtc_scatter_interleave(dst, 0, avctx->channels,
                                  dc->gain_num, dc->gain_den, mono, nb_out);
    if (mono != stack_mono)
        av_free(mono);

    for (ch = 1; ch < avctx->channels; ch++) {
        int ch_out = 0;

        ret = dsd_webrtc_resample_interleave(&dc->webrtc[ch], dc->ratio,
                                             dc->dsd_buf[ch], nb_in,
                                             dst, ch, avctx->channels,
                                             dc->gain_num, dc->gain_den,
                                             &ch_out);
        if (ret < 0)
            return ret;
        if (ch_out != nb_out)
            return AVERROR_INVALIDDATA;
    }

    *got_frame_ptr = 1;
    return avpkt->size;
}

#define DSD_DECODER(id_, name_, long_name_) \
    AVCodec ff_##name_##_decoder = { \
        .name           = #name_, \
        .long_name      = NULL_IF_CONFIG_SMALL(long_name_), \
        .type           = AVMEDIA_TYPE_AUDIO, \
        .id             = AV_CODEC_ID_##id_, \
        .priv_data_size = sizeof(DSDDecContext), \
        .priv_class     = &dsddec_class, \
        .init           = decode_init, \
        .close          = decode_close, \
        .decode         = decode_frame, \
        .capabilities    = AV_CODEC_CAP_DR1 | AV_CODEC_CAP_SLICE_THREADS \
                           | AV_CODEC_CAP_DELAY, \
        .sample_fmts     = (const enum AVSampleFormat[]){ AV_SAMPLE_FMT_S16, \
                                                          AV_SAMPLE_FMT_S16P, \
                                                          AV_SAMPLE_FMT_NONE }, \
    };

DSD_DECODER(DSD_LSBF, dsd_lsbf, "DSD (Direct Stream Digital), least significant bit first")
DSD_DECODER(DSD_MSBF, dsd_msbf, "DSD (Direct Stream Digital), most significant bit first")
DSD_DECODER(DSD_MSBF_PLANAR, dsd_msbf_planar, "DSD (Direct Stream Digital), most significant bit first, planar")
DSD_DECODER(DSD_LSBF_PLANAR, dsd_lsbf_planar, "DSD (Direct Stream Digital), least significant bit first, planar")
