/*
 * RAW DTS demuxer
 * Copyright (c) 2008 Benjamin Larsson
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

#include "libavutil/crc.h"
#include "internal.h"

#include "libavcodec/bytestream.h"
#include "libavcodec/dca.h"
#include "libavcodec/dca_syncwords.h"
#include "libavcodec/get_bits.h"

#include "avformat.h"
#include "rawdec.h"

static int dts_probe(const AVProbeData *p)
{
	const uint8_t *buf, *bufp;
	uint32_t state = -1;
	int markers[4*16] = {0};
	int exss_markers = 0, exss_nextpos = 0;
	int sum, max, pos, ret, i;
	int64_t diff = 0;
	int diffcount = 1;
	uint8_t hdr[DCA_CORE_FRAME_HEADER_SIZE + AV_INPUT_BUFFER_PADDING_SIZE] = { 0 };

	for (pos = FFMIN(4096, p->buf_size); pos < p->buf_size - 2; pos += 2) {
		int marker, wide_hdr, hdr_size, framesize;
		DCACoreFrameHeader h;
		GetBitContext gb;

		bufp = buf = p->buf + pos;
		state = (state << 16) | bytestream_get_be16(&bufp);

		if (pos >= 4) {
			if (AV_RL16(buf) || AV_RL16(buf-4)) {
				diff += FFABS(((int16_t)AV_RL16(buf)) - (int16_t)AV_RL16(buf-4));
				diffcount ++;
			}
		}

		/* extension substream (EXSS) */
		if (state == DCA_SYNCWORD_SUBSTREAM) {
			if (pos < exss_nextpos)
				continue;

			init_get_bits(&gb, buf - 2, 96);
			skip_bits_long(&gb, 42);

			wide_hdr  = get_bits1(&gb);
			hdr_size  = get_bits(&gb,  8 + 4 * wide_hdr) + 1;
			framesize = get_bits(&gb, 16 + 4 * wide_hdr) + 1;
			if (hdr_size & 3 || framesize & 3)
				continue;
			if (hdr_size < 16 || framesize < hdr_size)
				continue;
			if (pos - 2 + hdr_size > p->buf_size)
				continue;
			if (av_crc(av_crc_get_table(AV_CRC_16_CCITT), 0xffff, buf + 3, hdr_size - 5))
				continue;

			if (pos == exss_nextpos)
				exss_markers++;
			else
				exss_markers = FFMAX(1, exss_markers - 1);
			exss_nextpos = pos + framesize;
			continue;
		}

		/* regular bitstream */
		if (state == DCA_SYNCWORD_CORE_BE &&
			(bytestream_get_be16(&bufp) & 0xFC00) == 0xFC00)
			marker = 0;
		else if (state == DCA_SYNCWORD_CORE_LE &&
			(bytestream_get_be16(&bufp) & 0x00FC) == 0x00FC)
			marker = 1;

		/* 14 bits big-endian bitstream */
		else if (state == DCA_SYNCWORD_CORE_14B_BE &&
				(bytestream_get_be16(&bufp) & 0xFFF0) == 0x07F0)
		marker = 2;

		/* 14 bits little-endian bitstream */
		else if (state == DCA_SYNCWORD_CORE_14B_LE &&
				(bytestream_get_be16(&bufp) & 0xF0FF) == 0xF007)
			marker = 3;
		else
			continue;

		if ((ret = avpriv_dca_convert_bitstream(buf - 2, DCA_CORE_FRAME_HEADER_SIZE,
				hdr,     DCA_CORE_FRAME_HEADER_SIZE)) < 0)
			continue;
		if (avpriv_dca_parse_core_frame_header(&h, hdr, ret) < 0)
			continue;

		marker += 4 * h.sr_code;

		markers[marker] ++;
	}

	if (exss_markers > 3)
		return AVPROBE_SCORE_EXTENSION + 1;

	sum = max = 0;
	for (i=0; i<FF_ARRAY_ELEMS(markers); i++) {
		sum += markers[i];
		if (markers[max] < markers[i])
			max = i;
	}

	if (markers[max] > 3 && p->buf_size / markers[max] < 32*1024 &&
		markers[max] * 4 > sum * 3 &&
		diff / diffcount > 600)
		return AVPROBE_SCORE_EXTENSION + 1;

	return 0;
}

