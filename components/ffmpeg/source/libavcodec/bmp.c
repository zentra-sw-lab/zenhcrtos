/*
 * BMP image format decoder
 * Copyright (c) 2005 Mans Rullgard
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

#include <inttypes.h>

#include "avcodec.h"
#include "bytestream.h"
#include "bmp.h"
#include "internal.h"
#include "decode.h"
#include "libavcodec/sei.h"
#include "libavutil/frame.h"
#include "msrledec.h"
#include "libavutil/imgutils.h"
#ifdef CONFIG_FFMPEG_LXF
#include "local_xform.h"
#endif
#include "libavformat/avio.h"

typedef struct BMPDecContext {
    int width, height;
    int cur_w, cur_h;
    int dsize;
    unsigned int fsize, hsize ,ihsize;
    unsigned int depth;
    BiCompression comp;
    uint32_t rgb[3];
    uint32_t alpha;
    GetByteContext gb;

    uint32_t palette[256];
    uint8_t *rowdata;
    int rowsize;
    int y;

    uint8_t *buf_ptr;
    uint8_t *tmp_data;
    int input_datasize;
    int rgb_size;
    int remain_size;
    int push_rgb_size;
    int last_buf_size;

    AVCodecContext *avctx;
#ifdef CONFIG_FFMPEG_LXF
    Lxf *lxf;
#endif
    uint8_t *ref_row;
    uint8_t *dec_row;
    int ref_row_size;
    int dec_row_size;
#ifdef CONFIG_FFMPEG_LXF
    VFrameParam vfp;
#endif
} BMPDecContext;

#ifdef CONFIG_FFMPEG_LXF
static void bmp_lxf_handle_row_noninterlaced(BMPDecContext *s)
{
    lxf_feed_row(s->lxf, s->y, s->dec_row);
    FFSWAP(uint8_t*, s->dec_row, s->ref_row);
    s->y++;
    if (s->y == s->cur_h)
        lxf_end_frame(s->lxf);
}
#endif

static int bmp_handle_row_noninterlaced(BMPDecContext *s, AVFrame *p)
{
    AVCodecContext *avctx = s->avctx;
    uint8_t *ptr;
    int linesize = p->linesize[0];

#ifdef CONFIG_FFMPEG_LXF
    int use_lxf = (avctx->vdec_knobs & VDEC_KNOB_LXF) && avctx->lxf && s->lxf;

    if (use_lxf) {
        if (s->y >= s->cur_h)
            return -1;
        lxf_feed_row(s->lxf, s->y, s->dec_row);
        FFSWAP(uint8_t*, s->dec_row, s->ref_row);
        s->y++;
        if (s->y == s->cur_h)
            lxf_end_frame(s->lxf);
        return 0;
    }
#endif
    /* Non-LXF/direct BGRA mode: directly write to p->data[0] */

    /* Check boundary to prevent buffer overflow */
    if (s->y >= s->cur_h)
        return -1;

    if (s->height > 0) {
        /* bottom-up: start from last row */
        ptr = p->data[0] + (s->cur_h - 1 - s->y) * linesize;
    } else {
        /* top-down: start from first row */
        ptr = p->data[0] + s->y * linesize;
    }

    memcpy(ptr, s->dec_row, s->rowsize);
    s->y++;
    return 0;
}

static av_cold int bmp_dec_end(AVCodecContext *avctx)
{
    BMPDecContext *s = avctx->priv_data;
    if (s->ref_row)
        av_freep(&s->ref_row);
    if (s->dec_row)
        av_freep(&s->dec_row);
#ifdef CONFIG_FFMPEG_LXF
    if (s->lxf)
        lxf_free(&s->lxf);
#endif
    if (s->tmp_data)
        av_freep(&s->tmp_data);
    if (s->rowdata)
        av_freep(&s->rowdata);
    return 0;
}

