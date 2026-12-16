#include <stdio.h>
#include <stdint.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <hcuapi/common.h>
#include <hcuapi/kshm.h>
#include <hcuapi/auddec.h>
#include <hcuapi/codec_id.h>
#include <hcuapi/audsink.h>
#include <sys/ioctl.h>
#include <hcuapi/snd.h>
#include "pcm_dec.h"
#include "avparam.h"

#define BIT(nr)                         (1 << (nr))

#define ALOGI printf
#define ALOGE printf
#define ALOGD printf

int get_avparam_volume(uint8_t *volume);

struct pcm_decoder {
	struct audio_config cfg;
	int fd;
};

void *hdl = NULL;

void *pcm_decoder_init(int bits, int channels, int samplerate)
{
	struct pcm_decoder *p = (struct pcm_decoder *)malloc(sizeof(struct pcm_decoder));
	int buf_size = 0;
	memset(&p->cfg, 0, sizeof(struct audio_config));
	p->cfg.bits_per_coded_sample = bits;
	p->cfg.channels = channels;
	p->cfg.sample_rate = samplerate;
	p->cfg.codec_id = HC_AVCODEC_ID_PCM_S16LE;

	p->fd = open("/dev/auddec", O_RDWR);
	printf("p->fd = %x\n", p->fd);
	if (p->fd < 0) {
		printf("Open /dev/auddec error.\n");
		free(p);
		return NULL;
	}

	if (ioctl(p->fd, AUDDEC_INIT, &p->cfg) != 0) {
		close(p->fd);
		free(p);
		return NULL;
	}
	printf("AUDDEC_START\n");
	ioctl(p->fd, AUDDEC_START, 0);

	ioctl(p->fd, GET_AV_BUFFER_SIZE, &buf_size);
	printf("audio buffer size is %d bytes\n", buf_size);
	return p;
}

void pcm_get_buffering_percent(int * valume)
{
	struct pcm_decoder *p = (struct pcm_decoder *)hdl;
	int percent = 0;

	if (p->fd < 0)
		return;

	if (ioctl(p->fd, GET_AV_BUFFERING_PERCENT, &percent) < 0)
		return;

	*valume = percent;
}

int pcm_decode(void *phandle, uint8_t *audio_frame, size_t packet_size)
{
	struct pcm_decoder *p = (struct pcm_decoder *)phandle;
	AvPktHd pkthd = { 0 };

	if (packet_size <= 0) {
		printf("BUGS\n");
		return 0;
	}

	pkthd.dur = 0;
	pkthd.size = packet_size;
	pkthd.flag = AV_PACKET_ES_DATA;
	pkthd.pts = -1;

	while (1) {
		if (write(p->fd, (uint8_t *)&pkthd, sizeof(AvPktHd)) !=
		    sizeof(AvPktHd)) {
			printf("wait0\n");
			usleep(20 * 1000);
			continue;
		}
		break;
	}
	while (1) {
		if (write(p->fd, audio_frame, packet_size) != (int)packet_size) {
			printf("wait1\n");
			usleep(20 * 1000);
			continue;
		}
		break;
	}

	return 0;
}

void pcm_decoder_flush(void *phandle)
{
	struct pcm_decoder *p = (struct pcm_decoder *)phandle;
	ioctl(p->fd, AUDDEC_FLUSH, 0);
}

void pcm_decoder_destroy(void *phandle)
{
	struct pcm_decoder *p = (struct pcm_decoder *)phandle;
	if (!p)
		return;

	if (p->fd > 0) {
		close(p->fd);
	}
	free(p);
}

void pcm_decode_eos(void *phandle)
{
	struct pcm_decoder *p = (struct pcm_decoder *)phandle;
	AvPktHd pkthd = { 0 };
	pkthd.flag = AV_PACKET_EOS;
	while (1) {
		if (write(p->fd, (uint8_t *)&pkthd, sizeof(AvPktHd)) !=
		    sizeof(AvPktHd)) {
			usleep(20 * 1000);
			continue;
		}
		break;
	}

	while (1) {
		int eos;
		ioctl(p->fd, AUDDEC_CHECK_EOS, &eos);
		if (!eos)
			usleep(50 * 1000);
		else
			break;
	}

	return;
}

int pcm_play_task(char *file_path)
{
	int bits, channels, samplerate, process_units, ret;
	void *hdl = NULL;
	int buf_size = 4096;
	uint8_t *data = NULL;
	bits = 16;
	channels = 2;
	samplerate = 11025;
	int pcm_file = -1;
	char *pcm_url = file_path;
	printf("pcm_url = %s\n", pcm_url);
	hdl = pcm_decoder_init(bits, channels, samplerate);
	printf("hdl = %x\n", (int)hdl);
	pcm_file = open(pcm_url, O_RDONLY);
	if (!pcm_file) {
		printf("can not open alac url\n");
		return -1;
	}

	data = malloc(buf_size);
	if (data == NULL) {
		close(pcm_file);
		return -1;
	}

	while (1) {
		ret = read(pcm_file, data, buf_size);
		if (ret != buf_size) {
			break;
		}

		ret = pcm_decode(hdl, data, buf_size);
		if (ret) {
			printf("pcm_decode error\n");
			break;
		}
	}

	pcm_decode_eos(hdl);

	pcm_decoder_destroy(hdl);
	close(pcm_file);
	free(data);

	return 0;
}

static int set_volume(uint8_t volume)
{
	int fd = -1;

	fd = open(SOUND_DEV, O_WRONLY);
	if (fd < 0) {
		printf("open device:%s failed\n", SOUND_DEV);
		return -1;
	}

	ioctl(fd, SND_IOCTL_SET_VOLUME, &volume);
	close(fd);
	return 0;
}

void sound_driver_init(int USE_HDMI_OUT, int samplerate, int channels)
{
	uint8_t volume;

	printf("%s:%d\n", __func__, __LINE__);
	hdl = pcm_decoder_init(16, channels, samplerate);

	if (get_avparam_volume(&volume) == 0) {
		printf("set volume to %d\r\n", volume);
		set_volume(volume);
	} else {
		printf("skip set volume\r\n");
	}
}

int sound_driver_deinit(void)
{
	printf("%s:%d\n", __func__, __LINE__);
	pcm_decode_eos(hdl);
	pcm_decoder_destroy(hdl);
	hdl = NULL;
	return 0;
}

int sound_driver_playframe(const void *data, int len)
{
	int l;
	int ret;

	if (hdl == NULL)
		return 0;

	pcm_get_buffering_percent(&l);

	if (l > 90)
	{
			return 0;
	}

	ret = pcm_decode(hdl, data, (len << 2));
	if (ret) {
		printf("pcm_decode error\n");
	}
	return ret;
}

void sound_driver_flush(void)
{
	if (hdl == NULL)
		return;

	pcm_decoder_flush(hdl);
}
