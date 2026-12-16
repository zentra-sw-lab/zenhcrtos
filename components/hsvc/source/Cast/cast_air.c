#include <dirent.h>
#include <errno.h>
#include <sys/stat.h>
#include <stdbool.h>
#include <stdlib.h>

#include <string.h>
#include <fcntl.h>
#include <sys/ioctl.h>
#ifdef __linux__
#include <ctype.h>
#include <fcntl.h>
#else
#include <linux/ctype.h>
#endif
#include <stdint.h>
#include <stdio.h>
#include <unistd.h>
#include <pthread.h>
#include <semaphore.h>
#include <log_inner.h>
#include <hsvc_av.h>
#include "cast_scene.h"
#include <hsvc_property.h>
#include <hsvc_display_mgr.h>
#include <hsvc_com_inner.h>
#include <hsvc_cast_air.h>
#include <hsvc_cast_mira.h>
#include <hsvc_cast_icar.h>
#include <hsvc_cast_um.h>
#include <hsvc_net_mgr.h>
#include <hccast2/hccast_air.h>
#include <hudi/hudi_display.h>
#include <hsvc_bt.h>
#include <hsvc_cast_hid.h>
#include <hidalgo/hccast_hid.h>
#include "cast_com.h"
#include "airp2p_country_info.h"

/**
 * @brief Starts the AirCast service.
 * @return Returns 0 on success.
 */
static int CastAirStartService(void);

/**
 * @brief Stops the AirCast service.
 * @return Returns 0 on success.
 */
static int CastAirStopService(void);

/**
 * @brief Starts the AirCast P2P service.
 * @param flag Flag to control service start behavior.
 * @return Returns 0 on success.
 */
static int CastAirP2pStartService(int flag);

/**
 * @brief Stops the AirCast P2P service.
 * @return Returns 0 on success.
 */
static int CastAirP2pStopService(void);
static int CastAirP2pResetService(void);
static void CastAirDisplayRefresh(void);
static void CastAirInitNetMgrNotify(void);
static void CastAirP2pDeviceActivatedRetryCallback(const Request *request, const Response *response);
static void CastAirSetMultiDis(HsvcMultiDisSetting *disSet);
static int64_t CastAirGetTimeMsec(void);
static void CastAirVscreenDetectEnable(int enable);
static void CastAirSetDisRotate(int rotate, int enable);
static void CastAirVscreenDetectStart(void);
static void CastAirVscreenDetectStop(void);

#define CAST_AIR_THREAD_STACK_SIZE          (0x2000)
#define CAST_AIR_P2P_ENABLE_AUTO_TIMEOUT    (8000)
#define CAST_AIR_P2P_HID_INIT_DEFER_DELAY_MS (800)
#define CAST_AIR_P2P_SERVICE_SUFFIX         "_p2p"
#define CAST_AIR_ITV_SERVICE_SUFFIX         "_itv"

#define HCFFERRTAG(a, b, c, d)      (-(int)HSVCMKTAG(a, b, c, d))
#define HCAVERROR_EOF           HCFFERRTAG( 'E','O','F',' ')

static void CastAirSetP2pHostName(const char *devName)
{
	char hostname[64] = {0};

	if (!devName || devName[0] == '\0') {
		return;
	}

	snprintf(hostname, sizeof(hostname), "%s%s", devName, CAST_AIR_P2P_SERVICE_SUFFIX);
	sethostname(hostname, strlen(hostname));
}

typedef struct {
	av_area_t srcRect;
	av_area_t dstRect;
	dis_scale_avtive_mode_e activeMode;
} AirZoom;

typedef struct {
	HsvcPropertyCastAircastMode aircastMode;
	HsvcPropertyCastMirrorRotate mirrorRotate;
	int mirrorFullScreen;
	int mirrorAutoRotate;
	int volume;
	HsvcDisplayMgrFlipParam flipParam;
	HsvcZoomInfo zoomInfo;
	char pin[5];
	int channel;
	unsigned char tvType;
	int videoWidth;
	int videoHeight;
} AirProperty;

typedef struct {
	hccast_air_mp_m3u_t m3uInfo;
	int reading;
	int offset;
	pthread_mutex_t mutex;
} AirM3uInfo;

typedef struct {
	sem_t startPlaySem;
	sem_t stopPlaySem;
	sem_t sceneSwitchSem;
	int avSessionId;
	Identity avId;
	Identity sceneId;
	Identity propId;
	Identity displayId;
	Identity netMgrId;
	Identity miraId;
	Identity btId;
	Identity castHidId;
	Identity icarId;
	Identity umId;
	pthread_t sceneTid;
	pthread_t sceneStopSvcTid;
	pthread_mutex_t instMtx;
	pthread_mutex_t svcMtx;
	HsvcCastSceneType sceneType[HSVC_CAST_SCENE_MAX];
	bool isDemo;
	bool isP2pDemo;
	bool isHidDemo;
	bool isHidmDemo;
	bool airPlayStopping;
	bool airSwitching;
	bool airSwitchFail;
	bool airPlaying;
	bool svcIsEnable;
	bool p2pSvcIsEnable;
	bool p2pHidInitPending;
	bool p2pDeviceActivatedRetried;
	uint32_t p2pHidInitDeferGen;
	bool closeSession;
	bool isP2pOnlySupported;
	bool forceDisable;
	bool testEnable;
	bool fullScreen;
	bool mirrorStart;
	unsigned int airMediaDuration;
	unsigned int airMediaPosition;
	bool airMediaIsLive;
	unsigned int airDisMode;
	unsigned int airP2pDetectedCh;
	unsigned int airP2pCurCh;
	unsigned short avPlayIdx;
	char airP2pIfname[32];
	AirZoom airZoomInfo;
	HsvcNetMgrState netSate;
	AirProperty airProperty;
	hccast_air_mp_status_e airMediaStatus;
	AirM3uInfo airM3uInfo[HCCAST_AIR_MP_M3U_MAX];
	HsvcMultiDisSetting disSetting;
	HsvcCastHidSetVideoInfoReq lastAirVideoInfo;
	#ifdef CONFIG_HSVC_BT_HBT_USB
	bool p2pHccastSvcStarted;
	#endif
	int airPhotoDetectEn;
	/* Air photo detect state */
	pthread_mutex_t airRotateMtx;
	int airRotateRun;
	int airDisRotate;
	int airPhotoVscreen;
	int airDetectZoomed;
	int airFeedDataTick;
	int airBlackDetect;
	int airVdDisMode;
	pthread_t airRotateTid;
} AirInstance;

static AirInstance g_airInst = {0};
static int g_avSndDevs = AUDSINK_SND_DEVBIT_I2SO;

static int CastAirInstanceInit(void)
{
	memset(&g_airInst, 0, sizeof(AirInstance));
	pthread_mutex_init(&g_airInst.instMtx, NULL);
	pthread_mutex_init(&g_airInst.svcMtx, NULL);
	g_airInst.isDemo = false;
	g_airInst.isP2pDemo = false;
	g_airInst.isHidDemo = false;
	g_airInst.isHidmDemo = false;
	g_airInst.avSessionId = INVALID_SESSION_ID;
	g_airInst.avId.serviceId = INVALID_INDEX;
	g_airInst.propId.serviceId = INVALID_INDEX;
	g_airInst.displayId.serviceId = INVALID_INDEX;
	g_airInst.netMgrId.serviceId = INVALID_INDEX;
	g_airInst.miraId.serviceId = INVALID_INDEX;
	g_airInst.btId.serviceId = INVALID_INDEX;
	g_airInst.castHidId.serviceId = INVALID_INDEX;
	g_airInst.icarId.serviceId = INVALID_INDEX;
	g_airInst.umId.serviceId = INVALID_INDEX;
	g_airInst.svcIsEnable = false;

	for (int i = 0; i < HCCAST_AIR_MP_M3U_MAX; i++)
		pthread_mutex_init(&g_airInst.airM3uInfo[i].mutex, NULL);

	pthread_mutex_init(&g_airInst.airRotateMtx, NULL);
	g_airInst.airDisRotate = -1;
	g_airInst.airFeedDataTick = -1;
#ifdef CONFIG_HSVC_CAST_PHOTO_DETECT
	g_airInst.airPhotoDetectEn = 1;
#else
	g_airInst.airPhotoDetectEn = 0;
#endif

	return 0;
}

static void CastAirSetDisZoom(AirZoom *zoom)
{
	hudi_handle disHdl = NULL;

	if (hudi_display_open(&disHdl) == 0) {
		dis_zoom_t disZoom;
		disZoom.distype = g_airInst.disSetting.disType;
		disZoom.layer = g_airInst.disSetting.disLayer;
		disZoom.active_mode = zoom->activeMode;
		memcpy(&disZoom.src_area, &zoom->srcRect, sizeof(dis_area_t));
		memcpy(&disZoom.dst_area, &zoom->dstRect, sizeof(dis_area_t));

		int zoomx = g_airInst.airProperty.zoomInfo.dstRect.x;
		int zoomy = g_airInst.airProperty.zoomInfo.dstRect.y;
		int zoomw = g_airInst.airProperty.zoomInfo.dstRect.w;
		int zoomh = g_airInst.airProperty.zoomInfo.dstRect.h;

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

		memcpy(&g_airInst.airZoomInfo, zoom, sizeof(AirZoom));
	}
}

static int CastAirPlayStateInit(void)
{
	g_airInst.airMediaDuration = 0;
	g_airInst.airMediaPosition = 0;
	g_airInst.airMediaIsLive = false;
	g_airInst.airMediaStatus = HCCAST_AIR_MP_STATUS_STOP;
	g_airInst.avPlayIdx++;
	return 0;
}

static int CastAirWaitPlayStartReady(void)
{
	if (!g_airInst.testEnable)
		sem_wait(&g_airInst.startPlaySem);
	printf("%s(), done.\n", __func__);
	return 0;
}

static int CastAirWaitPlayEndReady(void)
{
	if (!g_airInst.testEnable)
		sem_wait(&g_airInst.stopPlaySem);
	printf("%s(), done.\n", __func__);
	return 0;
}

static void CastAirSetAspectMode(dis_tv_mode_e ratio, dis_mode_e disMode, dis_scale_avtive_mode_e activeMode)
{
	hudi_handle disHdl = NULL;

	if (hudi_display_open(&disHdl) == 0) {
		dis_aspect_mode_t aspect = {0};
		aspect.distype = g_airInst.disSetting.disType;//DIS_TYPE_HD;
		aspect.layer = g_airInst.disSetting.disLayer;
		aspect.tv_mode = ratio;
		aspect.dis_mode = disMode;
		aspect.active_mode = activeMode;
		hudi_display_aspect_set(disHdl, &aspect);
		hudi_display_close(disHdl);
	}
}

static void CastAirSetDefaultResolution(void)
{
#ifdef SOC_HC15XX
	int fps = 30;
#else
	int fps = 60;
#endif

	if (g_airInst.airProperty.tvType >= TV_LINE_4096X2160_30) {
		fps = 30;
	}

	hccast_air_set_resolution(1920, 1080, fps);
}

static void CastAirGetSystemFlipInfoCallback(const Request *request, const Response *response)
{
	if (response->data == NULL)
		return;
	memcpy(&g_airInst.airProperty.flipParam, response->data, sizeof(HsvcDisplayMgrFlipParam));
}

static void CastAirGetSystemFlipInfo(void)
{
	if (g_airInst.displayId.serviceId == INVALID_INDEX) {
		g_airInst.displayId = SAMGR_GetIdentity(HSVC_DISPLAYMGR_SERVICE, NULL);
	}

	if (g_airInst.displayId.serviceId != INVALID_SESSION_ID) {
		Request request = {0};
		request.msgId = HSVC_DISPLAYMGR_MSG_GET_FLIP_PARAM;
		if (DIS_TYPE_HD == g_airInst.disSetting.disType)
			request.data = (void *)HSVC_DIS_TYPE_HD;
		else
			request.data = (void *)HSVC_DIS_TYPE_UHD;

		SAMGR_SendRequestSync((const Identity *)&g_airInst.displayId, &request, CastAirGetSystemFlipInfoCallback);
	}
}

static void CastAirSetDisResetZoomCallback(const Request *request, const Response *response)
{

}

static void CastAirSetDisResetZoom(void)
{
	if (g_airInst.displayId.serviceId == INVALID_INDEX) {
		g_airInst.displayId = SAMGR_GetIdentity(HSVC_DISPLAYMGR_SERVICE, NULL);
	}

	if (g_airInst.displayId.serviceId != INVALID_INDEX) {
		Request request = {0};
		request.msgId = HSVC_DISPLAYMGR_MSG_RESET_PLAYER_ZOOM_PARAM;
		SAMGR_SendRequestSync((const Identity *)&g_airInst.displayId, &request, CastAirSetDisResetZoomCallback);
	}
}

static void CastAirDisplayNotifyCallback(Consumer *consumer, const Topic *topic, const Request *request)
{
	(void)consumer;
	(void)topic;
	HsvcDisplayMgrNotifyTopic *notify = (HsvcDisplayMgrNotifyTopic *)request->data;

	switch (notify->msgType) {
	case HSVC_DISPLAYMGR_NOTIFY_SET_FLIP_PARAM: {
		if (DIS_TYPE_HD == g_airInst.disSetting.disType)
			memcpy(&g_airInst.airProperty.flipParam, &notify->flipInfo.params[0], sizeof(HsvcDisplayMgrFlipParam));
		else
			memcpy(&g_airInst.airProperty.flipParam, &notify->flipInfo.params[1], sizeof(HsvcDisplayMgrFlipParam));
			CastAirDisplayRefresh();
		break;
	}

	case HSVC_DISPLAYMGR_MSG_SET_SYSTEM_ZOOM: {
		memcpy(&g_airInst.airProperty.zoomInfo, &notify->zoomInfo, sizeof(HsvcZoomInfo));

		if (DIS_LAYER_AUXP == g_airInst.disSetting.disLayer) {
			//Set the fixed output zoom for auxp layer.
			HsvcPropertyDisArea area;
			if (!GetAuxLayerZoomScreen(g_airInst.disSetting.disType, &area)) {
				g_airInst.airProperty.zoomInfo.dstRect.x = area.x;
				g_airInst.airProperty.zoomInfo.dstRect.y = area.y;
				g_airInst.airProperty.zoomInfo.dstRect.w = area.w;
				g_airInst.airProperty.zoomInfo.dstRect.h = area.h;
			}
		}

		if (g_airInst.mirrorStart) {
			g_airInst.airZoomInfo.activeMode = DIS_SCALE_ACTIVE_IMMEDIATELY;
			CastAirSetDisZoom(&g_airInst.airZoomInfo);
		}
		break;
	}

	default:
		break;
	}
}

static void CastAirSubDisplayNotifyTopic(bool subscribe)
{
	Topic topic = TOPIC_HSVC_DISPLAY_NOTIFY;
	Consumer c1 = { .identity = INVALID_IDENTITY, .Notify = CastAirDisplayNotifyCallback };
	if (subscribe)
		SAMGR_SubscribeTopic(&topic, &c1);
	else
		SAMGR_UnsubscribeTopic(&topic, &c1);
}

static void CastAirGetDisplayZoomInfoCallback(const Request *request, const Response *response)
{
	if (response->data == NULL)
		return;

	memcpy(&g_airInst.airProperty.zoomInfo, response->data, sizeof(HsvcZoomInfo));

	if (DIS_LAYER_AUXP == g_airInst.disSetting.disLayer) {
		//Set the fixed output zoom for auxp layer.
		HsvcPropertyDisArea area;
		if (!GetAuxLayerZoomScreen(g_airInst.disSetting.disType, &area)) {
			g_airInst.airProperty.zoomInfo.dstRect.x = area.x;
			g_airInst.airProperty.zoomInfo.dstRect.y = area.y;
			g_airInst.airProperty.zoomInfo.dstRect.w = area.w;
			g_airInst.airProperty.zoomInfo.dstRect.h = area.h;
		}
	}
}

static void CastAirGetDisplayZoomInfo(void)
{
	if (g_airInst.displayId.serviceId == INVALID_INDEX) {
		g_airInst.displayId = SAMGR_GetIdentity(HSVC_DISPLAYMGR_SERVICE, NULL);
	}

	if (g_airInst.displayId.serviceId != INVALID_SESSION_ID) {
		Request request = {0};
		request.msgId = HSVC_DISPLAYMGR_MSG_GET_SYSTEM_ZOOM;
		SAMGR_SendRequestSync((const Identity *)&g_airInst.displayId, &request, CastAirGetDisplayZoomInfoCallback);
	}
}

