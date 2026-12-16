/*
 * MJPEG decoder
 * Copyright (c) 2000, 2001 Fabrice Bellard
 * Copyright (c) 2003 Alex Beregszaszi
 * Copyright (c) 2003-2004 Michael Niedermayer
 *
 * Support for external huffman table, various fixes (AVID workaround),
 * aspecting, new decode_frame mechanism and apple mjpeg-b support
 *                                  by Alex Beregszaszi
 *
 * This file is part of FFmpeg.
 *
 * FFmpeg is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 *
 * FFmpeg is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with FFmpeg; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA
 */

/**
 * @file
 * MJPEG decoder.
 */

#include "libavutil/imgutils.h"
#include "libavutil/avassert.h"
#include "libavutil/opt.h"
#include "libavformat/avio.h"
#include "libavutil/time.h"

#include "avcodec.h"
#include "blockdsp.h"
#include "copy_block.h"
#include "decode.h"
#include "hwconfig.h"
#include "idctdsp.h"
#include "internal.h"
#include "decheck.h"

#include <string.h>
#include "jpegtables.h"
#include "mjpeg.h"
#include "mjpegdec.h"
#include "jpeglsdec.h"
#include "profiles.h"
#include "put_bits.h"
#include "tiff.h"
#include "exif.h"
#include "bytestream.h"
#include "packet.h"
#ifdef CONFIG_FFMPEG_LXF
#include <local_xform.h>
#endif

#include <stdio.h>
#include <unistd.h>
#include <fcntl.h>

#include <hcuapi/vidmp.h>
#include <hcuapi/dis.h>
#include <hcuapi/mmz.h>
#include <hudi/hudi_mmz.h>

#ifdef __linux__
#include <sys/time.h>
#include <sys/msg.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <sys/epoll.h>
#include <sys/mman.h>
#include <linux/ioctl.h>
#include <hcuapi/kumsgq.h>
#else
#include <sys/ioctl.h>
#include <nuttx/wqueue.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <freertos/semphr.h>
#include <freertos/queue.h>
#include <kernel/dynload.h>

static inline void thread_yield(TickType_t *prev_tick, int y)
{
    int cur_tick;
    if (y % 64 == 63) {
        cur_tick = xTaskGetTickCount();
        if ((cur_tick - *prev_tick) > PICTURE_DECODE_THREAD_YIELD_INTERVAL) {
            //av_log(NULL, AV_LOG_DEBUG, "previous_tick_count %d, current_tick_count %d\n",
            //    *prev_tick, cur_tick);
            *prev_tick = cur_tick;
            taskYIELD();
        }
    }

}
#endif

#include <hcuapi/imgdec.h>

static void mjpeg_free_blocks(MJpegDecodeContext *s)
{
    for (int i = 0; i < s->nb_components; i++) {
        if (s->blocks_hcbuf[i]) {
            av_mmz_frame_buffer_unref(&s->blocks_hcbuf[i]);
        } else if (s->blocks_sysbuf[i]) {
            av_freep(&s->blocks_sysbuf[i]);
        }
    }
}

#define ROUNDUP(a, b)    (((a) + ((b) - 1)) & ~((b) - 1))
#define MAT_COEF_FRAC_NBIT 10
#define MAT_COEF(x) (int)((x) * (1 << MAT_COEF_FRAC_NBIT))
#define MAT_ROUND(x) ((x) >> MAT_COEF_FRAC_NBIT)
#define MAT_ROUNDA(x) ((x) >> (MAT_COEF_FRAC_NBIT + 8))

static inline void rgb2yuv(int r, int g, int b, int *y, int *u, int *v)
{
    *y = MAT_ROUND(r * MAT_COEF(0.2126f) + g * MAT_COEF(0.7152f) + b * MAT_COEF(0.0722f));
    *u = MAT_ROUND((b - *y) * MAT_COEF(1 / 1.8556f)) + 0x80;
    *v = MAT_ROUND((r - *y) * MAT_COEF(1 / 1.5748)) + 0x80;
}

static inline void rgba2yuv(int r, int g, int b, int a, int *y, int *u, int *v)
{
    if (a != 0)
        a++;
    *y = MAT_ROUND(r * MAT_COEF(0.2126f) + g * MAT_COEF(0.7152f) + b * MAT_COEF(0.0722f));
    *u = MAT_ROUNDA((b - *y) * MAT_COEF(1 / 1.8556f) * a) + 0x80;
    *v = MAT_ROUNDA((r - *y) * MAT_COEF(1 / 1.5748) * a) + 0x80;
    *y = *y * a >> 8;
}

static void rgba_scan(int shift, int alpha, int block_linesize,
    uint8_t *r, uint8_t *g, uint8_t *b, uint8_t *a,
    uint8_t *ptr, uint8_t *ptr1, uint8_t *ptr2)
{
    int y, u, v;
    if (shift > 0) {
        uint16_t *r16 = (uint16_t *)r;
        uint16_t *g16 = (uint16_t *)g;
        uint16_t *b16 = (uint16_t *)b;
        uint16_t *a16 = (uint16_t *)a;
        if (alpha) {
            for(int i = 0; i < block_linesize; i++) {
                rgba2yuv(r16[i] >> shift, g16[i] >> shift, b16[i] >> shift, a16[i] >> shift, &y, &u, &v);
                ptr[i] = y;
                ptr1[i] = u;
                ptr2[i] = v;
            }
        } else {
            for(int i = 0; i < block_linesize; i++) {
                rgb2yuv(r16[i] >> shift, g16[i] >> shift, b16[i] >> shift, &y, &u, &v);
                ptr[i] = y;
                ptr1[i] = u;
                ptr2[i] = v;
            }
        }
    } else {
        if (alpha) {
            for(int i = 0; i < block_linesize; i++) {
                rgba2yuv(r[i], g[i], b[i], a[i], &y, &u, &v);
                ptr[i] = y;
                ptr1[i] = u;
                ptr2[i] = v;
            }
        } else {
            for(int i = 0; i < block_linesize; i++) {
                rgb2yuv(r[i], g[i], b[i], &y, &u, &v);
                ptr[i] = y;
                ptr1[i] = u;
                ptr2[i] = v;
            }
        }
    }
}

#ifdef CONFIG_FFMPEG_LXF
static Lxf *create_lxf_block_ctx(MJpegDecodeContext *s, const LxfRect *cropping,
                                 const LxfRect *viewport);
#endif

static int init_default_huffman_tables(MJpegDecodeContext *s)
{
    static const struct {
        int class;
        int index;
        const uint8_t *bits;
        const uint8_t *values;
        int length;
    } ht[] = {
        { 0, 0, avpriv_mjpeg_bits_dc_luminance,
                avpriv_mjpeg_val_dc, 12 },
        { 0, 1, avpriv_mjpeg_bits_dc_chrominance,
                avpriv_mjpeg_val_dc, 12 },
        { 1, 0, avpriv_mjpeg_bits_ac_luminance,
                avpriv_mjpeg_val_ac_luminance,   162 },
        { 1, 1, avpriv_mjpeg_bits_ac_chrominance,
                avpriv_mjpeg_val_ac_chrominance, 162 },
        { 2, 0, avpriv_mjpeg_bits_ac_luminance,
                avpriv_mjpeg_val_ac_luminance,   162 },
        { 2, 1, avpriv_mjpeg_bits_ac_chrominance,
                avpriv_mjpeg_val_ac_chrominance, 162 },
    };
    int i, ret;

    for (i = 0; i < FF_ARRAY_ELEMS(ht); i++) {
        ff_free_vlc(&s->vlcs[ht[i].class][ht[i].index]);
        ret = ff_mjpeg_build_vlc(&s->vlcs[ht[i].class][ht[i].index],
                                 ht[i].bits, ht[i].values,
                                 ht[i].class == 1, s->avctx);
        if (ret < 0)
            return ret;

        if (ht[i].class < 2) {
            memcpy(s->raw_huffman_lengths[ht[i].class][ht[i].index],
                   ht[i].bits + 1, 16);
            memcpy(s->raw_huffman_values[ht[i].class][ht[i].index],
                   ht[i].values, ht[i].length);
        }
    }

    return 0;
}

static void parse_avid(MJpegDecodeContext *s, uint8_t *buf, int len)
{
    s->buggy_avid = 1;
    if (len > 14 && buf[12] == 1) /* 1 - NTSC */
        s->interlace_polarity = 1;
    if (len > 14 && buf[12] == 2) /* 2 - PAL */
        s->interlace_polarity = 0;
    if (s->avctx->debug & FF_DEBUG_PICT_INFO)
        av_log(s->avctx, AV_LOG_INFO, "AVID: len:%d %d\n", len, len > 14 ? buf[12] : -1);
}

static void init_idct(AVCodecContext *avctx)
{
    MJpegDecodeContext *s = avctx->priv_data;

    ff_idctdsp_init(&s->idsp, avctx);
    ff_init_scantable(s->idsp.idct_permutation, &s->scantable,
                      ff_zigzag_direct);
}

static void auto_set_lowres(AVCodecContext *avctx) {
    int width = avctx->width;
    int height = avctx->height;

    if (avctx->lowres > 0) {
        avctx->vdec_knobs |= VDEC_KNOB_LOWRES_COMPACT;
        return;
    }

    while ((width > 1920 || height > 1080) && avctx->lowres < 3) {
        width >>= 1;
        height >>= 1;
        ++avctx->lowres;
    }
    if ((width * height <  1280 * 720) && avctx->lowres > 0) {
        --avctx->lowres;
    }
    if (avctx->lowres > 0) {
        avctx->vdec_knobs |= VDEC_KNOB_LOWRES_COMPACT;
    }
}

av_cold int ff_mjpeg_decode_init(AVCodecContext *avctx)
{
    MJpegDecodeContext *s = avctx->priv_data;
    int ret;

    s->hw_dec = -1;

    if (!s->picture_ptr) {
        s->picture = av_frame_alloc();
        if (!s->picture)
            return AVERROR(ENOMEM);
        s->picture_ptr = s->picture;
    }

    s->pkt = av_packet_alloc();
    if (!s->pkt)
        return AVERROR(ENOMEM);

    s->avctx = avctx;
    auto_set_lowres(avctx);
    av_log(avctx, AV_LOG_INFO, "auto set lowres=%d\n", avctx->lowres);
    ff_blockdsp_init(&s->bdsp, avctx);
    ff_hpeldsp_init(&s->hdsp, avctx->flags);
    init_idct(avctx);
    s->buffer_size   = 0;
    s->buffer        = NULL;
    s->start_code    = -1;
    s->first_picture = 1;
    s->got_picture   = 0;
    s->pb            = NULL;
    s->ioctx_buffer  = NULL;
    s->ioctx_buffer_size = 0;
    s->ioctx_buffer_pos  = 0;
    s->ioctx_buffer_from_mmz = 0;
    s->ioctx_data_size   = 0;
    s->orig_height    = avctx->coded_height;
    avctx->chroma_sample_location = AVCHROMA_LOC_CENTER;
    avctx->colorspace = AVCOL_SPC_BT470BG;
    s->hwaccel_pix_fmt = s->hwaccel_sw_pix_fmt = AV_PIX_FMT_NONE;

    if ((ret = init_default_huffman_tables(s)) < 0)
        return ret;

    if (s->extern_huff) {
        av_log(avctx, AV_LOG_INFO, "using external huffman table\n");
        if ((ret = init_get_bits(&s->gb, avctx->extradata, avctx->extradata_size * 8)) < 0)
            return ret;
        if (ff_mjpeg_decode_dht(s)) {
            av_log(avctx, AV_LOG_ERROR,
                   "error using external huffman table, switching back to internal\n");
            if ((ret = init_default_huffman_tables(s)) < 0)
                return ret;
        }
    }
    if (avctx->field_order == AV_FIELD_BB) { /* quicktime icefloe 019 */
        s->interlace_polarity = 1;           /* bottom field first */
        av_log(avctx, AV_LOG_DEBUG, "bottom field first\n");
    } else if (avctx->field_order == AV_FIELD_UNKNOWN) {
        if (avctx->codec_tag == AV_RL32("MJPG"))
            s->interlace_polarity = 1;
    }

    if (avctx->codec_id == AV_CODEC_ID_SMVJPEG) {
        if (avctx->extradata_size >= 4)
            s->smv_frames_per_jpeg = AV_RL32(avctx->extradata);

        if (s->smv_frames_per_jpeg <= 0) {
            av_log(avctx, AV_LOG_ERROR, "Invalid number of frames per jpeg.\n");
            return AVERROR_INVALIDDATA;
        }

        s->smv_frame = av_frame_alloc();
        if (!s->smv_frame)
            return AVERROR(ENOMEM);
    } else if (avctx->extradata_size > 8
        && AV_RL32(avctx->extradata) == 0x2C
        && AV_RL32(avctx->extradata+4) == 0x18) {
        parse_avid(s, avctx->extradata, avctx->extradata_size);
    }

    if (avctx->codec->id == AV_CODEC_ID_AMV)
        s->flipped = 1;

    return 0;
}


/* quantize tables */
int ff_mjpeg_decode_dqt(MJpegDecodeContext *s)
{
    int len, index, i;

    len = get_bits(&s->gb, 16) - 2;

    if (8*len > get_bits_left(&s->gb)) {
        av_log(s->avctx, AV_LOG_ERROR, "dqt: len %d is too large\n", len);
        return AVERROR_INVALIDDATA;
    }

    while (len >= 65) {
        int pr = get_bits(&s->gb, 4);
        if (pr > 1) {
            av_log(s->avctx, AV_LOG_ERROR, "dqt: invalid precision\n");
            return AVERROR_INVALIDDATA;
        }
        index = get_bits(&s->gb, 4);
        if (index >= 4)
            return -1;
        av_log(s->avctx, AV_LOG_DEBUG, "index=%d\n", index);
        /* read quant table */
        for (i = 0; i < 64; i++) {
            s->quant_matrixes[index][i] = get_bits(&s->gb, pr ? 16 : 8);
            if (s->quant_matrixes[index][i] == 0) {
                av_log(s->avctx, AV_LOG_ERROR, "dqt: 0 quant value\n");
                return AVERROR_INVALIDDATA;
            }
        }

        // XXX FIXME fine-tune, and perhaps add dc too
        s->qscale[index] = FFMAX(s->quant_matrixes[index][1],
                                 s->quant_matrixes[index][8]) >> 1;
        av_log(s->avctx, AV_LOG_DEBUG, "qscale[%d]: %d\n",
               index, s->qscale[index]);
        len -= 1 + 64 * (1+pr);
    }
    return 0;
}

/* decode huffman tables and build VLC decoders */
int ff_mjpeg_decode_dht(MJpegDecodeContext *s)
{
    int len, index, i, class, n, v;
    uint8_t bits_table[17];
    uint8_t val_table[256];
    int ret = 0;

    len = get_bits(&s->gb, 16) - 2;

    if (8*len > get_bits_left(&s->gb)) {
        av_log(s->avctx, AV_LOG_ERROR, "dht: len %d is too large\n", len);
        return AVERROR_INVALIDDATA;
    }

    while (len > 0) {
        if (len < 17)
            return AVERROR_INVALIDDATA;
        class = get_bits(&s->gb, 4);
        if (class >= 2)
            return AVERROR_INVALIDDATA;
        index = get_bits(&s->gb, 4);
        if (index >= 4)
            return AVERROR_INVALIDDATA;
        n = 0;
        for (i = 1; i <= 16; i++) {
            bits_table[i] = get_bits(&s->gb, 8);
            n += bits_table[i];
        }
        len -= 17;
        if (len < n || n > 256)
            return AVERROR_INVALIDDATA;

        for (i = 0; i < n; i++) {
            v = get_bits(&s->gb, 8);
            val_table[i] = v;
        }
        len -= n;

        /* build VLC and flush previous vlc if present */
        ff_free_vlc(&s->vlcs[class][index]);
        av_log(s->avctx, AV_LOG_DEBUG, "class=%d index=%d nb_codes=%d\n",
               class, index, n);
        if ((ret = ff_mjpeg_build_vlc(&s->vlcs[class][index], bits_table,
                                      val_table, class > 0, s->avctx)) < 0)
            return ret;

        if (class > 0) {
            ff_free_vlc(&s->vlcs[2][index]);
            if ((ret = ff_mjpeg_build_vlc(&s->vlcs[2][index], bits_table,
                                          val_table, 0, s->avctx)) < 0)
                return ret;
        }

        for (i = 0; i < 16; i++)
            s->raw_huffman_lengths[class][index][i] = bits_table[i + 1];
        for (i = 0; i < 256; i++)
            s->raw_huffman_values[class][index][i] = val_table[i];
    }
    return 0;
}

/**
 * Set maximum scan times based on the ratio between original image size and target display size.
 * For images with high scaling ratio, reduce the number of scans to improve performance.
 */
static void set_max_scan_times(MJpegDecodeContext *s)
{
    int orig_width = s->avctx->coded_width;
    int orig_height = s->avctx->coded_height;
    int render_width = s->avctx->render_width;
    int render_height = s->avctx->render_height;
    float scale_x, scale_y, max_scale;

    // Use original dimensions if render_width/height are 0 or invalid
    if (render_width <= 0) render_width = orig_width;
    if (render_height <= 0) render_height = orig_height;

    // Calculate width and height scaling ratios
    scale_x = (float)orig_width / render_width;
    scale_y = (float)orig_height / render_height;
    max_scale = FFMIN(scale_x, scale_y);

    // Determine maximum scan times based on scaling ratio
    if (max_scale >= 8.0f) {
        s->max_scan_times = 3;
    } else if (max_scale >= 6.0f) {
        s->max_scan_times = 4;
    } else if (max_scale >= 4.0f) {
        s->max_scan_times = 5;
    } else if (max_scale >= 2.0f) {
        s->max_scan_times = 6;
    } else if (max_scale >= 1.5f) {
        s->max_scan_times = 7;
    } else if (max_scale >= 1.2f) {
        s->max_scan_times = 8;
    } else {
        s->max_scan_times = 20; // 20 effectively no limit
    }

    av_log(s->avctx, AV_LOG_WARNING,
        "Set max scan times: orig=%dx%d, render=%dx%d, scale=%.1f, max_scans=%d\n",
        orig_width, orig_height, render_width, render_height,
        max_scale, s->max_scan_times);
}

