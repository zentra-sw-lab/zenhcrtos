#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <unistd.h>
#include <getopt.h>
#include <string.h>

#include <kernel/lib/console.h>
#include <kernel/elog.h>
#include <kernel/drivers/hcusb.h>
#include <kernel/drivers/hcusb_gadget_uvc.h>

#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <freertos/semphr.h>
#include <freertos/queue.h>
#include <pthread.h>
#include <ffplayer.h>
#include <limits.h>

#include <hcuapi/common.h>
#include <hcuapi/avsync.h>
#include <hcuapi/snd.h>
#include <hcuapi/dumpstack.h>
#include <hcuapi/dis.h>
#include <hcuapi/codec_id.h>
#include <hcuapi/vidsink.h>

/*
 * ============================================================================
 * UVC Gadget MJPEG 示例代码 (使用新抽象层 API)
 * ============================================================================
 *
 * 本示例展示了如何使用 UVC Gadget Stream Context API 实现 MJPEG 视频流传输。
 *
 * 核心功能：
 * - 使用媒体播放器解码视频文件并转码为 MJPEG 格式
 * - 通过 USB UVC 协议将 MJPEG 视频流传输到 PC
 * - 支持帧率控制和动态缓冲区管理
 * - 支持异步快照保存功能（每100帧保存一帧）
 *
 * 使用流程：
 * 1. 初始化：uvc_mjpg init [-p <usb_port>] [-r <WxH>] [-F <fps>]
 * 2. 播放：uvc_mjpg play <media_file>
 * 3. 停止：uvc_mjpg stop
 * 4. 清理：uvc_mjpg deinit
 *
 * 使用示例：
 *   # 初始化 UVC MJPEG（USB端口0，1920x1080@30fps）
 *   uvc_mjpg init -p 0 -r 1920x1080 -F 30
 *
 *   # 播放媒体文件（支持多种格式，如 MP4、AVI 等）
 *   uvc_mjpg play /media/sda1/video.mp4
 *
 *   # 停止播放
 *   uvc_mjpg stop
 *
 *   # 清理资源
 *   uvc_mjpg deinit
 *
 * 关键 API 使用（推荐顺序，以 init_v2 + set_mode 结尾）：
 * 1. hcusb_gadget_uvc_set_resolution() - 设置格式参数
 * 2. hcusb_gadget_uvc_register_stream() - 注册 Stream Context（可在 init_v2 之前调用）
 * 3. hcusb_gadget_uvc_init_v2() - 初始化 UVC Gadget
 * 4. hcusb_set_mode() - 切换到 Peripheral 模式
 *
 * 回调函数说明：
 * - get_frame: 必须实现，驱动层调用此函数获取帧数据
 * - on_config_changed: 可选，配置变更时通知（如分辨率、帧率变化）
 * - on_stream_switch: 可选，流开关时通知（PC开启/关闭流）
 *
 * 架构说明：
 * - 媒体播放器：使用 hcplayer 解码视频文件并转码为 MJPEG
 * - 动态缓冲区：根据帧大小动态扩展缓冲区（最大2MB）
 * - 快照功能：异步保存快照到文件系统（每100帧保存一帧）
 * - 消息线程：处理媒体播放器的消息（EOS、错误等）
 *
 * 注意事项：
 * - 媒体播放器会自动将视频转码为 MJPEG 格式
 * - 缓冲区会根据帧大小动态扩展，避免内存浪费
 * - 帧率控制通过时间戳实现，确保符合配置的帧率
 * - 格式验证在 get_frame 中进行，防止发送错误格式的数据
 *
 * ============================================================================
 */

static void usbd_uvc_help_info(void)
{
	printf("[uvc_mjpg] usage example :\n");
	printf("[uvc_mjpg]         uvc_mjpg init -p 0  ## usb#0 as MJPEG media player\n");
	printf("[uvc_mjpg]         uvc_mjpg init -p 1  ## usb#1 as MJPEG media player\n");
}

#define MP_GET_JPG_SUCCESS       0
#define MP_ERR_GET_JPG_TIMEOUT  -1
#define MP_ERR_GET_JPG_FAIL     -2
#define MP_ERR_NOT_READY        -3

/* 统计信息 */
struct frame_stats {
	unsigned long total_frames;
	unsigned long success_frames;
	unsigned long timeout_frames;
	unsigned long error_frames;
	unsigned long empty_frames;
	unsigned long last_frame_time_us;
};

static struct frame_stats g_frame_stats = {0};

/* UVC Stream Context (V2 API) */
static struct uvc_stream_context g_uvc_stream_ctx;
static int g_uvc_usb_port = 0;

/* 帧率控制 */
static struct timeval g_last_frame_time = {0, 0};
static uint32_t g_frame_interval_ms = 33;  /* 默认 30fps (1000/30 ≈ 33ms) */

