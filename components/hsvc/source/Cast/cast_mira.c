#include <dirent.h>
#include <errno.h>
#include <sys/stat.h>
#include <stdbool.h>

#include <string.h>
#ifdef __linux__
#include <ctype.h>
#else
#include <linux/ctype.h>
#endif
#include <stdint.h>
#include <stdio.h>
#include <unistd.h>
#include <time.h>
#include <sys/time.h>
#include <pthread.h>
#include <log_inner.h>
#include <semaphore.h>

#include <hsvc_cast_mira.h>
#include <hsvc_cast_air.h>
#include <hsvc_net_mgr.h>
#include <hsvc_property.h>
#include <hsvc_display_mgr.h>
#include <hsvc_com_inner.h>
#include <hudi/hudi_display.h>
#include <hccast2/hccast_mira.h>
#include <hsvc_cast_hid.h>
#include <hidalgo/hccast_hid.h>
#include <hsvc_cast_hid.h>
#include "cast_mira_uibc.h"
#include "hsvc_bt.h"
#include "cast_com.h"
#include <stdlib.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <arpa/inet.h>
#include <sys/select.h>
#include <fcntl.h>
#include <sys/ioctl.h>
#ifdef __linux__
#include <sys/prctl.h>
#endif

#define CAST_MIRA_TASK_STACK_SIZE                   (0x2000)

/**
 * @brief Starts the Miracast service.
 * @return Returns 0 on success.
 */
static int CastMiraStartService(void);

/**
 * @brief Stops the Miracast service.
 * @return Returns 0 on success, -1 on failure.
 */
static int CastMiraStopService(void);
static int CastMiraResetThread(void);
static int CastMiraP2pDisableSync(void);
static void CastMiraSetMultiDis(HsvcMultiDisSetting *disSet);

typedef enum {
	MIRA_STAT_DISCONNECTED,
	MIRA_STAT_CONNECTING,
	MIRA_STAT_CONNECTED,
	MIRA_STAT_RESET,
} MiraStat;

typedef struct {
	av_area_t srcRect;
	av_area_t dstRect;
	dis_scale_avtive_mode_e activeMode;
} MiraZoom;

typedef struct {
	int forceEnableDetect;
	int enableDetect;
	int fullScreen;
	int isVerticalScreen;
	int pictureWidth;
	int pictureHeigth;
	av_area_t pictureRectInfo;
} MiraRotateInfo;

typedef struct {
	HsvcPropertyCastMirrorRotate mirrorRotate;
	int mirrorFullScreen;
	int mirrorAutoRotate;
	HsvcDisplayMgrFlipParam flipParam;
	HsvcZoomInfo zoomInfo;
	unsigned char tvType;
	HsvcPropertyCastHidCtrlDevice dev;
	HsvcPropertyCastHidCtrlChannel channel;
} MiraProperty;

typedef struct {
	sem_t stopSem;
	sem_t startSem;
	Identity netMgrId;
	Identity airId;
	Identity propId;
	Identity displayId;
	Identity btId;
	Identity castHidId;
	pthread_mutex_t instMtx;
	pthread_mutex_t svcMtx;
	uint8_t connect;
	bool isSvcEnable;
	bool isWaitStart;
	bool closeSession;
	bool playing;
	bool uibcEnabled;
	bool hccastSvcStarted;
	MiraProperty miraProperty;
	MiraRotateInfo rotateInfo;
	hccast_mira_pic_t pic;
	MiraZoom zoomInfo;
	HsvcMultiDisSetting disSetting;
	HsvcCastHidSetVideoInfoReq lastMiraVideoInfo;
	int miraPhotoDetectEn;
} MiraInstance;

MiraInstance g_miraInst = {0};

static HsvcCastHidSetVideoInfoReq lastMiraVideoInfo = {0};
static int g_avSndDevs = AUDSINK_SND_DEVBIT_I2SO;
/**
 * @brief UIBC blacklist - devices that should not use UIBC control
 * Add device names (case-insensitive match) to this list
 */
static const char *g_uibcBlacklist[] = {
	"OPPO",
	NULL  // End marker
};

/**
 * @brief Check if peer device is in UIBC blacklist
 * @return 1 if device is blacklisted, 0 otherwise
 */
static int CastMiraIsUibcBlacklisted(void)
{
#if defined(CONFIG_HSVC_BT_HBT_USB)
	return 1;
#endif
	const char *peerName = hccast_wifi_mgr_p2p_get_peer_device_name();
	if (!peerName || peerName[0] == '\0') {
		return 0;
	}

	hsvc_log(HSVC_LL_NOTICE, "peer device name: %s", peerName);
	for (int i = 0; g_uibcBlacklist[i] != NULL; i++) {
		if (strcasestr(peerName, g_uibcBlacklist[i]) != NULL) {
			hsvc_log(HSVC_LL_NOTICE, "Device [%s] is in UIBC blacklist", peerName);
			return 1;
		}
	}

	return 0;
}

static int CastMiraInstanceInit(void)
{
	memset(&g_miraInst, 0, sizeof(MiraInstance));
	pthread_mutex_init(&g_miraInst.instMtx, NULL);
	pthread_mutex_init(&g_miraInst.svcMtx, NULL);
	sem_init(&g_miraInst.stopSem, 0, 0);
	sem_init(&g_miraInst.startSem, 0, 0);
	g_miraInst.netMgrId.serviceId = INVALID_INDEX;
	g_miraInst.airId.serviceId = INVALID_INDEX;
	g_miraInst.propId.serviceId = INVALID_INDEX;
	g_miraInst.displayId.serviceId = INVALID_INDEX;
	g_miraInst.btId.serviceId = INVALID_INDEX;
	g_miraInst.castHidId.serviceId = INVALID_INDEX;
	g_miraInst.connect = MIRA_STAT_DISCONNECTED;
	g_miraInst.isSvcEnable = false;
#ifdef CONFIG_HSVC_CAST_PHOTO_DETECT
	g_miraInst.miraPhotoDetectEn = 1;
#else
	g_miraInst.miraPhotoDetectEn = 0;
#endif
	return 0;
}

static void CastMiraSetDisZoom(MiraZoom *zoom)
{
	hudi_handle disHdl = NULL;

	if (hudi_display_open(&disHdl) == 0) {
		dis_zoom_t disZoom;
		disZoom.distype = g_miraInst.disSetting.disType;
		disZoom.layer = g_miraInst.disSetting.disLayer;
		disZoom.active_mode = zoom->activeMode;
		memcpy(&disZoom.src_area, &zoom->srcRect, sizeof(dis_area_t));
		memcpy(&disZoom.dst_area, &zoom->dstRect, sizeof(dis_area_t));

		int zoomx = g_miraInst.miraProperty.zoomInfo.dstRect.x;
		int zoomy = g_miraInst.miraProperty.zoomInfo.dstRect.y;
		int zoomw = g_miraInst.miraProperty.zoomInfo.dstRect.w;
		int zoomh = g_miraInst.miraProperty.zoomInfo.dstRect.h;

		if (disZoom.dst_area.x == 0) {
			disZoom.dst_area.x = zoomx;
		} else {
			disZoom.dst_area.x = zoomx + disZoom.dst_area.x * zoomw / 1920;
		}

		if (disZoom.dst_area.y == 0) {
			disZoom.dst_area.y = zoomy;
		} else {
			disZoom.dst_area.y = zoomy + disZoom.dst_area.y * zoomh / 1080;
		}

		disZoom.dst_area.h = disZoom.dst_area.h * zoomh / 1080;
		disZoom.dst_area.w = disZoom.dst_area.w * zoomw / 1920;

		hudi_display_zoom_set(disHdl, &disZoom);
		hudi_display_close(disHdl);

		memcpy(&g_miraInst.zoomInfo, zoom, sizeof(MiraZoom));
	}
}

static void CastMiraSetAspectMode(dis_tv_mode_e ratio, dis_mode_e disMode, dis_scale_avtive_mode_e activeMode)
{
	hudi_handle disHdl = NULL;

	if (hudi_display_open(&disHdl) == 0) {
		dis_aspect_mode_t aspect = {0};
		aspect.distype = g_miraInst.disSetting.disType;//DIS_TYPE_HD;
		aspect.layer = g_miraInst.disSetting.disLayer;
		aspect.tv_mode = ratio;
		aspect.dis_mode = disMode;
		aspect.active_mode = activeMode;
		hudi_display_aspect_set(disHdl, &aspect);
		hudi_display_close(disHdl);
	}
}

static void CastMiraSetDefaultResolution(void)
{
#ifdef SOC_HC15XX
	hccast_mira_res_e res = HCCAST_MIRA_RES_1080P30;
#else
	hccast_mira_res_e res = HCCAST_MIRA_RES_1080P60;
#endif

	if (g_miraInst.miraProperty.tvType >= TV_LINE_4096X2160_30) {
		res = HCCAST_MIRA_RES_1080F30;
	}

#if 1
	hccast_mira_service_set_resolution(res);
#else
	hccast_mira_res_t bitmap;
	bitmap.native = 0x0;
	bitmap.cea_resolution = 0x0001ffff;
	bitmap.vesa_resolution = 0x0fffffff;
	bitmap.hh_resolution = 0x00000fff;
	bitmap.s3d_resolution = 0x0;
	// todo: TV_LINE_4096X2160_30 changed to 1080P30
	hccast_mira_service_set_resolution_bitmap(&bitmap);
#endif
}

static void CastMiraGetSystemFlipInfoCallback(const Request *request, const Response *response)
{
	(void)request;
	if (response->data == NULL)
		return;
	memcpy(&g_miraInst.miraProperty.flipParam, response->data, sizeof(HsvcDisplayMgrFlipParam));
}

