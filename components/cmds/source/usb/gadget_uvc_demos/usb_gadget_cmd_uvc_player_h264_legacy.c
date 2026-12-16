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
 * UVC Gadget H.264 示例代码 (Legacy API - 向后兼容)
 *
 * 本示例展示了如何将H.264视频流通过USB UVC gadget发送到PC。
 * 命令: uvc_h264_legacy
 * 注意: 这是旧版API，建议新项目使用 uvc_h264 命令（Stream Context API）
 * 
 * ========== 核心集成点 ==========
 * 
 * 对于新开发者，关键是要理解以下两个回调函数：
 * 
 * 1. uvc_get_frame_callback() - UVC驱动会定期调用此函数获取视频帧
 *    - 参数：frame (输出帧数据指针), frame_sz (输出帧大小)
 *    - 返回值：0表示成功，-1表示失败
 *    - 注意：此函数在驱动线程中被调用，不应包含阻塞操作
 *    - 如果暂时没有新帧，可以返回 frame=NULL, frame_sz=0（保持UVC链路）
 * 
 * 2. uvc_switch_callback() - UVC驱动在PC开启/关闭视频流时调用
 *    - 参数：is_turn_on (true=开启, false=关闭)
 *    - 可以在这里初始化/清理数据源
 * 
 * ========== 如何适配其他数据源 ==========
 * 
 * 当前示例使用文件作为数据源，实际开发中可能需要：
 * - 摄像头采集：在 uvc_get_frame_callback() 中从摄像头驱动获取帧
 * - 网络流：从网络接收缓冲区获取帧
 * - 内存缓冲区：从共享内存或队列中获取帧
 * - 编码器输出：从H.264编码器获取编码后的帧
 * 
 * 修改步骤：
 * 1. 替换 read_next_frame() 函数，从你的数据源获取帧
 * 2. 在 uvc_switch_callback() 中初始化/清理你的数据源
 * 3. 保持帧率控制逻辑（如果需要）
 * 
 * ========== 文件格式说明 ==========
 * 
 * 本示例使用的文件格式：
 *   [4字节帧长度(小端序)][帧数据][4字节帧长度][帧数据]...
 * 
 * 如果你的数据源已经是完整的H.264帧（NALU），可以直接使用，无需长度头。
 */

/* 配置参数 */
#define H264_FRAME_BUF_MAX       (4 * 1024 * 1024) /* 最大帧大小：4MB */
#define H264_PRELOAD_BUF_SIZE    (2 * 1024 * 1024) /* 预读缓冲区：2MB（仅文件模式） */
#define H264_PRELOAD_THRESHOLD   (512 * 1024)      /* 预读阈值：512KB（仅文件模式） */
#define H264_FRAME_INTERVAL_MS   33                 /* 30Hz帧率：约33ms间隔 */

/* 全局状态 */
struct h264_context_legacy {
	/* 文件相关（仅用于文件模式示例） */
	FILE *fp;
	char file_path[PATH_MAX];
	
	/* 预读缓存（仅用于文件模式示例） */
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
	int fps;  /* 帧率（fps），默认30 */
	bool loop_mode;
	
	/* 统计信息 */
	unsigned long frame_count;
	
	/* 帧率控制（通用，适用于所有数据源） */
	struct timeval last_frame_time;
	
	/* 第一帧测试模式 */
	bool test_first_frame_mode;
	int test_first_frame_count;      /* 需要重复发送的次数 */
	int test_first_frame_sent;       /* 已发送的次数 */
	uint8_t *test_first_frame_buf;    /* 第一帧数据缓冲区 */
	int test_first_frame_size;       /* 第一帧大小 */
};

static struct h264_context_legacy g_ctx_legacy = {
	.loop_mode = false,  /* 默认循环播放 */
	.fps = 30,          /* 默认30fps */
	.width = 1920,      /* 默认分辨率 */
	.height = 1080,     /* 默认分辨率 */
	.test_first_frame_mode = false,  /* 默认关闭测试模式 */
	.test_first_frame_count = 0,     /* 默认不重复 */
	.test_first_frame_sent = 0,      /* 已发送次数 */
	.test_first_frame_buf = NULL,    /* 第一帧缓冲区 */
	.test_first_frame_size = 0,      /* 第一帧大小 */
};