int ff_mjpeg_decode_sof(MJpegDecodeContext *s)
{
    int len, nb_components, i, width, height, bits, ret, size_change;
    unsigned pix_fmt_id;
    int h_count[MAX_COMPONENTS] = { 0 };
    int v_count[MAX_COMPONENTS] = { 0 };

    s->cur_scan = 0;
    memset(s->upscale_h, 0, sizeof(s->upscale_h));
    memset(s->upscale_v, 0, sizeof(s->upscale_v));

    len     = get_bits(&s->gb, 16);
    bits    = get_bits(&s->gb, 8);

    if (bits > 16 || bits < 1) {
        av_log(s->avctx, AV_LOG_ERROR, "bits %d is invalid\n", bits);
        return AVERROR_INVALIDDATA;
    }

    if (s->avctx->bits_per_raw_sample != bits) {
        av_log(s->avctx, s->avctx->bits_per_raw_sample > 0 ? AV_LOG_INFO : AV_LOG_DEBUG,
            "Changing bps from %d to %d\n", s->avctx->bits_per_raw_sample, bits);
        s->avctx->bits_per_raw_sample = bits;
        init_idct(s->avctx);
    }
    if (s->pegasus_rct)
        bits = 9;
    if (bits == 9 && !s->pegasus_rct)
        s->rct  = 1;    // FIXME ugly

    if (!s->avctx->pic_hw_support && s->avctx->lowres > 0) {
        if (bits == 9 || bits == 10 || bits == 12 || s->lossless) {
            s->avctx->lowres = 0;
            s->avctx->vdec_knobs &= ~VDEC_KNOB_LOWRES_COMPACT;
            if (s->lossless) {
                s->avctx->vdec_knobs &= ~VDEC_KNOB_DECODE_TO_NV12;
            }
            ff_blockdsp_init(&s->bdsp, s->avctx);
            ff_hpeldsp_init(&s->hdsp, s->avctx->flags);
            init_idct(s->avctx);
        }
    }

    if(s->lossless && s->avctx->lowres){
        av_log(s->avctx, AV_LOG_ERROR, "lowres is not possible with lossless jpeg\n");
        return -1;
    }

    height = get_bits(&s->gb, 16);
    width  = get_bits(&s->gb, 16);

    // HACK for odd_height.mov
    if (s->interlaced && s->width == width && s->height == height + 1)
        height= s->height;

    av_log(s->avctx, AV_LOG_DEBUG, "sof0: picture: %dx%d\n", width, height);
    if (av_image_check_size(width, height, 0, s->avctx) < 0)
        return AVERROR_INVALIDDATA;
    /* Skip buf_size check in streaming mode (data is read from pb, not from packet buffer) */
    if (!s->pb && s->buf_size && (width + 7) / 8 * ((height + 7) / 8) > s->buf_size * 4LL)
        return AVERROR_INVALIDDATA;

    nb_components = get_bits(&s->gb, 8);
    if (nb_components <= 0 ||
        nb_components > MAX_COMPONENTS)
        return -1;
    if (s->interlaced && (s->bottom_field == !s->interlace_polarity)) {
        if (nb_components != s->nb_components) {
            av_log(s->avctx, AV_LOG_ERROR,
                   "nb_components changing in interlaced picture\n");
            return AVERROR_INVALIDDATA;
        }
    }
    if (s->ls && !(bits <= 8 || nb_components == 1)) {
        avpriv_report_missing_feature(s->avctx,
                                      "JPEG-LS that is not <= 8 "
                                      "bits/component or 16-bit gray");
        return AVERROR_PATCHWELCOME;
    }
    if (len != 8 + 3 * nb_components) {
        av_log(s->avctx, AV_LOG_ERROR, "decode_sof0: error, len(%d) mismatch %d components\n",
            len, nb_components);
        return AVERROR_INVALIDDATA;
    }

    s->nb_components = nb_components;
    s->h_max         = 1;
    s->v_max         = 1;
    for (i = 0; i < nb_components; i++) {
        /* component id */
        s->component_id[i] = get_bits(&s->gb, 8) - 1;
        h_count[i]         = get_bits(&s->gb, 4);
        v_count[i]         = get_bits(&s->gb, 4);
        /* compute hmax and vmax (only used in interleaved case) */
        if (h_count[i] > s->h_max)
            s->h_max = h_count[i];
        if (v_count[i] > s->v_max)
            s->v_max = v_count[i];
        s->quant_index[i] = get_bits(&s->gb, 8);
        if (s->quant_index[i] >= 4) {
            av_log(s->avctx, AV_LOG_ERROR, "quant_index is invalid\n");
            return AVERROR_INVALIDDATA;
        }
        if (!h_count[i] || !v_count[i]) {
            av_log(s->avctx, AV_LOG_ERROR,
                   "Invalid sampling factor in component %d %d:%d\n",
                   i, h_count[i], v_count[i]);
            return AVERROR_INVALIDDATA;
        }

        av_log(s->avctx, AV_LOG_DEBUG, "component %d %d:%d id: %d quant:%d\n",
               i, h_count[i], v_count[i],
               s->component_id[i], s->quant_index[i]);
    }
    if (   nb_components == 4
        && s->component_id[0] == 'C' - 1
        && s->component_id[1] == 'M' - 1
        && s->component_id[2] == 'Y' - 1
        && s->component_id[3] == 'K' - 1)
        s->adobe_transform = 0;

    if (s->ls && (s->h_max > 1 || s->v_max > 1)) {
        avpriv_report_missing_feature(s->avctx, "Subsampling in JPEG-LS");
        return AVERROR_PATCHWELCOME;
    }

    if (s->bayer) {
        if (nb_components == 2) {
            /* Bayer images embedded in DNGs can contain 2 interleaved components and the
               width stored in their SOF3 markers is the width of each one.  We only output
               a single component, therefore we need to adjust the output image width.  We
               handle the deinterleaving (but not the debayering) in this file. */
            width *= 2;
        }
        /* They can also contain 1 component, which is double the width and half the height
            of the final image (rows are interleaved).  We don't handle the decoding in this
            file, but leave that to the TIFF/DNG decoder. */
    }

    /* if different size, realloc/alloc picture */
    if (width != s->width || height != s->height || bits != s->bits ||
        memcmp(s->h_count, h_count, sizeof(h_count))                ||
        memcmp(s->v_count, v_count, sizeof(v_count))) {
        size_change = 1;

        s->width      = width;
        s->height     = height;
        s->bits       = bits;
        memcpy(s->h_count, h_count, sizeof(h_count));
        memcpy(s->v_count, v_count, sizeof(v_count));
        s->interlaced = 0;
        s->got_picture = 0;

        /* test interlaced mode */
        if (s->first_picture   &&
            (s->multiscope != 2 || s->avctx->time_base.den >= 25 * s->avctx->time_base.num) &&
            s->orig_height != 0 &&
            s->height < ((s->orig_height * 3) / 4)) {
            s->interlaced                    = 1;
            s->bottom_field                  = s->interlace_polarity;
            s->picture_ptr->interlaced_frame = 1;
            s->picture_ptr->top_field_first  = !s->interlace_polarity;
            height *= 2;
        }

        ret = ff_set_dimensions(s->avctx, width, height);
        if (ret < 0)
            return ret;

        if ((s->avctx->codec_tag == MKTAG('A', 'V', 'R', 'n') ||
             s->avctx->codec_tag == MKTAG('A', 'V', 'D', 'J')) &&
            s->orig_height < height)
            s->avctx->height = AV_CEIL_RSHIFT(s->orig_height, s->avctx->lowres);

        s->first_picture = 0;
    } else {
        size_change = 0;
    }

    if (s->avctx->codec_id == AV_CODEC_ID_SMVJPEG) {
        s->avctx->height = s->avctx->coded_height / s->smv_frames_per_jpeg;
        if (s->avctx->height <= 0)
            return AVERROR_INVALIDDATA;
    }

    if (s->got_picture && s->interlaced && (s->bottom_field == !s->interlace_polarity)) {
        if (s->progressive) {
            avpriv_request_sample(s->avctx, "progressively coded interlaced picture");
            return AVERROR_INVALIDDATA;
        }
    } else {
        if (s->v_max == 1 && s->h_max == 1 && s->lossless==1 && (nb_components==3 || nb_components==4))
            s->rgb = 1;
        else if (!s->lossless)
            s->rgb = 0;
        /* XXX: not complete test ! */
        pix_fmt_id = ((unsigned)s->h_count[0] << 28) | (s->v_count[0] << 24) |
                     (s->h_count[1] << 20) | (s->v_count[1] << 16) |
                     (s->h_count[2] << 12) | (s->v_count[2] <<  8) |
                     (s->h_count[3] <<  4) |  s->v_count[3];
        av_log(s->avctx, AV_LOG_DEBUG, "pix fmt id %x\n", pix_fmt_id);
        /* NOTE we do not allocate pictures large enough for the possible
         * padding of h/v_count being 4 */
        if (!(pix_fmt_id & 0xD0D0D0D0))
            pix_fmt_id -= (pix_fmt_id & 0xF0F0F0F0) >> 1;
        if (!(pix_fmt_id & 0x0D0D0D0D))
            pix_fmt_id -= (pix_fmt_id & 0x0F0F0F0F) >> 1;

        for (i = 0; i < 8; i++) {
            int j = 6 + (i&1) - (i&6);
            int is = (pix_fmt_id >> (4*i)) & 0xF;
            int js = (pix_fmt_id >> (4*j)) & 0xF;

            if (is == 1 && js != 2 && (i < 2 || i > 5))
                js = (pix_fmt_id >> ( 8 + 4*(i&1))) & 0xF;
            if (is == 1 && js != 2 && (i < 2 || i > 5))
                js = (pix_fmt_id >> (16 + 4*(i&1))) & 0xF;

            if (is == 1 && js == 2) {
                if (i & 1) s->upscale_h[j/2] = 1;
                else       s->upscale_v[j/2] = 1;
            }
        }

        if (s->bayer) {
            if (pix_fmt_id != 0x11110000 && pix_fmt_id != 0x11000000)
                goto unk_pixfmt;
        }

        switch (pix_fmt_id) {
        case 0x11110000: /* for bayer-encoded huffman lossless JPEGs embedded in DNGs */
            if (!s->bayer)
                goto unk_pixfmt;
            s->avctx->pix_fmt = AV_PIX_FMT_GRAY16LE;
            break;
        case 0x11111100:
            if (s->rgb)
                s->avctx->pix_fmt = s->bits <= 9 ? AV_PIX_FMT_BGR24 : AV_PIX_FMT_BGR48;
            else {
                if (   s->adobe_transform == 0
                    || s->component_id[0] == 'R' - 1 && s->component_id[1] == 'G' - 1 && s->component_id[2] == 'B' - 1) {
                    s->avctx->pix_fmt = s->bits <= 8 ? AV_PIX_FMT_GBRP : AV_PIX_FMT_GBRP16;
                } else {
                    if (s->bits <= 8) s->avctx->pix_fmt = s->cs_itu601 ? AV_PIX_FMT_YUV444P : AV_PIX_FMT_YUVJ444P;
                    else              s->avctx->pix_fmt = AV_PIX_FMT_YUV444P16;
                s->avctx->color_range = s->cs_itu601 ? AVCOL_RANGE_MPEG : AVCOL_RANGE_JPEG;
                }
            }
            av_assert0(s->nb_components == 3);
            break;
        case 0x11111111:
            if (s->rgb)
                s->avctx->pix_fmt = s->bits <= 9 ? AV_PIX_FMT_ABGR : AV_PIX_FMT_RGBA64;
            else {
                if (s->adobe_transform == 0 && s->bits <= 8) {
                    s->avctx->pix_fmt = AV_PIX_FMT_GBRAP;
                } else {
                    s->avctx->pix_fmt = s->bits <= 8 ? AV_PIX_FMT_YUVA444P : AV_PIX_FMT_YUVA444P16;
                    s->avctx->color_range = s->cs_itu601 ? AVCOL_RANGE_MPEG : AVCOL_RANGE_JPEG;
                }
            }
            av_assert0(s->nb_components == 4);
            break;
        case 0x22111122:
        case 0x22111111:
            if (s->adobe_transform == 0 && s->bits <= 8) {
                s->avctx->pix_fmt = AV_PIX_FMT_GBRAP;
                s->upscale_v[1] = s->upscale_v[2] = 1;
                s->upscale_h[1] = s->upscale_h[2] = 1;
            } else if (s->adobe_transform == 2 && s->bits <= 8) {
                s->avctx->pix_fmt = AV_PIX_FMT_YUVA444P;
                s->upscale_v[1] = s->upscale_v[2] = 1;
                s->upscale_h[1] = s->upscale_h[2] = 1;
                s->avctx->color_range = s->cs_itu601 ? AVCOL_RANGE_MPEG : AVCOL_RANGE_JPEG;
            } else {
                if (s->bits <= 8) s->avctx->pix_fmt = AV_PIX_FMT_YUVA420P;
                else              s->avctx->pix_fmt = AV_PIX_FMT_YUVA420P16;
                s->avctx->color_range = s->cs_itu601 ? AVCOL_RANGE_MPEG : AVCOL_RANGE_JPEG;
            }
            av_assert0(s->nb_components == 4);
            break;
        case 0x12121100:
        case 0x22122100:
        case 0x21211100:
        case 0x22211200:
        case 0x22221100:
        case 0x22112200:
        case 0x11222200:
            if (s->bits <= 8) s->avctx->pix_fmt = s->cs_itu601 ? AV_PIX_FMT_YUV444P : AV_PIX_FMT_YUVJ444P;
            else
                goto unk_pixfmt;
            s->avctx->color_range = s->cs_itu601 ? AVCOL_RANGE_MPEG : AVCOL_RANGE_JPEG;
            break;
        case 0x11000000:
        case 0x13000000:
        case 0x14000000:
        case 0x31000000:
        case 0x33000000:
        case 0x34000000:
        case 0x41000000:
        case 0x43000000:
        case 0x44000000:
            if(s->bits <= 8)
                s->avctx->pix_fmt = AV_PIX_FMT_GRAY8;
            else
                s->avctx->pix_fmt = AV_PIX_FMT_GRAY16;
            break;
        case 0x12111100:
        case 0x14121200:
        case 0x14111100:
        case 0x22211100:
        case 0x22112100:
            if (s->component_id[0] == 'Q' && s->component_id[1] == 'F' && s->component_id[2] == 'A') {
                if (s->bits <= 8) s->avctx->pix_fmt = AV_PIX_FMT_GBRP;
                else
                    goto unk_pixfmt;
                s->upscale_v[0] = s->upscale_v[1] = 1;
            } else {
                if (pix_fmt_id == 0x14111100)
                    s->upscale_v[1] = s->upscale_v[2] = 1;
                if (s->bits <= 8) s->avctx->pix_fmt = s->cs_itu601 ? AV_PIX_FMT_YUV440P : AV_PIX_FMT_YUVJ440P;
                else
                    goto unk_pixfmt;
                s->avctx->color_range = s->cs_itu601 ? AVCOL_RANGE_MPEG : AVCOL_RANGE_JPEG;
            }
            break;
        case 0x21111100:
            if (s->component_id[0] == 'Q' && s->component_id[1] == 'F' && s->component_id[2] == 'A') {
                if (s->bits <= 8) s->avctx->pix_fmt = AV_PIX_FMT_GBRP;
                else
                    goto unk_pixfmt;
                s->upscale_h[0] = s->upscale_h[1] = 1;
            } else {
                if (s->bits <= 8) s->avctx->pix_fmt = s->cs_itu601 ? AV_PIX_FMT_YUV422P : AV_PIX_FMT_YUVJ422P;
                else              s->avctx->pix_fmt = AV_PIX_FMT_YUV422P16;
                s->avctx->color_range = s->cs_itu601 ? AVCOL_RANGE_MPEG : AVCOL_RANGE_JPEG;
            }
            break;
        case 0x31111100:
            if (s->bits > 8)
                goto unk_pixfmt;
            s->avctx->pix_fmt = s->cs_itu601 ? AV_PIX_FMT_YUV444P : AV_PIX_FMT_YUVJ444P;
            s->avctx->color_range = s->cs_itu601 ? AVCOL_RANGE_MPEG : AVCOL_RANGE_JPEG;
            s->upscale_h[1] = s->upscale_h[2] = 2;
            break;
        case 0x22121100:
        case 0x22111200:
            if (s->bits <= 8) s->avctx->pix_fmt = s->cs_itu601 ? AV_PIX_FMT_YUV422P : AV_PIX_FMT_YUVJ422P;
            else
                goto unk_pixfmt;
            s->avctx->color_range = s->cs_itu601 ? AVCOL_RANGE_MPEG : AVCOL_RANGE_JPEG;
            break;
        case 0x22111100:
        case 0x23111100:
        case 0x42111100:
        case 0x24111100:
            if (s->bits <= 8) s->avctx->pix_fmt = s->cs_itu601 ? AV_PIX_FMT_YUV420P : AV_PIX_FMT_YUVJ420P;
            else              s->avctx->pix_fmt = AV_PIX_FMT_YUV420P16;
            s->avctx->color_range = s->cs_itu601 ? AVCOL_RANGE_MPEG : AVCOL_RANGE_JPEG;
            if (pix_fmt_id == 0x42111100) {
                if (s->bits > 8)
                    goto unk_pixfmt;
                s->upscale_h[1] = s->upscale_h[2] = 1;
            } else if (pix_fmt_id == 0x24111100) {
                if (s->bits > 8)
                    goto unk_pixfmt;
                s->upscale_v[1] = s->upscale_v[2] = 1;
            } else if (pix_fmt_id == 0x23111100) {
                if (s->bits > 8)
                    goto unk_pixfmt;
                s->upscale_v[1] = s->upscale_v[2] = 2;
            }
            break;
        case 0x41111100:
            if (s->bits <= 8) s->avctx->pix_fmt = s->cs_itu601 ? AV_PIX_FMT_YUV411P : AV_PIX_FMT_YUVJ411P;
            else
                goto unk_pixfmt;
            s->avctx->color_range = s->cs_itu601 ? AVCOL_RANGE_MPEG : AVCOL_RANGE_JPEG;
            break;
        default:
    unk_pixfmt:
            avpriv_report_missing_feature(s->avctx, "Pixel format 0x%x bits:%d", pix_fmt_id, s->bits);
            memset(s->upscale_h, 0, sizeof(s->upscale_h));
            memset(s->upscale_v, 0, sizeof(s->upscale_v));
            return AVERROR_PATCHWELCOME;
        }

        if (AV_RB32(s->upscale_h) || AV_RB32(s->upscale_v)) {
            if (s->avctx->lowres > 0) {
                s->avctx->lowres = 0;
                s->avctx->vdec_knobs = 0;
                ff_blockdsp_init(&s->bdsp, s->avctx);
                ff_hpeldsp_init(&s->hdsp, s->avctx->flags);
                init_idct(s->avctx);
                ff_set_dimensions(s->avctx, width, height);
            } else {
                s->avctx->vdec_knobs = 0;
            }
        }

        if ((AV_RB32(s->upscale_h) || AV_RB32(s->upscale_v)) && s->avctx->lowres) {
            avpriv_report_missing_feature(s->avctx, "Lowres for weird subsampling");
            return AVERROR_PATCHWELCOME;
        }
        if ((AV_RB32(s->upscale_h) || AV_RB32(s->upscale_v)) && s->progressive && s->avctx->pix_fmt == AV_PIX_FMT_GBRP) {
            avpriv_report_missing_feature(s->avctx, "progressive for weird subsampling");
            return AVERROR_PATCHWELCOME;
        }
        if (s->ls) {
            memset(s->upscale_h, 0, sizeof(s->upscale_h));
            memset(s->upscale_v, 0, sizeof(s->upscale_v));
            if (s->nb_components == 3) {
                s->avctx->pix_fmt = AV_PIX_FMT_RGB24;
            } else if (s->nb_components != 1) {
                av_log(s->avctx, AV_LOG_ERROR, "Unsupported number of components %d\n", s->nb_components);
                return AVERROR_PATCHWELCOME;
            } else if (s->palette_index && s->bits <= 8)
                s->avctx->pix_fmt = AV_PIX_FMT_PAL8;
            else if (s->bits <= 8)
                s->avctx->pix_fmt = AV_PIX_FMT_GRAY8;
            else
                s->avctx->pix_fmt = AV_PIX_FMT_GRAY16;
        }

        s->pix_desc = av_pix_fmt_desc_get(s->avctx->pix_fmt);
        if (!s->pix_desc) {
            av_log(s->avctx, AV_LOG_ERROR, "Could not get a pixel format descriptor.\n");
            return AVERROR_BUG;
        }
        switch (s->avctx->pix_fmt) {
        case AV_PIX_FMT_ABGR:
        case AV_PIX_FMT_RGBA64:
        case AV_PIX_FMT_GBRAP:
        case AV_PIX_FMT_YUVA444P:
        case AV_PIX_FMT_YUVA444P16:
        case AV_PIX_FMT_YUVA420P:
        case AV_PIX_FMT_YUVA420P16:
            s->avctx->pic_has_alpha = 1;
            break;
        default:
            s->avctx->pic_has_alpha = 0;
            break;
        }

        if (s->avctx->pix_fmt == s->hwaccel_sw_pix_fmt && !size_change) {
            s->avctx->pix_fmt = s->hwaccel_pix_fmt;
        } else {
            enum AVPixelFormat pix_fmts[] = {
#if CONFIG_MJPEG_NVDEC_HWACCEL
                AV_PIX_FMT_CUDA,
#endif
#if CONFIG_MJPEG_VAAPI_HWACCEL
                AV_PIX_FMT_VAAPI,
#endif
                s->avctx->pix_fmt,
                AV_PIX_FMT_NONE,
            };
            s->hwaccel_pix_fmt = ff_get_format(s->avctx, pix_fmts);
            if (s->hwaccel_pix_fmt < 0)
                return AVERROR(EINVAL);

            s->hwaccel_sw_pix_fmt = s->avctx->pix_fmt;
            s->avctx->pix_fmt     = s->hwaccel_pix_fmt;
        }

        if (s->avctx->skip_frame == AVDISCARD_ALL) {
            s->picture_ptr->pict_type = AV_PICTURE_TYPE_I;
            s->picture_ptr->key_frame = 1;
            s->got_picture            = 1;
            return 0;
        }

        av_frame_unref(s->picture_ptr);
#ifdef CONFIG_FFMPEG_LXF
        if ((s->avctx->lxf != NULL && (s->avctx->vdec_knobs & VDEC_KNOB_LXF)) && !s->lossless) {
            if (ff_get_buffer_lxf(s->avctx, s->picture_ptr, AV_GET_BUFFER_FLAG_REF | VDEC_KNOB_LXF) < 0)
                return -1;

            s->picture_ptr->pict_type = AV_PICTURE_TYPE_I;
            s->picture_ptr->key_frame = 1;
            s->got_picture            = 1;

            ret = av_image_fill_linesizes(s->linesize, s->avctx->pix_fmt, s->avctx->width);
            if (ret < 0)
                return AVERROR_PATCHWELCOME;
        } else {
#endif
            if (ff_get_buffer_override_pixfmt(s->avctx, s->picture_ptr, AV_GET_BUFFER_FLAG_REF,
                AV_PIX_FMT_NONE) < 0)
                return -1;
            s->picture_ptr->pict_type = AV_PICTURE_TYPE_I;
            s->picture_ptr->key_frame = 1;
            s->got_picture            = 1;

            for (i = 0; i < 4; i++)
                s->linesize[i] = s->picture_ptr->linesize[i] << s->interlaced;
#ifdef CONFIG_FFMPEG_LXF
        }
#endif

        av_log(s->avctx, AV_LOG_INFO, "%d %d %d %d %d %d %d\n",
                s->width, s->height, s->linesize[0], s->linesize[1], s->linesize[2],
                s->interlaced, s->avctx->height);
    }

    if ((s->rgb && !s->lossless && !s->ls) ||
        (!s->rgb && s->ls && s->nb_components > 1) ||
        (s->avctx->pix_fmt == AV_PIX_FMT_PAL8 && !s->ls)
    ) {
        av_log(s->avctx, AV_LOG_ERROR, "Unsupported coding and pixel format combination\n");
        return AVERROR_PATCHWELCOME;
    }

    if (av_log_get_level() > AV_LOG_WARNING) {
        char buf[64];
        const char *pix_fmt_str = av_get_pix_fmt_string(buf, sizeof(buf), s->avctx->pix_fmt);
        if (pix_fmt_str) {
            printf("Pixel Format: %s\n", pix_fmt_str);
        } else {
            printf("Invalid pixel format\n");
        }
    }

    /* totally blank picture as progressive JPEG will only add details to it */
    if (s->progressive) {
        int blocks_size, ac_bitmap_size = 0, last_nnz_size, block_total_size;
        int bw = (width  + s->h_max * 8 - 1) / (s->h_max * 8);
        int bh = (height + s->v_max * 8 - 1) / (s->v_max * 8);
        int bwxbh = bw * bh;
        int compact = !!(s->avctx->vdec_knobs & VDEC_KNOB_LOWRES_COMPACT);
        s->block_size = compact ? 64 >> (s->avctx->lowres << 1) : 64;
        for (i = 0; i < s->nb_components; i++) {
            int size = bwxbh * s->h_count[i] * s->v_count[i];
            if (s->blocks_hcbuf[i])
                av_mmz_frame_buffer_unref(&s->blocks_hcbuf[i]);
            else if (s->blocks_sysbuf[i])
                av_freep(&s->blocks_sysbuf[i]);

            blocks_size = ROUNDUP(size * sizeof(**s->blocks) * s->block_size, 64);
            if (s->avctx->lowres > 0 && compact) {
                ac_bitmap_size = ROUNDUP(size * sizeof(**s->ac_bitmap), 64);
            }
            last_nnz_size = ROUNDUP(size * sizeof(**s->last_nnz), 64);
            block_total_size = blocks_size + ac_bitmap_size + last_nnz_size;

            s->blocks_hcbuf[i] = av_mmz_frame_buffer_create4(block_total_size);
            if (!s->blocks_hcbuf[i]) {
                s->blocks_sysbuf[i] = av_mallocz(block_total_size);
                if (!s->blocks_sysbuf[i])
                    return AVERROR(ENOMEM);
                {
                    uint8_t *block_base = s->blocks_sysbuf[i];

                    s->blocks[i] = (int16_t *)block_base;
                    if (ac_bitmap_size)
                        s->ac_bitmap[i] = (uint64_t *)(block_base + blocks_size);
                    s->last_nnz[i] = block_base + blocks_size + ac_bitmap_size;
                }
            } else {
                memset(s->blocks_hcbuf[i]->ybuf, 0, block_total_size);
                s->blocks[i] = s->blocks_hcbuf[i]->ybuf;
                if (ac_bitmap_size)
                    s->ac_bitmap[i] = s->blocks_hcbuf[i]->ybuf + blocks_size;
                s->last_nnz[i] = s->blocks_hcbuf[i]->ybuf + blocks_size + ac_bitmap_size;
            }
            s->block_stride[i] = bw * s->h_count[i];
        }
        memset(s->coefs_finished, 0, sizeof(s->coefs_finished));
        set_max_scan_times(s);
    }

    if (s->avctx->hwaccel) {
        s->hwaccel_picture_private =
            av_mallocz(s->avctx->hwaccel->frame_priv_data_size);
        if (!s->hwaccel_picture_private)
            return AVERROR(ENOMEM);

        ret = s->avctx->hwaccel->start_frame(s->avctx, s->raw_image_buffer,
                                             s->raw_image_buffer_size);
        if (ret < 0)
            return ret;
    }

    return 0;
}

static inline int mjpeg_decode_dc(MJpegDecodeContext *s, int dc_index)
{
    int code;
    code = get_vlc2(&s->gb, s->vlcs[0][dc_index].table, 9, 2);
    if (code < 0 || code > 16) {
        av_log(s->avctx, AV_LOG_WARNING,
               "mjpeg_decode_dc: bad vlc: %d:%d (%p)\n",
               0, dc_index, &s->vlcs[0][dc_index]);
        return 0xfffff;
    }

    if (code)
        return get_xbits(&s->gb, code);
    else
        return 0;
}

/* decode block and dequantize */
static int decode_block1(MJpegDecodeContext *s, int16_t *block, int component,
    int dc_index, int ac_index, uint16_t *quant_matrix)
{
    int code, i, j, level, val;

    /* DC coef */
    val = mjpeg_decode_dc(s, dc_index);
    if (val == 0xfffff) {
        av_log(s->avctx, AV_LOG_ERROR, "error dc\n");
        return AVERROR_INVALIDDATA;
    }
    val = val * (unsigned)quant_matrix[0] + s->last_dc[component];
    val = av_clip_int16(val);
    s->last_dc[component] = val;
    block[0] = val;
    /* AC coefs */
    i = 0;
    {OPEN_READER(re, &s->gb);
    do {
        UPDATE_CACHE(re, &s->gb);
        GET_VLC(code, re, &s->gb, s->vlcs[1][ac_index].table, 9, 2);

        i += ((unsigned)code) >> 4;
            code &= 0xf;
        if (code) {
            if (code > MIN_CACHE_BITS - 16) {
                UPDATE_CACHE(re, &s->gb);
            }

            LAST_SKIP_BITS(re, &s->gb, code);

            if (i > 63) {
                av_log(s->avctx, AV_LOG_ERROR, "error count: %d\n", i);
                return AVERROR_INVALIDDATA;
            }
        }
    } while (i < 63);
    CLOSE_READER(re, &s->gb);}

    return 0;
}

/* decode block and dequantize */
static int decode_block2(MJpegDecodeContext *s, int16_t *block, int component,
    int dc_index, int ac_index, uint16_t *quant_matrix)
{
    int code, i, j, level, val;
    int cache, sign;

    /* DC coef */
    val = mjpeg_decode_dc(s, dc_index);
    if (val == 0xfffff) {
        av_log(s->avctx, AV_LOG_ERROR, "error dc\n");
        return AVERROR_INVALIDDATA;
    }
    val = val * (unsigned)quant_matrix[0] + s->last_dc[component];
    val = av_clip_int16(val);
    s->last_dc[component] = val;
    block[0] = val;
    /* AC coefs */
    i = 0;
    {OPEN_READER(re, &s->gb);
    do {
        UPDATE_CACHE(re, &s->gb);
        GET_VLC(code, re, &s->gb, s->vlcs[1][ac_index].table, 9, 2);

        i += ((unsigned)code) >> 4;
            code &= 0xf;
        if (code) {
            if (code > MIN_CACHE_BITS - 16) {
                UPDATE_CACHE(re, &s->gb);
            }

            if (i > 63) {
                av_log(s->avctx, AV_LOG_ERROR, "error count: %d\n", i);
                return AVERROR_INVALIDDATA;
            }

            j = s->scantable.permutated[i];
            if (j > 9) {
                //do no need calc ac value;
                LAST_SKIP_BITS(re, &s->gb, code);
                continue;
            } else if (j > 7) {
                j -= 6;
            } else if (j > 1) {
                //do no need calc ac value;
                LAST_SKIP_BITS(re, &s->gb, code);
                continue;
            }

            cache = GET_CACHE(re, &s->gb);
            sign  = (~cache) >> 31;
            level      = (NEG_USR32(sign ^ cache,code) ^ sign) - sign;
            block[j] = level * quant_matrix[i];

            LAST_SKIP_BITS(re, &s->gb, code);
        }
    } while (i < 63);
    CLOSE_READER(re, &s->gb);}

    return 0;
}

/* decode block and dequantize */
static int decode_block4(MJpegDecodeContext *s, int16_t *block, int component,
    int dc_index, int ac_index, uint16_t *quant_matrix)
{
    int code, i, j, level, val;
    int cache, sign;

    /* DC coef */
    val = mjpeg_decode_dc(s, dc_index);
    if (val == 0xfffff) {
        av_log(s->avctx, AV_LOG_ERROR, "error dc\n");
        return AVERROR_INVALIDDATA;
    }
    val = val * (unsigned)quant_matrix[0] + s->last_dc[component];
    val = av_clip_int16(val);
    s->last_dc[component] = val;
    block[0] = val;
    /* AC coefs */
    i = 0;
    {OPEN_READER(re, &s->gb);
    do {
        UPDATE_CACHE(re, &s->gb);
        GET_VLC(code, re, &s->gb, s->vlcs[1][ac_index].table, 9, 2);

        i += ((unsigned)code) >> 4;
            code &= 0xf;
        if (code) {
            if (code > MIN_CACHE_BITS - 16) {
                UPDATE_CACHE(re, &s->gb);
            }

            if (i > 63) {
                av_log(s->avctx, AV_LOG_ERROR, "error count: %d\n", i);
                return AVERROR_INVALIDDATA;
            }

            j = s->scantable.permutated[i];
            if (j > 27) {
                //do no need calc ac value;
                LAST_SKIP_BITS(re, &s->gb, code);
                continue;
            } else if (j > 23) {
                j -= 12;
            } else if (j > 19) {
                //do no need calc ac value;
                LAST_SKIP_BITS(re, &s->gb, code);
                continue;
            } else if (j > 15) {
                j -= 8;
            } else if (j > 11) {
                //do no need calc ac value;
                LAST_SKIP_BITS(re, &s->gb, code);
                continue;
            } else if (j > 7) {
                j -= 4;
            } else if (j > 3) {
                //do no need calc ac value;
                LAST_SKIP_BITS(re, &s->gb, code);
                continue;
            }

            cache = GET_CACHE(re, &s->gb);
            sign  = (~cache) >> 31;
            level      = (NEG_USR32(sign ^ cache,code) ^ sign) - sign;
            block[j] = level * quant_matrix[i];

            LAST_SKIP_BITS(re, &s->gb, code);
        }
    } while (i < 63);
    CLOSE_READER(re, &s->gb);}

    return 0;
}

/* decode block and dequantize */
static int decode_block8(MJpegDecodeContext *s, int16_t *block, int component,
                        int dc_index, int ac_index, uint16_t *quant_matrix)
{
    int code, i, j, level, val;

    /* DC coef */
    val = mjpeg_decode_dc(s, dc_index);
    if (val == 0xfffff) {
        av_log(s->avctx, AV_LOG_ERROR, "error dc\n");
        return AVERROR_INVALIDDATA;
    }
    val = val * (unsigned)quant_matrix[0] + s->last_dc[component];
    val = av_clip_int16(val);
    s->last_dc[component] = val;
    block[0] = val;
    /* AC coefs */
    i = 0;
    {OPEN_READER(re, &s->gb);
    do {
        UPDATE_CACHE(re, &s->gb);
        GET_VLC(code, re, &s->gb, s->vlcs[1][ac_index].table, 9, 2);

        i += ((unsigned)code) >> 4;
            code &= 0xf;
        if (code) {
            if (code > MIN_CACHE_BITS - 16)
                UPDATE_CACHE(re, &s->gb);

            {
                int cache = GET_CACHE(re, &s->gb);
                int sign  = (~cache) >> 31;
                level     = (NEG_USR32(sign ^ cache,code) ^ sign) - sign;
            }

            LAST_SKIP_BITS(re, &s->gb, code);

            if (i > 63) {
                av_log(s->avctx, AV_LOG_ERROR, "error count: %d\n", i);
                return AVERROR_INVALIDDATA;
            }
            j        = s->scantable.permutated[i];
            block[j] = level * quant_matrix[i];
        }
    } while (i < 63);
    CLOSE_READER(re, &s->gb);}

    return 0;
}

static int decode_dc_progressive(MJpegDecodeContext *s, int16_t *block,
                                 int component, int dc_index,
                                 uint16_t *quant_matrix, int Al)
{
    unsigned val;
    s->bdsp.clear_block(block);
    val = mjpeg_decode_dc(s, dc_index);
    if (val == 0xfffff) {
        av_log(s->avctx, AV_LOG_ERROR, "error dc\n");
        return AVERROR_INVALIDDATA;
    }
    val = (val * (quant_matrix[0] << Al)) + s->last_dc[component];
    s->last_dc[component] = val;
    block[0] = val;
    return 0;
}

static av_always_inline
int translate_permute(MJpegDecodeContext *s, int idx) {
    const int lowres = s->avctx->lowres;
    if (lowres == 0) {
        /* 8 x 8 */
        return idx;
    } else {
        const int dx = idx & 0x7;
        const int dy = idx >> 3;
        const int max = 8 >> lowres;
        if (dx < max && dy < max) {
            if (s->avctx->vdec_knobs & VDEC_KNOB_LOWRES_COMPACT) {
                return (dy << (3 - lowres)) | dx;
            } else {
                return idx;
            }
        } else {
            return -1;
        }
    }
}

static av_always_inline
void set_bit(uint64_t *ac_bitmap, int bit) {
    *ac_bitmap |= (uint64_t)1u << bit;
}

static av_always_inline
int test_bit(const uint64_t *ac_bitmap, int bit) {
    return (*ac_bitmap & ((uint64_t)1u << bit)) != 0;
}

static av_always_inline
int16_t *get_block(MJpegDecodeContext *s, int c, int block_idx) {
    return s->blocks[c] + s->block_size * block_idx;
}

#if 0
static /* TODO remove */ void log_coef(int lowres, int c, const int16_t *block, uint64_t ac_bitmap) {
    const uint16_t *p = block;
    int row = 0;
    // return; // FIXME
    av_log(NULL, AV_LOG_INFO, "-- component %d %08x_%08x --\n", c, (uint32_t)(ac_bitmap >> 32), (uint32_t)ac_bitmap);
    for (; row < (8 >> lowres); ++row) {
        switch (lowres) {
            case 0:
                printf(" %04x %04x %04x %04x %04x %04x %04x %04x\n",
                    p[0], p[1], p[2], p[3], p[4], p[5], p[6], p[7]);
                break;
            case 1:
                printf(" %04x %04x %04x %04x \033[33m%04x %04x %04x %04x\033[0m\n",
                    p[0], p[1], p[2], p[3], p[4], p[5], p[6], p[7]);
                break;
            case 2:
                printf(" %04x %04x \033[33m%04x %04x %04x %04x %04x %04x\033[0m\n",
                    p[0], p[1], p[2], p[3], p[4], p[5], p[6], p[7]);
                break;
            case 3:
                printf(" %04x \033[33m%04x %04x %04x %04x %04x %04x %04x\033[0m\n",
                    p[0], p[1], p[2], p[3], p[4], p[5], p[6], p[7]);
                break;
        }
        p += 8;
    }
    for (; row < 8; ++row) {
        printf(" \033[33m%04x %04x %04x %04x %04x %04x %04x %04x\033[0m\n",
            p[0], p[1], p[2], p[3], p[4], p[5], p[6], p[7]);
        p += 8;
    }
    fflush(stdout);
}
#endif