static void CastAirDisableP2p()
{
	Request request = { .msgId = HSVC_NETMGR_MSG_P2P_DISENABLE_AUTO, .len = 0, .data = NULL, .msgValue = 0 };
	SAMGR_SendRequest((const Identity *)&g_airInst.netMgrId, &request, NULL);
}

static void CastAirEnableP2p()
{
	if (!g_airInst.isP2pOnlySupported) {
		Request request = { .msgId = HSVC_NETMGR_MSG_P2P_ENABLE_AUTO, .len = 0, .data = (void *)CAST_AIR_P2P_ENABLE_AUTO_TIMEOUT, .msgValue = 0 };
		SAMGR_SendRequest((const Identity *)&g_airInst.netMgrId, &request, NULL);
	}
}

static int CastAirGetP2pChannel(char *ifname)
{
	int found = 0;
	int channel = g_airInst.airProperty.channel;
	Topic topic = TOPIC_HSVC_CAST_AIR_NOTIFY;
	HsvcCastAirNotifyTopic notify = { 0 };

	if (channel == 0) {
		if (g_airInst.airP2pDetectedCh != 0) {
			channel = g_airInst.airP2pDetectedCh;
		} else {
			int i = 0;
			char regionCodeStr[HCCAST_AIR_COUNTRY_CODE_LEN] = {0};
			if (hccast_air_p2p_country_code_get(ifname, regionCodeStr, 1) == 0) {
				printf("Get region code: [%s]\n", regionCodeStr);
				for (i = 0; i < (sizeof(g_airp2p_region_list) / sizeof(g_airp2p_region_list[0])); i++) {
					if (strncmp(g_airp2p_region_list[i].region_code, regionCodeStr, 2) == 0) {
						g_airInst.airP2pDetectedCh = g_airp2p_region_list[i].airp2p_ch;
						channel = g_airInst.airP2pDetectedCh;
						found = 1;
						notify.notifyType = HSVC_CAST_AIR_NOTIFY_AIRP2P_CHANNEL_DETECTED;
						notify.airp2pDectectChannel = channel;
						SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
						break;
					}
				}

				if (!found) {
					printf("Can not find any valid region_code here.\n");
				}
			}
		}
	}

	g_airInst.airP2pCurCh = channel;
	return channel;
}

static void CastAirDisplayRefresh(void)
{
	hccast_air_idr_request();
}

static void CastAirSendSceneStopPlayingMsg(void)
{
	if (g_airInst.sceneId.serviceId != INVALID_SESSION_ID) {
		for (int i = 0; i < HSVC_CAST_SCENE_MAX; i++) {
			if (g_airInst.sceneType[i]) {
				g_airInst.sceneType[i] = 0;
				Request request = {0};
				request.msgId = HSVC_CAST_SCENE_STATE_AIR_PLAY_STOPPED;
				request.data = (void *)i;
				SAMGR_SendRequest((const Identity *)&g_airInst.sceneId, &request, NULL);
			}
		}
	}
}

static void *CastAirSceneStopPlayingThread(void *arg)
{
	(void)arg;
	hccast_air_stop_playing();
	pthread_mutex_lock(&g_airInst.instMtx);
	g_airInst.sceneTid = 0;
	g_airInst.airPlayStopping = false;
	pthread_mutex_unlock(&g_airInst.instMtx);
	return NULL;
}

static int CastAirSceneStopPlaying(void)
{
	if (g_airInst.sceneTid > 0) {
		printf("%s(), line:%d. Warn.\n", __func__, __LINE__);
		return 0;
	}

	g_airInst.airPlayStopping = true;

	pthread_attr_t attr;
	pthread_attr_init(&attr);
	pthread_attr_setstacksize(&attr, CAST_AIR_THREAD_STACK_SIZE);
	pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
	pthread_create(&g_airInst.sceneTid, &attr, CastAirSceneStopPlayingThread, NULL);
	pthread_attr_destroy(&attr);
	return 0;
}

static void *CastAirSceneStopServiceThread(void *arg)
{
	(void)arg;
	pthread_mutex_lock(&g_airInst.svcMtx);
	g_airInst.forceDisable = true;
	hccast_air_service_stop();
	pthread_mutex_unlock(&g_airInst.svcMtx);

	pthread_mutex_lock(&g_airInst.instMtx);
	g_airInst.sceneStopSvcTid = 0;
	CastAirSendSceneStopPlayingMsg();
	pthread_mutex_unlock(&g_airInst.instMtx);
	return NULL;
}

static int CastAirSceneStopService(void)
{
	if (g_airInst.sceneStopSvcTid > 0) {
		printf("%s(), line:%d. Warn.\n", __func__, __LINE__);
		return 0;
	}

	pthread_attr_t attr;
	pthread_attr_init(&attr);
	pthread_attr_setstacksize(&attr, CAST_AIR_THREAD_STACK_SIZE);
	pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
	pthread_create(&g_airInst.sceneStopSvcTid, &attr, CastAirSceneStopServiceThread, NULL);
	pthread_attr_destroy(&attr);
	return 0;
}

static void CastAirSceneNotifyCallback(Consumer *consumer, const Topic *topic, const Request *request)
{
	HsvcCastSceneNotifyTopic *notify = (HsvcCastSceneNotifyTopic *)request->data;
	(void)consumer;
	(void)topic;

	switch (notify->notifyType) {
	case HSVC_CAST_SCENE_SWITCHING: {
		if (notify->sceneType != HSVC_CAST_SCENE_AIR) {
			pthread_mutex_lock(&g_airInst.instMtx);
			printf("%s(), line:%d. Switching type: %d\n", __func__, __LINE__, notify->sceneType);
			if (g_airInst.airSwitching) {
				printf("%s(), line:%d. Switching not stop playing.\n", __func__, __LINE__);
			} else {
				if ((notify->sceneType == HSVC_CAST_SCENE_ICAR) \
					|| (notify->sceneType == HSVC_CAST_SCENE_UM)) {
					pthread_mutex_lock(&g_airInst.svcMtx);
					g_airInst.sceneType[notify->sceneType] = 1;	
					if (g_airInst.svcIsEnable) {
						CastAirSceneStopService();
					} else {
						CastAirSendSceneStopPlayingMsg();
					}
					pthread_mutex_unlock(&g_airInst.svcMtx);
				} else {
					if (g_airInst.airPlaying) {
						g_airInst.sceneType[notify->sceneType] = 1;
						CastAirSceneStopPlaying();
					} else {
						Request request = {0};
						request.msgId = HSVC_CAST_SCENE_STATE_AIR_PLAY_STOPPED;
						request.data = (void *)notify->sceneType;
						SAMGR_SendRequest((const Identity *)&g_airInst.sceneId, &request, NULL);
					}
				}
			}
			pthread_mutex_unlock(&g_airInst.instMtx);
		}
		break;
	}

	case HSVC_CAST_SCENE_SWITCH_DONE: {
		if (notify->sceneType == HSVC_CAST_SCENE_AIR) {
			printf("%s(), line:%d. Air switch done.\n", __func__, __LINE__);
			sem_post(&g_airInst.sceneSwitchSem);
		}
		break;
	}

	case HSVC_CAST_SCENE_SWITCH_FAIL: {
		if (notify->sceneType == HSVC_CAST_SCENE_AIR) {
			printf("%s(), line:%d. Air switch fail.\n", __func__, __LINE__);
			g_airInst.airSwitchFail = true;
			sem_post(&g_airInst.sceneSwitchSem);
		}
		break;
	}

	default:
		break;
	}
}

static void CastAirInitSceneSwitch(void)
{
	static int sceneSwitchInited = 0;
	Request request = {0};
	Topic topic = TOPIC_HSVC_CAST_SCENE_NOTIFY;

	if (sceneSwitchInited)
		return;

	g_airInst.sceneId = SAMGR_GetIdentity(HSVC_CAST_SCENE_SERVICE, NULL);
	if (g_airInst.sceneId.serviceId != INVALID_SESSION_ID) {
		request.msgId = HSVC_CAST_SCENE_REGISTER_SVC;
		request.data = (void *)HSVC_CAST_SCENE_AIR;
		SAMGR_SendRequest((const Identity *)&g_airInst.sceneId, &request, NULL);
		Consumer c1 = { .identity = INVALID_IDENTITY, .Notify = CastAirSceneNotifyCallback };
		SAMGR_SubscribeTopic(&topic, &c1);
	}

	sceneSwitchInited = 1;
}

/**
 * @brief Switches the system scene to AirCast.
 * @return Returns 0 on success, -1 on failure.
 */
static int CastAirSceneSwitch(void)
{
	Request request = {0};

	if (g_airInst.sceneId.serviceId != INVALID_SESSION_ID) {
		pthread_mutex_lock(&g_airInst.instMtx);
		if (g_airInst.airPlayStopping) {
			pthread_mutex_unlock(&g_airInst.instMtx);
			return -1;
		}

		g_airInst.airPlaying = true;
		g_airInst.airSwitching = true;
		request.msgId = HSVC_CAST_SCENE_SWITCH_TO_AIR;
		SAMGR_SendRequest((const Identity *)&g_airInst.sceneId, &request, NULL);
		pthread_mutex_unlock(&g_airInst.instMtx);
		sem_wait(&g_airInst.sceneSwitchSem);

		g_airInst.airSwitching = false;
		if (g_airInst.airSwitchFail) {
			printf("[%s] Not need switch.\n", __func__);
			g_airInst.airSwitchFail = false;
			g_airInst.airPlaying = false;
			return -1;
		}
	}

	return 0;
}

static int CastAirSetM3uInfo(hccast_air_mp_m3u_t *m3uInfo)
{
	int i = 0;
	for (i = 0; i < HCCAST_AIR_MP_M3U_MAX; i++) {
		pthread_mutex_lock(&g_airInst.airM3uInfo[i].mutex);
		if (g_airInst.airM3uInfo[i].m3uInfo.m3u_data) {
			free(g_airInst.airM3uInfo[i].m3uInfo.m3u_data);
			g_airInst.airM3uInfo[i].m3uInfo.m3u_data = NULL;
		}

		printf("%s(), %s m3uInfo->size:%d\n", __func__, (i ? "audio" : "video"), m3uInfo[i].size);
		g_airInst.airM3uInfo[i].m3uInfo.m3u_data = malloc(m3uInfo[i].size);
		if (g_airInst.airM3uInfo[i].m3uInfo.m3u_data == NULL) {
			printf("%s(), malloc fail.\n", __func__);
		} else {
			if (!m3uInfo[i].m3u_data) {
				printf("%s(), m3u data is null.\n", __func__);
				free(g_airInst.airM3uInfo[i].m3uInfo.m3u_data);
				g_airInst.airM3uInfo[i].m3uInfo.m3u_data = NULL;
				pthread_mutex_unlock(&g_airInst.airM3uInfo[i].mutex);
				continue;
			}

			memcpy(g_airInst.airM3uInfo[i].m3uInfo.m3u_data, m3uInfo[i].m3u_data, m3uInfo[i].size);
			g_airInst.airM3uInfo[i].m3uInfo.size = m3uInfo[i].size;
			g_airInst.airM3uInfo[i].m3uInfo.media_type = m3uInfo[i].media_type;
		}

		g_airInst.airM3uInfo[i].offset = 0;
		g_airInst.airM3uInfo[i].reading = 0;
		pthread_mutex_unlock(&g_airInst.airM3uInfo[i].mutex);
	}
}

static int CastAirM3uReadCallback(void *opaque, char *buf, int bufsize)
{
	AirM3uInfo *airM3uInfo = (AirM3uInfo *)opaque;
	int remain = 0;
	int readSize = 0;

	if (airM3uInfo == NULL || buf == NULL) {
		printf("%s(), m3uInfo: %p ,buf: %p\n", __func__, airM3uInfo, buf);
		return HCAVERROR_EOF;
	}

	pthread_mutex_lock(&airM3uInfo->mutex);
	if (airM3uInfo->m3uInfo.m3u_data == NULL) {
		printf("m3u_data is NULL\n");
		airM3uInfo->reading = 0;
		airM3uInfo->offset = 0;
		pthread_mutex_unlock(&airM3uInfo->mutex);
		return HCAVERROR_EOF;
	}

	remain = airM3uInfo->m3uInfo.size - airM3uInfo->offset;
	if (remain == 0) {
		airM3uInfo->reading = 0;
		airM3uInfo->offset = 0;
		pthread_mutex_unlock(&airM3uInfo->mutex);
		return HCAVERROR_EOF;
	}

	airM3uInfo->reading = 1;
	readSize = (bufsize >= remain) ? remain : bufsize;
	memcpy(buf, airM3uInfo->m3uInfo.m3u_data + airM3uInfo->offset, readSize);
	airM3uInfo->offset += readSize;
	pthread_mutex_unlock(&airM3uInfo->mutex);
	return readSize;
}

static int CastAirUpdateM3uInfo(int type, char *m3uData, int m3uSize)
{
	int count = 1000;

	pthread_mutex_lock(&g_airInst.airM3uInfo[type].mutex);
	while (count) {
		if (g_airInst.airM3uInfo[type].reading) {
			pthread_mutex_unlock(&g_airInst.airM3uInfo[type].mutex);
			usleep(100 * 1000);
			pthread_mutex_lock(&g_airInst.airM3uInfo[type].mutex);
			count--;
		} else {
			break;
		}
	}

	if (g_airInst.airM3uInfo[type].m3uInfo.m3u_data) {
		free(g_airInst.airM3uInfo[type].m3uInfo.m3u_data);
		g_airInst.airM3uInfo[type].m3uInfo.m3u_data = NULL;
	}

	g_airInst.airM3uInfo[type].m3uInfo.m3u_data = malloc(m3uSize + 1);
	if (g_airInst.airM3uInfo[type].m3uInfo.m3u_data == NULL) {
		printf("%s(), malloc fail.\n", __func__);
		pthread_mutex_unlock(&g_airInst.airM3uInfo[type].mutex);
		return -1;
	}

	memcpy(g_airInst.airM3uInfo[type].m3uInfo.m3u_data, m3uData, m3uSize);
	g_airInst.airM3uInfo[type].m3uInfo.m3u_data[m3uSize] = '\0';
	g_airInst.airM3uInfo[type].m3uInfo.size = m3uSize + 1;
	g_airInst.airM3uInfo[type].offset = 0;
	pthread_mutex_unlock(&g_airInst.airM3uInfo[type].mutex);
	return 0;
}

static void CastAirGetAvInfoCallback(const Request *request, const Response *response)
{
	(void)request;

	if (!response || !response->data)
		return;

	HsvcAvGetAvInfoResp *avInfo = (HsvcAvGetAvInfoResp *)response->data;
	g_airInst.airMediaIsLive = avInfo->isLive ? true : false;
}

static void CastAirGetAvInfo(void)
{
	Request request = {
		.msgId = HSVC_AV_MSG_GET_AV_INFO,
		.len = 0,
		.data = NULL,
		.msgValue = (uint32)g_airInst.avSessionId,
	};

	if (g_airInst.avId.serviceId != INVALID_INDEX && g_airInst.avSessionId != INVALID_SESSION_ID)
		SAMGR_SendRequestSync((const Identity *)&g_airInst.avId, &request, CastAirGetAvInfoCallback);
}

static void CastAirGetDurationCallback(const Request *request, const Response *response)
{
	(void)request;
	if (response == NULL)
		return;

	Topic topic = TOPIC_HSVC_CAST_AIR_NOTIFY;
	HsvcCastAirNotifyTopic notify;

	g_airInst.airMediaDuration = (unsigned int)response->data;
	g_airInst.airMediaStatus = HCCAST_AIR_MP_STATUS_PLAYING;
	notify.notifyType = HSVC_CAST_AIR_NOTIFY_MEDIA_STATE_READY;
	SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
}

static int CastAirGetDuration(void)
{
	Request request = {
		.msgId = HSVC_AV_MSG_GET_DURATION,
		.len = 0,
		.data = NULL,
		.msgValue = (uint32)g_airInst.avSessionId,
	};
	SAMGR_SendRequest((const Identity *)&g_airInst.avId, &request, CastAirGetDurationCallback);
	return 0;
}