/* ==================== 文件模式：预读缓存管理（仅用于文件示例） ==================== */

static int init_preload_cache(void)
{
	if (g_ctx_legacy.cache.buf) {
		/* 已初始化，重置状态 */
		g_ctx_legacy.cache.data_len = 0;
		g_ctx_legacy.cache.read_pos = 0;
		g_ctx_legacy.cache.need_reload = true;
		return 0;
	}
	
	g_ctx_legacy.cache.buf_size = H264_PRELOAD_BUF_SIZE;
	g_ctx_legacy.cache.buf = malloc(g_ctx_legacy.cache.buf_size);
	if (!g_ctx_legacy.cache.buf) {
		printf("[uvc_h264_legacy] Failed to allocate preload cache (%lu bytes)\n",
		       g_ctx_legacy.cache.buf_size);
		return -1;
	}
	
	g_ctx_legacy.cache.data_len = 0;
	g_ctx_legacy.cache.read_pos = 0;
	g_ctx_legacy.cache.need_reload = true;
	return 0;
}

static void free_preload_cache(void)
{
	if (g_ctx_legacy.cache.buf) {
		free(g_ctx_legacy.cache.buf);
		g_ctx_legacy.cache.buf = NULL;
	}
	g_ctx_legacy.cache.buf_size = 0;
	g_ctx_legacy.cache.data_len = 0;
	g_ctx_legacy.cache.read_pos = 0;
	g_ctx_legacy.cache.need_reload = false;
}

static void free_test_first_frame(void)
{
	if (g_ctx_legacy.test_first_frame_buf) {
		free(g_ctx_legacy.test_first_frame_buf);
		g_ctx_legacy.test_first_frame_buf = NULL;
	}
	g_ctx_legacy.test_first_frame_size = 0;
	g_ctx_legacy.test_first_frame_sent = 0;
}

static int preload_from_file(void)
{
	if (!g_ctx_legacy.fp || !g_ctx_legacy.cache.buf)
		return -1;
	
	/* 如果还有剩余数据，移动到缓冲区开头 */
	if (g_ctx_legacy.cache.read_pos > 0 && g_ctx_legacy.cache.read_pos < g_ctx_legacy.cache.data_len) {
		size_t remaining = g_ctx_legacy.cache.data_len - g_ctx_legacy.cache.read_pos;
		memmove(g_ctx_legacy.cache.buf, g_ctx_legacy.cache.buf + g_ctx_legacy.cache.read_pos, remaining);
		g_ctx_legacy.cache.data_len = remaining;
		g_ctx_legacy.cache.read_pos = 0;
	} else {
		g_ctx_legacy.cache.data_len = 0;
		g_ctx_legacy.cache.read_pos = 0;
	}
	
	/* 计算可读取的空间 */
	size_t available = g_ctx_legacy.cache.buf_size - g_ctx_legacy.cache.data_len;
	if (available < 4096)
		return 0;  /* 剩余空间太小 */
	
	/* 从文件读取数据 */
	size_t read_size = fread(g_ctx_legacy.cache.buf + g_ctx_legacy.cache.data_len, 1, available, g_ctx_legacy.fp);
	if (read_size > 0) {
		g_ctx_legacy.cache.data_len += read_size;
	}
	
	/* 如果到达文件末尾且启用循环模式，标记需要重新加载 */
	/* 注意：文件循环时不应该在 preload_from_file() 中处理，因为缓存中可能还有
	 * 不完整的帧数据。应该在 read_next_frame() 中检测到文件末尾时，调用
	 * reset_file_loop() 来清空缓存并重新开始。这里只标记需要重新加载。 */
	if (feof(g_ctx_legacy.fp) && g_ctx_legacy.loop_mode) {
		/* 标记需要重新加载，但不在这里处理循环，避免数据混合 */
		g_ctx_legacy.cache.need_reload = true;
	} else {
		/* 只有在没有到达文件末尾或非循环模式时，才清除 need_reload 标志 */
		g_ctx_legacy.cache.need_reload = false;
	}
	
	return (g_ctx_legacy.cache.data_len > 0) ? 0 : -1;
}