/* decode block and dequantize - progressive JPEG version */
static int decode_block_progressive(MJpegDecodeContext *s, int16_t *block,
                                    uint64_t *ac_bitmap,
                                    uint8_t *last_nnz, int ac_index,
                                    uint16_t *quant_matrix,
                                    int ss, int se, int Al, int *EOBRUN)
{
    int code, i, j, jp, val, run;
    unsigned level;

    if (*EOBRUN) {
        (*EOBRUN)--;
        return 0;
    }

    {
        OPEN_READER(re, &s->gb);
        for (i = ss; ; i++) {
            UPDATE_CACHE(re, &s->gb);
            GET_VLC(code, re, &s->gb, s->vlcs[2][ac_index].table, 9, 2);

            run = ((unsigned) code) >> 4;
            code &= 0xF;
            if (code) {
                i += run;
                if (code > MIN_CACHE_BITS - 16)
                    UPDATE_CACHE(re, &s->gb);

                {
                    int cache = GET_CACHE(re, &s->gb);
                    int sign  = (~cache) >> 31;
                    level     = (NEG_USR32(sign ^ cache,code) ^ sign) - sign;
                }

                LAST_SKIP_BITS(re, &s->gb, code);

                if (i >= se) {
                    if (i == se) {
                        j = s->scantable.permutated[se];
                        if ((jp = translate_permute(s, j)) >= 0)
                            block[jp] = level * (quant_matrix[se] << Al);
                        if (ac_bitmap)
                            set_bit(ac_bitmap, j);
                        break;
                    }
                    av_log(s->avctx, AV_LOG_ERROR, "error count: %d\n", i);
                    return AVERROR_INVALIDDATA;
                }
                j = s->scantable.permutated[i];
                if ((jp = translate_permute(s, j)) >= 0)
                    block[jp] = level * (quant_matrix[i] << Al);
                if (ac_bitmap)
                    set_bit(ac_bitmap, j);
            } else {
                if (run == 0xF) {// ZRL - skip 15 coefficients
                    i += 15;
                    if (i >= se) {
                        av_log(s->avctx, AV_LOG_ERROR, "ZRL overflow: %d\n", i);
                        return AVERROR_INVALIDDATA;
                    }
                } else {
                    val = (1 << run);
                    if (run) {
                        UPDATE_CACHE(re, &s->gb);
                        val += NEG_USR32(GET_CACHE(re, &s->gb), run);
                        LAST_SKIP_BITS(re, &s->gb, run);
                    }
                    *EOBRUN = val - 1;
                    break;
                }
            }
        }
        CLOSE_READER(re, &s->gb);
    }

    if (i > *last_nnz)
        *last_nnz = i;

    return 0;
}

#define REFINE_BIT(j) {                                             \
    int bits, jp;                                                   \
    UPDATE_CACHE(re, &s->gb);                                       \
    bits = SHOW_UBITS(re, &s->gb, 1);                               \
    if ((jp = translate_permute(s, j)) >= 0) {                      \
        sign = block[jp] >> 15;                                     \
        block[jp] += bits *                                         \
                    ((quant_matrix[i] ^ sign) - sign) << Al;        \
    }                                                               \
    LAST_SKIP_BITS(re, &s->gb, 1);                                  \
}

#define ZERO_RUN                                                    \
for (; ; i++) {                                                     \
    if (i > last) {                                                 \
        i += run;                                                   \
        if (i > se) {                                               \
            av_log(s->avctx, AV_LOG_ERROR, "error count: %d\n", i); \
            return -1;                                              \
        }                                                           \
        break;                                                      \
    }                                                               \
    j = s->scantable.permutated[i];                                 \
    if (ac_bitmap ? test_bit(ac_bitmap, j) : block[j])              \
        REFINE_BIT(j)                                               \
    else if (run-- == 0)                                            \
        break;                                                      \
}

/* decode block and dequantize - progressive JPEG refinement pass */
static int decode_block_refinement(MJpegDecodeContext *s, int16_t *block,
                                   uint64_t *ac_bitmap,
                                   uint8_t *last_nnz,
                                   int ac_index, uint16_t *quant_matrix,
                                   int ss, int se, int Al, int *EOBRUN)
{
    int code, i = ss, j, jp, sign, val, run;
    int last    = FFMIN(se, *last_nnz);

    OPEN_READER(re, &s->gb);
    if (*EOBRUN) {
        (*EOBRUN)--;
    } else {
        for (; ; i++) {
            UPDATE_CACHE(re, &s->gb);
            GET_VLC(code, re, &s->gb, s->vlcs[2][ac_index].table, 9, 2);

            if (code & 0xF) {
                run = ((unsigned) code) >> 4;
                UPDATE_CACHE(re, &s->gb);
                val = SHOW_UBITS(re, &s->gb, 1);
                LAST_SKIP_BITS(re, &s->gb, 1);
                ZERO_RUN;
                j = s->scantable.permutated[i];
                val--;
                if ((jp = translate_permute(s, j)) >= 0)
                    block[jp] = ((quant_matrix[i] << Al) ^ val) - val;
                if (ac_bitmap)
                    set_bit(ac_bitmap, j);
                if (i == se) {
                    if (i > *last_nnz)
                        *last_nnz = i;
                    CLOSE_READER(re, &s->gb);
                    return 0;
                }
            } else {
                run = ((unsigned) code) >> 4;
                if (run == 0xF) {
                    ZERO_RUN;
                } else {
                    val = run;
                    run = (1 << run);
                    if (val) {
                        UPDATE_CACHE(re, &s->gb);
                        run += SHOW_UBITS(re, &s->gb, val);
                        LAST_SKIP_BITS(re, &s->gb, val);
                    }
                    *EOBRUN = run - 1;
                    break;
                }
            }
        }

        if (i > *last_nnz)
            *last_nnz = i;
    }

    for (; i <= last; i++) {
        j = s->scantable.permutated[i];
        if (ac_bitmap ? test_bit(ac_bitmap, j) : block[j])
            REFINE_BIT(j)
    }
    CLOSE_READER(re, &s->gb);

    return 0;
}
#undef REFINE_BIT
#undef ZERO_RUN

static int mjpeg_unescape_scan_segment(MJpegDecodeContext *s,
                                       const uint8_t *src, const uint8_t *buf_end,
                                       int skip_leading_rst,
                                       const uint8_t **unescaped_buf_ptr,
                                       int *unescaped_buf_size)
{
    const uint8_t *ptr;
    uint8_t *dst;

    if (s->padding_backup_addr) {
        memcpy(s->padding_backup_addr, s->padding_backup, AV_INPUT_BUFFER_PADDING_SIZE);
        s->padding_backup_addr = NULL;
    }

    if (skip_leading_rst) {
        const uint8_t *p = src;

        if (p >= buf_end || *p++ != 0xFF)
            return AVERROR_INVALIDDATA;
        while (p < buf_end && *p == 0xFF)
            p++;
        if (p >= buf_end || *p < RST0 || *p > RST7)
            return AVERROR_INVALIDDATA;
        src = p + 1;
    }

    ptr = src;
    dst = s->pkt->data;

    if (s->avctx->codec_id == AV_CODEC_ID_THP) {
        ptrdiff_t length = buf_end - src;

        if (length > 0) {
            memmove(dst, src, length);
            dst += length;
        }
        s->raw_scan_buffer      = buf_end;
        s->raw_scan_buffer_size = 0;
        goto done;
    }

    while (ptr < buf_end) {
        uint8_t x = *ptr++;

        if (x == 0xFF) {
            const uint8_t *marker = ptr - 1;
            ptrdiff_t length;

            while (ptr < buf_end && *ptr == 0xFF)
                ptr++;
            if (ptr >= buf_end)
                break;

            x = *ptr++;
            length = marker - src;
            if (length > 0) {
                memmove(dst, src, length);
                dst += length;
            }

            if (x == 0) {
                *dst++ = 0xFF;
                src = ptr;
            } else {
                s->raw_scan_buffer      = marker;
                s->raw_scan_buffer_size = buf_end - marker;
                goto done;
            }
        }
    }

    if (src < ptr) {
        ptrdiff_t length = ptr - src;
        memmove(dst, src, length);
        dst += length;
    }
    s->raw_scan_buffer      = buf_end;
    s->raw_scan_buffer_size = 0;

done:
    *unescaped_buf_ptr  = s->pkt->data;
    *unescaped_buf_size = dst - s->pkt->data;
    s->padding_backup_addr = s->pkt->data + *unescaped_buf_size;
    memcpy(s->padding_backup, s->padding_backup_addr, AV_INPUT_BUFFER_PADDING_SIZE);
    memset(s->padding_backup_addr, 0, AV_INPUT_BUFFER_PADDING_SIZE);

    return 0;
}

static int handle_rstn(MJpegDecodeContext *s, int nb_components)
{
    int i;
    int reset = 0;

    if (s->restart_interval) {
        s->restart_count--;
        if(s->restart_count == 0 && s->avctx->codec_id == AV_CODEC_ID_THP){
            align_get_bits(&s->gb);
            for (i = 0; i < nb_components; i++) /* reset dc */
                s->last_dc[i] = (4 << s->bits);
        }

        /* skip RSTn */
        if (s->restart_count == 0) {
            int pos = get_bits_count(&s->gb);
            align_get_bits(&s->gb);
            while (get_bits_left(&s->gb) >= 8 && show_bits(&s->gb, 8) == 0xFF)
                skip_bits(&s->gb, 8);
            if (get_bits_left(&s->gb) >= 8 && (get_bits(&s->gb, 8) & 0xF8) == 0xD0) {
                for (i = 0; i < nb_components; i++) /* reset dc */
                    s->last_dc[i] = (4 << s->bits);
                reset = 1;
            } else {
                skip_bits_long(&s->gb, pos - get_bits_count(&s->gb));
            }
        }
    }
    return reset;
}

/* Handles 1 to 4 components */
static int ljpeg_decode_rgb_scan(MJpegDecodeContext *s, int nb_components, int predictor, int point_transform)
{
    int i, mb_x, mb_y;
    unsigned width;
    uint16_t (*buffer)[4];
    int left[4], top[4], topleft[4];
    const int linesize = s->linesize[0];
    const int mask     = ((1 << s->bits) - 1) << point_transform;
    int resync_mb_y = 0;
    int resync_mb_x = 0;
    int vpred[6];
#ifndef __linux__
    int prev_tick = xTaskGetTickCount();
#endif

    if (!s->bayer && s->nb_components < 3)
        return AVERROR_INVALIDDATA;
    if (s->bayer && s->nb_components > 2)
        return AVERROR_INVALIDDATA;
    if (s->nb_components <= 0 || s->nb_components > 4)
        return AVERROR_INVALIDDATA;
    if (s->v_max != 1 || s->h_max != 1 || !s->lossless)
        return AVERROR_INVALIDDATA;


    s->restart_count = s->restart_interval;

    if (s->restart_interval == 0)
        s->restart_interval = INT_MAX;

    if (s->bayer)
        width = s->mb_width / nb_components; /* Interleaved, width stored is the total so need to divide */
    else
        width = s->mb_width;

    av_fast_malloc(&s->ljpeg_buffer, &s->ljpeg_buffer_size, width * 4 * sizeof(s->ljpeg_buffer[0][0]));
    if (!s->ljpeg_buffer)
        return AVERROR(ENOMEM);

    buffer = s->ljpeg_buffer;

    for (i = 0; i < 4; i++)
        buffer[0][i] = 1 << (s->bits - 1);

    for (mb_y = 0; mb_y < s->mb_height; mb_y++) {
        uint8_t *ptr = s->picture_ptr->data[0] + (linesize * mb_y);
#ifndef __linux__
        thread_yield(&prev_tick, mb_y);
#endif
        if (s->avctx->skip_frame == AVDISCARD_ALL) {
            return AVERROR_INVALIDDATA;
        }

        if (s->interlaced && s->bottom_field)
            ptr += linesize >> 1;

        for (i = 0; i < 4; i++)
            top[i] = left[i] = topleft[i] = buffer[0][i];

        if ((mb_y * s->width) % s->restart_interval == 0) {
            for (i = 0; i < 6; i++)
                vpred[i] = 1 << (s->bits-1);
        }

        for (mb_x = 0; mb_x < width; mb_x++) {
            int modified_predictor = predictor;

            if (get_bits_left(&s->gb) < 1) {
                av_log(s->avctx, AV_LOG_ERROR, "bitstream end in rgb_scan\n");
                return AVERROR_INVALIDDATA;
            }

            if (s->restart_interval && !s->restart_count){
                s->restart_count = s->restart_interval;
                resync_mb_x = mb_x;
                resync_mb_y = mb_y;
                for(i=0; i<4; i++)
                    top[i] = left[i]= topleft[i]= 1 << (s->bits - 1);
            }
            if (mb_y == resync_mb_y || mb_y == resync_mb_y+1 && mb_x < resync_mb_x || !mb_x)
                modified_predictor = 1;

            for (i=0;i<nb_components;i++) {
                int pred, dc;

                topleft[i] = top[i];
                top[i]     = buffer[mb_x][i];

                dc = mjpeg_decode_dc(s, s->dc_index[i]);
                if(dc == 0xFFFFF)
                    return -1;

                if (!s->bayer || mb_x) {
                    pred = left[i];
                } else { /* This path runs only for the first line in bayer images */
                    vpred[i] += dc;
                    pred = vpred[i] - dc;
                }

                PREDICT(pred, topleft[i], top[i], pred, modified_predictor);

                left[i] = buffer[mb_x][i] =
                    mask & (pred + (unsigned)(dc * (1 << point_transform)));
            }

            if (s->restart_interval && !--s->restart_count) {
                align_get_bits(&s->gb);
                skip_bits(&s->gb, 16); /* skip RSTn */
            }
        }
        if (s->rct && s->nb_components == 4) {
            for (mb_x = 0; mb_x < s->mb_width; mb_x++) {
                ptr[4*mb_x + 2] = buffer[mb_x][0] - ((buffer[mb_x][1] + buffer[mb_x][2] - 0x200) >> 2);
                ptr[4*mb_x + 1] = buffer[mb_x][1] + ptr[4*mb_x + 2];
                ptr[4*mb_x + 3] = buffer[mb_x][2] + ptr[4*mb_x + 2];
                ptr[4*mb_x + 0] = buffer[mb_x][3];
            }
        } else if (s->nb_components == 4) {
            for(i=0; i<nb_components; i++) {
                int c= s->comp_index[i];
                if (s->bits <= 8) {
                    for(mb_x = 0; mb_x < s->mb_width; mb_x++) {
                        ptr[4*mb_x+3-c] = buffer[mb_x][i];
                    }
                } else if(s->bits == 9) {
                    return AVERROR_PATCHWELCOME;
                } else {
                    for(mb_x = 0; mb_x < s->mb_width; mb_x++) {
                        ((uint16_t*)ptr)[4*mb_x+c] = buffer[mb_x][i];
                    }
                }
            }
        } else if (s->rct) {
            for (mb_x = 0; mb_x < s->mb_width; mb_x++) {
                ptr[3*mb_x + 1] = buffer[mb_x][0] - ((buffer[mb_x][1] + buffer[mb_x][2] - 0x200) >> 2);
                ptr[3*mb_x + 0] = buffer[mb_x][1] + ptr[3*mb_x + 1];
                ptr[3*mb_x + 2] = buffer[mb_x][2] + ptr[3*mb_x + 1];
            }
        } else if (s->pegasus_rct) {
            for (mb_x = 0; mb_x < s->mb_width; mb_x++) {
                ptr[3*mb_x + 1] = buffer[mb_x][0] - ((buffer[mb_x][1] + buffer[mb_x][2]) >> 2);
                ptr[3*mb_x + 0] = buffer[mb_x][1] + ptr[3*mb_x + 1];
                ptr[3*mb_x + 2] = buffer[mb_x][2] + ptr[3*mb_x + 1];
            }
        } else if (s->bayer) {
            if (s->bits <= 8)
                return AVERROR_PATCHWELCOME;
            if (nb_components == 1) {
                /* Leave decoding to the TIFF/DNG decoder (see comment in ff_mjpeg_decode_sof) */
                for (mb_x = 0; mb_x < width; mb_x++)
                    ((uint16_t*)ptr)[mb_x] = buffer[mb_x][0];
            } else if (nb_components == 2) {
                for (mb_x = 0; mb_x < width; mb_x++) {
                    ((uint16_t*)ptr)[2*mb_x + 0] = buffer[mb_x][0];
                    ((uint16_t*)ptr)[2*mb_x + 1] = buffer[mb_x][1];
                }
            }
        } else {
            for(i=0; i<nb_components; i++) {
                int c= s->comp_index[i];
                if (s->bits <= 8) {
                    for(mb_x = 0; mb_x < s->mb_width; mb_x++) {
                        ptr[3*mb_x+2-c] = buffer[mb_x][i];
                    }
                } else if(s->bits == 9) {
                    return AVERROR_PATCHWELCOME;
                } else {
                    for(mb_x = 0; mb_x < s->mb_width; mb_x++) {
                        ((uint16_t*)ptr)[3*mb_x+2-c] = buffer[mb_x][i];
                    }
                }
            }
        }
    }
    return 0;
}

static int ljpeg_decode_yuv_scan(MJpegDecodeContext *s, int predictor,
                                 int point_transform, int nb_components)
{
    int i, mb_x, mb_y, mask;
    int bits= (s->bits+7)&~7;
    int resync_mb_y = 0;
    int resync_mb_x = 0;
#ifndef __linux__
    int prev_tick = xTaskGetTickCount();
#endif
#ifdef CONFIG_FFMPEG_LXF
    Lxf *lxf = NULL;
    VFrameParam vfp;
#endif

    point_transform += bits - s->bits;
    mask = ((1 << s->bits) - 1) << point_transform;

    av_assert0(nb_components>=1 && nb_components<=4);

#ifdef CONFIG_FFMPEG_LXF
    if ((s->avctx->lxf != NULL && (s->avctx->vdec_knobs & VDEC_KNOB_LXF)) && !s->progressive) {
        avcodec_lxf_push_frame_param(s->avctx->lxf, s->avctx, &vfp);
        avcodec_lxf_pop_frame_param(&vfp, s->avctx);
        lxf = create_lxf_block_ctx(s, &vfp.cropping, &vfp.viewport);
        if (!lxf) {
            av_log(s->avctx, AV_LOG_ERROR, "failed to create lxf context\n");
            return AVERROR(ENOMEM);
        }
        lxf_start_frame(lxf, s->picture->width, s->picture->height, s->picture->data, s->picture->linesize);
    }
#endif

    for (mb_y = 0; mb_y < s->mb_height; mb_y++) {
#ifndef __linux__
        thread_yield(&prev_tick, mb_y);
#endif
        if (s->avctx->skip_frame == AVDISCARD_ALL) {
            return AVERROR_INVALIDDATA;
        }

        for (mb_x = 0; mb_x < s->mb_width; mb_x++) {
            if (get_bits_left(&s->gb) < 1) {
                av_log(s->avctx, AV_LOG_ERROR, "bitstream end in yuv_scan\n");
                return AVERROR_INVALIDDATA;
            }
            if (s->restart_interval && !s->restart_count){
                s->restart_count = s->restart_interval;
                resync_mb_x = mb_x;
                resync_mb_y = mb_y;
            }

            if(!mb_x || mb_y == resync_mb_y || mb_y == resync_mb_y+1 && mb_x < resync_mb_x || s->interlaced){
                int toprow  = mb_y == resync_mb_y || mb_y == resync_mb_y+1 && mb_x < resync_mb_x;
                int leftcol = !mb_x || mb_y == resync_mb_y && mb_x == resync_mb_x;
                for (i = 0; i < nb_components; i++) {
                    uint8_t *ptr;
                    uint16_t *ptr16;
                    int n, h, v, x, y, c, j, linesize;
                    n = s->nb_blocks[i];
                    c = s->comp_index[i];
                    h = s->h_scount[i];
                    v = s->v_scount[i];
                    x = 0;
                    y = 0;
                    linesize= s->linesize[c];

                    if(bits>8) linesize /= 2;

                    for(j=0; j<n; j++) {
                        int pred, dc;

                        dc = mjpeg_decode_dc(s, s->dc_index[i]);
                        if(dc == 0xFFFFF)
                            return -1;
                        if (   h * mb_x + x >= s->width
                            || v * mb_y + y >= s->height) {
                            // Nothing to do
                        } else if (bits<=8) {
                            ptr = s->picture_ptr->data[c] + (linesize * (v * mb_y + y)) + (h * mb_x + x); //FIXME optimize this crap
                            if(y==0 && toprow){
                                if(x==0 && leftcol){
                                    pred= 1 << (bits - 1);
                                }else{
                                    pred= ptr[-1];
                                }
                            }else{
                                if(x==0 && leftcol){
                                    pred= ptr[-linesize];
                                }else{
                                    PREDICT(pred, ptr[-linesize-1], ptr[-linesize], ptr[-1], predictor);
                                }
                            }

                            if (s->interlaced && s->bottom_field)
                                ptr += linesize >> 1;
                            pred &= mask;
                            *ptr= pred + ((unsigned)dc << point_transform);
                        }else{
                            ptr16 = (uint16_t*)(s->picture_ptr->data[c] + 2*(linesize * (v * mb_y + y)) + 2*(h * mb_x + x)); //FIXME optimize this crap
                            if(y==0 && toprow){
                                if(x==0 && leftcol){
                                    pred= 1 << (bits - 1);
                                }else{
                                    pred= ptr16[-1];
                                }
                            }else{
                                if(x==0 && leftcol){
                                    pred= ptr16[-linesize];
                                }else{
                                    PREDICT(pred, ptr16[-linesize-1], ptr16[-linesize], ptr16[-1], predictor);
                                }
                            }

                            if (s->interlaced && s->bottom_field)
                                ptr16 += linesize >> 1;
                            pred &= mask;
                            *ptr16= pred + ((unsigned)dc << point_transform);
                        }
                        if (++x == h) {
                            x = 0;
                            y++;
                        }
                    }
                }
            } else {
                for (i = 0; i < nb_components; i++) {
                    uint8_t *ptr;
                    uint16_t *ptr16;
                    int n, h, v, x, y, c, j, linesize, dc;
                    n        = s->nb_blocks[i];
                    c        = s->comp_index[i];
                    h        = s->h_scount[i];
                    v        = s->v_scount[i];
                    x        = 0;
                    y        = 0;
                    linesize = s->linesize[c];

                    if(bits>8) linesize /= 2;

                    for (j = 0; j < n; j++) {
                        int pred;

                        dc = mjpeg_decode_dc(s, s->dc_index[i]);
                        if(dc == 0xFFFFF)
                            return -1;
                        if (   h * mb_x + x >= s->width
                            || v * mb_y + y >= s->height) {
                            // Nothing to do
                        } else if (bits<=8) {
                            ptr = s->picture_ptr->data[c] +
                              (linesize * (v * mb_y + y)) +
                              (h * mb_x + x); //FIXME optimize this crap
                            PREDICT(pred, ptr[-linesize-1], ptr[-linesize], ptr[-1], predictor);

                            pred &= mask;
                            *ptr = pred + ((unsigned)dc << point_transform);
                        }else{
                            ptr16 = (uint16_t*)(s->picture_ptr->data[c] + 2*(linesize * (v * mb_y + y)) + 2*(h * mb_x + x)); //FIXME optimize this crap
                            PREDICT(pred, ptr16[-linesize-1], ptr16[-linesize], ptr16[-1], predictor);

                            pred &= mask;
                            *ptr16= pred + ((unsigned)dc << point_transform);
                        }

                        if (++x == h) {
                            x = 0;
                            y++;
                        }
                    }
                }
            }
            if (s->restart_interval && !--s->restart_count) {
                align_get_bits(&s->gb);
                skip_bits(&s->gb, 16); /* skip RSTn */
            }
        }
    }
    return 0;
}

static av_always_inline void mjpeg_copy_block(MJpegDecodeContext *s,
                                              uint8_t *dst, const uint8_t *src,
                                              int linesize, int lowres)
{
    switch (lowres) {
    case 0: s->hdsp.put_pixels_tab[1][0](dst, src, linesize, 8);
        break;
    case 1: copy_block4(dst, src, linesize, linesize, 4);
        break;
    case 2: copy_block2(dst, src, linesize, linesize, 2);
        break;
    case 3: *dst = *src;
        break;
    }
}

#ifdef CONFIG_FFMPEG_LXF
static av_always_inline void mjpeg_copy_block_2ls(uint8_t *dst, int dst_linesize,
        const uint8_t *src, int src_linesize, int lowres)
{
    int block_y;
    switch (lowres) {
    case 0:
        for (block_y = 0; block_y < 8; block_y++)
            memcpy(dst + block_y * dst_linesize, src + block_y * src_linesize, 8);
        break;
    case 1:
        for (block_y = 0; block_y < 4; block_y++)
            memcpy(dst + block_y * dst_linesize, src + block_y * src_linesize, 4);
        break;
    case 2:
        for (block_y = 0; block_y < 2; block_y++)
            memcpy(dst + block_y * dst_linesize, src + block_y * src_linesize, 2);
        break;
    case 3:
        *dst = *src;
        break;
    }
}
#endif

static void shift_output(MJpegDecodeContext *s, uint8_t *ptr, int linesize)
{
    int block_x, block_y;
    int size = 8 >> s->avctx->lowres;
    if (s->bits > 8) {
        for (block_y=0; block_y<size; block_y++)
            for (block_x=0; block_x<size; block_x++)
                *(uint16_t*)(ptr + 2*block_x + block_y*linesize) <<= 16 - s->bits;
    } else {
        for (block_y=0; block_y<size; block_y++)
            for (block_x=0; block_x<size; block_x++)
                *(ptr + block_x + block_y*linesize) <<= 8 - s->bits;
    }
}

typedef int (*mjpeg_decode_block)(MJpegDecodeContext *s, int16_t *block, int component,
                        int dc_index, int ac_index, uint16_t *quant_matrix);

