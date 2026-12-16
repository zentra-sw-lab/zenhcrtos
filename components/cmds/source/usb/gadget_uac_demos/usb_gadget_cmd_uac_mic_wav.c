/*
 * UAC Gadget Demo: 麦克风模式，从 WAV 文件读取 PCM 通过新 UAC API 送给 Host
 * 命令: g_uac_mic [-p <usb_port>] [-r rate] [-c ch] [-b bits] <wav_path>
 * 配置 API: hcusb_gadget_uac_set_microphone_format(rate, ch, bits) 在 init_v2 前调用；
 * 未指定 -r/-c/-b 时使用 WAV 文件头中的格式。
 */
#include <stdbool.h>
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <getopt.h>
#include <fcntl.h>
#include <malloc.h>
#include <unistd.h>
#include <sys/stat.h>

#include <kernel/lib/console.h>
#include <kernel/drivers/hcusb.h>
#include <kernel/drivers/hcusb_gadget_uac.h>

#define WAV_HEADER_SIZE 44
#define UAC_SENT_RAW_PATH "/media/sda1/uac_sent.raw" /* 设备端发出的 raw 数据，供与 PC 录制对比 */
#define WAV_RIFF_MAGIC  0x46464952 /* "RIFF" */
#define WAV_WAVE_MAGIC  0x45564157 /* "WAVE" */
#define WAV_FMT_MAGIC   0x20746d66 /* "fmt " */
#define WAV_DATA_MAGIC  0x61746164 /* "data" */
#define WAV_PCM_FORMAT  1

struct wav_header {
	uint32_t riff_magic;
	uint32_t file_size;
	uint32_t wave_magic;
	uint32_t fmt_magic;
	uint32_t fmt_size;
	uint16_t audio_format;
	uint16_t num_channels;
	uint32_t sample_rate;
	uint32_t byte_rate;
	uint16_t block_align;
	uint16_t bits_per_sample;
	uint32_t data_magic;
	uint32_t data_size;
} __attribute__((packed));

/* 可选 chunk 头（用于跳过 fmt 与 data 之间的 LIST 等） */
struct wav_chunk_header {
	uint32_t chunk_id;
	uint32_t chunk_size;
} __attribute__((packed));

struct uac_mic_wav_ctx {
	struct uac_microphone_context ctx;
	int fd;
	uint8_t *frame_buf;
	size_t frame_buf_size;
	size_t data_offset;   /* PCM 数据在文件中的偏移 */
	size_t data_size;     /* PCM 数据长度 */
	size_t read_pos;      /* 当前读取位置，用于循环/重放 */
	uint32_t sample_rate;
	uint8_t  channels;
	uint8_t  bits_per_sample;
	bool     loop;        /* 到文件尾是否重头播放 */
	bool     pattern_mode; /* -t pattern: 发送可预测数据流供 PC 端比对 */
	uint32_t frame_idx;   /* pattern 模式下的帧序号（每帧 4 字节递增） */
};

static struct uac_mic_wav_ctx *g_mic_ctx;
static int g_usb_port_for_mic;
static int g_fd_sent = -1; /* debug: 写入设备端发出的数据到 U 盘，供与 PC 录制对比 */

