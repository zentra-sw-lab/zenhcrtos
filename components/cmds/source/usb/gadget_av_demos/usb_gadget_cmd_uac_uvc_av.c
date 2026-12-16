/*
 * AV 复合 Gadget Demo（v2 API）
 *
 * 组合 UVC MJPEG + UAC Mic + UAC Speaker：
 *   - UVC : 使用 hcplayer 解码媒体文件并转码为 MJPEG 帧，逻辑与 uvc_mjpg 保持一致；
 *   - UAC Mic : 生成 16bit 递增 pattern，便于 PC 端录制校验；
 *   - UAC Spk : 占位实现，丢弃 Host 下发 PCM，仅统计字节数并打印。
 *
 * 命令：
 *   av_demo init   -p <usb_port> [--uvc] [--mic] [--spk] [-r WxH] [-F fps]
 *   av_demo play   <video_file>    (启用 --uvc 后使用)
 *   av_demo stop                   (停止视频播放)
 *   av_demo deinit
 */

#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <unistd.h>
#include <getopt.h>
#include <string.h>
#include <limits.h>

#include <kernel/lib/console.h>
#include <kernel/elog.h>
#include <kernel/drivers/hcusb.h>
#include <kernel/drivers/hcusb_gadget_uvc_uac.h>

#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <freertos/semphr.h>
#include <freertos/queue.h>
#include <pthread.h>
#include <ffplayer.h>

#include <hcuapi/common.h>
#include <hcuapi/avsync.h>
#include <hcuapi/snd.h>
#include <hcuapi/dumpstack.h>
#include <hcuapi/dis.h>
#include <hcuapi/codec_id.h>
#include <hcuapi/vidsink.h>

/* ========================================================================== */
/* 全局控制状态                                                                */
/* ========================================================================== */

static int g_av_usb_port = 0;
static int g_enable_uvc  = 0;
static int g_enable_mic  = 0;
static int g_enable_spk  = 0;

static struct uvc_stream_context    g_uvc_ctx;
static struct uac_microphone_context g_mic_ctx;
static struct uac_speaker_context    g_spk_ctx;

/* ========================================================================== */
/* 媒体播放器模块（与 uvc_mjpg 保持一致）                                      */
/* ========================================================================== */

#define MP_GET_JPG_SUCCESS      0
#define MP_ERR_GET_JPG_TIMEOUT  -1
#define MP_ERR_GET_JPG_FAIL     -2
#define MP_ERR_NOT_READY        -3

struct frame_stats {
	unsigned long total_frames;
	unsigned long success_frames;
	unsigned long timeout_frames;
	unsigned long error_frames;
};

static struct frame_stats  g_frame_stats;
static struct timeval      g_last_frame_time = {0, 0};
static uint32_t            g_frame_interval_ms = 33; /* default 30fps */

typedef struct mediaplayer {
	void *player;
	int   idx;
} mediaplayer;

static mediaplayer    *g_mp              = NULL;
static QueueHandle_t   g_msgid           = NULL;
static bool            g_mpabort         = false;
static pthread_mutex_t g_mutex           = PTHREAD_MUTEX_INITIALIZER;
static pthread_t       msg_rcv_thread_id = 0;
static int             g_idx             = 0;
static uint8_t        *g_frame_buf       = NULL;
static size_t          g_frame_buf_size  = 0;
static char           *g_url             = NULL;

/* ========================= 异步快照 ========================= */

struct snap_item {
	uint8_t          *data;
	int               size;
	char              path[PATH_MAX];
	struct snap_item *next;
};

static struct {
	pthread_t        tid;
	pthread_mutex_t  lock;
	pthread_cond_t   cond;
	struct snap_item *head;
	struct snap_item *tail;
	int               quit;
	unsigned long     snap_index;
	int               started;
} g_snap = {
	.lock = PTHREAD_MUTEX_INITIALIZER,
	.cond = PTHREAD_COND_INITIALIZER,
	.head = NULL,
	.tail = NULL,
};

