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
#ifdef CONFIG_HSVC_CAST_UM_SLAVE
#include <kernel/lib/fdt_api.h>
#include <kernel/drivers/hcusb.h>
#endif
#endif
#include <stdint.h>
#include <stdio.h>
#include <pthread.h>
#include <semaphore.h>
#include <log_inner.h>
#include <hccast2/hccast_um.h>
#include <hsvc_fota.h>
#include <hsvc_display_mgr.h>
#include <hsvc_com_inner.h>
#include <hsvc_property.h>
#include <hsvc_cast_um.h>
#include <hudi/hudi_display.h>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <hidalgo/hccast_hid.h>
#include <hsvc_cast_hid.h>
#include <hsvc_cast_icar.h>
#include <hsvc_cast_air.h>
#include "cast_scene.h"
#include "cast_com.h"

#define PROP_UM_PAIR_PARAM    "um.pair.param"
static int CastUmStartIumService(void);
static int CastUmStartAumService(void);
static int CastUmStopIumService(void);
static int CastUmStopAumService(void);
static int64_t CastUmGetTimeMsec(void);
static void CastIumVscreenDetectEnable(int enable);
static void CastIumSetDisRotate(int rotate, int enable);

typedef enum {
	UM_TYPE_NONE,
	UM_TYPE_IUM,
	UM_TYPE_AUM,
} UmType;

typedef struct {
	av_area_t srcRect;
	av_area_t dstRect;
	dis_scale_avtive_mode_e activeMode;
} UmZoom;

typedef struct {
	int pairDataLen;
	char uuid[40];
	char pairData[20480];
} IumPairParam;

typedef struct {
	HsvcPropertyCastMirrorRotate mirrorRotate;
	int mirrorFullScreen;
	int mirrorAutoRotate;
	unsigned char productId[16];
	unsigned int firmwareVer;
	IumPairParam pairParam;
	HsvcDisplayMgrFlipParam flipParam;
	HsvcZoomInfo zoomInfo;
	HsvcPropertyCastHidCtrlDevice ctrlDevice;
} UmProperty;

typedef enum {
	AUM_UPG_STATUS_IDLE,
	AUM_UPG_STATUS_DOWNLOAD,
	AUM_UPG_STATUS_BURNING,
} AumUpgStatus;

typedef struct {
	AumUpgStatus aumUpgStatus;
	bool mmzMemUsed;
	char *upgradeBuf;
	int upgradeBufSize;
	int64_t msecBackup;
	HsvcCastUmApkUpgSaveType saveType;
} AumUpgProperty;

typedef struct {
	sem_t iumStartPlaySem;
	sem_t aumStartPlaySem;
	sem_t iumStopPlaySem;
	sem_t aumStopPlaySem;
	Identity propId;
	Identity displayId;
	Identity castHidId;
	Identity sceneId;
	Identity airId;
	Identity icarId;
	pthread_t umStopTid;
	pthread_t sceneTid;
	pthread_t rotateTid;
	pthread_mutex_t umMtx;
	bool isDemo;
	bool isHidDemo;
	bool isHidmDemo;
	bool umPlaying;
	bool iumSvcStarted;
	bool aumSvcStarted;
	bool testEnable;
	bool switching;
	bool switchFail;
	bool svcStopping;
	bool switchDone;
	bool touchEnable;
	bool settingRotateChange;
	int hidGadgetTpFd;
	int hidGadgetKbdFd;
	int aumFullScreen;
	int iumFullScreen;
	unsigned int iumDisMode;
	unsigned int aumRotateTick;
	UmType umType;
	UmProperty umProperty;
	/* IUM screen detect state */
	pthread_mutex_t iumRotateMtx;
	int iumRotateRun;
	int iumDisRotate;
	int iumPhotoVscreen;
	int iumDetectZoomed;
	int iumFeedDataTick;
	int iumBlackDetect;
	int iumVdDisMode;
	int iumPhotoDetectEn;
	int slavePort;
	HsvcCastSceneType sceneType[HSVC_CAST_SCENE_MAX];
	AumUpgProperty aumUpgPropety;
	HsvcCastUmSetAumArgsReq aumArgs;
	hccast_um_param_t umParam;
	UmZoom umZoomInfo;
	HsvcMultiDisSetting disSetting;
	HsvcCastHidSetVideoInfoReq lastIumVideoInfo;
	HsvcCastHidSetVideoInfoReq lastAumVideoInfo;
} UmInstance;

#define APKUPGRADE_DOWN_FILE "/tmp/hcfota.bin"

static UmInstance g_umInst = {0};
static int g_avSndDevs = AUDSINK_SND_DEVBIT_I2SO;

static int CastUmInstanceInit(void)
{	
	memset(&g_umInst, 0, sizeof(UmInstance));
	pthread_mutex_init(&g_umInst.umMtx, NULL);
	pthread_mutex_init(&g_umInst.iumRotateMtx, NULL);
	g_umInst.isDemo = false;
	g_umInst.isHidDemo = false;
	g_umInst.isHidmDemo = false;
	g_umInst.propId.serviceId = INVALID_INDEX;
	g_umInst.displayId.serviceId = INVALID_INDEX;
	g_umInst.touchEnable = true;
	g_umInst.iumDisRotate = -1;
	g_umInst.iumFeedDataTick = -1;
#ifdef CONFIG_HSVC_CAST_PHOTO_DETECT
	g_umInst.iumPhotoDetectEn = 1;
#else
	g_umInst.iumPhotoDetectEn = 0;
#endif
	g_umInst.slavePort = -1;
	//g_umInst.aumUpgPropety.aumFotaId.serviceId = INVALID_INDEX;
	return 0;
}

static int CastUmWaitTriggerStartPlay(UmType umType)
{
	g_umInst.umPlaying = true;
	g_umInst.umType = umType;

	if (!g_umInst.testEnable) {
		if (g_umInst.umType == UM_TYPE_IUM)
			sem_wait(&g_umInst.iumStartPlaySem);
		else if (g_umInst.umType == UM_TYPE_AUM)
			sem_wait(&g_umInst.aumStartPlaySem);
	}
	printf("%s(), umType: %d, done.\n", __func__, umType);
	return 0;
}

static int CastUmWaitTriggerStopPlay(void)
{
	if (g_umInst.umPlaying) {
		g_umInst.umPlaying = false;
		if (!g_umInst.testEnable) {
			if (g_umInst.umType == UM_TYPE_IUM)
				sem_wait(&g_umInst.iumStopPlaySem);
			else if (g_umInst.umType == UM_TYPE_AUM)
				sem_wait(&g_umInst.aumStopPlaySem);
		}
	}

	printf("%s(), done.\n", __func__);
	return 0;
}

static void CastUmSetRotateInfo(void)
{
	hccast_um_param_t umParam = {0};

	if (g_umInst.umProperty.mirrorRotate == HSVC_PROPERTY_CAST_MIRROR_ROTATE_0)
		umParam.screen_rotate_en = HCCAST_UM_SCREEN_ROTATE_0;
	else if (g_umInst.umProperty.mirrorRotate == HSVC_PROPERTY_CAST_MIRROR_ROTATE_90)
		umParam.screen_rotate_en = HCCAST_UM_SCREEN_ROTATE_90;
	else if (g_umInst.umProperty.mirrorRotate == HSVC_PROPERTY_CAST_MIRROR_ROTATE_180)
		umParam.screen_rotate_en = HCCAST_UM_SCREEN_ROTATE_180;
	else if (g_umInst.umProperty.mirrorRotate == HSVC_PROPERTY_CAST_MIRROR_ROTATE_270)
		umParam.screen_rotate_en = HCCAST_UM_SCREEN_ROTATE_270;

	umParam.screen_rotate_auto = g_umInst.umProperty.mirrorAutoRotate;
	umParam.full_screen_en = g_umInst.umProperty.mirrorFullScreen;
	hccast_um_param_set(&umParam);
}

static void *CastUmStopPlayingThread(void *arg)
{
	pthread_mutex_lock(&g_umInst.umMtx);
	if (g_umInst.umPlaying) {
		if (g_umInst.umType == UM_TYPE_IUM) {
			hccast_ium_stop_mirroring();
		} else if (g_umInst.umType == UM_TYPE_AUM) {
			hccast_aum_stop_mirroring();
		}
	}
	g_umInst.umStopTid = 0;
	pthread_mutex_unlock(&g_umInst.umMtx);

	return NULL;
}

static int CastUmStopPlaying(void)
{
	if (g_umInst.umStopTid > 0) {
		printf("%s(Um), line:%d. Stop playing thread has run.\n", __func__, __LINE__);
		return 0;	
	}

	pthread_attr_t attr;
	pthread_attr_init(&attr);
	pthread_attr_setstacksize(&attr, 0x2000);
	pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
	pthread_create(&g_umInst.umStopTid, &attr, CastUmStopPlayingThread, NULL);
	pthread_attr_destroy(&attr);

	return 0;
}

static void CastUmSetDisZoom(UmZoom *zoom)
{
	hudi_handle disHdl = NULL;

	if (hudi_display_open(&disHdl) == 0) {
		dis_zoom_t disZoom;
		disZoom.distype = g_umInst.disSetting.disType;
		disZoom.layer = g_umInst.disSetting.disLayer;
		disZoom.active_mode = zoom->activeMode;
		memcpy(&disZoom.src_area, &zoom->srcRect, sizeof(dis_area_t));
		memcpy(&disZoom.dst_area, &zoom->dstRect, sizeof(dis_area_t));

		int zoomx = g_umInst.umProperty.zoomInfo.dstRect.x;
		int zoomy = g_umInst.umProperty.zoomInfo.dstRect.y;
		int zoomw = g_umInst.umProperty.zoomInfo.dstRect.w;
		int zoomh = g_umInst.umProperty.zoomInfo.dstRect.h;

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
		memcpy(&g_umInst.umZoomInfo, zoom, sizeof(UmZoom));
	}
}

static void CastUmSetAspectMode(dis_tv_mode_e ratio, dis_mode_e disMode, dis_scale_avtive_mode_e activeMode)
{
	hudi_handle disHdl = NULL;

	if (hudi_display_open(&disHdl) == 0) {
		dis_aspect_mode_t aspect = {0};
		aspect.distype = g_umInst.disSetting.disType; //DIS_TYPE_HD;
		aspect.layer = g_umInst.disSetting.disLayer;
		aspect.tv_mode = ratio;
		aspect.dis_mode = disMode;
		aspect.active_mode = activeMode;
		hudi_display_aspect_set(disHdl, &aspect);
		hudi_display_close(disHdl);
	}
}

static void CastUmGetSystemFlipInfoCallback(const Request *request, const Response *response)
{
	if (response->data == NULL)
		return;
	memcpy(&g_umInst.umProperty.flipParam, response->data, sizeof(HsvcDisplayMgrFlipParam));
}

static void CastUmGetSystemFlipInfo(void)
{
	if (g_umInst.displayId.serviceId == INVALID_INDEX) {
		g_umInst.displayId = SAMGR_GetIdentity(HSVC_DISPLAYMGR_SERVICE, NULL);
	}

	if (g_umInst.displayId.serviceId != INVALID_SESSION_ID) {
		Request request = {0};
		request.msgId = HSVC_DISPLAYMGR_MSG_GET_FLIP_PARAM;
		if (DIS_TYPE_HD == g_umInst.disSetting.disType)
			request.data = (void*)HSVC_DIS_TYPE_HD;
		else
			request.data = (void*)HSVC_DIS_TYPE_UHD;
		SAMGR_SendRequestSync((const Identity *)&g_umInst.displayId, &request, CastUmGetSystemFlipInfoCallback);
	}
}

static int CastUmGetScreenInfo(dis_area_t *screenRect)
{
	Handler handle;

	if (hudi_display_open(&handle) == 0) {
		hudi_display_screen_info_get(handle, g_umInst.disSetting.disType, screenRect);
		hudi_display_close(handle);
	}

	return 0;
}

static void CastUmDisplayNotifyCallback(Consumer *consumer, const Topic *topic, const Request *request)
{
	(void)consumer;
	(void)topic;
	HsvcDisplayMgrNotifyTopic *notify = (HsvcDisplayMgrNotifyTopic *)request->data;

	switch (notify->msgType) {
	case HSVC_DISPLAYMGR_NOTIFY_SET_FLIP_PARAM: {
		if (DIS_TYPE_HD == g_umInst.disSetting.disType)
			memcpy(&g_umInst.umProperty.flipParam, &notify->flipInfo.params[0], sizeof(HsvcDisplayMgrFlipParam));
		else
			memcpy(&g_umInst.umProperty.flipParam, &notify->flipInfo.params[1], sizeof(HsvcDisplayMgrFlipParam));

		break;
	}

	case HSVC_DISPLAYMGR_MSG_SET_SYSTEM_ZOOM: {
		memcpy(&g_umInst.umProperty.zoomInfo, &notify->zoomInfo, sizeof(HsvcZoomInfo));

		if (DIS_LAYER_AUXP == g_umInst.disSetting.disLayer) {
			//Set the fixed output zoom for auxp layer.
			HsvcPropertyDisArea area;
			if (!GetAuxLayerZoomScreen(g_umInst.disSetting.disType, &area)) {
				g_umInst.umProperty.zoomInfo.dstRect.x = area.x;
				g_umInst.umProperty.zoomInfo.dstRect.y = area.y;
				g_umInst.umProperty.zoomInfo.dstRect.w = area.w;
				g_umInst.umProperty.zoomInfo.dstRect.h = area.h;
			}
		}

		if (g_umInst.umPlaying) {
			g_umInst.umZoomInfo.activeMode = DIS_SCALE_ACTIVE_IMMEDIATELY;
			CastUmSetDisZoom(&g_umInst.umZoomInfo);
		}

		break;
	}

	default:
		break;
	}
}

static void CastUmSubDisplayNotifyTopic(bool subscribe)
{
	Topic topic = TOPIC_HSVC_DISPLAY_NOTIFY;
	Consumer c1 = { .identity = INVALID_IDENTITY, .Notify = CastUmDisplayNotifyCallback };
	if (subscribe)
		SAMGR_SubscribeTopic(&topic, &c1);
	else
		SAMGR_UnsubscribeTopic(&topic, &c1);
}

static void CastUmGetDisplayZoomInfoCallback(const Request *request, const Response *response)
{
	if (response->data == NULL)
		return;
	memcpy(&g_umInst.umProperty.zoomInfo, response->data, sizeof(HsvcZoomInfo));

	if (DIS_LAYER_AUXP == g_umInst.disSetting.disLayer) {
		//Set the fixed output zoom for auxp layer.
		HsvcPropertyDisArea area;
		if (!GetAuxLayerZoomScreen(g_umInst.disSetting.disType, &area)) {
			g_umInst.umProperty.zoomInfo.dstRect.x = area.x;
			g_umInst.umProperty.zoomInfo.dstRect.y = area.y;
			g_umInst.umProperty.zoomInfo.dstRect.w = area.w;
			g_umInst.umProperty.zoomInfo.dstRect.h = area.h;
		}
	}
}