static int mjpeg_decode_scan(MJpegDecodeContext *s, int nb_components, int Ah,
                             int Al, const uint8_t *mb_bitmask,
                             int mb_bitmask_size,
                             const AVFrame *reference)
{
    int i, mb_x, mb_y, chroma_h_shift, chroma_v_shift, chroma_width, chroma_height;
    uint8_t *data[MAX_COMPONENTS];
    const uint8_t *reference_data[MAX_COMPONENTS];
    int linesize[MAX_COMPONENTS];
    GetBitContext mb_bitmask_gb = {0}; // initialize to silence gcc warning
    int bytes_per_pixel = 1 + (s->bits > 8);
#ifndef __linux__
    int prev_tick = xTaskGetTickCount();
#endif
    VFrameParam vfp;
    Lxf *lxf = NULL;
    int ret = 0;
    mjpeg_decode_block decode_block;
    int shift = 0;
    int need_bitwise = 0;
    bool rgb = 0;
    bool alpha = 0;
    uint8_t *r, *g, *b, *a;
    int lxf_output_mcu_rows = 0;

    if (s->bits > 8) {
        shift = 8;
    }

    if (s->adobe_transform == 2) {
        if (s->avctx->pix_fmt == AV_PIX_FMT_YUVA444P || s->avctx->pix_fmt == AV_PIX_FMT_YUVA444P16LE) {
            need_bitwise = 1;
        }
    }

    if (s->avctx->pix_fmt == AV_PIX_FMT_GBRP || s->avctx->pix_fmt == AV_PIX_FMT_GBRP16 ||
        s->avctx->pix_fmt == AV_PIX_FMT_GBRAP || s->avctx->pix_fmt == AV_PIX_FMT_GBRAP16) {
        rgb = 1;
    }

    if (s->avctx->lowres == 3) {
        decode_block = decode_block1;
    } else if (s->avctx->lowres == 2) {
        decode_block = decode_block2;
    } else if (s->avctx->lowres == 1) {
        decode_block = decode_block4;
    } else {
        decode_block = decode_block8;
    }

#ifdef CONFIG_FFMPEG_LXF
    if ((s->avctx->lxf != NULL && (s->avctx->vdec_knobs & VDEC_KNOB_LXF)) && !s->progressive) {
        avcodec_lxf_push_frame_param(s->avctx->lxf, s->avctx, &vfp);
        avcodec_lxf_pop_frame_param(&vfp, s->avctx);
        lxf = create_lxf_block_ctx(s, &vfp.cropping, &vfp.viewport);
        if (!lxf) {
            av_log(s->avctx, AV_LOG_ERROR, "failed to create lxf context\n");
            return AVERROR(ENOMEM);
        }
        lxf_start_frame(lxf, s->picture->width, s->picture->height, s->picture->data, s->picture->linesize);
    }
#endif

    if (mb_bitmask) {
        if (mb_bitmask_size != (s->mb_width * s->mb_height + 7)>>3) {
            av_log(s->avctx, AV_LOG_ERROR, "mb_bitmask_size mismatches\n");
            ret = AVERROR_INVALIDDATA;
            goto end;
        }
        init_get_bits(&mb_bitmask_gb, mb_bitmask, s->mb_width * s->mb_height);
    }

    s->restart_count = s->pb ? 0 : -1;

    av_pix_fmt_get_chroma_sub_sample(s->avctx->pix_fmt, &chroma_h_shift,
                                     &chroma_v_shift);
    chroma_width  = AV_CEIL_RSHIFT(s->width,  chroma_h_shift);
    chroma_height = AV_CEIL_RSHIFT(s->height, chroma_v_shift);

    for (i = 0; i < nb_components; i++) {
        int c   = s->comp_index[i];
        av_log(s->avctx, AV_LOG_VERBOSE, "c %d, i %d\n", c, i);
        if (lxf)
            data[c] = s->tmp_blocks[c];
        else
            data[c] = s->picture_ptr->data[c];
        reference_data[c] = reference ? reference->data[c] : NULL;
        linesize[c] = lxf ? s->tmp_linesize[c] : s->linesize[c];
        s->coefs_finished[c] |= 1;
    }

    if (s->avctx->pix_fmt == AV_PIX_FMT_GBRP ||
        s->avctx->pix_fmt == AV_PIX_FMT_GBRP16 ||
        s->avctx->pix_fmt == AV_PIX_FMT_GBRAP ||
        s->avctx->pix_fmt == AV_PIX_FMT_GBRAP16) {
        if ((s->adobe_transform == 0 && s->avctx->pix_fmt == AV_PIX_FMT_GBRAP) ||
            s->avctx->pix_fmt == AV_PIX_FMT_GBRP16LE ||
            !rgb) {
            r = s->tmp_blocks[0];
            g = s->tmp_blocks[1];
            b = s->tmp_blocks[2];
            a = s->tmp_blocks[3];
        } else {
            g = s->tmp_blocks[0];
            b = s->tmp_blocks[1];
            r = s->tmp_blocks[2];
            a = s->tmp_blocks[3];
        }
        rgb = 1;
        if (s->avctx->pix_fmt == AV_PIX_FMT_GBRAP ||
            s->avctx->pix_fmt == AV_PIX_FMT_GBRAP16) {
            alpha = 1;
        }
    }


    for (mb_y = 0; mb_y < s->mb_height; mb_y++) {
#ifndef __linux__
        thread_yield(&prev_tick, mb_y);
#endif
        if (s->avctx->skip_frame == AVDISCARD_ALL) {
            ret = AVERROR_INVALIDDATA;
            goto end;
        }

        for (mb_x = 0; mb_x < s->mb_width; mb_x++) {
            const int copy_mb = mb_bitmask && !get_bits1(&mb_bitmask_gb);

            if (s->pb) {
                if (s->restart_interval && !s->restart_count)
                    s->restart_count = s->restart_interval;
            } else if (s->restart_interval) {
                if (s->restart_count <= 0) {
                    if (s->restart_count == 0 && s->avctx->codec_id != AV_CODEC_ID_THP) {
                        const uint8_t *segment;
                        int segment_size;

                        ret = mjpeg_unescape_scan_segment(s, s->raw_scan_buffer,
                                                          s->pkt->data + s->pkt->size,
                                                          1, &segment, &segment_size);
                        if (ret < 0)
                            goto end;
                        ret = init_get_bits8(&s->gb, segment, segment_size);
                        if (ret < 0)
                            goto end;
                    } else {
                        align_get_bits(&s->gb);
                    }
                    for (i = 0; i < nb_components; i++)
                        s->last_dc[i] = (4 << s->bits);
                    s->restart_count = s->restart_interval;
                }
                s->restart_count--;
            }

            if (get_bits_left(&s->gb) < 0) {
                av_log(s->avctx, AV_LOG_ERROR, "overread %d\n",
                       -get_bits_left(&s->gb));
                ret = AVERROR_INVALIDDATA;
                goto end;
            }
            for (i = 0; i < nb_components; i++) {
                uint8_t *ptr;
                int n, h, v, x, y, c, j;
                int block_offset, block_offset_ref;
                n = s->nb_blocks[i];
                c = s->comp_index[i];
                h = s->h_scount[i];
                v = s->v_scount[i];
                x = 0;
                y = 0;

                for (j = 0; j < n; j++) {
                    block_offset_ref =
                        (((s->linesize[c] * (v * mb_y + y) * 8) +
                          (h * mb_x + x) * 8 * bytes_per_pixel) >> s->avctx->lowres);
                    if (s->interlaced && s->bottom_field)
                        block_offset_ref += s->linesize[c] >> 1;

                    if (lxf) {
                        block_offset = (((linesize[c] * y * 8) +
                                     (h * mb_x + x) * 8 * bytes_per_pixel) >> s->avctx->lowres);
                    } else {
                        block_offset = block_offset_ref;
                    }
                    if (s->interlaced && s->bottom_field)
                        block_offset += (linesize[c] >> s->avctx->lowres) >> 1;
                    if (   8*(h * mb_x + x) < ((c == 1) || (c == 2) ? chroma_width  : s->width)
                        && 8*(v * mb_y + y) < ((c == 1) || (c == 2) ? chroma_height : s->height)) {
                        ptr = data[c] + block_offset;
                    } else
                        ptr = NULL;
                    if (!s->progressive) {
                        if (copy_mb) {
                            if (ptr && reference_data[c]) {
#ifdef CONFIG_FFMPEG_LXF
                                if (lxf) {
                                    mjpeg_copy_block_2ls(ptr, linesize[c],
                                        reference_data[c] + block_offset_ref,
                                        reference->linesize[c], s->avctx->lowres);
                                } else
#endif
                                {
                                    mjpeg_copy_block(s, ptr,
                                        reference_data[c] + block_offset_ref,
                                        linesize[c], s->avctx->lowres);
                                }
                            }

                        } else {
                            s->bdsp.clear_block(s->block);
                            if (decode_block(s, s->block, i,
                                             s->dc_index[i], s->ac_index[i],
                                             s->quant_matrixes[s->quant_sindex[i]]) < 0) {
                                av_log(s->avctx, AV_LOG_ERROR,
                                       "error y=%d x=%d\n", mb_y, mb_x);
                                ret = AVERROR_INVALIDDATA;
                                goto end;
                            }
                            if (ptr && linesize[c]) {
                                s->idsp.idct_put(ptr, linesize[c], s->block);
                                if (s->bits & 7)
                                    shift_output(s, ptr, linesize[c]);
                            }
                        }
                    } else {
                        int block_idx  = s->block_stride[c] * (v * mb_y + y) +
                                         (h * mb_x + x);
                        int16_t *block = get_block(s, c, block_idx);
                        if (Ah)
                            block[0] += get_bits1(&s->gb) *
                                        s->quant_matrixes[s->quant_sindex[i]][0] << Al;
                        else if (decode_dc_progressive(s, block, i, s->dc_index[i],
                                                       s->quant_matrixes[s->quant_sindex[i]],
                                                       Al) < 0) {
                            av_log(s->avctx, AV_LOG_ERROR,
                                   "error y=%d x=%d\n", mb_y, mb_x);
                            ret = AVERROR_INVALIDDATA;
                            goto end;
                        }
                    }
                    ff_dlog(s->avctx, "mb: %d %d processed\n", mb_y, mb_x);
                    ff_dlog(s->avctx, "%d %d %d %d %d %d %d %d \n",
                            mb_x, mb_y, x, y, c, s->bottom_field,
                            (v * mb_y + y) * 8, (h * mb_x + x) * 8);
                    if (++x == h) {
                        x = 0;
                        y++;
                    }
                }
            }

            if (s->pb)
                handle_rstn(s, nb_components);
        }

        if (lxf) {
            uint8_t *ptr, *ptr1, *ptr2;
            uint8_t *block;//, *block_tmp;
            int n_c, n_h;
            int h_off;
            int ls;
            int lines;
            const int block_size = 8 >> s->avctx->lowres;
            int nb_c = nb_components > 3 ? 3 : nb_components;
            int block_linesize;

            if (!rgb) {
               for (n_c = 0; n_c < nb_c; n_c++) {
                   int src_linesize = s->tmp_linesize[n_c];
                   int pad = n_c == 0 ? 0 : 128;
                   h_off = s->v_count[n_c] * mb_y;
                   block = s->tmp_blocks[n_c];
                   for (n_h = 0; n_h < s->v_count[n_c]; n_h++) {
                       int line;
                       int copy_bytes;
                       lxf_start_block_row(lxf, n_c, h_off + n_h, &ptr, &ls);
                       copy_bytes = FFMIN(src_linesize, ls);
                       if (shift > 0) {
                           int copy_samples = FFMIN(src_linesize / 2, ls);
                           if (need_bitwise) {
                               for (line = 0; line < block_size; line++) {
                                   uint16_t *src = (uint16_t *)(block + line * src_linesize);
                                   uint8_t *dst = ptr + line * ls;
                                   for (int i = 0; i < copy_samples; i++)
                                       dst[i] = 255 - (src[i] >> shift);
                                   if (ls > copy_samples)
                                       memset(dst + copy_samples, pad, ls - copy_samples);
                               }
                           } else {
                               for (line = 0; line < block_size; line++) {
                                   uint16_t *src = (uint16_t *)(block + line * src_linesize);
                                   uint8_t *dst = ptr + line * ls;
                                   for (int i = 0; i < copy_samples; i++)
                                       dst[i] = src[i] >> shift;
                                   if (ls > copy_samples)
                                       memset(dst + copy_samples, pad, ls - copy_samples);
                               }
                           }
                       } else {
                           if (need_bitwise) {
                               for (line = 0; line < block_size; line++) {
                                   uint8_t *src = block + line * src_linesize;
                                   uint8_t *dst = ptr + line * ls;
                                   for (int i = 0; i < copy_bytes; i++)
                                       dst[i] = 255 - src[i];
                                   if (ls > copy_bytes)
                                       memset(dst + copy_bytes, pad, ls - copy_bytes);
                               }
                           } else {
                               for (line = 0; line < block_size; line++) {
                                   uint8_t *src = block + line * src_linesize;
                                   uint8_t *dst = ptr + line * ls;
                                   memcpy(dst, src, copy_bytes);
                                   if (ls > copy_bytes)
                                       memset(dst + copy_bytes, pad, ls - copy_bytes);
                               }
                           }
                       }
                       lxf_end_block_row(lxf, n_c, h_off + n_h);
                       block += block_size * src_linesize;
                   }
               }
               lxf_output_mcu_rows = mb_y + 1;
            } else {
                //int y, u, v;
                lxf_start_block_row(lxf, 0, mb_y, &ptr, &ls);
                lxf_start_block_row(lxf, 1, mb_y, &ptr1, &ls);
                lxf_start_block_row(lxf, 2, mb_y, &ptr2, &ls);
                block_linesize = block_size * ls;
                rgba_scan(shift, alpha, block_linesize, r, g, b, a, ptr, ptr1, ptr2);
                #if 0
                if (shift > 0) {
                    uint16_t *r16 = (uint16_t *)r;
                    uint16_t *g16 = (uint16_t *)g;
                    uint16_t *b16 = (uint16_t *)b;
                    uint16_t *a16 = (uint16_t *)a;
                    if (alpha) {
                        for(int i = 0; i < block_linesize; i++) {
                            rgba2yuv(r16[i] >> shift, g16[i] >> shift, b16[i] >> shift, a16[i] >> shift, &y, &u, &v);
                            ptr[i] = y;
                            ptr1[i] = u;
                            ptr2[i] = v;
                        }
                    } else {
                        for(int i = 0; i < block_linesize; i++) {
                            rgb2yuv(r16[i] >> shift, g16[i] >> shift, b16[i] >> shift, &y, &u, &v);
                            ptr[i] = y;
                            ptr1[i] = u;
                            ptr2[i] = v;
                        }
                    }
                } else {
                    if (alpha) {
                        for(int i = 0; i < block_linesize; i++) {
                            rgba2yuv(r[i], g[i], b[i], a[i], &y, &u, &v);
                            ptr[i] = y;
                            ptr1[i] = u;
                            ptr2[i] = v;
                        }
                    } else {
                        for(int i = 0; i < block_linesize; i++) {
                            rgb2yuv(r[i], g[i], b[i], &y, &u, &v);
                            ptr[i] = y;
                            ptr1[i] = u;
                            ptr2[i] = v;
                        }
                    }
                }
                #endif
                lxf_end_block_row(lxf, 0, mb_y);
                lxf_end_block_row(lxf, 1, mb_y);
                lxf_end_block_row(lxf, 2, mb_y);
                lxf_output_mcu_rows = mb_y + 1;
            }
        }

    }

end:
    if (lxf) {
        if (ret < 0 && lxf_output_mcu_rows > 0) {
            const int block_size = 8 >> s->avctx->lowres;
            int fill_y;

            for (fill_y = lxf_output_mcu_rows; fill_y < s->mb_height; fill_y++) {
                int n_c;
                int nb_c = nb_components > 3 ? 3 : nb_components;

                for (n_c = 0; n_c < nb_c; n_c++) {
                    int n_h;
                    int h_off = s->v_count[n_c] * fill_y;

                    for (n_h = 0; n_h < s->v_count[n_c]; n_h++) {
                        uint8_t *ptr;
                        int ls;

                        lxf_start_block_row(lxf, n_c, h_off + n_h, &ptr, &ls);
                        memset(ptr, n_c == 0 ? 0 : 128, block_size * ls);
                        lxf_end_block_row(lxf, n_c, h_off + n_h);
                    }
                }
            }
        }
        if (ret >= 0 || lxf_output_mcu_rows > 0)
            lxf_end_frame(lxf);
        lxf_free(&lxf);
    }
    return ret;
}

static int mjpeg_decode_scan_progressive_ac(MJpegDecodeContext *s, int ss,
                                            int se, int Ah, int Al)
{
    int mb_x, mb_y;
    int EOBRUN = 0;
    int c = s->comp_index[0];
    uint16_t *quant_matrix = s->quant_matrixes[s->quant_sindex[0]];
#ifndef __linux__
    int prev_tick = xTaskGetTickCount();
#endif

    av_assert0(ss>=0 && Ah>=0 && Al>=0);
    if (se < ss || se > 63) {
        av_log(s->avctx, AV_LOG_ERROR, "SS/SE %d/%d is invalid\n", ss, se);
        return AVERROR_INVALIDDATA;
    }

    // s->coefs_finished is a bitmask for coefficients coded
    // ss and se are parameters telling start and end coefficients
    s->coefs_finished[c] |= (2ULL << se) - (1ULL << ss);

    s->restart_count = 0;

    {
        int bitstream_exhausted = 0;
        int block_idx;
        int16_t *block;
        uint64_t *ac_bitmap;
        uint8_t *last_nnz;
        int ret;

        for (mb_y = 0; mb_y < s->mb_height; mb_y++) {
#ifndef __linux__
        thread_yield(&prev_tick, mb_y);
#endif
        if (s->avctx->skip_frame == AVDISCARD_ALL) {
            return AVERROR_INVALIDDATA;
        }

        block_idx    = mb_y * s->block_stride[c];
        block = get_block(s, c, block_idx);
        ac_bitmap = s->ac_bitmap[c] ? &s->ac_bitmap[c][block_idx] : NULL;
        last_nnz    = &s->last_nnz[c][block_idx];

        if (get_bits_left(&s->gb) <= 0) {
            av_log(s->avctx, AV_LOG_WARNING,
                   "bitstream truncated in mjpeg_decode_scan_progressive_ac: scan %d, mb_y=%d/%d\n",
                   s->cur_scan, mb_y, s->mb_height);
            /* Fill remaining blocks with zeros (they are already zero-initialized) */
            for (; mb_y < s->mb_height; mb_y++) {
                /* Blocks are already zero-initialized, no need to clear them */
            }
            /* Return success to allow decoding to continue with reduced quality */
            return 0;
        }
        for (mb_x = 0; mb_x < s->mb_width; mb_x++, block+=s->block_size, last_nnz++, ac_bitmap+=!!ac_bitmap) {
                if (s->restart_interval && !s->restart_count)
                    s->restart_count = s->restart_interval;

                if (Ah)
                    ret = decode_block_refinement(s, block, ac_bitmap, last_nnz, s->ac_index[0],
                                                  quant_matrix, ss, se, Al, &EOBRUN);
                else
                    ret = decode_block_progressive(s, block, ac_bitmap, last_nnz, s->ac_index[0],
                                                   quant_matrix, ss, se, Al, &EOBRUN);

                if (ret >= 0 && get_bits_left(&s->gb) < 0) {
                    /* Bitstream exhausted during block decode */
                    bitstream_exhausted = 1;
                    break;
                }
                if (ret < 0) {
                    /* Block decode error - cannot continue; Huffman stream is now out of sync */
                    return ret;
                }

            if (handle_rstn(s, 0))
                EOBRUN = 0;
        }

        if (bitstream_exhausted)
            break;
    }

    }

    return 0;
}

static void mjpeg_idct_scan_progressive_ac(MJpegDecodeContext *s)
{
    int mb_x, mb_y;
    int c;
    const int bytes_per_pixel = 1 + (s->bits > 8);
    const int block_size = s->lossless ? 1 : 8;

    for (c = 0; c < s->nb_components; c++) {
        uint8_t *data = s->picture_ptr->data[c];
        int linesize  = s->linesize[c];
        int h = s->h_max / s->h_count[c];
        int v = s->v_max / s->v_count[c];
        int mb_width     = (s->width  + h * block_size - 1) / (h * block_size);
        int mb_height    = (s->height + v * block_size - 1) / (v * block_size);

        if (~s->coefs_finished[c])
            av_log(s->avctx, AV_LOG_WARNING, "component %d is incomplete\n", c);

        if (s->interlaced && s->bottom_field)
            data += linesize >> 1;

        for (mb_y = 0; mb_y < mb_height; mb_y++) {
            uint8_t *ptr     = data + (mb_y * linesize * 8 >> s->avctx->lowres);
            int block_idx    = mb_y * s->block_stride[c];
            int16_t *block = get_block(s, c, block_idx);
            for (mb_x = 0; mb_x < mb_width; mb_x++, block+=s->block_size) {
//                if (mb_x == 0 && mb_y == 0)
//                    log_coef(s->avctx->lowres, c, block, s->ac_bitmap[c] ? s->ac_bitmap[c][0] : 0);
                s->idsp.idct_put(ptr, linesize, block);
                if (s->bits & 7)
                    shift_output(s, ptr, linesize);
                ptr += bytes_per_pixel*8 >> s->avctx->lowres;
            }
        }
    }
}

static av_always_inline
void blit(int idct_sz, const uint8_t *block, int linesize, uint8_t *out) {
    for (int row = 0; row < idct_sz; ++row) {
        memcpy(out, block, idct_sz);
        block += idct_sz;
        out += linesize;
    }
}

static av_always_inline
void blit_uv(const int idct_sz, const uint8_t *block_u, const uint8_t *block_v, int linesize, uint8_t *out) {
    for (int row = 0; row < idct_sz; ++row) {
        const uint8_t *u = block_u;
        const uint8_t *v = block_v;
        uint8_t *t = out;
        for (int col = 0; col < idct_sz; ++col) {
            *t++ = *u++;
            *t++ = *v++;
        }
        block_u += idct_sz;
        block_v += idct_sz;
        out += linesize;
    }
}

static av_always_inline
void blit_uv_422to420(const int idct_sz, const uint8_t *block_u, const uint8_t *block_v, int linesize, uint8_t *out) {
    for (int row = 0; row < (idct_sz >> 1); ++row) {
        const uint8_t *row_ly_u = block_u;
        const uint8_t *row_uy_u = block_u + idct_sz;
        const uint8_t *row_ly_v = block_v;
        const uint8_t *row_uy_v = block_v + idct_sz;
        uint8_t *t = out;
        for (int col = 0; col < idct_sz; ++col) {
            *t++ = (*row_ly_u++ + *row_uy_u++) >> 1;
            *t++ = (*row_ly_v++ + *row_uy_v++) >> 1;
        }
        block_u += (idct_sz << 1);
        block_v += (idct_sz << 1);
        out += linesize;
    }
}


static av_always_inline
void blit_uv_422vto420(const int idct_sz, const uint8_t *block_u, const uint8_t *block_v, int linesize, uint8_t *out) {
    for (int row = 0; row < idct_sz; ++row) {
        const uint8_t *row_u = block_u;
        const uint8_t *row_v = block_v;
        uint8_t *t = out;
        for (int col = 0; col < (idct_sz >> 1); ++col) {
            *t++ = (row_u[0] + row_u[1]) >> 1;
            *t++ = (row_v[0] + row_v[1]) >> 1;
            row_u += 2;
            row_v += 2;
        }
        block_u += idct_sz;
        block_v += idct_sz;
        out += linesize;
    }
}

static av_always_inline
void blit_uv_444to420(const int idct_sz, const uint8_t *block_u, const uint8_t *block_v, int linesize, uint8_t *out) {
    for (int row = 0; row < (idct_sz >> 1); ++row) {
        const uint8_t *row_ly_u = block_u;
        const uint8_t *row_uy_u = block_u + idct_sz;
        const uint8_t *row_ly_v = block_v;
        const uint8_t *row_uy_v = block_v + idct_sz;
        uint8_t *t = out;
        for (int col = 0; col < (idct_sz >> 1); ++col) {
            *t++ = (row_ly_u[0] + row_ly_u[1] + row_uy_u[0] + row_uy_u[1]) >> 2;
            *t++ = (row_ly_v[0] + row_ly_v[1] + row_uy_v[0] + row_uy_v[1]) >> 2;
            row_ly_u += 2;
            row_uy_u += 2;
            row_ly_v += 2;
            row_uy_v += 2;
        }
        block_u += (idct_sz << 1);
        block_v += (idct_sz << 1);
        out += linesize;
    }
}

static
void idct_prog_ac(MJpegDecodeContext *s, int mb_width, int mb_height,
                  int linesize, uint8_t *data) {
    int mb_x, mb_y;
    const int bytes_per_pixel = 1 + (s->bits > 8);
    const int idct_sz = 8 >> s->avctx->lowres;
    for (mb_y = 0; mb_y < mb_height; mb_y++) {
        uint8_t *ptr     = data + (mb_y * linesize * 8 >> s->avctx->lowres);
        int block_idx    = mb_y * s->block_stride[0];
        int16_t *block = get_block(s, 0, block_idx);
        for (mb_x = 0; mb_x < mb_width; mb_x++, block+=s->block_size) {
            // s->idsp.idct_put(ptr, linesize, *block);
            s->idsp.idct_put(s->idct_block, idct_sz, block);
            if (s->bits & 7)
                shift_output(s, ptr, linesize);
            blit(idct_sz, s->idct_block, linesize, ptr);
            ptr += bytes_per_pixel*8 >> s->avctx->lowres;
        }
    }
}

static
void idct_prog_ac_uv(MJpegDecodeContext *s, int mb_width, int mb_height,
                     int linesize, uint8_t *data) {
    int mb_x, mb_y;
    const int bytes_per_pixel = 1 + (s->bits > 8);
    const int idct_sz = 8 >> s->avctx->lowres;
    const int h_deci = s->h_max / s->h_count[1];
    const int v_deci = s->v_max / s->v_count[1];
    const int out_uv_count = (h_deci == 1 ? (idct_sz >> 1) : idct_sz) << 1;
    void (*blit_func)(const int, const uint8_t*, const uint8_t*, int, uint8_t*);
    if (h_deci == 2 && v_deci == 2) {
        blit_func = blit_uv;
    } else if (h_deci == 2 && v_deci == 1) {
        av_assert0(s->avctx->lowres < 3); // FIXME
        blit_func = blit_uv_422to420;
    } else if (h_deci == 1 && v_deci == 2) {
        av_assert0(s->avctx->lowres < 3); // FIXME
        blit_func = blit_uv_422vto420;
    } else {
        av_assert0(s->avctx->lowres < 3); // FIXME
        blit_func = blit_uv_444to420;
    }
    for (mb_y = 0; mb_y < mb_height; mb_y++) {
        uint8_t *ptr     = data + mb_y * linesize * (v_deci == 1 ? (idct_sz >> 1) : idct_sz);
        int block_idx_u  = mb_y * s->block_stride[1];
        int block_idx_v  = mb_y * s->block_stride[2];
        int16_t *block_u = get_block(s, 1, block_idx_u);
        int16_t *block_v = get_block(s, 2, block_idx_v);
        for (mb_x = 0; mb_x < mb_width; mb_x++, block_u+=s->block_size, block_v+=s->block_size) {
            s->idsp.idct_put(s->idct_block, idct_sz, block_u);
            s->idsp.idct_put(s->idct_block_v, idct_sz, block_v);
            if (s->bits & 7)
                shift_output(s, ptr, linesize);
            blit_func(idct_sz, s->idct_block, s->idct_block_v, linesize, ptr);
            ptr += bytes_per_pixel * out_uv_count;
        }
    }
}

static void mjpeg_idct_scan_progressive_ac_nv12(MJpegDecodeContext *s)
{
    int c;
    const int block_size = s->lossless ? 1 : 8;
    const int n_c = s->nb_components == 1 ? 1 : 2;
    for (c = 0; c < n_c; c++) {
        uint8_t *data = s->picture_ptr->data[c];
        int linesize  = s->linesize[c];
        int h = s->h_max / s->h_count[c];
        int v = s->v_max / s->v_count[c];
        int mb_width     = (s->width  + h * block_size - 1) / (h * block_size);
        int mb_height    = (s->height + v * block_size - 1) / (v * block_size);
        av_assert0(s->linesize[c] == s->picture_ptr->linesize[c]);

        if (~s->coefs_finished[c])
            av_log(s->avctx, AV_LOG_WARNING, "component %d is incomplete\n", c);

        if (s->interlaced && s->bottom_field)
            data += linesize >> 1;

        if (c == 0) {
            idct_prog_ac(s, mb_width, mb_height, linesize, data);
        } else {
            idct_prog_ac_uv(s, mb_width, mb_height, linesize, data);
        }
    }
}

#if 0
static inline void bitwise_not(uint8_t *data, int size)
{
    for (int i = 0; i < size; i++) {
        data[i] = 255 - data[i];
    }
}
#endif

#ifdef CONFIG_FFMPEG_LXF
static void idct_prog_ac_lxf(MJpegDecodeContext *s, Lxf *lxf,
                      int mb_width, int mb_height) {
    const int bytes_per_pixel = 1 + (s->bits > 8);
    const int idct_sz = 8 >> s->avctx->lowres;
    int mb_x, mb_y;
    uint16_t *tmp_buf = NULL;

    if (s->bits > 8) {
        tmp_buf = av_mallocz(bytes_per_pixel * idct_sz * idct_sz * mb_width);
    }

    //printf("mb_width %d, mb_height %d\n", mb_width, mb_height);
    for (mb_y = 0; mb_y < mb_height; mb_y++) {
        int block_idx    = mb_y * s->block_stride[0];
        int16_t *block = get_block(s, 0, block_idx);
        int linesize;
        uint8_t *ptr;

        if (tmp_buf) {
            uint16_t *ptr2;
            int shift = s->bits - 8;
            lxf_start_block_row(lxf, 0, mb_y, &ptr, &linesize);
            ptr2 = tmp_buf;
            for (mb_x = 0; mb_x < mb_width; mb_x++, block+=s->block_size) {
                s->idsp.idct_put((uint8_t *)ptr2, linesize * 2, block);
                ptr2 += idct_sz;
            }
            ptr2 = tmp_buf;
            for (int i = 0; i < idct_sz * idct_sz * mb_width; i++) {
                *ptr = (uint8_t)((*ptr2) >> shift);
                ptr++;
                ptr2++;
            }
            lxf_end_block_row(lxf, 0, mb_y);
        } else {
            lxf_start_block_row(lxf, 0, mb_y, &ptr, &linesize);
            //printf("block %p, ptr %p, linesize %d, block_size %d\n", block, ptr, linesize, s->block_size);
            for (mb_x = 0; mb_x < mb_width; mb_x++, block+=s->block_size) {
                //printf("block %p, ptr %p\n", block, ptr);
                s->idsp.idct_put(ptr, linesize, block);
                //if (s->bits & 7)
                //    shift_output(s, ptr, linesize);
                ptr += idct_sz;
            }
            //if (s->adobe_transform == 2 && s->avctx->pix_fmt == AV_PIX_FMT_YUVA444P)
            //    bitwise_not(data, idct_sz * idct_sz * mb_width);
            lxf_end_block_row(lxf, 0, mb_y);
        }
    }

    if (tmp_buf) {
        av_free(tmp_buf);
    }
}

