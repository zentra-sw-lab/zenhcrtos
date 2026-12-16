/* Standard headers */
#include <stdio.h>
#include <stdlib.h>
#include <inttypes.h>
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include <errno.h>
#include <signal.h>
#include <getopt.h>
#include <fcntl.h>
#include <unistd.h>
#include <pthread.h>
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

/* --------------------------------------------------------------------------- *
 * Global state
 * --------------------------------------------------------------------------- */
#if 0
#define V_PRINT printf
#else
#define V_PRINT(...) do{}while(0)
#endif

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

static transport_sock_t create_data_socket(int16_t port, hdmi_transport_mode_t mode)
{
	return mode == HDMI_TRANSPORT_TCP ?
		transport_listen_create(port) :
		transport_socket_create(port, 1);
}

struct sink_channel_ctx {
	const char *name;
	int *sock;
	uint16_t port;
};

struct sink_audio_state {
	int flush_flag;
	uint32_t sample_rate;
};

struct sink_video_state {
	int flush_flag;
	int video_type;
};

struct sink_runtime_state {
	struct sink_audio_state audio;
	struct sink_video_state video;
};

typedef int (*frame_process_fn)(void **handle, struct sink_runtime_state *runtime,
				      const data_header_t *header, uint8_t *payload,
				      int payload_size);
typedef void *(*decoder_init_fn)(struct sink_runtime_state *runtime);
typedef void (*decoder_destroy_fn)(void *handle);

struct sink_worker_ctx {
	struct sink_channel_ctx *channel;
	struct sink_runtime_state *runtime;
	bool *stop;
	hdmi_transport_mode_t *transport_mode;
	transport_udp_stats_t udp_stats;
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
	bool running;
	bool stop;
	hdmi_transport_mode_t transport_mode;
	struct sink_runtime_state runtime;
	struct sink_channel_ctx audio_channel;
	struct sink_channel_ctx video_channel;
	struct sink_worker_ctx audio_worker;
	struct sink_worker_ctx video_worker;
};

static struct sink_app_ctx sink_app = {
	.audio_data_sock = -1,
	.video_data_sock = -1,
};

static int process_audio_frame(void **adec_handle, struct sink_runtime_state *runtime,
			       const data_header_t *header, uint8_t *payload,
			       int payload_size);
static int process_video_frame(void **vdec_handle, struct sink_runtime_state *runtime,
			       const data_header_t *header, uint8_t *payload,
			       int payload_size);
static void *run_tcp_worker(struct sink_worker_ctx *worker);
static void *run_udp_worker(struct sink_worker_ctx *worker);
void *audio_data_thread(void *argv);
void *video_data_thread(void *argv);

static void *init_audio_decoder_handle(struct sink_runtime_state *runtime)
{
	return aac_decoder_init(16, 2, runtime->audio.sample_rate);
}

static void destroy_audio_decoder_handle(void *handle)
{
	if (handle)
		aac_decoder_destroy(handle);
}

static void destroy_video_decoder_handle(void *handle)
{
	if (handle)
		h264_decoder_destroy(handle);
}

static int sink_create_data_sockets(struct sink_app_ctx *app)
{
	app->video_data_sock = create_data_socket(VIDEO_DATA_PORT, app->transport_mode);
	if (app->video_data_sock < 0) {
		printf("Create video_data_sock error\n");
		return -1;
	}

	app->audio_data_sock = create_data_socket(AUDIO_DATA_PORT, app->transport_mode);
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
}

