#ifndef __DISPLAYLINK_TYPES_H__
#define __DISPLAYLINK_TYPES_H__

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
	DISPLAYLINK_STATE_IDLE = 0,
	DISPLAYLINK_STATE_STARTING,
	DISPLAYLINK_STATE_WAIT_HOST,
	DISPLAYLINK_STATE_WAIT_STREAM,
	DISPLAYLINK_STATE_RUNNING,
	DISPLAYLINK_STATE_RECONFIGURING,
	DISPLAYLINK_STATE_RECOVERING,
	DISPLAYLINK_STATE_ERROR,
	DISPLAYLINK_STATE_STOPPING,
} displaylink_state_t;

typedef enum {
	DISPLAYLINK_AUDIO_MODE_STEREO = 0,
	DISPLAYLINK_AUDIO_MODE_MONO_DOWNMIX,
	DISPLAYLINK_AUDIO_MODE_SWAP,
	DISPLAYLINK_AUDIO_MODE_INVERT_RIGHT,
} displaylink_audio_mode_t;

typedef enum {
	DISPLAYLINK_CODEC_UNKNOWN = 0,
	DISPLAYLINK_CODEC_MJPEG,
	DISPLAYLINK_CODEC_H264,
} displaylink_codec_t;

typedef enum {
	DISPLAYLINK_VDEC_PROFILE_CURRENT = 0,
	DISPLAYLINK_VDEC_PROFILE_MINIMAL = 1,
	DISPLAYLINK_VDEC_PROFILE_HSVC = 2,
	DISPLAYLINK_VDEC_PROFILE_UVC_JPEG = 3,
	DISPLAYLINK_VDEC_PROFILE_CAMERA_LIKE = 4,
	DISPLAYLINK_VDEC_PROFILE_LEGACY = 5,
} displaylink_vdec_profile_t;

typedef enum {
	DISPLAYLINK_ERR_NONE = 0,
	DISPLAYLINK_ERR_AUTH_FAILED,
	DISPLAYLINK_ERR_INIT_FAILED,
	DISPLAYLINK_ERR_USB_INIT_FAILED,
	DISPLAYLINK_ERR_FRAMEBUFFER_FAILED,
	DISPLAYLINK_ERR_VDEC_FAILED,
	DISPLAYLINK_ERR_STREAM_SYNC_LOST,
	DISPLAYLINK_ERR_STREAM_TIMEOUT,
	DISPLAYLINK_ERR_DECODE_FAILED,
	DISPLAYLINK_ERR_RECOVERY_FAILED,
} displaylink_error_t;

typedef struct {
	displaylink_codec_t codec;
	uint16_t width;
	uint16_t height;
	uint16_t fps;
	uint16_t flags;
	uint32_t bitrate;
} displaylink_stream_info_t;

typedef struct {
	bool connected;
	bool has_first_frame;
	bool is_recovering;
	bool has_error;
	displaylink_error_t last_error;
	uint32_t uptime_ms;
	displaylink_state_t state;
	displaylink_audio_mode_t audio_mode;
	displaylink_vdec_profile_t vdec_profile;
	displaylink_stream_info_t stream_info;
} displaylink_runtime_status_t;

#ifdef __cplusplus
}
#endif

#endif /* __DISPLAYLINK_TYPES_H__ */
