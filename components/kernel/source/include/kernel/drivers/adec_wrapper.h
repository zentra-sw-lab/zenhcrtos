#ifndef __APLUGIN_WRAPPER_H__
#define __APLUGIN_WRAPPER_H__

#include <kernel/drivers/snd.h>

#include <hcuapi/codec_id.h>

typedef enum
{
	cAudio_NoErr,

	cAudio_Failed,
	cAudio_BadArgument,
	cAudio_BadBye3Header,
	cAudio_BadPacketHeader,
	cAudio_BrokenFrame,
	cAudio_NoMoreFrames,
	cAudio_BadSamplingRate,
	cAudio_BadNumberOfChannels,
	cAudio_BadVersionNumber,
	cAudio_BadWeightingMode,
	cAudio_BadPacketization,

	cAudio_BadDRMType,
	cAudio_DRMFailed,
	cAudio_DRMUnsupported,

	cAudio_DemoExpired,

	cAudio_BadState,
	cAudio_Internal,
	cAudio_NoMoreDataThisTime,
	cAudio_NoMoreBuffer
} tAudioDecStatus;

typedef enum ACODEC_TYPE {
	CODEC_TYPE_NONE = -1,
	CODEC_TYPE_MP3  = 0,
	CODEC_TYPE_AAC,
	CODEC_TYPE_PCM,
	CODEC_TYPE_ADPCM,
	CODEC_TYPE_AMR,
	CODEC_TYPE_BYE,
	CODEC_TYPE_AC3,
	CODEC_TYPE_AC3_BS,
	CODEC_TYPE_EAC3,
	CODEC_TYPE_EAC3_BS,
	CODEC_TYPE_DTS,
	CODEC_TYPE_DTS_BS,
	CODEC_TYPE_VORBIS,
	CODEC_TYPE_FLAC,
	CODEC_TYPE_APE,
	CODEC_TYPE_OPUS,
	CODEC_TYPE_RA,
	CODEC_TYPE_RA_144,
	CODEC_TYPE_RA_288,
	CODEC_TYPE_AACEL,
	CODEC_TYPE_ALAC,
	CODEC_TYPE_WMAPRO,
	CODEC_TYPE_G729,
	CODEC_TYPE_GSM,
	CODEC_TYPE_SPEEX,
	CODEC_TYPE_SIPR,
	CODEC_TYPE_TAK,
	CODEC_TYPE_TTA,
	CODEC_TYPE_MACE,
	CODEC_TYPE_RALF,
	CODEC_TYPE_WAVPACK,
	CODEC_TYPE_MAX,
} aCodecType;

struct acodec {
	/* instans of audio decoder */
	void *codec;
	void *out_buf;
	int out_buf_size;

	void *merge_buf;
	int merge_buf_size;
	int merge_buf_valid;
	int merge_buf_pts;

	/* the current apkt is not be fully decoded,
	* need decoder again with old pkt */
	int has_more_out;
	int data_offset;

	/* informations from container */
	int8_t sync_mode;
	int8_t channels;
	int8_t bitdepth;
	int32_t block_align;
	int32_t sample_rate;
	int32_t bit_rate;
	int32_t frame_size;

	/* for pcm only */
	float scale;
	/* true: raw data  false: decoder ,pcm data */
	int8_t bypass;
	int8_t aac_first_flag;

	/* for flac only */
	uint16_t mini_blocksize;
	uint16_t maxi_blocksize;
	uint32_t mini_framesize;
	uint32_t maxi_framesize;

	uint32_t codec_id;
	uint32_t codec_tag;

	uint8_t *extradata;
	uint32_t extradata_size;

	uint64_t channel_layout;

	void *priv;
};

struct apacket {
	/* 0, es packet; 1, eos packet */
	uint32_t flag;
	int32_t dur;
	int32_t pts;
	//uint64_t dts;
	uint8_t *data;
	int32_t size;
};

struct aframe {
	uint8_t *data;
	uint32_t size;

	snd_pcm_access_t access;
	snd_pcm_format_t format;
	uint8_t bitdepth;
	uint8_t channels;
	uint8_t align;
	uint32_t rate;
	int32_t pts;
	int32_t dur;
};

struct adecoder {
	aCodecType type;

	int (*init)(struct acodec *ctx);
	int (*decode)(struct acodec *ctx, struct apacket *in, struct aframe *out);
	int (*flush)(struct acodec *ctx, int flush);
	int (*close)(struct acodec *ctx);
};

#define _adecoder_plugin(x) \
static const __attribute__((__used__)) __attribute__((section(".padec.plugin"))) struct adecoder x

#endif /*__APLUGIN_WRAPPER_H__*/