static void *snapshot_thread(void *arg)
{
	(void)arg;
	while (1) {
		pthread_mutex_lock(&g_snap.lock);
		while (!g_snap.quit && !g_snap.head)
			pthread_cond_wait(&g_snap.cond, &g_snap.lock);
		if (g_snap.quit && !g_snap.head) {
			pthread_mutex_unlock(&g_snap.lock);
			break;
		}
		struct snap_item *item = g_snap.head;
		g_snap.head = item->next;
		if (!g_snap.head) g_snap.tail = NULL;
		pthread_mutex_unlock(&g_snap.lock);

		FILE *fp = fopen(item->path, "wb");
		if (fp) {
			fwrite(item->data, 1, item->size, fp);
			fclose(fp);
			printf("[av_demo] snapshot: %s (%d B)\n", item->path, item->size);
		}
		free(item->data);
		free(item);
	}
	return NULL;
}

static void snapshot_start_if_needed(void)
{
	if (g_snap.started) return;
	g_snap.quit = 0;
	g_snap.head = g_snap.tail = NULL;
	g_snap.snap_index = 0;
	pthread_attr_t attr;
	pthread_attr_init(&attr);
	pthread_attr_setstacksize(&attr, 0x2000);
	if (pthread_create(&g_snap.tid, &attr, snapshot_thread, NULL) == 0)
		g_snap.started = 1;
	pthread_attr_destroy(&attr);
}

static void snapshot_stop(void)
{
	if (!g_snap.started) return;
	pthread_mutex_lock(&g_snap.lock);
	g_snap.quit = 1;
	pthread_cond_signal(&g_snap.cond);
	pthread_mutex_unlock(&g_snap.lock);
	pthread_join(g_snap.tid, NULL);
	g_snap.started = 0;
	struct snap_item *c, *n;
	for (c = g_snap.head; c; c = n) { n = c->next; free(c->data); free(c); }
	g_snap.head = g_snap.tail = NULL;
}

static const char *snapshot_dir(char *buf, size_t buflen)
{
	if (g_url && strchr(g_url, '/')) {
		strncpy(buf, g_url, buflen - 1);
		buf[buflen - 1] = '\0';
		char *s = strrchr(buf, '/');
		if (s && s != buf) { *s = '\0'; return buf; }
	}
	strncpy(buf, "/tmp", buflen - 1);
	buf[buflen - 1] = '\0';
	return buf;
}

static void enqueue_snapshot(uint8_t *frame, int frame_sz)
{
	if (!frame || frame_sz <= 0) return;
	struct snap_item *item = calloc(1, sizeof(*item));
	if (!item) return;
	item->data = malloc(frame_sz);
	if (!item->data) { free(item); return; }
	memcpy(item->data, frame, frame_sz);
	item->size = frame_sz;
	char dirbuf[PATH_MAX];
	snprintf(item->path, sizeof(item->path), "%s/av_snap_%06lu.jpg",
		 snapshot_dir(dirbuf, sizeof(dirbuf)), g_snap.snap_index++);
	pthread_mutex_lock(&g_snap.lock);
	if (g_snap.tail) g_snap.tail->next = item; else g_snap.head = item;
	g_snap.tail = item;
	pthread_cond_signal(&g_snap.cond);
	pthread_mutex_unlock(&g_snap.lock);
}

/* ========================= 前向声明 ========================= */

static int mp_stop(int argc, char *argv[]);
static int play_uri(char *uri);

/* ========================= 消息线程 ========================= */

static void *msg_recv_thread(void *arg)
{
	HCPlayerMsg msg;
	mediaplayer *mp = NULL;
	(void)arg;

	while (!g_mpabort) {
		if (xQueueReceive((QueueHandle_t)g_msgid, (void *)&msg, -1) != pdPASS) {
			if (!g_mpabort) usleep(5000);
			continue;
		}
		if (g_mpabort) break;

		pthread_mutex_lock(&g_mutex);
		mp = msg.user_data;
		if (!g_mp || mp->idx != g_mp->idx) {
			pthread_mutex_unlock(&g_mutex);
			continue;
		}

		if (msg.type == HCPLAYER_MSG_STATE_EOS) {
			printf("[av_demo] player EOS\n");
			if (mp) {
				pthread_mutex_unlock(&g_mutex);
				mp_stop(0, NULL);
				pthread_mutex_lock(&g_mutex);
			}
			if (g_url) {
				pthread_mutex_unlock(&g_mutex);
				printf("[av_demo] loop play %s\n", g_url);
				play_uri(g_url);
				pthread_mutex_lock(&g_mutex);
			}
		} else if (msg.type == HCPLAYER_MSG_OPEN_FILE_FAILED
			   || msg.type == HCPLAYER_MSG_UNSUPPORT_FORMAT
			   || msg.type == HCPLAYER_MSG_ERR_UNDEFINED) {
			printf("[av_demo] player error (%d)\n", (int)msg.type);
			if (mp) {
				pthread_mutex_unlock(&g_mutex);
				mp_stop(0, NULL);
				pthread_mutex_lock(&g_mutex);
			}
		} else if (msg.type == HCPLAYER_MSG_STATE_PLAYING) {
			printf("[av_demo] player playing\n");
		} else if (msg.type == HCPLAYER_MSG_BUFFERING) {
			printf("[av_demo] player buffering %d\n", msg.val);
		} else if (msg.type == HCPLAYER_MSG_READ_TIMEOUT) {
			printf("[av_demo] player read timeout\n");
		} else {
			printf("[av_demo] player msg %d\n", (int)msg.type);
		}

		pthread_mutex_unlock(&g_mutex);
	}
	return NULL;
}

