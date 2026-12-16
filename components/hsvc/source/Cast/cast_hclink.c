#include <dirent.h>
#include <errno.h>
#include <sys/stat.h>
#include <stdbool.h>

#include <string.h>
#ifdef __linux__
#include <ctype.h>
#include <upgrade_inner.h>
#else
#include <linux/ctype.h>
#endif
#include <stdint.h>
#include <stdio.h>
#include <pthread.h>
#include <log_inner.h>
#include <semaphore.h>

#include <hsvc_cast_hclink.h>
#include <hsvc_cast_air.h>
#include <hsvc_net_mgr.h>
#include <hsvc_property.h>
#include <hsvc_display_mgr.h>
#include <hsvc_com_inner.h>
#include <hudi/hudi_display.h>
#include <hidalgo/hccast_hid.h>
#include <hsvc_cast_hid.h>
#include <hccast2/hccast_hclink.h>
#include "hsvc_bt.h"
#include "cast_com.h"

#define CAST_HCLINK_TASK_STACK_SIZE                   (0x2000)
#define APKUPGRADE_DOWN_FILE                         "/tmp/hcfota.bin"

/**
 * @brief Starts the Hclinkcast service.
 * @return Returns 0 on success.
 */
static int CastHclinkStartService(void);

/**
 * @brief Stops the Hclinkcast service.
 * @return Returns 0 on success, -1 on failure.
 */
static int CastHclinkStopService(void);
static int CastHclinkResetThread(void);

typedef enum {
	HCLINK_STAT_DISCONNECTED,
	HCLINK_STAT_CONNECTING,
	HCLINK_STAT_CONNECTED,
	HCLINK_STAT_RESET,
} HclinkStat;

typedef enum {
	HCLINK_UPG_STATUS_IDLE,
	HCLINK_UPG_STATUS_DOWNLOAD,
	HCLINK_UPG_STATUS_BURNING,
} HclinkUpgStatus;

typedef struct {
	av_area_t srcRect;
	av_area_t dstRect;
	dis_scale_avtive_mode_e activeMode;
} HclinkZoom;

typedef struct {
	HclinkUpgStatus hclinkUpgStatus;
	bool mmzMemUsed;
	char *upgradeBuf;
	int upgradeBufSize;
	int64_t msecBackup;
	HsvcCastHclinkApkUpgSaveType saveType;
} HclinkUpgProperty;

typedef struct {
	HsvcPropertyCastMirrorRotate mirrorRotate;
	int mirrorFullScreen;
	int mirrorAutoRotate;
	unsigned char productId[16];
	unsigned int firmwareVer;
	HsvcDisplayMgrFlipParam flipParam;
	HsvcZoomInfo zoomInfo;
} HclinkProperty;

typedef struct {
	int32_t sessionId;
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
	pthread_t stopPlayTid;
	uint8_t connect;
	bool isSvcEnable;
	bool isWaitStart;
	bool closeSession;
	bool hclinkPlaying;
	bool testMode;
	int hclinkFullScreen;
	char apkPackageUrl[256];
	HclinkZoom zoomInfo;
	HclinkProperty hclinkProperty;
	hccast_hclink_param_t hclinkParam;
	HsvcMultiDisSetting disSetting;
	HsvcCastHclinkSetArgsReq hclinkArgs;
	HclinkUpgProperty hclinkUpgPropety;
	HsvcCastHidSetVideoInfoReq lastVideoInfo;
} HclinkInstance;

HclinkInstance g_hclinkInst = {0};
static int g_avSndDevs = AUDSINK_SND_DEVBIT_I2SO;

static void CastHclinkPublishNotify(HsvcCastHclinkNotifyTopic *notify, size_t len)
{
	if (notify == NULL) {
		return;
	}

	notify->sessionId = g_hclinkInst.sessionId;
	Topic topic = TOPIC_HSVC_CAST_HCLINK_NOTIFY;
	SAMGR_Publish(&topic, (uint8_t *)notify, len);
}

static int CastHclinkInstanceInit(void)
{
	memset(&g_hclinkInst, 0, sizeof(HclinkInstance));
	pthread_mutex_init(&g_hclinkInst.instMtx, NULL);
	pthread_mutex_init(&g_hclinkInst.svcMtx, NULL);
	sem_init(&g_hclinkInst.stopSem, 0, 0);
	sem_init(&g_hclinkInst.startSem, 0, 0);
	g_hclinkInst.sessionId = INVALID_SESSION_ID;
	g_hclinkInst.netMgrId.serviceId = INVALID_INDEX;
	g_hclinkInst.airId.serviceId = INVALID_INDEX;
	g_hclinkInst.propId.serviceId = INVALID_INDEX;
	g_hclinkInst.displayId.serviceId = INVALID_INDEX;
	g_hclinkInst.btId.serviceId = INVALID_INDEX;
	g_hclinkInst.castHidId.serviceId = INVALID_INDEX;
	g_hclinkInst.connect = HCLINK_STAT_DISCONNECTED;
	g_hclinkInst.isSvcEnable = false;
	return 0;
}

static void CastHclinkSetArgs(const HsvcCastHclinkSetArgsReq *req)
{
	if (req) {
		strncpy(g_hclinkInst.hclinkArgs.upgConfigUrl, req->upgConfigUrl, sizeof(g_hclinkInst.hclinkArgs.upgConfigUrl));
		strncpy(g_hclinkInst.hclinkArgs.productId, req->productId, sizeof(g_hclinkInst.hclinkArgs.productId));
		g_hclinkInst.hclinkArgs.firmwareVer = req->firmwareVer;
		printf("hclink config url: %s\n", g_hclinkInst.hclinkArgs.upgConfigUrl);
	}
}

static int64_t CastHclinkGetTimeMsec(void)
{
	struct timeval tv;
	gettimeofday(&tv, NULL);
	return (int64_t)tv.tv_sec * 1000 + tv.tv_usec / 1000;
}

extern void *mmz_malloc(int id, size_t size);
extern void mmz_free(int id, void *ptr);
static void CastHclinkUgpFree(void)
{
#ifdef __HCRTOS__
	if (g_hclinkInst.hclinkUpgPropety.mmzMemUsed) {
		mmz_free(0, g_hclinkInst.hclinkUpgPropety.upgradeBuf);
	} else {
		free(g_hclinkInst.hclinkUpgPropety.upgradeBuf);
	}
#else
    UpgradeBufferFree(g_hclinkInst.hclinkUpgPropety.upgradeBuf);
#endif
	g_hclinkInst.hclinkUpgPropety.mmzMemUsed = false;
	g_hclinkInst.hclinkUpgPropety.upgradeBuf = NULL;
	g_hclinkInst.hclinkUpgPropety.hclinkUpgStatus = HCLINK_UPG_STATUS_IDLE;
}

static void *CastHclinkUpgAlloc(uint32_t size)
{
	void *ptr = NULL;
	g_hclinkInst.hclinkUpgPropety.mmzMemUsed = false;
#ifdef __HCRTOS__
	ptr = (void*)malloc(size);
	if (!ptr) {
		ptr = (void*)mmz_malloc(0, size);
		g_hclinkInst.hclinkUpgPropety.mmzMemUsed = true;
	}
#else
	ptr = UpgradeBufferAlloc(size);
#endif
	g_hclinkInst.hclinkUpgPropety.upgradeBufSize = size;
    return ptr;
}

static void CastHclinkSetRotateInfo(void)
{
	hccast_hclink_param_t hclinkParam = {0};

	if (g_hclinkInst.hclinkProperty.mirrorRotate == HSVC_PROPERTY_CAST_MIRROR_ROTATE_0)
		hclinkParam.screen_rotate = HCCAST_HCLINK_SCREEN_ROTATE_0;
	else if (g_hclinkInst.hclinkProperty.mirrorRotate == HSVC_PROPERTY_CAST_MIRROR_ROTATE_90)
		hclinkParam.screen_rotate = HCCAST_HCLINK_SCREEN_ROTATE_90;
	else if (g_hclinkInst.hclinkProperty.mirrorRotate == HSVC_PROPERTY_CAST_MIRROR_ROTATE_180)
		hclinkParam.screen_rotate = HCCAST_HCLINK_SCREEN_ROTATE_180;
	else if (g_hclinkInst.hclinkProperty.mirrorRotate == HSVC_PROPERTY_CAST_MIRROR_ROTATE_270)
		hclinkParam.screen_rotate = HCCAST_HCLINK_SCREEN_ROTATE_270;

	hclinkParam.screen_rotate_auto = g_hclinkInst.hclinkProperty.mirrorAutoRotate;
	hclinkParam.full_screen_en = g_hclinkInst.hclinkProperty.mirrorFullScreen;
	hccast_hclink_param_set(&hclinkParam);
}

static void CastHclinkSetDisZoom(HclinkZoom *zoom)
{
	hudi_handle disHdl = NULL;

	if (hudi_display_open(&disHdl) == 0) {
		dis_zoom_t disZoom;
		disZoom.distype = g_hclinkInst.disSetting.disType;
		disZoom.layer = g_hclinkInst.disSetting.disLayer;
		disZoom.active_mode = zoom->activeMode;
		memcpy(&disZoom.src_area, &zoom->srcRect, sizeof(dis_area_t));
		memcpy(&disZoom.dst_area, &zoom->dstRect, sizeof(dis_area_t));

		int zoomx = g_hclinkInst.hclinkProperty.zoomInfo.dstRect.x;
		int zoomy = g_hclinkInst.hclinkProperty.zoomInfo.dstRect.y;
		int zoomw = g_hclinkInst.hclinkProperty.zoomInfo.dstRect.w;
		int zoomh = g_hclinkInst.hclinkProperty.zoomInfo.dstRect.h;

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
		memcpy(&g_hclinkInst.zoomInfo, zoom, sizeof(HclinkZoom));
	}
}