/* ============================================================================
 * 媒体播放器模块
 * ============================================================================
 * 
 * 功能说明：
 * - 使用 hcplayer 解码视频文件（支持多种格式：MP4、AVI 等）
 * - 自动将视频转码为 MJPEG 格式
 * - 通过消息队列接收播放器状态（EOS、错误等）
 * - 支持循环播放（文件结束时自动重新播放）
 * 
 * 关键函数：
 * - mp_init(): 初始化媒体播放器（创建消息队列、启动线程等）
 * - mp_play(): 播放媒体文件
 * - mp_stop(): 停止播放
 * - mp_deinit(): 清理资源
 * - get_jpg_from_mp(): 从媒体播放器获取 MJPEG 帧数据
 * ============================================================================
 */

static int mp_stop(int argc, char *argv[]);
static int mp_play(int argc, char *argv[]);
static int mp_deinit(void);
static int mp_init(void);
static int play_uri(char *uri);

typedef struct mediaplayer {
	void *player;
	int idx;
} mediaplayer;

static mediaplayer *g_mp = NULL;
static QueueHandle_t g_msgid = NULL;   // message
static bool g_mpabort = false;
static pthread_mutex_t g_mutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_t msg_rcv_thread_id = 0;
static pthread_t video_read_thread_id = 0;
static int g_idx = 0;
static uint8_t *g_frame_buf = NULL;
static size_t g_frame_buf_size = 0;  /* 当前缓冲区大小 */
static char *g_url = NULL;
// static FILE *g_file = NULL;

/* ============================================================================
 * 异步快照保存模块
 * ============================================================================
 * 
 * 功能说明：
 * - 每100帧自动保存一帧快照到文件系统
 * - 使用异步线程处理，不阻塞主流程
 * - 快照文件保存在媒体文件所在目录，文件名格式：uvc_snap_XXXXXX.jpg
 * 
 * 注意：这是可选功能，不影响核心的 UVC 流传输功能
 * ============================================================================
 */

struct snap_item {
	uint8_t *data;
	int size;
	char path[PATH_MAX];
	struct snap_item *next;
};

static struct {
	pthread_t tid;
	pthread_mutex_t lock;
	pthread_cond_t cond;
	struct snap_item *head;
	struct snap_item *tail;
	int quit;
	unsigned long snap_index;
	int started;
} g_snap = {
	.lock = PTHREAD_MUTEX_INITIALIZER,
	.cond = PTHREAD_COND_INITIALIZER,
	.head = NULL,
};

static void *snapshot_thread(void *arg)
{
	(void)arg;
	while (1) {
		pthread_mutex_lock(&g_snap.lock);
		while (!g_snap.quit && g_snap.head == NULL)
			pthread_cond_wait(&g_snap.cond, &g_snap.lock);

		if (g_snap.quit && g_snap.head == NULL) {
			pthread_mutex_unlock(&g_snap.lock);
			break;
		}

		struct snap_item *item = g_snap.head;
		if (item) {
			g_snap.head = item->next;
			if (g_snap.head == NULL)
				g_snap.tail = NULL;
		}
		pthread_mutex_unlock(&g_snap.lock);

		if (item) {
			FILE *fp = fopen(item->path, "wb");
			if (fp) {
				fwrite(item->data, 1, item->size, fp);
				fclose(fp);
				printf("[uvc_mjpg] snapshot saved: %s (%d bytes)\n",
				       item->path, item->size);
			} else {
				printf("[uvc_mjpg] snapshot save failed: %s\n",
				       item->path);
			}
			free(item->data);
			free(item);
		}
	}
	return NULL;
}

static void snapshot_start_if_needed(void)
{
	if (g_snap.started)
		return;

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
	if (!g_snap.started)
		return;

	pthread_mutex_lock(&g_snap.lock);
	g_snap.quit = 1;
	pthread_cond_signal(&g_snap.cond);
	pthread_mutex_unlock(&g_snap.lock);

	pthread_join(g_snap.tid, NULL);
	g_snap.started = 0;

	/* cleanup pending items */
	struct snap_item *cur, *next;
	for (cur = g_snap.head; cur; cur = next) {
		next = cur->next;
		free(cur->data);
		free(cur);
	}
	g_snap.head = g_snap.tail = NULL;
}

static const char *snapshot_dir(char *buf, size_t buflen)
{
	if (g_url && strchr(g_url, '/')) {
		strncpy(buf, g_url, buflen - 1);
		buf[buflen - 1] = '\0';
		char *slash = strrchr(buf, '/');
		if (slash && slash != buf) {
			*slash = '\0';
			return buf;
		}
	}
	strncpy(buf, "/tmp", buflen - 1);
	buf[buflen - 1] = '\0';
	return buf;
}