/* ========================= mp_* API ========================= */

/* play_uri：调用方持锁，此函数不加锁 */
static int play_uri(char *uri)
{
	HCPlayerInitArgs init_args = {0};

	g_mp = malloc(sizeof(mediaplayer));
	if (!g_mp) { printf("[av_demo] malloc g_mp err\n"); return -1; }
	memset(g_mp, 0, sizeof(mediaplayer));

	g_mp->idx             = g_idx++;
	init_args.uri         = uri;
	init_args.msg_id      = (int)g_msgid;
	init_args.user_data   = g_mp;
	init_args.sync_type   = HCPLAYER_AUDIO_MASTER;
	init_args.transcode_config.b_enable = 1;

	g_mp->player = hcplayer_create(&init_args);
	if (!g_mp->player) { free(g_mp); g_mp = NULL; return -1; }

	hcplayer_play(g_mp->player);
	return 0;
}

static int mp_init(void)
{
	g_mpabort = false;
	g_frame_buf_size = 200 * 1024;
	g_frame_buf = malloc(g_frame_buf_size);
	if (!g_frame_buf) {
		printf("[av_demo] Cannot malloc frame buffer\n");
		return -1;
	}
	if (!g_msgid) {
		g_msgid = xQueueCreate((UBaseType_t)configPLAYER_QUEUE_LENGTH,
				       sizeof(HCPlayerMsg));
		if (!g_msgid) {
			printf("[av_demo] create msg queue failed\n");
			free(g_frame_buf); g_frame_buf = NULL;
			return -1;
		}
	}
	if (!msg_rcv_thread_id) {
		pthread_attr_t attr;
		pthread_attr_init(&attr);
		pthread_attr_setstacksize(&attr, 0x2000);
		if (pthread_create(&msg_rcv_thread_id, &attr, msg_recv_thread, NULL) != 0) {
			printf("[av_demo] create msg thread failed\n");
			vQueueDelete(g_msgid); g_msgid = NULL;
			free(g_frame_buf); g_frame_buf = NULL;
			return -1;
		}
		pthread_attr_destroy(&attr);
	}
	snapshot_start_if_needed();
	memset(&g_frame_stats, 0, sizeof(g_frame_stats));
	return 0;
}

/* mp_stop：自己加锁，可被命令行和消息线程（在解锁后）调用 */
static int mp_stop(int argc, char *argv[])
{
	(void)argc; (void)argv;
	pthread_mutex_lock(&g_mutex);
	if (g_mp) {
		if (g_mp->player) { hcplayer_stop(g_mp->player); g_mp->player = NULL; }
		free(g_mp); g_mp = NULL;
	}
	pthread_mutex_unlock(&g_mutex);
	return 0;
}

static int mp_deinit(void)
{
	mp_stop(0, NULL);
	g_mpabort = true;
	if (msg_rcv_thread_id) {
		HCPlayerMsg msg;
		msg.type = HCPLAYER_MSG_UNDEFINED;
		if (g_msgid) xQueueSendToBack((QueueHandle_t)g_msgid, &msg, 0);
		pthread_join(msg_rcv_thread_id, NULL);
		msg_rcv_thread_id = 0;
	}
	if (g_msgid) { vQueueDelete(g_msgid); g_msgid = NULL; }
	free(g_frame_buf); g_frame_buf = NULL; g_frame_buf_size = 0;
	snapshot_stop();
	if (g_url) { free(g_url); g_url = NULL; }
	return 0;
}

/* ========================= 从播放器取 JPEG ========================= */

