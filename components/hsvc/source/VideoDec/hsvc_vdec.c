#include <dirent.h>
#include <errno.h>
#include <stdbool.h>
#include <unistd.h>
#include <stdint.h>
#include <stdio.h>
#include <pthread.h>
#include <sys/stat.h>
#include <sys/ioctl.h>
#include <fcntl.h>

#include <string.h>
#include <strings.h>
#ifdef __linux__
#include <ctype.h>
#else
#include <linux/ctype.h>
#include <nuttx/mtd/mtd.h>
#include <sys/mount.h>
#include <kernel/fb.h>
#endif
#include <log_inner.h>
#include <hudi/hudi_vdec.h>
#include <hudi/hudi_display.h>
#include <hsvc_display_mgr.h>
#include <hsvc_vdec.h>


#define JPEG_CODEC_TAG_JPEG 0x6765706a 

#ifdef BR2_PACKAGE_HSVC_VDEC_MOUNT_PATH
  #define DEFAULT_LOGO_PATH                BR2_PACKAGE_HSVC_VDEC_MOUNT_PATH
#else
  #define DEFAULT_LOGO_PATH                (DEFAULT_LOGO_PATH"logo.jpg")
#endif

#ifdef BR2_PACKAGE_HSVC_VDEC_LOGO_CAST
  #define DEFAULT_LOGO_CAST_ENTRY          DEFAULT_LOGO_PATH BR2_PACKAGE_HSVC_VDEC_LOGO_CAST
#else
  #define DEFAULT_LOGO_CAST_ENTRY          (DEFAULT_LOGO_PATH"logo_cast_1920x1080.264")
#endif

#ifdef BR2_PACKAGE_HSVC_VDEC_LOGO_MISIC
  #define DEFAULT_LOGO_MUSIC               DEFAULT_LOGO_PATH BR2_PACKAGE_HSVC_VDEC_LOGO_MISIC
#else
  #define DEFAULT_LOGO_MUSIC               (DEFAULT_LOGO_PATH"logo_music_bg.264")
#endif

#ifdef BR2_PACKAGE_HSVC_VDEC_LOGO_JPEG_PATH
  #define DEFAULT_LOGO_JPEG_DIR           BR2_PACKAGE_HSVC_VDEC_LOGO_JPEG_PATH
#else
  #define DEFAULT_LOGO_JPEG_DIR           (DEFAULT_LOGO_PATH"logo.jpg")
#endif

#ifdef BR2_PACKAGE_HSVC_VDEC_LOGO_DEFAULT_ID
  #define DEFAULT_LOGO_JPEG_ID            BR2_PACKAGE_HSVC_VDEC_LOGO_DEFAULT_ID
#else
  #define DEFAULT_LOGO_JPEG_ID            1
#endif

#define LOGO_JPEG_NUM                     (16)

#define LOGO_FILE_LEN	                 (128)

typedef struct {
	hudi_handle vdecHdl;
	int logoBack;

	//save for request
	HsvcVideoLogoType logoType;
	HsvcMultiDisCfg disCfg;
	HsvcDisType  disType;
	HsvcDisLayer disLayer;

	int isJpeg;	
	uint16_t jpegWidth;	/* get size from SOF */
	uint16_t jpegHeight;

	char *buffer;
	int length;
	char filePath[LOGO_FILE_LEN];
} VdecLogoCfg;

static VdecLogoCfg g_logoCfg = { 0, };
static HsvcDisplayMgrFlipParam g_flipParam;
static HsvcZoomInfo g_zoomInfo = {
	.srcRect.x = 0,
	.srcRect.y = 0,
	.srcRect.w = 1920,
	.srcRect.h = 1080,
	.dstRect.x = 0,
	.dstRect.y = 0,
	.dstRect.w = 1920,
	.dstRect.h = 1080,
};

static int VdecLogoOn(VdecLogoCfg *logoCfg);
static int VdecLogoOff(int keepLogo);

