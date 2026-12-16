#define LOG_TAG "mediaplayer"

#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <limits.h>
#include <stdbool.h>
#include <string.h>
#include <errno.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/types.h>

#include <hcuapi/common.h>
#include <hcuapi/kshm.h>
#include <hcuapi/auddec.h>
#include <hcuapi/viddec.h>
#include <hcuapi/vidmp.h>
#include <hcuapi/codec_id.h>
#include <hcuapi/snd.h>
#include <hcuapi/videnc.h>

#include "decoder.h"
#include "hdmi_net_display_runtime.h"

void hsvc_hnd_set_aspect_mode(dis_mode_e ratio, dis_mode_e dis_mode);

#define ALOGD  printf
#define ALOGI  printf
#define ALOGE  printf

struct h264_decoder {
	struct video_config cfg;
	int fd;
};

struct aac_decoder {
	struct audio_config cfg;
	int fd;
};

struct frame_rate {
	char *name;
	bool count_unique_pts;
	double pkt_cnts;
	double media_frame_cnts;
	double interval_sec;
	double start_time;
	double size;
};
static struct frame_rate video_frame_rate = {
	.name = "v",
	.count_unique_pts = true,
	.interval_sec = 3.0,
	.start_time = 0,
	.size = 0,
};
static struct frame_rate audio_frame_rate = {
	.name = "a",
	.count_unique_pts = false,
	.interval_sec = 3.0,
	.start_time = 0,
	.size = 0,
};

static void hnd_accum_decode_stats(struct frame_rate *rate, double pkt_inc,
				    double media_frame_inc, size_t byte_size)
{
	struct timeval tv;
	double now_sec;
	double elapsed;

	if ((hsvc_hdmi_net_display_debug_mask_get() &
	     HSVC_HDMI_NET_DISPLAY_DEBUG_FRAME_RATE) == 0) {
		rate->start_time = 0;
		rate->pkt_cnts = 0;
		rate->media_frame_cnts = 0;
		rate->size = 0;
		return;
	}

	gettimeofday(&tv, NULL);
	now_sec = tv.tv_sec + tv.tv_usec / 1000000.0;

	if (rate->start_time == 0) {
		rate->start_time = now_sec;
		rate->pkt_cnts = pkt_inc;
		rate->media_frame_cnts = media_frame_inc;
		rate->size = (double)byte_size;
		return;
	}

	rate->pkt_cnts += pkt_inc;
	rate->media_frame_cnts += media_frame_inc;
	rate->size += (double)byte_size;
	elapsed = now_sec - rate->start_time;
	if (elapsed < rate->interval_sec)
		return;
	if (elapsed <= 0)
		return;

	if (rate->count_unique_pts) {
		printf("[%s] %.1f fps, %.1fKB/s\n",
		       rate->name,
		       rate->media_frame_cnts / elapsed,
		       (rate->size / 1024.0) / elapsed);
	} else {
		printf("[%s] %.1f fps, %.1fKB/s\n",
		       rate->name,
		       rate->pkt_cnts / elapsed,
		       (rate->size / 1024.0) / elapsed);
	}

	rate->pkt_cnts = 0;
	rate->media_frame_cnts = 0;
	rate->size = 0;
	rate->start_time = now_sec;
}

static void track_video_decode_stats(size_t byte_size, int32_t pts)
{
	static int32_t last_pts = INT32_MIN;
	int media_frames = 1;

	if (pts == last_pts)
		media_frames = 0;
	else
		last_pts = pts;

	hnd_accum_decode_stats(&video_frame_rate, 1, media_frames, byte_size);
}

static void track_audio_decode_stats(size_t byte_size)
{
	hnd_accum_decode_stats(&audio_frame_rate, 1, 1, byte_size);
}

#ifndef MKTAG
#define MKTAG(a,b,c,d) ((a) | ((b) << 8) | ((c) << 16) | ((unsigned)(d) << 24))
#endif