static void idct_prog_ac_uv_lxf(MJpegDecodeContext *s, Lxf *lxf,
                         int mb_width, int mb_height) {
    const int bytes_per_pixel = 1 + (s->bits > 8);
    const int idct_sz = 8 >> s->avctx->lowres;
    int mb_x, mb_y, c;
    int shift = s->bits - 8;

    uint16_t *tmp_buf = NULL;
    if (s->bits > 8) {
        tmp_buf = av_mallocz(bytes_per_pixel * idct_sz * idct_sz * mb_width);
    }

    for (mb_y = 0; mb_y < mb_height; mb_y++) {
        for (c = 1; c < 3; c++) {
            int linesize;
            uint8_t *ptr;
            int block_idx = mb_y * s->block_stride[c];
            int16_t *block = get_block(s, c, block_idx);

            if (tmp_buf) {
                uint16_t *ptr2;
                lxf_start_block_row(lxf, 0, mb_y, &ptr, &linesize);
                ptr2 = tmp_buf;
                for (mb_x = 0; mb_x < mb_width; ++mb_x, block+=s->block_size) {
                    s->idsp.idct_put(ptr2, linesize, block);
                    ptr2 += idct_sz;
                }
                ptr2 = tmp_buf;
                for (int i = 0; i < idct_sz * idct_sz * mb_width; i++) {
                    *ptr = (uint8_t)((*ptr2) >> shift);
                    ptr++;
                    ptr2++;
                }
                lxf_end_block_row(lxf, 0, mb_y);
            } else {
                lxf_start_block_row(lxf, c, mb_y, &ptr, &linesize);
                for (mb_x = 0; mb_x < mb_width; ++mb_x, block+=s->block_size) {
                    s->idsp.idct_put(ptr, linesize, block);
                    //if (s->bits & 7) {
                    //    shift_output(s, ptr, linesize);
                    //}
                    ptr += idct_sz;
                }
                //if (s->adobe_transform == 2 && s->avctx->pix_fmt == AV_PIX_FMT_YUVA444P)
                //    bitwise_not(data, idct_sz * idct_sz * mb_width);
                lxf_end_block_row(lxf, c, mb_y);
            }
        }
    }

    if (tmp_buf) {
        av_free(tmp_buf);
    }
}

static int mjpegdec_lxf_yuv_blk_pixfmt_ok(enum AVPixelFormat pix)
{
    static const enum AVPixelFormat supported_fmts[] = {
        AV_PIX_FMT_YUV420P,
        AV_PIX_FMT_YUV422P,
        AV_PIX_FMT_YUV444P,
        AV_PIX_FMT_YUV440P,
        AV_PIX_FMT_YUV411P,
        AV_PIX_FMT_YUVJ420P,
        AV_PIX_FMT_YUVJ422P,
        AV_PIX_FMT_YUVJ444P,
        AV_PIX_FMT_YUVJ440P,
        AV_PIX_FMT_YUVJ411P,
        AV_PIX_FMT_GRAY8,
        AV_PIX_FMT_NONE,
    };
    enum AVPixelFormat src_pixfmt = pix;
    const enum AVPixelFormat *p_fmt = supported_fmts;

    if (src_pixfmt == AV_PIX_FMT_GRAY16) {
        src_pixfmt = AV_PIX_FMT_GRAY8;
    } else if (src_pixfmt == AV_PIX_FMT_GBRP || src_pixfmt == AV_PIX_FMT_GBRAP ||
        src_pixfmt == AV_PIX_FMT_YUVA444P || src_pixfmt == AV_PIX_FMT_GBRP16LE ||
        src_pixfmt == AV_PIX_FMT_YUV444P16LE || src_pixfmt == AV_PIX_FMT_YUVA444P16LE) {
        src_pixfmt = AV_PIX_FMT_YUV444P;
    }
    while (*p_fmt != AV_PIX_FMT_NONE && *p_fmt != src_pixfmt)
        ++p_fmt;
    return *p_fmt != AV_PIX_FMT_NONE;
}

static Lxf *create_lxf_block_ctx(MJpegDecodeContext *s, const LxfRect *cropping,
                                 const LxfRect *viewport)
{
    enum AVPixelFormat src_pixfmt = s->avctx->pix_fmt;
    if (src_pixfmt == AV_PIX_FMT_GRAY16) {
        src_pixfmt = AV_PIX_FMT_GRAY8;
    } else if (src_pixfmt == AV_PIX_FMT_GBRP || src_pixfmt == AV_PIX_FMT_GBRAP ||
        src_pixfmt == AV_PIX_FMT_YUVA444P || src_pixfmt == AV_PIX_FMT_GBRP16LE ||
        src_pixfmt == AV_PIX_FMT_YUV444P16LE || src_pixfmt == AV_PIX_FMT_YUVA444P16LE) {
        src_pixfmt = AV_PIX_FMT_YUV444P;
    }
    if (!mjpegdec_lxf_yuv_blk_pixfmt_ok(s->avctx->pix_fmt)) {
        const AVPixFmtDescriptor *desc = av_pix_fmt_desc_get(src_pixfmt);
        av_log(s->avctx, AV_LOG_ERROR, "LXF block mode do not support %s\n",
               desc ? desc->name : "unknown");
        return NULL;
    }
    {
        const int lowres = s->avctx->lowres;
        const int src_width = s->width >> lowres;
        const int src_height = s->height >> lowres;
        const int block_size_log2 = 3 - s->avctx->lowres;
        const AVPixFmtDescriptor *desc = av_pix_fmt_desc_get(src_pixfmt);
        const uint32_t knobs = s->avctx->lxf_knobs;
        return lxf_ctx_create_yuv_blk_lxf(s->avctx->lxf,
                    src_width, src_height, desc->log2_chroma_w, desc->log2_chroma_h,
                    desc->nb_components, block_size_log2,
                    cropping, viewport, knobs);
    }
}

static int idct_prog_special_lxf(MJpegDecodeContext *s, Lxf *lxf, int block_size, bool alpha, bool rgb)
{
    int c, ret = 0;
    uint8_t *buf[4] = {0};
    uint8_t *r, *g, *b, *a;
    //int y, u, v;
    int mb_y, mb_x;
    int nb_c = 3;
    bool need_bitwise = 0;
    int bytes_per_pixel = 1 + (s->bits > 8);
    int shift = s->bits - 8;
    int mb_width = (s->width + block_size - 1) / (block_size);
    int mb_height = (s->height + block_size - 1) / (block_size);
    int linesize  = s->linesize[0];//for gbr, all linesize is the same.
    int block_linesize;
    int lxf_linesize;
    uint8_t *ptr, *ptr1, *ptr2;
    int offset = bytes_per_pixel * block_size;

    av_log(s->avctx, AV_LOG_VERBOSE, "s->avctx->lowres %d\n", s->avctx->lowres);
    block_size = block_size >> s->avctx->lowres;
    block_linesize = linesize * block_size;

    buf[0] = av_malloc(block_linesize + AV_INPUT_BUFFER_PADDING_SIZE);
    buf[1] = av_malloc(block_linesize + AV_INPUT_BUFFER_PADDING_SIZE);
    buf[2] = av_malloc(block_linesize + AV_INPUT_BUFFER_PADDING_SIZE);
    if (!buf[0] || !buf[1] || !buf[2]) {
        ret = AVERROR(ENOMEM);
        goto fail;
    }

    if (alpha) {
        buf[3] = av_malloc(block_linesize + AV_INPUT_BUFFER_PADDING_SIZE);
        if (!buf[3]) {
            ret = AVERROR(ENOMEM);
            goto fail;
        }
        nb_c = 4;
    }

    if ((s->adobe_transform == 0 && s->avctx->pix_fmt == AV_PIX_FMT_GBRAP) ||
        s->avctx->pix_fmt == AV_PIX_FMT_GBRP16LE ||
        !rgb) {
        r = buf[0];
        g = buf[1];
        b = buf[2];
        a = buf[3];
    } else {
        g = buf[0];
        b = buf[1];
        r = buf[2];
        a = buf[3];
    }

    if (s->adobe_transform == 2) {
        if (s->avctx->pix_fmt == AV_PIX_FMT_YUVA444P || s->avctx->pix_fmt == AV_PIX_FMT_YUVA444P16LE) {
            need_bitwise = 1;
        }
    }

    if (shift > 0) {
        block_linesize >>= 1;
    }

    for (mb_y = 0; mb_y < mb_height; mb_y++) {
        for (c = 0; c < nb_c; c++) {
            int block_idx = mb_y * s->block_stride[c];
            int16_t *block = get_block(s, c, block_idx);

            ptr = buf[c];

            for (mb_x = 0; mb_x < mb_width; mb_x++, block += s->block_size) {
                s->idsp.idct_put(ptr, linesize, block);
                ptr += offset;
            }
        }

        lxf_start_block_row(lxf, 0, mb_y, &ptr, &lxf_linesize);
        lxf_start_block_row(lxf, 1, mb_y, &ptr1, &lxf_linesize);
        lxf_start_block_row(lxf, 2, mb_y, &ptr2, &lxf_linesize);

        if (mb_width * block_size != lxf_linesize) {
            printf("err``````linesize %d %d\n", mb_width * block_size, lxf_linesize);
        }

        if (rgb) {
            rgba_scan(shift, alpha, block_linesize, r, g, b, a, ptr, ptr1, ptr2);
            #if 0
            if (shift > 0) {
                uint16_t *r16 = (uint16_t *)r;
                uint16_t *g16 = (uint16_t *)g;
                uint16_t *b16 = (uint16_t *)b;
                uint16_t *a16 = (uint16_t *)a;
                if (alpha) {
                    for(int i = 0; i < block_linesize; i++) {
                        rgba2yuv(r16[i] >> shift, g16[i] >> shift, b16[i] >> shift, a16[i] >> shift, &y, &u, &v);
                        ptr[i] = y;
                        ptr1[i] = u;
                        ptr2[i] = v;
                    }
                } else {
                    for(int i = 0; i < block_linesize; i++) {
                        rgb2yuv(r16[i] >> shift, g16[i] >> shift, b16[i] >> shift, &y, &u, &v);
                        ptr[i] = y;
                        ptr1[i] = u;
                        ptr2[i] = v;
                    }
                }
            } else {
                if (alpha) {
                    for(int i = 0; i < block_linesize; i++) {
                        rgba2yuv(r[i], g[i], b[i], a[i], &y, &u, &v);
                        ptr[i] = y;
                        ptr1[i] = u;
                        ptr2[i] = v;
                    }
                } else {
                    for(int i = 0; i < block_linesize; i++) {
                        rgb2yuv(r[i], g[i], b[i], &y, &u, &v);
                        ptr[i] = y;
                        ptr1[i] = u;
                        ptr2[i] = v;
                    }
                }
            }
            #endif
        } else {
            int k;
            if (shift > 0) {
                uint16_t *y16 = (uint16_t *)r;
                uint16_t *u16 = (uint16_t *)g;
                uint16_t *v16 = (uint16_t *)b;
                uint16_t *a16 = (uint16_t *)a;
                if (alpha) {
                    if (need_bitwise) {
                        for(int i = 0; i < block_linesize; i++) {
                            k = a16[i] >> shift;
                            if (k == 0xff) {
                                ptr[i] = 0xff - (y16[i] >> shift);
                                ptr1[i] = 0xff - (u16[i] >> shift);
                                ptr2[i] = 0xff - (v16[i] >> shift);
                            } else {
                                ptr[i] = ((0xff - (y16[i] >> shift)) * k) >> 8;
                                ptr1[i] = (((0x80 - (u16[i] >> shift)) * k) >> 8) + 0x80;
                                ptr2[i] = (((0x80 - (v16[i] >> shift)) * k) >> 8) + 0x80;
                            }
                        }
                    } else {
                        int shift2 = shift + 8;
                        for(int i = 0; i < block_linesize; i++) {
                            k = a16[i] >> shift;
                            if (k == 0xff) {
                                ptr[i] = y16[i] >> shift;
                                ptr1[i] = u16[i] >> shift;
                                ptr2[i] = v16[i] >> shift;
                            } else {
                                ptr[i] = (y16[i] * k) >> shift2;
                                ptr1[i] = (((u16[i] >> shift - 0x80) * k) >> 8) + 0x80;
                                ptr2[i] = (((v16[i] >> shift - 0x80) * k) >> 8) + 0x80;
                            }
                        }
                    }
                } else {
                    if (need_bitwise) {
                        for(int i = 0; i < block_linesize; i++) {
                            ptr[i] = 0xff - (y16[i] >> shift);
                            ptr1[i] = 0xff - (u16[i] >> shift);
                            ptr2[i] = 0xff - (v16[i] >> shift);
                        }
                    } else {
                        for(int i = 0; i < block_linesize; i++) {
                            ptr[i] = y16[i] >> shift;
                            ptr1[i] = u16[i] >> shift;
                            ptr2[i] = v16[i] >> shift;
                        }
                    }
                }
            } else {
                if (alpha) {
                    if (need_bitwise) {
                        for(int i = 0; i < block_linesize; i++) {
                            k = a[i];
                            if (k == 0xff) {
                                ptr[i] = 0xff - r[i];
                                ptr1[i] = 0xff - g[i];
                                ptr2[i] = 0xff - b[i];
                            } else {
                                ptr[i] = ((0xff - r[i]) * k) >> 8;
                                ptr1[i] = (((0x80 - g[i]) * k) >> 8) + 0x80;
                                ptr2[i] = (((0x80 - b[i]) * k) >> 8) + 0x80;
                            }
                        }
                    } else {
                        for(int i = 0; i < block_linesize; i++) {
                            k = a[i];
                            if (k == 0xff) {
                                ptr[i] = r[i];
                                ptr1[i] = g[i];
                                ptr2[i] = b[i];
                            } else {
                                ptr[i] = ((r[i]) * k) >> 8;
                                ptr1[i] = (((g[i] - 0x80) * k) >> 8) + 0x80;
                                ptr2[i] = (((b[i] - 0x80) * k) >> 8) + 0x80;
                            }
                        }
                    }
                } else {
                    if (need_bitwise) {
                        for(int i = 0; i < block_linesize; i++) {
                            ptr[i] = 0xff - r[i];
                            ptr1[i] = 0xff - g[i];
                            ptr2[i] = 0xff - b[i];
                        }
                    } else {
                        for(int i = 0; i < block_linesize; i++) {
                            ptr[i] = r[i];
                            ptr1[i] = g[i];
                            ptr2[i] = b[i];
                        }
                    }
                }
            }
        }

        lxf_end_block_row(lxf, 0, mb_y);
        lxf_end_block_row(lxf, 1, mb_y);
        lxf_end_block_row(lxf, 2, mb_y);
    }

fail:
    if (buf[0])
        av_free(buf[0]);
    if (buf[1])
        av_free(buf[1]);
    if (buf[2])
        av_free(buf[2]);
    if (buf[3])
        av_free(buf[3]);

    return ret;
}

static int mjpeg_idct_scan_progressive_ac_lxf(MJpegDecodeContext *s)
{
    int c;
    const int block_size = s->lossless ? 1 : 8;
    const int n_c = s->nb_components == 1 ? 1 : 2;
    VFrameParam vfp;
    Lxf *lxf;

    avcodec_lxf_push_frame_param(s->avctx->lxf, s->avctx, &vfp);
    avcodec_lxf_pop_frame_param(&vfp, s->avctx);
    lxf = create_lxf_block_ctx(s, &vfp.cropping, &vfp.viewport);
    if (!lxf) {
        av_log(s->avctx, AV_LOG_ERROR, "failed to create lxf context\n");
        return -1;
    }
    lxf_start_frame(lxf, s->picture->width, s->picture->height, s->picture->data, s->picture->linesize);

    if (s->avctx->pix_fmt == AV_PIX_FMT_GBRP || s->avctx->pix_fmt == AV_PIX_FMT_GBRP16) {
        idct_prog_special_lxf(s, lxf, block_size, 0, 1);
    } else if (s->avctx->pix_fmt == AV_PIX_FMT_GBRAP || s->avctx->pix_fmt == AV_PIX_FMT_GBRAP16) {
        idct_prog_special_lxf(s, lxf, block_size, 1, 1);
    } else if (s->avctx->pix_fmt == AV_PIX_FMT_YUVA444P || s->avctx->pix_fmt == AV_PIX_FMT_YUVA444P16) {
        idct_prog_special_lxf(s, lxf, block_size, 1, 0);
    } else if (s->avctx->pix_fmt == AV_PIX_FMT_YUV444P16LE) {
        idct_prog_special_lxf(s, lxf, block_size, 0, 0);
    } else {
        for (c = 0; c < n_c; c++) {
            int h = s->h_max / s->h_count[c];
            int v = s->v_max / s->v_count[c];
            int mb_width     = (s->width  + h * block_size - 1) / (h * block_size);
            int mb_height    = (s->height + v * block_size - 1) / (v * block_size);
            //av_assert0(s->linesize[c] == s->picture_ptr->linesize[c]);

            if (~s->coefs_finished[c])
                av_log(s->avctx, AV_LOG_WARNING, "component %d is incomplete\n", c);

            if (c == 0) {
                idct_prog_ac_lxf(s, lxf, mb_width, mb_height);
            } else {
                idct_prog_ac_uv_lxf(s, lxf, mb_width, mb_height);
            }
        }
    }

    lxf_end_frame(lxf);
    lxf_free(&lxf);

    return 0;
}
#endif

#if 0
// 定义扫描类型枚举
typedef enum {
    SCAN_TYPE_DC_COEFFICIENTS,      // DC系数扫描
    SCAN_TYPE_AC_LOW_FREQ,          // 低频AC补充
    SCAN_TYPE_AC_MID_LOW_FREQ,      // 中低频AC补充
    SCAN_TYPE_AC_FULL_BAND,         // 全频段AC补充
    SCAN_TYPE_AC_HIGH_FREQ,         // 高频AC补充
    SCAN_TYPE_BIT_REFINEMENT,       // 位平面细化扫描
    SCAN_TYPE_UNKNOWN               // 未知扫描类型
} ScanType;

// 获取扫描类型描述（返回枚举）
static ScanType get_scan_type(uint8_t ss, uint8_t se, uint8_t ah, uint8_t al)
{
    if (ss == 0 && se == 0) {
        return SCAN_TYPE_DC_COEFFICIENTS;
    }

    if (ah == 0) {
        if (ss == 0 && se > 0) {
            if (se <= 3) return SCAN_TYPE_AC_LOW_FREQ;
            else if (se <= 10) return SCAN_TYPE_AC_MID_LOW_FREQ;
            else return SCAN_TYPE_AC_FULL_BAND;
        } else if (ss > 0) {
            return SCAN_TYPE_AC_HIGH_FREQ;
        }
    } else {
        if (ah > 0 && al == ah - 1) {
            return SCAN_TYPE_BIT_REFINEMENT;
        }
    }

    return SCAN_TYPE_UNKNOWN;
}

// 可选：添加一个将枚举转换为字符串的辅助函数
static const char* scan_type_to_string(ScanType scan_type)
{
    static const char* descriptions[] = {
        [SCAN_TYPE_DC_COEFFICIENTS] = "DC系数扫描 - 提供基本轮廓和颜色",
        [SCAN_TYPE_AC_LOW_FREQ] = "低频AC补充 - 增强轮廓清晰度",
        [SCAN_TYPE_AC_MID_LOW_FREQ] = "中低频AC补充 - 改善细节",
        [SCAN_TYPE_AC_FULL_BAND] = "全频段AC补充 - 增加纹理细节",
        [SCAN_TYPE_AC_HIGH_FREQ] = "高频AC补充 - 完善高频细节",
        [SCAN_TYPE_BIT_REFINEMENT] = "位平面细化扫描 - 提高系数精度",
        [SCAN_TYPE_UNKNOWN] = "完整或未知扫描类型"
    };
    if (scan_type >= SCAN_TYPE_DC_COEFFICIENTS && scan_type <= SCAN_TYPE_UNKNOWN) {
        return descriptions[scan_type];
    }
    return "无效扫描类型";
}
#endif

int ff_mjpeg_decode_sos(MJpegDecodeContext *s, const uint8_t *mb_bitmask,
                        int mb_bitmask_size, const AVFrame *reference)
{
    int len, nb_components, i, h, v, predictor, point_transform;
    int index, id, ret;
    const int block_size = s->lossless ? 1 : 8;
    int ilv, prev_shift;

    if (!s->got_picture) {
        av_log(s->avctx, AV_LOG_WARNING,
                "Can not process SOS before SOF, skipping\n");
        return -1;
    }

    if (reference) {
        if (reference->width  != s->picture_ptr->width  ||
            reference->height != s->picture_ptr->height ||
            reference->format != s->picture_ptr->format) {
            av_log(s->avctx, AV_LOG_ERROR, "Reference mismatching\n");
            return AVERROR_INVALIDDATA;
        }
    }

    /* XXX: verify len field validity */
    len = get_bits(&s->gb, 16);
    nb_components = get_bits(&s->gb, 8);
    if (nb_components == 0 || nb_components > MAX_COMPONENTS) {
        avpriv_report_missing_feature(s->avctx,
                                      "decode_sos: nb_components (%d)",
                                      nb_components);
        return AVERROR_PATCHWELCOME;
    }
    if (len != 6 + 2 * nb_components) {
        av_log(s->avctx, AV_LOG_ERROR, "decode_sos: invalid len (%d)\n", len);
        return AVERROR_INVALIDDATA;
    }
    for (i = 0; i < nb_components; i++) {
        id = get_bits(&s->gb, 8) - 1;
        av_log(s->avctx, AV_LOG_DEBUG, "component: %d\n", id);
        /* find component index */
        for (index = 0; index < s->nb_components; index++)
            if (id == s->component_id[index])
                break;
        if (index == s->nb_components) {
            av_log(s->avctx, AV_LOG_ERROR,
                   "decode_sos: index(%d) out of components\n", index);
            return AVERROR_INVALIDDATA;
        }
        /* Metasoft MJPEG codec has Cb and Cr swapped */
        if (s->avctx->codec_tag == MKTAG('M', 'T', 'S', 'J')
            && nb_components == 3 && s->nb_components == 3 && i)
            index = 3 - i;

        s->quant_sindex[i] = s->quant_index[index];
        s->nb_blocks[i] = s->h_count[index] * s->v_count[index];
        s->h_scount[i]  = s->h_count[index];
        s->v_scount[i]  = s->v_count[index];

        if((nb_components == 1 || nb_components == 3) && s->nb_components == 3 && s->avctx->pix_fmt == AV_PIX_FMT_GBR24P)
            index = (index+2)%3;

        s->comp_index[i] = index;

        s->dc_index[i] = get_bits(&s->gb, 4);
        s->ac_index[i] = get_bits(&s->gb, 4);

        if (s->dc_index[i] <  0 || s->ac_index[i] < 0 ||
            s->dc_index[i] >= 4 || s->ac_index[i] >= 4)
            goto out_of_range;
        if (!s->vlcs[0][s->dc_index[i]].table || !(s->progressive ? s->vlcs[2][s->ac_index[0]].table : s->vlcs[1][s->ac_index[i]].table))
            goto out_of_range;
    }

    predictor = get_bits(&s->gb, 8);       /* JPEG Ss / lossless JPEG predictor /JPEG-LS NEAR */
    ilv = get_bits(&s->gb, 8);             /* JPEG Se / JPEG-LS ILV */
    if(s->avctx->codec_tag != AV_RL32("CJPG")){
        prev_shift      = get_bits(&s->gb, 4); /* Ah */
        point_transform = get_bits(&s->gb, 4); /* Al */
    }else
        prev_shift = point_transform = 0;

#if 1
    if (s->max_scan_times > 0 && s->cur_scan > s->max_scan_times) {
        //av_log(s->avctx, AV_LOG_WARNING,
        //    "s->cur_scan %d > s->max_scan_times %d, skipping, scan type %s\n",
        //    s->cur_scan, s->max_scan_times,
        //    scan_type_to_string(get_scan_type(predictor, ilv, prev_shift, point_transform)));
        return -1;
    }
#endif

    if (nb_components > 1) {
        /* interleaved stream */
        s->mb_width  = (s->width  + s->h_max * block_size - 1) / (s->h_max * block_size);
        s->mb_height = (s->height + s->v_max * block_size - 1) / (s->v_max * block_size);
    } else if (!s->ls) { /* skip this for JPEG-LS */
        h = s->h_max / s->h_scount[0];
        v = s->v_max / s->v_scount[0];
        s->mb_width     = (s->width  + h * block_size - 1) / (h * block_size);
        s->mb_height    = (s->height + v * block_size - 1) / (v * block_size);
        s->nb_blocks[0] = 1;
        s->h_scount[0]  = 1;
        s->v_scount[0]  = 1;
    }

#ifdef CONFIG_FFMPEG_LXF
    if ((s->avctx->lxf != NULL && (s->avctx->vdec_knobs & VDEC_KNOB_LXF)) && !s->progressive && !s->lossless &&
        s->bits <= 8 && !s->avctx->hwaccel &&
        mjpegdec_lxf_yuv_blk_pixfmt_ok(s->avctx->pix_fmt)) {
        for (i = 0; i < nb_components; i++) {
            int c = s->comp_index[i];
            const int bpp = 1 + (s->bits > 8);
            const int stripe_w = s->mb_width *
                (s->h_scount[i] * block_size >> s->avctx->lowres);
            const int stripe_h = s->v_scount[i] * block_size >> s->avctx->lowres;
            size_t sz;
            av_freep(&s->tmp_blocks[c]);
            s->tmp_linesize[c] = ROUNDUP(stripe_w * bpp, 8);
            sz = (size_t)s->tmp_linesize[c] * stripe_h + AV_INPUT_BUFFER_PADDING_SIZE;
            s->tmp_blocks[c] = av_mallocz(sz);
            if (!s->tmp_blocks[c]) {
                s->tmp_linesize[c] = 0;
                return AVERROR(ENOMEM);
            }
        }
    } else {
        for (i = 0; i < MAX_COMPONENTS; i++) {
            av_freep(&s->tmp_blocks[i]);
            s->tmp_linesize[i] = 0;
        }
    }
#endif

    if (s->avctx->debug & FF_DEBUG_PICT_INFO)
        av_log(s->avctx, AV_LOG_DEBUG, "%s %s p:%d >>:%d ilv:%d bits:%d skip:%d %s comp:%d\n",
               s->lossless ? "lossless" : "sequential DCT", s->rgb ? "RGB" : "",
               predictor, point_transform, ilv, s->bits, s->mjpb_skiptosod,
               s->pegasus_rct ? "PRCT" : (s->rct ? "RCT" : ""), nb_components);


    if (s->progressive) {
        av_log(s->avctx, AV_LOG_DEBUG, "ff_mjpeg_decode_sos: progressive scan %d, GetBitContext: size_in_bits=%d, index=%d, bits_left=%d\n",
               s->cur_scan, s->gb.size_in_bits, s->gb.index, get_bits_left(&s->gb));
    }

    /* mjpeg-b can have padding bytes between sos and image data, skip them */
    for (i = s->mjpb_skiptosod; i > 0; i--)
        skip_bits(&s->gb, 8);

next_field:
    for (i = 0; i < nb_components; i++)
        s->last_dc[i] = (4 << s->bits);

    if (s->avctx->hwaccel) {
        int bytes_to_start = get_bits_count(&s->gb) / 8;
        av_assert0(bytes_to_start >= 0 &&
                   s->raw_scan_buffer_size >= bytes_to_start);

        ret = s->avctx->hwaccel->decode_slice(s->avctx,
                                              s->raw_scan_buffer      + bytes_to_start,
                                              s->raw_scan_buffer_size - bytes_to_start);
        if (ret < 0)
            return ret;

    } else if (s->lossless) {
        av_assert0(s->picture_ptr == s->picture);
        if (CONFIG_JPEGLS_DECODER && s->ls) {
//            for () {
//            reset_ls_coding_parameters(s, 0);

            if ((ret = ff_jpegls_decode_picture(s, predictor,
                                                point_transform, ilv)) < 0)
                return ret;
        } else {
            if (s->rgb || s->bayer) {
                if ((ret = ljpeg_decode_rgb_scan(s, nb_components, predictor, point_transform)) < 0)
                    return ret;
            } else {
                if ((ret = ljpeg_decode_yuv_scan(s, predictor,
                                                 point_transform,
                                                 nb_components)) < 0)
                    return ret;
            }
        }
    } else {
        if (s->progressive && predictor) {
            av_assert0(s->picture_ptr == s->picture);
            if ((ret = mjpeg_decode_scan_progressive_ac(s, predictor,
                                                        ilv, prev_shift,
                                                        point_transform)) < 0)
                return ret;
        } else {
            if ((ret = mjpeg_decode_scan(s, nb_components,
                                         prev_shift, point_transform,
                                         mb_bitmask, mb_bitmask_size, reference)) < 0)
                return ret;
        }
    }

    if (s->interlaced &&
        get_bits_left(&s->gb) > 32 &&
        show_bits(&s->gb, 8) == 0xFF) {
        GetBitContext bak = s->gb;
        align_get_bits(&bak);
        if (show_bits(&bak, 16) == 0xFFD1) {
            av_log(s->avctx, AV_LOG_DEBUG, "AVRn interlaced picture marker found\n");
            s->gb = bak;
            skip_bits(&s->gb, 16);
            s->bottom_field ^= 1;

            goto next_field;
        }
    }

    emms_c();
    return 0;
 out_of_range:
    av_log(s->avctx, AV_LOG_ERROR, "decode_sos: ac/dc index out of range\n");
    return AVERROR_INVALIDDATA;
}