static int VdecLogoMount(void)
{

#ifdef __linux__
	if(access(DEFAULT_LOGO_PATH, F_OK)) {
		hsvc_log(HSVC_LL_ERROR, "No %s for logo!", DEFAULT_LOGO_PATH);
		return -1;
	} else {
		return 0;
	}
#else
	if(0 == access(DEFAULT_LOGO_PATH, F_OK))
		return 0;

	char devPath[128];
	int partIdx = get_mtd_device_index_nm("eromfs");
	if (partIdx >= 0)
		snprintf(devPath, sizeof(devPath), "/dev/mtdblock%d", partIdx);
	else
		return -1;

	if (mount(devPath, DEFAULT_LOGO_PATH, "romfs", MS_RDONLY, NULL)) {
		hsvc_log(HSVC_LL_ERROR, "mount %s fail!", devPath);
		return -1;
	}

	//printf("%s(), mount %s OK!\n", __func__, devPath);
	return 0;
#endif
}

static void VdecLogoReDraw(void)
{
	if (NULL == g_logoCfg.vdecHdl)
		return;

	VdecLogoOff(1);
	VdecLogoOn(&g_logoCfg);
}

static void VdecLogoZoom(HsvcZoomInfo *zoomInfo)
{
	if (NULL == g_logoCfg.vdecHdl)
		return;

	hudi_handle disHdl = NULL;
	if (hudi_display_open(&disHdl) == 0) {
		dis_zoom_t disZoom;
		disZoom.distype = zoomInfo->disType == HSVC_DIS_TYPE_UHD ? DIS_TYPE_UHD : DIS_TYPE_HD;
		disZoom.layer = zoomInfo->disLayer == HSVC_DIS_LAYER_AUXP ? DIS_LAYER_AUXP : DIS_LAYER_MAIN;
		disZoom.active_mode = DIS_SCALE_ACTIVE_IMMEDIATELY;
		disZoom.src_area.x = zoomInfo->srcRect.x;
		disZoom.src_area.y = zoomInfo->srcRect.y;
		disZoom.src_area.w = zoomInfo->srcRect.w;
		disZoom.src_area.h = zoomInfo->srcRect.h;
		disZoom.dst_area.x = zoomInfo->dstRect.x;
		disZoom.dst_area.y = zoomInfo->dstRect.y;
		disZoom.dst_area.w = zoomInfo->dstRect.w;
		disZoom.dst_area.h = zoomInfo->dstRect.h;
		hudi_display_zoom_set(disHdl, &disZoom);
		hudi_display_close(disHdl);
	}

	//VdecLogoReDraw();
}
static void NotifyDisplayCallback(Consumer *consumer, const Topic *topic, const Request *request)
{
	(void)consumer;
	(void)topic;
	HsvcDisplayMgrNotifyTopic *notify = (HsvcDisplayMgrNotifyTopic *)request->data;

	if (NULL == g_logoCfg.vdecHdl)
		return;

	switch (notify->msgType) {
	case HSVC_DISPLAYMGR_NOTIFY_SET_FLIP_PARAM: {

		if (HSVC_DIS_TYPE_HD == g_logoCfg.disType)
			memcpy(&g_flipParam, &notify->flipInfo.params[0], sizeof(HsvcDisplayMgrFlipParam));
		else
			memcpy(&g_flipParam, &notify->flipInfo.params[1], sizeof(HsvcDisplayMgrFlipParam));

		VdecLogoReDraw();
		break;
	}
	case HSVC_DISPLAYMGR_MSG_SET_SYSTEM_ZOOM: {
		HsvcZoomInfo *zoomInfo = &notify->zoomInfo;
		memcpy(&g_zoomInfo, zoomInfo, sizeof(HsvcZoomInfo));
		VdecLogoZoom(&g_zoomInfo);

		break;
	}
	default:
		break;
	}
}

static const char *GetName(Service *service)
{
	(void)service;
	return HSVC_VDEC_SERVICE;
}

static BOOL Initialize(Service *service, Identity identity)
{
	(void)service;
	(void)identity;

	Topic topic = TOPIC_HSVC_DISPLAY_NOTIFY;
	Consumer c1 = { .identity = INVALID_IDENTITY, .Notify = NotifyDisplayCallback };
	SAMGR_SubscribeTopic(&topic, &c1);

	return TRUE;
}

