/* Standard headers */
#include <stdio.h>
#include <stdlib.h>
#include <inttypes.h>
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include <errno.h>
#include <signal.h>
#include <fcntl.h>
#include <unistd.h>
#include <pthread.h>
#include <sys/time.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <sys/select.h>
#include <netinet/in.h>
#include <netinet/tcp.h>

/* Project headers */
#include "common.h"
#include "decoder.h"
#include "protocol.h"
#include "transport.h"
#include "hsvc_hdmi_net_display.h"
#include "hdmi_net_display_runtime.h"

/* HCUAPI */
#include <hcuapi/videnc.h>

#ifdef __HCRTOS__
#include <kernel/module.h>
#include <kernel/lib/console.h>
#endif

/* --------------------------------------------------------------------------- *
 * Constants
 * --------------------------------------------------------------------------- */
#define AUDIO_BUFFER_SIZE       (256 * 1024)
#define VIDEO_BUFFER_SIZE       (2 * 1024 * 1024)
#define UDP_RECV_TIMEOUT_MS     500
#define KCP_REOPEN_TIMEOUT_STREAK 2
#define H264_STALE_FRAME_GUARD_MS 800
#define SINK_CONNECTED_TIMEOUT_MS 2000
#define SINK_AUDIO_ACTIVE_TIMEOUT_MS 2000
#define SINK_AUDIO_ONLY_NO_VIDEO_TIMEOUT_MS 5000
/* UDP reordering/burst-loss: if the window is too small,
 * "frame gap too large" fires as soon as gap > WINDOW (e.g. WINDOW=3 → gap=4).
 * Logs show typical holes of 2–3 frames; keep headroom for short bursts. */
#define H264_REORDER_WINDOW_FRAMES 8
#define H264_REORDER_WAIT_MS 40
/* After IDR recovery, suppress congestion notifications for this many ms.
 * The encoder pipeline needs a short settling period; firing IDR requests
 * during this window causes an IDR→congestion→IDR cascade. */
#define H264_POST_IDR_QUIET_MS 500
/* When wait_idr persists beyond this threshold, escalate the IDR request
 * reason from SINK_RESTART to UDP_DROP so the source also reduces bitrate.
 * Without bitrate reduction the IDR (a large keyframe) can be lost in a
 * congested link, keeping the sink stuck in wait_idr forever. */
#define H264_WAIT_IDR_ESCALATE_MS 800
/* --------------------------------------------------------------------------- *
 * Global state
 * --------------------------------------------------------------------------- */
#if 0
#define V_PRINT printf
#else
#define V_PRINT(...) do{}while(0)
#endif

struct sink_video_ctrl_state {
	pthread_t tid;
	pthread_mutex_t mutex;
	int listen_sock;
	int client_sock;
	bool *stop;
	bool enabled;
	bool ever_congested;
	uint64_t stable_since_ms;
	uint64_t last_congestion_ms;
	uint64_t last_recovery_ms;
	struct sockaddr_storage peer_addr;
	socklen_t peer_addr_len;
	bool peer_valid;
	/* Source connects to ctrl port after video may already be dropping; queue IDR until then. */
	bool pending_idr_request;
	uint32_t pending_reason;
	uint32_t pending_metric0;
	bool had_ctrl_client;
	bool source_ctrl_lost;
	struct sink_runtime_state *runtime;
};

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

static uint64_t sink_get_time_ms(void)
{
	struct timeval tv;

	gettimeofday(&tv, NULL);
	return (uint64_t)tv.tv_sec * 1000ULL + (uint64_t)(tv.tv_usec / 1000);
}

static int sink_debug_enabled(uint32_t mask)
{
	return (hsvc_hdmi_net_display_debug_mask_get() & mask) != 0;
}

/* Print only obvious video recv stalls (> HSVC_HND_FRAME_JITTER_LOG_MS). */
static void sink_log_video_recv_jitter(const hsvc_hnd_data_header_t *header)
{
	static uint64_t s_last_us;
	struct timeval tv;
	uint64_t now_us;

	if (!header)
		return;
	if (!sink_debug_enabled(HSVC_HDMI_NET_DISPLAY_DEBUG_FRAME_JITTER))
		return;

	gettimeofday(&tv, NULL);
	now_us = (uint64_t)tv.tv_sec * 1000000ULL + (uint64_t)tv.tv_usec;
	if (s_last_us != 0) {
		uint64_t dwall_ms = (now_us - s_last_us) / 1000ULL;

		if (dwall_ms > HSVC_HND_FRAME_JITTER_LOG_MS)
			printf("[HND][SNK] idx=%u dwall=%u\n",
			       (unsigned int)header->frame_index,
			       (unsigned int)dwall_ms);
	}
	s_last_us = now_us;
}

static const char *sink_ctrl_reason_name(uint32_t reason)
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

static hsvc_hnd_transport_sock_t create_data_socket(int16_t port, hsvc_hnd_hdmi_transport_mode_t mode)
{
	return mode == HSVC_HND_HDMI_TRANSPORT_TCP ?
		hsvc_hnd_transport_listen_create(port) :
		hsvc_hnd_transport_socket_create(port, 1);
}

static int create_video_ctrl_socket(void)
{
	return hsvc_hnd_transport_listen_create(HSVC_HND_VIDEO_CTRL_PORT);
}

static void sink_video_ctrl_close_client_locked(struct sink_video_ctrl_state *ctrl)
{
	if (ctrl->client_sock >= 0) {
		if (ctrl->had_ctrl_client)
			ctrl->source_ctrl_lost = true;
		close(ctrl->client_sock);
		ctrl->client_sock = -1;
	}
	ctrl->peer_valid = false;
	ctrl->peer_addr_len = 0;
}

static int sink_video_ctrl_get_data_peer_locked(const struct sink_video_ctrl_state *ctrl,
						uint16_t data_port,
						struct sockaddr_storage *peer_addr,
						socklen_t *peer_addr_len)
{
	struct sockaddr_in *sin;
	struct sockaddr_in6 *sin6;

	if (!ctrl || !ctrl->peer_valid || !peer_addr || !peer_addr_len)
		return -1;

	*peer_addr = ctrl->peer_addr;
	*peer_addr_len = ctrl->peer_addr_len;
	if (peer_addr->ss_family == AF_INET) {
		sin = (struct sockaddr_in *)peer_addr;
		sin->sin_port = htons(data_port);
		return 0;
	}
	if (peer_addr->ss_family == AF_INET6) {
		sin6 = (struct sockaddr_in6 *)peer_addr;
		sin6->sin6_port = htons(data_port);
		return 0;
	}

	return -1;
}

static int sink_video_ctrl_send_locked(struct sink_video_ctrl_state *ctrl,
				       uint16_t msg_type, uint32_t reason,
				       uint32_t metric0, uint32_t metric1)
{
	hsvc_hnd_video_ctrl_msg_t msg;

	if (!ctrl->enabled || ctrl->client_sock < 0)
		return -1;

	memset(&msg, 0, sizeof(msg));
	msg.magic = HSVC_HND_VIDEO_CTRL_MAGIC;
	msg.version = HSVC_HND_VIDEO_CTRL_VERSION;
	msg.msg_type = msg_type;
	msg.reason = reason;
	msg.metric0 = metric0;
	msg.metric1 = metric1;

	if (sink_debug_enabled(HSVC_HDMI_NET_DISPLAY_DEBUG_NETWORK)) {
		const char *type_name = "unknown";

		if (msg_type == HSVC_HND_VIDEO_CTRL_MSG_CONGESTION)
			type_name = "congestion";
		else if (msg_type == HSVC_HND_VIDEO_CTRL_MSG_RECOVERY)
			type_name = "recovery";
		else if (msg_type == HSVC_HND_VIDEO_CTRL_MSG_KEEPALIVE_ACK)
			type_name = "keepalive_ack";
		else if (msg_type == HSVC_HND_VIDEO_CTRL_MSG_DISPLAY_ONOFF)
			type_name = "display_onoff";
		printf("[h264_ctrl][sink] send %s reason=%s metric0=%u metric1=%u\n",
		       type_name,
		       sink_ctrl_reason_name(reason),
		       (unsigned int)metric0,
		       (unsigned int)metric1);
	}

	if (hsvc_hnd_transport_tcp_send(ctrl->client_sock, &msg, sizeof(msg)) != 0) {
		printf("[h264_ctrl][sink] send failed, reconnecting client\n");
		sink_video_ctrl_close_client_locked(ctrl);
		return -1;
	}

	return 0;
}

struct sink_channel_ctx {
	const char *name;
	int *sock;
	uint16_t port;
};

struct sink_audio_state {
	int flush_flag;
	uint32_t sample_rate;
	uint32_t stream_epoch;
	bool has_stream_epoch;
	uint32_t expected_frame_index;
	bool has_expected_frame_index;
	unsigned int bad_header_streak;
	unsigned int epoch_mismatch_cnt;
	unsigned int frame_disorder_cnt;
	int32_t last_pts;
	bool has_last_pts;
	uint64_t last_arrival_us;
	bool has_last_arrival;
};

struct sink_video_reorder_slot {
	bool valid;
	uint32_t frame_index;
	hsvc_hnd_data_header_t header;
	uint8_t *payload;
	size_t payload_size;
	size_t capacity;
	uint64_t arrival_ms;
};

struct sink_video_state {
	int flush_flag;
	int video_type;
	bool wait_idr;
	bool h264_seen_idr;
	uint32_t stream_epoch;
	bool has_stream_epoch;
	uint32_t expected_frame_index;
	bool has_expected_frame_index;
	unsigned int old_frame_streak;
	uint64_t last_old_frame_idr_req_ms;
	int32_t last_pts;
	bool has_last_pts;
	uint64_t stale_frame_guard_until_ms;
	uint64_t idr_recovered_at_ms;
	uint64_t wait_idr_since_ms;
	uint32_t last_udp_drop_total;
	/** VIDDEC_SET_SHOW_MASAIC_ON_ERR: non-zero = enable (default 1). */
	int show_mosaic_on_err;
	/** Last H264 stream resolution from header (change detection only). */
	uint16_t stream_width;
	uint16_t stream_height;
	/** DISPLAY_ONOFF / session control: false skips decode and keeps decoder destroyed. */
	bool video_display_on;
	struct sink_video_reorder_slot reorder[H264_REORDER_WINDOW_FRAMES];
	struct sink_video_ctrl_state *ctrl;
};

struct sink_runtime_state {
	hsvc_hnd_hdmi_transport_mode_t transport_mode;
	bool udp_broadcast_mode;
	struct sink_audio_state audio;
	struct sink_video_state video;
};

typedef int (*frame_process_fn)(void **handle, struct sink_runtime_state *runtime,
				      const hsvc_hnd_data_header_t *header, uint8_t *payload,
				      int payload_size);
typedef void *(*decoder_init_fn)(struct sink_runtime_state *runtime);
typedef void (*decoder_destroy_fn)(void *handle);

struct sink_worker_ctx {
	struct sink_channel_ctx *channel;
	struct sink_runtime_state *runtime;
	bool *stop;
	hsvc_hnd_hdmi_transport_mode_t *transport_mode;
	hsvc_hnd_transport_udp_stats_t udp_stats;
	unsigned int last_timeout_cnt;
	unsigned int last_recv_cnt;
	unsigned int last_drop_incomplete_cnt;
	int current_sock;
	size_t buffer_size;
	frame_process_fn process_frame;
	decoder_init_fn init_decoder;
	decoder_destroy_fn destroy_decoder;
	const char *init_error;
};

struct sink_app_ctx {
	pthread_t audio_tid;
	pthread_t video_tid;
	int audio_data_sock;
	int video_data_sock;
	int video_ctrl_sock;
	bool running;
	bool stop;
	pthread_mutex_t connection_mutex;
	uint64_t last_video_frame_ms;
	uint64_t last_audio_frame_ms;
	uint64_t audio_only_since_ms;
	hsvc_hnd_hdmi_transport_mode_t transport_mode;
	bool udp_broadcast_mode;
	struct sink_runtime_state runtime;
	struct sink_video_ctrl_state video_ctrl;
	struct sink_channel_ctx audio_channel;
	struct sink_channel_ctx video_channel;
	struct sink_worker_ctx audio_worker;
	struct sink_worker_ctx video_worker;
	/** Current sink video decoder handle (video thread only writes; IPC reads under mutex). */
	pthread_mutex_t video_dec_iface_mutex;
	void *video_dec_handle;
	bool video_dec_drop_requested;
};

static struct sink_app_ctx sink_app = {
	.audio_data_sock = -1,
	.video_data_sock = -1,
	.video_ctrl_sock = -1,
	.connection_mutex = PTHREAD_MUTEX_INITIALIZER,
	.last_video_frame_ms = 0,
	.last_audio_frame_ms = 0,
	.audio_only_since_ms = 0,
};

static void sink_mark_audio_frame_received(void)
{
	uint64_t now_ms = sink_get_time_ms();

	pthread_mutex_lock(&sink_app.connection_mutex);
	sink_app.last_audio_frame_ms = now_ms;
	if (sink_app.last_video_frame_ms == 0 && sink_app.audio_only_since_ms == 0)
		sink_app.audio_only_since_ms = now_ms;
	pthread_mutex_unlock(&sink_app.connection_mutex);
}

