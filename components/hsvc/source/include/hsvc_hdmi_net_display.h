/**
* @file
* @brief                Hichip HDMI Net Display Service
*/

#ifndef __HSVC_HDMI_NET_DISPLAY_H__
#define __HSVC_HDMI_NET_DISPLAY_H__

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "hsvc_com.h"

#ifdef __cplusplus
extern "C" {
#endif

#define HSVC_HDMI_NET_DISPLAY_SERVICE "HDMI_NET_DISPLAY"

typedef enum {
	HSVC_HDMI_NET_DISPLAY_ROLE_SOURCE = 0,
	HSVC_HDMI_NET_DISPLAY_ROLE_SINK,
} HsvcHdmiNetDisplayRole;

typedef enum {
	HSVC_HDMI_NET_DISPLAY_TRANSPORT_TCP = 0,
	HSVC_HDMI_NET_DISPLAY_TRANSPORT_UDP,
	HSVC_HDMI_NET_DISPLAY_TRANSPORT_KCP,
} HsvcHdmiNetDisplayTransportMode;

typedef enum {
	HSVC_HDMI_NET_DISPLAY_ENC_MJPEG = 0,
	HSVC_HDMI_NET_DISPLAY_ENC_H264,
} HsvcHdmiNetDisplayEncType;

typedef enum {
	HSVC_HDMI_NET_DISPLAY_VIDEO_PATH_TO_HDMI_TX = 0,
	HSVC_HDMI_NET_DISPLAY_VIDEO_PATH_TO_DE,
	HSVC_HDMI_NET_DISPLAY_VIDEO_PATH_TO_OSD,
	HSVC_HDMI_NET_DISPLAY_VIDEO_PATH_TO_KSHM,
	HSVC_HDMI_NET_DISPLAY_VIDEO_PATH_TO_DE_ROTATE,
	HSVC_HDMI_NET_DISPLAY_VIDEO_PATH_TO_DE_AND_KSHM,
	HSVC_HDMI_NET_DISPLAY_VIDEO_PATH_TO_DE_ROTATE_AND_KSHM,
} HsvcHdmiNetDisplayVideoPath;

typedef uint32_t HsvcHdmiNetDisplayAudioPath;

/*
 * Hsvc audioPath uses HDMI_RX "new framework" audio data path encoding:
 *   - bit 31: HDMI_RX_AUDIO_NEW_FRAMEWORK_FLAG
 *   - bits [0..(HDMI_RX_AUDIO_INPUT_SHIFT-1)]: AUDIO_OUTPUT_* bitmask
 *   - bits [HDMI_RX_AUDIO_INPUT_SHIFT..30]: HDMI_RX audio input bits
 */
#define HSVC_HDMI_NET_DISPLAY_AUDIO_INPUT_SHIFT (16u)
#define HSVC_HDMI_NET_DISPLAY_AUDIO_NEW_FRAMEWORK_FLAG (0x80000000u)

#define HSVC_HDMI_NET_DISPLAY_AUDIO_INPUT_DIRECT (0u)
#define HSVC_HDMI_NET_DISPLAY_AUDIO_INPUT_I2SI (1u << 0)
#define HSVC_HDMI_NET_DISPLAY_AUDIO_INPUT_I2SIB (1u << 1)
#define HSVC_HDMI_NET_DISPLAY_AUDIO_INPUT_SPDIF (1u << 2)

#define HSVC_HDMI_NET_DISPLAY_AUDIO_OUTPUT_BYPASS_TO_HDMI_TX (1u << 0)
#define HSVC_HDMI_NET_DISPLAY_AUDIO_OUTPUT_BYPASS_TO_I2SO (1u << 1)
#define HSVC_HDMI_NET_DISPLAY_AUDIO_OUTPUT_BYPASS_TO_I2SOB (1u << 2)
#define HSVC_HDMI_NET_DISPLAY_AUDIO_OUTPUT_BYPASS_TO_SPDIF (1u << 3)
#define HSVC_HDMI_NET_DISPLAY_AUDIO_OUTPUT_I2SI_BYPASS_TO_I2SO (1u << 4)
#define HSVC_HDMI_NET_DISPLAY_AUDIO_OUTPUT_I2SI_BYPASS_TO_SPIDF (1u << 5)
#define HSVC_HDMI_NET_DISPLAY_AUDIO_OUTPUT_I2SI_BYPASS_TO_HDMI_TX (1u << 6)
#define HSVC_HDMI_NET_DISPLAY_AUDIO_OUTPUT_I2SIB_BYPASS_TO_I2SOB (1u << 7)
#define HSVC_HDMI_NET_DISPLAY_AUDIO_OUTPUT_I2SIB_BYPASS_TO_SPIDF (1u << 8)
#define HSVC_HDMI_NET_DISPLAY_AUDIO_OUTPUT_I2SIB_BYPASS_TO_HDMI_TX (1u << 9)
#define HSVC_HDMI_NET_DISPLAY_AUDIO_OUTPUT_KSHM (1u << 10)
#define HSVC_HDMI_NET_DISPLAY_AUDIO_OUTPUT_HDMI_TX (1u << 11)
#define HSVC_HDMI_NET_DISPLAY_AUDIO_OUTPUT_I2SO (1u << 12)
#define HSVC_HDMI_NET_DISPLAY_AUDIO_OUTPUT_I2SOB (1u << 13)
#define HSVC_HDMI_NET_DISPLAY_AUDIO_OUTPUT_SPDIF (1u << 14)

#define HSVC_HDMI_NET_DISPLAY_AUDIO_INPUT_SHIFTED(v) \
	((uint32_t)(v) << HSVC_HDMI_NET_DISPLAY_AUDIO_INPUT_SHIFT)

static inline HsvcHdmiNetDisplayAudioPath
hsvc_hdmi_net_display_audio_data_path_new(uint32_t input, uint32_t output)
{
	return HSVC_HDMI_NET_DISPLAY_AUDIO_NEW_FRAMEWORK_FLAG | output |
	       HSVC_HDMI_NET_DISPLAY_AUDIO_INPUT_SHIFTED(input);
}

/* keep old disable numeric value for compatibility with apps passing 0xFFFF */
#define HSVC_HDMI_NET_DISPLAY_AUDIO_PATH_DISABLE (0xFFFFu)

typedef enum {
	HSVC_HDMI_NET_DISPLAY_STATE_IDLE = 0,
	HSVC_HDMI_NET_DISPLAY_STATE_RUNNING,
	HSVC_HDMI_NET_DISPLAY_STATE_ERROR,
} HsvcHdmiNetDisplayState;

typedef enum {
	HSVC_HDMI_NET_DISPLAY_MSG_START_SOURCE = 0x1000,
	HSVC_HDMI_NET_DISPLAY_MSG_START_SINK,
	HSVC_HDMI_NET_DISPLAY_MSG_STOP,
	HSVC_HDMI_NET_DISPLAY_MSG_GET_STATUS,
	HSVC_HDMI_NET_DISPLAY_MSG_SET_H264_ENC_PARAM,
	HSVC_HDMI_NET_DISPLAY_MSG_REQUEST_H264_IDR,
	HSVC_HDMI_NET_DISPLAY_MSG_SET_DEBUG,
	HSVC_HDMI_NET_DISPLAY_MSG_SET_VIDDEC_SHOW_MOSAIC_ON_ERR,
	HSVC_HDMI_NET_DISPLAY_MSG_SET_AP_B2U_FLAGS,
	HSVC_HDMI_NET_DISPLAY_MSG_SET_H264_ADAPT_FIELDS,
	HSVC_HDMI_NET_DISPLAY_MSG_PAIR_INJECT_EDID,
	HSVC_HDMI_NET_DISPLAY_MSG_PAIR_READ_SSID,
} HsvcHdmiNetDisplayMsgType;

/** Bitmask for optional verbose logs (see hdmi_net_display / display_source). */
#define HSVC_HDMI_NET_DISPLAY_DEBUG_NONE (0u)
#define HSVC_HDMI_NET_DISPLAY_DEBUG_ALL (0xFFFFFFFFu)
#define HSVC_HDMI_NET_DISPLAY_DEBUG_MSG (1u << 0)
#define HSVC_HDMI_NET_DISPLAY_DEBUG_WORKER (1u << 1)
#define HSVC_HDMI_NET_DISPLAY_DEBUG_SOURCE (1u << 2)
#define HSVC_HDMI_NET_DISPLAY_DEBUG_H264_ENC (1u << 3)
#define HSVC_HDMI_NET_DISPLAY_DEBUG_NETWORK (1u << 4)
#define HSVC_HDMI_NET_DISPLAY_DEBUG_AUDIO (1u << 5)
/** Frame interval spike logs: [HND][SRC]/[HND][SEND]/[HND][SNK] (default off). */
#define HSVC_HDMI_NET_DISPLAY_DEBUG_FRAME_JITTER (1u << 6)
/** Periodic fps/bitrate stats: [v]/[a] (default off). */
#define HSVC_HDMI_NET_DISPLAY_DEBUG_FRAME_RATE (1u << 7)

typedef struct {
	uint32_t mask;
} HsvcHdmiNetDisplayDebugReq;

#define HSVC_HDMI_NET_DISPLAY_H264_ADAPT_FIELD_NONE (0u)
#define HSVC_HDMI_NET_DISPLAY_H264_ADAPT_FIELD_BPS (1u << 0)
#define HSVC_HDMI_NET_DISPLAY_H264_ADAPT_FIELD_INTRA_RATE (1u << 1)
#define HSVC_HDMI_NET_DISPLAY_H264_ADAPT_FIELD_INTRA_QP (1u << 2)
#define HSVC_HDMI_NET_DISPLAY_H264_ADAPT_FIELD_ALL \
	(HSVC_HDMI_NET_DISPLAY_H264_ADAPT_FIELD_BPS | \
	 HSVC_HDMI_NET_DISPLAY_H264_ADAPT_FIELD_INTRA_RATE | \
	 HSVC_HDMI_NET_DISPLAY_H264_ADAPT_FIELD_INTRA_QP)

/** Matches kernel HDCP_KEY_LEN; plaintext key uses hdcpKeyEncrypted == 0. */
#define HSVC_HDMI_NET_DISPLAY_HDCP_KEY_LEN 286

typedef enum {
	HSVC_HDMI_NET_DISPLAY_NOTIFY_STATE = 0,
	HSVC_HDMI_NET_DISPLAY_NOTIFY_ERROR,
	HSVC_HDMI_NET_DISPLAY_NOTIFY_HDMI_RX_PLUGIN,
	HSVC_HDMI_NET_DISPLAY_NOTIFY_HDMI_RX_PLUGOUT,
} HsvcHdmiNetDisplayNotifyType;

typedef struct {
	HsvcHdmiNetDisplayTransportMode transportMode;
	HsvcHdmiNetDisplayEncType encType;
	HsvcHdmiNetDisplayAudioPath audioPath;
	HsvcHdmiNetDisplayVideoPath videoPath;
	int audioCache;
	int videoCache;
	char serverIp[16];
	int hdmiPort;
	int idrInterval;
	int idrSize; /* H264 IDR payload size limit in KB, 0 disables adaptive control. */
	int bitPerSecond; /* H264 startup bitrate in bps, 0 uses runtime default. */
	int fixedIntraQp; /* H264 fixed intra QP, 0 uses runtime default. */
	uint32_t h264AdaptFieldMask; /* HSVC_HDMI_NET_DISPLAY_H264_ADAPT_FIELD_*. */
	bool broadcastMode; /* UDP data path sends to serverIp as a broadcast address. */
	/** When false, ignore sink CONGESTION (IDR request) on the H264 ctrl TCP channel. */
	bool handleSinkIdrRequest;
	/** When true, apply hdcpKey via HDMI_RX_SET_HDCP_KEY before HDMI_RX_START. */
	bool hdcpKeyValid;
	uint8_t hdcpKeyEncrypted;
	uint32_t hdcpKeySeed;
	uint8_t hdcpKey[HSVC_HDMI_NET_DISPLAY_HDCP_KEY_LEN];
} HsvcHdmiNetDisplaySourceStartReq;

typedef struct {
	HsvcHdmiNetDisplayTransportMode transportMode;
	bool broadcastMode; /* UDP broadcast mode disables one-to-one control channel. */
} HsvcHdmiNetDisplaySinkStartReq;

typedef struct {
	int intraPicRate;
	int bitPerSecond;
	int qpMin;
	int qpMax;
	int qpHdr;
	int fixedIntraQp;
} HsvcHdmiNetDisplayH264EncParamReq;

typedef struct {
	uint32_t fieldMask; /* HSVC_HDMI_NET_DISPLAY_H264_ADAPT_FIELD_*. */
} HsvcHdmiNetDisplayH264AdaptFieldReq;

/** HSVC_HDMI_NET_DISPLAY_MSG_SET_VIDDEC_SHOW_MOSAIC_ON_ERR (sink role only). */
typedef struct {
	int enable;
} HsvcHdmiNetDisplayViddecShowMosaicOnErrReq;

/** HSVC_HDMI_NET_DISPLAY_MSG_SET_AP_B2U_FLAGS (AP mode only). */
typedef struct {
	uint8_t srcFlags;
	uint8_t fwdFlags;
} HsvcHdmiNetDisplayApB2uFlagsReq;

/** CEA vendor payload limit for pair SSID (OUI/magic/ver/len overhead). */
#define HSVC_HDMI_NET_DISPLAY_PAIR_SSID_MAX 22

/** HSVC_HDMI_NET_DISPLAY_MSG_PAIR_INJECT_EDID (source / HDMI RX). */
typedef struct {
	char ssid[HSVC_HDMI_NET_DISPLAY_PAIR_SSID_MAX + 1];
} HsvcHdmiNetDisplayPairInjectEdidReq;

/**
 * HSVC_HDMI_NET_DISPLAY_MSG_PAIR_READ_SSID response (sink / HDMI TX).
 * result: 0=pair hit, 1=EDID present but not pair, <0=error/no EDID.
 */
typedef struct {
	int result;
	char ssid[HSVC_HDMI_NET_DISPLAY_PAIR_SSID_MAX + 1];
} HsvcHdmiNetDisplayPairReadSsidResp;

/** Build default SSID string from MAC: HND-AABBCCDDEEFF. */
void hsvc_hdmi_net_display_ssid_from_mac(const uint8_t mac[6], char *ssid,
					 size_t ssid_size);

typedef struct {
	int ret;
	HsvcHdmiNetDisplayState state;
	HsvcHdmiNetDisplayRole role;
	HsvcHdmiNetDisplayTransportMode transportMode;
	HsvcHdmiNetDisplayEncType encType;
	int lastError;
	bool running;
	bool connected;
	bool audioOnlyNoVideo;
	/** Source role: HDMI RX cable insert state (updated by display_source). */
	bool hdmiRxPlugIn;
	char serverIp[16];
} HsvcHdmiNetDisplayStatus;

typedef struct {
	HsvcHdmiNetDisplayNotifyType notifyType;
	HsvcHdmiNetDisplayStatus status;
} HsvcHdmiNetDisplayNotifyTopic;

/**
 * Source app publishes RX hotplug after HDMI_RX_START; display_source does not
 * register hudi RX events (STOP would block further plug notifications).
 */
void hsvc_hdmi_net_display_publish_hdmi_rx_hotplug(bool plugged_in);

#ifdef __cplusplus
}
#endif

#endif