/* according to 1) .jpg/.jpeg; 2) magic number(FF D8 FF) to identify JPEG */
static int VdecLogoIsJpeg(const char *filePath, const char *data, int length)
{
	if (filePath && filePath[0]) {
		const char *suffix = strrchr(filePath, '.');

		if (suffix) {
			if (!strcasecmp(suffix, ".jpg") || !strcasecmp(suffix, ".jpeg"))
				return 1;
		}
	}

	if (data && length >= 3 &&
	    (uint8_t)data[0] == 0xFF && (uint8_t)data[1] == 0xD8 && (uint8_t)data[2] == 0xFF)
		return 1;

	return 0;
}

/* (Baseline: SOF0=0xC0, ext order: SOF1=0xC1;
 * progresive: SOF2=0xC2 not support ) */
static int VdecLogoJpegParseSize(const uint8_t *buf, int len,
				 uint16_t *width, uint16_t *height)
{
	int i;

	if (len < 4 || buf[0] != 0xFF || buf[1] != 0xD8)
		return -1;

	i = 2;
	while (i + 4 < len) {
		uint8_t marker;
		int seglen;

		if (buf[i] != 0xFF) {
			i++;
			continue;
		}
		marker = buf[i + 1];
		if (marker == 0xFF) /* pad */
			continue;

		if (marker == 0xD8 || marker == 0xD9 ||
		    (marker >= 0xD0 && marker <= 0xD7) || marker == 0x01) {
			i += 2;
			continue;
		}
		seglen = (buf[i + 2] << 8) | buf[i + 3];
		if (seglen < 2 || i + 2 + seglen > len)
			return -1;

		/* SOF0~SOF15, exclude DHT(0xC4) JPG(0xC8) DAC(0xCC) */
		if (marker >= 0xC0 && marker <= 0xCF &&
		    marker != 0xC4 && marker != 0xC8 && marker != 0xCC) {
			if (seglen < 8)
				return -1;
			/* SOF: len(2) precision(1) height(2) width(2) */
			*height = (uint16_t)((buf[i + 5] << 8) | buf[i + 6]);
			*width = (uint16_t)((buf[i + 7] << 8) | buf[i + 8]);
			return 0;
		}
		i += 2 + seglen;
	}
	return -1;
}