static void sink_mark_video_frame_received(void)
{
	pthread_mutex_lock(&sink_app.connection_mutex);
	sink_app.last_video_frame_ms = sink_get_time_ms();
	sink_app.audio_only_since_ms = 0;
	pthread_mutex_unlock(&sink_app.connection_mutex);
}

static bool sink_is_running(void)
{
	bool running;

	pthread_mutex_lock(&sink_app.connection_mutex);
	running = sink_app.running;
	pthread_mutex_unlock(&sink_app.connection_mutex);
	return running;
}

static int process_audio_frame(void **adec_handle, struct sink_runtime_state *runtime,
			       const hsvc_hnd_data_header_t *header, uint8_t *payload,
			       int payload_size);
static int process_video_frame(void **vdec_handle, struct sink_runtime_state *runtime,
			       const hsvc_hnd_data_header_t *header, uint8_t *payload,
			       int payload_size);
static void sink_video_reorder_clear_all(struct sink_video_state *video);
static void sink_video_reorder_reset_state(struct sink_video_state *video);
static void *run_tcp_worker(struct sink_worker_ctx *worker);
static void *run_udp_worker(struct sink_worker_ctx *worker);
static void *audio_data_thread(void *argv);
static void *video_data_thread(void *argv);
static void *sink_video_ctrl_thread(void *argv);

static void *init_audio_decoder_handle(struct sink_runtime_state *runtime)
{
	return hsvc_hnd_pcm_decoder_init(16, 2, runtime->audio.sample_rate);
}

static void destroy_audio_decoder_handle(void *handle)
{
	if (handle)
		hsvc_hnd_pcm_decoder_destroy(handle);
}

static void destroy_video_decoder_handle(void *handle)
{
	if (!handle)
		return;
	pthread_mutex_lock(&sink_app.video_dec_iface_mutex);
	if (sink_app.video_dec_handle == handle)
		sink_app.video_dec_handle = NULL;
	pthread_mutex_unlock(&sink_app.video_dec_iface_mutex);
	hsvc_hnd_video_decoder_destroy(handle);
}

