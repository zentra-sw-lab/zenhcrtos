/*
 * adec_speed_test - 音频解码速度测试
 * 使用 FFmpeg demuxer/parser 读取音频帧，libhavcodec 解码，估算 CPU 占用率
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <sys/time.h>

#include <libavformat/avformat.h>
#include <libavcodec/codec_id.h>
#include <libavutil/time.h>

#include <kernel/ld.h>
#include <kernel/dynload.h>
#include <kernel/lib/console.h>

#include "adec_plugin_abi.h"

#ifndef MKTAG
#define MKTAG(a,b,c,d) ((a) | ((b) << 8) | ((c) << 16) | ((unsigned)(d) << 24))
#endif

#define BUFFER_DURATION_SEC  10
#define MAX_PACKETS          2048
#define MAX_PACKET_SIZE      (256 * 1024)

typedef struct {
	uint8_t *data;
	int size;
	int64_t duration;  /* 时长，time_base 单位 */
	int64_t pts;
} buffered_packet_t;

static enum DYNLOAD_SECTION_ID codectype_to_section_id(aCodecType codectype)
{
	switch (codectype) {
	case CODEC_TYPE_MP3:   return DYNLOAD_SECTION_ID_MP3;
	case CODEC_TYPE_AAC:   return DYNLOAD_SECTION_ID_AAC;
	case CODEC_TYPE_AACEL: return DYNLOAD_SECTION_ID_AACELD;
	case CODEC_TYPE_AC3:   return DYNLOAD_SECTION_ID_AC3;
	case CODEC_TYPE_EAC3:  return DYNLOAD_SECTION_ID_EAC3;
	case CODEC_TYPE_PCM:   return DYNLOAD_SECTION_ID_PCM;
	case CODEC_TYPE_FLAC:  return DYNLOAD_SECTION_ID_FLAC;
	case CODEC_TYPE_VORBIS: return DYNLOAD_SECTION_ID_VORBIS;
	case CODEC_TYPE_BYE:   return DYNLOAD_SECTION_ID_WMA;
	case CODEC_TYPE_WMAPRO: return DYNLOAD_SECTION_ID_WMAPRO;
	case CODEC_TYPE_OPUS:  return DYNLOAD_SECTION_ID_OPUS;
	case CODEC_TYPE_RA:    return DYNLOAD_SECTION_ID_RA;
	case CODEC_TYPE_RA_144: return DYNLOAD_SECTION_ID_RA_144;
	case CODEC_TYPE_RA_288: return DYNLOAD_SECTION_ID_RA_288;
	case CODEC_TYPE_ALAC:  return DYNLOAD_SECTION_ID_ALAC;
	case CODEC_TYPE_G729:  return DYNLOAD_SECTION_ID_G729;
	case CODEC_TYPE_GSM:   return DYNLOAD_SECTION_ID_GSM;
	case CODEC_TYPE_SPEEX: return DYNLOAD_SECTION_ID_SPEEX;
	case CODEC_TYPE_SIPR:  return DYNLOAD_SECTION_ID_SIPR;
	case CODEC_TYPE_TAK:   return DYNLOAD_SECTION_ID_TAK;
	case CODEC_TYPE_TTA:   return DYNLOAD_SECTION_ID_TTA;
	case CODEC_TYPE_MACE:  return DYNLOAD_SECTION_ID_MACE;
	case CODEC_TYPE_RALF:  return DYNLOAD_SECTION_ID_RALF;
	case CODEC_TYPE_WAVPACK: return DYNLOAD_SECTION_ID_WAVPACK;
	case CODEC_TYPE_APE:   return DYNLOAD_SECTION_ID_APE;
	default:               return DYNLOAD_SECTION_ID_NONE;
	}
}