static const int sample_rates[] = {
	0, 8000, 16000, 32000, 0, 0, 11025, 22050, 44100, 0, 0,
	12000, 24000, 48000, 96000, 192000
};


static const uint32_t bit_rates[] = {
	32000, 56000, 64000, 96000, 112000, 128000, 192000, 224000,
	256000, 320000, 384000, 448000, 512000, 576000, 640000, 768000,
	896000, 1024000, 1152000, 1280000, 1344000, 1408000, 1411200, 1472000,
	1536000, 1920000, 2048000, 3072000, 3840000, 0, 0, 0
};

typedef struct DTSContext {
	int sample_rate;
	int frame_size;
	int64_t frame_count;
	int samples_per_frame;
	int bit_rate;
} DTSContext;

#define GET_DTS_RB16(x)						   \
		((((const uint8_t*)(x))[0] << 8) |		  \
		  ((const uint8_t*)(x))[1])
#define GET_DTS_RL16(x)						   \
			((((const uint8_t*)(x))[1] << 8) |		  \
			  ((const uint8_t*)(x))[0])

static int parse_dts_frame(AVFormatContext *s, DTSContext *dts_ctx)
{
	AVIOContext *pb = s->pb;
	int ret = 0;
	int frame_size_code = 0;
	int frame_type = 0;
	uint8_t header[14] = {0};
	uint32_t sync = 0;
	int core_be = 0;
	int core_le = 0;
	int core_14be = 0;
	int core_14le = 0;
	int get_sync_word = 0;

	while (1) {
		if (avio_read(pb, header, 4) != 4) {
			break;
		}
		sync = (header[0] << 24) | (header[1] << 16) | (header[2] << 8) | header[3];
		if (get_sync_word == 0) {
			if (sync != DCA_SYNCWORD_CORE_BE && sync != DCA_SYNCWORD_CORE_LE && sync != DCA_SYNCWORD_CORE_14B_BE
				&& sync != DCA_SYNCWORD_CORE_14B_LE ) {
				avio_seek(pb, -3, SEEK_CUR);
				continue;
			}
			if (sync == DCA_SYNCWORD_CORE_BE) {
				core_be = 1;
			} else if (sync == DCA_SYNCWORD_CORE_LE) {
				core_le = 1;
			} else if (sync == DCA_SYNCWORD_CORE_14B_BE) {
				core_14be = 1;
			} else if (sync == DCA_SYNCWORD_CORE_14B_LE) {
				core_14le = 1;
			}
		} else {
			if (core_be) {
				if(sync != DCA_SYNCWORD_CORE_BE) {
					avio_seek(pb, -3, SEEK_CUR);
					continue;
				}
			} else if (core_le) {
				if(sync != DCA_SYNCWORD_CORE_LE) {
					avio_seek(pb, -3, SEEK_CUR);
					continue;
				}
			} else if (core_14be) {
				if(sync != DCA_SYNCWORD_CORE_14B_BE) {
					avio_seek(pb, -3, SEEK_CUR);
					continue;
				}
			} else if (core_14le) {
				if(sync != DCA_SYNCWORD_CORE_14B_LE) {
					avio_seek(pb, -3, SEEK_CUR);
					continue;
				}
			}
		}
		if (get_sync_word) {
			dts_ctx->frame_size = avio_tell(pb) - 4;
			break;
		}
		if (avio_read(pb, header + 4, 10) != 10) {
			break;
		}
		switch (sync) {
			case DCA_SYNCWORD_CORE_BE:
			frame_type = (GET_DTS_RB16(header + 4) >> 2) & 0x7f;
			break;

			case DCA_SYNCWORD_CORE_LE:
			frame_type = (GET_DTS_RL16(header + 4) >> 2) & 0x7f;
			break;

			case DCA_SYNCWORD_CORE_14B_BE:
			frame_type =
			(((header[5] & 0x07) << 4) | ((header[6] & 0x3f) >> 2));
			break;

			case DCA_SYNCWORD_CORE_14B_LE:
			frame_type =
			(((header[4] & 0x07) << 4) | ((header[7] & 0x3f) >> 2));
			break;

			default:
			break;
		}
		frame_type++;
		switch (frame_type) {
			case  512 >> 5:
			dts_ctx->samples_per_frame = 512;
			break;

			case 1024 >> 5:
			dts_ctx->samples_per_frame = 1024;
			break;

			case 2048 >> 5:
			dts_ctx->samples_per_frame = 2048;
			break;

			default:
			dts_ctx->samples_per_frame = 512;
			break;
		}
		frame_size_code = ((header[4] & 0x03) << 4) | (header[5] >> 4);
		frame_size_code = (frame_size_code + 1) * 32;
		dts_ctx->sample_rate = sample_rates[(header[8] >>2) & 0x0F];
		dts_ctx->bit_rate = bit_rates[header[7] & 0x1F];
		get_sync_word = 1;
		avio_seek(pb, frame_size_code - 14, SEEK_CUR);
	}
	return 0;
}

