#include <unistd.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <pthread.h>
#include <kernel/lib/console.h>
#include <hcuapi/snd.h>
#include <hcuapi/avsync.h>
#include "wavreader.h"

#define RESAMPLE_DEV_MAX 4
#define RESAMPLE_IN_FRAMES 1024
#define RESAMPLE_PERIOD_SIZE 2048

struct resample_state {
	double pos;
	double step;
	int16_t last_frame[2];
	int has_last;
};

struct resample_play_args {
	char *wav_path;
	const char *dev_name;
	const char *dev_path;
	int mode;
};

struct resample_dev_ctx {
	const char *name;
	const char *path;
	pthread_t thread;
	volatile int running;
	volatile int stop;
};

static struct resample_dev_ctx g_resample_ctx[RESAMPLE_DEV_MAX] = {
	{ "i2so", "/dev/sndC0i2so", 0, 0, 0 },
	{ "i2sitx", "/dev/sndC0i2sitx", 0, 0, 0 },
	{ "spo", "/dev/sndC0spo", 0, 0, 0 },
	{ "i2sob", "/dev/sndC2i2sob", 0, 0, 0 },
};

static void resample_state_init(struct resample_state *st,
				unsigned int src_rate,
				unsigned int dst_rate)
{
	st->pos = 0.0;
	st->step = (double)src_rate / (double)dst_rate;
	st->has_last = 0;
}

static int resample_s16_stereo_linear(struct resample_state *st,
				      const int16_t *in,
				      int in_frames,
				      int16_t *out,
				      int out_capacity_frames)
{
	int out_frames = 0;
	int work_frames = in_frames + (st->has_last ? 1 : 0);
	int16_t *work = NULL;
	double pos = st->pos;

	if (st->step <= 0.0) {
		return 0;
	}

	if (work_frames < 2) {
		return 0;
	}

	work = (int16_t *)malloc(work_frames * 2 * sizeof(int16_t));
	if (!work) {
		return 0;
	}

	if (st->has_last) {
		work[0] = st->last_frame[0];
		work[1] = st->last_frame[1];
		memcpy(work + 2, in, in_frames * 2 * sizeof(int16_t));
	} else {
		memcpy(work, in, in_frames * 2 * sizeof(int16_t));
	}

	while ((pos + 1.0) < (double)work_frames &&
	       out_frames < out_capacity_frames) {
		int idx = (int)pos;
		double frac = pos - (double)idx;
		int16_t s0_l = work[idx * 2];
		int16_t s0_r = work[idx * 2 + 1];
		int16_t s1_l = work[(idx + 1) * 2];
		int16_t s1_r = work[(idx + 1) * 2 + 1];
		double v_l = (double)s0_l + ((double)(s1_l - s0_l) * frac);
		double v_r = (double)s0_r + ((double)(s1_r - s0_r) * frac);

		if (v_l > 32767.0) v_l = 32767.0;
		if (v_l < -32768.0) v_l = -32768.0;
		if (v_r > 32767.0) v_r = 32767.0;
		if (v_r < -32768.0) v_r = -32768.0;

		out[out_frames * 2] = (int16_t)v_l;
		out[out_frames * 2 + 1] = (int16_t)v_r;
		out_frames++;
		pos += st->step;
	}

	st->last_frame[0] = work[(work_frames - 1) * 2];
	st->last_frame[1] = work[(work_frames - 1) * 2 + 1];
	st->has_last = 1;
	st->pos = pos - (double)(work_frames - 1);

	free(work);
	return out_frames;
}

static struct resample_dev_ctx *resample_get_ctx(const char *name)
{
	int i;
	for (i = 0; i < RESAMPLE_DEV_MAX; i++) {
		if (!strcmp(name, g_resample_ctx[i].name)) {
			return &g_resample_ctx[i];
		}
	}
	return NULL;
}

