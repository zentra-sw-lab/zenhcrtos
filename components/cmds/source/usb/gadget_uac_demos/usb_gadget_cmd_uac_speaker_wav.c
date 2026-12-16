/*
 * UAC Gadget Demo: 扬声器模式，接收 Host 下发的音频流并保存为 WAV 文件
 * 命令: g_uac_spk [-p <usb_port>] <output_wav_path>
 */
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <getopt.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>

#include <kernel/lib/console.h>
#include <kernel/drivers/hcusb.h>
#include <kernel/drivers/hcusb_gadget_uac.h>

#define WAV_HEADER_SIZE 44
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

struct uac_spk_wav_ctx {
	struct uac_speaker_context ctx;
	int fd;
	const char *path;
	uint32_t sample_rate;
	uint8_t  channels;
	uint8_t  bits_per_sample;
	size_t   pcm_bytes_written; /* 本段流已写入的 PCM 字节数 */
	size_t   total_pcm_bytes;   /* 累计 PCM 长度，多次 stream on 时追加用 */
	bool     header_written;    /* 是否已写占位头 */
};

static struct uac_spk_wav_ctx *g_spk_ctx;
static int g_usb_port_for_spk;

static void write_wav_header(int fd, uint32_t sample_rate, uint8_t ch,
			     uint8_t bits, uint32_t data_size)
{
	struct wav_header hdr;
	uint32_t file_size = (uint32_t)(sizeof(hdr) + data_size);

	memset(&hdr, 0, sizeof(hdr));
	hdr.riff_magic = WAV_RIFF_MAGIC;
	hdr.file_size = file_size - 8;
	hdr.wave_magic = WAV_WAVE_MAGIC;
	hdr.fmt_magic = WAV_FMT_MAGIC;
	hdr.fmt_size = 16;
	hdr.audio_format = WAV_PCM_FORMAT;
	hdr.num_channels = ch;
	hdr.sample_rate = sample_rate;
	hdr.bits_per_sample = bits;
	hdr.byte_rate = sample_rate * ch * (bits / 8);
	hdr.block_align = ch * (bits / 8);
	hdr.data_magic = WAV_DATA_MAGIC;
	hdr.data_size = data_size;

	if (lseek(fd, 0, SEEK_SET) != 0) {
		return;
	}
	write(fd, &hdr, sizeof(hdr));
}

static int spk_put_frame(struct uac_speaker_context *ctx,
			uint8_t *frame, int frame_sz)
{
	struct uac_spk_wav_ctx *c = (struct uac_spk_wav_ctx *)ctx;
	ssize_t n;

	{	//TODO: just for debug, remove before commit
		static unsigned int put_frame_log_cnt;

		if (put_frame_log_cnt < 3) {
			printf("[g_uac_spk] spk_put_frame: ctx=%p fd=%d frame_sz=%d (cnt=%u)\n",
				(void *)ctx, c ? c->fd : -1, frame_sz, put_frame_log_cnt);
			put_frame_log_cnt++;
		}
	}

	if (!c || c->fd < 0 || frame_sz <= 0) {
		return -1;
	}

	n = write(c->fd, frame, (size_t)frame_sz);
	if (n != frame_sz) {
		printf("g_uac_spk: write failed\n");
		return -1;
	}
	c->pcm_bytes_written += (size_t)n;
	return 0;
}

static int spk_on_config_changed(struct uac_speaker_context *ctx,
				 const uac_speaker_config_t *new_config)
{
	(void)ctx;
	/* 驱动在调用本回调前已把 new_config 写入 ctx->config，二者一致，无需再拷贝 */

	printf("g_uac_spk: config changed -> %u Hz, %u ch, %u bit, streaming=%d\n",
	       (unsigned int)new_config->sample_rate,
	       (unsigned int)new_config->channels,
	       (unsigned int)new_config->bits_per_sample,
	       new_config->is_streaming ? 1 : 0);
	return 0;
}

static int spk_on_stream_switch(struct uac_speaker_context *ctx, bool is_on)
{
	struct uac_spk_wav_ctx *c = (struct uac_spk_wav_ctx *)ctx;

	printf("[g_uac_spk] spk_on_stream_switch: ctx=%p is_on=%d (stream %s)\n",
	       (void *)ctx, is_on, is_on ? "on" : "off");
	printf("g_uac_spk: stream %s\n", is_on ? "on" : "off");
	if (!c) {
		printf("[g_uac_spk] on_stream_switch: c is NULL\n");
		return 0;
	}
	if (is_on) {
		c->pcm_bytes_written = 0;
		c->header_written = true;
		/* 头中 data_size 先写当前累计长度，使文件在多次 stream on 间仍合法 */
		write_wav_header(c->fd, c->sample_rate, c->channels,
				 c->bits_per_sample, (uint32_t)c->total_pcm_bytes);
		/* 从上次结束位置追加写，避免覆盖前一段 PCM */
		if (lseek(c->fd, WAV_HEADER_SIZE + c->total_pcm_bytes, SEEK_SET) !=
		    (off_t)(WAV_HEADER_SIZE + c->total_pcm_bytes)) {
			printf("g_uac_spk: seek to append position failed\n");
		}
	} else {
		/* 流结束：累计本段长度并回写正确 WAV 头 */
		c->total_pcm_bytes += c->pcm_bytes_written;
		write_wav_header(c->fd, c->sample_rate, c->channels,
				 c->bits_per_sample, (uint32_t)c->total_pcm_bytes);
	}
	return 0;
}