static void CastUmGetDisplayZoomInfo(void)
{
	if (g_umInst.displayId.serviceId == INVALID_INDEX) {
		g_umInst.displayId = SAMGR_GetIdentity(HSVC_DISPLAYMGR_SERVICE, NULL);
	}

	if (g_umInst.displayId.serviceId != INVALID_SESSION_ID) {
		Request request = {0};
		request.msgId = HSVC_DISPLAYMGR_MSG_GET_SYSTEM_ZOOM;
		SAMGR_SendRequestSync((const Identity *)&g_umInst.displayId, &request, CastUmGetDisplayZoomInfoCallback);
	}
}

static void CastUmSetDisplayOnoff(unsigned int onoff)
{
	if (g_umInst.displayId.serviceId == INVALID_INDEX) {
		g_umInst.displayId = SAMGR_GetIdentity(HSVC_DISPLAYMGR_SERVICE, NULL);
	}

	if (g_umInst.displayId.serviceId != INVALID_SESSION_ID) {
		Request request = {0};
		request.msgId = HSVC_DISPLAYMGR_MSG_SET_DISPLAY_ONOFF;
		request.data = (void*)onoff;
		SAMGR_SendRequestSync((const Identity *)&g_umInst.displayId, &request, NULL);
	}
}

static void CastUmSetAumArgs(const HsvcCastUmSetAumArgsReq *req)
{
	if (req) {
		strncpy(g_umInst.aumArgs.apkConfigUrl, req->apkConfigUrl, sizeof(g_umInst.aumArgs.apkConfigUrl));
		//strncpy(g_umInst.aumArgs.apkPackageUrl, req->apkPackageUrl, sizeof(g_umInst.aumArgs.apkPackageUrl));
		strncpy(g_umInst.aumArgs.productId, req->productId, sizeof(g_umInst.aumArgs.productId));
		strncpy(g_umInst.aumArgs.aoaDesc, req->aoaDesc, sizeof(g_umInst.aumArgs.aoaDesc));
		g_umInst.aumArgs.firmwareVer = req->firmwareVer;
		printf("config url: %s\n", g_umInst.aumArgs.apkConfigUrl);
	}
}

static HsvcCastUmGetAumArgsResp * CastUmGetAumArgs(void)
{
	HsvcCastUmGetAumArgsResp *resp = malloc(sizeof(HsvcCastUmGetAumArgsResp));
	if (!resp) {
		return NULL;
	}

	strncpy(resp->apkPackageUrl, CONFIG_HSVC_AUM_PACKAGE_URL, sizeof(resp->apkPackageUrl));
	printf("%s %s\n", __func__, resp->apkPackageUrl);
	return resp;
}

static int CastUmConvertUmRotateTypeToDrv(rotate_type_e rotateType)
{
	const int rotateTypeToDrvMap[] = {
		[HCCAST_UM_SCREEN_ROTATE_0] = ROTATE_TYPE_0,
		[HCCAST_UM_SCREEN_ROTATE_90] = ROTATE_TYPE_90,
		[HCCAST_UM_SCREEN_ROTATE_180] = ROTATE_TYPE_180,
		[HCCAST_UM_SCREEN_ROTATE_270] = ROTATE_TYPE_270,
	};
	return rotateType <= HCCAST_UM_SCREEN_ROTATE_180 ? rotateTypeToDrvMap[rotateType] : ROTATE_TYPE_0;
}

static int CastUmConvertDrvRotateTypeToUm(rotate_type_e rotateType)
{
	const int drvRotateTypeToUmMap[] = {
		[ROTATE_TYPE_0] = HCCAST_UM_SCREEN_ROTATE_0,
		[ROTATE_TYPE_90] = HCCAST_UM_SCREEN_ROTATE_90,
		[ROTATE_TYPE_180] = HCCAST_UM_SCREEN_ROTATE_180,
		[ROTATE_TYPE_270] = HCCAST_UM_SCREEN_ROTATE_270,
	};
	return rotateType <= ROTATE_TYPE_270 ? drvRotateTypeToUmMap[rotateType] : HCCAST_UM_SCREEN_ROTATE_0;
}

static int CastUmConvertUmRotateTypeToSeting(hccast_um_rotate_e rotateType)
{
	const int umRotateTypeToSettingMap[] = {
		[HCCAST_UM_SCREEN_ROTATE_0] = HSVC_PROPERTY_CAST_MIRROR_ROTATE_0,
		[HCCAST_UM_SCREEN_ROTATE_90] = HSVC_PROPERTY_CAST_MIRROR_ROTATE_90,
		[HCCAST_UM_SCREEN_ROTATE_180] = HSVC_PROPERTY_CAST_MIRROR_ROTATE_180,
		[HCCAST_UM_SCREEN_ROTATE_270] = HSVC_PROPERTY_CAST_MIRROR_ROTATE_270,
	};
	return rotateType <= HCCAST_UM_SCREEN_ROTATE_180 ? umRotateTypeToSettingMap[rotateType] : HSVC_PROPERTY_CAST_MIRROR_ROTATE_0;
}

static int CastUmConvertDrvFliptypeToUm(mirror_type_e mirrorType)
{
	const int drvFlipTypeToUmMap[] = {
		[MIRROR_TYPE_NONE] = HCCAST_UM_SCREEN_FLIP_NONE,
		[MIRROR_TYPE_LEFTRIGHT] = HCCAST_UM_SCREEN_FLIP_LEFTRIGHT,
		[MIRROR_TYPE_UPDOWN] = HCCAST_UM_SCREEN_FLIP_UPDOWN,
	};
	return mirrorType <= MIRROR_TYPE_UPDOWN ? drvFlipTypeToUmMap[mirrorType] : HCCAST_UM_SCREEN_FLIP_NONE;
}

static int CastIumRotationSettingHandle(void)
{
	int temp = 0;
	UmZoom zoomInfo = {{0, 0, 1920, 1080}, {0, 0, 1920, 1080}, DIS_SCALE_ACTIVE_NEXTFRAME};
	hccast_um_param_t umParam;
	hccast_um_param_get(&umParam);

	if ((umParam.screen_rotate_en == HCCAST_UM_SCREEN_ROTATE_90) ||
		(umParam.screen_rotate_en == HCCAST_UM_SCREEN_ROTATE_270)) {
		temp = 1;
	} else {
		temp = 0;
	}

	g_umInst.iumFeedDataTick = (int)CastUmGetTimeMsec();
	g_umInst.iumDisRotate = -1;

	/* Avoid calling vscreen_detect_enable every time */
	if (temp != g_umInst.iumBlackDetect) {
		if (temp) {
			CastIumVscreenDetectEnable(1);
			g_umInst.iumBlackDetect = 1;
		} else {
			CastIumVscreenDetectEnable(0);
			CastUmSetDisZoom(&zoomInfo);
			CastIumSetDisRotate(ROTATE_TYPE_0, 0);
			g_umInst.iumDetectZoomed = 0;
			g_umInst.iumPhotoVscreen = 0;
			g_umInst.iumBlackDetect = 0;
		}
	}

	return 0;
}

static int CastIumGetRotateInfo(hccast_ium_screen_mode_t *iumScreenMode, hccast_um_rotate_info_t *rotateInfo)
{
	rotate_type_e finalRotateAngle = ROTATE_TYPE_0;
	rotate_type_e iumRotateModeAngle = ROTATE_TYPE_0;
	rotate_type_e setingAngle = ROTATE_TYPE_0;
	rotate_type_e displayRotate = ROTATE_TYPE_0;
	int expectDisMode = DIS_PILLBOX;
	hccast_um_param_t umParam;
	int videoWidth;
	int videoHeight;
	int iumRotateMode;
	int sysFlipRotate = g_umInst.umProperty.flipParam.disRotateMode;
	int sysFlipMirror = g_umInst.umProperty.flipParam.horizontalMirror;
	int vScreen = 0;
	int maybePhotoUi = 0;

	if (!iumScreenMode || !rotateInfo){
		return -1;
	}

	pthread_mutex_lock(&g_umInst.iumRotateMtx);

	if (g_umInst.iumPhotoDetectEn) {
		CastIumRotationSettingHandle();
	}

	hccast_um_param_get(&umParam);
	videoWidth = iumScreenMode->video_width;
	videoHeight = iumScreenMode->video_height;
	iumRotateMode = iumScreenMode->rotate_mode;

	if (!umParam.screen_rotate_en) {
		iumRotateModeAngle = CastUmConvertUmRotateTypeToDrv(iumRotateMode);
		setingAngle = CastUmConvertUmRotateTypeToDrv(umParam.screen_rotate_en);
		displayRotate = sysFlipRotate % 4;
		finalRotateAngle = (iumRotateModeAngle + sysFlipRotate) % 4;

		if (videoWidth >= videoHeight) {
			if ((iumRotateMode == HCCAST_UM_SCREEN_ROTATE_270) || (iumRotateMode == HCCAST_UM_SCREEN_ROTATE_90)) {
				expectDisMode = DIS_PILLBOX;
				vScreen = 1;
			} else {
				if (umParam.full_screen_en) {
					expectDisMode = DIS_NORMAL_SCALE;
				} else {
					expectDisMode = DIS_PILLBOX;
				}
			}
		} else {
			if ((iumRotateMode == HCCAST_UM_SCREEN_ROTATE_270) || (iumRotateMode == HCCAST_UM_SCREEN_ROTATE_90)){
				if (umParam.full_screen_en) {
					expectDisMode = DIS_NORMAL_SCALE;
				} else {
					expectDisMode = DIS_PILLBOX;
				}
			} else {
				expectDisMode = DIS_PILLBOX;
				vScreen = 1;
			}
		}
	} else {
		iumRotateModeAngle = CastUmConvertUmRotateTypeToDrv(iumRotateMode);
		setingAngle = CastUmConvertUmRotateTypeToDrv(umParam.screen_rotate_en);
		displayRotate = (sysFlipRotate + setingAngle) % 4;
		finalRotateAngle = (iumRotateModeAngle + sysFlipRotate + setingAngle) % 4;

		if (iumRotateMode == HCCAST_UM_SCREEN_ROTATE_0) {
			if ((videoHeight > videoWidth)) {
				if ((setingAngle == ROTATE_TYPE_270) || (setingAngle == ROTATE_TYPE_90)) {
					if (umParam.full_screen_en) {
						expectDisMode = DIS_NORMAL_SCALE;
					} else {
						expectDisMode = DIS_PILLBOX;
					}
				} else {
					expectDisMode = DIS_PILLBOX;
				}
				
				vScreen = 1;
			} else {
				//HSCR.
				if ((setingAngle == ROTATE_TYPE_270) || (setingAngle == ROTATE_TYPE_90)) {
					if (umParam.screen_rotate_auto && !g_umInst.iumDetectZoomed) {
						finalRotateAngle = sysFlipRotate % 4;
						displayRotate = sysFlipRotate % 4;
						if (umParam.full_screen_en) {
							expectDisMode = DIS_NORMAL_SCALE;
						} else {
							expectDisMode = DIS_PILLBOX;
						}
					} else {
						expectDisMode = DIS_PILLBOX;
					}
				} else {
					if (umParam.full_screen_en) {
						expectDisMode = DIS_NORMAL_SCALE;
					} else {
						expectDisMode = DIS_PILLBOX;
					}
				}
				maybePhotoUi = 1;
			}
		} else if ((iumRotateMode == HCCAST_UM_SCREEN_ROTATE_270) || (iumRotateMode == HCCAST_UM_SCREEN_ROTATE_90)){
			if (videoWidth >= videoHeight) {
				//See as VSCR
				if ((setingAngle == ROTATE_TYPE_270) || (setingAngle == ROTATE_TYPE_90)) {
					if (umParam.full_screen_en) {
						expectDisMode = DIS_NORMAL_SCALE;
					} else {
						expectDisMode = DIS_PILLBOX;
					}
				} else {
					expectDisMode = DIS_PILLBOX;
				}

				vScreen = 1;
			} else {
				//The case actually is a vertical screen stream but see as HSCR.
				if ((setingAngle == ROTATE_TYPE_270) || (setingAngle == ROTATE_TYPE_90)) {
					if (umParam.screen_rotate_auto) {
						finalRotateAngle = (iumRotateModeAngle + sysFlipRotate) % 4;
						displayRotate = sysFlipRotate % 4;
						if (umParam.full_screen_en) {
							expectDisMode = DIS_NORMAL_SCALE;
						} else {
							expectDisMode = DIS_PILLBOX;
						}
					} else {
						expectDisMode = DIS_PILLBOX;
					}
				} else {
					if (umParam.full_screen_en) {
						expectDisMode = DIS_NORMAL_SCALE;
					} else {
						expectDisMode = DIS_PILLBOX;
					}
				}
			}
		} else if (iumRotateMode == HCCAST_UM_SCREEN_ROTATE_180) {
			if (videoWidth >= videoHeight) {
				if ((setingAngle == ROTATE_TYPE_270) || (setingAngle == ROTATE_TYPE_90)) {
					if (umParam.screen_rotate_auto) {
						finalRotateAngle = (iumRotateModeAngle + sysFlipRotate) % 4;
						displayRotate = sysFlipRotate % 4;
						if (umParam.full_screen_en) {
							expectDisMode = DIS_NORMAL_SCALE;
						} else {
							expectDisMode = DIS_PILLBOX;
						}
					} else {
						expectDisMode = DIS_PILLBOX;
					}
				} else {
					if (umParam.full_screen_en) {
						expectDisMode = DIS_NORMAL_SCALE;
					} else {
						expectDisMode = DIS_PILLBOX;
					}
				}
			} else {
				//The case actually is a vertical screen stream but see as VSCR.
				if ((setingAngle == ROTATE_TYPE_270) || (setingAngle == ROTATE_TYPE_90)) {
					if (umParam.full_screen_en) {
						expectDisMode = DIS_NORMAL_SCALE;
					} else {
						expectDisMode = DIS_PILLBOX;
					}
				} else {
					expectDisMode = DIS_PILLBOX;
				}

				vScreen = 1;
			}
		}
	}

	if (maybePhotoUi) {
		if (g_umInst.iumDetectZoomed) {
			expectDisMode = g_umInst.iumVdDisMode;
		}
	} else {
		if (g_umInst.iumDetectZoomed) {
			UmZoom zoomInfo = {{0, 0, 1920, 1080}, {0, 0, 1920, 1080}, DIS_SCALE_ACTIVE_IMMEDIATELY};
			CastUmSetDisZoom(&zoomInfo);
			g_umInst.iumDetectZoomed = 0;
		}
	}

	if (expectDisMode != g_umInst.iumVdDisMode) {
		if (umParam.full_screen_en != g_umInst.iumFullScreen)
			CastUmSetAspectMode(DIS_TV_16_9, expectDisMode, DIS_SCALE_ACTIVE_IMMEDIATELY);
		else
			CastUmSetAspectMode(DIS_TV_16_9, expectDisMode, DIS_SCALE_ACTIVE_NEXTFRAME);
		g_umInst.iumVdDisMode = expectDisMode;
		g_umInst.iumFullScreen = umParam.full_screen_en;
	}

	rotateInfo->rotate_angle = CastUmConvertDrvRotateTypeToUm(finalRotateAngle);
	rotateInfo->flip_mode = CastUmConvertDrvFliptypeToUm(sysFlipMirror);

#ifdef CONFIG_HSVC_CAST_HID
	Request request = {0};
	HsvcCastHidSetVideoInfoReq *req = {0};
	if (g_umInst.hidGadgetTpFd < 0) {
		pthread_mutex_unlock(&g_umInst.iumRotateMtx);
		return -1;
	}
	
	req = (HsvcCastHidSetVideoInfoReq *)calloc(1, sizeof(*req));
	if (!req) {
		pthread_mutex_unlock(&g_umInst.iumRotateMtx);
		return -1;
	}

	if (iumRotateMode == HCCAST_UM_SCREEN_ROTATE_270 
		|| iumRotateMode == HCCAST_UM_SCREEN_ROTATE_90) {
		req->width = videoHeight;
		req->height = videoWidth;
	} else {
		req->width = videoWidth;
		req->height = videoHeight;
	}
	req->castType = HCCAST_HID_SERV_IUM;
	req->rotate = displayRotate;
	req->flip = rotateInfo->flip_mode;
	req->fullScreen = expectDisMode == DIS_NORMAL_SCALE ? 1:0;

	if (!memcmp(req, &g_umInst.lastIumVideoInfo, sizeof(HsvcCastHidSetVideoInfoReq))) {
		free(req);
		pthread_mutex_unlock(&g_umInst.iumRotateMtx);
		return 0;
	}
	memcpy(&g_umInst.lastIumVideoInfo, req, sizeof(HsvcCastHidSetVideoInfoReq));

	request.msgId = HSVC_CAST_HID_MSG_SET_VIDEO_INFO;
	request.data = (void *)req;
	request.len = sizeof(*req);
	SAMGR_SendRequestSync((const Identity*)&g_umInst.castHidId, &request, NULL);
#endif
	pthread_mutex_unlock(&g_umInst.iumRotateMtx);
	return 0;
}