static int mjpeg_decode_dri(MJpegDecodeContext *s)
{
    if (get_bits(&s->gb, 16) != 4)
        return AVERROR_INVALIDDATA;
    s->restart_interval = get_bits(&s->gb, 16);
    s->restart_count    = 0;
    av_log(s->avctx, AV_LOG_DEBUG, "restart interval: %d\n",
           s->restart_interval);

    return 0;
}

static int mjpeg_decode_app(MJpegDecodeContext *s)
{
    int len, id, i;

    len = get_bits(&s->gb, 16);
    if (len < 6) {
        if (s->bayer) {
            // Pentax K-1 (digital camera) JPEG images embedded in DNG images contain unknown APP0 markers
            av_log(s->avctx, AV_LOG_WARNING, "skipping APPx (len=%"PRId32") for bayer-encoded image\n", len);
            skip_bits(&s->gb, len);
            return 0;
        } else
            return AVERROR_INVALIDDATA;
    }
    /* Skip this check in streaming mode: buffer size is exactly len bytes,
       so after reading length field (2 bytes), remaining is (len-2) bytes,
       which is exactly the payload size we need. */
    if (!s->pb && 8 * len > get_bits_left(&s->gb))
        return AVERROR_INVALIDDATA;

    id   = get_bits_long(&s->gb, 32);
    len -= 6;

    if (s->avctx->debug & FF_DEBUG_STARTCODE)
        av_log(s->avctx, AV_LOG_DEBUG, "APPx (%s / %8X) len=%d\n",
               av_fourcc2str(av_bswap32(id)), id, len);

    /* Buggy AVID, it puts EOI only at every 10th frame. */
    /* Also, this fourcc is used by non-avid files too, it holds some
       information, but it's always present in AVID-created files. */
    if (id == AV_RB32("AVI1")) {
        /* structure:
            4bytes      AVI1
            1bytes      polarity
            1bytes      always zero
            4bytes      field_size
            4bytes      field_size_less_padding
        */
            s->buggy_avid = 1;
        i = get_bits(&s->gb, 8); len--;
        av_log(s->avctx, AV_LOG_DEBUG, "polarity %d\n", i);
        goto out;
    }

    if (id == AV_RB32("JFIF")) {
        int t_w, t_h, v1, v2;
        if (len < 8)
            goto out;
        skip_bits(&s->gb, 8); /* the trailing zero-byte */
        v1 = get_bits(&s->gb, 8);
        v2 = get_bits(&s->gb, 8);
        skip_bits(&s->gb, 8);

        s->avctx->sample_aspect_ratio.num = get_bits(&s->gb, 16);
        s->avctx->sample_aspect_ratio.den = get_bits(&s->gb, 16);
        if (   s->avctx->sample_aspect_ratio.num <= 0
            || s->avctx->sample_aspect_ratio.den <= 0) {
            s->avctx->sample_aspect_ratio.num = 0;
            s->avctx->sample_aspect_ratio.den = 1;
        }

        if (s->avctx->debug & FF_DEBUG_PICT_INFO)
            av_log(s->avctx, AV_LOG_INFO,
                   "mjpeg: JFIF header found (version: %x.%x) SAR=%d/%d\n",
                   v1, v2,
                   s->avctx->sample_aspect_ratio.num,
                   s->avctx->sample_aspect_ratio.den);

        len -= 8;
        if (len >= 2) {
            t_w = get_bits(&s->gb, 8);
            t_h = get_bits(&s->gb, 8);
            if (t_w && t_h) {
                /* skip thumbnail */
                if (len -10 - (t_w * t_h * 3) > 0)
                    len -= t_w * t_h * 3;
            }
            len -= 2;
        }
        goto out;
    }

    if (   id == AV_RB32("Adob")
        && len >= 7
        && show_bits(&s->gb, 8) == 'e'
        && show_bits_long(&s->gb, 32) != AV_RB32("e_CM")) {
        skip_bits(&s->gb,  8); /* 'e' */
        skip_bits(&s->gb, 16); /* version */
        skip_bits(&s->gb, 16); /* flags0 */
        skip_bits(&s->gb, 16); /* flags1 */
        s->adobe_transform = get_bits(&s->gb,  8);
        if (s->avctx->debug & FF_DEBUG_PICT_INFO)
            av_log(s->avctx, AV_LOG_INFO, "mjpeg: Adobe header found, transform=%d\n", s->adobe_transform);
        len -= 7;
        goto out;
    }

    if (id == AV_RB32("LJIF")) {
        int rgb = s->rgb;
        int pegasus_rct = s->pegasus_rct;
        if (s->avctx->debug & FF_DEBUG_PICT_INFO)
            av_log(s->avctx, AV_LOG_INFO,
                   "Pegasus lossless jpeg header found\n");
        skip_bits(&s->gb, 16); /* version ? */
        skip_bits(&s->gb, 16); /* unknown always 0? */
        skip_bits(&s->gb, 16); /* unknown always 0? */
        skip_bits(&s->gb, 16); /* unknown always 0? */
        switch (i=get_bits(&s->gb, 8)) {
        case 1:
            rgb         = 1;
            pegasus_rct = 0;
            break;
        case 2:
            rgb         = 1;
            pegasus_rct = 1;
            break;
        default:
            av_log(s->avctx, AV_LOG_ERROR, "unknown colorspace %d\n", i);
        }

        len -= 9;
        if (s->got_picture)
            if (rgb != s->rgb || pegasus_rct != s->pegasus_rct) {
                av_log(s->avctx, AV_LOG_WARNING, "Mismatching LJIF tag\n");
                goto out;
            }

        s->rgb = rgb;
        s->pegasus_rct = pegasus_rct;

        goto out;
    }
    if (id == AV_RL32("colr") && len > 0) {
        s->colr = get_bits(&s->gb, 8);
        if (s->avctx->debug & FF_DEBUG_PICT_INFO)
            av_log(s->avctx, AV_LOG_INFO, "COLR %d\n", s->colr);
        len --;
        goto out;
    }
    if (id == AV_RL32("xfrm") && len > 0) {
        s->xfrm = get_bits(&s->gb, 8);
        if (s->avctx->debug & FF_DEBUG_PICT_INFO)
            av_log(s->avctx, AV_LOG_INFO, "XFRM %d\n", s->xfrm);
        len --;
        goto out;
    }

    /* JPS extension by VRex */
    if (s->start_code == APP3 && id == AV_RB32("_JPS") && len >= 10) {
        int flags, layout, type;
        if (s->avctx->debug & FF_DEBUG_PICT_INFO)
            av_log(s->avctx, AV_LOG_INFO, "_JPSJPS_\n");

        skip_bits(&s->gb, 32); len -= 4;  /* JPS_ */
        skip_bits(&s->gb, 16); len -= 2;  /* block length */
        skip_bits(&s->gb, 8);             /* reserved */
        flags  = get_bits(&s->gb, 8);
        layout = get_bits(&s->gb, 8);
        type   = get_bits(&s->gb, 8);
        len -= 4;

        av_freep(&s->stereo3d);
        s->stereo3d = av_stereo3d_alloc();
        if (!s->stereo3d) {
            goto out;
        }
        if (type == 0) {
            s->stereo3d->type = AV_STEREO3D_2D;
        } else if (type == 1) {
            switch (layout) {
            case 0x01:
                s->stereo3d->type = AV_STEREO3D_LINES;
                break;
            case 0x02:
                s->stereo3d->type = AV_STEREO3D_SIDEBYSIDE;
                break;
            case 0x03:
                s->stereo3d->type = AV_STEREO3D_TOPBOTTOM;
                break;
            }
            if (!(flags & 0x04)) {
                s->stereo3d->flags = AV_STEREO3D_FLAG_INVERT;
            }
        }
        goto out;
    }

    /* EXIF metadata */
    if (s->start_code == APP1 && id == AV_RB32("Exif") && len >= 2) {
        GetByteContext gbytes;
        int ret, le, ifd_offset, bytes_read;
        const uint8_t *aligned;

        skip_bits(&s->gb, 16); // skip padding
        len -= 2;

        // init byte wise reading
        aligned = align_get_bits(&s->gb);
        bytestream2_init(&gbytes, aligned, len);

        // read TIFF header
        ret = ff_tdecode_header(&gbytes, &le, &ifd_offset);
        if (ret) {
            av_log(s->avctx, AV_LOG_ERROR, "mjpeg: invalid TIFF header in EXIF data\n");
        } else {
            bytestream2_seek(&gbytes, ifd_offset, SEEK_SET);

            // read 0th IFD and store the metadata
            // (return values > 0 indicate the presence of subimage metadata)
            ret = ff_exif_decode_ifd(s->avctx, &gbytes, le, 0, &s->exif_metadata);
            if (ret < 0) {
                av_log(s->avctx, AV_LOG_ERROR, "mjpeg: error decoding EXIF data\n");
            }
        }

        bytes_read = bytestream2_tell(&gbytes);
        skip_bits(&s->gb, bytes_read << 3);
        len -= bytes_read;

        goto out;
    }

    /* Apple MJPEG-A */
    if ((s->start_code == APP1) && (len > (0x28 - 8))) {
        id   = get_bits_long(&s->gb, 32);
        len -= 4;
        /* Apple MJPEG-A */
        if (id == AV_RB32("mjpg")) {
            /* structure:
                4bytes      field size
                4bytes      pad field size
                4bytes      next off
                4bytes      quant off
                4bytes      huff off
                4bytes      image off
                4bytes      scan off
                4bytes      data off
            */
            if (s->avctx->debug & FF_DEBUG_PICT_INFO)
                av_log(s->avctx, AV_LOG_INFO, "mjpeg: Apple MJPEG-A header found\n");
        }
    }

    if (s->start_code == APP2 && id == AV_RB32("ICC_") && len >= 10) {
        int id2;
        unsigned seqno;
        unsigned nummarkers;

        id   = get_bits_long(&s->gb, 32);
        id2  = get_bits(&s->gb, 24);
        len -= 7;
        if (id != AV_RB32("PROF") || id2 != AV_RB24("ILE")) {
            av_log(s->avctx, AV_LOG_WARNING, "Invalid ICC_PROFILE header in APP2\n");
            goto out;
        }

        skip_bits(&s->gb, 8);
        seqno  = get_bits(&s->gb, 8);
        len   -= 2;
        if (seqno == 0) {
            av_log(s->avctx, AV_LOG_WARNING, "Invalid sequence number in APP2\n");
            goto out;
        }

        nummarkers  = get_bits(&s->gb, 8);
        len        -= 1;
        if (nummarkers == 0) {
            av_log(s->avctx, AV_LOG_WARNING, "Invalid number of markers coded in APP2\n");
            goto out;
        } else if (s->iccnum != 0 && nummarkers != s->iccnum) {
            av_log(s->avctx, AV_LOG_WARNING, "Mistmatch in coded number of ICC markers between markers\n");
            goto out;
        } else if (seqno > nummarkers) {
            av_log(s->avctx, AV_LOG_WARNING, "Mismatching sequence number and coded number of ICC markers\n");
            goto out;
        }

        /* Allocate if this is the first APP2 we've seen. */
        if (s->iccnum == 0) {
            if (!FF_ALLOCZ_TYPED_ARRAY(s->iccentries, nummarkers)) {
                av_log(s->avctx, AV_LOG_ERROR, "Could not allocate ICC data arrays\n");
                return AVERROR(ENOMEM);
            }
            s->iccnum = nummarkers;
        }

        if (s->iccentries[seqno - 1].data) {
            av_log(s->avctx, AV_LOG_WARNING, "Duplicate ICC sequence number\n");
            goto out;
        }

        s->iccentries[seqno - 1].length = len;
        s->iccentries[seqno - 1].data   = av_malloc(len);
        if (!s->iccentries[seqno - 1].data) {
            av_log(s->avctx, AV_LOG_ERROR, "Could not allocate ICC data buffer\n");
            return AVERROR(ENOMEM);
        }

        memcpy(s->iccentries[seqno - 1].data, align_get_bits(&s->gb), len);
        skip_bits(&s->gb, len << 3);
        len = 0;
        s->iccread++;

        if (s->iccread > s->iccnum)
            av_log(s->avctx, AV_LOG_WARNING, "Read more ICC markers than are supposed to be coded\n");
    }

out:
    /* slow but needed for extreme adobe jpegs */
    if (len < 0)
        av_log(s->avctx, AV_LOG_ERROR,
               "mjpeg: error, decode_app parser read over the end\n");
    while (--len > 0)
        skip_bits(&s->gb, 8);

    return 0;
}

static int mjpeg_decode_com(MJpegDecodeContext *s)
{
    int len = get_bits(&s->gb, 16);
    if (len >= 2 && 8 * len - 16 <= get_bits_left(&s->gb)) {
        int i;
        char *cbuf = av_malloc(len - 1);
        if (!cbuf)
            return AVERROR(ENOMEM);

        for (i = 0; i < len - 2; i++)
            cbuf[i] = get_bits(&s->gb, 8);
        if (i > 0 && cbuf[i - 1] == '\n')
            cbuf[i - 1] = 0;
        else
            cbuf[i] = 0;

        if (s->avctx->debug & FF_DEBUG_PICT_INFO)
            av_log(s->avctx, AV_LOG_INFO, "comment: '%s'\n", cbuf);

        /* buggy avid, it puts EOI only at every 10th frame */
        if (!strncmp(cbuf, "AVID", 4)) {
            parse_avid(s, cbuf, len);
        } else if (!strcmp(cbuf, "CS=ITU601"))
            s->cs_itu601 = 1;
        else if ((!strncmp(cbuf, "Intel(R) JPEG Library, version 1", 32) && s->avctx->codec_tag) ||
                 (!strncmp(cbuf, "Metasoft MJPEG Codec", 20)))
            s->flipped = 1;
        else if (!strcmp(cbuf, "MULTISCOPE II")) {
            s->avctx->sample_aspect_ratio = (AVRational) { 1, 2 };
            s->multiscope = 2;
        }

        av_free(cbuf);
    }

    return 0;
}

/* return the 8 bit start code value and update the search
   state. Return -1 if no start code found */
static int find_marker(const uint8_t **pbuf_ptr, const uint8_t *buf_end)
{
    const uint8_t *buf_ptr;
    unsigned int v, v2;
    int val;
    int skipped = 0;

    buf_ptr = *pbuf_ptr;
    while (buf_end - buf_ptr > 1) {
        v  = *buf_ptr++;
        v2 = *buf_ptr;
        if ((v == 0xff) && (v2 >= SOF0) && (v2 <= COM) && buf_ptr < buf_end) {
            val = *buf_ptr++;
            goto found;
        }
        skipped++;
    }
    buf_ptr = buf_end;
    val = -1;
found:
    ff_dlog(NULL, "find_marker skipped %d bytes\n", skipped);
    *pbuf_ptr = buf_ptr;
    return val;
}

int ff_mjpeg_find_marker(MJpegDecodeContext *s,
                         const uint8_t **buf_ptr, const uint8_t *buf_end,
                         const uint8_t **unescaped_buf_ptr,
                         int *unescaped_buf_size)
{
    int start_code;

    if (s->padding_backup_addr) {
        memcpy(s->padding_backup_addr, s->padding_backup, AV_INPUT_BUFFER_PADDING_SIZE);
        s->padding_backup_addr = NULL;
    }

    start_code = find_marker(buf_ptr, buf_end);

    /* unescape buffer of SOS, use special treatment for JPEG-LS */
    if (start_code == SOS && !s->ls) {
        int ret = mjpeg_unescape_scan_segment(s, *buf_ptr, buf_end, 0,
                                              unescaped_buf_ptr,
                                              unescaped_buf_size);
        if (ret < 0)
            return ret;

        av_log(s->avctx, AV_LOG_DEBUG, "escaping removed %"PTRDIFF_SPECIFIER" bytes\n",
               (buf_end - *buf_ptr) - (ptrdiff_t)*unescaped_buf_size);
    } else if (start_code == SOS && s->ls) {
        const uint8_t *src = *buf_ptr;
        uint8_t *dst  = s->pkt->data;
        int bit_count = 0;
        int t = 0, b = 0;
        PutBitContext pb;

        /* find marker */
        while (src + t < buf_end) {
            uint8_t x = src[t++];
            if (x == 0xff) {
                while ((src + t < buf_end) && x == 0xff)
                    x = src[t++];
                if (x & 0x80) {
                    t -= FFMIN(2, t);
                    break;
                }
            }
        }
        bit_count = t * 8;
        init_put_bits(&pb, dst, t);

        /* unescape bitstream */
        while (b < t) {
            uint8_t x = src[b++];
            put_bits(&pb, 8, x);
            if (x == 0xFF && b < t) {
                x = src[b++];
                if (x & 0x80) {
                    av_log(s->avctx, AV_LOG_WARNING, "Invalid escape sequence\n");
                    x &= 0x7f;
                }
                put_bits(&pb, 7, x);
                bit_count--;
            }
        }
        flush_put_bits(&pb);

        *unescaped_buf_ptr  = dst;
        *unescaped_buf_size = (bit_count + 7) >> 3;
        s->padding_backup_addr = s->pkt->data + *unescaped_buf_size;
        memcpy(s->padding_backup, s->padding_backup_addr, AV_INPUT_BUFFER_PADDING_SIZE);
        memset(s->padding_backup_addr, 0, AV_INPUT_BUFFER_PADDING_SIZE);
    } else {
        *unescaped_buf_ptr  = *buf_ptr;
        *unescaped_buf_size = buf_end - *buf_ptr;
    }

    return start_code;
}

static void reset_icc_profile(MJpegDecodeContext *s)
{
    int i;

    if (s->iccentries) {
        for (i = 0; i < s->iccnum; i++)
            av_freep(&s->iccentries[i].data);
        av_freep(&s->iccentries);
    }

    s->iccread = 0;
    s->iccnum  = 0;
}

// SMV JPEG just stacks several output frames into one JPEG picture
// we handle that by setting up the cropping parameters appropriately
static int smv_process_frame(AVCodecContext *avctx, AVFrame *frame)
{
    MJpegDecodeContext *s = avctx->priv_data;
    int ret;

    if (s->smv_next_frame > 0) {
        av_assert0(s->smv_frame->buf[0]);
        av_frame_unref(frame);
        ret = av_frame_ref(frame, s->smv_frame);
        if (ret < 0)
            return ret;
    } else {
        av_assert0(frame->buf[0]);
        av_frame_unref(s->smv_frame);
        ret = av_frame_ref(s->smv_frame, frame);
        if (ret < 0)
            return ret;
    }

    av_assert0((s->smv_next_frame + 1) * avctx->height <= avctx->coded_height);

    frame->width       = avctx->coded_width;
    frame->height      = avctx->coded_height;
    frame->crop_top    = FFMIN(s->smv_next_frame * avctx->height, frame->height);
    frame->crop_bottom = frame->height - (s->smv_next_frame + 1) * avctx->height;

    s->smv_next_frame = (s->smv_next_frame + 1) % s->smv_frames_per_jpeg;

    if (s->smv_next_frame == 0)
        av_frame_unref(s->smv_frame);

    return 0;
}

static int mjpeg_get_packet(AVCodecContext *avctx)
{
    MJpegDecodeContext *s = avctx->priv_data;
    int ret;

    av_packet_unref(s->pkt);
    ret = ff_decode_get_packet(avctx, s->pkt);
    if (ret < 0)
        return ret;

#if CONFIG_SP5X_DECODER || CONFIG_AMV_DECODER
    if (avctx->codec_id == AV_CODEC_ID_SP5X ||
        avctx->codec_id == AV_CODEC_ID_AMV) {
        ret = ff_sp5x_process_packet(avctx, s->pkt);
        if (ret < 0)
            return ret;
    }
#endif

    s->buf_size = s->pkt->size;

    return 0;
}

static inline int get_picture_size(MJpegDecodeContext *s)
{
    if (s->pkt->size == 4) {
        AVIOContext *pb = (AVIOContext *)(*((uint32_t *)s->pkt->data));
        return avio_size(pb);
    } else {
        return s->pkt->size;
    }
}

static inline void mjpeg_hwdec_close(MJpegDecodeContext *s)
{
    if (s->hw_dec >= 0) {
        ioctl(s->hw_dec, IMGDEC_RLS, NULL);
        close(s->hw_dec);
    }
    s->hw_dec = -1;
    s->hw_buf_length = 0;
}

static bool reverse_calc_rotate_mirror_flag(uint32_t flag,
    rotate_type_e *rotate, bool *mirror)
{
    // ת+ı־λ
    flag &= (LXF_KNOB_TRANSPOSE | LXF_KNOB_FLIP_H | LXF_KNOB_FLIP_V);
    // ת+
    for (int r = ROTATE_TYPE_0; r <= ROTATE_TYPE_270; r++) {
        for (int m = MIRROR_TYPE_NONE; m <= MIRROR_TYPE_UPDOWN; m++) {
            uint32_t computed_flag = 0;

            // Ӧת+µı־λ
            computed_flag = lxf_rotate_clockwise(computed_flag, r);
            if (m == MIRROR_TYPE_LEFTRIGHT)
                computed_flag = lxf_flip_horizontal(computed_flag);
            else if(m == MIRROR_TYPE_UPDOWN)
                computed_flag = lxf_flip_vertical(computed_flag);

            // ƥ־λ
            if (computed_flag == flag) {
                //  (¾) Ϊ (180ת + Ҿ)
                if (m == MIRROR_TYPE_UPDOWN) {
                    *rotate = (rotate_type_e)((r + ROTATE_TYPE_180) % 4);
                    *mirror = true;
                } else if (m == MIRROR_TYPE_LEFTRIGHT) {
                    *rotate = (rotate_type_e)r;
                    *mirror = true;
                } else {
                    *rotate = (rotate_type_e)r;
                    *mirror = false;
                }
                return true;
            }
        }
    }
    return false; // δҵƥ
}

#define HWDEC_BUF_SIZE (2 * 1024 * 1024)
static int mjpeg_hwdec_open(MJpegDecodeContext *s)
{
    int ret = 0;

    if (s->avctx->vdec_knobs & VDEC_KNOB_NO_APP_BUF) {
        mjpeg_hwdec_close(s);
    }

    if (s->hw_dec < 0) {
        struct imgdec_config img_cfg = {0};
        struct imgdec_fmt img_fmt = {0};
        s->hw_dec = open("/dev/imgdec", O_RDWR);
        if (s->hw_dec < 0) {
            return s->hw_dec;
        }
        img_cfg.codec_id = AV_CODEC_ID_MJPEG;
        ret = ioctl(s->hw_dec, IMGDEC_INIT, &img_cfg);
        if (ret < 0) {
            mjpeg_hwdec_close(s);
            return ret;
        }
        ret = ioctl(s->hw_dec, IMGDEC_REQQUES, &s->img_bq);
        if (ret < 0) {
            mjpeg_hwdec_close(s);
            return ret;
        }
        img_fmt.desired_buf_length = s->hw_buf_length = HWDEC_BUF_SIZE;
        img_fmt.desired_scale_factor = 1 << s->avctx->lowres;
        if (s->avctx->vdec_knobs & VDEC_KNOB_NO_APP_BUF) {
            reverse_calc_rotate_mirror_flag(s->avctx->lxf_knobs,
                &img_fmt.rotate_mode, &img_fmt.mirror_enable);
        }
        av_log(s->avctx, AV_LOG_INFO, "img_fmt.desired_scale_factor %d, img_fmt.rotate_mode %d, img_fmt.mirror_enable %d\n",
            img_fmt.desired_scale_factor, img_fmt.rotate_mode, img_fmt.mirror_enable);
        ret = ioctl(s->hw_dec, IMGDEC_SET_FMT, &img_fmt);
        if (ret < 0) {
            mjpeg_hwdec_close(s);
            return ret;
        }
    }

    return 0;
}

static inline int mmz_get_buf(void *mmz_hdl,
    hudi_mmz_vfb_t **vfb, hudi_mmz_vbq_t *buf_que, void **buf1, void **buf2)
{
    int ret;
    int buf_length;
    ret = hudi_mmz_vbq_deque(mmz_hdl, buf_que, 1000, (hudi_mmz_vfb_t **)vfb);
    if (ret != MMZ_VBP_OK) {
        return ret;
    }

    if (buf1) {
        ret = hudi_mmz_vfb_mmap(mmz_hdl, *vfb, 0, (uint8_t **)buf1, &buf_length);
        if (ret != MMZ_VBP_OK) {
            return ret;
        }
    }

    if (buf2) {
        ret = hudi_mmz_vfb_mmap(mmz_hdl, *vfb, 1, (uint8_t **)buf2, &buf_length);
        if (ret != MMZ_VBP_OK) {
            return ret;
        }
    }

    return ret;
}

static inline void mmz_release_buf(void *mmz_hdl, hudi_mmz_vfb_t **vfb, void **buf1, void **buf2)
{
    //uref buffer
    if (vfb && *vfb) {
        if (buf1 && *buf1) {
            hudi_mmz_vfb_munmap(mmz_hdl, *vfb, 0, *buf1);
            *buf1 = NULL;
        }

        if (buf2 && *buf2) {
            hudi_mmz_vfb_munmap(mmz_hdl, *vfb, 1, *buf2);
            *buf2 = NULL;
        }
        hudi_mmz_vfb_unref(mmz_hdl, vfb);
    }
}

#define MJPEG_IOCTX_BUFFER_SIZE (256 * 1024)
#define MJPEG_IOCTX_MMZ_THRESHOLD (10 * 1024 * 1024)

/* Realloc ioctx_buffer with MMZ fallback when av_realloc fails and size > 8M.
 * When ioctx_buffer_from_mmz is set, uses hudi_mmz_free + hudi_mmz_memalign.
 * Returns new buffer or NULL. old_used = bytes to copy from old buffer. */
static void *mjpeg_ioctx_realloc(MJpegDecodeContext *s, size_t old_used, size_t new_size)
{
    void *old_ptr = s->ioctx_buffer;
    void *new_ptr = NULL;
    hudi_handle hudi = NULL;
    int from_mmz = s->ioctx_buffer_from_mmz;

    if (!from_mmz) {
        new_ptr = av_realloc(old_ptr, new_size);
        if (new_ptr)
            return new_ptr;
        if (new_size <= MJPEG_IOCTX_MMZ_THRESHOLD)
            return NULL;
    }

    if (hudi_mmz_open(&hudi) != 0)
        return NULL;
    if (hudi_mmz_memalign(hudi, 0, 16, new_size, &new_ptr) != 0) {
        hudi_mmz_close(hudi);
        return NULL;
    }
    if (old_ptr && old_used > 0)
        memcpy(new_ptr, old_ptr, old_used);
    if (from_mmz)
        hudi_mmz_free(hudi, 0, old_ptr);
    else
        av_free(old_ptr);
    hudi_mmz_close(hudi);
    s->ioctx_buffer_from_mmz = 1;
    return new_ptr;
}

