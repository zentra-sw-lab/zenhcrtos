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
#include "wav_header.h"

#define REC_PERIOD_SIZE 1536

static volatile int g_i2si_rec_stop = 0;
static pthread_t g_i2si_rec_thread = 0;
static FILE *g_rec_file = NULL;

static int g_rec_rate = 48000;
static int g_rec_pcm_source = SND_PCM_SOURCE_AUDPAD;
static int g_rec_pcm_dest = SND_PCM_DEST_DMA;
static int g_rec_is_b = 0;
static char *g_rec_path = NULL;

static int open_i2so_play(int is_b, int rate, int channels, int bitdepth)
{
	struct snd_pcm_params params = { 0 };
	const char *dev = is_b ? "/dev/sndC2i2sob" : "/dev/sndC0i2so";
	int fd = open(dev, O_WRONLY);

	if (fd < 0) {
		printf("open %s failed\n", dev);
		return -1;
	}

	params.access = SND_PCM_ACCESS_RW_INTERLEAVED;
	params.format = SND_PCM_FORMAT_S16_LE;
	params.sync_mode = AVSYNC_TYPE_FREERUN;
	params.align = SND_PCM_ALIGN_LEFT;
	params.rate = rate;
	params.channels = channels;
	params.period_size = REC_PERIOD_SIZE;
	params.periods = 16;
	params.bitdepth = bitdepth;
	params.start_threshold = 1;

	if (ioctl(fd, SND_IOCTL_HW_PARAMS, &params) < 0) {
		printf("i2so hw params failed\n");
		close(fd);
		return -1;
	}
	if (ioctl(fd, SND_IOCTL_START, 0) < 0) {
		printf("i2so start failed\n");
		close(fd);
		return -1;
	}
	return fd;
}

static void *i2si_record_thread(void *arg)
{
	struct snd_pcm_params params = { 0 };
	struct pollfd pfd;
	struct snd_xfer xfer = { 0 };
	char *buf = NULL;
	int read_size = REC_PERIOD_SIZE;
	int snd_in_fd = -1;
	int snd_out_fd = -1;
	int ret = 0;

	const char *in_dev = g_rec_is_b ? "/dev/sndC2i2sib" : "/dev/sndC0i2si";

	buf = malloc(read_size);
	if (!buf) {
		printf("alloc buffer failed\n");
		goto out;
	}
	memset(buf, 0, read_size);

	snd_in_fd = open(in_dev, O_WRONLY);
	if (snd_in_fd < 0) {
		printf("open %s failed\n", in_dev);
		goto out;
	}

	memset(&pfd, 0, sizeof(pfd));
	pfd.fd = snd_in_fd;
	pfd.events = POLLIN | POLLRDNORM;

	params.access = SND_PCM_ACCESS_RW_INTERLEAVED;
	params.format = SND_PCM_FORMAT_S16_LE;
	params.sync_mode = AVSYNC_TYPE_FREERUN;
	params.align = SND_PCM_ALIGN_RIGHT;
	params.rate = g_rec_rate;
	params.channels = 2;
	params.period_size = read_size;
	params.periods = 16;
	params.bitdepth = 16;
	params.start_threshold = 1;
	params.pcm_source = g_rec_pcm_source;
	params.pcm_dest = g_rec_pcm_dest;
	params.ch_mode = SND_CH_MODE_STEREO;

	if (g_rec_pcm_dest == SND_PCM_DEST_BYPASS) {
		snd_out_fd = open_i2so_play(g_rec_is_b, g_rec_rate, 2, 16);
		if (snd_out_fd < 0) {
			goto out;
		}
	}

	ret = ioctl(snd_in_fd, SND_IOCTL_HW_PARAMS, &params);
	if (ret < 0) {
		printf("i2si hw params failed\n");
		goto out;
	}

	ret = ioctl(snd_in_fd, SND_IOCTL_START, 0);
	if (ret < 0) {
		printf("i2si start failed\n");
		goto out;
	}

	if (g_rec_pcm_dest == SND_PCM_DEST_DMA && g_rec_path) {
		if (strstr(g_rec_path, ".wav") != NULL) {
			struct wave_header header = { 0 };
			snd_generate_wave_header(&header, g_rec_rate, params.bitdepth, 2);
			fwrite(&header, sizeof(header), 1, g_rec_file);
		}
	}

	xfer.data = buf;
	xfer.frames = read_size / (2 * (params.bitdepth / 8));

	while (!g_i2si_rec_stop) {
		if (g_rec_pcm_dest == SND_PCM_DEST_BYPASS) {
			usleep(20000);
			continue;
		}
		ret = ioctl(snd_in_fd, SND_IOCTL_XFER, &xfer);
		if (ret < 0) {
			usleep(10*1000);
			poll(&pfd, 1, 100);
			continue;
		}
		if (g_rec_file) {
			fwrite(xfer.data, read_size, 1, g_rec_file);
		}
	}

	ioctl(snd_in_fd, SND_IOCTL_DROP, 0);
	ioctl(snd_in_fd, SND_IOCTL_HW_FREE, 0);

out:
	if (snd_in_fd >= 0) {
		close(snd_in_fd);
	}
	if (snd_out_fd >= 0) {
		ioctl(snd_out_fd, SND_IOCTL_DROP, 0);
		ioctl(snd_out_fd, SND_IOCTL_HW_FREE, 0);
		close(snd_out_fd);
	}
	if (g_rec_file) {
		fclose(g_rec_file);
		g_rec_file = NULL;
	}
	free(buf);
	free(g_rec_path);
	g_rec_path = NULL;
	g_i2si_rec_stop = 0;
	return NULL;
}