static int CastIumSetDisAspectMode(void)
{
	hccast_um_param_t umParam;
	UmZoom umZoom = {{0, 0, 1920, 1080}, {0, 0, 1920, 1080}, DIS_SCALE_ACTIVE_IMMEDIATELY};

	hccast_um_param_get(&umParam);

	if (umParam.full_screen_en) {
		CastUmSetAspectMode(DIS_TV_16_9, DIS_NORMAL_SCALE, DIS_SCALE_ACTIVE_IMMEDIATELY);
		CastUmSetDisZoom(&umZoom);
		g_umInst.iumDisMode = DIS_NORMAL_SCALE;
	} else {
		CastUmSetAspectMode(DIS_TV_16_9, DIS_PILLBOX, DIS_SCALE_ACTIVE_IMMEDIATELY);
		CastUmSetDisZoom(&umZoom);
		g_umInst.iumDisMode = DIS_PILLBOX;
	}

	return 0;
}

static int CastIumHidEventCallBack(unsigned int type, char *data, unsigned int len)
{
#ifdef CONFIG_HSVC_CAST_HID
	if (g_umInst.touchEnable) {
		if (type == HCCAST_HID_EVT_MOUSE || type == HCCAST_HID_EVT_TP_MULTI ||
			type == HCCAST_HID_EVT_FUNCKEY || type == HCCAST_HID_EVT_KEYBOARD) {
			write(g_umInst.hidGadgetTpFd, data, len);
		}
	}
#endif
	return 0;
}

static int CastAumHidEventCallBack(unsigned int type, char *data, unsigned int len)
{
#ifdef CONFIG_HSVC_CAST_HID
	if (g_umInst.touchEnable) {
		if (type == HCCAST_HID_EVT_TP_MULTI || type == HCCAST_HID_EVT_FUNCKEY) {
			hccast_aum_hid_feed(HCCAST_UM_HID_TP, data, len);
		} else if (type == HCCAST_HID_EVT_KEYBOARD) {
			hccast_aum_hid_feed(HCCAST_UM_HID_KEYBOARD, data, len);
		} else if (type == HCCAST_HID_EVT_MOUSE) {
			hccast_aum_hid_feed(HCCAST_UM_HID_MOUSE, data, len);
		}
	}
#endif
	return 0;
}

static int CastUmStartHidService(UmType umType)
{
#ifdef CONFIG_HSVC_CAST_HID
	Request request = { 0 };
	HsvcCastHidStartServiceReq *req = NULL;
	g_umInst.castHidId = SAMGR_GetIdentity(HSVC_CAST_HID_SERVICE, NULL);
	memset(&g_umInst.lastIumVideoInfo, 0, sizeof(HsvcCastHidSetVideoInfoReq));
	memset(&g_umInst.lastAumVideoInfo, 0, sizeof(HsvcCastHidSetVideoInfoReq));

	if (umType == UM_TYPE_IUM) {
		if (g_umInst.umProperty.ctrlDevice == HSVC_PROPERTY_CAST_HID_CTRL_DEVICE_TP) {
#ifdef __HCRTOS__
			g_umInst.hidGadgetTpFd = open("/dev/ffs-hid/ep1", O_RDWR);
#else
			g_umInst.hidGadgetTpFd = open("/dev/hidg0", O_RDWR);
#endif
			if (g_umInst.hidGadgetTpFd < 0) {
				hsvc_log(HSVC_LL_NOTICE, "Device open error");
				return -1;
			}
		} else {
		}
	}

	req = (HsvcCastHidStartServiceReq *)malloc(sizeof(HsvcCastHidStartServiceReq));
	if (!req)
		return -1;

	req->svc = umType == UM_TYPE_IUM ? HSVC_CAST_HID_SERVICE_IUM : HSVC_CAST_HID_SERVICE_AUM;
	req->channel = HSVC_CAST_HID_CHANNEL_USB;
	req->evtCallback = umType == UM_TYPE_IUM ? CastIumHidEventCallBack : CastAumHidEventCallBack;

	request.msgId = HSVC_CAST_HID_MSG_START_SERVICE;
	request.data = (void *)req;
	request.len = sizeof(*req);
	SAMGR_SendRequest((const Identity*)&g_umInst.castHidId, &request, NULL);
	hsvc_log(HSVC_LL_NOTICE, "%s", __func__);
#endif
	return 0;
}


static int CastUmStopHidService(void)
{
#ifdef CONFIG_HSVC_CAST_HID
	if (g_umInst.hidGadgetTpFd > 0) {
		close(g_umInst.hidGadgetTpFd);
		g_umInst.hidGadgetTpFd = -1;
	}

	if (g_umInst.hidGadgetKbdFd > 0) {
		close(g_umInst.hidGadgetKbdFd);
		g_umInst.hidGadgetKbdFd = -1;
	}

	Request request = { 0 };
	request.msgId = HSVC_CAST_HID_MSG_STOP_SERVICE;
	SAMGR_SendRequest((const Identity*)&g_umInst.castHidId, &request, NULL);
#endif	
	return 0;
}

static void CastUmSendSceneStopPlayingMsg(void)
{
	if (g_umInst.sceneId.serviceId != INVALID_SESSION_ID) {
		for (int i = 0; i < HSVC_CAST_SCENE_MAX; i++) {
			if (g_umInst.sceneType[i]) {
				g_umInst.sceneType[i] = 0;
				Request request = {0};
				request.msgId = HSVC_CAST_SCENE_STATE_UM_PLAY_STOPPED;
				request.data = (void *)i;
				SAMGR_SendRequest((const Identity *)&g_umInst.sceneId, &request, NULL);
			}
		}
	}
}

static void *CastUmSceneStopServiceThread(void *arg)
{
	(void)arg;

	pthread_mutex_lock(&g_umInst.umMtx);
	if (g_umInst.aumSvcStarted)
		CastUmStopAumService();
	if (g_umInst.iumSvcStarted)
		CastUmStopIumService();
	CastUmSendSceneStopPlayingMsg();
	g_umInst.sceneTid = 0;
	g_umInst.svcStopping = false;
	pthread_mutex_unlock(&g_umInst.umMtx);
	return NULL;
}

static int CastUmSceneStopService(void)
{
	if (g_umInst.sceneTid > 0) {
		printf("%s(), line:%d. Warn.\n", __func__, __LINE__);
		return 0;
	}

	g_umInst.svcStopping = true;
	
	pthread_attr_t attr;
	pthread_attr_init(&attr);
	pthread_attr_setstacksize(&attr, 0x2000);
	pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
	if (pthread_create(&g_umInst.sceneTid, &attr, CastUmSceneStopServiceThread, NULL) < 0) {
		printf("%s(), line:%d. Create thread fail.\n", __func__, __LINE__);
	}

	pthread_attr_destroy(&attr);
	return 0;
}

static void CastUmSceneNotifyCallback(Consumer *consumer, const Topic *topic, const Request *request)
{
	HsvcCastSceneNotifyTopic *notify = (HsvcCastSceneNotifyTopic *)request->data;
	(void)consumer;
	(void)topic;

	switch (notify->notifyType) {
	case HSVC_CAST_SCENE_SWITCHING: {
		if (notify->sceneType != HSVC_CAST_SCENE_UM) {
			pthread_mutex_lock(&g_umInst.umMtx);
			printf("Um recv switching type: %d.\n", notify->sceneType);
			if (g_umInst.switching) {
				printf("Um switching not stop playing.\n");
			} else {
				g_umInst.sceneType[notify->sceneType] = 1;
				if (g_umInst.aumSvcStarted || g_umInst.iumSvcStarted) {
					CastUmSceneStopService();
				} else {
					CastUmSendSceneStopPlayingMsg();
				}
			}
			pthread_mutex_unlock(&g_umInst.umMtx);
		}
		break;
	}

	case HSVC_CAST_SCENE_SWITCH_DONE: {
		if (notify->sceneType == HSVC_CAST_SCENE_UM) {
			printf("Um switch done.\n");
			g_umInst.switchDone = true;
		}
		break;
	}

	case HSVC_CAST_SCENE_SWITCH_FAIL: {
		if (notify->sceneType == HSVC_CAST_SCENE_UM) {
			printf("Um switch fail.\n");
			g_umInst.switchFail = true;
			g_umInst.switchDone = true;
		}
		break;
	}

	default:
		break;
	}
}

static void CastUmInitSceneSwitch(void)
{
	static int sceneSwitchInited = 0;
	Request request = {0};
	Topic topic = TOPIC_HSVC_CAST_SCENE_NOTIFY;

	if (sceneSwitchInited)
		return;

	g_umInst.sceneId = SAMGR_GetIdentity(HSVC_CAST_SCENE_SERVICE, NULL);
	if (g_umInst.sceneId.serviceId != INVALID_SESSION_ID) {
		request.msgId = HSVC_CAST_SCENE_REGISTER_SVC;
		request.data = (void *)HSVC_CAST_SCENE_UM;
		SAMGR_SendRequest((const Identity *)&g_umInst.sceneId, &request, NULL);
		Consumer c1 = { .identity = INVALID_IDENTITY, .Notify = CastUmSceneNotifyCallback };
		SAMGR_SubscribeTopic(&topic, &c1);
	}

	sceneSwitchInited = 1;
}

static int CastUmSceneSwitch(void)
{
	Request request = {0};

	if (g_umInst.sceneId.serviceId != INVALID_SESSION_ID) {
		pthread_mutex_lock(&g_umInst.umMtx);
		if (g_umInst.svcStopping) {
			pthread_mutex_unlock(&g_umInst.umMtx);
			return -1;
		}

		g_umInst.switching = true;
		g_umInst.switchDone = false;
		request.msgId = HSVC_CAST_SCENE_SWITCH_TO_UM;
		SAMGR_SendRequest((const Identity *)&g_umInst.sceneId, &request, NULL);
		pthread_mutex_unlock(&g_umInst.umMtx);
		while(!g_umInst.switchDone) {
			usleep(50000);
		}

		g_umInst.switching = false;
		if (g_umInst.switchFail) {
			printf("[%s] Not need switch.\n", __func__);
			g_umInst.switchFail = false;
			return -1;
		}
	}

	return 0;
}

static void CastUmAirNotifyCallback(Consumer *consumer, const Topic *topic, const Request *request)
{
	HsvcCastAirNotifyTopic *notify = (HsvcCastAirNotifyTopic *)request->data;
	(void)consumer;
	(void)topic;

	switch (notify->notifyType) {
	case HSVC_CAST_AIR_NOTIFY_MIRROR_PREPARE_STOP: {
		pthread_mutex_lock(&g_umInst.umMtx);
		if (g_umInst.iumSvcStarted) {
			CastUmStartIumService();
		}

		if (g_umInst.aumSvcStarted) {
			CastUmStartAumService();
		}
		pthread_mutex_unlock(&g_umInst.umMtx);
		break;
	}

	default:
		break;
	}
}

static void CastUmInitAirNotify(void)
{
	static int Inited = 0;
	Topic topic = TOPIC_HSVC_CAST_AIR_NOTIFY;

	if (Inited)
		return;

	g_umInst.airId = SAMGR_GetIdentity(HSVC_CAST_AIR_SERVICE, NULL);
	if (g_umInst.airId.serviceId != INVALID_SESSION_ID) {
		Consumer c1 = { .identity = INVALID_IDENTITY, .Notify = CastUmAirNotifyCallback };
		SAMGR_SubscribeTopic(&topic, &c1);
	}

	Inited = 1;
}

static void CastUmIcarNotifyCallback(Consumer *consumer, const Topic *topic, const Request *request)
{
	(void)consumer;
	(void)topic;
	HsvcCastIcarNotifyTopic *notify = (HsvcCastIcarNotifyTopic *)request->data;

	switch (notify->notifyType) {
	case HSVC_CAST_ICAR_NOTIFY_USB_DEVICE_REMOVE:
	case HSVC_CAST_ICAR_NOTIFY_WIRELESS_STOPPED: {
		pthread_mutex_lock(&g_umInst.umMtx);
		if (g_umInst.iumSvcStarted) {
			CastUmStartIumService();
		}

		if (g_umInst.aumSvcStarted) {
			CastUmStartAumService();
		}
		pthread_mutex_unlock(&g_umInst.umMtx);
		break;
	}
	default:
		break;
	}
}

static void CastUmInitIcarNotify(void)
{
	static int Inited = 0;
	Topic topic = TOPIC_HSVC_CAST_ICAR_NOTIFY;

	if (Inited)
		return;

	g_umInst.icarId = SAMGR_GetIdentity(HSVC_CAST_ICAR_SERVICE, NULL);
	if (g_umInst.icarId.serviceId != INVALID_SESSION_ID) {
		Consumer c1 = { .identity = INVALID_IDENTITY, .Notify = CastUmIcarNotifyCallback };
		SAMGR_SubscribeTopic(&topic, &c1);
	}

	Inited = 1;
}

static void CastIumSetDisRotate(int rotate, int enable)
{
	hudi_handle disHdl = NULL;

	if (hudi_display_open(&disHdl) == 0) {
		dis_rotate_t disRotate = {0};
		disRotate.distype = g_umInst.disSetting.disType;
		disRotate.enable = enable;
		disRotate.mirror_enable = 0;
		disRotate.angle = rotate;
		disRotate.layer = g_umInst.disSetting.disLayer;
		hudi_display_rotate_set(disHdl, &disRotate);
		hudi_display_close(disHdl);
		printf("set dis rotate done\n");
	}
}

static int CastIumGetDisRotate(int *disRotate)
{
	hudi_handle handle = NULL;
	dis_display_info_t displayInfo = {0};
	int rc;

	if (hudi_display_open(&handle))
		return -1;
	rc = hudi_display_info_get(handle, g_umInst.disSetting.disType,
		g_umInst.disSetting.disLayer, &displayInfo);
	hudi_display_close(handle);
	*disRotate = displayInfo.info.rotate_mode;
	return rc;
}