/* AVCodecID (FFmpeg) 与 HC_AVCODEC_ID 数值兼容，此处用 long 统一 */
static aCodecType codec_id_to_type(long codec_id, uint32_t codec_tag)
{
	switch (codec_id) {
	case AV_CODEC_ID_MP1:
	case AV_CODEC_ID_MP2:
	case AV_CODEC_ID_MP3:
		return CODEC_TYPE_MP3;
	case AV_CODEC_ID_AAC:
	case AV_CODEC_ID_AAC_LATM:
		if (codec_tag == MKTAG('e', 'l', 'f', ' '))
			return CODEC_TYPE_AACEL;
		return CODEC_TYPE_AAC;
	case AV_CODEC_ID_PCM_S16LE:
	case AV_CODEC_ID_PCM_S16BE:
	case AV_CODEC_ID_PCM_U16LE:
	case AV_CODEC_ID_PCM_U16BE:
	case AV_CODEC_ID_PCM_S8:
	case AV_CODEC_ID_PCM_U8:
	case AV_CODEC_ID_PCM_S32LE:
	case AV_CODEC_ID_PCM_S32BE:
	case AV_CODEC_ID_PCM_U32LE:
	case AV_CODEC_ID_PCM_U32BE:
	case AV_CODEC_ID_PCM_S24LE:
	case AV_CODEC_ID_PCM_S24BE:
	case AV_CODEC_ID_PCM_U24LE:
	case AV_CODEC_ID_PCM_U24BE:
	case AV_CODEC_ID_PCM_S24DAUD:
	case AV_CODEC_ID_PCM_S16LE_PLANAR:
	case AV_CODEC_ID_PCM_F32BE:
	case AV_CODEC_ID_PCM_F32LE:
	case AV_CODEC_ID_PCM_S8_PLANAR:
	case AV_CODEC_ID_PCM_S24LE_PLANAR:
	case AV_CODEC_ID_PCM_S32LE_PLANAR:
	case AV_CODEC_ID_PCM_S16BE_PLANAR:
	case AV_CODEC_ID_PCM_LXF:
	case AV_CODEC_ID_PCM_MULAW:
	case AV_CODEC_ID_PCM_ALAW:
	case AV_CODEC_ID_PCM_VIDC:
	case AV_CODEC_ID_PCM_SGA:
	case AV_CODEC_ID_PCM_F64BE:
	case AV_CODEC_ID_PCM_F64LE:
	case AV_CODEC_ID_PCM_DVD:
		return CODEC_TYPE_PCM;
	case AV_CODEC_ID_AC3:
		return CODEC_TYPE_AC3;
	case AV_CODEC_ID_EAC3:
		return CODEC_TYPE_EAC3;
	case AV_CODEC_ID_WMAV1:
	case AV_CODEC_ID_WMAV2:
		return CODEC_TYPE_BYE;
	case AV_CODEC_ID_FLAC:
		return CODEC_TYPE_FLAC;
	case AV_CODEC_ID_VORBIS:
		return CODEC_TYPE_VORBIS;
	case AV_CODEC_ID_OPUS:
		return CODEC_TYPE_OPUS;
	case AV_CODEC_ID_COOK:
		return CODEC_TYPE_RA;
	case AV_CODEC_ID_ALAC:
		return CODEC_TYPE_ALAC;
	case AV_CODEC_ID_RA_144:
		return CODEC_TYPE_RA_144;
	case AV_CODEC_ID_RA_288:
		return CODEC_TYPE_RA_288;
	case AV_CODEC_ID_G729:
		return CODEC_TYPE_G729;
	case AV_CODEC_ID_GSM:
	case AV_CODEC_ID_GSM_MS:
		return CODEC_TYPE_GSM;
	case AV_CODEC_ID_SPEEX:
		return CODEC_TYPE_SPEEX;
	case AV_CODEC_ID_SIPR:
		return CODEC_TYPE_SIPR;
	case AV_CODEC_ID_TAK:
		return CODEC_TYPE_TAK;
	case AV_CODEC_ID_TTA:
		return CODEC_TYPE_TTA;
	case AV_CODEC_ID_MACE3:
	case AV_CODEC_ID_MACE6:
		return CODEC_TYPE_MACE;
	case AV_CODEC_ID_RALF:
		return CODEC_TYPE_RALF;
	case AV_CODEC_ID_WAVPACK:
		return CODEC_TYPE_WAVPACK;
	case AV_CODEC_ID_WMAPRO:
	case AV_CODEC_ID_XMA1:
	case AV_CODEC_ID_XMA2:
		return CODEC_TYPE_WMAPRO;
	case AV_CODEC_ID_APE:
		return CODEC_TYPE_APE;
	default:
		return (aCodecType)-1;
	}
}