static int VdecLogoOpen(VdecLogoCfg *logoCfg)
{
	struct video_config videoCfg;

	memset(&videoCfg, 0, sizeof(struct video_config));

	if (logoCfg->isJpeg) {
		videoCfg.codec_id = HC_AVCODEC_ID_MJPEG;
		videoCfg.codec_tag = JPEG_CODEC_TAG_JPEG;
		videoCfg.scan_type = YUV422_YH2V1;
		videoCfg.pic_width = logoCfg->jpegWidth;
		videoCfg.pic_height = logoCfg->jpegHeight;
		videoCfg.quick_mode = 0;
	} else {
		videoCfg.codec_id = HC_AVCODEC_ID_H264;
		videoCfg.pic_width = 1920;
		videoCfg.pic_height = 1080;
		videoCfg.quick_mode = 3;
		videoCfg.kshm_size = 0x100000;
	}
	videoCfg.sync_mode = 0;//AVSYNC_TYPE_UPDATESTC;
	videoCfg.decode_mode = VDEC_WORK_MODE_KSHM;
	videoCfg.frame_rate = 60 * 1000;
	videoCfg.pixel_aspect_x = 1;
	videoCfg.pixel_aspect_y = 1;


	videoCfg.rotate_enable = 1;//default enable.
	videoCfg.rotate_type = g_flipParam.disRotateMode;
	videoCfg.mirror_type = g_flipParam.horizontalMirror;

	if (HSVC_MULTIDIS_DUAL_DEC_DUAL_OUTPUT == logoCfg->disCfg.disMode) {
		videoCfg.pbp_mode = VIDEO_PBP_2P_ON;
		videoCfg.dis_type = HSVC_DIS_TYPE_UHD == logoCfg->disType ?
			DIS_TYPE_UHD : DIS_TYPE_HD;
		videoCfg.dis_layer = HSVC_DIS_LAYER_AUXP == logoCfg->disLayer ?
			DIS_LAYER_AUXP : DIS_LAYER_MAIN;

	} else if (HSVC_MULTIDIS_SINGLE_DEC_DUAL_OUTPUT == logoCfg->disCfg.disMode) {
		videoCfg.pbp_mode = VIDEO_PBP_MULTI_SCREEN_ON;
		videoCfg.multi_screen_cfg = true; 

		videoCfg.dis_type = HSVC_DIS_TYPE_UHD == logoCfg->disType ?
			DIS_TYPE_UHD : DIS_TYPE_HD;
		videoCfg.dis_layer = HSVC_DIS_LAYER_AUXP == logoCfg->disLayer ?
			DIS_LAYER_AUXP : DIS_LAYER_MAIN;

		if (HSVC_DIS_ROTATE_EFFECT_PRIMARY == logoCfg->disCfg.disRotateEffect)
			videoCfg.multi_screen = VIDEO_PBP_SCREEN_PRIMARY;
		else if (HSVC_DIS_ROTATE_EFFECT_SECONDARY == logoCfg->disCfg.disRotateEffect)
			videoCfg.multi_screen = VIDEO_PBP_SCREEN_SECONDARY;
		else
			videoCfg.multi_screen = VIDEO_PBP_SCREEN_ALL;
	} else if (HSVC_MULTIDIS_DUAL_DEC_SINGLE_OUTPUT == logoCfg->disCfg.disMode) {
		videoCfg.pbp_mode = VIDEO_PBP_2P_ON;
		videoCfg.dis_type = DIS_TYPE_HD;
		videoCfg.dis_layer = HSVC_DIS_LAYER_AUXP == logoCfg->disLayer ?
			DIS_LAYER_AUXP : DIS_LAYER_MAIN;
	} else {
		videoCfg.pbp_mode = VIDEO_PBP_OFF;
		videoCfg.dis_type = DIS_TYPE_HD;
		videoCfg.dis_layer = DIS_LAYER_MAIN;
	}

	if (logoCfg->isJpeg) {
		videoCfg.rotate_enable = 0;
		videoCfg.rotate_type = 0;
		videoCfg.mirror_type = 0;
		videoCfg.pbp_mode = VIDEO_PBP_OFF;
		videoCfg.dis_type = DIS_TYPE_HD;
		videoCfg.dis_layer = DIS_LAYER_MAIN;
	}

	videoCfg.preview = 1;
	videoCfg.src_area.x = g_zoomInfo.srcRect.x;
	videoCfg.src_area.y = g_zoomInfo.srcRect.y;
	videoCfg.src_area.w = g_zoomInfo.srcRect.w;
	videoCfg.src_area.h = g_zoomInfo.srcRect.h;
	videoCfg.dst_area.x = g_zoomInfo.dstRect.x;
	videoCfg.dst_area.y = g_zoomInfo.dstRect.y;
	videoCfg.dst_area.w = g_zoomInfo.dstRect.w;
	videoCfg.dst_area.h = g_zoomInfo.dstRect.h;


	if (hudi_vdec_open(&logoCfg->vdecHdl, &videoCfg) < 0) {
		hsvc_log(HSVC_LL_ERROR, "open viddec fail!");
		return -1;
	}

	return hudi_vdec_start(logoCfg->vdecHdl);
}

static int VdecLogoFeed(char *data, unsigned int length)
{
	AvPktHd pktHead = { 0 };

	pktHead.pts = g_logoCfg.isJpeg ? 0 : -1;
	pktHead.dur = 0;
	pktHead.size = length;
	pktHead.flag = AV_PACKET_ES_DATA;
	pktHead.video_rotate_mode = g_logoCfg.isJpeg ? 0 : g_flipParam.disRotateMode;
	pktHead.video_mirror_mode = g_logoCfg.isJpeg ? 0 : g_flipParam.horizontalMirror;

	if (hudi_vdec_feed(g_logoCfg.vdecHdl, data, &pktHead) < 0)
	{
		hsvc_log(HSVC_LL_ERROR, "Write video_frame error fail!");
		return -1;
	}

	return 0;
}

static int VdecLogoFeedEos(void)
{
	AvPktHd pktHead = { 0 };
	static char dummy;

	pktHead.pts = 0;
	pktHead.dur = 0;
	pktHead.size = 0;
	pktHead.flag = AV_PACKET_EOS;

	if (hudi_vdec_feed(g_logoCfg.vdecHdl, &dummy, &pktHead) < 0)
	{
		hsvc_log(HSVC_LL_ERROR, "Write eos packet fail!");
		return -1;
	}

	return 0;
}