static void CastHclinkSetAspectMode(dis_tv_mode_e ratio, dis_mode_e disMode, dis_scale_avtive_mode_e activeMode)
{
	hudi_handle disHdl = NULL;

	if (hudi_display_open(&disHdl) == 0) {
		dis_aspect_mode_t aspect = {0};
		aspect.distype = g_hclinkInst.disSetting.disType;
		aspect.layer = g_hclinkInst.disSetting.disLayer;
		aspect.tv_mode = ratio;
		aspect.dis_mode = disMode;
		aspect.active_mode = activeMode;
		hudi_display_aspect_set(disHdl, &aspect);
		hudi_display_close(disHdl);
	}
}

static int CastHclinkGetScreenInfo(dis_area_t *screenRect)
{
	Handler handle;

	if (hudi_display_open(&handle) == 0) {
		hudi_display_screen_info_get(handle, g_hclinkInst.disSetting.disType, screenRect);
		hudi_display_close(handle);
	}

	return 0;
}

static void CastHclinkGetSystemFlipInfoCallback(const Request *request, const Response *response)
{
	(void)request;
	if (response->data == NULL)
		return;
	memcpy(&g_hclinkInst.hclinkProperty.flipParam, response->data, sizeof(HsvcDisplayMgrFlipParam));
}

static void CastHclinkGetSystemFlipInfo(void)
{
	if (g_hclinkInst.displayId.serviceId == INVALID_INDEX) {
		g_hclinkInst.displayId = SAMGR_GetIdentity(HSVC_DISPLAYMGR_SERVICE, NULL);
	}

	if (g_hclinkInst.displayId.serviceId != INVALID_SESSION_ID) {
		Request request = {0};
		request.msgId = HSVC_DISPLAYMGR_MSG_GET_FLIP_PARAM;
		if (DIS_TYPE_HD == g_hclinkInst.disSetting.disType)
			request.data = (void*)HSVC_DIS_TYPE_HD;
		else
			request.data = (void*)HSVC_DIS_TYPE_UHD;
		SAMGR_SendRequestSync((const Identity *)&g_hclinkInst.displayId, &request, CastHclinkGetSystemFlipInfoCallback);
	}
}

static void CastHclinkDisplayNotifyCallback(Consumer *consumer, const Topic *topic, const Request *request)
{
	(void)consumer;
	(void)topic;
	HsvcDisplayMgrNotifyTopic *notify = (HsvcDisplayMgrNotifyTopic *)request->data;

	switch (notify->msgType) {
	case HSVC_DISPLAYMGR_NOTIFY_SET_FLIP_PARAM: {
		if (DIS_TYPE_HD == g_hclinkInst.disSetting.disType)
			memcpy(&g_hclinkInst.hclinkProperty.flipParam, &notify->flipInfo.params[0], sizeof(HsvcDisplayMgrFlipParam));
		else
			memcpy(&g_hclinkInst.hclinkProperty.flipParam, &notify->flipInfo.params[1], sizeof(HsvcDisplayMgrFlipParam));

		break;
	}

	case HSVC_DISPLAYMGR_MSG_SET_SYSTEM_ZOOM: {
		memcpy(&g_hclinkInst.hclinkProperty.zoomInfo, &notify->zoomInfo, sizeof(HsvcZoomInfo));
		if (DIS_LAYER_AUXP == g_hclinkInst.disSetting.disLayer) {
			//Set the fixed output zoom for auxp layer.
			HsvcPropertyDisArea area;
			if (!GetAuxLayerZoomScreen(g_hclinkInst.disSetting.disType, &area)) {
				g_hclinkInst.hclinkProperty.zoomInfo.dstRect.x = area.x;
				g_hclinkInst.hclinkProperty.zoomInfo.dstRect.y = area.y;
				g_hclinkInst.hclinkProperty.zoomInfo.dstRect.w = area.w;
				g_hclinkInst.hclinkProperty.zoomInfo.dstRect.h = area.h;
			}
		}

		if (g_hclinkInst.hclinkPlaying) {
			g_hclinkInst.zoomInfo.activeMode = DIS_SCALE_ACTIVE_IMMEDIATELY;
			CastHclinkSetDisZoom(&g_hclinkInst.zoomInfo);
		}

		break;
	}

	default:
		break;
	}
}

static void CastHclinkSubDisplayNotifyTopic(bool subscribe)
{
	Topic topic = TOPIC_HSVC_DISPLAY_NOTIFY;
	Consumer c1 = { .identity = INVALID_IDENTITY, .Notify = CastHclinkDisplayNotifyCallback };
	if (subscribe)
		SAMGR_SubscribeTopic(&topic, &c1);
	else
		SAMGR_UnsubscribeTopic(&topic, &c1);
}

static void CastHclinkGetDisplayZoomInfoCallback(const Request *request, const Response *response)
{
	(void)request;
	if (response->data == NULL)
		return;
	memcpy(&g_hclinkInst.hclinkProperty.zoomInfo, response->data, sizeof(HsvcZoomInfo));

	if (DIS_LAYER_AUXP == g_hclinkInst.disSetting.disLayer) {
		//Set the fixed output zoom for auxp layer.
		HsvcPropertyDisArea area;
		if (!GetAuxLayerZoomScreen(g_hclinkInst.disSetting.disType, &area)) {
			g_hclinkInst.hclinkProperty.zoomInfo.dstRect.x = area.x;
			g_hclinkInst.hclinkProperty.zoomInfo.dstRect.y = area.y;
			g_hclinkInst.hclinkProperty.zoomInfo.dstRect.w = area.w;
			g_hclinkInst.hclinkProperty.zoomInfo.dstRect.h = area.h;
		}
	}
}

static void CastHclinkGetDisplayZoomInfo(void)
{
	if (g_hclinkInst.displayId.serviceId == INVALID_INDEX) {
		g_hclinkInst.displayId = SAMGR_GetIdentity(HSVC_DISPLAYMGR_SERVICE, NULL);
	}

	if (g_hclinkInst.displayId.serviceId != INVALID_SESSION_ID) {
		Request request = {0};
		request.msgId = HSVC_DISPLAYMGR_MSG_GET_SYSTEM_ZOOM;
		SAMGR_SendRequestSync((const Identity *)&g_hclinkInst.displayId, &request, CastHclinkGetDisplayZoomInfoCallback);
	}
}

static int CastHclinkConvertHclinkRotateTypeToDrv(hccast_hclink_rotate_e hclinkrotateType)
{
	const int rotateTypeToDrvMap[] = {
		[HCCAST_HCLINK_SCREEN_ROTATE_0] = ROTATE_TYPE_0,
		[HCCAST_HCLINK_SCREEN_ROTATE_90] = ROTATE_TYPE_90,
		[HCCAST_HCLINK_SCREEN_ROTATE_180] = ROTATE_TYPE_180,
		[HCCAST_HCLINK_SCREEN_ROTATE_270] = ROTATE_TYPE_270,
	};
	return hclinkrotateType <= HCCAST_HCLINK_SCREEN_ROTATE_270 ? rotateTypeToDrvMap[hclinkrotateType] : ROTATE_TYPE_0;
}

static int CastHclinkConvertDrvRotateTypeToHclink(rotate_type_e rotateType)
{
	const int drvRotateTypeToHclinkMap[] = {
		[ROTATE_TYPE_0] = HCCAST_HCLINK_SCREEN_ROTATE_0,
		[ROTATE_TYPE_90] = HCCAST_HCLINK_SCREEN_ROTATE_90,
		[ROTATE_TYPE_180] = HCCAST_HCLINK_SCREEN_ROTATE_180,
		[ROTATE_TYPE_270] = HCCAST_HCLINK_SCREEN_ROTATE_270,
	};
	return rotateType <= ROTATE_TYPE_270 ? drvRotateTypeToHclinkMap[rotateType] : HCCAST_HCLINK_SCREEN_ROTATE_0;
}

static int CastHclinkConvertSetingRotateTypeToDrv(HsvcPropertyCastMirrorRotate setingRotateType)
{
	const int rotateTypeToDrvMap[] = {
		[HSVC_PROPERTY_CAST_MIRROR_ROTATE_0] = ROTATE_TYPE_0,
		[HSVC_PROPERTY_CAST_MIRROR_ROTATE_90] = ROTATE_TYPE_90,
		[HSVC_PROPERTY_CAST_MIRROR_ROTATE_180] = ROTATE_TYPE_180,
		[HSVC_PROPERTY_CAST_MIRROR_ROTATE_270] = ROTATE_TYPE_270,
	};
	return setingRotateType <= HSVC_PROPERTY_CAST_MIRROR_ROTATE_270 ? rotateTypeToDrvMap[setingRotateType] : ROTATE_TYPE_0;
}

static int CastHclinkConvertDrvFliptypeToHclink(mirror_type_e mirrorType)
{
	const int drvFlipTypeToHclinkMap[] = {
		[MIRROR_TYPE_NONE] = HCCAST_HCLINK_SCREEN_FLIP_NONE,
		[MIRROR_TYPE_LEFTRIGHT] = HCCAST_HCLINK_SCREEN_FLIP_LEFTRIGHT,
		[MIRROR_TYPE_UPDOWN] = HCCAST_HCLINK_SCREEN_FLIP_UPDOWN,
	};
	return mirrorType <= MIRROR_TYPE_UPDOWN ? drvFlipTypeToHclinkMap[mirrorType] : HCCAST_HCLINK_SCREEN_FLIP_NONE;
}

static int CastHclinkGetRotateInfo(hccast_hclink_screen_mode_t *screenMode, hccast_hclink_rotate_info_t *rotateInfo)
{
	rotate_type_e finalRotateAngle = ROTATE_TYPE_0;
	rotate_type_e setingAngle = ROTATE_TYPE_0;
	hccast_hclink_param_t hclinkParam;
	int sysFlipRotate = g_hclinkInst.hclinkProperty.flipParam.disRotateMode;
	int sysFlipMirror = g_hclinkInst.hclinkProperty.flipParam.horizontalMirror;

	if (!screenMode || !rotateInfo) {
		return -1;
	}

	memcpy(&hclinkParam, &g_hclinkInst.hclinkParam, sizeof(hccast_hclink_param_t));

	if (!hclinkParam.screen_rotate) {
		finalRotateAngle = sysFlipRotate % 4;
	} else {
		if ((hclinkParam.screen_rotate == HCCAST_HCLINK_SCREEN_ROTATE_90 \
			|| hclinkParam.screen_rotate == HCCAST_HCLINK_SCREEN_ROTATE_270) \
			&& hclinkParam.screen_rotate_auto && screenMode->mode) {
			finalRotateAngle = sysFlipRotate % 4;
		} else {
			setingAngle = CastHclinkConvertHclinkRotateTypeToDrv(hclinkParam.screen_rotate);
			finalRotateAngle = (sysFlipRotate + setingAngle) % 4;
		}
	}

	rotateInfo->rotate_angle = CastHclinkConvertDrvRotateTypeToHclink(finalRotateAngle);
	rotateInfo->flip_mode = CastHclinkConvertDrvFliptypeToHclink(sysFlipMirror);

	return 0;
}