static void sink_prepare_app(struct sink_app_ctx *app)
{
	app->audio_tid = 0;
	app->video_tid = 0;
	app->audio_data_sock = -1;
	app->video_data_sock = -1;
	app->stop = false;
	app->transport_mode = HDMI_TRANSPORT_UDP;
	app->runtime.audio.sample_rate = 48000;
	app->runtime.audio.flush_flag = 0;
	app->runtime.video.video_type = VIDENC_TYPE_JPEG;
	app->runtime.video.flush_flag = 0;
	app->audio_channel = (struct sink_channel_ctx) {
		.name = "audio",
		.sock = &app->audio_data_sock,
		.port = AUDIO_DATA_PORT,
	};
	app->video_channel = (struct sink_channel_ctx) {
		.name = "video",
		.sock = &app->video_data_sock,
		.port = VIDEO_DATA_PORT,
	};
	app->audio_worker = (struct sink_worker_ctx) {
		.channel = &app->audio_channel,
		.runtime = &app->runtime,
		.stop = &app->stop,
		.transport_mode = &app->transport_mode,
		.buffer_size = AUDIO_BUFFER_SIZE,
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

static void sink_cleanup(struct sink_app_ctx *app)
{
	app->stop = true;

	if (app->audio_data_sock >= 0)
		close(app->audio_data_sock);
	app->audio_data_sock = -1;

	if (app->video_data_sock >= 0)
		close(app->video_data_sock);
	app->video_data_sock = -1;

	if (app->audio_worker.current_sock >= 0) {
		close(app->audio_worker.current_sock);
		app->audio_worker.current_sock = -1;
	}

	if (app->video_worker.current_sock >= 0) {
		close(app->video_worker.current_sock);
		app->video_worker.current_sock = -1;
	}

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
	app->running = false;
}

static int reopen_channel_socket(struct sink_channel_ctx *channel,
				 hdmi_transport_mode_t mode)
{
	if (*channel->sock >= 0)
		close(*channel->sock);

	*channel->sock = create_data_socket(channel->port, mode);
	if (*channel->sock < 0)
		printf("Create %s_data_sock error\n", channel->name);

	return *channel->sock;
}

#define H264_DECODE_INIT_1080P

static void get_decode_resolution(const data_header_t *header, int *width, int *height)
{
#ifdef H264_DECODE_INIT_1080P
	protocol_get_resolution(header, 1920, 1080, width, height);
#else
	protocol_get_resolution(header, 1280, 720, width, height);
#endif
}

static void *reset_audio_decoder(void *adec_handle, struct sink_runtime_state *runtime,
				 uint32_t new_sample_rate)
{
	if (adec_handle)
		aac_decoder_destroy(adec_handle);

	adec_handle = aac_decoder_init(16, 2, new_sample_rate);
	if (adec_handle)
		runtime->audio.sample_rate = new_sample_rate;

	return adec_handle;
}

static void *reset_video_decoder(void *vdec_handle, struct sink_runtime_state *runtime,
				 const data_header_t *header)
{
	int w, h;

	runtime->video.video_type = header->flags & DATA_TYPE_JPEG ? VIDENC_TYPE_JPEG : VIDENC_TYPE_H264;
	get_decode_resolution(header, &w, &h);
	if (vdec_handle)
		h264_decoder_destroy(vdec_handle);

	return h264_decode_init(w, h, NULL, 0, runtime->video.video_type);
}

static int recv_tcp_frame(int client_sock, uint8_t *buffer, int buffer_size,
			  data_header_t *header)
{
	if (transport_tcp_recv(client_sock, (uint8_t *)header, sizeof(*header)) != 0)
		return -1;

	if (protocol_validate_payload_header(header, buffer_size) != 0)
		return -1;

	if (transport_tcp_recv(client_sock, buffer, header->size) != 0)
		return -1;

	return 0;
}

/* Returns 0 on success, 1 on timeout (socket still valid), -1 on socket error. */
static int recv_udp_frame(int client_sock, uint8_t *buffer, int buffer_size,
			  data_header_t **header, uint8_t **payload, int *payload_size,
			  transport_udp_stats_t *stats)
{
	int ret = transport_udp_recv_ex(client_sock, buffer, buffer_size,
					UDP_RECV_TIMEOUT_MS, stats);
	if (ret != TRANSPORT_UDP_OK)
		return ret; /* TRANSPORT_UDP_TIMEOUT(1) or TRANSPORT_UDP_ERROR(-1) */

	*header = (data_header_t *)buffer;
	if (protocol_validate_header(*header, buffer_size) != 0)
		return -1;

	*payload = buffer + sizeof(data_header_t);
	*payload_size = (*header)->size - sizeof(data_header_t);
	return 0;
}

static int process_audio_frame(void **adec_handle, struct sink_runtime_state *runtime,
			       const data_header_t *header, uint8_t *payload,
			       int payload_size)
{
	if(runtime->audio.flush_flag) {
		aac_decoder_flush(*adec_handle);
		runtime->audio.flush_flag = 0;
	}

	if(header->sample_rate != runtime->audio.sample_rate){
		*adec_handle = reset_audio_decoder(*adec_handle, runtime, header->sample_rate);
		if(!*adec_handle)
			return -1;
		D_PRINT("audio reset\n");
	}

	if(aac_decode(*adec_handle, payload, payload_size, header->pts))
		aac_decoder_flush(*adec_handle);

	return 0;
}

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

static int process_video_frame(void **vdec_handle, struct sink_runtime_state *runtime,
			       const data_header_t *header, uint8_t *payload,
			       int payload_size)
{
	if(runtime->video.flush_flag || !*vdec_handle){
		*vdec_handle = reset_video_decoder(*vdec_handle, runtime, header);
		if(!*vdec_handle)
			return -1;
		printf("vdec reset\n");
		runtime->video.flush_flag  = 0;
	}

	if(h264_decode(*vdec_handle, payload, payload_size, header->pts)) {
		*vdec_handle = reset_video_decoder(*vdec_handle, runtime, header);
		if(!*vdec_handle)
			return -1;
		runtime->audio.flush_flag = 1;
	}

	if (header->flags & DATA_TYPE_H264) {
		int res_w, res_h;

#ifdef DEBUG_VIDEO
		{
			static int frame_cnt = 0;
			const char *frame_type;

			get_decode_resolution(header, &res_w, &res_h);
			frame_type = get_h264_frame_type(payload, payload_size);
			printf("video frame: type=%s, resolution %dx%d, payload %d bytes, pts %ld\n",
			       frame_type, res_w, res_h, payload_size, (long)header->pts);
			if (frame_cnt == 0 || (frame_cnt % 300 == 0)) {
				D_PRINT("video recv: resolution %dx%d, payload %d bytes, pts %ld\n",
					res_w, res_h, payload_size, (long)header->pts);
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

	return 0;
}

static void *run_tcp_worker(struct sink_worker_ctx *worker)
{
	struct sink_channel_ctx *channel = worker->channel;
	uint8_t *buffer = NULL;
	int *client_sock = &worker->current_sock;
	data_header_t header;
	void *decoder_handle = NULL;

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

		*client_sock = transport_tcp_accept(*channel->sock);
		printf("%s connect.\n", channel->name);
		if (*worker->stop)
			break;
		if (*client_sock >= 0)
			transport_tcp_set_nodelay(*client_sock);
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

#ifdef DEBUG_VIDEO_SEQ
			if (strcmp(channel->name, "video") == 0) {
				static uint32_t s_video_recv_seq = 0;
				printf("seq=%" PRIu32 "\n", s_video_recv_seq++);
			}
#endif

			if (worker->process_frame(&decoder_handle, worker->runtime,
						  &header, buffer, header.size) != 0) {
				printf("%s", worker->init_error);
				goto out;
			}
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

void *audio_data_thread(void *argv)
{
	struct sink_worker_ctx *worker = argv;

	return *worker->transport_mode == HDMI_TRANSPORT_TCP ?
		run_tcp_worker(worker) : run_udp_worker(worker);
}

void *video_data_thread(void *argv)
{
	struct sink_worker_ctx *worker = argv;

	return *worker->transport_mode == HDMI_TRANSPORT_TCP ?
		run_tcp_worker(worker) : run_udp_worker(worker);
}

static void *run_udp_worker(struct sink_worker_ctx *worker)
{
	struct sink_channel_ctx *channel = worker->channel;
	uint8_t *buffer = NULL;
	int client_sock = *channel->sock;
	data_header_t *header = NULL;
	uint8_t *payload = NULL;
	int payload_size = 0;
	void *decoder_handle = NULL;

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

		while (!*worker->stop) {
			int recv_ret = recv_udp_frame(client_sock, buffer, worker->buffer_size,
						      &header, &payload, &payload_size,
						      &worker->udp_stats);
			if (recv_ret == TRANSPORT_UDP_TIMEOUT) {
				/* Normal: source hasn't sent yet or brief gap.
				 * Keep the socket open and wait. */
				continue;
			}
			if (recv_ret != TRANSPORT_UDP_OK) {
				/* Real socket error: reopen. */
				close(client_sock);
				client_sock = -1;
				break;
			}

#ifdef DEBUG_VIDEO_SEQ
			if (strcmp(channel->name, "video") == 0) {
				static uint32_t s_video_recv_seq = 0;
				printf("seq=%" PRIu32 "\n", s_video_recv_seq++);
			}
#endif

			if (worker->process_frame(&decoder_handle, worker->runtime,
						  header, payload, payload_size) != 0) {
				printf("%s", worker->init_error);
				goto out;
			}
		}
	}

out:
	if (client_sock >= 0)
		close(client_sock);
	if (worker->destroy_decoder)
		worker->destroy_decoder(decoder_handle);
	free(buffer);
	return NULL;
}

static void usage(void)
{
	printf("-t transport mode: tcp or udp\n");
}

/*
 * Four network ports: two audio, two video
 * Audio: 7001 control, 7002 data
 * Video: 7003 control, 7004 data
 * Data channel uses TCP or UDP depending on startup parameters.
 */
#ifdef __HCRTOS__
int display_sink_main(int argc, char *argv[])
#else
int main(int argc, char *argv[])
#endif
{
	struct sink_app_ctx *app = &sink_app;
	int opt;

	if (app->running) {
		printf("display_sink is already running\n");
		return -1;
	}

	sink_prepare_app(app);

	opterr = 0;
	optind = 0;
	while ((opt = getopt(argc, argv, "ht:")) != EOF) {
		switch (opt) {
		case 't':
			if (parse_transport_mode(optarg, &app->transport_mode) != 0) {
				printf("invalid transport mode %s, use tcp or udp\n", optarg);
				return -1;
			}
			break;
		case 'h':
			usage();
			return 0;
		default:
			break;
		}
	}

	signal(SIGPIPE, SIG_IGN);
	printf("sizeof(data_header_t): %lu\n", sizeof(data_header_t));
	printf("transport mode %s\n", transport_mode_name(app->transport_mode));

	if (sink_create_data_sockets(app) != 0)
		return -1;

	if (sink_start_workers(app) != 0) {
		sink_cleanup(app);
		return -1;
	}

	app->running = true;

#ifndef __HCRTOS__
	while (1) {
		usleep(1000*1000);
	}
#endif

	return 0;
}

#ifdef __HCRTOS__
static char s_sink_transport[8] = "udp";
static int wireless_mode = WIRELESS_MODE;
static char *ssid = "SSID_TO_BE_SET-234_5G";
static char *password = "12345678";
static int enc_type = 0; // 0: mjpeg, 1: h264
static void display_thread(void *args)
{
	char cmd[64];
#if BR2_PACKAGE_HDMI_WIRELESS_AUTO_START
	usleep(1000*1000*2); // wait for wifi to be ready
#endif
	if (wireless_mode == WIRELESS_MODE) {
		console_run_cmd("net ifconfig wlan0 up");
		console_run_cmd("net ifconfig wlan0 netmask 255.255.255.0");
		console_run_cmd("net ifconfig wlan0 192.168.61.1");
		console_run_cmd("net ifconfig wlan0 gateway 192.168.61.1");
		console_run_cmd("net udhcpd start wlan0 192.168.61.2 10");
		console_run_cmd("wifi hostapd -B /etc/hostapd_sink_5G.conf");
		usleep(200*1000);
		snprintf(cmd, sizeof(cmd), "wifi hostapd_cli -i wlan0 set ssid %s", ssid);
		console_run_cmd(cmd);
		snprintf(cmd, sizeof(cmd), "wifi hostapd_cli -i wlan0 set wpa_passphrase %s", password);
		console_run_cmd(cmd);
		console_run_cmd("wifi hostapd_cli -i wlan0 set hw_mode a");
		console_run_cmd("wifi hostapd_cli -i wlan0 set channel 36");
		console_run_cmd("wifi hostapd_cli -i wlan0 reload");
		usleep(100*1000);
	} else {
		console_run_cmd("net ifconfig eth0 192.168.61.1 ");
		console_run_cmd("net ifconfig eth0 netmask 255.255.255.0 gateway 192.168.61.1");
		console_run_cmd("net udhcpd start eth0 192.168.61.2 10");
	}

	snprintf(cmd, sizeof(cmd), "display_sink -t %s", s_sink_transport);
	printf("display_sink cmd: %s\n", cmd);
	console_run_cmd(cmd);

	vTaskDelete(NULL);
}

static int display_sink(void)
{
	xTaskCreate(display_thread, (const char *)"display_sink", configTASK_STACK_DEPTH,                    NULL, portPRI_TASK_NORMAL, NULL);
	return 0;
}

static int start_sink_cmd(int argc, char *argv[])
{
	int opt;

	opterr = 0;
	optind = 0;
	strncpy(s_sink_transport, "tcp", sizeof(s_sink_transport) - 1);
	s_sink_transport[sizeof(s_sink_transport) - 1] = '\0';

	while ((opt = getopt(argc, argv, "ht:m:")) != EOF) {
		if (opt == 't') {
			if (!strcmp(optarg, "tcp") || !strcmp(optarg, "udp"))
				strncpy(s_sink_transport, optarg, sizeof(s_sink_transport) - 1);
		} else if (opt == 'm') {
			wireless_mode = atoi(optarg);
		} else if (opt == 'h') {
			printf("usage: display_sink -t <tcp or udp> -m <0(ethernet mode) or 1(wireless mode)>\n");
			return 0;
		} else {
			printf("invalid option %s\n", optarg);
			printf("usage: display_sink -t <tcp or udp> -m <0(ethernet mode) or 1(wireless mode)>\n");
			return -1;
		}
	}

	return display_sink();
}

static int stop_sink_cmd(int argc, char *argv[])
{
	if (!sink_app.running) {
		printf("display_sink is not running\n");
		return 0;
	}
	sink_cleanup(&sink_app);
	console_run_cmd("wifi hostapd_cli -i wlan0 terminate");
	printf("display_sink stopped\n");
	return 0;
}

static int display_sink_main_stop(int argc, char *argv[])
{
	if (!sink_app.running) {
		printf("display_sink is not running\n");
		return 0;
	}
	sink_cleanup(&sink_app);
	printf("display_sink stopped\n");
	return 0;
}

#ifdef BR2_PACKAGE_HDMI_WIRELESS_AUTO_START
int display_sink_auto_start(void)
{
	printf("display_sink_auto_start\n");
#ifdef BR2_PACKAGE_HDMI_WIRELESS_SSID
	ssid = BR2_PACKAGE_HDMI_WIRELESS_SSID;
#endif
#ifdef BR2_PACKAGE_HDMI_WIRELESS_PASSWORD
	password = BR2_PACKAGE_HDMI_WIRELESS_PASSWORD;
#endif
	#if BR2_PACKAGE_HDMI_WIRELESS_MODE_WIRELESS
	wireless_mode = WIRELESS_MODE;
	#else
	wireless_mode = ETHERNET_MODE;
	#endif
	#if BR2_PACKAGE_HDMI_WIRELSS_DISPLAY_TCP
	strncpy(s_sink_transport, "tcp", sizeof(s_sink_transport) - 1);
	s_sink_transport[sizeof(s_sink_transport) - 1] = '\0';
	#elif BR2_PACKAGE_HDMI_WIRELSS_DISPLAY_UDP
	strncpy(s_sink_transport, "udp", sizeof(s_sink_transport) - 1);
	s_sink_transport[sizeof(s_sink_transport) - 1] = '\0';
	#endif
	return display_sink();
}
__initcall(display_sink_auto_start)
#endif
CONSOLE_CMD(display_sink, NULL, display_sink_main, CONSOLE_CMD_MODE_SELF, "HDMI wireless display sink (blocking). Usage: display_sink [-t tcp|udp] [-h]. Use display_sink_stop to stop")
CONSOLE_CMD(display_sink_stop, NULL, display_sink_main_stop, CONSOLE_CMD_MODE_SELF, "Stop to display_sink")
CONSOLE_CMD(start_sink, NULL, start_sink_cmd, CONSOLE_CMD_MODE_SELF, "Start display sink in background. Usage: start_sink [-t tcp|udp] [-m 0|1] [-h]. -m: 0=ethernet, 1=wireless")
CONSOLE_CMD(stop_sink, NULL, stop_sink_cmd, CONSOLE_CMD_MODE_SELF, "Stop the running display sink")
#endif