static int VdecLogoDisBackup(void)
{
	hudi_handle disHdl = NULL;
	dis_type_e disType = DIS_TYPE_HD;
	dis_layer_e disLayer = DIS_LAYER_MAIN;
	if(g_logoCfg.logoBack)
		return 0;

	if (hudi_display_open(&disHdl) != 0) {
		hsvc_log(HSVC_LL_ERROR, "open dis error");
		return -1;
	}
	usleep(100 * 1000);

	if (HSVC_MULTIDIS_DUAL_DEC_DUAL_OUTPUT == g_logoCfg.disCfg.disMode ||
		HSVC_MULTIDIS_SINGLE_DEC_DUAL_OUTPUT == g_logoCfg.disCfg.disMode ||
		HSVC_MULTIDIS_DUAL_DEC_SINGLE_OUTPUT == g_logoCfg.disCfg.disMode) {
		disType = HSVC_DIS_TYPE_HD == g_logoCfg.disType ?
				DIS_TYPE_HD : DIS_TYPE_UHD;
		disLayer = HSVC_DIS_LAYER_MAIN == g_logoCfg.disLayer ?
				DIS_LAYER_MAIN : DIS_LAYER_AUXP;
	}

	if (hudi_display_pic_backup(disHdl, disType, disLayer) != 0) {
		hsvc_log(HSVC_LL_ERROR, "dis backup mp fail");
		hudi_display_close(disHdl);
		return -1;
	}
	usleep(100 * 1000);

	hudi_display_close(disHdl);
	g_logoCfg.logoBack = 1;

	return 0;
}

static int VdecLogoDisBackupFree(void)
{
	hudi_handle disHdl = NULL;
	dis_type_e disType = DIS_TYPE_HD;
	dis_layer_e disLayer = DIS_LAYER_MAIN;

	if(!g_logoCfg.logoBack)
		return 0;

	if (hudi_display_open(&disHdl) != 0) {
		hsvc_log(HSVC_LL_ERROR, "open dis error");
		return -1;
	}

	if (HSVC_MULTIDIS_DUAL_DEC_DUAL_OUTPUT == g_logoCfg.disCfg.disMode ||
		HSVC_MULTIDIS_SINGLE_DEC_DUAL_OUTPUT == g_logoCfg.disCfg.disMode ||
		HSVC_MULTIDIS_DUAL_DEC_SINGLE_OUTPUT == g_logoCfg.disCfg.disMode) {
		disType = HSVC_DIS_TYPE_HD == g_logoCfg.disType ?
				DIS_TYPE_HD : DIS_TYPE_UHD;
		disLayer = HSVC_DIS_LAYER_MAIN == g_logoCfg.disLayer ?
				DIS_LAYER_MAIN : DIS_LAYER_AUXP;
	}

	if (hudi_display_pic_free(disHdl, disType, disLayer) != 0) {
		hsvc_log(HSVC_LL_ERROR, "dis free backup mp fail");
		hudi_display_close(disHdl);
		return -1;
	}

	hudi_display_close(disHdl);
	g_logoCfg.logoBack = 0;
	return 0;
}

static int VdecLogoClose(int frameBackup)
{
	if (NULL == g_logoCfg.vdecHdl)
		return -1;

	if(frameBackup)
		VdecLogoDisBackup();

	hudi_vdec_close(g_logoCfg.vdecHdl, frameBackup);
	g_logoCfg.vdecHdl = NULL;

	return 0;
}

static void VdecGetDisplayCallback(const Request *request, const Response *response)
{
	int msgId = request->msgId;

	switch (msgId) {
	case HSVC_DISPLAYMGR_MSG_GET_FLIP_PARAM: {
		HsvcDisplayMgrFlipParam *flip = (HsvcDisplayMgrFlipParam*)response->data;
		memcpy(&g_flipParam, flip, sizeof(HsvcDisplayMgrFlipParam));
		break;
	}
	case HSVC_DISPLAYMGR_MSG_GET_SYSTEM_ZOOM: {
		HsvcZoomInfo *zoomInfo = (HsvcZoomInfo*)response->data;
		memcpy(&g_zoomInfo, zoomInfo, sizeof(HsvcZoomInfo));
		break;
	}
	default:
		break;
	}
}