static int CastHclinkSetDisAspectMode(hccast_hclink_screen_mode_t *screenMode)
{	
	rotate_type_e setingAngle = ROTATE_TYPE_0;
	rotate_type_e displayRotate = ROTATE_TYPE_0;
	int expectDisMode = DIS_PILLBOX;
	hccast_hclink_param_t hclinkParam;
	HclinkZoom Zoom = {{0, 0, 1920, 1080}, {0, 0, 1920, 1080}, DIS_SCALE_ACTIVE_IMMEDIATELY};
	int sysFlipRotate = g_hclinkInst.hclinkProperty.flipParam.disRotateMode;
	int sysFlipMirror = g_hclinkInst.hclinkProperty.flipParam.horizontalMirror;
	float ratio;
	int fullScreen = 0;
	dis_area_t screenRect;
	int scrWidth;
	int scrHeight;
	float ratioPic = 0.0;
	float ratioScr = 0.0;
	int activeMode = DIS_SCALE_ACTIVE_NEXTFRAME;
	int disMode;

	if (!screenMode ) {
		return -1;
	}

	CastHclinkGetScreenInfo(&screenRect);
	if (screenRect.w >= screenRect.h) {
		ratioScr = (float)screenRect.w / screenRect.h;
		scrHeight = screenRect.h;
		scrWidth = screenRect.w;
	} else {
		ratioScr = (float)screenRect.h / screenRect.w;
		scrWidth = screenRect.h;
		scrHeight = screenRect.w;
	}

    if (screenMode->mode) {
        ratioPic = (float)screenMode->screen_width / screenMode->screen_height;
    } else {
        ratioPic = (float)screenMode->screen_height / screenMode->screen_width;
    }

    printf("screen w: %d, h: %d, radio: %f %f\n", screenRect.w, screenRect.h, ratioScr, ratioPic);

	memcpy(&hclinkParam, &g_hclinkInst.hclinkParam, sizeof(hccast_hclink_param_t));
	setingAngle = CastHclinkConvertHclinkRotateTypeToDrv(hclinkParam.screen_rotate);

	if (!screenMode->mode) {
		ratio = (float)screenMode->screen_height / (float)screenMode->screen_width;
		if ((setingAngle == ROTATE_TYPE_270) || (setingAngle == ROTATE_TYPE_90)) {
			if (ratio > 1.8) {
				if (sysFlipRotate == ROTATE_TYPE_0 || sysFlipRotate == ROTATE_TYPE_180) {
					Zoom.srcRect.h = (screenMode->screen_width * 1920) / screenMode->screen_height;
					Zoom.srcRect.y = (1080 - Zoom.srcRect.h) / 2;
				} else {
					int tmp_h = (screenMode->screen_width * 1920) / screenMode->screen_height;
					Zoom.srcRect.w = tmp_h * 1920 / 1080;
					Zoom.srcRect.x = (1920 - Zoom.srcRect.w) / 2;
					Zoom.srcRect.h = 1080;
					Zoom.srcRect.y = 0;
				}
			} else {
				if (sysFlipRotate == ROTATE_TYPE_0 || sysFlipRotate == ROTATE_TYPE_180) {
					Zoom.srcRect.w = (screenMode->screen_height * 1080) / screenMode->screen_width;
					Zoom.srcRect.x = (1920 - Zoom.srcRect.w) / 2;
				} else {
					int tmp_w = (screenMode->screen_height * 1080) / screenMode->screen_width;
					Zoom.srcRect.h = tmp_w * 1080 / 1920;
					Zoom.srcRect.y = (1080 - Zoom.srcRect.h) / 2;
					Zoom.srcRect.w = 1920;
					Zoom.srcRect.x = 0;
				}
			}

			if (hclinkParam.full_screen_en) {
				fullScreen = 1;
			} else {
				fullScreen = 0;

				if (ratioScr >= ratioPic) {
					if (sysFlipRotate == ROTATE_TYPE_0 || sysFlipRotate == ROTATE_TYPE_180) {
						Zoom.dstRect.w = ratioPic * 1920 / ratioScr;
						Zoom.dstRect.x = (1920 - Zoom.dstRect.w) / 2;
					} else { 
						Zoom.dstRect.h = ratioPic * 1080 / ratioScr;
						Zoom.dstRect.y = (1080 - Zoom.dstRect.h) / 2;
					}
				} else {
					if (sysFlipRotate == ROTATE_TYPE_0 || sysFlipRotate == ROTATE_TYPE_180) {
						Zoom.dstRect.h = ratioScr * 1080 / ratioPic;
						Zoom.dstRect.y = (1080 - Zoom.dstRect.h)/2;
					} else {
						Zoom.dstRect.w = ratioScr * 1920 / ratioPic;
						Zoom.dstRect.x = (1920 - Zoom.dstRect.w) / 2;
					}
				}
			}

			disMode = DIS_NORMAL_SCALE;
		} else {
			if (ratio < 1.8) {
				if (sysFlipRotate == ROTATE_TYPE_0 || sysFlipRotate == ROTATE_TYPE_180) {
					Zoom.srcRect.h = (screenMode->screen_height * 1080 * 1080) / 1920 / screenMode->screen_width;
					Zoom.srcRect.y = (1080 - Zoom.srcRect.h) / 2;

					Zoom.dstRect.w = screenMode->screen_width * scrHeight / screenMode->screen_height * 1920 / scrWidth;
					Zoom.dstRect.x = (1920 - Zoom.dstRect.w) / 2;
				} else {
					int tmp_h = (screenMode->screen_height * 1080 * 1080) / 1920 / screenMode->screen_width;
					Zoom.srcRect.w = tmp_h * 1920 / 1080;
					Zoom.srcRect.x = (1920 - Zoom.srcRect.w) / 2;
					Zoom.srcRect.h = 1080;
					Zoom.srcRect.y = 0;

					Zoom.dstRect.h = screenMode->screen_width * scrHeight / screenMode->screen_height * 1920 / scrWidth * 1080 / 1920;
					Zoom.dstRect.y = (1080 - Zoom.dstRect.h) / 2;
				}

				disMode = DIS_NORMAL_SCALE;
			} else {
				disMode = DIS_PILLBOX;
			}

			fullScreen = 0;
		}
	} else if (screenMode->mode) {
		ratio = (float)screenMode->screen_width / (float)screenMode->screen_height;
		if ((setingAngle == ROTATE_TYPE_180) || (setingAngle == ROTATE_TYPE_0) || hclinkParam.screen_rotate_auto) {
			if (ratio > 1.8) {
				if (sysFlipRotate == ROTATE_TYPE_0 || sysFlipRotate == ROTATE_TYPE_180) {
					Zoom.srcRect.h = (screenMode->screen_height * 1920) / screenMode->screen_width;
					Zoom.srcRect.y = (1080 - Zoom.srcRect.h) / 2;
				} else {
					int tmp_h = (screenMode->screen_height * 1920) / screenMode->screen_width;
					Zoom.srcRect.w = tmp_h * 1920 / 1080; //when lcd is vscreen, height is trans to width.
					Zoom.srcRect.x = (1920 - Zoom.srcRect.w) / 2;
					Zoom.srcRect.h = 1080;
					Zoom.srcRect.y = 0;
				}
			} else {
				if (sysFlipRotate == ROTATE_TYPE_0 || sysFlipRotate == ROTATE_TYPE_180) {
					Zoom.srcRect.w = (screenMode->screen_width * 1080) / screenMode->screen_height;
					Zoom.srcRect.x = (1920 - Zoom.srcRect.w) / 2;
				} else {
					int tmp_w = (screenMode->screen_width * 1080) / screenMode->screen_height;
					Zoom.srcRect.h = tmp_w * 1080 / 1920; //when lcd is vscreen, height is trans to width.
					Zoom.srcRect.y = (1080 - Zoom.srcRect.h) / 2;
					Zoom.srcRect.w = 1920;
					Zoom.srcRect.x = 0;
				}
			}

			if (hclinkParam.full_screen_en) {
				fullScreen = 1;
			} else {
				fullScreen = 0;

				if (ratioScr >= ratioPic) {
					if (sysFlipRotate == ROTATE_TYPE_0 || sysFlipRotate == ROTATE_TYPE_180) {
						Zoom.dstRect.w = ratioPic * 1920 / ratioScr;
						Zoom.dstRect.x = (1920 - Zoom.dstRect.w) / 2;
					} else { 
						Zoom.dstRect.h = ratioPic * 1080 / ratioScr;
						Zoom.dstRect.y = (1080 - Zoom.dstRect.h) / 2;
					}
				} else {
					if (sysFlipRotate == ROTATE_TYPE_0 || sysFlipRotate == ROTATE_TYPE_180) {
						Zoom.dstRect.h = ratioScr * 1080 / ratioPic;
						Zoom.dstRect.y = (1080 - Zoom.dstRect.h)/2;
					} else {
						Zoom.dstRect.w = ratioScr * 1920 / ratioPic;
						Zoom.dstRect.x = (1920 - Zoom.dstRect.w) / 2;
					}
				}
			}
	
			disMode = DIS_NORMAL_SCALE;
		} else {
			disMode = DIS_PILLBOX;
			fullScreen = 0;
		}
	}

	if (g_hclinkInst.hclinkParam.full_screen_en != g_hclinkInst.hclinkFullScreen) {
		activeMode = DIS_SCALE_ACTIVE_IMMEDIATELY;
	}

	g_hclinkInst.hclinkFullScreen = g_hclinkInst.hclinkParam.full_screen_en;
	CastHclinkSetAspectMode(DIS_TV_16_9, disMode, activeMode);
	Zoom.activeMode = activeMode;
	CastHclinkSetDisZoom(&Zoom);

	if (!hclinkParam.screen_rotate) {
		displayRotate = (sysFlipRotate) % 4;
	} else {
		if (hclinkParam.screen_rotate_auto && screenMode->mode) {
			displayRotate = sysFlipRotate % 4;
		} else {
			displayRotate = (sysFlipRotate + setingAngle) % 4;
		}
	}

#ifdef CONFIG_HSVC_CAST_HID
	if (!screenMode->screen_width || !screenMode->screen_height)
		return -1;

	Request request = {0};
	HsvcCastHidSetVideoInfoReq *req = {0};
	req = (HsvcCastHidSetVideoInfoReq *)calloc(1, sizeof(*req));
	if (!req)
		return -1;

	req->width = screenMode->screen_width;
	req->height = screenMode->screen_height;
	req->castType = HCCAST_HID_SERV_MIRA2;
	req->rotate = displayRotate;
	req->flip = sysFlipMirror;
	req->fullScreen = fullScreen ? 1 : 0;

	if (!memcmp(req, &g_hclinkInst.lastVideoInfo, sizeof(HsvcCastHidSetVideoInfoReq))) {
		free(req);
		return 0;
	}
	memcpy(&g_hclinkInst.lastVideoInfo, req, sizeof(HsvcCastHidSetVideoInfoReq));

	if (g_hclinkInst.btId.serviceId != INVALID_INDEX) {
		request.msgId = HSVC_CAST_HID_MSG_SET_VIDEO_INFO;
		request.data = (void *)req;
		request.len = sizeof(*req);
		SAMGR_SendRequest((const Identity*)&g_hclinkInst.castHidId, &request, NULL);
	}
#endif

	return 0;
}