#ifdef CONFIG_FFMPEG_LXF
static int bmp_lxf_init(BMPDecContext *s, AVFrame *p)
{
    AVCodecContext *avctx = s->avctx;
    int ret;
    const AVPixFmtDescriptor *desc;
    int bits_per_pixel;
    int direct_bgra;
    uint32_t orig_lxf_knobs = avctx->lxf_knobs;

    /* Check if LXF is available and enabled */
    if (!(avctx->vdec_knobs & VDEC_KNOB_LXF) || !avctx->lxf) {
        return 0;  /* LXF not available, return success to use non-LXF path */
    }

    s->cur_w = FFABS(s->width);
    s->cur_h = FFABS(s->height);
    s->rowsize = ((avctx->width * s->depth + 31) / 8) & ~3; //(s->cur_w * s->depth + 7) >> 3;
    if (avctx->pix_fmt == AV_PIX_FMT_PAL8) {
        if (s->depth == 1)
            s->rowsize <<= 3;
        if (s->depth == 4)
            s->rowsize <<= 1;
    }

    if (s->height > 0) {
        avctx->lxf_knobs = lxf_flip_vertical(avctx->lxf_knobs);
        if (avctx->lxf_knobs & LXF_KNOB_TRANSPOSE) {
            avctx->lxf_knobs = lxf_flip_vertical(avctx->lxf_knobs);
            avctx->lxf_knobs = lxf_flip_horizontal(avctx->lxf_knobs);
        }
    }

    if (!s->tmp_data)
        s->tmp_data = av_mallocz(s->rowsize);

    desc = av_pix_fmt_desc_get(avctx->pix_fmt);
    bits_per_pixel = av_get_bits_per_pixel(desc);
    avcodec_lxf_push_frame_param(avctx->lxf, avctx, &s->vfp);
    direct_bgra = (s->vfp.pix_fmt == AV_PIX_FMT_BGRA) &&
                  (s->depth == 32) &&
                  (orig_lxf_knobs & LXF_KNOB_OUT_BGRA) &&
                  !(orig_lxf_knobs & (LXF_KNOB_TRANSPOSE | LXF_KNOB_FLIP_H | LXF_KNOB_FLIP_V)) &&
                  avctx->render_width == FFALIGN(s->cur_w, 2) &&
                  avctx->render_height == FFALIGN(s->cur_h, 2);
    if (s->lxf)
        lxf_free(&s->lxf);

    if (direct_bgra) {
        ret = ff_get_buffer(avctx, p, VDEC_KNOB_LXF | VDEC_KNOB_LXF_OUT_BGRA);
        avcodec_lxf_pop_frame_param(&s->vfp, avctx);
        avctx->lxf_knobs = orig_lxf_knobs;
        if (ret < 0)
            return ret;

        p->format = s->vfp.pix_fmt;
        p->width = s->cur_w;
        p->height = s->cur_h;
        p->linesize[0] = s->cur_w * 4;
        if (!s->dec_row)
            av_fast_padded_mallocz(&s->dec_row, &s->dec_row_size, s->rowsize);
        if (!s->dec_row)
            return AVERROR(ENOMEM);
        return 0;
    }

    s->lxf = lxf_ctx_create_raster_lxf2(avctx->lxf, s->vfp.pix_fmt,
            desc->nb_components, bits_per_pixel, !!(desc->flags & AV_PIX_FMT_FLAG_PAL),
            s->vfp.width, s->vfp.height, &s->vfp.cropping, &s->vfp.viewport, s->avctx->lxf_knobs);
    if (!s->lxf)
        return AVERROR(ENOMEM);
    if ((ret = ff_get_buffer(avctx, p, VDEC_KNOB_LXF |
            ((avctx->lxf_knobs & LXF_KNOB_OUT_BGRA) ?
             VDEC_KNOB_LXF_OUT_BGRA : 0))) < 0)
        return ret;
    avcodec_lxf_pop_frame_param(&s->vfp, avctx);

    if (!s->ref_row)
        av_fast_padded_mallocz(&s->ref_row, &s->ref_row_size, s->rowsize);
    if (!s->ref_row)
        return AVERROR(ENOMEM);
    if (!s->dec_row)
        av_fast_padded_mallocz(&s->dec_row, &s->dec_row_size, s->rowsize);
    if (!s->dec_row)
        return AVERROR(ENOMEM);

    lxf_start_frame(s->lxf, avctx->render_width, avctx->render_height, p->data, p->linesize);
    return 0;
}
#endif

