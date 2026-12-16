#include <unistd.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <stdbool.h>
#include <stdint.h>
#include <sys/ioctl.h>
#include <fcntl.h>
#include <hcuapi/pinmux.h>
#include <hcuapi/snd.h>
#include <hcuapi/avsync.h>
#include <kernel/lib/console.h>
#include <pthread.h>

static volatile bool stop_pcmi0 = false;
static FILE *record_file = NULL;

struct pcmi0_record_config {
	int rate;
	int channels;
	int bitdepth;
};

static struct pcmi0_record_config g_record_cfg = {
	.rate = 44100,
	.channels = 2,
	.bitdepth = 16,
};

static pthread_t pcmi0_thread_id = 0;

static void *pcmi0_test_thread(void *arg)
{
	struct snd_pcm_params params = {0};
	const int period_size = 1536;
	const int channels = g_record_cfg.channels;
	const int rate = g_record_cfg.rate;
	const int periods = 16;
	int bitdepth = g_record_cfg.bitdepth;
	size_t bytes_per_sample = 0;
	const size_t buf_size = (size_t)period_size;

	uint8_t *buf = NULL;
	int ret = 0;
	int snd_pcmi0_fd = -1;
	int snd_i2so_fd = -1;
	struct snd_xfer xfer = {0};
	size_t data_bytes = 0;

	(void)arg;

	buf = malloc(buf_size);
	if (!buf) {
		printf("malloc buffer failed\n");
		goto cleanup;
	}

	snd_pcmi0_fd = open("/dev/sndC0pcmi0", O_WRONLY);
	if (snd_pcmi0_fd < 0) {
		printf("open pcmi0 error\n");
		goto cleanup;
	}
	printf("open pcmi0 ok\n");
	snd_i2so_fd = open("/dev/sndC0i2so", O_WRONLY);
	if (snd_i2so_fd < 0) {
		printf("open i2so error\n");
		goto cleanup;
	}
	printf("open i2so ok\n");

	params.access = SND_PCM_ACCESS_RW_INTERLEAVED;
	switch (bitdepth) {
	case 8:
		params.format = SND_PCM_FORMAT_S8;
		bytes_per_sample = 1;
		break;
	case 16:
		params.format = SND_PCM_FORMAT_S16_LE;
		bytes_per_sample = 2;
		break;
	case 24:
		params.format = SND_PCM_FORMAT_S24_LE;
		bitdepth = 32;
		bytes_per_sample = 4;
		break;
	case 32:
		params.format = SND_PCM_FORMAT_S32_LE;
		bytes_per_sample = 4;
		break;
	default:
		printf("unsupported bitdepth, use 16\n");
		bitdepth = 16;
		params.format = SND_PCM_FORMAT_S16_LE;
		bytes_per_sample = 2;
		break;
	}
	params.sync_mode = AVSYNC_TYPE_FREERUN;
	params.align = SND_PCM_ALIGN_RIGHT;// The MIC data needs to be shifted by 3 bytes when it is 32 bits.
	params.rate = rate;
	params.channels = channels;
	params.period_size = period_size;
	params.periods = periods;
	params.bitdepth = bitdepth;
	params.start_threshold = 1;
	if (ioctl(snd_pcmi0_fd, SND_IOCTL_HW_PARAMS, &params) < 0) {
		printf("SND_IOCTL_HW_PARAMS failed\n");
		goto cleanup;
	}
	if (ioctl(snd_pcmi0_fd, SND_IOCTL_START, 0) < 0) {
		printf("SND_IOCTL_START failed\n");
		goto cleanup;
	}
	if (ioctl(snd_i2so_fd, SND_IOCTL_HW_PARAMS, &params) < 0) {
		printf("SND_IOCTL_HW_PARAMS failed\n");
		goto cleanup;
	}
	if (ioctl(snd_i2so_fd, SND_IOCTL_START, 0) < 0) {
		printf("SND_IOCTL_START failed\n");
		goto cleanup;
	}
	printf("start record\n");
	usleep(50 * 1000);

	if (bytes_per_sample == 0 || channels <= 0 || rate <= 0) {
		printf("invalid record parameters\n");
		goto cleanup;
	}
	if ((buf_size % ((size_t)channels * bytes_per_sample)) != 0) {
		printf("invalid buffer size\n");
		goto cleanup;
	}
	xfer.data = buf;
	xfer.frames = buf_size / ((size_t)channels * bytes_per_sample);
	do {
		ret = ioctl(snd_pcmi0_fd, SND_IOCTL_XFER, &xfer);
		if (ret < 0) {
			usleep(1000);
			continue;
		}
		if (record_file) {
			data_bytes = (size_t)xfer.frames * (size_t)channels * bytes_per_sample;
			fwrite(buf, 1, data_bytes, record_file);
		} else {
			ioctl(snd_i2so_fd, SND_IOCTL_XFER, &xfer);
		}
	} while (!stop_pcmi0);

cleanup:
	if (record_file) {
		fclose(record_file);
		record_file = NULL;
	}
	if (snd_pcmi0_fd >= 0) {
		printf("record done, dump data to check\n");
		ioctl(snd_pcmi0_fd, SND_IOCTL_DROP, 0);
		ioctl(snd_pcmi0_fd, SND_IOCTL_HW_FREE, 0);
		close(snd_pcmi0_fd);
	}
	if (snd_i2so_fd >= 0) {
		ioctl(snd_i2so_fd, SND_IOCTL_DROP, 0);
		ioctl(snd_i2so_fd, SND_IOCTL_HW_FREE, 0);
		close(snd_i2so_fd);
	}
	free(buf);
	return NULL;
}