static int CastHclinkGetDeviewInfo(hccast_hclink_deview_t *deviewInfo, hccast_hclink_screen_mode_t *screenMode)
{
	rotate_type_e setingAngle = ROTATE_TYPE_0;
	hccast_hclink_param_t hclinkParam;
	int sysFlipRotate = g_hclinkInst.hclinkProperty.flipParam.disRotateMode;
	float ratio;
	dis_area_t screenRect;
	int scrWidth;
	int scrHeight;
	float ratioPic = 0.0;
	float ratioScr = 0.0;

	if (!screenMode || !deviewInfo) {
		return -1;
	}

	CastHclinkGetScreenInfo(&screenRect);
	if (screenRect.w >= screenRect.h) {
		ratioScr = (float)screenRect.w / screenRect.h;
		scrHeight = screenRect.h;
		scrWidth = screenRect.w;
	} else {
		ratioScr = (float)screenRect.h / screenRect.w;
		scrWidth = screenRect.h;
		scrHeight = screenRect.w;
	}

    if (screenMode->mode) {
        ratioPic = (float)screenMode->screen_width / screenMode->screen_height;
    } else {
        ratioPic = (float)screenMode->screen_height / screenMode->screen_width;
    }

	memcpy(&hclinkParam, &g_hclinkInst.hclinkParam, sizeof(hccast_hclink_param_t));
	setingAngle = CastHclinkConvertHclinkRotateTypeToDrv(hclinkParam.screen_rotate);

	if (!screenMode->mode) {
		ratio = (float)screenMode->screen_height / (float)screenMode->screen_width;
		if ((setingAngle == ROTATE_TYPE_270) || (setingAngle == ROTATE_TYPE_90)) {
			if (ratio > 1.8) {
				if (sysFlipRotate == ROTATE_TYPE_0 || sysFlipRotate == ROTATE_TYPE_180) {
					deviewInfo->src_rect.h = (screenMode->screen_width * 1920) / screenMode->screen_height;
					deviewInfo->src_rect.y = (1080 - deviewInfo->src_rect.h) / 2;
				} else {
					int tmp_h = (screenMode->screen_width * 1920) / screenMode->screen_height;
					deviewInfo->src_rect.w = tmp_h * 1920 / 1080;
					deviewInfo->src_rect.x = (1920 - deviewInfo->src_rect.w) / 2;
					deviewInfo->src_rect.h = 1080;
					deviewInfo->src_rect.y = 0;
				}
			} else {
				if (sysFlipRotate == ROTATE_TYPE_0 || sysFlipRotate == ROTATE_TYPE_180) {
					deviewInfo->src_rect.w = (screenMode->screen_height * 1080) / screenMode->screen_width;
					deviewInfo->src_rect.x = (1920 - deviewInfo->src_rect.w) / 2;
				} else {
					int tmp_w = (screenMode->screen_height * 1080) / screenMode->screen_width;
					deviewInfo->src_rect.h = tmp_w * 1080 / 1920;
					deviewInfo->src_rect.y = (1080 - deviewInfo->src_rect.h) / 2;
					deviewInfo->src_rect.w = 1920;
					deviewInfo->src_rect.x = 0;
				}
			}

			if (hclinkParam.full_screen_en) {
				deviewInfo->dst_rect.x = 0;
				deviewInfo->dst_rect.y = 0;
				deviewInfo->dst_rect.w = 1920;
				deviewInfo->dst_rect.h = 1080;
			} else {
				if (ratioScr >= ratioPic) {
					if (sysFlipRotate == ROTATE_TYPE_0 || sysFlipRotate == ROTATE_TYPE_180) {
						deviewInfo->dst_rect.w = ratioPic * 1920 / ratioScr;
						deviewInfo->dst_rect.x = (1920 - deviewInfo->dst_rect.w) / 2;
					} else {
						deviewInfo->dst_rect.h = ratioPic * 1080 / ratioScr;
						deviewInfo->dst_rect.y = (1080 - deviewInfo->dst_rect.h) / 2;
					}
				} else {
					if (sysFlipRotate == ROTATE_TYPE_0 || sysFlipRotate == ROTATE_TYPE_180) {
						deviewInfo->dst_rect.h = ratioScr * 1080 / ratioPic;
						deviewInfo->dst_rect.y = (1080 - deviewInfo->dst_rect.h)/2;
					} else {
						deviewInfo->dst_rect.w = ratioScr * 1920 / ratioPic;
						deviewInfo->dst_rect.x = (1920 - deviewInfo->dst_rect.w) / 2;
					}
				}
			}
		} else {
			if (ratio < 1.8) {
				if (sysFlipRotate == ROTATE_TYPE_0 || sysFlipRotate == ROTATE_TYPE_180) {
					deviewInfo->src_rect.w = (screenMode->screen_height * 1080 * 1080) / 1920 / screenMode->screen_width;
					deviewInfo->src_rect.x = (1920 - deviewInfo->src_rect.w) / 2;
					deviewInfo->dst_rect.w = screenMode->screen_width * scrHeight / screenMode->screen_height * 1920 / scrWidth;
					deviewInfo->dst_rect.x = (1920 - deviewInfo->dst_rect.w) / 2;
				} else {
					int tmp_h = (screenMode->screen_height * 1080 * 1080) / 1920 / screenMode->screen_width;
					deviewInfo->src_rect.w = tmp_h * 1920 / 1080;
					deviewInfo->src_rect.x = (1920 - deviewInfo->src_rect.w) / 2;
					deviewInfo->src_rect.h = 1080;
					deviewInfo->src_rect.y = 0;
					deviewInfo->dst_rect.h = screenMode->screen_width * scrHeight / screenMode->screen_height * 1920 / scrWidth * 1080 / 1920;
					deviewInfo->dst_rect.y = (1080 - deviewInfo->dst_rect.h) / 2;
				}
			}
		}
	} else if (screenMode->mode) {
		ratio = (float)screenMode->screen_width / (float)screenMode->screen_height;
		if ((setingAngle == ROTATE_TYPE_180) || (setingAngle == ROTATE_TYPE_0) || hclinkParam.screen_rotate_auto) {
			if (ratio > 1.8) {
				if (sysFlipRotate == ROTATE_TYPE_0 || sysFlipRotate == ROTATE_TYPE_180) {
					deviewInfo->src_rect.h = (screenMode->screen_height * 1920) / screenMode->screen_width;
					deviewInfo->src_rect.y = (1080 - deviewInfo->src_rect.h) / 2;
				} else {
					int tmp_h = (screenMode->screen_height * 1920) / screenMode->screen_width;
					deviewInfo->src_rect.w = tmp_h * 1920 / 1080; //when lcd is vscreen, height is trans to width.
					deviewInfo->src_rect.x = (1920 - deviewInfo->src_rect.w) / 2;
					deviewInfo->src_rect.h = 1080;
					deviewInfo->src_rect.y = 0;
				}
			} else {
				if (sysFlipRotate == ROTATE_TYPE_0 || sysFlipRotate == ROTATE_TYPE_180) {
					deviewInfo->src_rect.w = (screenMode->screen_width * 1080) / screenMode->screen_height;
					deviewInfo->src_rect.x = (1920 - deviewInfo->src_rect.w) / 2;
				} else {
					int tmp_w = (screenMode->screen_width * 1080) / screenMode->screen_height;
					deviewInfo->src_rect.h = tmp_w * 1080 / 1920; //when lcd is vscreen, height is trans to width.
					deviewInfo->src_rect.y = (1080 - deviewInfo->src_rect.h) / 2;
					deviewInfo->src_rect.w = 1920;
					deviewInfo->src_rect.x = 0;
				}
			}

			if (hclinkParam.full_screen_en) {
				deviewInfo->dst_rect.x = 0;
				deviewInfo->dst_rect.y = 0;
				deviewInfo->dst_rect.w = 1920;
				deviewInfo->dst_rect.h = 1080;
			} else {
				if (ratioScr >= ratioPic) {
					if (sysFlipRotate == ROTATE_TYPE_0 || sysFlipRotate == ROTATE_TYPE_180) {
						deviewInfo->dst_rect.w = ratioPic * 1920 / ratioScr;
						deviewInfo->dst_rect.x = (1920 - deviewInfo->dst_rect.w) / 2;
					} else {
						deviewInfo->dst_rect.h = ratioPic * 1080 / ratioScr;
						deviewInfo->dst_rect.y = (1080 - deviewInfo->dst_rect.h) / 2;
					}
				} else {
					if (sysFlipRotate == ROTATE_TYPE_0 || sysFlipRotate == ROTATE_TYPE_180) {
						deviewInfo->dst_rect.h = ratioScr * 1080 / ratioPic;
						deviewInfo->dst_rect.y = (1080 - deviewInfo->dst_rect.h)/2;
					} else {
						deviewInfo->dst_rect.w = ratioScr * 1920 / ratioPic;
						deviewInfo->dst_rect.x = (1920 - deviewInfo->dst_rect.w) / 2;
					}
				}
			}
		}
	}

	return 0;
}

