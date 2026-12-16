#include <unistd.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <hcuapi/pinmux.h>
#include <hcuapi/snd.h>
#include <hcuapi/avsync.h>
#include <kernel/lib/console.h>
#include "wav_header.h"
#include <pthread.h>

static bool stop_tdmi = 0;
static FILE *record_file1 = NULL;
static int tdmi_channels = 2;
static int tdmi_record = 0;
#define HICHIP_ID_1600 0
#define HICHIP_ID_1700 1

static int chip_id = 0;
static pthread_t tdmi_thread_id = 0;

static void convert_noninterleave_to_interleave(
	const uint8_t* input, 
	uint8_t* output, 
	int channels, 
	size_t samples_per_channel, int sample_size) 
{
	// 计算每个通道的数据大小（字节）
	const size_t channel_size = samples_per_channel * sample_size;
    
	// 遍历每个样本
	for (size_t i = 0; i < samples_per_channel; i++) {
		// 遍历每个通道
		for (int c = 0; c < channels; c++) {
			// 计算输入位置（非交错格式）
			const size_t input_pos = c * channel_size + i * sample_size;
            
			// 计算输出位置（交错格式）
			const size_t output_pos = (i * channels + c) * sample_size;
            
			// 复制32位样本（4字节）
			memcpy(output + output_pos, input + input_pos, sample_size);
		}
	}
}

static void *tdmi_test_thread(void *arg)
{
	struct snd_pcm_params params = {0};
	int period_size = 2048;
	int channels = tdmi_channels;
	int rate = 44100;
	int periods = 16;
	int bitdepth = 16;

	char *buf = NULL;
	int ret = 0;
	snd_pcm_uframes_t poll_size = period_size;

	struct pollfd pfd;
	int snd_in_fd = 0;
	struct snd_xfer xfer = {0};
	int buf_size = period_size;

	buf = malloc (buf_size);
	memset(buf, 0, buf_size);
	char *temp_buffer = malloc (buf_size);

	if (tdmi_record == 1) {
		pinmux_configure(PINPAD_L02, 6);   //fs    i2si0   A3200
		pinmux_configure(PINPAD_L04, 6);   //mclk
		pinmux_configure(PINPAD_L05, 6);   //bclk
		pinmux_configure(PINPAD_L01, 6);   //datai
		snd_in_fd = open("/dev/sndC0tdmi", O_WRONLY);
		if(snd_in_fd < 0) {
			printf("open tdmi error \n");
			return NULL;
		}
		printf("open tdmi ok \n");
	} else {
		pinmux_configure(PINPAD_L05, 7);   //pdmi clk
		pinmux_configure(PINPAD_L01, 7);   //pdmi datai
		snd_in_fd = open("/dev/sndC0pdmi0", O_WRONLY);
		if(snd_in_fd < 0) {
			printf("open pdmi error \n");
			return NULL;
		}
		printf("open pdmi ok \n");
	}

	memset(&pfd, 0, sizeof(struct pollfd));
	pfd.fd = snd_in_fd;
	pfd.events = POLLIN | POLLRDNORM;
	if(chip_id == HICHIP_ID_1700) {
		params.access = SND_PCM_ACCESS_RW_INTERLEAVED;
	} else if(chip_id == HICHIP_ID_1600) {
		params.access = SND_PCM_ACCESS_RW_NONINTERLEAVED;
	}
	params.format = SND_PCM_FORMAT_S16_LE;
	params.sync_mode = AVSYNC_TYPE_FREERUN;
	params.align = SND_PCM_ALIGN_RIGHT;
	params.rate = rate;
	params.channels = channels;
	params.period_size = period_size;
	params.periods = periods;
	params.bitdepth = bitdepth;
	params.start_threshold = 1;
	ioctl(snd_in_fd, SND_IOCTL_HW_PARAMS, &params);
	ioctl(snd_in_fd, SND_IOCTL_START, 0);
	printf ("start record\n");
	usleep(50*1000);
	xfer.data = buf;
	xfer.frames = buf_size / (channels * params.bitdepth / 8);
	do {
		ret = ioctl(snd_in_fd, SND_IOCTL_XFER, &xfer);
		if (ret < 0) {
			usleep(1000);
			continue;
		}
		if((channels == 1) || (params.access == SND_PCM_ACCESS_RW_INTERLEAVED)) {
			if (record_file1) {
				fwrite(xfer.data, buf_size, 1, record_file1);
			}
		} else {
			if ((params.access == SND_PCM_ACCESS_RW_NONINTERLEAVED) && record_file1) {
				convert_noninterleave_to_interleave(xfer.data, temp_buffer, channels, xfer.frames,
					bitdepth / 8);
				fwrite(temp_buffer, buf_size, 1, record_file1);
			}
		}
	} while (!stop_tdmi);

	printf ("record done, dump data to check\n");
	if(record_file1) {
		fclose(record_file1);
		record_file1 = NULL;
		printf ("fclose file\n");
	}
	ioctl(snd_in_fd, SND_IOCTL_DROP, 0);
	ioctl(snd_in_fd, SND_IOCTL_HW_FREE, 0);
	close(snd_in_fd);
	free(buf);
	free(temp_buffer);
	return NULL;
}