static int avcodec_decode_bmp_frame_internal(AVCodecContext *avctx,
                            void *data, int *got_frame,
                            AVPacket *avpkt)
{
    int i, j, ret, rowsize;
    const uint8_t *buf  = avpkt->data;
    int buf_size        = avpkt->size;
    BMPDecContext *s    = avctx->priv_data;
    AVFrame *p          = data;
    const uint8_t *buf0 = buf;

    if (avpkt->pos <= 0) {
        s->input_datasize = 0;
        s->rgb_size = 0;
        s->remain_size = 0;
        s->push_rgb_size = 0;
        s->last_buf_size = 0;
        s->y = 0;
        s->avctx = avctx;
        if (buf_size < 14) {
            av_log(avctx, AV_LOG_ERROR, "buf size too small (%d)\n", buf_size);
            return AVERROR_INVALIDDATA;
        }

        if (bytestream_get_byte(&buf) != 'B' ||
            bytestream_get_byte(&buf) != 'M') {
            av_log(avctx, AV_LOG_ERROR, "bad magic number\n");
            return AVERROR_PATCHWELCOME;
        }

        s->fsize = bytestream_get_le32(&buf);

        buf += 2; /* reserved1 */
        buf += 2; /* reserved2 */

        s->hsize  = bytestream_get_le32(&buf); /* header size */
        s->ihsize = bytestream_get_le32(&buf); /* more header size */
        if (s->ihsize + 14LL > s->hsize) {
            av_log(avctx, AV_LOG_ERROR, "invalid header size %u\n", s->hsize);
            return AVERROR_PATCHWELCOME;
        }

        /* sometimes file size is set to some headers size, set a real size in that case */
        if (s->fsize == 14 || s->fsize == s->ihsize + 14)
            s->fsize = buf_size - 2;

        if (s->fsize <= s->hsize) {
            av_log(avctx, AV_LOG_ERROR,
                "Declared file size is less than header size (%u < %u)\n",
                s->fsize, s->hsize);
            return AVERROR_PATCHWELCOME;
        }

        switch (s->ihsize) {
        case  40: // windib
        case  56: // windib v3
        case  64: // OS/2 v2
        case 108: // windib v4
        case 124: // windib v5
            s->width  = bytestream_get_le32(&buf);
            s->height = bytestream_get_le32(&buf);
            break;
        case  12: // OS/2 v1
            s->width  = bytestream_get_le16(&buf);
            s->height = bytestream_get_le16(&buf);
            break;
        default:
            avpriv_report_missing_feature(avctx, "Information header size %u",
                                        s->ihsize);
            return AVERROR_PATCHWELCOME;
        }

        /* planes */
        if (bytestream_get_le16(&buf) != 1) {
            av_log(avctx, AV_LOG_ERROR, "invalid BMP header\n");
            return AVERROR_PATCHWELCOME;
        }

        s->depth = bytestream_get_le16(&buf);

        if (s->ihsize >= 40)
            s->comp = bytestream_get_le32(&buf);
        else
            s->comp = BMP_RGB;

        if (s->comp != BMP_RGB && s->comp != BMP_BITFIELDS && s->comp != BMP_RLE4 &&
            s->comp != BMP_RLE8) {
            av_log(avctx, AV_LOG_ERROR, "BMP coding %d not supported\n", s->comp);
            return AVERROR_PATCHWELCOME;
        }

        if (s->comp == BMP_BITFIELDS) {
            buf += 20;
            s->rgb[0] = bytestream_get_le32(&buf);
            s->rgb[1] = bytestream_get_le32(&buf);
            s->rgb[2] = bytestream_get_le32(&buf);
            if (s->ihsize > 40)
            s->alpha = bytestream_get_le32(&buf);
        }

        ret = ff_set_dimensions(avctx, s->width, s->height > 0 ? s->height : -(unsigned)s->height);
        if (ret < 0) {
            av_log(avctx, AV_LOG_ERROR, "Failed to set dimensions %d %d\n", s->width, s->height);
            return AVERROR_PATCHWELCOME;
        }

        avctx->pix_fmt = AV_PIX_FMT_NONE;

        switch (s->depth) {
        case 32:
            if (s->comp == BMP_BITFIELDS) {
                if (s->rgb[0] == 0xFF000000 && s->rgb[1] == 0x00FF0000 && s->rgb[2] == 0x0000FF00)
                    avctx->pix_fmt = s->alpha ? AV_PIX_FMT_ABGR : AV_PIX_FMT_0BGR;
                else if (s->rgb[0] == 0x00FF0000 && s->rgb[1] == 0x0000FF00 && s->rgb[2] == 0x000000FF)
                    avctx->pix_fmt = s->alpha ? AV_PIX_FMT_BGRA : AV_PIX_FMT_BGR0;
                else if (s->rgb[0] == 0x0000FF00 && s->rgb[1] == 0x00FF0000 && s->rgb[2] == 0xFF000000)
                    avctx->pix_fmt = s->alpha ? AV_PIX_FMT_ARGB : AV_PIX_FMT_0RGB;
                else if (s->rgb[0] == 0x000000FF && s->rgb[1] == 0x0000FF00 && s->rgb[2] == 0x00FF0000)
                    avctx->pix_fmt = s->alpha ? AV_PIX_FMT_RGBA : AV_PIX_FMT_RGB0;
                else {
                    av_log(avctx, AV_LOG_ERROR, "Unknown bitfields "
                        "%0"PRIX32" %0"PRIX32" %0"PRIX32"\n", s->rgb[0], s->rgb[1], s->rgb[2]);
                    return AVERROR_PATCHWELCOME;
                }
            } else {
                avctx->pix_fmt = AV_PIX_FMT_BGR0;
                if (s->ihsize == 128)
                    avctx->pix_fmt = AV_PIX_FMT_BGRA;
            }
            break;
        case 24:
            avctx->pix_fmt = AV_PIX_FMT_BGR24;
            break;
        case 16:
            if (s->comp == BMP_RGB)
                avctx->pix_fmt = AV_PIX_FMT_RGB555;
            else if (s->comp == BMP_BITFIELDS) {
                if (s->rgb[0] == 0xF800 && s->rgb[1] == 0x07E0 && s->rgb[2] == 0x001F)
                    avctx->pix_fmt = AV_PIX_FMT_RGB565;
                else if (s->rgb[0] == 0x7C00 && s->rgb[1] == 0x03E0 && s->rgb[2] == 0x001F)
                    avctx->pix_fmt = AV_PIX_FMT_RGB555;
                else if (s->rgb[0] == 0x0F00 && s->rgb[1] == 0x00F0 && s->rgb[2] == 0x000F)
                    avctx->pix_fmt = AV_PIX_FMT_RGB444;
                else {
                    av_log(avctx, AV_LOG_ERROR,
                            "Unknown bitfields %0"PRIX32" %0"PRIX32" %0"PRIX32"\n",
                            s->rgb[0], s->rgb[1], s->rgb[2]);
                    return AVERROR_PATCHWELCOME;
                }
            }
            break;
        case 8:
            if (s->hsize - s->ihsize - 14 > 0)
                avctx->pix_fmt = AV_PIX_FMT_PAL8;
            else
                avctx->pix_fmt = AV_PIX_FMT_GRAY8;
            break;
        case 1:
        case 4:
            if (s->hsize - s->ihsize - 14 > 0) {
                avctx->pix_fmt = AV_PIX_FMT_PAL8;
            } else {
                av_log(avctx, AV_LOG_ERROR, "Unknown palette for %u-colour BMP\n",
                    1 << s->depth);
                return AVERROR_PATCHWELCOME;
            }
            break;
        default:
            av_log(avctx, AV_LOG_ERROR, "depth %u not supported\n", s->depth);
            return AVERROR_PATCHWELCOME;
        }

        if (avctx->pix_fmt == AV_PIX_FMT_NONE) {
            av_log(avctx, AV_LOG_ERROR, "unsupported pixel format\n");
            return AVERROR_INVALIDDATA;
        }

        buf   = buf0 + s->hsize;
        s->dsize = buf_size - s->hsize;

        if (s->comp == BMP_RLE4 || s->comp == BMP_RLE8) {
            if ((ret = ff_get_buffer(avctx, p, 0)) < 0)
                return AVERROR(ENOMEM);
            s->input_datasize = buf_size;
        } else {
            /* Calculate rowsize for both LXF and non-LXF modes */
            s->cur_w = FFABS(s->width);
            s->cur_h = FFABS(s->height);
            s->rowsize = ((avctx->width * s->depth + 31) / 8) & ~3;
            if (avctx->pix_fmt == AV_PIX_FMT_PAL8) {
                if (s->depth == 1)
                    s->rowsize <<= 3;
                if (s->depth == 4)
                    s->rowsize <<= 1;
            }

#ifdef CONFIG_FFMPEG_LXF
            if ((avctx->vdec_knobs & VDEC_KNOB_LXF) && avctx->lxf) {
                ret = bmp_lxf_init(s, p);
                if (ret < 0) {
                    return ret;
                }
            } else {
#endif
                /* Non-LXF mode: directly allocate buffer */
                if ((ret = ff_get_buffer(avctx, p, 0)) < 0)
                    return ret;

                /* Allocate row buffers for non-LXF mode */
                if (!s->tmp_data)
                    s->tmp_data = av_mallocz(s->rowsize);
                if (!s->rowdata)
                    s->rowdata = av_mallocz(s->rowsize);
                if (!s->dec_row)
                    av_fast_padded_mallocz(&s->dec_row, &s->dec_row_size, s->rowsize);
                if (!s->rowdata || !s->dec_row) {
                    return AVERROR(ENOMEM);
                }
#ifdef CONFIG_FFMPEG_LXF
            }
#endif
        }

        // RLE may skip decoding some picture areas, so blank picture before decoding
        if (s->comp == BMP_RLE4 || s->comp == BMP_RLE8)
            memset(p->data[0], 0, avctx->height * p->linesize[0]);

        if (avctx->pix_fmt == AV_PIX_FMT_PAL8) {
            int colors = 1 << s->depth;
            // malloc palette 256*4
            memset(s->palette, 0, 1024);
            if (!s->rowdata)
                s->rowdata = av_mallocz(s->rowsize);

            if (s->ihsize >= 36) {
                int t;
                buf = buf0 + 46;
                t   = bytestream_get_le32(&buf);
                if (t < 0 || t > (1 << s->depth)) {
                    av_log(avctx, AV_LOG_ERROR,
                        "Incorrect number of colors - %X for bitdepth %u\n",
                        t, s->depth);
                } else if (t) {
                    colors = t;
                }
            } else {
                colors = FFMIN(256, (s->hsize-s->ihsize-14) / 3);
            }
            buf = buf0 + 14 + s->ihsize; //palette location
            // OS/2 bitmap, 3 bytes per palette entry
            if ((s->hsize - s->ihsize - 14) < (colors << 2)) {
                if ((s->hsize - s->ihsize - 14) < colors * 3) {
                    av_log(avctx, AV_LOG_ERROR, "palette doesn't fit in packet\n");
                    return AVERROR_PATCHWELCOME;
                }
                for (i = 0; i < colors; i++)
                    s->palette[i] = (0xFFU<<24) | bytestream_get_le24(&buf);
            } else {
            for (i = 0; i < colors; i++)
                s->palette[i] = 0xFFU << 24 | bytestream_get_le32(&buf);
            }
            /* Set palette: use LXF if available, otherwise set directly to frame */
#ifdef CONFIG_FFMPEG_LXF
            if ((avctx->vdec_knobs & VDEC_KNOB_LXF) && avctx->lxf && s->lxf) {
                lxf_set_palette(s->lxf, (const uint32_t *)s->palette, 256);
            } else {
#endif
                /* Non-LXF mode: directly set palette to frame */
                memcpy(p->data[1], s->palette, 256 * sizeof(uint32_t));
#ifdef CONFIG_FFMPEG_LXF
            }
#endif
            buf = buf0 + s->hsize;
        }
    }

    if (!p->data[0]) {
        return AVERROR_PATCHWELCOME;
    }

    if (s->comp == BMP_RLE4 || s->comp == BMP_RLE8) {
        if (s->comp == BMP_RLE8 && s->height < 0) {
            p->data[0]    +=  p->linesize[0] * (avctx->height - 1);
            p->linesize[0] = -p->linesize[0];
        }
        bytestream2_init(&s->gb, buf, s->dsize);
        ff_msrle_decode(avctx, p, s->depth, &s->gb);
        if (s->height < 0) {
            p->data[0]    +=  p->linesize[0] * (avctx->height - 1);
            p->linesize[0] = -p->linesize[0];
        }
    } else {
        s->buf_ptr = buf;
        s->rgb_size = buf_size - s->hsize;
        switch (s->depth) {
        case 1:
            rowsize = s->rowsize >> 3;
            if (s->remain_size > 0) {
                for (j = 0; j < s->remain_size; j++) {
                    s->rowdata[j*8+0] =  s->tmp_data[j] >> 7;
                    s->rowdata[j*8+1] = (s->tmp_data[j] >> 6) & 1;
                    s->rowdata[j*8+2] = (s->tmp_data[j] >> 5) & 1;
                    s->rowdata[j*8+3] = (s->tmp_data[j] >> 4) & 1;
                    s->rowdata[j*8+4] = (s->tmp_data[j] >> 3) & 1;
                    s->rowdata[j*8+5] = (s->tmp_data[j] >> 2) & 1;
                    s->rowdata[j*8+6] = (s->tmp_data[j] >> 1) & 1;
                    s->rowdata[j*8+7] =  s->tmp_data[j]       & 1;
                }
                for (j = s->remain_size; j < rowsize; j++) {
                    i = j - s->remain_size;
                    s->rowdata[j*8+0] =  s->buf_ptr[i] >> 7;
                    s->rowdata[j*8+1] = (s->buf_ptr[i] >> 6) & 1;
                    s->rowdata[j*8+2] = (s->buf_ptr[i] >> 5) & 1;
                    s->rowdata[j*8+3] = (s->buf_ptr[i] >> 4) & 1;
                    s->rowdata[j*8+4] = (s->buf_ptr[i] >> 3) & 1;
                    s->rowdata[j*8+5] = (s->buf_ptr[i] >> 2) & 1;
                    s->rowdata[j*8+6] = (s->buf_ptr[i] >> 1) & 1;
                    s->rowdata[j*8+7] =  s->buf_ptr[i]       & 1;
                }
                memcpy(s->dec_row, s->rowdata, s->rowsize);
                if (bmp_handle_row_noninterlaced(s, p) < 0)
                    break;
                s->rgb_size = buf_size - s->hsize - rowsize + s->remain_size;
                s->buf_ptr += rowsize - s->remain_size;
            }
            s->remain_size = s->rgb_size % rowsize;
            s->push_rgb_size = s->rgb_size - s->remain_size;
            if (s->remain_size)
                memcpy(s->tmp_data, s->buf_ptr + s->push_rgb_size, s->remain_size);
            for (i = 0; i < s->push_rgb_size / rowsize; i++) {
                for (j = 0; j < s->rowsize >> 3; j++) {
                    s->rowdata[j*8+0] =  s->buf_ptr[j] >> 7;
                    s->rowdata[j*8+1] = (s->buf_ptr[j] >> 6) & 1;
                    s->rowdata[j*8+2] = (s->buf_ptr[j] >> 5) & 1;
                    s->rowdata[j*8+3] = (s->buf_ptr[j] >> 4) & 1;
                    s->rowdata[j*8+4] = (s->buf_ptr[j] >> 3) & 1;
                    s->rowdata[j*8+5] = (s->buf_ptr[j] >> 2) & 1;
                    s->rowdata[j*8+6] = (s->buf_ptr[j] >> 1) & 1;
                    s->rowdata[j*8+7] =  s->buf_ptr[j]       & 1;
                }
                memcpy(s->dec_row, s->rowdata, s->rowsize);
                if (bmp_handle_row_noninterlaced(s, p) < 0)
                    break;
                s->buf_ptr += rowsize;
            }
            break;
        case 8:
        case 16:
        case 24:
        case 32:
            if (s->remain_size > 0) {
                memcpy(s->dec_row, s->tmp_data, s->remain_size);
                memcpy(s->dec_row + s->remain_size, s->buf_ptr, s->rowsize - s->remain_size);
                if (bmp_handle_row_noninterlaced(s, p) < 0)
                    break;
                s->rgb_size = buf_size - s->hsize - s->rowsize + s->remain_size;
                s->buf_ptr += s->rowsize - s->remain_size;
            }
            s->remain_size = s->rgb_size % s->rowsize;
            s->push_rgb_size = s->rgb_size - s->remain_size;
            if (s->remain_size)
                memcpy(s->tmp_data, s->buf_ptr + s->push_rgb_size, s->remain_size);
            for (i = 0; i < s->push_rgb_size / s->rowsize; i++) {
                memcpy(s->dec_row, s->buf_ptr, s->rowsize);
                if (bmp_handle_row_noninterlaced(s, p) < 0)
                    break;
                s->buf_ptr += s->rowsize;
            }
            break;
        case 4:
            rowsize = s->rowsize >> 1;
            if (s->remain_size > 0) {
                for (j = 0; j < s->remain_size; j++) {
                    s->rowdata[j*2+0] = (s->tmp_data[j] >> 4) & 0xF;
                    s->rowdata[j*2+1] =  s->tmp_data[j] & 0xF;
                }
                for (j = s->remain_size; j < rowsize; j++) {
                    i = j - s->remain_size;
                    s->rowdata[j*2+0] = (s->buf_ptr[i] >> 4) & 0xF;
                    s->rowdata[j*2+1] =  s->buf_ptr[i] & 0xF;
                }
                memcpy(s->dec_row, s->rowdata, s->rowsize);
                if (bmp_handle_row_noninterlaced(s, p) < 0)
                    break;
                s->rgb_size = buf_size - s->hsize - rowsize + s->remain_size;
                s->buf_ptr += rowsize - s->remain_size;
            }
            s->remain_size = s->rgb_size % rowsize;
            s->push_rgb_size = s->rgb_size - s->remain_size;
            if (s->remain_size)
                memcpy(s->tmp_data, s->buf_ptr + s->push_rgb_size, s->remain_size);
            for (i = 0; i < s->push_rgb_size / rowsize; i++) {
                for (j = 0; j < s->rowsize >> 1; j++) {
                    s->rowdata[j*2+0] = (s->buf_ptr[j] >> 4) & 0xF;
                    s->rowdata[j*2+1] = s->buf_ptr[j] & 0xF;
                }
                memcpy(s->dec_row, s->rowdata, s->rowsize);
                if (bmp_handle_row_noninterlaced(s, p) < 0)
                    break;
                s->buf_ptr += rowsize;
            }
            break;
        default:
            av_log(avctx, AV_LOG_ERROR, "BMP decoder is broken\n");
            return AVERROR_INVALIDDATA;
        }
    }

    s->hsize = 0;
    s->input_datasize += buf_size;
    if (buf_size < s->last_buf_size)
        s->fsize = s->input_datasize;
    s->last_buf_size = buf_size;
    if (s->input_datasize < s->fsize) {
        return AVERROR_INVALIDDATA;
    }

    *got_frame = 1;
    p->pict_type = AV_PICTURE_TYPE_I;
    p->key_frame = 1;

    return s->input_datasize;
}