static int VdecGetDisplayParam(void)
{
	Identity id = SAMGR_GetIdentity(HSVC_DISPLAYMGR_SERVICE, NULL);	
	Request request = { 0, };

	request.msgId = HSVC_DISPLAYMGR_MSG_GET_SYSTEM_ZOOM;
	SAMGR_SendRequestSync((const Identity *)&id, &request, VdecGetDisplayCallback);

	request.msgId = HSVC_DISPLAYMGR_MSG_GET_FLIP_PARAM;
	request.data = (void*)g_logoCfg.disType;//HSVC_DIS_TYPE_HD;
	SAMGR_SendRequestSync((const Identity *)&id, &request, VdecGetDisplayCallback);
}

static void GetDisMultiCallback(const Request *request, const Response *response)
{
	uint16_t msgId = request->msgId;

	if (msgId == HSVC_PROPERTY_MSG_GET_DISPLAY_MULTI_CONFIG) {
		g_logoCfg.disCfg = *(HsvcMultiDisCfg*)response->data;
	}
}

static void GetDisplayMultiCfg(void)
{
	Request request = {
		.msgId = HSVC_PROPERTY_MSG_GET_DISPLAY_MULTI_CONFIG,
	};

	Identity id = SAMGR_GetIdentity(HSVC_PROPERTY_SERVICE, NULL);
	SAMGR_SendRequestSync(&id, &request, GetDisMultiCallback);
}

static void VdecSetDisAspect(void)
{
	hudi_handle disHdl = NULL;
	if (!hudi_display_open(&disHdl)) {
		dis_aspect_mode_t aspect = { 0 };
		if (HSVC_DIS_TYPE_UHD == g_logoCfg.disType)
			aspect.distype = DIS_TYPE_UHD;
		else
			aspect.distype = DIS_TYPE_HD;

		if (HSVC_DIS_LAYER_AUXP == g_logoCfg.disLayer)
			aspect.layer = DIS_LAYER_AUXP;
		else
			aspect.layer = DIS_LAYER_MAIN;

		aspect.tv_mode = DIS_TV_16_9;
		aspect.dis_mode = DIS_NORMAL_SCALE;
		hudi_display_aspect_set(disHdl, &aspect);
		hudi_display_close(disHdl);
	}
}

static int VdecLogoOn(VdecLogoCfg *logoCfg)
{
	if (logoCfg->vdecHdl)
		return 0;

	char *fileData = NULL;
	char *logoData = NULL;
	int logoLength;
	int ret = -1;

	if (logoCfg->buffer) {
		logoData = logoCfg->buffer;
		logoLength = logoCfg->length;
	} else {
		if (!logoCfg->filePath)
			return -1;

		FILE *file = NULL;
		file = fopen(logoCfg->filePath, "rb");
		if (NULL == file) {
			hsvc_log(HSVC_LL_ERROR, "open %s fail!", logoCfg->filePath);
			return -1;
		}

		fseek(file, 0, SEEK_END);
		logoLength = ftell(file);
		fseek(file, 0, SEEK_SET);

		logoData = fileData = (char*)malloc(logoLength);
		if (!fileData) {
			fclose(file);
			return -1;
		}

		int readLen = 0;
		int leftLen = logoLength;
		int readRet;
		while(leftLen) {
			readRet = fread(fileData + readLen, 1, leftLen, file);
			if(readRet < 0) {
				printf("[%s] fread error.\n", __func__);
				fclose(file);
				free(fileData);
				return -1;
			}
			leftLen -= readRet;
			readLen += readRet;
		}
		fclose(file);
	}

	do {
		logoCfg->isJpeg = VdecLogoIsJpeg(logoCfg->buffer ? NULL :
						 logoCfg->filePath,
						 logoData, logoLength);
		hsvc_log(HSVC_LL_INFO,"[VDECLOGO] src=%s len=%d jpeg=%d\n",
		       logoCfg->buffer ? "<memory buffer>" : logoCfg->filePath,
		       logoLength, logoCfg->isJpeg);
		if (logoCfg->isJpeg) {
			if (VdecLogoJpegParseSize((const uint8_t *)logoData,
						  logoLength,
						  &logoCfg->jpegWidth,
						  &logoCfg->jpegHeight) != 0) {
				hsvc_log(HSVC_LL_ERROR, "jpeg logo parse SOF fail!");
				break;
			}
			hsvc_log(HSVC_LL_INFO,"[VDECLOGO] jpeg %s %dx%d\n",
			       logoCfg->buffer ? "<memory buffer>" :
			       logoCfg->filePath,
			       logoCfg->jpegWidth, logoCfg->jpegHeight);
		}

		GetDisplayMultiCfg();

		VdecGetDisplayParam();

		if (VdecLogoOpen(logoCfg))
			break;

		if (VdecLogoFeed(logoData, logoLength))
			break;

		if (logoCfg->isJpeg) {
			if (VdecLogoFeedEos())
				break;
		} else {
			char naluData[5] = {0x0, 0x0, 0x0, 0x1, 0x9};
			if (VdecLogoFeed(naluData, sizeof(naluData)))
				break;
		}

		ret = 0;
	}while (0);
	//Free display backup buffer after showing,
	//to avoid green screen while filp with backup picture.
	VdecLogoDisBackupFree();

	if (ret != 0 && logoCfg->vdecHdl)
		VdecLogoClose(0);

	if (fileData)
		free(fileData);

	return ret;
}