static void enqueue_snapshot(uint8_t *frame, int frame_sz)
{
	if (!frame || frame_sz <= 0)
		return;

	snapshot_start_if_needed();

	struct snap_item *item = calloc(1, sizeof(struct snap_item));
	if (!item) {
		printf("[uvc_mjpg] snapshot alloc item failed\n");
		return;
	}

	item->data = malloc(frame_sz);
	if (!item->data) {
		printf("[uvc_mjpg] snapshot alloc data failed\n");
		free(item);
		return;
	}
	memcpy(item->data, frame, frame_sz);
	item->size = frame_sz;

	char dirbuf[PATH_MAX];
	const char *dir = snapshot_dir(dirbuf, sizeof(dirbuf));
	snprintf(item->path, sizeof(item->path),
		 "%s/uvc_snap_%06lu.jpg", dir, g_snap.snap_index++);

	pthread_mutex_lock(&g_snap.lock);
	if (g_snap.tail)
		g_snap.tail->next = item;
	else
		g_snap.head = item;
	g_snap.tail = item;
	pthread_cond_signal(&g_snap.cond);
	pthread_mutex_unlock(&g_snap.lock);
}

static void *msg_recv_thread(void *arg)
{
	HCPlayerMsg msg;
	mediaplayer *mp = NULL;
	(void)arg;

	while(!g_mpabort) {

		if (xQueueReceive((QueueHandle_t)g_msgid, (void *)&msg, -1) != pdPASS)
		{
			if (!g_mpabort) {
				printf("[uvc_mjpg] msg_recv_thread err\n");
				usleep(5000);
			}
			continue;
		}

		if (g_mpabort)
			break;

		pthread_mutex_lock(&g_mutex);

		mp = msg.user_data;
		if (mp->idx != g_mp->idx) {
			pthread_mutex_unlock(&g_mutex);
			continue;
		}

		if (msg.type == HCPLAYER_MSG_STATE_EOS)
		{
			printf("[uvc_mjpg] app get eos\n");
			if (mp) {
				pthread_mutex_unlock(&g_mutex);
				mp_stop(0, NULL);
				pthread_mutex_lock(&g_mutex);
			}
			if(g_url) {
				pthread_mutex_unlock(&g_mutex);
				printf("[uvc_mjpg] play %s\n", g_url);
				play_uri(g_url);
				pthread_mutex_lock(&g_mutex);
			}
		} else if (msg.type == HCPLAYER_MSG_OPEN_FILE_FAILED
			|| msg.type == HCPLAYER_MSG_UNSUPPORT_FORMAT
			|| msg.type == HCPLAYER_MSG_ERR_UNDEFINED) {
			printf ("err happend, stop it\n");
			if (mp) {
				pthread_mutex_unlock(&g_mutex);
				mp_stop(0, NULL);
				pthread_mutex_lock(&g_mutex);
			}
		} else if (msg.type == HCPLAYER_MSG_BUFFERING) {
			printf("[uvc_mjpg] buffering %d\n", msg.val);
		} else if (msg.type == HCPLAYER_MSG_STATE_PLAYING) {
			printf("[uvc_mjpg] player playing\n");
		} else if (msg.type == HCPLAYER_MSG_STATE_PAUSED) {
			printf("[uvc_mjpg] player paused\n");
		} else if (msg.type == HCPLAYER_MSG_STATE_READY) {
			printf("[uvc_mjpg] player ready\n");
		} else if (msg.type == HCPLAYER_MSG_READ_TIMEOUT) {
			printf("[uvc_mjpg] player read timeout\n");
		} else if (msg.type == HCPLAYER_MSG_UNSUPPORT_ALL_AUDIO) {
			printf("[uvc_mjpg] no audio track or no supported audio track\n");
		} else if (msg.type == HCPLAYER_MSG_UNSUPPORT_ALL_VIDEO) {
			printf("[uvc_mjpg] no video track or no supported video track\n");
		} else if (msg.type == HCPLAYER_MSG_UNSUPPORT_VIDEO_TYPE) {
			printf("[uvc_mjpg] unsupport video\n");
		} else if (msg.type == HCPLAYER_MSG_UNSUPPORT_AUDIO_TYPE) {
			printf("[uvc_mjpg] unsupport audio\n");
		} else if (msg.type == HCPLAYER_MSG_AUDIO_DECODE_ERR) {
			printf("[uvc_mjpg] audio dec err, audio idx %d\n", msg.val);
		} else if (msg.type == HCPLAYER_MSG_VIDEO_DECODE_ERR) {
			printf("[uvc_mjpg] video dec err, video idx %d\n", msg.val);
		} else {
			printf("[uvc_mjpg] unknow msg %d\n", (int)msg.type);
		}

		pthread_mutex_unlock(&g_mutex);
	}

	return NULL;
}


