#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <stdbool.h>
#include <unistd.h>
#include <getopt.h>
#include <string.h>
#include <limits.h>
#include <sys/time.h>

#include <kernel/lib/console.h>
#include <kernel/drivers/hcusb_gadget_uvc.h>
#include <kernel/drivers/hcusb.h>

/* 字节序转换辅助函数：从小端序转换为uint32_t */
static inline uint32_t le32_to_host(const uint8_t *bytes)
{
	return ((uint32_t)bytes[0]) |
	       ((uint32_t)bytes[1] << 8) |
	       ((uint32_t)bytes[2] << 16) |
	       ((uint32_t)bytes[3] << 24);
}

/*
 * ============================================================================
 * UVC Gadget H.264 示例代码 (使用新抽象层 API)
 * ============================================================================
 *
 * 本示例展示了如何使用 UVC Gadget Stream Context API 实现 H.264 视频流传输。
 *
 * 核心功能：
 * - 从文件读取 H.264 编码的视频帧
 * - 通过 USB UVC 协议将视频流传输到 PC
 * - 支持帧率控制和循环播放
 * - 支持第一帧测试模式（重复发送第一帧）
 *
 * 使用流程：
 * 1. 初始化：uvc_h264 init [-p <usb_port>] [-r <WxH>] [-F <fps>] [-n]
 * 2. 播放：uvc_h264 play <h264_file> [-T <count>]
 * 3. 停止：uvc_h264 stop
 * 4. 清理：uvc_h264 deinit
 *
 * 使用示例：
 *   # 初始化 UVC H264（USB端口0，1920x1080@30fps）
 *   uvc_h264 init -p 0 -r 1920x1080 -F 30
 *
 *   # 播放 H264 文件
 *   uvc_h264 play /media/sda1/video.h264
 *
 *   # 测试模式（重复第一帧10次）
 *   uvc_h264 play /media/sda1/video.h264 -T 10
 *
 *   # 停止播放
 *   uvc_h264 stop
 *
 *   # 清理资源
 *   uvc_h264 deinit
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
 * 注意事项：
 * - 文件格式：H264 文件格式为 [4字节帧长度][帧数据][4字节帧长度][帧数据]...
 * - 预读缓存：使用预读缓存机制提高读取效率，避免频繁文件操作
 * - 帧率控制：通过时间戳控制帧发送速率，确保符合配置的帧率
 * - 格式验证：在 get_frame 中验证格式类型，防止发送错误格式的数据
 *
 * ============================================================================
 */

/* 配置参数 */
/* 
 * 参数说明：
 * - H264_FRAME_BUF_MAX: 单帧最大大小限制，用于验证帧长度是否合理
 *   建议值：实际最大帧大小 + 50%余量（例如：1MB帧 -> 1.5MB限制）
 * - H264_PRELOAD_BUF_SIZE: 预读缓冲区大小，用于缓存从文件读取的数据
 *   建议值：至少能容纳2-3帧数据（例如：1MB帧 -> 2-3MB缓冲区）
 * - H264_PRELOAD_THRESHOLD: 预读阈值，当缓存剩余数据低于此值时触发预读
 *   建议值：缓冲区大小的50%左右（例如：2MB缓冲区 -> 1MB阈值）
 * 
 * 当前配置（基于最大帧大小1MB）：
 */
#define H264_FRAME_BUF_MAX       (1536 * 1024)     /* 最大帧大小：1.5MB（1MB + 50%余量） */
#define H264_PRELOAD_BUF_SIZE    (2 * 1024 * 1024) /* 预读缓冲区：2MB（可容纳2帧） */
#define H264_PRELOAD_THRESHOLD   (1 * 1024 * 1024) /* 预读阈值：1MB（缓冲区的50%） */

/* 全局状态 */
struct h264_context {
	/* 文件相关 */
	FILE *fp;
	char file_path[PATH_MAX];
	
	/* 预读缓存 */
	struct {
		uint8_t *buf;
		size_t buf_size;
		size_t data_len;
		size_t read_pos;
		bool need_reload;
	} cache;
	
	/* 配置参数 */
	int usb_port;
	int width;
	int height;
	int fps;
	bool loop_mode;
	
	/* 统计信息 */
	unsigned long frame_count;
	
	/* 帧率控制 */
	struct timeval last_frame_time;
	uint32_t frame_interval_ms;
	