static int tdmi_record_start(int argc, char *argv[])
{

	int ret;
	stop_tdmi = 0;
	tdmi_record = 1;
	chip_id = HICHIP_ID_1600;
	tdmi_channels = atoi(argv[1]);
	record_file1 = fopen(argv[2], "w+");
	if (record_file1) {
		printf("fopen1 ok\n");
	}
	ret = pthread_create(&tdmi_thread_id, NULL, tdmi_test_thread, NULL);
	if(ret) {
		return -1;
	}

	return 0;
}

static int pdmi_record_start(int argc, char *argv[])
{
	int ret;
	stop_tdmi = 0;
	tdmi_record = 0;
	chip_id = HICHIP_ID_1600;
	tdmi_channels = atoi(argv[1]);
	record_file1 = fopen(argv[2], "w+");
	if (record_file1) {
		printf("fopen1 ok\n");
	}
	ret = pthread_create(&tdmi_thread_id, NULL, tdmi_test_thread, NULL);
	if(ret) {
		return -1;
	}

	return 0;
}

static int tdmi_record_start_17(int argc, char *argv[])
{

	int ret;
	stop_tdmi = 0;
	tdmi_record = 1;
	chip_id = HICHIP_ID_1700;
	tdmi_channels = atoi(argv[1]);
	record_file1 = fopen(argv[2], "w+");
	if (record_file1) {
		printf("fopen1 ok\n");
	}
	ret = pthread_create(&tdmi_thread_id, NULL, tdmi_test_thread, NULL);
	if(ret) {
		return -1;
	}

	return 0;
}

static int pdmi_record_start_17(int argc, char *argv[])
{
	int ret;
	stop_tdmi = 0;
	tdmi_record = 0;
	chip_id = HICHIP_ID_1700;
	tdmi_channels = atoi(argv[1]);
	record_file1 = fopen(argv[2], "w+");
	if (record_file1) {
		printf("fopen1 ok\n");
	}
	ret = pthread_create(&tdmi_thread_id, NULL, tdmi_test_thread, NULL);
	if(ret) {
		return -1;
	}

	return 0;
}

static int record_stop(int argc, char *argv[])
{
	stop_tdmi = 1;
	chip_id = HICHIP_ID_1600;
	tdmi_record = 0;
	tdmi_channels = 0;
	if(tdmi_thread_id)
		pthread_join(tdmi_thread_id, NULL);
	tdmi_thread_id = 0;
	return 0;
}
//use hichip_hc16xx_db_a3300_v10_projector_cast_bl_defconfig, es7243 4 mic board:i2c addr= 0x13
//use hichip_hc16xx_db_a3300_v10_projector_cast_bl_defconfig, use pdmi adc 

CONSOLE_CMD(tdmi_record_start, "snd", tdmi_record_start, CONSOLE_CMD_MODE_SELF, "tdmi_record_start 8/2 a.wav")
CONSOLE_CMD(tdmi_record_stop, "snd", record_stop, CONSOLE_CMD_MODE_SELF, "tdmi_record_stop")
CONSOLE_CMD(pdmi_record_start, "snd", pdmi_record_start, CONSOLE_CMD_MODE_SELF, "pdmi_record_start 1 a.wav")//pdmi adc use 1 channel record
CONSOLE_CMD(pdmi_record_stop, "snd", record_stop, CONSOLE_CMD_MODE_SELF, "pdmi_record_stop")

CONSOLE_CMD(1700_tdmi_record_start, "snd", tdmi_record_start_17, CONSOLE_CMD_MODE_SELF, "tdmi_record_start 8/2 a.wav")
CONSOLE_CMD(1700_tdmi_record_stop, "snd", record_stop, CONSOLE_CMD_MODE_SELF, "tdmi_record_stop")
CONSOLE_CMD(1700_pdmi_record_start, "snd", pdmi_record_start_17, CONSOLE_CMD_MODE_SELF, "pdmi_record_start 1 a.wav")//pdmi adc use 1 channel record
CONSOLE_CMD(1700_pdmi_record_stop, "snd", record_stop, CONSOLE_CMD_MODE_SELF, "pdmi_record_stop")