/* ==================== 文件模式：文件操作（仅用于文件示例） ==================== */

static int open_media_file(const char *path)
{
	if (!path || !path[0]) {
		printf("[uvc_h264_legacy] Media path is empty\n");
		return -1;
	}
	
	if (g_ctx_legacy.fp) {
		fclose(g_ctx_legacy.fp);
		g_ctx_legacy.fp = NULL;
	}
	
	g_ctx_legacy.fp = fopen(path, "rb");
	if (!g_ctx_legacy.fp) {
		printf("[uvc_h264_legacy] Failed to open file: %s\n", path);
		return -1;
	}
	
	strncpy(g_ctx_legacy.file_path, path, sizeof(g_ctx_legacy.file_path) - 1);
	g_ctx_legacy.file_path[sizeof(g_ctx_legacy.file_path) - 1] = '\0';
	
	/* 初始化预读缓存并立即预读 */
	if (init_preload_cache() == 0) {
		preload_from_file();
	}
	
	return 0;
}

/**
 * 重置文件循环（当到达文件末尾且循环模式开启时调用）
 * @return 0 成功，-1 失败
 */
static int reset_file_loop(void)
{
	if (!g_ctx_legacy.fp)
		return -1;
	
	/* 重置文件位置 */
	clearerr(g_ctx_legacy.fp);
	fseek(g_ctx_legacy.fp, 0, SEEK_SET);
	
	/* 重置缓存状态 */
	g_ctx_legacy.cache.data_len = 0;
	g_ctx_legacy.cache.read_pos = 0;
	g_ctx_legacy.cache.need_reload = true;
	
	/* 重新预读 */
	if (preload_from_file() == 0) {
		printf("[uvc_h264_legacy] File looped, restarting from beginning\n");
		return 0;
	}
	
	return -1;
}

/* ==================== 数据源接口：读取下一帧 ==================== */

/**
 * 读取下一帧（文件模式实现）
 * 
 * 注意：这是文件模式的实现示例。实际开发中，你需要根据数据源类型替换此函数。
 * 
 * 示例：从摄像头获取帧
 *   static int read_next_frame(uint8_t **frame, int *frame_sz)
 *   {
 *       // 从摄像头驱动获取一帧
 *       int ret = camera_get_frame(&g_camera_buf, &g_camera_size);
 *       if (ret == 0) {
 *           *frame = g_camera_buf;
 *           *frame_sz = g_camera_size;
 *           return 0;
 *       }
 *       return -1;
 *   }
 * 
 * 示例：从队列获取帧
 *   static int read_next_frame(uint8_t **frame, int *frame_sz)
 *   {
 *       // 从队列中取出一个帧
 *       h264_frame_t *frame_data = queue_pop(&g_frame_queue);
 *       if (frame_data) {
 *           *frame = frame_data->data;
 *           *frame_sz = frame_data->size;
 *           return 0;
 *       }
 *       return -1;  // 队列为空
 *   }
 * 
 * @param frame 输出帧数据指针（必须指向有效的H.264帧数据）
 * @param frame_sz 输出帧大小（字节数）
 * @return 0 成功，-1 失败或暂时无数据
 */
