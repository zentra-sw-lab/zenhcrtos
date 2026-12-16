/* Standard headers */
#include <stdio.h>
#include <stdlib.h>
#include <inttypes.h>
#include <stdint.h>
#include <stdbool.h>
#include <unistd.h>
#include <string.h>
#include <errno.h>
#include <signal.h>
#include <getopt.h>
#include <fcntl.h>
#include <semaphore.h>
#include <pthread.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/types.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>

/* Project headers */
#include "common.h"
#include "frame_cache.h"
#include "hdmi_net_display_runtime.h"
#include "hdmi_rx_quality.h"
#include "jenc_rdo.h"
#include "protocol.h"
#include "tables.h"
#include "transport.h"

/* HCUAPI */
#include <hcuapi/common.h>
#include <hcuapi/kshm.h>
#include <hcuapi/hdmi_rx.h>
#include <hcuapi/hdmi_tx.h>
#include <hcuapi/dis.h>
#include <hcuapi/fb.h>
#include <hcuapi/snd.h>
#include <hcuapi/jpeg_enc.h>
#include <hcuapi/viddec.h>
#include <hcuapi/videnc.h>
#include <hcuapi/h264_enc.h>
#include "hnd_crc32.h"

#ifdef __HCRTOS__
#include <kernel/module.h>
#include <kernel/lib/console.h>
#endif

#include "hsvc_hdmi_net_display.h"

/* --------------------------------------------------------------------------- *
 * Constants
 * --------------------------------------------------------------------------- */
#define NETWORK_MODE_ETHERNET

#ifdef NETWORK_MODE_ETHERNET
#define HDMI_WIRELESS_MAX_NET_SPEED  (10 * 1024 * 1024)
#else
#define HDMI_WIRELESS_MAX_NET_SPEED  (4 * 1024 * 1024)
#endif

#define LENGTH_OF_LISTEN_QUEUE  20
/*
 * kshm producer threads (run_source_producer: read header/payload and fill cache).
 * pthread sched_priority maps to task priority on HCRTOS/FreeRTOS; higher value means higher priority.
 * Increase video priority moderately for high-bitrate streams to reduce reader lag;
 * keep audio above video to avoid starving PCM.
 */
#define HSVC_HND_SRC_VIDEO_PRODUCER_PRIO  13
#define HSVC_HND_SRC_AUDIO_PRODUCER_PRIO  16

#define DATA_BUFFER_SIZE        (1024 * 1024 * 4)
#define CTRL_BUFFER_SIZE        (64 * 1024)
#define FRAME_SIZE_MAX          (11 * 1024 * 1024 / 30)
#define HSVC_HND_H264_FIXED_INTRA_QP_MIN 16
#define HSVC_HND_H264_FIXED_INTRA_QP_MAX 30
#define HSVC_HND_H264_FIXED_INTRA_QP_DEFAULT -1
#define HSVC_HND_H264_FIXED_INTRA_QP_KCP_STARTUP -1
#define HSVC_HND_H264_KCP_IDR_LIMIT_BYTES (312 * 1024)
#define HSVC_HND_H264_IDR_QP_LOWER_RATIO_PCT 75
#define HSVC_HND_H264_IDR_QP_LOWER_STREAK 3
#define HSVC_HND_H264_IDR_QP_LOWER_COOLDOWN_MS 3000
#define HSVC_HND_KCP_RECONNECT_DELAY_US (100 * 1000)
#define HSVC_HND_H264_LOCAL_KCP_BP_RESET_MS 300
#define HSVC_HND_H264_LOCAL_KCP_BP_REDUCE_THRESHOLD 6
#define HSVC_HND_H264_LOCAL_KCP_BP_REDUCE_INTERVAL_MS 400
/* --------------------------------------------------------------------------- *
 * Global state
 * --------------------------------------------------------------------------- */
struct source_runtime_state;
static uint32_t get_sample_rate(struct source_runtime_state *runtime);
static int frame_header_size(hsvc_hnd_hdmi_transport_mode_t mode);
static int source_h264_effective_idr_limit_bytes(const struct source_runtime_state *runtime);
static void source_h264_handle_local_kcp_backpressure(struct source_runtime_state *runtime,
						      int frame_size, int is_idr);
static void source_h264_clear_local_kcp_backpressure(struct source_runtime_state *runtime);

#ifndef __HCRTOS__
static int read_data(int fd, uint8_t *buf, int size, const bool *stop_flag);
#else
static int read_data(struct kshm_info *hdl, uint8_t *buf, int size, const bool *stop_flag);
#endif

#ifdef __HCRTOS__
static int kshm_read_ext(kshm_handle_t hdl, void *buf, size_t size);
#endif

struct frame_rate {
	char *name;
	bool count_unique_pts;
	double pkt_cnts;
	double media_frame_cnts;
	double interval_sec;
	double start_time;
	double size;
};

static struct frame_rate video_frame_rate = {
	.name = "v",
	.count_unique_pts = true,
	.interval_sec = 3.0,
	.start_time = 0,
	.size = 0,
};
static struct frame_rate audio_frame_rate = {
	.name = "a",
	.count_unique_pts = false,
	.interval_sec = 3.0,
	.start_time = 0,
	.size = 0,
};

/* Network send stats over a fixed wall-clock window (interval_sec). */
static void hnd_accum_send_stats(struct frame_rate *rate, double pkt_inc,
				 double media_frame_inc, int byte_size)
{
	struct timeval tv;
	double now_sec;
	double elapsed;

	if ((hsvc_hdmi_net_display_debug_mask_get() &
	     HSVC_HDMI_NET_DISPLAY_DEBUG_FRAME_RATE) == 0) {
		rate->start_time = 0;
		rate->pkt_cnts = 0;
		rate->media_frame_cnts = 0;
		rate->size = 0;
		return;
	}

	gettimeofday(&tv, NULL);
	now_sec = tv.tv_sec + tv.tv_usec / 1000000.0;

	if (rate->start_time == 0) {
		rate->start_time = now_sec;
		rate->pkt_cnts = pkt_inc;
		rate->media_frame_cnts = media_frame_inc;
		rate->size = byte_size;
		return;
	}

	rate->pkt_cnts += pkt_inc;
	rate->media_frame_cnts += media_frame_inc;
	rate->size += byte_size;
	elapsed = now_sec - rate->start_time;
	if (elapsed < rate->interval_sec)
		return;
	if (elapsed <= 0)
		return;

	if (rate->count_unique_pts) {
		printf("[%s] %.1f fps, %.1fKB/s\n",
		       rate->name,
		       rate->media_frame_cnts / elapsed,
		       (rate->size / 1024.0) / elapsed);
	} else {
		printf("[%s] %.1f fps, %.1fKB/s\n",
		       rate->name,
		       rate->pkt_cnts / elapsed,
		       (rate->size / 1024.0) / elapsed);
	}

	rate->pkt_cnts = 0;
	rate->media_frame_cnts = 0;
	rate->size = 0;
	rate->start_time = now_sec;
}

struct source_channel_ctx {
	const char *name;
	int *sock;
	hsvc_hnd_frame_cache_t *cache;
	uint16_t port;
};

struct source_sender_ctx {
	struct source_channel_ctx *channel;
	struct source_runtime_state *runtime;
	void (*track_send_stats)(const hsvc_hnd_frame_cache_slot_t *slot);
};

typedef int (*source_read_header_fn)(AvPktHd *hdr,
				     struct source_runtime_state *runtime);
typedef int (*source_read_payload_fn)(uint8_t *payload, int payload_size,
				      int payload_offset,
				      struct source_runtime_state *runtime);
typedef void (*source_fill_header_fn)(hsvc_hnd_data_header_t *header,
				      struct source_runtime_state *runtime,
				      int payload_size, int32_t pts);
typedef void (*source_post_produce_fn)(hsvc_hnd_frame_cache_slot_t *slot,
				       struct source_runtime_state *runtime);

struct source_rate_control_state {
	struct hsvc_hnd_jenc_rdo rdo;
	int threshold;
	int frame_size;
	int frame_size_default;
	int last_video_width;
	/* Resolution cache: updated at most once every VIDEO_INFO_POLL_FRAMES
	 * frames to amortize ioctl cost. Shared with jdo_change_quality. */
	uint16_t cached_width;
	uint16_t cached_height;
	int video_info_poll_cnt;
};

#define VIDEO_INFO_POLL_FRAMES 30

struct source_h264_ctrl_state {
	pthread_mutex_t mutex;
	bool adaptive_ready;
	bool ctrl_connected;
	int ctrl_sock;
	int current_bps;
	int min_bps;
	int max_bps;
	uint64_t last_idr_req_ms;
	uint64_t last_bitrate_raise_ms;
	bool transport_recovery_wait_idr;
	int current_fixed_intra_qp;
	int idr_size_limit_bytes;
	int last_idr_size_bytes;
	int small_idr_streak;
	uint64_t last_qp_decrease_ms;
	unsigned int local_kcp_backpressure_streak;
	uint64_t local_kcp_last_event_ms;
	uint64_t local_kcp_last_reduce_ms;
	uint64_t last_idr_rescue_ms;
	bool gate_non_idr_until_next_idr;
	bool reset_video_kcp_on_gate;
	uint64_t gate_started_ms;
	uint64_t last_gate_rearm_ms;
	bool startup_ramp_active;
	int startup_target_bps;
	uint64_t startup_started_ms;
	uint64_t startup_last_ramp_ms;
	uint32_t adapt_field_mask;
	bool handle_sink_idr_request;
	bool hdmi_rx_plugin;
	/** -1: none; 0: black screen; 1: restore display. Sent when ctrl connects. */
	int8_t pending_display_on;
};

struct source_stream_state {
	uint32_t epoch;
	uint32_t next_audio_frame_index;
	uint32_t next_video_frame_index;
};

struct source_runtime_state {
	int *rx_fd;
	bool *stop_read;
#ifndef __HCRTOS__
	int *audio_kshm_fd;
	int *video_kshm_fd;
#endif
	struct kshm_info *audio_read_hdl;
	struct kshm_info *video_read_hdl;
	videnc_type_e enc_type;
	hsvc_hnd_hdmi_transport_mode_t transport_mode;
	uint8_t port;
	unsigned int rotate_mode;
	int sndinfo_fd;
	uint32_t cached_sample_rate; /* cached to avoid per-frame ioctl */
	int audio_cache_count;
	int video_cache_count;
	char server_ip[32];
	bool udp_broadcast_mode;
	struct source_stream_state stream;
	struct source_rate_control_state rate_control;
	struct source_h264_ctrl_state h264_ctrl;
};

struct source_producer_ctx {
	struct source_channel_ctx *channel;
	struct source_runtime_state *runtime;
	source_read_header_fn read_header;
	source_read_payload_fn read_payload;
	source_fill_header_fn fill_header;
	source_post_produce_fn post_produce;
	int write_timeout_ms;
	bool stop_on_read_error;
};

struct source_app_ctx {
	pthread_t audio_data_tid;
	pthread_t video_data_tid;
	pthread_t audio_sender_tid;
	pthread_t video_sender_tid;
	pthread_t video_ctrl_tid;
	int audio_data_sock;
	int video_data_sock;
	int video_ctrl_sock;
	int rx_fd;
	bool running;
	bool stop_read;
#ifndef __HCRTOS__
	int audio_kshm_fd;
	int video_kshm_fd;
#endif
	struct kshm_info audio_read_hdl;
	struct kshm_info video_read_hdl;
	struct source_runtime_state runtime;
	struct source_channel_ctx audio_channel;
	struct source_channel_ctx video_channel;
	struct source_sender_ctx audio_sender;
	struct source_sender_ctx video_sender;
	struct source_producer_ctx audio_producer;
	struct source_producer_ctx video_producer;
};

static struct source_app_ctx source_app = {
	.audio_data_sock = -1,
	.video_data_sock = -1,
	.video_ctrl_sock = -1,
	.rx_fd = -1,
#ifndef __HCRTOS__
	.audio_kshm_fd = -1,
	.video_kshm_fd = -1,
#endif
};

static void fill_audio_frame_header(hsvc_hnd_data_header_t *header,
				    struct source_runtime_state *runtime,
				    int payload_size, int32_t pts);
static void fill_video_frame_header(hsvc_hnd_data_header_t *header,
				    struct source_runtime_state *runtime,
				    int payload_size, int32_t pts);
static void jdo_change_quality(int32_t size, struct source_runtime_state *runtime);
static int read_audio_header(AvPktHd *hdr, struct source_runtime_state *runtime);
static int read_video_header(AvPktHd *hdr, struct source_runtime_state *runtime);
static int read_audio_payload(uint8_t *payload, int payload_size, int payload_offset,
			      struct source_runtime_state *runtime);
static int read_video_payload(uint8_t *payload, int payload_size, int payload_offset,
			      struct source_runtime_state *runtime);
static int source_get_audio_hw_info(struct source_runtime_state *runtime, struct snd_hw_info *info);
static int source_audio_codec_supported(struct source_runtime_state *runtime, enum HCAVCodecID *codec_id);
static void post_audio_frame(hsvc_hnd_frame_cache_slot_t *slot,
			     struct source_runtime_state *runtime);
static void post_video_frame(hsvc_hnd_frame_cache_slot_t *slot,
			     struct source_runtime_state *runtime);
static void track_audio_send_stats(const hsvc_hnd_frame_cache_slot_t *slot);
static void track_video_send_stats(const hsvc_hnd_frame_cache_slot_t *slot);
static void *audio_data_thread(void *args);
static void *video_data_thread(void *args);
static void *rx_audio_read_thread(void *args);
static void *rx_video_read_thread(void *args);
static void *source_video_ctrl_thread(void *args);

static int source_debug_enabled(uint32_t mask)
{
	return (hsvc_hdmi_net_display_debug_mask_get() & mask) != 0;
}

static const char *source_ctrl_reason_name(uint32_t reason)
{
	switch (reason) {
	case HSVC_HND_VIDEO_CTRL_REASON_NONE:
		return "none";
	case HSVC_HND_VIDEO_CTRL_REASON_UDP_DROP:
		return "udp_drop";
	case HSVC_HND_VIDEO_CTRL_REASON_DECODER_ERROR:
		return "decoder_error";
	case HSVC_HND_VIDEO_CTRL_REASON_SINK_RESTART:
		return "sink_restart";
	default:
		return "unknown";
	}
}

static const char *transport_mode_name(hsvc_hnd_hdmi_transport_mode_t mode)
{
	switch (mode) {
	case HSVC_HND_HDMI_TRANSPORT_TCP:
		return "tcp";
	case HSVC_HND_HDMI_TRANSPORT_UDP:
		return "udp";
	case HSVC_HND_HDMI_TRANSPORT_KCP:
		return "kcp";
	default:
		return "unknown";
	}
}

static uint64_t source_get_time_ms(void)
{
	struct timeval tv;

	gettimeofday(&tv, NULL);
	return (uint64_t)tv.tv_sec * 1000ULL + (uint64_t)(tv.tv_usec / 1000);
}

static uint32_t source_generate_stream_epoch(void)
{
	static volatile uint32_t s_epoch_seed = 0;
	struct timeval tv;
	uint32_t seed;
	uint32_t epoch;

	gettimeofday(&tv, NULL);
	seed = (uint32_t)tv.tv_sec ^ (uint32_t)tv.tv_usec ^ (uint32_t)getpid();
	epoch = __sync_add_and_fetch(&s_epoch_seed, seed ? seed : 0x10203040u);
	if (epoch == 0)
		epoch = __sync_add_and_fetch(&s_epoch_seed, 1u);
	return epoch;
}

static void source_roll_stream_epoch(struct source_runtime_state *runtime, const char *reason)
{
	uint32_t old_epoch = runtime->stream.epoch;
	uint32_t new_epoch = source_generate_stream_epoch();

	runtime->stream.epoch = new_epoch;
	runtime->stream.next_audio_frame_index = 0;
	runtime->stream.next_video_frame_index = 0;
	if (source_debug_enabled(HSVC_HDMI_NET_DISPLAY_DEBUG_NETWORK |
				 HSVC_HDMI_NET_DISPLAY_DEBUG_H264_ENC)) {
		printf("[stream][source] epoch rollover: 0x%08x -> 0x%08x (%s)\n",
		       (unsigned int)old_epoch,
		       (unsigned int)new_epoch,
		       reason ? reason : "unknown");
	}
}

static enum HDMI_RX_VIDEO_DATA_PATH convert_video_path(HsvcHdmiNetDisplayVideoPath path)
{
	switch (path) {
	case HSVC_HDMI_NET_DISPLAY_VIDEO_PATH_TO_HDMI_TX:
		return HDMI_RX_VIDEO_TO_HDMI_TX;
	case HSVC_HDMI_NET_DISPLAY_VIDEO_PATH_TO_DE:
		return HDMI_RX_VIDEO_TO_DE;
	case HSVC_HDMI_NET_DISPLAY_VIDEO_PATH_TO_OSD:
		return HDMI_RX_VIDEO_TO_OSD;
	case HSVC_HDMI_NET_DISPLAY_VIDEO_PATH_TO_KSHM:
		return HDMI_RX_VIDEO_TO_KSHM;
	case HSVC_HDMI_NET_DISPLAY_VIDEO_PATH_TO_DE_ROTATE:
		return HDMI_RX_VIDEO_TO_DE_ROTATE;
	case HSVC_HDMI_NET_DISPLAY_VIDEO_PATH_TO_DE_AND_KSHM:
		return HDMI_RX_VIDEO_TO_DE_AND_KSHM;
	case HSVC_HDMI_NET_DISPLAY_VIDEO_PATH_TO_DE_ROTATE_AND_KSHM:
		return HDMI_RX_VIDEO_TO_DE_ROTATE_AND_KSHM;
	default:
		printf("invalid hsvc videoPath=%d, fallback to HDMI_RX_VIDEO_TO_OSD\n", path);
		return HDMI_RX_VIDEO_TO_OSD;
	}
}