static void CastHclinkSetDefaultResolution(void)
{

}

static void *CastHclinkStopPlaying(void)
{
	hccast_hclink_stream_stop();
	g_hclinkInst.stopPlayTid = 0;
	return NULL;
}

static int CastHclinkStopPlayingThread()
{
	if (g_hclinkInst.stopPlayTid > 0) {
		printf("%s(), line:%d. Warn.\n", __func__, __LINE__);
		return 0;
	}

	pthread_t tid;
	pthread_attr_t attr;
	pthread_attr_init(&attr);
	pthread_attr_setstacksize(&attr, CAST_HCLINK_TASK_STACK_SIZE);
	pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
	pthread_create(&g_hclinkInst.stopPlayTid, &attr, CastHclinkStopPlaying, NULL);
	pthread_attr_destroy(&attr);
	return 0;
}

static int CastHclinkBtHidInitService(void)
{
#ifdef CONFIG_HSVC_CAST_HID
	if (g_hclinkInst.btId.serviceId == INVALID_INDEX) {
		g_hclinkInst.btId = SAMGR_GetIdentity(HSVC_BT_SERVICE, NULL);
	}

	if (g_hclinkInst.castHidId.serviceId == INVALID_INDEX) {
		g_hclinkInst.castHidId = SAMGR_GetIdentity(HSVC_CAST_HID_SERVICE, NULL);
	}

	Request request = { 0 };
	request.msgId = HSVC_BT_MSG_INIT_CAST_HID_SVC;
	SAMGR_SendRequest((const Identity *)&g_hclinkInst.btId, &request, NULL);
	hsvc_log(HSVC_LL_NOTICE, "%s", __func__);
#endif
	return 0;
}

static int CastHclinkBtHidDeinitService(void)
{
	Request request = { 0 };
	request.msgId = HSVC_BT_MSG_DEINIT_CAST_HID_SVC;
	SAMGR_SendRequest((const Identity *)&g_hclinkInst.btId, &request, NULL);
	hsvc_log(HSVC_LL_NOTICE, "%s", __func__);
	return 0;
}


static int CastHclinkBtHidStartService(void)
{
	int svcType = 0;
	Request request = { 0 };
	memset(&g_hclinkInst.lastVideoInfo, 0, sizeof(HsvcCastHidSetVideoInfoReq));

	svcType = HSVC_CAST_HID_SERVICE_MIRA2;
	request.msgId = HSVC_BT_MSG_START_CAST_HID_SVC;
	request.data = (void *)svcType;
	SAMGR_SendRequestSync((const Identity *)&g_hclinkInst.btId, &request, NULL);
	hsvc_log(HSVC_LL_NOTICE, "%s", __func__);
	return 0;
}

static int CastHclinkBtHidStopService(void)
{
	Request request = { 0 };

	if (g_hclinkInst.btId.serviceId == INVALID_INDEX) {
		g_hclinkInst.btId = SAMGR_GetIdentity(HSVC_BT_SERVICE, NULL);
	}

	request.msgId = HSVC_BT_MSG_STOP_CAST_HID_SVC;
	SAMGR_SendRequestSync((const Identity *)&g_hclinkInst.btId, &request, NULL);
	hsvc_log(HSVC_LL_NOTICE, "%s", __func__);
	return 0;
}