static void CastAirAVMsgTranslate(HsvcAvNotifyType avMsgType, HsvcCastAirNotifyTopic *notify)
{
	switch (avMsgType) {
	case HSVC_AV_NOTIFY_STATE_EOS: {
		notify->notifyType = HSVC_CAST_AIR_NOTIFY_MEDIA_STATE_EOS;
		break;
	}

	case HSVC_AV_NOTIFY_READ_TIMEOUT: {
		notify->notifyType = HSVC_CAST_AIR_NOTIFY_MEDIA_STATE_READ_TIMEOUT;
		break;
	}

	case HSVC_AV_NOTIFY_HTTP_FORBIDDEN:
	case HSVC_AV_NOTIFY_OPEN_FILE_FAILED:
	case HSVC_AV_NOTIFY_UNSUPPORT_FORMAT:
	case HSVC_AV_NOTIFY_ERR_UNDEFINED: {
		notify->notifyType = HSVC_CAST_AIR_NOTIFY_MEDIA_STATE_NOT_SUPPORT;
		snprintf(notify->extraInfo, sizeof(notify->extraInfo), "%d-%d", avMsgType, 0);
		break;
	}

	default: {
		notify->notifyType = HSVC_CAST_AIR_NOTIFY_MEDIA_STATE_EOS;
		break;
	}
	}
}

static void *CastAirAVEosThread(void *arg)
{
	Topic topic = TOPIC_HSVC_CAST_AIR_NOTIFY;
	HsvcCastAirNotifyTopic notify;
	unsigned int opaque = (unsigned int)arg;
	unsigned short avNotifyType = (opaque >> 16) & 0xFFFF;
	unsigned short avPlayIdx = opaque & 0xFFFF;

	pthread_mutex_lock(&g_airInst.instMtx);
	if (g_airInst.avSessionId != INVALID_SESSION_ID && g_airInst.avPlayIdx == avPlayIdx) {
		CastAirAVMsgTranslate((HsvcAvNotifyType)avNotifyType, &notify);
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));

		g_airInst.airPlaying = false;
		g_airInst.airMediaStatus = HCCAST_AIR_MP_STATUS_STOP;
		hccast_air_mp_status_update(HCCAST_AIR_MP_STATUS_STOP);
		CastAirSendSceneStopPlayingMsg();
		CastAirEnableP2p();
	}
	pthread_mutex_unlock(&g_airInst.instMtx);
	return NULL;
}

static int CastAirAVEosStartThread(unsigned int opaque)
{
	pthread_t tid;
	pthread_attr_t attr;
	pthread_attr_init(&attr);
	pthread_attr_setstacksize(&attr, CAST_AIR_THREAD_STACK_SIZE);
	pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);

	pthread_create(&tid, &attr, CastAirAVEosThread, (void *)opaque);
	pthread_attr_destroy(&attr);
	return 0;
}

static void CastAirAVEosCallback(const Request *request, const Response *response)
{
	CastAirAVEosStartThread(request->opaque);
}

static int CastAirAVEos(HsvcAvNotifyType avMsgType, unsigned short avPlayIdx)
{
	unsigned int opaque = (avMsgType << 16) | avPlayIdx;

	Request request = {
		.msgId = HSVC_AV_MSG_STOP,
		.len = 0,
		.data = NULL,
		.opaque = (unsigned int)opaque,
		.msgValue = (uint32)g_airInst.avSessionId,
	};
	SAMGR_SendRequest((const Identity *)&g_airInst.avId, &request, CastAirAVEosCallback);
	return 0;
}

static void CastAirAVSeekCallback(const Request *request, const Response *response)
{
	(void)request;
	(void)response;
}

static void CastAirAVSeek(unsigned int position, int sync)
{
	if (g_airInst.airMediaIsLive)
		return;

	Request request = {0};
	request.msgId = HSVC_AV_MSG_SEEK;
	request.msgValue = (uint32)g_airInst.avSessionId;
	request.data = (void *)position;

	if (g_airInst.avId.serviceId != INVALID_INDEX && g_airInst.avSessionId != INVALID_SESSION_ID) {
		if (sync)
			SAMGR_SendRequestSync((const Identity *)&g_airInst.avId, &request, CastAirAVSeekCallback);
		else
			SAMGR_SendRequest((const Identity *)&g_airInst.avId, &request, CastAirAVSeekCallback);
	}
}

static void CastAirAVPauseCallback(const Request *request, const Response *response)
{
	(void)request;
	(void)response;
	g_airInst.airMediaStatus = HCCAST_AIR_MP_STATUS_PAUSED;
}

static void CastAirAVPause(int sync)
{
	if (g_airInst.airMediaIsLive)
		return;

	Request request = {0};
	request.msgId = HSVC_AV_MSG_PAUSE;
	request.msgValue = (uint32)g_airInst.avSessionId;

	if (g_airInst.avId.serviceId != INVALID_INDEX && g_airInst.avSessionId != INVALID_SESSION_ID) {
		if (sync)
			SAMGR_SendRequestSync((const Identity *)&g_airInst.avId, &request, CastAirAVPauseCallback);
		else
			SAMGR_SendRequest((const Identity *)&g_airInst.avId, &request, CastAirAVPauseCallback);
	}
}

static void CastAirAVResumeCallback(const Request *request, const Response *response)
{
	(void)request;
	(void)response;
	g_airInst.airMediaStatus = HCCAST_AIR_MP_STATUS_PLAYING;
}

static void CastAirAVResume(int sync)
{
	if (g_airInst.airMediaIsLive)
		return;

	Request request = {0};
	request.msgId = HSVC_AV_MSG_RESUME;
	request.msgValue = (uint32)g_airInst.avSessionId;

	if (g_airInst.avId.serviceId != INVALID_INDEX && g_airInst.avSessionId != INVALID_SESSION_ID) {
		if (sync)
			SAMGR_SendRequestSync((const Identity *)&g_airInst.avId, &request, CastAirAVResumeCallback);
		else
			SAMGR_SendRequest((const Identity *)&g_airInst.avId, &request, CastAirAVResumeCallback);
	}
}

static void CastAirAVGetPositionCallback(const Request *request, const Response *response)
{
	(void)request;
	(void)response;
	unsigned int position = 0;
	if ((int)response->data < 0)
		return;
	position = (unsigned int)response->data;
	g_airInst.airMediaPosition = position;
}

static void CastAirAVGetPosition(int sync)
{
	Request request = {0};
	request.msgId = HSVC_AV_MSG_GET_POSITION;
	request.msgValue = (uint32)g_airInst.avSessionId;

	if (g_airInst.avId.serviceId != INVALID_INDEX && g_airInst.avSessionId != INVALID_SESSION_ID) {
		if (sync)
			SAMGR_SendRequestSync((const Identity *)&g_airInst.avId, &request, CastAirAVGetPositionCallback);
		else
			SAMGR_SendRequest((const Identity *)&g_airInst.avId, &request, CastAirAVGetPositionCallback);
	}
}

static void CastAirAVNotifyCallback(Consumer *consumer, const Topic *topic, const Request *request)
{
	Topic castTopic = TOPIC_HSVC_CAST_AIR_NOTIFY;
	HsvcCastAirNotifyTopic airNotify;
	HsvcAvNotifyTopic *notify = (HsvcAvNotifyTopic *)request->data;
	unsigned short avPlayIdx = g_airInst.avPlayIdx;
	(void)consumer;
	(void)topic;

	if (g_airInst.avSessionId == INVALID_SESSION_ID || notify->sessionId != g_airInst.avSessionId) {
		return;
	}

	switch (notify->notifyType) {
	case HSVC_AV_NOTIFY_STATE_PLAYING: {
		printf("%s(), line:%d. HSVC_AV_NOTIFY_STATE_PLAYING\n", __func__, __LINE__);
		airNotify.notifyType = HSVC_CAST_AIR_NOTIFY_MEDIA_STATE_PLAYING;
		SAMGR_Publish(&castTopic, (uint8_t *)&airNotify, sizeof(airNotify));
		break;
	}

	case HSVC_AV_NOTIFY_STATE_PAUSED: {
		printf("%s(), line:%d. HSVC_AV_NOTIFY_STATE_PAUSED\n", __func__, __LINE__);
		break;
	}

	case HSVC_AV_NOTIFY_STATE_READY: {
		printf("%s(), line:%d. HSVC_AV_NOTIFY_STATE_READY\n", __func__, __LINE__);
		CastAirGetDuration();
		break;
	}

	case HSVC_AV_NOTIFY_BUFFERING: {
		memcpy(airNotify.extraInfo, notify->extraInfo, sizeof(airNotify.extraInfo));
		airNotify.notifyType = HSVC_CAST_AIR_NOTIFY_MEDIA_STATE_BUFFERING;
		SAMGR_Publish(&castTopic, (uint8_t *)&airNotify, sizeof(airNotify));
		break;
	}

	case HSVC_AV_NOTIFY_OPEN_FILE_FAILED:
	case HSVC_AV_NOTIFY_UNSUPPORT_FORMAT:
	case HSVC_AV_NOTIFY_ERR_UNDEFINED:
	case HSVC_AV_NOTIFY_READ_TIMEOUT:
	case HSVC_AV_NOTIFY_STATE_EOS: {
		printf("%s(), line:%d. HSVC_AV_NOTIFY_STATE_EOS type - %d\n", __func__, __LINE__, notify->notifyType);
		CastAirAVEos(notify->notifyType, avPlayIdx);
		break;
	}

	case HSVC_AV_NOTIFY_UNSUPPORT_ALL_VIDEO: {
		int codecId = 0;
		char codecStr[32] = { 0 };
		sscanf(notify->extraInfo, "Unsupport Video(%d)(%31[^)])", &codecId, codecStr);
		snprintf(airNotify.extraInfo, sizeof(airNotify.extraInfo), "%d-%d", notify->notifyType, codecId);
		airNotify.notifyType = HSVC_CAST_AIR_NOTIFY_MEDIA_STATE_UNSUPPORT_FORMAT;
		printf("[video-media]:no supported video track: %s\n", codecStr);
		SAMGR_Publish(&castTopic, (uint8_t *)&airNotify, sizeof(airNotify));
		break;
	}

	case HSVC_AV_NOTIFY_UNSUPPORT_ALL_AUDIO: {
		int codecId = 0;
		char codecStr[32] = { 0 };
		sscanf(notify->extraInfo, "Unsupport Audio(%d)(%31[^)])", &codecId, codecStr);
		snprintf(airNotify.extraInfo, sizeof(airNotify.extraInfo), "%d-%d", notify->notifyType, codecId);
		airNotify.notifyType = HSVC_CAST_AIR_NOTIFY_MEDIA_STATE_UNSUPPORT_FORMAT;
		printf("[video-media]:no supported audio track: %s\n", codecStr);
		SAMGR_Publish(&castTopic, (uint8_t *)&airNotify, sizeof(airNotify));
		break;
	}

	case HSVC_AV_NOTIFY_VIDEO_DECODE_ERR:
	case HSVC_AV_NOTIFY_AUDIO_DECODE_ERR: {
		snprintf(airNotify.extraInfo, sizeof(airNotify.extraInfo), "%d-%d", notify->notifyType, 0);
		airNotify.notifyType = HSVC_CAST_AIR_NOTIFY_MEDIA_STATE_UNSUPPORT_FORMAT;
		SAMGR_Publish(&castTopic, (uint8_t *)&airNotify, sizeof(airNotify));
		break;
	}

	default:
		break;
	}
}

static void CastAirSubscribeAVNotifyTopic(bool subscribe)
{
	Topic topic = TOPIC_HSVC_AV_NOTIFY;
	Consumer c1 = { .identity = INVALID_IDENTITY, .Notify = CastAirAVNotifyCallback };
	if (subscribe)
		SAMGR_SubscribeTopic(&topic, &c1);
	else
		SAMGR_UnsubscribeTopic(&topic, &c1);
}

static int CastAirCheckNetworkIsReady(void)
{
	Topic topic = TOPIC_HSVC_CAST_AIR_NOTIFY;
	HsvcCastAirNotifyTopic notify;

	if (g_airInst.netSate == HSVC_NETMGR_STATE_P2PAP_MODE
	    || g_airInst.netSate == HSVC_NETMGR_STATE_AP_MODE) {
		notify.notifyType = HSVC_CAST_AIR_NOTIFY_MEDIA_NETWORK_NOT_READY;
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		return -1;
	}

	return 0;
}

static void CastAirMediaSetUriCallback(const Request *request, const Response *response)
{
	(void)request;
	(void)response;
	printf("[Air][Set uri] done.\n");
}

/**
 * @brief Sets the media URI for AirCast playback.
 * @param uriInfo Pointer to the URI information structure.
 * @return Returns 0 on success, -1 on failure.
 */
static int CastAirMediaSetUri(hccast_air_mp_uri_t *uriInfo)
{
	Topic topic = TOPIC_HSVC_CAST_AIR_NOTIFY;
	HsvcCastAirNotifyTopic notify;
	Request request = {0};

	if ((CastAirCheckNetworkIsReady() < 0) || (CastAirSceneSwitch() < 0)) {
		return -1;
	}

	pthread_mutex_lock(&g_airInst.instMtx);
	notify.notifyType = HSVC_CAST_AIR_NOTIFY_MEDIA_PREPARE_START;
	SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
	CastAirWaitPlayStartReady();
	if (g_airInst.closeSession) {
		pthread_mutex_unlock(&g_airInst.instMtx);
		return -1;
	}

	CastAirDisableP2p();
	CastAirSetAspectMode(DIS_TV_16_9, DIS_PILLBOX, DIS_SCALE_ACTIVE_NEXTFRAME);
	CastAirSetDisResetZoom();

	if (g_airInst.avId.serviceId == INVALID_INDEX) {
		g_airInst.avId = SAMGR_GetIdentity(HSVC_AV_SERVICE, NULL);
	}

	if (g_airInst.avSessionId == INVALID_SESSION_ID) {
		g_airInst.avSessionId = SAMGR_CreateSession("avplay");
		CastAirSubscribeAVNotifyTopic(true);

		Request request = {0};
		request.msgId = HSVC_AV_MSG_OPEN_SESSION;
		request.msgValue = (uint32)g_airInst.avSessionId;
		SAMGR_SendRequest((const Identity *)&g_airInst.avId, &request, NULL);
	}

	HsvcAvSetPlayerArgsReq *argsReq = (HsvcAvSetPlayerArgsReq *)calloc(1, sizeof(HsvcAvSetPlayerArgsReq));
	if (!argsReq) {
		CastAirEnableP2p();
		pthread_mutex_unlock(&g_airInst.instMtx);
		return -1;
	}

	*argsReq = HSVC_AV_SET_PLAYER_ARGS_REQ_DEFAULT_INITER;
	argsReq->closeVp = 1;
	argsReq->fillBlack = 0;
	argsReq->bufferingEnable = 1;
	argsReq->bufferingStart = 500;
	argsReq->bufferingEnd = 5000;
	argsReq->multiSrc = MULTI_DIS_CAST_WIFI;

	Request avArgsRequest = {0};
	avArgsRequest.msgId = HSVC_AV_MSG_SET_PLAYER_ARGS;
	avArgsRequest.msgValue = (uint32)g_airInst.avSessionId;
	avArgsRequest.data = (void *)argsReq;
	avArgsRequest.len = sizeof(HsvcAvSetPlayerArgsReq);
	SAMGR_SendRequest((const Identity *)&g_airInst.avId, &avArgsRequest, NULL);

	if (uriInfo->uri_type == HCCAST_AIR_MP_URI_SINGLE) {
		int len = sizeof(HsvcAvCreateReq) + strlen(uriInfo->uri) + 1;
		HsvcAvCreateReq *req = (HsvcAvCreateReq *)calloc(1, len);
		if (!req) {
			CastAirEnableP2p();
			pthread_mutex_unlock(&g_airInst.instMtx);
			return -1;
		}

		req->offsetUri = sizeof(*req);
		strcat(req->buf, uriInfo->uri);
		request.msgId = HSVC_AV_MSG_CREATE_AND_PLAY;
		request.len = len;
		request.data = req;
		request.msgValue = (uint32)g_airInst.avSessionId;
	} else {
		int len = sizeof(HsvcAvCreateLocalReq);
		HsvcAvCreateLocalReq *req = (HsvcAvCreateLocalReq *)calloc(1, len);
		if (!req) {
			CastAirEnableP2p();
			pthread_mutex_unlock(&g_airInst.instMtx);
			return -1;
		}

		CastAirSetM3uInfo(uriInfo->m3u_info);
		req->opaqueUri = &g_airInst.airM3uInfo[HCCAST_AIR_MP_M3U_VIDEO];
		req->readDataCallbackUri = CastAirM3uReadCallback;
		req->opaqueUri2nd = &g_airInst.airM3uInfo[HCCAST_AIR_MP_M3U_AUDIO];
		req->readDataCallbackUri2nd = CastAirM3uReadCallback;
		request.msgId = HSVC_AV_MSG_CREATE_LOCAL_AND_PLAY;
		request.len = len;
		request.data = req;
		request.msgValue = (uint32)g_airInst.avSessionId;
	}

	SAMGR_SendRequestSync((const Identity *)&g_airInst.avId, &request, CastAirMediaSetUriCallback);
	CastAirPlayStateInit();
	g_airInst.airMediaStatus = HCCAST_AIR_MP_STATUS_BUFFERING;
	pthread_mutex_unlock(&g_airInst.instMtx);
	return 0;
}