static int get_jpg_from_mp(uint8_t **frame, int *frame_sz, int timeout_ms)
{
	AvPktHd hdr = {0};
	void *data = g_frame_buf;
	int retry_count = 0;
	const int max_retries = (timeout_ms > 0) ? (timeout_ms / 2) : 5;
	struct timeval start_time, current_time;
	unsigned long elapsed_us;

	if (!g_frame_buf) return MP_ERR_NOT_READY;

	pthread_mutex_lock(&g_mutex);
	if (g_mpabort || !g_mp) {
		pthread_mutex_unlock(&g_mutex);
		g_frame_stats.error_frames++;
		return MP_ERR_NOT_READY;
	}

	gettimeofday(&start_time, NULL);

	while (retry_count < max_retries) {
		if (hcplayer_read_transcoded_picture(g_mp->player, &hdr, sizeof(AvPktHd))
		    == sizeof(AvPktHd))
			break;
		gettimeofday(&current_time, NULL);
		elapsed_us = (current_time.tv_sec - start_time.tv_sec) * 1000000UL
			   + (current_time.tv_usec - start_time.tv_usec);
		if (timeout_ms > 0 && elapsed_us > (unsigned long)timeout_ms * 1000) {
			pthread_mutex_unlock(&g_mutex);
			g_frame_stats.timeout_frames++;
			return MP_ERR_GET_JPG_TIMEOUT;
		}
		usleep(2000);
		retry_count++;
	}
	if (retry_count >= max_retries) {
		pthread_mutex_unlock(&g_mutex);
		g_frame_stats.timeout_frames++;
		return MP_ERR_GET_JPG_TIMEOUT;
	}
	if (hdr.size == 0) { pthread_mutex_unlock(&g_mutex); return MP_ERR_GET_JPG_TIMEOUT; }

	if (hdr.size > g_frame_buf_size) {
		size_t new_size = ((hdr.size * 120UL / 100 + 4095UL) & ~(size_t)4095UL);
		if (new_size > 2 * 1024 * 1024) {
			pthread_mutex_unlock(&g_mutex);
			g_frame_stats.error_frames++;
			return MP_ERR_GET_JPG_FAIL;
		}
		uint8_t *nb = realloc(g_frame_buf, new_size);
		if (!nb) { pthread_mutex_unlock(&g_mutex); g_frame_stats.error_frames++; return MP_ERR_GET_JPG_FAIL; }
		g_frame_buf = nb; g_frame_buf_size = new_size; data = nb;
	}

	retry_count = 0;
	while (retry_count < max_retries) {
		if (hcplayer_read_transcoded_picture(g_mp->player, data, hdr.size)
		    == hdr.size) {
			*frame = data;
			*frame_sz = hdr.size;
			g_frame_stats.total_frames++;
			g_frame_stats.success_frames++;
			pthread_mutex_unlock(&g_mutex);
			return MP_GET_JPG_SUCCESS;
		}
		gettimeofday(&current_time, NULL);
		elapsed_us = (current_time.tv_sec - start_time.tv_sec) * 1000000UL
			   + (current_time.tv_usec - start_time.tv_usec);
		if (timeout_ms > 0 && elapsed_us > (unsigned long)timeout_ms * 1000) {
			pthread_mutex_unlock(&g_mutex);
			g_frame_stats.timeout_frames++;
			return MP_ERR_GET_JPG_TIMEOUT;
		}
		usleep(2000);
		retry_count++;
	}
	pthread_mutex_unlock(&g_mutex);
	g_frame_stats.timeout_frames++;
	return MP_ERR_GET_JPG_TIMEOUT;
}

/* ========================================================================== */
/* UVC 回调（MJPEG，与 uvc_mjpg 一致）                                        */
/* ========================================================================== */