static int CastHclinkEventProcess(hccast_hclink_event_e event, hccast_hclink_event_args_u *param)
{
	Topic topic = TOPIC_HSVC_CAST_HCLINK_NOTIFY;
	HsvcCastHclinkNotifyTopic notify = { 0 };
	HclinkZoom zoomInfo = {{0, 0, 1920, 1080}, {0, 0, 1920, 1080}, DIS_SCALE_ACTIVE_IMMEDIATELY};
	static int screenLock = 0;

	switch (event) {
	case HCCAST_HCLINK_EVT_MIRROR_START: {
		printf("%s(), line:%d. HCCAST_HCLINK_EVT_MIRROR_START\n", __func__, __LINE__);
		CastHclinkGetSystemFlipInfo();
		CastHclinkGetDisplayZoomInfo();
		notify.notifyType = HSVC_CAST_HCLINK_NOTIFY_MEDIA_PREPARE_START;
		CastHclinkPublishNotify(&notify, sizeof(notify));
		if (!g_hclinkInst.testMode)
			sem_wait(&g_hclinkInst.startSem);
		g_hclinkInst.hclinkPlaying = true;
		g_hclinkInst.hclinkFullScreen = -1;
		screenLock = 0;
		memcpy(&g_hclinkInst.zoomInfo, &zoomInfo, sizeof(zoomInfo));
		hccast_hclink_param_get(&g_hclinkInst.hclinkParam);
		CastHclinkBtHidStartService();
		break;
	}

	case HCCAST_HCLINK_EVT_MIRROR_STOP: {
		printf("%s(), line:%d. HCCAST_HCLINK_EVT_MIRROR_STOP\n", __func__, __LINE__);
		CastHclinkSetDisZoom(&zoomInfo);
		notify.notifyType = HSVC_CAST_HCLINK_NOTIFY_MEDIA_PREPARE_STOP;
		CastHclinkPublishNotify(&notify, sizeof(notify));
		if (!g_hclinkInst.testMode)
			sem_wait(&g_hclinkInst.stopSem);
		g_hclinkInst.hclinkPlaying = false;
		CastHclinkBtHidStopService();
		break;
	}

	case HCCAST_HCLINK_EVT_SET_SCREEN_ROTATE: {
		printf("%s(), line:%d. HCCAST_HCLINK_EVT_SET_SCREEN_ROTATE: %d\n", __func__, __LINE__, param->screen_rotate);
		int setMirrorRotate = CastHclinkConvertHclinkRotateTypeToDrv(param->screen_rotate);
		g_hclinkInst.hclinkParam.screen_rotate = param->screen_rotate;
		if (g_hclinkInst.hclinkProperty.mirrorRotate != setMirrorRotate) {
			g_hclinkInst.hclinkProperty.mirrorRotate = setMirrorRotate;
			Request request = { 0 };
			request.msgId = HSVC_PROPERTY_MSG_SET_CAST_MIRROR_ROTATE;
			request.data = (void *)g_hclinkInst.hclinkProperty.mirrorRotate;
			request.len = 0;
			SAMGR_SendRequest((const Identity*)&g_hclinkInst.propId, &request, NULL);

			request.msgId = HSVC_PROPERTY_MSG_SAVE;
			request.data = NULL;
			request.len = 0;
			SAMGR_SendRequest((const Identity *)&g_hclinkInst.propId, &request, NULL);
		}
		break;
	}

	case HCCAST_HCLINK_EVT_SET_AUTO_ROTATE: {
		//printf("%s(), line:%d. HCCAST_HCLINK_EVT_SET_AUTO_ROTATE: %d\n", __func__, __LINE__, param->auto_rotate);
		int setMirrorAutoRotate = param->auto_rotate;
		g_hclinkInst.hclinkParam.screen_rotate_auto = param->auto_rotate;
		if (g_hclinkInst.hclinkProperty.mirrorAutoRotate != setMirrorAutoRotate) {
			g_hclinkInst.hclinkProperty.mirrorAutoRotate = setMirrorAutoRotate;
			Request request = { 0 };
			request.msgId = HSVC_PROPERTY_MSG_SET_CAST_MIRROR_AUTO_ROTATE;
			request.data = (void *)g_hclinkInst.hclinkProperty.mirrorAutoRotate;
			request.len = 0;
			SAMGR_SendRequest((const Identity*)&g_hclinkInst.propId, &request, NULL);

			request.msgId = HSVC_PROPERTY_MSG_SAVE;
			request.data = NULL;
			request.len = 0;
			SAMGR_SendRequest((const Identity *)&g_hclinkInst.propId, &request, NULL);
		}
		break;
	}

	case HCCAST_HCLINK_EVT_SET_FULL_SCREEN: {
		printf("%s(), line:%d. HCCAST_HCLINK_EVT_SET_FULL_SCREEN: %d\n", __func__, __LINE__, param->full_screen);
		int setFullScreen = param->full_screen;
		g_hclinkInst.hclinkParam.full_screen_en = param->full_screen;
		if (g_hclinkInst.hclinkProperty.mirrorFullScreen != setFullScreen) {
			g_hclinkInst.hclinkProperty.mirrorFullScreen = setFullScreen;
			Request request = { 0 };
			request.msgId = HSVC_PROPERTY_MSG_SET_CAST_MIRROR_FULL_SCREEN;
			request.data = (void *)g_hclinkInst.hclinkProperty.mirrorFullScreen;
			request.len = 0;
			SAMGR_SendRequest((const Identity*)&g_hclinkInst.propId, &request, NULL);

			request.msgId = HSVC_PROPERTY_MSG_SAVE;
			request.data = NULL;
			request.len = 0;
			SAMGR_SendRequest((const Identity *)&g_hclinkInst.propId, &request, NULL);
		}
		break;
	}

	case HCCAST_HCLINK_EVT_SET_DIS_ASPECT: {
		CastHclinkSetDisAspectMode(&param->rotation.screen_mode);	
		break;
	}

	case HCCAST_HCLINK_EVT_GET_ROTATION_INFO: {
		CastHclinkGetRotateInfo(&param->rotation.screen_mode, &param->rotation.rotate_info);
		if (screenLock) {
			screenLock = 0;
			notify.notifyType = HSVC_CAST_HCLINK_NOTIFY_SCREEN_UNLOCK;
			CastHclinkPublishNotify(&notify, sizeof(notify));
		}
		break;
	}

	case HCCAST_HCLINK_EVT_GET_DEVIEW_INFO: {
		hccast_hclink_deview_t deviewInfo = {{0, 0, 1920, 1080}, {0, 0, 1920, 1080}, 0};
		if ((g_hclinkInst.hclinkProperty.zoomInfo.dstRect.x != 0)
			|| (g_hclinkInst.hclinkProperty.zoomInfo.dstRect.y != 0)
			|| (g_hclinkInst.hclinkProperty.zoomInfo.dstRect.w != 1920)
			|| (g_hclinkInst.hclinkProperty.zoomInfo.dstRect.h != 1080)) {
			CastHclinkGetDeviewInfo(&deviewInfo, &param->deview.screen_mode);
			deviewInfo.deview_en = 1;

			int zoomx = g_hclinkInst.hclinkProperty.zoomInfo.dstRect.x;
			int zoomy = g_hclinkInst.hclinkProperty.zoomInfo.dstRect.y;
			int zoomw = g_hclinkInst.hclinkProperty.zoomInfo.dstRect.w;
			int zoomh = g_hclinkInst.hclinkProperty.zoomInfo.dstRect.h;

			if (deviewInfo.dst_rect.x == 0) {
				deviewInfo.dst_rect.x = zoomx;
			} else {
				deviewInfo.dst_rect.x = zoomx + deviewInfo.dst_rect.x * zoomw / 1920;
			}

			if (deviewInfo.dst_rect.y == 0) {
				deviewInfo.dst_rect.y = zoomy;
			} else {
				deviewInfo.dst_rect.y = zoomy + deviewInfo.dst_rect.y * zoomh / 1080;
			}

			deviewInfo.dst_rect.h = deviewInfo.dst_rect.h * zoomh / 1080;
			deviewInfo.dst_rect.w = deviewInfo.dst_rect.w * zoomw / 1920;
		}
		memcpy(&param->deview.deview_info, &deviewInfo, sizeof(hccast_hclink_deview_t));
		break;
	}

	case HCCAST_HCLINK_EVT_GET_UPGRADE_BUF: {
		param->upgrade_buf.buf = g_hclinkInst.hclinkUpgPropety.upgradeBuf = (char *)CastHclinkUpgAlloc(param->upgrade_buf.fw_len);
		break;
	} 

	case HCCAST_HCLINK_EVT_UPG_DOWNLOAD_PROGRESS: {
		int getDataLen;
		int totalDataLen ;
		int64_t timeMsec;
		if (HCLINK_UPG_STATUS_IDLE == g_hclinkInst.hclinkUpgPropety.hclinkUpgStatus) {
			notify.notifyType = HSVC_CAST_HCLINK_NOTIFY_UPGRADE_START;
			CastHclinkPublishNotify(&notify, sizeof(notify));
			g_hclinkInst.hclinkUpgPropety.hclinkUpgStatus = HCLINK_UPG_STATUS_DOWNLOAD;
		} else if (HCLINK_UPG_STATUS_DOWNLOAD == g_hclinkInst.hclinkUpgPropety.hclinkUpgStatus) {
			notify.notifyType = HSVC_CAST_HCLINK_NOTIFY_UPGRADE_DOWNLOAD_PROGRESS;
			notify.value = param->upg_progress;
			timeMsec = CastHclinkGetTimeMsec();
			if ((timeMsec - g_hclinkInst.hclinkUpgPropety.msecBackup >= 25) || (notify.value == 100)) {
				g_hclinkInst.hclinkUpgPropety.msecBackup = timeMsec;
				CastHclinkPublishNotify(&notify, sizeof(notify));
				printf("download %d%%\n", notify.value);
			}
		}
		break;
	}

	case HCCAST_HCLINK_EVT_UPG_DOWNLOAD_COMPLETED: {
		if (HCLINK_UPG_STATUS_DOWNLOAD == g_hclinkInst.hclinkUpgPropety.hclinkUpgStatus)
		{
			g_hclinkInst.hclinkUpgPropety.hclinkUpgStatus = HCLINK_UPG_STATUS_BURNING;
			int notifyLen = 0;
			int length = 0;
			
			if (HSVC_CAST_HCLINK_APKUPG_SAVE_TYPE_FILE == g_hclinkInst.hclinkUpgPropety.saveType) {
				length = strlen(APKUPGRADE_DOWN_FILE);
			}
			notifyLen = sizeof(HsvcCastHclinkNotifyTopic) + length + 1;
			HsvcCastHclinkNotifyTopic *pNotify = (HsvcCastHclinkNotifyTopic*)malloc(notifyLen);
			memset(pNotify, 0, notifyLen);
			pNotify->notifyType = HSVC_CAST_HCLINK_NOTIFY_UPGRADE_DOWNLOAD_FINISH;
			if (HSVC_CAST_HCLINK_APKUPG_SAVE_TYPE_MEM == g_hclinkInst.hclinkUpgPropety.saveType) {
				pNotify->saveBuff.data = g_hclinkInst.hclinkUpgPropety.upgradeBuf;
				pNotify->saveBuff.size = g_hclinkInst.hclinkUpgPropety.upgradeBufSize;
			} else {
				if (length) {
					pNotify->length = length + 1;
					memcpy(pNotify->saveFile, APKUPGRADE_DOWN_FILE, pNotify->length);
				#ifdef __linux__
					UpgradeBufferSync();
				#endif
				}
			}
			
			CastHclinkPublishNotify(pNotify, notifyLen);
			free(pNotify);
		}
		break;
	}

	case HCCAST_HCLINK_EVT_SCREEN_LOCK: {
		if (screenLock == 0) {
			screenLock = 1;
			notify.notifyType = HSVC_CAST_HCLINK_NOTIFY_SCREEN_LOCK;
			CastHclinkPublishNotify(&notify, sizeof(notify));
		}
		break;
	}

	default:
		break;
	}

	return 0;
}

static void CastHclinkPropertyNotifyCallback(Consumer *consumer, const Topic *topic, const Request *request)
{
	HsvcPropertyNotifyTopic *notify = (HsvcPropertyNotifyTopic *)request->data;
	(void)consumer;
	(void)topic;

	int16 msgType = notify->msgType;
	if (msgType == HSVC_PROPERTY_MSG_SET_CAST_MIRROR_ROTATE) {
		if (g_hclinkInst.hclinkProperty.mirrorRotate != (unsigned int)notify->value) {
			g_hclinkInst.hclinkProperty.mirrorRotate = (unsigned int)notify->value;
			if (g_hclinkInst.hclinkPlaying) {
				CastHclinkSetRotateInfo();
				hccast_hclink_reset_video();
			}
		}
	} else if (msgType == HSVC_PROPERTY_MSG_SET_CAST_MIRROR_FULL_SCREEN) {
		if (g_hclinkInst.hclinkProperty.mirrorFullScreen != (int)notify->value) {
			g_hclinkInst.hclinkProperty.mirrorFullScreen = (int)notify->value;
			if (g_hclinkInst.hclinkPlaying) {
				CastHclinkSetRotateInfo();
				hccast_hclink_reset_video();
			}
		}
	} else if (msgType == HSVC_PROPERTY_MSG_SET_CAST_MIRROR_AUTO_ROTATE) {
		if (g_hclinkInst.hclinkProperty.mirrorAutoRotate != (int)notify->value) {
			g_hclinkInst.hclinkProperty.mirrorAutoRotate = (int)notify->value;
			if (g_hclinkInst.hclinkPlaying) {
				CastHclinkSetRotateInfo();
				hccast_hclink_reset_video();
			}
		}
	}
}

static void CastHclinkGetPropertyCallback(const Request *request, const Response *response)
{
	uint16_t msgId = request->msgId;
	if (msgId == HSVC_PROPERTY_MSG_GET_CAST_MIRROR_ROTATE)
		g_hclinkInst.hclinkProperty.mirrorRotate = (unsigned int)response->data;
	else if (msgId == HSVC_PROPERTY_MSG_GET_CAST_MIRROR_AUTO_ROTATE)
		g_hclinkInst.hclinkProperty.mirrorAutoRotate = (unsigned int)response->data;
	else if (msgId == HSVC_PROPERTY_MSG_GET_CAST_MIRROR_FULL_SCREEN)
		g_hclinkInst.hclinkProperty.mirrorFullScreen = (unsigned int)response->data;
	else if (msgId == HSVC_PROPERTY_MSG_GET_SYSTEM_PRODUCT_ID)
		strncpy(g_hclinkInst.hclinkProperty.productId, response->data, sizeof(g_hclinkInst.hclinkProperty.productId));
	else if (msgId == HSVC_PROPERTY_MSG_GET_SYSTEM_FIRMWARE_VER)
		g_hclinkInst.hclinkProperty.firmwareVer = (unsigned int)response->data;
}

static int CastHclinkInitProperty(void)
{
	if (g_hclinkInst.propId.serviceId == INVALID_INDEX) {
		g_hclinkInst.propId = SAMGR_GetIdentity(HSVC_PROPERTY_SERVICE, NULL);
		Topic topic = TOPIC_HSVC_PROPERTY_NOTIFY;
		Consumer c1 = { .identity = INVALID_IDENTITY, .Notify = CastHclinkPropertyNotifyCallback };
		SAMGR_SubscribeTopic(&topic, &c1);

		Request request = { 0 };
		request.msgId = HSVC_PROPERTY_MSG_GET_SYSTEM_PRODUCT_ID;
		SAMGR_SendRequestSync((const Identity*)&g_hclinkInst.propId, &request, CastHclinkGetPropertyCallback);
		request.msgId = HSVC_PROPERTY_MSG_GET_SYSTEM_FIRMWARE_VER;
		SAMGR_SendRequestSync((const Identity*)&g_hclinkInst.propId, &request, CastHclinkGetPropertyCallback);
		request.msgId = HSVC_PROPERTY_MSG_GET_CAST_MIRROR_ROTATE;
		SAMGR_SendRequestSync((const Identity *)&g_hclinkInst.propId, &request, CastHclinkGetPropertyCallback);
		request.msgId = HSVC_PROPERTY_MSG_GET_CAST_MIRROR_AUTO_ROTATE;
		SAMGR_SendRequestSync((const Identity *)&g_hclinkInst.propId, &request, CastHclinkGetPropertyCallback);
		request.msgId = HSVC_PROPERTY_MSG_GET_CAST_MIRROR_FULL_SCREEN;
		SAMGR_SendRequestSync((const Identity *)&g_hclinkInst.propId, &request, CastHclinkGetPropertyCallback);
	}

	return 0;
}