static int CastAirMediaPlay(void)
{
	Topic topic = TOPIC_HSVC_CAST_AIR_NOTIFY;
	HsvcCastAirNotifyTopic notify;

	CastAirAVResume(true);
	notify.notifyType = HSVC_CAST_AIR_NOTIFY_MEDIA_STATE_PLAYING;
	SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
	return 0;
}

static int CastAirMediaPause(void)
{
	Topic topic = TOPIC_HSVC_CAST_AIR_NOTIFY;
	HsvcCastAirNotifyTopic notify;

	CastAirAVPause(true);
	notify.notifyType = HSVC_CAST_AIR_NOTIFY_MEDIA_STATE_PAUSED;
	SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
	return 0;
}

static int CastAirMediaSeek(unsigned int positionMs)
{
	Topic topic = TOPIC_HSVC_CAST_AIR_NOTIFY;
	HsvcCastAirNotifyTopic notify;

	CastAirAVSeek(positionMs / 1000, true);
	notify.seekPosition = positionMs / 1000;
	notify.notifyType = HSVC_CAST_AIR_NOTIFY_MEDIA_STATE_SEEK;
	SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));

	return 0;
}

static int CastAirMediaStop(void)
{
	pthread_mutex_lock(&g_airInst.instMtx);
	if (g_airInst.avId.serviceId != INVALID_INDEX && g_airInst.airPlaying) {
		Request new_request = {
			.msgId = HSVC_AV_MSG_STOP,
			.len = 0,
			.data = NULL,
			.msgValue = (uint32)g_airInst.avSessionId,
		};
		SAMGR_SendRequestSync((const Identity *)&g_airInst.avId, &new_request, NULL);

		Topic topic = TOPIC_HSVC_CAST_AIR_NOTIFY;
		HsvcCastAirNotifyTopic notify;
		notify.notifyType = HSVC_CAST_AIR_NOTIFY_MEDIA_PREPARE_STOP;
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));

		g_airInst.airPlaying = false;
		g_airInst.airMediaStatus = HCCAST_AIR_MP_STATUS_STOP;
		hccast_air_mp_status_update(HCCAST_AIR_MP_STATUS_STOP);
		CastAirWaitPlayEndReady();
		CastAirSendSceneStopPlayingMsg();
		CastAirEnableP2p();
	}
	pthread_mutex_unlock(&g_airInst.instMtx);
	return 0;
}

static int CastAirMediaGetStatus(hccast_air_mp_status_e *status)
{
	if (status) {
		*status = g_airInst.airMediaStatus;
	}

	return 0;
}

static int CastAirMediaGetPosition(unsigned int *positionMs)
{
	CastAirAVGetPosition(false);

	if (positionMs) {
		*positionMs = g_airInst.airMediaPosition * 1000;
	}

	return 0;
}

static int CastAirMediaGetDuration(unsigned int *durationMs)
{
	if (durationMs) {
		*durationMs = g_airInst.airMediaDuration * 1000;
	}

	return 0;
}

static int CastAirMediaGetVolume(int *volume)
{
	(void)volume;
	return 0;
}

static int CastAirMediaSetvolume(int volume)
{
	Request request = {0};
	request.msgId = HSVC_PROPERTY_MSG_SET_CAST_AUDIO_OUTPUT_VOLUME;
	request.data = (void *)volume;
	SAMGR_SendRequest((const Identity *)&g_airInst.propId, &request, NULL);

	request.msgId = HSVC_PROPERTY_MSG_SAVE;
	request.data = (void *)0;
	SAMGR_SendRequest((const Identity *)&g_airInst.propId, &request, NULL);
	g_airInst.airProperty.volume = volume;
	return 0;
}

static int CastAirMediaUpdateM3UInfo(hccast_air_mp_m3u_t *m3uInfo)
{
	return CastAirUpdateM3uInfo(m3uInfo->media_type, m3uInfo->m3u_data, m3uInfo->size);
}

static int CastAirConvertDrvRotateTypeToAir(rotate_type_e rotateType)
{
	const int rotateTypeToAirMap[] = {
		[ROTATE_TYPE_0] = HCCAST_AIR_SCREEN_ROTATE_0,
		[ROTATE_TYPE_90] = HCCAST_AIR_SCREEN_ROTATE_90,
		[ROTATE_TYPE_180] = HCCAST_AIR_SCREEN_ROTATE_180,
		[ROTATE_TYPE_270] = HCCAST_AIR_SCREEN_ROTATE_270,
	};
	return rotateType <= ROTATE_TYPE_270 ? rotateTypeToAirMap[rotateType] : HCCAST_AIR_SCREEN_ROTATE_0;
}

static int CastAirConvertSetingRotateTypeToDrv(HsvcPropertyCastMirrorRotate setingRotateType)
{
	const int rotateTypeToDrvMap[] = {
		[HSVC_PROPERTY_CAST_MIRROR_ROTATE_0] = ROTATE_TYPE_0,
		[HSVC_PROPERTY_CAST_MIRROR_ROTATE_90] = ROTATE_TYPE_90,
		[HSVC_PROPERTY_CAST_MIRROR_ROTATE_180] = ROTATE_TYPE_180,
		[HSVC_PROPERTY_CAST_MIRROR_ROTATE_270] = ROTATE_TYPE_270,
	};
	return setingRotateType <= HSVC_PROPERTY_CAST_MIRROR_ROTATE_270 ? rotateTypeToDrvMap[setingRotateType] : ROTATE_TYPE_0;
}

static int CastAirConvertDrvFlipTypeToAir(mirror_type_e mirrorType)
{
	const int drvFlipTypeToAirMap[] = {
		[MIRROR_TYPE_NONE] = HCCAST_AIR_SCREEN_FLIP_NONE,
		[MIRROR_TYPE_LEFTRIGHT] = HCCAST_AIR_SCREEN_FLIP_LEFTRIGHT,
		[MIRROR_TYPE_UPDOWN] = HCCAST_AIR_SCREEN_FLIP_UPDOWN,
	};
	return mirrorType <= MIRROR_TYPE_UPDOWN ? drvFlipTypeToAirMap[mirrorType] : HCCAST_AIR_SCREEN_FLIP_NONE;
}

static void CastAirSetDisMode(int rotate, int width, int height)
{
	int mirrorFullScreen = g_airInst.airProperty.mirrorFullScreen;
	int disMode;

	if (rotate == HSVC_PROPERTY_CAST_MIRROR_ROTATE_0) {
		disMode = DIS_PILLBOX;
	} else {
		if (rotate == HSVC_PROPERTY_CAST_MIRROR_ROTATE_90 || rotate == HSVC_PROPERTY_CAST_MIRROR_ROTATE_270) {
			if ((height > width) && mirrorFullScreen) {
				disMode = DIS_NORMAL_SCALE;
			} else {
				disMode = DIS_PILLBOX;
			}
		} else {
			disMode = DIS_PILLBOX;
		}
	}

	if (disMode != g_airInst.airDisMode) {
	    if (g_airInst.fullScreen != g_airInst.airProperty.mirrorFullScreen) {
            CastAirSetAspectMode(DIS_TV_16_9, disMode, DIS_SCALE_ACTIVE_IMMEDIATELY);
	    } else {
            CastAirSetAspectMode(DIS_TV_16_9, disMode, DIS_SCALE_ACTIVE_NEXTFRAME);
	    }

		g_airInst.airDisMode = disMode;
		g_airInst.fullScreen = g_airInst.airProperty.mirrorFullScreen;
	}
}

static int64_t CastAirGetTimeMsec(void)
{
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (int64_t)(ts.tv_sec * 1000 + ts.tv_nsec / 1000000);
}

static void CastAirSetDisRotate(int rotate, int enable)
{
	hudi_handle disHdl = NULL;
	dis_display_info_t disInfo = {0};

	disInfo.info.rotate_mode = rotate;
	disInfo.info.use_de_rotate = enable;

	if (hudi_display_open(&disHdl) == 0) {
		hudi_display_info_set(disHdl, &disInfo);
		hudi_display_close(disHdl);
	}
}

static int CastAirGetDisRotate(int *disRotate)
{
	hudi_handle disHdl = NULL;
	dis_display_info_t disInfo = {0};

	if (hudi_display_open(&disHdl) == 0) {
		hudi_display_info_get(disHdl, g_airInst.disSetting.disType, g_airInst.disSetting.disLayer, &disInfo);
		hudi_display_close(disHdl);
		*disRotate = disInfo.info.rotate_mode;
		return 0;
	}
	return -1;
}

static int CastAirGetVideoInfo(int *width, int *height)
{
	hudi_handle disHdl = NULL;
	dis_display_info_t disInfo = {0};

	if (hudi_display_open(&disHdl) == 0) {
		hudi_display_info_get(disHdl, g_airInst.disSetting.disType, g_airInst.disSetting.disLayer, &disInfo);
		hudi_display_close(disHdl);

		if (!disInfo.info.pic_height || !disInfo.info.pic_width)
			return -1;

		if ((disInfo.info.rotate_mode == ROTATE_TYPE_90 || disInfo.info.rotate_mode == ROTATE_TYPE_270) && !disInfo.info.use_de_rotate) {
			*width = disInfo.info.pic_height;
			*height = disInfo.info.pic_width;
		} else {
			*width = disInfo.info.pic_width;
			*height = disInfo.info.pic_height;
		}
		return 0;
	}
	return -1;
}

static void CastAirGetPictureArea(dis_area_t *srcRect)
{
	hudi_handle disHdl = NULL;

	if (hudi_display_open(&disHdl) == 0) {
		hudi_display_picture_area_get(disHdl, g_airInst.disSetting.disType, srcRect);
		hudi_display_close(disHdl);
	}
}

static void CastAirGetScreenInfo(dis_screen_info_t *disArea)
{
	hudi_handle disHdl = NULL;

	if (hudi_display_open(&disHdl) == 0) {
		hudi_display_screen_info_get(disHdl, g_airInst.disSetting.disType, &disArea->area);
		disArea->distype = g_airInst.disSetting.disType;
		hudi_display_close(disHdl);
	}
}

static int CastAirFlipRotateCovert(int flipMode, int rotation)
{
	int flipMode0[4] = {ROTATE_TYPE_0, ROTATE_TYPE_270, ROTATE_TYPE_90, ROTATE_TYPE_180};
	int flipMode90[4] = {ROTATE_TYPE_90, ROTATE_TYPE_0, ROTATE_TYPE_180, ROTATE_TYPE_270};
	int flipMode180[4] = {ROTATE_TYPE_180, ROTATE_TYPE_90, ROTATE_TYPE_270, ROTATE_TYPE_0};
	int flipMode270[4] = {ROTATE_TYPE_270, ROTATE_TYPE_180, ROTATE_TYPE_0, ROTATE_TYPE_90};

	if (ROTATE_TYPE_0 == flipMode) {
		return flipMode0[rotation];
	} else if (ROTATE_TYPE_90 == flipMode) {
		return flipMode90[rotation];
	} else if (ROTATE_TYPE_180 == flipMode) {
		return flipMode180[rotation];
	} else if (ROTATE_TYPE_270 == flipMode) {
		return flipMode270[rotation];
	}
	return ROTATE_TYPE_0;
}

static void CastAirVscreenDetectEnable(int enable)
{
	int fd = -1;
	dis_miracast_vscreen_detect_param_t vscreenDetect = {0};

	fd = open("/dev/dis", O_RDWR);
	if (fd < 0)
		return;

	vscreenDetect.distype = g_airInst.disSetting.disType;
	vscreenDetect.layer = g_airInst.disSetting.disLayer;
	vscreenDetect.on = enable ? true : false;

	if (g_airInst.airPhotoDetectEn)
		vscreenDetect.cast_photo_detect = true;

	ioctl(fd, DIS_SET_MIRACAST_VSRCEEN_DETECT, &vscreenDetect);
	close(fd);
}

static void *CastAirDisRotateTask(void *arg)
{
	(void)arg;
	int curTick;

	while (g_airInst.airRotateRun) {
		usleep(50000);

		if (g_airInst.airDisRotate < 0)
			continue;

		curTick = (int)CastAirGetTimeMsec();
		if (g_airInst.airFeedDataTick < 0 || curTick - g_airInst.airFeedDataTick < 200)
			continue;

		pthread_mutex_lock(&g_airInst.airRotateMtx);
		if (g_airInst.airDisRotate >= 0) {
			CastAirSetDisRotate(g_airInst.airDisRotate, 0);
			g_airInst.airDisRotate = -1;
		}
		pthread_mutex_unlock(&g_airInst.airRotateMtx);
	}

	return NULL;
}

static int CastAirRotationSettingHandle(void)
{
	int temp = 0;
	AirZoom zoomInfo = {{0, 0, 1920, 1080}, {0, 0, 1920, 1080}, DIS_SCALE_ACTIVE_NEXTFRAME};
	HsvcPropertyCastMirrorRotate setingRotate = g_airInst.airProperty.mirrorRotate;

	if (setingRotate == HSVC_PROPERTY_CAST_MIRROR_ROTATE_90 || setingRotate == HSVC_PROPERTY_CAST_MIRROR_ROTATE_270)
		temp = 1;
	else
		temp = 0;

	g_airInst.airFeedDataTick = (int)CastAirGetTimeMsec();
	g_airInst.airDisRotate = -1;

	if (temp != g_airInst.airBlackDetect) {
		if (temp) {
			CastAirVscreenDetectEnable(1);
			g_airInst.airBlackDetect = 1;
		} else {
			CastAirVscreenDetectEnable(0);
			CastAirSetDisZoom(&zoomInfo);
			CastAirSetDisRotate(ROTATE_TYPE_0, 0);
			g_airInst.airDetectZoomed = 0;
			g_airInst.airPhotoVscreen = 0;
			g_airInst.airBlackDetect = 0;
		}
	}

	return 0;
}