static void CastMiraGetSystemFlipInfo(void)
{
	if (g_miraInst.displayId.serviceId == INVALID_INDEX) {
		g_miraInst.displayId = SAMGR_GetIdentity(HSVC_DISPLAYMGR_SERVICE, NULL);
	}

	if (g_miraInst.displayId.serviceId != INVALID_SESSION_ID) {
		Request request = {0};
		request.msgId = HSVC_DISPLAYMGR_MSG_GET_FLIP_PARAM;
		if (DIS_TYPE_HD == g_miraInst.disSetting.disType)
			request.data = (void*)HSVC_DIS_TYPE_HD;
		else
			request.data = (void*)HSVC_DIS_TYPE_UHD;
		SAMGR_SendRequestSync((const Identity *)&g_miraInst.displayId, &request, CastMiraGetSystemFlipInfoCallback);
	}
}

static void CastMiraDisplayNotifyCallback(Consumer *consumer, const Topic *topic, const Request *request)
{
	(void)consumer;
	(void)topic;
	HsvcDisplayMgrNotifyTopic *notify = (HsvcDisplayMgrNotifyTopic *)request->data;

	switch (notify->msgType) {
	case HSVC_DISPLAYMGR_NOTIFY_SET_FLIP_PARAM: {
		if (DIS_TYPE_HD == g_miraInst.disSetting.disType)
			memcpy(&g_miraInst.miraProperty.flipParam, &notify->flipInfo.params[0], sizeof(HsvcDisplayMgrFlipParam));
		else
			memcpy(&g_miraInst.miraProperty.flipParam, &notify->flipInfo.params[1], sizeof(HsvcDisplayMgrFlipParam));

		break;
	}

	case HSVC_DISPLAYMGR_MSG_SET_SYSTEM_ZOOM: {
		memcpy(&g_miraInst.miraProperty.zoomInfo, &notify->zoomInfo, sizeof(HsvcZoomInfo));
		if (DIS_LAYER_AUXP == g_miraInst.disSetting.disLayer) {
			//Set the fixed output zoom for auxp layer.
			HsvcPropertyDisArea area;
			if (!GetAuxLayerZoomScreen(g_miraInst.disSetting.disType, &area)) {
				g_miraInst.miraProperty.zoomInfo.dstRect.x = area.x;
				g_miraInst.miraProperty.zoomInfo.dstRect.y = area.y;
				g_miraInst.miraProperty.zoomInfo.dstRect.w = area.w;
				g_miraInst.miraProperty.zoomInfo.dstRect.h = area.h;
			}
		}

		if (g_miraInst.playing) {
			g_miraInst.zoomInfo.activeMode = DIS_SCALE_ACTIVE_IMMEDIATELY;
			CastMiraSetDisZoom(&g_miraInst.zoomInfo);
		}

		break;
	}

	default:
		break;
	}
}

static void CastMiraSubDisplayNotifyTopic(bool subscribe)
{
	Topic topic = TOPIC_HSVC_DISPLAY_NOTIFY;
	Consumer c1 = { .identity = INVALID_IDENTITY, .Notify = CastMiraDisplayNotifyCallback };
	if (subscribe)
		SAMGR_SubscribeTopic(&topic, &c1);
	else
		SAMGR_UnsubscribeTopic(&topic, &c1);
}

static void CastMiraGetDisplayZoomInfoCallback(const Request *request, const Response *response)
{
	(void)request;
	if (response->data == NULL)
		return;
	memcpy(&g_miraInst.miraProperty.zoomInfo, response->data, sizeof(HsvcZoomInfo));

	if (DIS_LAYER_AUXP == g_miraInst.disSetting.disLayer) {
		//Set the fixed output zoom for auxp layer.
		HsvcPropertyDisArea area;
		if (!GetAuxLayerZoomScreen(g_miraInst.disSetting.disType, &area)) {
			g_miraInst.miraProperty.zoomInfo.dstRect.x = area.x;
			g_miraInst.miraProperty.zoomInfo.dstRect.y = area.y;
			g_miraInst.miraProperty.zoomInfo.dstRect.w = area.w;
			g_miraInst.miraProperty.zoomInfo.dstRect.h = area.h;
		}
	}
}

static void CastMiraGetDisplayZoomInfo(void)
{
	if (g_miraInst.displayId.serviceId == INVALID_INDEX) {
		g_miraInst.displayId = SAMGR_GetIdentity(HSVC_DISPLAYMGR_SERVICE, NULL);
	}

	if (g_miraInst.displayId.serviceId != INVALID_SESSION_ID) {
		Request request = {0};
		request.msgId = HSVC_DISPLAYMGR_MSG_GET_SYSTEM_ZOOM;
		SAMGR_SendRequestSync((const Identity *)&g_miraInst.displayId, &request, CastMiraGetDisplayZoomInfoCallback);
	}
}

static void CastMiraEnableVscreenDetect(int enable)
{
	int fd = -1;
	dis_miracast_vscreen_detect_param_t vscreenDetect = {0};

	fd = open("/dev/dis", O_RDWR);
	if (fd < 0)
		return;

	vscreenDetect.distype = g_miraInst.disSetting.disType;
	vscreenDetect.layer = g_miraInst.disSetting.disLayer;
	vscreenDetect.on = enable ? true : false;

	if (g_miraInst.miraPhotoDetectEn)
		vscreenDetect.cast_photo_detect = true;

	ioctl(fd, DIS_SET_MIRACAST_VSRCEEN_DETECT, &vscreenDetect);
	close(fd);
}

static void CastMiraGetPictureArea(dis_area_t *srcRect)
{
	hudi_handle disHdl = NULL;

	if (hudi_display_open(&disHdl) == 0) {
		hudi_display_picture_area_get(disHdl, g_miraInst.disSetting.disType, srcRect);
		hudi_display_close(disHdl);
	}

	printf("%s %d %d %d %d\n", __func__, srcRect->x, srcRect->y, srcRect->w, srcRect->h);
}

static void CastMiraGetCurrentPictureInfo(dis_display_info_t *mpInfo)
{
	hudi_handle disHdl = NULL;

	if (hudi_display_open(&disHdl) == 0) {
		hudi_display_info_get(disHdl, g_miraInst.disSetting.disType,
			g_miraInst.disSetting.disLayer, mpInfo);
		hudi_display_close(disHdl);
	}
}

static int CastMiraGetVideoInfo(int *width, int *heigth)
{
	dis_display_info_t mpInfo = {0};

	CastMiraGetCurrentPictureInfo(&mpInfo);

	if ((!mpInfo.info.pic_height) || (!mpInfo.info.pic_width)) {
		printf("mpInfo param error.\n");
		return -1;
	}

	if ((mpInfo.info.rotate_mode == ROTATE_TYPE_90 || mpInfo.info.rotate_mode == ROTATE_TYPE_270)
		&& !mpInfo.info.use_de_rotate) {
		*width = mpInfo.info.pic_height;
		*heigth = mpInfo.info.pic_width;
	} else {
		*width = mpInfo.info.pic_width;
		*heigth = mpInfo.info.pic_height;
	}

	return 0;
}

static int CastMiraGetDisplayRotate(int *disRotate)
{
	hudi_handle handle;
	dis_display_info_t displayInfo;

	if (hudi_display_open(&handle))
		return -ENODEV;
	int rc = hudi_display_info_get(handle, g_miraInst.disSetting.disType,
		g_miraInst.disSetting.disLayer, &displayInfo);
	if (rc != 0)
		printf("%s:%d: execute get display info failed\r\n", __func__, __LINE__);
	hudi_display_close(handle);
	*disRotate = displayInfo.info.rotate_mode;
	return rc;
}

static int CastMiraConvertDrvRotateTypeToMira(rotate_type_e rotateType)
{
	const int drvRotateTypeToMiraMap[] = {
		[ROTATE_TYPE_0] = HCCAST_MIRA_SCREEN_ROTATE_0,
		[ROTATE_TYPE_90] = HCCAST_MIRA_SCREEN_ROTATE_90,
		[ROTATE_TYPE_180] = HCCAST_MIRA_SCREEN_ROTATE_180,
		[ROTATE_TYPE_270] = HCCAST_MIRA_SCREEN_ROTATE_270,
	};
	return rotateType <= ROTATE_TYPE_270 ? drvRotateTypeToMiraMap[rotateType] : HCCAST_MIRA_SCREEN_ROTATE_0;
}

static int CastMiraConvertSetingRotateTypeToDrv(HsvcPropertyCastMirrorRotate setingRotateType)
{
	const int rotateTypeToDrvMap[] = {
		[HSVC_PROPERTY_CAST_MIRROR_ROTATE_0] = ROTATE_TYPE_0,
		[HSVC_PROPERTY_CAST_MIRROR_ROTATE_90] = ROTATE_TYPE_90,
		[HSVC_PROPERTY_CAST_MIRROR_ROTATE_180] = ROTATE_TYPE_180,
		[HSVC_PROPERTY_CAST_MIRROR_ROTATE_270] = ROTATE_TYPE_270,
	};
	return setingRotateType <= HSVC_PROPERTY_CAST_MIRROR_ROTATE_270 ? rotateTypeToDrvMap[setingRotateType] : ROTATE_TYPE_0;
}

static int CastMiraConvertDrvFliptypeToMira(mirror_type_e mirrorType)
{
	const int drvFlipTypeToMiraMap[] = {
		[MIRROR_TYPE_NONE] = HCCAST_MIRA_SCREEN_FLIP_NONE,
		[MIRROR_TYPE_LEFTRIGHT] = HCCAST_MIRA_SCREEN_FLIP_LEFTRIGHT,
		[MIRROR_TYPE_UPDOWN] = HCCAST_MIRA_SCREEN_FLIP_UPDOWN,
	};
	return mirrorType <= MIRROR_TYPE_UPDOWN ? drvFlipTypeToMiraMap[mirrorType] : HCCAST_MIRA_SCREEN_FLIP_NONE;
}