/* Free ioctx_buffer (av_free or hudi_mmz_free). Call before ff_mjpeg_receive_frame_swdec returns. */
static void mjpeg_free_ioctx_buffer(MJpegDecodeContext *s)
{
    if (!s->ioctx_buffer)
        return;
    if (s->ioctx_buffer_from_mmz) {
        hudi_handle hudi = NULL;
        if (hudi_mmz_open(&hudi) == 0) {
            hudi_mmz_free(hudi, 0, s->ioctx_buffer);
            hudi_mmz_close(hudi);
        }
        s->ioctx_buffer_from_mmz = 0;
    } else {
        av_freep(&s->ioctx_buffer);
    }
    s->ioctx_buffer = NULL;
    s->ioctx_buffer_size = 0;
}

/* Read next marker segment from pb, return marker code or negative error */
static int mjpeg_read_segment_from_pb(MJpegDecodeContext *s,
                                       uint8_t **data_ptr, int *data_size)
{
    AVIOContext *pb = s->pb;
    uint8_t marker;
    int len;
    int ret;
    int needed_size;

    /* Skip padding bytes and find marker */
    while (1) {
        uint8_t byte = avio_r8(pb);
        if (byte != 0xFF) {
            if (avio_feof(pb))
                return AVERROR_EOF;
            continue;
        }

        marker = avio_r8(pb);
        if (marker == 0xFF) {
            /* Multiple 0xFF bytes, continue */
            continue;
        }

        //if (marker == 0x00) {
        //    /* Padding byte, continue */
        //    continue;
        //}

        /* Found marker */
        break;
    }

    /* Handle markers without length field */
    if (marker == SOI || marker == EOI) {
        *data_ptr = NULL;
        *data_size = 0;
        return marker;
    }

    if (marker >= RST0 && marker <= RST7) {
        *data_ptr = NULL;
        *data_size = 0;
        return marker;
    }

    /* For SOS, read until next marker */
    if (marker == SOS) {
        int buf_pos = 0;
        int buf_size = MJPEG_IOCTX_BUFFER_SIZE;
        int target_size;
        uint8_t *buf;
        int64_t probe_pos;
        int64_t probe_end;

        /* Read SOS header (2 bytes length + scan header) */
        len = avio_rb16(pb);
        if (len < 2)
            return AVERROR_INVALIDDATA;

        target_size = FFMAX(MJPEG_IOCTX_BUFFER_SIZE, len);

        /* Pre-size once to avoid peak memory from realloc(old+new). */
        probe_pos = avio_tell(pb);
        probe_end = avio_size(pb);
        if (probe_pos >= 0 && probe_end > probe_pos) {
            int64_t upper_bound = 2 + (probe_end - probe_pos); /* length + remaining stream */

            if (upper_bound > target_size &&
                upper_bound <= INT_MAX - AV_INPUT_BUFFER_PADDING_SIZE)
                target_size = (int)upper_bound;
        }

        if (!s->ioctx_buffer || s->ioctx_buffer_size < target_size) {
            mjpeg_free_ioctx_buffer(s);
            s->ioctx_buffer = mjpeg_ioctx_realloc(s, 0, target_size + AV_INPUT_BUFFER_PADDING_SIZE);
            if (!s->ioctx_buffer)
                return AVERROR(ENOMEM);
            s->ioctx_buffer_size = target_size;
        }
        buf_size = s->ioctx_buffer_size;
        buf = s->ioctx_buffer;

        if (len > buf_size - 2)
            return AVERROR_INVALIDDATA;

        /* Write length field */
        buf[0] = (len >> 8) & 0xFF;
        buf[1] = len & 0xFF;
        buf_pos = 2;

        /* Read scan header (len - 2 bytes) */
        ret = avio_read(pb, buf + buf_pos, len - 2);
        if (ret < len - 2)
            return ret < 0 ? ret : AVERROR_EOF;
        buf_pos += len - 2;

        /* Read scan data until next marker.
         * Fast path: bulk-read remaining stream and unescape in-memory.
         * Fallback: preserve previous byte-by-byte AVIO behavior. */
        probe_pos = avio_tell(pb);
        probe_end = avio_size(pb);
        if (probe_pos >= 0 && probe_end > probe_pos &&
            probe_end - probe_pos <= INT_MAX - buf_pos) {
            int raw_len = (int)(probe_end - probe_pos);
            int marker_off = -1;
            uint8_t *raw_start;
            uint8_t *src;
            uint8_t *ptr;
            uint8_t *src_end;
            uint8_t *dst;

            if (buf_pos + raw_len > buf_size) {
                int new_size = buf_pos + raw_len;
                buf = mjpeg_ioctx_realloc(s, buf_pos, new_size + AV_INPUT_BUFFER_PADDING_SIZE);
                if (!buf)
                    return AVERROR(ENOMEM);
                s->ioctx_buffer = buf;
                s->ioctx_buffer_size = new_size;
                buf_size = new_size;
            }

            ret = avio_read(pb, buf + buf_pos, raw_len);
            if (ret < raw_len)
                return ret < 0 ? ret : AVERROR_EOF;

            raw_start = buf + buf_pos;
            src = raw_start;
            ptr = src;
            src_end = src + raw_len;
            dst = raw_start;

            #define COPY_DATA_SEGMENT(skip) do {                              \
                ptrdiff_t length = (ptr - src) - (skip);                      \
                if (length > 0) {                                             \
                    if (dst != src)                                            \
                        memmove(dst, src, length);                            \
                    dst += length;                                            \
                    src = ptr;                                                \
                }                                                             \
            } while (0)

            while (ptr < src_end) {
                uint8_t x = *(ptr++);

                if (x == 0xFF) {
                    ptrdiff_t skip = 0;
                    while (ptr < src_end && x == 0xFF) {
                        x = *(ptr++);
                        skip++;
                    }

                    if (skip > 1) {
                        COPY_DATA_SEGMENT(skip);
                        src--;
                    }

                    if (x == 0 || (x >= RST0 && x <= RST7)) {
                        if (skip > 1)
                            *dst++ = 0xFF;
                    }

                    if (x < RST0 || x > RST7) {
                        COPY_DATA_SEGMENT(x ? (skip > 1 ? 1 : 2) : 1);
                        if (x) {
                            marker_off = (int)((ptr - raw_start) - 2);
                            break;
                        }
                    }
                }
            }
            if (src < ptr)
                COPY_DATA_SEGMENT(0);
            #undef COPY_DATA_SEGMENT

            buf_pos = (int)(dst - buf);
            if (marker_off >= 0)
                avio_seek(pb, probe_pos + marker_off, SEEK_SET);
        } else {
            #define ENSURE_BUF_SPACE(needed) do { \
                if (buf_pos + (needed) > buf_size) { \
                    int new_size = buf_size; \
                    while (new_size < buf_pos + (needed)) \
                        new_size *= 2; \
                    buf = mjpeg_ioctx_realloc(s, buf_pos, new_size + AV_INPUT_BUFFER_PADDING_SIZE); \
                    if (!buf) \
                        return AVERROR(ENOMEM); \
                    s->ioctx_buffer = buf; \
                    s->ioctx_buffer_size = new_size; \
                    buf_size = new_size; \
                } \
            } while (0)
            {
                uint8_t byte;
                uint8_t x;
                int skip;

                while (1) {
                    byte = avio_r8(pb);
                    if (avio_feof(pb))
                        break;

                    if (byte == 0xFF) {
                        x = avio_r8(pb);
                        if (avio_feof(pb)) {
                            ENSURE_BUF_SPACE(1);
                            buf[buf_pos++] = 0xFF;
                            goto done;
                        }

                        if (x == 0xFF) {
                            skip = 1;
                            while (1) {
                            x = avio_r8(pb);
                            if (avio_feof(pb)) {
                                ENSURE_BUF_SPACE(skip);
                                while (skip-- > 0)
                                    buf[buf_pos++] = 0xFF;
                                goto done;
                            }
                            if (x == 0xFF) {
                                skip++;
                            } else {
                                break;
                            }
                        }

                        if (skip > 0) {
                            ENSURE_BUF_SPACE(skip);
                            while (skip-- > 0)
                                buf[buf_pos++] = 0xFF;
                        }
                    }

                    if (x == 0x00) {
                        ENSURE_BUF_SPACE(1);
                        buf[buf_pos++] = 0xFF;
                    } else if (x >= RST0 && x <= RST7) {
                        ENSURE_BUF_SPACE(2);
                        buf[buf_pos++] = 0xFF;
                        buf[buf_pos++] = x;
                    } else {
                        avio_seek(pb, -2, SEEK_CUR);
                        break;
                    }
                } else {
                    ENSURE_BUF_SPACE(1);
                    buf[buf_pos++] = byte;
                }
            }
            }
            #undef ENSURE_BUF_SPACE
        }
done:

        /* Ensure we have enough space for padding */
        if (buf_pos + AV_INPUT_BUFFER_PADDING_SIZE > buf_size) {
            buf_size = buf_pos + AV_INPUT_BUFFER_PADDING_SIZE;
            buf = mjpeg_ioctx_realloc(s, buf_pos, buf_size);
            if (!buf)
                return AVERROR(ENOMEM);
            s->ioctx_buffer = buf;
            s->ioctx_buffer_size = buf_size;
        }

        memset(buf + buf_pos, 0, AV_INPUT_BUFFER_PADDING_SIZE);
        *data_ptr = buf;
        *data_size = buf_pos;

        return marker;
    }

    /* For other segments, read length field */
    len = avio_rb16(pb);
    if (len < 2)
        return AVERROR_INVALIDDATA;

    /* Buffer should contain length field (2 bytes) + data (len - 2 bytes) = len bytes total */
    needed_size = len;
    if (!s->ioctx_buffer || s->ioctx_buffer_size < needed_size) {
        mjpeg_free_ioctx_buffer(s);
        s->ioctx_buffer = mjpeg_ioctx_realloc(s, 0, needed_size + AV_INPUT_BUFFER_PADDING_SIZE);
        if (!s->ioctx_buffer)
            return AVERROR(ENOMEM);
        s->ioctx_buffer_size = needed_size;
    }

    /* Write length field */
    s->ioctx_buffer[0] = (len >> 8) & 0xFF;
    s->ioctx_buffer[1] = len & 0xFF;

    /* Read data part (len - 2 bytes) */
    ret = avio_read(pb, s->ioctx_buffer + 2, len - 2);
    if (ret < len - 2)
        return ret < 0 ? ret : AVERROR_EOF;

    memset(s->ioctx_buffer + needed_size, 0, AV_INPUT_BUFFER_PADDING_SIZE);
    *data_ptr = s->ioctx_buffer;
    *data_size = needed_size;

    return marker;
}

static int ff_mjpeg_receive_frame_swdec(AVCodecContext *avctx, AVFrame *frame)
{
    MJpegDecodeContext *s = avctx->priv_data;
    const uint8_t *buf_end, *buf_ptr;
    const uint8_t *buf_ptr_expected_min = 0;
    const uint8_t *unescaped_buf_ptr;
    int hshift, vshift;
    int unescaped_buf_size;
    int start_code;
    int i, index;
    int ret = 0;
    int is16bit;

    if (avctx->codec_id == AV_CODEC_ID_SMVJPEG && s->smv_next_frame > 0)
        return smv_process_frame(avctx, frame);

    av_dict_free(&s->exif_metadata);
    av_freep(&s->stereo3d);
    s->adobe_transform = -1;

    if (s->iccnum != 0)
        reset_icc_profile(s);

    ret = mjpeg_get_packet(avctx);
    if (ret < 0)
        return ret;

    /* Check if we need to read from AVIOContext */
    if (s->pkt->flags & AV_PKT_FLAG_IOCTX) {
        s->pb = (AVIOContext *)(*((uint32_t *)s->pkt->data));
        if (!s->pb)
            return AVERROR_INVALIDDATA;
    } else {
        s->pb = NULL;
    }

    /* Stream decode from pb if available */
    if (s->pb) {
        uint8_t *segment_data;
        int segment_size;

stream_loop:
        while (1) {
            start_code = mjpeg_read_segment_from_pb(s, &segment_data, &segment_size);
            if (start_code < 0) {
                if (start_code == AVERROR_EOF)
                    break;
                mjpeg_free_ioctx_buffer(s);
                return start_code;
            }

            if (!segment_data && segment_size == 0) {
                /* Marker without data (SOI, EOI, RSTn) */
                unescaped_buf_ptr = NULL;
                unescaped_buf_size = 0;
            } else {
                unescaped_buf_ptr = segment_data;
                unescaped_buf_size = segment_size;
            }

            if (unescaped_buf_size > INT_MAX / 8) {
                av_log(avctx, AV_LOG_ERROR,
                       "MJPEG segment 0x%x too big (%d), corrupt data?\n",
                       start_code, unescaped_buf_size);
                return AVERROR_INVALIDDATA;
            }

            if (unescaped_buf_ptr && unescaped_buf_size > 0) {
                ret = init_get_bits8(&s->gb, unescaped_buf_ptr, unescaped_buf_size);
                if (ret < 0) {
                    av_log(avctx, AV_LOG_ERROR, "invalid buffer\n");
                    goto fail;
                }
            }

            s->start_code = start_code;
            if (s->avctx->debug & FF_DEBUG_STARTCODE)
                av_log(avctx, AV_LOG_DEBUG, "startcode: %X\n", start_code);

            /* Process this marker segment - continue to the switch statement below */
            goto process_marker;
        }

        /* Reached EOF, check if we need to emulate EOI */
        if (s->got_picture && s->cur_scan) {
            av_log(avctx, AV_LOG_WARNING, "EOI missing, emulating\n");
            goto eoi_parser;
        }
        if (!s->got_picture) {
            av_log(avctx, AV_LOG_FATAL, "No JPEG data found in image\n");
            mjpeg_free_blocks(s);
            mjpeg_free_ioctx_buffer(s);
            return AVERROR_INVALIDDATA;
        }

        mjpeg_free_ioctx_buffer(s);
        return 0;
    }

    /* Original buffer-based decode path */
    buf_ptr = s->pkt->data;
    buf_end = s->pkt->data + s->pkt->size;

    while (buf_ptr < buf_end) {
        /* find start next marker */
        if (buf_ptr < buf_ptr_expected_min)
            buf_ptr = buf_ptr_expected_min;
        start_code = ff_mjpeg_find_marker(s, &buf_ptr, buf_end,
                                          &unescaped_buf_ptr,
                                          &unescaped_buf_size);
        /* EOF */
        if (start_code < 0) {
            break;
        } else if (unescaped_buf_size > INT_MAX / 8) {
            av_log(avctx, AV_LOG_ERROR,
                   "MJPEG packet 0x%x too big (%d/%d), corrupt data?\n",
                   start_code, unescaped_buf_size, s->pkt->size);
            return AVERROR_INVALIDDATA;
        }
        av_log(avctx, AV_LOG_DEBUG, "marker=%x avail_size_in_buf=%"PTRDIFF_SPECIFIER"\n",
               start_code, buf_end - buf_ptr);

        ret = init_get_bits8(&s->gb, unescaped_buf_ptr, unescaped_buf_size);

        if (ret < 0) {
            av_log(avctx, AV_LOG_ERROR, "invalid buffer\n");
            goto fail;
        }

        s->start_code = start_code;
        if (s->avctx->debug & FF_DEBUG_STARTCODE)
            av_log(avctx, AV_LOG_DEBUG, "startcode: %X\n", start_code);

process_marker:

        s->start_code = start_code;
        if (s->avctx->debug & FF_DEBUG_STARTCODE)
            av_log(avctx, AV_LOG_DEBUG, "startcode: %X\n", start_code);

        /* process markers */
        if (start_code >= RST0 && start_code <= RST7) {
            av_log(avctx, AV_LOG_DEBUG,
                   "restart marker: %d\n", start_code & 0x0f);
            /* APP fields */
        } else if (start_code >= APP0 && start_code <= APP15) {
            if ((ret = mjpeg_decode_app(s)) < 0)
                av_log(avctx, AV_LOG_ERROR, "unable to decode APP fields: %s\n",
                       av_err2str(ret));
            /* Comment */
        } else if (start_code == COM) {
            ret = mjpeg_decode_com(s);
            if (ret < 0)
                return ret;
        } else if (start_code == DQT) {
            ret = ff_mjpeg_decode_dqt(s);
            if (ret < 0)
                return ret;
        }

        ret = -1;

        if (!CONFIG_JPEGLS_DECODER &&
            (start_code == SOF48 || start_code == LSE)) {
            av_log(avctx, AV_LOG_ERROR, "JPEG-LS support not enabled.\n");
            return AVERROR(ENOSYS);
        }

        if (avctx->skip_frame == AVDISCARD_ALL) {
            switch(start_code) {
            case SOF0:
            case SOF1:
            case SOF2:
            case SOF3:
            case SOF48:
            case SOI:
            case SOS:
            case EOI:
                break;
            default:
                goto skip;
            }
        }

        switch (start_code) {
        case SOI:
            s->restart_interval = 0;
            s->restart_count    = 0;
            if (!s->pb) {
                s->raw_image_buffer      = buf_ptr;
                s->raw_image_buffer_size = buf_end - buf_ptr;
            }
            /* nothing to do on SOI */
            break;
        case DHT:
            if ((ret = ff_mjpeg_decode_dht(s)) < 0) {
                av_log(avctx, AV_LOG_ERROR, "huffman table decode error\n");
                goto fail;
            }
            break;
        case SOF0:
        case SOF1:
            if (start_code == SOF0)
                s->avctx->profile = FF_PROFILE_MJPEG_HUFFMAN_BASELINE_DCT;
            else
                s->avctx->profile = FF_PROFILE_MJPEG_HUFFMAN_EXTENDED_SEQUENTIAL_DCT;
            s->lossless    = 0;
            s->ls          = 0;
            s->progressive = 0;
            if ((ret = ff_mjpeg_decode_sof(s)) < 0)
                goto fail;
            break;
        case SOF2:
            s->avctx->profile = FF_PROFILE_MJPEG_HUFFMAN_PROGRESSIVE_DCT;
            s->lossless    = 0;
            s->ls          = 0;
            s->progressive = 1;
            if ((ret = ff_mjpeg_decode_sof(s)) < 0)
                goto fail;
            break;
        case SOF3:
            s->avctx->profile     = FF_PROFILE_MJPEG_HUFFMAN_LOSSLESS;
            s->avctx->properties |= FF_CODEC_PROPERTY_LOSSLESS;
            s->lossless    = 1;
            s->ls          = 0;
            s->progressive = 0;
            if ((ret = ff_mjpeg_decode_sof(s)) < 0)
                goto fail;
            break;
        case SOF48:
            s->avctx->profile     = FF_PROFILE_MJPEG_JPEG_LS;
            s->avctx->properties |= FF_CODEC_PROPERTY_LOSSLESS;
            s->lossless    = 1;
            s->ls          = 1;
            s->progressive = 0;
            if ((ret = ff_mjpeg_decode_sof(s)) < 0)
                goto fail;
            break;
        case LSE:
            if (!CONFIG_JPEGLS_DECODER ||
                (ret = ff_jpegls_decode_lse(s)) < 0)
                goto fail;
            break;
        case EOI:
eoi_parser:
            if (!avctx->hwaccel && avctx->skip_frame != AVDISCARD_ALL &&
                s->progressive && s->cur_scan && s->got_picture) {
#ifdef CONFIG_FFMPEG_LXF
                /* Only use NV12 path if output format is actually NV12 */
                if (s->avctx->lxf != NULL && (s->avctx->vdec_knobs & VDEC_KNOB_LXF)) {
                    ret = mjpeg_idct_scan_progressive_ac_lxf(s);
                    if (ret < 0) {
                        return ret;
                    }
                } else {
#endif
                    mjpeg_idct_scan_progressive_ac(s);
#ifdef CONFIG_FFMPEG_LXF
                }
#endif
            }
            s->cur_scan = 0;
            if (!s->got_picture) {
                av_log(avctx, AV_LOG_WARNING,
                       "Found EOI before any SOF, ignoring\n");
                break;
            }
            if (s->interlaced) {
                s->bottom_field ^= 1;
                /* if not bottom field, do not output image yet */
                if (s->bottom_field == !s->interlace_polarity)
                    break;
            }
            if (avctx->skip_frame == AVDISCARD_ALL) {
                s->got_picture = 0;
                ret = AVERROR(EAGAIN);
                goto the_end_no_picture;
            }
            if (s->avctx->hwaccel) {
                ret = s->avctx->hwaccel->end_frame(s->avctx);
                if (ret < 0)
                    return ret;

                av_freep(&s->hwaccel_picture_private);
            }
            if ((ret = av_frame_ref(frame, s->picture_ptr)) < 0)
                return ret;
            s->got_picture = 0;

            frame->pkt_dts = s->pkt->dts;

            if (!s->lossless && avctx->debug & FF_DEBUG_QP) {
                int qp = FFMAX3(s->qscale[0],
                                s->qscale[1],
                                s->qscale[2]);

                av_log(avctx, AV_LOG_DEBUG, "QP: %d\n", qp);
            }

            goto the_end;
        case SOS:
#ifndef __linux__
            taskYIELD();
#endif
            if (s->pb) {
                s->raw_scan_buffer      = unescaped_buf_ptr;
                s->raw_scan_buffer_size = unescaped_buf_size;
            } else if (s->avctx->hwaccel) {
                s->raw_scan_buffer      = buf_ptr;
                s->raw_scan_buffer_size = buf_end - buf_ptr;
            }

            s->cur_scan++;
            if (avctx->skip_frame == AVDISCARD_ALL) {
                skip_bits(&s->gb, get_bits_left(&s->gb));
                break;
            }

            if ((ret = ff_mjpeg_decode_sos(s, NULL, 0, NULL)) < 0 &&
                (avctx->err_recognition & AV_EF_EXPLODE))
                goto fail;

            if (ret < 0 && !s->pb) {
                buf_ptr_expected_min = buf_ptr + unescaped_buf_size;
            }

            /* If we've reached max_scan_times, stop loading more data and output result */
            //if (s->max_scan_times > 0 && s->cur_scan >= s->max_scan_times && s->got_picture) {
            //    /* Skip remaining data and go directly to EOI processing */
            //    goto eoi_parser;
            //}
            break;
        case DRI:
            if ((ret = mjpeg_decode_dri(s)) < 0)
                return ret;
            break;
        case SOF5:
        case SOF6:
        case SOF7:
        case SOF9:
        case SOF10:
        case SOF11:
        case SOF13:
        case SOF14:
        case SOF15:
        case JPG:
            av_log(avctx, AV_LOG_ERROR,
                   "mjpeg: unsupported coding type (%x)\n", start_code);
            break;
        }

skip:
        /* eof process start code */
        if (s->pb) {
            /* In streaming mode, go back to read next segment in the streaming loop */
            goto stream_loop;
        }
        if (start_code == SOS && !s->ls && !s->avctx->hwaccel &&
            s->avctx->codec_id != AV_CODEC_ID_THP) {
            buf_ptr = s->raw_scan_buffer;
            av_log(avctx, AV_LOG_DEBUG,
                   "marker parser used scan data up to next marker\n");
        } else {
            buf_ptr += (get_bits_count(&s->gb) + 7) / 8;
            av_log(avctx, AV_LOG_DEBUG,
                   "marker parser used %d bytes (%d bits)\n",
                   (get_bits_count(&s->gb) + 7) / 8, get_bits_count(&s->gb));
        }
    }
    if (s->got_picture && s->cur_scan) {
        av_log(avctx, AV_LOG_WARNING, "EOI missing, emulating\n");
        goto eoi_parser;
    }
    av_log(avctx, AV_LOG_FATAL, "No JPEG data found in image\n");
    mjpeg_free_blocks(s);
    return AVERROR_INVALIDDATA;
fail:
    mjpeg_free_blocks(s);
    if (s->pb)
        mjpeg_free_ioctx_buffer(s);
    s->got_picture = 0;
    return ret;
the_end:
    mjpeg_free_blocks(s);
    is16bit = av_pix_fmt_desc_get(s->avctx->pix_fmt)->comp[0].step > 1;

    if (AV_RB32(s->upscale_h) || AV_RB32(s->upscale_v)) {
        printf("s->upscale_h %d %d %d, s->upscale_v %d %d %d\n",
            s->upscale_h[0], s->upscale_h[1], s->upscale_h[2],
            s->upscale_v[0], s->upscale_v[1], s->upscale_v[2]);
    }

    if (AV_RB32(s->upscale_h) && (!(s->avctx->vdec_knobs & VDEC_KNOB_LXF) || s->avctx->lxf == NULL)) {
        int p;
        av_assert0(avctx->pix_fmt == AV_PIX_FMT_YUVJ444P ||
                   avctx->pix_fmt == AV_PIX_FMT_YUV444P  ||
                   avctx->pix_fmt == AV_PIX_FMT_YUVJ440P ||
                   avctx->pix_fmt == AV_PIX_FMT_YUV440P  ||
                   avctx->pix_fmt == AV_PIX_FMT_YUVA444P ||
                   avctx->pix_fmt == AV_PIX_FMT_YUVJ420P ||
                   avctx->pix_fmt == AV_PIX_FMT_YUV420P  ||
                   avctx->pix_fmt == AV_PIX_FMT_YUV420P16||
                   avctx->pix_fmt == AV_PIX_FMT_YUVA420P  ||
                   avctx->pix_fmt == AV_PIX_FMT_YUVA420P16||
                   avctx->pix_fmt == AV_PIX_FMT_GBRP     ||
                   avctx->pix_fmt == AV_PIX_FMT_GBRAP
                  );
        ret = av_pix_fmt_get_chroma_sub_sample(s->avctx->pix_fmt, &hshift, &vshift);
        if (ret)
            return ret;

        av_assert0(s->nb_components == av_pix_fmt_count_planes(s->picture_ptr->format));
        for (p = 0; p<s->nb_components; p++) {
            uint8_t *line = s->picture_ptr->data[p];
            int w = s->width;
            int h = s->height;
            if (!s->upscale_h[p])
                continue;
            if (p==1 || p==2) {
                w = AV_CEIL_RSHIFT(w, hshift);
                h = AV_CEIL_RSHIFT(h, vshift);
            }
            if (s->upscale_v[p] == 1)
                h = (h+1)>>1;
            av_assert0(w > 0);
            for (i = 0; i < h; i++) {
                if (s->upscale_h[p] == 1) {
                    if (is16bit) ((uint16_t*)line)[w - 1] = ((uint16_t*)line)[(w - 1) / 2];
                    else                      line[w - 1] = line[(w - 1) / 2];
                    for (index = w - 2; index > 0; index--) {
                        if (is16bit)
                            ((uint16_t*)line)[index] = (((uint16_t*)line)[index / 2] + ((uint16_t*)line)[(index + 1) / 2]) >> 1;
                        else
                            line[index] = (line[index / 2] + line[(index + 1) / 2]) >> 1;
                    }
                } else if (s->upscale_h[p] == 2) {
                    if (is16bit) {
                        ((uint16_t*)line)[w - 1] = ((uint16_t*)line)[(w - 1) / 3];
                        if (w > 1)
                            ((uint16_t*)line)[w - 2] = ((uint16_t*)line)[w - 1];
                    } else {
                        line[w - 1] = line[(w - 1) / 3];
                        if (w > 1)
                            line[w - 2] = line[w - 1];
                    }
                    for (index = w - 3; index > 0; index--) {
                        line[index] = (line[index / 3] + line[(index + 1) / 3] + line[(index + 2) / 3] + 1) / 3;
                    }
                }
                line += s->linesize[p];
            }
        }
    }
    if (AV_RB32(s->upscale_v) && (!(s->avctx->vdec_knobs & VDEC_KNOB_LXF) || s->avctx->lxf == NULL)) {
        int p;
        av_assert0(avctx->pix_fmt == AV_PIX_FMT_YUVJ444P ||
                   avctx->pix_fmt == AV_PIX_FMT_YUV444P  ||
                   avctx->pix_fmt == AV_PIX_FMT_YUVJ422P ||
                   avctx->pix_fmt == AV_PIX_FMT_YUV422P  ||
                   avctx->pix_fmt == AV_PIX_FMT_YUVJ420P ||
                   avctx->pix_fmt == AV_PIX_FMT_YUV420P  ||
                   avctx->pix_fmt == AV_PIX_FMT_YUV440P  ||
                   avctx->pix_fmt == AV_PIX_FMT_YUVJ440P ||
                   avctx->pix_fmt == AV_PIX_FMT_YUVA444P ||
                   avctx->pix_fmt == AV_PIX_FMT_YUVA420P  ||
                   avctx->pix_fmt == AV_PIX_FMT_YUVA420P16||
                   avctx->pix_fmt == AV_PIX_FMT_GBRP     ||
                   avctx->pix_fmt == AV_PIX_FMT_GBRAP
                   );
        ret = av_pix_fmt_get_chroma_sub_sample(s->avctx->pix_fmt, &hshift, &vshift);
        if (ret)
            return ret;

        av_assert0(s->nb_components == av_pix_fmt_count_planes(s->picture_ptr->format));
        for (p = 0; p < s->nb_components; p++) {
            uint8_t *dst;
            int w = s->width;
            int h = s->height;
            if (!s->upscale_v[p])
                continue;
            if (p==1 || p==2) {
                w = AV_CEIL_RSHIFT(w, hshift);
                h = AV_CEIL_RSHIFT(h, vshift);
            }
            dst = &((uint8_t *)s->picture_ptr->data[p])[(h - 1) * s->linesize[p]];
            for (i = h - 1; i; i--) {
                uint8_t *src1 = &((uint8_t *)s->picture_ptr->data[p])[i * s->upscale_v[p] / (s->upscale_v[p] + 1) * s->linesize[p]];
                uint8_t *src2 = &((uint8_t *)s->picture_ptr->data[p])[(i + 1) * s->upscale_v[p] / (s->upscale_v[p] + 1) * s->linesize[p]];
                if (s->upscale_v[p] != 2 && (src1 == src2 || i == h - 1)) {
                    memcpy(dst, src1, w);
                } else {
                    for (index = 0; index < w; index++)
                        dst[index] = (src1[index] + src2[index]) >> 1;
                }
                dst -= s->linesize[p];
            }
        }
    }
    if (s->flipped && !s->rgb) {
        int j;
        ret = av_pix_fmt_get_chroma_sub_sample(s->avctx->pix_fmt, &hshift, &vshift);
        if (ret)
            return ret;

        av_assert0(s->nb_components == av_pix_fmt_count_planes(s->picture_ptr->format));
        for (index=0; index<s->nb_components; index++) {
            uint8_t *dst = s->picture_ptr->data[index];
            int w = s->picture_ptr->width;
            int h = s->picture_ptr->height;
            if(index && index<3){
                w = AV_CEIL_RSHIFT(w, hshift);
                h = AV_CEIL_RSHIFT(h, vshift);
            }
            if(dst){
                uint8_t *dst2 = dst + s->picture_ptr->linesize[index]*(h-1);
                for (i=0; i<h/2; i++) {
                    for (j=0; j<w; j++)
                        FFSWAP(int, dst[j], dst2[j]);
                    dst  += s->picture_ptr->linesize[index];
                    dst2 -= s->picture_ptr->linesize[index];
                }
            }
        }
    }

    if (!(s->avctx->vdec_knobs & VDEC_KNOB_LXF) || s->avctx->lxf == NULL) {
        if (s->adobe_transform == 0 && s->avctx->pix_fmt == AV_PIX_FMT_GBRAP) {
            int w = s->picture_ptr->width;
            int h = s->picture_ptr->height;
            av_assert0(s->nb_components == 4);
            for (i=0; i<h; i++) {
                int j;
                uint8_t *dst[4];
                for (index=0; index<4; index++) {
                    dst[index] =   s->picture_ptr->data[index]
                                 + s->picture_ptr->linesize[index]*i;
                }
                for (j=0; j<w; j++) {
                    int k = dst[3][j];
                    int r = dst[0][j] * k;
                    int g = dst[1][j] * k;
                    int b = dst[2][j] * k;
                    dst[0][j] = g*257 >> 16;
                    dst[1][j] = b*257 >> 16;
                    dst[2][j] = r*257 >> 16;
                    dst[3][j] = 255;
                }
            }
        }
        if (s->adobe_transform == 2 && s->avctx->pix_fmt == AV_PIX_FMT_YUVA444P) {
            int w = s->picture_ptr->width;
            int h = s->picture_ptr->height;
            av_assert0(s->nb_components == 4);
            for (i=0; i<h; i++) {
                int j;
                uint8_t *dst[4];
                for (index=0; index<4; index++) {
                    dst[index] =   s->picture_ptr->data[index]
                                 + s->picture_ptr->linesize[index]*i;
                }
                for (j=0; j<w; j++) {
                    int k = dst[3][j];
                    int r = (255 - dst[0][j]) * k;
                    int g = (128 - dst[1][j]) * k;
                    int b = (128 - dst[2][j]) * k;
                    dst[0][j] = r*257 >> 16;
                    dst[1][j] = (g*257 >> 16) + 128;
                    dst[2][j] = (b*257 >> 16) + 128;
                    dst[3][j] = 255;
                }
            }
        }
    }

    if (s->stereo3d) {
        AVStereo3D *stereo = av_stereo3d_create_side_data(frame);
        if (stereo) {
            stereo->type  = s->stereo3d->type;
            stereo->flags = s->stereo3d->flags;
        }
        av_freep(&s->stereo3d);
    }

    if (s->iccnum != 0 && s->iccnum == s->iccread) {
        AVFrameSideData *sd;
        size_t offset = 0;
        int total_size = 0;
        int i;

        /* Sum size of all parts. */
        for (i = 0; i < s->iccnum; i++)
            total_size += s->iccentries[i].length;

        sd = av_frame_new_side_data(frame, AV_FRAME_DATA_ICC_PROFILE, total_size);
        if (!sd) {
            av_log(s->avctx, AV_LOG_ERROR, "Could not allocate frame side data\n");
            return AVERROR(ENOMEM);
        }

        /* Reassemble the parts, which are now in-order. */
        for (i = 0; i < s->iccnum; i++) {
            memcpy(sd->data + offset, s->iccentries[i].data, s->iccentries[i].length);
            offset += s->iccentries[i].length;
        }
    }

    av_dict_copy(&frame->metadata, s->exif_metadata, 0);
    av_dict_free(&s->exif_metadata);

    if (avctx->codec_id == AV_CODEC_ID_SMVJPEG) {
        ret = smv_process_frame(avctx, frame);
        if (ret < 0) {
            av_frame_unref(frame);
            return ret;
        }
    }
    if ((avctx->codec_tag == MKTAG('A', 'V', 'R', 'n') ||
         avctx->codec_tag == MKTAG('A', 'V', 'D', 'J')) &&
        avctx->coded_height > s->orig_height) {
        frame->height   = AV_CEIL_RSHIFT(avctx->coded_height, avctx->lowres);
        frame->crop_top = frame->height - avctx->height;
    }

    ret = 0;

the_end_no_picture:
    mjpeg_free_blocks(s);
    av_log(avctx, AV_LOG_DEBUG, "decode frame unused %"PTRDIFF_SPECIFIER" bytes\n",
           buf_end - buf_ptr);

    return ret;
}