static int pcmi0_record_start(int argc, char *argv[])
{
	int ret;
	long value = 0;
	int rate = g_record_cfg.rate;
	int channels = g_record_cfg.channels;
	int bitdepth = g_record_cfg.bitdepth;

	if (argc < 2 || argc > 5) {
		printf("Usage: pcmi0_record_start <file> [bitdepth] [samplerate] [channels]\n");
		return -1;
	}
	if (argc >= 3) {
		value = strtol(argv[2], NULL, 10);
		if (value > 0) {
			bitdepth = (int)value;
		} else {
			printf("invalid bitdepth\n");
			return -1;
		}
	}
	if (argc >= 4) {
		value = strtol(argv[3], NULL, 10);
		if (value > 0) {
			rate = (int)value;
		} else {
			printf("invalid samplerate\n");
			return -1;
		}
	}
	if (argc >= 5) {
		value = strtol(argv[4], NULL, 10);
		if (value > 0) {
			channels = (int)value;
		} else {
			printf("invalid channels\n");
			return -1;
		}
	}

	if (pcmi0_thread_id) {
		printf("pcmi0 record already running\n");
		return -1;
	}

	g_record_cfg.rate = rate;
	g_record_cfg.channels = channels;
	g_record_cfg.bitdepth = bitdepth;

	stop_pcmi0 = false;
	record_file = fopen(argv[1], "wb");
	if (!record_file) {
		printf("fopen failed\n");
		//return -1;
	}
	printf("fopen ok\n");

	ret = pthread_create(&pcmi0_thread_id, NULL, pcmi0_test_thread, NULL);
	if (ret) {
		fclose(record_file);
		record_file = NULL;
		pcmi0_thread_id = 0;
		return -1;
	}

	return 0;
}

static int pcmi0_record_stop(int argc, char *argv[])
{
	(void)argc;
	(void)argv;

	stop_pcmi0 = true;
	if (pcmi0_thread_id)
		pthread_join(pcmi0_thread_id, NULL);
	pcmi0_thread_id = 0;
	return 0;
}
//use hichip_hc16xx_db_d5200_v11_projector_defconfig,<PINPAD_L17 8 PINPAD_L18 8> for i2c3
CONSOLE_CMD(pcmi0_record_start, "snd", pcmi0_record_start, CONSOLE_CMD_MODE_SELF, "pcmi0_record_start a.pcm [bitdepth] [samplerate] [channels]")
CONSOLE_CMD(pcmi0_record_stop, "snd", pcmi0_record_stop, CONSOLE_CMD_MODE_SELF, "stop pcmi test")
