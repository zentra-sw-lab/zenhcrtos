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
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>

/* Project headers */
#include "common.h"
#include "frame_cache.h"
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
#include <crc32.h>

#ifdef __HCRTOS__
#include <kernel/module.h>
#include <kernel/lib/console.h>
#endif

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
#define DATA_BUFFER_SIZE        (1024 * 1024 * 4)
#define CTRL_BUFFER_SIZE        (64 * 1024)
#define FRAME_SIZE_MAX          (11 * 1024 * 1024 / 30)

/* --------------------------------------------------------------------------- *
 * Global state
 * --------------------------------------------------------------------------- */
struct source_runtime_state;
static uint32_t get_sample_rate(struct source_runtime_state *runtime);

#ifndef __HCRTOS__
static int read_data(int fd, uint8_t *buf, int size, const bool *stop_flag);
#else
static int read_data(struct kshm_info *hdl, uint8_t *buf, int size, const bool *stop_flag);
#endif

#ifdef __HCRTOS__
static int kshm_read_ext(kshm_handle_t hdl, void *buf, size_t size);
#endif

/*#define AIRPLAY_FRAME_RATE*/
#ifdef AIRPLAY_FRAME_RATE
struct frame_rate {
	char *name;
	double frame_cnts;
	int max_frame_cnts;
	double duration;
	double start_time;
	double size;
};

static struct frame_rate video_frame_rate = {
	.name = "video",
	.max_frame_cnts = 30*2,
	.duration = 1.0,
	.size = 0,
};
static struct frame_rate audio_frame_rate = {
	.name = "audio",
	.max_frame_cnts = 44100*2,
	.duration = 1.0,
	.size = 0,
};


void print_frame_rate(struct frame_rate *rate, double count, int size)
{
	struct timeval tv;
	double duration;
	if(rate->start_time == 0) {
		gettimeofday(&tv, NULL);
		rate->start_time = tv.tv_sec + tv.tv_usec/1000000.0;
		rate->frame_cnts = count;
		return;
	}
	rate->frame_cnts += count;
	rate->size += size;
	double cur_time;
	gettimeofday(&tv, NULL);
	cur_time = tv.tv_sec + tv.tv_usec/1000000.0;
	duration =  cur_time - rate->start_time;
	if(rate->frame_cnts > rate->max_frame_cnts || duration > rate->duration) {
		double r;
		r = rate->frame_cnts / duration;
		printf("---%-06s frame rate: %-10.2f, frame_cnts: %-10.0f, duration: %-2.2f, rate: %-4.2f -----userspace\n",
		       rate->name,r, rate->frame_cnts, duration, rate->size/(1024*1024));
		rate->frame_cnts = 0;
		rate->start_time = cur_time;
		rate->size = 0;
	}
}
#endif

struct source_channel_ctx {
	const char *name;
	int *sock;
	frame_cache_t *cache;
	uint16_t port;
};

struct source_sender_ctx {
	struct source_channel_ctx *channel;
	struct source_runtime_state *runtime;
	bool repeat_first_frame;
	void (*track_frame_rate)(int frame_size);
};

typedef int (*source_read_header_fn)(AvPktHd *hdr,
				     struct source_runtime_state *runtime);
typedef int (*source_read_payload_fn)(uint8_t *payload, int payload_size,
				      int payload_offset,
				      struct source_runtime_state *runtime);
typedef void (*source_fill_header_fn)(data_header_t *header,
				      struct source_runtime_state *runtime,
				      int payload_size, int32_t pts);
typedef void (*source_post_produce_fn)(frame_cache_slot_t *slot,
				       struct source_runtime_state *runtime);

struct source_rate_control_state {
	struct jenc_rdo_t rdo;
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
	hdmi_transport_mode_t transport_mode;
	uint8_t port;
	unsigned int rotate_mode;
	int sndinfo_fd;
	uint32_t cached_sample_rate; /* cached to avoid per-frame ioctl */
	char server_ip[32];
	struct source_rate_control_state rate_control;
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
	int audio_data_sock;
	int video_data_sock;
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
	.rx_fd = -1,
#ifndef __HCRTOS__
	.audio_kshm_fd = -1,
	.video_kshm_fd = -1,
#endif
};

static void fill_audio_frame_header(data_header_t *header,
				    struct source_runtime_state *runtime,
				    int payload_size, int32_t pts);
static void fill_video_frame_header(data_header_t *header,
				    struct source_runtime_state *runtime,
				    int payload_size, int32_t pts);