static int sink_create_data_sockets(struct sink_app_ctx *app)
{
	app->video_data_sock = create_data_socket(HSVC_HND_VIDEO_DATA_PORT, app->transport_mode);
	if (app->video_data_sock < 0) {
		printf("Create video_data_sock error\n");
		return -1;
	}

	app->audio_data_sock = create_data_socket(HSVC_HND_AUDIO_DATA_PORT, app->transport_mode);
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

static void sink_join_thread(pthread_t *tid)
{
	if (*tid) {
		pthread_join(*tid, NULL);
		*tid = 0;
	}
}

static void sink_join_threads(struct sink_app_ctx *app)
{
	sink_join_thread(&app->audio_tid);
	sink_join_thread(&app->video_tid);
	sink_join_thread(&app->video_ctrl.tid);
}

static void sink_prepare_app(struct sink_app_ctx *app)
{
	app->audio_tid = 0;
	app->video_tid = 0;
	app->audio_data_sock = -1;
	app->video_data_sock = -1;
	app->video_ctrl_sock = -1;
	app->stop = false;
	app->transport_mode = HSVC_HND_HDMI_TRANSPORT_UDP;
	app->udp_broadcast_mode = false;
	app->runtime.transport_mode = HSVC_HND_HDMI_TRANSPORT_UDP;
	app->runtime.udp_broadcast_mode = false;
	app->runtime.audio.sample_rate = 48000;
	app->runtime.audio.flush_flag = 0;
	app->runtime.audio.stream_epoch = 0;
	app->runtime.audio.has_stream_epoch = false;
	app->runtime.audio.expected_frame_index = 0;
	app->runtime.audio.has_expected_frame_index = false;
	app->runtime.audio.bad_header_streak = 0;
	app->runtime.audio.epoch_mismatch_cnt = 0;
	app->runtime.audio.frame_disorder_cnt = 0;
	app->runtime.audio.last_pts = 0;
	app->runtime.audio.has_last_pts = false;
	app->runtime.audio.last_arrival_us = 0;
	app->runtime.audio.has_last_arrival = false;
	app->runtime.video.video_type = VIDENC_TYPE_JPEG;
	app->runtime.video.flush_flag = 0;
	app->runtime.video.wait_idr = false;
	app->runtime.video.h264_seen_idr = false;
	app->runtime.video.stream_epoch = 0;
	app->runtime.video.has_stream_epoch = false;
	app->runtime.video.last_pts = 0;
	app->runtime.video.has_last_pts = false;
	app->runtime.video.stale_frame_guard_until_ms = 0;
	app->runtime.video.idr_recovered_at_ms = 0;
	app->runtime.video.wait_idr_since_ms = 0;
	app->runtime.video.last_udp_drop_total = 0;
	app->runtime.video.has_expected_frame_index = false;
	app->runtime.video.old_frame_streak = 0;
	app->runtime.video.last_old_frame_idr_req_ms = 0;
	app->runtime.video.show_mosaic_on_err = 1;
	app->runtime.video.stream_width = 0;
	app->runtime.video.stream_height = 0;
	app->runtime.video.video_display_on = true;
	app->video_dec_handle = NULL;
	app->video_dec_drop_requested = false;
	app->last_video_frame_ms = 0;
	app->last_audio_frame_ms = 0;
	app->audio_only_since_ms = 0;
	pthread_mutex_init(&app->video_dec_iface_mutex, NULL);
	memset(&app->video_ctrl, 0, sizeof(app->video_ctrl));
	pthread_mutex_init(&app->video_ctrl.mutex, NULL);
	app->video_ctrl.listen_sock = -1;
	app->video_ctrl.client_sock = -1;
	app->video_ctrl.stop = &app->stop;
	app->video_ctrl.runtime = &app->runtime;
	app->runtime.video.ctrl = &app->video_ctrl;
	app->audio_channel = (struct sink_channel_ctx) {
		.name = "audio",
		.sock = &app->audio_data_sock,
		.port = HSVC_HND_AUDIO_DATA_PORT,
	};
	app->video_channel = (struct sink_channel_ctx) {
		.name = "video",
		.sock = &app->video_data_sock,
		.port = HSVC_HND_VIDEO_DATA_PORT,
	};
	app->audio_worker = (struct sink_worker_ctx) {
		.channel = &app->audio_channel,
		.runtime = &app->runtime,
		.stop = &app->stop,
		.transport_mode = &app->transport_mode,
		.buffer_size = AUDIO_BUFFER_SIZE,
		.last_drop_incomplete_cnt = 0,
		.current_sock = -1,
		.process_frame = process_audio_frame,
		.init_decoder = init_audio_decoder_handle,
		.destroy_decoder = destroy_audio_decoder_handle,
		.init_error = "Init adec error.\n",
	};
	app->video_worker = (struct sink_worker_ctx) {
		.channel = &app->video_channel,
		.runtime = &app->runtime,
		.stop = &app->stop,
		.transport_mode = &app->transport_mode,
		.buffer_size = VIDEO_BUFFER_SIZE,
		.last_drop_incomplete_cnt = 0,
		.current_sock = -1,
		.process_frame = process_video_frame,
		.init_decoder = NULL,
		.destroy_decoder = destroy_video_decoder_handle,
		.init_error = "Init vdec error.\n",
	};
}

static int sink_start_workers(struct sink_app_ctx *app)
{
	if (pthread_create(&app->video_tid, NULL, video_data_thread, &app->video_worker) != 0) {
		printf("Create video worker error\n");
		return -1;
	}

	if (pthread_create(&app->audio_tid, NULL, audio_data_thread, &app->audio_worker) != 0) {
		printf("Create audio worker error\n");
		app->stop = true;
		if (app->video_data_sock >= 0)
			close(app->video_data_sock);
		app->video_data_sock = -1;
		sink_join_thread(&app->video_tid);
		return -1;
	}

	return 0;
}

static bool sink_video_ctrl_channel_enabled(const struct sink_app_ctx *app)
{
	if (!app || app->udp_broadcast_mode)
		return false;

	return app->transport_mode == HSVC_HND_HDMI_TRANSPORT_TCP ||
	       app->transport_mode == HSVC_HND_HDMI_TRANSPORT_UDP ||
	       app->transport_mode == HSVC_HND_HDMI_TRANSPORT_KCP;
}

static int sink_start_video_ctrl_worker(struct sink_app_ctx *app)
{
	if (!sink_video_ctrl_channel_enabled(app)) {
		app->video_ctrl.enabled = false;
		if (app->udp_broadcast_mode)
			printf("[video_ctrl][sink] skip TCP control worker in UDP broadcast mode\n");
		return 0;
	}

	app->video_ctrl.listen_sock = create_video_ctrl_socket();
	app->video_ctrl_sock = app->video_ctrl.listen_sock;
	if (app->video_ctrl.listen_sock < 0) {
		printf("Create video_ctrl_sock error\n");
		return -1;
	}
	app->video_ctrl.enabled = true;

	if (pthread_create(&app->video_ctrl.tid, NULL, sink_video_ctrl_thread, &app->video_ctrl) != 0) {
		printf("Create video ctrl worker error\n");
		close(app->video_ctrl.listen_sock);
		app->video_ctrl.listen_sock = -1;
		app->video_ctrl_sock = -1;
		app->video_ctrl.enabled = false;
		return -1;
	}

	return 0;
}

static void sink_cleanup(struct sink_app_ctx *app)
{
	app->stop = true;

	if (app->audio_data_sock >= 0) {
		close(app->audio_data_sock);
	}
	app->audio_data_sock = -1;

	if (app->video_data_sock >= 0) {
		close(app->video_data_sock);
	}
	app->video_data_sock = -1;

	if (app->audio_worker.current_sock >= 0) {
		if (app->transport_mode == HSVC_HND_HDMI_TRANSPORT_UDP)
			hsvc_hnd_transport_udp_reassembly_cleanup(app->audio_worker.current_sock);
		close(app->audio_worker.current_sock);
		app->audio_worker.current_sock = -1;
	}

	if (app->video_worker.current_sock >= 0) {
		if (app->transport_mode == HSVC_HND_HDMI_TRANSPORT_UDP)
			hsvc_hnd_transport_udp_reassembly_cleanup(app->video_worker.current_sock);
		close(app->video_worker.current_sock);
		app->video_worker.current_sock = -1;
	}

	pthread_mutex_lock(&app->video_ctrl.mutex);
	sink_video_ctrl_close_client_locked(&app->video_ctrl);
	pthread_mutex_unlock(&app->video_ctrl.mutex);
	if (app->video_ctrl.listen_sock >= 0) {
		close(app->video_ctrl.listen_sock);
		app->video_ctrl.listen_sock = -1;
	}
	app->video_ctrl_sock = -1;

	sink_join_threads(app);

	app->audio_channel.sock = NULL;
	app->video_channel.sock = NULL;
	app->audio_worker.channel = NULL;
	app->video_worker.channel = NULL;
	app->audio_worker.runtime = NULL;
	app->video_worker.runtime = NULL;
	app->audio_worker.stop = NULL;
	app->video_worker.stop = NULL;
	app->audio_worker.transport_mode = NULL;
	app->video_worker.transport_mode = NULL;
	app->audio_worker.current_sock = -1;
	app->video_worker.current_sock = -1;
	sink_video_reorder_clear_all(&app->runtime.video);
	app->runtime.video.ctrl = NULL;
	pthread_mutex_lock(&app->connection_mutex);
	app->last_video_frame_ms = 0;
	app->last_audio_frame_ms = 0;
	app->audio_only_since_ms = 0;
	app->running = false;
	pthread_mutex_unlock(&app->connection_mutex);
	pthread_mutex_destroy(&app->video_ctrl.mutex);
	pthread_mutex_destroy(&app->video_dec_iface_mutex);
}

static int reopen_channel_socket(struct sink_channel_ctx *channel,
				 hsvc_hnd_hdmi_transport_mode_t mode)
{
	if (*channel->sock >= 0) {
		if (mode == HSVC_HND_HDMI_TRANSPORT_UDP)
			hsvc_hnd_transport_udp_reassembly_cleanup(*channel->sock);
		close(*channel->sock);
	}

	*channel->sock = create_data_socket(channel->port, mode);
	if (*channel->sock < 0)
		printf("Create %s_data_sock error\n", channel->name);

	return *channel->sock;
}

#define H264_DECODE_INIT_1080P

static void get_decode_resolution(const hsvc_hnd_data_header_t *header, int *width, int *height)
{
#ifdef H264_DECODE_INIT_1080P
	hsvc_hnd_protocol_get_resolution(header, 1920, 1080, width, height);
#else
	hsvc_hnd_protocol_get_resolution(header, 1280, 720, width, height);
#endif
}

static void *reset_video_decoder(void *vdec_handle, struct sink_runtime_state *runtime,
				 const hsvc_hnd_data_header_t *header);

static bool sink_video_header_resolution(const hsvc_hnd_data_header_t *header,
					 uint16_t *w, uint16_t *h)
{
	if (!header || header->width == 0 || header->height == 0)
		return false;

	*w = header->width;
	*h = header->height;
	return true;
}

static int sink_video_maybe_reinit_on_stream_resolution_change(
	void **vdec_handle, struct sink_runtime_state *runtime,
	const hsvc_hnd_data_header_t *header)
{
	uint16_t frame_w, frame_h;

	if (!runtime || !header || (header->flags & HSVC_HND_DATA_TYPE_H264) == 0)
		return 0;
	if (!sink_video_header_resolution(header, &frame_w, &frame_h))
		return 0;

	if (runtime->video.stream_width == 0 || runtime->video.stream_height == 0) {
		runtime->video.stream_width = frame_w;
		runtime->video.stream_height = frame_h;
		return 0;
	}

	if (frame_w == runtime->video.stream_width &&
	    frame_h == runtime->video.stream_height)
		return 0;

	printf("[stream][sink] resolution change %ux%u -> %ux%u, reset decoder\n",
	       (unsigned int)runtime->video.stream_width,
	       (unsigned int)runtime->video.stream_height,
	       (unsigned int)frame_w, (unsigned int)frame_h);

	if (*vdec_handle) {
		*vdec_handle = reset_video_decoder(*vdec_handle, runtime, header);
		if (!*vdec_handle)
			return -1;
		runtime->video.flush_flag = 0;
		sink_video_reorder_reset_state(&runtime->video);
		runtime->video.has_expected_frame_index = false;
	}

	runtime->video.stream_width = frame_w;
	runtime->video.stream_height = frame_h;
	return 0;
}

static void *reset_audio_decoder(void *adec_handle, struct sink_runtime_state *runtime,
				 uint32_t new_sample_rate)
{
	if (adec_handle)
		hsvc_hnd_pcm_decoder_destroy(adec_handle);

	adec_handle = hsvc_hnd_pcm_decoder_init(16, 2, new_sample_rate);
	if (adec_handle)
		runtime->audio.sample_rate = new_sample_rate;

	return adec_handle;
}

static void *reset_video_decoder(void *vdec_handle, struct sink_runtime_state *runtime,
				 const hsvc_hnd_data_header_t *header)
{
	int w, h;
	void *old = vdec_handle;
	void *new_dec;

	runtime->video.video_type = header->flags & HSVC_HND_DATA_TYPE_JPEG ? VIDENC_TYPE_JPEG : VIDENC_TYPE_H264;
	get_decode_resolution(header, &w, &h);

	pthread_mutex_lock(&sink_app.video_dec_iface_mutex);
	if (old) {
		if (sink_app.video_dec_handle == old)
			sink_app.video_dec_handle = NULL;
		hsvc_hnd_video_decoder_destroy(old);
	}

	new_dec = hsvc_hnd_video_decoder_init(w, h, NULL, 0, runtime->video.video_type);
	if (!new_dec) {
		pthread_mutex_unlock(&sink_app.video_dec_iface_mutex);
		return NULL;
	}
	(void)hsvc_hnd_video_decoder_set_show_mosaic_on_err(new_dec,
							    runtime->video.show_mosaic_on_err ? 1 : 0);
	sink_app.video_dec_handle = new_dec;
	pthread_mutex_unlock(&sink_app.video_dec_iface_mutex);
	return new_dec;
}

static int recv_tcp_frame(int client_sock, uint8_t *buffer, int buffer_size,
			  hsvc_hnd_data_header_t *header)
{
	if (hsvc_hnd_transport_tcp_recv(client_sock, (uint8_t *)header, sizeof(*header)) != 0)
		return -1;

	if (hsvc_hnd_protocol_validate_payload_header(header, buffer_size) != 0)
		return -1;

	if (hsvc_hnd_transport_tcp_recv(client_sock, buffer, header->size) != 0)
		return -1;

	return 0;
}

/* Returns 0 on success, 1 on timeout (socket still valid), -1 on socket error. */
static int recv_udp_frame(int client_sock, uint8_t *buffer, int buffer_size,
			  hsvc_hnd_data_header_t **header, uint8_t **payload, int *payload_size,
			  hsvc_hnd_transport_udp_stats_t *stats)
{
	int ret = hsvc_hnd_transport_udp_recv_ex(client_sock, buffer, buffer_size,
					UDP_RECV_TIMEOUT_MS, stats);
	if (ret != HSVC_HND_TRANSPORT_UDP_OK)
		return ret;

	*header = (hsvc_hnd_data_header_t *)buffer;
	if (hsvc_hnd_protocol_validate_header(*header, buffer_size) != 0)
		return -1;

	*payload = buffer + sizeof(hsvc_hnd_data_header_t);
	*payload_size = (*header)->size - sizeof(hsvc_hnd_data_header_t);
	return 0;
}

static int recv_kcp_frame(hsvc_hnd_transport_kcp_ctx_t *kcp_ctx, struct sink_runtime_state *runtime,
			  const char *channel_name, uint8_t *buffer, int buffer_size,
			  hsvc_hnd_data_header_t **header, uint8_t **payload, int *payload_size,
			  hsvc_hnd_transport_kcp_stats_t *stats)
{
	static unsigned int s_kcp_bad_header_total = 0;
	size_t recv_size = 0;
	int is_audio_channel = channel_name && strcmp(channel_name, "audio") == 0;
	int ret = hsvc_hnd_transport_kcp_recv_ex(kcp_ctx, buffer, buffer_size,
						 UDP_RECV_TIMEOUT_MS, &recv_size, stats);
	if (ret != HSVC_HND_TRANSPORT_KCP_OK)
		return ret;
	if (recv_size < sizeof(hsvc_hnd_data_header_t)) {
		s_kcp_bad_header_total++;
		if (runtime && is_audio_channel)
			runtime->audio.bad_header_streak++;
		errno = EPROTO;
		if (s_kcp_bad_header_total <= 3 || (s_kcp_bad_header_total % 100) == 0) {
			printf("[kcp][sink] short frame #%u (size=%lu channel=%s)\n",
			       s_kcp_bad_header_total, (unsigned long)recv_size,
			       channel_name ? channel_name : "unknown");
		}
		return HSVC_HND_TRANSPORT_KCP_ERROR;
	}

	*header = (hsvc_hnd_data_header_t *)buffer;
	if (hsvc_hnd_protocol_validate_header(*header, recv_size) != 0) {
		s_kcp_bad_header_total++;
		if (runtime && is_audio_channel)
			runtime->audio.bad_header_streak++;
		errno = EPROTO;
		if (s_kcp_bad_header_total <= 3 || (s_kcp_bad_header_total % 100) == 0) {
			printf("[kcp][sink] invalid frame header #%u (size=%lu channel=%s)\n",
			       s_kcp_bad_header_total, (unsigned long)recv_size,
			       channel_name ? channel_name : "unknown");
		}
		/* Treat isolated bad header as transient corruption. */
		if (!runtime || !is_audio_channel || runtime->audio.bad_header_streak < 20)
			return HSVC_HND_TRANSPORT_KCP_TIMEOUT;
		printf("[kcp][sink] too many invalid headers on audio, request reopen (streak=%u)\n",
		       runtime->audio.bad_header_streak);
		return HSVC_HND_TRANSPORT_KCP_ERROR;
	}

	if (runtime && is_audio_channel) {
		struct sink_audio_state *audio = &runtime->audio;

		audio->bad_header_streak = 0;
		if (!audio->has_stream_epoch) {
			audio->stream_epoch = (*header)->stream_epoch;
			audio->has_stream_epoch = true;
			audio->expected_frame_index = (*header)->frame_index;
			audio->has_expected_frame_index = true;
		}
		if ((*header)->stream_epoch != audio->stream_epoch) {
			audio->epoch_mismatch_cnt++;
			if (audio->epoch_mismatch_cnt <= 3 || (audio->epoch_mismatch_cnt % 100) == 0) {
				printf("[audio][sink] drop old epoch frame: got=0x%08x cur=0x%08x cnt=%u\n",
				       (unsigned int)(*header)->stream_epoch,
				       (unsigned int)audio->stream_epoch,
				       audio->epoch_mismatch_cnt);
			}
			return HSVC_HND_TRANSPORT_KCP_TIMEOUT;
		}
		if (!audio->has_expected_frame_index) {
			audio->expected_frame_index = (*header)->frame_index;
			audio->has_expected_frame_index = true;
		}
		if ((*header)->frame_index + 1U < audio->expected_frame_index) {
			audio->frame_disorder_cnt++;
			if (audio->frame_disorder_cnt <= 3 || (audio->frame_disorder_cnt % 100) == 0) {
				printf("[audio][sink] drop out-of-order frame: got=%u expect=%u cnt=%u\n",
				       (unsigned int)(*header)->frame_index,
				       (unsigned int)audio->expected_frame_index,
				       audio->frame_disorder_cnt);
			}
			return HSVC_HND_TRANSPORT_KCP_TIMEOUT;
		}
		audio->expected_frame_index = (*header)->frame_index + 1U;
	}

	*payload = buffer + sizeof(hsvc_hnd_data_header_t);
	*payload_size = (*header)->size - sizeof(hsvc_hnd_data_header_t);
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

/* Throttled CONGESTION to source (requests IDR + optional bitrate handling on source). */
static void sink_video_ctrl_request_idr_from_source(struct sink_runtime_state *runtime,
						    uint32_t reason, uint32_t metric0)
{
	struct sink_video_ctrl_state *ctrl = runtime->video.ctrl;
	uint64_t now_ms;
	int send_ret;

	if (!ctrl || !ctrl->enabled)
		return;

	now_ms = sink_get_time_ms();
	pthread_mutex_lock(&ctrl->mutex);
	if (ctrl->client_sock < 0) {
		int was_pending = ctrl->pending_idr_request;

		ctrl->pending_idr_request = true;
		ctrl->pending_reason = reason;
		ctrl->pending_metric0 = metric0;
		pthread_mutex_unlock(&ctrl->mutex);
		/* Avoid per-frame spam: log once until source connects TCP ctrl. */
		if (!was_pending) {
			printf("[v][sink] IDR queued %s port=%u\n",
			       sink_ctrl_reason_name(reason),
			       (unsigned int)HSVC_HND_VIDEO_CTRL_PORT);
		}
		return;
	}
	if (now_ms - ctrl->last_congestion_ms < HSVC_HND_H264_CTRL_REQUEST_INTERVAL_MS) {
		pthread_mutex_unlock(&ctrl->mutex);
		return;
	}
	ctrl->last_congestion_ms = now_ms;
	send_ret = sink_video_ctrl_send_locked(ctrl, HSVC_HND_VIDEO_CTRL_MSG_CONGESTION,
					      reason, metric0, 0);
	pthread_mutex_unlock(&ctrl->mutex);
	if (send_ret == 0) {
		printf("[v][sink] IDR req %s\n", sink_ctrl_reason_name(reason));
	}
}

static void sink_video_ctrl_notify_congestion(struct sink_runtime_state *runtime,
					      uint32_t reason, uint32_t metric0)
{
	struct sink_video_ctrl_state *ctrl = runtime->video.ctrl;
	uint64_t now_ms;

	/* Do not set wait_idr or flush_flag anymore; keep playing existing data.
	 * Only request IDR from source, and let the decoder recover automatically
	 * when IDR arrives naturally. */

	if (!ctrl || !ctrl->enabled)
		return;

	now_ms = sink_get_time_ms();

	/* Suppress congestion notifications during the post-IDR quiet window.
	 * Triggering an IDR request too soon after recovery causes a cascade:
	 * new IDR → large frame → congestion → another IDR request → repeat. */
	if (runtime->video.idr_recovered_at_ms &&
	    now_ms - runtime->video.idr_recovered_at_ms < H264_POST_IDR_QUIET_MS)
		return;
	if (sink_debug_enabled(HSVC_HDMI_NET_DISPLAY_DEBUG_NETWORK)) {
		printf("[v][sink] IDR req %s (no wait)\n", sink_ctrl_reason_name(reason));
	}
	pthread_mutex_lock(&ctrl->mutex);
	ctrl->ever_congested = true;
	ctrl->stable_since_ms = 0;
	if (ctrl->client_sock < 0) {
		int was_pending = ctrl->pending_idr_request;

		ctrl->pending_idr_request = true;
		ctrl->pending_reason = reason;
		ctrl->pending_metric0 = metric0;
		pthread_mutex_unlock(&ctrl->mutex);
		if (!was_pending) {
			printf("[v][sink] IDR queued %s port=%u\n",
			       sink_ctrl_reason_name(reason),
			       (unsigned int)HSVC_HND_VIDEO_CTRL_PORT);
		}
		return;
	}
	if (now_ms - ctrl->last_congestion_ms >= HSVC_HND_H264_CTRL_REQUEST_INTERVAL_MS) {
		int send_ret;

		ctrl->last_congestion_ms = now_ms;
		send_ret = sink_video_ctrl_send_locked(ctrl, HSVC_HND_VIDEO_CTRL_MSG_CONGESTION,
						       reason, metric0, 0);
		if (send_ret == 0) {
			printf("[v][sink] IDR req %s\n", sink_ctrl_reason_name(reason));
		} else {
			printf("[v][sink] IDR req fail %s\n", sink_ctrl_reason_name(reason));
		}
	}
	pthread_mutex_unlock(&ctrl->mutex);
}

static void sink_video_ctrl_on_idr_recovered(struct sink_runtime_state *runtime,
					     const hsvc_hnd_data_header_t *header)
{
	struct sink_video_ctrl_state *ctrl = runtime->video.ctrl;

	runtime->video.wait_idr = false;
	runtime->video.idr_recovered_at_ms = sink_get_time_ms();
	runtime->video.stale_frame_guard_until_ms = runtime->video.idr_recovered_at_ms + H264_STALE_FRAME_GUARD_MS;

	if (sink_debug_enabled(HSVC_HDMI_NET_DISPLAY_DEBUG_NETWORK |
		HSVC_HDMI_NET_DISPLAY_DEBUG_H264_ENC)) {
		printf("[h264_ctrl][sink] IDR received: epoch=0x%08x idx=%u pts=%ld flush=%d wait_idr=%d last_drop_total=%u\n",
				(unsigned int)header->stream_epoch,
				(unsigned int)header->frame_index,
				(long)header->pts,
				runtime->video.flush_flag,
				runtime->video.wait_idr ? 1 : 0,
				(unsigned int)runtime->video.last_udp_drop_total);
		printf("[h264_ctrl][sink] received idr, leave wait_idr\n");
	}

	if (!ctrl || !ctrl->enabled)
		return;

	pthread_mutex_lock(&ctrl->mutex);
	ctrl->stable_since_ms = sink_get_time_ms();
	pthread_mutex_unlock(&ctrl->mutex);
}

static void sink_video_reorder_clear_slot(struct sink_video_reorder_slot *slot)
{
	free(slot->payload);
	memset(slot, 0, sizeof(*slot));
}

static void sink_video_reorder_clear_all(struct sink_video_state *video)
{
	int i;

	for (i = 0; i < H264_REORDER_WINDOW_FRAMES; i++)
		sink_video_reorder_clear_slot(&video->reorder[i]);
}

static void sink_video_reorder_reset_state(struct sink_video_state *video)
{
	video->has_expected_frame_index = false;
	video->old_frame_streak = 0;
	video->last_old_frame_idr_req_ms = 0;
	sink_video_reorder_clear_all(video);
}

static void sink_video_request_for_broken_ref_chain(struct sink_runtime_state *runtime,
						    uint32_t reason, uint32_t metric0)
{
	if (!runtime)
		return;

	if (!runtime->video.wait_idr)
		runtime->video.wait_idr_since_ms = sink_get_time_ms();
	runtime->video.wait_idr = true;
	runtime->video.flush_flag = 1;
	runtime->video.stale_frame_guard_until_ms = 0;
	sink_video_reorder_reset_state(&runtime->video);
	/* Reference chain is broken, so stop decoding P/B frames immediately.
	 * The control request still uses the normal IDR cooldown; consecutive
	 * drops will stay in wait_idr and retry from that throttled path. */
	sink_video_ctrl_request_idr_from_source(runtime, reason, metric0);
}

static void sink_video_on_transport_reset(struct sink_runtime_state *runtime,
					  uint32_t reason, uint32_t metric0)
{
	if (!runtime)
		return;

	runtime->video.h264_seen_idr = false;
	runtime->video.wait_idr = true;
	runtime->video.wait_idr_since_ms = sink_get_time_ms();
	runtime->video.flush_flag = 1;
	runtime->video.stale_frame_guard_until_ms = 0;
	runtime->video.idr_recovered_at_ms = 0;
	runtime->video.has_last_pts = false;
	runtime->video.last_pts = 0;
	sink_video_reorder_reset_state(&runtime->video);

	printf("[stream][sink] transport reset, wait idr reason=%s metric0=%u epoch=0x%08x\n",
	       sink_ctrl_reason_name(reason), (unsigned int)metric0,
	       (unsigned int)runtime->video.stream_epoch);
	sink_video_ctrl_request_idr_from_source(runtime, reason, metric0);
}

static int sink_video_reorder_store(struct sink_video_state *runtime_video,
				    const hsvc_hnd_data_header_t *header,
				    const uint8_t *payload, int payload_size,
				    uint64_t now_ms)
{
	int i;
	struct sink_video_reorder_slot *empty = NULL;

	for (i = 0; i < H264_REORDER_WINDOW_FRAMES; i++) {
		struct sink_video_reorder_slot *slot = &runtime_video->reorder[i];

		if (!slot->valid) {
			if (!empty)
				empty = slot;
			continue;
		}
		if (slot->frame_index == header->frame_index)
			return 0;
	}

	if (!empty)
		return -1;

	if (empty->capacity < (size_t)payload_size) {
		uint8_t *new_payload = realloc(empty->payload, payload_size);

		if (!new_payload)
			return -1;
		empty->payload = new_payload;
		empty->capacity = (size_t)payload_size;
	}

	memcpy(empty->payload, payload, payload_size);
	empty->header = *header;
	empty->payload_size = (size_t)payload_size;
	empty->frame_index = header->frame_index;
	empty->arrival_ms = now_ms;
	empty->valid = true;
	return 0;
}

static struct sink_video_reorder_slot *sink_video_reorder_find(struct sink_video_state *video,
							       uint32_t frame_index)
{
	int i;

	for (i = 0; i < H264_REORDER_WINDOW_FRAMES; i++) {
		if (video->reorder[i].valid && video->reorder[i].frame_index == frame_index)
			return &video->reorder[i];
	}

	return NULL;
}

static int sink_video_reorder_has_expired_gap(struct sink_video_state *video, uint64_t now_ms)
{
	int i;

	for (i = 0; i < H264_REORDER_WINDOW_FRAMES; i++) {
		if (video->reorder[i].valid &&
		    now_ms - video->reorder[i].arrival_ms >= H264_REORDER_WAIT_MS)
			return 1;
	}

	return 0;
}

static void sink_video_reset_stream_state_for_new_session(struct sink_runtime_state *runtime)
{
	if (!runtime)
		return;

	runtime->video.h264_seen_idr = false;
	runtime->video.wait_idr = !runtime->udp_broadcast_mode;
	runtime->video.wait_idr_since_ms = runtime->video.wait_idr ? sink_get_time_ms() : 0;
	runtime->video.has_stream_epoch = false;
	runtime->video.has_expected_frame_index = false;
	runtime->video.stream_width = 0;
	runtime->video.stream_height = 0;
	runtime->video.flush_flag = 0;
	sink_video_reorder_reset_state(&runtime->video);
}

static void sink_video_request_decoder_drop(void)
{
	pthread_mutex_lock(&sink_app.video_dec_iface_mutex);
	sink_app.video_dec_drop_requested = true;
	pthread_mutex_unlock(&sink_app.video_dec_iface_mutex);
}

static void sink_video_request_shared_decoder_drop(void)
{
	pthread_mutex_lock(&sink_app.video_dec_iface_mutex);
	sink_app.video_dec_drop_requested = true;
	pthread_mutex_unlock(&sink_app.video_dec_iface_mutex);
	printf("[video_ctrl][sink] video decoder drop requested\n");
}

static void sink_video_on_display_off(struct sink_runtime_state *runtime)
{
	if (!runtime)
		return;

	printf("[video_ctrl][sink] display off\n");
	runtime->video.video_display_on = false;
	hsvc_hnd_set_display_win_onoff(false);
	sink_video_request_shared_decoder_drop();
	sink_video_reset_stream_state_for_new_session(runtime);
}

static void sink_video_on_display_on(struct sink_runtime_state *runtime)
{
	if (!runtime)
		return;

	printf("[video_ctrl][sink] display on, recreate decoder on next frame\n");
	// hsvc_hnd_set_display_win_onoff(true);
	runtime->video.video_display_on = true;
	runtime->video.h264_seen_idr = false;
	runtime->video.wait_idr = !runtime->udp_broadcast_mode;
	runtime->video.wait_idr_since_ms = runtime->video.wait_idr ? sink_get_time_ms() : 0;
	runtime->video.flush_flag = 0;
}

static void sink_video_on_source_ctrl_reconnected(struct sink_runtime_state *runtime)
{
	if (!runtime)
		return;

	printf("[video_ctrl][sink] source ctrl reconnected, drop video decoder\n");
	sink_video_request_shared_decoder_drop();
	sink_video_reset_stream_state_for_new_session(runtime);
}

static void sink_video_apply_pending_decoder_drop(void **vdec_handle)
{
	pthread_mutex_lock(&sink_app.video_dec_iface_mutex);
	if (sink_app.video_dec_drop_requested) {
		if (*vdec_handle) {
			if (sink_app.video_dec_handle == *vdec_handle)
				sink_app.video_dec_handle = NULL;
			hsvc_hnd_video_decoder_destroy(*vdec_handle);
			*vdec_handle = NULL;
		} else if (sink_app.video_dec_handle) {
			hsvc_hnd_video_decoder_destroy(sink_app.video_dec_handle);
			sink_app.video_dec_handle = NULL;
		}
		sink_app.video_dec_drop_requested = false;
		printf("[video_ctrl][sink] video decoder drop applied in worker\n");
	}
	pthread_mutex_unlock(&sink_app.video_dec_iface_mutex);
}

static void sink_video_sync_worker_decoder_handle(void **vdec_handle)
{
	sink_video_apply_pending_decoder_drop(vdec_handle);

	pthread_mutex_lock(&sink_app.video_dec_iface_mutex);
	if (*vdec_handle && sink_app.video_dec_handle != *vdec_handle) {
		hsvc_hnd_video_decoder_destroy(*vdec_handle);
		*vdec_handle = NULL;
	}
	pthread_mutex_unlock(&sink_app.video_dec_iface_mutex);
}

static void sink_video_on_new_stream_epoch(struct sink_runtime_state *runtime,
					   uint32_t stream_epoch)
{
	runtime->video.stream_epoch = stream_epoch;
	runtime->video.has_stream_epoch = true;
	runtime->video.h264_seen_idr = false;
	runtime->video.wait_idr = !runtime->udp_broadcast_mode;
	runtime->video.wait_idr_since_ms = runtime->video.wait_idr ? sink_get_time_ms() : 0;
	runtime->video.flush_flag = 1;
	runtime->video.has_last_pts = false;
	runtime->video.last_pts = 0;
	runtime->video.stale_frame_guard_until_ms = 0;
	runtime->video.stream_width = 0;
	runtime->video.stream_height = 0;
	sink_video_reorder_reset_state(&runtime->video);

	printf("[stream][sink] switch to epoch=0x%08x, %s\n",
	       (unsigned int)stream_epoch,
	       runtime->udp_broadcast_mode ? "broadcast decode without idr wait" : "wait idr");
}

static void sink_video_ctrl_maybe_notify_recovery(struct sink_runtime_state *runtime)
{
	struct sink_video_ctrl_state *ctrl = runtime->video.ctrl;
	uint64_t now_ms;

	if (!ctrl || !ctrl->enabled || runtime->video.wait_idr)
		return;

	now_ms = sink_get_time_ms();
	pthread_mutex_lock(&ctrl->mutex);
	if (ctrl->ever_congested) {
		if (ctrl->stable_since_ms == 0)
			ctrl->stable_since_ms = now_ms;
		if (now_ms - ctrl->stable_since_ms >= HSVC_HND_H264_CTRL_RECOVERY_INTERVAL_MS &&
		    now_ms - ctrl->last_recovery_ms >= HSVC_HND_H264_CTRL_RECOVERY_INTERVAL_MS) {
			ctrl->last_recovery_ms = now_ms;
			ctrl->stable_since_ms = now_ms;
			sink_video_ctrl_send_locked(ctrl, HSVC_HND_VIDEO_CTRL_MSG_RECOVERY,
						    HSVC_HND_VIDEO_CTRL_REASON_NONE, 0, 0);
		}
	}
	pthread_mutex_unlock(&ctrl->mutex);
}

static int sink_video_decode_ready_frame(void **vdec_handle, struct sink_runtime_state *runtime,
					 const hsvc_hnd_data_header_t *header, uint8_t *payload,
					 int payload_size)
{
	int is_h264 = (header->flags & HSVC_HND_DATA_TYPE_H264) != 0;

	sink_video_apply_pending_decoder_drop(vdec_handle);

	if (!runtime->video.video_display_on)
		return 0;

	if (is_h264) {
		runtime->video.last_pts = header->pts;
		runtime->video.has_last_pts = true;
		if (sink_video_maybe_reinit_on_stream_resolution_change(vdec_handle, runtime,
									header) != 0)
			return -1;
	}

	if (!*vdec_handle) {
		*vdec_handle = reset_video_decoder(*vdec_handle, runtime, header);
		if (!*vdec_handle)
			return -1;
		runtime->video.flush_flag = 0;
		if (sink_debug_enabled(HSVC_HDMI_NET_DISPLAY_DEBUG_NETWORK |
				       HSVC_HDMI_NET_DISPLAY_DEBUG_H264_ENC)) {
			printf("[h264_ctrl][sink] vdec init\n");
		}
	} else if (runtime->video.flush_flag) {
		if (!runtime->udp_broadcast_mode) {
			hsvc_hnd_video_decoder_flush(*vdec_handle);
			if (sink_debug_enabled(HSVC_HDMI_NET_DISPLAY_DEBUG_NETWORK |
					       HSVC_HDMI_NET_DISPLAY_DEBUG_H264_ENC)) {
				printf("[h264_ctrl][sink] flush decoder\n");
			}
		}
		/* UDP broadcast mode: do not flush the video decoder. */
		runtime->video.flush_flag = 0;
	}

	if (hsvc_hnd_video_decoder_decode(*vdec_handle, payload, payload_size, header->pts)) {
		runtime->audio.flush_flag = 1;
		if (is_h264) {
			if (runtime->udp_broadcast_mode) {
				if (sink_debug_enabled(HSVC_HDMI_NET_DISPLAY_DEBUG_NETWORK |
						       HSVC_HDMI_NET_DISPLAY_DEBUG_H264_ENC)) {
					printf("[h264_ctrl][sink] broadcast decoder error ignored idx=%u pts=%ld\n",
					       (unsigned int)header->frame_index, (long)header->pts);
				}
				return 0;
			}
			if (sink_debug_enabled(HSVC_HDMI_NET_DISPLAY_DEBUG_NETWORK |
					       HSVC_HDMI_NET_DISPLAY_DEBUG_H264_ENC)) {
                printf("[h264_ctrl][sink] decoder error, reopen + request IDR idx=%u pts=%ld\n",
				       (unsigned int)header->frame_index, (long)header->pts);
			}
			*vdec_handle = reset_video_decoder(*vdec_handle, runtime, header);
			if (!*vdec_handle)
				return -1;
			/* Still need IDR for H264 refs; clear flush_flag — fresh decoder needs no flush. */
			sink_video_request_for_broken_ref_chain(runtime,
								HSVC_HND_VIDEO_CTRL_REASON_DECODER_ERROR, 0);
			runtime->video.flush_flag = 0;
			return 0;
		}
		*vdec_handle = reset_video_decoder(*vdec_handle, runtime, header);
		if (!*vdec_handle)
			return -1;
	}

	if (is_h264)
		sink_video_ctrl_maybe_notify_recovery(runtime);

	return 0;
}

static int process_audio_frame(void **adec_handle, struct sink_runtime_state *runtime,
			       const hsvc_hnd_data_header_t *header, uint8_t *payload,
			       int payload_size)
{
	const int audio_dbg = sink_debug_enabled(HSVC_HDMI_NET_DISPLAY_DEBUG_AUDIO);
	if (audio_dbg) {
		/* Audio payload is PCM S16LE stereo in this path: 2 channels, 2 bytes/sample. */
		const uint32_t bytes_per_frame = 4;
		struct timeval tv;
		uint64_t now_us;
		uint64_t expected_us = 0;

		if (runtime->audio.sample_rate > 0 && payload_size > 0) {
			expected_us = ((uint64_t)payload_size * 1000000ULL) /
				      ((uint64_t)runtime->audio.sample_rate * bytes_per_frame);
		}
		gettimeofday(&tv, NULL);
		now_us = (uint64_t)tv.tv_sec * 1000000ULL + (uint64_t)tv.tv_usec;

		if (runtime->audio.has_last_arrival && expected_us > 0) {
			uint64_t arrival_delta_us = now_us - runtime->audio.last_arrival_us;

			/* Arrival interval significantly larger than frame playback duration => potential underrun. */
			if (arrival_delta_us > expected_us + expected_us / 2) {
				printf("[audio][sink] arrival gap: delta=%llu us expected=%llu us payload=%d sr=%u\n",
				       (unsigned long long)arrival_delta_us,
				       (unsigned long long)expected_us,
				       payload_size,
				       (unsigned int)runtime->audio.sample_rate);
			}
		}
		runtime->audio.last_arrival_us = now_us;
		runtime->audio.has_last_arrival = true;

		if (runtime->audio.has_last_pts && expected_us > 0) {
			int32_t delta_pts = header->pts - runtime->audio.last_pts;
			uint64_t expected_ms = expected_us / 1000ULL;

			/* Heuristic: if pts looks ms-like and much larger than expected frame duration, log it. */
			if (delta_pts > 0 && expected_ms > 0 &&
			    (uint64_t)delta_pts > expected_ms + expected_ms / 2) {
				printf("[audio][sink] pts gap detected: prev=%ld cur=%ld delta=%ld expected~%llu ms payload=%d\n",
				       (long)runtime->audio.last_pts, (long)header->pts,
				       (long)delta_pts,
				       (unsigned long long)expected_ms,
				       payload_size);
			}
		}
		runtime->audio.last_pts = header->pts;
		runtime->audio.has_last_pts = true;
	}

	if(runtime->audio.flush_flag) {
		hsvc_hnd_pcm_decoder_flush(*adec_handle);
		runtime->audio.flush_flag = 0;
	}

	if(header->sample_rate != runtime->audio.sample_rate){
		*adec_handle = reset_audio_decoder(*adec_handle, runtime, header->sample_rate);
		if(!*adec_handle)
			return -1;
		D_PRINT("audio reset\n");
	}

	if(hsvc_hnd_pcm_decoder_decode(*adec_handle, payload, payload_size, header->pts))
		hsvc_hnd_pcm_decoder_flush(*adec_handle);

	return 0;
}

#define DEBUG_VIDEO
#ifdef DEBUG_VIDEO
/* Parse H.264 frame type from NAL payload. Returns static string: "IDR", "I", "P", "B", etc. */
static const char *get_h264_frame_type(const uint8_t *payload, int payload_size)
{
	int off, nal_type;
	uint8_t nal_header;

	if (payload_size < 4)
		return "unknown";

	if (payload[0] == 0 && payload[1] == 0 && payload[2] == 1)
		off = 3;
	else if (payload_size >= 5 && payload[0] == 0 && payload[1] == 0 &&
		 payload[2] == 0 && payload[3] == 1)
		off = 4;
	else
		return "unknown";

	if (off >= payload_size)
		return "unknown";

	nal_header = payload[off];
	nal_type = nal_header & 0x1F;

	if (nal_type == 5)
		return "IDR";  /* IDR slice = I frame */

	if (nal_type == 1) {
		/* Non-IDR slice: parse slice_type (2nd ue(v) in slice header) */
		int bit_off = 0;
		int byte_off = off + 1;
		int leading = 0;
		int val, i;

		/* Skip first ue(v) = first_mb_in_slice */
		while (byte_off < payload_size && (payload[byte_off] & (0x80 >> bit_off)) == 0) {
			leading++;
			bit_off++;
			if (bit_off >= 8) { bit_off = 0; byte_off++; }
		}
		if (byte_off >= payload_size) return "non-IDR";
		bit_off++;
		if (bit_off >= 8) { bit_off = 0; byte_off++; }
		for (i = 0; i < leading && byte_off < payload_size; i++) {
			bit_off++;
			if (bit_off >= 8) { bit_off = 0; byte_off++; }
		}

		/* Read slice_type (2nd ue(v)) */
		leading = 0;
		while (byte_off < payload_size && (payload[byte_off] & (0x80 >> bit_off)) == 0) {
			leading++;
			bit_off++;
			if (bit_off >= 8) { bit_off = 0; byte_off++; }
		}
		if (byte_off >= payload_size) return "non-IDR";
		bit_off++;
		if (bit_off >= 8) { bit_off = 0; byte_off++; }
		val = (1 << leading) - 1;
		for (i = 0; i < leading && byte_off < payload_size; i++) {
			val |= ((payload[byte_off] >> (7 - bit_off)) & 1) << (leading - 1 - i);
			bit_off++;
			if (bit_off >= 8) { bit_off = 0; byte_off++; }
		}
		/* slice_type: 0,5=P 1,6=B 2,7=I 3,8=SP 4,9=SI */
		switch (val % 5) {
		case 0: return "P";
		case 1: return "B";
		case 2: return "I";
		case 3: return "SP";
		case 4: return "SI";
		default: return "non-IDR";
		}
	}

	return "other";
}
#endif

static int process_video_frame(void **vdec_handle, struct sink_runtime_state *runtime,
			       const hsvc_hnd_data_header_t *header, uint8_t *payload,
			       int payload_size)
{
	int is_h264 = (header->flags & HSVC_HND_DATA_TYPE_H264) != 0;
	int has_idr = is_h264 ? h264_payload_has_nal_type(payload, payload_size, 5) : 0;
	int allow_reorder = runtime->transport_mode != HSVC_HND_HDMI_TRANSPORT_KCP;
	int broadcast_h264 = runtime->udp_broadcast_mode && is_h264;
	uint64_t now_ms = sink_get_time_ms();

	sink_video_sync_worker_decoder_handle(vdec_handle);

	if (is_h264) {
		int res_w, res_h;
	if (has_idr)
#ifdef DEBUG_VIDEO
		// printf("I: %dKB\n", payload_size / 1024);
		if (hsvc_hdmi_net_display_debug_mask_get() & HSVC_HDMI_NET_DISPLAY_DEBUG_H264_ENC)
		{
			static int frame_cnt = 0;
			const char *frame_type;

			get_decode_resolution(header, &res_w, &res_h);
			frame_type = get_h264_frame_type(payload, payload_size);
			printf("[hsvc]video frame: type=%-8s | has_idr=%d | epoch=0x%08x | idx=%-10u | resolution=%4dx%-4d | payload=%6d KB | pts=%12ld\r\n",
			       frame_type, has_idr ? 1 : 0,
			       (unsigned int)header->stream_epoch,
			       (unsigned int)header->frame_index,
			       res_w, res_h, payload_size / 1024, (long)header->pts);
			if (frame_cnt == 0 || (frame_cnt % 300 == 0)) {
				printf("[hsvc]video recv : type=%-8s | has_idr=%d | epoch=0x%08x | idx=%-10u | resolution=%4dx%-4d | payload=%6d KB | pts=%12ld\r\n",
				       frame_type, has_idr ? 1 : 0,
				       (unsigned int)header->stream_epoch,
				       (unsigned int)header->frame_index,
				       res_w, res_h, payload_size / 1024, (long)header->pts);
			}
			frame_cnt++;
		}
#else
		(void)res_w;
		(void)res_h;
#endif

		if (payload_size >= 3) {
			int is_h264 = (payload[0] == 0x00 && payload[1] == 0x00 && payload[2] == 0x01) ||
				(payload_size >= 4 && payload[0] == 0x00 && payload[1] == 0x00 &&
				 payload[2] == 0x00 && payload[3] == 0x01);
			if (!is_h264) {
				D_PRINT("Warning: received data does NOT start with H264 NALU start code! First bytes: %02x %02x %02x %02x, size: %d\n",
					payload[0], payload[1], payload[2], payload_size >= 4 ? payload[3] : 0, payload_size);
			}
		} else if (payload_size > 0) {
			D_PRINT("Warning: payload size too small (%d) to check H264 NALU start code (need >= 3)\n", payload_size);
		} else {
			D_PRINT("Warning: invalid payload size (%d)\n", payload_size);
		}
#ifdef DUMP_VIDEO_TO_FILE
		{
			static FILE *fp = NULL;
			if (fp == NULL)
				fp = fopen("/media/sda1/video.h264", "wb");
			if (fp != NULL) {
				fwrite(payload, payload_size, 1, fp);
				fflush(fp);
			}
		}
#endif
	}

	if (!is_h264)
		return sink_video_decode_ready_frame(vdec_handle, runtime, header, payload, payload_size);

	if (is_h264 && (!runtime->video.has_stream_epoch ||
	    runtime->video.stream_epoch != header->stream_epoch)) {
		if (!has_idr && !broadcast_h264) {
			if (sink_debug_enabled(HSVC_HDMI_NET_DISPLAY_DEBUG_NETWORK |
					       HSVC_HDMI_NET_DISPLAY_DEBUG_H264_ENC)) {
				printf("[stream][sink] ignore epoch switch without idr: current=0x%08x incoming=0x%08x idx=%u\n",
				       (unsigned int)runtime->video.stream_epoch,
				       (unsigned int)header->stream_epoch,
				       (unsigned int)header->frame_index);
			}
			if (runtime->video.ctrl && runtime->video.ctrl->enabled) {
				sink_video_ctrl_request_idr_from_source(runtime,
							HSVC_HND_VIDEO_CTRL_REASON_SINK_RESTART, 0);
			}
			return 0;
		}
		sink_video_on_new_stream_epoch(runtime, header->stream_epoch);
	}

	/* Sink restart / mid-GOP join: block decode until recovery point arrives. */
	if (!broadcast_h264 && !runtime->video.h264_seen_idr && !has_idr) {
		if (!runtime->video.wait_idr)
			runtime->video.wait_idr_since_ms = now_ms;
		runtime->video.wait_idr = true;
		runtime->video.flush_flag = 1;
		if (runtime->video.ctrl && runtime->video.ctrl->enabled) {
			sink_video_ctrl_request_idr_from_source(runtime,
								HSVC_HND_VIDEO_CTRL_REASON_SINK_RESTART, 0);
		}
	}

	if (has_idr)
		runtime->video.h264_seen_idr = true;

	if (broadcast_h264) {
		if (runtime->video.wait_idr && !has_idr) {
			static unsigned int s_broadcast_wait_decode_cnt = 0;

			s_broadcast_wait_decode_cnt++;
			if (s_broadcast_wait_decode_cnt <= 5 || (s_broadcast_wait_decode_cnt % 60) == 0) {
				printf("[h264_ctrl][sink] broadcast decode non-idr while waiting, epoch=0x%08x idx=%u count=%u pts=%ld last_drop_total=%u\n",
				       (unsigned int)header->stream_epoch,
				       (unsigned int)header->frame_index,
				       s_broadcast_wait_decode_cnt, (long)header->pts,
				       (unsigned int)runtime->video.last_udp_drop_total);
			}
			runtime->video.wait_idr = false;
			runtime->video.wait_idr_since_ms = 0;
		}
		if (runtime->video.flush_flag && *vdec_handle && has_idr) {
			if (!runtime->udp_broadcast_mode)
				hsvc_hnd_video_decoder_flush(*vdec_handle);
			runtime->video.flush_flag = 0;
		}
		if (sink_video_decode_ready_frame(vdec_handle, runtime, header, payload, payload_size) != 0)
			return -1;
		if (has_idr) {
			sink_video_ctrl_on_idr_recovered(runtime, header);
			sink_video_reorder_reset_state(&runtime->video);
			runtime->video.has_expected_frame_index = false;
		} else {
			runtime->video.expected_frame_index = header->frame_index + 1;
			runtime->video.has_expected_frame_index = true;
		}
		return 0;
	}

	if (runtime->video.wait_idr) {
		if (!has_idr) {
			if (runtime->video.ctrl && runtime->video.ctrl->enabled) {
				/* If IDR has not arrived within the escalation window,
				 * switch from SINK_RESTART to UDP_DROP so the source
				 * also reduces bitrate.  A large IDR will not get
				 * through a congested link without first lowering the
				 * bitrate, causing an infinite wait_idr deadlock. */
				uint32_t idr_req_reason = HSVC_HND_VIDEO_CTRL_REASON_SINK_RESTART;

				if (runtime->video.wait_idr_since_ms &&
				    now_ms - runtime->video.wait_idr_since_ms >= H264_WAIT_IDR_ESCALATE_MS)
					idr_req_reason = HSVC_HND_VIDEO_CTRL_REASON_UDP_DROP;
				sink_video_ctrl_request_idr_from_source(runtime, idr_req_reason, 0);
			}
			return 0;
		}
		sink_video_reorder_reset_state(&runtime->video);
		/* After IDR, the encoder pipeline naturally skips ~15 frames before
		 * producing the first reference P-frame.  Pre-setting expected to
		 * IDR+1 would treat that pipeline gap as packet loss and trigger an
		 * unnecessary congestion/IDR-request cycle.  Let the next arriving
		 * frame establish the new baseline instead. */
		runtime->video.has_expected_frame_index = false;
		if (runtime->video.flush_flag && *vdec_handle) {
			if (!runtime->udp_broadcast_mode)
				hsvc_hnd_video_decoder_flush(*vdec_handle);
			runtime->video.flush_flag = 0;
			if (!runtime->udp_broadcast_mode &&
			    sink_debug_enabled(HSVC_HDMI_NET_DISPLAY_DEBUG_NETWORK |
					       HSVC_HDMI_NET_DISPLAY_DEBUG_H264_ENC)) {
				printf("[h264_ctrl][sink] flush decoder before recovered idr idx=%u pts=%ld\n",
				       (unsigned int)header->frame_index, (long)header->pts);
			}
		}
		sink_video_ctrl_on_idr_recovered(runtime, header);
		return sink_video_decode_ready_frame(vdec_handle, runtime, header, payload, payload_size);
	}

	if (allow_reorder && sink_video_reorder_has_expired_gap(&runtime->video, now_ms)) {
		printf("reorder gap timeout, skip missing0x%08x expected=%u incoming=%u\n",
		       (unsigned int)header->stream_epoch,
		       (unsigned int)runtime->video.expected_frame_index,
		       (unsigned int)header->frame_index
		       );
		sink_video_request_for_broken_ref_chain(runtime,
							HSVC_HND_VIDEO_CTRL_REASON_UDP_DROP,
							runtime->video.last_udp_drop_total);
		return 0;
	}

	if (!runtime->video.has_expected_frame_index) {
		runtime->video.expected_frame_index = header->frame_index;
		runtime->video.has_expected_frame_index = true;
	}

	if (header->frame_index < runtime->video.expected_frame_index) {
		uint64_t now_ms_local = sink_get_time_ms();

		runtime->video.old_frame_streak++;
		printf("[h264_ctrl][sink] drop duplicate/old frame epoch=0x%08x idx=%u expected=%u pts=%ld\n",
		       (unsigned int)header->stream_epoch,
		       (unsigned int)header->frame_index,
		       (unsigned int)runtime->video.expected_frame_index,
		       (long)header->pts);
		if (runtime->video.ctrl && runtime->video.ctrl->enabled &&
		    runtime->video.old_frame_streak >= 20 &&
		    (runtime->video.last_old_frame_idr_req_ms == 0 ||
		     now_ms_local - runtime->video.last_old_frame_idr_req_ms >= 3000ULL)) {
				printf("[h264_ctrl][sink] old-frame streak=%u, request IDR\n",
				       runtime->video.old_frame_streak);
				sink_video_ctrl_request_idr_from_source(runtime,
								HSVC_HND_VIDEO_CTRL_REASON_UDP_DROP,
								runtime->video.last_udp_drop_total);
				runtime->video.last_old_frame_idr_req_ms = now_ms_local;
		}
		return 0;
	}
	runtime->video.old_frame_streak = 0;

	if (has_idr && header->frame_index > runtime->video.expected_frame_index) {
		/* An IDR request intentionally gates/drops pre-IDR P-frames on the
		 * source side.  Treat the resulting sequence jump as a recovery point,
		 * not as KCP/UDP loss, otherwise every requested IDR immediately
		 * triggers another UDP_DROP feedback loop. */
		if (sink_debug_enabled(HSVC_HDMI_NET_DISPLAY_DEBUG_NETWORK |
				       HSVC_HDMI_NET_DISPLAY_DEBUG_H264_ENC)) {
			printf("[h264_ctrl][sink] accept idr gap epoch=0x%08x expected=%u incoming=%u pts=%ld\n",
			       (unsigned int)header->stream_epoch,
			       (unsigned int)runtime->video.expected_frame_index,
			       (unsigned int)header->frame_index,
			       (long)header->pts);
		}
		sink_video_reorder_reset_state(&runtime->video);
		runtime->video.expected_frame_index = header->frame_index;
		runtime->video.has_expected_frame_index = true;
	} else if (header->frame_index > runtime->video.expected_frame_index) {
		uint32_t gap = header->frame_index - runtime->video.expected_frame_index;

		if (!allow_reorder) {
			printf("[h264_ctrl][sink] kcp gap, skip missing frames epoch=0x%08x expected=%u incoming=%u gap=%u pts=%ld\n",
			       (unsigned int)header->stream_epoch,
			       (unsigned int)runtime->video.expected_frame_index,
			       (unsigned int)header->frame_index,
			       (unsigned int)gap,
			       (long)header->pts);
			sink_video_request_for_broken_ref_chain(runtime,
								HSVC_HND_VIDEO_CTRL_REASON_UDP_DROP,
								runtime->video.last_udp_drop_total);
			return 0;
		} else if (gap > H264_REORDER_WINDOW_FRAMES ||
		    sink_video_reorder_store(&runtime->video, header, payload, payload_size, now_ms) != 0) {
			printf("[h264_ctrl][sink] frame gap too large/store failed epoch=0x%08x expected=%u incoming=%u gap=%u pts=%ld, skip to incoming\n",
			       (unsigned int)header->stream_epoch,
			       (unsigned int)runtime->video.expected_frame_index,
			       (unsigned int)header->frame_index,
			       (unsigned int)gap,
			       (long)header->pts);
			sink_video_request_for_broken_ref_chain(runtime,
								HSVC_HND_VIDEO_CTRL_REASON_UDP_DROP,
								runtime->video.last_udp_drop_total);
			return 0;
		} else {
			if (sink_debug_enabled(HSVC_HDMI_NET_DISPLAY_DEBUG_NETWORK |
					       HSVC_HDMI_NET_DISPLAY_DEBUG_H264_ENC)) {
				printf("[v][sink] reorder store 0x%08x idx=%u expected=%u\n",
				       (unsigned int)header->stream_epoch,
				       (unsigned int)header->frame_index,
				       (unsigned int)runtime->video.expected_frame_index);
			}
			return 0;
		}
	}

	if (sink_video_decode_ready_frame(vdec_handle, runtime, header, payload, payload_size) != 0)
		return -1;

	if (has_idr) {
		/* After any IDR the encoder pipeline produces a ~15-frame gap before
		 * the first decodable P-frame.  Resetting expected here prevents that
		 * gap from being misidentified as packet loss and triggering a
		 * congestion/IDR-request cycle.  The reorder buffer is also cleared
		 * since pre-IDR frames cannot be decoded after a key-frame reset. */
		sink_video_ctrl_on_idr_recovered(runtime, header);
		sink_video_reorder_reset_state(&runtime->video);
		runtime->video.has_expected_frame_index = false;
		return 0;
	}

	runtime->video.expected_frame_index = header->frame_index + 1;

	while (runtime->video.has_expected_frame_index) {
		struct sink_video_reorder_slot *slot =
			sink_video_reorder_find(&runtime->video, runtime->video.expected_frame_index);

		if (!slot)
			break;
		printf("[h264_ctrl][sink] release reordered frame epoch=0x%08x idx=%u pts=%ld\n",
		       (unsigned int)slot->header.stream_epoch,
		       (unsigned int)slot->frame_index,
		       (long)slot->header.pts);
		if (sink_video_decode_ready_frame(vdec_handle, runtime, &slot->header,
						      slot->payload, (int)slot->payload_size) != 0) {
			sink_video_reorder_clear_slot(slot);
			return -1;
		}
		runtime->video.expected_frame_index = slot->frame_index + 1;
		sink_video_reorder_clear_slot(slot);
	}

	return 0;
}

static void *run_tcp_worker(struct sink_worker_ctx *worker)
{
	struct sink_channel_ctx *channel = worker->channel;
	uint8_t *buffer = NULL;
	int *client_sock = &worker->current_sock;
	hsvc_hnd_data_header_t header;
	void *decoder_handle = NULL;
	unsigned int tcp_recv_cnt = 0;

	printf("%s_data_thread\n", channel->name);
	if (*channel->sock < 0) {
		printf("%s_data_sock = %d\n", channel->name, *channel->sock);
		return NULL;
	}

	buffer = malloc(worker->buffer_size);
	if (!buffer) {
		printf("%s:%d, Not enough memory for %s buffer (%u bytes)\n",
		       __func__, __LINE__, channel->name, (unsigned int)worker->buffer_size);
		return NULL;
	}

	if (worker->init_decoder) {
		decoder_handle = worker->init_decoder(worker->runtime);
		if (!decoder_handle) {
			free(buffer);
			printf("%s", worker->init_error);
			return NULL;
		}
	}

	while (!*worker->stop) {
		printf("wait %s connect.\n", channel->name);

		*client_sock = hsvc_hnd_transport_tcp_accept(*channel->sock);
		printf("%s connect.\n", channel->name);
		if (*worker->stop)
			break;
		if (*client_sock >= 0)
			hsvc_hnd_transport_tcp_set_nodelay(*client_sock);
		if (*client_sock < 0 && errno == EAGAIN) {
			continue;
		} else if (*client_sock < 0) {
			printf("%s:%d, client_sock: %d, error: %s\n",
			       __func__, __LINE__, *client_sock, strerror(errno));
			if (reopen_channel_socket(channel, *worker->transport_mode) < 0) {
				printf("Create socket error\n");
				break;
			}
			continue;
		}

		while (!*worker->stop) {
			if (recv_tcp_frame(*client_sock, buffer, worker->buffer_size, &header) != 0) {
				if (*client_sock >= 0)
					close(*client_sock);
				*client_sock = -1;
				printf("%s:%d\n", __func__, __LINE__);
				break;
			}
			tcp_recv_cnt++;

#ifdef DEBUG_VIDEO_SEQ
			if (strcmp(channel->name, "video") == 0) {
				static uint32_t s_video_recv_seq = 0;
				printf("seq=%" PRIu32 "\n", s_video_recv_seq++);
			}
#endif

			if (strcmp(channel->name, "video") == 0)
				sink_log_video_recv_jitter(&header);

			if (worker->process_frame(&decoder_handle, worker->runtime,
						  &header, buffer, header.size) != 0) {
				printf("%s", worker->init_error);
				goto out;
			}
			if (strcmp(channel->name, "audio") == 0)
				sink_mark_audio_frame_received();
			else if (strcmp(channel->name, "video") == 0)
				sink_mark_video_frame_received();
		}
	}

out:
	if (*client_sock >= 0) {
		close(*client_sock);
		*client_sock = -1;
	}
	if (worker->destroy_decoder)
		worker->destroy_decoder(decoder_handle);
	free(buffer);
	return NULL;
}

static void *audio_data_thread(void *argv)
{
	struct sink_worker_ctx *worker = argv;

	return *worker->transport_mode == HSVC_HND_HDMI_TRANSPORT_TCP ?
		run_tcp_worker(worker) : run_udp_worker(worker);
}

static void *video_data_thread(void *argv)
{
	struct sink_worker_ctx *worker = argv;

	return *worker->transport_mode == HSVC_HND_HDMI_TRANSPORT_TCP ?
		run_tcp_worker(worker) : run_udp_worker(worker);
}

static void *sink_video_ctrl_thread(void *argv)
{
	struct sink_video_ctrl_state *ctrl = argv;
	uint8_t ctrl_rx_buf[sizeof(hsvc_hnd_video_ctrl_msg_t)];
	size_t ctrl_rx_len = 0;
	int ctrl_rx_sock = -1;

	while (!*ctrl->stop) {
		fd_set rfds;
		struct timeval tv;
		int ret;
		int client_sock;
		int cur_client;

		pthread_mutex_lock(&ctrl->mutex);
		cur_client = ctrl->client_sock;
		pthread_mutex_unlock(&ctrl->mutex);
		if (cur_client != ctrl_rx_sock) {
			ctrl_rx_sock = cur_client;
			ctrl_rx_len = 0;
		}

		if (cur_client >= 0) {
			/* Monitor the connected client socket for keepalive messages and
			 * disconnection.  A select() with short timeout lets us also check
			 * ctrl->stop promptly. */
			FD_ZERO(&rfds);
			FD_SET(cur_client, &rfds);
			tv.tv_sec  = HSVC_HND_H264_CTRL_ACCEPT_TIMEOUT_MS / 1000;
			tv.tv_usec = (HSVC_HND_H264_CTRL_ACCEPT_TIMEOUT_MS % 1000) * 1000;
			ret = select(cur_client + 1, &rfds, NULL, NULL, &tv);
			if (ret < 0) {
				if (errno == EINTR)
					continue;
				printf("[h264_ctrl][sink] ctrl client select failed sock=%d errno=%d, reconnecting\n",
				       cur_client, errno);
				pthread_mutex_lock(&ctrl->mutex);
				if (ctrl->client_sock == cur_client)
					sink_video_ctrl_close_client_locked(ctrl);
				pthread_mutex_unlock(&ctrl->mutex);
				continue;
			}
			if (ret > 0 && FD_ISSET(cur_client, &rfds)) {
				ssize_t n;

				/* Re-check under lock before recv to guard against
				 * concurrent close from sink_video_ctrl_send_locked. */
				pthread_mutex_lock(&ctrl->mutex);
				if (ctrl->client_sock != cur_client) {
					pthread_mutex_unlock(&ctrl->mutex);
					continue;
				}
				pthread_mutex_unlock(&ctrl->mutex);

				n = recv(cur_client, ctrl_rx_buf + ctrl_rx_len,
					 sizeof(ctrl_rx_buf) - ctrl_rx_len, 0);
				if (n <= 0) {
					printf("[h264_ctrl][sink] source ctrl disconnected\n");
					pthread_mutex_lock(&ctrl->mutex);
					if (ctrl->client_sock == cur_client)
						sink_video_ctrl_close_client_locked(ctrl);
					pthread_mutex_unlock(&ctrl->mutex);
					ctrl_rx_len = 0;
				} else {
					ctrl_rx_len += (size_t)n;
					if (ctrl_rx_len == sizeof(ctrl_rx_buf)) {
						hsvc_hnd_video_ctrl_msg_t ka;

						memcpy(&ka, ctrl_rx_buf, sizeof(ka));
						if (ka.magic == HSVC_HND_VIDEO_CTRL_MAGIC &&
						    ka.version == HSVC_HND_VIDEO_CTRL_VERSION) {
							if (ka.msg_type == HSVC_HND_VIDEO_CTRL_MSG_KEEPALIVE) {
								pthread_mutex_lock(&ctrl->mutex);
								if (ctrl->client_sock == cur_client)
									sink_video_ctrl_send_locked(ctrl,
												    HSVC_HND_VIDEO_CTRL_MSG_KEEPALIVE_ACK,
												    0, 0, 0);
								pthread_mutex_unlock(&ctrl->mutex);
							} else if (ka.msg_type ==
								   HSVC_HND_VIDEO_CTRL_MSG_DISPLAY_ONOFF) {
								bool on = ka.metric0 != 0;

								printf("[video_ctrl][sink] recv DISPLAY_ONOFF on=%d\n",
								       on ? 1 : 0);
								if (ctrl->runtime) {
									if (on)
										sink_video_on_display_on(ctrl->runtime);
									else
										sink_video_on_display_off(ctrl->runtime);
								}
							}
						}
						ctrl_rx_len = 0;
					}
				}
			}
			continue;
		}

		if (ctrl->listen_sock < 0) {
			ctrl->listen_sock = create_video_ctrl_socket();
			if (ctrl->listen_sock < 0) {
				usleep(HSVC_HND_H264_CTRL_RECONNECT_DELAY_US);
				continue;
			}
			ctrl->enabled = true;
			printf("[h264_ctrl][sink] ctrl listen socket recreated sock=%d\n",
			       ctrl->listen_sock);
		}

		FD_ZERO(&rfds);
		FD_SET(ctrl->listen_sock, &rfds);
		tv.tv_sec = HSVC_HND_H264_CTRL_ACCEPT_TIMEOUT_MS / 1000;
		tv.tv_usec = (HSVC_HND_H264_CTRL_ACCEPT_TIMEOUT_MS % 1000) * 1000;
		ret = select(ctrl->listen_sock + 1, &rfds, NULL, NULL, &tv);
		if (ret < 0) {
			if (errno == EINTR)
				continue;
			if (*ctrl->stop)
				break;
			printf("[h264_ctrl][sink] ctrl listen select failed sock=%d errno=%d, recreating\n",
			       ctrl->listen_sock, errno);
			close(ctrl->listen_sock);
			ctrl->listen_sock = -1;
			ctrl->enabled = false;
			continue;
		}
		if (ret == 0)
			continue;

		client_sock = hsvc_hnd_transport_tcp_accept(ctrl->listen_sock);
		if (client_sock < 0)
			continue;

		hsvc_hnd_transport_tcp_set_nodelay(client_sock);
		pthread_mutex_lock(&ctrl->mutex);
		{
			bool reconnect = ctrl->source_ctrl_lost || ctrl->client_sock >= 0;

			sink_video_ctrl_close_client_locked(ctrl);
			ctrl->client_sock = client_sock;
			ctrl->peer_addr_len = sizeof(ctrl->peer_addr);
			ctrl->peer_valid = (getpeername(client_sock,
							(struct sockaddr *)&ctrl->peer_addr,
							&ctrl->peer_addr_len) == 0);
			ctrl->had_ctrl_client = true;
			ctrl->source_ctrl_lost = false;
			if (reconnect && ctrl->runtime)
				sink_video_on_source_ctrl_reconnected(ctrl->runtime);
			if (ctrl->pending_idr_request) {
				uint32_t pr = ctrl->pending_reason;
				uint32_t pm = ctrl->pending_metric0;

				ctrl->last_congestion_ms = 0;
				if (sink_video_ctrl_send_locked(ctrl, HSVC_HND_VIDEO_CTRL_MSG_CONGESTION,
								pr, pm, 0) == 0) {
					ctrl->pending_idr_request = false;
					printf("[v][sink] IDR req %s (deferred)\n",
					       sink_ctrl_reason_name(pr));
				} else {
					printf("[v][sink] IDR req fail %s (deferred)\n",
					       sink_ctrl_reason_name(pr));
				}
			}
		}
		pthread_mutex_unlock(&ctrl->mutex);
		printf("[h264_ctrl][sink] source ctrl connected\n");
	}

	return NULL;
}

static void *run_udp_worker(struct sink_worker_ctx *worker)
{
	struct sink_channel_ctx *channel = worker->channel;
	uint8_t *buffer = NULL;
	int client_sock = *channel->sock;
	int is_kcp = *worker->transport_mode == HSVC_HND_HDMI_TRANSPORT_KCP;
	hsvc_hnd_data_header_t *header = NULL;
	uint8_t *payload = NULL;
	int payload_size = 0;
	void *decoder_handle = NULL;
	hsvc_hnd_transport_kcp_ctx_t *kcp_ctx = NULL;
	hsvc_hnd_transport_kcp_stats_t kcp_stats;
	struct sockaddr_storage kcp_peer_addr;
	socklen_t kcp_peer_addr_len = 0;
	unsigned int kcp_timeout_streak = 0;
	uint64_t kcp_state_last_log_ms = 0;

	D_PRINT("%s_data_thread\n", channel->name);
	if (*channel->sock < 0) {
		printf("%s_data_sock = %d\n", channel->name, *channel->sock);
		return NULL;
	}

	buffer = malloc(worker->buffer_size);
	if (!buffer) {
		printf("%s:%d, Not enough memory for %s buffer (%u bytes)\n",
		       __func__, __LINE__, channel->name, (unsigned int)worker->buffer_size);
		return NULL;
	}

	if (worker->init_decoder) {
		decoder_handle = worker->init_decoder(worker->runtime);
		if (!decoder_handle) {
			free(buffer);
			printf("%s", worker->init_error);
			return NULL;
		}
	}

	while (!*worker->stop) {
		D_PRINT("wait %s connect.\n", channel->name);

		if ((client_sock < 0) &&
		    (client_sock = reopen_channel_socket(channel,
						     *worker->transport_mode)) < 0) {
			printf("Create socket error\n");
			break;
		}
		if (is_kcp && !kcp_ctx) {
			hsvc_hnd_transport_kcp_tune_t kcp_tune;
			hsvc_hnd_transport_kcp_channel_t kcp_channel_type;
			uint32_t kcp_epoch = 0;

			memset(&kcp_stats, 0, sizeof(kcp_stats));
			kcp_peer_addr_len = 0;
			pthread_mutex_lock(&sink_app.video_ctrl.mutex);
			if (sink_video_ctrl_get_data_peer_locked(&sink_app.video_ctrl,
								 channel->port,
								 &kcp_peer_addr,
								 &kcp_peer_addr_len) != 0) {
				kcp_peer_addr_len = 0;
			}
			pthread_mutex_unlock(&sink_app.video_ctrl.mutex);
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
				kcp_epoch = worker->runtime->audio.has_stream_epoch ?
					    worker->runtime->audio.stream_epoch : 0;
			} else {
				kcp_tune.snd_wnd = 1024;
				kcp_tune.rcv_wnd = 1024;
				kcp_tune.soft_limit = 600;
				kcp_tune.hard_limit = 900;
				kcp_channel_type = HSVC_HND_TRANSPORT_KCP_CHANNEL_VIDEO;
				kcp_epoch = worker->runtime->video.has_stream_epoch ?
					    worker->runtime->video.stream_epoch : 0;
			}
			kcp_ctx = hsvc_hnd_transport_kcp_open_ex(client_sock,
								 (uint32_t)channel->port,
								 kcp_peer_addr_len > 0 ?
								 (const struct sockaddr *)&kcp_peer_addr : NULL,
								 kcp_peer_addr_len,
								 &kcp_tune,
								 kcp_channel_type,
								 kcp_epoch);
			if (!kcp_ctx) {
				printf("[%s][sink] kcp_open_failed sock=%d port=%u errno=%d\n",
				       channel->name, client_sock, (unsigned int)channel->port, errno);
				close(client_sock);
				client_sock = -1;
				continue;
			}
			printf("[%s][sink] kcp_open_ok sock=%d port=%u peer_locked=%d\n",
			       channel->name, client_sock, (unsigned int)channel->port,
			       kcp_peer_addr_len > 0 ? 1 : 0);
		}

		while (!*worker->stop) {
			int recv_ret;
			if (is_kcp) {
				recv_ret = recv_kcp_frame(kcp_ctx, worker->runtime, channel->name,
							  buffer, worker->buffer_size,
							  &header, &payload, &payload_size,
							  &kcp_stats);
				worker->udp_stats.timeout_cnt = kcp_stats.timeout_cnt;
				worker->udp_stats.recv_cnt = kcp_stats.recv_cnt;
#if HSVC_HND_KCP_STATE_LOG_ENABLE
				if (strcmp(channel->name, "video") == 0) {
					uint64_t now_ms = sink_get_time_ms();

					if (kcp_state_last_log_ms == 0 ||
					    now_ms - kcp_state_last_log_ms >= HSVC_HND_KCP_STATE_LOG_INTERVAL_MS) {
						kcp_state_last_log_ms = now_ms;
						printf("[kcp][video][sink] state: recv=%u timeout=%u retrans=%u waitsnd=%u rtt=%u sock=%d\n",
						       kcp_stats.recv_cnt,
						       kcp_stats.timeout_cnt,
						       kcp_stats.retrans_cnt,
						       kcp_stats.waitsnd,
						       kcp_stats.last_rtt,
						       client_sock);
					}
				}
#endif
				if (strcmp(channel->name, "video") == 0 &&
				    sink_debug_enabled(HSVC_HDMI_NET_DISPLAY_DEBUG_NETWORK) &&
				    (kcp_stats.recv_cnt <= 3 || (kcp_stats.recv_cnt % 500) == 0)) {
					printf("[video][sink] kcp recv=%u timeout=%u retrans=%u waitsnd=%u rtt=%u\n",
					       kcp_stats.recv_cnt, kcp_stats.timeout_cnt,
					       kcp_stats.retrans_cnt, kcp_stats.waitsnd,
					       kcp_stats.last_rtt);
				}
			} else {
				recv_ret = recv_udp_frame(client_sock, buffer, worker->buffer_size,
							  &header, &payload, &payload_size,
							  &worker->udp_stats);
			}
			if (strcmp(channel->name, "audio") == 0 &&
			    sink_debug_enabled(HSVC_HDMI_NET_DISPLAY_DEBUG_AUDIO)) {
				if (worker->udp_stats.timeout_cnt != worker->last_timeout_cnt) {
					unsigned int delta = worker->udp_stats.timeout_cnt - worker->last_timeout_cnt;

					worker->last_timeout_cnt = worker->udp_stats.timeout_cnt;
					printf("[audio][sink] udp timeout +%u (total=%u)\n",
					       delta, worker->udp_stats.timeout_cnt);
				}
				if (worker->udp_stats.drop_incomplete_cnt != worker->last_drop_incomplete_cnt) {
					unsigned int delta = worker->udp_stats.drop_incomplete_cnt - worker->last_drop_incomplete_cnt;

					worker->last_drop_incomplete_cnt = worker->udp_stats.drop_incomplete_cnt;
					printf("[audio][sink] udp drop incomplete +%u (total=%u)\n",
					       delta, worker->udp_stats.drop_incomplete_cnt);
				}
				if (worker->udp_stats.recv_cnt != worker->last_recv_cnt &&
				    (worker->udp_stats.recv_cnt <= 3 || (worker->udp_stats.recv_cnt % 500) == 0)) {
					worker->last_recv_cnt = worker->udp_stats.recv_cnt;
					printf("[audio][sink] udp recv ok total=%u\n",
					       worker->udp_stats.recv_cnt);
				}
			}
			if (strcmp(channel->name, "video") == 0 &&
			    worker->udp_stats.drop_incomplete_cnt != worker->last_drop_incomplete_cnt) {
				unsigned int prev_drop = worker->last_drop_incomplete_cnt;
				unsigned int delta = worker->udp_stats.drop_incomplete_cnt - prev_drop;

				worker->last_drop_incomplete_cnt = worker->udp_stats.drop_incomplete_cnt;
				worker->runtime->video.last_udp_drop_total = worker->udp_stats.drop_incomplete_cnt;
				if (sink_debug_enabled(HSVC_HDMI_NET_DISPLAY_DEBUG_NETWORK |
						       HSVC_HDMI_NET_DISPLAY_DEBUG_H264_ENC)) {
					printf("[h264_ctrl][sink] udp drop update: +%u total=%u recv_ok=%u timeout=%u\n",
					       delta,
					       (unsigned int)worker->udp_stats.drop_incomplete_cnt,
					       (unsigned int)worker->udp_stats.recv_cnt,
					       (unsigned int)worker->udp_stats.timeout_cnt);
				}
				if (worker->runtime->video.video_type == VIDENC_TYPE_H264 ||
				    worker->runtime->video.h264_seen_idr) {
					sink_video_request_for_broken_ref_chain(worker->runtime,
										HSVC_HND_VIDEO_CTRL_REASON_UDP_DROP,
										worker->udp_stats.drop_incomplete_cnt);
				} else {
					sink_video_ctrl_notify_congestion(worker->runtime,
									  HSVC_HND_VIDEO_CTRL_REASON_UDP_DROP,
									  worker->udp_stats.drop_incomplete_cnt);
				}
			}
			if (recv_ret == HSVC_HND_TRANSPORT_UDP_TIMEOUT) {
				/* Normal: source hasn't sent yet or brief gap.
				 * Keep the socket open and wait. */
				if (is_kcp && strcmp(channel->name, "video") == 0 &&
				    worker->runtime->video.wait_idr &&
				    worker->runtime->video.ctrl &&
				    worker->runtime->video.ctrl->enabled) {
					uint64_t now_ms = sink_get_time_ms();
					uint32_t idr_req_reason = HSVC_HND_VIDEO_CTRL_REASON_SINK_RESTART;

					if (worker->runtime->video.wait_idr_since_ms &&
					    now_ms - worker->runtime->video.wait_idr_since_ms >= H264_WAIT_IDR_ESCALATE_MS)
						idr_req_reason = HSVC_HND_VIDEO_CTRL_REASON_UDP_DROP;
					/* During video blackout, no frame callback is triggered.
					 * Retry IDR request from timeout path as well. */
					sink_video_ctrl_request_idr_from_source(worker->runtime, idr_req_reason,
											worker->udp_stats.drop_incomplete_cnt);
				}
				if (is_kcp && kcp_ctx) {
					unsigned int reopen_timeout_streak = (strcmp(channel->name, "audio") == 0) ?
						8U : KCP_REOPEN_TIMEOUT_STREAK;

					kcp_timeout_streak++;
					if (kcp_stats.recv_cnt > 0 &&
					    kcp_timeout_streak >= reopen_timeout_streak) {
						printf("[%s][sink] reopen kcp after %u recv timeouts sock=%d recv=%u retrans=%u waitsnd=%u rtt=%u\n",
						       channel->name, kcp_timeout_streak, client_sock,
						       kcp_stats.recv_cnt, kcp_stats.retrans_cnt,
						       kcp_stats.waitsnd, kcp_stats.last_rtt);
						if (strcmp(channel->name, "video") == 0)
							sink_video_on_transport_reset(worker->runtime,
										    HSVC_HND_VIDEO_CTRL_REASON_UDP_DROP,
										    kcp_stats.timeout_cnt);
						if (strcmp(channel->name, "audio") == 0) {
							worker->runtime->audio.has_stream_epoch = false;
							worker->runtime->audio.has_expected_frame_index = false;
							worker->runtime->audio.bad_header_streak = 0;
						}
						hsvc_hnd_transport_kcp_close(&kcp_ctx);
						kcp_timeout_streak = 0;
						break;
					}
				}
				continue;
			}
			kcp_timeout_streak = 0;
			if (is_kcp && recv_ret == HSVC_HND_TRANSPORT_KCP_ERROR &&
			    (errno == EAGAIN || errno == EWOULDBLOCK || errno == ETIMEDOUT)) {
				/* KCP read side can report transient would-block/timeout.
				 * Keep current KCP session to avoid needless reopen storms. */
				continue;
			}
			if (recv_ret != HSVC_HND_TRANSPORT_UDP_OK) {
				if (is_kcp) {
					printf("[%s][sink] kcp_recv_error sock=%d errno=%d timeout=%u recv=%u retrans=%u waitsnd=%u rtt=%u\n",
					       channel->name, client_sock, errno,
					       kcp_stats.timeout_cnt, kcp_stats.recv_cnt,
					       kcp_stats.retrans_cnt, kcp_stats.waitsnd, kcp_stats.last_rtt);
					if (strcmp(channel->name, "video") == 0)
						sink_video_on_transport_reset(worker->runtime,
									    HSVC_HND_VIDEO_CTRL_REASON_UDP_DROP,
									    kcp_stats.recv_cnt);
				}
				/* Real socket error: reopen. */
				if (!is_kcp)
					hsvc_hnd_transport_udp_reassembly_cleanup(client_sock);
				if (is_kcp && strcmp(channel->name, "audio") == 0) {
					worker->runtime->audio.has_stream_epoch = false;
					worker->runtime->audio.has_expected_frame_index = false;
					worker->runtime->audio.bad_header_streak = 0;
				}
				hsvc_hnd_transport_kcp_close(&kcp_ctx);
				close(client_sock);
				client_sock = -1;
				break;
			}
			/* recv-ok progress logs removed to reduce long-run log noise. */

#ifdef DEBUG_VIDEO_SEQ
			if (strcmp(channel->name, "video") == 0) {
				static uint32_t s_video_recv_seq = 0;
				printf("seq=%" PRIu32 "\n", s_video_recv_seq++);
			}
#endif

			if (strcmp(channel->name, "video") == 0)
				sink_log_video_recv_jitter(header);

			if (worker->process_frame(&decoder_handle, worker->runtime,
						  header, payload, payload_size) != 0) {
				printf("%s", worker->init_error);
				goto out;
			}
			if (strcmp(channel->name, "audio") == 0)
				sink_mark_audio_frame_received();
			else if (strcmp(channel->name, "video") == 0)
				sink_mark_video_frame_received();
		}
	}

out:
	if (client_sock >= 0) {
		if (!is_kcp)
			hsvc_hnd_transport_udp_reassembly_cleanup(client_sock);
		if (is_kcp && strcmp(channel->name, "audio") == 0) {
			worker->runtime->audio.has_stream_epoch = false;
			worker->runtime->audio.has_expected_frame_index = false;
			worker->runtime->audio.bad_header_streak = 0;
		}
		hsvc_hnd_transport_kcp_close(&kcp_ctx);
		close(client_sock);
	}
	if (worker->destroy_decoder)
		worker->destroy_decoder(decoder_handle);
	free(buffer);
	return NULL;
}

/*
 * Four network ports: two audio, two video
 * Audio: 7001 control, 7002 data
 * Video: 7003 control, 7004 data
 * Data channel uses TCP or UDP depending on startup parameters.
 */
int hsvc_hdmi_net_display_sink_start(const HsvcHdmiNetDisplaySinkStartReq *req)
{
	struct sink_app_ctx *app = &sink_app;

	if (app->running) {
		printf("display_sink is already running\n");
		return -1;
	}

	sink_prepare_app(app);

	if (req != NULL) {
		switch (req->transportMode) {
		case HSVC_HDMI_NET_DISPLAY_TRANSPORT_TCP:
			app->transport_mode = HSVC_HND_HDMI_TRANSPORT_TCP;
			break;
		case HSVC_HDMI_NET_DISPLAY_TRANSPORT_KCP:
			app->transport_mode = HSVC_HND_HDMI_TRANSPORT_KCP;
			break;
		case HSVC_HDMI_NET_DISPLAY_TRANSPORT_UDP:
		default:
			app->transport_mode = HSVC_HND_HDMI_TRANSPORT_UDP;
			break;
		}
		app->udp_broadcast_mode =
			req->broadcastMode && req->transportMode == HSVC_HDMI_NET_DISPLAY_TRANSPORT_UDP;
		if (req->broadcastMode && req->transportMode != HSVC_HDMI_NET_DISPLAY_TRANSPORT_UDP)
			printf("[sink] broadcastMode ignored for non-UDP transport=%d\n", req->transportMode);
	}
	app->runtime.transport_mode = app->transport_mode;
	app->runtime.udp_broadcast_mode = app->udp_broadcast_mode;

	signal(SIGPIPE, SIG_IGN);
	printf("sizeof(hsvc_hnd_data_header_t): %lu\n", sizeof(hsvc_hnd_data_header_t));
	printf("transport mode %s\n", transport_mode_name(app->transport_mode));
	printf("udp broadcast mode %d\n", app->udp_broadcast_mode ? 1 : 0);

	if (sink_start_video_ctrl_worker(app) != 0) {
		sink_cleanup(app);
		return -1;
	}

	if (sink_create_data_sockets(app) != 0) {
		sink_cleanup(app);
		return -1;
	}

	if (sink_start_workers(app) != 0) {
		sink_cleanup(app);
		return -1;
	}

	pthread_mutex_lock(&app->connection_mutex);
	app->last_video_frame_ms = 0;
	app->last_audio_frame_ms = 0;
	app->audio_only_since_ms = 0;
	app->running = true;
	pthread_mutex_unlock(&app->connection_mutex);

#ifndef __HCRTOS__
	while (1) {
		usleep(1000*1000);
	}
#endif

	return 0;
}

int hsvc_hdmi_net_display_sink_stop(void)
{
	if (!sink_is_running()) {
		printf("display_sink is not running\n");
		return 0;
	}
	sink_cleanup(&sink_app);
	printf("display_sink stopped\n");
	return 0;
}

bool hsvc_hdmi_net_display_sink_is_connected(void)
{
	uint64_t last_video_frame_ms;
	bool running;

	pthread_mutex_lock(&sink_app.connection_mutex);
	last_video_frame_ms = sink_app.last_video_frame_ms;
	running = sink_app.running;
	pthread_mutex_unlock(&sink_app.connection_mutex);

	if (!running || last_video_frame_ms == 0)
		return false;

	return sink_get_time_ms() - last_video_frame_ms <= SINK_CONNECTED_TIMEOUT_MS;
}

bool hsvc_hdmi_net_display_sink_is_audio_only_no_video(void)
{
	uint64_t last_audio_frame_ms;
	uint64_t last_video_frame_ms;
	uint64_t audio_only_since_ms;
	uint64_t now_ms;
	bool running;

	pthread_mutex_lock(&sink_app.connection_mutex);
	last_audio_frame_ms = sink_app.last_audio_frame_ms;
	last_video_frame_ms = sink_app.last_video_frame_ms;
	audio_only_since_ms = sink_app.audio_only_since_ms;
	running = sink_app.running;
	pthread_mutex_unlock(&sink_app.connection_mutex);

	if (!running || last_audio_frame_ms == 0)
		return false;

	now_ms = sink_get_time_ms();
	if (now_ms - last_audio_frame_ms > SINK_AUDIO_ACTIVE_TIMEOUT_MS)
		return false;

	if (last_video_frame_ms != 0) {
		if (now_ms - last_video_frame_ms <= SINK_AUDIO_ONLY_NO_VIDEO_TIMEOUT_MS)
			return false;
		audio_only_since_ms = last_video_frame_ms;
	}

	if (audio_only_since_ms == 0)
		return false;

	return now_ms - audio_only_since_ms > SINK_AUDIO_ONLY_NO_VIDEO_TIMEOUT_MS;
}

int hsvc_hdmi_net_display_sink_set_viddec_show_mosaic_on_err(int enable)
{
	void *h;
	int on = enable ? 1 : 0;
	int ret = 0;

	if (!sink_app.running) {
		printf("%s: sink not running\n", __func__);
		return -1;
	}
	sink_app.runtime.video.show_mosaic_on_err = on;

	pthread_mutex_lock(&sink_app.video_dec_iface_mutex);
	h = sink_app.video_dec_handle;
	if (h)
		ret = hsvc_hnd_video_decoder_set_show_mosaic_on_err(h, on) == 0 ? 0 : -1;
	pthread_mutex_unlock(&sink_app.video_dec_iface_mutex);
	/* No active decoder yet: preference is stored; reset_video_decoder() applies it later. */
	return ret;
}