static int CastAirScreenDetectHandle(int isVerticalScreen)
{
	int srcW;
	int srcH;
	float ratioPic = 0.0f;
	float ratioScr = 0.0f;
	dis_screen_info_t disArea = {0};
	int flipRotate = g_airInst.airProperty.flipParam.disRotateMode;
	av_area_t pictureInfo = {0, 0, 1920, 1080};
	int picVdecW = 1920;
	int picVdecH = 1080;
	AirZoom zoomInfo = {{0, 0, 1920, 1080}, {0, 0, 1920, 1080}, DIS_SCALE_ACTIVE_NEXTFRAME};
	int mirrorFullScreen = g_airInst.airProperty.mirrorFullScreen;
	int settingRotate = g_airInst.airProperty.mirrorRotate;
	int mirrorAutoRotation = g_airInst.airProperty.mirrorAutoRotate;

	CastAirGetScreenInfo(&disArea);

	if (disArea.area.w >= disArea.area.h) {
		ratioScr = (float)disArea.area.w / disArea.area.h;
		srcH = disArea.area.w;
		srcW = disArea.area.h;
	} else {
		ratioScr = (float)disArea.area.h / disArea.area.w;
		srcW = disArea.area.w;
		srcH = disArea.area.h;
	}

	pthread_mutex_lock(&g_airInst.airRotateMtx);
	printf("Air detect %s\n", (isVerticalScreen ? "V_SCR" : "H_SCR"));

	if (g_airInst.airProperty.videoWidth >= g_airInst.airProperty.videoHeight) {
		CastAirGetPictureArea(&pictureInfo);
		if (CastAirGetVideoInfo(&picVdecW, &picVdecH) < 0) {
			picVdecW = g_airInst.airProperty.videoWidth;
		}

		if (pictureInfo.h > (pictureInfo.w + 8)) {
			ratioPic = (float)pictureInfo.h / pictureInfo.w;

			if (flipRotate == ROTATE_TYPE_0 || flipRotate == ROTATE_TYPE_180) {
				zoomInfo.srcRect.x = 0;
				zoomInfo.srcRect.y = (pictureInfo.x * 1080) / picVdecW;
				zoomInfo.srcRect.w = 1920;
				zoomInfo.srcRect.h = 1080 - 2 * zoomInfo.srcRect.y;

				if (!mirrorFullScreen) {
					if (ratioScr > ratioPic) {
						int x = srcW * pictureInfo.h / pictureInfo.w;
						int pillboxDstW = x * 1920 / srcH;
						zoomInfo.dstRect.w = pillboxDstW;
						zoomInfo.dstRect.x = (1920 - zoomInfo.dstRect.w) / 2;
					} else {
						int x = srcH * pictureInfo.w / pictureInfo.h;
						int pillboxDstH = x * 1080 / srcW;
						zoomInfo.dstRect.h = pillboxDstH;
						zoomInfo.dstRect.y = (1080 - zoomInfo.dstRect.h) / 2;
					}
				}
			} else {
				zoomInfo.srcRect.x = (pictureInfo.x * 1920) / picVdecW;
				zoomInfo.srcRect.y = 0;
				zoomInfo.srcRect.w = 1920 - 2 * zoomInfo.srcRect.x;
				zoomInfo.srcRect.h = 1080;

				if (!mirrorFullScreen) {
					if (ratioScr > ratioPic) {
						int x = srcW * pictureInfo.h / pictureInfo.w;
						int pillboxDstW = x * 1920 / srcH;
						zoomInfo.dstRect.h = pillboxDstW * 1080 / 1920;
						zoomInfo.dstRect.y = (1080 - zoomInfo.dstRect.h) / 2;
					} else {
						int x = srcH * pictureInfo.w / pictureInfo.h;
						int pillboxDstH = x * 1080 / srcW;
						zoomInfo.dstRect.w = pillboxDstH * 1920 / 1080;
						zoomInfo.dstRect.x = (1920 - zoomInfo.dstRect.w) / 2;
					}
				}
			}

			g_airInst.airDisRotate = CastAirFlipRotateCovert(flipRotate, settingRotate);
			g_airInst.airVdDisMode = DIS_NORMAL_SCALE;
			int disRotate;
			if (CastAirGetDisRotate(&disRotate) < 0) {
				printf("air get dis rotate error.\n");
				CastAirSetAspectMode(DIS_TV_16_9, g_airInst.airVdDisMode, DIS_SCALE_ACTIVE_IMMEDIATELY);
				zoomInfo.activeMode = DIS_SCALE_ACTIVE_IMMEDIATELY;
			} else {
				if (disRotate == g_airInst.airDisRotate) {
					CastAirSetAspectMode(DIS_TV_16_9, g_airInst.airVdDisMode, DIS_SCALE_ACTIVE_IMMEDIATELY);
					zoomInfo.activeMode = DIS_SCALE_ACTIVE_IMMEDIATELY;
				} else {
					CastAirSetAspectMode(DIS_TV_16_9, g_airInst.airVdDisMode, DIS_SCALE_ACTIVE_NEXTFRAME);
					zoomInfo.activeMode = DIS_SCALE_ACTIVE_NEXTFRAME;
				}
			}

			CastAirSetDisZoom(&zoomInfo);
			g_airInst.airPhotoVscreen = 1;
			g_airInst.airDetectZoomed = 1;
		} else {
			if (mirrorAutoRotation)
				g_airInst.airDisRotate = CastAirFlipRotateCovert(flipRotate, ROTATE_TYPE_0);

			g_airInst.airVdDisMode = DIS_PILLBOX;
			int disRotate;
			if (CastAirGetDisRotate(&disRotate) < 0) {
				printf("air get dis rotate error.\n");
				CastAirSetAspectMode(DIS_TV_16_9, g_airInst.airVdDisMode, DIS_SCALE_ACTIVE_IMMEDIATELY);
				zoomInfo.activeMode = DIS_SCALE_ACTIVE_IMMEDIATELY;
			} else {
				if (disRotate == g_airInst.airDisRotate || g_airInst.airDisRotate == -1) {
					CastAirSetAspectMode(DIS_TV_16_9, g_airInst.airVdDisMode, DIS_SCALE_ACTIVE_IMMEDIATELY);
					zoomInfo.activeMode = DIS_SCALE_ACTIVE_IMMEDIATELY;
				} else {
					CastAirSetAspectMode(DIS_TV_16_9, g_airInst.airVdDisMode, DIS_SCALE_ACTIVE_NEXTFRAME);
				}
			}

			CastAirSetDisZoom(&zoomInfo);
			g_airInst.airDetectZoomed = 0;
			g_airInst.airPhotoVscreen = 0;
		}
	} else {
		int expectDisRotate = CastAirFlipRotateCovert(flipRotate, settingRotate);
		int disRotate;
		if (CastAirGetDisRotate(&disRotate) < 0) {
			printf("air get dis rotate error.\n");
			zoomInfo.activeMode = DIS_SCALE_ACTIVE_IMMEDIATELY;
		} else {
			if (disRotate == expectDisRotate) {
				zoomInfo.activeMode = DIS_SCALE_ACTIVE_IMMEDIATELY;
			} else {
				zoomInfo.activeMode = DIS_SCALE_ACTIVE_NEXTFRAME;
			}
		}

		CastAirSetDisZoom(&zoomInfo);
		g_airInst.airDetectZoomed = 0;
		g_airInst.airPhotoVscreen = 0;
	}

	pthread_mutex_unlock(&g_airInst.airRotateMtx);

	return 0;
}

static void CastAirVscreenDetectStart(void)
{
	HsvcPropertyCastMirrorRotate setingRotate = g_airInst.airProperty.mirrorRotate;

	if (setingRotate == HSVC_PROPERTY_CAST_MIRROR_ROTATE_90 || setingRotate == HSVC_PROPERTY_CAST_MIRROR_ROTATE_270) {
		CastAirVscreenDetectEnable(1);
		g_airInst.airBlackDetect = 1;
	} else {
		CastAirVscreenDetectEnable(0);
		g_airInst.airBlackDetect = 0;
	}

	pthread_attr_t attr;
	pthread_attr_init(&attr);
	pthread_attr_setstacksize(&attr, 0x2000);
	g_airInst.airRotateRun = 1;
	if (pthread_create(&g_airInst.airRotateTid, &attr, CastAirDisRotateTask, NULL) < 0) {
		printf("Create CastAirDisRotateTask error.\n");
	}
}

static void CastAirVscreenDetectStop(void)
{
	AirZoom zoomInfo = {{0, 0, 1920, 1080}, {0, 0, 1920, 1080}, DIS_SCALE_ACTIVE_IMMEDIATELY};

	g_airInst.airRotateRun = 0;
	if (g_airInst.airRotateTid > 0) {
		pthread_join(g_airInst.airRotateTid, NULL);
		g_airInst.airRotateTid = 0;
		CastAirSetDisZoom(&zoomInfo);
		CastAirVscreenDetectEnable(0);
		CastAirSetDisRotate(ROTATE_TYPE_0, 0);
		g_airInst.airPhotoVscreen = 0;
		g_airInst.airDetectZoomed = 0;
		g_airInst.airFeedDataTick = -1;
		g_airInst.airBlackDetect = 0;
		g_airInst.airDisRotate = -1;
	}
}

static int CastAirGetRotateInfo(hccast_air_rotation_t *rotateInfo)
{
	rotate_type_e finalRotateAngle = ROTATE_TYPE_0;
	HsvcPropertyCastMirrorRotate setingAngle = g_airInst.airProperty.mirrorRotate;
	int mirrorAutoScreen = g_airInst.airProperty.mirrorAutoRotate;
	int sysFlipRotate = g_airInst.airProperty.flipParam.disRotateMode;
	int sysFlipMirror = g_airInst.airProperty.flipParam.horizontalMirror;

	if (!rotateInfo) {
		return -1;
	}

	pthread_mutex_lock(&g_airInst.airRotateMtx);
	g_airInst.airProperty.videoWidth = rotateInfo->src_w;
	g_airInst.airProperty.videoHeight = rotateInfo->src_h;

	if (g_airInst.airPhotoDetectEn) {
		CastAirRotationSettingHandle();
	}
	pthread_mutex_unlock(&g_airInst.airRotateMtx);

	if (setingAngle == HSVC_PROPERTY_CAST_MIRROR_ROTATE_90 || setingAngle == HSVC_PROPERTY_CAST_MIRROR_ROTATE_270) {
		if ((rotateInfo->src_w >= rotateInfo->src_h) && mirrorAutoScreen && !g_airInst.airPhotoVscreen)
			setingAngle = HSVC_PROPERTY_CAST_MIRROR_ROTATE_0;
	}

	CastAirSetDisMode(setingAngle, rotateInfo->src_w, rotateInfo->src_h);
	finalRotateAngle = (sysFlipRotate + CastAirConvertSetingRotateTypeToDrv(setingAngle)) % 4;

	rotateInfo->rotate_angle = CastAirConvertDrvRotateTypeToAir(finalRotateAngle);
	rotateInfo->flip_mode = CastAirConvertDrvFlipTypeToAir(sysFlipMirror);

#ifdef CONFIG_HSVC_CAST_HID
	if ((rotateInfo->src_w == 0) || (rotateInfo->src_h == 0))
		return -1;
	Request request = {0};
	HsvcCastHidSetVideoInfoReq *req = (HsvcCastHidSetVideoInfoReq *)calloc(1, sizeof(*req));
	if (!req)
		return -1;

	req->width = rotateInfo->src_w;
	req->height = rotateInfo->src_h;
	req->castType = HCCAST_HID_SERV_AIR;
	req->rotate = finalRotateAngle;
	req->flip = sysFlipMirror;
	req->fullScreen = g_airInst.airDisMode == DIS_NORMAL_SCALE ? 1 : 0;

	if (!memcmp(req, &g_airInst.lastAirVideoInfo, sizeof(HsvcCastHidSetVideoInfoReq))) {
		free(req);
		return 0;
	}
	memcpy(&g_airInst.lastAirVideoInfo, req, sizeof(HsvcCastHidSetVideoInfoReq));

	if (g_airInst.btId.serviceId != INVALID_INDEX) {
		request.msgId = HSVC_CAST_HID_MSG_SET_VIDEO_INFO;
		request.data = (void *)req;
		request.len = sizeof(*req);
		SAMGR_SendRequestSync((const Identity *)&g_airInst.castHidId, &request, NULL);
	}
#endif

	return 0;
}

static int CastAirBtHidInitService(void)
{
#ifdef CONFIG_HSVC_CAST_HID
	if (g_airInst.btId.serviceId == INVALID_INDEX) {
		g_airInst.btId = SAMGR_GetIdentity(HSVC_BT_SERVICE, NULL);
	}

	if (g_airInst.castHidId.serviceId == INVALID_INDEX) {
		g_airInst.castHidId = SAMGR_GetIdentity(HSVC_CAST_HID_SERVICE, NULL);
	}

	Request request = { 0 };
	request.msgId = HSVC_BT_MSG_INIT_CAST_HID_SVC;
	SAMGR_SendRequest((const Identity *)&g_airInst.btId, &request, NULL);
	hsvc_log(HSVC_LL_NOTICE, "%s", __func__);
#endif
	return 0;
}

#if defined(CONFIG_HSVC_BT_HBT_USB)
static void CastAirFlushPendingP2pHidInit(void)
{
#ifdef CONFIG_HSVC_CAST_HID
	bool doInit = false;

	pthread_mutex_lock(&g_airInst.svcMtx);
	if (g_airInst.p2pHidInitPending && g_airInst.p2pSvcIsEnable)
		doInit = true;
	g_airInst.p2pHidInitPending = false;
	pthread_mutex_unlock(&g_airInst.svcMtx);

	if (doInit) {
		hsvc_log(HSVC_LL_NOTICE, "%s: start deferred P2P HID init after net/USB ready\n", __func__);
		CastAirBtHidInitService();
	}
#endif
}

static void *CastAirP2pHidInitDeferThread(void *arg)
{
	uint32_t gen = (uint32_t)(uintptr_t)arg;

	usleep((useconds_t)CAST_AIR_P2P_HID_INIT_DEFER_DELAY_MS * 1000U);

	pthread_mutex_lock(&g_airInst.svcMtx);
	if (gen != g_airInst.p2pHidInitDeferGen || !g_airInst.p2pHidInitPending) {
		pthread_mutex_unlock(&g_airInst.svcMtx);
		return NULL;
	}
	pthread_mutex_unlock(&g_airInst.svcMtx);

	CastAirFlushPendingP2pHidInit();
	return NULL;
}

static void CastAirScheduleP2pHidInitAfterNetReady(void)
{
	pthread_t tid;
	pthread_attr_t attr;
	uint32_t gen;

	pthread_mutex_lock(&g_airInst.svcMtx);
	if (!g_airInst.p2pHidInitPending || !g_airInst.p2pSvcIsEnable) {
		pthread_mutex_unlock(&g_airInst.svcMtx);
		return;
	}
	gen = ++g_airInst.p2pHidInitDeferGen;
	pthread_mutex_unlock(&g_airInst.svcMtx);

	hsvc_log(HSVC_LL_NOTICE,
		"%s: schedule deferred P2P HID init in %ums (gen=%u)\n",
		__func__, (unsigned)CAST_AIR_P2P_HID_INIT_DEFER_DELAY_MS, (unsigned)gen);

	pthread_attr_init(&attr);
	pthread_attr_setstacksize(&attr, CAST_AIR_THREAD_STACK_SIZE);
	pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
	if (pthread_create(&tid, &attr, CastAirP2pHidInitDeferThread, (void *)(uintptr_t)gen) != 0) {
		hsvc_log(HSVC_LL_WARNING, "%s: thread create failed, flush immediately\n", __func__);
		CastAirFlushPendingP2pHidInit();
	}
	pthread_attr_destroy(&attr);
}
#endif

static int CastAirBtHidDeinitService(void)
{
	Request request = { 0 };
	request.msgId = HSVC_BT_MSG_DEINIT_CAST_HID_SVC;
	SAMGR_SendRequest((const Identity *)&g_airInst.btId, &request, NULL);
	hsvc_log(HSVC_LL_NOTICE, "%s", __func__);
	return 0;
}


static int CastAirBtHidStartService(void)
{
	int svcType = 0;
	Request request = { 0 };
	memset(&g_airInst.lastAirVideoInfo, 0, sizeof(HsvcCastHidSetVideoInfoReq));

	svcType = HSVC_CAST_HID_SERVICE_AIR;
	request.msgId = HSVC_BT_MSG_START_CAST_HID_SVC;
	request.data = (void *)svcType;
	SAMGR_SendRequest((const Identity *)&g_airInst.btId, &request, NULL);
	hsvc_log(HSVC_LL_NOTICE, "%s", __func__);
	return 0;
}

static int CastAirBtHidStopService(void)
{
	Request request = { 0 };

	if (g_airInst.btId.serviceId == INVALID_INDEX) {
		g_airInst.btId = SAMGR_GetIdentity(HSVC_BT_SERVICE, NULL);
	}

	request.msgId = HSVC_BT_MSG_STOP_CAST_HID_SVC;
	SAMGR_SendRequest((const Identity *)&g_airInst.btId, &request, NULL);
	hsvc_log(HSVC_LL_NOTICE, "%s", __func__);
	return 0;
}

static void CastAirGetConnectChannelCallback(const Request *request, const Response *response)
{
	if (response->data == NULL)
		return;
	g_airInst.airP2pCurCh = (unsigned int)response->data;
}

/**
 * @brief Processes events from the hccast_air service.
 * @param event The event type.
 * @param param1 First event parameter.
 * @param param2 Second event parameter.
 * @return Returns 0 on success, -1 on failure.
 */