static int CastIumGetVideoInfo(int *width, int *height)
{
	dis_display_info_t mpInfo = {0};
	hudi_handle disHdl = NULL;

	if (hudi_display_open(&disHdl) == 0) {
		hudi_display_info_get(disHdl, g_umInst.disSetting.disType,
			g_umInst.disSetting.disLayer, &mpInfo);
		hudi_display_close(disHdl);
	}

	if ((!mpInfo.info.pic_height) || (!mpInfo.info.pic_width)) {
		printf("mpInfo param error.\n");
		return -1;
	}

	if ((mpInfo.info.rotate_mode == ROTATE_TYPE_90 || mpInfo.info.rotate_mode == ROTATE_TYPE_270)
		&& !mpInfo.info.use_de_rotate) {
		*width = mpInfo.info.pic_height;
		*height = mpInfo.info.pic_width;
	} else {
		*width = mpInfo.info.pic_width;
		*height = mpInfo.info.pic_height;
	}

	printf("video info: rotate=%d, w:%d, h:%d\n",
		   mpInfo.info.rotate_mode, *width, *height);

	return 0;
}

static void CastIumGetPictureArea(dis_area_t *srcRect)
{
	hudi_handle disHdl = NULL;

	if (hudi_display_open(&disHdl) == 0) {
		hudi_display_picture_area_get(disHdl, g_umInst.disSetting.disType, srcRect);
		hudi_display_close(disHdl);
	}

	printf("%s %d %d %d %d\n", __func__, srcRect->x, srcRect->y, srcRect->w, srcRect->h);
}

static void CastIumVscreenDetectEnable(int enable)
{
	int fd = -1;
	dis_miracast_vscreen_detect_param_t vscreenDetect = {0};

	fd = open("/dev/dis", O_RDWR);
	if (fd < 0)
		return;

	vscreenDetect.distype = g_umInst.disSetting.disType;
	vscreenDetect.layer = g_umInst.disSetting.disLayer;
	vscreenDetect.on = enable ? true : false;

	if (g_umInst.iumPhotoDetectEn)
		vscreenDetect.cast_photo_detect = true;

	ioctl(fd, DIS_SET_MIRACAST_VSRCEEN_DETECT, &vscreenDetect);
	close(fd);
}

static void *CastIumDisRotateTask(void *arg)
{
	while (g_umInst.iumRotateRun) {
		pthread_mutex_lock(&g_umInst.iumRotateMtx);
		if (g_umInst.iumDisRotate != -1 &&
			(CastUmGetTimeMsec() - g_umInst.iumFeedDataTick >= 200)) {
			CastIumSetDisRotate(g_umInst.iumDisRotate, 1);
			g_umInst.iumDisRotate = -1;
		}
		pthread_mutex_unlock(&g_umInst.iumRotateMtx);
		usleep(20 * 1000);
	}

	printf("%s exit!\n", __func__);
	return NULL;
}

static int CastIumScreenDetectHandle(int isVscreen)
{
	int srcW, srcH;
	float ratioPic = 0.0f;
	float ratioScr = 0.0f;
	dis_area_t screenRect = {0};
	int flipRotate = g_umInst.umProperty.flipParam.disRotateMode;
	dis_area_t pictureArea = {0};
	int picVdecW = 1920;
	int picVdecH = 1080;
	int disActiveMode = DIS_SCALE_ACTIVE_NEXTFRAME;
	UmZoom zoomInfo = {{0, 0, 1920, 1080}, {0, 0, 1920, 1080}, DIS_SCALE_ACTIVE_NEXTFRAME};
	hccast_um_param_t umParam;

	hccast_um_param_get(&umParam);
	CastUmGetScreenInfo(&screenRect);

	if (screenRect.w >= screenRect.h) {
		ratioScr = (float)screenRect.w / screenRect.h;
		srcH = screenRect.w;
		srcW = screenRect.h;
	} else {
		ratioScr = (float)screenRect.h / screenRect.w;
		srcW = screenRect.w;
		srcH = screenRect.h;
	}

	if (CastIumGetVideoInfo(&picVdecW, &picVdecH) < 0)
		return -1;

	pthread_mutex_lock(&g_umInst.iumRotateMtx);

	if (picVdecW >= picVdecH) {
		CastIumGetPictureArea(&pictureArea);

		if (pictureArea.h > (pictureArea.w + 8)) {
			printf("V_SCR\n");
			ratioPic = (float)pictureArea.h / pictureArea.w;

			if (flipRotate == ROTATE_TYPE_0 || flipRotate == ROTATE_TYPE_180) {
				zoomInfo.srcRect.x = 0;
				zoomInfo.srcRect.y = (pictureArea.x * 1080) / picVdecW;
				zoomInfo.srcRect.w = 1920;
				zoomInfo.srcRect.h = 1080 - 2 * zoomInfo.srcRect.y;

				if (umParam.full_screen_en == 0) {
					if (ratioScr > ratioPic) {
						int x = srcW * pictureArea.h / pictureArea.w;
						int pillboxDstW = x * 1920 / srcH;
						zoomInfo.dstRect.w = pillboxDstW;
						zoomInfo.dstRect.x = (1920 - zoomInfo.dstRect.w) / 2;
					} else {
						int x = srcH * pictureArea.w / pictureArea.h;
						int pillboxDstH = x * 1080 / srcW;
						zoomInfo.dstRect.h = pillboxDstH;
						zoomInfo.dstRect.y = (1080 - zoomInfo.dstRect.h) / 2;
					}
				}
			} else {
				zoomInfo.srcRect.x = (pictureArea.x * 1920) / picVdecW;
				zoomInfo.srcRect.y = 0;
				zoomInfo.srcRect.w = 1920 - 2 * zoomInfo.srcRect.x;
				zoomInfo.srcRect.h = 1080;

				if (umParam.full_screen_en == 0) {
					if (ratioScr > ratioPic) {
						int x = srcW * pictureArea.h / pictureArea.w;
						int pillboxDstW = x * 1920 / srcH;
						zoomInfo.dstRect.h = pillboxDstW * 1080 / 1920;
						zoomInfo.dstRect.y = (1080 - zoomInfo.dstRect.h) / 2;
					} else {
						int x = srcH * pictureArea.w / pictureArea.h;
						int pillboxDstH = x * 1080 / srcW;
						zoomInfo.dstRect.w = pillboxDstH * 1920 / 1080;
						zoomInfo.dstRect.x = (1920 - zoomInfo.dstRect.w) / 2;
					}
				}
			}

			g_umInst.iumDisRotate = (flipRotate + CastUmConvertUmRotateTypeToDrv(umParam.screen_rotate_en)) % 4;
			g_umInst.iumVdDisMode = DIS_NORMAL_SCALE;
			int disRotate;
			if (CastIumGetDisRotate(&disRotate) < 0) {
				printf("Get dis rotate error.\n");
				CastUmSetAspectMode(DIS_TV_16_9, g_umInst.iumVdDisMode, DIS_SCALE_ACTIVE_IMMEDIATELY);
				disActiveMode = DIS_SCALE_ACTIVE_IMMEDIATELY;
			} else {
				if (disRotate == g_umInst.iumDisRotate) {
					CastUmSetAspectMode(DIS_TV_16_9, g_umInst.iumVdDisMode, DIS_SCALE_ACTIVE_IMMEDIATELY);
					disActiveMode = DIS_SCALE_ACTIVE_IMMEDIATELY;
					g_umInst.iumDisRotate = -1;
				} else {
					CastUmSetAspectMode(DIS_TV_16_9, g_umInst.iumVdDisMode, DIS_SCALE_ACTIVE_NEXTFRAME);
					disActiveMode = DIS_SCALE_ACTIVE_NEXTFRAME;
				}
			}

			zoomInfo.activeMode = disActiveMode;
			CastUmSetDisZoom(&zoomInfo);
			g_umInst.iumPhotoVscreen = 1;
			g_umInst.iumDetectZoomed = 1;
			g_umInst.iumFeedDataTick = (int)CastUmGetTimeMsec();
		} else {
			printf("H_SCR\n");
			if (umParam.screen_rotate_auto)
				g_umInst.iumDisRotate = (flipRotate + ROTATE_TYPE_0) % 4;

			g_umInst.iumVdDisMode = DIS_PILLBOX;
			int disRotate;
			if (CastIumGetDisRotate(&disRotate) < 0) {
				printf("Get dis rotate error.\n");
				CastUmSetAspectMode(DIS_TV_16_9, g_umInst.iumVdDisMode, DIS_SCALE_ACTIVE_IMMEDIATELY);
				disActiveMode = DIS_SCALE_ACTIVE_IMMEDIATELY;
			} else {
				if (disRotate == g_umInst.iumDisRotate || g_umInst.iumDisRotate == -1) {
					CastUmSetAspectMode(DIS_TV_16_9, g_umInst.iumVdDisMode, DIS_SCALE_ACTIVE_IMMEDIATELY);
					disActiveMode = DIS_SCALE_ACTIVE_IMMEDIATELY;
					if (disRotate == g_umInst.iumDisRotate)
						g_umInst.iumDisRotate = -1;
				} else {
					CastUmSetAspectMode(DIS_TV_16_9, g_umInst.iumVdDisMode, DIS_SCALE_ACTIVE_NEXTFRAME);
				}
			}

			zoomInfo.activeMode = disActiveMode;
			CastUmSetDisZoom(&zoomInfo);
			g_umInst.iumDetectZoomed = 0;
			g_umInst.iumPhotoVscreen = 0;
			g_umInst.iumFeedDataTick = (int)CastUmGetTimeMsec();
		}
	} else {
		int expectDisRotate = (flipRotate + CastUmConvertUmRotateTypeToDrv(umParam.screen_rotate_en)) % 4;
		int disRotate;
		if (CastIumGetDisRotate(&disRotate) < 0) {
			printf("Get dis rotate error.\n");
			disActiveMode = DIS_SCALE_ACTIVE_IMMEDIATELY;
		} else {
			if (disRotate == expectDisRotate)
				disActiveMode = DIS_SCALE_ACTIVE_IMMEDIATELY;
			else
				disActiveMode = DIS_SCALE_ACTIVE_NEXTFRAME;
		}

		zoomInfo.activeMode = disActiveMode;
		CastUmSetDisZoom(&zoomInfo);
		g_umInst.iumDetectZoomed = 0;
		g_umInst.iumPhotoVscreen = 0;
	}

	pthread_mutex_unlock(&g_umInst.iumRotateMtx);
	return 0;
}

static void CastIumVscreenDetectStart(void)
{
	hccast_um_param_t umParam;
	hccast_um_param_get(&umParam);

	if ((umParam.screen_rotate_en == HCCAST_UM_SCREEN_ROTATE_90) ||
		(umParam.screen_rotate_en == HCCAST_UM_SCREEN_ROTATE_270)) {
		CastIumVscreenDetectEnable(1);
		g_umInst.iumBlackDetect = 1;
	} else {
		CastIumVscreenDetectEnable(0);
		g_umInst.iumBlackDetect = 0;
	}

	pthread_attr_t attr;
	pthread_attr_init(&attr);
	pthread_attr_setstacksize(&attr, 0x2000);
	g_umInst.iumRotateRun = 1;
	if (pthread_create(&g_umInst.rotateTid, &attr, CastIumDisRotateTask, NULL) < 0) {
		printf("Create CastIumDisRotateTask error.\n");
	}
	pthread_attr_destroy(&attr);
	printf("%s done.\n", __func__);
}

static void CastIumVscreenDetectStop(void)
{
	UmZoom zoomInfo = {{0, 0, 1920, 1080}, {0, 0, 1920, 1080}, DIS_SCALE_ACTIVE_IMMEDIATELY};

	g_umInst.iumRotateRun = 0;
	if (g_umInst.rotateTid > 0) {
		pthread_join(g_umInst.rotateTid, NULL);
		g_umInst.rotateTid = 0;
		CastUmSetDisZoom(&zoomInfo);
		CastIumVscreenDetectEnable(0);
		CastIumSetDisRotate(ROTATE_TYPE_0, 0);
		g_umInst.iumPhotoVscreen = 0;
		g_umInst.iumDetectZoomed = 0;
		g_umInst.iumFeedDataTick = -1;
		g_umInst.iumBlackDetect = 0;
		g_umInst.iumDisRotate = -1;
	}
	printf("%s done.\n", __func__);
}

