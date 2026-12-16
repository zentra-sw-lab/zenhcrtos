/*
 * Midi format demuxer
 * First version by Iris.Chen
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
#include <stdint.h>
#include <string.h>
#include "avformat.h"
#include "internal.h"
#include "metadata.h"
#include "libavutil/bprint.h"
#include "libavutil/dict.h"
#include "avio_internal.h"
#include "libavutil/common.h"
#include "libavutil/intreadwrite.h"
#include "libavutil/opt.h"
#include <midi.h>
#include "libmidi.h"


#define MIDI_MAXFILESIZE 0x1000000
#define MIDI_SAMPLE_SIZE 16384
#define MIDI_SAMPLE_RATE 44100

typedef struct MidiDemuxContext {
	const AVClass *class;
	void *midi_ptr;
	char *cfg_file;
} MidiDemuxContext;

static const AVOption options[] = {
	{ "cfg_file", "URI for .sub file", offsetof(MidiDemuxContext, cfg_file), AV_OPT_TYPE_STRING, { .str = MIDI_CFG_PATH }, 0, 0, AV_OPT_FLAG_DECODING_PARAM },
	{ NULL }
};

static const AVClass midi_demuxer_class = {
	.class_name = "midi demuxer and decoder",
	.item_name  = av_default_item_name,
	.option     = options,
	.version    = LIBAVUTIL_VERSION_INT,
};

static int midi_probe(const AVProbeData *p)
{
	const uint8_t *midi_data = p->buf;
	int midi_size = p->buf_size;
	if (midi_size < 14) {
		return 0;
	}
	if (midi_size > MIDI_MAXFILESIZE) {    
		av_log(NULL, AV_LOG_ERROR, "midi filesize to long: %d\n", midi_size);
		return 0;
	}
	if (!memcmp(midi_data, "RIFF", 4)) {
		if (midi_size < 34) {
			return 0;
		}
		midi_data += 20;
		midi_size -= 20;
	}
	if (memcmp(midi_data, "MThd", 4)) {
		return 0;
	}
	return 100;
}

static int midi_read_close(AVFormatContext *s)
{
	MidiDemuxContext *midi = s->priv_data;
	if (midi->midi_ptr == NULL) {
		av_log(NULL, AV_LOG_ERROR, "midi_ptr is null\n");
		return -1;
	}
	Midi_Close(midi->midi_ptr);
	midi->midi_ptr = NULL;
	return 0;
}

static int midi_read_header(AVFormatContext *s)
{
	AVStream *st;
	void *midi_ptr, *buf;
	int size = 0, cur = 0;
	struct Midi_Info *info;
	MidiDemuxContext *midi;
	int64_t duration = 0;
	int ret = 0;
    
	midi = s->priv_data;
	st = avformat_new_stream(s, NULL);
	if(!st) {
		av_log(NULL, AV_LOG_ERROR, "Midi new stream fail\n");
		return AVERROR(ENOMEM);
	}
	st->codecpar->codec_type = AVMEDIA_TYPE_AUDIO;
	st->codecpar->codec_id   = AV_CODEC_ID_PCM_S16LE;
	st->codecpar->sample_rate = MIDI_SAMPLE_RATE;
	st->codecpar->channels = 2;
	av_log(NULL, AV_LOG_VERBOSE, "midi->cfg_file %s\n",midi->cfg_file);
	ret = Midi_Init(midi->cfg_file, st->codecpar->sample_rate, 0);
	if (ret == -1) {
		av_log(NULL, AV_LOG_ERROR, "Midi_Init fail,please check midi cfg path\n");
		return ret;
	}
	avpriv_set_pts_info(st, 64, 1, st->codecpar->sample_rate);
	cur = avio_tell(s->pb);
	size = avio_size(s->pb);
	avio_seek(s->pb, cur, SEEK_SET);
	buf = malloc(size);
	if(!buf) {
		av_log(NULL, AV_LOG_ERROR, "Midi malloc fail\n");
		return AVERROR(ENOMEM);
	}
	avio_read(s->pb, buf, size);
	midi_ptr = Midi_OpenBuffer(buf, size);
	if(!midi_ptr) {
		av_log(NULL, AV_LOG_ERROR, "Midi_OpenBuffer fail\n");
		return AVERROR(ENOMEM);
	}
	info= Midi_GetInfo(midi_ptr);
	if (info) {
		duration = 1000 * 1000 * (int64_t)info->approx_total_samples ;
		av_log(NULL, AV_LOG_VERBOSE, "-------midi approx_total_samples:%d------!\n", info->approx_total_samples);
		av_log(NULL, AV_LOG_VERBOSE, "-------midi duration:%lld------!\n", duration);
		s->duration = duration / ((int64_t)st->codecpar->sample_rate);
		av_log(NULL, AV_LOG_VERBOSE, "---s->duration:%lld!---\n",s->duration);
	}
	midi->midi_ptr = midi_ptr;
	if (buf) {
		free(buf);
		buf = NULL;
	}
	return ret;
}

static int midi_read_packet(AVFormatContext *s, AVPacket *pkt)
{    
	MidiDemuxContext *midi = s->priv_data;
	int ret = 0;
	struct Midi_Info *info;

	if (midi->midi_ptr == NULL) {
		av_log(NULL, AV_LOG_ERROR, "midi_ptr is null\n");
		return -1;
	}

	ret = av_new_packet(pkt, MIDI_SAMPLE_SIZE);
	if (ret < 0)
		return ret;

	pkt->stream_index = 0;
	pkt->flags   |= AV_PKT_FLAG_KEY;
	ret = Midi_GetOutput(midi->midi_ptr, (int8_t *)pkt->data, MIDI_SAMPLE_SIZE);
	if (ret <= 0) {
		av_packet_unref(pkt);
		av_log(NULL, AV_LOG_ERROR, "Midi_GetOutput fail\n");
		midi_read_close(s);
		return AVERROR_EOF;
	}
	info = Midi_GetInfo(midi->midi_ptr);
	if(!info) {
		av_packet_unref(pkt);
		av_log(NULL, AV_LOG_ERROR, "Midi_GetInfo fail\n");
		midi_read_close(s);
		return -1;
	}
	pkt->size = MIDI_SAMPLE_SIZE;
	pkt->duration = (int64_t) MIDI_SAMPLE_SIZE;
	pkt->pts = (int64_t)info->current_sample;
	return ret;
}

static int midi_read_seek(AVFormatContext *s, int stream_index, int64_t timestamp, int flags)
{
	MidiDemuxContext *midi = s->priv_data;
	int ret;
	struct Midi_Info *info;
	int64_t time_us = 0;
	int64_t pos = 0;

	if(midi->midi_ptr == NULL) {
		av_log(NULL, AV_LOG_ERROR, "midi_ptr is null\n");
		return -1;
	}

	if(timestamp < 0) {
		timestamp = 0;
	}

	av_log(NULL, AV_LOG_VERBOSE, "---timestamp:%lld!---\n",timestamp);
	time_us = (timestamp  / MIDI_SAMPLE_RATE) * 1000 * 1000 ;
	av_log(NULL, AV_LOG_VERBOSE, "---time:%lld! us---\n",time_us);
	info = Midi_GetInfo(midi->midi_ptr);
	pos = time_us  * ((int64_t)info->approx_total_samples) / s->duration;
	if (pos > info->approx_total_samples)
		pos = info->approx_total_samples;
	ret = Midi_FastSeek(midi->midi_ptr, &pos);
	info = Midi_GetInfo(midi->midi_ptr);
	av_log(NULL, AV_LOG_VERBOSE, "after seek:current samples %d,approx_total_samples %d\n", \
		info->current_sample,info->approx_total_samples);
	return ret;
}

AVInputFormat ff_midi_demuxer = {
	.name           = "midi",
	.long_name      = NULL_IF_CONFIG_SMALL("midi"),
	.priv_data_size = sizeof(MidiDemuxContext),
	.read_probe     = midi_probe,
	.read_header    = midi_read_header,
	.read_packet    = midi_read_packet,
	.read_close     = midi_read_close,
	.read_seek     = midi_read_seek,
	.priv_class     = &midi_demuxer_class,
};
