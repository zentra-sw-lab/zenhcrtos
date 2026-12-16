#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <stdbool.h>
#include <string.h>
#include <sys/time.h>

#include <kernel/lib/console.h>
#include <kernel/drivers/hcusb_gadget_uvc.h>
#include <kernel/drivers/hcusb.h>

/*
 * UVC Gadget Pattern Test Demo
 *
 * 用途：发送带计数器的测试数据，方便 USB 协议分析仪抓取验证
 * 
 * 测试模式：
 * - 奇数帧（1, 3, 5...）：高4位递增（计数器+偏移），低4位固定为 0xA
 *   例如：帧1前1012字节=0x0A, 第1012-2023字节=0x1A, 第2024-3035字节=0x2A...
 * - 偶数帧（2, 4, 6...）：高4位递增（计数器+偏移），低4位固定为 0xB
 *   例如：帧2前1012字节=0x0B, 第1012-2023字节=0x1B, 第2024-3035字节=0x2B...
 * - 长度：10540 字节（10KB + 300B）
 * - 帧率：30fps（约每 33ms 一帧）
 * - 计数器：0-15 循环（4位），每2帧递增1
 * - 偏移量：每1012字节递增1（与USB packet payload对齐）
 * - 发送限制：可配置最大帧数（-n参数），超过后持续发送空帧（默认100帧，0表示无限制）
 * 
 * 使用方法：
 *   uvc_pattern init              # 使用默认参数（100帧）
 *   uvc_pattern init -n 200       # 发送200帧后停止
 *   uvc_pattern init -n 0         # 无限制持续发送
 *   uvc_pattern init -n 1000 -p 0 # 发送1000帧，使用USB端口0
 */

/* 测试参数 */
#define PATTERN_FRAME_SIZE  (10 * 1024 + 300)  /* 10KB + 300B = 10540 字节 */
#define PATTERN_FPS         30                  /* 30 帧/秒 */
#define PATTERN_INTERVAL_MS (1000 / PATTERN_FPS)  /* 约 33ms */
#define DEFAULT_MAX_FRAMES  100                 /* 默认最多发送100帧有效数据 */

/* 测试上下文 */
struct pattern_context {
	/* 测试缓冲区 */
	uint8_t *frame_buffer;  /* 动态生成的帧缓冲区 */
	
	/* 统计信息 */
	unsigned long frame_count;
	uint8_t counter;  /* 4位计数器（0-15） */
	
	/* 帧率控制 */
	struct timeval last_frame_time;
	
	/* 测试配置 */
	unsigned long max_frames;  /* 最多发送的帧数，之后发送空帧（0表示无限制） */
	
	/* USB 配置 */
	int usb_port;
	
	/* UVC Stream Context */
	struct uvc_stream_context stream_ctx;
};

static struct pattern_context g_pattern_ctx;

/* ==================== Pattern 生成和管理 ==================== */

static int init_pattern_buffer(void)
{
	/* 分配帧缓冲区 */
	g_pattern_ctx.frame_buffer = malloc(PATTERN_FRAME_SIZE);
	if (!g_pattern_ctx.frame_buffer) {
		printf("[pattern] Failed to allocate frame buffer\n");
		return -1;
	}
	
	/* 初始化计数器 */
	g_pattern_ctx.counter = 0;
	
	printf("[pattern] Pattern buffer initialized:\n");
	printf("  - Buffer size: %d bytes\n", PATTERN_FRAME_SIZE);
	printf("  - Pattern: high 4-bit = (counter + offset) & 0xF\n");
	printf("  - Odd  frames: low 4-bit = 0xA\n");
	printf("  - Even frames: low 4-bit = 0xB\n");
	printf("  - Offset: increments every 1012 bytes within frame (aligned with USB packet)\n");
	
	return 0;
}

static void free_pattern_buffer(void)
{
	if (g_pattern_ctx.frame_buffer) {
		free(g_pattern_ctx.frame_buffer);
		g_pattern_ctx.frame_buffer = NULL;
	}
}