static int read_next_frame(uint8_t **frame, int *frame_sz)
{
	/* ========== 文件模式实现（当前示例） ========== */
	uint32_t frame_len;
	size_t available;
	
	if (!g_ctx_legacy.fp) {
		*frame = NULL;
		*frame_sz = 0;
		return -1;
	}
	
	/* 检查是否需要预读 */
	if (g_ctx_legacy.cache.need_reload ||
	    (g_ctx_legacy.cache.data_len - g_ctx_legacy.cache.read_pos) < H264_PRELOAD_THRESHOLD) {
		if (preload_from_file() != 0) {
			/* 预读失败，可能是文件末尾 */
			if (g_ctx_legacy.loop_mode && g_ctx_legacy.fp && feof(g_ctx_legacy.fp)) {
				/* 循环模式：重置文件位置并重新开始 */
				if (reset_file_loop() == 0) {
					/* 重置成功，重新读取第一帧 */
					return read_next_frame(frame, frame_sz);
				}
			}
			*frame = NULL;
			*frame_sz = 0;
			return -1;
		}
	}
	
	/* 读取帧长度（4 字节，小端序） */
	available = g_ctx_legacy.cache.data_len - g_ctx_legacy.cache.read_pos;
	if (available < sizeof(uint32_t)) {
		if (preload_from_file() != 0) {
			/* 预读失败，可能是文件末尾 */
			if (g_ctx_legacy.loop_mode && g_ctx_legacy.fp && feof(g_ctx_legacy.fp)) {
				/* 循环模式：重置文件位置并重新开始 */
				if (reset_file_loop() == 0) {
					/* 重置成功，重新读取第一帧 */
					return read_next_frame(frame, frame_sz);
				}
			}
			*frame = NULL;
			*frame_sz = 0;
			return -1;
		}
		available = g_ctx_legacy.cache.data_len - g_ctx_legacy.cache.read_pos;
		if (available < sizeof(uint32_t)) {
			*frame = NULL;
			*frame_sz = 0;
			return -1;
		}
	}
	
	/* 从缓存中读取4字节帧长度（小端序），并转换为主机字节序 */
	frame_len = le32_to_host(g_ctx_legacy.cache.buf + g_ctx_legacy.cache.read_pos);
	g_ctx_legacy.cache.read_pos += sizeof(uint32_t);
	
	/* 验证帧长度 */
	if (frame_len == 0 || frame_len > H264_FRAME_BUF_MAX) {
		printf("[uvc_h264_legacy] Invalid frame length: %u\n", (unsigned int)frame_len);
		*frame = NULL;
		*frame_sz = 0;
		return -1;
	}
	
	/* 检查缓存中是否有足够的帧数据 */
	available = g_ctx_legacy.cache.data_len - g_ctx_legacy.cache.read_pos;
	if (available < frame_len) {
		/* 尝试预读更多数据 */
		int preload_ret = preload_from_file();
		if (preload_ret != 0) {
			/* 预读失败，可能是文件末尾 */
			if (g_ctx_legacy.loop_mode && g_ctx_legacy.fp && feof(g_ctx_legacy.fp)) {
				/* 循环模式：重置文件位置并重新开始 */
				/* 注意：如果当前帧数据不完整，应该丢弃，从文件开头重新开始 */
				if (reset_file_loop() == 0) {
					/* 重置成功，重新读取第一帧 */
					return read_next_frame(frame, frame_sz);
				}
			}
			/* 非循环模式或重置失败，检查是否真的数据不足 */
			available = g_ctx_legacy.cache.data_len - g_ctx_legacy.cache.read_pos;
			if (available < frame_len) {
				printf("[uvc_h264_legacy] Frame data insufficient (need %u, have %lu)\n",
				       (unsigned int)frame_len, available);
				*frame = NULL;
				*frame_sz = 0;
				return -1;
			}
		} else {
			/* 预读成功，重新检查可用数据 */
			available = g_ctx_legacy.cache.data_len - g_ctx_legacy.cache.read_pos;
			if (available < frame_len) {
				printf("[uvc_h264_legacy] Frame data insufficient after preload (need %u, have %lu)\n",
				       (unsigned int)frame_len, available);
				*frame = NULL;
				*frame_sz = 0;
				return -1;
			}
		}
	}
	
	/* 直接返回帧数据指针 */
	*frame = (uint8_t *)(g_ctx_legacy.cache.buf + g_ctx_legacy.cache.read_pos);
	*frame_sz = (int)frame_len;
	
	/* 如果是第一帧且启用了测试模式，保存第一帧数据 */
	if (g_ctx_legacy.frame_count == 0 && g_ctx_legacy.test_first_frame_mode && 
	    g_ctx_legacy.test_first_frame_count > 0) {
		/* 分配缓冲区并复制第一帧数据 */
		if (g_ctx_legacy.test_first_frame_buf) {
			free(g_ctx_legacy.test_first_frame_buf);
		}
		g_ctx_legacy.test_first_frame_buf = malloc(frame_len);
		if (g_ctx_legacy.test_first_frame_buf) {
			memcpy(g_ctx_legacy.test_first_frame_buf, *frame, frame_len);
			g_ctx_legacy.test_first_frame_size = frame_len;
			g_ctx_legacy.test_first_frame_sent = 0;
			printf("[uvc_h264_legacy] First frame saved for test mode: size=%u, will repeat %d times\n",
			       (unsigned int)frame_len, g_ctx_legacy.test_first_frame_count);
		}
	}
	
	g_ctx_legacy.cache.read_pos += frame_len;
	g_ctx_legacy.frame_count++;
	
	// printf("  frame %ld: size %d\n", g_ctx_legacy.frame_count, *frame_sz);
	
	return 0;
	/* ========== 文件模式实现结束 ========== */
}