static int ff_dts_read_header(AVFormatContext *s)
{
	AVIOContext *pb = s->pb;
	AVStream *st;
	int64_t duration;
	DTSContext dts_ctx = {0};
	int64_t file_size = 0;

	st = avformat_new_stream(s, NULL);
	if (!st) {
		av_log(s, AV_LOG_ERROR, "Failed to create stream\n");
		return AVERROR(ENOMEM);
	}
	parse_dts_frame(s, &dts_ctx);
	file_size = avio_size(pb);
	if (dts_ctx.frame_size <= 0) {
		dts_ctx.frame_size = 128;
		av_log(s, AV_LOG_ERROR, "Failed to get dts frame size\n");
	}
	dts_ctx.frame_count = file_size / (dts_ctx.frame_size);
	avio_seek(pb, 0, SEEK_SET);
	if (dts_ctx.sample_rate <= 0) {
		dts_ctx.sample_rate = 48000;
		av_log(s, AV_LOG_ERROR, "Failed to get dts samplerate\n");
	}
	duration = av_rescale((dts_ctx.frame_count) * (int64_t)(dts_ctx.samples_per_frame), 1000000LL, (int64_t)dts_ctx.sample_rate);
	st->codecpar->codec_type = AVMEDIA_TYPE_AUDIO;
	st->codecpar->codec_id = AV_CODEC_ID_DTS;
	st->codecpar->sample_rate = dts_ctx.sample_rate;
	st->codecpar->bit_rate = dts_ctx.bit_rate;
	st->codecpar->frame_size = dts_ctx.frame_size;
	st->codecpar->channels = 2;
	st->codecpar->channel_layout = AV_CH_LAYOUT_STEREO;
	st->start_time = 0;
	avpriv_set_pts_info(st, 64, 1, dts_ctx.sample_rate);
	s->duration = duration;
	st->need_parsing = AVSTREAM_PARSE_FULL_RAW;
	return 0;
}

FF_RAW_DEMUXER_CLASS(dts)
AVInputFormat ff_dts_demuxer = {
	.name           = "dts",
	.long_name      = NULL_IF_CONFIG_SMALL("raw DTS"),
	.read_probe     = dts_probe,
	.read_header    = ff_dts_read_header,
	.read_packet    = ff_raw_read_partial_packet,
	.flags          = AVFMT_GENERIC_INDEX,
	.extensions     = "dts",
	.raw_codec_id   = AV_CODEC_ID_DTS,
	.priv_data_size = sizeof(FFRawDemuxerContext),
	.priv_class     = &dts_demuxer_class,};
