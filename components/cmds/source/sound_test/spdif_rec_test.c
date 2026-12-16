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

#define SPDIF_REC_PERIOD_SIZE 2048

static volatile int g_spdif_rec_stop = 0;
static pthread_t g_spdif_rec_thread = 0;
static FILE *g_spdif_file = NULL;
static char *g_spdif_path = NULL;

static int g_spdif_rate = 48000;
static int g_spdif_pcm_source = SND_PCM_SOURCE_AUDPAD;

static void *spdif_rec_thread(void *arg)
{
	struct snd_pcm_params params = { 0 };
	struct pollfd pfd;
	struct snd_xfer xfer = { 0 };
	char *buf = NULL;
	int read_size = SPDIF_REC_PERIOD_SIZE;
	int snd_in_fd = -1;
	int ret = 0;

	buf = malloc(read_size);
	if (!buf) {
		printf("alloc buffer failed\n");
		goto out;
	}
	memset(buf, 0, read_size);

	snd_in_fd = open("/dev/sndC1spin", O_WRONLY);
	if (snd_in_fd < 0) {
		printf("open /dev/sndC1spin failed\n");
		goto out;
	}

	memset(&pfd, 0, sizeof(pfd));
	pfd.fd = snd_in_fd;
	pfd.events = POLLIN | POLLRDNORM;

	params.access = SND_PCM_ACCESS_RW_INTERLEAVED;
	params.format = SND_PCM_FORMAT_S16_LE;
	params.sync_mode = AVSYNC_TYPE_FREERUN;
	params.align = SND_PCM_ALIGN_RIGHT;
	params.rate = g_spdif_rate;
	params.channels = 2;
	params.period_size = read_size;
	params.periods = 16;
	params.bitdepth = 16;
	params.start_threshold = 1;
	params.pcm_source = g_spdif_pcm_source;
	params.pcm_dest = SND_PCM_DEST_DMA;
	params.ch_mode = SND_CH_MODE_STEREO;

	ret = ioctl(snd_in_fd, SND_IOCTL_HW_PARAMS, &params);
	if (ret < 0) {
		printf("spdif hw params failed\n");
		goto out;
	}

	ret = ioctl(snd_in_fd, SND_IOCTL_START, 0);
	if (ret < 0) {
		printf("spdif start failed\n");
		goto out;
	}

	if (g_spdif_file && g_spdif_path) {
		if (strstr(g_spdif_path, ".wav") != NULL) {
			struct wave_header header = { 0 };
			snd_generate_wave_header(&header, g_spdif_rate, params.bitdepth, 2);
			fwrite(&header, sizeof(header), 1, g_spdif_file);
		}
	}

	xfer.data = buf;
	xfer.frames = read_size / (2 * (params.bitdepth / 8));

	while (!g_spdif_rec_stop) {
		ret = ioctl(snd_in_fd, SND_IOCTL_XFER, &xfer);
		if (ret < 0) {
			poll(&pfd, 1, 100);
			continue;
		}
		if (g_spdif_file) {
			fwrite(xfer.data, read_size, 1, g_spdif_file);
		}
	}

	ioctl(snd_in_fd, SND_IOCTL_DROP, 0);
	ioctl(snd_in_fd, SND_IOCTL_HW_FREE, 0);

out:
	if (snd_in_fd >= 0) {
		close(snd_in_fd);
	}
	if (g_spdif_file) {
		fclose(g_spdif_file);
		g_spdif_file = NULL;
	}
	free(buf);
	free(g_spdif_path);
	g_spdif_path = NULL;
	g_spdif_rec_stop = 0;
	return NULL;
}

static void spdif_rec_usage(const char *name)
{
	printf("Usage:\n");
	printf("  %s rec <rate> <pcm_source> [path]\n", name);
	printf("    pcm_source: %d(AUDPAD) %d(HDMIRX) %d(AUDPADB)\n",
	       SND_PCM_SOURCE_AUDPAD, SND_PCM_SOURCE_HDMIRX, SND_PCM_SOURCE_AUDPADB);
	printf("  %s stop\n", name);
}

static int spdif_rec_test(int argc, char *argv[])
{
	const char *cmd;

	if (argc < 2) {
		spdif_rec_usage(argv[0]);
		return -1;
	}

	cmd = argv[1];
	if (!strcmp(cmd, "stop")) {
		g_spdif_rec_stop = 1;
		return 0;
	}

	if (argc < 4 || strcmp(cmd, "rec") != 0) {
		spdif_rec_usage(argv[0]);
		return -1;
	}

	if (g_spdif_rec_thread) {
		g_spdif_rec_stop = 1;
		usleep(20000);
	}

	g_spdif_rate = atoi(argv[2]);
	g_spdif_pcm_source = atoi(argv[3]);

	if (g_spdif_rate <= 0) {
		g_spdif_rate = 48000;
	}

	if (argc >= 5) {
		g_spdif_path = strdup(argv[4]);
		if (!g_spdif_path) {
			printf("alloc path failed\n");
			return -1;
		}
		g_spdif_file = fopen(g_spdif_path, "w+");
		if (!g_spdif_file) {
			printf("open file failed: %s\n", g_spdif_path);
			free(g_spdif_path);
			g_spdif_path = NULL;
			return -1;
		}
	}

	g_spdif_rec_stop = 0;
	if (pthread_create(&g_spdif_rec_thread, NULL, spdif_rec_thread, NULL) != 0) {
		printf("create thread failed\n");
		g_spdif_rec_stop = 1;
		return -1;
	}
	pthread_detach(g_spdif_rec_thread);
	return 0;
}

CONSOLE_CMD(spdif_rec_test, "snd", spdif_rec_test, CONSOLE_CMD_MODE_SELF,
	    "spdif record test")