/* ==================== UVC 回调函数（核心集成点） ==================== */

/**
 * UVC 帧获取回调 - 这是UVC驱动调用的核心接口
 * 
 * 功能：
 *   1. 实现帧率控制（可选，根据需求）
 *   2. 从数据源获取帧并返回给UVC驱动
 * 
 * 注意事项：
 *   - 此回调在驱动线程中被调用，不应包含阻塞操作（如 usleep/msleep）
 *   - 如果暂时没有新帧，返回 frame=NULL, frame_sz=0 可以保持UVC链路活跃
 *   - 返回的帧数据必须保持有效，直到下次调用（UVC驱动会立即使用）
 * 
 * @param frame 输出帧数据指针
 * @param frame_sz 输出帧大小
 * @return 0 成功，-1 失败
 */
static int uvc_get_frame_callback_legacy(uint8_t **frame, int *frame_sz)
{
	struct timeval current_time;
	long elapsed_ms;
	
	if (!frame || !frame_sz)
		return -1;
	
	/* 如果没有文件打开，返回空帧 */
	if (!g_ctx_legacy.fp) {
		*frame = NULL;
		*frame_sz = 0;
		return 0;
	}
	
	/* ========== 帧率控制（可选，根据需求决定是否保留） ========== */
	/* 获取当前时间 */
	gettimeofday(&current_time, NULL);
	
	/* 检查是否达到帧间隔（首次调用或间隔已到） */
	if (g_ctx_legacy.last_frame_time.tv_sec == 0 && g_ctx_legacy.last_frame_time.tv_usec == 0) {
		/* 首次调用，直接读取帧并记录时间 */
		g_ctx_legacy.last_frame_time = current_time;
	} else {
		/* 计算从上次帧到现在的毫秒数 */
		elapsed_ms = (current_time.tv_sec - g_ctx_legacy.last_frame_time.tv_sec) * 1000 +
			     (current_time.tv_usec - g_ctx_legacy.last_frame_time.tv_usec) / 1000;
		
		/* 如果时间间隔小于设定值，返回空帧（实现帧率控制） */
		if (elapsed_ms < H264_FRAME_INTERVAL_MS) {
			*frame = NULL;
			*frame_sz = 0;
			return 0;
		}
		
		/* 时间间隔达到，更新时间戳 */
		g_ctx_legacy.last_frame_time = current_time;
	}
	/* ========== 帧率控制结束 ========== */
	
	/* ========== 第一帧测试模式 ========== */
	if (g_ctx_legacy.test_first_frame_mode && g_ctx_legacy.test_first_frame_buf && 
	    g_ctx_legacy.test_first_frame_size > 0) {
		/* 检查是否还需要重复发送第一帧 */
		if (g_ctx_legacy.test_first_frame_sent < g_ctx_legacy.test_first_frame_count) {
			*frame = g_ctx_legacy.test_first_frame_buf;
			*frame_sz = g_ctx_legacy.test_first_frame_size;
			g_ctx_legacy.test_first_frame_sent++;
			
			if (g_ctx_legacy.test_first_frame_sent == 1) {
				printf("[uvc_h264_legacy] Test mode: sending first frame (1/%d), size=%d\n",
				       g_ctx_legacy.test_first_frame_count, g_ctx_legacy.test_first_frame_size);
			} else if (g_ctx_legacy.test_first_frame_sent == g_ctx_legacy.test_first_frame_count) {
				printf("[uvc_h264_legacy] Test mode: sent first frame (%d/%d) times, switching to normal mode\n",
				       g_ctx_legacy.test_first_frame_sent, g_ctx_legacy.test_first_frame_count);
			}
			return 0;
		}
		/* 测试完成，继续正常流程 */
	}
	/* ========== 第一帧测试模式结束 ========== */
	
	/* ========== 从数据源获取帧（核心逻辑） ========== */
	int ret = read_next_frame(frame, frame_sz);
	if (ret != 0) {
		/* 发生错误或暂时无数据，返回空帧保持 UVC 链路 */
		*frame = NULL;
		*frame_sz = 0;
	}
	return 0;
	/* ========== 获取帧结束 ========== */
}

