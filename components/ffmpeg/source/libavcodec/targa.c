/*
 * Targa (.tga) image decoder
 * Copyright (c) 2006 Konstantin Shishkov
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

#include "libavutil/intreadwrite.h"
#include "libavutil/imgutils.h"
#include "avcodec.h"
#include "bytestream.h"
#include "internal.h"
#include "targa.h"
#include "libavformat/avio.h"
#include "thread.h"

typedef struct TargaContext {
    GetByteContext gb;
    AVIOContext *pb;              // For streaming decode from AVIOContext
} TargaContext;

static av_always_inline uint8_t *advance_line(uint8_t *start, uint8_t *line,
                                               int stride, int *y, int h, int interleave)
{
    *y += interleave;

    if (*y < h) {
        return line + interleave * stride;
    } else {
        *y = (*y + 1) & (interleave - 1);
        if (*y && *y < h) {
            return start + *y * stride;
        } else {
            return NULL;
        }
    }
}

static int targa_decode_rle(AVCodecContext *avctx, TargaContext *s,
                            uint8_t *start, int w, int h, int stride,
                            int bpp, int interleave)
{
    int x, y;
    int depth = (bpp + 1) >> 3;
    int type, count;
    uint8_t *line = start;
    uint8_t *dst  = line;

    x = y = count = 0;
    while (dst) {
        if (bytestream2_get_bytes_left(&s->gb) <= 0) {
            av_log(avctx, AV_LOG_ERROR,
                   "Ran ouf of data before end-of-image\n");
            return AVERROR_INVALIDDATA;
        }
        type  = bytestream2_get_byteu(&s->gb);
        count = (type & 0x7F) + 1;
        type &= 0x80;
        if (!type) {
            /* Optimized: reduce function call overhead */
            do {
                int n  = FFMIN(count, w - x);
                bytestream2_get_buffer(&s->gb, dst, n * depth);
                count -= n;
                dst   += n * depth;
                x     += n;
                if (x == w) {
                    x    = 0;
                    dst = line = advance_line(start, line, stride, &y, h, interleave);
                    if (!dst)
                        break;
                }
            } while (count > 0);
        } else {
            uint8_t tmp[4];
            bytestream2_get_buffer(&s->gb, tmp, depth);
            /* Optimized: unroll small depth values and use faster repetition */
            if (depth == 1) {
                uint8_t val = tmp[0];
                do {
                    int n  = FFMIN(count, w - x);
                    count -= n;
                    x     += n;
                    memset(dst, val, n);
                    dst   += n;
                    if (x == w) {
                        x    = 0;
                        dst = line = advance_line(start, line, stride, &y, h, interleave);
                    }
                } while (dst && count > 0);
            } else if (depth == 2) {
                uint16_t val = AV_RL16(tmp);
                do {
                    int n  = FFMIN(count, w - x);
                    count -= n;
                    x     += n;
                    while (n-- > 0) {
                        AV_WL16(dst, val);
                        dst += 2;
                    }
                    if (x == w) {
                        x    = 0;
                        dst = line = advance_line(start, line, stride, &y, h, interleave);
                    }
                } while (dst && count > 0);
            } else if (depth == 3) {
                uint32_t val = AV_RL24(tmp);
                do {
                    int n  = FFMIN(count, w - x);
                    count -= n;
                    x     += n;
                    while (n-- > 0) {
                        AV_WL24(dst, val);
                        dst += 3;
                    }
                    if (x == w) {
                        x    = 0;
                        dst = line = advance_line(start, line, stride, &y, h, interleave);
                    }
                } while (dst && count > 0);
            } else {
                /* depth == 4 */
                uint32_t val = AV_RL32(tmp);
                do {
                    int n  = FFMIN(count, w - x);
                    count -= n;
                    x     += n;
                    while (n-- > 0) {
                        AV_WL32(dst, val);
                        dst += 4;
                    }
                    if (x == w) {
                        x    = 0;
                        dst = line = advance_line(start, line, stride, &y, h, interleave);
                    }
                } while (dst && count > 0);
            }
        }
    }

    if (count) {
        av_log(avctx, AV_LOG_ERROR, "Packet went out of bounds\n");
        return AVERROR_INVALIDDATA;
    }

    return 0;
}