static int av_uvc_get_frame(struct uvc_stream_context *ctx,
			    uint8_t **frame, int *frame_sz)
{
	static unsigned long consecutive_timeouts;
	static unsigned long snap_counter;
	struct timeval current_time;

	/* 格式验证：确保当前格式是 MJPEG */
	if (ctx && ctx->config.format_type != UVC_FORMAT_MJPEG) {
		printf("[uvc_mjpg] ERROR: Format mismatch! Expected MJPEG, "
		       "but got format_type=0x%02X, format_index=%u\n",
		       ctx->config.format_type, ctx->config.format_index);
		*frame = NULL;
		*frame_sz = 0;
		return -1;
	}

	gettimeofday(&current_time, NULL);
	if (g_last_frame_time.tv_sec != 0) {
		long elapsed_ms = (current_time.tv_sec - g_last_frame_time.tv_sec) * 1000L
				+ (current_time.tv_usec - g_last_frame_time.tv_usec) / 1000;
		if (elapsed_ms < (long)g_frame_interval_ms) {
			*frame = NULL; *frame_sz = 0;
			return 0;
		}
	}
	g_last_frame_time = current_time;

	int res = get_jpg_from_mp(frame, frame_sz, 33);

	switch (res) {
	case MP_GET_JPG_SUCCESS:
		consecutive_timeouts = 0;
		snap_counter++;
		if (snap_counter % 100 == 0 && *frame && *frame_sz > 0)
			enqueue_snapshot(*frame, *frame_sz);
		break;
	case MP_ERR_GET_JPG_TIMEOUT:
		*frame = NULL; *frame_sz = 0;
		consecutive_timeouts++;
		if (consecutive_timeouts > 10 && (consecutive_timeouts % 50 == 0))
			printf("[av_demo] UVC: consecutive timeouts %lu\n", consecutive_timeouts);
		break;
	default:
		*frame = NULL; *frame_sz = 0;
		break;
	}

	if (g_frame_stats.total_frames > 0 && (g_frame_stats.total_frames % 30) == 0)
		printf("[av_demo] UVC: total=%lu ok=%lu timeout=%lu err=%lu\n",
		       g_frame_stats.total_frames, g_frame_stats.success_frames,
		       g_frame_stats.timeout_frames, g_frame_stats.error_frames);
	return 0;
}

static int av_uvc_on_config_changed(struct uvc_stream_context *ctx,
				    const uvc_stream_config_t *new_cfg)
{
	unsigned long fps = new_cfg->frame_interval ?
			    10000000UL / new_cfg->frame_interval : 0;
	printf("[av_demo] UVC config: %ux%u @%lufps fmt=%u streaming=%s\n",
	       new_cfg->width, new_cfg->height, fps,
	       new_cfg->format_index,
	       new_cfg->is_streaming ? "ON" : "OFF");
	if (new_cfg->is_streaming) {
		memset(&g_frame_stats, 0, sizeof(g_frame_stats));
		g_last_frame_time.tv_sec  = 0;
		g_last_frame_time.tv_usec = 0;
		if (fps > 0 && fps <= 120)
			g_frame_interval_ms = (uint32_t)(1000UL / fps);
	}
	ctx->config = *new_cfg;
	return 0;
}

static int av_uvc_on_stream_switch(struct uvc_stream_context *ctx, bool on)
{
	(void)ctx;
	printf("[av_demo] UVC stream %s\n", on ? "ON" : "OFF");
	return 0;
}

/* ========================================================================== */
/* UAC Mic 回调（16bit 递增 pattern）                                          */
/* ========================================================================== */

static uint32_t g_mic_pattern_seq;
static uint8_t  g_mic_buf[1024];

static int av_mic_get_frame(struct uac_microphone_context *ctx,
			    uint8_t **frame, int *frame_sz)
{
	uint16_t *p16  = (uint16_t *)g_mic_buf;
	uint32_t  rate = ctx->config.sample_rate       ? ctx->config.sample_rate       : 48000;
	uint8_t   ch   = ctx->config.channels           ? ctx->config.channels           : 2;
	uint8_t   bits = ctx->config.bits_per_sample    ? ctx->config.bits_per_sample    : 16;
	int       i, samples;

	if (bits != 16) { *frame = NULL; *frame_sz = 0; return -1; }

	samples = (int)(rate / 1000U);
	if (samples * (int)ch * 2 > (int)sizeof(g_mic_buf))
		samples = (int)(sizeof(g_mic_buf) / ((int)ch * 2));

	for (i = 0; i < samples * (int)ch; i++)
		p16[i] = (uint16_t)((g_mic_pattern_seq * (uint32_t)samples + (uint32_t)i) & 0xFFFFU);
	g_mic_pattern_seq++;

	*frame    = g_mic_buf;
	*frame_sz = samples * (int)ch * 2;
	return 0;
}

static int av_mic_on_config_changed(struct uac_microphone_context *ctx,
				    const uac_microphone_config_t *new_config)
{
	(void)ctx;
	printf("[av_demo] Mic config changed -> %u Hz, %u ch, %u bit, streaming=%d\n",
	       (unsigned int)new_config->sample_rate,
	       (unsigned int)new_config->channels,
	       (unsigned int)new_config->bits_per_sample,
	       new_config->is_streaming ? 1 : 0);
	return 0;
}