static int parse_wav_header(int fd, struct uac_mic_wav_ctx *c)
{
	uint32_t riff_magic, wave_magic, fmt_magic, fmt_size;
	uint16_t audio_format, num_channels, block_align, bits_per_sample;
	uint32_t sample_rate, byte_rate;
	struct wav_chunk_header ch;
	ssize_t n;
	off_t pos_after_fmt;

	/* RIFF + file_size + WAVE */
	n = read(fd, &riff_magic, 4);
	if (n != 4) goto read_err;
	n = read(fd, &byte_rate, 4); /* 临时用 byte_rate 存 file_size，下面再读 byte_rate */
	if (n != 4) goto read_err;
	n = read(fd, &wave_magic, 4);
	if (n != 4) goto read_err;
	if (riff_magic != WAV_RIFF_MAGIC || wave_magic != WAV_WAVE_MAGIC) {
		printf("g_uac_mic: not a WAV file (RIFF/WAVE)\n");
		return -1;
	}

	/* fmt chunk: id + size */
	n = read(fd, &fmt_magic, 4);
	if (n != 4) goto read_err;
	n = read(fd, &fmt_size, 4);
	if (n != 4) goto read_err;
	if (fmt_magic != WAV_FMT_MAGIC) {
		printf("g_uac_mic: invalid fmt chunk\n");
		return -1;
	}
	/* PCM fmt 至少 16 字节 */
	if (fmt_size < 16) {
		printf("g_uac_mic: fmt too small\n");
		return -1;
	}
	n = read(fd, &audio_format, 2);
	if (n != 2) goto read_err;
	n = read(fd, &num_channels, 2);
	if (n != 2) goto read_err;
	n = read(fd, &sample_rate, 4);
	if (n != 4) goto read_err;
	n = read(fd, &byte_rate, 4);
	if (n != 4) goto read_err;
	n = read(fd, &block_align, 2);
	if (n != 2) goto read_err;
	n = read(fd, &bits_per_sample, 2);
	if (n != 2) goto read_err;
	if (audio_format != WAV_PCM_FORMAT) {
		printf("g_uac_mic: only PCM format supported\n");
		return -1;
	}
	/* 跳过 fmt 剩余字节（如扩展格式） */
	if (fmt_size > 16 && lseek(fd, (long)(fmt_size - 16), SEEK_CUR) < 0) {
		printf("g_uac_mic: seek past fmt failed\n");
		return -1;
	}

	pos_after_fmt = lseek(fd, 0, SEEK_CUR);
	if (pos_after_fmt < 0) goto read_err;

	/* 逐个 chunk 查找 "data"（兼容中间有 LIST/INFO 等） */
	for (;;) {
		n = read(fd, &ch.chunk_id, 4);
		if (n != 4) goto read_err;
		n = read(fd, &ch.chunk_size, 4);
		if (n != 4) goto read_err;
		if (ch.chunk_id == WAV_DATA_MAGIC) {
			c->data_offset = (size_t)(pos_after_fmt + 8);
			c->data_size = ch.chunk_size;
			c->sample_rate = sample_rate;
			c->channels = (uint8_t)num_channels;
			c->bits_per_sample = (uint8_t)bits_per_sample;
			return 0;
		}
		/* 跳过当前 chunk 内容（含 2 字节对齐的 padding） */
		pos_after_fmt += 8 + ch.chunk_size;
		if (ch.chunk_size & 1)
			pos_after_fmt++;
		if (lseek(fd, pos_after_fmt, SEEK_SET) < 0) {
			printf("g_uac_mic: seek to next chunk failed\n");
			return -1;
		}
	}
read_err:
	printf("g_uac_mic: read wav header failed\n");
	return -1;
}

static int mic_get_frame(struct uac_microphone_context *ctx,
			 uint8_t **frame, int *frame_sz)
{
	struct uac_mic_wav_ctx *c = (struct uac_mic_wav_ctx *)ctx;
	ssize_t to_read;
	ssize_t n;
	/* Chunk = 1ms（单 frame）; use driver config when set (host-selected alt), else defaults */
	uint32_t rate = c->ctx.config.sample_rate ? c->ctx.config.sample_rate : c->sample_rate;
	uint8_t ch = c->ctx.config.channels ? c->ctx.config.channels : c->channels;
	int bytes_per_ms = (rate / 1000) * ch * 2;
	size_t chunk = (bytes_per_ms > 0) ? (size_t)bytes_per_ms : 96;

	if (!c || !c->frame_buf) {
		*frame = NULL;
		*frame_sz = 0;
		return -1;
	}

	/*
	 * Pattern 模式：不读 WAV 文件，按当前格式（Host 选中的采样率/通道/位深）生成可预测的
	 * 测试数据。每帧 1ms（单 frame）；采样率、通道数、位深均从 ctx->config 获取（驱动在 set_alt 时同步），
	 * 未设置时回退到本地或 48K/1ch/16bit。每个采样为递增值 (frame_idx*nsamples+i) & 0xFFFF
	 * （16bit），便于 Host 端录制后校验：无丢包、无错位、格式正确。
	 */
	if (c->pattern_mode) {
		uint32_t rate = c->ctx.config.sample_rate ? c->ctx.config.sample_rate : (c->sample_rate ? c->sample_rate : 48000);
		uint8_t ch = c->ctx.config.channels ? c->ctx.config.channels : (c->channels ? c->channels : 1);
		uint8_t bits = c->ctx.config.bits_per_sample ? c->ctx.config.bits_per_sample : (c->bits_per_sample ? c->bits_per_sample : 16);
		const int bytes_per_sample = (bits >= 8) ? (bits / 8) : 1;
		const int bytes_per_ms = (rate / 1000) * ch * bytes_per_sample;
		const int chunk = bytes_per_ms; /* 1ms per frame（单 frame） */
		const int nsamples = chunk / bytes_per_sample;
		uint16_t *buf16 = (uint16_t *)c->frame_buf;
		int i;

		if (bytes_per_ms <= 0 || chunk > (int)c->frame_buf_size) {
			*frame = NULL;
			*frame_sz = 0;
			return -1;
		}
		for (i = 0; i < nsamples; i++) {
			buf16[i] = (uint16_t)((c->frame_idx * nsamples + i) & 0xFFFFU);
		}
		c->frame_idx++;
		*frame = c->frame_buf;
		*frame_sz = chunk;
		if (g_fd_sent >= 0 && chunk > 0) {
			write(g_fd_sent, c->frame_buf, (size_t)chunk);
		}
		return 0;
	}

	if (c->fd < 0) {
		*frame = NULL;
		*frame_sz = 0;
		return -1;
	}

	if (c->data_size == 0) {
		*frame = NULL;
		*frame_sz = 0;
		return 0;
	}

	to_read = chunk;
	if (c->read_pos + to_read > c->data_size)
		to_read = c->data_size - c->read_pos;

	if (to_read <= 0) {
		if (c->loop) {
			c->read_pos = 0;
			to_read = chunk;
			if (to_read > (ssize_t)c->data_size) {
				to_read = c->data_size;
			}
		} else {
			*frame = NULL;
			*frame_sz = 0;
			return 0;
		}
	}

	n = pread(c->fd, c->frame_buf, to_read, c->data_offset + c->read_pos);
	if (n != to_read) {
		*frame = NULL;
		*frame_sz = 0;
		return -1;
	}
	c->read_pos += n;

	/* 确保每帧是 block_align 的倍数（单声道16bit=2字节），避免错位产生噪音 */
	{
		int block_align = c->channels * ((c->bits_per_sample + 7) / 8);
		int remainder = (block_align > 0) ? ((int)n % block_align) : 0;

		if (remainder != 0) {
			/* 用0填充不完整的帧 */
			memset(c->frame_buf + n, 0, block_align - remainder);
			n += block_align - remainder;
		}
	}

	*frame = c->frame_buf;
	*frame_sz = (int)n;
	if (g_fd_sent >= 0 && n > 0) {
		write(g_fd_sent, c->frame_buf, (size_t)n);
	}
	return 0;
}