static int CastMiraResetVerticalScreenZoom(void)
{
	int videoWidth = g_miraInst.rotateInfo.pictureWidth;
	int sysFlipRotate = g_miraInst.miraProperty.flipParam.disRotateMode;
	int sysFlipMirror = g_miraInst.miraProperty.flipParam.horizontalMirror;
	MiraZoom zoomInfo = {{0, 0, 1920, 1080}, {0, 0, 1920, 1080}, DIS_SCALE_ACTIVE_IMMEDIATELY};

	float wRatio = 1080 / (float)g_miraInst.rotateInfo.pictureRectInfo.w;
    float hRatio = 1920 / (float)g_miraInst.rotateInfo.pictureRectInfo.h;

	if (sysFlipRotate == ROTATE_TYPE_0 || sysFlipRotate == ROTATE_TYPE_180) {
		zoomInfo.srcRect.x = 0;
		zoomInfo.srcRect.y = (g_miraInst.rotateInfo.pictureRectInfo.x * 1080) / videoWidth;
		zoomInfo.srcRect.w = 1920;
		zoomInfo.srcRect.h = 1080 - 2 * zoomInfo.srcRect.y;

		if (g_miraInst.miraProperty.mirrorFullScreen == 0) {
			if (wRatio >= hRatio) {
				zoomInfo.dstRect.h = g_miraInst.rotateInfo.pictureRectInfo.w * hRatio;
	            zoomInfo.dstRect.y = (1080 - zoomInfo.dstRect.h) / 2;
			} else {
				zoomInfo.dstRect.w = g_miraInst.rotateInfo.pictureRectInfo.h * wRatio;
	            zoomInfo.dstRect.x = (1920 - zoomInfo.dstRect.w)/2;
			}
		}
	} else {
		zoomInfo.srcRect.x = (g_miraInst.rotateInfo.pictureRectInfo.x * 1920) / videoWidth;
		zoomInfo.srcRect.y = 0;
		zoomInfo.srcRect.w = 1920 - 2 * zoomInfo.srcRect.x;
		zoomInfo.srcRect.h = 1080;

		if (g_miraInst.miraProperty.mirrorFullScreen == 0) {
			if (wRatio >= hRatio) {
				zoomInfo.dstRect.w = g_miraInst.rotateInfo.pictureRectInfo.w * hRatio * 1920 / 1080;
	            zoomInfo.dstRect.x = (1920 - zoomInfo.dstRect.w) / 2;
			} else {
				zoomInfo.dstRect.h = g_miraInst.rotateInfo.pictureRectInfo.h * wRatio * 1080 / 1920;
	            zoomInfo.dstRect.y = (1080 - zoomInfo.dstRect.h) / 2;
			}
		}
	}

	CastMiraSetAspectMode(DIS_TV_16_9, DIS_NORMAL_SCALE, DIS_SCALE_ACTIVE_IMMEDIATELY);
	CastMiraSetDisZoom(&zoomInfo);

}

static void CastMiraProcessRotationChange(int setingAngle, int fullScreen, int mirrorAutoScreen)
{
	MiraZoom zoomInfo = {{0, 0, 1920, 1080}, {0, 0, 1920, 1080}, DIS_SCALE_ACTIVE_IMMEDIATELY};
	int enableDetect;

	if ((setingAngle == HSVC_PROPERTY_CAST_MIRROR_ROTATE_90) || (setingAngle == HSVC_PROPERTY_CAST_MIRROR_ROTATE_270))
		enableDetect = 1;
	else
		enableDetect = 0;

	if (enableDetect != g_miraInst.rotateInfo.enableDetect) {
		if (enableDetect) {
			g_miraInst.rotateInfo.enableDetect = 1;
			if (g_miraInst.rotateInfo.forceEnableDetect) {
				if (g_miraInst.rotateInfo.isVerticalScreen) {
					CastMiraResetVerticalScreenZoom();
				}
			} else {
				CastMiraEnableVscreenDetect(1);
			}
		} else {
			if (!mirrorAutoScreen || !fullScreen)
				CastMiraSetAspectMode(DIS_TV_16_9, DIS_PILLBOX, DIS_SCALE_ACTIVE_NEXTFRAME);

			if (!g_miraInst.rotateInfo.forceEnableDetect) {
				CastMiraEnableVscreenDetect(0);
				g_miraInst.rotateInfo.isVerticalScreen = 0;
			}

			CastMiraSetDisZoom(&zoomInfo);
			g_miraInst.rotateInfo.enableDetect = 0;
		}
	}

	if (g_miraInst.rotateInfo.fullScreen != fullScreen && g_miraInst.rotateInfo.enableDetect) {
		if (g_miraInst.rotateInfo.isVerticalScreen) {
			CastMiraResetVerticalScreenZoom();
		}

		g_miraInst.rotateInfo.fullScreen = fullScreen;
	}
}

static int CastMiraGetRotateInfo(hccast_mira_rotation_t *rotateInfo)
{
	rotate_type_e finalRotateAngle = ROTATE_TYPE_0;
	HsvcPropertyCastMirrorRotate setingAngle = g_miraInst.miraProperty.mirrorRotate;
	int mirrorAutoScreen = g_miraInst.miraProperty.mirrorAutoRotate;
	int fullScreen = g_miraInst.miraProperty.mirrorFullScreen;
	int sysFlipRotate = g_miraInst.miraProperty.flipParam.disRotateMode;
	int sysFlipMirror = g_miraInst.miraProperty.flipParam.horizontalMirror;

	if (!rotateInfo) {
		return -1;
	}

	CastMiraProcessRotationChange(setingAngle, fullScreen, mirrorAutoScreen);
	if (g_miraInst.rotateInfo.enableDetect) {
		if (g_miraInst.rotateInfo.isVerticalScreen) {
			finalRotateAngle = (sysFlipRotate + CastMiraConvertSetingRotateTypeToDrv(setingAngle)) % 4;
		} else {
			if (mirrorAutoScreen)
				finalRotateAngle = sysFlipRotate;
			else
				finalRotateAngle = (sysFlipRotate + CastMiraConvertSetingRotateTypeToDrv(setingAngle)) % 4;
		}
	} else {
		finalRotateAngle = (sysFlipRotate + CastMiraConvertSetingRotateTypeToDrv(setingAngle)) % 4;
	}

	rotateInfo->rotate_angle = CastMiraConvertDrvRotateTypeToMira(finalRotateAngle);
	rotateInfo->flip_mode = CastMiraConvertDrvFliptypeToMira(sysFlipMirror);

#ifdef CONFIG_HSVC_CAST_HID
	if (!hccast_hid_is_started())
		return -1;
	if (g_miraInst.pic.w == 0 || g_miraInst.pic.h == 0)
		return -1;
	Request request = {0};
	HsvcCastHidSetVideoInfoReq *req = (HsvcCastHidSetVideoInfoReq *)calloc(1, sizeof(*req));
	if (!req)
		return -1;

	if (g_miraInst.castHidId.serviceId == INVALID_INDEX)
		g_miraInst.castHidId = SAMGR_GetIdentity(HSVC_CAST_HID_SERVICE, NULL);

	uint16_t x = g_miraInst.rotateInfo.pictureRectInfo.x;
	uint16_t y = g_miraInst.rotateInfo.pictureRectInfo.y;
	uint16_t width = g_miraInst.pic.w - 2.0 * g_miraInst.pic.w / g_miraInst.rotateInfo.pictureWidth * x;
	uint16_t height = g_miraInst.pic.h - 2.0 * g_miraInst.pic.h / g_miraInst.rotateInfo.pictureWidth * y;

	req->width = width;
	req->height = height;
	req->srcWidth = g_miraInst.pic.w;
	req->srcHeight = g_miraInst.pic.h;
	req->castType = HCCAST_HID_SERV_MIRA;
	req->rotate = finalRotateAngle;
	req->flip = sysFlipMirror;
	int mirrorRotate = g_miraInst.miraProperty.mirrorRotate;
	if (g_miraInst.rotateInfo.isVerticalScreen) {
		if (g_miraInst.rotateInfo.fullScreen && ((mirrorRotate == HSVC_PROPERTY_CAST_MIRROR_ROTATE_90) || (mirrorRotate == HSVC_PROPERTY_CAST_MIRROR_ROTATE_270)))
			req->fullScreen = 1;
		else
			req->fullScreen = 0;
	} else {
		req->fullScreen = 1;
	}

	if (!memcmp(req, &g_miraInst.lastMiraVideoInfo, sizeof(HsvcCastHidSetVideoInfoReq))) {
		free(req);
		return 0;
	}
	memcpy(&g_miraInst.lastMiraVideoInfo, req, sizeof(HsvcCastHidSetVideoInfoReq));

	request.msgId = HSVC_CAST_HID_MSG_SET_VIDEO_INFO;
	request.data = (void *)req;
	request.len = sizeof(*req);
	SAMGR_SendRequestSync((const Identity*)&g_miraInst.castHidId, &request, NULL);
#endif

	return 0;
}

/**
 * @brief Handles screen detection and rotation for Miracast.
 * @param isVerticalScreen Flag indicating if the screen is vertical.
 * @return Returns 0 on success.
 */