void *hsvc_hnd_video_decoder_init(int width, int height, uint8_t *extradata, int size, int type)
{
	struct h264_decoder *p = malloc(sizeof(struct h264_decoder));
	memset(&p->cfg, 0, sizeof(struct video_config));

	hsvc_hnd_set_aspect_mode(DIS_TV_16_9, DIS_NORMAL_SCALE);

	if (type == VIDENC_TYPE_JPEG) {
		p->cfg.codec_id = HC_AVCODEC_ID_MJPEG;
		p->cfg.codec_tag = MKTAG('v', 'i', 'd', 'l');
	} else {
		p->cfg.codec_id = HC_AVCODEC_ID_H264;
	}

	/*p->cfg.sync_mode = 2;*/
	p->cfg.sync_mode = 0;
	p->cfg.quick_mode = 3;
	ALOGI("video sync_mode: %d\n", p->cfg.sync_mode);
	p->cfg.decode_mode = VDEC_WORK_MODE_KSHM;

	p->cfg.pic_width = width;
	p->cfg.pic_height = height;
	p->cfg.frame_rate = 60*1000;
	p->cfg.kshm_size = 0x800000;

	ALOGE("width:%ld, height:%ld, frame_rate:%ld, kshm_size:%u\n",
	        p->cfg.pic_width, p->cfg.pic_height, p->cfg.frame_rate, p->cfg.kshm_size);

	p->cfg.pixel_aspect_x = 1;
	p->cfg.pixel_aspect_y = 1;
	p->cfg.preview = 0;
	p->cfg.extradata_size = 0;


	if (extradata != NULL && size > 0) {
		if (size > (int)sizeof(p->cfg.extra_data)) {
			ALOGE("extradata size %d exceeds %zu, truncate\n", size, sizeof(p->cfg.extra_data));
			size = sizeof(p->cfg.extra_data);
		}
		memcpy(p->cfg.extra_data, extradata, size);
		p->cfg.extradata_size = size;
	}

	p->fd = open("/dev/viddec", O_RDWR);
	if (p->fd < 0) {
		ALOGE("Open /dev/viddec error.\n");
		return NULL;
	}

	if (ioctl(p->fd, VIDDEC_INIT, &(p->cfg)) != 0) {
		ALOGE("Init viddec error.\n");
		close(p->fd);
		free(p);
		return NULL;
	}

	ioctl(p->fd, VIDDEC_START, 0);

	ALOGI("fd: %d\n", p->fd);
	return p;
}

int hsvc_hnd_video_decoder_set_show_mosaic_on_err(void *phandle, int enable)
{
	struct h264_decoder *p = (struct h264_decoder *)phandle;

	if (!p || p->fd < 0)
		return -1;
	printf("%s: enable: %d\n", __func__, enable ? 2 : 0);
	/* Driver convention: 2 = show mosaic on decode error, 0 = hide mosaic. */
	if (ioctl(p->fd, VIDDEC_SET_SHOW_MASAIC_ON_ERR, enable ? 2 : 0) != 0)
	{
		printf("%s: VIDDEC_SET_SHOW_MASAIC_ON_ERR failed errno=%d\n", __func__, errno);
		return -1;
	}
	return 0;
}

int hsvc_hnd_video_decoder_decode(void *phandle, uint8_t *video_frame, size_t packet_size, int32_t pts)
{
	struct h264_decoder *p = (struct h264_decoder *)phandle;
	AvPktHd pkthd = { 0 };
	if (!p || p->fd < 0 || !video_frame || packet_size == 0)
		return -1;

	if (p->cfg.codec_id == HC_AVCODEC_ID_MJPEG) {
		pkthd.pts = 0;
	} else {
		pkthd.pts = -1;
	}
	pkthd.dur = 0;
	pkthd.size = packet_size;
	pkthd.flag = AV_PACKET_ES_DATA;

	// ALOGI("video_frame: %p, packet_size: %d", video_frame, packet_size);
	if (p->cfg.codec_id == HC_AVCODEC_ID_MJPEG)
		hnd_accum_decode_stats(&video_frame_rate, 1, 1, packet_size);
	else
		track_video_decode_stats(packet_size, pts);
	if ((size_t)write(p->fd, (uint8_t *)&pkthd, sizeof(AvPktHd)) !=
	    sizeof(AvPktHd)) {
		ALOGE("Write AvPktHd fail\n");
		return -1;
	}

	if ((size_t)write(p->fd, video_frame, packet_size) != packet_size) {
		ALOGE("Write video_frame error fail\n");
		ioctl(p->fd, VIDDEC_FLUSH, 0);
		return -1;
	}
#if 0
	if (p->cfg.codec_id == HC_AVCODEC_ID_H264) {
		uint8_t data_aux[5] = {0};
		data_aux[0] = 0x00;
		data_aux[1] = 0x00;
		data_aux[2] = 0x00;
		data_aux[3] = 0x01;
		data_aux[4] = 0x09;
		packet_size = 5;

		pkthd.size = packet_size;
		if ((size_t)write(p->fd, (uint8_t *)&pkthd, sizeof(AvPktHd)) !=
			sizeof(AvPktHd)) {
			ALOGE("Write AvPktHd fail\n");
			return -1;
		}

		if ((size_t)write(p->fd, data_aux, packet_size) != packet_size) {
			ALOGE("Write aux data error fail\n");
			ioctl(p->fd, VIDDEC_FLUSH, 0);
			return -1;
		}
	}
#endif
	return 0;
}

void hsvc_hnd_video_decoder_flush(void *phandle)
{
	struct h264_decoder *p = (struct h264_decoder *)phandle;

	if (!p || p->fd < 0)
		return;

	ioctl(p->fd, VIDDEC_FLUSH, 0);
	printf("video flush\n");
}