static int mic_on_config_changed(struct uac_microphone_context *ctx,
				 const uac_microphone_config_t *new_config)
{
	/* 驱动在调用本回调前已把 new_config 写入 ctx->config，二者一致，无需再拷贝 */
	(void)ctx;
	printf("g_uac_mic: config changed -> %u Hz, %u ch, %u bit, streaming=%d\n",
	       (unsigned int)new_config->sample_rate,
	       (unsigned int)new_config->channels,
	       (unsigned int)new_config->bits_per_sample,
	       new_config->is_streaming ? 1 : 0);
	return 0;
}

static int mic_on_stream_switch(struct uac_microphone_context *ctx, bool is_on)
{
	struct uac_mic_wav_ctx *c = (struct uac_mic_wav_ctx *)ctx;

	printf("g_uac_mic: stream %s\n", is_on ? "on" : "off");
	if (is_on) {
		if (c) {
			c->read_pos = 0;
			if (c->pattern_mode) {
				c->frame_idx = 0;
			}
			/* If using WAV file, ensure host-selected format matches WAV header (check before overwriting c->*) */
			if (!c->pattern_mode && c->fd >= 0 && c->ctx.config.sample_rate > 0) {
				if ((uint32_t)c->sample_rate != c->ctx.config.sample_rate ||
				    (uint8_t)c->channels != c->ctx.config.channels ||
				    (uint8_t)c->bits_per_sample != c->ctx.config.bits_per_sample) {
					printf("g_uac_mic: ERROR - Host-selected PCM (%u Hz, %u ch, %u bit) "
					       "does not match WAV (%u Hz, %u ch, %u bit)\n",
					       (unsigned int)c->ctx.config.sample_rate,
					       (unsigned int)c->ctx.config.channels,
					       (unsigned int)c->ctx.config.bits_per_sample,
					       (unsigned int)c->sample_rate,
					       (unsigned int)c->channels,
					       (unsigned int)c->bits_per_sample);
					return -1;
				}
			}
			/* Sync current format from driver (host-selected alt) for get_frame/chunk calc */
			if (c->ctx.config.sample_rate > 0) {
				c->sample_rate = c->ctx.config.sample_rate;
				c->channels = c->ctx.config.channels;
				c->bits_per_sample = c->ctx.config.bits_per_sample;
			}
		}
		/* 打开 debug 文件，写入设备端发出的 raw 数据供与 PC 录制对比 */
		if (g_fd_sent >= 0) {
			close(g_fd_sent);
			g_fd_sent = -1;
		}
		g_fd_sent = open(UAC_SENT_RAW_PATH, O_CREAT | O_TRUNC | O_WRONLY, 0644);
		if (g_fd_sent >= 0) {
			printf("g_uac_mic: writing sent data to %s\n", UAC_SENT_RAW_PATH);
		}
		/* 打印当前 PCM 参数，优先使用已同步的本地字段（驱动会在开流时同步） */
		if (c) {
			printf("g_uac_mic: current PCM -> %u Hz, %u ch, %u bit\n",
			       (unsigned int)c->sample_rate,
			       (unsigned int)c->channels,
			       (unsigned int)c->bits_per_sample);
		}
	} else {
		if (g_fd_sent >= 0) {
			close(g_fd_sent);
			g_fd_sent = -1;
		}
	}
	return 0;
}