static int mp_init(void)
{
	g_mpabort = false;

	/* 初始分配200KB缓冲区 */
	g_frame_buf_size = 200 * 1024;
	g_frame_buf = malloc(g_frame_buf_size);
	if(!g_frame_buf) {
		printf("[uvc_mjpg] Cannot malloc enough buffer for capturing jpeg\n");
		return -1;
	}

	if (!g_msgid) {
		g_msgid = xQueueCreate(( UBaseType_t )configPLAYER_QUEUE_LENGTH,
			sizeof(HCPlayerMsg));
		if (!g_msgid) {
			printf ("create msg queue failed\n");
			mp_deinit();
			return -1;
		}
	}

	if (!msg_rcv_thread_id) {
		pthread_attr_t attr;
		pthread_attr_init(&attr);
		pthread_attr_setstacksize(&attr, 0x2000);
		if(pthread_create(&msg_rcv_thread_id, &attr, msg_recv_thread, NULL)) {
			mp_deinit();
			return -1;
		}
	}

	// if (!video_read_thread_id) {
	// 	pthread_attr_t attr;
	// 	pthread_attr_init(&attr);
	// 	pthread_attr_setstacksize(&attr, 0x2000);
	// 	if(pthread_create(&video_read_thread_id, &attr, video_read_thread, NULL)) {
	// 		mp_stop(0, NULL);
	// 		return -1;
	// 	}
	// }

	snapshot_start_if_needed();

	return 0;
}


static int mp_deinit(void)
{
	mp_stop(0, NULL);

	g_mpabort = true;

	// if (video_read_thread_id) {
	// 	pthread_join(video_read_thread_id, NULL);
	// 	video_read_thread_id = 0;
	// }

	if (msg_rcv_thread_id){
		HCPlayerMsg msg;
		msg.type = HCPLAYER_MSG_UNDEFINED;
		if (g_msgid) {
			xQueueSendToBack((QueueHandle_t)g_msgid, &msg, 0);
		}
		pthread_join(msg_rcv_thread_id, NULL);
		msg_rcv_thread_id = 0;
	}

	if (g_msgid) {
		vQueueDelete(g_msgid);
		g_msgid = NULL;
	}

	free(g_frame_buf);
	g_frame_buf = NULL;
	g_frame_buf_size = 0;

	snapshot_stop();

	return 0;
}


static int play_uri(char *uri)
{
	HCPlayerInitArgs init_args = {0};

	g_mp = malloc(sizeof(mediaplayer));
	if (!g_mp) {
		printf("[uvc_mjpg] malloc g_mp err\n");
	}
	if (!g_mp) {
		return -1;
	}
	memset(g_mp, 0, sizeof(mediaplayer));

	g_mp->idx = g_idx++;
	init_args.uri = uri;
	init_args.msg_id = (int)g_msgid;
	init_args.user_data = g_mp;
	init_args.sync_type = HCPLAYER_AUDIO_MASTER;

	#if 0 //TODO: 如果需要旋转的话, 也可以一开始在这里指定旋转
	init_args.rotate_enable = 1;
	init_args.rotate_type = ROTATE_TYPE_90;
	#endif

	init_args.transcode_config.b_enable = 1;

	g_mp->player = hcplayer_create(&init_args);
	if (!g_mp->player) {
		return -1;
	}

	hcplayer_play(g_mp->player);

	return 0;
}



static int mp_play(int argc, char *argv[])
{
	int ret;
	if (argc < 2)
		return -1;

	if (!g_msgid) {
		mp_init();
	}

	pthread_mutex_lock(&g_mutex);
	ret = play_uri(argv[1]);
	pthread_mutex_unlock(&g_mutex);

	return ret;
}


static int mp_stop(int argc, char *argv[])
{
	pthread_mutex_lock(&g_mutex);

	if (g_mp) {
		if (g_mp->player) {
			hcplayer_stop (g_mp->player);
			g_mp->player = NULL;
		}
		free(g_mp);
		g_mp = NULL;
	}

	pthread_mutex_unlock(&g_mutex);

	return 0;
}


/* ============================================================================
 * UVC 相关函数
 * ============================================================================
 * 
 * get_jpg_from_mp() 函数说明：
 * - 从媒体播放器获取转码后的 MJPEG 帧数据
 * - 使用动态缓冲区，根据帧大小自动扩展（最大2MB）
 * - 支持超时机制，避免长时间阻塞
 * - 返回状态码：成功、超时、失败、未就绪
 * ============================================================================
 */

/**
 * 从媒体播放器获取 MJPEG 帧数据
 * 
 * 功能：从媒体播放器读取转码后的 MJPEG 帧数据
 * 
 * 参数：
 *   frame: 输出参数，指向帧数据的指针
 *   frame_sz: 输出参数，帧数据大小（字节）
 *   timeout_ms: 超时时间（毫秒），0表示使用默认值
 * 
 * 返回值：
 *   MP_GET_JPG_SUCCESS: 成功获取帧数据
 *   MP_ERR_GET_JPG_TIMEOUT: 超时（暂时无数据）
 *   MP_ERR_GET_JPG_FAIL: 获取失败
 *   MP_ERR_NOT_READY: 播放器未就绪
 * 
 * 注意：
 * - 使用动态缓冲区，根据帧大小自动扩展（最大2MB）
 * - 支持超时机制，避免长时间阻塞
 * - 需要先读取帧头（AvPktHd），再读取帧数据
 */