void hsvc_hnd_video_decoder_destroy(void *phandle)
{
	struct h264_decoder *p = (struct h264_decoder *)phandle;

	struct vdec_rls_param rls_param = {1, 0};
	/*hsvc_hnd_set_aspect_mode(DIS_TV_AUTO, DIS_PILLBOX);*/
	if(!p)
		return;
	if (p->fd < 0) {
		free(p);
		return;
	}
	printf("destroy video decoder: rls_param: %d,p->fd: %d\n", rls_param.closevp, p->fd);
	ioctl(p->fd, VIDDEC_RLS, &rls_param);

	if (p->fd >= 0) {
		close(p->fd);
	}
	free(p);
}

void *hsvc_hnd_pcm_decoder_init(int bits, int channels, int samplerate)
{
	struct aac_decoder *p = (struct aac_decoder *)malloc(sizeof(struct aac_decoder));
	memset(&p->cfg, 0, sizeof(struct audio_config));
	p->cfg.codec_id = HC_AVCODEC_ID_PCM_S16LE;
	p->cfg.sync_mode = 0;
	p->cfg.bits_per_coded_sample = bits;
	p->cfg.channels = channels;
	p->cfg.sample_rate = samplerate;
	p->cfg.audio_flush_thres = 100;

	p->fd = open("/dev/auddec", O_RDWR);
	if (p->fd < 0) {
		ALOGE("Open /dev/auddec error.\n");
		free(p);
		return NULL;
	}

	if (ioctl(p->fd, AUDDEC_INIT, &p->cfg) != 0) {
		ALOGE("Init auddec error.\n");
		close(p->fd);
		free(p);
		return NULL;
	}

	ioctl(p->fd, AUDDEC_START, 0);
	printf("samplerate: %d\n", samplerate);
	return p;
}

int hsvc_hnd_pcm_decoder_decode(void *phandle, uint8_t *audio_frame, size_t packet_size, int32_t pts)
{
	struct aac_decoder *p = (struct aac_decoder *)phandle;
	AvPktHd pkthd = { 0 };
	pkthd.dur = 0;
	pkthd.size = packet_size;
	pkthd.flag = AV_PACKET_ES_DATA;
	pkthd.pts = pts;
	track_audio_decode_stats(packet_size);
	if (write(p->fd, (uint8_t *)&pkthd, sizeof(AvPktHd)) !=
	    sizeof(AvPktHd)) {
		ALOGE("Write AvPktHd fail\n");
		return -1;
	}

	if ((size_t)write(p->fd, audio_frame, packet_size) != packet_size) {
		ALOGE("Write audio_frame error fail\n");
		return -1;
	}

	return 0;
}

void hsvc_hnd_pcm_decoder_flush(void *phandle)
{
	struct aac_decoder *p = (struct aac_decoder *)phandle;
	ioctl(p->fd, AUDDEC_FLUSH, 0);
	printf("audio flush\n");
}

void hsvc_hnd_pcm_decoder_destroy(void *phandle)
{
	struct aac_decoder *p = (struct aac_decoder *)phandle;
	if(!p)
		return;

	if(p->fd > 0) {
		close(p->fd);
	}
	free(p);
}

void hsvc_hnd_set_volume(uint8_t vol)
{
	int snd_fd = open("/dev/sndC0i2so", O_WRONLY);
	if (snd_fd < 0) {
		ALOGE("Open /dev/sndC0i2so fail. %s", strerror(errno));
		return;
	}
	ioctl(snd_fd, SND_IOCTL_SET_VOLUME, &vol);
}

void hsvc_hnd_set_aspect_mode(dis_mode_e ratio, dis_mode_e dis_mode)
{
	int fd = open("/dev/dis", O_RDWR);
	printf("ratio: %d, dis_mode: %d, fd: %d", ratio, dis_mode, fd);
	if (fd < 0)
		return;
	dis_aspect_mode_t aspect = {0};
	aspect.distype = DIS_TYPE_HD;
	aspect.tv_mode = ratio;
	aspect.dis_mode = dis_mode;
	ioctl(fd, DIS_SET_ASPECT_MODE, &aspect);
	close(fd);
}

void hsvc_hnd_set_display_win_onoff(bool on)
{
	struct dis_win_onoff winon = { 0 };
	int fd;

	fd = open("/dev/dis", O_WRONLY);
	if (fd < 0) {
		ALOGE("Open /dev/dis fail: %s\n", strerror(errno));
		return;
	}

	winon.distype = DIS_TYPE_HD;
	winon.layer = DIS_LAYER_MAIN;
	winon.on = on ? 1 : 0;
	if (ioctl(fd, DIS_SET_WIN_ONOFF, &winon) != 0)
		ALOGE("DIS_SET_WIN_ONOFF failed errno=%d on=%d\n", errno, on ? 1 : 0);
	else
		ALOGI("DIS_SET_WIN_ONOFF ok on=%d\n", on ? 1 : 0);
	close(fd);
}
