#ifndef __HSVC_HDMI_NET_DISPLAY_RUNTIME_COMMON_H__
#define __HSVC_HDMI_NET_DISPLAY_RUNTIME_COMMON_H__

#include <stdint.h>

#define HSVC_HND_AUDIO_CTRL_PORT 7001
#define HSVC_HND_AUDIO_DATA_PORT 7002
#define HSVC_HND_VIDEO_CTRL_PORT 7003
#define HSVC_HND_VIDEO_DATA_PORT 7004

typedef enum {
	HSVC_HND_HDMI_TRANSPORT_TCP = 0,
	HSVC_HND_HDMI_TRANSPORT_UDP = 1,
	HSVC_HND_HDMI_TRANSPORT_KCP = 2,
} hsvc_hnd_hdmi_transport_mode_t;

typedef struct hsvc_hnd_udp_header {
	uint32_t magic;
	uint32_t seg_id;
	uint32_t seg_len;
	uint32_t seg_nums;
	uint32_t crc_val;
} hsvc_hnd_udp_header_t;

#define HSVC_HND_UDP_SEG_LENGTH 1472
#define HSVC_HND_UDP_MAX_PAYLOAD_LEN (HSVC_HND_UDP_SEG_LENGTH - sizeof(hsvc_hnd_udp_header_t))

/* UDP reassembly slot buffer cap (per slot). Receiver thread may use a larger
 * read buffer; reassembly only needs to hold one wire frame up to this size. */
#define HSVC_HND_REASSEMBLY_MAX_FRAME_SIZE (768u * 1024u)

#define HSVC_HND_DATA_TYPE_H264 (1<<0)
#define HSVC_HND_DATA_TYPE_JPEG (1<<1)

#define HSVC_HND_VIDEO_CTRL_MAGIC   0x686e6463u
#define HSVC_HND_VIDEO_CTRL_VERSION 1u

typedef enum {
	HSVC_HND_VIDEO_CTRL_MSG_CONGESTION    = 1,
	HSVC_HND_VIDEO_CTRL_MSG_RECOVERY      = 2,
	HSVC_HND_VIDEO_CTRL_MSG_KEEPALIVE     = 3,
	HSVC_HND_VIDEO_CTRL_MSG_KEEPALIVE_ACK = 4,
	/** Source -> sink: metric0 = 1 display on, 0 black screen (DIS_SET_WIN_ONOFF). */
	HSVC_HND_VIDEO_CTRL_MSG_DISPLAY_ONOFF = 5,
} hsvc_hnd_video_ctrl_msg_type_t;

typedef enum {
	HSVC_HND_VIDEO_CTRL_REASON_NONE          = 0,
	HSVC_HND_VIDEO_CTRL_REASON_UDP_DROP      = 1,
	HSVC_HND_VIDEO_CTRL_REASON_DECODER_ERROR = 2,
	HSVC_HND_VIDEO_CTRL_REASON_SINK_RESTART  = 3,
} hsvc_hnd_video_ctrl_reason_t;

typedef struct hsvc_hnd_video_ctrl_msg {
	uint32_t magic;
	uint16_t version;
	uint16_t msg_type;
	uint32_t reason;
	uint32_t metric0;
	uint32_t metric1;
} __attribute__((packed)) hsvc_hnd_video_ctrl_msg_t;

#define HSVC_HND_H264_CTRL_RECV_TIMEOUT_MS       500
#define HSVC_HND_H264_CTRL_CONNECT_TIMEOUT_MS   1000
#define HSVC_HND_H264_CTRL_RECONNECT_DELAY_US    (100 * 1000)
#define HSVC_HND_H264_CTRL_KEEPALIVE_INTERVAL_MS 3000
/* No sink ctrl reply (incl. keepalive ACK) within this window => sink offline (H264+UDP). */
#define HSVC_HND_H264_CTRL_SINK_REPLY_TIMEOUT_MS 7000
#define HSVC_HND_H264_CTRL_IDR_REPEAT_COUNT      0
#define HSVC_HND_H264_CTRL_MIN_BITRATE           (2 * 1000 * 1000)
#define HSVC_HND_H264_CTRL_DEFAULT_BITRATE       (16 * 1000 * 1000)
#define HSVC_HND_H264_CTRL_LONG_GOP_FRAMES       300
#define HSVC_HND_H264_CTRL_MIN_GOP_FRAMES        120
#define HSVC_HND_H264_CTRL_MAX_GOP_FRAMES        300
#define HSVC_HND_H264_CTRL_IDR_COOLDOWN_MS       800
#define HSVC_HND_H264_CTRL_RAISE_INTERVAL_MS     3000
#define HSVC_HND_H264_CTRL_REQUEST_INTERVAL_MS   2500
#define HSVC_HND_H264_CTRL_EVENT_INTERVAL_MS     500
#define HSVC_HND_H264_CTRL_RECOVERY_INTERVAL_MS  3000
#define HSVC_HND_H264_CTRL_ACCEPT_TIMEOUT_MS     500

/* KCP periodic state logs for tuning:
 * set to 0 to disable all related logs quickly. */
#define HSVC_HND_KCP_STATE_LOG_ENABLE            1
#define HSVC_HND_KCP_STATE_LOG_INTERVAL_MS       2000

#define HSVC_HND_WIRELESS_MODE 0
#define HSVC_HND_ETHERNET_MODE 1

/* Video frame jitter probe: print only when wall interval exceeds this (ms). */
#define HSVC_HND_FRAME_JITTER_LOG_MS 33

typedef struct hsvc_hnd_data_header {
	char magic[8];
	int32_t size;
	int32_t pts;
	uint32_t sample_rate;
	uint32_t stream_epoch;
	uint32_t frame_index;
	uint32_t flags;
	uint16_t width;
	uint16_t height;
	uint32_t crc_val;
} __attribute__((packed)) hsvc_hnd_data_header_t;

#define HSVC_HND_DATA_HEADER_MAGIC "hdmi_rx"

#ifndef DEBUG_VIDEO
#define HSVC_HND_D_PRINT(...) do{}while(0)
#else
#define HSVC_HND_D_PRINT(...) printf(__VA_ARGS__)
#endif

/* Backward compatibility within this runtime:
 * some translation units still use D_PRINT(...) */
#define D_PRINT HSVC_HND_D_PRINT

#endif