static void CastIumEventProcess(int event, void *param1, void *param2)
{
	Topic topic = TOPIC_HSVC_CAST_UM_NOTIFY;
	HsvcCastUmNotifyTopic notify;
	UmZoom umZoom = {{0, 0, 1920, 1080}, {0, 0, 1920, 1080}, DIS_SCALE_ACTIVE_IMMEDIATELY};

	switch (event) {
	case HCCAST_IUM_EVT_DEVICE_ADD: {
		notify.notifyType = HSVC_CAST_UM_NOTIFY_IUM_CONNECTING;
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		break;
	}

	case HCCAST_IUM_EVT_DEVICE_REMOVE: {
		notify.notifyType = HSVC_CAST_UM_NOTIFY_IUM_DISCONNECTED;
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		break;
	}

	case HCCAST_IUM_EVT_MIRROR_START: {
		printf("%s(), line:%d. HCCAST_IUM_EVT_MIRROR_START\n", __func__, __LINE__);
		memcpy(&g_umInst.umZoomInfo, &umZoom, sizeof(UmZoom));
		if (CastUmSceneSwitch() < 0)
			break;
		notify.notifyType = HSVC_CAST_UM_NOTIFY_IUM_PREPARE_START;
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		CastUmWaitTriggerStartPlay(UM_TYPE_IUM);
		CastUmGetSystemFlipInfo();
		CastUmSubDisplayNotifyTopic(true);
		CastUmGetDisplayZoomInfo();
		CastUmStartHidService(UM_TYPE_IUM);
		g_umInst.iumFullScreen = g_umInst.umProperty.mirrorFullScreen;
		if (g_umInst.iumPhotoDetectEn)
			CastIumVscreenDetectStart();
		break;
	}

	case HCCAST_IUM_EVT_MIRROR_STOP: {
		printf("%s(), line:%d. HCCAST_IUM_EVT_MIRROR_STOP\n", __func__, __LINE__);
		notify.notifyType = HSVC_CAST_UM_NOTIFY_IUM_PREPARE_STOP;
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		CastUmWaitTriggerStopPlay();
		CastUmSubDisplayNotifyTopic(false);
		CastUmStopHidService();
		if (g_umInst.iumPhotoDetectEn)
			CastIumVscreenDetectStop();
		break;
	}

	case HCCAST_IUM_EVT_SAVE_UUID: {
		memcpy(g_umInst.umProperty.pairParam.uuid, param1, sizeof(g_umInst.umProperty.pairParam.uuid));
		int len = sizeof(HsvcPropertyPutReq) + sizeof(g_umInst.umProperty.pairParam);
		HsvcPropertyPutReq *req = (HsvcPropertyPutReq *)calloc(1, len);
		strncpy(req->name, PROP_UM_PAIR_PARAM, HSVC_PROPERTY_MAX_NAME_LEN);
		req->nameLen = strlen(PROP_UM_PAIR_PARAM);
		memcpy(req->value, &g_umInst.umProperty.pairParam, sizeof(g_umInst.umProperty.pairParam));
		req->valueLen = sizeof(g_umInst.umProperty.pairParam);
		
		Request request = { 0 };
		request.msgId = HSVC_PROPERTY_MSG_PUT;
		request.data = (void *)req;
		request.len = len;
		SAMGR_SendRequest((const Identity*)&g_umInst.propId, &request, NULL);

		request.msgId = HSVC_PROPERTY_MSG_SAVE;
		request.data = NULL;
		request.len = 0;
		SAMGR_SendRequest((const Identity *)&g_umInst.propId, &request, NULL);
		break;
	}

	case HCCAST_IUM_EVT_SAVE_PAIR_DATA: {
		char *pairBuf = (char*)param1;
		int len = (int)param2;

		if (len > sizeof(g_umInst.umProperty.pairParam.pairData)) {
			if (pairBuf)
				free(pairBuf);
			return -1;
		}
		g_umInst.umProperty.pairParam.pairDataLen = len;
		memcpy(g_umInst.umProperty.pairParam.pairData, pairBuf, len);

		len = sizeof(HsvcPropertyPutReq) + sizeof(g_umInst.umProperty.pairParam);
		HsvcPropertyPutReq *req = (HsvcPropertyPutReq *)calloc(1, len);
		strncpy(req->name, PROP_UM_PAIR_PARAM, HSVC_PROPERTY_MAX_NAME_LEN);
		req->nameLen = strlen(PROP_UM_PAIR_PARAM);
		memcpy(req->value, &g_umInst.umProperty.pairParam, sizeof(g_umInst.umProperty.pairParam));
		req->valueLen = sizeof(g_umInst.umProperty.pairParam);
		
		Request request = { 0 };
		request.msgId = HSVC_PROPERTY_MSG_PUT;
		request.data = (void *)req;
		request.len = len;
		SAMGR_SendRequest((const Identity*)&g_umInst.propId, &request, NULL);

		request.msgId = HSVC_PROPERTY_MSG_SAVE;
		request.data = NULL;
		request.len = 0;
		SAMGR_SendRequest((const Identity *)&g_umInst.propId, &request, NULL);

		if (pairBuf)
			free(pairBuf);
		break;
	}

	case HCCAST_IUM_EVT_GET_PAIR_DATA: {
		if (g_umInst.umProperty.pairParam.pairDataLen > 0) {
			char **pairBuf = (char**)param1;
			int *len = (int*)param2;
			if (pairBuf) {
				char *buf = malloc(g_umInst.umProperty.pairParam.pairDataLen);
				memcpy(buf, g_umInst.umProperty.pairParam.pairData, g_umInst.umProperty.pairParam.pairDataLen);
				*pairBuf = buf;
				if (len) 
					*len = g_umInst.umProperty.pairParam.pairDataLen;
			}
		}
		break;
	}

	case HCCAST_IUM_EVT_SET_DIS_ASPECT: {
		CastIumSetDisAspectMode();
		break;
	}

	case HCCAST_IUM_EVT_GET_ROTATION_INFO: {
		CastIumGetRotateInfo((hccast_ium_screen_mode_t*)param1, (hccast_um_rotate_info_t*)param2);
		break;
	}

	case HCCAST_IUM_EVT_GET_DEVIEW_INFO: {
		hccast_um_deview_t deviewInfo = {{0, 0, 1920, 1080}, {0, 0, 1920, 1080}, 0};
		if ((g_umInst.umProperty.zoomInfo.dstRect.x != 0)
			|| (g_umInst.umProperty.zoomInfo.dstRect.y != 0)
			|| (g_umInst.umProperty.zoomInfo.dstRect.w != 1920)
			|| (g_umInst.umProperty.zoomInfo.dstRect.h != 1080)) {
			deviewInfo.deview_en = 1;
			deviewInfo.src_rect.x = g_umInst.umProperty.zoomInfo.srcRect.x;
			deviewInfo.src_rect.y = g_umInst.umProperty.zoomInfo.srcRect.y;
			deviewInfo.src_rect.w = g_umInst.umProperty.zoomInfo.srcRect.w;
			deviewInfo.src_rect.h = g_umInst.umProperty.zoomInfo.srcRect.h;
			deviewInfo.dst_rect.x = g_umInst.umProperty.zoomInfo.dstRect.x;
			deviewInfo.dst_rect.y = g_umInst.umProperty.zoomInfo.dstRect.y;
			deviewInfo.dst_rect.w = g_umInst.umProperty.zoomInfo.dstRect.w;
			deviewInfo.dst_rect.h = g_umInst.umProperty.zoomInfo.dstRect.h;
		}
		memcpy(param1, &deviewInfo, sizeof(hccast_um_deview_t));
		break;
	}

	case HCCAST_IUM_EVT_CERT_INVALID: {
		printf("%s(), line:%d. HCCAST_IUM_EVT_CERT_INVALID\n", __func__, __LINE__);
		g_umInst.isDemo = true;
		notify.notifyType = HSVC_CAST_UM_NOTIFY_IUM_INVALID_CERT;
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		break;
	}

	case HCCAST_IUM_EVT_HID_CERT_INVALID: {
		printf("%s(), line:%d. HCCAST_IUM_EVT_HID_CERT_INVALID\n", __func__, __LINE__);
		g_umInst.isHidDemo = true;
		notify.notifyType = HSVC_CAST_UM_NOTIFY_IUM_HID_INVALID_CERT;
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		break;
	}

	case HCCAST_IUM_EVT_HIDM_CERT_INVALID: {
		printf("%s(), line:%d. HCCAST_IUM_EVT_HIDM_CERT_INVALID\n", __func__, __LINE__);
		g_umInst.isHidmDemo = true;
		notify.notifyType = HSVC_CAST_UM_NOTIFY_IUM_HIDM_INVALID_CERT;
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		break;
	}

	case HCCAST_IUM_EVT_MIRROR_SCREEN_DETECT: {
		int vscreen;
		if (param1) {
			vscreen = *(unsigned long*)param1;
			CastIumScreenDetectHandle(vscreen);
		}
		break;
	}

	default:
		break;
	}
}

extern void *mmz_malloc(int id, size_t size);
extern void mmz_free(int id, void *ptr);
static void CastAumUgpFree(void)
{
#ifdef __HCRTOS__
	if (g_umInst.aumUpgPropety.mmzMemUsed) {
		mmz_free(0, g_umInst.aumUpgPropety.upgradeBuf);
	} else {
		free(g_umInst.aumUpgPropety.upgradeBuf);
	}
#else
    UpgradeBufferFree(g_umInst.aumUpgPropety.upgradeBuf);
#endif
	g_umInst.aumUpgPropety.upgradeBuf = NULL;
}

static void *CastAumUpgAlloc(uint32_t size)
{
	void *ptr = NULL;
	g_umInst.aumUpgPropety.mmzMemUsed = false;
#ifdef __HCRTOS__
	ptr = (void*)malloc(size);
	if (!ptr) {
		ptr = (void*)mmz_malloc(0, size);
		g_umInst.aumUpgPropety.mmzMemUsed = true;
	}
#else
	ptr = UpgradeBufferAlloc(size);
#endif
	g_umInst.aumUpgPropety.upgradeBufSize = size;
    return ptr;
}

static int CastAumGetRotateInfo(hccast_aum_screen_mode_t *aumScreenMode, hccast_um_rotate_info_t *rotateInfo)
{
	rotate_type_e finalRotateAngle = ROTATE_TYPE_0;
	rotate_type_e setingAngle = ROTATE_TYPE_0;
	hccast_um_param_t umParam;
	int sysFlipRotate = g_umInst.umProperty.flipParam.disRotateMode;
	int sysFlipMirror = g_umInst.umProperty.flipParam.horizontalMirror;

	if (!aumScreenMode || !rotateInfo) {
		return -1;
	}

	memcpy(&umParam, &g_umInst.umParam, sizeof(hccast_um_param_t));

	if (!umParam.screen_rotate_en) {
		finalRotateAngle = sysFlipRotate % 4;
	} else {
		if ((umParam.screen_rotate_en == HCCAST_UM_SCREEN_ROTATE_90 \
			|| umParam.screen_rotate_en == HCCAST_UM_SCREEN_ROTATE_270) \
			&& umParam.screen_rotate_auto && aumScreenMode->mode) {
			finalRotateAngle = sysFlipRotate % 4;
		} else {
			setingAngle = CastUmConvertUmRotateTypeToDrv(umParam.screen_rotate_en);
			finalRotateAngle = (sysFlipRotate + setingAngle) % 4;
		}
	}

	rotateInfo->rotate_angle = CastUmConvertDrvRotateTypeToUm(finalRotateAngle);
	rotateInfo->flip_mode = CastUmConvertDrvFliptypeToUm(sysFlipMirror);

	return 0;
}

static int CastAumSetDisAspectMode(hccast_aum_screen_mode_t *screenMode)
{	
	rotate_type_e setingAngle = ROTATE_TYPE_0;
	rotate_type_e displayRotate = ROTATE_TYPE_0;
	int expectDisMode = DIS_PILLBOX;
	hccast_um_param_t umParam;
	UmZoom umZoom = {{0, 0, 1920, 1080}, {0, 0, 1920, 1080}, DIS_SCALE_ACTIVE_IMMEDIATELY};
	int sysFlipRotate = g_umInst.umProperty.flipParam.disRotateMode;
	int sysFlipMirror = g_umInst.umProperty.flipParam.horizontalMirror;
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

	CastUmGetScreenInfo(&screenRect);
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

	memcpy(&umParam, &g_umInst.umParam, sizeof(hccast_um_param_t));
	setingAngle = CastUmConvertUmRotateTypeToDrv(umParam.screen_rotate_en);

	if (!screenMode->mode) {
		ratio = (float)screenMode->screen_height / (float)screenMode->screen_width;
		if ((setingAngle == ROTATE_TYPE_270) || (setingAngle == ROTATE_TYPE_90)) {
			if (ratio > 1.8) {
				if (sysFlipRotate == ROTATE_TYPE_0 || sysFlipRotate == ROTATE_TYPE_180) {
					umZoom.srcRect.h = (screenMode->screen_width * 1920) / screenMode->screen_height;
					umZoom.srcRect.y = (1080 - umZoom.srcRect.h) / 2;
				} else {
					int tmp_h = (screenMode->screen_width * 1920) / screenMode->screen_height;
					umZoom.srcRect.w = tmp_h * 1920 / 1080;
					umZoom.srcRect.x = (1920 - umZoom.srcRect.w) / 2;
					umZoom.srcRect.h = 1080;
					umZoom.srcRect.y = 0;
				}
			} else {
				if (sysFlipRotate == ROTATE_TYPE_0 || sysFlipRotate == ROTATE_TYPE_180) {
					umZoom.srcRect.w = (screenMode->screen_height * 1080) / screenMode->screen_width;
					umZoom.srcRect.x = (1920 - umZoom.srcRect.w) / 2;
				} else {
					int tmp_w = (screenMode->screen_height * 1080) / screenMode->screen_width;
					umZoom.srcRect.h = tmp_w * 1080 / 1920;
					umZoom.srcRect.y = (1080 - umZoom.srcRect.h) / 2;
					umZoom.srcRect.w = 1920;
					umZoom.srcRect.x = 0;
				}
			}

			if (umParam.full_screen_en) {
				fullScreen = 1;
			} else {
				fullScreen = 0;

				if (ratioScr >= ratioPic) {
					if (sysFlipRotate == ROTATE_TYPE_0 || sysFlipRotate == ROTATE_TYPE_180) {
						umZoom.dstRect.w = ratioPic * 1920 / ratioScr;
						umZoom.dstRect.x = (1920 - umZoom.dstRect.w) / 2;
					} else { 
						umZoom.dstRect.h = ratioPic * 1080 / ratioScr;
						umZoom.dstRect.y = (1080 - umZoom.dstRect.h) / 2;
					}
				} else {
					if (sysFlipRotate == ROTATE_TYPE_0 || sysFlipRotate == ROTATE_TYPE_180) {
						umZoom.dstRect.h = ratioScr * 1080 / ratioPic;
						umZoom.dstRect.y = (1080 - umZoom.dstRect.h)/2;
					} else {
						umZoom.dstRect.w = ratioScr * 1920 / ratioPic;
						umZoom.dstRect.x = (1920 - umZoom.dstRect.w) / 2;
					}
				}
			}

			disMode = DIS_NORMAL_SCALE;
		} else {
			if (ratio < 1.8) {
				if (sysFlipRotate == ROTATE_TYPE_0 || sysFlipRotate == ROTATE_TYPE_180) {
					umZoom.srcRect.h = (screenMode->screen_height * 1080 * 1080) / 1920 / screenMode->screen_width;
					umZoom.srcRect.y = (1080 - umZoom.srcRect.h) / 2;

					umZoom.dstRect.w = screenMode->screen_width * scrHeight / screenMode->screen_height * 1920 / scrWidth;
					umZoom.dstRect.x = (1920 - umZoom.dstRect.w) / 2;
				} else {
					int tmp_h = (screenMode->screen_height * 1080 * 1080) / 1920 / screenMode->screen_width;
					umZoom.srcRect.w = tmp_h * 1920 / 1080;
					umZoom.srcRect.x = (1920 - umZoom.srcRect.w) / 2;
					umZoom.srcRect.h = 1080;
					umZoom.srcRect.y = 0;

					umZoom.dstRect.h = screenMode->screen_width * scrHeight / screenMode->screen_height * 1920 / scrWidth * 1080 / 1920;
					umZoom.dstRect.y = (1080 - umZoom.dstRect.h) / 2;
				}

				disMode = DIS_NORMAL_SCALE;
			} else {
				disMode = DIS_PILLBOX;
			}

			fullScreen = 0;
		}
	} else if (screenMode->mode) {
		ratio = (float)screenMode->screen_width / (float)screenMode->screen_height;
		if ((setingAngle == ROTATE_TYPE_180) || (setingAngle == ROTATE_TYPE_0) || umParam.screen_rotate_auto) {
			if (ratio > 1.8) {
				if (sysFlipRotate == ROTATE_TYPE_0 || sysFlipRotate == ROTATE_TYPE_180) {
					umZoom.srcRect.h = (screenMode->screen_height * 1920) / screenMode->screen_width;
					umZoom.srcRect.y = (1080 - umZoom.srcRect.h) / 2;
				} else {
					int tmp_h = (screenMode->screen_height * 1920) / screenMode->screen_width;
					umZoom.srcRect.w = tmp_h * 1920 / 1080; //when lcd is vscreen, height is trans to width.
					umZoom.srcRect.x = (1920 - umZoom.srcRect.w) / 2;
					umZoom.srcRect.h = 1080;
					umZoom.srcRect.y = 0;
				}
			} else {
				if (sysFlipRotate == ROTATE_TYPE_0 || sysFlipRotate == ROTATE_TYPE_180) {
					umZoom.srcRect.w = (screenMode->screen_width * 1080) / screenMode->screen_height;
					umZoom.srcRect.x = (1920 - umZoom.srcRect.w) / 2;
				} else {
					int tmp_w = (screenMode->screen_width * 1080) / screenMode->screen_height;
					umZoom.srcRect.h = tmp_w * 1080 / 1920; //when lcd is vscreen, height is trans to width.
					umZoom.srcRect.y = (1080 - umZoom.srcRect.h) / 2;
					umZoom.srcRect.w = 1920;
					umZoom.srcRect.x = 0;
				}
			}

			if (umParam.full_screen_en) {
				fullScreen = 1;
			} else {
				fullScreen = 0;

				if (ratioScr >= ratioPic) {
					if (sysFlipRotate == ROTATE_TYPE_0 || sysFlipRotate == ROTATE_TYPE_180) {
						umZoom.dstRect.w = ratioPic * 1920 / ratioScr;
						umZoom.dstRect.x = (1920 - umZoom.dstRect.w) / 2;
					} else { 
						umZoom.dstRect.h = ratioPic * 1080 / ratioScr;
						umZoom.dstRect.y = (1080 - umZoom.dstRect.h) / 2;
					}
				} else {
					if (sysFlipRotate == ROTATE_TYPE_0 || sysFlipRotate == ROTATE_TYPE_180) {
						umZoom.dstRect.h = ratioScr * 1080 / ratioPic;
						umZoom.dstRect.y = (1080 - umZoom.dstRect.h)/2;
					} else {
						umZoom.dstRect.w = ratioScr * 1920 / ratioPic;
						umZoom.dstRect.x = (1920 - umZoom.dstRect.w) / 2;
					}
				}
			}
	
			disMode = DIS_NORMAL_SCALE;
		} else {
			disMode = DIS_PILLBOX;
			fullScreen = 0;
		}
	}

	if (g_umInst.umParam.full_screen_en != g_umInst.aumFullScreen) {
		activeMode = DIS_SCALE_ACTIVE_IMMEDIATELY;
	}

	g_umInst.aumFullScreen = g_umInst.umParam.full_screen_en;
	CastUmSetAspectMode(DIS_TV_16_9, disMode, activeMode);
	umZoom.activeMode = activeMode;
	CastUmSetDisZoom(&umZoom);

	if (!umParam.screen_rotate_en) {
		displayRotate = (sysFlipRotate) % 4;
	} else {
		if (umParam.screen_rotate_auto && screenMode->mode) {
			displayRotate = sysFlipRotate % 4;
		} else {
			displayRotate = (sysFlipRotate + setingAngle) % 4;
		}
	}

#ifdef CONFIG_HSVC_CAST_HID
	Request request = {0};
	HsvcCastHidSetVideoInfoReq *req = {0};
	req = (HsvcCastHidSetVideoInfoReq *)calloc(1, sizeof(*req));
	if (!req)
		return -1;

	req->width = screenMode->screen_width;
	req->height = screenMode->screen_height;
	req->castType = HCCAST_HID_SERV_AUM;
	req->rotate = displayRotate;
	req->flip = sysFlipMirror;
	req->fullScreen = fullScreen ? 1 : 0;

	if (!memcmp(req, &g_umInst.lastAumVideoInfo, sizeof(HsvcCastHidSetVideoInfoReq))) {
		free(req);
		return 0;
	}
	memcpy(&g_umInst.lastAumVideoInfo, req, sizeof(HsvcCastHidSetVideoInfoReq));

	request.msgId = HSVC_CAST_HID_MSG_SET_VIDEO_INFO;
	request.data = (void *)req;
	request.len = sizeof(*req);
	SAMGR_SendRequest((const Identity*)&g_umInst.castHidId, &request, NULL);
#endif


	return 0;
}