static av_cold int targa_init(AVCodecContext *avctx)
{
    TargaContext *s = avctx->priv_data;

    s->pb = NULL;

    return 0;
}

static av_cold int targa_end(AVCodecContext *avctx)
{
    return 0;
}

static int decode_frame(AVCodecContext *avctx,
                        void *data, int *got_frame,
                        AVPacket *avpkt)
{
    TargaContext * const s = avctx->priv_data;
    AVFrame * const p = data;
    ThreadFrame frame = { .f = p };
    uint8_t *dst;
    int stride;
    int idlen, pal, compr, y, w, h, bpp, flags, ret;
    int first_clr, colors, csize;
    int interleave;
    uint8_t *targa_header_buf;
    int header_size;

    targa_header_buf = NULL;
    header_size = 18; /* TGA header is 18 bytes */

    /* Check if we need to read from AVIOContext */
    if (avpkt->flags & AV_PKT_FLAG_IOCTX) {
        s->pb = (AVIOContext *)(*((uint32_t *)avpkt->data));
        if (!s->pb)
            return AVERROR_INVALIDDATA;

        /* Read TGA header (18 bytes) */
        targa_header_buf = av_malloc(header_size);
        if (!targa_header_buf)
            return AVERROR(ENOMEM);
        avio_seek(s->pb, 0, SEEK_SET);
        ret = avio_read(s->pb, targa_header_buf, header_size);
        if (ret < header_size) {
            av_free(targa_header_buf);
            return ret < 0 ? ret : AVERROR_EOF;
        }
        bytestream2_init(&s->gb, targa_header_buf, header_size);
    } else {
        s->pb = NULL;
        bytestream2_init(&s->gb, avpkt->data, avpkt->size);
    }

    /* parse image header */
    idlen     = bytestream2_get_byte(&s->gb);
    pal       = bytestream2_get_byte(&s->gb);
    compr     = bytestream2_get_byte(&s->gb);
    first_clr = bytestream2_get_le16(&s->gb);
    colors    = bytestream2_get_le16(&s->gb);
    csize     = bytestream2_get_byte(&s->gb);
    bytestream2_skip(&s->gb, 4); /* 2: x, 2: y */
    w         = bytestream2_get_le16(&s->gb);
    h         = bytestream2_get_le16(&s->gb);
    bpp       = bytestream2_get_byte(&s->gb);

    flags     = bytestream2_get_byte(&s->gb);
    /* TGA spec: only one of the interleave bits (6,7) may be set. Many broken
     * encoders emit descriptor 0xFE on 24bpp linear rasters; both bits set then
     * makes us treat sequential rows as 2/4-way interleaved and decodes wrong
     * (often seen as a vertical flip or striped image). */
    if ((flags & TGA_INTERLEAVE2) && (flags & TGA_INTERLEAVE4))
        flags &= ~(TGA_INTERLEAVE2 | TGA_INTERLEAVE4);
    if (!pal && (first_clr || colors || csize)) {
        av_log(avctx, AV_LOG_WARNING, "File without colormap has colormap information set.\n");
        // specification says we should ignore those value in this case
        first_clr = colors = csize = 0;
    }

    if (bytestream2_get_bytes_left(&s->gb) < idlen + 2*colors) {
        av_log(avctx, AV_LOG_ERROR,
                "Not enough data to read header\n");
        return AVERROR_INVALIDDATA;
    }

    // skip identifier if any
    bytestream2_skip(&s->gb, idlen);

    /* For streaming mode, read remaining data (palette + image) into buffer */
    if (s->pb) {
        int64_t file_size;
        int remaining_size;
        uint8_t *streaming_buf = NULL;

        file_size = avio_size(s->pb);
        if (file_size < 0 || file_size < header_size) {
            if (targa_header_buf)
                av_free(targa_header_buf);
            return AVERROR_INVALIDDATA;
        }

        remaining_size = (int)(file_size - header_size);
        if (remaining_size > 0) {
            streaming_buf = av_malloc(header_size + remaining_size);
            if (!streaming_buf) {
                if (targa_header_buf)
                    av_free(targa_header_buf);
                return AVERROR(ENOMEM);
            }

            /* Copy header */
            memcpy(streaming_buf, targa_header_buf, header_size);
            av_free(targa_header_buf);
            targa_header_buf = streaming_buf;

            /* Read remaining data */
            avio_seek(s->pb, header_size, SEEK_SET);
            ret = avio_read(s->pb, streaming_buf + header_size, remaining_size);
            if (ret < remaining_size) {
                av_free(streaming_buf);
                return ret < 0 ? ret : AVERROR_EOF;
            }

            bytestream2_init(&s->gb, streaming_buf, header_size + remaining_size);
            /* Reposition to payload start in the rebuilt full-file buffer. */
            bytestream2_skip(&s->gb, header_size + idlen);
        }
    }

    switch (bpp) {
    case 8:
        avctx->pix_fmt = ((compr & (~TGA_RLE)) == TGA_BW) ? AV_PIX_FMT_GRAY8 : AV_PIX_FMT_PAL8;
        break;
    case 15:
    case 16:
        avctx->pix_fmt = AV_PIX_FMT_RGB555LE;
        break;
    case 24:
        avctx->pix_fmt = AV_PIX_FMT_BGR24;
        break;
    case 32:
        avctx->pix_fmt = AV_PIX_FMT_BGRA;
        break;
    default:
        av_log(avctx, AV_LOG_ERROR, "Bit depth %i is not supported\n", bpp);
        return AVERROR_INVALIDDATA;
    }

    if (colors && (colors + first_clr) > 256) {
        av_log(avctx, AV_LOG_ERROR, "Incorrect palette: %i colors with offset %i\n", colors, first_clr);
        return AVERROR_INVALIDDATA;
    }

    if ((ret = ff_set_dimensions(avctx, w, h)) < 0) {
        if (targa_header_buf)
            av_free(targa_header_buf);
        return ret;
    }

    if ((ret = ff_thread_get_buffer(avctx, &frame, AV_GET_BUFFER_FLAG_REF)) < 0) {
        if (targa_header_buf)
            av_free(targa_header_buf);
        return ret;
    }
    p->pict_type = AV_PICTURE_TYPE_I;

    if (flags & TGA_TOPTOBOTTOM) {
        dst = p->data[0];
        stride = p->linesize[0];
    } else { //image is upside-down
        dst = p->data[0] + p->linesize[0] * (h - 1);
        stride = -p->linesize[0];
    }

    interleave = flags & TGA_INTERLEAVE2 ? 2 :
                 flags & TGA_INTERLEAVE4 ? 4 : 1;

    if (colors) {
        int pal_size, pal_sample_size;

        switch (csize) {
        case 32: pal_sample_size = 4; break;
        case 24: pal_sample_size = 3; break;
        case 16:
        case 15: pal_sample_size = 2; break;
        default:
            av_log(avctx, AV_LOG_ERROR, "Palette entry size %i bits is not supported\n", csize);
            return AVERROR_INVALIDDATA;
        }
        pal_size = colors * pal_sample_size;
        if (avctx->pix_fmt != AV_PIX_FMT_PAL8) //should not occur but skip palette anyway
            bytestream2_skip(&s->gb, pal_size);
        else {
            int t;
            uint32_t *pal = ((uint32_t *)p->data[1]) + first_clr;

            if (bytestream2_get_bytes_left(&s->gb) < pal_size) {
                av_log(avctx, AV_LOG_ERROR,
                       "Not enough data to read palette\n");
                return AVERROR_INVALIDDATA;
            }
            switch (pal_sample_size) {
            case 4:
                /* Optimized: use pointer arithmetic */
                for (t = 0; t < colors; t++)
                    pal[t] = bytestream2_get_le32u(&s->gb);
                break;
            case 3:
                /* RGB24 - Optimized: use pointer arithmetic */
                for (t = 0; t < colors; t++)
                    pal[t] = (0xffU<<24) | bytestream2_get_le24u(&s->gb);
                break;
            case 2:
                /* RGB555 - Optimized: reduce redundant calculations */
                {
                    const uint32_t alpha_mask = 0xffU << 24;
                    for (t = 0; t < colors; t++) {
                        uint32_t v = bytestream2_get_le16u(&s->gb);
                        v = ((v & 0x7C00) <<  9) |
                            ((v & 0x03E0) <<  6) |
                            ((v & 0x001F) <<  3);
                        /* left bit replication */
                        v |= (v & 0xE0E0E0U) >> 5;
                        pal[t] = alpha_mask | v;
                    }
                }
                break;
            }
            p->palette_has_changed = 1;
        }
    }

    if ((compr & (~TGA_RLE)) == TGA_NODATA) {
        memset(p->data[0], 0, p->linesize[0] * h);
    } else {
        if (compr & TGA_RLE) {
            int res = targa_decode_rle(avctx, s, dst, w, h, stride, bpp, interleave);
            if (res < 0) {
                if (targa_header_buf)
                    av_free(targa_header_buf);
                return res;
            }
        } else {
            size_t img_size = w * ((bpp + 1) >> 3);
            uint8_t *line;

            if (bytestream2_get_bytes_left(&s->gb) < img_size * h) {
                av_log(avctx, AV_LOG_ERROR,
                       "Not enough data available for image\n");
                if (targa_header_buf)
                    av_free(targa_header_buf);
                return AVERROR_INVALIDDATA;
            }

            /* Optimized: fast path for non-interleaved images.
             * For classic TGA (no TGA_TOPTOBOTTOM), dst is bottom row and stride < 0;
             * file order is bottom-to-top, so row 0 goes to dst + 0*stride (same loop as top-down). */
            if (interleave == 1) {
                for (y = 0; y < h; y++)
                    bytestream2_get_buffer(&s->gb, dst + y * stride, img_size);
            } else {
                /* Interleaved: use original method */
                line = dst;
                y = 0;
                do {
                    bytestream2_get_buffer(&s->gb, line, img_size);
                    line = advance_line(dst, line, stride, &y, h, interleave);
                } while (line);
            }
        }

        if (flags & TGA_RIGHTTOLEFT) { // right-to-left, needs horizontal flip
            int x;
            const int half_w = w >> 1;
            const int linesize = p->linesize[0];
            /* Optimized: precompute common values and reduce array indexing */
            for (y = 0; y < h; y++) {
                uint8_t *line = p->data[0] + y * linesize;
                switch (bpp) {
                case 32: {
                    uint32_t *line32 = (uint32_t *)line;
                    for (x = 0; x < half_w; x++) {
                        FFSWAP(uint32_t, line32[x], line32[w - x - 1]);
                    }
                    break;
                }
                case 24: {
                    uint8_t *line8 = line;
                    for (x = 0; x < half_w; x++) {
                        int left_idx = 3 * x;
                        int right_idx = 3 * (w - x - 1);
                        FFSWAP(uint8_t, line8[left_idx    ], line8[right_idx    ]);
                        FFSWAP(uint8_t, line8[left_idx + 1], line8[right_idx + 1]);
                        FFSWAP(uint8_t, line8[left_idx + 2], line8[right_idx + 2]);
                    }
                    break;
                }
                case 16: {
                    uint16_t *line16 = (uint16_t *)line;
                    for (x = 0; x < half_w; x++) {
                        FFSWAP(uint16_t, line16[x], line16[w - x - 1]);
                    }
                    break;
                }
                case 8: {
                    uint8_t *line8 = line;
                    for (x = 0; x < half_w; x++) {
                        FFSWAP(uint8_t, line8[x], line8[w - x - 1]);
                    }
                    break;
                }
                }
            }
        }
    }

    *got_frame = 1;

    if (targa_header_buf)
        av_free(targa_header_buf);
    return s->pb ? 0 : avpkt->size;
}

AVCodec ff_targa_decoder = {
    .name           = "targa",
    .long_name      = NULL_IF_CONFIG_SMALL("Truevision Targa image"),
    .type           = AVMEDIA_TYPE_VIDEO,
    .id             = AV_CODEC_ID_TARGA,
    .priv_data_size = sizeof(TargaContext),
    .init           = targa_init,
    .close          = targa_end,
    .decode         = decode_frame,
    .capabilities   = AV_CODEC_CAP_DR1,
};