static void i2si_rec_usage(const char *name)
{
	printf("Usage:\n");
	printf("  %s rec <i2si|i2sib> <rate> <pcm_source> <pcm_dest> [path]\n", name);
	printf("    pcm_source: %d(AUDPAD) %d(HDMIRX) %d(AUDPADB)\n",
	       SND_PCM_SOURCE_AUDPAD, SND_PCM_SOURCE_HDMIRX, SND_PCM_SOURCE_AUDPADB);
	printf("    pcm_dest  : %d(DMA) %d(BYPASS)\n",
	       SND_PCM_DEST_DMA, SND_PCM_DEST_BYPASS);
	printf("  %s stop\n", name);
}

static int i2si_rec_test(int argc, char *argv[])
{
	const char *cmd;
	const char *dev;

	if (argc < 2) {
		i2si_rec_usage(argv[0]);
		return -1;
	}

	cmd = argv[1];
	if (!strcmp(cmd, "stop")) {
		g_i2si_rec_stop = 1;
		return 0;
	}

	if (argc < 6) {
		i2si_rec_usage(argv[0]);
		return -1;
	}

	if (g_i2si_rec_thread) {
		g_i2si_rec_stop = 1;
		usleep(20000);
	}

	dev = argv[2];
	if (!strcmp(dev, "i2si")) {
		g_rec_is_b = 0;
	} else if (!strcmp(dev, "i2sib")) {
		g_rec_is_b = 1;
	} else {
		printf("invalid device: %s\n", dev);
		return -1;
	}

	g_rec_rate = atoi(argv[3]);
	g_rec_pcm_source = atoi(argv[4]);
	g_rec_pcm_dest = atoi(argv[5]);

	if (g_rec_rate <= 0) {
		g_rec_rate = 48000;
	}

	if (g_rec_pcm_dest == SND_PCM_DEST_DMA) {
		if (argc < 7) {
			printf("path required when pcm_dest is DMA\n");
			return -1;
		}
		g_rec_path = strdup(argv[6]);
		if (!g_rec_path) {
			printf("alloc path failed\n");
			return -1;
		}
		g_rec_file = fopen(g_rec_path, "w+");
		if (!g_rec_file) {
			printf("open file failed: %s\n", g_rec_path);
			free(g_rec_path);
			g_rec_path = NULL;
			return -1;
		}
	} else if (g_rec_pcm_dest == SND_PCM_DEST_BYPASS) {
		g_rec_path = NULL;
	} else {
		printf("invalid pcm_dest: %d\n", g_rec_pcm_dest);
		return -1;
	}

	g_i2si_rec_stop = 0;
	if (pthread_create(&g_i2si_rec_thread, NULL, i2si_record_thread, NULL) != 0) {
		printf("create thread failed\n");
		g_i2si_rec_stop = 1;
		return -1;
	}
	pthread_detach(g_i2si_rec_thread);
	return 0;
}

CONSOLE_CMD(i2si_rec_test, "snd", i2si_rec_test, CONSOLE_CMD_MODE_SELF,
	    "i2si/i2sib record test")