/* 参考 auddec.c get_adecoder_plugin：遍历 .padec.plugin 段 */
static int get_adecoder_plugin(aCodecType type, struct adecoder *padec)
{
	unsigned long padec_start = (unsigned long)&_padec_start;
	unsigned long padec_end = (unsigned long)&_padec_end;
	struct adecoder *padeccur = (struct adecoder *)padec_start;

	if (type == (aCodecType)-1 || !padec)
		return -ENODEV;

	while ((unsigned long)padeccur < padec_end) {
		if (padeccur->type == type) {
			memcpy(padec, padeccur, sizeof(struct adecoder));
			return dynload_builtin_section(codectype_to_section_id(type));
		}
		padeccur++;
	}
	return -ENODEV;
}

static int adec_speed_test_cmd(int argc, char *argv[])
{
	AVFormatContext *fmt_ctx = NULL;
	AVPacket *pkt = NULL;
	AVStream *astream = NULL;
	int astream_idx = -1;
	int err, i, npackets = 0;
	buffered_packet_t *packets = NULL;
	int64_t buffer_duration_limit;
	int64_t total_duration = 0;
	struct acodec actx = {0};
	struct adecoder adec = {0};
	struct apacket inpkt = {0};
	struct aframe outframe = {0};
	uint8_t *outbuf = NULL;
	int outbuf_size = 256 * 1024;
	struct timeval tv_start, tv_end;
	double decode_time_ms, stream_duration_ms;
	double cpu_pct;

	if (argc < 2) {
		printf("Usage: adec_speed_test <file_path>\n");
		return -1;
	}

	err = avformat_open_input(&fmt_ctx, argv[1], NULL, NULL);
	if (err < 0) {
		printf("avformat_open_input failed: %d\n", err);
		return -1;
	}

	err = avformat_find_stream_info(fmt_ctx, NULL);
	if (err < 0) {
		printf("avformat_find_stream_info failed: %d\n", err);
		avformat_close_input(&fmt_ctx);
		return -1;
	}

	for (i = 0; i < (int)fmt_ctx->nb_streams; i++) {
		if (fmt_ctx->streams[i]->codecpar->codec_type == AVMEDIA_TYPE_AUDIO) {
			astream_idx = i;
			astream = fmt_ctx->streams[i];
			break;
		}
	}
	if (astream_idx < 0 || !astream) {
		printf("No audio stream found\n");
		avformat_close_input(&fmt_ctx);
		return -1;
	}

	/* 缓冲时长：10 秒或文件实际时长 */
	if (fmt_ctx->duration != AV_NOPTS_VALUE && fmt_ctx->duration > 0)
		buffer_duration_limit = (int64_t)BUFFER_DURATION_SEC * AV_TIME_BASE;
	else
		buffer_duration_limit = (int64_t)BUFFER_DURATION_SEC * AV_TIME_BASE;

	packets = calloc(MAX_PACKETS, sizeof(buffered_packet_t));
	if (!packets) {
		printf("malloc packets failed\n");
		avformat_close_input(&fmt_ctx);
		return -1;
	}

	pkt = av_packet_alloc();
	if (!pkt) {
		printf("av_packet_alloc failed\n");
		free(packets);
		avformat_close_input(&fmt_ctx);
		return -1;
	}

	while ((err = av_read_frame(fmt_ctx, pkt)) >= 0) {
		if (pkt->stream_index != astream_idx) {
			av_packet_unref(pkt);
			continue;
		}
		if (npackets >= MAX_PACKETS)
			break;

		int64_t dur = 0;
		if (pkt->duration > 0)
			dur = av_rescale_q(pkt->duration, astream->time_base, AV_TIME_BASE_Q);
		else if (astream->time_base.den && astream->time_base.num)
			dur = av_rescale_q(1, astream->time_base, AV_TIME_BASE_Q);

		if (total_duration + dur > buffer_duration_limit && buffer_duration_limit > 0)
			break;

		packets[npackets].data = malloc(pkt->size);
		if (!packets[npackets].data) {
			printf("malloc packet data failed\n");
			goto cleanup;
		}
		memcpy(packets[npackets].data, pkt->data, pkt->size);
		packets[npackets].size = pkt->size;
		packets[npackets].duration = dur;
		packets[npackets].pts = pkt->pts;
		total_duration += dur;
		npackets++;
		av_packet_unref(pkt);
	}

	if (npackets == 0) {
		printf("No audio packets read\n");
		goto cleanup;
	}

	stream_duration_ms = (double)total_duration / 1000.0; /* AV_TIME_BASE 为微秒 */
	printf("Buffered %d packets, stream duration: %.2f ms (%.2f s)\n",
	       npackets, stream_duration_ms, stream_duration_ms / 1000.0);

	aCodecType ctype = codec_id_to_type((long)astream->codecpar->codec_id,
	                                    astream->codecpar->codec_tag);
	if (ctype == (aCodecType)-1) {
		printf("Unsupported codec_id: %d\n", astream->codecpar->codec_id);
		goto cleanup;
	}

	err = get_adecoder_plugin(ctype, &adec);
	if (err < 0) {
		printf("get_adecoder_plugin failed, codec type %d\n", ctype);
		goto cleanup;
	}

	memset(&actx, 0, sizeof(actx));
	actx.codec_id = astream->codecpar->codec_id;
	actx.codec_tag = astream->codecpar->codec_tag;
	actx.channels = astream->codecpar->channels ?: 2;
	actx.sample_rate = astream->codecpar->sample_rate ?: 44100;
	actx.block_align = astream->codecpar->block_align;
	actx.bitdepth = astream->codecpar->bits_per_coded_sample;
	actx.extradata_size = astream->codecpar->extradata_size;
	if (actx.extradata_size > 0 && astream->codecpar->extradata) {
		actx.extradata = malloc(actx.extradata_size);
		if (actx.extradata)
			memcpy(actx.extradata, astream->codecpar->extradata, actx.extradata_size);
	}

	if (adec.init && adec.init(&actx) < 0) {
		printf("decoder init failed\n");
		if (actx.extradata) free(actx.extradata);
		goto cleanup;
	}

	outbuf = malloc(outbuf_size);
	if (!outbuf) {
		printf("malloc outbuf failed\n");
		if (adec.close) adec.close(&actx);
		if (actx.extradata) free(actx.extradata);
		goto cleanup;
	}
	outframe.data = outbuf;
	outframe.size = outbuf_size;

	gettimeofday(&tv_start, NULL);

	for (i = 0; i < npackets; i++) {
		inpkt.flag = 0;
		inpkt.data = packets[i].data;
		inpkt.size = packets[i].size;
		inpkt.dur = (int)(packets[i].duration / 1000);
		inpkt.pts = (int)packets[i].pts;

		do {
			int ret = adec.decode ? adec.decode(&actx, &inpkt, &outframe) : -1;
			if (ret != 0)
				break;
			/* 解码输出直接丢弃 */
		} while (actx.has_more_out);
	}

	/* EOS */
	inpkt.flag = 1;
	inpkt.data = NULL;
	inpkt.size = 0;
	do {
		int ret = adec.decode ? adec.decode(&actx, &inpkt, &outframe) : -1;
		if (ret != 0)
			break;
	} while (actx.has_more_out);

	gettimeofday(&tv_end, NULL);

	decode_time_ms = (tv_end.tv_sec - tv_start.tv_sec) * 1000.0 +
	                 (tv_end.tv_usec - tv_start.tv_usec) / 1000.0;
	cpu_pct = (stream_duration_ms > 0) ?
	          (decode_time_ms * 100.0 / stream_duration_ms) : 0;

	printf("Decode time: %.2f ms\n", decode_time_ms);
	printf("CPU usage (approx): %.2f%%\n", cpu_pct);

	if (adec.close)
		adec.close(&actx);
	if (actx.extradata)
		free(actx.extradata);
	free(outbuf);

cleanup:
	for (i = 0; i < npackets; i++) {
		if (packets[i].data)
			free(packets[i].data);
	}
	free(packets);
	av_packet_free(&pkt);
	avformat_close_input(&fmt_ctx);
	return 0;
}

CONSOLE_CMD(adec_speed_test, NULL, adec_speed_test_cmd, CONSOLE_CMD_MODE_SELF,
            "adec_speed_test <file_path> - audio decode speed test");