	/* 第一帧测试模式 */
	bool test_first_frame_mode;
	int test_first_frame_count;
	int test_first_frame_sent;
	uint8_t *test_first_frame_buf;
	int test_first_frame_size;

	/* UVC Stream Context */
	struct uvc_stream_context stream_ctx;
};

static struct h264_context g_ctx;

/* ============================================================================
 * 文件操作和缓存管理
 * ============================================================================
 * 
 * H264 文件格式说明：
 * - 文件格式：[4字节帧长度(小端序)][帧数据][4字节帧长度][帧数据]...
 * - 每帧前4字节表示该帧的长度（不包括长度字段本身）
 * 
 * 预读缓存机制：
 * - 使用预读缓存避免频繁的文件操作，提高读取效率
 * - 当缓存中的数据低于阈值时，自动从文件预读数据
 * - 支持循环播放模式（文件结束时自动从头开始）
 * ============================================================================
 */

/**
 * 初始化预读缓存
 * 
 * 功能：分配预读缓存缓冲区，用于提高文件读取效率
 * 
 * 返回值：
 *   0: 成功
 *   -1: 失败（内存分配失败）
 */
static int init_preload_cache(void)
{
	if (g_ctx.cache.buf) {
		/* 缓存已存在，重置状态 */
		g_ctx.cache.data_len = 0;
		g_ctx.cache.read_pos = 0;
		g_ctx.cache.need_reload = true;
		return 0;
	}
	
	/* 分配预读缓存缓冲区 */
	g_ctx.cache.buf_size = H264_PRELOAD_BUF_SIZE;
	g_ctx.cache.buf = malloc(g_ctx.cache.buf_size);
	if (!g_ctx.cache.buf) {
		printf("[uvc_h264] Failed to allocate preload cache\n");
		return -1;
	}
	
	g_ctx.cache.data_len = 0;
	g_ctx.cache.read_pos = 0;
	g_ctx.cache.need_reload = true;
	return 0;
}

static void free_preload_cache(void)
{
	if (g_ctx.cache.buf) {
		free(g_ctx.cache.buf);
		g_ctx.cache.buf = NULL;
	}
}

static void free_test_first_frame(void)
{
	if (g_ctx.test_first_frame_buf) {
		free(g_ctx.test_first_frame_buf);
		g_ctx.test_first_frame_buf = NULL;
	}
	g_ctx.test_first_frame_size = 0;
}

static int preload_from_file(void)
{
	if (!g_ctx.fp || !g_ctx.cache.buf)
		return -1;
	
	if (g_ctx.cache.read_pos > 0 && g_ctx.cache.read_pos < g_ctx.cache.data_len) {
		size_t remaining = g_ctx.cache.data_len - g_ctx.cache.read_pos;
		memmove(g_ctx.cache.buf, g_ctx.cache.buf + g_ctx.cache.read_pos, remaining);
		g_ctx.cache.data_len = remaining;
		g_ctx.cache.read_pos = 0;
	} else {
		g_ctx.cache.data_len = 0;
		g_ctx.cache.read_pos = 0;
	}
	
	size_t available = g_ctx.cache.buf_size - g_ctx.cache.data_len;
	if (available < 4096)
		return 0;
	
	size_t read_size = fread(g_ctx.cache.buf + g_ctx.cache.data_len, 1, available, g_ctx.fp);
	if (read_size > 0) {
		g_ctx.cache.data_len += read_size;
	}
	
	if (feof(g_ctx.fp) && g_ctx.loop_mode) {
		g_ctx.cache.need_reload = true;
	} else {
		g_ctx.cache.need_reload = false;
	}
	
	return (g_ctx.cache.data_len > 0) ? 0 : -1;
}

static int reset_file_loop(void)
{
	if (!g_ctx.fp)
		return -1;
	
	clearerr(g_ctx.fp);
	fseek(g_ctx.fp, 0, SEEK_SET);
	g_ctx.cache.data_len = 0;
	g_ctx.cache.read_pos = 0;
	g_ctx.cache.need_reload = true;
	
	if (preload_from_file() == 0) {
		printf("[uvc_h264] File looped\n");
		return 0;
	}
	return -1;
}

