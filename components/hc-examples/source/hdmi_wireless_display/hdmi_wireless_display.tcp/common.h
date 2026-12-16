#ifndef _HCAIP_H_H_
#define _HCAIP_H_H_ 1

#include <stdint.h>

#define AUDIO_CTRL_PORT 7001
#define AUDIO_DATA_PORT 7002
#define VIDEO_CTRL_PORT 7003
#define VIDEO_DATA_PORT 7004

typedef enum {
	HDMI_TRANSPORT_TCP = 0,
	HDMI_TRANSPORT_UDP = 1,
} hdmi_transport_mode_t;

typedef struct udp_header {
	uint32_t magic;
	uint32_t seg_id;
	uint32_t seg_len;
	uint32_t seg_nums;
	uint32_t crc_val;
} udp_header;

#define UDP_SEG_LENGTH 1472
#define UDP_MAX_PAYLOAD_LEN (UDP_SEG_LENGTH - sizeof(udp_header))

#define DATA_TYPE_H264 (1<<0)
#define DATA_TYPE_JPEG (1<<1)

#define WIRELESS_MODE 0
#define ETHERNET_MODE 1

typedef struct data_header_t {
	char magic[8];
	int32_t size;
	int32_t pts;
	uint32_t sample_rate;
	uint32_t flags;   /* DATA_TYPE_H264 or DATA_TYPE_JPEG */
	uint16_t width;   /* 0 = use default */
	uint16_t height;
	uint32_t crc_val;
} __attribute__((packed)) data_header_t;

#define DATA_HEADER_MAGIC "hdmi_rx"

/* Debug switches: -DDUMP_VIDEO_TO_FILE for video dump, -DDEBUG_VIDEO for debug prints */
/* #define DUMP_VIDEO_TO_FILE */
/* #define DEBUG_VIDEO */
//#define DEBUG_VIDEO_SEQ  /* video frame seq print for latency debug, or -DDEBUG_VIDEO_SEQ */

#ifndef DEBUG_VIDEO
#define D_PRINT(...) do{}while(0)
#else
#define D_PRINT(...) printf(__VA_ARGS__)
#endif

#endif