int CastMiraScreenDetectHandle(int isVerticalScreen)
{
	int videoWidth = 1920;
	int videoHeight = 1080;
	int mirrorAutoScreen = g_miraInst.miraProperty.mirrorAutoRotate;
	int fullScreen = g_miraInst.miraProperty.mirrorFullScreen;
	int setingAngle = g_miraInst.miraProperty.mirrorRotate;
	int sysFlipRotate = g_miraInst.miraProperty.flipParam.disRotateMode;
	int sysFlipMirror = g_miraInst.miraProperty.flipParam.horizontalMirror;
	av_area_t pictureInfo = {0};
	MiraZoom zoomInfo = {{0, 0, 1920, 1080}, {0, 0, 1920, 1080}, DIS_SCALE_ACTIVE_IMMEDIATELY};

	if (CastMiraGetVideoInfo(&g_miraInst.rotateInfo.pictureWidth, &g_miraInst.rotateInfo.pictureHeigth) < 0) {
		printf("Get video info fail.\n");
		return 0;
	}

	memcpy(&pictureInfo, &g_miraInst.rotateInfo.pictureRectInfo, sizeof(av_area_t));
	CastMiraGetPictureArea((dis_area_t *)&g_miraInst.rotateInfo.pictureRectInfo);

	if (g_miraInst.miraPhotoDetectEn) {
		if (abs(g_miraInst.rotateInfo.pictureRectInfo.w - g_miraInst.rotateInfo.pictureRectInfo.h) <= 8) {
			printf("1:1 picture.\n");
			isVerticalScreen = 0;
		}
	} else {
		if (g_miraInst.rotateInfo.pictureRectInfo.x >= ((((g_miraInst.rotateInfo.pictureWidth + 15) >> 4) / 3) << 4))
			isVerticalScreen = 1;
		else
			isVerticalScreen = 0;
	}

	if (isVerticalScreen) {
		printf("V_SCR\n");
		int lastVerticalScreen = g_miraInst.rotateInfo.isVerticalScreen;
		g_miraInst.rotateInfo.isVerticalScreen = 1;

		if (g_miraInst.rotateInfo.enableDetect) {
			if (!fullScreen) {
				CastMiraSetDisZoom(&zoomInfo);
				CastMiraSetAspectMode(DIS_TV_16_9, DIS_VERTICALCUT, DIS_SCALE_ACTIVE_NEXTFRAME);
				float wRatio = 1080 / (float)g_miraInst.rotateInfo.pictureRectInfo.w;
                float hRatio = 1920 / (float)g_miraInst.rotateInfo.pictureRectInfo.h;
                
				if (sysFlipRotate == ROTATE_TYPE_0 || sysFlipRotate == ROTATE_TYPE_180) {
					zoomInfo.srcRect.x = 0;
					zoomInfo.srcRect.y = (g_miraInst.rotateInfo.pictureRectInfo.x * 1080) / videoWidth;
					zoomInfo.srcRect.w = 1920;
					zoomInfo.srcRect.h = 1080 - 2 * zoomInfo.srcRect.y;

					if (wRatio >= hRatio) {
						zoomInfo.dstRect.h = g_miraInst.rotateInfo.pictureRectInfo.w * hRatio;
                        zoomInfo.dstRect.y = (1080 - zoomInfo.dstRect.h) / 2;
					} else {
						zoomInfo.dstRect.w = g_miraInst.rotateInfo.pictureRectInfo.h * wRatio;
                        zoomInfo.dstRect.x = (1920 - zoomInfo.dstRect.w)/2;
					}
				} else {
					zoomInfo.srcRect.x = (g_miraInst.rotateInfo.pictureRectInfo.x * 1920) / videoWidth;
					zoomInfo.srcRect.y = 0;
					zoomInfo.srcRect.w = 1920 - 2 * zoomInfo.srcRect.x;
					zoomInfo.srcRect.h = 1080;

					if (wRatio >= hRatio) {
						zoomInfo.dstRect.w = g_miraInst.rotateInfo.pictureRectInfo.w * hRatio * 1920 / 1080;
                        zoomInfo.dstRect.x = (1920 - zoomInfo.dstRect.w) / 2;
					} else {
						zoomInfo.dstRect.h = g_miraInst.rotateInfo.pictureRectInfo.h * wRatio * 1080 / 1920;
                        zoomInfo.dstRect.y = (1080 - zoomInfo.dstRect.h) / 2;
					}
				}
			} else {
				videoWidth = g_miraInst.rotateInfo.pictureWidth;
				if (g_miraInst.rotateInfo.pictureRectInfo.w > g_miraInst.rotateInfo.pictureRectInfo.h)
					return 0;
				
				if (mirrorAutoScreen) {
					if (lastVerticalScreen) {
						int disRotate;
						int expectRotate = (sysFlipRotate + CastMiraConvertSetingRotateTypeToDrv(setingAngle)) % 4;
						if (CastMiraGetDisplayRotate(&disRotate) < 0) {
							zoomInfo.activeMode = DIS_SCALE_ACTIVE_IMMEDIATELY;
						} else {
							if (disRotate == expectRotate)
								zoomInfo.activeMode = DIS_SCALE_ACTIVE_IMMEDIATELY;
							else
								zoomInfo.activeMode = DIS_SCALE_ACTIVE_NEXTFRAME;
						}
					} else {
						zoomInfo.activeMode = DIS_SCALE_ACTIVE_NEXTFRAME;
					}

					CastMiraSetAspectMode(DIS_TV_16_9, DIS_NORMAL_SCALE, zoomInfo.activeMode);
				} else {
					CastMiraSetAspectMode(DIS_TV_16_9, DIS_NORMAL_SCALE, zoomInfo.activeMode);
				}

				if (sysFlipRotate == ROTATE_TYPE_0 || sysFlipRotate == ROTATE_TYPE_180) {
					zoomInfo.srcRect.x = 0;
					zoomInfo.srcRect.y = (g_miraInst.rotateInfo.pictureRectInfo.x * 1080) / videoWidth;
					zoomInfo.srcRect.w = 1920;
					zoomInfo.srcRect.h = 1080 - 2 * zoomInfo.srcRect.y;
				} else {
					zoomInfo.srcRect.x = (g_miraInst.rotateInfo.pictureRectInfo.x * 1920) / videoWidth;
					zoomInfo.srcRect.y = 0;
					zoomInfo.srcRect.w = 1920 - 2 * zoomInfo.srcRect.x;
					zoomInfo.srcRect.h = 1080;
				}

				CastMiraSetDisZoom(&zoomInfo);
			}
		} else {
			CastMiraSetDisZoom(&zoomInfo);
		}
	} else {
		printf("H_SCR\n");
		int lastVerticalScreen = g_miraInst.rotateInfo.isVerticalScreen;
		g_miraInst.rotateInfo.isVerticalScreen = 0;

		if (g_miraInst.rotateInfo.enableDetect) {
			if (!fullScreen) {
				if (mirrorAutoScreen) {
					if (g_miraInst.miraPhotoDetectEn) {
						float ratioPic = (float)g_miraInst.rotateInfo.pictureRectInfo.w / g_miraInst.rotateInfo.pictureRectInfo.h;
						float ratioScr;
						dis_area_t scrArea = {0};
						hudi_handle disHdl = NULL;
						if (hudi_display_open(&disHdl) == 0) {
							hudi_display_screen_info_get(disHdl, g_miraInst.disSetting.disType, &scrArea);
							hudi_display_close(disHdl);
						}
						if (scrArea.w >= scrArea.h) {
							ratioScr = (float)scrArea.w / scrArea.h;
						} else {
							ratioScr = (float)scrArea.h / scrArea.w;
						}

						if (sysFlipRotate == ROTATE_TYPE_0 || sysFlipRotate == ROTATE_TYPE_180) {
							zoomInfo.srcRect.x = (g_miraInst.rotateInfo.pictureRectInfo.x * 1920) / g_miraInst.rotateInfo.pictureWidth;
							zoomInfo.srcRect.y = (g_miraInst.rotateInfo.pictureRectInfo.y * 1080) / g_miraInst.rotateInfo.pictureHeigth;
							zoomInfo.srcRect.w = 1920 - (2 * zoomInfo.srcRect.x);
							zoomInfo.srcRect.h = 1080 - (2 * zoomInfo.srcRect.y);

							if (ratioScr >= ratioPic) {
								zoomInfo.dstRect.w = ratioPic * 1920 / ratioScr;
								zoomInfo.dstRect.x = (1920 - zoomInfo.dstRect.w) / 2;
							} else {
								zoomInfo.dstRect.h = ratioScr * 1080 / ratioPic;
								zoomInfo.dstRect.y = (1080 - zoomInfo.dstRect.h) / 2;
							}
						} else {
							zoomInfo.srcRect.x = (g_miraInst.rotateInfo.pictureRectInfo.y * 1920) / g_miraInst.rotateInfo.pictureHeigth;
							zoomInfo.srcRect.y = (g_miraInst.rotateInfo.pictureRectInfo.x * 1080) / g_miraInst.rotateInfo.pictureWidth;
							zoomInfo.srcRect.w = 1920 - zoomInfo.srcRect.x * 2;
							zoomInfo.srcRect.h = 1080 - zoomInfo.srcRect.y * 2;

							if (ratioScr >= ratioPic) {
								zoomInfo.dstRect.h = ratioPic * 1080 / ratioScr;
								zoomInfo.dstRect.y = (1080 - zoomInfo.dstRect.h) / 2;
							} else {
								zoomInfo.dstRect.w = ratioScr * 1920 / ratioPic;
								zoomInfo.dstRect.x = (1920 - zoomInfo.dstRect.w) / 2;
							}
						}

						CastMiraSetDisZoom(&zoomInfo);
						CastMiraSetAspectMode(DIS_TV_16_9, DIS_NORMAL_SCALE, DIS_SCALE_ACTIVE_IMMEDIATELY);
					} else {
						zoomInfo.activeMode = DIS_SCALE_ACTIVE_NEXTFRAME;
						CastMiraSetDisZoom(&zoomInfo);
						CastMiraSetAspectMode(DIS_TV_16_9, DIS_NORMAL_SCALE, DIS_SCALE_ACTIVE_NEXTFRAME);
					}
				} else {
					CastMiraSetDisZoom(&zoomInfo);
					CastMiraSetAspectMode(DIS_TV_16_9, DIS_PILLBOX, DIS_SCALE_ACTIVE_IMMEDIATELY);
				}
			} else {
				if (mirrorAutoScreen) {
					if (g_miraInst.miraPhotoDetectEn) {
						if (sysFlipRotate == ROTATE_TYPE_0 || sysFlipRotate == ROTATE_TYPE_180) {
							zoomInfo.srcRect.x = (g_miraInst.rotateInfo.pictureRectInfo.x * 1920) / g_miraInst.rotateInfo.pictureWidth;
							zoomInfo.srcRect.y = (g_miraInst.rotateInfo.pictureRectInfo.y * 1080) / g_miraInst.rotateInfo.pictureHeigth;
							zoomInfo.srcRect.w = 1920 - (2 * zoomInfo.srcRect.x);
							zoomInfo.srcRect.h = 1080 - (2 * zoomInfo.srcRect.y);
						} else {
							zoomInfo.srcRect.x = (1920 * g_miraInst.rotateInfo.pictureRectInfo.y) / 1080;
							zoomInfo.srcRect.w = 1920 - zoomInfo.srcRect.x * 2;
							zoomInfo.srcRect.y = 1080 * g_miraInst.rotateInfo.pictureRectInfo.x / 1920;
							zoomInfo.srcRect.h = 1080 - zoomInfo.srcRect.y * 2;
						}

						if (lastVerticalScreen) {
							zoomInfo.activeMode = DIS_SCALE_ACTIVE_NEXTFRAME;
						} else {
							int disRotate;
							int expectRotate = sysFlipRotate;
							if (CastMiraGetDisplayRotate(&disRotate) < 0) {
								zoomInfo.activeMode = DIS_SCALE_ACTIVE_IMMEDIATELY;
							} else {
								if (disRotate == expectRotate)
									zoomInfo.activeMode = DIS_SCALE_ACTIVE_IMMEDIATELY;
								else
									zoomInfo.activeMode = DIS_SCALE_ACTIVE_NEXTFRAME;
							}
						}

						CastMiraSetAspectMode(DIS_TV_16_9, DIS_NORMAL_SCALE, zoomInfo.activeMode);
						CastMiraSetDisZoom(&zoomInfo);
					} else {
						CastMiraSetAspectMode(DIS_TV_16_9, DIS_NORMAL_SCALE, DIS_SCALE_ACTIVE_NEXTFRAME);
						zoomInfo.activeMode = DIS_SCALE_ACTIVE_NEXTFRAME;
						CastMiraSetDisZoom(&zoomInfo);
					}
				} else {
					if (g_miraInst.miraPhotoDetectEn) {
						if (sysFlipRotate == ROTATE_TYPE_0 || sysFlipRotate == ROTATE_TYPE_180) {
							zoomInfo.srcRect.x = 0;
							zoomInfo.srcRect.y = (g_miraInst.rotateInfo.pictureRectInfo.x * 1080) / g_miraInst.rotateInfo.pictureWidth;
							zoomInfo.srcRect.w = 1920;
							zoomInfo.srcRect.h = 1080 - 2 * zoomInfo.srcRect.y;
						} else {
							zoomInfo.srcRect.x = (g_miraInst.rotateInfo.pictureRectInfo.x * 1920) / g_miraInst.rotateInfo.pictureWidth;
							zoomInfo.srcRect.y = 0;
							zoomInfo.srcRect.w = 1920 - 2 * zoomInfo.srcRect.x;
							zoomInfo.srcRect.h = 1080;
						}

						zoomInfo.activeMode = DIS_SCALE_ACTIVE_IMMEDIATELY;
						CastMiraSetAspectMode(DIS_TV_16_9, DIS_NORMAL_SCALE, zoomInfo.activeMode);
						CastMiraSetDisZoom(&zoomInfo);
					} else {
						CastMiraSetDisZoom(&zoomInfo);
						CastMiraSetAspectMode(DIS_TV_16_9, DIS_PILLBOX, DIS_SCALE_ACTIVE_IMMEDIATELY);
					}
				}
			}
		} else {
			CastMiraSetDisZoom(&zoomInfo);
		}
	}

	return 0;
}