static int av_mic_on_stream_switch(struct uac_microphone_context *ctx, bool on)
{
	printf("[av_demo] Mic stream %s (rate=%lu ch=%u bits=%u)\n",
	       on ? "ON" : "OFF",
	       (unsigned long)ctx->config.sample_rate, ctx->config.channels,
	       ctx->config.bits_per_sample);
	if (on) g_mic_pattern_seq = 0;
	return 0;
}

#ifdef CONFIG_AV_DEMO_ENABLE_SPEAKER

/* ========================================================================== */
/* UAC Speaker 回调（占位：丢弃，仅统计）                                      */
/* ========================================================================== */
static uint64_t g_spk_total_bytes;

static int av_spk_put_frame(struct uac_speaker_context *ctx,
			    uint8_t *frame, int frame_sz)
{
	(void)ctx; (void)frame;
	g_spk_total_bytes += (uint64_t)(unsigned int)frame_sz;
	if ((g_spk_total_bytes & ((1ULL << 15) - 1)) == 0)
		printf("[av_demo] Speaker: received %llu bytes total\n",
		       (unsigned long long)g_spk_total_bytes);
	return 0;
}

static int av_spk_on_config_changed(struct uac_speaker_context *ctx,
				    const uac_speaker_config_t *new_config)
{
	(void)ctx;
	printf("[av_demo] Speaker config changed -> %u Hz, %u ch, %u bit, streaming=%d\n",
	       (unsigned int)new_config->sample_rate,
	       (unsigned int)new_config->channels,
	       (unsigned int)new_config->bits_per_sample,
	       new_config->is_streaming ? 1 : 0);
	return 0;
}

static int av_spk_on_stream_switch(struct uac_speaker_context *ctx, bool on)
{
	printf("[av_demo] Speaker stream %s (rate=%u ch=%u bits=%u)\n",
	       on ? "ON" : "OFF",
	       ctx->config.sample_rate, ctx->config.channels,
	       ctx->config.bits_per_sample);
	if (!on)
		printf("[av_demo] Speaker total %llu bytes\n",
		       (unsigned long long)g_spk_total_bytes);
	return 0;
}
#endif /* CONFIG_AV_DEMO_ENABLE_SPEAKER */

/* ========================================================================== */
/* Demo 主流程                                                                 */
/* ========================================================================== */

static void av_demo_print_help(void)
{
	printf("av_demo: UVC(MJPEG hcplayer) + UAC Mic(pattern) + UAC Spk(placeholder)\n");
	printf("  av_demo init   -p <port> [--uvc] [--mic] [--spk] [-r WxH] [-F fps]\n");
	printf("  av_demo play   <video_file>    (UVC: 播放媒体文件)\n");
	printf("  av_demo stop                   (UVC: 停止播放)\n");
	printf("  av_demo deinit\n");
}