static void CastHclinkNetmgrNotifyCallback(Consumer *consumer, const Topic *topic, const Request *request)
{
	(void)consumer;
	(void)topic;
	HsvcNetMgrNotifyTopic *notify = (HsvcNetMgrNotifyTopic *)request->data;
	int16 msgType = notify->notifyType;
	printf("%s msgType: %d\n", __func__, msgType);

	switch (msgType) {
	case HSVC_NETMGR_NOTIFY_DEVICE_ACTIVATED:
		if (g_hclinkInst.isSvcEnable) {
			hccast_hclink_stream_stop();
		}
		if (g_hclinkInst.isWaitStart)
			break;
	case HSVC_NETMGR_NOTIFY_WPAS_STARTED:
		g_hclinkInst.isWaitStart = false;
#ifdef __linux__
	case HSVC_NETMGR_NOTIFY_AIRP2P_ENTERED:
#endif
	case HSVC_NETMGR_NOTIFY_WIFI_CONNECT_SUCCESS:
	case HSVC_NETMGR_NOTIFY_HOSTAP_ENABLE: {
		pthread_mutex_lock(&g_hclinkInst.svcMtx);
		if (g_hclinkInst.isSvcEnable) {
			CastHclinkStartService();
		}
		pthread_mutex_unlock(&g_hclinkInst.svcMtx);
		break;
	}
	case HSVC_NETMGR_NOTIFY_P2P_CONNECTING: {
		if (notify->value)
			g_hclinkInst.isWaitStart = true;
		g_hclinkInst.connect = HCLINK_STAT_CONNECTING;
		break;
	}
	case HSVC_NETMGR_NOTIFY_P2P_GOT_IP: {
		if (g_hclinkInst.isSvcEnable) {
			hccast_hclink_stream_start(notify->p2p.ip);
		}
		g_hclinkInst.connect = HCLINK_STAT_CONNECTED;
		break;
	}
	case HSVC_NETMGR_NOTIFY_DEVICE_REMOVED:
	case HSVC_NETMGR_NOTIFY_P2P_CONNECT_FAILED:
	case HSVC_NETMGR_NOTIFY_P2P_DISCONNECTED: {
		if (g_hclinkInst.isSvcEnable) {
			hccast_hclink_stream_stop();
		}
		break;
	}
	case HSVC_NETMGR_NOTIFY_WIFI_CONNECT_GET_IP_FAIL:
	case HSVC_NETMGR_NOTIFY_WIFI_CONNECT_PWD_ERROR:
	case HSVC_NETMGR_NOTIFY_WIFI_CONNECT_SSID_NOT_FOUND:
	case HSVC_NETMGR_NOTIFY_WIFI_CONNECT_TIMEOUT:
	case HSVC_NETMGR_NOTIFY_WIFI_DISCONNECTED:
		if (!g_hclinkInst.connect || g_hclinkInst.connect == HCLINK_STAT_DISCONNECTED)
			g_hclinkInst.isWaitStart = false;
		break;
	default:
		break;
	}
}

static void CastHclinkSubscribeNetmgrNotify(void)
{
	if (g_hclinkInst.netMgrId.serviceId == INVALID_INDEX) {
		g_hclinkInst.netMgrId = SAMGR_GetIdentity(HSVC_NETMGR_SERVICE, NULL);
		Topic topic = TOPIC_HSVC_NETMGR_NOTIFY;
		Consumer c1 = { .identity = INVALID_IDENTITY, .Notify = CastHclinkNetmgrNotifyCallback };
		SAMGR_SubscribeTopic(&topic, &c1);
	}
}

static void CastHclinkGetNetInfoCallback(const Request *request, const Response *response)
{
	(void)request;
	(void)response;
	HsvcNetMgrNetInfo *resp = (HsvcNetMgrNetInfo *)response->data;
	Request req = {0};

	if (resp) {
		Request request = {0};
#if 1
		if (resp->state != HSVC_NETMGR_STATE_P2PAIRP2P_MODE \
			&& resp->state != HSVC_NETMGR_STATE_AP_MODE \
			&& resp->state != HSVC_NETMGR_STATE_P2P_MODE \
			&& resp->state != HSVC_NETMGR_STATE_STA_CONNECTED \
			&& (resp->state != HSVC_NETMGR_STATE_P2PAP_MODE \
			|| (resp->isP2pOnlySupported > 0 && resp->state == HSVC_NETMGR_STATE_P2PAP_MODE)) \
			&& (resp->state != HSVC_NETMGR_STATE_P2PSTA_CONNECTED \
			|| (resp->isP2pOnlySupported > 0 && resp->state == HSVC_NETMGR_STATE_P2PSTA_CONNECTED)) \
		   ) {
			//request.msgId = HSVC_NETMGR_MSG_HCLINK_START_SVC;
			//SAMGR_SendRequest((const Identity *)&g_hclinkInst.netMgrId, &request, NULL);
			return;
		}
#endif
		pthread_mutex_lock(&g_hclinkInst.svcMtx);
		if (g_hclinkInst.isSvcEnable) {
			request.msgId = HSVC_NETMGR_MSG_P2P_ENABLE;
			SAMGR_SendRequest((const Identity *)&g_hclinkInst.netMgrId, &request, NULL);

			CastHclinkSetDefaultResolution();

			hccast_hclink_args_t hclinkArgs = {0};
			snprintf(hclinkArgs.apk_url, sizeof(hclinkArgs.apk_url), "%s", CONFIG_HSVC_HCLINK_PACKAGE_URL);
			snprintf(hclinkArgs.fw_url, sizeof(hclinkArgs.fw_url), "%s", g_hclinkInst.hclinkArgs.upgConfigUrl);
			if (strlen(g_hclinkInst.hclinkArgs.productId) != 0)
				snprintf(hclinkArgs.product_id, sizeof(hclinkArgs.product_id), "%s", g_hclinkInst.hclinkArgs.productId);
			else
				snprintf(hclinkArgs.product_id, sizeof(hclinkArgs.product_id), "%s", g_hclinkInst.hclinkProperty.productId);

			if (g_hclinkInst.hclinkArgs.firmwareVer != 0)
				hclinkArgs.fw_version = g_hclinkInst.hclinkArgs.firmwareVer;
			else	
				hclinkArgs.fw_version = g_hclinkInst.hclinkProperty.firmwareVer;
			hccast_hclink_service_start(&hclinkArgs);

			if (strlen(g_hclinkInst.apkPackageUrl) == 0) {
				snprintf(g_hclinkInst.apkPackageUrl, sizeof(g_hclinkInst.apkPackageUrl), "%s&device_address=%s", \
				         CONFIG_HSVC_HCLINK_PACKAGE_URL, resp->p2pMac);
				printf("%s %s\n", __func__, g_hclinkInst.apkPackageUrl);

				Topic topic = TOPIC_HSVC_CAST_HCLINK_NOTIFY;
				HsvcCastHclinkNotifyTopic notify = { 0 };
				notify.notifyType = HSVC_CAST_HCLINK_NOTIFY_APK_PACKAGE_URL;
				strncpy(notify.apkPackageUrl, g_hclinkInst.apkPackageUrl, sizeof(notify.apkPackageUrl));
				CastHclinkPublishNotify(&notify, sizeof(notify));
			}
		}
		pthread_mutex_unlock(&g_hclinkInst.svcMtx);
	}
}

static int CastHclinkStartService()
{
	Request request = {0};

	CastHclinkInitProperty();
	CastHclinkSubscribeNetmgrNotify();
	CastHclinkSetRotateInfo();

	request.msgId = HSVC_NETMGR_MSG_GET_NET_INFO;
	// Sync will cause deadlock, netmgr use HsmLock for P2P Enable.
	SAMGR_SendRequest((const Identity *)&g_hclinkInst.netMgrId, &request, CastHclinkGetNetInfoCallback);

	return 0;
}

static int CastHclinkStopService(void)
{
	int ret = -1;
	Request request = {
		.msgId = HSVC_NETMGR_MSG_P2P_DISABLE,
	};

	int result = SAMGR_SendRequest((const Identity *)&g_hclinkInst.netMgrId, &request, NULL);

	if (result != EC_SUCCESS) {
		printf("[HSVC_NETMGR_MSG_P2P_DISABLE SendRequest errCode = %d]\r\n", result);
	}

	ret = hccast_hclink_service_stop();
	return ret;
}

static void *CastHclinkResetService()
{
#if 0
	Topic topic = TOPIC_HSVC_CAST_HCLINK_NOTIFY;
	HsvcCastHclinkNotifyTopic notify = { 0 };
	Request request = { 0 };
	hccast_hclink_service_stop();

	request.msgId = HSVC_NETMGR_MSG_P2P_DISABLE;
	SAMGR_SendRequest((const Identity *)&g_hclinkInst.netMgrId, &request, NULL);

	request.msgId = HSVC_NETMGR_MSG_HCLINK_START_SVC; // netmgr reenter p2p
	SAMGR_SendRequest((const Identity *)&g_hclinkInst.netMgrId, &request, NULL);

	if (!g_hclinkInst.isWaitStart) {
		request.msgId = HSVC_NETMGR_MSG_GET_NET_INFO;
		// Sync will cause deadlock, netmgr use HsmLock for P2P Enable.
		SAMGR_SendRequest((const Identity *)&g_hclinkInst.netMgrId, &request, CastHclinkGetNetInfoCallback);
	}

	notify.notifyType = HSVC_CAST_HCLINK_NOTIFY_HCLINK_RESET;
	CastHclinkPublishNotify(&notify, sizeof(notify));
#endif
	return NULL;
}