static inline int get_line_offset(int n_h, int diff1, int diff2)
{
    int n;
    n = (n_h % 32);
    if ((n % 4) == 1) {
        n = n + 1;
    } else if ((n % 4) == 2) {
        n = n - 1;
    }
    return n * diff1 + (n_h / 32) * diff2;
}

#ifdef CONFIG_FFMPEG_LXF
static int lxf_tile16x32_scale_to_nv12(MJpegDecodeContext *s, int width, int height, void *ybuf, void *cbuf)
{
    int n_w, n_h;
    int linesize;

    int w_align8 = ROUNDUP(width, 8);
    int w_align16 = ROUNDUP(width, 16);
    int c_h_align2 = ROUNDUP(height, 2) / 2;//y use height, c use ROUNDUP(height, 2)/2.

    int w_blocks = w_align16 / 16;
    int diff1 = 16;//the offset of every line in a block line
    int diff2 = w_align16 * 32;//the offset of the block line

    uint8_t *y_start = ybuf;
    uint8_t *c_start = cbuf;
    AVCodecContext *avctx = s->avctx;

    Lxf *lxf = NULL;
    VFrameParam vfp = {0};
    const AVPixFmtDescriptor *desc;

    uint8_t *u, *v, *c_rd;
    uint32_t *y, *y_rd;

    avctx->pix_fmt = AV_PIX_FMT_YUV420P;//scan 16*32 to yuv420p directly
    desc = av_pix_fmt_desc_get(avctx->pix_fmt);
    avcodec_lxf_push_frame_param_simple2(s->avctx->lxf, s->avctx, AV_PIX_FMT_NV12, width, height, &vfp);
    lxf = lxf_ctx_create_yuv_blk_lxf(s->avctx->lxf,
        width, height, desc->log2_chroma_w, desc->log2_chroma_h,
        desc->nb_components, 0, &vfp.cropping, &vfp.viewport, s->avctx->lxf_knobs);
    avcodec_lxf_pop_frame_param(&vfp, s->avctx);
    if (!lxf) {
        av_log(s->avctx, AV_LOG_ERROR, "failed to create lxf context\n");
        return AVERROR(ENOMEM);
    }
    lxf_start_frame(lxf, vfp.coded_width, vfp.coded_height, s->picture->data, s->picture->linesize);

    for (n_h = 0; n_h < height; n_h++) {
        int line_offset = get_line_offset(n_h, diff1, diff2);
        lxf_start_block_row(lxf, 0, n_h, &y, &linesize);//y
        y_rd = (uint32_t *)(y_start + line_offset);
        for (n_w = 0; n_w < w_blocks - 1; n_w++) {
            y[0] = y_rd[0];
            y[1] = y_rd[1];
            y[2] = y_rd[2];
            y[3] = y_rd[3];
            y += 4;//+16, the width of each block.
            y_rd += 128;//+512bytes, the offset of two blocks
        }
        //lxf linesize is aligned to 8, but imgdec stride is aligned to 16.
        //if they are different, only copy 8 bytes per line of each block.
        if (w_align8 != w_align16) {
            y[0] = y_rd[0];
            y[1] = y_rd[1];
        } else {
            y[0] = y_rd[0];
            y[1] = y_rd[1];
            y[2] = y_rd[2];
            y[3] = y_rd[3];
        }
        lxf_end_block_row(lxf, 0, n_h);

        //lxf u or v stride is aligned to 8,
        //imgdec uv stride is aligned to 16, but for each u or v, the strid is aligned to 8.
        //so, do not need to handle like y.
        if (n_h < c_h_align2) {
            lxf_start_block_row(lxf, 1, n_h, &u, &linesize);//u
            lxf_start_block_row(lxf, 2, n_h, &v, &linesize);//v
            c_rd = c_start + line_offset;
            for (n_w = 0; n_w < w_blocks; n_w++) {
                for (int i = 0; i < 8; i++) {
                    *u = *c_rd; u++; c_rd++;
                    *v = *c_rd; v++; c_rd++;
                }
                c_rd += 496;
            }
            lxf_end_block_row(lxf, 1, n_h);
            lxf_end_block_row(lxf, 2, n_h);
        }
    }

    lxf_end_frame(lxf);
    lxf_free(&lxf);

    return 0;
}

static inline int img_check_slice_dec_status(void *mmz_hdl, struct imgdec_que *iq)
{
    int ret;
    void *vfb;
    struct mmz_vfb_info info = {0};
    ret = hudi_mmz_vbq_deque_nonblocking(mmz_hdl, iq->output_que, (hudi_mmz_vfb_t **)&vfb);
    if (ret == 0) {
        hudi_mmz_vfb_info(mmz_hdl, vfb, &info);
        hudi_mmz_vfb_unref(mmz_hdl, (struct hudi_mmz_vfb **)&vfb);
        printf("dec fail status:%lu\n", info.flags);
        if (info.flags == (uint32_t)IMGDEC_OB_FAIL) {
            return -1;
        }
    }

    return 0;
}

static int ff_mjpeg_receive_frame_hwdec(AVCodecContext *avctx, AVFrame *frame)
{
    MJpegDecodeContext *s = avctx->priv_data;
    int ret = 0;
    struct imgdec_que img_bq = {0};
    void *mmz_hdl = NULL;
    hudi_mmz_vfb_t *vfb = NULL;
    void *inbuf = NULL;
    void *ybuf = NULL;//mmap from kernel space
    void *cbuf = NULL;//mmap from kernel space
    int picture_size, remain_size, write_size;
    bool data_from_avioctx;
    struct mmz_vfb_info vfb_info = {0};
    AVIOContext *pb;
    void *ybuf2 = NULL;//alloc at user space
    void *cbuf2 = NULL;//alloc at user space
    int buf_length;

    s->got_picture = 0;

    ret = mjpeg_get_packet(avctx);
    if (ret < 0)
        return ret;

    picture_size = get_picture_size(s);
    if (picture_size <= 0) {
        return -1;
    }

    data_from_avioctx = (s->pkt->size == 4) ? true : false;
    if (data_from_avioctx) {
        pb = (AVIOContext *)(*((uint32_t *)s->pkt->data));
    }

    ret = mjpeg_hwdec_open(s);
    if (ret < 0) {
        return ret;
    }

    hudi_mmz_open(&mmz_hdl);
    if (!mmz_hdl) {
        ret = AVERROR(ENOMEM);
        goto end;
    }

    remain_size = picture_size;
    do {
        //get in buffer from buf que
        ret = mmz_get_buf(mmz_hdl, &vfb, (hudi_mmz_vbq_t *)s->img_bq.buf_que, &inbuf, NULL);
        if (ret != MMZ_VBQ_OK) {
            ret = AVERROR_HW_DEC_ERR;
            goto end;
        }
        //vPortCacheInvalidate(inbuf, HWDEC_BUF_SIZE);
        if (remain_size != picture_size) {
            if (img_check_slice_dec_status(mmz_hdl, &s->img_bq) != 0) {
                printf("slice dec err\n");
                mmz_release_buf(mmz_hdl, &vfb, &inbuf, NULL);
                ret = AVERROR_HW_DEC_ERR;
                goto end;
            }
        }

        //write buffer
        write_size = (remain_size > s->hw_buf_length) ? s->hw_buf_length : remain_size;
        if (data_from_avioctx) {
            ret = avio_read(pb, inbuf, write_size);
            if (ret < 0) {
                mmz_release_buf(mmz_hdl, &vfb, &inbuf, NULL);
                goto end;
            }
        } else {
            memcpy(inbuf, s->pkt->data + picture_size - remain_size, write_size);
        }
        remain_size -= write_size;

#ifdef __linux__
        memset(inbuf + write_size, 0, 32 * 1024);
#else
        vPortCacheFlush(inbuf, write_size);
#endif
        //eos set
        if (remain_size == 0) {
            vfb_info.flags = IMGDEC_IB_EOS;
        } else {
            vfb_info.flags = IMGDEC_IB_DEFAULT;
        }
        hudi_mmz_vfb_set_info(mmz_hdl, vfb, &vfb_info);

        //send buffer to decoder
        hudi_mmz_vbq_enque_nonblocking(mmz_hdl, (hudi_mmz_vbq_t *)s->img_bq.input_que, vfb);
        mmz_release_buf(mmz_hdl, &vfb, &inbuf, NULL);

        if (vfb_info.flags == IMGDEC_IB_EOS) {
            break;
        }

        if (avctx->skip_frame == AVDISCARD_ALL) {
            goto end;
        }

        av_usleep(1000);
    } while (1);

    //get out buffer from decoder
    ret = hudi_mmz_vbq_deque(mmz_hdl, s->img_bq.output_que, 1000, &vfb);
    if (ret != MMZ_VBP_OK) {
        ret = AVERROR_HW_DEC_ERR;
        goto end;
    }

    //get info from decoder
    ret = hudi_mmz_vfb_info(mmz_hdl, vfb, &vfb_info);
    if (ret != MMZ_VBP_OK || vfb_info.flags == IMGDEC_OB_FAIL) {
        ret = AVERROR_HW_DEC_ERR;
        printf(">>>%s, %d\n",__func__,__LINE__);
        goto end;
    }
    av_log(avctx, AV_LOG_INFO, "vfb_info.width %d, vfb_info.height %d, dis_type %d\n",
        vfb_info.width, vfb_info.height, s->avctx->dis_type);

    /* Direct DE (NV16): bandwidth limit (see decheck_mjpeg_nv16_direct_ok) */
    if ((avctx->vdec_knobs & VDEC_KNOB_NO_APP_BUF) &&
        decheck_mjpeg_nv16_direct_ok(avctx, vfb_info.width, vfb_info.height)) {
        av_log(avctx, AV_LOG_INFO, "direct DE show\n");
        //get show buffer
        av_frame_unref(s->picture_ptr);
        avctx->pix_fmt = AV_PIX_FMT_NV16;
        if (ff_get_buffer(s->avctx, s->picture_ptr, AV_GET_BUFFER_FLAG_REF | VDEC_KNOB_NO_APP_BUF) < 0) {
            ret = AVERROR(ENOMEM);
            goto end;
        }
        s->picture_ptr->hcbuf = av_mmz_frame_buffer_create2(vfb);
        hudi_mmz_vfb_ref(mmz_hdl, vfb);
    } else {
        av_log(avctx, AV_LOG_INFO, "lxf scale show\n");
        if (avctx->vdec_knobs & VDEC_KNOB_NO_APP_BUF) {
            s->avctx->lxf_knobs &= ~LXF_KNOB_TRANSPOSE;
            s->avctx->lxf_knobs &= ~LXF_KNOB_FLIP_H;
            s->avctx->lxf_knobs &= ~LXF_KNOB_FLIP_V;
        }
#ifdef __linux__
        ybuf2 = av_malloc(vfb_info.size_y);
        cbuf2 = av_malloc(vfb_info.size_c);
        if (!ybuf2 || !cbuf2) {
            ret = AVERROR_HW_DEC_ERR;
            goto end;
        }

        ret = hudi_mmz_vfb_read(mmz_hdl, vfb, ybuf2, cbuf2);
        if (ret != MMZ_VBP_OK) {
            printf("MMZ_VFB_READ err\n");
            ret = AVERROR_HW_DEC_ERR;
            goto end;
        }
#else
        ret = hudi_mmz_vfb_mmap(mmz_hdl, vfb, 0, (uint8_t **)&ybuf, &buf_length);
        if (ret != MMZ_VBP_OK) {
            ret = AVERROR_HW_DEC_ERR;
            goto end;
        }

        ret = hudi_mmz_vfb_mmap(mmz_hdl, vfb, 1, (uint8_t **)&cbuf, &buf_length);
        if (ret != MMZ_VBP_OK) {
            ret = AVERROR_HW_DEC_ERR;
            goto end;
        }
#ifdef CONFIG_DRV_AMPRPC_MASTER
        vPortCacheInvalidate(ybuf, buf_length * vfb_info.height);
        vPortCacheInvalidate(cbuf, buf_length * ((vfb_info.height + 1) / 2));
#endif
#endif

        //get show buffer
        av_frame_unref(s->picture_ptr);
        if (ff_get_buffer_lxf(s->avctx, s->picture_ptr, AV_GET_BUFFER_FLAG_REF | VDEC_KNOB_LXF) < 0) {
            ret = AVERROR(ENOMEM);
            goto end;
        }

        av_log(avctx, AV_LOG_INFO, "coded %d, %d, render %d, %d\n", vfb_info.width, vfb_info.height, avctx->render_width, avctx->render_height);
        //scale pic from out buffer to show buffer
        ret = lxf_tile16x32_scale_to_nv12(s, vfb_info.width, vfb_info.height,
            ybuf ? ybuf : ybuf2, cbuf ? cbuf : cbuf2);
        if (ret < 0) {
            goto end;
        }
        avctx->pix_fmt = AV_PIX_FMT_NV12;
        av_log(avctx, AV_LOG_INFO, "lxf done\n");
    }

    //ref show buffer to frame
    if ((ret = av_frame_ref(frame, s->picture_ptr)) < 0) {
        goto end;
    }

    //set frame properties
    frame->pkt_dts = s->pkt->dts;
    if (avctx->pix_fmt == AV_PIX_FMT_NV16) {
        frame->format = AV_PIX_FMT_NV16;
        /* ff_get_buffer uses avctx width/coded_width (incl. lowres); HW buffer is vfb size */
        frame->width  = vfb_info.width;
        frame->height = vfb_info.height;
        s->picture_ptr->width  = vfb_info.width;
        s->picture_ptr->height = vfb_info.height;
    } else {
        frame->format = AV_PIX_FMT_NV12;
    }
    if (avctx->pix_fmt == AV_PIX_FMT_NV16) {
        s->width  = vfb_info.width;
        s->height = vfb_info.height;
    } else if (avctx->render_width > 0 && avctx->render_height > 0) {
        s->width  = avctx->render_width;
        s->height = avctx->render_height;
    } else {
        s->width  = avctx->coded_width;
        s->height = avctx->coded_height;
    }
    s->picture_ptr->pict_type = AV_PICTURE_TYPE_I;
    s->picture_ptr->key_frame = 1;
    s->got_picture = 1;

end:
    //release resources
    if (vfb) {
        if (inbuf) {
            hudi_mmz_vfb_munmap(mmz_hdl, vfb, 0, inbuf);
        }
        if (ybuf) {
            hudi_mmz_vfb_munmap(mmz_hdl, vfb, 0, ybuf);
        }
        if (cbuf) {
            hudi_mmz_vfb_munmap(mmz_hdl, vfb, 0, cbuf);
        }
        hudi_mmz_vfb_unref(mmz_hdl, (struct hudi_mmz_vfb **)&vfb);
    }

    if (ybuf2) {
        av_free(ybuf2);
    }

    if (cbuf2) {
        av_free(cbuf2);
    }

    if (mmz_hdl) {
        hudi_mmz_close(mmz_hdl);
    }

    if (ret < 0) {
        mjpeg_hwdec_close(s);
    }

    return ret;
}
#endif

av_cold int ff_mjpeg_receive_frame(AVCodecContext *avctx, AVFrame *frame)
{
#ifdef CONFIG_FFMPEG_LXF
    if (avctx->pic_hw_support && avctx->vdec_knobs & VDEC_KNOB_LXF) {
        return ff_mjpeg_receive_frame_hwdec(avctx, frame);
    } else {
#endif
        return ff_mjpeg_receive_frame_swdec(avctx, frame);
#ifdef CONFIG_FFMPEG_LXF
    }
#endif
}

/* mxpeg may call the following function (with a blank MJpegDecodeContext)
 * even without having called ff_mjpeg_decode_init(). */
av_cold int ff_mjpeg_decode_end(AVCodecContext *avctx)
{
    MJpegDecodeContext *s = avctx->priv_data;
    int i, j;

    if (s->interlaced && s->bottom_field == !s->interlace_polarity && s->got_picture && !avctx->frame_number) {
        av_log(avctx, AV_LOG_INFO, "Single field\n");
    }

    if (s->picture) {
        av_frame_free(&s->picture);
        s->picture_ptr = NULL;
    } else if (s->picture_ptr)
        av_frame_unref(s->picture_ptr);

    av_packet_free(&s->pkt);

    av_frame_free(&s->smv_frame);

    av_freep(&s->buffer);
    av_freep(&s->stereo3d);
    av_freep(&s->ljpeg_buffer);
    s->ljpeg_buffer_size = 0;
    mjpeg_free_ioctx_buffer(s);
    s->pb = NULL;

    for (i = 0; i < 3; i++) {
        for (j = 0; j < 4; j++)
            ff_free_vlc(&s->vlcs[i][j]);
    }

    mjpeg_free_blocks(s);

    av_dict_free(&s->exif_metadata);

    reset_icc_profile(s);

    av_freep(&s->hwaccel_picture_private);

    for (i = 0; i < MAX_COMPONENTS; i++) {
        av_freep(&s->tmp_blocks[i]);
        s->tmp_linesize[i] = 0;
    }

    mjpeg_hwdec_close(s);

    return 0;
}

static void decode_flush(AVCodecContext *avctx)
{
    MJpegDecodeContext *s = avctx->priv_data;
    int i;

    s->got_picture = 0;

    s->smv_next_frame = 0;
    av_frame_unref(s->smv_frame);

#ifdef CONFIG_FFMPEG_LXF
    for (i = 0; i < MAX_COMPONENTS; i++) {
        av_freep(&s->tmp_blocks[i]);
        s->tmp_linesize[i] = 0;
    }
#endif
}

#if CONFIG_MJPEG_DECODER
#define OFFSET(x) offsetof(MJpegDecodeContext, x)
#define VD AV_OPT_FLAG_VIDEO_PARAM | AV_OPT_FLAG_DECODING_PARAM
static const AVOption options[] = {
    { "extern_huff", "Use external huffman table.",
      OFFSET(extern_huff), AV_OPT_TYPE_BOOL, { .i64 = 0 }, 0, 1, VD },
    { NULL },
};

static const AVClass mjpegdec_class = {
    .class_name = "MJPEG decoder",
    .item_name  = av_default_item_name,
    .option     = options,
    .version    = LIBAVUTIL_VERSION_INT,
};

AVCodec ff_mjpeg_decoder = {
    .name           = "mjpeg",
    .long_name      = NULL_IF_CONFIG_SMALL("MJPEG (Motion JPEG)"),
    .type           = AVMEDIA_TYPE_VIDEO,
    .id             = AV_CODEC_ID_MJPEG,
    .priv_data_size = sizeof(MJpegDecodeContext),
    .init           = ff_mjpeg_decode_init,
    .close          = ff_mjpeg_decode_end,
    .receive_frame  = ff_mjpeg_receive_frame,
    .flush          = decode_flush,
    .capabilities   = AV_CODEC_CAP_DR1,
    .max_lowres     = 3,
    .priv_class     = &mjpegdec_class,
    .profiles       = NULL_IF_CONFIG_SMALL(ff_mjpeg_profiles),
    .caps_internal  = FF_CODEC_CAP_INIT_THREADSAFE | FF_CODEC_CAP_INIT_CLEANUP |
                      FF_CODEC_CAP_SKIP_FRAME_FILL_PARAM | FF_CODEC_CAP_SETS_PKT_DTS,
    .hw_configs     = (const AVCodecHWConfigInternal *const []) {
#if CONFIG_MJPEG_NVDEC_HWACCEL
                        HWACCEL_NVDEC(mjpeg),
#endif
#if CONFIG_MJPEG_VAAPI_HWACCEL
                        HWACCEL_VAAPI(mjpeg),
#endif
                        NULL
                    },
};
#endif
#if CONFIG_THP_DECODER
AVCodec ff_thp_decoder = {
    .name           = "thp",
    .long_name      = NULL_IF_CONFIG_SMALL("Nintendo Gamecube THP video"),
    .type           = AVMEDIA_TYPE_VIDEO,
    .id             = AV_CODEC_ID_THP,
    .priv_data_size = sizeof(MJpegDecodeContext),
    .init           = ff_mjpeg_decode_init,
    .close          = ff_mjpeg_decode_end,
    .receive_frame  = ff_mjpeg_receive_frame,
    .flush          = decode_flush,
    .capabilities   = AV_CODEC_CAP_DR1,
    .max_lowres     = 3,
    .caps_internal  = FF_CODEC_CAP_INIT_THREADSAFE | FF_CODEC_CAP_INIT_CLEANUP |
                      FF_CODEC_CAP_SETS_PKT_DTS,
};
#endif

#if CONFIG_SMVJPEG_DECODER
AVCodec ff_smvjpeg_decoder = {
    .name           = "smvjpeg",
    .long_name      = NULL_IF_CONFIG_SMALL("SMV JPEG"),
    .type           = AVMEDIA_TYPE_VIDEO,
    .id             = AV_CODEC_ID_SMVJPEG,
    .priv_data_size = sizeof(MJpegDecodeContext),
    .init           = ff_mjpeg_decode_init,
    .close          = ff_mjpeg_decode_end,
    .receive_frame  = ff_mjpeg_receive_frame,
    .flush          = decode_flush,
    .capabilities   = AV_CODEC_CAP_DR1,
    .caps_internal  = FF_CODEC_CAP_INIT_THREADSAFE | FF_CODEC_CAP_EXPORTS_CROPPING |
                      FF_CODEC_CAP_SETS_PKT_DTS | FF_CODEC_CAP_INIT_CLEANUP,
};
#endif