/**
 * UVC 开关回调 - PC开启/关闭视频流时调用
 * 
 * 功能：
 *   1. 在PC开启视频流时，初始化数据源
 *   2. 在PC关闭视频流时，清理数据源
 * 
 * 注意事项：
 *   - 此回调在驱动线程中被调用，不应包含长时间阻塞操作
 *   - 可以在这里启动/停止摄像头、初始化/清理缓冲区等
 * 
 * @param is_turn_on true=PC开启视频流, false=PC关闭视频流
 * @return 0 成功，-1 失败
 */
static int uvc_switch_callback_legacy(bool is_turn_on)
{
	printf("[uvc_h264_legacy] USB camera gadget power %s\n", is_turn_on ? "ON" : "OFF");
	
	if (!is_turn_on) {
		/* ========== PC关闭视频流：清理数据源 ========== */
		/* 文件模式：关闭文件 */
		if (g_ctx_legacy.fp) {
			fclose(g_ctx_legacy.fp);
			g_ctx_legacy.fp = NULL;
		}
		/* 文件模式：重置预读缓存状态 */
		if (g_ctx_legacy.cache.buf) {
			g_ctx_legacy.cache.data_len = 0;
			g_ctx_legacy.cache.read_pos = 0;
			g_ctx_legacy.cache.need_reload = true;
		}
		/* 重置帧率控制时间戳 */
		g_ctx_legacy.last_frame_time.tv_sec = 0;
		g_ctx_legacy.last_frame_time.tv_usec = 0;
		/* 重置第一帧测试模式 */
		free_test_first_frame();
		g_ctx_legacy.test_first_frame_sent = 0;
		g_ctx_legacy.frame_count = 0;
		
		/* 示例：如果是摄像头，可以在这里停止摄像头
		 * camera_stop();
		 */
		
		/* 示例：如果是队列，可以在这里清空队列
		 * queue_clear(&g_frame_queue);
		 */
		
		return 0;
	}
	
	/* ========== PC开启视频流：初始化数据源 ========== */
	/* 重置帧率控制时间戳，确保从第一帧开始计时 */
	g_ctx_legacy.last_frame_time.tv_sec = 0;
	g_ctx_legacy.last_frame_time.tv_usec = 0;
	/* 重置第一帧测试模式计数器 */
	g_ctx_legacy.test_first_frame_sent = 0;
	g_ctx_legacy.frame_count = 0;
	
	/* 文件模式：初始化缓存和打开文件 */
	if (!g_ctx_legacy.cache.buf) {
		if (init_preload_cache() != 0)
			return -1;
	}
	
	if (!g_ctx_legacy.fp && g_ctx_legacy.file_path[0]) {
		return open_media_file(g_ctx_legacy.file_path);
	} else if (g_ctx_legacy.fp && g_ctx_legacy.cache.need_reload) {
		preload_from_file();
	}
	
	/* 示例：如果是摄像头，可以在这里启动摄像头
	 * if (camera_start(g_ctx_legacy.width, g_ctx_legacy.height, g_ctx_legacy.fps) != 0) {
	 *     return -1;
	 * }
	 */
	
	/* 示例：如果是队列，可以在这里初始化队列
	 * queue_init(&g_frame_queue);
	 */
	
	return 0;
}