static void fill_pattern(uint8_t *buffer, size_t size, unsigned long frame_num, uint8_t counter)
{
	size_t i;
	uint8_t low_nibble;  /* 低4位：奇数帧=A，偶数帧=B */
	uint8_t high_nibble; /* 高4位：(counter + offset) & 0x0F */
	uint8_t offset;      /* 帧内偏移量（每1024字节递增1） */
	uint8_t pattern;
	
	/* 确定低4位（根据奇偶帧） */
	if (frame_num % 2 == 1) {
		low_nibble = 0x0A;  /* 奇数帧 */
	} else {
		low_nibble = 0x0B;  /* 偶数帧 */
	}
	
	/* 按1012字节块填充不同的pattern（与USB packet数据大小对齐） */
	for (i = 0; i < size; i++) {
		/* 计算当前字节所在的1012字节块偏移 */
		offset = (uint8_t)(i / 1012);
		
		/* 高4位 = (counter + offset) & 0x0F，实现帧内递增 */
		high_nibble = (counter + offset) & 0x0F;
		
		/* 组合成最终的pattern */
		pattern = (high_nibble << 4) | low_nibble;
		
		buffer[i] = pattern;
	}
}

/* ==================== Stream Context 回调函数 ==================== */

static int pattern_get_frame(struct uvc_stream_context *ctx, uint8_t **frame, int *frame_sz)
{
	struct timeval current_time;
	long elapsed_ms;
	
	/* 帧率控制：30fps -> 约 33ms/帧 */
	gettimeofday(&current_time, NULL);
	
	if (g_pattern_ctx.last_frame_time.tv_sec == 0) {
		/* 首次调用，直接发送帧 */
		g_pattern_ctx.last_frame_time = current_time;
	} else {
		/* 计算时间间隔 */
		elapsed_ms = (current_time.tv_sec - g_pattern_ctx.last_frame_time.tv_sec) * 1000 +
		             (current_time.tv_usec - g_pattern_ctx.last_frame_time.tv_usec) / 1000;
		
		/* 如果时间间隔小于 33ms，返回空帧 */
		if (elapsed_ms < PATTERN_INTERVAL_MS) {
			*frame = NULL;
			*frame_sz = 0;
			return 0;
		}
		
		/* 时间到达，更新时间戳 */
		g_pattern_ctx.last_frame_time = current_time;
	}
	
	/* 增加帧计数 */
	g_pattern_ctx.frame_count++;
	
	/* 检查是否已经发送了最大帧数（0表示无限制） */
	if (g_pattern_ctx.max_frames > 0 && g_pattern_ctx.frame_count > g_pattern_ctx.max_frames) {
		/* 超过最大帧数后，持续发送空帧 */
		if (g_pattern_ctx.frame_count == g_pattern_ctx.max_frames + 1) {
			printf("[pattern] Reached max frames (%lu), now sending empty frames...\n",
			       g_pattern_ctx.max_frames);
		}
		*frame = NULL;
		*frame_sz = 0;
		return 0;
	}
	
	/* 动态生成帧 pattern */
	fill_pattern(g_pattern_ctx.frame_buffer, PATTERN_FRAME_SIZE, 
	             g_pattern_ctx.frame_count, g_pattern_ctx.counter);
	
	*frame = g_pattern_ctx.frame_buffer;
	*frame_sz = PATTERN_FRAME_SIZE;
	
	/* 计算当前帧的 pattern 值 */
	uint8_t current_pattern;
	if (g_pattern_ctx.frame_count % 2 == 1) {
		/* 奇数帧：高4位=计数器，低4位=0xA */
		current_pattern = ((g_pattern_ctx.counter & 0x0F) << 4) | 0x0A;
	} else {
		/* 偶数帧：高4位=计数器，低4位=0xB */
		current_pattern = ((g_pattern_ctx.counter & 0x0F) << 4) | 0x0B;
	}
	
	/* 每 30 帧（约 1 秒）打印一次统计信息 */
	if (g_pattern_ctx.frame_count % 30 == 0) {
		printf("[pattern] Frame #%lu sent, pattern=0x%02X, counter=%u\n",
		       g_pattern_ctx.frame_count, current_pattern, g_pattern_ctx.counter);
	}
	
	/* 每发送 2 帧（奇数帧+偶数帧），计数器递增 */
	if (g_pattern_ctx.frame_count % 2 == 0) {
		g_pattern_ctx.counter = (g_pattern_ctx.counter + 1) & 0x0F;  /* 0-15 循环 */
	}
	
	return 0;
}