static int VdecLogoOff(int keepLogo)
{
	return VdecLogoClose(keepLogo);
}

static BOOL MessageHandle(Service *service, Request *msg)
{
	(void)service;
	int ret;
	int32_t sessionId = (int32_t)msg->msgValue;

	switch (msg->msgId) {
	case HSVC_VDEC_MSG_OPEN_SESSION: {
		break;
	}

	case HSVC_VDEC_MSG_LOGO_ON: {
		VdecLogoOff(0);

		HsvcVdecLogoReq* req = (HsvcVdecLogoReq*)msg->data;
		memset(&g_logoCfg, 0, sizeof(VdecLogoCfg));

		g_logoCfg.logoType = req->logoType;
		g_logoCfg.buffer = req->buffer;
		g_logoCfg.length = req->length;
		g_logoCfg.disType = req->disType;
		g_logoCfg.disLayer = req->disLayer;
		g_logoCfg.disCfg.disMode = req->disMode;

		if (HSVC_LOGO_TYPE_USER_DEFINE == req->logoType) {
			if (NULL == req->buffer && req->filePath)
				strncpy(g_logoCfg.filePath, req->filePath, LOGO_FILE_LEN);
		} else if (HSVC_LOGO_TYPE_CAST_ENTRY == req->logoType) {
			strncpy(g_logoCfg.filePath, DEFAULT_LOGO_CAST_ENTRY, LOGO_FILE_LEN);
		} else if (HSVC_LOGO_TYPE_MUSIC == req->logoType) {
			strncpy(g_logoCfg.filePath, DEFAULT_LOGO_MUSIC, LOGO_FILE_LEN);
		} else if (HSVC_LOGO_TYPE_JPEG_ID == req->logoType) {
			int logoId = req->logoId;

			if (logoId < 1 || logoId > LOGO_JPEG_NUM)
				logoId = DEFAULT_LOGO_JPEG_ID;
			snprintf(g_logoCfg.filePath, LOGO_FILE_LEN, "%s/%d.jpg",
				 DEFAULT_LOGO_JPEG_DIR, logoId);
		}
		VdecSetDisAspect();
		ret = VdecLogoOn(&g_logoCfg);

		Response response = { .data = (void*)ret, .len = 0, };
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_VDEC_MSG_LOGO_OFF: {
		int keepLogo = (int)msg->data;
		ret = VdecLogoOff(keepLogo);
		Response response = { .data = (void*)ret, .len = 0, };
		SAMGR_SendResponse(msg, &response);
		break;
	}

	default:
		break;
	}

	return TRUE;
}

static TaskConfig GetTaskConfig(Service *service)
{
	TaskConfig config = { LEVEL_HIGH, PRI_NORMAL, 0x800, 20, SHARED_TASK };
	(void)service;
	return config;
}

static Service g_videoDecService = { GetName, Initialize, MessageHandle, GetTaskConfig };

static void Init(void)
{
	VdecLogoMount();

	SAMGR_GetInstance()->RegisterService(&g_videoDecService);
	hsvc_log(HSVC_LL_INFO, "Register Video Decoder Service");
}

SYSEX_SERVICE_INIT(Init);

#if 0
#ifndef __linux__
static void VdecTestOsdBlank(int blank)
{
	int fd = open("/dev/fb0", O_RDWR);

	if (fd < 0)
		return;
	ioctl(fd, FBIOBLANK, blank ? FB_BLANK_NORMAL : FB_BLANK_UNBLANK);
	close(fd);
}
#endif

static int VdecTestLogoOn(int argc, char *argv[])
{
	HsvcVdecLogoReq *req;
	int length;
	int logoId = DEFAULT_LOGO_JPEG_ID;
	const char *userFile = DEFAULT_LOGO_CAST_ENTRY;
	HsvcVideoLogoType logoType = HSVC_LOGO_TYPE_USER_DEFINE;

	if (argc >= 2) {
		if (1 == atoi(argv[1]))
			logoType = HSVC_LOGO_TYPE_CAST_ENTRY;
		else if (2 == atoi(argv[1]))
			logoType = HSVC_LOGO_TYPE_MUSIC;
		else if (3 == atoi(argv[1])) {
			logoType = HSVC_LOGO_TYPE_JPEG_ID;
			if (argc >= 3)
				logoId = atoi(argv[2]);
		}
	}

	if (HSVC_LOGO_TYPE_JPEG_ID == logoType) {
		length = sizeof(HsvcVdecLogoReq);
		req = (HsvcVdecLogoReq*)malloc(length);
		memset(req, 0, length);
		req->logoType = logoType;
		req->logoId = logoId;
	} else if (HSVC_LOGO_TYPE_USER_DEFINE == logoType) {
		length = sizeof(HsvcVdecLogoReq) + strlen(userFile) + 1;
		req = (HsvcVdecLogoReq*)malloc(length);
		memset(req, 0, length);
		strcpy(req->filePath, userFile);
		req->logoType = logoType;
	} else {
		length = sizeof(HsvcVdecLogoReq);
		req = (HsvcVdecLogoReq*)malloc(length);
		memset(req, 0, length);
		req->logoType = logoType;
	}

	Identity id = SAMGR_GetIdentity(HSVC_VDEC_SERVICE, NULL);
	Request request = {
		.msgId = HSVC_VDEC_MSG_LOGO_ON,
		.len = length,
		.data = (void*)req,
	};
	SAMGR_SendRequest((const Identity *)&id, &request, NULL);
	VdecTestOsdBlank(1);
	return 0;
}

static int VdecTestLogoOff(int argc, char *argv[])
{
	int keepLogo = 0;
	Identity id = SAMGR_GetIdentity(HSVC_VDEC_SERVICE, NULL);

	Request request = {
		.msgId = HSVC_VDEC_MSG_LOGO_OFF,
		.len = 0,
		.data = (void*)keepLogo,
	};
	SAMGR_SendRequest((const Identity *)&id, &request, NULL);
	VdecTestOsdBlank(0);
}

static int VdecTestLogoFlip(int argc, char *argv[])
{
	static int g_flipMode = 0;
	if (argc == 2)
		g_flipMode = atoi(argv[1]);
	else
		g_flipMode = (++ g_flipMode) % 4;

	Identity id = SAMGR_GetIdentity(HSVC_PROPERTY_SERVICE, NULL);
	Request request = {
		.msgId = HSVC_PROPERTY_MSG_SET_SYSTEM_FLIP_MODE,
		.len = 0,
		.data = (void*)g_flipMode,
	};
	SAMGR_SendRequest((const Identity *)&id, &request, NULL);
}

#include <kernel/lib/console.h>
CONSOLE_CMD(logo_test, NULL, NULL, CONSOLE_CMD_MODE_SELF, "hsvc logo test: on off")
CONSOLE_CMD(on, "logo_test", VdecTestLogoOn, CONSOLE_CMD_MODE_SELF,
	"logo on 0: user define;\n\t\t\t"
	"1: show cast logo;\n\t\t\t"
	"2: show music logo;\n\t\t\t"
	"3 [id]: show jpg logo by id(1~16)\n")
CONSOLE_CMD(off, "logo_test", VdecTestLogoOff, CONSOLE_CMD_MODE_SELF, "logo off")
CONSOLE_CMD(flip, "logo_test", VdecTestLogoFlip, CONSOLE_CMD_MODE_SELF, "logo flip")

#endif