static void *resample_play_thread(void *arg)
{
	struct resample_play_args *args = (struct resample_play_args *)arg;
	struct resample_dev_ctx *ctx = resample_get_ctx(args->dev_name);
	struct snd_pcm_params params = { 0 };
	struct snd_clk_info clk_info = { 0 };
	struct pollfd pfd;
	struct resample_state st = { 0 };
	void *wav = NULL;
	uint8_t *in_buf = NULL;
	uint8_t *out_buf = NULL;
	int format = 0, sampleRate = 0, channels = 0, bits = 0;
	int fd = -1;
	int ret = 0;
	int in_bytes = 0;
	unsigned int target_rate = 0;
	int out_capacity_frames = 0;
	int use_resample = 0;

	wav = wav_read_open(args->wav_path);
	if (!wav) {
		printf("open wav failed: %s\n", args->wav_path);
		goto out;
	}

	if (!wav_get_header(wav, &format, &channels, &sampleRate, &bits, NULL)) {
		printf("bad wav file: %s\n", args->wav_path);
		goto out;
	}
	if (format != 1 || channels != 2 || bits != 16) {
		printf("wav not supported: format=%d channels=%d bits=%d\n",
		       format, channels, bits);
		goto out;
	}

	fd = open(args->dev_path, O_WRONLY);
	if (fd < 0) {
		printf("open %s failed\n", args->dev_path);
		goto out;
	}

	target_rate = (unsigned int)sampleRate;
	printf("dev=%s wav_rate=%d mode=%s\n",
	       args->dev_name, sampleRate,
	       (args->mode == RESAMPLE_BY_USER) ? "upper" : "driver");

	params.access = SND_PCM_ACCESS_RW_INTERLEAVED;
	params.format = SND_PCM_FORMAT_S16_LE;
	params.sync_mode = AVSYNC_TYPE_FREERUN;
	params.align = SND_PCM_ALIGN_LEFT;
	params.rate = (unsigned int)sampleRate;
	params.resample_mode = (args->mode == RESAMPLE_BY_USER) ?
		RESAMPLE_BY_USER : RESAMPLE_BY_DRIVER;
	params.channels = 2;
	params.periods = 16;
	params.bitdepth = 16;
	params.start_threshold = 2;
	if (!strcmp(args->dev_name, "spo")) {
		params.pcm_source = SND_SPO_SOURCE_SPODMA;
	}
	params.period_size = RESAMPLE_PERIOD_SIZE;

	printf("hw_params: rate=%u src_rate=%u channels=%u format=%u\n",
	       params.rate, params.src_rate, params.channels, params.format);
	ret = ioctl(fd, SND_IOCTL_HW_PARAMS, &params);
	if (ret < 0) {
		printf("snd hw params failed\n");
		goto out;
	}

	memset(&clk_info, 0, sizeof(clk_info));
	if (ioctl(fd, SND_IOCTL_GET_CLK_INFO, &clk_info) == 0 &&
		clk_info.rate != 0) {
		target_rate = clk_info.rate;
	}
	use_resample = (args->mode == RESAMPLE_BY_USER) &&
		       (target_rate != (unsigned int)sampleRate);

	printf("ori_rate=%u lock_rate=%u use_resample=%d\n", sampleRate, target_rate, use_resample);

	in_bytes = RESAMPLE_IN_FRAMES * 2 * sizeof(int16_t);
	in_buf = (uint8_t *)malloc(in_bytes);
	if (!in_buf) {
		printf("alloc input buffer failed\n");
		goto out;
	}

	if (use_resample) {
		out_capacity_frames = (int)(((double)RESAMPLE_IN_FRAMES *
					     (double)target_rate /
					     (double)sampleRate) + 4);
		out_buf = (uint8_t *)malloc(out_capacity_frames * 2 * sizeof(int16_t));
		if (!out_buf) {
			printf("alloc output buffer failed\n");
			goto out;
		}
		resample_state_init(&st, sampleRate, target_rate);
	}
	ret = ioctl(fd, SND_IOCTL_START, 0);
	if (ret < 0) {
		printf("snd start failed\n");
		goto out;
	}

	memset(&pfd, 0, sizeof(pfd));
	pfd.fd = fd;
	pfd.events = POLLOUT | POLLWRNORM;
	printf("start play\n");
	while (!ctx->stop) {
		int read_bytes = wav_read_data(wav, in_buf, in_bytes);
		if (read_bytes <= 0) {
			break;
		}

		if (use_resample) {
			int in_frames = read_bytes / (2 * sizeof(int16_t));
			int out_frames = resample_s16_stereo_linear(
				&st, (int16_t *)in_buf, in_frames,
				(int16_t *)out_buf, out_capacity_frames);
			int out_bytes = out_frames * 2 * sizeof(int16_t);
			int written = 0;
			while (written < out_bytes && !ctx->stop) {
				struct snd_xfer xfer = { 0 };
				xfer.data = out_buf + written;
				xfer.frames = (out_bytes - written) / (2 * sizeof(int16_t));
				xfer.tstamp_ms = 0;
				ret = ioctl(fd, SND_IOCTL_XFER, &xfer);
				if (ret < 0) {
					poll(&pfd, 1, 100);
				} else {
					written += out_bytes;
				}
			}
		} else {
			int written = 0;
			while (written < read_bytes && !ctx->stop) {
				struct snd_xfer xfer = { 0 };
				xfer.data = in_buf + written;
				xfer.frames = (read_bytes - written) / (2 * sizeof(int16_t));
				xfer.tstamp_ms = 0;
				ret = ioctl(fd, SND_IOCTL_XFER, &xfer);
				if (ret < 0) {
					poll(&pfd, 1, 100);
				} else {
					written += read_bytes;
				}
			}
		}
	}
	printf("wait for drain\n");
	do {
		snd_pcm_uframes_t delay = 0;
		ioctl(fd, SND_IOCTL_DELAY, &delay);
		if ((uint64_t)delay * (2 * sizeof(int16_t)) > params.period_size) {
			usleep(20000);
		} else {
			break;
		}
	} while (!ctx->stop);
	printf("drain done\n");
	ioctl(fd, SND_IOCTL_DROP, 0);
	ioctl(fd, SND_IOCTL_HW_FREE, 0);
	printf("hw free done\n");
out:
	if (fd >= 0) {
		close(fd);
	}
	if (wav) {
		wav_read_close(wav);
	}
	free(in_buf);
	free(out_buf);
	if (ctx) {
		ctx->stop = 0;
		ctx->running = 0;
	}
	free(args->wav_path);
	free(arg);
	printf("resample_play_thread done\n");
	return NULL;
}