static void usbd_uac_spk_help(void)
{
	printf("g_uac_spk: UAC speaker gadget, save Host audio to WAV file\n");
	printf("  g_uac_spk [-p <usb_port>] <output_wav_path>\n");
	printf("  -p: USB port (default 0); -s: stop (deinit)\n");
	printf("  Output: PCM 16bit LE, format from UAC descriptor (多 Alt 可通过枚举确认)\n");
}

static int setup_g_uac_spk(int argc, char **argv)
{
	int ch;
	const char *udc_name = NULL;
	const char *out_path = NULL;
	int ret;
	uint32_t rate = 48000;
	uint8_t ch_num = 2;
	uint8_t bits = 16;

	g_usb_port_for_spk = 0;
	opterr = 0;
	optind = 0;

	while ((ch = getopt(argc, argv, "hHsSp:P:")) != -1) {
		switch (ch) {
		case 'h':
		case 'H':
			usbd_uac_spk_help();
			return 0;
		case 'p':
		case 'P':
			g_usb_port_for_spk = atoi(optarg);
			udc_name = get_udc_name(g_usb_port_for_spk);
			if (!udc_name) {
				printf("g_uac_spk: invalid -p %s\n", optarg);
				return -1;
			}
			printf("g_uac_spk: use usb#%d\n", g_usb_port_for_spk);
			break;
		case 's':
		case 'S':
			if (g_spk_ctx) {
				hcusb_gadget_uac_unregister_speaker(&g_spk_ctx->ctx);
				hcusb_gadget_uac_deinit_v2();

				if (g_spk_ctx->fd >= 0) {
					if (g_spk_ctx->header_written) {
					size_t total_bytes;
					total_bytes = g_spk_ctx->total_pcm_bytes +
						      g_spk_ctx->pcm_bytes_written;
					write_wav_header(g_spk_ctx->fd,
							g_spk_ctx->sample_rate,
							g_spk_ctx->channels,
							g_spk_ctx->bits_per_sample,
							(uint32_t)total_bytes);
					}
					close(g_spk_ctx->fd);
				}

				free(g_spk_ctx);
				g_spk_ctx = NULL;
			}
			hcusb_set_mode(g_usb_port_for_spk, MUSB_HOST);
			printf("g_uac_spk: stopped\n");
			return 0;
		default:
			break;
		}
	}

	if (optind >= argc) {
		printf("g_uac_spk: need output path (e.g. /media/sda1/out.wav)\n");
		usbd_uac_spk_help();
		return -1;
	}
	out_path = argv[optind];

	g_spk_ctx = calloc(1, sizeof(*g_spk_ctx));
	if (!g_spk_ctx) {
		printf("g_uac_spk: no memory\n");
		return -1;
	}

	g_spk_ctx->fd = open(out_path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
	if (g_spk_ctx->fd < 0) {
		printf("g_uac_spk: cannot create %s\n", out_path);
		free(g_spk_ctx);
		g_spk_ctx = NULL;
		return -1;
	}
	g_spk_ctx->path = out_path;
	g_spk_ctx->sample_rate = rate;
	g_spk_ctx->channels = ch_num;
	g_spk_ctx->bits_per_sample = bits;
	g_spk_ctx->pcm_bytes_written = 0;
	g_spk_ctx->header_written = false;

	g_spk_ctx->ctx.put_frame = spk_put_frame;
	g_spk_ctx->ctx.on_config_changed = spk_on_config_changed;
	g_spk_ctx->ctx.on_stream_switch = spk_on_stream_switch;
	g_spk_ctx->ctx.priv = NULL;
	g_spk_ctx->ctx.priv_driver = NULL;

	/* 打印当前 Speaker 描述符中支持的格式档位（与 Alt 对应），便于调试与确认 */
	{
		uac_spk_format_info_t formats[UAC1_SPK_FORMAT_COUNT];
		int cnt = 0;
		if (hcusb_gadget_uac_enum_spk_formats(formats,
						      UAC1_SPK_FORMAT_COUNT,
						      &cnt) == 0) {
			int i;
			printf("g_uac_spk: supported speaker formats (by Alt/format_index):\n");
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

	printf("[g_uac_spk] calling hcusb_gadget_uac_register_speaker(ctx=%p)\n", (void *)&g_spk_ctx->ctx);
	ret = hcusb_gadget_uac_register_speaker(&g_spk_ctx->ctx);
	if (ret != 0) {
		printf("g_uac_spk: register_speaker failed %d\n", ret);
		close(g_spk_ctx->fd);
		free(g_spk_ctx);
		g_spk_ctx = NULL;
		return -1;
	}

	if (!udc_name)
		udc_name = get_udc_name(g_usb_port_for_spk);
	printf("[g_uac_spk] calling hcusb_gadget_uac_init_v2(%s)\n", udc_name ? udc_name : "(null)");
	/* 新推荐流程：先 register_speaker，再调用 init_v2 完成初始化+挂载 */
	ret = hcusb_gadget_uac_init_v2(udc_name);
	if (ret != 0) {
		printf("g_uac_spk: init_v2 failed %d\n", ret);
		hcusb_gadget_uac_unregister_speaker(&g_spk_ctx->ctx);
		hcusb_gadget_uac_deinit_v2();
		close(g_spk_ctx->fd);
		free(g_spk_ctx);
		g_spk_ctx = NULL;
		return -1;
	}

	hcusb_set_mode(g_usb_port_for_spk, MUSB_PERIPHERAL);
	printf("g_uac_spk: running, UAC speaker -> %s (%u Hz, %u ch, %u bit)\n",
	       out_path, (unsigned int)rate, (unsigned int)ch_num,
	       (unsigned int)bits);
	return 0;
}

CONSOLE_CMD(g_uac_spk, "usb", setup_g_uac_spk, CONSOLE_CMD_MODE_SELF,
	    "UAC speaker gadget: save Host audio to WAV file (new API)")