static void jdo_change_quality(int32_t size, struct source_runtime_state *runtime);
static int read_audio_header(AvPktHd *hdr, struct source_runtime_state *runtime);
static int read_video_header(AvPktHd *hdr, struct source_runtime_state *runtime);
static int read_audio_payload(uint8_t *payload, int payload_size, int payload_offset,
			      struct source_runtime_state *runtime);
static int read_video_payload(uint8_t *payload, int payload_size, int payload_offset,
			      struct source_runtime_state *runtime);
static void post_audio_frame(frame_cache_slot_t *slot,
			     struct source_runtime_state *runtime);
static void post_video_frame(frame_cache_slot_t *slot,
			     struct source_runtime_state *runtime);
static void track_audio_send_rate(int frame_size);
static void track_video_send_rate(int frame_size);
static void *audio_data_thread(void *args);
static void *video_data_thread(void *args);
static void *rx_audio_read_thread(void *args);
static void *rx_video_read_thread(void *args);

static const char *transport_mode_name(hdmi_transport_mode_t mode)
{
	return mode == HDMI_TRANSPORT_TCP ? "tcp" : "udp";
}

static int parse_transport_mode(const char *value, hdmi_transport_mode_t *mode)
{
	if (!value || !mode)
		return -1;

	if (!strcmp(value, "tcp")) {
		*mode = HDMI_TRANSPORT_TCP;
		return 0;
	}

	if (!strcmp(value, "udp")) {
		*mode = HDMI_TRANSPORT_UDP;
		return 0;
	}

	return -1;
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

static int create_data_socket(int server_port, hdmi_transport_mode_t mode)
{
	int sock;

	if (mode == HDMI_TRANSPORT_UDP) {
		sock = transport_socket_create(server_port, 1);
		/* Congestion happens: fail fast and drop frame, avoid latency buildup. */
		set_socket_send_timeout(sock, 50);
		return sock;
	}

	(void)server_port;
	sock = transport_socket_create(0, 0);
	/* TCP can block on writev; keep timeout short so current frame is dropped. */
	set_socket_send_timeout(sock, 300);
	return sock;
}

static int reconnect_channel_socket(struct source_channel_ctx *channel,
				    hdmi_transport_mode_t mode)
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

	if (n <= 5 || (n % 50) == 0) {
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
}

static void source_prepare_app(struct source_app_ctx *app)
{
	app->audio_data_tid = 0;
	app->video_data_tid = 0;
	app->audio_sender_tid = 0;
	app->video_sender_tid = 0;
	app->audio_data_sock = -1;
	app->video_data_sock = -1;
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
	app->runtime.transport_mode = HDMI_TRANSPORT_UDP;
	app->runtime.port = 0;
	app->runtime.rotate_mode = 0;
	app->runtime.sndinfo_fd = -1;
	memset(app->runtime.server_ip, 0, sizeof(app->runtime.server_ip));
	memset(&app->runtime.rate_control.rdo, 0, sizeof(app->runtime.rate_control.rdo));
	app->runtime.rate_control.threshold = 0;
	app->runtime.rate_control.frame_size = FRAME_SIZE_MAX;
	app->runtime.rate_control.frame_size_default = 0;
	app->runtime.rate_control.last_video_width = 0;

	app->audio_channel = (struct source_channel_ctx) {
		.name = "audio",
		.sock = &app->audio_data_sock,
		.cache = NULL,
		.port = AUDIO_DATA_PORT,
	};
	app->video_channel = (struct source_channel_ctx) {
		.name = "video",
		.sock = &app->video_data_sock,
		.cache = NULL,
		.port = VIDEO_DATA_PORT,
	};
	app->audio_sender = (struct source_sender_ctx) {
		.channel = &app->audio_channel,
		.runtime = &app->runtime,
		.repeat_first_frame = false,
		.track_frame_rate = track_audio_send_rate,
	};
	app->video_sender = (struct source_sender_ctx) {
		.channel = &app->video_channel,
		.runtime = &app->runtime,
		.repeat_first_frame = true,
		.track_frame_rate = track_video_send_rate,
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
		(app->runtime.transport_mode == HDMI_TRANSPORT_TCP) ? 15 : 50;
}

static int source_create_frame_caches(struct source_app_ctx *app)
{
	/* Use 4 slots to minimize latency (approx 133ms) while keeping bitwise efficiency. */
	app->video_channel.cache = frame_cache_create(4, 1024 * 1024 * 2);
	if (!app->video_channel.cache) {
		printf("%s:%d create video_cache error.\n", __func__, __LINE__);
		return -1;
	}

	app->audio_channel.cache = frame_cache_create(4, 1024 * 100);
	if (!app->audio_channel.cache) {
		printf("%s:%d create audio_cache error.\n", __func__, __LINE__);
		frame_cache_destroy(app->video_channel.cache);
		app->video_channel.cache = NULL;
		return -1;
	}

	return 0;
}

static void source_destroy_frame_caches(struct source_app_ctx *app)
{
	if (app->audio_channel.cache) {
		frame_cache_destroy(app->audio_channel.cache);
		app->audio_channel.cache = NULL;
	}

	if (app->video_channel.cache) {
		frame_cache_destroy(app->video_channel.cache);
		app->video_channel.cache = NULL;
	}
}

static int source_create_data_sockets(struct source_app_ctx *app)
{
	app->video_data_sock = create_data_socket(VIDEO_DATA_PORT,
						 app->runtime.transport_mode);
	if (app->video_data_sock < 0) {
		printf("Create video_data_sock error\n");
		return -1;
	}

	app->audio_data_sock = create_data_socket(AUDIO_DATA_PORT,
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

static int source_start_audio_workers(struct source_app_ctx *app)
{
	pthread_attr_t audio_attr;
	struct sched_param params = {.sched_priority = 16};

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
	struct sched_param params = {.sched_priority = 13};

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

static int frame_header_size(hdmi_transport_mode_t mode)
{
	return mode == HDMI_TRANSPORT_UDP ? (int)sizeof(data_header_t) : 0;
}

static void track_audio_send_rate(int frame_size)
{
#ifdef AIRPLAY_FRAME_RATE
	print_frame_rate(&audio_frame_rate, 1, frame_size);
#else
	(void)frame_size;
#endif
}

static void track_video_send_rate(int frame_size)
{
#ifdef AIRPLAY_FRAME_RATE
	print_frame_rate(&video_frame_rate, 1, frame_size);
#else
	(void)frame_size;
#endif
}

static int send_tcp_cached_frame(struct source_sender_ctx *sender, frame_cache_slot_t *slot)
{
	struct source_channel_ctx *channel = sender->channel;
#ifdef DEBUG_VIDEO_SEQ
	static uint32_t s_video_send_seq = 0;
	if (strcmp(channel->name, "video") == 0)
		printf("seq=%" PRIu32 "\n", s_video_send_seq++);
#endif

	if (sender->track_frame_rate)
		sender->track_frame_rate(slot->header.size);
	/* Send header + payload in one writev call to reduce syscall overhead
	 * and avoid Nagle batching even when TCP_NODELAY is set. */
	return transport_tcp_send2(*channel->sock,
				   &slot->header, sizeof(slot->header),
				   slot->data, slot->header.size);
}

static int send_udp_cached_frame(struct source_sender_ctx *sender, frame_cache_slot_t *slot,
				 const struct sockaddr_in *server_addr)
{
	struct source_channel_ctx *channel = sender->channel;
#ifdef DEBUG_VIDEO_SEQ
	static uint32_t s_video_send_seq = 0;
	if (strcmp(channel->name, "video") == 0)
		printf("seq=%" PRIu32 "\n", s_video_send_seq++);
#endif

	if (sender->track_frame_rate)
		sender->track_frame_rate(slot->header.size);
	return transport_udp_send(*channel->sock, slot->data, slot->header.size,
				      (const struct sockaddr *)server_addr,
				      sizeof(*server_addr));
}

static void fill_audio_frame_header(data_header_t *header,
				    struct source_runtime_state *runtime,
				    int payload_size, int32_t pts)
{
	memset(header, 0, sizeof(*header));
	header->size = payload_size + frame_header_size(runtime->transport_mode);
	header->pts = pts;
	header->sample_rate = get_sample_rate(runtime);
	protocol_fill_crc(header);
}

static void fill_video_frame_header(data_header_t *header,
				    struct source_runtime_state *runtime,
				    int payload_size, int32_t pts)
{
	memset(header, 0, sizeof(*header));
	header->size = payload_size + frame_header_size(runtime->transport_mode);
	header->pts = pts;
	header->flags = (runtime->enc_type == VIDENC_TYPE_JPEG) ? DATA_TYPE_JPEG : DATA_TYPE_H264;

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
	protocol_fill_crc(header);
}

static void post_audio_frame(frame_cache_slot_t *slot,
			     struct source_runtime_state *runtime)
{
	(void)runtime;
#ifdef AIRPLAY_FRAME_RATE
	print_frame_rate(&audio_frame_rate, 1, slot->header.size);
#else
	(void)slot;
#endif
}

static void post_video_frame(frame_cache_slot_t *slot,
			     struct source_runtime_state *runtime)
{
#ifdef AIRPLAY_FRAME_RATE
	print_frame_rate(&video_frame_rate, 1, slot->header.size);
#endif
	if (runtime->enc_type == VIDENC_TYPE_JPEG)
		jdo_change_quality(slot->header.size, runtime);
}

static uint32_t get_sample_rate(struct source_runtime_state *runtime)
{
	struct snd_hw_info info;
	uint32_t rate;

	if (runtime->sndinfo_fd < 0) {
		runtime->sndinfo_fd = open("/dev/sndC0i2si", O_RDONLY);
		if (runtime->sndinfo_fd < 0) {
			perror("open /dev/sndC0i2si error\n");
			return runtime->cached_sample_rate;
		}
	}

	if (ioctl(runtime->sndinfo_fd, SND_IOCTL_GET_HW_INFO, &info) < 0) {
		perror("get snd info error.\n");
		return runtime->cached_sample_rate;
	}

	rate = info.pcm_params.rate;
	if (rate != runtime->cached_sample_rate) {
		printf("sample_rate changed: %lu -> %lu\n",
		       (unsigned long)runtime->cached_sample_rate,
		       (unsigned long)rate);
		runtime->cached_sample_rate = rate;
	}
	return rate;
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
static int update_enc_table(int rx_fd, struct jenc_rdo_t *rdo)
{
	struct jpeg_enc_quant enc_table;

		D_PRINT("(y, c) = (%d, %d)\n", jenc_rdo_y_q_index(rdo), jenc_rdo_c_q_index(rdo));
	memcpy(&enc_table.dec_quant_y , jpeg_quant_tables[jenc_rdo_y_q_index(rdo)].dec_table,64);
	memcpy(&enc_table.enc_quant_y , jpeg_quant_tables[jenc_rdo_y_q_index(rdo)].enc_table, 128);

	memcpy(&enc_table.dec_quant_c , jpeg_quant_tables[jenc_rdo_c_q_index(rdo)].dec_table, 64);
	memcpy(&enc_table.enc_quant_c , jpeg_quant_tables[jenc_rdo_c_q_index(rdo)].enc_table, 128);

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

			D_PRINT("frame_size: %d, width: %d\n",
				runtime->rate_control.frame_size,
				runtime->rate_control.last_video_width);
		}
	}else
		runtime->rate_control.frame_size = runtime->rate_control.frame_size_default;
		
	runtime->rate_control.threshold++;

	/* Use integer arithmetic: 20% -> (*5 > frame_size), 30% -> (*10 > frame_size*3) */
	if (runtime->rate_control.threshold >= 3 &&
	    (size < runtime->rate_control.frame_size) &&
	    (runtime->rate_control.frame_size - size) * 5 >
	    runtime->rate_control.frame_size) {
		jenc_rdo_rate_control(&runtime->rate_control.rdo,
				      JENC_RDO_OP_INCREASE_BITRATE);
		update_enc_table(*runtime->rx_fd, &runtime->rate_control.rdo);
		runtime->rate_control.threshold = 0;
	}else if (runtime->rate_control.threshold >= 3 &&
		  (size > runtime->rate_control.frame_size) &&
		  (size - runtime->rate_control.frame_size) >
		  0.3 * runtime->rate_control.frame_size) {
		jenc_rdo_rate_control(&runtime->rate_control.rdo,
				      JENC_RDO_OP_REDUCE_BITRATE);
		update_enc_table(*runtime->rx_fd, &runtime->rate_control.rdo);
		runtime->rate_control.threshold = 0;
	}
}

static void *run_source_producer(struct source_producer_ctx *producer)
{
	struct source_channel_ctx *channel = producer->channel;
	struct source_runtime_state *runtime = producer->runtime;
	AvPktHd hdr = {0};
	frame_cache_slot_t *slot;
	uint64_t last_data_ts_us = 0;
	uint64_t last_produce_us = 0;
	int32_t last_audio_log_pts = 0;
	int audio_log_pts_valid = 0;
	uint64_t audio_t_before_read_us = 0;
	int audio_t_before_read_valid = 0;
	uint64_t audio_diag_pre_read_us = 0;
	uint64_t audio_diag_kshm_io_us = 0;
	int audio_diag_valid = 0;
	int header_size = frame_header_size(runtime->transport_mode);
	const int is_audio_producer = (strcmp(channel->name, "audio") == 0);

	printf("%s_data_thread:%d\n", channel->name, __LINE__);
	while (!*runtime->stop_read) {
		slot = frame_cache_acquire_write(channel->cache, producer->write_timeout_ms);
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
				if (!*runtime->stop_read)
					printf("read %s hdr from kshm err\n", channel->name);
				if (producer->stop_on_read_error || *runtime->stop_read)
					return NULL;
				usleep(5 * 1000);
				continue;
			}

			if (hdr.size <= 0) {
				if (*runtime->stop_read)
					break;
				usleep(5 * 1000);
				continue;
			}

			if (frame_cache_reserve(slot, hdr.size + header_size, 2 * 1024 * 1024) != 0) {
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
				uint32_t sr = runtime->cached_sample_rate ?
					      runtime->cached_sample_rate : 48000U;
				uint64_t pkt_audio_ms = (uint64_t)(hdr.size / 4) * 1000ULL /
							(uint64_t)sr;

				gettimeofday(&tv, NULL);
				now_us = (uint64_t)tv.tv_sec * 1000000ULL + (uint64_t)tv.tv_usec;

				if (last_data_ts_us == 0) {
					printf("[producer][%s] first data: size=%d pts=%ld\n",
					       channel->name, hdr.size, (long)hdr.pts);
				} else {
					uint64_t delta_us = now_us - last_data_ts_us;
					if (delta_us > 50000) {
						long pts_delta = audio_log_pts_valid ?
							(long)((int64_t)hdr.pts - (int64_t)last_audio_log_pts) : 0L;

						if (audio_diag_valid) {
							const char *bottleneck;

							if (audio_diag_pre_read_us < 3000ULL &&
							    audio_diag_kshm_io_us > 5000ULL)
								bottleneck = "=> bottleneck: kshm/driver (time in read_header/payload)";
							else if (audio_diag_kshm_io_us < 3000ULL &&
								 audio_diag_pre_read_us > 5000ULL)
								bottleneck = "=> bottleneck: before read (scheduling or acquire_write)";
							else
								bottleneck = "=> mixed: compare pre_read vs kshm_io";

							printf("[producer][audio] data interval: wall=%.3f ms size=%d pts=%ld"
							       " pts_delta=%ld pkt_audio~%llu ms@sr=%u"
							       " | pre_read=%.3f ms kshm_io=%.3f ms %s\n",
								(double)delta_us / 1000.0,
								hdr.size,
								(long)hdr.pts,
								pts_delta,
								(unsigned long long)pkt_audio_ms,
								(unsigned int)sr,
								(double)audio_diag_pre_read_us / 1000.0,
								(double)audio_diag_kshm_io_us / 1000.0,
								bottleneck);
						} else {
							printf("[producer][audio] data interval: wall=%.3f ms size=%d pts=%ld"
							       " pts_delta=%ld pkt_audio~%llu ms@sr=%u\n",
								(double)delta_us / 1000.0,
								hdr.size,
								(long)hdr.pts,
								pts_delta,
								(unsigned long long)pkt_audio_ms,
								(unsigned int)sr);
						}
					}
				}
				last_data_ts_us = now_us;
				last_audio_log_pts = hdr.pts;
				audio_log_pts_valid = 1;
			}

			{
				struct timeval tv;

				gettimeofday(&tv, NULL);
				last_produce_us = (uint64_t)tv.tv_sec * 1000000ULL + (uint64_t)tv.tv_usec;
			}
			frame_cache_produce(channel->cache);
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
	frame_cache_slot_t *slot;
	int is_tcp = sender->runtime->transport_mode == HDMI_TRANSPORT_TCP;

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
			D_PRINT("%s connect server %s......\n", channel->name,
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
			transport_tcp_set_nodelay(*channel->sock);
			D_PRINT("connected.\n");
			frame_cache_flush(channel->cache);
		}

		while (!*sender->runtime->stop_read) {
			slot = frame_cache_acquire_read(channel->cache, 15);
			if (!slot)
				continue;

			if (!is_tcp && sender->repeat_first_frame) {
				int i;

				for (i = 0; i < 5; i++) {
					if (send_udp_cached_frame(sender, slot, &server_addr) != 0 &&
					    reconnect_channel_socket(channel,
								 sender->runtime->transport_mode) < 0) {
						frame_cache_consume(channel->cache);
						return NULL;
					}
					usleep(100000);
				}
				sender->repeat_first_frame = false;
			}

			if (is_tcp) {
				if (send_tcp_cached_frame(sender, slot) != 0) {
					int send_err = errno;
					log_drop_event(channel->name, "tcp_send_failed_drop", send_err);
					if (reconnect_channel_socket(channel,
								 sender->runtime->transport_mode) < 0) {
						frame_cache_consume(channel->cache);
						return NULL;
					}
					frame_cache_flush(channel->cache);
					frame_cache_consume(channel->cache);
					break;
				}
			} else {
				if (send_udp_cached_frame(sender, slot, &server_addr) != 0) {
					int send_err = errno;
					log_drop_event(channel->name, "udp_send_failed_drop", send_err);
					if (reconnect_channel_socket(channel,
								 sender->runtime->transport_mode) < 0) {
						frame_cache_consume(channel->cache);
						return NULL;
					}
					frame_cache_flush(channel->cache);
					frame_cache_consume(channel->cache);
					continue;
				}
			}

			frame_cache_consume(channel->cache);
		}
	}

	return NULL;
}

static void *rx_video_read_thread(void *args)
{
	return rx_audio_read_thread(args);
}

static void usage(void)
{
	printf("-v video path\n");
	printf("-a audio path\n");
	printf("-s server ip\n");
	printf("-f limit every frame size of video\n");
	printf("-t transport mode: tcp or udp\n");
}

static int hdmi_rx_set_enc_table(int rx_fd)
{
	int opt;
	opterr = 0;
	optind = 0;

	struct jpeg_enc_quant enc_table;

	if(rx_fd >= 0)
	{
		memcpy(&enc_table.dec_quant_y , jpeg_quant_tables[0].dec_table,64);
		memcpy(&enc_table.enc_quant_y , jpeg_quant_tables[0].enc_table, 128);

		memcpy(&enc_table.dec_quant_c , jpeg_quant_tables[0].dec_table, 64);
		memcpy(&enc_table.enc_quant_c , jpeg_quant_tables[0].enc_table, 128);
		ioctl(rx_fd , HDMI_RX_SET_ENC_QUANT , &enc_table);
		return 0;
	}
	else
	{
		return -1;
	}
}

#ifdef __HCRTOS__
int display_source_main (int argc, char *argv[])
#else
int main (int argc, char *argv[])
#endif
{
	enum HDMI_RX_VIDEO_DATA_PATH vpath = HDMI_RX_VIDEO_TO_OSD;
	enum HDMI_RX_AUDIO_DATA_PATH apath = HDMI_RX_AUDIO_BYPASS_TO_HDMI_TX;
	struct source_app_ctx *app = &source_app;

	if (app->running) {
		printf("display_source is already running\n");
		return -1;
	}

	source_prepare_app(app);

	signal(SIGPIPE, SIG_IGN);

	int opt;

	if (source_create_frame_caches(app) != 0)
		return -1;

	opterr = 0;
	optind = 0;

#ifndef __HCRTOS__
	app->audio_kshm_fd = open("/dev/kshmdev", O_RDONLY);
	app->video_kshm_fd = open("/dev/kshmdev", O_RDONLY);
	if (app->audio_kshm_fd < 0 || app->video_kshm_fd < 0) {
		printf("%s:%d\n", __func__, __LINE__);
		goto err;
	}
#endif
	
	while ((opt = getopt(argc, argv, "a:v:r:s:hf:x:y:t:")) != EOF) {
		switch (opt) {
		case 'a':
			apath = atoi(optarg);
			break;
		case 'v':
			vpath = atoi(optarg);
			break;
		case 'r':
			app->runtime.rotate_mode = atoi(optarg);
			break;
		case 's':
			strncpy(app->runtime.server_ip, optarg,
				sizeof(app->runtime.server_ip));
			break;
		case 't':
			if (parse_transport_mode(optarg, &app->runtime.transport_mode) != 0) {
				printf("invalid transport mode %s, use tcp or udp\n", optarg);
				goto err;
			}
			break;
		case 'h':
			usage();
			source_cleanup(app);
			return 0;
		case 'f':
			app->runtime.rate_control.frame_size_default = atoi(optarg);
			printf("frame_size:%d\n", app->runtime.rate_control.frame_size);
			break;
		case 'x':
			app->runtime.enc_type = atoi(optarg);
			if (app->runtime.enc_type != VIDENC_TYPE_JPEG &&
			    app->runtime.enc_type != VIDENC_TYPE_H264) {
				printf("invalid enc_type %d, fallback to JPEG\n",
				       app->runtime.enc_type);
				app->runtime.enc_type = VIDENC_TYPE_JPEG;
			}
			break;
		case 'y':
			if(atoi(optarg)<2)
			{
				app->runtime.port = atoi(optarg);
				printf("port = %d\n", app->runtime.port);
			}
			else 
			{
				printf("ERR port num\n");
			} 
			 
			break;
		default:
			break;
		}
	}

	source_configure_transport(app);

	if (app->runtime.enc_type == VIDENC_TYPE_JPEG) {
		printf("jenc_rd_init\n");
		jenc_rdo_init(&app->runtime.rate_control.rdo, JPEG_QUANT_TABLES_SIZE, 9, 2,
				JPEG_QUANT_TABLES_SIZE, 17, 2);
	}

	app->rx_fd = open("/dev/hdmi_rx", O_WRONLY);
	if (app->rx_fd < 0) {
		printf("%s:%d\n", __func__, __LINE__);
		goto err;
	}

	if (source_create_data_sockets(app) != 0)
		goto err;

	printf("transport mode %s\n", transport_mode_name(app->runtime.transport_mode));
	printf("encoder type %d (0:JPEG 1:H264)\n", app->runtime.enc_type);
	ioctl(app->rx_fd , HDMI_RX_SET_ENC_TYPE , app->runtime.enc_type);
	ioctl(app->rx_fd, HDMI_RX_SET_PORT, app->runtime.port);	// Only for H1700

	printf("apath %d, vpath %d\n", apath, vpath);
	ioctl(app->rx_fd, HDMI_RX_SET_VIDEO_DATA_PATH, vpath);
	ioctl(app->rx_fd, HDMI_RX_SET_AUDIO_DATA_PATH, apath);
	/* stop_mode 1: allow clean restart after HDMI_RX_STOP */
	ioctl(app->rx_fd, HDMI_RX_SET_VIDEO_STOP_MODE, 1);

	hdmi_rx_set_enc_table(app->rx_fd);
	ioctl(app->rx_fd , HDMI_RX_SET_VIDEO_ENC_QUALITY, JPEG_ENC_QUALITY_TYPE_USER_DEFINE);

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

#ifdef __HCRTOS__
static char *s_source_transport = "udp";
static int wireless_mode = WIRELESS_MODE;
static char *ssid = "SSID_TO_BE_SET-234_5G";
static char *password = "12345678";
static int s_hdmi_rx_port = 0;
static int s_source_enc_type = 0; // 0: mjpeg, 1: h264

static void display_thread(void *args)
{
	char cmd[128];
#if BR2_PACKAGE_HDMI_WIRELESS_AUTO_START
	usleep(1000*1000*2); // wait for wifi to be ready
#endif
	if (wireless_mode == WIRELESS_MODE) {
		console_run_cmd("wifi wpa_supplicant -i wlan0 -Dwext -c /etc/wpa_supplicant.conf -C /var/run/wpa_supplicant");
		usleep(1000*1000);
		console_run_cmd("wifi wpa_cli -i wlan0 -x 9877 add_network");

		snprintf(cmd, sizeof(cmd), "wifi wpa_cli -i wlan0 -x 9877 set_network 0 ssid \"\\\"%s\\\"\"", ssid);
		console_run_cmd(cmd);
		snprintf(cmd, sizeof(cmd), "wifi wpa_cli -i wlan0 -x 9877 set_network 0 psk \"\\\"%s\\\"\"", password);
		console_run_cmd(cmd);
		console_run_cmd("wifi wpa_cli -i wlan0 -x 9877 select_network 0");
		usleep(1000*1000);
		console_run_cmd("net dhclient wlan0");
		usleep(1000*1000);
	} else {
		console_run_cmd("net ifconfig wlan0 up");
		console_run_cmd("net dhclient wlan0");
		usleep(1000*1000);
	}

	snprintf(cmd, sizeof(cmd), "display_source -s 192.168.61.1 -a 100 -v 3 -q 3 -x %d -y %d -t %s",
			s_source_enc_type, s_hdmi_rx_port, s_source_transport);
	printf("display_source cmd: %s\n", cmd);
	console_run_cmd(cmd);
	vTaskDelete(NULL);
}

static int display_source(void)
{
	xTaskCreate(display_thread, (const char *)"display_source", configTASK_STACK_DEPTH,
		    NULL, portPRI_TASK_NORMAL, NULL);
	return 0;
}

static int display_source_cmd(int argc, char *argv[])
{
	int opt;

	opterr = 0;
	optind = 0;
	strncpy(s_source_transport, "tcp", sizeof(s_source_transport) - 1);
	s_source_transport[sizeof(s_source_transport) - 1] = '\0';

	while ((opt = getopt(argc, argv, "ht:m:")) != EOF) {
		if (opt == 't') {
			if (!strcmp(optarg, "tcp") || !strcmp(optarg, "udp"))
				strncpy(s_source_transport, optarg, sizeof(s_source_transport) - 1);
		} else if (opt == 'm') {
			wireless_mode = atoi(optarg);
		} else if (opt == 'h') {
			printf("usage: display_source -t <tcp or udp> -m <0(ethernet mode) or 1(wireless mode)>\n");
			return 0;
		} else {
			printf("invalid option %s\n", optarg);
			printf("usage: display_source -t <tcp or udp> -m <0(ethernet mode) or 1(wireless mode)>\n");
			return -1;
		}
	}

	return display_source();
}

static int stop_source_cmd(int argc, char *argv[])
{
	if (!source_app.running) {
		printf("display_source is not running\n");
		return 0;
	}
	source_cleanup(&source_app);
	console_run_cmd("wifi wpa_cli -i wlan0 -x 9877 terminate");
	printf("display_source stopped\n");
	return 0;
}

static int display_source_main_stop(int argc, char *argv[])
{
	if (!source_app.running) {
		printf("display_source is not running\n");
		return 0;
	}
	source_cleanup(&source_app);
	printf("display_source stopped\n");
	return 0;
}

/* BR2_PACKAGE_HDMI_WIRELESS_AUTO_START is defined in br2_autoconf.h */
#ifdef BR2_PACKAGE_HDMI_WIRELESS_AUTO_START

int display_source_auto_start(void)
{
	printf("display_source_auto_start\n");
#ifdef BR2_PACKAGE_HDMI_WIRELESS_SSID
	ssid = BR2_PACKAGE_HDMI_WIRELESS_SSID;
#endif
#ifdef BR2_PACKAGE_HDMI_WIRELESS_PASSWORD
	password = BR2_PACKAGE_HDMI_WIRELESS_PASSWORD;
#endif

#if BR2_PACKAGE_HDMI_WIRELSS_DISPLAY_TCP
	s_source_transport = "tcp";
#elif BR2_PACKAGE_HDMI_WIRELSS_DISPLAY_UDP
	s_source_transport = "udp";
#endif

#ifdef BR2_PACKAGE_HDMI_WIRELESS_AUTO_HDMI_PORT
	s_hdmi_rx_port = BR2_PACKAGE_HDMI_WIRELESS_AUTO_HDMI_PORT;
	printf("%s(), s_hdmi_rx_port=%d\n", __func__, s_hdmi_rx_port);
#endif

	#if BR2_PACKAGE_FORMAT_MJPEG
	s_source_enc_type = 0;
	#elif BR2_PACKAGE_FORMAT_H264
	s_source_enc_type = 1;
	#endif

	return display_source();
}
__initcall(display_source_auto_start)
#endif

CONSOLE_CMD(display_source, NULL, display_source_main, CONSOLE_CMD_MODE_SELF, "HDMI wireless display source (blocking). Usage: display_source [-s server_ip] [-a audio_path] [-v video_path] [-t tcp|udp] [-h]. Use display_source_stop to stop")
CONSOLE_CMD(display_source_stop, NULL, display_source_main_stop, CONSOLE_CMD_MODE_SELF, "Stop to display_source")
CONSOLE_CMD(start_source, NULL, display_source_cmd, CONSOLE_CMD_MODE_SELF, "Start display_source in background. Usage: start_source [-t tcp|udp] [-m 0|1] [-h]. -m: 0=ethernet, 1=wireless")
CONSOLE_CMD(stop_source, NULL, stop_source_cmd, CONSOLE_CMD_MODE_SELF, "Stop start_source")
#endif