static void resample_usage(const char *name)
{
	printf("Usage:\n");
	printf("  %s play <i2so|i2sitx|spo|i2sob> <upper|driver> <wav_path>\n", name);
	printf("  %s stop <i2so|i2sitx|spo|i2sob>\n", name);
}

static int snd_resample_test(int argc, char *argv[])
{
	struct resample_dev_ctx *ctx = NULL;
	struct resample_play_args *args = NULL;
	const char *cmd = NULL;
	const char *dev = NULL;

	if (argc < 2) {
		resample_usage(argv[0]);
		return -1;
	}

	cmd = argv[1];

	if (!strcmp(cmd, "stop")) {
		if (argc == 2) {
			int i;
			for (i = 0; i < RESAMPLE_DEV_MAX; i++) {
				if (g_resample_ctx[i].running) {
					g_resample_ctx[i].stop = 1;
					printf("stop %s\n", g_resample_ctx[i].name);
				}
			}
			return 0;
		}

		dev = argv[2];
		ctx = resample_get_ctx(dev);
		if (!ctx) {
			printf("unknown device: %s\n", dev);
			return -1;
		}
		if (ctx->running) {
			ctx->stop = 1;
			printf("stop %s\n", dev);
		} else {
			printf("%s not running\n", dev);
		}
		return 0;
	}

	if (argc < 3) {
		resample_usage(argv[0]);
		return -1;
	}

	dev = argv[2];
	ctx = resample_get_ctx(dev);
	if (!ctx) {
		printf("unknown device: %s\n", dev);
		return -1;
	}

	if (strcmp(cmd, "play") != 0 || argc < 5) {
		resample_usage(argv[0]);
		return -1;
	}

	if (ctx->running) {
		ctx->stop = 1;
		printf("%s is running, stopping...\n", dev);
	}

	while (ctx->running) {
		usleep(10000);
	}

	args = (struct resample_play_args *)malloc(sizeof(*args));
	if (!args) {
		printf("alloc args failed\n");
		return -1;
	}

	memset(args, 0, sizeof(*args));
	args->dev_name = ctx->name;
	args->dev_path = ctx->path;
	args->wav_path = strdup(argv[4]);
	if (!args->wav_path) {
		printf("alloc wav path failed\n");
		free(args);
		return -1;
	}
	if (!strcmp(argv[3], "upper")) {
		args->mode = RESAMPLE_BY_USER;
	} else if (!strcmp(argv[3], "driver")) {
		args->mode = RESAMPLE_BY_DRIVER;
	} else {
		printf("mode must be upper or driver\n");
		free(args->wav_path);
		free(args);
		return -1;
	}

	ctx->stop = 0;
	ctx->running = 1;
	if (pthread_create(&ctx->thread, NULL, resample_play_thread, args) != 0) {
		printf("create thread failed\n");
		ctx->running = 0;
		free(args->wav_path);
		free(args);
		return -1;
	}
	pthread_detach(ctx->thread);
	return 0;
}

CONSOLE_CMD(snd_resample_test, "snd", snd_resample_test, CONSOLE_CMD_MODE_SELF,
	    "snd resample test")