static void *CastMiraStopPlaying()
{
	hccast_mira_service_disconnect();
	return NULL;
}

static int CastMiraStopPlayingThread()
{
	pthread_mutex_lock(&g_miraInst.svcMtx);
	if (g_miraInst.connect == MIRA_STAT_CONNECTING || g_miraInst.connect == MIRA_STAT_CONNECTED) {
		g_miraInst.connect = MIRA_STAT_RESET;
		pthread_t tid;
		pthread_attr_t attr;
		pthread_attr_init(&attr);
		pthread_attr_setstacksize(&attr, CAST_MIRA_TASK_STACK_SIZE);
		pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
		pthread_create(&tid, &attr, CastMiraStopPlaying, NULL);
		pthread_attr_destroy(&attr);
	}
	pthread_mutex_unlock(&g_miraInst.svcMtx);
	return 0;
}

static void CastMiraGetBtEventReqCallback(const Request *request, const Response *response)
{
	(void)request;
	if (response->data == NULL)
		return;
	HsvcBtGetHidEvtCbResp *resp = (HsvcBtGetHidEvtCbResp *)response->data;
	UibcFunckeyCallbackRegister((void *)resp->eventCallback);
}

static int CastMiraGetBtHidEvtReq(void)
{
	Request request = {0};

	if (g_miraInst.btId.serviceId == INVALID_INDEX)
		g_miraInst.btId = SAMGR_GetIdentity(HSVC_BT_SERVICE, NULL);

	request.msgId = HSVC_BT_MSG_GET_HID_EVT_CB;
	SAMGR_SendRequestSync((const Identity*)&g_miraInst.btId, &request, CastMiraGetBtEventReqCallback);
}

static int CastMiraEnableUibc(void)
{
	if (g_miraInst.miraProperty.channel == HSVC_PROPERTY_CAST_HID_CTRL_CH_AUTO
		|| g_miraInst.miraProperty.channel == HSVC_PROPERTY_CAST_HID_CTRL_CH_UIBC) {
		CastMiraGetBtHidEvtReq();
		UibcHidEnable();
		g_miraInst.uibcEnabled = true;
		CastMiraEnableVscreenDetect(1);
		memset(&g_miraInst.lastMiraVideoInfo, 0, sizeof(HsvcCastHidSetVideoInfoReq));
	}

	return 0;
}

static int CastMiraDisableUibc(void)
{
	if (g_miraInst.miraProperty.channel == HSVC_PROPERTY_CAST_HID_CTRL_CH_AUTO
		|| g_miraInst.miraProperty.channel == HSVC_PROPERTY_CAST_HID_CTRL_CH_UIBC) {
		if (!g_miraInst.uibcEnabled) {
			hsvc_log(HSVC_LL_NOTICE, "Ignore UIBC disable without enable");
		} else {
			UibcHidDisable();
			g_miraInst.uibcEnabled = false;
		}
		CastMiraEnableVscreenDetect(0);
	}

	return 0;
}

static int CastMiraUibcAddDevice(void)
{
	hccast_mira_dev_t dev = {0};

	/* do not add Device2mirauibc when useing ble channel */
	if (g_miraInst.miraProperty.channel == HSVC_PROPERTY_CAST_HID_CTRL_CH_BLE)
		return 0;

	/* Check UIBC blacklist */
	if (CastMiraIsUibcBlacklisted())
		return 0;

	if (g_miraInst.miraProperty.dev == HSVC_PROPERTY_CAST_HID_CTRL_DEVICE_TP) {
		dev.cat     = HCCAST_MIRA_CAT_HID;
		dev.path    = 1; // 1=USB
		dev.type    = HID_MULTI_TOUCH; // 3=HID_MULTI_TOUCH
		dev.valid   = 1;
		hccast_mira_uibc_add_device(&dev);

		dev.cat     = HCCAST_MIRA_CAT_GENERIC;
		hccast_mira_uibc_add_device(&dev);
	} else {
		dev.cat     = HCCAST_MIRA_CAT_HID;
		dev.path    = 1; // 1=USB
		dev.valid   = 1;

		dev.type    = HID_KEYBOARD;
		hccast_mira_uibc_add_device(&dev);
		dev.type    = HID_MOUSE;
		hccast_mira_uibc_add_device(&dev);
    }

	hsvc_log(HSVC_LL_NOTICE, "%s", __func__);
	return 0;
}

static int CastMiraInitBtHidService(void)
{
#ifdef CONFIG_HSVC_CAST_HID
	if (g_miraInst.btId.serviceId == INVALID_INDEX) {
		g_miraInst.btId = SAMGR_GetIdentity(HSVC_BT_SERVICE, NULL);
	}

	Request request = { 0 };
	request.msgId = HSVC_BT_MSG_INIT_CAST_HID_SVC;
	SAMGR_SendRequest((const Identity*)&g_miraInst.btId, &request, NULL);
	hsvc_log(HSVC_LL_NOTICE, "%s", __func__);
#endif
	return 0;
}

static int CastMiraDeinitBtHidService(void)
{
	Request request = { 0 };
	request.msgId = HSVC_BT_MSG_DEINIT_CAST_HID_SVC;
	SAMGR_SendRequest((const Identity*)&g_miraInst.btId, &request, NULL);
	hsvc_log(HSVC_LL_NOTICE, "%s", __func__);
	return 0;
}

static int CastMiraStartBtHidService(void)
{
	Request request = { 0 };
	int svcType = HSVC_CAST_HID_SERVICE_MIRA;
	memset(&g_miraInst.lastMiraVideoInfo, 0, sizeof(HsvcCastHidSetVideoInfoReq));

	if (g_miraInst.miraProperty.channel == HSVC_PROPERTY_CAST_HID_CTRL_CH_UIBC)
		return -1;

	/* Uibc not support , mira remote back ctrl by bluetooth svc  */
	int miraSupport = hccast_mira_uibc_get_supported(NULL);
	int miraCat = hccast_mira_uibc_get_device_cat(HID_MULTI_TOUCH);
	hsvc_log(HSVC_LL_NOTICE, "%s mira_cat: %d mira_support %d ", __func__, miraCat, miraSupport);
	if (miraSupport && miraCat != HCCAST_MIRA_CAT_NONE)
		return -1;

	char ua[128] = {0};
	hccast_mira_get_useragent(ua, sizeof(ua));
	if (!strcasecmp(ua, "HarmonyOS"))
	{
		svcType = HSVC_CAST_HID_SERVICE_MIRA2;
	}

	request.msgId = HSVC_BT_MSG_START_CAST_HID_SVC;
	request.data = (void *)svcType;
	SAMGR_SendRequest((const Identity*)&g_miraInst.btId, &request, NULL);
	hsvc_log(HSVC_LL_NOTICE, "%s", __func__);
	return 0;
}

