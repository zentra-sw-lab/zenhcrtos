#if 0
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



static int stop_pdmi_record = 0;

static int pdmi_test(int argc, char *argv[])
{
	struct snd_pcm_params params;
	int channels = 1;
	int rate = 44100;
	int periods = 16;
	int bitdepth = 16;
	snd_pcm_format_t format = SND_PCM_FORMAT_S16_LE;
	int align = SND_PCM_ALIGN_RIGHT;
	snd_pcm_access_t access = SND_PCM_ACCESS_RW_NONINTERLEAVED;
	int period_size = 1536;
	int total_read_times = 1000;
	int read_size = period_size * channels;
	int record_size = period_size * total_read_times;

	int read_times = 0;
	char *buf = NULL;
	int ret = 0;
	snd_pcm_uframes_t poll_size = period_size;
	stop_pdmi_record = 0;
	if(argc != 2) {
		printf("try again,input like:pdmi_start /media/sda1/pdm.wav\n");
		return -1;
	}
	FILE *recfile = fopen(argv[1] , "wb+");
	printf("recfile %p\n", recfile);
	struct wave_header header = { 0 };
	snd_generate_wave_header(&header , rate , bitdepth , 1);
	if (recfile)
		fwrite(&header , sizeof(struct wave_header) , 1 , recfile);
	struct pollfd pfd;
	int snd_in_fd = 0;
	struct snd_xfer xfer = {0};
	buf = malloc (read_size);
	memset(buf, 0, read_size);
	snd_in_fd = open("/dev/sndC0pdmi0", O_WRONLY);
	printf ("pdmi0 fd %d\n", snd_in_fd);
	if (snd_in_fd < 0) {
		printf ("pdmi0 fd %d open fail\n", snd_in_fd);
		return -1;
	}

	memset(&pfd, 0, sizeof(struct pollfd));
	pfd.fd = snd_in_fd;
	pfd.events = POLLOUT | POLLWRNORM;

	params.access = access;
	params.format = format;
	params.sync_mode = AVSYNC_TYPE_FREERUN;
	params.align = align;
	params.rate = rate;
	params.channels = channels;
	params.period_size = period_size;
	params.periods = periods;
	params.bitdepth = bitdepth;
	params.start_threshold = 1;
	ioctl(snd_in_fd, SND_IOCTL_HW_PARAMS, &params);
	ioctl(snd_in_fd, SND_IOCTL_START, 0);
	printf ("start record\n");

	xfer.data = buf;
	xfer.frames = period_size / (params.bitdepth / 8);
	do {
		ret = ioctl(snd_in_fd, SND_IOCTL_XFER, &xfer);
		if (ret < 0) {
			poll(&pfd, 1, 100);
			continue;
		}
		if (recfile)
			fwrite(xfer.data , period_size , 1 , recfile);
		read_times++;
	} while ((!stop_pdmi_record));
	printf ("record done\n");
	ioctl(snd_in_fd, SND_IOCTL_DROP, 0);
	ioctl(snd_in_fd, SND_IOCTL_HW_FREE, 0);
	close(snd_in_fd);

	if (recfile)
       fclose(recfile);
	free(buf);
	return 0;
}

static int pdmi_test_stop(int argc, char *argv[])
{

	stop_pdmi_record = 1;
	printf("stop_pdmi_record\n");
	return 0;
}

CONSOLE_CMD(pdmi_start, "snd", pdmi_test, CONSOLE_CMD_MODE_SELF, "pdmi_start /media/sda1/pdm.wav")
CONSOLE_CMD(pdmi_stop, "snd", pdmi_test_stop, CONSOLE_CMD_MODE_SELF, "pdmi_stop")
static void convert_noninterleave_to_interleave(
	const uint8_t* input, 
	uint8_t* output, 
	int channels, 
	size_t samples_per_channel, int sample_size) {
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

#else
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

static bool stop_i2si0 = 0;
static FILE *record_file1 = NULL;

static int pdmi_ch = 2;
static pthread_t i2si0_thread_id = 0;



static void *i2si0_test_thread(void *arg)
{
	struct snd_pcm_params params = {0};
	int period_size = 2048;
	int channels = pdmi_ch;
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



	snd_in_fd = open("/dev/sndC0pdmi0", O_WRONLY);
	if(snd_in_fd < 0){
		printf("open sndC0pdmi0 error \n");
		return NULL;
	}
	printf("open sndC0pdmi0 ok \n");

	memset(&pfd, 0, sizeof(struct pollfd));
	pfd.fd = snd_in_fd;
	pfd.events = POLLIN | POLLRDNORM;

	params.access = SND_PCM_ACCESS_RW_INTERLEAVED;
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
	pinmux_configure(PINPAD_L15, 0xe);   //datain
	pinmux_configure(PINPAD_L18, 0xe);   //clk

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
		if (record_file1) {
        	fwrite(xfer.data, buf_size, 1, record_file1);
		}
	} while (!stop_i2si0);

	if(record_file1) {
		fclose(record_file1);
		record_file1 = NULL;
	}
	printf ("record done, dump data to check\n");
	ioctl(snd_in_fd, SND_IOCTL_DROP, 0);
	ioctl(snd_in_fd, SND_IOCTL_HW_FREE, 0);
	close(snd_in_fd);
	free(buf);
	free(temp_buffer);
	return NULL;
}

static int pdmi_record_start(int argc, char *argv[])
{
    int ret;
	stop_i2si0 = 0;
	record_file1 = fopen(argv[1], "w+");
	if (record_file1) {
		printf("fopen1 ok\n");
	}
	if (argc > 2)
		pdmi_ch = atoi(argv[2]);
	ret = pthread_create(&i2si0_thread_id, NULL, i2si0_test_thread, NULL);
    if(ret) {
        return -1;
    }

	return 0;
}

static int pdmi_record_stop(int argc, char *argv[])
{
	stop_i2si0 = 1;
	if(i2si0_thread_id)
		pthread_join(i2si0_thread_id, NULL);
	i2si0_thread_id = 0;
	return 0;
}
//use hichip_hc16xx_db_d5200_v11_projector_defconfig,<PINPAD_L17 8 PINPAD_L18 8> for i2c3
CONSOLE_CMD(pdmi_test, "snd", pdmi_record_start, CONSOLE_CMD_MODE_SELF, "pdmi_test filepath")
CONSOLE_CMD(pdmi_test_stop, "snd", pdmi_record_stop, CONSOLE_CMD_MODE_SELF, "pdmi_test_stop")
#endif