static void usbd_uac_mic_help(void)
{
	printf("g_uac_mic: UAC mic gadget, feed PCM from WAV file or pattern\n");
	printf("  g_uac_mic [-p <usb_port>] [-t wav|pattern] [wav_path]\n");
	printf("  -p: USB port (default 0); -s: stop (deinit)\n");
	printf("  -t: wav (default) or pattern; pattern: 发送可预测数据流供 PC 端比对\n");
	printf("  wav_path: wav 模式必填; pattern 模式可省略\n");
}

static int setup_g_uac_mic(int argc, char **argv)
{
	int ch;
	const char *udc_name = NULL;
	const char *wav_path = NULL;
	const char *type_arg = NULL;
	int ret;
	size_t buf_size = 4096;
	bool pattern_mode = false;

	g_usb_port_for_mic = 0;
	opterr = 0;
	optind = 0;

	while ((ch = getopt(argc, argv, "hHsSp:P:t:T:")) != -1) {
		switch (ch) {
		case 'h':
		case 'H':
			usbd_uac_mic_help();
			return 0;
		case 'p':
		case 'P':
			g_usb_port_for_mic = atoi(optarg);
			udc_name = get_udc_name(g_usb_port_for_mic);
			if (!udc_name) {
				printf("g_uac_mic: invalid -p %s\n", optarg);
				return -1;
			}
			printf("g_uac_mic: use usb#%d\n", g_usb_port_for_mic);
			break;
		case 't':
		case 'T':
			type_arg = optarg;
			break;
		case 's':
		case 'S':
			if (g_fd_sent >= 0) {
				close(g_fd_sent);
				g_fd_sent = -1;
			}
			if (g_mic_ctx) {
				hcusb_gadget_uac_unregister_microphone(&g_mic_ctx->ctx);
				hcusb_gadget_uac_deinit_v2();
				if (g_mic_ctx->fd >= 0) {
					close(g_mic_ctx->fd);
				}
				if (g_mic_ctx->frame_buf) {
					free(g_mic_ctx->frame_buf);
				}
				free(g_mic_ctx);
				g_mic_ctx = NULL;
			}
			hcusb_set_mode(g_usb_port_for_mic, MUSB_HOST);
			printf("g_uac_mic: stopped\n");
			return 0;
		default:
			break;
		}
	}

	if (type_arg && (strcmp(type_arg, "pattern") == 0)) {
		pattern_mode = true;
	}

	if (pattern_mode) {
		/* pattern 模式：无需 wav 文件，格式由 Host (Alt) 决定；此处仅设默认回退值 */
		g_mic_ctx = calloc(1, sizeof(*g_mic_ctx));
		if (!g_mic_ctx) {
			printf("g_uac_mic: no memory\n");
			return -1;
		}
		g_mic_ctx->fd = -1;
		g_mic_ctx->pattern_mode = true;
		g_mic_ctx->frame_idx = 0;
		/* No forced override — prefer driver/Host-selected format.
		 * Initialize to 0 to indicate \"unknown\"; code that uses these
		 * values will fall back to safe defaults only if both ctx and
		 * local values are unset.
		 */
		g_mic_ctx->sample_rate = 0;
		g_mic_ctx->channels = 0;
		g_mic_ctx->bits_per_sample = 0;
	} else {
		/* wav 模式：需要 wav 文件路径 */
		if (optind >= argc) {
			printf("g_uac_mic: need wav path (e.g. /media/sda1/xx.wav)\n");
			usbd_uac_mic_help();
			return -1;
		}
		wav_path = argv[optind];

		g_mic_ctx = calloc(1, sizeof(*g_mic_ctx));
		if (!g_mic_ctx) {
			printf("g_uac_mic: no memory\n");
			return -1;
		}

		g_mic_ctx->fd = open(wav_path, O_RDONLY);
		if (g_mic_ctx->fd < 0) {
			printf("g_uac_mic: cannot open %s\n", wav_path);
			free(g_mic_ctx);
			g_mic_ctx = NULL;
			return -1;
		}

		ret = parse_wav_header(g_mic_ctx->fd, g_mic_ctx);
		if (ret != 0) {
			close(g_mic_ctx->fd);
			free(g_mic_ctx);
			g_mic_ctx = NULL;
			return -1;
		}

		g_mic_ctx->pattern_mode = false;

		/* 格式以 WAV 头为准；运行时 Host 选中的格式会在开流时同步到 ctx->config */
	}

	g_mic_ctx->frame_buf = memalign(32, buf_size);
	if (!g_mic_ctx->frame_buf) {
		printf("g_uac_mic: no memory for frame buf\n");
		if (g_mic_ctx->fd >= 0) {
			close(g_mic_ctx->fd);
		}
		free(g_mic_ctx);
		g_mic_ctx = NULL;
		return -1;
	}
	g_mic_ctx->frame_buf_size = buf_size;
	g_mic_ctx->loop = pattern_mode ? false : true;

	if (!udc_name) {
		udc_name = get_udc_name(g_usb_port_for_mic);
	}

	/* 打印当前 Mic 描述符中支持的格式档位（与多 Alt 对应），便于调试与确认 */
	{
		uac_mic_format_info_t formats[UAC1_MIC_FORMAT_COUNT];
		int cnt = 0;
		if (hcusb_gadget_uac_enum_mic_formats(formats,
						      UAC1_MIC_FORMAT_COUNT,
						      &cnt) == 0) {
			int i;
			printf("g_uac_mic: supported mic formats (by Alt/format_index):\n");
			for (i = 0; i < cnt; i++) {
				printf("  index=%u (Alt%u): %u Hz, %u ch, %u bit\n",
				       formats[i].format_index,
				       formats[i].format_index,
				       (unsigned int)formats[i].sample_rate,
				       (unsigned int)formats[i].channels,
				       (unsigned int)formats[i].bits_per_sample);
			}
		}
	}

	g_mic_ctx->ctx.get_frame = mic_get_frame;
	g_mic_ctx->ctx.on_config_changed = mic_on_config_changed;
	g_mic_ctx->ctx.on_stream_switch = mic_on_stream_switch;
	g_mic_ctx->ctx.priv = NULL;
	g_mic_ctx->ctx.priv_driver = NULL;

	ret = hcusb_gadget_uac_register_microphone(&g_mic_ctx->ctx);
	if (ret != 0) {
		printf("g_uac_mic: register_microphone failed %d\n", ret);
		if (g_mic_ctx->fd >= 0) {
			close(g_mic_ctx->fd);
		}
		free(g_mic_ctx->frame_buf);
		free(g_mic_ctx);
		g_mic_ctx = NULL;
		return -1;
	}

	/* 新推荐流程：先 register_microphone，再调用 init_v2 完成初始化+挂载 */
	ret = hcusb_gadget_uac_init_v2(udc_name);
	if (ret != 0) {
		printf("g_uac_mic: init_v2 failed %d\n", ret);
		hcusb_gadget_uac_unregister_microphone(&g_mic_ctx->ctx);
		hcusb_gadget_uac_deinit_v2();
		if (g_mic_ctx->fd >= 0) {
			close(g_mic_ctx->fd);
		}
		free(g_mic_ctx->frame_buf);
		free(g_mic_ctx);
		g_mic_ctx = NULL;
		return -1;
	}

	hcusb_set_mode(g_usb_port_for_mic, MUSB_PERIPHERAL);
	if (g_mic_ctx->pattern_mode) {
		printf("g_uac_mic: running, pattern mode -> format determined by host (Alt1=48K, Alt2=44.1K, Alt3=16K, 1ch 16bit)\n");
	} else {
		printf("g_uac_mic: running, %s (%u Hz, %u ch, %u bit) -> UAC mic (host selects rate via Alt)\n",
		       wav_path, (unsigned int)g_mic_ctx->sample_rate,
		       (unsigned int)g_mic_ctx->channels,
		       (unsigned int)g_mic_ctx->bits_per_sample);
	}
	return 0;
}

CONSOLE_CMD(g_uac_mic, "usb", setup_g_uac_mic, CONSOLE_CMD_MODE_SELF,
	    "UAC mic gadget: send WAV file as microphone (new API)")