#define CHUNK_SIZE 1048576  // per packet size：1MB

int avcodec_decode_bmp_frame(AVCodecContext *avctx,
                            void *data, int *got_frame,
                            AVPacket *avpkt)
{
    AVIOContext *pb = NULL;
    AVPacket chunk_pkt;
    int ret = 0;
    int64_t file_size = 0;
    int64_t total_read = 0;
    int chunk_read_size = 0;
    uint8_t *chunk_buf = NULL;

    /* Check if we need to read from AVIOContext */
    if (avpkt->flags & AV_PKT_FLAG_IOCTX) {
        printf("streaming mode````````\n");
        pb = (AVIOContext *)(*((uint32_t *)avpkt->data));
        if (!pb)
            return AVERROR_INVALIDDATA;

        /* Get file size */
        file_size = avio_size(pb);
        if (file_size <= 0)
            return AVERROR_INVALIDDATA;

        /* Allocate buffer for chunk data */
        chunk_buf = av_malloc(CHUNK_SIZE);
        if (!chunk_buf)
            return AVERROR(ENOMEM);

        /* Initialize packet for chunk data */
        memset(&chunk_pkt, 0, sizeof(chunk_pkt));
        chunk_pkt.stream_index = avpkt->stream_index;

        /* Loop to read and decode data in chunks */
        avio_seek(pb, 0, SEEK_SET);
        while (total_read < file_size) {
            int to_read = FFMIN(file_size - total_read, CHUNK_SIZE);

            chunk_read_size = avio_read(pb, chunk_buf, to_read);
            if (chunk_read_size <= 0) {
                ret = chunk_read_size;
                break;
            }

            /* Set up chunk packet */
            chunk_pkt.data = chunk_buf;
            chunk_pkt.size = chunk_read_size;
            chunk_pkt.pos = (total_read == 0) ? 0 : total_read;  // First chunk has pos=0
            chunk_pkt.flags = 0;  // Clear IOCTX flag for internal function

            /* Decode chunk */
            ret = avcodec_decode_bmp_frame_internal(avctx, data, got_frame, &chunk_pkt);
            if (ret == AVERROR_PATCHWELCOME || ret == AVERROR(ENOMEM)) {
                break;
            }

            total_read += chunk_read_size;

            /* If frame is complete, break */
            if (*got_frame == 1) {
                ret = 0;
                break;
            }
        }

        av_free(chunk_buf);
        return ret;
    } else {
        /* Non-streaming mode: directly call internal function */
        printf("pipeline mode````````\n");
        return avcodec_decode_bmp_frame_internal(avctx, data, got_frame, avpkt);
    }
}

AVCodec ff_bmp_decoder = {
    .name           = "bmp",
    .long_name      = NULL_IF_CONFIG_SMALL("BMP (Windows and OS/2 bitmap)"),
    .type           = AVMEDIA_TYPE_VIDEO,
    .id             = AV_CODEC_ID_BMP,
    .priv_data_size = sizeof(BMPDecContext),
    .decode         = avcodec_decode_bmp_frame,
    .close          = bmp_dec_end,
    .capabilities   = AV_CODEC_CAP_DR1,
};