static int av_demo_init(int argc, char **argv)
{
	int opt;
	const char *udc_name = NULL;
	int width = 1920, height = 1080, fps = 30;

	printf("[av_demo] %s %d\n", __FUNCTION__, __LINE__);

	static const struct option long_opts[] = {
		{"uvc", no_argument, NULL, 1},
		{"mic", no_argument, NULL, 2},
		{"spk", no_argument, NULL, 3},
		{NULL,  0,           NULL, 0},
	};

	g_enable_uvc = 0; g_enable_mic = 0; g_enable_spk = 0;
	g_mic_pattern_seq = 0;
#ifdef CONFIG_AV_DEMO_ENABLE_SPEAKER
	g_spk_total_bytes = 0;
#endif
	printf("[av_demo] %s %d\n", __FUNCTION__, __LINE__);

	opterr = 0; optind = 0;
	while ((opt = getopt_long(argc, argv, "hHp:P:r:R:F:", long_opts, NULL)) != -1) {
		switch (opt) {
		case 'h': case 'H': av_demo_print_help(); return 0;
		case 'p': case 'P':
			g_av_usb_port = atoi(optarg);
			udc_name = get_udc_name(g_av_usb_port);
			if (!udc_name) {
				printf("av_demo: invalid -p %s\n", optarg);
				return -1;
			}
			printf("av_demo: use usb#%d\n", g_av_usb_port);
			break;
		case 'r': case 'R': sscanf(optarg, "%dx%d", &width, &height); break;
		case 'F': fps = atoi(optarg); break;
		case 1: g_enable_uvc = 1; break;
		case 2: g_enable_mic = 1; break;
		case 3: g_enable_spk = 1; break;
		default: break;
		}
	}
	printf("[av_demo] %s %d\n", __FUNCTION__, __LINE__);

	if (!udc_name) 
		udc_name = get_udc_name(g_av_usb_port);
	if (!udc_name) {
		 printf("av_demo: UDC name not found\n");
		 return -1; 
	}

	if (!g_enable_uvc && !g_enable_mic && !g_enable_spk) {
		printf("av_demo: nothing enabled, please add --uvc/--mic/--spk\n");
		return -1;
	}

	/* 打印当前 UAC 多档格式，便于调试 */
	if (g_enable_mic || g_enable_spk) {
		uac_mic_format_info_t mic_fmts[UAC1_MIC_FORMAT_COUNT];
		uac_spk_format_info_t spk_fmts[UAC1_SPK_FORMAT_COUNT];
		int cnt = 0, i;

		if (g_enable_mic &&
		    hcusb_gadget_uac_enum_mic_formats(mic_fmts, UAC1_MIC_FORMAT_COUNT, &cnt) == 0) {
			printf("av_demo: Mic formats:\n");
			for (i = 0; i < cnt; i++)
				printf("  index=%u (Alt%u): %u Hz %u ch %u bit\n",
				       mic_fmts[i].format_index, mic_fmts[i].format_index,
				       (unsigned)mic_fmts[i].sample_rate,
				       (unsigned)mic_fmts[i].channels,
				       (unsigned)mic_fmts[i].bits_per_sample);
		}
		cnt = 0;
		if (g_enable_spk &&
		    hcusb_gadget_uac_enum_spk_formats(spk_fmts, UAC1_SPK_FORMAT_COUNT, &cnt) == 0) {
			printf("av_demo: Speaker formats:\n");
			for (i = 0; i < cnt; i++)
				printf("  index=%u (Alt%u): %u Hz %u ch %u bit\n",
				       spk_fmts[i].format_index, spk_fmts[i].format_index,
				       (unsigned)spk_fmts[i].sample_rate,
				       (unsigned)spk_fmts[i].channels,
				       (unsigned)spk_fmts[i].bits_per_sample);
		}
	}

	/* UVC 初始化：mp_init + 描述符分辨率 + 注册 stream context */
	if (g_enable_uvc) {
		if (fps > 0 && fps <= 120)
			g_frame_interval_ms = (uint32_t)(1000 / fps);
		g_last_frame_time.tv_sec  = 0;
		g_last_frame_time.tv_usec = 0;

		if (mp_init() != 0) {
			printf("av_demo: mp_init failed\n");
			g_enable_uvc = 0;
			goto skip_uvc;
		}
		if (hcusb_gadget_uvc_set_resolution(2, 1, (uint16_t)width, (uint16_t)height,
						   (uint8_t)fps) != 0) {
			printf("av_demo: uvc_set_resolution failed\n");
			mp_deinit();
			g_enable_uvc = 0;
			goto skip_uvc;
		}
		printf("av_demo: UVC MJPEG %dx%d@%dfps (interval %lu ms)\n",
		       width, height, fps, (unsigned long)g_frame_interval_ms);

		memset(&g_uvc_ctx, 0, sizeof(g_uvc_ctx));
		g_uvc_ctx.get_frame         = av_uvc_get_frame;
		g_uvc_ctx.on_config_changed = av_uvc_on_config_changed;
		g_uvc_ctx.on_stream_switch  = av_uvc_on_stream_switch;
		if (hcusb_gadget_uvc_register_stream(&g_uvc_ctx) != 0) {
			printf("av_demo: uvc_register_stream failed\n");
			mp_deinit();
			g_enable_uvc = 0;
		}
	}
skip_uvc:

	/* UAC Mic */
	if (g_enable_mic) {
		memset(&g_mic_ctx, 0, sizeof(g_mic_ctx));
		g_mic_ctx.get_frame         = av_mic_get_frame;
		g_mic_ctx.on_config_changed = av_mic_on_config_changed;
		g_mic_ctx.on_stream_switch  = av_mic_on_stream_switch;
		if (hcusb_gadget_uac_register_microphone(&g_mic_ctx) != 0) {
			printf("av_demo: register_microphone failed\n");
			g_enable_mic = 0;
		}
	}

	/* UAC Speaker */
#ifdef CONFIG_AV_DEMO_ENABLE_SPEAKER
	if (g_enable_spk) {
		memset(&g_spk_ctx, 0, sizeof(g_spk_ctx));
		g_spk_ctx.put_frame         = av_spk_put_frame;
		g_spk_ctx.on_config_changed = av_spk_on_config_changed;
		g_spk_ctx.on_stream_switch  = av_spk_on_stream_switch;
		if (hcusb_gadget_uac_register_speaker(&g_spk_ctx) != 0) {
			printf("av_demo: register_speaker failed\n");
			g_enable_spk = 0;
		}
	}
#else
	g_enable_spk = 0;
#endif /* CONFIG_AV_DEMO_ENABLE_SPEAKER */

	/* AV 复合 attach */
	if (hcusb_gadget_av_init_v2(udc_name) != 0) {
		printf("av_demo: av_init_v2 failed\n");
		if (g_enable_uvc) { hcusb_gadget_uvc_unregister_stream(&g_uvc_ctx); mp_deinit(); }
		if (g_enable_mic) hcusb_gadget_uac_unregister_microphone(&g_mic_ctx);
#ifdef CONFIG_AV_DEMO_ENABLE_SPEAKER
		if (g_enable_spk) hcusb_gadget_uac_unregister_speaker(&g_spk_ctx);
#endif
		return -1;
	}

	hcusb_set_mode(g_av_usb_port, MUSB_PERIPHERAL);
	printf("av_demo: init done (uvc=%d mic=%d spk=%d)\n",
	       g_enable_uvc, g_enable_mic, g_enable_spk);
	return 0;
}