/**
 * 读取下一帧 H264 数据
 * 
 * 功能：从预读缓存中读取下一帧数据
 * 
 * 文件格式：[4字节帧长度(小端序)][帧数据][4字节帧长度][帧数据]...
 * 
 * 参数：
 *   frame: 输出参数，指向帧数据的指针
 *   frame_sz: 输出参数，帧数据大小（字节）
 * 
 * 返回值：
 *   0: 成功
 *   -1: 失败（文件未打开、缓存不足、文件结束等）
 * 
 * 注意：
 * - 如果缓存中的数据不足，会自动调用 preload_from_file() 预读数据
 * - 支持循环播放模式（文件结束时自动从头开始）
 */
static int read_next_frame(uint8_t **frame, int *frame_sz)
{
	uint32_t frame_len;
	size_t available;
	
	if (!g_ctx.fp) return -1;
	
	if (g_ctx.cache.need_reload ||
	    (g_ctx.cache.data_len - g_ctx.cache.read_pos) < H264_PRELOAD_THRESHOLD) {
		if (preload_from_file() != 0) {
			if (g_ctx.loop_mode && feof(g_ctx.fp)) {
				if (reset_file_loop() == 0) return read_next_frame(frame, frame_sz);
			}
			return -1;
		}
	}
	
	available = g_ctx.cache.data_len - g_ctx.cache.read_pos;
	if (available < sizeof(uint32_t)) {
		if (preload_from_file() != 0) {
			if (g_ctx.loop_mode && feof(g_ctx.fp)) {
				if (reset_file_loop() == 0) return read_next_frame(frame, frame_sz);
			}
			return -1;
		}
		available = g_ctx.cache.data_len - g_ctx.cache.read_pos;
		if (available < sizeof(uint32_t)) return -1;
	}
	
	frame_len = le32_to_host(g_ctx.cache.buf + g_ctx.cache.read_pos);
	g_ctx.cache.read_pos += sizeof(uint32_t);
	
	if (frame_len == 0 || frame_len > H264_FRAME_BUF_MAX) return -1;
	
	available = g_ctx.cache.data_len - g_ctx.cache.read_pos;
	if (available < frame_len) {
		if (preload_from_file() != 0) {
			if (g_ctx.loop_mode && feof(g_ctx.fp)) {
				if (reset_file_loop() == 0) return read_next_frame(frame, frame_sz);
			}
			return -1;
		}
		available = g_ctx.cache.data_len - g_ctx.cache.read_pos;
		if (available < frame_len) return -1;
	}
	
	*frame = (uint8_t *)(g_ctx.cache.buf + g_ctx.cache.read_pos);
	*frame_sz = (int)frame_len;
	
	if (g_ctx.frame_count == 0 && g_ctx.test_first_frame_mode && 
	    g_ctx.test_first_frame_count > 0) {
		if (g_ctx.test_first_frame_buf) free(g_ctx.test_first_frame_buf);
		g_ctx.test_first_frame_buf = malloc(frame_len);
		if (g_ctx.test_first_frame_buf) {
			memcpy(g_ctx.test_first_frame_buf, *frame, frame_len);
			g_ctx.test_first_frame_size = frame_len;
			g_ctx.test_first_frame_sent = 0;
			printf("[uvc_h264] First frame saved for test mode: size=%u, will repeat %d times\n",
			       (unsigned int)frame_len, g_ctx.test_first_frame_count);
		}
	}
	
	g_ctx.cache.read_pos += frame_len;
	g_ctx.frame_count++;
	return 0;
}

/* ============================================================================
 * Stream Context 回调函数
 * ============================================================================
 * 
 * 这些回调函数由驱动层调用，应用层需要实现这些接口来提供视频帧数据。
 * ============================================================================
 */

/**
 * get_frame 回调函数
 * 
 * 功能：驱动层调用此函数获取下一帧 H.264 数据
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
 */