static int CastHclinkResetThread()
{
#if 0
	pthread_t tid;
	pthread_attr_t attr;
	pthread_attr_init(&attr);
	pthread_attr_setstacksize(&attr, CAST_HCLINK_TASK_STACK_SIZE);
	pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
	pthread_create(&tid, &attr, CastHclinkResetService, NULL);
	pthread_attr_destroy(&attr);
#endif
	return 0;
}

static void CastHclinkCloseSession(int32_t sessionId, void *cookie)
{
	(void)sessionId;
	(void)cookie;
	pthread_mutex_lock(&g_hclinkInst.svcMtx);
	sem_post(&g_hclinkInst.stopSem);
	sem_post(&g_hclinkInst.startSem);
	g_hclinkInst.isSvcEnable = false;
	g_hclinkInst.isWaitStart = false;
	CastHclinkStopService();
	CastHclinkBtHidDeinitService();
	g_hclinkInst.sessionId = INVALID_SESSION_ID;
	sem_destroy(&g_hclinkInst.stopSem);
	sem_destroy(&g_hclinkInst.startSem);
	pthread_mutex_unlock(&g_hclinkInst.svcMtx);
}

static int CastHclinkOpenSession(int sessionId)
{
	if (sessionId == INVALID_SESSION_ID)
		return -EINVAL;
		
	CastSetAudDecForce();
	CastGetSndDevsParam(&g_avSndDevs);
	hccast_com_audsink_set(g_avSndDevs);
	sem_init(&g_hclinkInst.startSem, 0, 0);
	sem_init(&g_hclinkInst.stopSem, 0, 0);
	CastHclinkSubDisplayNotifyTopic(true);

	Binder binder = {
		.OnSessionClosed = CastHclinkCloseSession,
		.cookie = NULL,
	};
	SAMGR_AddSessionBinder(sessionId, &binder, "CastHclink");
	g_hclinkInst.sessionId = sessionId;
	return 0;
}

static const char *GetName(Service *service)
{
	(void)service;
	return HSVC_CAST_HCLINK_SERVICE;
}

static BOOL Initialize(Service *service, Identity identity)
{
	(void)service;
	(void)identity;
	CastHclinkInstanceInit();
	hccast_hclink_service_init(CastHclinkEventProcess);
	return TRUE;
}

static void CastHclinkSetMultiDis(HsvcMultiDisSetting *disSet)
{
	hccast_hclink_video_config_t video_config;

	if (VIDEO_PBP_OFF == disSet->pbpMode)
		video_config.video_pbp_mode = HCCAST_HCLINK_VIDEO_PBP_OFF;
	else if (VIDEO_PBP_2P_ON == disSet->pbpMode)
		video_config.video_pbp_mode = HCCAST_HCLINK_VIDEO_PBP_2P_ON;
	else
		video_config.video_pbp_mode = HCCAST_HCLINK_VIDEO_PBP_MULTI_SCREEN_ON;

	if (VIDEO_PBP_SCREEN_ALL == disSet->screenMode)
		video_config.video_pbp_screen = HCCAST_HCLINK_VIDEO_PBP_SCREEN_ALL;
	else if (VIDEO_PBP_SCREEN_PRIMARY == disSet->screenMode)
		video_config.video_pbp_screen = HCCAST_HCLINK_VIDEO_PBP_SCREEN_PRIMARY;
	else
		video_config.video_pbp_screen = HCCAST_HCLINK_VIDEO_PBP_SCREEN_SECONDARY;

	video_config.video_dis_type = DIS_TYPE_HD == disSet->disType ?
			HCCAST_HCLINK_VIDEO_DIS_TYPE_HD : HCCAST_HCLINK_VIDEO_DIS_TYPE_UHD;

	video_config.video_dis_layer = DIS_LAYER_MAIN == disSet->disLayer ?
			HCCAST_HCLINK_VIDEO_DIS_LAYER_MAIN : HCCAST_HCLINK_VIDEO_DIS_LAYER_AUXP;

	hccast_hclink_video_config_set(&video_config);
}

static BOOL MessageHandle(Service *service, Request *msg)
{
	int32_t sessionId = (int32_t)msg->msgValue;
	(void)service;

	switch (msg->msgId) {
	case HSVC_CAST_HCLINK_MSG_OPEN_SESSION: {
		GetMultiDisSetting(MULTI_DIS_CAST_WIFI, &g_hclinkInst.disSetting);
		CastHclinkSetMultiDis(&g_hclinkInst.disSetting);

		int ret = CastHclinkOpenSession(sessionId);
		Response response = { .data = (void *)ret, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_CAST_HCLINK_MSG_WAIT_START_SVC:
		pthread_mutex_lock(&g_hclinkInst.svcMtx);
		g_hclinkInst.isWaitStart = true;
		pthread_mutex_unlock(&g_hclinkInst.svcMtx);
		break;

	case HSVC_CAST_HCLINK_MSG_START_SVC: {
		pthread_mutex_lock(&g_hclinkInst.svcMtx);
		if (g_hclinkInst.isSvcEnable == false) {
			g_hclinkInst.isSvcEnable = true;
			CastHclinkStartService();
			CastHclinkBtHidInitService();
		}
		pthread_mutex_unlock(&g_hclinkInst.svcMtx);
		break;
	}

	case HSVC_CAST_HCLINK_MSG_STOP_SVC: {
		pthread_mutex_lock(&g_hclinkInst.svcMtx);
		if (g_hclinkInst.isSvcEnable) {
			g_hclinkInst.isSvcEnable = false;
			g_hclinkInst.isWaitStart = false;
			CastHclinkStopService();
		}
		pthread_mutex_unlock(&g_hclinkInst.svcMtx);
		break;
	}

	case HSVC_CAST_HCLINK_MSG_RESET_SVC: {
		pthread_mutex_lock(&g_hclinkInst.svcMtx);
		CastHclinkResetService();
		pthread_mutex_unlock(&g_hclinkInst.svcMtx);
		break;
	}

	case HSVC_CAST_HCLINK_MSG_STOP_PLAYING: {
		printf("%s(Mira), line:%d. Recv stop playing.\n", __func__, __LINE__);
		CastHclinkStopPlayingThread();
		break;
	}

	case HSVC_CAST_HCLINK_MSG_TRIGGER_START_PLAY:
		sem_post(&g_hclinkInst.startSem);
		break;

	case HSVC_CAST_HCLINK_MSG_TRIGGER_STOP_PLAY:
		sem_post(&g_hclinkInst.stopSem);
		break;

	case HSVC_CAST_HCLINK_MSG_SET_ARGS: {
		CastHclinkSetArgs((HsvcCastHclinkSetArgsReq *)msg->data);
		Response response = { .data = (void *)NULL, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_CAST_HCLINK_MSG_APK_UPGRADE_START: {
		HsvcCastHclinkApkUpgArgs *upgArgs = (HsvcCastHclinkApkUpgArgs*)msg->data;
		g_hclinkInst.hclinkUpgPropety.saveType = upgArgs->saveType;
		break;
	}

	case HSVC_CAST_HCLINK_MSG_APK_UPGRADE_STOP: {
		CastHclinkUgpFree();
		CastHclinkStopPlayingThread();
		break;
	}

	default:
		break;
	}

	return TRUE;
}

static TaskConfig GetTaskConfig(Service *service)
{
	TaskConfig config = { LEVEL_HIGH, PRI_NORMAL, CAST_HCLINK_TASK_STACK_SIZE, 20, SINGLE_TASK };
	(void)service;
	return config;
}

static Service g_castHclinkService = { GetName, Initialize, MessageHandle, GetTaskConfig };

static void Init(void)
{
	SAMGR_GetInstance()->RegisterService(&g_castHclinkService);
	hsvc_log(HSVC_LL_INFO, "Register CAST Hclink Service");
}

SYSEX_SERVICE_INIT(Init);

#if 1
static int HclinkOpenTest(int argc, char *argv[])
{
	Identity id = SAMGR_GetIdentity(HSVC_CAST_HCLINK_SERVICE, NULL);
	Request request = {
		.msgId = HSVC_CAST_HCLINK_MSG_OPEN_SESSION,
		.len = 0,
		.data = NULL,
	};

	g_hclinkInst.testMode = true;	
	SAMGR_SendRequest((const Identity *)&id, &request, NULL);
	return 0;
}

static int HclinkStartTest(int argc, char *argv[])
{
	Identity id = SAMGR_GetIdentity(HSVC_CAST_HCLINK_SERVICE, NULL);
	Request request = {
		.msgId = HSVC_CAST_HCLINK_MSG_START_SVC,
		.len = 0,
		.data = NULL,
	};

	SAMGR_SendRequest((const Identity *)&id, &request, NULL);
	return 0;
}

static int HclinkStopTest(int argc, char *argv[])
{
	Identity id = SAMGR_GetIdentity(HSVC_CAST_HCLINK_SERVICE, NULL);
	Request request = {
		.msgId = HSVC_CAST_HCLINK_MSG_STOP_SVC,
		.len = 0,
		.data = NULL,
	};

	SAMGR_SendRequest((const Identity *)&id, &request, NULL);
	return 0;
}

#include <kernel/lib/console.h>
CONSOLE_CMD(hclink, NULL, NULL, CONSOLE_CMD_MODE_SELF, "cast hclink entry")
CONSOLE_CMD(open, "hclink", HclinkOpenTest, CONSOLE_CMD_MODE_SELF, "p2p test")
CONSOLE_CMD(start, "hclink", HclinkStartTest, CONSOLE_CMD_MODE_SELF, "p2p test")
CONSOLE_CMD(stop, "hclink", HclinkStopTest, CONSOLE_CMD_MODE_SELF, "p2p test")
#endif