static int av_demo_play(int argc, char **argv)
{
	int ret;

	if (!g_enable_uvc) {
		printf("av_demo play: UVC not enabled (add --uvc to init)\n");
		return -1;
	}
	if (argc < 2) {
		printf("av_demo play: need <video_file>\n");
		return -1;
	}
	if (!g_msgid) {
		printf("av_demo play: player not ready, call init first\n");
		return -1;
	}
	if (g_url) { free(g_url); g_url = NULL; }
	g_url = strdup(argv[1]);

	pthread_mutex_lock(&g_mutex);
	ret = play_uri(argv[1]);
	pthread_mutex_unlock(&g_mutex);

	if (ret == 0) printf("av_demo: playing %s\n", argv[1]);
	return ret;
}

static int av_demo_stop(int argc, char **argv)
{
	(void)argc; (void)argv;
	if (!g_enable_uvc) { printf("av_demo stop: UVC not enabled\n"); return 0; }
	return mp_stop(0, NULL);
}

static int av_demo_deinit(int argc, char **argv)
{
	(void)argc; (void)argv;

	hcusb_gadget_av_deinit_v2();

	if (g_enable_uvc) {
		hcusb_gadget_uvc_unregister_stream(&g_uvc_ctx);
		mp_deinit();
		g_enable_uvc = 0;
	}
	if (g_enable_mic) {
		hcusb_gadget_uac_unregister_microphone(&g_mic_ctx);
		g_enable_mic = 0;
	}
#ifdef CONFIG_AV_DEMO_ENABLE_SPEAKER
	if (g_enable_spk) {
		hcusb_gadget_uac_unregister_speaker(&g_spk_ctx);
		g_enable_spk = 0;
	}
#endif /* CONFIG_AV_DEMO_ENABLE_SPEAKER */

	hcusb_set_mode(g_av_usb_port, MUSB_HOST);
	printf("av_demo: deinit done\n");
	return 0;
}

CONSOLE_CMD(av_demo, NULL,      NULL,            CONSOLE_CMD_MODE_SELF, "AV composite gadget demo (UVC MJPEG + UAC)")
CONSOLE_CMD(init,    "av_demo", av_demo_init,    CONSOLE_CMD_MODE_SELF, "Init AV composite gadget")
CONSOLE_CMD(play,    "av_demo", av_demo_play,    CONSOLE_CMD_MODE_SELF, "Play video file (UVC MJPEG)")
CONSOLE_CMD(stop,    "av_demo", av_demo_stop,    CONSOLE_CMD_MODE_SELF, "Stop video playback")
CONSOLE_CMD(deinit,  "av_demo", av_demo_deinit,  CONSOLE_CMD_MODE_SELF, "Deinit AV composite gadget")