static int get_jpg_from_mp(uint8_t **frame , int *frame_sz, int timeout_ms)
{
	AvPktHd hdr = {0};
	void *data = g_frame_buf;
	int retry_count = 0;
	const int max_retries = (timeout_ms > 0) ? (timeout_ms / 2) : 5;
	struct timeval start_time, current_time;
	unsigned long elapsed_us;

	if (!g_frame_buf) {
		printf("[uvc_mjpg] Frame buffer not allocated\n");
		return MP_ERR_NOT_READY;
	}

	pthread_mutex_lock(&g_mutex);

	if (g_mpabort || !g_mp) {
		pthread_mutex_unlock(&g_mutex);
		g_frame_stats.error_frames++;
		return MP_ERR_NOT_READY;
	}

	/* 记录开始时间 */
	gettimeofday(&start_time, NULL);

	/* 读取帧头 */
	while (retry_count < max_retries) {
		if (hcplayer_read_transcoded_picture(g_mp->player, &hdr, sizeof(AvPktHd))
			== sizeof(AvPktHd)) {
			break;
		}

		/* 检查超时 */
		gettimeofday(&current_time, NULL);
		elapsed_us = (current_time.tv_sec - start_time.tv_sec) * 1000000 +
				 (current_time.tv_usec - start_time.tv_usec);

		if (timeout_ms > 0 && elapsed_us > (timeout_ms * 1000)) {
			pthread_mutex_unlock(&g_mutex);
			g_frame_stats.timeout_frames++;
			return MP_ERR_GET_JPG_TIMEOUT;
		}

		usleep(2000); /* 2ms */
		retry_count++;
	}

	if (retry_count >= max_retries) {
		pthread_mutex_unlock(&g_mutex);
		g_frame_stats.timeout_frames++;
		return MP_ERR_GET_JPG_TIMEOUT;
	}

	/* 检查帧大小 */
	if (hdr.size == 0) {
		pthread_mutex_unlock(&g_mutex);
		g_frame_stats.empty_frames++;
		return MP_ERR_GET_JPG_TIMEOUT;
	}

	/* 如果帧大小超过当前缓冲区，动态扩展缓冲区 */
	if (hdr.size > g_frame_buf_size) {
		size_t new_size;
		uint8_t *new_buf;
		
		/* 计算新的缓冲区大小：帧大小 + 20% 余量，向上对齐到4KB */
		new_size = (hdr.size * 120) / 100;
		new_size = (new_size + 4095) & ~4095;  /* 向上对齐到4KB */
		
		/* 设置最大限制为2MB，避免无限扩展 */
		if (new_size > 2 * 1024 * 1024) {
			printf("[uvc_mjpg] Frame too large: %u bytes (max: 2MB)\n", hdr.size);
			pthread_mutex_unlock(&g_mutex);
			g_frame_stats.error_frames++;
			return MP_ERR_GET_JPG_FAIL;
		}
		
		printf("[uvc_mjpg] Expanding frame buffer: %zu -> %zu bytes (frame: %u)\n",
		       g_frame_buf_size, new_size, hdr.size);
		
		new_buf = realloc(g_frame_buf, new_size);
		if (!new_buf) {
			printf("[uvc_mjpg] Failed to realloc buffer to %zu bytes\n", new_size);
			pthread_mutex_unlock(&g_mutex);
			g_frame_stats.error_frames++;
			return MP_ERR_GET_JPG_FAIL;
		}
		
		g_frame_buf = new_buf;
		g_frame_buf_size = new_size;
		data = g_frame_buf;  /* 更新data指针，因为realloc可能改变地址 */
	}

	/* 读取帧数据 */
	retry_count = 0;
	while (retry_count < max_retries) {
		if (hcplayer_read_transcoded_picture(g_mp->player, data, hdr.size)
			== hdr.size) {
			/* 成功获取帧 */
			*frame = data;
			*frame_sz = hdr.size;

			/* 更新统计 */
		gettimeofday(&current_time, NULL);
			g_frame_stats.last_frame_time_us =
				(current_time.tv_sec - start_time.tv_sec) * 1000000 +
		(current_time.tv_usec - start_time.tv_usec);
			g_frame_stats.total_frames++;
			g_frame_stats.success_frames++;

			pthread_mutex_unlock(&g_mutex);
			return MP_GET_JPG_SUCCESS;
		}

		/* 检查超时 */
		gettimeofday(&current_time, NULL);
		elapsed_us = (current_time.tv_sec - start_time.tv_sec) * 1000000 +
				 (current_time.tv_usec - start_time.tv_usec);

		if (timeout_ms > 0 && elapsed_us > (timeout_ms * 1000)) {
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

/* ============================================================================
 * Stream Context 回调函数（V2 API）
 * ============================================================================
 * 
 * 这些回调函数由驱动层调用，应用层需要实现这些接口来提供视频帧数据。
 * ============================================================================
 */

/**
 * get_frame 回调函数
 * 
 * 功能：驱动层调用此函数获取下一帧 MJPEG 数据
 * 
 * 参数：
 *   ctx: Stream Context 指针，可以通过 ctx->config 查询当前配置
 *   frame: 输出参数，指向帧数据的指针（必须指向有效的帧数据）
 *   frame_sz: 输出参数，帧数据大小（字节）
 * 
 * 返回值：
 *   0: 成功（有数据或无数据但正常）
 *   -1: 错误（可能导致流停止）
 * 
 * 注意：
 * - 此函数在驱动线程中被调用，不应包含长时间阻塞操作
 * - 返回的帧数据必须保持有效，直到下次调用
 * - 如果暂时无数据，返回 0，frame=NULL，frame_sz=0
 * - 通过 ctx->config.format_type 验证格式是否正确（防止格式不匹配）
 * - 使用帧率控制确保按配置的帧率发送帧
 * - 从媒体播放器获取转码后的 MJPEG 数据
 */
static int uvc_get_frame_mjpeg(struct uvc_stream_context *ctx, uint8_t **frame, int *frame_sz)
{
	int res, ret = 0;
	static unsigned long consecutive_errors = 0;
	static unsigned long consecutive_timeouts = 0;
	static unsigned long snap_counter = 0;
	struct timeval current_time;
	long elapsed_ms;
	
	/* 格式验证：确保当前格式是 MJPEG */
	if (ctx && ctx->config.format_type != UVC_FORMAT_MJPEG) {
		printf("[uvc_mjpg] ERROR: Format mismatch! Expected MJPEG, "
		       "but got format_type=0x%02X, format_index=%u\n",
		       ctx->config.format_type, ctx->config.format_index);
		*frame = NULL;
		*frame_sz = 0;
		return -1;  /* 返回错误，防止发送错误格式的数据 */
	}

	/* 帧率控制：检查是否到达发送下一帧的时间 */
	gettimeofday(&current_time, NULL);
	
	if (g_last_frame_time.tv_sec != 0) {
		elapsed_ms = (current_time.tv_sec - g_last_frame_time.tv_sec) * 1000 +
		             (current_time.tv_usec - g_last_frame_time.tv_usec) / 1000;
		
		if (elapsed_ms < g_frame_interval_ms) {
			/* 时间间隔不足，返回空帧 */
			*frame = NULL;
			*frame_sz = 0;
			return 0;
		}
	}
	
	/* 更新最后一帧的时间戳 */
	g_last_frame_time = current_time;

	/* 使用改进的帧获取函数，超时33ms（约30fps） */
	res = get_jpg_from_mp(frame, frame_sz, 33);

	switch (res) {
	case MP_GET_JPG_SUCCESS:
		consecutive_errors = 0;
		consecutive_timeouts = 0;
		/* 每 100 帧异步保存一帧到媒体目录 */
		snap_counter++;
		if (snap_counter % 100 == 0 && frame && frame_sz && *frame && *frame_sz > 0)
			enqueue_snapshot(*frame, *frame_sz);
		break;

	case MP_ERR_GET_JPG_TIMEOUT:
		/* 超时：暂时无帧，返回空帧 */
		*frame = NULL;
		*frame_sz = 0;
		consecutive_timeouts++;
		consecutive_errors = 0;

		/* 连续超时过多时打印警告 */
		if (consecutive_timeouts > 10 && (consecutive_timeouts % 50 == 0)) {
			printf("[uvc_mjpg] Consecutive timeouts: %lu\n",
				consecutive_timeouts);
		}
		break;

	case MP_ERR_GET_JPG_FAIL:
		/* 获取失败 */
		printf("[uvc_mjpg] Failed to get frame from player\n");
		*frame = NULL;
		*frame_sz = 0;
		consecutive_errors++;
		consecutive_timeouts = 0;

		if (consecutive_errors > 5) {
			printf("[uvc_mjpg] Too many consecutive errors: %lu\n",
				   consecutive_errors);
			ret = -1;
		}
		break;

	case MP_ERR_NOT_READY:
		/* 播放器未就绪 */
		*frame = NULL;
		*frame_sz = 0;
		consecutive_errors++;
		consecutive_timeouts = 0;
		break;

	default:
		printf("[uvc_mjpg] Unknown error: %d\n", res);
		*frame = NULL;
		*frame_sz = 0;
		ret = -1;
		break;
	}

	/* 每1000帧打印一次统计 */
	if (g_frame_stats.total_frames > 0 &&
		(g_frame_stats.total_frames % 1000) == 0) {
			printf("[uvc_mjpg] Frame stats: total=%lu, success=%lu, "
			"timeout=%lu, error=%lu, empty=%lu\n",
			g_frame_stats.total_frames,
			g_frame_stats.success_frames,
			g_frame_stats.timeout_frames,
			g_frame_stats.error_frames,
			g_frame_stats.empty_frames);
	}

	return ret;
}

/**
 * on_config_changed 回调函数
 * 
 * 功能：当 PC 端通过 Probe/Commit 请求修改配置时，驱动层调用此函数通知应用层
 * 
 * 参数：
 *   ctx: Stream Context 指针
 *   new_config: 新的配置信息（分辨率、帧率、格式等）
 * 
 * 返回值：
 *   0: 成功
 *   -1: 失败（可能导致流停止）
 * 
 * 注意：
 * - 此函数在驱动线程中被调用，不应包含长时间阻塞操作
 * - 应用层可以在这里重新初始化编码器或调整数据源
 * - 当 is_streaming=true 时，表示流即将开启，应该重置相关状态
 */
static int uvc_config_changed_mjpeg(struct uvc_stream_context *ctx, const uvc_stream_config_t *new_config)
{
	unsigned long fps = (new_config->frame_interval > 0) ? 
	                    (10000000UL / new_config->frame_interval) : 0;
	
	printf("[uvc_mjpg] Config changed: %ux%u@%lufps, format=%u, streaming=%s\n",
	       new_config->width, new_config->height, fps,
	       new_config->format_index,
	       new_config->is_streaming ? "ON" : "OFF");
	
	if (new_config->is_streaming) {
		/* 流开启：重置统计和帧率控制 */
		memset(&g_frame_stats, 0, sizeof(g_frame_stats));
		g_last_frame_time.tv_sec = 0;
		g_last_frame_time.tv_usec = 0;
		
		/* 更新帧间隔（使用 PC 端请求的帧率，如果有效的话） */
		if (fps > 0 && fps <= 120) {
			g_frame_interval_ms = 1000 / fps;
			printf("[uvc_mjpg] Frame interval updated: %lu ms (%lu fps)\n", 
			       (unsigned long)g_frame_interval_ms, fps);
		}
		/* 否则保持初始化时的帧间隔 */
		
		printf("[uvc_mjpg] MJPEG streaming started\n");
	} else {
		/* 流关闭 */
		printf("[uvc_mjpg] MJPEG streaming stopped\n");
	}
	
	return 0;
}

/**
 * on_stream_switch 回调函数
 * 
 * 功能：当 PC 端开启或关闭视频流时，驱动层调用此函数通知应用层
 * 
 * 参数：
 *   ctx: Stream Context 指针
 *   is_active: true=PC开启流, false=PC关闭流
 * 
 * 返回值：
 *   0: 成功
 *   -1: 失败
 * 
 * 注意：
 * - 此函数在驱动线程中被调用，不应包含长时间阻塞操作
 * - 可以在这里进行流相关的资源管理（如启动/停止编码器）
 */
static int uvc_stream_switched_mjpeg(struct uvc_stream_context *ctx, bool is_active)
{
	printf("[uvc_mjpg] Stream switched: %s\n", is_active ? "ACTIVE" : "INACTIVE");
	return 0;
}


/* ============================================================================
 * 命令行接口
 * ============================================================================
 * 
 * 命令结构：
 * - init: 初始化 UVC Gadget 和媒体播放器
 * - play: 播放媒体文件
 * - stop: 停止播放
 * - deinit: 清理资源
 * ============================================================================
 */

static int uvc_player_init(int argc , char **argv)
{
	char ch;
	int i, usb_port = 0;
	const char *udc_name = NULL;
	int ret = 0;
	int width = 1920, height = 1080, fps = 30;

	opterr = 0;
	optind = 0;

	while ((ch = getopt(argc , argv , "hHsSp:P:r:F:")) != EOF)
	{
		switch (ch)
		{
			case 'h':
			case 'H':
				usbd_uvc_help_info();
				printf("[uvc_mjpg]         uvc_mjpg init -p 0 -r 1920x1080 -F 30  ## MJPEG 1920x1080@30fps\n");
				return 0;
			case 'p':
			case 'P':
				usb_port = atoi(optarg);
				udc_name = get_udc_name(usb_port);
				if (udc_name == NULL)
				{
					printf("[uvc_mjpg] [error] parameter(-p {usb_port}) error,"
						   "please check for help information(cmd: uvc_mjpg init -h)\n");
					return -1;
				}
				printf("[uvc_mjpg] ==> set usb#%u as uvc demo gadget\n" , usb_port);
				break;
			case 'r':
				sscanf(optarg, "%dx%d", &width, &height);
				break;
			case 'F':
				fps = atoi(optarg);
				break;
			case 's':
			case 'S':
				hcusb_set_mode(usb_port , MUSB_HOST);
				hcusb_gadget_uvc_unregister_stream(&g_uvc_stream_ctx);
				hcusb_gadget_uvc_deinit_v2();
				mp_deinit();
				return 0;
			default:
				break;
		}
	}

	g_uvc_usb_port = usb_port;

	/* 计算帧间隔（毫秒），用于帧率控制 */
	if (fps > 0 && fps <= 120) {
		g_frame_interval_ms = 1000 / fps;
	} else {
		g_frame_interval_ms = 33;  /* 默认 30fps */
	}
	
	/* 重置帧率控制时间戳 */
	g_last_frame_time.tv_sec = 0;
	g_last_frame_time.tv_usec = 0;

	/* ==================== 初始化流程 ==================== */
	
	/* 步骤1: 初始化媒体播放器
	 * 媒体播放器用于解码视频文件并转码为 MJPEG 格式。
	 * 包括：创建消息队列、启动消息接收线程、初始化快照功能等。
	 */
	ret = mp_init();
	if (ret != 0) {
		printf("[uvc_mjpg] Failed to initialize media player\n");
		return -1;
	}

	/* 步骤2: 设置 MJPEG 格式参数（同步到 UVC 描述符）
	 * 此函数会更新 UVC 描述符中的格式和分辨率信息。
	 * 必须在 init_v2 之前调用，因为描述符在枚举时会被 PC 读取。
	 * format_index=2 表示 MJPEG 格式，frame_index=1 表示第一个帧描述符。
	 */
	hcusb_gadget_uvc_set_resolution(2, 1, width, height, fps);
	printf("[uvc_mjpg] MJPEG configured: %dx%d@%dfps (interval: %lums)\n", 
	       width, height, fps, (unsigned long)g_frame_interval_ms);

	/* 步骤3: 注册 Stream Context（可在 init_v2 之前调用，驱动内部懒初始化）
	 * 注册回调函数，驱动层会调用这些回调获取帧数据。
	 * - get_frame: 必须实现，驱动层调用此函数获取帧数据
	 * - on_config_changed: 可选，配置变更时通知
	 * - on_stream_switch: 可选，流开关时通知
	 */
	memset(&g_uvc_stream_ctx, 0, sizeof(g_uvc_stream_ctx));
	g_uvc_stream_ctx.get_frame = uvc_get_frame_mjpeg;
	g_uvc_stream_ctx.on_config_changed = uvc_config_changed_mjpeg;
	g_uvc_stream_ctx.on_stream_switch = uvc_stream_switched_mjpeg;
	hcusb_gadget_uvc_register_stream(&g_uvc_stream_ctx);

	/* 步骤4: 初始化 UVC Gadget（以 init_v2 + set_mode 结尾）
	 * 初始化 USB UVC 功能，准备 USB 描述符和端点。
	 */
	hcusb_gadget_uvc_init_v2(udc_name);

	/* 步骤5: 切换到 Peripheral 模式
	 * 使 USB 控制器进入设备模式，PC 端可以识别并连接 UVC 设备。
	 * 切换后，PC 端会开始枚举过程。
	 */
	hcusb_set_mode(usb_port , MUSB_PERIPHERAL);

	printf("[uvc_mjpg] UVC Media Player initialized (V2 API, MJPEG)\n");
	return 0;
}


static int uvc_player_play(int argc , char **argv)
{
	int ret;
	if (argc < 2) {
		printf("[uvc_mjpg] Error cmd format. eg. uvc_mjpg play /media/sda1/123.avi\n");
		return -1;
	}

	if (!g_msgid)
		mp_init();

	if(g_url)
		free(g_url);
	g_url = strdup(argv[1]);

	pthread_mutex_lock(&g_mutex);
	ret = play_uri(argv[1]);
	pthread_mutex_unlock(&g_mutex);

	printf("[uvc_mjpg] media file : %s \n", g_url);

	return ret;
}

static int uvc_player_stop(int argc, char *argv[])
{
	return mp_stop(argc, argv);
}

static int uvc_player_deinit(int argc, char *argv[])
{
	/* 1. 注销 Stream Context */
	hcusb_gadget_uvc_unregister_stream(&g_uvc_stream_ctx);
	
	/* 2. 反初始化 UVC V2 */
	hcusb_gadget_uvc_deinit_v2();
	
	/* 3. 切换回 Host 模式 */
	hcusb_set_mode(g_uvc_usb_port, MUSB_HOST);
	
	/* 4. 反初始化媒体播放器 */
	mp_deinit();
	
	printf("[uvc_mjpg] UVC Media Player deinitialized\n");
	return 0;
}


CONSOLE_CMD(uvc_mjpg, NULL,  NULL, CONSOLE_CMD_MODE_SELF, "USB UVC MJPEG media player")
CONSOLE_CMD(init, "uvc_mjpg", uvc_player_init, CONSOLE_CMD_MODE_SELF, "Start MJPEG streaming")
CONSOLE_CMD(deinit, "uvc_mjpg", uvc_player_deinit, CONSOLE_CMD_MODE_SELF, "Stop MJPEG streaming")
CONSOLE_CMD(play, "uvc_mjpg", uvc_player_play, CONSOLE_CMD_MODE_SELF, "Play media file")
CONSOLE_CMD(stop, "uvc_mjpg", uvc_player_stop, CONSOLE_CMD_MODE_SELF, "Stop playback")