static int CastMiraStopBtHidService(void)
{
	Request request = { 0 };
	request.msgId = HSVC_BT_MSG_STOP_CAST_HID_SVC;
	SAMGR_SendRequest((const Identity*)&g_miraInst.btId, &request, NULL);
	hsvc_log(HSVC_LL_NOTICE, "%s", __func__);
	return 0;

}

/**
 * @brief Processes events from the hccast_mira service.
 * @param event The event type.
 * @param in Input parameter for the event.
 * @param out Output parameter for the event.
 * @return Returns 0 on success.
 */
static int CastMiraEventProcess(hccast_mira_event_e event, void *in, void *out)
{
	(void) out;
	Topic topic = TOPIC_HSVC_CAST_MIRA_NOTIFY;
	HsvcCastMiraNotifyTopic notify = { 0 };
	MiraZoom zoomInfo = {{0, 0, 1920, 1080}, {0, 0, 1920, 1080}, DIS_SCALE_ACTIVE_IMMEDIATELY};

	switch (event) {
	case HCCAST_MIRA_CONNECT: {
		printf("HCCAST_MIRA_CONNECT\n");
		break;
	}

	case HCCAST_MIRA_CONNECTED: {
		CastMiraUibcAddDevice();
		printf("HCCAST_MIRA_CONNECTED\n");
		break;
	}

	case HCCAST_MIRA_START_DISP: {
		printf("HCCAST_MIRA_START_DISP\n");
		int rotate = g_miraInst.miraProperty.mirrorRotate;
		g_miraInst.rotateInfo.fullScreen = g_miraInst.miraProperty.mirrorFullScreen;
		g_miraInst.playing = true;
		memcpy(&g_miraInst.zoomInfo, &zoomInfo, sizeof(zoomInfo));
		zoomInfo.activeMode = DIS_SCALE_ACTIVE_NEXTFRAME;
		CastMiraSetDisZoom(&zoomInfo);

		if (rotate == HSVC_PROPERTY_CAST_MIRROR_ROTATE_90 || rotate == HSVC_PROPERTY_CAST_MIRROR_ROTATE_270) {
			CastMiraEnableVscreenDetect(1);
			g_miraInst.rotateInfo.enableDetect = 1;
		} else {
			CastMiraEnableVscreenDetect(0);
			g_miraInst.rotateInfo.enableDetect = 0;
		}

		g_miraInst.rotateInfo.forceEnableDetect = 1;

		if (g_miraInst.rotateInfo.forceEnableDetect)
			CastMiraEnableVscreenDetect(1);

		if (g_miraInst.rotateInfo.fullScreen)
			CastMiraSetAspectMode(DIS_TV_16_9, DIS_NORMAL_SCALE, DIS_SCALE_ACTIVE_NEXTFRAME);
		else
			CastMiraSetAspectMode(DIS_TV_16_9, DIS_PILLBOX, DIS_SCALE_ACTIVE_NEXTFRAME);
		CastMiraGetSystemFlipInfo();
		CastMiraGetDisplayZoomInfo();
		notify.notifyType = HSVC_CAST_MIRA_NOTIFY_MEDIA_PREPARE_START;
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		sem_wait(&g_miraInst.startSem);
		GetMultiDisSetting(MULTI_DIS_CAST_WIFI, &g_miraInst.disSetting);
		CastMiraSetMultiDis(&g_miraInst.disSetting);
		break;
	}

	case HCCAST_MIRA_START_FIRST_FRAME_DISP: {
		printf("HCCAST_MIRA_START_FIRST_FRAME_DISP\n");
		hccast_mira_pic_t *pic = (hccast_mira_pic_t*)in;
		if (pic) {
			g_miraInst.pic.w = pic->w;
			g_miraInst.pic.h = pic->h;
		}
		CastMiraStartBtHidService();
		break;
	}

	case HCCAST_MIRA_STOP_DISP: {
		printf("HCCAST_MIRA_STOP_DISP\n");
		g_miraInst.rotateInfo.isVerticalScreen = 0;
		g_miraInst.rotateInfo.enableDetect = 0;
		g_miraInst.playing = false;
		CastMiraSetDisZoom(&zoomInfo);
		CastMiraP2pDisableSync();
		notify.notifyType = HSVC_CAST_MIRA_NOTIFY_MEDIA_PREPARE_STOP;
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		sem_wait(&g_miraInst.stopSem);
		g_miraInst.rotateInfo.forceEnableDetect = 0;
		CastMiraEnableVscreenDetect(0);
		CastMiraStopBtHidService();
		CastMiraDisableUibc();
		break;
	}

	case HCCAST_MIRA_DISCONNECT: {
		printf("HCCAST_MIRA_DISCONNECT\n");
		// notify.notifyType = HSVC_CAST_MIRA_NOTIFY_MIRA_DISCONNECT;
		// SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		break;
	}

	case HCCAST_MIRA_SSID_DONE: {
		printf("HCCAST_MIRA_SSID_DONE\n");
		if (g_miraInst.connect == MIRA_STAT_CONNECTING \
		    || g_miraInst.connect == MIRA_STAT_CONNECTED\
		    || g_miraInst.connect == MIRA_STAT_RESET\
		   ) {
			g_miraInst.connect = MIRA_STAT_DISCONNECTED;

			Request request = { 0 };
#ifdef __linux__
			g_miraInst.isWaitStart = false;
			request.msgId = HSVC_NETMGR_MSG_SWITCH_RESTORE;
			SAMGR_SendRequest((const Identity*)&g_miraInst.netMgrId, &request, NULL);
#endif
			CastMiraResetThread();

			request.msgId = HSVC_NETMGR_MSG_MIRA_RESET_SVC;
			SAMGR_SendRequest((const Identity *)&g_miraInst.netMgrId, &request, NULL);
		}
		break;
	}

	case HCCAST_MIRA_MIRROR_SCREEN_DETECT_NOTIFY: {
		int isVerticalScreen = *(int *)in;
		CastMiraScreenDetectHandle(isVerticalScreen);
		break;
	}

	case HCCAST_MIRA_GET_MIRROR_ROTATION_INFO: {
		CastMiraGetRotateInfo((hccast_mira_rotation_t *)out);
		break;
	}

	case HCCAST_MIRA_GET_DEVIEW_INFO: {
		hccast_mira_deview_t deviewInfo = {{0, 0, 1920, 1080}, {0, 0, 1920, 1080}, 0};
		if ((g_miraInst.miraProperty.zoomInfo.dstRect.x != 0)
			|| (g_miraInst.miraProperty.zoomInfo.dstRect.y != 0)
			|| (g_miraInst.miraProperty.zoomInfo.dstRect.w != 1920)
			|| (g_miraInst.miraProperty.zoomInfo.dstRect.h != 1080)) {
			deviewInfo.deview_en = 1;
			deviewInfo.src_rect.x = g_miraInst.miraProperty.zoomInfo.srcRect.x;
			deviewInfo.src_rect.y = g_miraInst.miraProperty.zoomInfo.srcRect.x;
			deviewInfo.src_rect.w = g_miraInst.miraProperty.zoomInfo.srcRect.w;
			deviewInfo.src_rect.h = g_miraInst.miraProperty.zoomInfo.srcRect.h;
			deviewInfo.dst_rect.x = g_miraInst.miraProperty.zoomInfo.dstRect.x;
			deviewInfo.dst_rect.y = g_miraInst.miraProperty.zoomInfo.dstRect.y;
			deviewInfo.dst_rect.w = g_miraInst.miraProperty.zoomInfo.dstRect.w;
			deviewInfo.dst_rect.h = g_miraInst.miraProperty.zoomInfo.dstRect.h;
		}

		memcpy(in, &deviewInfo, sizeof(hccast_mira_deview_t));
		break;
	}

	case HCCAST_MIRA_UIBC_ENABLE: {
		hsvc_log(HSVC_LL_NOTICE, "HCCAST_MIRA_UIBC_ENABLE");
		CastMiraEnableUibc();
		break;
	}

	case HCCAST_MIRA_UIBC_DISABLE: {
		hsvc_log(HSVC_LL_NOTICE, "HCCAST_MIRA_UIBC_DISABLE");
		CastMiraDisableUibc();
		break;
	}
	default:
		break;
	}

	return 0;
}

static void CastMiraPropertyNotifyCallback(Consumer *consumer, const Topic *topic, const Request *request)
{
	HsvcPropertyNotifyTopic *notify = (HsvcPropertyNotifyTopic *)request->data;
	(void)consumer;
	(void)topic;

	int16 msgType = notify->msgType;
	if (msgType == HSVC_PROPERTY_MSG_SET_CAST_MIRROR_ROTATE) {
		if (g_miraInst.miraProperty.mirrorRotate != (unsigned int)notify->value) {
			g_miraInst.miraProperty.mirrorRotate = (unsigned int)notify->value;
		}
	} else if (msgType == HSVC_PROPERTY_MSG_SET_CAST_MIRROR_FULL_SCREEN) {
		if (g_miraInst.miraProperty.mirrorFullScreen != (int)notify->value) {
			g_miraInst.miraProperty.mirrorFullScreen = (int)notify->value;
		}
	} else if (msgType == HSVC_PROPERTY_MSG_SET_CAST_MIRROR_AUTO_ROTATE) {
		if (g_miraInst.miraProperty.mirrorAutoRotate != (int)notify->value) {
			g_miraInst.miraProperty.mirrorAutoRotate = (int)notify->value;
		}
	} else if (msgType == HSVC_PROPERTY_MSG_SET_SYSTEM_TV_TYPE) {
		if (g_miraInst.miraProperty.tvType != (int)notify->value) {
			CastMiraSetDefaultResolution();
			g_miraInst.miraProperty.tvType = (int)notify->value;
		}
	}
}