static int CastAirEventProcess(int event, void *param1, void *param2)
{
	(void)param1;
	(void)param2;
	Topic topic = TOPIC_HSVC_CAST_AIR_NOTIFY;
	HsvcCastAirNotifyTopic notify;
	AirZoom zoomInfo = {{0, 0, 1920, 1080}, {0, 0, 1920, 1080}, DIS_SCALE_ACTIVE_IMMEDIATELY};
	int ret = 0;

	switch (event) {
	case HCCAST_AIR_MIRROR_START: {
		if (CastAirSceneSwitch() < 0) {
			return -1;
		}
		CastAirDisableP2p();
		notify.notifyType = HSVC_CAST_AIR_NOTIFY_MIRROR_PREPARE_START;
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		CastAirWaitPlayStartReady();
		GetMultiDisSetting(MULTI_DIS_CAST_WIFI, &g_airInst.disSetting);
		CastAirSetMultiDis(&g_airInst.disSetting);
		if (g_airInst.closeSession)
			return -1;
		memcpy(&g_airInst.airZoomInfo, &zoomInfo, sizeof(zoomInfo));
		g_airInst.mirrorStart = true;
		g_airInst.airDisMode = DIS_PILLBOX;
		g_airInst.fullScreen = g_airInst.airProperty.mirrorFullScreen;
		zoomInfo.activeMode = DIS_SCALE_ACTIVE_NEXTFRAME;
		CastAirSetAspectMode(DIS_TV_16_9, DIS_PILLBOX, DIS_SCALE_ACTIVE_NEXTFRAME);
		CastAirGetSystemFlipInfo();
		CastAirGetDisplayZoomInfo();
		CastAirBtHidStartService();
		CastAirSetDisZoom(&zoomInfo);
#ifdef __HCRTOS__
		if (g_airInst.p2pSvcIsEnable) {
			if (g_airInst.airP2pCurCh == 0) {
				Request request = { 0 };
				request.msgId = HSVC_NETMGR_MSG_GET_AIRP2P_CONNECT_CHANNEL;
				SAMGR_SendRequestSync((const Identity *)&g_airInst.netMgrId, &request, CastAirGetConnectChannelCallback);
				notify.notifyType = HSVC_CAST_AIR_NOTIFY_AIRP2P_CHANNEL_DETECTED;
				notify.airp2pDectectChannel = g_airInst.airP2pCurCh;
				SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
			}
		}
#endif
		if (g_airInst.airPhotoDetectEn)
			CastAirVscreenDetectStart();
		break;
	}

	case HCCAST_AIR_MIRROR_STOP: {
		pthread_mutex_lock(&g_airInst.instMtx);
		if (g_airInst.airPhotoDetectEn)
			CastAirVscreenDetectStop();
		if (g_airInst.airPlaying) {
			notify.notifyType = HSVC_CAST_AIR_NOTIFY_MIRROR_PREPARE_STOP;
			SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
			g_airInst.airPlaying = false;
			g_airInst.mirrorStart = false;
			CastAirWaitPlayEndReady();
			CastAirSendSceneStopPlayingMsg();
		}
		CastAirEnableP2p();
		CastAirBtHidStopService();
		pthread_mutex_unlock(&g_airInst.instMtx);
		break;
	}

	case HCCAST_AIR_AUDIO_START: {
		if (CastAirSceneSwitch() < 0) {
			return -1;
		}
		CastAirDisableP2p();
		notify.notifyType = HSVC_CAST_AIR_NOTIFY_MUSIC_START;
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		break;
	}

	case HCCAST_AIR_AUDIO_STOP: {
		printf("%s(), line:%d. HCCAST_AIR_AUDIO_STOP\n", __func__, __LINE__);
		pthread_mutex_lock(&g_airInst.instMtx);
		if (g_airInst.airPlaying) {
			notify.notifyType = HSVC_CAST_AIR_NOTIFY_MUSIC_STOP;
			SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
			g_airInst.airPlaying = false;
			CastAirSendSceneStopPlayingMsg();
			CastAirEnableP2p();
		}
		pthread_mutex_unlock(&g_airInst.instMtx);
		break;
	}

	case HCCAST_AIR_SET_AUDIO_VOL: {
		CastAirMediaSetvolume((int)param1);
		break;
	}

	case HCCAST_AIR_GET_AUDIO_VOL: {
		*(int*)param1 = g_airInst.airProperty.volume;
		break;
	}

	case HCCAST_AIR_INVALID_CERT: {
		printf("%s(), line:%d. HCCAST_AIR_INVALID_CERT\n", __func__, __LINE__);
		g_airInst.isDemo = true;
		notify.notifyType = HSVC_CAST_AIR_NOTIFY_INVALID_CERT;
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		break;
	}

	case HCCAST_AIR_P2P_INVALID_CERT: {
		printf("%s(), line:%d. HCCAST_AIR_P2P_INVALID_CERT\n", __func__, __LINE__);
		g_airInst.isP2pDemo = true;
		notify.notifyType = HSVC_CAST_AIR_NOTIFY_P2P_INVALID_CERT;
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		break;
	}

	case HCCAST_AIR_HID_INVALID_CERT: {
		printf("%s(), line:%d. HCCAST_AIR_HID_INVALID_CERT\n", __func__, __LINE__);
		g_airInst.isHidDemo = true;
		notify.notifyType = HSVC_CAST_AIR_NOTIFY_HID_INVALID_CERT;
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		break;
	}

	case HCCAST_AIR_HIDM_INVALID_CERT: {
		printf("%s(), line:%d. HCCAST_AIR_HIDM_INVALID_CERT\n", __func__, __LINE__);
		g_airInst.isHidmDemo = true;
		notify.notifyType = HSVC_CAST_AIR_NOTIFY_HIDM_INVALID_CERT;
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		break;
	}

	case HCCAST_AIR_GET_MIRROR_ROTATION_INFO: {
		CastAirGetRotateInfo((hccast_air_rotation_t *)param1);
		break;
	}

	case HCCAST_AIR_MIRROR_SCREEN_DETECT_NOTIFY: {
		int isVerticalScreen = *(int *)param1;
		CastAirScreenDetectHandle(isVerticalScreen);
		break;
	}

	case HCCAST_AIR_BAD_NETWORK: {
		notify.notifyType = HSVC_CAST_AIR_NOTIFY_NETWORK_ABNORMAL;
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		break;
	}

	case HCCAST_AIR_GET_DEVIEW_INFO: {
		hccast_air_deview_t deviewInfo = {{0, 0, 1920, 1080}, {0, 0, 1920, 1080}, 0};
		if ((g_airInst.airProperty.zoomInfo.dstRect.x != 0)
			|| (g_airInst.airProperty.zoomInfo.dstRect.y != 0)
			|| (g_airInst.airProperty.zoomInfo.dstRect.w != 1920)
			|| (g_airInst.airProperty.zoomInfo.dstRect.h != 1080)) {
			deviewInfo.deview_en = 1;
			deviewInfo.src_rect.x = g_airInst.airProperty.zoomInfo.srcRect.x;
			deviewInfo.src_rect.y = g_airInst.airProperty.zoomInfo.srcRect.x;
			deviewInfo.src_rect.w = g_airInst.airProperty.zoomInfo.srcRect.w;
			deviewInfo.src_rect.h = g_airInst.airProperty.zoomInfo.srcRect.h;
			deviewInfo.dst_rect.x = g_airInst.airProperty.zoomInfo.dstRect.x;
			deviewInfo.dst_rect.y = g_airInst.airProperty.zoomInfo.dstRect.y;
			deviewInfo.dst_rect.w = g_airInst.airProperty.zoomInfo.dstRect.w;
			deviewInfo.dst_rect.h = g_airInst.airProperty.zoomInfo.dstRect.h;
		}

		memcpy(param1, &deviewInfo, sizeof(hccast_air_deview_t));
		break;
	}

	case HCCAST_AIR_PHONE_CONNECT: {
		if (g_airInst.p2pSvcIsEnable) {
			Request request = { 0 };

			notify.notifyType = HSVC_CAST_AIR_NOTIFY_AIR_P2P_CONNECTING;
			SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));

			request.msgId = HSVC_NETMGR_MSG_SWITCH_AIRP2P_SVC;
			SAMGR_SendRequest((const Identity *)&g_airInst.netMgrId, &request, NULL);
			break;
		}
	}

	case HCCAST_AIR_PHONE_DISCONNECT: {
		if (g_airInst.p2pSvcIsEnable) {
			CastAirEnableP2p();
			break;
		}
	}

	default:
		break;
	}

	return ret;
}

static void CastAirPropertyNotifyCallback(Consumer *consumer, const Topic *topic, const Request *request)
{
	HsvcPropertyNotifyTopic *notify = (HsvcPropertyNotifyTopic *)request->data;
	(void)consumer;
	(void)topic;

	int16 msgType = notify->msgType;
	if (msgType == HSVC_PROPERTY_MSG_SET_CAST_MIRROR_ROTATE) {
		if (g_airInst.airProperty.mirrorRotate != (unsigned int)notify->value) {
			g_airInst.airProperty.mirrorRotate = (unsigned int)notify->value;
			CastAirDisplayRefresh();
		}
	} else if (msgType == HSVC_PROPERTY_MSG_SET_CAST_MIRROR_FULL_SCREEN) {
		if (g_airInst.airProperty.mirrorFullScreen != (unsigned int)notify->value) {
			g_airInst.airProperty.mirrorFullScreen = (unsigned int)notify->value;
		}
	} else if (msgType == HSVC_PROPERTY_MSG_SET_CAST_MIRROR_AUTO_ROTATE) {
		if (g_airInst.airProperty.mirrorAutoRotate != (unsigned int)notify->value) {
			g_airInst.airProperty.mirrorAutoRotate = (unsigned int)notify->value;
		}
	} else if (msgType == HSVC_PROPERTY_MSG_SET_AUDIO_OUTPUT_VOLUME
	           || msgType == HSVC_PROPERTY_MSG_SET_CAST_AUDIO_OUTPUT_VOLUME) {
		if (g_airInst.airProperty.volume != (unsigned int)notify->value) {
			g_airInst.airProperty.volume = (unsigned int)notify->value;
		}
	} else if (msgType == HSVC_PROPERTY_MSG_SET_AIRP2P_PIN) {
		snprintf(g_airInst.airProperty.pin, sizeof(g_airInst.airProperty.pin), "%s", (char *)notify->value);
	} else if (msgType == HSVC_PROPERTY_MSG_SET_AIRP2P_CHANNEL) {
		if (g_airInst.airProperty.channel != (int)notify->value) {
			g_airInst.airProperty.channel = (int)notify->value;
		}
	} else if (msgType == HSVC_PROPERTY_MSG_SET_CAST_AIRCAST_MODE) {
		if (g_airInst.airProperty.aircastMode != (int)notify->value) {
			g_airInst.airProperty.aircastMode = (int)notify->value;
			if (!g_airInst.airPlaying && g_airInst.svcIsEnable) {
				CastAirStopService();
				CastAirStartService();
			}
		}
	} else if (msgType == HSVC_PROPERTY_MSG_SET_SYSTEM_TV_TYPE) {
		if (g_airInst.airProperty.tvType != (int)notify->value) {
			CastAirSetDefaultResolution();
			g_airInst.airProperty.tvType = (int)notify->value;
		}
	}
}

static void CastAirGetPropertyCallback(const Request *request, const Response *response)
{
	uint16_t msgId = request->msgId;
	if (msgId == HSVC_PROPERTY_MSG_GET_CAST_MIRROR_ROTATE)
		g_airInst.airProperty.mirrorRotate = (unsigned int)response->data;
	else if (msgId == HSVC_PROPERTY_MSG_GET_CAST_MIRROR_AUTO_ROTATE)
		g_airInst.airProperty.mirrorAutoRotate = (unsigned int)response->data;
	else if (msgId == HSVC_PROPERTY_MSG_GET_CAST_MIRROR_FULL_SCREEN)
		g_airInst.airProperty.mirrorFullScreen = (unsigned int)response->data;
	else if (msgId == HSVC_PROPERTY_MSG_GET_CAST_AIRCAST_MODE)
		g_airInst.airProperty.aircastMode = (unsigned int)response->data;
	else if (msgId == HSVC_PROPERTY_MSG_GET_AUDIO_OUTPUT_VOLUME)
		g_airInst.airProperty.volume = (unsigned int)response->data;
	else if (msgId == HSVC_PROPERTY_MSG_GET_AIRP2P_PIN)
		snprintf(g_airInst.airProperty.pin, sizeof(g_airInst.airProperty.pin), "%s", (char *)response->data);
	else if (msgId == HSVC_PROPERTY_MSG_GET_AIRP2P_CHANNEL)
		g_airInst.airProperty.channel = (int)response->data;
	else if (msgId == HSVC_PROPERTY_MSG_GET_SYSTEM_TV_TYPE)
		g_airInst.airProperty.tvType = (int)response->data;
}

static int CastAirInitProperty(void)
{
	if (g_airInst.propId.serviceId == INVALID_INDEX) {
		g_airInst.propId = SAMGR_GetIdentity(HSVC_PROPERTY_SERVICE, NULL);
		Topic topic = TOPIC_HSVC_PROPERTY_NOTIFY;
		Consumer c1 = { .identity = INVALID_IDENTITY, .Notify = CastAirPropertyNotifyCallback };
		SAMGR_SubscribeTopic(&topic, &c1);

		Request request = { 0 };
		request.msgId = HSVC_PROPERTY_MSG_GET_CAST_AIRCAST_MODE;
		SAMGR_SendRequestSync((const Identity *)&g_airInst.propId, &request, CastAirGetPropertyCallback);
		request.msgId = HSVC_PROPERTY_MSG_GET_CAST_MIRROR_ROTATE;
		SAMGR_SendRequestSync((const Identity *)&g_airInst.propId, &request, CastAirGetPropertyCallback);
		request.msgId = HSVC_PROPERTY_MSG_GET_CAST_MIRROR_AUTO_ROTATE;
		SAMGR_SendRequestSync((const Identity *)&g_airInst.propId, &request, CastAirGetPropertyCallback);
		request.msgId = HSVC_PROPERTY_MSG_GET_CAST_MIRROR_FULL_SCREEN;
		SAMGR_SendRequestSync((const Identity *)&g_airInst.propId, &request, CastAirGetPropertyCallback);
		request.msgId = HSVC_PROPERTY_MSG_GET_AUDIO_OUTPUT_VOLUME;
		SAMGR_SendRequestSync((const Identity *)&g_airInst.propId, &request, CastAirGetPropertyCallback);
		request.msgId = HSVC_PROPERTY_MSG_GET_AIRP2P_PIN;
		SAMGR_SendRequestSync((const Identity *)&g_airInst.propId, &request, CastAirGetPropertyCallback);
		request.msgId = HSVC_PROPERTY_MSG_GET_AIRP2P_CHANNEL;
		SAMGR_SendRequestSync((const Identity *)&g_airInst.propId, &request, CastAirGetPropertyCallback);
		request.msgId = HSVC_PROPERTY_MSG_GET_SYSTEM_TV_TYPE;
		SAMGR_SendRequestSync((const Identity *)&g_airInst.propId, &request, CastAirGetPropertyCallback);
	}

	return 0;
}

static void *CastAirStopServiceThread(void *arg)
{
	(void)arg;
	pthread_mutex_lock(&g_airInst.svcMtx);
	if (g_airInst.svcIsEnable && hccast_air_service_is_started()) {
		CastAirStopService();
	}

	if (g_airInst.p2pSvcIsEnable && hccast_air_service_is_started()) {
		hccast_air_p2p_stop();
		hccast_air_service_stop();
	}
	pthread_mutex_unlock(&g_airInst.svcMtx);
	return NULL;
}

static void *CastAirHostapUpdateThread(void *arg)
{
	int num = (int)arg;
	pthread_mutex_lock(&g_airInst.svcMtx);
	printf("%s(), line:%d: num: %d\n", __func__, __LINE__, num);
	if (num) {
		if (g_airInst.svcIsEnable && !g_airInst.forceDisable && !hccast_air_service_is_started()) {
			CastAirStartService();
		}
	} else {
		if (g_airInst.svcIsEnable && hccast_air_service_is_started()) {
			CastAirStopService();
		}
	}
	pthread_mutex_unlock(&g_airInst.svcMtx);
	return NULL;
}

static void CastAirHostapUpdate(int num)
{
	pthread_t tid;
	pthread_attr_t attr;
	pthread_attr_init(&attr);
	pthread_attr_setstacksize(&attr, CAST_AIR_THREAD_STACK_SIZE);
	pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
	pthread_create(&tid, &attr, CastAirHostapUpdateThread, (void *)num);
	pthread_attr_destroy(&attr);
}