static int pattern_config_changed(struct uvc_stream_context *ctx, const uvc_stream_config_t *new_config)
{
	unsigned long fps = (new_config->frame_interval > 0) ? 
	                    (10000000UL / new_config->frame_interval) : 0;
	
	printf("[pattern] Config changed: %ux%u@%lufps, streaming=%s\n",
	       new_config->width, new_config->height, fps,
	       new_config->is_streaming ? "ON" : "OFF");
	
	if (new_config->is_streaming) {
		/* 流开启：重置帧计数、计数器和时间戳 */
		g_pattern_ctx.frame_count = 0;
		g_pattern_ctx.counter = 0;
		g_pattern_ctx.last_frame_time.tv_sec = 0;
		g_pattern_ctx.last_frame_time.tv_usec = 0;
		printf("[pattern] Streaming started, counters reset\n");
	} else {
		/* 流关闭 */
		printf("[pattern] Streaming stopped, total frames sent: %lu\n",
		       g_pattern_ctx.frame_count);
	}
	
	return 0;
}

/* ==================== 命令行接口 ==================== */

static int pattern_init(int argc, char **argv)
{
	const char *udc_name = NULL;
	int i;
	
	/* 清零上下文 */
	memset(&g_pattern_ctx, 0, sizeof(g_pattern_ctx));
	
	/* 设置默认值 */
	g_pattern_ctx.max_frames = DEFAULT_MAX_FRAMES;  /* 默认100帧 */
	
	/* 解析命令行参数 */
	for (i = 1; i < argc; i++) {
		if (strcmp(argv[i], "-p") == 0 && i + 1 < argc) {
			/* -p: 指定 USB 端口 */
			g_pattern_ctx.usb_port = atoi(argv[i + 1]);
			udc_name = get_udc_name(g_pattern_ctx.usb_port);
			if (!udc_name) {
				printf("[pattern] Invalid USB port: %d\n", g_pattern_ctx.usb_port);
				return -1;
			}
			i++;  /* 跳过参数值 */
		} else if (strcmp(argv[i], "-n") == 0 && i + 1 < argc) {
			/* -n: 指定最大帧数（0表示无限制） */
			g_pattern_ctx.max_frames = atoi(argv[i + 1]);
			i++;  /* 跳过参数值 */
		} else if (strcmp(argv[i], "-h") == 0 || strcmp(argv[i], "--help") == 0) {
			/* 显示帮助信息 */
			printf("Usage: uvc_pattern init [-p <port>] [-n <max_frames>]\n");
			printf("Options:\n");
			printf("  -p <port>       USB port number (default: 0)\n");
			printf("  -n <max_frames> Max frames to send (0=unlimited, default: %d)\n", DEFAULT_MAX_FRAMES);
			printf("  -h, --help      Show this help message\n");
			return -1;
		}
	}
	
	/* 1. 初始化测试缓冲区 */
	if (init_pattern_buffer() != 0) {
		return -1;
	}
	
	/* 2. 设置 H264 参数（1920x1080@30fps） */
	hcusb_gadget_uvc_h264_setting(1920, 1080, PATTERN_FPS);
	
	/* 3. 注册 Stream Context（可在 init_v2 之前调用，驱动内部懒初始化） */
	g_pattern_ctx.stream_ctx.get_frame = pattern_get_frame;
	g_pattern_ctx.stream_ctx.on_config_changed = pattern_config_changed;
	hcusb_gadget_uvc_register_stream(&g_pattern_ctx.stream_ctx);
	
	/* 4. 初始化 UVC V2（以 init_v2 + set_mode 结尾） */
	hcusb_gadget_uvc_init_v2(udc_name);
	
	/* 5. 切换到 Peripheral 模式 */
	hcusb_set_mode(g_pattern_ctx.usb_port, MUSB_PERIPHERAL);
	
	printf("[pattern] Started pattern test:\n");
	printf("  - Frame rate: %d fps (interval ~%d ms)\n", PATTERN_FPS, PATTERN_INTERVAL_MS);
	printf("  - Frame size: %d bytes (10KB + 300B)\n", PATTERN_FRAME_SIZE);
	if (g_pattern_ctx.max_frames > 0) {
		printf("  - Max frames: %lu (will send empty frames after that)\n", g_pattern_ctx.max_frames);
	} else {
		printf("  - Max frames: unlimited (continuous pattern transmission)\n");
	}
	printf("\n");
	printf("Frame pattern structure:\n");
	printf("  - Counter: 0-15 (4-bit), increments every 2 frames\n");
	printf("  - Offset:  0-10 (per 1012 bytes), increments within each frame\n");
	printf("  - Pattern: high_4bit = (counter + offset) & 0xF\n");
	printf("             low_4bit  = A (odd frame) or B (even frame)\n");
	printf("  - Note: 1012 bytes aligns with USB packet payload size (1024 - 12 header)\n");
	printf("\n");
	printf("Example - Frame 1 (odd, counter=0):\n");
	printf("  - Bytes 0-1011:      0x0A (offset=0, 1st USB packet payload)\n");
	printf("  - Bytes 1012-2023:   0x1A (offset=1, 2nd USB packet payload)\n");
	printf("  - Bytes 2024-3035:   0x2A (offset=2, 3rd USB packet payload)\n");
	printf("  - ...\n");
	printf("  - Bytes 10120-10539: 0xAA (offset=10, last USB packet payload)\n");
	printf("\n");
	printf("Example - Frame 2 (even, counter=0):\n");
	printf("  - Bytes 0-1011:      0x0B (offset=0)\n");
	printf("  - Bytes 1012-2023:   0x1B (offset=1)\n");
	printf("  - Bytes 10120-10539: 0xAB (offset=10)\n");
	printf("\n");
	printf("Use USB protocol analyzer to capture and verify the pattern.\n");
	if (g_pattern_ctx.max_frames > 0) {
		printf("After %lu frames, device will send empty frames continuously.\n", g_pattern_ctx.max_frames);
	}
	
	return 0;
}

static int pattern_deinit(int argc, char **argv)
{
	(void)argc;
	(void)argv;
	
	/* 注销 Stream Context */
	hcusb_gadget_uvc_unregister_stream(&g_pattern_ctx.stream_ctx);
	
	/* 关闭 UVC gadget（V2 API 对应 deinit_v2） */
	hcusb_gadget_uvc_deinit_v2();
	hcusb_set_mode(g_pattern_ctx.usb_port, MUSB_HOST);
	
	/* 释放测试缓冲区 */
	free_pattern_buffer();
	
	printf("[pattern] Test stopped, total frames sent: %lu\n",
	       g_pattern_ctx.frame_count);
	
	return 0;
}

/* ==================== 命令注册 ==================== */

CONSOLE_CMD(uvc_pattern, NULL, NULL, CONSOLE_CMD_MODE_SELF, "UVC pattern test tool")
CONSOLE_CMD(init, "uvc_pattern", pattern_init, CONSOLE_CMD_MODE_SELF,
	    "Start pattern test")
CONSOLE_CMD(deinit, "uvc_pattern", pattern_deinit, CONSOLE_CMD_MODE_SELF,
	    "Stop pattern test")