/* ==================== 命令行接口 ==================== */

static int uvc_h264_deinit_legacy(int argc, char **argv)
{
	(void)argc;
	(void)argv;
	
	/* 文件模式：关闭文件 */
	if (g_ctx_legacy.fp) {
		fclose(g_ctx_legacy.fp);
		g_ctx_legacy.fp = NULL;
	}
	
	/* 文件模式：释放预读缓存 */
	free_preload_cache();
	
	/* 释放第一帧测试缓冲区 */
	free_test_first_frame();
	
	/* 关闭UVC gadget */
	hcusb_gadget_uvc_deinit();
	hcusb_set_mode(g_ctx_legacy.usb_port, MUSB_HOST);
	
	printf("[uvc_h264_legacy] Deinitialized\n");
	return 0;
}

static int uvc_h264_init_legacy(int argc, char **argv)
{
	char ch;
	const char *udc_name = NULL;
	int ret;
	char res_buf[32] = {0};
	
	opterr = 0;
	optind = 0;
	
	/* 解析命令行参数 */
	while ((ch = getopt(argc, argv, "hp:r:F:n")) != EOF) {
		switch (ch) {
		case 'h':
			printf("[uvc_h264_legacy] Usage:\n");
			printf("  uvc_h264_legacy init [-p <usb_port>] [-r <WxH>] [-F <fps>] [-n]\n");
			printf("    -p <usb_port>  : USB port number (default: 0)\n");
			printf("    -r <WxH>       : Resolution, e.g. 1920x1080 (default: 1920x1080)\n");
			printf("    -F <fps>       : Frame rate, e.g. 30 (default: 30)\n");
			printf("    -n             : No loop, stop at EOF (default: loop)\n");
			printf("  uvc_h264_legacy play <h264_file> : Play H.264 file\n");
			printf("  uvc_h264_legacy stop : Stop playback\n");
			printf("  uvc_h264_legacy deinit : Stop and release resources\n");
			return 0;
		case 'p':
			g_ctx_legacy.usb_port = atoi(optarg);
			udc_name = get_udc_name(g_ctx_legacy.usb_port);
			if (!udc_name) {
				printf("[uvc_h264_legacy] Invalid USB port: %s\n", optarg);
				return -1;
			}
			break;
		case 'r':
			strncpy(res_buf, optarg, sizeof(res_buf) - 1);
			res_buf[sizeof(res_buf) - 1] = '\0';
			if (sscanf(res_buf, "%dx%d", &g_ctx_legacy.width, &g_ctx_legacy.height) != 2 &&
			    sscanf(res_buf, "%dX%d", &g_ctx_legacy.width, &g_ctx_legacy.height) != 2) {
				printf("[uvc_h264_legacy] Invalid resolution: %s\n", res_buf);
				return -1;
			}
			break;
		case 'F':
			g_ctx_legacy.fps = atoi(optarg);
			if (g_ctx_legacy.fps <= 0 || g_ctx_legacy.fps > 120) {
				printf("[uvc_h264_legacy] Invalid frame rate: %s (valid range: 1-120)\n", optarg);
				return -1;
			}
			break;
		case 'n':
			g_ctx_legacy.loop_mode = false;
			break;
		default:
			printf("[uvc_h264_legacy] Invalid option\n");
			return -1;
		}
	}
	
	/* 初始化预读缓存 */
	if (init_preload_cache() != 0) {
		printf("[uvc_h264_legacy] Failed to initialize preload cache\n");
		return -1;
	}
	
	/* 设置H264分辨率和帧率 */
	if (hcusb_gadget_uvc_h264_setting(g_ctx_legacy.width, g_ctx_legacy.height, g_ctx_legacy.fps) != 0) {
		printf("[uvc_h264_legacy] Failed to set H264 configuration: %dx%d@%dfps\n",
		       g_ctx_legacy.width, g_ctx_legacy.height, g_ctx_legacy.fps);
		return -1;
	}
	
	/* 初始化 UVC gadget（注册回调函数） */
	if (!udc_name) {
		ret = hcusb_gadget_uvc_init(uvc_switch_callback_legacy, uvc_get_frame_callback_legacy);
	} else {
		ret = hcusb_gadget_uvc_specified_init(udc_name, uvc_switch_callback_legacy,
						      uvc_get_frame_callback_legacy);
	}
	
	if (ret != 0) {
		printf("[uvc_h264_legacy] Failed to initialize UVC gadget\n");
		free_preload_cache();
		return ret;
	}
	
	/* 切换到 peripheral 模式 */
	hcusb_set_mode(g_ctx_legacy.usb_port, MUSB_PERIPHERAL);
	
	printf("[uvc_h264_legacy] UVC H.264 initialized: %dx%d@%dfps, port %d\n",
	       g_ctx_legacy.width, g_ctx_legacy.height, g_ctx_legacy.fps, g_ctx_legacy.usb_port);
	
	return 0;
}