static void CastAirNetmgrNotifyCallback(Consumer *consumer, const Topic *topic, const Request *request)
{
	HsvcNetMgrNotifyTopic *notify = (HsvcNetMgrNotifyTopic *)request->data;
	(void)consumer;
	(void)topic;
	int16 msgType = notify->notifyType;

	switch (msgType) {
	case HSVC_NETMGR_NOTIFY_HOSTAP_UPDATE_STA_NUM: {
		CastAirHostapUpdate(notify->value);
		break;
	}
	case HSVC_NETMGR_NOTIFY_WIFI_CONNECT_SUCCESS:
		pthread_mutex_lock(&g_airInst.svcMtx);
		if (g_airInst.svcIsEnable && !hccast_air_service_is_started()) {
			CastAirStartService();
		}
		pthread_mutex_unlock(&g_airInst.svcMtx);
		break;
#if defined(CONFIG_HSVC_BT_HBT_USB)
	case HSVC_NETMGR_NOTIFY_DEVICE_ACTIVATED: {
		bool needRetry = false;

		CastAirInitNetMgrNotify();
		pthread_mutex_lock(&g_airInst.svcMtx);
		needRetry = g_airInst.p2pSvcIsEnable && !hccast_air_service_is_started()
			&& !g_airInst.p2pDeviceActivatedRetried;
		pthread_mutex_unlock(&g_airInst.svcMtx);
		if (needRetry) {
			Request request = {0};
			request.msgId = HSVC_NETMGR_MSG_GET_NET_INFO;
			SAMGR_SendRequest((const Identity *)&g_airInst.netMgrId, &request,
				CastAirP2pDeviceActivatedRetryCallback);
		}
		CastAirScheduleP2pHidInitAfterNetReady();
		break;
	}
#endif
	case HSVC_NETMGR_NOTIFY_AIRP2P_ENTERED: {
		pthread_mutex_lock(&g_airInst.svcMtx);
		if (g_airInst.p2pSvcIsEnable && !hccast_air_service_is_started()) {
			CastAirP2pStartService(0);
		}
		pthread_mutex_unlock(&g_airInst.svcMtx);
#if defined(CONFIG_HSVC_BT_HBT_USB)
		CastAirScheduleP2pHidInitAfterNetReady();
#endif
		break;
	}
	case HSVC_NETMGR_NOTIFY_P2P_CONNECT_FAILED:
	case HSVC_NETMGR_NOTIFY_P2P_DISCONNECTED: {
#ifdef __HCRTOS__
		pthread_mutex_lock(&g_airInst.svcMtx);
		if (g_airInst.p2pSvcIsEnable && !hccast_air_service_is_started()) {
			CastAirP2pStartService(0);
		}
		pthread_mutex_unlock(&g_airInst.svcMtx);
		break;
#endif
	}
#ifdef __HCRTOS__
	case HSVC_NETMGR_NOTIFY_P2P_CONNECTING:
#endif
	case HSVC_NETMGR_NOTIFY_DEVICE_REMOVED:
	case HSVC_NETMGR_NOTIFY_WIFI_CONNECTING: // include timeout, failed, etc.
	case HSVC_NETMGR_NOTIFY_WIFI_DISCONNECTED: {
		pthread_t tid;
		pthread_attr_t attr;
		pthread_attr_init(&attr);
		pthread_attr_setstacksize(&attr, CAST_AIR_THREAD_STACK_SIZE);
		pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
		pthread_create(&tid, &attr, CastAirStopServiceThread, NULL);
		pthread_attr_destroy(&attr);
		break;
	}
	case HSVC_NETMGR_NOTIFY_AIRP2P_EXCEPTION: {
		if (g_airInst.p2pSvcIsEnable && hccast_air_service_is_started()) {
			hccast_air_service_stop();
			hccast_air_p2p_stop();
			CastAirP2pResetService();
		}
		break;
	}
	default:
		break;
	}
}

static void CastAirInitNetMgrNotify(void)
{
	if (g_airInst.netMgrId.serviceId == INVALID_INDEX) {
		g_airInst.netMgrId = SAMGR_GetIdentity(HSVC_NETMGR_SERVICE, NULL);
		Topic topic = TOPIC_HSVC_NETMGR_NOTIFY;
		Consumer c1 = { .identity = INVALID_IDENTITY, .Notify = CastAirNetmgrNotifyCallback };
		SAMGR_SubscribeTopic(&topic, &c1);
	}
}

static void CastAirMiraNotifyCallback(Consumer *consumer, const Topic *topic, const Request *request)
{
	(void)consumer;
	(void)topic;
	HsvcCastMiraNotifyTopic *notify = (HsvcCastMiraNotifyTopic *)request->data;

	switch (notify->notifyType) {
	case HSVC_CAST_MIRA_NOTIFY_MEDIA_PREPARE_STOP: {
		printf("CastAirMiraNotifyCallback: MIRA_MEDIA_PREPARE_STOP\n");
		pthread_mutex_lock(&g_airInst.svcMtx);
		if (g_airInst.p2pSvcIsEnable && !hccast_air_service_is_started()) {
			CastAirP2pStartService(0);
		}
		pthread_mutex_unlock(&g_airInst.svcMtx);
		break;
	}
	default:
		break;
	}
}

static void CastAirInitMiraNotify(void)
{
	if (g_airInst.miraId.serviceId == INVALID_INDEX) {
		g_airInst.miraId = SAMGR_GetIdentity(HSVC_CAST_MIRA_SERVICE, NULL);
		Topic topic = TOPIC_HSVC_CAST_MIRA_NOTIFY;
		Consumer c1 = { .identity = INVALID_IDENTITY, .Notify = CastAirMiraNotifyCallback };
		SAMGR_SubscribeTopic(&topic, &c1);
	}
}

static void CastAirIcarNotifyCallback(Consumer *consumer, const Topic *topic, const Request *request)
{
	(void)consumer;
	(void)topic;
	HsvcCastIcarNotifyTopic *notify = (HsvcCastIcarNotifyTopic *)request->data;

	switch (notify->notifyType) {
	case HSVC_CAST_ICAR_NOTIFY_USB_DEVICE_REMOVE:
	case HSVC_CAST_ICAR_NOTIFY_WIRELESS_STOPPED: {
		pthread_mutex_lock(&g_airInst.svcMtx);
		g_airInst.forceDisable = false;
		if (g_airInst.svcIsEnable && !hccast_air_service_is_started()) {
			CastAirStartService();
		}
		pthread_mutex_unlock(&g_airInst.svcMtx);
		break;
	}
	default:
		break;
	}
}

static void CastAirInitIcarNotify(void)
{
	if (g_airInst.icarId.serviceId == INVALID_INDEX) {
		g_airInst.icarId = SAMGR_GetIdentity(HSVC_CAST_ICAR_SERVICE, NULL);
		Topic topic = TOPIC_HSVC_CAST_ICAR_NOTIFY;
		Consumer c1 = { .identity = INVALID_IDENTITY, .Notify = CastAirIcarNotifyCallback };
		SAMGR_SubscribeTopic(&topic, &c1);
	}
}

static void CastAirUmNotifyCallback(Consumer *consumer, const Topic *topic, const Request *request)
{
	(void)consumer;
	(void)topic;
	HsvcCastIcarNotifyTopic *notify = (HsvcCastIcarNotifyTopic *)request->data;

	switch (notify->notifyType) {
	case HSVC_CAST_UM_NOTIFY_IUM_DISCONNECTED:
	case HSVC_CAST_UM_NOTIFY_AUM_DISCONNECTED: {
		pthread_mutex_lock(&g_airInst.svcMtx);
		g_airInst.forceDisable = false;
		if (g_airInst.svcIsEnable && !hccast_air_service_is_started()) {
			CastAirStartService();
		}
		pthread_mutex_unlock(&g_airInst.svcMtx);
		break;
	}
	default:
		break;
	}
}

static void CastAirInitUmNotify(void)
{
	if (g_airInst.umId.serviceId == INVALID_INDEX) {
		g_airInst.umId = SAMGR_GetIdentity(HSVC_CAST_UM_SERVICE, NULL);
		Topic topic = TOPIC_HSVC_CAST_UM_NOTIFY;
		Consumer c1 = { .identity = INVALID_IDENTITY, .Notify = CastAirUmNotifyCallback };
		SAMGR_SubscribeTopic(&topic, &c1);
	}
}

static void CastAirSetServiceParam(char *deviceName, char *ifname)
{
	hccast_air_param_t airParam = {0};
	hccast_air_mp_func_t mediaFuc;

	mediaFuc.mp_uri_set = CastAirMediaSetUri;
	mediaFuc.mp_play = CastAirMediaPlay;
	mediaFuc.mp_pause = CastAirMediaPause;
	mediaFuc.mp_seek = CastAirMediaSeek;
	mediaFuc.mp_stop = CastAirMediaStop;
	mediaFuc.mp_status_get = CastAirMediaGetStatus;
	mediaFuc.mp_position_get = CastAirMediaGetPosition;
	mediaFuc.mp_duration_get = CastAirMediaGetDuration;
	mediaFuc.mp_volume_get = CastAirMediaGetVolume;
	mediaFuc.mp_volume_set = CastAirMediaSetvolume;
	mediaFuc.mp_m3u_info_update = CastAirMediaUpdateM3UInfo;

	strncpy(airParam.ifname, ifname, sizeof(airParam.ifname));
	if (g_airInst.p2pSvcIsEnable) {
		snprintf(airParam.service_name, sizeof(airParam.service_name), "%s%s", deviceName, CAST_AIR_P2P_SERVICE_SUFFIX);
		hccast_air_quick_mode_set(7);
	} else {
		hccast_air_quick_mode_set(2);
		snprintf(airParam.service_name, sizeof(airParam.service_name), "%s%s", deviceName, CAST_AIR_ITV_SERVICE_SUFFIX);
		if (g_airInst.airProperty.aircastMode == HSVC_PROPERTY_CAST_AIRCAST_MIRROR_ONLY) {
			airParam.aircast_mode = HCCAST_AIR_MODE_MIRROR_ONLY;
		} else {
			if (g_airInst.netSate == HSVC_NETMGR_STATE_P2PAP_MODE
			    || g_airInst.netSate == HSVC_NETMGR_STATE_AP_MODE)
				airParam.aircast_mode = HCCAST_AIR_MODE_MIRROR_ONLY;
			else
				airParam.aircast_mode = HCCAST_AIR_MODE_MIRROR_STREAM;
		}
	}

	CastAirSetDefaultResolution();

	airParam.mp_func = &mediaFuc;
	hccast_air_param_set(&airParam);
}
#if defined(CONFIG_HSVC_BT_HBT_USB)
static void CastAirP2pDeviceActivatedRetryCallback(const Request *request, const Response *response)
{
	(void)request;
	HsvcNetMgrNetInfo *resp = (HsvcNetMgrNetInfo *)response->data;
	bool doStartNetmgr = false;
	bool doStartHccast = false;

	if (!resp)
		return;

	pthread_mutex_lock(&g_airInst.svcMtx);
	g_airInst.netSate = resp->state;
	if (g_airInst.p2pSvcIsEnable && !hccast_air_service_is_started()
	    && !g_airInst.p2pDeviceActivatedRetried) {
		/*
		 * Early AIRP2P_START_SVC sets svcBitmap before HSM may accept the event.
		 * GetNetInfo() then reports SWITCHING_TO_AIRP2P even while HSM is still
		 * DEVICE_ACTIVATED, so treat both as "need (re)post to netmgr".
		 */
		if (resp->state == HSVC_NETMGR_STATE_DEVICE_ACTIVATED
		    || resp->state == HSVC_NETMGR_STATE_SWITCHING_TO_AIRP2P) {
			g_airInst.p2pDeviceActivatedRetried = true;
			doStartNetmgr = true;
		} else if (resp->state == HSVC_NETMGR_STATE_AIRP2P_MODE
			   || resp->state == HSVC_NETMGR_STATE_P2PAIRP2P_MODE) {
			g_airInst.p2pDeviceActivatedRetried = true;
			doStartHccast = true;
		}
	}
	pthread_mutex_unlock(&g_airInst.svcMtx);

	if (doStartNetmgr) {
		printf("%s: retry airp2p netmgr start (state=%d)\n", __func__, resp->state);
		CastAirP2pStartService(1);
	} else if (doStartHccast) {
		printf("%s: start hccast air service (state=%d)\n", __func__, resp->state);
		CastAirP2pStartService(0);
	}
}
#endif

static void CastAirGetNetInfoCallback(const Request *request, const Response *response)
{
	(void)request;
	(void)response;
	HsvcNetMgrNetInfo *resp = (HsvcNetMgrNetInfo *)response->data;
	Request req = {0};

	if (resp) {
		Request request = {0};
		g_airInst.isP2pOnlySupported = resp->isP2pOnlySupported;
		if (resp->state != HSVC_NETMGR_STATE_P2PAP_MODE \
		    && resp->state != HSVC_NETMGR_STATE_P2PSTA_CONNECTED \
		    && resp->state != HSVC_NETMGR_STATE_P2PAIRP2P_MODE \
		    && resp->state != HSVC_NETMGR_STATE_AP_MODE \
		    && resp->state != HSVC_NETMGR_STATE_STA_CONNECTED \
		    && resp->state != HSVC_NETMGR_STATE_AIRP2P_MODE \
		   ) {
			request.msgId = HSVC_NETMGR_MSG_AIR_START_SVC;
			SAMGR_SendRequest((const Identity *)&g_airInst.netMgrId, &request, NULL);

			return;
		}

		if ((resp->state == HSVC_NETMGR_STATE_AP_MODE \
			|| resp->state == HSVC_NETMGR_STATE_P2PAP_MODE) \
			&& resp->ap.staNum == 0) {
			return;
		}

		request.msgId = HSVC_NETMGR_MSG_AIR_START_SVC;
		SAMGR_SendRequest((const Identity *)&g_airInst.netMgrId, &request, NULL);

		g_airInst.netSate = resp->state;
		if (g_airInst.p2pSvcIsEnable)
			CastAirSetServiceParam(resp->devName, resp->airp2p.ifname);
		else
			CastAirSetServiceParam(resp->devName, "wlan0");
#ifdef __HCRTOS__
		if (g_airInst.p2pSvcIsEnable) {
			char ifname[32] = {0};
			snprintf(ifname, sizeof(ifname), "%s", resp->airp2p.ifname);
			CastAirSetP2pHostName(resp->devName);
			hccast_air_p2p_start(ifname, CastAirGetP2pChannel(ifname), g_airInst.airProperty.pin);
			req.msgId = HSVC_NETMGR_MSG_START_WPA; // to start mira
			SAMGR_SendRequest((const Identity *)&g_airInst.netMgrId, &req, NULL);
		}

		hccast_air_service_start();
#else
		if (!g_airInst.p2pSvcIsEnable) {
			hccast_air_service_start();
		}
#endif
	}
}

static int CastAirStartService(void)
{
	hccast_air_param_t airParam = {0};
	hccast_air_mp_func_t mediaFuc;
	Request request = {0};

	CastAirInitProperty();
	CastAirInitSceneSwitch();
	CastAirInitNetMgrNotify();
	CastAirInitIcarNotify();
	CastAirInitUmNotify();

	request.msgId = HSVC_NETMGR_MSG_GET_NET_INFO;
	SAMGR_SendRequest((const Identity *)&g_airInst.netMgrId, &request, CastAirGetNetInfoCallback);

	return 0;
}

static int CastAirStopService(void)
{
	hccast_air_service_stop();

	Request request = {0};
	request.msgId = HSVC_NETMGR_MSG_AIR_STOP_SVC;
	SAMGR_SendRequest((const Identity *)&g_airInst.netMgrId, &request, NULL);
	return 0;
}


// for hclinux only
static int Airp2pSetState(void *in, void *out)
{
	(void)in;
	(void)out;
#ifdef __linux__
	int fd = -1;
	if (!in) return -1;

	int enable = *(int *)in;
	fd = open("/proc/net/hc/airp2p_enable", O_RDWR);

	if (fd < 0) {
		printf("%s open error.\n", __func__);
		return -1;
	}

	write(fd, enable ? "1" : "0", 1);
	close(fd);
#endif
	return 0;
}

static int Airp2pSetChannel(void *in, void *out)
{
	(void)in;
	(void)out;
#ifdef __linux__
	return hccast_air_p2p_channel_set(g_airInst.airProperty.channel);
#else
	return 0;
#endif
}

static int Airp2pStartSvcCb(void *in, void *out)
{
	(void)out;
	HsvcNetMgrAirp2pStartParam *param = (HsvcNetMgrAirp2pStartParam *)in;
	char *ifname = param ? param->ifname : NULL;

	if (param) {
		CastAirSetP2pHostName(param->devName);
	}

	hccast_air_p2p_start(ifname, CastAirGetP2pChannel(ifname), g_airInst.airProperty.pin);
	hccast_air_service_start();
	return 0;
}

static int Airp2pStopSvcCb(void *in, void *out)
{
	(void)in;
	(void)out;
	hccast_air_p2p_stop();
	hccast_air_service_stop();
	return 0;
}

static int CastAirP2pStartService(int flag)
{
	hccast_air_param_t airParam = {0};
	hccast_air_mp_func_t mediaFuc;

	CastAirInitProperty();
	CastAirInitSceneSwitch();
	CastAirInitNetMgrNotify();
	CastAirInitMiraNotify();

	if (flag) {
		int len = sizeof(HsvcNetMgrAirCb);
		HsvcNetMgrAirCb *airCb = (HsvcNetMgrAirCb *)calloc(1, len);
		if (airCb == NULL) {
			return -1;
		}
		airCb->startAirp2pCb = Airp2pStartSvcCb;
		airCb->stopAirp2pCb = Airp2pStopSvcCb;
		airCb->switchChCb = Airp2pSetChannel;
		airCb->setStateCb = Airp2pSetState;

		Request request = {0};
		request.msgId = HSVC_NETMGR_MSG_AIRP2P_START_SVC;
		request.len = len;
		request.data = (void *)airCb;
		SAMGR_SendRequest((const Identity *)&g_airInst.netMgrId, &request, NULL);
	} else {
		Request request = {0};
		request.msgId = HSVC_NETMGR_MSG_GET_NET_INFO;
		SAMGR_SendRequest((const Identity *)&g_airInst.netMgrId, &request, CastAirGetNetInfoCallback);
	}
	return 0;
}