static void CastMiraGetPropertyCallback(const Request *request, const Response *response)
{
	uint16_t msgId = request->msgId;
	if (msgId == HSVC_PROPERTY_MSG_GET_CAST_MIRROR_ROTATE)
		g_miraInst.miraProperty.mirrorRotate = (unsigned int)response->data;
	else if (msgId == HSVC_PROPERTY_MSG_GET_CAST_MIRROR_AUTO_ROTATE)
		g_miraInst.miraProperty.mirrorAutoRotate = (unsigned int)response->data;
	else if (msgId == HSVC_PROPERTY_MSG_GET_CAST_MIRROR_FULL_SCREEN)
		g_miraInst.miraProperty.mirrorFullScreen = (unsigned int)response->data;
	else if (msgId == HSVC_PROPERTY_MSG_GET_SYSTEM_TV_TYPE)
		g_miraInst.miraProperty.tvType = (unsigned int)response->data;
	else if (msgId == HSVC_PROPERTY_MSG_GET_CAST_HID_CTRL_DEVICE)
		g_miraInst.miraProperty.dev = (int)response->data;
	else if (msgId == HSVC_PROPERTY_MSG_GET_CAST_HID_CTRL_CHANNEL)
		g_miraInst.miraProperty.channel = (int)response->data;
}

static int CastMiraInitProperty(void)
{
	if (g_miraInst.propId.serviceId == INVALID_INDEX) {
		g_miraInst.propId = SAMGR_GetIdentity(HSVC_PROPERTY_SERVICE, NULL);
		Topic topic = TOPIC_HSVC_PROPERTY_NOTIFY;
		Consumer c1 = { .identity = INVALID_IDENTITY, .Notify = CastMiraPropertyNotifyCallback };
		SAMGR_SubscribeTopic(&topic, &c1);

		Request request = { 0 };
		request.msgId = HSVC_PROPERTY_MSG_GET_CAST_MIRROR_ROTATE;
		SAMGR_SendRequestSync((const Identity *)&g_miraInst.propId, &request, CastMiraGetPropertyCallback);
		request.msgId = HSVC_PROPERTY_MSG_GET_CAST_MIRROR_AUTO_ROTATE;
		SAMGR_SendRequestSync((const Identity *)&g_miraInst.propId, &request, CastMiraGetPropertyCallback);
		request.msgId = HSVC_PROPERTY_MSG_GET_CAST_MIRROR_FULL_SCREEN;
		SAMGR_SendRequestSync((const Identity *)&g_miraInst.propId, &request, CastMiraGetPropertyCallback);
		request.msgId = HSVC_PROPERTY_MSG_GET_SYSTEM_TV_TYPE;
		SAMGR_SendRequestSync((const Identity *)&g_miraInst.propId, &request, CastMiraGetPropertyCallback);
		request.msgId = HSVC_PROPERTY_MSG_GET_CAST_HID_CTRL_DEVICE;
		SAMGR_SendRequestSync((const Identity *)&g_miraInst.propId, &request, CastMiraGetPropertyCallback);
		request.msgId = HSVC_PROPERTY_MSG_GET_CAST_HID_CTRL_CHANNEL;
		SAMGR_SendRequestSync((const Identity *)&g_miraInst.propId, &request, CastMiraGetPropertyCallback);
	}

	return 0;
}

static void CastMiraNetmgrNotifyCallback(Consumer *consumer, const Topic *topic, const Request *request)
{
	(void)consumer;
	(void)topic;
	HsvcNetMgrNotifyTopic *notify = (HsvcNetMgrNotifyTopic *)request->data;
	int16 msgType = notify->notifyType;
	printf("%s msgType: %d\n", __func__, msgType);

	switch (msgType) {
	case HSVC_NETMGR_NOTIFY_DEVICE_ACTIVATED:
		if (g_miraInst.isWaitStart)
			break;
	case HSVC_NETMGR_NOTIFY_WPAS_STARTED:
		g_miraInst.isWaitStart = false;
#ifdef __linux__
	case HSVC_NETMGR_NOTIFY_AIRP2P_ENTERED:
#endif
	case HSVC_NETMGR_NOTIFY_WIFI_CONNECT_SUCCESS:
	case HSVC_NETMGR_NOTIFY_HOSTAP_ENABLE: {
		pthread_mutex_lock(&g_miraInst.svcMtx);
		if (g_miraInst.isSvcEnable) {
			CastMiraStartService();
		}
		pthread_mutex_unlock(&g_miraInst.svcMtx);
		break;
	}
	case HSVC_NETMGR_NOTIFY_P2P_CONNECTING: {
		hccast_mira_update_p2p_state(HCCAST_MIRA_STATE_CONNECTING);
		if (notify->value)
			g_miraInst.isWaitStart = true;
		g_miraInst.connect = MIRA_STAT_CONNECTING;
		break;
	}
	case HSVC_NETMGR_NOTIFY_P2P_GOT_IP: {
		hccast_mira_set_ipaddr(notify->p2p.ip);
		hccast_mira_update_p2p_state(HCCAST_MIRA_STATE_CONNECT_SUCCESS);
		g_miraInst.connect = MIRA_STAT_CONNECTED;
		break;
	}
	case HSVC_NETMGR_NOTIFY_DEVICE_REMOVED:
	case HSVC_NETMGR_NOTIFY_P2P_CONNECT_FAILED:
	case HSVC_NETMGR_NOTIFY_P2P_DISCONNECTED: {
		hccast_mira_update_p2p_state(HCCAST_MIRA_STATE_DISCONNECT);
		break;
	}
	case HSVC_NETMGR_NOTIFY_WIFI_CONNECT_GET_IP_FAIL:
	case HSVC_NETMGR_NOTIFY_WIFI_CONNECT_PWD_ERROR:
	case HSVC_NETMGR_NOTIFY_WIFI_CONNECT_SSID_NOT_FOUND:
	case HSVC_NETMGR_NOTIFY_WIFI_CONNECT_TIMEOUT:
	case HSVC_NETMGR_NOTIFY_WIFI_DISCONNECTED:
		if (!g_miraInst.connect || g_miraInst.connect == MIRA_STAT_DISCONNECTED)
			g_miraInst.isWaitStart = false;
		break;
	default:
		break;
	}
}

static void CastMiraSubscribeNetmgrNotify(void)
{
	if (g_miraInst.netMgrId.serviceId == INVALID_INDEX) {
		g_miraInst.netMgrId = SAMGR_GetIdentity(HSVC_NETMGR_SERVICE, NULL);
		Topic topic = TOPIC_HSVC_NETMGR_NOTIFY;
		Consumer c1 = { .identity = INVALID_IDENTITY, .Notify = CastMiraNetmgrNotifyCallback };
		SAMGR_SubscribeTopic(&topic, &c1);
	}
}

static void CastMiraGetNetInfoCallback(const Request *request, const Response *response)
{
	(void)request;
	(void)response;
	HsvcNetMgrNetInfo *resp = (HsvcNetMgrNetInfo *)response->data;
	Request req = {0};

	if (resp) {
		Request request = {0};
		if (resp->state != HSVC_NETMGR_STATE_P2PAIRP2P_MODE \
			&& resp->state != HSVC_NETMGR_STATE_AP_MODE \
			&& resp->state != HSVC_NETMGR_STATE_P2P_MODE \
			&& resp->state != HSVC_NETMGR_STATE_STA_CONNECTED \
			&& (resp->state != HSVC_NETMGR_STATE_P2PAP_MODE \
			|| (resp->isP2pOnlySupported > 0 && resp->state == HSVC_NETMGR_STATE_P2PAP_MODE)) \
			&& (resp->state != HSVC_NETMGR_STATE_P2PSTA_CONNECTED \
			|| (resp->isP2pOnlySupported > 0 && resp->state == HSVC_NETMGR_STATE_P2PSTA_CONNECTED)) \
		   ) {
			request.msgId = HSVC_NETMGR_MSG_MIRA_START_SVC;
			SAMGR_SendRequest((const Identity *)&g_miraInst.netMgrId, &request, NULL);
			return;
		}

		pthread_mutex_lock(&g_miraInst.svcMtx);
		if (g_miraInst.isSvcEnable) {
			request.msgId = HSVC_NETMGR_MSG_P2P_ENABLE;
			SAMGR_SendRequest((const Identity *)&g_miraInst.netMgrId, &request, NULL);

			CastMiraSetDefaultResolution();

			hccast_mira_service_start();
		}
		pthread_mutex_unlock(&g_miraInst.svcMtx);
	}
}

static int CastMiraStartService()
{
	Request request = {0};

	CastMiraInitProperty();
	CastMiraSubscribeNetmgrNotify();

	request.msgId = HSVC_NETMGR_MSG_GET_NET_INFO;
	// Sync will cause deadlock, netmgr use HsmLock for P2P Enable.
	SAMGR_SendRequest((const Identity *)&g_miraInst.netMgrId, &request, CastMiraGetNetInfoCallback);

	return 0;
}

static int CastMiraP2pDisableSync(void)
{
	Request request = {
		.msgId = HSVC_NETMGR_MSG_P2P_DISABLE,
	};

	return SAMGR_SendRequestSync((const Identity *)&g_miraInst.netMgrId, &request, NULL);
}

static int CastMiraStopService(void)
{
	int ret = -1;
	Request request = {
		.msgId = HSVC_NETMGR_MSG_P2P_DISABLE,
	};

	int result = SAMGR_SendRequest((const Identity *)&g_miraInst.netMgrId, &request, NULL);

	if (result != EC_SUCCESS) {
		printf("[HSVC_NETMGR_MSG_P2P_DISABLE SendRequest errCode = %d]\r\n", result);
	}

	ret = hccast_mira_service_stop();
	return ret;
}