static int uvc_get_frame(struct uvc_stream_context *ctx, uint8_t **frame, int *frame_sz)
{
	struct timeval current_time;
	long elapsed_ms;
	
	/* 格式验证：确保当前格式是 H264 (Frame Based) */
	if (ctx && ctx->config.format_type != UVC_FORMAT_FRAME_BASED) {
		printf("[uvc_h264] ERROR: Format mismatch! Expected H264 (Frame Based), "
		       "but got format_type=0x%02X, format_index=%u\n",
		       ctx->config.format_type, ctx->config.format_index);
		*frame = NULL;
		*frame_sz = 0;
		return -1;  /* 返回错误，防止发送错误格式的数据 */
	}
	
	/* 如果没有文件打开，返回空帧 */
	if (!g_ctx.fp) {
		*frame = NULL;
		*frame_sz = 0;
		return 0;
	}
	
	gettimeofday(&current_time, NULL);
	
	if (g_ctx.last_frame_time.tv_sec == 0) {
		g_ctx.last_frame_time = current_time;
	} else {
		elapsed_ms = (current_time.tv_sec - g_ctx.last_frame_time.tv_sec) * 1000 +
			     (current_time.tv_usec - g_ctx.last_frame_time.tv_usec) / 1000;
		
		if (elapsed_ms < g_ctx.frame_interval_ms) {
			*frame = NULL;
			*frame_sz = 0;
			return 0;
		}
		g_ctx.last_frame_time = current_time;
	}
	
	if (g_ctx.test_first_frame_mode && g_ctx.test_first_frame_buf && 
	    g_ctx.test_first_frame_size > 0 &&
	    g_ctx.test_first_frame_sent < g_ctx.test_first_frame_count) {
		*frame = g_ctx.test_first_frame_buf;
		*frame_sz = g_ctx.test_first_frame_size;
		g_ctx.test_first_frame_sent++;
		
		if (g_ctx.test_first_frame_sent == 1) {
			printf("[uvc_h264] Test mode: sending first frame (1/%d), size=%d\n",
			       g_ctx.test_first_frame_count, g_ctx.test_first_frame_size);
		} else if (g_ctx.test_first_frame_sent == g_ctx.test_first_frame_count) {
			printf("[uvc_h264] Test mode: sent first frame (%d/%d) times, switching to normal mode\n",
			       g_ctx.test_first_frame_sent, g_ctx.test_first_frame_count);
		}
		return 0;
	}
	
	/* 获取帧数据 */
	int ret = read_next_frame(frame, frame_sz);
	if (ret != 0) {
		/* 文件结束或出错：返回空帧，保持 UVC 链路活跃 */
		*frame = NULL;
		*frame_sz = 0;
		/* 注意：返回 0（无数据）而不是 -1（错误），避免驱动层报错 */
	}
	return 0;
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
static int uvc_config_changed(struct uvc_stream_context *ctx, const uvc_stream_config_t *new_config)
{
	unsigned long fps = (new_config->frame_interval > 0) ? 
	                    (10000000UL / new_config->frame_interval) : 0;
	
	printf("[uvc_h264] Config changed: %ux%u@%lufps, streaming=%s\n",
	       new_config->width, new_config->height, fps,
	       new_config->is_streaming ? "ON" : "OFF");
	
	if (new_config->is_streaming) {
		/* 流开启：重置帧率控制和计数器 */
		g_ctx.last_frame_time.tv_sec = 0;
		g_ctx.frame_count = 0;
		g_ctx.test_first_frame_sent = 0;
		
		/* 更新帧间隔（使用 PC 端请求的帧率，如果有效的话） */
		if (fps > 0 && fps <= 120) {
			g_ctx.frame_interval_ms = 1000 / fps;
		}
		/* 否则保持初始化时的帧间隔 */
	} else {
		/* 流关闭：清理测试帧缓冲 */
		free_test_first_frame();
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
static int uvc_stream_switched(struct uvc_stream_context *ctx, bool is_active)
{
	printf("[uvc_h264] Stream switched: %s\n", is_active ? "ACTIVE" : "INACTIVE");
	return 0;
}

/* ============================================================================
 * 命令行接口
 * ============================================================================
 * 
 * 命令结构：
 * - init: 初始化 UVC Gadget
 * - play: 播放 H264 文件
 * - stop: 停止播放
 * - deinit: 清理资源
 * ============================================================================
 */

static int uvc_h264_init(int argc, char **argv)
{
	char ch;
	const char *udc_name = NULL;
	int ret;
	
	memset(&g_ctx, 0, sizeof(g_ctx));
	g_ctx.width = 1920;
	g_ctx.height = 1080;
	g_ctx.fps = 30;
	g_ctx.loop_mode = true;  /* 默认循环播放 */
	
	optind = 0;
	while ((ch = getopt(argc, argv, "hp:r:F:n")) != EOF) {
		switch (ch) {
		case 'h':
			printf("[uvc_h264] Usage:\n");
			printf("  uvc_h264 init [-p <usb_port>] [-r <WxH>] [-F <fps>] [-n]\n");
			printf("    -p <usb_port>  : USB port number (default: 0)\n");
			printf("    -r <WxH>       : Resolution, e.g. 1920x1080 (default: 1920x1080)\n");
			printf("    -F <fps>       : Frame rate, e.g. 30 (default: 30)\n");
			printf("    -n             : No loop, stop at EOF (default: loop)\n");
			printf("  uvc_h264 play <h264_file> [-T <count>] : Play H.264 file\n");
			printf("    -T <count>     : Repeat first frame <count> times (for testing)\n");
			printf("  uvc_h264 stop : Stop playback\n");
			printf("  uvc_h264 deinit : Stop and release resources\n");
			return 0;
		case 'p': g_ctx.usb_port = atoi(optarg); udc_name = get_udc_name(g_ctx.usb_port); break;
		case 'r': sscanf(optarg, "%dx%d", &g_ctx.width, &g_ctx.height); break;
		case 'F': g_ctx.fps = atoi(optarg); break;
		case 'n': g_ctx.loop_mode = false; break;
		default: return -1;
		}
	}
	
	/* 计算帧间隔（毫秒），用于帧率控制 */
	if (g_ctx.fps > 0) {
		g_ctx.frame_interval_ms = 1000 / g_ctx.fps;
	} else {
		g_ctx.frame_interval_ms = 33;  /* 默认 30fps */
	}
	
	/* ==================== 初始化流程 ==================== */
	
	/* 步骤1: 初始化预读缓存
	 * 预读缓存机制用于提高文件读取效率，避免频繁的文件操作。
	 * 当缓存中的数据低于阈值时，会自动从文件预读数据到缓存中。
	 */
	ret = init_preload_cache();
	if (ret != 0) {
		printf("[uvc_h264] Failed to initialize preload cache\n");
		return -1;
	}
	
	/* 步骤2: 设置 H264 格式参数（同步到 UVC 描述符）
	 * 此函数会更新 UVC 描述符中的格式和分辨率信息。
	 * 必须在 init_v2 之前调用，因为描述符在枚举时会被 PC 读取。
	 * format_index=1 表示 H264 格式（Frame Based），frame_index=1 表示第一个帧描述符。
	 */
	hcusb_gadget_uvc_set_resolution(1, 1, g_ctx.width, g_ctx.height, g_ctx.fps);
	
	/* 步骤3: 注册 Stream Context（可在 init_v2 之前调用，驱动内部懒初始化）
	 * 注册回调函数，驱动层会调用这些回调获取帧数据。
	 * - get_frame: 必须实现，驱动层调用此函数获取帧数据
	 * - on_config_changed: 可选，配置变更时通知
	 * - on_stream_switch: 可选，流开关时通知
	 */
	g_ctx.stream_ctx.get_frame = uvc_get_frame;
	g_ctx.stream_ctx.on_config_changed = uvc_config_changed;
	g_ctx.stream_ctx.on_stream_switch = uvc_stream_switched;
	hcusb_gadget_uvc_register_stream(&g_ctx.stream_ctx);
	
	/* 步骤4: 初始化 UVC Gadget（以 init_v2 + set_mode 结尾）
	 * 初始化 USB UVC 功能，准备 USB 描述符和端点。
	 */
	hcusb_gadget_uvc_init_v2(udc_name);
	
	/* 步骤5: 切换到 Peripheral 模式
	 * 使 USB 控制器进入设备模式，PC 端可以识别并连接 UVC 设备。
	 * 切换后，PC 端会开始枚举过程。
	 */
	hcusb_set_mode(g_ctx.usb_port, MUSB_PERIPHERAL);
	
	printf("[uvc_h264] UVC H.264 initialized: %dx%d@%dfps (interval: %lums)\n",
	       g_ctx.width, g_ctx.height, g_ctx.fps, 
	       (unsigned long)g_ctx.frame_interval_ms);
	return 0;
}

static int uvc_h264_play(int argc, char **argv)
{
	char ch;
	int test_count = 0;
	const char *file_path = NULL;
	
	if (argc < 2) {
		printf("[uvc_h264] Error: please specify H.264 file\n");
		printf("  Usage: uvc_h264 play <h264_file> [-T <count>]\n");
		printf("    -T <count>  : Repeat first frame <count> times (for testing)\n");
		return -1;
	}
	
	/* 解析可选参数 -T */
	opterr = 0;
	optind = 1;  /* 跳过命令名 "play" */
	while ((ch = getopt(argc, argv, "T:")) != EOF) {
		switch (ch) {
		case 'T':
			test_count = atoi(optarg);
			if (test_count <= 0) {
				printf("[uvc_h264] Invalid test count: %s (must be > 0)\n", optarg);
				return -1;
			}
			break;
		default:
			break;
		}
	}
	
	/* getopt 处理完选项后，optind 指向第一个非选项参数（文件路径） */
	if (optind >= argc) {
		printf("[uvc_h264] Error: please specify H.264 file\n");
		printf("  Usage: uvc_h264 play <h264_file> [-T <count>]\n");
		return -1;
	}
	file_path = argv[optind];
	
	/* 如果已经有文件打开，先关闭 */
	if (g_ctx.fp) {
		fclose(g_ctx.fp);
		g_ctx.fp = NULL;
		free_test_first_frame();
	}
	
	/* 打开新文件 */
	strncpy(g_ctx.file_path, file_path, PATH_MAX - 1);
	g_ctx.file_path[PATH_MAX - 1] = '\0';
	
	g_ctx.fp = fopen(g_ctx.file_path, "rb");
	if (!g_ctx.fp) {
		printf("[uvc_h264] Failed to open file: %s\n", g_ctx.file_path);
		return -1;
	}
	
	/* 设置第一帧测试模式 */
	if (test_count > 0) {
		g_ctx.test_first_frame_mode = true;
		g_ctx.test_first_frame_count = test_count;
		g_ctx.test_first_frame_sent = 0;
		printf("[uvc_h264] Test mode enabled: first frame will be repeated %d times\n", test_count);
	} else {
		g_ctx.test_first_frame_mode = false;
		g_ctx.test_first_frame_count = 0;
		g_ctx.test_first_frame_sent = 0;
	}
	
	/* 重置缓存和计数器 */
	g_ctx.cache.data_len = 0;
	g_ctx.cache.read_pos = 0;
	g_ctx.cache.need_reload = true;
	g_ctx.frame_count = 0;
	g_ctx.last_frame_time.tv_sec = 0;
	g_ctx.last_frame_time.tv_usec = 0;
	
	/* 预读数据 */
	preload_from_file();
	
	printf("[uvc_h264] Playing: %s\n", g_ctx.file_path);
	return 0;
}

static int uvc_h264_stop(int argc, char **argv)
{
	if (g_ctx.fp) {
		fclose(g_ctx.fp);
		g_ctx.fp = NULL;
		printf("[uvc_h264] Stopped playback\n");
	}
	
	/* 重置缓存 */
	if (g_ctx.cache.buf) {
		g_ctx.cache.data_len = 0;
		g_ctx.cache.read_pos = 0;
		g_ctx.cache.need_reload = true;
	}
	
	/* 重置计数器 */
	g_ctx.frame_count = 0;
	g_ctx.test_first_frame_sent = 0;
	free_test_first_frame();
	
	return 0;
}

static int uvc_h264_deinit(int argc, char **argv)
{
	/* 先停止播放 */
	if (g_ctx.fp) {
		fclose(g_ctx.fp);
		g_ctx.fp = NULL;
	}
	
	/* 清理 UVC 资源 */
	hcusb_gadget_uvc_unregister_stream(&g_ctx.stream_ctx);
	hcusb_gadget_uvc_deinit_v2();
	hcusb_set_mode(g_ctx.usb_port, MUSB_HOST);
	
	/* 清理缓存 */
	free_preload_cache();
	free_test_first_frame();
	
	/* 重置上下文 */
	memset(&g_ctx, 0, sizeof(g_ctx));
	
	printf("[uvc_h264] UVC H.264 deinitialized\n");
	return 0;
}

CONSOLE_CMD(uvc_h264, NULL, NULL, CONSOLE_CMD_MODE_SELF, "USB UVC H.264 streaming")
CONSOLE_CMD(init, "uvc_h264", uvc_h264_init, CONSOLE_CMD_MODE_SELF, "Initialize UVC H.264 streaming")
CONSOLE_CMD(play, "uvc_h264", uvc_h264_play, CONSOLE_CMD_MODE_SELF, "Play H.264 file")
CONSOLE_CMD(stop, "uvc_h264", uvc_h264_stop, CONSOLE_CMD_MODE_SELF, "Stop playback")
CONSOLE_CMD(deinit, "uvc_h264", uvc_h264_deinit, CONSOLE_CMD_MODE_SELF, "Deinitialize and cleanup")