static int uvc_h264_play_legacy(int argc, char **argv)
{
	if (argc < 2) {
		printf("[uvc_h264_legacy] Error: please specify H.264 file\n");
		printf("  Usage: uvc_h264_legacy play <h264_file>\n");
		return -1;
	}
	
	/* 如果已经有文件打开，先关闭 */
	if (g_ctx_legacy.fp) {
		fclose(g_ctx_legacy.fp);
		g_ctx_legacy.fp = NULL;
		free_test_first_frame();
	}
	
	/* 打开新文件 */
	strncpy(g_ctx_legacy.file_path, argv[1], sizeof(g_ctx_legacy.file_path) - 1);
	g_ctx_legacy.file_path[sizeof(g_ctx_legacy.file_path) - 1] = '\0';
	
	if (open_media_file(g_ctx_legacy.file_path) != 0) {
		return -1;
	}
	
	/* 重置缓存和计数器 */
	g_ctx_legacy.cache.data_len = 0;
	g_ctx_legacy.cache.read_pos = 0;
	g_ctx_legacy.cache.need_reload = true;
	g_ctx_legacy.frame_count = 0;
	g_ctx_legacy.test_first_frame_sent = 0;
	g_ctx_legacy.last_frame_time.tv_sec = 0;
	g_ctx_legacy.last_frame_time.tv_usec = 0;
	
	/* 预读数据 */
	preload_from_file();
	
	printf("[uvc_h264_legacy] Playing: %s\n", g_ctx_legacy.file_path);
	return 0;
}

static int uvc_h264_stop_legacy(int argc, char **argv)
{
	if (g_ctx_legacy.fp) {
		fclose(g_ctx_legacy.fp);
		g_ctx_legacy.fp = NULL;
		printf("[uvc_h264_legacy] Stopped playback\n");
	}
	
	/* 重置缓存 */
	if (g_ctx_legacy.cache.buf) {
		g_ctx_legacy.cache.data_len = 0;
		g_ctx_legacy.cache.read_pos = 0;
		g_ctx_legacy.cache.need_reload = true;
	}
	
	/* 重置计数器 */
	g_ctx_legacy.frame_count = 0;
	g_ctx_legacy.test_first_frame_sent = 0;
	free_test_first_frame();
	
	return 0;
}

/* ==================== 命令注册 ==================== */

CONSOLE_CMD(uvc_h264_legacy, NULL, NULL, CONSOLE_CMD_MODE_SELF, "USB UVC H.264 (Legacy API)")
CONSOLE_CMD(init, "uvc_h264_legacy", uvc_h264_init_legacy, CONSOLE_CMD_MODE_SELF,
	    "Initialize UVC H.264 streaming (Legacy)")
CONSOLE_CMD(play, "uvc_h264_legacy", uvc_h264_play_legacy, CONSOLE_CMD_MODE_SELF,
	    "Play H.264 file (Legacy)")
CONSOLE_CMD(stop, "uvc_h264_legacy", uvc_h264_stop_legacy, CONSOLE_CMD_MODE_SELF,
	    "Stop playback (Legacy)")
CONSOLE_CMD(deinit, "uvc_h264_legacy", uvc_h264_deinit_legacy, CONSOLE_CMD_MODE_SELF,
	    "Deinitialize and cleanup (Legacy)")