static void *CastMiraResetService()
{
	Topic topic = TOPIC_HSVC_CAST_MIRA_NOTIFY;
	HsvcCastMiraNotifyTopic notify;
	Request request = { 0 };
	hccast_mira_service_stop();

	request.msgId = HSVC_NETMGR_MSG_P2P_DISABLE;
	SAMGR_SendRequest((const Identity *)&g_miraInst.netMgrId, &request, NULL);

	request.msgId = HSVC_NETMGR_MSG_MIRA_START_SVC; // netmgr reenter p2p
	SAMGR_SendRequest((const Identity *)&g_miraInst.netMgrId, &request, NULL);

	if (!g_miraInst.isWaitStart) {
		request.msgId = HSVC_NETMGR_MSG_GET_NET_INFO;
		// Sync will cause deadlock, netmgr use HsmLock for P2P Enable.
		SAMGR_SendRequest((const Identity *)&g_miraInst.netMgrId, &request, CastMiraGetNetInfoCallback);
	}

	notify.notifyType = HSVC_CAST_MIRA_NOTIFY_MIRA_RESET;
	SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));

	return NULL;
}

static int CastMiraResetThread()
{
	pthread_t tid;
	pthread_attr_t attr;
	pthread_attr_init(&attr);
	pthread_attr_setstacksize(&attr, CAST_MIRA_TASK_STACK_SIZE);
	pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
	pthread_create(&tid, &attr, CastMiraResetService, NULL);
	pthread_attr_destroy(&attr);
	return 0;
}

static void CastMiraCloseSession(int32_t sessionId, void *cookie)
{
	(void)sessionId;
	(void)cookie;
	pthread_mutex_lock(&g_miraInst.svcMtx);
	sem_post(&g_miraInst.stopSem);
	sem_post(&g_miraInst.startSem);
	g_miraInst.isSvcEnable = false;
	g_miraInst.isWaitStart = false;
	CastMiraStopService();
	sem_destroy(&g_miraInst.stopSem);
	sem_destroy(&g_miraInst.startSem);
	CastMiraDeinitBtHidService();
	pthread_mutex_unlock(&g_miraInst.svcMtx);
	CastMiraSubDisplayNotifyTopic(false);
}

static int CastMiraOpenSession(int sessionId)
{
	if (sessionId == INVALID_SESSION_ID)
		return -EINVAL;
		
	CastSetAudDecForce();
	CastGetSndDevsParam(&g_avSndDevs);
	hccast_com_audsink_set(g_avSndDevs);
	sem_init(&g_miraInst.startSem, 0, 0);
	sem_init(&g_miraInst.stopSem, 0, 0);
	CastMiraSubDisplayNotifyTopic(true);

	Binder binder = {
		.OnSessionClosed = CastMiraCloseSession,
		.cookie = NULL,
	};
	SAMGR_AddSessionBinder(sessionId, &binder, "CastMira");
	return 0;
}

static const char *GetName(Service *service)
{
	(void)service;
	return HSVC_CAST_MIRA_SERVICE;
}

static BOOL Initialize(Service *service, Identity identity)
{
	(void)service;
	(void)identity;
	CastMiraInstanceInit();
	hccast_mira_service_init(CastMiraEventProcess);
	return TRUE;
}

static void CastMiraSetMultiDis(HsvcMultiDisSetting *disSet)
{
	hccast_mira_video_config_t video_config;

	if (VIDEO_PBP_OFF == disSet->pbpMode)
		video_config.video_pbp_mode = HCCAST_MIRA_VIDEO_PBP_OFF;
	else if (VIDEO_PBP_2P_ON == disSet->pbpMode)
		video_config.video_pbp_mode = HCCAST_MIRA_VIDEO_PBP_2P_ON;
	else
		video_config.video_pbp_mode = HCCAST_MIRA_VIDEO_PBP_MULTI_SCREEN_ON;

	if (VIDEO_PBP_SCREEN_ALL == disSet->screenMode)
		video_config.video_pbp_screen = HCCAST_MIRA_VIDEO_PBP_SCREEN_ALL;
	else if (VIDEO_PBP_SCREEN_PRIMARY == disSet->screenMode)
		video_config.video_pbp_screen = HCCAST_MIRA_VIDEO_PBP_SCREEN_PRIMARY;
	else
		video_config.video_pbp_screen = HCCAST_MIRA_VIDEO_PBP_SCREEN_SECONDARY;

	video_config.video_dis_type = DIS_TYPE_HD == disSet->disType ?
			HCCAST_MIRA_VIDEO_DIS_TYPE_HD : HCCAST_MIRA_VIDEO_DIS_TYPE_UHD;

	video_config.video_dis_layer = DIS_LAYER_MAIN == disSet->disLayer ?
			HCCAST_MIRA_VIDEO_DIS_LAYER_MAIN : HCCAST_MIRA_VIDEO_DIS_LAYER_AUXP;

	hccast_mira_video_config_set(&video_config);
}

static BOOL MessageHandle(Service *service, Request *msg)
{
	int32_t sessionId = (int32_t)msg->msgValue;
	(void)service;

	switch (msg->msgId) {
	case HSVC_CAST_MIRA_MSG_OPEN_SESSION: {
		GetMultiDisSetting(MULTI_DIS_CAST_WIFI, &g_miraInst.disSetting);
		CastMiraSetMultiDis(&g_miraInst.disSetting);

		int ret = CastMiraOpenSession(sessionId);
		Response response = { .data = (void *)ret, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_CAST_MIRA_MSG_WAIT_START_SVC:
		pthread_mutex_lock(&g_miraInst.svcMtx);
		g_miraInst.isWaitStart = true;
		pthread_mutex_unlock(&g_miraInst.svcMtx);
		break;

	case HSVC_CAST_MIRA_MSG_START_SVC: {
		pthread_mutex_lock(&g_miraInst.svcMtx);
		if (g_miraInst.isSvcEnable == false) {
			g_miraInst.isSvcEnable = true;
			CastMiraStartService();
			CastMiraInitBtHidService();
		}
		pthread_mutex_unlock(&g_miraInst.svcMtx);
		break;
	}

	case HSVC_CAST_MIRA_MSG_STOP_SVC: {
		pthread_mutex_lock(&g_miraInst.svcMtx);
		if (g_miraInst.isSvcEnable) {
			g_miraInst.isSvcEnable = false;
			g_miraInst.isWaitStart = false;
			CastMiraStopService();
		}
		pthread_mutex_unlock(&g_miraInst.svcMtx);
		break;
	}

	case HSVC_CAST_MIRA_MSG_RESET_SVC: {
		pthread_mutex_lock(&g_miraInst.svcMtx);
		CastMiraResetService();
		pthread_mutex_unlock(&g_miraInst.svcMtx);
		break;
	}

	case HSVC_CAST_MIRA_MSG_STOP_PLAYING: {
		//! only async use  hccast_mira_service_disconnect
		//! it callback will be blocked, causing a deadlock;
		CastMiraStopPlayingThread();
		break;
	}

	case HSVC_CAST_MIRA_MSG_TRIGGER_START_PLAY:
		sem_post(&g_miraInst.startSem);
		break;

	case HSVC_CAST_MIRA_MSG_TRIGGER_STOP_PLAY:
		sem_post(&g_miraInst.stopSem);
		break;

	case HSVC_CAST_MIRA_MSG_TAKE_VIDEO:
		hccast_mira_video_take();
		break;

	case HSVC_CAST_MIRA_MSG_UNTAKE_VIDEO:
		hccast_mira_video_untake();
		break;

	case HSVC_CAST_MIRA_MSG_TAKE_AUDIO:
		hccast_mira_audio_take();
		break;

	case HSVC_CAST_MIRA_MSG_UNTAKE_AUDIO:
		hccast_mira_audio_untake();
		break;

	case HSVC_CAST_MIRA_MSG_REQUEST_IDR:
		hccast_mira_idr_request();
		break;

	case HSVC_CAST_MIRA_MSG_IS_SVC_STARTED: {
		Response response = {
			.data = (void *)(uintptr_t)(g_miraInst.hccastSvcStarted ? 1 : 0),
			.len = 0
		};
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
	TaskConfig config = { LEVEL_HIGH, PRI_NORMAL, CAST_MIRA_TASK_STACK_SIZE, 20, SINGLE_TASK };
	(void)service;
	return config;
}

static Service g_castMiraService = { GetName, Initialize, MessageHandle, GetTaskConfig };

static void Init(void)
{
	SAMGR_GetInstance()->RegisterService(&g_castMiraService);
	hsvc_log(HSVC_LL_INFO, "Register CAST Mira Service");
}

SYSEX_SERVICE_INIT(Init);

#if 0
static int MiraStartTest(int argc, char *argv[])
{
	Identity id = SAMGR_GetIdentity(HSVC_CAST_MIRA_SERVICE, NULL);
	Request request = {
		.msgId = HSVC_CAST_MIRA_MSG_START_SVC,
		.len = 0,
		.data = NULL,
	};

	SAMGR_SendRequest((const Identity *)&id, &request, NULL);
	return 0;
}

static int MiraStopTest(int argc, char *argv[])
{
	Identity id = SAMGR_GetIdentity(HSVC_CAST_MIRA_SERVICE, NULL);
	Request request = {
		.msgId = HSVC_CAST_MIRA_MSG_STOP_SVC,
		.len = 0,
		.data = NULL,
	};

	SAMGR_SendRequest((const Identity *)&id, &request, NULL);
	return 0;
}

#include <kernel/lib/console.h>
CONSOLE_CMD(mira, NULL, NULL, CONSOLE_CMD_MODE_SELF, "cast mira entry")
CONSOLE_CMD(start, "mira", MiraStartTest, CONSOLE_CMD_MODE_SELF, "p2p test")
CONSOLE_CMD(stop, "mira", MiraStopTest, CONSOLE_CMD_MODE_SELF, "p2p test")
#endif