static void set_socket_send_timeout(int sock, int timeout_ms)
{
	struct timeval tv;

	if (sock < 0 || timeout_ms <= 0)
		return;

	tv.tv_sec = timeout_ms / 1000;
	tv.tv_usec = (timeout_ms % 1000) * 1000;
	setsockopt(sock, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
}

static void set_socket_recv_timeout(int sock, int timeout_ms)
{
	struct timeval tv;

	if (sock < 0 || timeout_ms <= 0)
		return;

	tv.tv_sec = timeout_ms / 1000;
	tv.tv_usec = (timeout_ms % 1000) * 1000;
	setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
}

static int create_data_socket(int server_port, hsvc_hnd_hdmi_transport_mode_t mode)
{
	int sock;

	if (mode == HSVC_HND_HDMI_TRANSPORT_UDP ||
	    mode == HSVC_HND_HDMI_TRANSPORT_KCP) {
		sock = hsvc_hnd_transport_socket_create(server_port, 1);
		/* Congestion happens: fail fast and drop frame, avoid latency buildup. */
		set_socket_send_timeout(sock, 50);
		return sock;
	}

	(void)server_port;
	sock = hsvc_hnd_transport_socket_create(0, 0);
	/* TCP can block on writev; keep timeout short so current frame is dropped. */
	set_socket_send_timeout(sock, 300);
	return sock;
}

static int reconnect_channel_socket(struct source_channel_ctx *channel,
				    hsvc_hnd_hdmi_transport_mode_t mode)
{
	if (*channel->sock >= 0)
		close(*channel->sock);

	*channel->sock = create_data_socket(channel->port, mode);
	if (*channel->sock < 0)
		printf("Create %s_data_sock error\n", channel->name);

	return *channel->sock;
}

static void log_drop_event(const char *channel, const char *reason, int err)
{
	static volatile uint32_t s_drop_cnt = 0;
	uint32_t n = __sync_add_and_fetch(&s_drop_cnt, 1);

	if (n <= 2 || (n % 100) == 0) {
		if (err > 0)
			printf("[drop] #%lu channel=%s reason=%s err=%d(%s)\n",
			       (unsigned long)n, channel, reason, err, strerror(err));
		else
			printf("[drop] #%lu channel=%s reason=%s\n",
			       (unsigned long)n, channel, reason);
	}
}

static void source_join_thread(pthread_t *tid)
{
	if (*tid) {
		pthread_join(*tid, NULL);
		*tid = 0;
	}
}

static void source_join_threads(struct source_app_ctx *app)
{
	source_join_thread(&app->audio_data_tid);
	source_join_thread(&app->video_data_tid);
	source_join_thread(&app->audio_sender_tid);
	source_join_thread(&app->video_sender_tid);
	source_join_thread(&app->video_ctrl_tid);
}

static void source_prepare_app(struct source_app_ctx *app)
{
	app->audio_data_tid = 0;
	app->video_data_tid = 0;
	app->audio_sender_tid = 0;
	app->video_sender_tid = 0;
	app->video_ctrl_tid = 0;
	app->audio_data_sock = -1;
	app->video_data_sock = -1;
	app->video_ctrl_sock = -1;
	app->rx_fd = -1;
	app->stop_read = false;
#ifndef __HCRTOS__
	app->audio_kshm_fd = -1;
	app->video_kshm_fd = -1;
#endif
	memset(&app->audio_read_hdl, 0, sizeof(app->audio_read_hdl));
	memset(&app->video_read_hdl, 0, sizeof(app->video_read_hdl));

	app->runtime.rx_fd = &app->rx_fd;
	app->runtime.stop_read = &app->stop_read;
#ifndef __HCRTOS__
	app->runtime.audio_kshm_fd = &app->audio_kshm_fd;
	app->runtime.video_kshm_fd = &app->video_kshm_fd;
#endif
	app->runtime.audio_read_hdl = &app->audio_read_hdl;
	app->runtime.video_read_hdl = &app->video_read_hdl;
	app->runtime.enc_type = VIDENC_TYPE_JPEG;
	app->runtime.transport_mode = HSVC_HND_HDMI_TRANSPORT_UDP;
	app->runtime.port = 0;
	app->runtime.rotate_mode = 0;
	app->runtime.sndinfo_fd = -1;
	app->runtime.audio_cache_count = 4;
	app->runtime.video_cache_count = 4;
	app->runtime.udp_broadcast_mode = false;
	app->runtime.stream.epoch = 0;
	app->runtime.stream.next_audio_frame_index = 0;
	app->runtime.stream.next_video_frame_index = 0;
	memset(app->runtime.server_ip, 0, sizeof(app->runtime.server_ip));
	memset(&app->runtime.rate_control.rdo, 0, sizeof(app->runtime.rate_control.rdo));
	app->runtime.rate_control.threshold = 0;
	app->runtime.rate_control.frame_size = FRAME_SIZE_MAX;
	app->runtime.rate_control.frame_size_default = 0;
	app->runtime.rate_control.last_video_width = 0;
	memset(&app->runtime.h264_ctrl, 0, sizeof(app->runtime.h264_ctrl));
	pthread_mutex_init(&app->runtime.h264_ctrl.mutex, NULL);
	app->runtime.h264_ctrl.ctrl_sock = -1;
	app->runtime.h264_ctrl.adapt_field_mask = HSVC_HDMI_NET_DISPLAY_H264_ADAPT_FIELD_NONE;
	app->runtime.h264_ctrl.handle_sink_idr_request = true;
	app->runtime.h264_ctrl.hdmi_rx_plugin = true;
	app->runtime.h264_ctrl.pending_display_on = -1;

	app->audio_channel = (struct source_channel_ctx) {
		.name = "audio",
		.sock = &app->audio_data_sock,
		.cache = NULL,
		.port = HSVC_HND_AUDIO_DATA_PORT,
	};
	app->video_channel = (struct source_channel_ctx) {
		.name = "video",
		.sock = &app->video_data_sock,
		.cache = NULL,
		.port = HSVC_HND_VIDEO_DATA_PORT,
	};
	app->audio_sender = (struct source_sender_ctx) {
		.channel = &app->audio_channel,
		.runtime = &app->runtime,
		.track_send_stats = track_audio_send_stats,
	};
	app->video_sender = (struct source_sender_ctx) {
		.channel = &app->video_channel,
		.runtime = &app->runtime,
		.track_send_stats = track_video_send_stats,
	};
	app->audio_producer = (struct source_producer_ctx) {
		.channel = &app->audio_channel,
		.runtime = &app->runtime,
		.read_header = read_audio_header,
		.read_payload = read_audio_payload,
		.fill_header = fill_audio_frame_header,
		.post_produce = post_audio_frame,
		/* Timeout parameter kept for API compatibility. frame_cache now uses
		 * overwrite-on-full policy (new frame replaces oldest pending one). */
		.write_timeout_ms = 50,
		.stop_on_read_error = false,
	};
	app->video_producer = (struct source_producer_ctx) {
		.channel = &app->video_channel,
		.runtime = &app->runtime,
		.read_header = read_video_header,
		.read_payload = read_video_payload,
		.fill_header = fill_video_frame_header,
		.post_produce = post_video_frame,
		/* Timeout parameter kept for API compatibility. */
		.write_timeout_ms = 50,
		.stop_on_read_error = true,
	};
}

static void source_configure_transport(struct source_app_ctx *app)
{
	/* Retained for compatibility; frame cache writer no longer blocks when
	 * full and will overwrite oldest pending frame. */
	app->video_producer.write_timeout_ms =
		(app->runtime.transport_mode == HSVC_HND_HDMI_TRANSPORT_TCP) ? 15 : 50;
}

static int source_create_frame_caches(struct source_app_ctx *app)
{
	int video_cache_count = app->runtime.video_cache_count > 0 ? app->runtime.video_cache_count : 4;
	int audio_cache_count = app->runtime.audio_cache_count > 0 ? app->runtime.audio_cache_count : 4;

	if (video_cache_count > 32)
		video_cache_count = 32;
	if (audio_cache_count > 32)
		audio_cache_count = 32;

	app->video_channel.cache = hsvc_hnd_frame_cache_create("video", video_cache_count, HSVC_HND_FRAME_CACHE_DEFAULT_DATA_SIZE);
	if (!app->video_channel.cache) {
		printf("%s:%d create video_cache error.\n", __func__, __LINE__);
		return -1;
	}

	app->audio_channel.cache = hsvc_hnd_frame_cache_create("audio", audio_cache_count, HSVC_HND_FRAME_CACHE_DEFAULT_DATA_SIZE);
	if (!app->audio_channel.cache) {
		printf("%s:%d create audio_cache error.\n", __func__, __LINE__);
		hsvc_hnd_frame_cache_destroy(app->video_channel.cache);
		app->video_channel.cache = NULL;
		return -1;
	}

	printf("cache slots: audio=%d video=%d\n", audio_cache_count, video_cache_count);

	return 0;
}

static void source_destroy_frame_caches(struct source_app_ctx *app)
{
	if (app->audio_channel.cache) {
		hsvc_hnd_frame_cache_destroy(app->audio_channel.cache);
		app->audio_channel.cache = NULL;
	}

	if (app->video_channel.cache) {
		hsvc_hnd_frame_cache_destroy(app->video_channel.cache);
		app->video_channel.cache = NULL;
	}
}

static int source_create_data_sockets(struct source_app_ctx *app)
{
	app->video_data_sock = create_data_socket(HSVC_HND_VIDEO_DATA_PORT,
						 app->runtime.transport_mode);
	if (app->video_data_sock < 0) {
		printf("Create video_data_sock error\n");
		return -1;
	}

	app->audio_data_sock = create_data_socket(HSVC_HND_AUDIO_DATA_PORT,
						 app->runtime.transport_mode);
	if (app->audio_data_sock < 0) {
		printf("Create audio_data_sock error\n");
		close(app->video_data_sock);
		app->video_data_sock = -1;
		return -1;
	}

	printf("video_data_sock: %d\n", app->video_data_sock);
	printf("audio_data_sock: %d\n", app->audio_data_sock);
	return 0;
}

static bool source_video_ctrl_channel_enabled(const struct source_runtime_state *runtime)
{
	if (!runtime || runtime->udp_broadcast_mode)
		return false;

	return runtime->transport_mode == HSVC_HND_HDMI_TRANSPORT_TCP ||
	       runtime->transport_mode == HSVC_HND_HDMI_TRANSPORT_UDP ||
	       runtime->transport_mode == HSVC_HND_HDMI_TRANSPORT_KCP;
}

static int source_video_ctrl_send_locked(int sock, const hsvc_hnd_video_ctrl_msg_t *msg)
{
	if (sock < 0 || msg == NULL)
		return -1;

	return hsvc_hnd_transport_tcp_send(sock, msg, sizeof(*msg)) == 0 ? 0 : -1;
}

static int source_video_ctrl_send_display_onoff_locked(int sock, bool on)
{
	hsvc_hnd_video_ctrl_msg_t msg = {
		.magic = HSVC_HND_VIDEO_CTRL_MAGIC,
		.version = HSVC_HND_VIDEO_CTRL_VERSION,
		.msg_type = HSVC_HND_VIDEO_CTRL_MSG_DISPLAY_ONOFF,
		.reason = HSVC_HND_VIDEO_CTRL_REASON_NONE,
		.metric0 = on ? 1u : 0u,
		.metric1 = 0,
	};

	return source_video_ctrl_send_locked(sock, &msg);
}

static void source_video_ctrl_sync_display_onoff_locked(struct source_runtime_state *runtime,
							int sock)
{
	struct source_h264_ctrl_state *ctrl = &runtime->h264_ctrl;
	bool on;

	if (ctrl->pending_display_on >= 0)
		on = ctrl->pending_display_on != 0;
	else
		on = ctrl->hdmi_rx_plugin;

	if (source_video_ctrl_send_display_onoff_locked(sock, on) == 0) {
		ctrl->pending_display_on = -1;
		if (source_debug_enabled(HSVC_HDMI_NET_DISPLAY_DEBUG_SOURCE))
			printf("[video_ctrl][source] sync display_onoff=%d to sink\n", on ? 1 : 0);
	}
}

static int source_video_ctrl_notify_display_onoff(struct source_runtime_state *runtime, bool on)
{
	struct source_h264_ctrl_state *ctrl;
	int ret = 0;
	bool pending = false;

	if (!source_video_ctrl_channel_enabled(runtime))
		return 0;

	ctrl = &runtime->h264_ctrl;
	pthread_mutex_lock(&ctrl->mutex);
	ctrl->hdmi_rx_plugin = on;
	if (ctrl->ctrl_connected && ctrl->ctrl_sock >= 0) {
		ret = source_video_ctrl_send_display_onoff_locked(ctrl->ctrl_sock, on);
		if (ret == 0) {
			ctrl->pending_display_on = -1;
		} else {
			ctrl->pending_display_on = on ? 1 : 0;
			pending = true;
		}
	} else {
		ctrl->pending_display_on = on ? 1 : 0;
		pending = true;
		ret = 0;
	}
	pthread_mutex_unlock(&ctrl->mutex);

	printf("[video_ctrl][source] hdmi_rx display_onoff=%d%s ret=%d\n", on ? 1 : 0,
	       pending ? " (pending)" : "", ret);

	return ret;
}

static int source_start_control_worker(struct source_app_ctx *app)
{
	if (!source_video_ctrl_channel_enabled(&app->runtime)) {
		if (app->runtime.udp_broadcast_mode)
			printf("[video_ctrl][source] skip TCP control worker in UDP broadcast mode\n");
		return 0;
	}

	if (pthread_create(&app->video_ctrl_tid, NULL, source_video_ctrl_thread, app) != 0) {
		printf("video ctrl thread create failed\n");
		return -1;
	}

	return 0;
}

static int source_start_audio_workers(struct source_app_ctx *app)
{
	pthread_attr_t audio_attr;
	struct sched_param params = {.sched_priority = HSVC_HND_SRC_AUDIO_PRODUCER_PRIO};

	ioctl(app->rx_fd, HDMI_RX_AUDIO_KSHM_ACCESS, &app->audio_read_hdl);
	printf("get audio hdl, kshm desc %p\n", app->audio_read_hdl.desc);
#ifndef __HCRTOS__
	ioctl(app->audio_kshm_fd, KSHM_HDL_SET, &app->audio_read_hdl);
#endif

	pthread_attr_init(&audio_attr);
	pthread_attr_setschedparam(&audio_attr, &params);
	if (pthread_create(&app->audio_data_tid, &audio_attr,
			   audio_data_thread, &app->audio_producer)) {
		printf("audio kshm recv thread create failed\n");
		return -1;
	}

	if (pthread_create(&app->audio_sender_tid, &audio_attr,
			   rx_audio_read_thread, &app->audio_sender)) {
		printf("audio kshm recv thread create failed\n");
		return -1;
	}

	return 0;
}

static int source_start_video_workers(struct source_app_ctx *app,
				      enum HDMI_RX_VIDEO_DATA_PATH vpath)
{
	pthread_attr_t attr;
	struct sched_param params = {.sched_priority = HSVC_HND_SRC_VIDEO_PRODUCER_PRIO};

	if (vpath != HDMI_RX_VIDEO_TO_KSHM &&
	    vpath != HDMI_RX_VIDEO_TO_DE_AND_KSHM &&
	    vpath != HDMI_RX_VIDEO_TO_DE_ROTATE_AND_KSHM) {
		return 0;
	}

	ioctl(app->rx_fd, HDMI_RX_VIDEO_KSHM_ACCESS, &app->video_read_hdl);
	printf("get video hdl, kshm desc %p\n", app->video_read_hdl.desc);
#ifndef __HCRTOS__
	ioctl(app->video_kshm_fd, KSHM_HDL_SET, &app->video_read_hdl);
#endif

	pthread_attr_init(&attr);
	pthread_attr_setstacksize(&attr, 0x1000);
	pthread_attr_setschedparam(&attr, &params);

	if (pthread_create(&app->video_data_tid, &attr,
			   video_data_thread, &app->video_producer)) {
		printf("video kshm recv thread create failed\n");
		return -1;
	}

	if (pthread_create(&app->video_sender_tid, &attr,
			   rx_video_read_thread, &app->video_sender)) {
		printf("video kshm recv thread create failed\n");
		return -1;
	}

	return 0;
}

static void source_cleanup(struct source_app_ctx *app)
{
	app->stop_read = 1;

	/* Stop HDMI RX first to prevent kernel from producing frames into kshm,
	 * otherwise "video kshm is full, drop current frame" will keep printing */
	if (app->rx_fd >= 0) {
		ioctl(app->rx_fd, HDMI_RX_STOP);
	}

	source_join_threads(app);

#ifndef __HCRTOS__
	if (app->audio_kshm_fd >= 0)
		close(app->audio_kshm_fd);
	app->audio_kshm_fd = -1;

	if (app->video_kshm_fd >= 0)
		close(app->video_kshm_fd);
	app->video_kshm_fd = -1;
#endif

	if (app->rx_fd >= 0)
		close(app->rx_fd);
	app->rx_fd = -1;

	if (app->runtime.sndinfo_fd >= 0)
		close(app->runtime.sndinfo_fd);
	app->runtime.sndinfo_fd = -1;

	if (app->audio_data_sock >= 0)
		close(app->audio_data_sock);
	app->audio_data_sock = -1;

	if (app->video_data_sock >= 0)
		close(app->video_data_sock);
	app->video_data_sock = -1;

	if (app->video_ctrl_sock >= 0)
		close(app->video_ctrl_sock);
	app->video_ctrl_sock = -1;
	app->runtime.h264_ctrl.ctrl_sock = -1;

	source_destroy_frame_caches(app);
	app->audio_channel.sock = NULL;
	app->video_channel.sock = NULL;
	app->audio_sender.channel = NULL;
	app->video_sender.channel = NULL;
	app->audio_sender.runtime = NULL;
	app->video_sender.runtime = NULL;
	app->audio_producer.channel = NULL;
	app->video_producer.channel = NULL;
	app->audio_producer.runtime = NULL;
	app->video_producer.runtime = NULL;
	pthread_mutex_destroy(&app->runtime.h264_ctrl.mutex);
	app->running = false;
}

static int build_server_addr(const char *ip, uint16_t port, struct sockaddr_in *addr)
{
	memset(addr, 0, sizeof(*addr));
	addr->sin_family = AF_INET;
	addr->sin_port = htons(port);
	if (inet_aton(ip, &addr->sin_addr) == 0)
		return -1;
	return 0;
}

static int h264_payload_has_nal_type(const uint8_t *payload, int payload_size, uint8_t target_nal_type)
{
	int i;

	if (!payload || payload_size < 5)
		return 0;

	for (i = 0; i + 4 < payload_size; i++) {
		int nal_off = -1;

		if (payload[i] == 0x00 && payload[i + 1] == 0x00) {
			if (payload[i + 2] == 0x01) {
				nal_off = i + 3;
			} else if ((i + 3) < payload_size &&
				   payload[i + 2] == 0x00 &&
				   payload[i + 3] == 0x01) {
				nal_off = i + 4;
			}
		}
		if (nal_off >= 0 && nal_off < payload_size &&
		    (payload[nal_off] & 0x1F) == target_nal_type) {
			return 1;
		}
	}

	return 0;
}

static int source_ctrl_recv_message(int sock, hsvc_hnd_video_ctrl_msg_t *msg, const bool *stop_flag)
{
	uint8_t *p = (uint8_t *)msg;
	size_t remain = sizeof(*msg);

	while (remain > 0 && !*stop_flag) {
		ssize_t n = recv(sock, p, remain, 0);

		if (n > 0) {
			p += n;
			remain -= (size_t)n;
			continue;
		}
		if (n == 0)
			return -1;
		if (errno == EINTR)
			continue;
		if (errno == EAGAIN || errno == EWOULDBLOCK)
			return 1;
		return -1;
	}

	return remain == 0 ? 0 : 1;
}

static int source_h264_get_current_bitrate(struct source_runtime_state *runtime, int *bitrate)
{
	h264_enc_param_t p;

	if (!runtime || !runtime->rx_fd || *runtime->rx_fd < 0 || bitrate == NULL)
		return -1;

	memset(&p, 0, sizeof(p));
	if (ioctl(*runtime->rx_fd, HDMI_RX_GET_H264_ENC_PARAM, &p) != 0 || p.bitPerSecond <= 0)
		return -1;

	*bitrate = p.bitPerSecond;
	return 0;
}

static void source_h264_prepare_adaptive_locked(struct source_runtime_state *runtime)
{
	struct source_h264_ctrl_state *ctrl = &runtime->h264_ctrl;
	int bitrate = 0;

	if (ctrl->adaptive_ready)
		return;

	if (source_h264_get_current_bitrate(runtime, &bitrate) != 0)
		bitrate = HSVC_HND_H264_CTRL_DEFAULT_BITRATE;

	ctrl->current_bps = bitrate;
	ctrl->max_bps = bitrate;
	ctrl->min_bps = bitrate / 4;
	if (ctrl->min_bps < HSVC_HND_H264_CTRL_MIN_BITRATE)
		ctrl->min_bps = HSVC_HND_H264_CTRL_MIN_BITRATE;
	if (ctrl->min_bps > ctrl->max_bps)
		ctrl->min_bps = ctrl->max_bps;
	ctrl->adaptive_ready = true;

	if (source_debug_enabled(HSVC_HDMI_NET_DISPLAY_DEBUG_NETWORK |
				 HSVC_HDMI_NET_DISPLAY_DEBUG_H264_ENC)) {
		printf("[h264_ctrl][source] bitrate window init: current=%d min=%d max=%d\n",
		       ctrl->current_bps, ctrl->min_bps, ctrl->max_bps);
	}
}

static bool source_h264_adapt_field_enabled_locked(struct source_runtime_state *runtime,
						   uint32_t field)
{
	if (!runtime)
		return false;
	return (runtime->h264_ctrl.adapt_field_mask & field) != 0;
}

static int source_h264_apply_param_locked(struct source_runtime_state *runtime,
					  const HsvcHdmiNetDisplayH264EncParamReq *req,
					  bool reset_bitrate_window)
{
	struct source_h264_ctrl_state *ctrl = &runtime->h264_ctrl;
	h264_enc_param_t p;
	int ret = 0;

	if (req == NULL)
		return -1;
	if (runtime->enc_type != VIDENC_TYPE_H264 || !runtime->rx_fd || *runtime->rx_fd < 0) {
		printf("%s: source rx not ready for H264 control\n", __func__);
		return -1;
	}

	memset(&p, 0xFF, sizeof(p));
	if (req->intraPicRate != -1)
		p.intraPicRate = req->intraPicRate;
	// else
	// 	p.intraPicRate = HSVC_HND_H264_CTRL_MAX_GOP_FRAMES;
	if (req->bitPerSecond != -1)
		p.bitPerSecond = req->bitPerSecond;
	if (req->qpMin != -1)
		p.qpMin = req->qpMin;
	if (req->qpMax != -1)
		p.qpMax = req->qpMax;
	if (req->qpHdr != -1)
		p.qpHdr = req->qpHdr;
	if (req->fixedIntraQp != -1)
		p.fixedIntraQp = req->fixedIntraQp;

	printf("update enc para:bps=%d fixedIntraQp=%d,intraPicRate=%d\n", p.bitPerSecond, p.fixedIntraQp, p.intraPicRate);
	ret = ioctl(*runtime->rx_fd, HDMI_RX_SET_H264_ENC_PARAM, &p);
	if (ret == 0 && req->fixedIntraQp != -1)
		ctrl->current_fixed_intra_qp = req->fixedIntraQp;
	if (ret == 0 && req->bitPerSecond > 0) {
		ctrl->current_bps = req->bitPerSecond;
		if (reset_bitrate_window || !ctrl->adaptive_ready) {
			ctrl->max_bps = req->bitPerSecond;
			ctrl->min_bps = req->bitPerSecond / 4;
			if (ctrl->min_bps < HSVC_HND_H264_CTRL_MIN_BITRATE)
				ctrl->min_bps = HSVC_HND_H264_CTRL_MIN_BITRATE;
			if (ctrl->min_bps > ctrl->max_bps)
				ctrl->min_bps = ctrl->max_bps;
			ctrl->adaptive_ready = true;
		}
	}

	return ret;
}

static int source_h264_request_idr_locked(struct source_runtime_state *runtime)
{
#if 0
	return 0;
#else
	uint64_t now_ms;
	int gate_was_open;

	if (!runtime->rx_fd || *runtime->rx_fd < 0)
		return -1;

	if (ioctl(*runtime->rx_fd, HDMI_RX_REQUEST_H264_IDR, NULL) != 0) {
		printf("%s: HDMI_RX_REQUEST_H264_IDR failed errno=%d\n", __func__, errno);
		return -1;
	}
	printf("[h264_ctrl] idr req\n");

	now_ms = source_get_time_ms();
	gate_was_open = runtime->h264_ctrl.gate_non_idr_until_next_idr ? 1 : 0;
	runtime->h264_ctrl.last_idr_req_ms = now_ms;
	runtime->h264_ctrl.gate_non_idr_until_next_idr = true;
	if (!gate_was_open) {
		runtime->h264_ctrl.reset_video_kcp_on_gate = true;
		runtime->h264_ctrl.gate_started_ms = now_ms;
		runtime->h264_ctrl.last_gate_rearm_ms = now_ms;
		printf("[h264_ctrl][source] wait IDR, gate non-idr\n");
	}
	if (source_debug_enabled(HSVC_HDMI_NET_DISPLAY_DEBUG_NETWORK |
				 HSVC_HDMI_NET_DISPLAY_DEBUG_H264_ENC)) {
		printf("[h264_ctrl][source] request idr ok\n");
	}
	return 0;
#endif
}

static int source_h264_should_gate_non_idr(struct source_runtime_state *runtime)
{
	struct source_h264_ctrl_state *ctrl = &runtime->h264_ctrl;
	int gate;

	if (!runtime || runtime->enc_type != VIDENC_TYPE_H264)
		return 0;
	pthread_mutex_lock(&ctrl->mutex);
	gate = ctrl->gate_non_idr_until_next_idr ? 1 : 0;
	pthread_mutex_unlock(&ctrl->mutex);
	return gate;
}

static int source_should_hold_data_until_ctrl_connected(struct source_runtime_state *runtime)
{
	struct source_h264_ctrl_state *ctrl;
	int hold;

	if (!runtime || runtime->udp_broadcast_mode ||
	    runtime->enc_type != VIDENC_TYPE_H264)
		return 0;
	/* H264+UDP: hold media until ctrl proves sink is online. KCP uses the same
	 * gate once its liveness logic is enabled in a follow-up change. */
	if (runtime->transport_mode != HSVC_HND_HDMI_TRANSPORT_UDP &&
	    runtime->transport_mode != HSVC_HND_HDMI_TRANSPORT_KCP)
		return 0;

	ctrl = &runtime->h264_ctrl;
	pthread_mutex_lock(&ctrl->mutex);
	hold = !ctrl->ctrl_connected;
	pthread_mutex_unlock(&ctrl->mutex);

	return hold;
}

static bool source_h264_udp_sink_liveness_active(const struct source_runtime_state *runtime)
{
	return runtime &&
	       runtime->enc_type == VIDENC_TYPE_H264 &&
	       runtime->transport_mode == HSVC_HND_HDMI_TRANSPORT_UDP &&
	       !runtime->udp_broadcast_mode;
}

static void source_ctrl_close_sink_locked(struct source_runtime_state *runtime, int *ctrl_sock)
{
	if (ctrl_sock && *ctrl_sock >= 0) {
		close(*ctrl_sock);
		*ctrl_sock = -1;
	}
	pthread_mutex_lock(&runtime->h264_ctrl.mutex);
	runtime->h264_ctrl.ctrl_sock = -1;
	runtime->h264_ctrl.ctrl_connected = false;
	runtime->h264_ctrl.transport_recovery_wait_idr = true;
	pthread_mutex_unlock(&runtime->h264_ctrl.mutex);
}

static void source_ctrl_on_sink_lost(struct source_app_ctx *app,
				     struct source_runtime_state *runtime,
				     const char *reason)
{
	printf("[h264_ctrl][source] sink lost (%s), stop sending\n", reason);
	source_ctrl_close_sink_locked(runtime, &app->video_ctrl_sock);
	hsvc_hnd_frame_cache_flush(app->audio_channel.cache);
	hsvc_hnd_frame_cache_flush(app->video_channel.cache);
	usleep(HSVC_HND_H264_CTRL_RECONNECT_DELAY_US);
}

static void source_h264_on_idr_sent(struct source_runtime_state *runtime)
{
	struct source_h264_ctrl_state *ctrl = &runtime->h264_ctrl;

	if (!runtime || runtime->enc_type != VIDENC_TYPE_H264)
		return;
	pthread_mutex_lock(&ctrl->mutex);
	if (ctrl->gate_non_idr_until_next_idr) {
		ctrl->gate_non_idr_until_next_idr = false;
		ctrl->gate_started_ms = 0;
		ctrl->last_gate_rearm_ms = 0;
		printf("[h264_ctrl] IDR recovered\n");
	}
	pthread_mutex_unlock(&ctrl->mutex);
}

static int source_h264_take_gate_reset_flag(struct source_runtime_state *runtime)
{
	struct source_h264_ctrl_state *ctrl = &runtime->h264_ctrl;
	int need_reset;

	if (!runtime || runtime->enc_type != VIDENC_TYPE_H264)
		return 0;
	pthread_mutex_lock(&ctrl->mutex);
	need_reset = ctrl->reset_video_kcp_on_gate ? 1 : 0;
	ctrl->reset_video_kcp_on_gate = false;
	pthread_mutex_unlock(&ctrl->mutex);
	return need_reset;
}

static void source_h264_maybe_rearm_gate(struct source_runtime_state *runtime, int is_video_channel)
{
	struct source_h264_ctrl_state *ctrl = &runtime->h264_ctrl;
	uint64_t now_ms;
	const uint64_t gate_timeout_ms = 3000;
	const uint64_t rearm_interval_ms = 2000;

	if (!runtime || runtime->enc_type != VIDENC_TYPE_H264 || !is_video_channel)
		return;

	now_ms = source_get_time_ms();
	pthread_mutex_lock(&ctrl->mutex);
	if (!ctrl->gate_non_idr_until_next_idr || ctrl->gate_started_ms == 0) {
		pthread_mutex_unlock(&ctrl->mutex);
		return;
	}
	if (now_ms - ctrl->gate_started_ms >= gate_timeout_ms &&
	    now_ms - ctrl->last_gate_rearm_ms >= rearm_interval_ms) {
		ctrl->reset_video_kcp_on_gate = true;
		ctrl->last_gate_rearm_ms = now_ms;
		if (now_ms - ctrl->last_idr_req_ms >= HSVC_HND_H264_CTRL_IDR_COOLDOWN_MS)
			source_h264_request_idr_locked(runtime);
		printf("[h264_ctrl][source] gate timeout, rearm video kcp reset + request idr (wait=%llu ms)\n",
		       (unsigned long long)(now_ms - ctrl->gate_started_ms));
	}
	pthread_mutex_unlock(&ctrl->mutex);
}

static void source_h264_maybe_ramp_startup_bitrate(struct source_runtime_state *runtime)
{
	struct source_h264_ctrl_state *ctrl = &runtime->h264_ctrl;
	HsvcHdmiNetDisplayH264EncParamReq req = {
		.intraPicRate = -1,
		.bitPerSecond = -1,
		.qpMin = -1,
		.qpMax = -1,
		.qpHdr = -1,
		.fixedIntraQp = -1,
	};
	uint64_t now_ms;
	int step;
	int new_bps;
	int old_bps;

	if (!runtime || runtime->enc_type != VIDENC_TYPE_H264)
		return;

	pthread_mutex_lock(&ctrl->mutex);
	if (!source_h264_adapt_field_enabled_locked(runtime,
						    HSVC_HDMI_NET_DISPLAY_H264_ADAPT_FIELD_BPS)) {
		pthread_mutex_unlock(&ctrl->mutex);
		return;
	}
	if (!ctrl->startup_ramp_active || ctrl->startup_target_bps <= 0) {
		pthread_mutex_unlock(&ctrl->mutex);
		return;
	}
	now_ms = source_get_time_ms();
	if (ctrl->startup_started_ms == 0)
		ctrl->startup_started_ms = now_ms;
	/* Hold low bitrate briefly during cold-start burst. */
	if (now_ms - ctrl->startup_started_ms < 2000ULL) {
		pthread_mutex_unlock(&ctrl->mutex);
		return;
	}
	if (ctrl->startup_last_ramp_ms &&
	    now_ms - ctrl->startup_last_ramp_ms < 1000ULL) {
		pthread_mutex_unlock(&ctrl->mutex);
		return;
	}
	if (ctrl->current_bps >= ctrl->startup_target_bps) {
		ctrl->startup_ramp_active = false;
		pthread_mutex_unlock(&ctrl->mutex);
		return;
	}
	step = ctrl->startup_target_bps / 10;
	if (step < 500000)
		step = 500000;
	new_bps = ctrl->current_bps + step;
	if (new_bps > ctrl->startup_target_bps)
		new_bps = ctrl->startup_target_bps;
	if (new_bps <= ctrl->current_bps) {
		ctrl->startup_ramp_active = false;
		pthread_mutex_unlock(&ctrl->mutex);
		return;
	}
	old_bps = ctrl->current_bps;
	req.bitPerSecond = new_bps;
	if (source_h264_apply_param_locked(runtime, &req, false) == 0) {
		ctrl->startup_last_ramp_ms = now_ms;
		printf("[h264_ctrl][source] startup ramp bitrate: %d -> %d target=%d\n",
		       old_bps, new_bps, ctrl->startup_target_bps);
		if (new_bps >= ctrl->startup_target_bps)
			ctrl->startup_ramp_active = false;
	}
	pthread_mutex_unlock(&ctrl->mutex);
}

static int source_h264_payload_offset(const struct source_runtime_state *runtime)
{
	if (!runtime)
		return 0;
	return frame_header_size(runtime->transport_mode);
}

static void source_h264_clear_local_kcp_backpressure(struct source_runtime_state *runtime)
{
	struct source_h264_ctrl_state *ctrl;

	if (!runtime || runtime->enc_type != VIDENC_TYPE_H264)
		return;

	ctrl = &runtime->h264_ctrl;
	pthread_mutex_lock(&ctrl->mutex);
	ctrl->local_kcp_backpressure_streak = 0;
	ctrl->local_kcp_last_event_ms = 0;
	pthread_mutex_unlock(&ctrl->mutex);
}

static void source_h264_handle_local_kcp_backpressure(struct source_runtime_state *runtime,
						      int frame_size, int is_idr)
{
	struct source_h264_ctrl_state *ctrl;
	HsvcHdmiNetDisplayH264EncParamReq req = {
		.intraPicRate = -1,
		.bitPerSecond = -1,
		.qpMin = -1,
		.qpMax = -1,
		.qpHdr = -1,
		.fixedIntraQp = -1,
	};
	uint64_t now_ms;
	int old_bps;
	int new_bps;

	if (!runtime || runtime->transport_mode != HSVC_HND_HDMI_TRANSPORT_KCP ||
	    runtime->enc_type != VIDENC_TYPE_H264)
		return;

	ctrl = &runtime->h264_ctrl;
	pthread_mutex_lock(&ctrl->mutex);
	if (!source_h264_adapt_field_enabled_locked(runtime,
						    HSVC_HDMI_NET_DISPLAY_H264_ADAPT_FIELD_BPS)) {
		pthread_mutex_unlock(&ctrl->mutex);
		return;
	}
	source_h264_prepare_adaptive_locked(runtime);
	now_ms = source_get_time_ms();
	if (ctrl->local_kcp_last_event_ms &&
	    now_ms - ctrl->local_kcp_last_event_ms > HSVC_HND_H264_LOCAL_KCP_BP_RESET_MS) {
		ctrl->local_kcp_backpressure_streak = 0;
	}
	ctrl->local_kcp_last_event_ms = now_ms;
	ctrl->local_kcp_backpressure_streak++;

	if (ctrl->local_kcp_backpressure_streak < HSVC_HND_H264_LOCAL_KCP_BP_REDUCE_THRESHOLD ||
	    now_ms - ctrl->local_kcp_last_reduce_ms < HSVC_HND_H264_LOCAL_KCP_BP_REDUCE_INTERVAL_MS ||
	    ctrl->current_bps <= ctrl->min_bps) {
		pthread_mutex_unlock(&ctrl->mutex);
		return;
	}

	old_bps = ctrl->current_bps;
	new_bps = (old_bps * (is_idr ? 75 : 85)) / 100;
	if (new_bps < ctrl->min_bps)
		new_bps = ctrl->min_bps;
	if (new_bps == old_bps && old_bps > ctrl->min_bps)
		new_bps = old_bps - 300000;
	if (new_bps < ctrl->min_bps)
		new_bps = ctrl->min_bps;

	if (new_bps != old_bps) {
		req.bitPerSecond = new_bps;
		if (source_h264_apply_param_locked(runtime, &req, false) == 0) {
			ctrl->local_kcp_last_reduce_ms = now_ms;
			if (source_debug_enabled(HSVC_HDMI_NET_DISPLAY_DEBUG_NETWORK |
						 HSVC_HDMI_NET_DISPLAY_DEBUG_H264_ENC) ||
			    ctrl->local_kcp_backpressure_streak == HSVC_HND_H264_LOCAL_KCP_BP_REDUCE_THRESHOLD ||
			    (ctrl->local_kcp_backpressure_streak % 20) == 0) {
				printf("[h264_ctrl][source] local kcp congestion, reduce bitrate: %d -> %d streak=%u frame=%d%s\n",
				       old_bps, new_bps,
				       ctrl->local_kcp_backpressure_streak,
				       frame_size,
				       is_idr ? " idr=1" : "");
			}
		}
	}

	pthread_mutex_unlock(&ctrl->mutex);
}

static int source_h264_effective_idr_limit_bytes(const struct source_runtime_state *runtime)
{
	int limit;

	if (!runtime)
		return 0;

	limit = runtime->h264_ctrl.idr_size_limit_bytes;
	if (limit <= 0)
		return 0;

	if (runtime->transport_mode == HSVC_HND_HDMI_TRANSPORT_KCP &&
	    limit > HSVC_HND_H264_KCP_IDR_LIMIT_BYTES) {
		return HSVC_HND_H264_KCP_IDR_LIMIT_BYTES;
	}

	return limit;
}

static int source_slot_h264_payload_size(const hsvc_hnd_frame_cache_slot_t *slot,
					 const struct source_runtime_state *runtime)
{
	int payload_offset;

	if (!slot || !runtime)
		return 0;
	if ((slot->header.flags & HSVC_HND_DATA_TYPE_H264) == 0)
		return 0;
	payload_offset = source_h264_payload_offset(runtime);
	if (slot->header.size <= payload_offset)
		return 0;

	return slot->header.size - payload_offset;
}

static int source_slot_is_h264_idr(const hsvc_hnd_frame_cache_slot_t *slot,
				   const struct source_runtime_state *runtime)
{
	int payload_offset;
	int payload_size;

	if (!slot || !runtime)
		return 0;
	payload_offset = source_h264_payload_offset(runtime);
	payload_size = source_slot_h264_payload_size(slot, runtime);
	if (payload_size <= 0)
		return 0;

	return h264_payload_has_nal_type(slot->data + payload_offset, payload_size, 5);
}

static void source_h264_adjust_idr_qp(struct source_runtime_state *runtime, int idr_size_bytes)
{
	struct source_h264_ctrl_state *ctrl = &runtime->h264_ctrl;
	HsvcHdmiNetDisplayH264EncParamReq req = {
		.intraPicRate = -1,
		.bitPerSecond = -1,
		.qpMin = -1,
		.qpMax = -1,
		.qpHdr = -1,
		.fixedIntraQp = -1,
	};
	int cur_qp;
	int new_qp;
	int limit;
	int high_watermark;
	int low_watermark;
	int strong_over_limit;
	int medium_over_limit;
	int adjust_step;
	uint64_t now_ms;

	if (!runtime || runtime->enc_type != VIDENC_TYPE_H264 || idr_size_bytes <= 0)
		return;

	pthread_mutex_lock(&ctrl->mutex);
	if (!source_h264_adapt_field_enabled_locked(runtime,
						    HSVC_HDMI_NET_DISPLAY_H264_ADAPT_FIELD_INTRA_QP)) {
		pthread_mutex_unlock(&ctrl->mutex);
		return;
	}
	now_ms = source_get_time_ms();
	limit = source_h264_effective_idr_limit_bytes(runtime);
	if (limit <= 0) {
		pthread_mutex_unlock(&ctrl->mutex);
		return;
	}

	cur_qp = ctrl->current_fixed_intra_qp;
	if (cur_qp < HSVC_HND_H264_FIXED_INTRA_QP_MIN ||
	    cur_qp > HSVC_HND_H264_FIXED_INTRA_QP_MAX)
		cur_qp = HSVC_HND_H264_FIXED_INTRA_QP_DEFAULT;

	new_qp = cur_qp;
	adjust_step = 0;
	ctrl->last_idr_size_bytes = idr_size_bytes;
	high_watermark = (limit * 95) / 100;
	low_watermark = (limit * HSVC_HND_H264_IDR_QP_LOWER_RATIO_PCT) / 100;
	strong_over_limit = limit + limit / 4;
	medium_over_limit = limit + limit / 10;

	if (runtime->transport_mode == HSVC_HND_HDMI_TRANSPORT_KCP &&
	    idr_size_bytes > ((limit * 92) / 100)) {
		if (idr_size_bytes > limit + limit / 5)
			adjust_step = 3;
		else if (idr_size_bytes > limit)
			adjust_step = 2;
		else
			adjust_step = 1;
		new_qp += adjust_step;
		ctrl->small_idr_streak = 0;
	} else if (idr_size_bytes > limit) {
		if (idr_size_bytes > strong_over_limit)
			adjust_step = 3;
		else if (idr_size_bytes > medium_over_limit)
			adjust_step = 2;
		else
			adjust_step = 1;
		new_qp += adjust_step;
		ctrl->small_idr_streak = 0;
	} else if (idr_size_bytes > high_watermark) {
		adjust_step = 1;
		new_qp += adjust_step;
		ctrl->small_idr_streak = 0;
	} else if (idr_size_bytes < low_watermark) {
		if (++ctrl->small_idr_streak >= HSVC_HND_H264_IDR_QP_LOWER_STREAK) {
			if ((now_ms - ctrl->last_qp_decrease_ms) >= HSVC_HND_H264_IDR_QP_LOWER_COOLDOWN_MS) {
				adjust_step = -1;
				new_qp += adjust_step;
				ctrl->last_qp_decrease_ms = now_ms;
			}
			ctrl->small_idr_streak = 0;
		}
	} else {
		ctrl->small_idr_streak = 0;
	}

	if (new_qp < HSVC_HND_H264_FIXED_INTRA_QP_MIN)
		new_qp = HSVC_HND_H264_FIXED_INTRA_QP_MIN;
	if (new_qp > HSVC_HND_H264_FIXED_INTRA_QP_MAX)
		new_qp = HSVC_HND_H264_FIXED_INTRA_QP_MAX;

	if (new_qp != cur_qp ||
	    source_debug_enabled(HSVC_HDMI_NET_DISPLAY_DEBUG_H264_ENC)) {
		printf("[ctrl]IDR=%d lim=%d low=%d qp:%d->%d small_streak=%d\n",
		       idr_size_bytes, limit, low_watermark, cur_qp, new_qp,
		       ctrl->small_idr_streak);
	}

	if (new_qp != cur_qp) {
		req.fixedIntraQp = new_qp;
		if (source_h264_apply_param_locked(runtime, &req, false) == 0) {
			printf("[h264_ctrl][source] IDR payload=%d limit=%d adjust fixedIntraQp %d -> %d\n",
			       idr_size_bytes, limit, cur_qp, new_qp);
		}
	}

	pthread_mutex_unlock(&ctrl->mutex);
}

static void source_h264_mark_transport_recovery_needed(struct source_runtime_state *runtime,
						       const char *tag)
{
	struct source_h264_ctrl_state *ctrl = &runtime->h264_ctrl;
	uint64_t now_ms;

	if ((runtime->transport_mode != HSVC_HND_HDMI_TRANSPORT_UDP &&
	     runtime->transport_mode != HSVC_HND_HDMI_TRANSPORT_KCP) ||
	    runtime->enc_type != VIDENC_TYPE_H264)
		return;

	/* Do not toggle epoch or set wait_idr anymore: continue sending with the same epoch.
	 * The sink detects packet loss by frame-sequence gaps and requests IDR;
	 * only one additional IDR request is needed here. */
	pthread_mutex_lock(&ctrl->mutex);
	now_ms = source_get_time_ms();
	if (now_ms - ctrl->last_idr_req_ms >= HSVC_HND_H264_CTRL_IDR_COOLDOWN_MS)
		source_h264_request_idr_locked(runtime);
	pthread_mutex_unlock(&ctrl->mutex);

	if (source_debug_enabled(HSVC_HDMI_NET_DISPLAY_DEBUG_NETWORK |
				 HSVC_HDMI_NET_DISPLAY_DEBUG_H264_ENC)) {
		printf("[h264_ctrl][source] transport loss, request IDR: %s\n",
		       tag ? tag : "unknown");
	}
}

/* Temporarily shrink IDR size on recovery requests:
 * lower bitrate and raise fixedIntraQp for faster keyframe delivery. */
static void source_h264_apply_idr_rescue_locked(struct source_runtime_state *runtime,
					       uint32_t reason, uint64_t now_ms)
{
	struct source_h264_ctrl_state *ctrl = &runtime->h264_ctrl;
	HsvcHdmiNetDisplayH264EncParamReq req = {
		.intraPicRate = -1,
		.bitPerSecond = -1,
		.qpMin = -1,
		.qpMax = -1,
		.qpHdr = -1,
		.fixedIntraQp = -1,
	};
	int cur_qp = ctrl->current_fixed_intra_qp;
	int target_qp;
	int target_bps;

	if (now_ms - ctrl->last_idr_rescue_ms < HSVC_HND_H264_CTRL_IDR_COOLDOWN_MS)
		return;

	if (cur_qp < HSVC_HND_H264_FIXED_INTRA_QP_MIN ||
	    cur_qp > HSVC_HND_H264_FIXED_INTRA_QP_MAX)
		cur_qp = HSVC_HND_H264_FIXED_INTRA_QP_DEFAULT;
	target_qp = cur_qp + (reason == HSVC_HND_VIDEO_CTRL_REASON_UDP_DROP ? 2 : 1);
	if (target_qp > HSVC_HND_H264_FIXED_INTRA_QP_MAX)
		target_qp = HSVC_HND_H264_FIXED_INTRA_QP_MAX;

	target_bps = (ctrl->current_bps *
		      (reason == HSVC_HND_VIDEO_CTRL_REASON_UDP_DROP ? 80 : 90)) / 100;
	if (target_bps < ctrl->min_bps)
		target_bps = ctrl->min_bps;
	if (target_bps > ctrl->current_bps)
		target_bps = ctrl->current_bps;

	if (target_bps < ctrl->current_bps &&
	    source_h264_adapt_field_enabled_locked(runtime,
						   HSVC_HDMI_NET_DISPLAY_H264_ADAPT_FIELD_BPS))
		req.bitPerSecond = target_bps;
	if (target_qp > cur_qp &&
	    source_h264_adapt_field_enabled_locked(runtime,
						   HSVC_HDMI_NET_DISPLAY_H264_ADAPT_FIELD_INTRA_QP))
		req.fixedIntraQp = target_qp;
	if (req.bitPerSecond == -1 && req.fixedIntraQp == -1)
		return;
	if (source_h264_apply_param_locked(runtime, &req, false) == 0) {
		ctrl->last_idr_rescue_ms = now_ms;
		printf("[h264_ctrl][source] IDR rescue apply: reason=%s bps=%d fixedIntraQp=%d\n",
		       source_ctrl_reason_name(reason),
		       req.bitPerSecond,
		       req.fixedIntraQp);
	}
}

static void source_h264_handle_feedback(struct source_runtime_state *runtime,
					const hsvc_hnd_video_ctrl_msg_t *msg)
{
	struct source_h264_ctrl_state *ctrl = &runtime->h264_ctrl;
	HsvcHdmiNetDisplayH264EncParamReq req = {
		.intraPicRate = -1,
		.bitPerSecond = -1,
		.qpMin = -1,
		.qpMax = -1,
		.qpHdr = -1,
		.fixedIntraQp = -1,
	};
	uint64_t now_ms;
	int step;

	if (runtime->enc_type != VIDENC_TYPE_H264)
		return;

	pthread_mutex_lock(&ctrl->mutex);
	source_h264_prepare_adaptive_locked(runtime);
	now_ms = source_get_time_ms();

	switch (msg->msg_type) {
	case HSVC_HND_VIDEO_CTRL_MSG_CONGESTION:
		/* Do not set transport_recovery_wait_idr or flush cache anymore:
		 * keep sending existing frames (including P-frames), and the decoder
		 * recovers naturally after the IDR arrives. */
		if (source_debug_enabled(HSVC_HDMI_NET_DISPLAY_DEBUG_NETWORK)) {
			printf("[h264_ctrl][source] congestion: reason=%s metric0=%u current_bps=%d%s\n",
			       source_ctrl_reason_name(msg->reason),
			       (unsigned int)msg->metric0,
			       ctrl->current_bps,
			       ctrl->handle_sink_idr_request ? ", prepare IDR" : ", sink IDR disabled");
		}
		ctrl->startup_ramp_active = false;
		if (ctrl->handle_sink_idr_request) {
			if (msg->reason == HSVC_HND_VIDEO_CTRL_REASON_SINK_RESTART ||
			    msg->reason == HSVC_HND_VIDEO_CTRL_REASON_UDP_DROP) {
				source_h264_apply_idr_rescue_locked(runtime, msg->reason, now_ms);
			}
			if (now_ms - ctrl->last_idr_req_ms >= HSVC_HND_H264_CTRL_IDR_COOLDOWN_MS)
				source_h264_request_idr_locked(runtime);
		}

		if (msg->reason == HSVC_HND_VIDEO_CTRL_REASON_UDP_DROP &&
		    source_h264_adapt_field_enabled_locked(runtime,
							   HSVC_HDMI_NET_DISPLAY_H264_ADAPT_FIELD_BPS) &&
		    ctrl->current_bps > ctrl->min_bps) {
			int new_bps = (ctrl->current_bps * 3) / 4;

			if (new_bps < ctrl->min_bps)
				new_bps = ctrl->min_bps;
			if (new_bps == ctrl->current_bps && ctrl->current_bps > ctrl->min_bps)
				new_bps = ctrl->current_bps - 200000;
			if (new_bps < ctrl->min_bps)
				new_bps = ctrl->min_bps;
			if (new_bps != ctrl->current_bps) {
				req.bitPerSecond = new_bps;
				if (source_debug_enabled(HSVC_HDMI_NET_DISPLAY_DEBUG_NETWORK |
							 HSVC_HDMI_NET_DISPLAY_DEBUG_H264_ENC)) {
					printf("[h264_ctrl][source] reduce bitrate: %d -> %d\n",
					       ctrl->current_bps, new_bps);
				}
				source_h264_apply_param_locked(runtime, &req, false);
			}
		}
		break;
	case HSVC_HND_VIDEO_CTRL_MSG_RECOVERY:
	{
		int old_bps;
		int cur_qp;
		int target_qp;

		if (source_debug_enabled(HSVC_HDMI_NET_DISPLAY_DEBUG_NETWORK)) {
			printf("[h264_ctrl][source] recovery: current_bps=%d max_bps=%d\n",
			       ctrl->current_bps, ctrl->max_bps);
		}
		if (now_ms - ctrl->last_bitrate_raise_ms < HSVC_HND_H264_CTRL_RAISE_INTERVAL_MS)
			break;
		if (!source_h264_adapt_field_enabled_locked(runtime,
							    HSVC_HDMI_NET_DISPLAY_H264_ADAPT_FIELD_BPS) ||
		    ctrl->current_bps >= ctrl->max_bps)
			goto maybe_recover_qp;

		step = ctrl->current_bps / 10;
		if (step < 500000)
			step = 500000;
		req.bitPerSecond = ctrl->current_bps + step;
		if (req.bitPerSecond > ctrl->max_bps)
			req.bitPerSecond = ctrl->max_bps;
		old_bps = ctrl->current_bps;
		if (req.bitPerSecond != ctrl->current_bps &&
		    source_h264_apply_param_locked(runtime, &req, false) == 0) {
			if (source_debug_enabled(HSVC_HDMI_NET_DISPLAY_DEBUG_NETWORK |
						 HSVC_HDMI_NET_DISPLAY_DEBUG_H264_ENC)) {
				printf("[h264_ctrl][source] raise bitrate: %d -> %d\n",
				       old_bps, req.bitPerSecond);
			}
			ctrl->last_bitrate_raise_ms = now_ms;
		}
maybe_recover_qp:
		cur_qp = ctrl->current_fixed_intra_qp;
		if (cur_qp < HSVC_HND_H264_FIXED_INTRA_QP_MIN ||
		    cur_qp > HSVC_HND_H264_FIXED_INTRA_QP_MAX)
			cur_qp = HSVC_HND_H264_FIXED_INTRA_QP_DEFAULT;
		/* Stability guard:
		 * avoid 1-step oscillation (e.g. 19 <-> 20) in good network.
		 * Recovery lowers fixedIntraQp only when it is far above baseline. */
		if (source_h264_adapt_field_enabled_locked(runtime,
							   HSVC_HDMI_NET_DISPLAY_H264_ADAPT_FIELD_INTRA_QP) &&
		    cur_qp > (HSVC_HND_H264_FIXED_INTRA_QP_DEFAULT + 4)) {
			HsvcHdmiNetDisplayH264EncParamReq qp_req = {
				.intraPicRate = -1,
				.bitPerSecond = -1,
				.qpMin = -1,
				.qpMax = -1,
				.qpHdr = -1,
				.fixedIntraQp = -1,
			};

			target_qp = cur_qp - 1;
			if (target_qp < (HSVC_HND_H264_FIXED_INTRA_QP_DEFAULT + 4))
				target_qp = HSVC_HND_H264_FIXED_INTRA_QP_DEFAULT + 4;
			if (target_qp != cur_qp) {
				qp_req.fixedIntraQp = target_qp;
				if (source_h264_apply_param_locked(runtime, &qp_req, false) == 0 &&
				    source_debug_enabled(HSVC_HDMI_NET_DISPLAY_DEBUG_NETWORK |
						     HSVC_HDMI_NET_DISPLAY_DEBUG_H264_ENC)) {
					printf("[h264_ctrl][source] recovery lower fixedIntraQp: %d -> %d\n",
					       cur_qp, target_qp);
				}
			}
		}
		break;
	}
	default:
		break;
	}

	pthread_mutex_unlock(&ctrl->mutex);
}

static int frame_header_size(hsvc_hnd_hdmi_transport_mode_t mode)
{
	return (mode == HSVC_HND_HDMI_TRANSPORT_UDP ||
		mode == HSVC_HND_HDMI_TRANSPORT_KCP) ?
		(int)sizeof(hsvc_hnd_data_header_t) : 0;
}

static void track_audio_send_stats(const hsvc_hnd_frame_cache_slot_t *slot)
{
	if (!slot)
		return;
	hnd_accum_send_stats(&audio_frame_rate, 1, 1, slot->header.size);
}

static void track_video_send_stats(const hsvc_hnd_frame_cache_slot_t *slot)
{
	static uint32_t last_epoch;
	static int32_t last_pts;
	int media_frames = 1;

	if (!slot)
		return;

	if (slot->header.stream_epoch != last_epoch) {
		last_epoch = slot->header.stream_epoch;
		last_pts = INT32_MIN;
	}
	if (slot->header.pts == last_pts)
		media_frames = 0;
	else
		last_pts = slot->header.pts;

	hnd_accum_send_stats(&video_frame_rate, 1, media_frames, slot->header.size);
}

/* Print only obvious video send stalls (> HSVC_HND_FRAME_JITTER_LOG_MS). */
static void source_log_video_send_jitter(const hsvc_hnd_data_header_t *header,
					 uint64_t send_start_us, int cache_pending)
{
	static uint64_t s_last_us;
	struct timeval tv;
	uint64_t now_us;

	if (!header)
		return;
	if (!source_debug_enabled(HSVC_HDMI_NET_DISPLAY_DEBUG_FRAME_JITTER)) {
		/* Keep interval baseline only when logging is enabled. */
		return;
	}

	gettimeofday(&tv, NULL);
	now_us = (uint64_t)tv.tv_sec * 1000000ULL + (uint64_t)tv.tv_usec;
	if (s_last_us != 0) {
		uint64_t dwall_ms = (now_us - s_last_us) / 1000ULL;

		if (dwall_ms > HSVC_HND_FRAME_JITTER_LOG_MS) {
			uint32_t send_ms = 0;

			if (send_start_us != 0 && now_us >= send_start_us)
				send_ms = (uint32_t)((now_us - send_start_us) / 1000ULL);
			printf("[HND][SEND] idx=%u dwall=%u send=%u size=%d cache=%d\n",
			       (unsigned int)header->frame_index,
			       (unsigned int)dwall_ms,
			       (unsigned int)send_ms,
			       (int)header->size,
			       cache_pending);
		}
	}
	s_last_us = now_us;
}

static void source_log_sent_frame(struct source_sender_ctx *sender,
				  hsvc_hnd_frame_cache_slot_t *slot,
				  const char *transport)
{
	struct source_channel_ctx *channel = sender->channel;
	int is_video = strcmp(channel->name, "video") == 0;
	int is_h264 = (slot->header.flags & HSVC_HND_DATA_TYPE_H264) != 0;
	int has_idr = 0;
	int should_log = 0;

	if (is_video && is_h264 && slot->header.size > (int)sizeof(slot->header))
		has_idr = h264_payload_has_nal_type(slot->data + sizeof(slot->header),
						    slot->header.size - (int)sizeof(slot->header), 5);

	if (is_video) {
		if (has_idr || slot->header.frame_index == 0 || (slot->header.frame_index % 120) == 0)
			should_log = 1;
	} else {
		if (slot->header.frame_index == 0 || (slot->header.frame_index % 500) == 0)
			should_log = 1;
	}

	if (!should_log)
		return;

	printf("[stream][source] send %s/%s epoch=0x%08x idx=%u pts=%ld size=%ld%s\n",
	       transport,
	       channel->name,
	       (unsigned int)slot->header.stream_epoch,
	       (unsigned int)slot->header.frame_index,
	       (long)slot->header.pts,
	       (long)slot->header.size,
	       has_idr ? " idr=1" : "");
}

static int send_tcp_cached_frame(struct source_sender_ctx *sender, hsvc_hnd_frame_cache_slot_t *slot)
{
	struct source_channel_ctx *channel = sender->channel;
#ifdef DEBUG_VIDEO_SEQ
	static uint32_t s_video_send_seq = 0;
	if (strcmp(channel->name, "video") == 0)
		printf("seq=%" PRIu32 "\n", s_video_send_seq++);
#endif

	if (sender->track_send_stats)
		sender->track_send_stats(slot);
	/* Send header + payload in one writev call to reduce syscall overhead
	 * and avoid Nagle batching even when TCP_NODELAY is set. */
	return hsvc_hnd_transport_tcp_send2(*channel->sock,
				   &slot->header, sizeof(slot->header),
				   slot->data, slot->header.size);
}

static int send_udp_cached_frame(struct source_sender_ctx *sender, hsvc_hnd_frame_cache_slot_t *slot,
				 const struct sockaddr_in *server_addr)
{
	struct source_channel_ctx *channel = sender->channel;
#ifdef DEBUG_VIDEO_SEQ
	static uint32_t s_video_send_seq = 0;
	if (strcmp(channel->name, "video") == 0)
		printf("seq=%" PRIu32 "\n", s_video_send_seq++);
#endif

	if (sender->track_send_stats)
		sender->track_send_stats(slot);
	return hsvc_hnd_transport_udp_send(*channel->sock, slot->data, slot->header.size,
				      (const struct sockaddr *)server_addr,
				      sizeof(*server_addr));
}

static int send_kcp_cached_frame(struct source_sender_ctx *sender, hsvc_hnd_frame_cache_slot_t *slot,
				 hsvc_hnd_transport_kcp_ctx_t *kcp_ctx)
{
	struct source_channel_ctx *channel = sender->channel;
#ifdef DEBUG_VIDEO_SEQ
	static uint32_t s_video_send_seq = 0;
	if (strcmp(channel->name, "video") == 0)
		printf("seq=%" PRIu32 "\n", s_video_send_seq++);
#endif

	if (sender->track_send_stats)
		sender->track_send_stats(slot);
	return hsvc_hnd_transport_kcp_send(kcp_ctx, slot->data, slot->header.size);
}

static void fill_audio_frame_header(hsvc_hnd_data_header_t *header,
				    struct source_runtime_state *runtime,
				    int payload_size, int32_t pts)
{
	memset(header, 0, sizeof(*header));
	header->size = payload_size + frame_header_size(runtime->transport_mode);
	header->pts = pts;
	header->sample_rate = get_sample_rate(runtime);
	header->stream_epoch = runtime->stream.epoch;
	header->frame_index = runtime->stream.next_audio_frame_index++;
	hsvc_hnd_protocol_fill_crc(header);
}

static void fill_video_frame_header(hsvc_hnd_data_header_t *header,
				    struct source_runtime_state *runtime,
				    int payload_size, int32_t pts)
{
	memset(header, 0, sizeof(*header));
	header->size = payload_size + frame_header_size(runtime->transport_mode);
	header->pts = pts;
	header->stream_epoch = runtime->stream.epoch;
	header->frame_index = runtime->stream.next_video_frame_index++;
	header->flags = (runtime->enc_type == VIDENC_TYPE_JPEG) ? HSVC_HND_DATA_TYPE_JPEG : HSVC_HND_DATA_TYPE_H264;

	/* Poll resolution at most once every VIDEO_INFO_POLL_FRAMES frames to
	 * amortise ioctl cost. jdo_change_quality reads the same cached value. */
	if (runtime->rx_fd && *runtime->rx_fd >= 0) {
		if (++runtime->rate_control.video_info_poll_cnt >= VIDEO_INFO_POLL_FRAMES) {
			struct hdmi_rx_video_info rx_info = {0};
			runtime->rate_control.video_info_poll_cnt = 0;
			if (ioctl(*runtime->rx_fd, HDMI_RX_GET_VIDEO_INFO, &rx_info) == 0) {
				runtime->rate_control.cached_width  = rx_info.width;
				runtime->rate_control.cached_height = rx_info.height;
			}
		}
	}
	header->width  = runtime->rate_control.cached_width;
	header->height = runtime->rate_control.cached_height;
	hsvc_hnd_protocol_fill_crc(header);
}

static void post_audio_frame(hsvc_hnd_frame_cache_slot_t *slot,
			     struct source_runtime_state *runtime)
{
	(void)runtime;
	(void)slot;
}

static void post_video_frame(hsvc_hnd_frame_cache_slot_t *slot,
			     struct source_runtime_state *runtime)
{
	int idr_payload_size;

	if (runtime->enc_type == VIDENC_TYPE_JPEG)
		jdo_change_quality(slot->header.size, runtime);
	if (runtime->enc_type == VIDENC_TYPE_H264 &&
	    source_slot_is_h264_idr(slot, runtime)) {
			idr_payload_size = source_slot_h264_payload_size(slot, runtime);
		source_h264_adjust_idr_qp(runtime, idr_payload_size);
	}
}

static uint32_t get_sample_rate(struct source_runtime_state *runtime)
{
	struct snd_hw_info info;
	uint32_t rate;

	if (source_get_audio_hw_info(runtime, &info) != 0)
		return runtime->cached_sample_rate;

	rate = info.pcm_params.rate;
	if (rate != runtime->cached_sample_rate) {
		printf("sample_rate changed: %lu -> %lu\n",
		       (unsigned long)runtime->cached_sample_rate,
		       (unsigned long)rate);
		runtime->cached_sample_rate = rate;
	}
	return rate;
}

static int source_get_audio_hw_info(struct source_runtime_state *runtime, struct snd_hw_info *info)
{
	if (!runtime || !info)
		return -1;
	if (runtime->sndinfo_fd < 0) {
		runtime->sndinfo_fd = open("/dev/sndC0i2si", O_RDONLY);
		if (runtime->sndinfo_fd < 0) {
			perror("open /dev/sndC0i2si error\n");
			return -1;
		}
	}
	if (ioctl(runtime->sndinfo_fd, SND_IOCTL_GET_HW_INFO, info) < 0) {
		perror("get snd info error.\n");
		return -1;
	}
	return 0;
}

static int source_audio_codec_supported(struct source_runtime_state *runtime, enum HCAVCodecID *codec_id)
{
	struct snd_hw_info info;

	if (source_get_audio_hw_info(runtime, &info) != 0)
		return 1;
	if (codec_id)
		*codec_id = info.pcm_params.codec_id;
	return !(info.pcm_params.codec_id == HC_AVCODEC_ID_AC3 ||
		 info.pcm_params.codec_id == HC_AVCODEC_ID_EAC3 ||
		 info.pcm_params.codec_id == HC_AVCODEC_ID_DTS);
}

static int read_audio_header(AvPktHd *hdr, struct source_runtime_state *runtime)
{
#ifndef __HCRTOS__
	if (read_data(*runtime->audio_kshm_fd, (uint8_t *)hdr, sizeof(*hdr),
		      runtime->stop_read) != 0)
		return -1;
#else
	if (read_data(runtime->audio_read_hdl, (uint8_t *)hdr, sizeof(*hdr),
		      runtime->stop_read) != 0)
		return -1;
#endif
	return 0;
}

static int read_video_header(AvPktHd *hdr, struct source_runtime_state *runtime)
{
#ifndef __HCRTOS__
	if (read_data(*runtime->video_kshm_fd, (uint8_t *)hdr, sizeof(*hdr),
		      runtime->stop_read) != 0)
		return -1;
#else
	if (read_data(runtime->video_read_hdl, (uint8_t *)hdr, sizeof(*hdr),
		      runtime->stop_read) != 0)
		return -1;
#endif
	return 0;
}

static int read_audio_payload(uint8_t *payload, int payload_size, int payload_offset,
			      struct source_runtime_state *runtime)
{
#ifndef __HCRTOS__
	return read_data(*runtime->audio_kshm_fd, payload + payload_offset, payload_size,
			 runtime->stop_read);
#else
	return read_data(runtime->audio_read_hdl, payload + payload_offset, payload_size,
			 runtime->stop_read);
#endif
}

static int read_video_payload(uint8_t *payload, int payload_size, int payload_offset,
			      struct source_runtime_state *runtime)
{
#ifndef __HCRTOS__
	return read_data(*runtime->video_kshm_fd, payload + payload_offset, payload_size,
			 runtime->stop_read);
#else
	return read_data(runtime->video_read_hdl, payload + payload_offset, payload_size,
			 runtime->stop_read);
#endif
}

#ifndef __HCRTOS__
static int read_data(int fd, uint8_t *buf, int size, const bool *stop_flag)
{
	uint8_t *p = buf;
	int remain = size;
	int n;

	while (remain > 0 && !*stop_flag) {
		n = read(fd, p, remain);
		if (n == remain)
			return 0;
		if (n > 0) {
			p += n;
			remain -= n;
			continue;
		}
		usleep(3*1000);
	}

	return remain == 0 ? 0 : -1;
}
#else

static int kshm_read_ext(kshm_handle_t hdl, void *buf, size_t size)
{
	struct kshm_info *info = (struct kshm_info *)hdl;
	void *request = NULL;

	if (!info || !size) {
		return KSHM_FAIL;
	}

	request = kshm_request_read(hdl, size);
	if (!request) {
		return KSHM_FAIL;
	}
	memcpy(buf, request, size);

	kshm_update_read(hdl, size);

	return size;
}
static int read_data(struct kshm_info *hdl, uint8_t *buf, int size, const bool *stop_flag)
{
	uint8_t *p = buf;
	int remain = size;
	int n;

	while (remain > 0 && !*stop_flag) {
		n = kshm_read_ext(hdl, p, remain);
		if (n == remain)
			return 0;
		if (n > 0) {
			p += n;
			remain -= n;
			continue;
		}
		usleep(3*1000);
	}

	return remain == 0 ? 0 : -1;
}
#endif

static int update_enc_table(int rx_fd, struct hsvc_hnd_jenc_rdo *rdo)
{
	struct jpeg_enc_quant enc_table;

		HSVC_HND_D_PRINT("(y, c) = (%d, %d)\n", hsvc_hnd_jenc_rdo_y_q_index(rdo), hsvc_hnd_jenc_rdo_c_q_index(rdo));
	memcpy(&enc_table.dec_quant_y , hsvc_hnd_jpeg_quant_tables[hsvc_hnd_jenc_rdo_y_q_index(rdo)].dec_table,64);
	memcpy(&enc_table.enc_quant_y , hsvc_hnd_jpeg_quant_tables[hsvc_hnd_jenc_rdo_y_q_index(rdo)].enc_table, 128);

	memcpy(&enc_table.dec_quant_c , hsvc_hnd_jpeg_quant_tables[hsvc_hnd_jenc_rdo_c_q_index(rdo)].dec_table, 64);
	memcpy(&enc_table.enc_quant_c , hsvc_hnd_jpeg_quant_tables[hsvc_hnd_jenc_rdo_c_q_index(rdo)].enc_table, 128);

	if (ioctl(rx_fd, HDMI_RX_SET_ENC_QUANT, &enc_table) != 0)
		printf("%s:%d, set enc table error.\n", __func__, __LINE__);
	return 0;
}

static void jdo_change_quality(int32_t size, struct source_runtime_state *runtime)
{
	if(runtime->rate_control.frame_size_default == 0){
		/* Resolution is already cached by fill_video_frame_header on this
		 * frame, so no second ioctl(HDMI_RX_GET_VIDEO_INFO) is needed. */
		uint16_t cur_width = runtime->rate_control.cached_width;
		if(cur_width != runtime->rate_control.last_video_width){
			runtime->rate_control.last_video_width = cur_width;
			if(runtime->rate_control.last_video_width > 1280)
				runtime->rate_control.frame_size = FRAME_SIZE_MAX;
			else
				runtime->rate_control.frame_size = (FRAME_SIZE_MAX * 30) / 60;

			HSVC_HND_D_PRINT("frame_size: %d, width: %d\n",
				runtime->rate_control.frame_size,
				runtime->rate_control.last_video_width);
		}
	}else {
		runtime->rate_control.frame_size = runtime->rate_control.frame_size_default;
	}

	runtime->rate_control.threshold++;

	/* Use integer arithmetic: 20% -> (*5 > frame_size), 30% -> (*10 > frame_size*3) */
	if (runtime->rate_control.threshold >= 3 &&
	    (size < runtime->rate_control.frame_size) &&
	    (runtime->rate_control.frame_size - size) * 5 >
	    runtime->rate_control.frame_size) {
		hsvc_hnd_jenc_rdo_rate_control(&runtime->rate_control.rdo,
				      HSVC_HND_JENC_RDO_OP_INCREASE_BITRATE);
		update_enc_table(*runtime->rx_fd, &runtime->rate_control.rdo);
		runtime->rate_control.threshold = 0;
	}else if (runtime->rate_control.threshold >= 3 &&
		  (size > runtime->rate_control.frame_size) &&
		  (size - runtime->rate_control.frame_size) >
		  0.3 * runtime->rate_control.frame_size) {
		hsvc_hnd_jenc_rdo_rate_control(&runtime->rate_control.rdo,
				      HSVC_HND_JENC_RDO_OP_REDUCE_BITRATE);
		update_enc_table(*runtime->rx_fd, &runtime->rate_control.rdo);
		runtime->rate_control.threshold = 0;
	}
}

static void *run_source_producer(struct source_producer_ctx *producer)
{
	struct source_channel_ctx *channel = producer->channel;
	struct source_runtime_state *runtime = producer->runtime;
	AvPktHd hdr = {0};
	hsvc_hnd_frame_cache_slot_t *slot;
	uint64_t last_data_ts_us = 0;
	uint64_t last_produce_us = 0;
	unsigned int kshm_hdr_fail_streak = 0;
	unsigned int kshm_bad_size_streak = 0;
	uint64_t last_kshm_diag_us = 0;
	int32_t last_audio_log_pts = 0;
	int audio_log_pts_valid = 0;
	uint64_t audio_t_before_read_us = 0;
	int audio_t_before_read_valid = 0;
	uint64_t audio_diag_pre_read_us = 0;
	uint64_t audio_diag_kshm_io_us = 0;
	uint64_t last_audio_diag_log_us = 0;
	int audio_diag_valid = 0;
	int header_size = frame_header_size(runtime->transport_mode);
	const int is_audio_producer = (strcmp(channel->name, "audio") == 0);

	printf("%s_data_thread:%d\n", channel->name, __LINE__);
	while (!*runtime->stop_read) {
		slot = hsvc_hnd_frame_cache_acquire_write(channel->cache, producer->write_timeout_ms);
		if (!slot) {
			log_drop_event(channel->name, "cache_acquire_write_failed", 0);
			usleep(10 * 1000);
			continue;
		}

		while (true) {
			memset(&hdr, 0, sizeof(hdr));
			if (is_audio_producer) {
				struct timeval tv;

				gettimeofday(&tv, NULL);
				audio_t_before_read_us = (uint64_t)tv.tv_sec * 1000000ULL +
							 (uint64_t)tv.tv_usec;
				audio_t_before_read_valid = 1;
			}
			if (producer->read_header(&hdr, runtime) != 0) {
				if (is_audio_producer) {
					struct timeval tv;
					uint64_t now_us;
					int throttle_ok;

					kshm_hdr_fail_streak++;
					kshm_bad_size_streak = 0;
					gettimeofday(&tv, NULL);
					now_us = (uint64_t)tv.tv_sec * 1000000ULL + (uint64_t)tv.tv_usec;
					throttle_ok = (last_kshm_diag_us == 0 ||
						       now_us - last_kshm_diag_us >= 500000ULL ||
						       kshm_hdr_fail_streak <= 3);
					if (!*runtime->stop_read && throttle_ok) {
						last_kshm_diag_us = now_us;
						printf("[producer][audio] read_header fail: kshm no hdr data "
						       "(driver idle or not ready yet). "
						       "streak=%u since_last_ok_ms=%llu "
						       "| if streak grows here, not reader slowness before read; "
						       "reader overload more often shows cache full / long intervals after OK frames\n",
						       kshm_hdr_fail_streak,
						       last_produce_us ? (unsigned long long)((now_us - last_produce_us) / 1000ULL) : 0ULL);
					}
				}
				if (producer->stop_on_read_error || *runtime->stop_read)
					return NULL;
				usleep(5 * 1000);
				continue;
			}

			if (is_audio_producer)
				kshm_hdr_fail_streak = 0;

			if (hdr.size <= 0) {
				if (is_audio_producer) {
					struct timeval tv;
					uint64_t now_us;
					int throttle_ok;

					kshm_bad_size_streak++;
					gettimeofday(&tv, NULL);
					now_us = (uint64_t)tv.tv_sec * 1000000ULL + (uint64_t)tv.tv_usec;
					throttle_ok = (last_kshm_diag_us == 0 ||
						       now_us - last_kshm_diag_us >= 500000ULL ||
						       kshm_bad_size_streak <= 3);
					if (!*runtime->stop_read && throttle_ok) {
						last_kshm_diag_us = now_us;
						printf("[producer][audio] hdr.size invalid: size=%d streak=%u "
						       "(check driver AvPktHd; <=0 is not payload backpressure from this thread)\n",
						       hdr.size, kshm_bad_size_streak);
					}
				}
				if (*runtime->stop_read)
					break;
				usleep(5 * 1000);
				continue;
			}

			if (is_audio_producer)
				kshm_bad_size_streak = 0;

			if (hsvc_hnd_frame_cache_reserve(slot, hdr.size + header_size, HSVC_HND_FRAME_CACHE_DEFAULT_DATA_SIZE) != 0) {
				printf("%s:%d,Not enough memory\n", __func__, __LINE__);
				log_drop_event(channel->name, "cache_reserve_failed_drop", ENOMEM);
				if (*runtime->stop_read)
					break;
				usleep(5 * 1000);
				continue;
			}

			if (producer->read_payload(slot->data, hdr.size, header_size, runtime) != 0) {
				if (!*runtime->stop_read)
					printf("read %s data from kshm err\n", channel->name);
				if (producer->stop_on_read_error || *runtime->stop_read)
					return NULL;
				usleep(5 * 1000);
				continue;
			}
			if (is_audio_producer) {
				static unsigned int s_unsupported_audio_codec_drop_cnt = 0;
				enum HCAVCodecID codec_id = HC_AVCODEC_ID_NONE;

				if (!source_audio_codec_supported(runtime, &codec_id)) {
					s_unsupported_audio_codec_drop_cnt++;
					if (s_unsupported_audio_codec_drop_cnt <= 3 ||
					    (s_unsupported_audio_codec_drop_cnt % 100) == 0) {
						printf("[audio][source] drop unsupported codec frame #%u: codec_id=%d size=%d pts=%ld\n",
						       s_unsupported_audio_codec_drop_cnt,
						       (int)codec_id,
						       hdr.size,
						       (long)hdr.pts);
					}
					continue;
				}
			}

			if (is_audio_producer && audio_t_before_read_valid) {
				struct timeval tv;
				uint64_t after_payload_us;

				gettimeofday(&tv, NULL);
				after_payload_us = (uint64_t)tv.tv_sec * 1000000ULL +
						   (uint64_t)tv.tv_usec;
				audio_diag_kshm_io_us = after_payload_us - audio_t_before_read_us;
				audio_diag_pre_read_us = last_produce_us ?
					(audio_t_before_read_us - last_produce_us) : 0;
				audio_diag_valid = 1;
			}

			producer->fill_header(&slot->header, runtime, hdr.size, hdr.pts);
			if (header_size > 0)
				memcpy(slot->data, &slot->header, sizeof(slot->header));
			producer->post_produce(slot, runtime);
			if (strcmp(channel->name, "audio") == 0) {
				struct timeval tv;
				uint64_t now_us;

				gettimeofday(&tv, NULL);
				now_us = (uint64_t)tv.tv_sec * 1000000ULL + (uint64_t)tv.tv_usec;

				if (last_data_ts_us == 0) {
					printf("[producer][%s] first data: size=%d pts=%ld\n",
					       channel->name, hdr.size, (long)hdr.pts);
				} else {
					uint64_t delta_us = now_us - last_data_ts_us;
					if (delta_us > 50000 &&
					    (last_audio_diag_log_us == 0 ||
					     now_us - last_audio_diag_log_us >= 1000000ULL)) {
						long pts_delta = audio_log_pts_valid ?
							(long)((int64_t)hdr.pts - (int64_t)last_audio_log_pts) : 0L;

						last_audio_diag_log_us = now_us;
						if (audio_diag_valid) {
							const char *bn;

							if (audio_diag_pre_read_us < 3000ULL &&
							    audio_diag_kshm_io_us > 5000ULL)
								bn = "kshm";
							else if (audio_diag_kshm_io_us < 3000ULL &&
								 audio_diag_pre_read_us > 5000ULL)
								bn = "sched";
							else
								bn = "mixed";

							printf("[producer][audio] wall=%.1fms size=%d pts_d=%ld pre=%.1f kshm=%.1f %s\n",
							       (double)delta_us / 1000.0,
							       hdr.size,
							       pts_delta,
							       (double)audio_diag_pre_read_us / 1000.0,
							       (double)audio_diag_kshm_io_us / 1000.0,
							       bn);
						} else {
							printf("[producer][audio] wall=%.1fms size=%d pts_d=%ld\n",
							       (double)delta_us / 1000.0,
							       hdr.size,
							       pts_delta);
						}
					}
				}
				last_data_ts_us = now_us;
				last_audio_log_pts = hdr.pts;
				audio_log_pts_valid = 1;
			}

			{
				struct timeval tv;
				uint64_t now_us;

				gettimeofday(&tv, NULL);
				now_us = (uint64_t)tv.tv_sec * 1000000ULL + (uint64_t)tv.tv_usec;
				if (strcmp(channel->name, "video") == 0 && last_produce_us != 0 &&
				    source_debug_enabled(HSVC_HDMI_NET_DISPLAY_DEBUG_FRAME_JITTER)) {
					uint64_t dwall_ms = (now_us - last_produce_us) / 1000ULL;

					if (dwall_ms > HSVC_HND_FRAME_JITTER_LOG_MS)
						printf("[HND][SRC] idx=%u dwall=%u\n",
						       (unsigned int)slot->header.frame_index,
						       (unsigned int)dwall_ms);
				}
				last_produce_us = now_us;
			}
			hsvc_hnd_frame_cache_produce(channel->cache);
			break;
		}
	}

	return NULL;
}

static void *audio_data_thread(void *args)
{
	return run_source_producer(args);
}

static void *video_data_thread(void *args)
{
	return run_source_producer(args);
}

static void *rx_audio_read_thread(void *args)
{
	struct source_sender_ctx *sender = args;
	struct source_channel_ctx *channel = sender->channel;
	struct sockaddr_in server_addr;
	hsvc_hnd_frame_cache_slot_t *slot;
	int is_tcp = sender->runtime->transport_mode == HSVC_HND_HDMI_TRANSPORT_TCP;
	int is_kcp = sender->runtime->transport_mode == HSVC_HND_HDMI_TRANSPORT_KCP;
	int is_udp_h264_video = !is_tcp &&
		sender->runtime->enc_type == VIDENC_TYPE_H264 &&
		strcmp(channel->name, "video") == 0;
	hsvc_hnd_transport_kcp_ctx_t *kcp_ctx = NULL;
	uint32_t kcp_epoch = 0;
	uint64_t kcp_state_last_log_ms = 0;
	uint64_t ctrl_gate_last_log_ms = 0;

	if (*channel->sock < 0) {
		printf("%s_data_sock = %d\n", channel->name, *channel->sock);
		return NULL;
	}

	if (build_server_addr(sender->runtime->server_ip, channel->port, &server_addr) != 0) {
		printf("Server IP addr error.\n");
		return NULL;
	}

	while (!*sender->runtime->stop_read) {
		if (is_tcp) {
			HSVC_HND_D_PRINT("%s connect server %s......\n", channel->name,
				sender->runtime->server_ip);
			if (connect(*channel->sock, (struct sockaddr *)&server_addr,
				    sizeof(server_addr)) < 0) {
				int err = errno;
				printf("Connect %s error. error: %s\n",
				       sender->runtime->server_ip, strerror(err));
				/* Important: Recreate socket on failure to clear any bad state in the stack. */
				reconnect_channel_socket(channel, sender->runtime->transport_mode);
				sleep(1);
				continue;
			}
			hsvc_hnd_transport_tcp_set_nodelay(*channel->sock);
			HSVC_HND_D_PRINT("connected.\n");
			hsvc_hnd_frame_cache_flush(channel->cache);
		} else if (is_kcp && !kcp_ctx) {
			hsvc_hnd_transport_kcp_tune_t kcp_tune;
			hsvc_hnd_transport_kcp_channel_t kcp_channel_type;

			kcp_epoch = sender->runtime->stream.epoch;
			memset(&kcp_tune, 0, sizeof(kcp_tune));
			kcp_tune.mtu = 1472;
			kcp_tune.nodelay = 1;
			kcp_tune.interval = 5;
			kcp_tune.resend = 2;
			kcp_tune.nc = 1;
			if (strcmp(channel->name, "audio") == 0) {
				kcp_tune.snd_wnd = 512;
				kcp_tune.rcv_wnd = 512;
				kcp_tune.soft_limit = 192;
				kcp_tune.hard_limit = 384;
				kcp_channel_type = HSVC_HND_TRANSPORT_KCP_CHANNEL_AUDIO;
			} else {
				kcp_tune.snd_wnd = 1024;
				kcp_tune.rcv_wnd = 1024;
				kcp_tune.soft_limit = 600;
				kcp_tune.hard_limit = 900;
				kcp_channel_type = HSVC_HND_TRANSPORT_KCP_CHANNEL_VIDEO;
			}
			kcp_ctx = hsvc_hnd_transport_kcp_open_ex(*channel->sock,
								 (uint32_t)channel->port,
								 (const struct sockaddr *)&server_addr,
								 sizeof(server_addr),
								 &kcp_tune,
								 kcp_channel_type,
								 kcp_epoch);
			if (!kcp_ctx) {
				log_drop_event(channel->name, "kcp_open_failed", errno);
				printf("[%s][source] kcp_open_failed sock=%d port=%u errno=%d(%s)\n",
				       channel->name, *channel->sock, (unsigned int)channel->port,
				       errno, strerror(errno));
				if (reconnect_channel_socket(channel,
							     sender->runtime->transport_mode) < 0)
					return NULL;
				usleep(100 * 1000);
				continue;
			}
			printf("[%s][source] kcp_open_ok sock=%d peer=%s:%u epoch=0x%08x\n",
			       channel->name, *channel->sock,
			       sender->runtime->server_ip, (unsigned int)channel->port,
			       (unsigned int)kcp_epoch);
		}

		while (!*sender->runtime->stop_read) {
			if (source_should_hold_data_until_ctrl_connected(sender->runtime)) {
				uint64_t now_ms = source_get_time_ms();

				hsvc_hnd_frame_cache_flush(channel->cache);
				if (ctrl_gate_last_log_ms == 0 ||
				    now_ms - ctrl_gate_last_log_ms >= 3000) {
					ctrl_gate_last_log_ms = now_ms;
					printf("[h264_ctrl][source] hold %s data until ctrl connected\n",
					       channel->name);
				}
				usleep(20 * 1000);
				continue;
			}

			source_h264_maybe_rearm_gate(sender->runtime, is_udp_h264_video && is_kcp);
#if HSVC_HND_KCP_STATE_LOG_ENABLE
			if (is_udp_h264_video && is_kcp && kcp_ctx) {
				uint64_t now_ms = source_get_time_ms();

				if (kcp_state_last_log_ms == 0 ||
				    now_ms - kcp_state_last_log_ms >= HSVC_HND_KCP_STATE_LOG_INTERVAL_MS) {
					hsvc_hnd_transport_kcp_health_t kcp_health;

					if (hsvc_hnd_transport_kcp_get_health(kcp_ctx, &kcp_health) ==
					    HSVC_HND_TRANSPORT_KCP_OK) {
						kcp_state_last_log_ms = now_ms;
						printf("[kcp][video][source] state: waitsnd=%u rtt=%u retrans=%u timeout=%u drop_soft=%u drop_hard=%u eagain_streak=%u sock=%d\n",
						       kcp_health.waitsnd,
						       kcp_health.last_rtt,
						       kcp_health.retrans_cnt,
						       kcp_health.timeout_cnt,
						       kcp_health.drop_soft_cnt,
						       kcp_health.drop_hard_cnt,
						       kcp_health.send_eagain_streak,
						       *channel->sock);
					}
				}
			}
#endif
			if (is_kcp && kcp_ctx && kcp_epoch != sender->runtime->stream.epoch) {
				printf("[%s][source] restart kcp session for epoch 0x%08x -> 0x%08x\n",
				       channel->name,
				       (unsigned int)kcp_epoch,
				       (unsigned int)sender->runtime->stream.epoch);
				hsvc_hnd_transport_kcp_close(&kcp_ctx);
				if (reconnect_channel_socket(channel,
							     sender->runtime->transport_mode) < 0) {
					return NULL;
				}
				break;
			}
			if (is_udp_h264_video && is_kcp &&
			    source_h264_take_gate_reset_flag(sender->runtime)) {
				printf("[h264_ctrl][source] gate activated, reset video kcp session and flush stale cache\n");
				hsvc_hnd_transport_kcp_close(&kcp_ctx);
				if (reconnect_channel_socket(channel,
							     sender->runtime->transport_mode) < 0) {
					return NULL;
				}
				hsvc_hnd_frame_cache_flush(channel->cache);
				usleep(HSVC_HND_KCP_RECONNECT_DELAY_US);
				break;
			}

			slot = hsvc_hnd_frame_cache_acquire_read(channel->cache, 15);
			if (!slot)
				continue;
			if (is_udp_h264_video &&
			    source_h264_should_gate_non_idr(sender->runtime) &&
			    !source_slot_is_h264_idr(slot, sender->runtime)) {
				log_drop_event(channel->name, "gate_drop_non_idr_before_idr", 0);
				hsvc_hnd_frame_cache_consume(channel->cache);
				continue;
			}

			{
				uint64_t send_start_us = 0;
				int cache_pending = 0;
				int is_video_send = strcmp(channel->name, "video") == 0;
				int jitter_dbg = is_video_send &&
					source_debug_enabled(HSVC_HDMI_NET_DISPLAY_DEBUG_FRAME_JITTER);

				if (jitter_dbg) {
					struct timeval tv;

					gettimeofday(&tv, NULL);
					send_start_us = (uint64_t)tv.tv_sec * 1000000ULL +
							(uint64_t)tv.tv_usec;
					cache_pending = hsvc_hnd_frame_cache_pending(channel->cache);
				}

			if (is_tcp) {
				if (send_tcp_cached_frame(sender, slot) != 0) {
					int send_err = errno;
					log_drop_event(channel->name, "tcp_send_failed_drop", send_err);
					if (reconnect_channel_socket(channel,
								 sender->runtime->transport_mode) < 0) {
						hsvc_hnd_frame_cache_consume(channel->cache);
						return NULL;
					}
					hsvc_hnd_frame_cache_consume(channel->cache);
					hsvc_hnd_frame_cache_flush(channel->cache);
					break;
				}
			} else if (is_kcp) {
				if (slot->header.stream_epoch != kcp_epoch) {
					printf("[%s][source] drop stale cached frame epoch=0x%08x current=0x%08x idx=%u\n",
					       channel->name,
					       (unsigned int)slot->header.stream_epoch,
					       (unsigned int)kcp_epoch,
					       (unsigned int)slot->header.frame_index);
					hsvc_hnd_frame_cache_consume(channel->cache);
					continue;
				}
				if (send_kcp_cached_frame(sender, slot, kcp_ctx) != 0) {
					int send_err = errno;
					int log_kcp_send_fail = 1;

					log_drop_event(channel->name, "kcp_send_failed_drop", send_err);
					if (send_err == EAGAIN || send_err == EWOULDBLOCK) {
						static unsigned int s_kcp_backpressure_log_cnt = 0;
						int is_idr_drop = source_slot_is_h264_idr(slot, sender->runtime);

						s_kcp_backpressure_log_cnt++;
						log_kcp_send_fail = (s_kcp_backpressure_log_cnt <= 2 ||
								      (s_kcp_backpressure_log_cnt % 100) == 0);
						if (is_udp_h264_video) {
							source_h264_handle_local_kcp_backpressure(sender->runtime,
												 slot->header.size,
												 is_idr_drop);
						}
						if (log_kcp_send_fail) {
							printf("[%s][source] kcp_send_failed size=%ld pts=%ld frame=%u errno=%d(%s)\n",
							       channel->name, (long)slot->header.size,
							       (long)slot->header.pts,
							       (unsigned int)slot->header.frame_index,
							       send_err, strerror(send_err));
						}
						if (is_udp_h264_video &&
						    log_kcp_send_fail &&
						    source_debug_enabled(HSVC_HDMI_NET_DISPLAY_DEBUG_NETWORK |
									 HSVC_HDMI_NET_DISPLAY_DEBUG_H264_ENC)) {
							printf("[h264_ctrl][source] local kcp backpressure, drop frame without forcing idr: idx=%u size=%ld\n",
							       (unsigned int)slot->header.frame_index,
							       (long)slot->header.size);
						}
						hsvc_hnd_frame_cache_consume(channel->cache);
						continue;
					}
					printf("[%s][source] kcp_send_failed size=%ld pts=%ld frame=%u errno=%d(%s)\n",
					       channel->name, (long)slot->header.size,
					       (long)slot->header.pts,
					       (unsigned int)slot->header.frame_index,
					       send_err, strerror(send_err));
					if (is_udp_h264_video &&
					    source_slot_is_h264_idr(slot, sender->runtime)) {
						source_h264_mark_transport_recovery_needed(sender->runtime,
											   send_err == EAGAIN ?
											   "kcp_idr_drop_eagain" :
											   "kcp_idr_send_failed");
					}
					if (is_udp_h264_video)
						source_h264_mark_transport_recovery_needed(sender->runtime,
											   send_err == EAGAIN ?
											   "kcp_send_backpressure" :
											   "kcp_send_failed");
					hsvc_hnd_transport_kcp_close(&kcp_ctx);
					if (reconnect_channel_socket(channel,
							     sender->runtime->transport_mode) < 0) {
						hsvc_hnd_frame_cache_consume(channel->cache);
						return NULL;
					}
					hsvc_hnd_frame_cache_consume(channel->cache);
					hsvc_hnd_frame_cache_flush(channel->cache);
					usleep(HSVC_HND_KCP_RECONNECT_DELAY_US);
					break;
				}
				if (is_udp_h264_video &&
				    source_slot_is_h264_idr(slot, sender->runtime)) {
					source_h264_on_idr_sent(sender->runtime);
				}
			} else {
				if (send_udp_cached_frame(sender, slot, &server_addr) != 0) {
					int send_err = errno;
					log_drop_event(channel->name, "udp_send_failed_drop", send_err);
					if (is_udp_h264_video)
						source_h264_mark_transport_recovery_needed(sender->runtime,
											   "udp_send_failed");
				if (reconnect_channel_socket(channel,
							 sender->runtime->transport_mode) < 0) {
					hsvc_hnd_frame_cache_consume(channel->cache);
					return NULL;
				}
				/* Drop only the failed frame; keep the rest of the cache so
				 * subsequent P-frames after a large IDR are not lost. */
				hsvc_hnd_frame_cache_consume(channel->cache);
				continue;
				}
				if (is_udp_h264_video &&
				    source_slot_is_h264_idr(slot, sender->runtime)) {
					/* UDP path must release the post-IDR gate too.
					 * Otherwise source keeps dropping all following
					 * P-frames even after the recovery IDR has
					 * already been sent successfully. */
					source_h264_on_idr_sent(sender->runtime);
				}
			}
			if (is_udp_h264_video)
				source_h264_clear_local_kcp_backpressure(sender->runtime);

			if (jitter_dbg)
				source_log_video_send_jitter(&slot->header, send_start_us,
							     cache_pending);

			hsvc_hnd_frame_cache_consume(channel->cache);
			}
		}
	}

	hsvc_hnd_transport_kcp_close(&kcp_ctx);
	return NULL;
}

static void *rx_video_read_thread(void *args)
{
	return rx_audio_read_thread(args);
}

static void *source_video_ctrl_thread(void *args)
{
	struct source_app_ctx *app = args;
	struct source_runtime_state *runtime = &app->runtime;
	struct sockaddr_in server_addr;
	uint64_t last_sink_msg_ms = 0;
	uint64_t last_keepalive_sent_ms = 0;
	uint64_t last_connect_fail_log_ms = 0;

	if (build_server_addr(runtime->server_ip, HSVC_HND_VIDEO_CTRL_PORT, &server_addr) != 0) {
		printf("video ctrl server IP addr error.\n");
		return NULL;
	}

	while (!app->stop_read) {
		hsvc_hnd_video_ctrl_msg_t msg;

		if (app->video_ctrl_sock < 0) {
			app->video_ctrl_sock = hsvc_hnd_transport_socket_create(0, 0);
			pthread_mutex_lock(&runtime->h264_ctrl.mutex);
			runtime->h264_ctrl.ctrl_sock = app->video_ctrl_sock;
			runtime->h264_ctrl.ctrl_connected = false;
			pthread_mutex_unlock(&runtime->h264_ctrl.mutex);
			if (app->video_ctrl_sock < 0) {
				usleep(HSVC_HND_H264_CTRL_RECONNECT_DELAY_US);
				continue;
			}
			set_socket_recv_timeout(app->video_ctrl_sock, HSVC_HND_H264_CTRL_RECV_TIMEOUT_MS);
			{
				/* Non-blocking connect with 1-second timeout.
				 * A blocking connect can stall for 20+ seconds when the
				 * sink's network is reconfiguring (DHCP/WiFi) and SYN
				 * packets are silently dropped by the route.  We use
				 * O_NONBLOCK + select so the ctrl thread stays responsive
				 * and can retry quickly. */
				int sock = app->video_ctrl_sock;
				int flags = fcntl(sock, F_GETFL, 0);
				int connect_ok = 0;
				int connect_err = 0;

				fcntl(sock, F_SETFL, flags | O_NONBLOCK);
				if (connect(sock, (struct sockaddr *)&server_addr,
					    sizeof(server_addr)) == 0) {
					connect_ok = 1;
				} else if (errno == EINPROGRESS) {
					fd_set wfds, efds;
					struct timeval tv;

					FD_ZERO(&wfds);
					FD_SET(sock, &wfds);
					efds = wfds;
					tv.tv_sec  = HSVC_HND_H264_CTRL_CONNECT_TIMEOUT_MS / 1000;
					tv.tv_usec = (HSVC_HND_H264_CTRL_CONNECT_TIMEOUT_MS % 1000) * 1000;
					if (select(sock + 1, NULL, &wfds, &efds, &tv) > 0) {
						int err = 0;
						socklen_t elen = sizeof(err);
						getsockopt(sock, SOL_SOCKET, SO_ERROR, &err, &elen);
						connect_ok = (err == 0);
						connect_err = err;
					} else {
						connect_err = ETIMEDOUT;
					}
				} else {
					connect_err = errno;
				}
				/* Restore blocking mode for recv */
				fcntl(sock, F_SETFL, flags);

				if (!connect_ok) {
					uint64_t now_ms = source_get_time_ms();

					if (last_connect_fail_log_ms == 0 ||
					    now_ms - last_connect_fail_log_ms >= 3000) {
						last_connect_fail_log_ms = now_ms;
						printf("[h264_ctrl][source] connect ctrl %s:%u failed: %s, retry\n",
						       runtime->server_ip,
						       (unsigned int)HSVC_HND_VIDEO_CTRL_PORT,
						       strerror(connect_err ? connect_err : errno));
					}
					close(app->video_ctrl_sock);
					app->video_ctrl_sock = -1;
					pthread_mutex_lock(&runtime->h264_ctrl.mutex);
					runtime->h264_ctrl.ctrl_sock = -1;
					runtime->h264_ctrl.ctrl_connected = false;
					pthread_mutex_unlock(&runtime->h264_ctrl.mutex);
					usleep(HSVC_HND_H264_CTRL_RECONNECT_DELAY_US);
					continue;
				}
			}
			hsvc_hnd_transport_tcp_set_nodelay(app->video_ctrl_sock);
			pthread_mutex_lock(&runtime->h264_ctrl.mutex);
			runtime->h264_ctrl.ctrl_sock = app->video_ctrl_sock;
			runtime->h264_ctrl.ctrl_connected = true;
			if (runtime->enc_type == VIDENC_TYPE_H264) {
				runtime->h264_ctrl.transport_recovery_wait_idr = true;
				source_roll_stream_epoch(runtime, "ctrl_connected");
				source_h264_request_idr_locked(runtime);
			}
			source_video_ctrl_sync_display_onoff_locked(runtime, app->video_ctrl_sock);
			pthread_mutex_unlock(&runtime->h264_ctrl.mutex);
			hsvc_hnd_frame_cache_flush(app->audio_channel.cache);
			hsvc_hnd_frame_cache_flush(app->video_channel.cache);
			last_sink_msg_ms = source_get_time_ms();
			last_keepalive_sent_ms = 0;
			last_connect_fail_log_ms = 0;
			printf("[h264_ctrl][source] ctrl connected to sink %s:%u\n",
			       runtime->server_ip, (unsigned int)HSVC_HND_VIDEO_CTRL_PORT);
		}

		switch (source_ctrl_recv_message(app->video_ctrl_sock, &msg, &app->stop_read)) {
		case 0:
			if (msg.magic != HSVC_HND_VIDEO_CTRL_MAGIC ||
			    msg.version != HSVC_HND_VIDEO_CTRL_VERSION) {
				printf("[h264_ctrl][source] invalid control message magic=0x%08" PRIx32 " version=%u\n",
				       msg.magic, (unsigned int)msg.version);
				break;
			}
			last_sink_msg_ms = source_get_time_ms();
			if (msg.msg_type != HSVC_HND_VIDEO_CTRL_MSG_KEEPALIVE_ACK)
				source_h264_handle_feedback(runtime, &msg);
			break;
		case 1: {
			uint64_t now_ms = source_get_time_ms();

			source_h264_maybe_ramp_startup_bitrate(runtime);

			if (source_h264_udp_sink_liveness_active(runtime) &&
			    last_sink_msg_ms != 0 &&
			    now_ms - last_sink_msg_ms >=
			    HSVC_HND_H264_CTRL_SINK_REPLY_TIMEOUT_MS) {
				printf("[h264_ctrl][source] sink reply timeout (%llums), disconnected\n",
				       (unsigned long long)
				       (now_ms - last_sink_msg_ms));
				source_ctrl_on_sink_lost(app, runtime, "reply_timeout");
				break;
			}

			if (now_ms - last_keepalive_sent_ms >=
			    HSVC_HND_H264_CTRL_KEEPALIVE_INTERVAL_MS) {
				hsvc_hnd_video_ctrl_msg_t ka = {
					.magic    = HSVC_HND_VIDEO_CTRL_MAGIC,
					.version  = HSVC_HND_VIDEO_CTRL_VERSION,
					.msg_type = HSVC_HND_VIDEO_CTRL_MSG_KEEPALIVE,
					.reason   = 0,
					.metric0  = 0,
					.metric1  = 0,
				};

				if (hsvc_hnd_transport_tcp_send(app->video_ctrl_sock,
								&ka, sizeof(ka)) != 0) {
					source_ctrl_on_sink_lost(app, runtime, "keepalive_send_failed");
					break;
				}
				last_keepalive_sent_ms = now_ms;
			}
			continue;
		}
		default:
			if (source_debug_enabled(HSVC_HDMI_NET_DISPLAY_DEBUG_NETWORK))
				printf("[h264_ctrl][source] control connection lost\n");
			source_ctrl_on_sink_lost(app, runtime, "connection_lost");
			break;
		}
	}

	return NULL;
}

static int hdmi_rx_set_enc_table(int rx_fd)
{
	int opt;
	opterr = 0;
	optind = 0;

	struct jpeg_enc_quant enc_table;

	if(rx_fd >= 0)
	{
		memcpy(&enc_table.dec_quant_y , hsvc_hnd_jpeg_quant_tables[0].dec_table,64);
		memcpy(&enc_table.enc_quant_y , hsvc_hnd_jpeg_quant_tables[0].enc_table, 128);

		memcpy(&enc_table.dec_quant_c , hsvc_hnd_jpeg_quant_tables[0].dec_table, 64);
		memcpy(&enc_table.enc_quant_c , hsvc_hnd_jpeg_quant_tables[0].enc_table, 128);
		ioctl(rx_fd , HDMI_RX_SET_ENC_QUANT , &enc_table);
		return 0;
	}
	else
	{
		return -1;
	}
}

/*
 * VIDDEC_* ioctls belong to /dev/viddec; hdmi_rx does not forward them
 * ("unsupport hdmi rx dev ioctl cmd").
 */
static int source_apply_viddec_show_mosaic_on_err(int enable)
{
	char path[sizeof("/dev/") + sizeof(VIDDEC_DEVICE_NAME)];
	int fd;
	int ret;

	snprintf(path, sizeof(path), "/dev/%s", VIDDEC_DEVICE_NAME);
	fd = open(path, O_RDWR);
	if (fd < 0) {
		printf("%s: open %s failed errno=%d\n", __func__, path, errno);
		return -1;
	}
	if (ioctl(fd, VIDDEC_SET_SHOW_MASAIC_ON_ERR, enable) != 0) {
		printf("%s: VIDDEC_SET_SHOW_MASAIC_ON_ERR(%d) failed errno=%d\n", __func__, enable,
		       errno);
		ret = -1;
	} else {
		ret = 0;
	}
	close(fd);
	return ret;
}

static int source_hdmi_rx_apply_hdcp_key(int rx_fd, const HsvcHdmiNetDisplaySourceStartReq *req)
{
	struct hdmi_rx_hdcp_key hdcp_key;

	if (rx_fd < 0 || req == NULL || !req->hdcpKeyValid)
		return 0;

	memset(&hdcp_key, 0, sizeof(hdcp_key));
	memcpy(hdcp_key.hdcp_key, req->hdcpKey, HSVC_HDMI_NET_DISPLAY_HDCP_KEY_LEN);
	hdcp_key.b_encrypted = req->hdcpKeyEncrypted;
	hdcp_key.seed = req->hdcpKeySeed;
	
	if (ioctl(rx_fd, HDMI_RX_SET_HDCP_KEY, &hdcp_key) != 0) {
		printf("%s: HDMI_RX_SET_HDCP_KEY failed errno=%d\n", __func__, errno);
		return -1;
	}

	printf("%s: HDMI_RX_SET_HDCP_KEY ok (encrypted=%u seed=%u)\n", __func__,
	       (unsigned int)hdcp_key.b_encrypted, (unsigned int)hdcp_key.seed);
	return 0;
}

int hsvc_hdmi_net_display_source_start(const HsvcHdmiNetDisplaySourceStartReq *req)
{
	enum HDMI_RX_VIDEO_DATA_PATH vpath = HDMI_RX_VIDEO_TO_OSD;
	HsvcHdmiNetDisplayAudioPath apath =
		hsvc_hdmi_net_display_audio_data_path_new(
			HSVC_HDMI_NET_DISPLAY_AUDIO_INPUT_DIRECT,
			HSVC_HDMI_NET_DISPLAY_AUDIO_OUTPUT_BYPASS_TO_HDMI_TX);
	struct source_app_ctx *app = &source_app;

	if (app->running) {
		printf("display_source is already running\n");
		return -1;
	}

	source_prepare_app(app);

	signal(SIGPIPE, SIG_IGN);

#ifndef __HCRTOS__
	app->audio_kshm_fd = open("/dev/kshmdev", O_RDONLY);
	app->video_kshm_fd = open("/dev/kshmdev", O_RDONLY);
	if (app->audio_kshm_fd < 0 || app->video_kshm_fd < 0) {
		printf("%s:%d\n", __func__, __LINE__);
		goto err;
	}
#endif

	if (req != NULL) {
		apath = req->audioPath;
		vpath = convert_video_path(req->videoPath);
		app->runtime.port = req->hdmiPort;
		if (req->serverIp[0] != '\0') {
			snprintf(app->runtime.server_ip, sizeof(app->runtime.server_ip), "%s", req->serverIp);
		}
		switch (req->transportMode) {
		case HSVC_HDMI_NET_DISPLAY_TRANSPORT_TCP:
			app->runtime.transport_mode = HSVC_HND_HDMI_TRANSPORT_TCP;
			break;
		case HSVC_HDMI_NET_DISPLAY_TRANSPORT_KCP:
			app->runtime.transport_mode = HSVC_HND_HDMI_TRANSPORT_KCP;
			break;
		case HSVC_HDMI_NET_DISPLAY_TRANSPORT_UDP:
		default:
			app->runtime.transport_mode = HSVC_HND_HDMI_TRANSPORT_UDP;
			break;
		}
		app->runtime.enc_type = (req->encType == HSVC_HDMI_NET_DISPLAY_ENC_H264)
			? VIDENC_TYPE_H264 : VIDENC_TYPE_JPEG;
		app->runtime.audio_cache_count = req->audioCache;
		app->runtime.video_cache_count = req->videoCache;
		app->runtime.udp_broadcast_mode =
			req->broadcastMode && req->transportMode == HSVC_HDMI_NET_DISPLAY_TRANSPORT_UDP;
		if (req->broadcastMode && req->transportMode != HSVC_HDMI_NET_DISPLAY_TRANSPORT_UDP)
			printf("[source] broadcastMode ignored for non-UDP transport=%d\n", req->transportMode);
		if (req->idrSize > 0)
			app->runtime.h264_ctrl.idr_size_limit_bytes = req->idrSize * 1024;
		app->runtime.h264_ctrl.adapt_field_mask =
			req->h264AdaptFieldMask & HSVC_HDMI_NET_DISPLAY_H264_ADAPT_FIELD_ALL;
		app->runtime.h264_ctrl.handle_sink_idr_request = req->handleSinkIdrRequest;
		if (app->runtime.enc_type == VIDENC_TYPE_H264) {
			printf("[h264_ctrl][source] handle_sink_idr_request=%d\n",
			       app->runtime.h264_ctrl.handle_sink_idr_request ? 1 : 0);
		}
	}
	if (app->runtime.transport_mode == HSVC_HND_HDMI_TRANSPORT_KCP &&
	    app->runtime.h264_ctrl.idr_size_limit_bytes > HSVC_HND_H264_KCP_IDR_LIMIT_BYTES) {
		printf("[h264_ctrl][source] clamp kcp idr limit: %d KB -> %d KB\n",
		       app->runtime.h264_ctrl.idr_size_limit_bytes / 1024,
		       HSVC_HND_H264_KCP_IDR_LIMIT_BYTES / 1024);
		app->runtime.h264_ctrl.idr_size_limit_bytes = HSVC_HND_H264_KCP_IDR_LIMIT_BYTES;
	}
	app->runtime.stream.epoch = source_generate_stream_epoch();
	printf("[stream][source] epoch=0x%08x\n", (unsigned int)app->runtime.stream.epoch);

	source_configure_transport(app);

	if (source_create_frame_caches(app) != 0)
		goto err;

	if (app->runtime.enc_type == VIDENC_TYPE_JPEG) {
		printf("jenc_rd_init\n");
		hsvc_hnd_jenc_rdo_init(&app->runtime.rate_control.rdo, HSVC_HND_JPEG_QUANT_TABLES_SIZE, 9, 2,
				HSVC_HND_JPEG_QUANT_TABLES_SIZE, 17, 2);
	}

	app->rx_fd = open("/dev/hdmi_rx", O_WRONLY);
	if (app->rx_fd < 0) {
		printf("%s:%d\n", __func__, __LINE__);
		goto err;
	}

	if (source_hdmi_rx_apply_hdcp_key(app->rx_fd, req) != 0)
		goto err;

	if (source_create_data_sockets(app) != 0)
		goto err;

	printf("transport mode %s\n", transport_mode_name(app->runtime.transport_mode));
	printf("udp broadcast mode %d target=%s\n",
	       app->runtime.udp_broadcast_mode ? 1 : 0, app->runtime.server_ip);
	printf("encoder type %d (0:JPEG 1:H264)\n", app->runtime.enc_type);
	printf("hdmi port %d\n", app->runtime.port);
	ioctl(app->rx_fd , HDMI_RX_SET_ENC_TYPE , app->runtime.enc_type);
	ioctl(app->rx_fd, HDMI_RX_SET_PORT, app->runtime.port);	// Only for H1700

	printf("apath %u, vpath %d\n", (unsigned int)apath, vpath);
	ioctl(app->rx_fd, HDMI_RX_SET_VIDEO_DATA_PATH, vpath);
	ioctl(app->rx_fd, HDMI_RX_SET_AUDIO_DATA_PATH, apath);
	/* stop_mode 1: allow clean restart after HDMI_RX_STOP */
	ioctl(app->rx_fd, HDMI_RX_SET_VIDEO_STOP_MODE, 1);
	if(app->runtime.enc_type == VIDENC_TYPE_H264) {
		ioctl(app->rx_fd , HDMI_RX_SET_VIDEO_ENC_QUALITY , H264_ENC_QUALITY_TYPE_USER_DEFINE);
	}

	hdmi_rx_set_enc_table(app->rx_fd);
	ioctl(app->rx_fd , HDMI_RX_SET_VIDEO_ENC_QUALITY, JPEG_ENC_QUALITY_TYPE_USER_DEFINE);
	if (app->runtime.enc_type == VIDENC_TYPE_H264) {
		int intra_pic_rate = -1;
		int bit_per_second = HSVC_HND_H264_CTRL_DEFAULT_BITRATE;
		int startup_bps;
		int fixed_intra_qp = -1;

		if (req != NULL && req->idrInterval > 0)
			intra_pic_rate = req->idrInterval;
		if (req != NULL && req->bitPerSecond > 0)
			bit_per_second = req->bitPerSecond;
		if (app->runtime.transport_mode == HSVC_HND_HDMI_TRANSPORT_KCP)
			fixed_intra_qp = HSVC_HND_H264_FIXED_INTRA_QP_KCP_STARTUP;
		if (req != NULL && req->fixedIntraQp > 0)
			fixed_intra_qp = req->fixedIntraQp;
		startup_bps = (bit_per_second * 60) / 100;
		if (startup_bps < HSVC_HND_H264_CTRL_MIN_BITRATE)
			startup_bps = HSVC_HND_H264_CTRL_MIN_BITRATE;
		if (startup_bps > bit_per_second)
			startup_bps = bit_per_second;
		if ((app->runtime.h264_ctrl.adapt_field_mask &
		     HSVC_HDMI_NET_DISPLAY_H264_ADAPT_FIELD_BPS) == 0)
			startup_bps = bit_per_second;

		HsvcHdmiNetDisplayH264EncParamReq long_gop = {
			.intraPicRate = intra_pic_rate,
			.bitPerSecond = startup_bps,
			.qpMin = 10,
			.qpMax = 50,
			.qpHdr = 16,
			.fixedIntraQp = fixed_intra_qp,
		};

		pthread_mutex_lock(&app->runtime.h264_ctrl.mutex);
		source_h264_apply_param_locked(&app->runtime, &long_gop, false);
		app->runtime.h264_ctrl.max_bps = bit_per_second;
		app->runtime.h264_ctrl.startup_target_bps = bit_per_second;
		app->runtime.h264_ctrl.startup_ramp_active =
			(startup_bps < bit_per_second) &&
			((app->runtime.h264_ctrl.adapt_field_mask &
			  HSVC_HDMI_NET_DISPLAY_H264_ADAPT_FIELD_BPS) != 0);
		app->runtime.h264_ctrl.startup_started_ms = source_get_time_ms();
		app->runtime.h264_ctrl.startup_last_ramp_ms = 0;
		app->runtime.h264_ctrl.last_qp_decrease_ms = 0;
		pthread_mutex_unlock(&app->runtime.h264_ctrl.mutex);
		printf("[h264_ctrl][source] startup intraPicRate=%d bitPerSecond(startup)=%d target=%d fixedIntraQp=%d\n",
		       intra_pic_rate, startup_bps, bit_per_second, fixed_intra_qp);
		printf("[h264_ctrl][source] adapt field mask=0x%08x\n",
		       (unsigned int)app->runtime.h264_ctrl.adapt_field_mask);
		if (app->runtime.h264_ctrl.idr_size_limit_bytes > 0 &&
		    (app->runtime.h264_ctrl.adapt_field_mask &
		     HSVC_HDMI_NET_DISPLAY_H264_ADAPT_FIELD_INTRA_QP) != 0) {
			printf("[h264_ctrl][source] enable IDR size control: limit=%d KB fixedIntraQp=%d range=[%d,%d]\n",
			       app->runtime.h264_ctrl.idr_size_limit_bytes / 1024,
			       fixed_intra_qp,
			       HSVC_HND_H264_FIXED_INTRA_QP_MIN,
			       HSVC_HND_H264_FIXED_INTRA_QP_MAX);
		} else if (app->runtime.h264_ctrl.idr_size_limit_bytes > 0) {
			printf("[h264_ctrl][source] IDR size control configured (%d KB) but fixedIntraQp auto adjust is disabled\n",
			       app->runtime.h264_ctrl.idr_size_limit_bytes / 1024);
		}
	
	}

	h264_slice_cfg_t cfg;
	memset(&cfg, 0, sizeof(cfg));
	cfg.slice_count_per_frame = 1;
	cfg.enable_low_latency = 1;
	ioctl(*app->runtime.rx_fd, HDMI_RX_SET_H264_SLICE_CFG, &cfg);

	app->stop_read = 0;
	if (source_start_audio_workers(app) != 0)
		goto err;

	if (source_start_video_workers(app, vpath) != 0)
		goto err;

	app->running = true;

	if(vpath == HDMI_RX_VIDEO_TO_DE_ROTATE  || vpath == HDMI_RX_VIDEO_TO_DE_ROTATE_AND_KSHM ){
		printf("rotate_mode = 0x%x\n", app->runtime.rotate_mode);
		ioctl(app->rx_fd, HDMI_RX_SET_VIDEO_ROTATE_MODE, app->runtime.rotate_mode);
	}

	ioctl(app->rx_fd, HDMI_RX_START);
	printf("hdmi_rx start ok```\n");

	if (source_start_control_worker(app) != 0)
		goto err;

#ifndef __HCRTOS__
	while (1) {
		usleep(1000*1000);
	}
#endif
	return 0;

err:
	source_cleanup(app);
	return -1;
}

int hsvc_hdmi_net_display_source_stop(void)
{
	if (!source_app.running) {
		printf("display_source is not running\n");
		return 0;
	}
	source_cleanup(&source_app);
	printf("display_source stopped\n");
	return 0;
}

int hsvc_hdmi_net_display_source_set_h264_enc_param(const HsvcHdmiNetDisplayH264EncParamReq *req)
{
	int ret = 0;

	if (req == NULL)
		return -1;

	if (source_app.rx_fd < 0) {
		printf("%s: source rx not ready\n", __func__);
		return -1;
	}

	pthread_mutex_lock(&source_app.runtime.h264_ctrl.mutex);
	ret = source_h264_apply_param_locked(&source_app.runtime, req, true);
	pthread_mutex_unlock(&source_app.runtime.h264_ctrl.mutex);

	return ret;
}

int hsvc_hdmi_net_display_source_set_h264_adapt_field_mask(uint32_t field_mask)
{
	if (!source_app.running) {
		printf("%s: source not running\n", __func__);
		return -1;
	}
	if (source_app.runtime.enc_type != VIDENC_TYPE_H264) {
		printf("%s: not H264 encode path\n", __func__);
		return -1;
	}

	field_mask &= HSVC_HDMI_NET_DISPLAY_H264_ADAPT_FIELD_ALL;
	pthread_mutex_lock(&source_app.runtime.h264_ctrl.mutex);
	source_app.runtime.h264_ctrl.adapt_field_mask = field_mask;
	if ((field_mask & HSVC_HDMI_NET_DISPLAY_H264_ADAPT_FIELD_BPS) == 0)
		source_app.runtime.h264_ctrl.startup_ramp_active = false;
	pthread_mutex_unlock(&source_app.runtime.h264_ctrl.mutex);

	printf("[h264_ctrl][source] adapt field mask=0x%08x\n", (unsigned int)field_mask);
	return 0;
}

int hsvc_hdmi_net_display_source_request_h264_idr(void)
{
	int ret;

	if (!source_app.running || source_app.rx_fd < 0) {
		printf("%s: source not running or rx not ready\n", __func__);
		return -1;
	}
	if (source_app.runtime.enc_type != VIDENC_TYPE_H264) {
		printf("%s: not H264 encode path\n", __func__);
		return -1;
	}
	pthread_mutex_lock(&source_app.runtime.h264_ctrl.mutex);
	ret = source_h264_request_idr_locked(&source_app.runtime);
	pthread_mutex_unlock(&source_app.runtime.h264_ctrl.mutex);
	return ret;
}

int hsvc_hdmi_net_display_source_hdmi_rx_hotplug(bool plugged_in)
{
	source_video_ctrl_notify_display_onoff(&source_app.runtime, plugged_in);

	if (!source_app.running)
		return 0;

	if (!plugged_in) {
		if (source_app.video_channel.cache)
			hsvc_hnd_frame_cache_flush(source_app.video_channel.cache);
	} else if (source_app.runtime.enc_type == VIDENC_TYPE_H264 &&
		   source_app.rx_fd >= 0) {
		int ret;

		pthread_mutex_lock(&source_app.runtime.h264_ctrl.mutex);
		ret = source_h264_request_idr_locked(&source_app.runtime);
		pthread_mutex_unlock(&source_app.runtime.h264_ctrl.mutex);
		if (ret != 0)
			printf("%s: request IDR after plugin failed\n", __func__);
	}

	return 0;
}