static int CastAirP2pResetService()
{
	hccast_air_param_t airParam = {0};
	hccast_air_mp_func_t mediaFuc;

	CastAirInitProperty();
	CastAirInitSceneSwitch();
	CastAirInitNetMgrNotify();
	CastAirInitMiraNotify();

	Request request = {0};
	request.msgId = HSVC_NETMGR_MSG_AIRP2P_RESET_SVC;
	SAMGR_SendRequest((const Identity *)&g_airInst.netMgrId, &request, NULL);
	return 0;
}

static void CastAirP2pStopServiceCallback(const Request *request, const Response *response)
{
	(void)request;
	(void)response;
}

static int CastAirP2pStopService(void)
{
	Request request = {0};

	hccast_air_p2p_stop();
	hccast_air_service_stop();
	request.msgId = HSVC_NETMGR_MSG_AIRP2P_STOP_SVC;
	SAMGR_SendRequestSync((const Identity *)&g_airInst.netMgrId, &request, CastAirP2pStopServiceCallback);
	return 0;
}

static int CastAirServiceInit(void)
{
	Topic topic = TOPIC_HSVC_CAST_AIR_NOTIFY;
	SAMGR_AddTopic(&topic);
	CastAirInstanceInit();
	hccast_air_service_init((hccast_air_event_callback)CastAirEventProcess);
#if defined(CONFIG_HSVC_CAST_HID_SINGLE_TOUCH) || defined(CONFIG_HSVC_CAST_HID_MULTI_TOUCH)
	hccast_air_hid_service_init();
#endif
#ifdef CONFIG_HSVC_CAST_HID_MULTI_TOUCH
	hccast_air_hidm_service_init();
#endif
}

static void CastAirCloseSession(int32_t sessionId, void *cookie)
{
	(void)sessionId;
	(void)cookie;
	pthread_mutex_lock(&g_airInst.svcMtx);
	g_airInst.closeSession = true;
	sem_post(&g_airInst.stopPlaySem);
	sem_post(&g_airInst.startPlaySem);
	sem_post(&g_airInst.sceneSwitchSem);

	if (g_airInst.svcIsEnable) {
		g_airInst.svcIsEnable = false;
		CastAirStopService();
	} else if (g_airInst.p2pSvcIsEnable) {
		g_airInst.p2pSvcIsEnable = false;
		CastAirP2pStopService();
	}
	CastAirBtHidDeinitService();
	SAMGR_CloseSession(g_airInst.avSessionId);
	g_airInst.avSessionId = INVALID_SESSION_ID;
	g_airInst.closeSession = false;
	sem_destroy(&g_airInst.stopPlaySem);
	sem_destroy(&g_airInst.startPlaySem);
	sem_destroy(&g_airInst.sceneSwitchSem);
	pthread_mutex_unlock(&g_airInst.svcMtx);
	CastAirSubDisplayNotifyTopic(false);
}

static int CastAirOpenSession(int sessionId)
{
	if (sessionId == INVALID_SESSION_ID)
		return -EINVAL;

	CastSetAudDecForce();
	CastGetSndDevsParam(&g_avSndDevs);
	hccast_com_audsink_set(g_avSndDevs);
	sem_init(&g_airInst.startPlaySem, 0, 0);
	sem_init(&g_airInst.stopPlaySem, 0, 0);
	sem_init(&g_airInst.sceneSwitchSem, 0, 0);
	CastAirSubDisplayNotifyTopic(true);

	Binder binder = {
		.OnSessionClosed = CastAirCloseSession,
		.cookie = NULL,
	};
	SAMGR_AddSessionBinder(sessionId, &binder, "CastAir");

	return 0;
}

static const char *GetName(Service *service)
{
	(void)service;
	return HSVC_CAST_AIR_SERVICE;
}

static BOOL Initialize(Service *service, Identity identity)
{
	(void)service;
	(void)identity;
	CastAirServiceInit();
	return TRUE;
}

static void CastAirSetMultiDis(HsvcMultiDisSetting *disSet)
{
	hccast_air_video_config_t video_config;

	if (VIDEO_PBP_OFF == disSet->pbpMode)
		video_config.video_pbp_mode = HCCAST_AIR_VIDEO_PBP_OFF;
	else if (VIDEO_PBP_2P_ON == disSet->pbpMode)
		video_config.video_pbp_mode = HCCAST_AIR_VIDEO_PBP_2P_ON;
	else
		video_config.video_pbp_mode = HCCAST_AIR_VIDEO_PBP_MULTI_SCREEN_ON;

	if (VIDEO_PBP_SCREEN_ALL == disSet->screenMode)
		video_config.video_pbp_screen = HCCAST_AIR_VIDEO_PBP_SCREEN_ALL;
	else if (VIDEO_PBP_SCREEN_PRIMARY == disSet->screenMode)
		video_config.video_pbp_screen = HCCAST_AIR_VIDEO_PBP_SCREEN_PRIMARY;
	else
		video_config.video_pbp_screen = HCCAST_AIR_VIDEO_PBP_SCREEN_SECONDARY;

	video_config.video_dis_type = DIS_TYPE_HD == disSet->disType ?
	                              HCCAST_AIR_VIDEO_DIS_TYPE_HD : HCCAST_AIR_VIDEO_DIS_TYPE_UHD;

	video_config.video_dis_layer = DIS_LAYER_MAIN == disSet->disLayer ?
	                               HCCAST_AIR_VIDEO_DIS_LAYER_MAIN : HCCAST_AIR_VIDEO_DIS_LAYER_AUXP;

	hccast_air_video_config_set(&video_config);
}

static BOOL MessageHandle(Service *service, Request *msg)
{
	int32_t sessionId = (int32_t)msg->msgValue;

	(void)service;
	switch (msg->msgId) {
	case HSVC_CAST_AIR_MSG_OPEN_SESSION: {
		GetMultiDisSetting(MULTI_DIS_CAST_WIFI, &g_airInst.disSetting);
		CastAirSetMultiDis(&g_airInst.disSetting);
		int ret = CastAirOpenSession(sessionId);
		Response response = { .data = (void *)ret, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_CAST_AIR_MSG_START_SVC: {
		printf("%s(Air), line:%d. Recv start svc.\n", __func__, __LINE__);
		pthread_mutex_lock(&g_airInst.svcMtx);
		g_airInst.svcIsEnable = true;
		g_airInst.forceDisable = false;
		CastAirStartService();
		CastAirBtHidInitService();
		pthread_mutex_unlock(&g_airInst.svcMtx);
		break;
	}

	case HSVC_CAST_AIR_MSG_STOP_SVC: {
		printf("%s(Air), line:%d. Recv stop svc.\n", __func__, __LINE__);
		pthread_mutex_lock(&g_airInst.svcMtx);
		g_airInst.svcIsEnable = false;
		CastAirStopService();
		pthread_mutex_unlock(&g_airInst.svcMtx);
		break;
	}

	case HSVC_CAST_AIR_MSG_START_P2P_SVC: {
		printf("%s(Air), line:%d. Recv start airp2p svc.\n", __func__, __LINE__);
		pthread_mutex_lock(&g_airInst.svcMtx);
		if (g_airInst.p2pSvcIsEnable == false) {
			g_airInst.p2pSvcIsEnable = true;
			CastAirP2pStartService(1);
			#if defined(CONFIG_HSVC_BT_HBT_USB)
			g_airInst.p2pHidInitPending = true;
			#else
			CastAirBtHidInitService();
			#endif
		}
		pthread_mutex_unlock(&g_airInst.svcMtx);
		break;
	}

	case HSVC_CAST_AIR_MSG_STOP_P2P_SVC: {
		printf("%s(Air), line:%d. Recv stop airp2p svc.\n", __func__, __LINE__);
		pthread_mutex_lock(&g_airInst.svcMtx);
		#if defined(CONFIG_HSVC_BT_HBT_USB)
		g_airInst.p2pHidInitPending = false;
		g_airInst.p2pHidInitDeferGen++;
		#endif
		if (g_airInst.p2pSvcIsEnable) {
			g_airInst.p2pSvcIsEnable = false;
			#if defined(CONFIG_HSVC_BT_HBT_USB)
			g_airInst.p2pDeviceActivatedRetried = false;
			#endif
			CastAirP2pStopService();
		}
		pthread_mutex_unlock(&g_airInst.svcMtx);
		break;
	}

	case HSVC_CAST_AIR_MSG_STOP_PLAYING: {
		printf("%s(Air), line:%d. Recv stop playing.\n", __func__, __LINE__);
		CastAirSceneStopPlaying();
		break;
	}

	case HSVC_CAST_AIR_MSG_PAUSE_MEDIA: {
		hccast_air_mp_status_update(HCCAST_AIR_MP_STATUS_PAUSED);
		CastAirAVPause(true);
		break;
	}

	case HSVC_CAST_AIR_MSG_RESUME_MEDIA: {
		hccast_air_mp_status_update(HCCAST_AIR_MP_STATUS_PLAYING);
		CastAirAVResume(true);
		break;
	}

	case HSVC_CAST_AIR_MSG_SEEK_MEDIA: {
		printf("%s(Dial), line:%d. Seek position: %d\n", __func__, __LINE__, (int)msg->data);
		hccast_air_mp_status_update(HCCAST_AIR_MP_STATUS_BUFFERING);
		CastAirAVSeek((unsigned int)msg->data, false);
		break;
	}

	case HSVC_CAST_AIR_MSG_GET_MEDIA_DURATION: {
		Response response = { .data = (void *)g_airInst.airMediaDuration, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_CAST_AIR_MSG_GET_MEDIA_IS_LIVE: {
		CastAirGetAvInfo();
		Response response = { .data = (void *)(uintptr_t)(g_airInst.airMediaIsLive ? 1 : 0), .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_CAST_AIR_MSG_GET_MEDIA_POSITION: {
		CastAirAVGetPosition(true);
		Response response = { .data = (void *)g_airInst.airMediaPosition, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_CAST_AIR_MSG_TRIGGER_START_PLAY: {
		printf("%s(Air), line:%d. Recv trigger start play.\n", __func__, __LINE__);
		sem_post(&g_airInst.startPlaySem);
		break;
	}

	case HSVC_CAST_AIR_MSG_TRIGGER_STOP_PLAY: {
		printf("%s(Air), line:%d. Recv trigger stop play.\n", __func__, __LINE__);
		sem_post(&g_airInst.stopPlaySem);
		break;
	}

	case HSVC_CAST_AIR_MSG_IS_DEMO: {
		Response response = { .data = (void *)g_airInst.isDemo, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_CAST_AIR_MSG_IS_P2P_DEMO: {
		Response response = { .data = (void *)g_airInst.isP2pDemo, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_CAST_AIR_MSG_IS_HID_DEMO: {
		Response response = { .data = (void *)g_airInst.isHidDemo, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_CAST_AIR_MSG_IS_HIDM_DEMO: {
		Response response = { .data = (void *)g_airInst.isHidmDemo, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_CAST_AIR_MSG_GET_PLAY_STATUS: {
		Response response = { .data = (void *)g_airInst.airPlaying, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_CAST_AIR_MSG_TAKE_VIDEO: {
		hccast_air_video_take();
		break;
	}

	case HSVC_CAST_AIR_MSG_UNTAKE_VIDEO: {
		hccast_air_video_untake();
		break;
	}

	case HSVC_CAST_AIR_MSG_TAKE_AUDIO: {
		hccast_air_audio_take();
		break;
	}

	case HSVC_CAST_AIR_MSG_UNTAKE_AUDIO: {
		hccast_air_audio_untake();
		break;
	}

	default:
		break;
	}

	return TRUE;
}

static TaskConfig GetTaskConfig(Service *service)
{
	TaskConfig config = { LEVEL_HIGH, PRI_NORMAL, CAST_AIR_THREAD_STACK_SIZE, 20, SINGLE_TASK };
	(void)service;
	return config;
}

static Service g_castAirService = { GetName, Initialize, MessageHandle, GetTaskConfig };

static void Init(void)
{
	SAMGR_GetInstance()->RegisterService(&g_castAirService);
	hsvc_log(HSVC_LL_INFO, "Register CAST AIR Service");
}

SYSEX_SERVICE_INIT(Init);

#if 0
static int AirStartTest(int argc, char *argv[])
{
	Identity id = SAMGR_GetIdentity(HSVC_CAST_AIR_SERVICE, NULL);
	Request request = {
		.msgId = HSVC_CAST_AIR_MSG_START_SVC,
		.len = 0,
		.data = NULL,
	};
	SAMGR_SendRequest((const Identity *)&id, &request, NULL);
	return 0;
}

static int AirStopTest(int argc, char *argv[])
{
	Identity id = SAMGR_GetIdentity(HSVC_CAST_AIR_SERVICE, NULL);
	Request request = {
		.msgId = HSVC_CAST_AIR_MSG_STOP_SVC,
		.len = 0,
		.data = NULL,
	};
	SAMGR_SendRequest((const Identity *)&id, &request, NULL);
	return 0;
}

static int AirSessionOpenTest(int argc, char *argv[])
{
	Identity id = SAMGR_GetIdentity(HSVC_CAST_AIR_SERVICE, NULL);
	Request request = {
		.msgId = HSVC_CAST_AIR_MSG_OPEN_SESSION,
		.len = 0,
		.data = NULL,
	};
	SAMGR_SendRequest((const Identity *)&id, &request, NULL);
	g_airInst.testEnable = true;
	return 0;
}

static int AirVideoTakeTest(int argc, char *argv[])
{
	Identity id = SAMGR_GetIdentity(HSVC_CAST_AIR_SERVICE, NULL);
	Request request = {
		.msgId = HSVC_CAST_AIR_MSG_TAKE_VIDEO,
		.len = 0,
		.data = NULL,
	};
	SAMGR_SendRequest((const Identity *)&id, &request, NULL);
	g_airInst.testEnable = true;
	return 0;
}

static int AirVideoUnTakeTest(int argc, char *argv[])
{
	Identity id = SAMGR_GetIdentity(HSVC_CAST_AIR_SERVICE, NULL);
	Request request = {
		.msgId = HSVC_CAST_AIR_MSG_UNTAKE_VIDEO,
		.len = 0,
		.data = NULL,
	};
	SAMGR_SendRequest((const Identity *)&id, &request, NULL);
	g_airInst.testEnable = true;
	return 0;
}

static int AirAudioTakeTest(int argc, char *argv[])
{
	Identity id = SAMGR_GetIdentity(HSVC_CAST_AIR_SERVICE, NULL);
	Request request = {
		.msgId = HSVC_CAST_AIR_MSG_TAKE_AUDIO,
		.len = 0,
		.data = NULL,
	};
	SAMGR_SendRequest((const Identity *)&id, &request, NULL);
	g_airInst.testEnable = true;
	return 0;
}

static int AirAudioUnTakeTest(int argc, char *argv[])
{
	Identity id = SAMGR_GetIdentity(HSVC_CAST_AIR_SERVICE, NULL);
	Request request = {
		.msgId = HSVC_CAST_AIR_MSG_UNTAKE_AUDIO,
		.len = 0,
		.data = NULL,
	};
	SAMGR_SendRequest((const Identity *)&id, &request, NULL);
	g_airInst.testEnable = true;
	return 0;
}

#include <kernel/lib/console.h>
CONSOLE_CMD(air, NULL, NULL, CONSOLE_CMD_MODE_SELF, "cast air entry")
CONSOLE_CMD(start, "air", AirStartTest, CONSOLE_CMD_MODE_SELF, "stop aircast")
CONSOLE_CMD(stop, "air", AirStopTest, CONSOLE_CMD_MODE_SELF, "start aircast")
CONSOLE_CMD(open, "air", AirSessionOpenTest, CONSOLE_CMD_MODE_SELF, "air test")
CONSOLE_CMD(video_take, "air", AirVideoTakeTest, CONSOLE_CMD_MODE_SELF, "air test")
CONSOLE_CMD(video_untake, "air", AirVideoUnTakeTest, CONSOLE_CMD_MODE_SELF, "air test")
CONSOLE_CMD(audio_take, "air", AirAudioTakeTest, CONSOLE_CMD_MODE_SELF, "air test")
CONSOLE_CMD(audio_untake, "air", AirAudioUnTakeTest, CONSOLE_CMD_MODE_SELF, "air test")
#endif
