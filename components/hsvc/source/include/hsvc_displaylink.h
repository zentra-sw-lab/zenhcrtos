/**
 * @file
 * @brief                Hichip DisplayLink Service
 * @par Copyright(c):    Hichip Semiconductor (c) 2023
 */

#ifndef __HSVC_DISPLAYLINK_H__
#define __HSVC_DISPLAYLINK_H__

#include <stdbool.h>
#include <stdint.h>

#include "hsvc_com.h"

#ifdef __cplusplus
extern "C" {
#endif

#define HSVC_DISPLAYLINK_SERVICE "DisplayLink"

typedef enum {
	HSVC_DISPLAYLINK_STATE_IDLE = 0,
	HSVC_DISPLAYLINK_STATE_STARTING,
	HSVC_DISPLAYLINK_STATE_WAIT_HOST,
	HSVC_DISPLAYLINK_STATE_WAIT_STREAM,
	HSVC_DISPLAYLINK_STATE_RUNNING,
	HSVC_DISPLAYLINK_STATE_RECONFIGURING,
	HSVC_DISPLAYLINK_STATE_RECOVERING,
	HSVC_DISPLAYLINK_STATE_ERROR,
	HSVC_DISPLAYLINK_STATE_STOPPING,
} HsvcDisplayLinkState;

typedef enum {
	HSVC_DISPLAYLINK_AUDIO_MODE_STEREO = 0,
	HSVC_DISPLAYLINK_AUDIO_MODE_MONO_DOWNMIX,
	HSVC_DISPLAYLINK_AUDIO_MODE_SWAP,
	HSVC_DISPLAYLINK_AUDIO_MODE_INVERT_RIGHT,
} HsvcDisplayLinkAudioMode;

typedef enum {
	HSVC_DISPLAYLINK_CODEC_UNKNOWN = 0,
	HSVC_DISPLAYLINK_CODEC_MJPEG,
	HSVC_DISPLAYLINK_CODEC_H264,
} HsvcDisplayLinkCodecType;

typedef enum {
	HSVC_DISPLAYLINK_VDEC_PROFILE_CURRENT = 0,
	HSVC_DISPLAYLINK_VDEC_PROFILE_MINIMAL = 1,
	HSVC_DISPLAYLINK_VDEC_PROFILE_HSVC = 2,
	HSVC_DISPLAYLINK_VDEC_PROFILE_UVC_JPEG = 3,
	HSVC_DISPLAYLINK_VDEC_PROFILE_CAMERA_LIKE = 4,
	HSVC_DISPLAYLINK_VDEC_PROFILE_LEGACY = 5,
} HsvcDisplayLinkVdecProfile;

typedef enum {
	HSVC_DISPLAYLINK_ERR_NONE = 0,
	HSVC_DISPLAYLINK_ERR_INIT_FAILED,
	HSVC_DISPLAYLINK_ERR_USB_INIT_FAILED,
	HSVC_DISPLAYLINK_ERR_FRAMEBUFFER_FAILED,
	HSVC_DISPLAYLINK_ERR_VDEC_FAILED,
	HSVC_DISPLAYLINK_ERR_STREAM_SYNC_LOST,
	HSVC_DISPLAYLINK_ERR_STREAM_TIMEOUT,
	HSVC_DISPLAYLINK_ERR_DECODE_FAILED,
	HSVC_DISPLAYLINK_ERR_RECOVERY_FAILED,
} HsvcDisplayLinkErrorType;

typedef enum {
	HSVC_DISPLAYLINK_MSG_START = 0x1000,
	HSVC_DISPLAYLINK_MSG_STOP,
	HSVC_DISPLAYLINK_MSG_SET_AUDIO_MODE,
	HSVC_DISPLAYLINK_MSG_SET_VDEC_PROFILE,
	HSVC_DISPLAYLINK_MSG_GET_RUNTIME_STATUS,
} HsvcDisplayLinkMsgType;

typedef enum {
	HSVC_DISPLAYLINK_NOTIFY_STATE_CHANGED = 0,
	HSVC_DISPLAYLINK_NOTIFY_CONNECTION_CHANGED,
	HSVC_DISPLAYLINK_NOTIFY_STREAM_CONFIG_CHANGED,
	HSVC_DISPLAYLINK_NOTIFY_ERROR,
	HSVC_DISPLAYLINK_NOTIFY_AUDIO_STATE_CHANGED,
} HsvcDisplayLinkNotifyType;

typedef struct {
	HsvcDisplayLinkAudioMode mode;
} HsvcDisplayLinkSetAudioModeReq;

typedef struct {
	HsvcDisplayLinkVdecProfile profile;
} HsvcDisplayLinkSetVdecProfileReq;

typedef struct {
	HsvcDisplayLinkCodecType codec;
	uint16_t width;
	uint16_t height;
	uint16_t fps;
	uint16_t flags;
	uint32_t bitrate;
} HsvcDisplayLinkStreamInfo;

typedef struct {
	bool connected;
	bool hasFirstFrame;
	bool isRecovering;
	bool hasError;
	HsvcDisplayLinkErrorType lastError;
	uint32_t uptimeMs;
	HsvcDisplayLinkState state;
	HsvcDisplayLinkAudioMode audioMode;
	HsvcDisplayLinkVdecProfile vdecProfile;
	HsvcDisplayLinkStreamInfo streamInfo;
} HsvcDisplayLinkRuntimeStatus;

typedef struct {
	HsvcDisplayLinkNotifyType notifyType;
	HsvcDisplayLinkState oldState;
	HsvcDisplayLinkState newState;
	bool connected;
	HsvcDisplayLinkAudioMode audioMode;
	HsvcDisplayLinkErrorType error;
	HsvcDisplayLinkStreamInfo streamInfo;
	char reason[64];
} HsvcDisplayLinkNotifyTopic;

#ifdef __cplusplus
}
#endif

#endif /* __HSVC_DISPLAYLINK_H__ */