static int CastAumGetDeviewInfo(hccast_um_deview_t *deviewInfo, hccast_aum_screen_mode_t *screenMode)
{
	rotate_type_e setingAngle = ROTATE_TYPE_0;
	hccast_um_param_t umParam;
	int sysFlipRotate = g_umInst.umProperty.flipParam.disRotateMode;
	float ratio;
	dis_area_t screenRect;
	int scrWidth;
	int scrHeight;
	float ratioPic = 0.0;
	float ratioScr = 0.0;

	if (!screenMode || !deviewInfo) {
		return -1;
	}

	CastUmGetScreenInfo(&screenRect);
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

	memcpy(&umParam, &g_umInst.umParam, sizeof(hccast_um_param_t));
	setingAngle = CastUmConvertUmRotateTypeToDrv(umParam.screen_rotate_en);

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

			if (umParam.full_screen_en) {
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
		if ((setingAngle == ROTATE_TYPE_180) || (setingAngle == ROTATE_TYPE_0) || umParam.screen_rotate_auto) {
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

			if (umParam.full_screen_en) {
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

static int64_t CastUmGetTimeMsec(void)
{
	struct timeval tv;
	gettimeofday(&tv, NULL);
	return (int64_t)tv.tv_sec * 1000 + tv.tv_usec / 1000;
}

static int CastAumEventProcess(int event, void *param1, void *param2)
{
	Topic topic = TOPIC_HSVC_CAST_UM_NOTIFY;
	HsvcCastUmNotifyTopic notify;
	static int skipInvalidSetingCount = 0;
	UmZoom umZoom = {{0, 0, 1920, 1080}, {0, 0, 1920, 1080}, DIS_SCALE_ACTIVE_IMMEDIATELY};
	static int screenLock = 0;
	static int needUnlock = 0;

	switch (event){
	case HCCAST_AUM_EVT_DEVICE_ADD: {
		if (CastUmSceneSwitch() < 0)
			break;
		notify.notifyType = HSVC_CAST_UM_NOTIFY_AUM_CONNECTING;
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		hccast_um_param_get(&g_umInst.umParam);
		g_umInst.aumFullScreen = -1;
		g_umInst.aumUpgPropety.aumUpgStatus = AUM_UPG_STATUS_IDLE;
		break;
	}

	case HCCAST_AUM_EVT_DEVICE_REMOVE: {
		notify.notifyType = HSVC_CAST_UM_NOTIFY_AUM_DISCONNECTED;
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		break;
	}

	case HCCAST_AUM_EVT_MIRROR_START: {
		printf("%s(), line:%d. HCCAST_AUM_EVT_MIRROR_START\n", __func__, __LINE__);
		memcpy(&g_umInst.umZoomInfo, &umZoom, sizeof(UmZoom));
		notify.notifyType = HSVC_CAST_UM_NOTIFY_AUM_PREPARE_START;
		g_umInst.settingRotateChange = false;
		screenLock = 0;
		needUnlock = 0;
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		CastUmWaitTriggerStartPlay(UM_TYPE_AUM);
		CastUmGetSystemFlipInfo();
		CastUmSubDisplayNotifyTopic(true);
		CastUmGetDisplayZoomInfo();
		CastUmStartHidService(UM_TYPE_AUM);
		break;
	}

	case HCCAST_AUM_EVT_MIRROR_STOP: {
		printf("%s(), line:%d. HCCAST_AUM_EVT_MIRROR_STOP\n", __func__, __LINE__);
		if (g_umInst.aumUpgPropety.upgradeBuf) {
			CastAumUgpFree();
		}
		notify.notifyType = HSVC_CAST_UM_NOTIFY_AUM_PREPARE_STOP;
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		CastUmWaitTriggerStopPlay();
		CastUmSubDisplayNotifyTopic(false);
		CastUmStopHidService();
		CastUmSetDisZoom(&umZoom);
		break;
	}

	case HCCAST_AUM_EVT_SET_SCREEN_ROTATE: {
		printf("%s(), line:%d. HCCAST_AUM_EVT_SET_SCREEN_ROTATE: %d\n", __func__, __LINE__, (int)param1);
		int setMirrorRotate = CastUmConvertUmRotateTypeToSeting((int)param1);

		if (g_umInst.settingRotateChange && (g_umInst.umProperty.mirrorRotate != setMirrorRotate)) {
			g_umInst.settingRotateChange = false;
			break;
		}

		g_umInst.umParam.screen_rotate_en = (int)param1;
		if (g_umInst.umProperty.mirrorRotate != setMirrorRotate) {
			g_umInst.umProperty.mirrorRotate = setMirrorRotate;
			Request request = { 0 };
			request.msgId = HSVC_PROPERTY_MSG_SET_CAST_MIRROR_ROTATE;
			request.data = (void *)g_umInst.umProperty.mirrorRotate;
			request.len = 0;
			SAMGR_SendRequest((const Identity*)&g_umInst.propId, &request, NULL);

			request.msgId = HSVC_PROPERTY_MSG_SAVE;
			request.data = NULL;
			request.len = 0;
			SAMGR_SendRequest((const Identity *)&g_umInst.propId, &request, NULL);
		}
		break;
	}

	case HCCAST_AUM_EVT_SET_AUTO_ROTATE: {
		//printf("%s(), line:%d. HCCAST_AUM_EVT_SET_AUTO_ROTATE: %d\n", __func__, __LINE__, (int)param1);
		int setMirrorAutoRotate = (int)param1;
		if (g_umInst.umProperty.mirrorAutoRotate != setMirrorAutoRotate) {
			g_umInst.umProperty.mirrorAutoRotate = setMirrorAutoRotate;
			Request request = { 0 };
			request.msgId = HSVC_PROPERTY_MSG_SET_CAST_MIRROR_AUTO_ROTATE;
			request.data = (void *)g_umInst.umProperty.mirrorAutoRotate;
			request.len = 0;
			SAMGR_SendRequest((const Identity*)&g_umInst.propId, &request, NULL);

			request.msgId = HSVC_PROPERTY_MSG_SAVE;
			request.data = NULL;
			request.len = 0;
			SAMGR_SendRequest((const Identity *)&g_umInst.propId, &request, NULL);
			g_umInst.umParam.screen_rotate_auto = (int)param1;
		}
		break;
	}

	case HCCAST_AUM_EVT_SET_FULL_SCREEN: {
		//printf("%s(), line:%d. HCCAST_AUM_EVT_SET_FULL_SCREEN: %d\n", __func__, __LINE__, (int)param1);
		int setFullScreen = (int)param1;
		if (g_umInst.umProperty.mirrorFullScreen != setFullScreen) {
			g_umInst.umProperty.mirrorFullScreen = setFullScreen;
			Request request = { 0 };
			request.msgId = HSVC_PROPERTY_MSG_SET_CAST_MIRROR_FULL_SCREEN;
			request.data = (void *)g_umInst.umProperty.mirrorFullScreen;
			request.len = 0;
			SAMGR_SendRequest((const Identity*)&g_umInst.propId, &request, NULL);

			request.msgId = HSVC_PROPERTY_MSG_SAVE;
			request.data = NULL;
			request.len = 0;
			SAMGR_SendRequest((const Identity *)&g_umInst.propId, &request, NULL);
			g_umInst.umParam.full_screen_en = (int)param1;
		}
		break;
	}

	case HCCAST_AUM_EVT_SET_DIS_ASPECT: {
		CastAumSetDisAspectMode((hccast_aum_screen_mode_t*)param1);	
		break;
	}
	
	case HCCAST_AUM_EVT_GET_ROTATION_INFO: {
		CastAumGetRotateInfo((hccast_aum_screen_mode_t*)param1, (hccast_um_rotate_info_t*)param2);
		if (needUnlock) {
			screenLock = 0;
			needUnlock = 0;
			notify.notifyType = HSVC_CAST_UM_NOTIFY_AUM_SCREEN_UNLOCK;
			SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
			CastUmSetDisplayOnoff(true);
		}
		break;
	}

	case HCCAST_AUM_EVT_GET_DEVIEW_INFO: {
		hccast_um_deview_t deviewInfo = {{0, 0, 1920, 1080}, {0, 0, 1920, 1080}, 0};
		if ((g_umInst.umProperty.zoomInfo.dstRect.x != 0)
			|| (g_umInst.umProperty.zoomInfo.dstRect.y != 0)
			|| (g_umInst.umProperty.zoomInfo.dstRect.w != 1920)
			|| (g_umInst.umProperty.zoomInfo.dstRect.h != 1080)) {
			deviewInfo.deview_en = 1;
			CastAumGetDeviewInfo(&deviewInfo, param2);
			int zoomx = g_umInst.umProperty.zoomInfo.dstRect.x;
			int zoomy = g_umInst.umProperty.zoomInfo.dstRect.y;
			int zoomw = g_umInst.umProperty.zoomInfo.dstRect.w;
			int zoomh = g_umInst.umProperty.zoomInfo.dstRect.h;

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

		memcpy(param1, &deviewInfo, sizeof(hccast_um_deview_t));
		break;
	}

	case HCCAST_AUM_EVT_CERT_INVALID: {
		printf("%s(), line:%d. HCCAST_AUM_EVT_CERT_INVALID\n", __func__, __LINE__);
		g_umInst.isDemo = true;
		notify.notifyType = HSVC_CAST_UM_NOTIFY_AUM_INVALID_CERT;
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		break;
	}

	case HCCAST_AUM_EVT_HID_CERT_INVALID: {
		printf("%s(), line:%d. HCCAST_AUM_EVT_HID_CERT_INVALID\n", __func__, __LINE__);
		g_umInst.isHidDemo = true;
		notify.notifyType = HSVC_CAST_UM_NOTIFY_AUM_HID_INVALID_CERT;
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		break;
	}

	case HCCAST_AUM_EVT_HIDM_CERT_INVALID: {
		printf("%s(), line:%d. HCCAST_AUM_EVT_HIDM_CERT_INVALID\n", __func__, __LINE__);
		g_umInst.isHidmDemo = true;
		notify.notifyType = HSVC_CAST_UM_NOTIFY_AUM_HIDM_INVALID_CERT;
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		break;
	}

	case HCCAST_AUM_EVT_GET_UPGRADE_BUF: {
		hccast_aum_upg_bi_t *bi = (hccast_aum_upg_bi_t *)param1;
		if (bi)
		{
			bi->buf = g_umInst.aumUpgPropety.upgradeBuf = (char *)CastAumUpgAlloc(bi->len);
		}
		break;
	} 

	case HCCAST_AUM_EVT_UPG_DOWNLOAD_PROGRESS: {
		int getDataLen;
		int totalDataLen ;
		int64_t timeMsec;
		if (AUM_UPG_STATUS_IDLE == g_umInst.aumUpgPropety.aumUpgStatus) {
			notify.notifyType = HSVC_CAST_UM_NOTIFY_AUM_START_UPGRADE;
			SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
			g_umInst.aumUpgPropety.aumUpgStatus = AUM_UPG_STATUS_DOWNLOAD;
		} else if (AUM_UPG_STATUS_DOWNLOAD == g_umInst.aumUpgPropety.aumUpgStatus) {
			getDataLen = (int)param1;
			totalDataLen = (int)param2;
			notify.notifyType = HSVC_CAST_UM_NOTIFY_AUM_UPG_DOWNLOAD_PROGRESS;
			notify.value = getDataLen * 100 / totalDataLen;
			timeMsec = CastUmGetTimeMsec();
			if ((timeMsec - g_umInst.aumUpgPropety.msecBackup >= 25) || (notify.value == 100)) {
				g_umInst.aumUpgPropety.msecBackup = timeMsec;
				SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
				printf("download %d%%\n", notify.value);
			}
		}
		break;
	}

	case HCCAST_AUM_EVT_GET_UPGRADE_DATA: {
		if (AUM_UPG_STATUS_DOWNLOAD == g_umInst.aumUpgPropety.aumUpgStatus)
		{
			g_umInst.aumUpgPropety.aumUpgStatus = AUM_UPG_STATUS_BURNING;
			int notifyLen = 0;
			int length = 0;
			
			if (HSVC_CAST_UM_APKUPG_SAVE_TYPE_FILE == g_umInst.aumUpgPropety.saveType) {
				length = strlen(APKUPGRADE_DOWN_FILE);
			}
			notifyLen = sizeof(HsvcCastUmNotifyTopic) + length + 1;
			HsvcCastUmNotifyTopic *pNotify = (HsvcCastUmNotifyTopic*)malloc(notifyLen);
			memset(pNotify, 0, notifyLen);
			pNotify->notifyType = HSVC_CAST_UM_NOTIFY_AUM_UPLOAD_DATA_FINISH;
			if (HSVC_CAST_UM_APKUPG_SAVE_TYPE_MEM == g_umInst.aumUpgPropety.saveType) {
				pNotify->saveBuff.data = g_umInst.aumUpgPropety.upgradeBuf;
				pNotify->saveBuff.size = g_umInst.aumUpgPropety.upgradeBufSize;
			} else {
				if (length) {
					pNotify->length = length + 1;
					memcpy(pNotify->saveFile, APKUPGRADE_DOWN_FILE, pNotify->length);
				#ifdef __linux__
					UpgradeBufferSync();
				#endif
				}
			}
			
			SAMGR_Publish(&topic, (uint8_t *)pNotify, notifyLen);
			free(pNotify);
		}
		break;
	}

	case HCCAST_AUM_EVT_SCREEN_LOCK: {
		unsigned int lock = (unsigned int)param1;
		if (lock == 0) {
			if (screenLock) {
				needUnlock = 1;
			}
		} else {
			if (!screenLock) {
				screenLock = 1;
				notify.notifyType = HSVC_CAST_UM_NOTIFY_AUM_SCREEN_LOCK;
				SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
				CastUmSetDisplayOnoff(false);
			}
		}

		break;
	}

	default:
		break;
	}
}

static void CastUmPropertyNotifyCallback(Consumer *consumer, const Topic *topic, const Request *request)
{
	HsvcPropertyNotifyTopic *notify = (HsvcPropertyNotifyTopic *)request->data;
	(void)consumer;
	(void)topic;

	int16 msgType = notify->msgType;
	if (msgType == HSVC_PROPERTY_MSG_SET_CAST_MIRROR_ROTATE) {
		if (g_umInst.umProperty.mirrorRotate != (unsigned int)notify->value) {
			g_umInst.umProperty.mirrorRotate = (unsigned int)notify->value;
			if (g_umInst.umPlaying) {
				g_umInst.settingRotateChange = true;
				CastUmSetRotateInfo();
				hccast_um_reset_video();
			}
		}
	} else if (msgType == HSVC_PROPERTY_MSG_SET_CAST_MIRROR_FULL_SCREEN) {
		if (g_umInst.umProperty.mirrorFullScreen != (unsigned int)notify->value) {
			g_umInst.umProperty.mirrorFullScreen = (unsigned int)notify->value;
			if (g_umInst.umPlaying) {
				CastUmSetRotateInfo();
				hccast_um_reset_video();
			}
		}
	} else if (msgType == HSVC_PROPERTY_MSG_SET_CAST_MIRROR_AUTO_ROTATE) {
		if (g_umInst.umProperty.mirrorAutoRotate != (unsigned int)notify->value) {
			g_umInst.umProperty.mirrorAutoRotate = (unsigned int)notify->value;
			if (g_umInst.umPlaying) {
				CastUmSetRotateInfo();
				hccast_um_reset_video();
			}
		}
	}
}

static void CastUmGetPropertyCallback(const Request *request, const Response *response)
{
	uint16_t msgId = request->msgId;
	if (msgId == HSVC_PROPERTY_MSG_GET) {
		if (response->data == NULL) {
			int len = sizeof(HsvcPropertyPutReq) + sizeof(g_umInst.umProperty.pairParam);
			HsvcPropertyPutReq *req = (HsvcPropertyPutReq *)calloc(1, len);
			strncpy(req->name, PROP_UM_PAIR_PARAM, HSVC_PROPERTY_MAX_NAME_LEN);
			req->nameLen = strlen(PROP_UM_PAIR_PARAM);
			req->valueLen = sizeof(g_umInst.umProperty.pairParam);

			Request request = { 0 };
			request.msgId = HSVC_PROPERTY_MSG_PUT;
			request.data = (void *)req;
			request.len = len;
			SAMGR_SendRequest((const Identity*)&g_umInst.propId, &request, NULL);

			request.msgId = HSVC_PROPERTY_MSG_SAVE;
			request.data = NULL;
			request.len = 0;
			SAMGR_SendRequest((const Identity *)&g_umInst.propId, &request, NULL);
		} else {
			HsvcPropertyGetResp *resp = (HsvcPropertyGetResp *)response->data;
			memcpy(&g_umInst.umProperty.pairParam, resp->value, sizeof(IumPairParam));
		}
	} else if (msgId == HSVC_PROPERTY_MSG_GET_CAST_MIRROR_ROTATE) {
		g_umInst.umProperty.mirrorRotate = (unsigned int)response->data;
	} else if (msgId == HSVC_PROPERTY_MSG_GET_CAST_MIRROR_AUTO_ROTATE) {
		g_umInst.umProperty.mirrorAutoRotate = (unsigned int)response->data;
	} else if (msgId == HSVC_PROPERTY_MSG_GET_CAST_MIRROR_FULL_SCREEN) {
		g_umInst.umProperty.mirrorFullScreen = (unsigned int)response->data;
	} else if (msgId == HSVC_PROPERTY_MSG_GET_SYSTEM_PRODUCT_ID) {
		strncpy(g_umInst.umProperty.productId, response->data, sizeof(g_umInst.umProperty.productId));
	} else if (msgId == HSVC_PROPERTY_MSG_GET_SYSTEM_FIRMWARE_VER) {
		g_umInst.umProperty.firmwareVer = (unsigned int)response->data;
	} else if (msgId == HSVC_PROPERTY_MSG_GET_CAST_HID_CTRL_DEVICE) {
		g_umInst.umProperty.ctrlDevice = (unsigned int)response->data;
	}
}

static int CastUmInitProperty(void)
{
	if (g_umInst.propId.serviceId == INVALID_INDEX) {
		g_umInst.propId = SAMGR_GetIdentity(HSVC_PROPERTY_SERVICE, NULL);
		Topic topic = TOPIC_HSVC_PROPERTY_NOTIFY;
		Consumer c1 = { .identity = INVALID_IDENTITY, .Notify = CastUmPropertyNotifyCallback };
		SAMGR_SubscribeTopic(&topic, &c1);

		Request request = { 0 };
		request.msgId = HSVC_PROPERTY_MSG_GET;

		HsvcPropertyGetReq *req = (HsvcPropertyGetReq *)calloc(1, sizeof(HsvcPropertyGetReq));
		strncpy(req->name, PROP_UM_PAIR_PARAM, HSVC_PROPERTY_MAX_NAME_LEN);
		req->nameLen = strlen(PROP_UM_PAIR_PARAM);
		request.data = req;
		request.len = sizeof(HsvcPropertyGetReq);
		SAMGR_SendRequestSync((const Identity*)&g_umInst.propId, &request, CastUmGetPropertyCallback);

		memset(&request, 0, sizeof(request));
		request.msgId = HSVC_PROPERTY_MSG_GET_CAST_MIRROR_ROTATE;
		SAMGR_SendRequestSync((const Identity*)&g_umInst.propId, &request, CastUmGetPropertyCallback);
		request.msgId = HSVC_PROPERTY_MSG_GET_CAST_MIRROR_AUTO_ROTATE;
		SAMGR_SendRequestSync((const Identity*)&g_umInst.propId, &request, CastUmGetPropertyCallback);
		request.msgId = HSVC_PROPERTY_MSG_GET_CAST_MIRROR_FULL_SCREEN;
		SAMGR_SendRequestSync((const Identity*)&g_umInst.propId, &request, CastUmGetPropertyCallback);
		request.msgId = HSVC_PROPERTY_MSG_GET_SYSTEM_PRODUCT_ID;
		SAMGR_SendRequestSync((const Identity*)&g_umInst.propId, &request, CastUmGetPropertyCallback);
		request.msgId = HSVC_PROPERTY_MSG_GET_SYSTEM_FIRMWARE_VER;
		SAMGR_SendRequestSync((const Identity*)&g_umInst.propId, &request, CastUmGetPropertyCallback);
		request.msgId = HSVC_PROPERTY_MSG_GET_CAST_HID_CTRL_DEVICE;
		SAMGR_SendRequestSync((const Identity*)&g_umInst.propId, &request, CastUmGetPropertyCallback);
	}

	return 0;
}

static void CastUmPropertyFactoryReset(void)
{
	int len = sizeof(HsvcPropertyPutReq) + sizeof(g_umInst.umProperty.pairParam);
	HsvcPropertyPutReq *req = (HsvcPropertyPutReq *)calloc(1, len);
	strncpy(req->name, PROP_UM_PAIR_PARAM, HSVC_PROPERTY_MAX_NAME_LEN);
	req->nameLen = strlen(PROP_UM_PAIR_PARAM);
	req->valueLen = sizeof(g_umInst.umProperty.pairParam);
	memset(&g_umInst.umProperty.pairParam, 0, sizeof(IumPairParam));
	memcpy(req->value, &g_umInst.umProperty.pairParam, sizeof(g_umInst.umProperty.pairParam));

	Request request = { 0 };
	request.msgId = HSVC_PROPERTY_MSG_PUT;
	request.data = (void *)req;
	request.len = len;
	SAMGR_SendRequest((const Identity*)&g_umInst.propId, &request, NULL);

	request.msgId = HSVC_PROPERTY_MSG_SAVE;
	request.data = NULL;
	request.len = 0;
	SAMGR_SendRequest((const Identity *)&g_umInst.propId, &request, NULL);
}

#ifdef CONFIG_HSVC_CAST_UM_SLAVE
static unsigned char CastUmSlaveGetPort(void)
{
	int np;
	unsigned int portNum = 0xFF;

	np = fdt_node_probe_by_path("/hcrtos/usb_slave_port");
	if (np >= 0)
		fdt_get_property_u_32_index(np, "port_num", 0, &portNum);

	if ((0 == portNum) || (1 == portNum))
		return (unsigned char)portNum;

	return -1;
}
#endif

static int CastUmStartIumService(void)
{
	CastUmInitProperty();
	CastUmInitSceneSwitch();
	CastUmInitAirNotify();
	CastUmInitIcarNotify();
	CastUmSetRotateInfo();
	sem_init(&g_umInst.iumStartPlaySem, 0, 0);
	sem_init(&g_umInst.iumStopPlaySem, 0, 0);

#ifdef CONFIG_HSVC_CAST_HID
	hccast_ium_set_hid_onoff(1);
#endif
	if (hccast_ium_start(g_umInst.umProperty.pairParam.uuid, CastIumEventProcess) < 0) {
		printf("%s(), line:%d. start fail.\n", __func__, __LINE__);
		return -EINVAL;
	}

#ifdef CONFIG_HSVC_CAST_UM_SLAVE
	{
		hccast_um_dev_type_e gadgetType = HCCAST_UM_DEV_IUM;
#ifdef CONFIG_HSVC_CAST_UM_UAC_GADGET
#ifdef CONFIG_HSVC_CAST_HID
		gadgetType = HCCAST_UM_DEV_IUM_UAC_HID;
#else
		gadgetType = HCCAST_UM_DEV_IUM_UAC;
#endif
#endif
		g_umInst.slavePort = CastUmSlaveGetPort();
		if (g_umInst.slavePort != -1) {
			if (hccast_ium_slave_start(g_umInst.slavePort, get_udc_name(g_umInst.slavePort), gadgetType) < 0) {
				printf("%s(), line:%d. ium slave start fail.\n", __func__, __LINE__);
			}
		}
	}
#endif

	return 0;
}

static int CastUmStartAumService(void)
{
	hccast_aum_param_t aumParam = {0};

	CastUmInitProperty();
	CastUmInitSceneSwitch();
	CastUmInitAirNotify();
	CastUmInitIcarNotify();
	CastUmSetRotateInfo();
	sem_init(&g_umInst.aumStartPlaySem, 0, 0);
	sem_init(&g_umInst.aumStopPlaySem, 0, 0);

	snprintf(aumParam.apk_url, sizeof(aumParam.apk_url), "%s", CONFIG_HSVC_AUM_PACKAGE_URL);
	snprintf(aumParam.fw_url, sizeof(aumParam.fw_url), "%s", g_umInst.aumArgs.apkConfigUrl);

	//product id
	if (strlen(g_umInst.aumArgs.productId) != 0)
		snprintf(aumParam.product_id, sizeof(aumParam.product_id), "%s", g_umInst.aumArgs.productId);
	else
		snprintf(aumParam.product_id, sizeof(aumParam.product_id), "%s", g_umInst.umProperty.productId);

	//aoa desc
	if (strlen(g_umInst.aumArgs.aoaDesc) != 0)
		snprintf(aumParam.aoa_desc, sizeof(aumParam.aoa_desc), "%s", g_umInst.aumArgs.aoaDesc);
	else
		snprintf(aumParam.aoa_desc, sizeof(aumParam.aoa_desc), "%s", CONFIG_HSVC_AUM_AOA_DESC);

	//firmware ver
	if (g_umInst.aumArgs.firmwareVer != 0)
		aumParam.fw_version = g_umInst.aumArgs.firmwareVer;
	else	
		aumParam.fw_version = g_umInst.umProperty.firmwareVer;
#ifdef CONFIG_HSVC_CAST_HID
	hccast_aum_hid_enable(1);
#endif
	if (hccast_aum_start(&aumParam, CastAumEventProcess) < 0) {
		printf("%s(), line:%d. start fail\n", __func__, __LINE__);
		return -EINVAL;
	}

#ifdef CONFIG_HSVC_CAST_UM_SLAVE
	{
		hccast_um_dev_type_e gadgetType = HCCAST_UM_DEV_IUM;
#ifdef CONFIG_HSVC_CAST_UM_UAC_GADGET
#ifdef CONFIG_HSVC_CAST_HID
		gadgetType = HCCAST_UM_DEV_IUM_UAC_HID;
#else
		gadgetType = HCCAST_UM_DEV_IUM_UAC;
#endif
#endif
		g_umInst.slavePort = CastUmSlaveGetPort();
		if (g_umInst.slavePort != -1) {
			if (hccast_aum_slave_start(g_umInst.slavePort, get_udc_name(g_umInst.slavePort), gadgetType) < 0) {
				printf("%s(), line:%d. aum slave start fail.\n", __func__, __LINE__);
			}
		}
	}
#endif

	return 0;
}


static int CastUmStopIumService(void)
{
	sem_post(&g_umInst.iumStartPlaySem);
	sem_post(&g_umInst.iumStopPlaySem);
#ifdef CONFIG_HSVC_CAST_UM_SLAVE
	if ((0 == g_umInst.slavePort) || (1 == g_umInst.slavePort))
		hccast_ium_slave_stop(g_umInst.slavePort);
	g_umInst.slavePort = -1;
#endif
	hccast_ium_stop();
	sem_destroy(&g_umInst.iumStartPlaySem);
	sem_destroy(&g_umInst.iumStopPlaySem);
	return 0;
}

static int CastUmStopAumService(void)
{
	sem_post(&g_umInst.aumStartPlaySem);
	sem_post(&g_umInst.aumStopPlaySem);
#ifdef CONFIG_HSVC_CAST_UM_SLAVE
#if defined(CONFIG_HSVC_CAST_UM_UAC_GADGET)
	if ((0 == g_umInst.slavePort) || (1 == g_umInst.slavePort))
		hccast_aum_slave_stop(g_umInst.slavePort);
	g_umInst.slavePort = -1;
#endif
#endif
	hccast_aum_stop();
	sem_destroy(&g_umInst.aumStartPlaySem);
	sem_destroy(&g_umInst.aumStopPlaySem);
	return 0;
}

static int CastUmInitService(void)
{
	hccast_um_init();
	if (hccast_um_init() < 0) {
		printf("%s(), line:%d. hccast_um_init() fail!\n", __func__, __LINE__);
		return -1;
	}
	
	hccast_ium_init(CastIumEventProcess);
	hccast_aum_init(CastAumEventProcess);
#if defined(CONFIG_HSVC_CAST_HID_SINGLE_TOUCH) || defined(CONFIG_HSVC_CAST_HID_MULTI_TOUCH)
	hccast_ium_hid_init();
	hccast_aum_hid_init();
#endif

#ifdef CONFIG_HSVC_CAST_HID_MULTI_TOUCH
	hccast_ium_hidm_init();
	hccast_aum_hidm_init();
#endif

	CastUmInstanceInit();
	return 0;
}

static void CastUmCloseSession(int32_t sessionId, void *cookie)
{
	pthread_mutex_lock(&g_umInst.umMtx);
	if (g_umInst.aumSvcStarted) {
		g_umInst.aumSvcStarted = false;
		CastUmStopAumService();
		printf("%s(), line:%d. Stop Aum done!\n", __func__, __LINE__);
	}

	if (g_umInst.iumSvcStarted) {
		g_umInst.iumSvcStarted = false;
		CastUmStopIumService();
		printf("%s(), line:%d. Stop Ium done!\n", __func__, __LINE__);
	}

	g_umInst.umType = UM_TYPE_NONE;
	g_umInst.umPlaying = false;
	pthread_mutex_unlock(&g_umInst.umMtx);
}

static int CastUmOpenSession(int sessionId)
{
	if (sessionId == INVALID_SESSION_ID)
		return -EINVAL;

	CastGetSndDevsParam(&g_avSndDevs);
	hccast_com_audsink_set(g_avSndDevs);
	Binder binder = {
		.OnSessionClosed = CastUmCloseSession,
		.cookie = NULL,
	};
	SAMGR_AddSessionBinder(sessionId, &binder, "CastUm");
	return 0;
}

static const char *GetName(Service *service)
{
	(void)service;
	return HSVC_CAST_UM_SERVICE;
}

static BOOL Initialize(Service *service, Identity identity)
{
	(void)service;
	(void)identity;
	Topic topic = TOPIC_HSVC_CAST_UM_NOTIFY;
	SAMGR_AddTopic(&topic);
	CastUmInitService();
	return TRUE;
}

static void CastUmSetMultiDis(HsvcMultiDisSetting *disSet)
{
	hccast_um_video_config_t video_config;

	if (VIDEO_PBP_OFF == disSet->pbpMode)
		video_config.video_pbp_mode = HCCAST_UM_VIDEO_PBP_OFF;
	else if (VIDEO_PBP_2P_ON == disSet->pbpMode)
		video_config.video_pbp_mode = HCCAST_UM_VIDEO_PBP_2P_ON;
	else
		video_config.video_pbp_mode = HCCAST_UM_VIDEO_PBP_MULTI_SCREEN_ON;

	if (VIDEO_PBP_SCREEN_ALL == disSet->screenMode)
		video_config.video_pbp_screen = HCCAST_UM_VIDEO_PBP_SCREEN_ALL;
	else if (VIDEO_PBP_SCREEN_PRIMARY == disSet->screenMode)
		video_config.video_pbp_screen = HCCAST_UM_VIDEO_PBP_SCREEN_PRIMARY;
	else
		video_config.video_pbp_screen = HCCAST_UM_VIDEO_PBP_SCREEN_SECONDARY;

	video_config.video_dis_type = DIS_TYPE_HD == disSet->disType ?
			HCCAST_UM_VIDEO_DIS_TYPE_HD : HCCAST_UM_VIDEO_DIS_TYPE_UHD;

	video_config.video_dis_layer = DIS_LAYER_MAIN == disSet->disLayer ?
			HCCAST_UM_VIDEO_DIS_LAYER_MAIN : HCCAST_UM_VIDEO_DIS_LAYER_AUXP;

	hccast_um_video_config_set(&video_config);
}

static BOOL MessageHandle(Service *service, Request *msg)
{
	int32_t sessionId = (int32_t)msg->msgValue;

	(void)service;
	switch (msg->msgId) {
	case HSVC_CAST_UM_MSG_OPEN_SESSION: {
		GetMultiDisSetting(MULTI_DIS_CAST_USB, &g_umInst.disSetting);
		CastUmSetMultiDis(&g_umInst.disSetting);

		int ret = CastUmOpenSession(sessionId);
		Response response = { .data = (void *)ret, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	
	case HSVC_CAST_UM_MSG_START_IUM_SVC: {
		pthread_mutex_lock(&g_umInst.umMtx);
		if (!g_umInst.iumSvcStarted) {
			CastUmStartIumService();
			g_umInst.iumSvcStarted = true;
		}
		pthread_mutex_unlock(&g_umInst.umMtx);
		break;
	}

	case HSVC_CAST_UM_MSG_START_AUM_SVC: {
		pthread_mutex_lock(&g_umInst.umMtx);
		if (!g_umInst.aumSvcStarted) {
			CastUmStartAumService();
			g_umInst.aumSvcStarted = true;
		}
		pthread_mutex_unlock(&g_umInst.umMtx);
		break;
	}

	case HSVC_CAST_UM_MSG_STOP_IUM_SVC: {
		pthread_mutex_lock(&g_umInst.umMtx);
		if (g_umInst.iumSvcStarted) {
			CastUmStopIumService();
			g_umInst.iumSvcStarted = false;
		}
		pthread_mutex_unlock(&g_umInst.umMtx);
		break;
	}

	case HSVC_CAST_UM_MSG_STOP_AUM_SVC: {
		pthread_mutex_lock(&g_umInst.umMtx);
		if (g_umInst.aumSvcStarted) {
			CastUmStopAumService();
			g_umInst.aumSvcStarted = false;
		}
		pthread_mutex_unlock(&g_umInst.umMtx);
		break;
	}

	case HSVC_CAST_UM_MSG_STOP_PLAYING: {
		printf("%s(Um), line:%d. Recv stop playing.\n", __func__, __LINE__);
		CastUmStopPlaying();
		break;
	}

	case HSVC_CAST_UM_MSG_TRIGGER_START_PLAY: {
		printf("%s(Um), line:%d. Recv trigger start play.\n", __func__, __LINE__);
		if (g_umInst.umType == UM_TYPE_IUM)
			sem_post(&g_umInst.iumStartPlaySem);
		else if (g_umInst.umType == UM_TYPE_AUM)
			sem_post(&g_umInst.aumStartPlaySem);
		break;
	}

	case HSVC_CAST_UM_MSG_TRIGGER_STOP_PLAY: {
		printf("%s(Um), line:%d. Recv trigger stop play.\n", __func__, __LINE__);
		if (g_umInst.umType == UM_TYPE_IUM)
			sem_post(&g_umInst.iumStopPlaySem);
		else if (g_umInst.umType == UM_TYPE_AUM)
			sem_post(&g_umInst.aumStopPlaySem);
		g_umInst.umType = UM_TYPE_NONE;
		break;
	}

	case HSVC_CAST_UM_MSG_SET_AUM_ARGS: {
		CastUmSetAumArgs((HsvcCastUmSetAumArgsReq *)msg->data);
		Response response = { .data = (void *)NULL, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_CAST_UM_MSG_GET_AUM_ARGS: {
		HsvcCastUmGetAumArgsResp *resp;
		resp = CastUmGetAumArgs();
		if (resp == NULL)
			break;
		Response response = {.data = resp, .len = sizeof(HsvcCastUmGetAumArgsResp)};
		SAMGR_SendResponse(msg, &response);
		break;
		break;
	}

	case HSVC_CAST_UM_MSG_IS_DEMO: {
		Response response = { .data = (void *)g_umInst.isDemo, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_CAST_UM_MSG_IS_HID_DEMO: {
		Response response = { .data = (void *)g_umInst.isHidDemo, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_CAST_UM_MSG_IS_HIDM_DEMO: {
		Response response = { .data = (void *)g_umInst.isHidmDemo, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_CAST_UM_MSG_FACTORY_RESET: {
		CastUmPropertyFactoryReset();
		Response response = { .data = NULL, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_CAST_UM_MSG_APK_UPGRADE_START: {
		HsvcCastUmApkUpgArgs *upgArgs = (HsvcCastUmApkUpgArgs*)msg->data;
		g_umInst.aumUpgPropety.saveType = upgArgs->saveType;
		break;
	}

	case HSVC_CAST_UM_MSG_APK_UPGRADE_STOP: {
		CastAumUgpFree();
		break;
	}

	case HSVC_CAST_UM_MSG_SET_TOUCH_ENABLE: {
		g_umInst.touchEnable = (int *)msg->data;
		hsvc_log(HSVC_LL_NOTICE, "Set um touch enable: %d\n", g_umInst.touchEnable);
		break;
	}

	case HSVC_CAST_UM_MSG_TAKE_VIDEO: {
		hccast_um_video_take();
		break;
	}

	case HSVC_CAST_UM_MSG_UNTAKE_VIDEO: {
		hccast_um_video_untake();
		break;
	}

	case HSVC_CAST_UM_MSG_TAKE_AUDIO: {
		hccast_um_audio_take();
		break;
	}

	case HSVC_CAST_UM_MSG_UNTAKE_AUDIO: {
		hccast_um_audio_untake();
		break;
	}

	default:
		break;
	}

	return TRUE;
}

static TaskConfig GetTaskConfig(Service *service)
{
	TaskConfig config = { LEVEL_HIGH, PRI_NORMAL, 0x800, 20, SINGLE_TASK };
	(void)service;
	return config;
}

static Service g_castUmService = { GetName, Initialize, MessageHandle, GetTaskConfig };

static void Init(void)
{
	SAMGR_GetInstance()->RegisterService(&g_castUmService);
	hsvc_log(HSVC_LL_INFO, "Register CAST UM Service");
}

SYSEX_SERVICE_INIT(Init);

#if 0
static int IumStartTest(int argc, char *argv[])
{
	Identity id = SAMGR_GetIdentity(HSVC_CAST_UM_SERVICE, NULL);
	Request request = {
		.msgId = HSVC_CAST_UM_MSG_START_IUM_SVC,
		.len = 0,
		.data = NULL,
	};
	SAMGR_SendRequest((const Identity *)&id, &request, NULL);
	g_umInst.testEnable = true;
	return 0;
}

static int IumStopTest(int argc, char *argv[])
{
	Identity id = SAMGR_GetIdentity(HSVC_CAST_UM_SERVICE, NULL);
	Request request = {
		.msgId = HSVC_CAST_UM_MSG_STOP_IUM_SVC,
		.len = 0,
		.data = NULL,
	};
	SAMGR_SendRequest((const Identity *)&id, &request, NULL);
	return 0;
}

static int AumStartTest(int argc, char *argv[])
{
	Identity id = SAMGR_GetIdentity(HSVC_CAST_UM_SERVICE, NULL);
	Request request = {
		.msgId = HSVC_CAST_UM_MSG_START_AUM_SVC,
		.len = 0,
		.data = NULL,
	};
	SAMGR_SendRequest((const Identity *)&id, &request, NULL);
	g_umInst.testEnable = true;
	return 0;
}

static int AumStopTest(int argc, char *argv[])
{
	Identity id = SAMGR_GetIdentity(HSVC_CAST_UM_SERVICE, NULL);
	Request request = {
		.msgId = HSVC_CAST_UM_MSG_STOP_AUM_SVC,
		.len = 0,
		.data = NULL,
	};
	SAMGR_SendRequest((const Identity *)&id, &request, NULL);
	return 0;
}

static int UMVideoTakeTest(int argc, char *argv[])
{
	Identity id = SAMGR_GetIdentity(HSVC_CAST_UM_SERVICE, NULL);
	Request request = {
		.msgId = HSVC_CAST_UM_MSG_TAKE_VIDEO,
		.len = 0,
		.data = NULL,
	};
	SAMGR_SendRequest((const Identity *)&id, &request, NULL);
	return 0;
}

static int UMVideoUnTakeTest(int argc, char *argv[])
{
	Identity id = SAMGR_GetIdentity(HSVC_CAST_UM_SERVICE, NULL);
	Request request = {
		.msgId = HSVC_CAST_UM_MSG_UNTAKE_VIDEO,
		.len = 0,
		.data = NULL,
	};
	SAMGR_SendRequest((const Identity *)&id, &request, NULL);
	return 0;
}

static int UMAudioTakeTest(int argc, char *argv[])
{
	Identity id = SAMGR_GetIdentity(HSVC_CAST_UM_SERVICE, NULL);
	Request request = {
		.msgId = HSVC_CAST_UM_MSG_TAKE_AUDIO,
		.len = 0,
		.data = NULL,
	};
	SAMGR_SendRequest((const Identity *)&id, &request, NULL);
	return 0;
}

static int UMAudioUnTakeTest(int argc, char *argv[])
{
	Identity id = SAMGR_GetIdentity(HSVC_CAST_UM_SERVICE, NULL);
	Request request = {
		.msgId = HSVC_CAST_UM_MSG_UNTAKE_AUDIO,
		.len = 0,
		.data = NULL,
	};
	SAMGR_SendRequest((const Identity *)&id, &request, NULL);
	return 0;
}

#include <kernel/lib/console.h>
CONSOLE_CMD(um, NULL, NULL, CONSOLE_CMD_MODE_SELF, "cast um entry")
CONSOLE_CMD(iumstart, "um", IumStartTest, CONSOLE_CMD_MODE_SELF, "stop ium")
CONSOLE_CMD(iumstop, "um", IumStopTest, CONSOLE_CMD_MODE_SELF, "start ium")
CONSOLE_CMD(aumstart, "um", AumStartTest, CONSOLE_CMD_MODE_SELF, "stop aum")
CONSOLE_CMD(aumstop, "um", AumStopTest, CONSOLE_CMD_MODE_SELF, "start aum")
CONSOLE_CMD(video_take, "um", UMVideoTakeTest, CONSOLE_CMD_MODE_SELF, "UM test")
CONSOLE_CMD(video_untake, "um", UMVideoUnTakeTest, CONSOLE_CMD_MODE_SELF, "UM test")
CONSOLE_CMD(audio_take, "um", UMAudioTakeTest, CONSOLE_CMD_MODE_SELF, "UM test")
CONSOLE_CMD(audio_untake, "um", UMAudioUnTakeTest, CONSOLE_CMD_MODE_SELF, "UM test")
#endif
