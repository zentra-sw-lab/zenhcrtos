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
#include <pthread.h>
#include <log_inner.h>
#include <semaphore.h>

#include <hsvc_bt.h>
#include <hsvc_cast_air.h>
#include <hsvc_cast_acar.h>
#include <hsvc_cast_um.h>
#include <hsvc_net_mgr.h>
#include <hsvc_property.h>
#include <hsvc_display_mgr.h>
#include <hsvc_com_inner.h>
#include <hudi/hudi_display.h>
#include <hccast2/hccast_acar.h>
#include <hsvc_cast_hid.h>
#include <hidalgo/hccast_hid.h>
#include "cast_scene.h"

#define PROP_ACAR_PAIR_PARAM    "acar.pair.param"
#define OEM_ICON_PATH			"/hcdemo_files/acar_home.png"
#define OEM_ICON_NAME			"Home"
#define NETIF_NAME_WL			"wlan0"
#define NETIF_NAME_USB			"usb0"

static int CastAcarStartBtService(void);
static int CastAcarStopBtService(void);
static int CastAcarStartUmService();
static int CastAcarStopUmService();
static void CastAcarStartWirelessService(void);
static void CastAcarStopWirelessService(void);
static int CastAcarSceneSwitch(void);
static int CastAcarStartBtServiceEx(void);

#define CAST_ACAR_THREAD_STACK_SIZE          (0x2000)

typedef enum {
	ACAR_CONNECT_IDLE,
	ACAR_CONNECT_BT,
	ACAR_CONNECT_WIRED,
} AcarConnectMode;

typedef struct {
	int pairDataLen;
	char pairData[10240];
} AcarPairParam;

typedef struct {
	int mirrorFullScreen;
	int mirrorAutoRotate;
	unsigned int tvType;
	HsvcZoomInfo zoomInfo;
	HsvcDisplayMgrFlipParam flipParam;
	HsvcPropertyCastMirrorRotate mirrorRotate;
	AcarPairParam pairParam;
	HsvcCastAcarDriverPositionType driverPosition;
} AcarProperty;

typedef struct {
	int settingWidth;
	int settingHeight;
	int effectWidth;
	int effectHeight;
	bool displayConfigDirty;
	int apCh;
	int keyChainLen;
	int apNum;
	char apPwd[64];
	char apSsid[64];
	char apIp[16];
	unsigned int acarDisMode;
	unsigned char btMac[6];
	unsigned char wifiMac[18];
	unsigned char *keyChainData;
	sem_t stopSem;
	sem_t startSem;
	sem_t sceneSwitchSem;
	Identity btId;
	Identity netMgrId;
	Identity propId;
	Identity displayId;
	Identity castHidId;
	Identity sceneId;
	Identity airId;
	Identity umId;
	pthread_mutex_t instMtx;
	pthread_mutex_t svcMtx;
	pthread_t sceneTid;
	pthread_t wlStartTid;
	bool isWiredDemo;
	bool isWirelessDemo;
	bool isApEnable;
	bool isBtSvcEnable;
	bool isUmSvcEnable;
	bool isPlaying;
	bool isBtValid;
	bool isAutoConnect;
	bool PlayStopping;
	bool Switching;
	bool SwitchFail;
	bool usbConnected;
	bool isReconnect;
	bool reprojecting;
	bool touchEnable;
	bool sppConnected;
	bool needReconfigure;
	HsvcCastAcarAudioOutputMode audioOutputMode; /* sticky: CAR or PHONE */
	HsvcCastSceneType sceneType[HSVC_CAST_SCENE_MAX];
	AcarConnectMode curAcarMode;
	AcarProperty acarProperty;
	HsvcMultiDisSetting disSetting;
	// hccast_acar_play_mode_state_t playModeState;
	HsvcCastHidSetVideoInfoReq lastAcarVideoInfo;
	int videoDensity;
	bool sessionStart;
	unsigned char clientMac[6];
} AcarInstance;

AcarInstance g_acarInst = {.videoDensity = 160, 0};
static bool g_isStaAuthorized = false;

typedef struct {
	bool btSvcEnabled;
	bool btValid;
	bool autoConnect;
	bool reprojecting;
	bool apEnabled;
	bool sppConnected;
	AcarConnectMode mode;
} CastAcarConnectSnapshot;

static bool CastAcarRefreshDisplayDirtyLocked(void)
{
	g_acarInst.displayConfigDirty = (g_acarInst.effectWidth > 0 && g_acarInst.effectHeight > 0 && \
		(g_acarInst.effectWidth != g_acarInst.settingWidth || \
		 g_acarInst.effectHeight != g_acarInst.settingHeight)) || \
		g_acarInst.needReconfigure;
	return g_acarInst.displayConfigDirty;
}

static bool CastAcarRefreshDisplayDirty(void)
{
	bool dirty = false;

	pthread_mutex_lock(&g_acarInst.instMtx);
	dirty = CastAcarRefreshDisplayDirtyLocked();
	pthread_mutex_unlock(&g_acarInst.instMtx);

	return dirty;
}

static void CastAcarGetConnectSnapshotLocked(CastAcarConnectSnapshot *snapshot)
{
	snapshot->btSvcEnabled = g_acarInst.isBtSvcEnable;
	snapshot->btValid = g_acarInst.isBtValid;
	snapshot->autoConnect = g_acarInst.isAutoConnect;
	snapshot->reprojecting = g_acarInst.reprojecting;
	snapshot->apEnabled = g_acarInst.isApEnable;
	snapshot->sppConnected = g_acarInst.sppConnected;
	snapshot->mode = g_acarInst.curAcarMode;
}

static void CastAcarSetReconnectState(bool reconnect, bool reprojecting)
{
	pthread_mutex_lock(&g_acarInst.instMtx);
	g_acarInst.isReconnect = reconnect;
	g_acarInst.reprojecting = reprojecting;
	pthread_mutex_unlock(&g_acarInst.instMtx);
}

static void CastAcarLogWppFailure(void)
{
	CastAcarConnectSnapshot snapshot = {0};
	bool isPlaying = false;

	pthread_mutex_lock(&g_acarInst.instMtx);
	CastAcarGetConnectSnapshotLocked(&snapshot);
	isPlaying = g_acarInst.isPlaying;
	pthread_mutex_unlock(&g_acarInst.instMtx);

	hsvc_log(HSVC_LL_WARNING,
		"[ACAR] WPP failed (mode: %d, reprojecting: %d, isPlaying: %d, sppConnected: %d)\n",
		snapshot.mode, snapshot.reprojecting, isPlaying, snapshot.sppConnected);
}

static void CastAcarProjectionReset(bool publishFail)
{
	Topic topic = TOPIC_HSVC_CAST_ACAR_NOTIFY;
	HsvcCastAcarNotifyTopic notify = {0};
	bool wasReprojecting = false;
	AcarConnectMode previousMode = ACAR_CONNECT_IDLE;

	pthread_mutex_lock(&g_acarInst.instMtx);
	wasReprojecting = g_acarInst.reprojecting;
	previousMode = g_acarInst.curAcarMode;
	g_acarInst.isReconnect = false;
	g_acarInst.reprojecting = false;
	g_acarInst.isPlaying = false;
	if (g_acarInst.curAcarMode == ACAR_CONNECT_BT) {
		g_acarInst.curAcarMode = ACAR_CONNECT_IDLE;
	}
	pthread_mutex_unlock(&g_acarInst.instMtx);

	hccast_acar_avplayer_take_video_set(HCCAST_ACAR_VIDEO_FOCUS_PROJECTED);
	hsvc_log(HSVC_LL_NOTICE,
		"[ACAR] Projection reset (wasReprojecting: %d, publishFail: %d, mode: %d -> %d)\n",
		wasReprojecting, publishFail, previousMode,
		previousMode == ACAR_CONNECT_BT ? ACAR_CONNECT_IDLE : previousMode);

	if (publishFail && wasReprojecting) {
		notify.notifyType = HSVC_CAST_ACAR_NOTIFY_REPROJECT_FAILED;
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
	}
}

static int CastAcarInstallSppRxCb(void)
{
	HsvcBtSetSppRxCbReq *cbReq = (HsvcBtSetSppRxCbReq *)malloc(sizeof(HsvcBtSetSppRxCbReq));
	if (cbReq == NULL) {
		return -1;
	}

	cbReq->sppRxPacket = hccast_acar_bt_feed;
	Request request = {
		.msgId = HSVC_BT_MSG_SET_SPP_RX_CB,
		.data = (void *)cbReq,
		.len = sizeof(HsvcBtSetSppRxCbReq)
	};

	return SAMGR_SendRequestSync((const Identity *)&g_acarInst.btId, &request, NULL);
}

static int CastAcarTriggerWirelessConnect(const char *reason)
{
	CastAcarConnectSnapshot snapshot = {0};
	bool canTrigger = false;
	bool reprojection = false;

	pthread_mutex_lock(&g_acarInst.instMtx);
	CastAcarGetConnectSnapshotLocked(&snapshot);
	pthread_mutex_unlock(&g_acarInst.instMtx);

	reprojection = snapshot.reprojecting &&
		snapshot.btSvcEnabled &&
		snapshot.btValid;
	canTrigger = !snapshot.reprojecting &&
			(snapshot.mode == ACAR_CONNECT_IDLE) &&
			snapshot.apEnabled &&
			snapshot.btSvcEnabled &&
			snapshot.btValid &&
			snapshot.autoConnect &&
			snapshot.sppConnected;

	if (reprojection) {
		hsvc_log(HSVC_LL_NOTICE, "[ACAR] trigger wireless connect(%s): reprojection start\n", reason);
		return hccast_acar_bt_request_projection_start();
	}

	if (!canTrigger) {
		hsvc_log(HSVC_LL_NOTICE, "[ACAR] trigger wireless connect(%s): conditions not met (mode: %d, reprojecting: %d, \
			apEnabled: %d, btSvcEnabled: %d, btValid: %d, autoConnect: %d, sppConnected: %d)\n", reason, snapshot.mode, \
			snapshot.reprojecting, snapshot.apEnabled, snapshot.btSvcEnabled, snapshot.btValid, snapshot.autoConnect, \
			snapshot.sppConnected);
		return 0;
	}

	hsvc_log(HSVC_LL_NOTICE, "[ACAR] trigger wireless connect(%s): scheduling wireless connect\n", reason);
	return CastAcarStartBtServiceEx();
}

static void CastAcarFillConfigs(hccast_acar_args_t *configs, const char *netifName, bool wireless)
{
	char apSsid[sizeof(g_acarInst.apSsid)] = {0};
	char apPwd[sizeof(g_acarInst.apPwd)] = {0};
	char wifiMac[sizeof(g_acarInst.wifiMac)] = {0};
	char apIp[sizeof(g_acarInst.apIp)] = {0};
	unsigned char btMac[sizeof(g_acarInst.btMac)] = {0};
	int apCh = 0;
	int settingWidth = 0;
	int settingHeight = 0;

	memset(configs, 0, sizeof(*configs));

	pthread_mutex_lock(&g_acarInst.instMtx);
	memcpy(apSsid, g_acarInst.apSsid, sizeof(apSsid));
	memcpy(apPwd, g_acarInst.apPwd, sizeof(apPwd));
	memcpy(wifiMac, g_acarInst.wifiMac, sizeof(wifiMac));
	memcpy(apIp, g_acarInst.apIp, sizeof(apIp));
	memcpy(btMac, g_acarInst.btMac, sizeof(btMac));
	apCh = g_acarInst.apCh;
	settingWidth = g_acarInst.settingWidth;
	settingHeight = g_acarInst.settingHeight;
	pthread_mutex_unlock(&g_acarInst.instMtx);

	if (wireless) {
		snprintf(configs->wifi_ssid, sizeof(configs->wifi_ssid), "%s", apSsid);
		snprintf(configs->wifi_passwd, sizeof(configs->wifi_passwd), "%s", apPwd);
		snprintf(configs->wifi_bssid, sizeof(configs->wifi_bssid), "%s", wifiMac);
		memcpy(configs->bt_mac, btMac, sizeof(btMac));
		snprintf(configs->wifi_ip_address, sizeof(configs->wifi_ip_address), "%s", apIp);
		configs->wifi_ch = apCh;
	}

	if (settingWidth == 1280 && settingHeight == 720) {
		configs->video_resolution = HCCAST_ACAR_VIDEO_RES_1280x720;
	} else if (settingWidth == 720 && settingHeight == 1280) {
		configs->video_resolution = HCCAST_ACAR_VIDEO_RES_720x1280;
	} else {
		configs->video_resolution = HCCAST_ACAR_VIDEO_RES_1280x720;
	}

	configs->video_density = g_acarInst.videoDensity;
	configs->driver_postion = g_acarInst.acarProperty.driverPosition;
	configs->video_fps = HCCAST_ACAR_VIDEO_FPS_30;
	strncpy(configs->netif_name, netifName, sizeof(configs->netif_name));
}

static void CastAcarApplyDisplayConfig(void)
{
	hccast_acar_args_t configs;
	AcarConnectMode mode = ACAR_CONNECT_IDLE;

	pthread_mutex_lock(&g_acarInst.instMtx);
	mode = g_acarInst.curAcarMode;
	pthread_mutex_unlock(&g_acarInst.instMtx);

	if (mode == ACAR_CONNECT_BT) {
		CastAcarFillConfigs(&configs, NETIF_NAME_WL, true);
	} else {
		CastAcarFillConfigs(&configs, NETIF_NAME_USB, false);
	}

	hccast_acar_update_display_config(&configs);
}

static void CastAcarRequestProjectionReconfigure(void)
{
	AcarConnectMode mode = ACAR_CONNECT_IDLE;
	hccast_acar_args_t configs;

	pthread_mutex_lock(&g_acarInst.instMtx);
	if (g_acarInst.reprojecting) {
		pthread_mutex_unlock(&g_acarInst.instMtx);
		return;
	}

	mode = g_acarInst.curAcarMode;
	pthread_mutex_unlock(&g_acarInst.instMtx);
	CastAcarSetReconnectState(true, true);

	CastAcarApplyDisplayConfig();
	g_acarInst.needReconfigure = false;

	if (mode == ACAR_CONNECT_BT) {
		hccast_acar_wireless_projection_reconfigure();
		return;
	}

	if (mode == ACAR_CONNECT_WIRED) {
		CastAcarFillConfigs(&configs, NETIF_NAME_USB, false);
		hccast_acar_usb_stop();
		hccast_acar_usb_start(&configs);
	}
}
static char g_acarUuid[16] = {0x4D, 0xE1, 0x7A, 0x00, 0x52, 0xCB, 0x11, 0xE6, 0xBD, 0xF4, 0x08, 0x00, 0x20, 0x0C, 0x9A, 0x66};

static int CastAcarInstanceInit(void)
{
	memset(&g_acarInst, 0, sizeof(AcarInstance));
	pthread_mutex_init(&g_acarInst.instMtx, NULL);
	pthread_mutex_init(&g_acarInst.svcMtx, NULL);
	sem_init(&g_acarInst.stopSem, 0, 0);
	sem_init(&g_acarInst.startSem, 0, 0);
	g_acarInst.propId.serviceId = INVALID_INDEX;
	g_acarInst.displayId.serviceId = INVALID_INDEX;
	g_acarInst.castHidId.serviceId = INVALID_INDEX;
	g_acarInst.sceneId.serviceId = INVALID_INDEX;
	g_acarInst.btId = SAMGR_GetIdentity(HSVC_BT_SERVICE, NULL);
	g_acarInst.netMgrId = SAMGR_GetIdentity(HSVC_NETMGR_SERVICE, NULL);
	g_acarInst.isWiredDemo = false;
	g_acarInst.isWirelessDemo = false;
	g_acarInst.isApEnable = false;
	g_acarInst.isBtSvcEnable = false;
	g_acarInst.isUmSvcEnable = false;
	g_acarInst.curAcarMode = ACAR_CONNECT_IDLE;
	g_acarInst.touchEnable = true;
	return 0;
}

static inline int Freq2Channel(int freq)
{
	if (freq == 2484)
		return 14;
	else if (freq < 2484)
		return (freq - 2407) / 5;
	else if (freq >= 4910 && freq <= 4980)
		return (freq - 4000) / 5;
	else if (freq <= 45000)
		return (freq - 5000) / 5;
	else if (freq >= 58320 && freq <= 64800)
		return (freq - 56160) / 2160;
	else
		return 0;
}

static int CastAcarConvertDrvRotateTypeToAcar(rotate_type_e rotateType)
{
	const int drvRotateTypeToAcarMap[] = {
		[ROTATE_TYPE_0] = HCCAST_ACAR_SCREEN_ROTATE_0,
		[ROTATE_TYPE_90] = HCCAST_ACAR_SCREEN_ROTATE_90,
		[ROTATE_TYPE_180] = HCCAST_ACAR_SCREEN_ROTATE_180,
		[ROTATE_TYPE_270] = HCCAST_ACAR_SCREEN_ROTATE_270,
	};
	return rotateType <= ROTATE_TYPE_270 ? drvRotateTypeToAcarMap[rotateType] : HCCAST_ACAR_SCREEN_ROTATE_0;
}

static int CastAcarConvertSetingRotateTypeToDrv(HsvcPropertyCastMirrorRotate setingRotateType)
{
	const int rotateTypeToDrvMap[] = {
		[HSVC_PROPERTY_CAST_MIRROR_ROTATE_0] = ROTATE_TYPE_0,
		[HSVC_PROPERTY_CAST_MIRROR_ROTATE_90] = ROTATE_TYPE_90,
		[HSVC_PROPERTY_CAST_MIRROR_ROTATE_180] = ROTATE_TYPE_180,
		[HSVC_PROPERTY_CAST_MIRROR_ROTATE_270] = ROTATE_TYPE_270,
	};
	return setingRotateType <= HSVC_PROPERTY_CAST_MIRROR_ROTATE_270 ? rotateTypeToDrvMap[setingRotateType] : ROTATE_TYPE_0;
}

static int CastAcarConvertDrvFlipTypeToAcar(mirror_type_e mirrorType)
{
	const int drvFlipTypeToAcarMap[] = {
		[MIRROR_TYPE_NONE] = HCCAST_ACAR_SCREEN_FLIP_NONE,
		[MIRROR_TYPE_LEFTRIGHT] = HCCAST_ACAR_SCREEN_FLIP_LEFTRIGHT,
		[MIRROR_TYPE_UPDOWN] = HCCAST_ACAR_SCREEN_FLIP_UPDOWN,
	};
	return mirrorType <= MIRROR_TYPE_UPDOWN ? drvFlipTypeToAcarMap[mirrorType] : HCCAST_ACAR_SCREEN_FLIP_NONE;
}

static void CastAcarSetAspectMode(dis_tv_mode_e ratio, dis_mode_e disMode, dis_scale_avtive_mode_e activeMode)
{
	hudi_handle disHdl = NULL;

	if (hudi_display_open(&disHdl) == 0) {
		dis_aspect_mode_t aspect = {0};
		aspect.distype = g_acarInst.disSetting.disType;//DIS_TYPE_HD;
		aspect.layer = g_acarInst.disSetting.disLayer;
		aspect.tv_mode = ratio;
		aspect.dis_mode = disMode;
		aspect.active_mode = activeMode;
		hudi_display_aspect_set(disHdl, &aspect);
		hudi_display_close(disHdl);
	}
}

static void CastAcarSetDefaultResolution(void)
{
	if (!g_acarInst.settingWidth || !g_acarInst.settingHeight) {
		g_acarInst.settingWidth = 1280;
		g_acarInst.settingHeight = 720;
	}
}

static void CastAcarGetSystemFlipInfoCallback(const Request *request, const Response *response)
{
	(void)request;
	if (response->data == NULL)
		return;
	memcpy(&g_acarInst.acarProperty.flipParam, response->data, sizeof(HsvcDisplayMgrFlipParam));
}

static void CastAcarGetSystemFlipInfo(void)
{
	if (g_acarInst.displayId.serviceId == INVALID_INDEX) {
		g_acarInst.displayId = SAMGR_GetIdentity(HSVC_DISPLAYMGR_SERVICE, NULL);
	}

	if (g_acarInst.displayId.serviceId != INVALID_SESSION_ID) {
		Request request = {0};
		request.msgId = HSVC_DISPLAYMGR_MSG_GET_FLIP_PARAM;
		if (DIS_TYPE_HD == g_acarInst.disSetting.disType)
			request.data = (void*)HSVC_DIS_TYPE_HD;
		else
			request.data = (void*)HSVC_DIS_TYPE_UHD;
		SAMGR_SendRequestSync((const Identity *)&g_acarInst.displayId, &request, CastAcarGetSystemFlipInfoCallback);
	}
}

static void CastAcarDisplayNotifyCallback(Consumer *consumer, const Topic *topic, const Request *request)
{
	(void)consumer;
	(void)topic;
	HsvcDisplayMgrNotifyTopic *notify = (HsvcDisplayMgrNotifyTopic *)request->data;

	switch (notify->msgType) {
	case HSVC_DISPLAYMGR_NOTIFY_SET_FLIP_PARAM: {
		if (DIS_TYPE_HD == g_acarInst.disSetting.disType)
			memcpy(&g_acarInst.acarProperty.flipParam, &notify->flipInfo.params[0], sizeof(HsvcDisplayMgrFlipParam));
		else
			memcpy(&g_acarInst.acarProperty.flipParam, &notify->flipInfo.params[1], sizeof(HsvcDisplayMgrFlipParam));

		break;
	}

	case HSVC_DISPLAYMGR_MSG_SET_SYSTEM_ZOOM: {
		memcpy(&g_acarInst.acarProperty.zoomInfo, &notify->zoomInfo, sizeof(HsvcZoomInfo));

		if (DIS_LAYER_AUXP == g_acarInst.disSetting.disLayer) {
			//Set the fixed output zoom for auxp layer.
			HsvcPropertyDisArea area;
			if (!GetAuxLayerZoomScreen(g_acarInst.disSetting.disType, &area)) {
				g_acarInst.acarProperty.zoomInfo.dstRect.x = area.x;
				g_acarInst.acarProperty.zoomInfo.dstRect.y = area.y;
				g_acarInst.acarProperty.zoomInfo.dstRect.w = area.w;
				g_acarInst.acarProperty.zoomInfo.dstRect.h = area.h;
			}
		}
		break;
	}

	default:
		break;
	}
}

static void CastAcarSubDisplayNotifyTopic(bool subscribe)
{
	Topic topic = TOPIC_HSVC_DISPLAY_NOTIFY;
	Consumer c1 = { .identity = INVALID_IDENTITY, .Notify = CastAcarDisplayNotifyCallback };
	if (subscribe)
		SAMGR_SubscribeTopic(&topic, &c1);
	else
		SAMGR_UnsubscribeTopic(&topic, &c1);
}

static void CastAcarGetDisplayZoomInfoCallback(const Request *request, const Response *response)
{
	(void)request;
	if (response->data == NULL)
		return;
	memcpy(&g_acarInst.acarProperty.zoomInfo, response->data, sizeof(HsvcZoomInfo));

	if (DIS_LAYER_AUXP == g_acarInst.disSetting.disLayer) {
		//Set the fixed output zoom for auxp layer.
		HsvcPropertyDisArea area;
		if (!GetAuxLayerZoomScreen(g_acarInst.disSetting.disType, &area)) {
			g_acarInst.acarProperty.zoomInfo.dstRect.x = area.x;
			g_acarInst.acarProperty.zoomInfo.dstRect.y = area.y;
			g_acarInst.acarProperty.zoomInfo.dstRect.w = area.w;
			g_acarInst.acarProperty.zoomInfo.dstRect.h = area.h;
		}
	}
}

static void CastAcarGetDisplayZoomInfo(void)
{
	if (g_acarInst.displayId.serviceId == INVALID_INDEX) {
		g_acarInst.displayId = SAMGR_GetIdentity(HSVC_DISPLAYMGR_SERVICE, NULL);
	}

	if (g_acarInst.displayId.serviceId != INVALID_SESSION_ID) {
		Request request = {0};
		request.msgId = HSVC_DISPLAYMGR_MSG_GET_SYSTEM_ZOOM;
		SAMGR_SendRequestSync((const Identity *)&g_acarInst.displayId, &request, CastAcarGetDisplayZoomInfoCallback);
	}
}

static void CastAcarDisableBt(void)
{
	Request request = {0};
	request.msgId = HSVC_BT_MSG_RF_OFF;
	request.data = NULL;
	SAMGR_SendRequest((const Identity *)&g_acarInst.btId, &request, NULL);
}

static void CastAcarEnableBt(void)
{
	Request request = {0};
	request.msgId = HSVC_BT_MSG_RF_ON;
	request.data = NULL;
	SAMGR_SendRequest((const Identity *)&g_acarInst.btId, &request, NULL);
}

static void CastAcarDiconnectBt(void)
{
	Request request = {0};
	request.msgId = HSVC_BT_MSG_DISCONNECT_DEVICE;
	request.data = NULL;
	SAMGR_SendRequest((const Identity *)&g_acarInst.btId, &request, NULL);
}

static void CastAcarRestartService()
{
	pthread_mutex_lock(&g_acarInst.svcMtx);
	if (g_acarInst.isUmSvcEnable) {
		CastAcarStartUmService();
	}
	pthread_mutex_unlock(&g_acarInst.svcMtx);
}

static int CastAcarApDeauthenticate(void)
{
	Request request = { 0 };
	request.msgId = HSVC_NETMGR_MSG_HOSTAP_DEAUTHENTICATE;
	SAMGR_SendRequest((const Identity*)&g_acarInst.netMgrId, &request, NULL);
	return 0;
}

static void CastAcarIsStaAuthorizedCallback(const Request *request, const Response *response)
{
	(void)request;
	g_isStaAuthorized = ((int)response->data != 0);
}

static bool CastAcarIsMacAuthorized(const unsigned char mac[6])
{
	HsvcNetMgrHostapIsStaAuthorizedReq req;
	Request request = { 0 };

	memcpy(req.mac, mac, 6);
	request.msgId = HSVC_NETMGR_MSG_HOSTAP_IS_STA_AUTHORIZED;
	request.data = &req;
	request.len = 0;

	g_isStaAuthorized = false;
	SAMGR_SendRequestSync((const Identity *)&g_acarInst.netMgrId, &request, CastAcarIsStaAuthorizedCallback);
	return g_isStaAuthorized;
}

static void CastAcarClearClientMac(void)
{
	g_acarInst.sessionStart = false;
	memset(g_acarInst.clientMac, 0, sizeof(g_acarInst.clientMac));
}

static HsvcNetMgrIpToMacResp g_ipToMacResp;

static void CastAcarIpToMacCallback(const Request *request, const Response *response)
{
	(void)request;
	memset(&g_ipToMacResp, 0, sizeof(g_ipToMacResp));
	g_ipToMacResp.ret = -1;
	if (response && response->data && response->len >= sizeof(HsvcNetMgrIpToMacResp)) {
		memcpy(&g_ipToMacResp, response->data, sizeof(g_ipToMacResp));
	}
}

static int CastAcarResolveClientMac(const char *ip)
{
	HsvcNetMgrIpToMacReq req;
	Request request = { 0 };

	if (!ip || ip[0] == '\0')
		return -1;

	memset(&req, 0, sizeof(req));
	strncpy(req.ip, ip, sizeof(req.ip) - 1);
	request.msgId = HSVC_NETMGR_MSG_IP_TO_MAC;
	request.data = &req;
	request.len = 0;

	memset(&g_ipToMacResp, 0, sizeof(g_ipToMacResp));
	g_ipToMacResp.ret = -1;
	SAMGR_SendRequestSync((const Identity *)&g_acarInst.netMgrId, &request, CastAcarIpToMacCallback);
	if (g_ipToMacResp.ret != 0)
		return -1;

	pthread_mutex_lock(&g_acarInst.instMtx);
	memcpy(g_acarInst.clientMac, g_ipToMacResp.mac, 6);
	g_acarInst.sessionStart = true;
	pthread_mutex_unlock(&g_acarInst.instMtx);
	hsvc_log(HSVC_LL_NOTICE,
		"[ACAR] MD WiFi MAC %02X:%02X:%02X:%02X:%02X:%02X from %s\n",
		g_ipToMacResp.mac[0], g_ipToMacResp.mac[1], g_ipToMacResp.mac[2],
		g_ipToMacResp.mac[3], g_ipToMacResp.mac[4], g_ipToMacResp.mac[5], ip);
	return 0;
}

static void CastAcarPropertyNotifyCallback(Consumer *consumer, const Topic *topic, const Request *request)
{
	HsvcPropertyNotifyTopic *notify = (HsvcPropertyNotifyTopic *)request->data;
	(void)consumer;
	(void)topic;

	int16 msgType = notify->msgType;
	if (msgType == HSVC_PROPERTY_MSG_SET_CAST_MIRROR_ROTATE) {
		if (g_acarInst.acarProperty.mirrorRotate != (unsigned int)notify->value) {
			g_acarInst.acarProperty.mirrorRotate = (unsigned int)notify->value;
		}
	} else if (msgType == HSVC_PROPERTY_MSG_SET_CAST_MIRROR_FULL_SCREEN) {
		if (g_acarInst.acarProperty.mirrorFullScreen != (int)notify->value) {
			g_acarInst.acarProperty.mirrorFullScreen = (int)notify->value;
		}
	} else if (msgType == HSVC_PROPERTY_MSG_SET_CAST_MIRROR_AUTO_ROTATE) {
		if (g_acarInst.acarProperty.mirrorAutoRotate != (int)notify->value) {
			g_acarInst.acarProperty.mirrorAutoRotate = (int)notify->value;
		}
	} else if (msgType == HSVC_PROPERTY_MSG_SET_SYSTEM_TV_TYPE) {
		if (g_acarInst.acarProperty.tvType != (int)notify->value) {
			CastAcarSetDefaultResolution();
			g_acarInst.acarProperty.tvType = (int)notify->value;
		}
	}
}

static void CastAcarGetPropertyCallback(const Request *request, const Response *response)
{
	uint16_t msgId = request->msgId;

	if (msgId == HSVC_PROPERTY_MSG_GET) {
		if (response->data == NULL) {
			int len = sizeof(HsvcPropertyPutReq) + sizeof(g_acarInst.acarProperty.pairParam);
			HsvcPropertyPutReq *req = (HsvcPropertyPutReq *)calloc(1, len);
			strncpy(req->name, PROP_ACAR_PAIR_PARAM, HSVC_PROPERTY_MAX_NAME_LEN);
			req->nameLen = strlen(PROP_ACAR_PAIR_PARAM);
			req->valueLen = sizeof(g_acarInst.acarProperty.pairParam);

			Request request = { 0 };
			request.msgId = HSVC_PROPERTY_MSG_PUT;
			request.data = (void *)req;
			request.len = len;
			SAMGR_SendRequest((const Identity*)&g_acarInst.propId, &request, NULL);

			request.msgId = HSVC_PROPERTY_MSG_SAVE;
			request.data = NULL;
			request.len = 0;
			SAMGR_SendRequest((const Identity *)&g_acarInst.propId, &request, NULL);
		} else {
			HsvcPropertyGetResp *resp = (HsvcPropertyGetResp *)response->data;
			memcpy(&g_acarInst.acarProperty.pairParam, resp->value, sizeof(AcarPairParam));
		}
	} else if (msgId == HSVC_PROPERTY_MSG_GET_CAST_MIRROR_ROTATE)
		g_acarInst.acarProperty.mirrorRotate = (unsigned int)response->data;
	else if (msgId == HSVC_PROPERTY_MSG_GET_CAST_MIRROR_AUTO_ROTATE)
		g_acarInst.acarProperty.mirrorAutoRotate = (unsigned int)response->data;
	else if (msgId == HSVC_PROPERTY_MSG_GET_CAST_MIRROR_FULL_SCREEN)
		g_acarInst.acarProperty.mirrorFullScreen = (unsigned int)response->data;
	else if (msgId == HSVC_PROPERTY_MSG_GET_SYSTEM_TV_TYPE)
		g_acarInst.acarProperty.tvType = (unsigned int)response->data;
}

static int CastAcarInitProperty(void)
{
	if (g_acarInst.propId.serviceId == INVALID_INDEX) {
		g_acarInst.propId = SAMGR_GetIdentity(HSVC_PROPERTY_SERVICE, NULL);
		Request request = { 0 };
		request.msgId = HSVC_PROPERTY_MSG_GET;

		HsvcPropertyGetReq *req = (HsvcPropertyGetReq *)calloc(1, sizeof(HsvcPropertyGetReq));
		strncpy(req->name, PROP_ACAR_PAIR_PARAM, HSVC_PROPERTY_MAX_NAME_LEN);
		req->nameLen = strlen(PROP_ACAR_PAIR_PARAM);
		request.data = req;
		request.len = sizeof(HsvcPropertyGetReq);
		SAMGR_SendRequestSync((const Identity*)&g_acarInst.propId, &request, CastAcarGetPropertyCallback);

		memset(&request, 0, sizeof(request));
		request.msgId = HSVC_PROPERTY_MSG_GET_CAST_MIRROR_ROTATE;
		SAMGR_SendRequestSync((const Identity *)&g_acarInst.propId, &request, CastAcarGetPropertyCallback);
		request.msgId = HSVC_PROPERTY_MSG_GET_CAST_MIRROR_AUTO_ROTATE;
		SAMGR_SendRequestSync((const Identity *)&g_acarInst.propId, &request, CastAcarGetPropertyCallback);
		request.msgId = HSVC_PROPERTY_MSG_GET_CAST_MIRROR_FULL_SCREEN;
		SAMGR_SendRequestSync((const Identity *)&g_acarInst.propId, &request, CastAcarGetPropertyCallback);
		request.msgId = HSVC_PROPERTY_MSG_GET_SYSTEM_TV_TYPE;
		SAMGR_SendRequestSync((const Identity *)&g_acarInst.propId, &request, CastAcarGetPropertyCallback);
	}

	return 0;
}

static void *CastAcarHostapUpdateThread(void *arg)
{
	int num = (int)arg;
	AcarConnectMode mode = ACAR_CONNECT_IDLE;
	bool reprojecting = false;

	pthread_mutex_lock(&g_acarInst.instMtx);
	mode = g_acarInst.curAcarMode;
	reprojecting = g_acarInst.reprojecting;
	pthread_mutex_unlock(&g_acarInst.instMtx);

	pthread_mutex_lock(&g_acarInst.svcMtx);
	printf("%s(), line:%d: num: %d\n", __func__, __LINE__, num);

	if (reprojecting) {
		hsvc_log(HSVC_LL_NOTICE,
			"[ACAR] ignore HostAP station count %d during reprojection\n", num);
	} else if (num) {
		if (g_acarInst.isBtSvcEnable && (g_acarInst.curAcarMode == ACAR_CONNECT_BT)) {
			if (g_acarInst.apNum > num) {
				bool stillConnected = false;
				if (g_acarInst.sessionStart &&
				    (g_acarInst.clientMac[0] | g_acarInst.clientMac[1] |
				     g_acarInst.clientMac[2] | g_acarInst.clientMac[3] |
				     g_acarInst.clientMac[4] | g_acarInst.clientMac[5]) != 0) {
					stillConnected = CastAcarIsMacAuthorized(g_acarInst.clientMac);
					hsvc_log(HSVC_LL_NOTICE,
						"[ACAR] MD MAC %02X:%02X:%02X:%02X:%02X:%02X %s authorized (sta num %d -> %d)\n",
						g_acarInst.clientMac[0], g_acarInst.clientMac[1],
						g_acarInst.clientMac[2], g_acarInst.clientMac[3],
						g_acarInst.clientMac[4], g_acarInst.clientMac[5],
						stillConnected ? "still" : "NOT", g_acarInst.apNum, num);
				}
				if (!stillConnected) {
					CastAcarStopWirelessService();
				} else {
					hsvc_log(HSVC_LL_NOTICE,
						"[ACAR] skip wireless stop, MD STA still connected\n");
				}
			}
		}
	} else {
		if (g_acarInst.isBtSvcEnable && (mode != ACAR_CONNECT_WIRED)) {
			CastAcarStopWirelessService();
		}
	}

	g_acarInst.apNum = num;
	pthread_mutex_unlock(&g_acarInst.svcMtx);
	return NULL;
}

static void CastAcarHostapUpdate(int num)
{
	pthread_t tid;
	pthread_attr_t attr;
	pthread_attr_init(&attr);
	pthread_attr_setstacksize(&attr, 0x2000);
	pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
	pthread_create(&tid, &attr, CastAcarHostapUpdateThread, (void *)num);
	pthread_attr_destroy(&attr);
}

static void CastAcarNetmgrNotifyCallback(Consumer *consumer, const Topic *topic, const Request *request)
{
	(void)consumer;
	(void)topic;
	HsvcNetMgrNotifyTopic *notify = (HsvcNetMgrNotifyTopic *)request->data;
	int16 msgType = notify->notifyType;
	bool apEnabled = false;
	hsvc_log(HSVC_LL_NOTICE, "%s() msgType: %d\n", __func__, msgType);

	switch (msgType) {
	case HSVC_NETMGR_NOTIFY_HOSTAP_ENABLE:
		pthread_mutex_lock(&g_acarInst.instMtx);
		g_acarInst.isApEnable = true;
		apEnabled = g_acarInst.isApEnable;
		pthread_mutex_unlock(&g_acarInst.instMtx);
		printf("%s(), line:%d: g_acarInst.isApEnable: %d\n", __func__, __LINE__, apEnabled);
		/* fall through: once hostap is ready, refresh network info as well */
	case HSVC_NETMGR_NOTIFY_DEVICE_ACTIVATED:
	case HSVC_NETMGR_NOTIFY_WPAS_STARTED: {
		pthread_mutex_lock(&g_acarInst.svcMtx);
		if (g_acarInst.isBtSvcEnable) {
			CastAcarStartBtService();
		}
		pthread_mutex_unlock(&g_acarInst.svcMtx);
		break;
	}
	case HSVC_NETMGR_NOTIFY_HOSTAP_UPDATE_STA_NUM: {
		CastAcarHostapUpdate(notify->value);
		break;
	}
	default:
		break;
	}
}

static int CastAcarBtIap2WriteHc(const char *buf, int length)
{
	int ret = 0;
	if (g_acarInst.sppConnected) {
		HsvcBtSppData *req = malloc(sizeof(*req));
		memset(req, 0, sizeof(*req));
		req->buf = (char *)buf;
		req->length = length;
		Request request = { .msgId = HSVC_BT_MSG_SPP_WRITE, .data = (void *)req, .len = sizeof(*req) };
		SAMGR_SendRequestSync((const Identity *)&g_acarInst.btId, &request, NULL);
		ret = length;
	}
	return ret;
}

static void CastAcarStartWirelessService(void)
{
	hccast_acar_args_t configs;
	int ret = 0;
	CastAcarFillConfigs(&configs, NETIF_NAME_WL, true);
	hsvc_log(HSVC_LL_NOTICE, "wifi_ssid: %s\nwifi_bssid: %s\nwifi_pwd: %s\nwifi_ch: %d\nbt_mac: %.2X:%.2X:%.2X:%.2X:%.2X:%.2X\n",
				configs.wifi_ssid, configs.wifi_bssid, configs.wifi_passwd, configs.wifi_ch,
				configs.bt_mac[0], configs.bt_mac[1], configs.bt_mac[2], configs.bt_mac[3], configs.bt_mac[4], configs.bt_mac[5]);
	ret = hccast_acar_wireless_connect(&configs, CastAcarBtIap2WriteHc);
	hsvc_log(HSVC_LL_NOTICE, "[ACAR] hccast_acar_wireless_connect ret=%d\n", ret);
}

static void CastAcarStopWirelessService(void)
{
	CastAcarProjectionReset(true);
	hccast_acar_projected_stop();
	CastAcarApDeauthenticate();
}

static void *CastAcarStartBtServiceThread(void *arg)
{
	CastAcarConnectSnapshot snapshot = {0};

	(void)arg;
	if (CastAcarSceneSwitch() == 0) {
		pthread_mutex_lock(&g_acarInst.instMtx);
		CastAcarGetConnectSnapshotLocked(&snapshot);
		pthread_mutex_unlock(&g_acarInst.instMtx);

		if ((snapshot.mode == ACAR_CONNECT_IDLE) &&
			snapshot.btSvcEnabled &&
			snapshot.autoConnect &&
			snapshot.btValid &&
			snapshot.apEnabled &&
			snapshot.sppConnected) {
			if (CastAcarInstallSppRxCb() == EC_SUCCESS) {
				CastAcarStartWirelessService();
				usleep(200 * 1000);
			} else {
				hsvc_log(HSVC_LL_ERROR,
					"[ACAR] wireless connect rejected: failed to install SPP RX callback\n");
			}
		} else {
			hsvc_log(HSVC_LL_NOTICE,
				"[ACAR] wireless connect gated after scene switch (mode: %d, reprojecting: %d, "
				"apEnabled: %d, btSvcEnabled: %d, btValid: %d, autoConnect: %d, sppConnected: %d)\n",
				snapshot.mode, snapshot.reprojecting, snapshot.apEnabled,
				snapshot.btSvcEnabled, snapshot.btValid, snapshot.autoConnect,
				snapshot.sppConnected);
		}
	} else {
		hsvc_log(HSVC_LL_ERROR,
			"[ACAR] wireless connect rejected: scene switch failed\n");
	}

	pthread_mutex_lock(&g_acarInst.instMtx);
	g_acarInst.wlStartTid = 0;
	pthread_mutex_unlock(&g_acarInst.instMtx);
	printf("%s(), line:%d. Done.\n", __func__, __LINE__);
	return NULL;
}

static int CastAcarStartBtServiceEx(void)
{
	pthread_attr_t attr;
	pthread_t tid = 0;

	pthread_mutex_lock(&g_acarInst.instMtx);
	if (g_acarInst.wlStartTid > 0) {
		pthread_mutex_unlock(&g_acarInst.instMtx);
		printf("%s(), line:%d. Warn.\n", __func__, __LINE__);
		return 0;
	}
	pthread_attr_init(&attr);
	pthread_attr_setstacksize(&attr, CAST_ACAR_THREAD_STACK_SIZE);
	pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
	if (pthread_create(&tid, &attr, CastAcarStartBtServiceThread, NULL) == 0) {
		g_acarInst.wlStartTid = tid;
	}
	pthread_attr_destroy(&attr);
	pthread_mutex_unlock(&g_acarInst.instMtx);
	return 0;
}

static void CastAcarReconnectBt(void)
{
	Request request = {0};
	request.msgId = HSVC_BT_MSG_RECONNECT;
	request.data = NULL;
	SAMGR_SendRequest((const Identity *)&g_acarInst.btId, &request, NULL);
}

static void CastAcarBtNotifyCallback(Consumer *consumer, const Topic *topic, const Request *request)
{
	(void)consumer;
	(void)topic;
	HsvcBtNotifyTopic *notify = (HsvcBtNotifyTopic *)request->data;
	int16 msgType = notify->notifyType;
	hsvc_log(HSVC_LL_NOTICE, "%s() msgType: %d\n", __func__, msgType);

	switch (msgType) {
	case HSVC_BT_NOTIFY_DEV_STATUS_ACTIVE: {
		HsvcBtGetInfoResp *info = &notify->info;
		memcpy(g_acarInst.btMac, info->mac, sizeof(g_acarInst.btMac));
		break;
	}

	case HSVC_BT_NOTIFY_CONNECT_STATUS_UPDATE_DISCONNECTED: {
		pthread_mutex_lock(&g_acarInst.instMtx);
		g_acarInst.isBtValid = false;
		pthread_mutex_unlock(&g_acarInst.instMtx);
		break;
	}

	case HSVC_BT_NOTIFY_CONNECT_STATUS_UPDATE_CONNECTED: {
		pthread_mutex_lock(&g_acarInst.instMtx);
		g_acarInst.isBtValid = true;
		g_acarInst.isAutoConnect = true;
		pthread_mutex_unlock(&g_acarInst.instMtx);
		break;
	}

	case HSVC_BT_NOTIFY_SPP_CONNECTED: {
		pthread_mutex_lock(&g_acarInst.instMtx);
		if (memcmp(g_acarUuid, notify->sppUuid.uuid, sizeof(g_acarUuid)) != 0) {
			pthread_mutex_unlock(&g_acarInst.instMtx);
			printf("%s %d: UUID not match(%s).\n", __func__, __LINE__, notify->sppUuid.uuid);
			return;
		}

		g_acarInst.sppConnected = true;
		g_acarInst.isBtValid = true;
		pthread_mutex_unlock(&g_acarInst.instMtx);

		if (g_acarInst.reprojecting) {
			CastAcarTriggerWirelessConnect("spp-reprojection");
		} else {
			CastAcarTriggerWirelessConnect("spp-connected");
		}
		break;
	}

	case HSVC_BT_NOTIFY_SPP_DISCONNECT: {
		bool shouldStopBt = false;
		bool keepBtAlive = false;

		pthread_mutex_lock(&g_acarInst.instMtx);
		keepBtAlive = g_acarInst.reprojecting ||
			(g_acarInst.curAcarMode == ACAR_CONNECT_BT && g_acarInst.isPlaying);
		if (!keepBtAlive &&
			g_acarInst.curAcarMode == ACAR_CONNECT_BT &&
			!g_acarInst.isPlaying) {
			g_acarInst.curAcarMode = ACAR_CONNECT_IDLE;
			shouldStopBt = g_acarInst.isBtSvcEnable;
		}
		g_acarInst.sppConnected = false;
		pthread_mutex_unlock(&g_acarInst.instMtx);

		if (shouldStopBt) {
			hccast_acar_bt_stop();
		}

#ifdef CONFIG_HSVC_BT_AB5602
		if (g_acarInst.isBtSvcEnable)
		{
			CastAcarReconnectBt();
		}
#endif
		break;
	}

	default:
		break;
	}
}

static void CastAcarSubscribeNetmgrNotify(bool subscribe)
{
	Topic topic = TOPIC_HSVC_NETMGR_NOTIFY;
	Consumer c1 = { .identity = INVALID_IDENTITY, .Notify = CastAcarNetmgrNotifyCallback };
	if (subscribe)
		SAMGR_SubscribeTopic(&topic, &c1);
	else
		SAMGR_UnsubscribeTopic(&topic, &c1);
}

static void CastAcarSubscribeBtNotify(bool subscribe)
{
	Topic topic = TOPIC_HSVC_BT_NOTIFY;
	Consumer c1 = { .identity = INVALID_IDENTITY, .Notify = CastAcarBtNotifyCallback };
	if (subscribe)
		SAMGR_SubscribeTopic(&topic, &c1);
	else
		SAMGR_UnsubscribeTopic(&topic, &c1);
}

static void CastAcarSendSceneStopPlayingMsg(void)
{
	if (g_acarInst.sceneId.serviceId != INVALID_SESSION_ID) {
		for (int i = 0; i < HSVC_CAST_SCENE_MAX; i++) {
			if (g_acarInst.sceneType[i]) {
				g_acarInst.sceneType[i] = 0;
				Request request = {0};
				request.msgId = HSVC_CAST_SCENE_STATE_ACAR_PLAY_STOPPED;
				request.data = (void *)i;
				SAMGR_SendRequest((const Identity *)&g_acarInst.sceneId, &request, NULL);
			}
		}
	}
}

static void *CastAcarSceneStopServiceThread(void *arg)
{
	(void)arg;

	pthread_mutex_lock(&g_acarInst.svcMtx);
	if (g_acarInst.isBtSvcEnable) {
		hccast_acar_bt_stop();
	}

	if (g_acarInst.isUmSvcEnable) {
		hccast_acar_usb_stop();
	}
	pthread_mutex_unlock(&g_acarInst.svcMtx);

	pthread_mutex_lock(&g_acarInst.instMtx);
	g_acarInst.isAutoConnect = false;
	g_acarInst.sceneTid = 0;
	CastAcarSendSceneStopPlayingMsg();
	pthread_mutex_unlock(&g_acarInst.instMtx);
	return NULL;
}

static int CastAcarSceneStopService(void)
{
	if (g_acarInst.sceneTid > 0) {
		printf("%s(), line:%d. Warn.\n", __func__, __LINE__);
		return 0;
	}

	pthread_attr_t attr;
	pthread_attr_init(&attr);
	pthread_attr_setstacksize(&attr, CAST_ACAR_THREAD_STACK_SIZE);
	pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
	pthread_create(&g_acarInst.sceneTid, &attr, CastAcarSceneStopServiceThread, NULL);
	pthread_attr_destroy(&attr);
	return 0;
}

static void CastAcarSceneNotifyCallback(Consumer *consumer, const Topic *topic, const Request *request)
{
	HsvcCastSceneNotifyTopic *notify = (HsvcCastSceneNotifyTopic *)request->data;
	(void)consumer;
	(void)topic;

	if (g_acarInst.sceneId.serviceId == INVALID_INDEX)
		return;

	switch (notify->notifyType) {
	case HSVC_CAST_SCENE_SWITCHING: {
		if (notify->sceneType != HSVC_CAST_SCENE_ACAR) {
			pthread_mutex_lock(&g_acarInst.instMtx);
			printf("%s(), line:%d. Switching type: %d\n", __func__, __LINE__, notify->sceneType);
			if (g_acarInst.Switching) {
				printf("%s(), line:%d. Switching not stop playing.\n", __func__, __LINE__);
			} else {
				g_acarInst.sceneType[notify->sceneType] = 1;
				CastAcarSceneStopService();
			}
			pthread_mutex_unlock(&g_acarInst.instMtx);
		}
		break;
	}

	case HSVC_CAST_SCENE_SWITCH_DONE: {
		if (notify->sceneType == HSVC_CAST_SCENE_ACAR) {
			printf("%s(), line:%d. Acar switch done.\n", __func__, __LINE__);
			sem_post(&g_acarInst.sceneSwitchSem);
		}
		break;
	}

	case HSVC_CAST_SCENE_SWITCH_FAIL: {
		if (notify->sceneType == HSVC_CAST_SCENE_ACAR) {
			printf("%s(), line:%d. Acar switch fail.\n", __func__, __LINE__);
			g_acarInst.SwitchFail = true;
			sem_post(&g_acarInst.sceneSwitchSem);
		}
		break;
	}

	default:
		break;
	}
}

static void CastAcarInitSceneSwitch(void)
{
	static int sceneSwitchInited = 0;
	Request request = {0};
	Topic topic = TOPIC_HSVC_CAST_SCENE_NOTIFY;

	if (sceneSwitchInited)
		return;

	g_acarInst.sceneId = SAMGR_GetIdentity(HSVC_CAST_SCENE_SERVICE, NULL);
	if (g_acarInst.sceneId.serviceId != INVALID_SESSION_ID) {
		request.msgId = HSVC_CAST_SCENE_REGISTER_SVC;
		request.data = (void *)HSVC_CAST_SCENE_ACAR;
		SAMGR_SendRequest((const Identity *)&g_acarInst.sceneId, &request, NULL);
	}

	sceneSwitchInited = 1;
}

static int CastAcarSceneSwitch(void)
{
	Request request = {0};

	if (g_acarInst.sceneId.serviceId != INVALID_SESSION_ID) {
		pthread_mutex_lock(&g_acarInst.instMtx);
		if (g_acarInst.PlayStopping) {
			pthread_mutex_unlock(&g_acarInst.instMtx);
			return -1;
		}

		g_acarInst.isPlaying = true;
		g_acarInst.Switching = true;
		request.msgId = HSVC_CAST_SCENE_SWITCH_TO_ACAR;
		SAMGR_SendRequest((const Identity *)&g_acarInst.sceneId, &request, NULL);
		pthread_mutex_unlock(&g_acarInst.instMtx);
		sem_wait(&g_acarInst.sceneSwitchSem);

		g_acarInst.Switching = false;
		if (g_acarInst.SwitchFail) {
			printf("[%s] Not need switch.\n", __func__);
			g_acarInst.SwitchFail = false;
			g_acarInst.isPlaying = false;
			return -1;
		}
	}

	return 0;
}

static void CastAcarAirNotifyCallback(Consumer *consumer, const Topic *topic, const Request *request)
{
	HsvcCastAirNotifyTopic *notify = (HsvcCastAirNotifyTopic *)request->data;
	(void)consumer;
	(void)topic;

	switch (notify->notifyType) {
	case HSVC_CAST_AIR_NOTIFY_MIRROR_PREPARE_STOP: {
		CastAcarRestartService();
		break;
	}

	default:
		break;
	}
}

static void CastAcarInitAirNotify(void)
{
	static int Inited = 0;
	Topic topic = TOPIC_HSVC_CAST_AIR_NOTIFY;

	if (Inited)
		return;

	g_acarInst.airId = SAMGR_GetIdentity(HSVC_CAST_AIR_SERVICE, NULL);

	Inited = 1;
}

static void CastAcarUmNotifyCallback(Consumer *consumer, const Topic *topic, const Request *request)
{
	HsvcCastUmNotifyTopic *notify = (HsvcCastUmNotifyTopic *)request->data;
	(void)consumer;
	(void)topic;

	switch (notify->notifyType) {
	case HSVC_CAST_UM_NOTIFY_AUM_DISCONNECTED:
	case HSVC_CAST_UM_NOTIFY_IUM_DISCONNECTED: {
		CastAcarRestartService();
		break;
	}

	default:
		break;
	}
}

static void CastAcarInitUmNotify(void)
{
	static int Inited = 0;
	Topic topic = TOPIC_HSVC_CAST_UM_NOTIFY;

	if (Inited)
		return;

	g_acarInst.umId = SAMGR_GetIdentity(HSVC_CAST_UM_SERVICE, NULL);

	Inited = 1;
}

static void CastAcarSubscribeNotifys()
{
	static int Inited = 0;

	if (Inited)
		return;

	Topic topic = TOPIC_HSVC_CAST_UM_NOTIFY;
	Consumer c1 = { .identity = INVALID_IDENTITY, .Notify = CastAcarUmNotifyCallback };
	SAMGR_SubscribeTopic(&topic, &c1);

	topic = TOPIC_HSVC_CAST_AIR_NOTIFY;
	Consumer c2 = { .identity = INVALID_IDENTITY, .Notify = CastAcarAirNotifyCallback };
	SAMGR_SubscribeTopic(&topic, &c2);

	topic = TOPIC_HSVC_CAST_SCENE_NOTIFY;
	Consumer c3 = { .identity = INVALID_IDENTITY, .Notify = CastAcarSceneNotifyCallback };
	SAMGR_SubscribeTopic(&topic, &c3);

	topic = TOPIC_HSVC_PROPERTY_NOTIFY;
	Consumer c4 = { .identity = INVALID_IDENTITY, .Notify = CastAcarPropertyNotifyCallback };
	SAMGR_SubscribeTopic(&topic, &c4);

	Inited = true;
}

static char **strSplit(char *pStr, const char *pDelim, size_t *size)
{
	char **result    = 0;
	size_t count     = 0;
	char *tmp        = pStr;
	char *tmpStr     = NULL;
	char *lastComma = 0;

	asprintf(&tmpStr, "%s", pStr);

	/* Count how many elements will be extracted. */
	while (*tmp)
	{
		if (*pDelim == *tmp)
		{
			count++;
			lastComma = tmp;
		}
		tmp++;
	}

	/* Add space for trailing token. */
	count += lastComma < (pStr + strlen(pStr) - 1) ? 1 : 0;

	result = (char **)malloc(sizeof(char *) * count);

	if(size) *size = count;

	tmp = tmpStr = strdup(pStr);
	size_t idx  = 0;
	char *token;
	while ((token = strsep(&tmp, pDelim)) != NULL)
	{
		* (result + idx++) = strdup(token);
	}

	free(tmpStr);
	return result;
}

static int CastAcarHidEventCallBack(unsigned int type, char *data, unsigned int len)
{
	if (type == HCCAST_HID_EVT_TP_GENERIC && g_acarInst.touchEnable \
		/* && g_acarInst.playModeState.screen == HCCAST_ACAR_PLAY_OWNERSHIP_PHONE */) {
		size_t size = 0;
		char** split_str = strSplit((char*)data, ",", &size);

		int offset_split = 0;
		int typeId = atoi(*(split_str + offset_split++));
		int numberOfPointers = atoi(*(split_str + offset_split++));

		for (int i = 0; i < numberOfPointers; i++)
		{
			int split_offset = offset_split + (i * 3);
			int32_t pointerId = atoi(*(split_str + split_offset++)); // pointer id
			int32_t final_x = atoi(*(split_str + split_offset++));
			int32_t final_y = atoi(*(split_str + split_offset++));
			hccast_acar_hid_touch_send(final_x, final_y, typeId);
		}

		for (int i = 0; i < size; i++)
		{
			free(*(split_str + i));
		}
		free(split_str);
	}

	return 0;
}

static int CastAcarStartHidService(void)
{
	Request request = { 0 };
	HsvcCastHidStartServiceReq *req = NULL;
	memset(&g_acarInst.lastAcarVideoInfo, 0, sizeof(HsvcCastHidSetVideoInfoReq));

	if (g_acarInst.castHidId.serviceId == INVALID_INDEX) {
		g_acarInst.castHidId = SAMGR_GetIdentity(HSVC_CAST_HID_SERVICE, NULL);
	}

	if (g_acarInst.castHidId.serviceId != INVALID_INDEX) {
		req = (HsvcCastHidStartServiceReq *)malloc(sizeof(HsvcCastHidStartServiceReq));
		if (!req)
			return -1;
		req->svc = HSVC_CAST_HID_SERVICE_ACAR;
		req->channel = HSVC_CAST_HID_CHANNEL_NONE;
		req->evtCallback = CastAcarHidEventCallBack;

		request.msgId = HSVC_CAST_HID_MSG_START_SERVICE;
		request.data = (void *)req;
		request.len = sizeof(*req);
		SAMGR_SendRequest((const Identity*)&g_acarInst.castHidId, &request, NULL);
		hsvc_log(HSVC_LL_NOTICE, "%s", __func__);
	}

	return 0;
}

static int CastAcarStopHidService(void)
{
	Request request = { 0 };
	request.msgId = HSVC_CAST_HID_MSG_STOP_SERVICE;
	SAMGR_SendRequest((const Identity*)&g_acarInst.castHidId, &request, NULL);
	return 0;
}

static void CastAcarSetDisMode(int rotate, int width, int height)
{
	int mirrorFullScreen = 0;
	int disScaleActiveType;
	int disMode;

	if (rotate == HSVC_PROPERTY_CAST_MIRROR_ROTATE_0) {
		if (height > width)
			disMode = DIS_PILLBOX;
		else
			disMode = DIS_PILLBOX;
		disScaleActiveType = DIS_SCALE_ACTIVE_IMMEDIATELY;
	} else {
		if (rotate == HSVC_PROPERTY_CAST_MIRROR_ROTATE_90 || rotate == HSVC_PROPERTY_CAST_MIRROR_ROTATE_270) {
			if ((height > width) && mirrorFullScreen) {
				disMode = DIS_NORMAL_SCALE;
				disScaleActiveType = DIS_SCALE_ACTIVE_IMMEDIATELY;
			} else {
				disMode = DIS_PILLBOX;
				disScaleActiveType = DIS_SCALE_ACTIVE_IMMEDIATELY;
			}
		} else {
			disMode = DIS_NORMAL_SCALE;
			disScaleActiveType = DIS_SCALE_ACTIVE_IMMEDIATELY;
		}
	}

	if (disMode != g_acarInst.acarDisMode) {
		g_acarInst.acarDisMode = disMode;
		CastAcarSetAspectMode(DIS_TV_16_9, disMode, disScaleActiveType);
	}
}

static int CastAcarGetRotateInfo(hccast_acar_event_args_u *arg)
{
	rotate_type_e finalRotateAngle = ROTATE_TYPE_0;
	HsvcPropertyCastMirrorRotate setingAngle = g_acarInst.acarProperty.mirrorRotate;
	int mirrorAutoScreen = g_acarInst.acarProperty.mirrorAutoRotate;
	int sysFlipRotate = g_acarInst.acarProperty.flipParam.disRotateMode;
	int sysFlipMirror = g_acarInst.acarProperty.flipParam.horizontalMirror;
	int width = 1280;
	int height = 720;

	if (!arg) {
		return -1;
	}

	if (!arg->rotation.video_src_w || !arg->rotation.video_src_h) {
		width = g_acarInst.effectWidth;
		height = g_acarInst.effectHeight;
	} else {
		width = arg->rotation.video_src_w;
		height = arg->rotation.video_src_h;
	}

	if (setingAngle == HSVC_PROPERTY_CAST_MIRROR_ROTATE_90 || setingAngle == HSVC_PROPERTY_CAST_MIRROR_ROTATE_270) {
		if ((width >= height) && mirrorAutoScreen)
			setingAngle = HSVC_PROPERTY_CAST_MIRROR_ROTATE_0;
	}

	CastAcarSetDisMode(setingAngle, width, height);
	finalRotateAngle = (sysFlipRotate + CastAcarConvertSetingRotateTypeToDrv(setingAngle)) % 4;

	arg->rotation.rotate_angle = CastAcarConvertDrvRotateTypeToAcar(finalRotateAngle);
	arg->rotation.flip_mode = CastAcarConvertDrvFlipTypeToAcar(sysFlipMirror);

	Request request = {0};
	HsvcCastHidSetVideoInfoReq *req = {0};
	req = (HsvcCastHidSetVideoInfoReq *)calloc(1, sizeof(*req));
	if (!req)
		return 0;

	req->width = width;
	req->height = height;
	req->srcWidth = width;
	req->srcHeight = height;
	req->castType = HCCAST_HID_SERV_MIRA;
	req->rotate = finalRotateAngle;
	req->flip = sysFlipMirror;
	req->fullScreen = 0;

	if (!memcmp(req, &g_acarInst.lastAcarVideoInfo, sizeof(HsvcCastHidSetVideoInfoReq))) {
		free(req);
		return 0;
	}
	memcpy(&g_acarInst.lastAcarVideoInfo, req, sizeof(HsvcCastHidSetVideoInfoReq));

	request.msgId = HSVC_CAST_HID_MSG_SET_VIDEO_INFO;
	request.data = (void *)req;
	request.len = sizeof(*req);
	SAMGR_SendRequestSync((const Identity*)&g_acarInst.castHidId, &request, NULL);

	return 0;
}

static int CastAcarWaitPlayStartReady(void)
{
	if (!g_acarInst.isWiredDemo && !g_acarInst.isWirelessDemo) {
		sem_wait(&g_acarInst.startSem);
	}
	hsvc_log(HSVC_LL_NOTICE, "%s(), done.\n", __func__);
	return 0;
}

static int CastAcarWaitPlayEndReady(void)
{
	if (!g_acarInst.isWiredDemo && !g_acarInst.isWirelessDemo) {
		sem_wait(&g_acarInst.stopSem);
	}
	hsvc_log(HSVC_LL_NOTICE, "%s(), done.\n", __func__);
	return 0;
}

int CastAcarEvtCallback(hccast_acar_event_e evt, hccast_acar_event_args_u *arg)
{
	Topic topic = TOPIC_HSVC_CAST_ACAR_NOTIFY;
	HsvcCastAcarNotifyTopic notify = {0};
	int ret = 0;

	switch (evt)
	{
		case HCCAST_ACAR_EVT_MIRROR_START: {
			hccast_acar_video_focus_mode_e focus = hccast_acar_avplayer_take_video_get();
			if (focus == HCCAST_ACAR_VIDEO_FOCUS_NATIV)
			{
				hccast_acar_video_focus_request(HCCAST_ACAR_VIDEO_FOCUS_NATIV);
				break;
			}

			notify.notifyType = HSVC_CAST_ACAR_NOTIFY_MIRROR_START;
			SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
			CastAcarWaitPlayStartReady();
			hsvc_log(HSVC_LL_NOTICE, "HCCAST_ACAR_EVT_MIRROR_START\n");
			pthread_mutex_lock(&g_acarInst.instMtx);
			g_acarInst.acarDisMode = -1;
			g_acarInst.isPlaying = true;
			g_acarInst.isReconnect = false;
			g_acarInst.reprojecting = false;
			g_acarInst.effectWidth = g_acarInst.settingWidth;
			g_acarInst.effectHeight = g_acarInst.settingHeight;
			g_acarInst.displayConfigDirty = false;
			if (g_acarInst.usbConnected) {
				if (g_acarInst.curAcarMode == ACAR_CONNECT_IDLE)
					g_acarInst.curAcarMode = ACAR_CONNECT_WIRED;
			} else {
				if (g_acarInst.curAcarMode == ACAR_CONNECT_IDLE)
					g_acarInst.curAcarMode = ACAR_CONNECT_BT;
			}

			pthread_mutex_unlock(&g_acarInst.instMtx);
			CastAcarGetSystemFlipInfo();
			CastAcarGetDisplayZoomInfo();
			CastAcarStartHidService();
			break;
		}
		case HCCAST_ACAR_EVT_MIRROR_STOP: {
			bool isReconnectStop = false;
			hsvc_log(HSVC_LL_NOTICE, "HCCAST_ACAR_EVT_MIRROR_STOP\n");
			CastAcarStopHidService();
			pthread_mutex_lock(&g_acarInst.instMtx);
			isReconnectStop = g_acarInst.isReconnect;
			if (g_acarInst.curAcarMode == ACAR_CONNECT_BT) {
				if (!isReconnectStop) {
					g_acarInst.curAcarMode = ACAR_CONNECT_IDLE;
				}
			}
			g_acarInst.isPlaying = false;
			g_acarInst.isAutoConnect = true;
			if (!isReconnectStop) {
				CastAcarClearClientMac();
			}
			pthread_mutex_unlock(&g_acarInst.instMtx);
			notify.notifyType = isReconnectStop ?
				HSVC_CAST_ACAR_NOTIFY_REPROJECTING :
				HSVC_CAST_ACAR_NOTIFY_MIRROR_STOP;
			SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
			if (!isReconnectStop) {
				CastAcarWaitPlayEndReady();
				CastAcarApDeauthenticate();
				CastAcarDiconnectBt();
				CastAcarReconnectBt();
				hccast_acar_avplayer_take_video_set(HCCAST_ACAR_VIDEO_FOCUS_PROJECTED);
			}
			// CastAcarSendSceneStopPlayingMsg();
			break;
		}
		case HCCAST_ACAR_EVT_WPP_START_SENT:
		case HCCAST_ACAR_EVT_WPP_START_ACCEPTED:
		case HCCAST_ACAR_EVT_WPP_WIFI_CONNECTED:
		case HCCAST_ACAR_EVT_REPROJECT_TCP_CANDIDATE:
		case HCCAST_ACAR_EVT_REPROJECT_SESSION_ESTABLISHING:
			if (evt == HCCAST_ACAR_EVT_REPROJECT_TCP_CANDIDATE) {
				notify.notifyType = HSVC_CAST_ACAR_NOTIFY_REPROJECT_TCP_CANDIDATE;
				SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
			} else if (evt == HCCAST_ACAR_EVT_REPROJECT_SESSION_ESTABLISHING) {
				notify.notifyType = HSVC_CAST_ACAR_NOTIFY_REPROJECT_SESSION_ESTABLISHING;
				SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
			}
			break;
		case HCCAST_ACAR_EVT_REPROJECT_SESSION_ESTABLISHED: {
			bool wasReprojecting = false;
			bool wasReconnect = false;
			bool wasPlaying = false;
			bool sppConnected = false;

			pthread_mutex_lock(&g_acarInst.instMtx);
			wasReprojecting = g_acarInst.reprojecting;
			wasReconnect = g_acarInst.isReconnect;
			wasPlaying = g_acarInst.isPlaying;
			sppConnected = g_acarInst.sppConnected;
			pthread_mutex_unlock(&g_acarInst.instMtx);
			hsvc_log(HSVC_LL_NOTICE,
				"[ACAR] Reproject session established (reprojecting: %d, isReconnect: %d, isPlaying: %d, sppConnected: %d)\n",
				wasReprojecting, wasReconnect, wasPlaying, sppConnected);

			/* Session establishment is independent of the UI video-focus event. */
			CastAcarSetReconnectState(false, false);
			notify.notifyType = HSVC_CAST_ACAR_NOTIFY_REPROJECT_SESSION_ESTABLISHED;
			SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
			break;
		}
		case HCCAST_ACAR_EVT_WPP_FAILED:
			CastAcarLogWppFailure();
			CastAcarProjectionReset(true);
			break;
		case HCCAST_ACAR_EVT_RECONFIGURE_FAILED:
			CastAcarProjectionReset(true);
			break;
		case HCCAST_ACAR_EVT_USB_SESSION_START:
			notify.notifyType = HSVC_CAST_ACAR_NOTIFY_USB_SESSION_START;
			SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
			break;
		case HCCAST_ACAR_EVT_TCP_SESSION_START:
			if (arg && arg->client_ip.ip[0] != '\0') {
				if (CastAcarResolveClientMac(arg->client_ip.ip) != 0) {
					hsvc_log(HSVC_LL_WARNING,
						"[ACAR] failed to resolve MD MAC from %s\n",
						arg->client_ip.ip);
				}
			}
			notify.notifyType = HSVC_CAST_ACAR_NOTIFY_TCP_SESSION_START;
			SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
			break;
		case HCCAST_ACAR_EVT_GET_ROTATION_INFO:
			CastAcarGetRotateInfo((hccast_acar_event_args_u *)arg);
			break;
		case HCCAST_ACAR_EVT_USB_DEVICE_ADD:
		{
			bool suppressUsbNotify = false;
			hsvc_log(HSVC_LL_NOTICE, "HCCAST_ACAR_EVT_USB_DEVICE_ADD\n");
			pthread_mutex_lock(&g_acarInst.instMtx);
			suppressUsbNotify = g_acarInst.reprojecting && (g_acarInst.curAcarMode == ACAR_CONNECT_WIRED);
			g_acarInst.curAcarMode = ACAR_CONNECT_WIRED;
			g_acarInst.usbConnected = true;
			pthread_mutex_unlock(&g_acarInst.instMtx);
			if (suppressUsbNotify) {
				hsvc_log(HSVC_LL_NOTICE,
					"[ACAR] suppress USB add notify during wired reprojection\n");
				break;
			}
			if (CastAcarSceneSwitch() < 0)
				return -1;
			notify.notifyType = HSVC_CAST_ACAR_NOTIFY_USB_DEVICE_ADD;
			SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
			break;
		}
		case HCCAST_ACAR_EVT_USB_DEVICE_REMOVE:
		{
			bool suppressUsbNotify = false;
			hsvc_log(HSVC_LL_NOTICE, "HCCAST_ACAR_EVT_USB_DEVICE_REMOVE\n");
			pthread_mutex_lock(&g_acarInst.instMtx);
			suppressUsbNotify = g_acarInst.reprojecting &&
				(g_acarInst.curAcarMode == ACAR_CONNECT_WIRED);
			if (!suppressUsbNotify && g_acarInst.curAcarMode == ACAR_CONNECT_WIRED) {
				g_acarInst.curAcarMode = ACAR_CONNECT_IDLE;
			}

			g_acarInst.usbConnected = false;
			pthread_mutex_unlock(&g_acarInst.instMtx);
			if (suppressUsbNotify) {
				hsvc_log(HSVC_LL_NOTICE,
					"[ACAR] suppress USB remove notify during wired reprojection\n");
				break;
			}
			notify.notifyType = HSVC_CAST_ACAR_NOTIFY_USB_DEVICE_REMOVE;
			SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
			break;
		}
		case HCCAST_ACAR_EVT_INVALID_CERT_WIRED:
			g_acarInst.isWiredDemo = true;
			printf("%s(), line:%d. HCCAST_ACAR_EVT_INVALID_CERT_WIRED\n", __func__, __LINE__);
			notify.notifyType = HSVC_CAST_ACAR_NOTIFY_INVALID_CERT_WIRED;
			SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
			break;
		case HCCAST_ACAR_EVT_INVALID_CERT_WIRELESS:
			g_acarInst.isWirelessDemo = true;
			printf("%s(), line:%d. HCCAST_ACAR_EVT_INVALID_CERT_WIRELESS\n", __func__, __LINE__);
			notify.notifyType = HSVC_CAST_ACAR_NOTIFY_INVALID_CERT_WIRELESS;
			SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
			break;
		case HCCAST_ACAR_EVT_BACK_TO_HOME_MENU:
			notify.notifyType = HSVC_CAST_ACAR_NOTIFY_BACK_TO_HOME_MENU;
			SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
			break;
		case HCCAST_ACAR_EVT_PLAY_MODE_STATE_CHANGED:
			// if ((g_acarInst.playModeState.screen != arg->play_mode_state.screen)
			// 	&& (arg->play_mode_state.screen == HCCAST_ACAR_PLAY_OWNERSHIP_PHONE)) {
			// 	notify.notifyType = HSVC_CAST_ACAR_NOTIFY_OWNERSHIP_PHONE;
			// 	SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
			// }

			// if (g_acarInst.playModeState.phone_call != arg->play_mode_state.phone_call) {
			// 	if (arg->play_mode_state.phone_call == HCCAST_ACAR_PLAY_OWNERSHIP_PHONE) {
			// 		printf("Acar phone start.\n");
			// 		notify.notifyType = HSVC_CAST_ACAR_NOTIFY_PHONE_CALL;
			// 		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
			// 	} else if ((arg->play_mode_state.phone_call == HCCAST_ACAR_PLAY_OWNERSHIP_NA)
			// 		|| (arg->play_mode_state.phone_call == HCCAST_ACAR_PLAY_OWNERSHIP_CAR)) {
			// 		printf("Acar phone stop.\n");
			// 		notify.notifyType = HSVC_CAST_ACAR_NOTIFY_PHONE_CALL_STOP;
			// 		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
			// 	}
			// }

			// memcpy(&g_acarInst.playModeState, &arg->play_mode_state, sizeof(g_acarInst.playModeState));
			break;
		case HCCAST_ACAR_EVT_TIME_UPDATE:
			hsvc_log(HSVC_LL_NOTICE, "HCCAST_ACAR_EVT_TIME_UPDATE\n");
			//unsigned long long unixTime = arg->time_info.utc_time + arg->time_info.time_zone_offset_sec;
			//printf("%llu %d Converted Unix time: %s", arg->time_info.utc_time, arg->time_info.time_zone_offset_sec, ctime(&unixTime));

			notify.notifyType = HSVC_CAST_ACAR_NOTIFY_TIME_UPDATE;
			notify.timeInfo.isDst = arg->time_info.is_dst;
			notify.timeInfo.timeZoneOffsetSec = arg->time_info.time_zone_offset_sec;
			notify.timeInfo.utcTime = arg->time_info.utc_time;
			SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
			break;
		case HCCAST_ACAR_EVT_TCP_DISCONNECT: {
			bool wasPlaying = false;

			pthread_mutex_lock(&g_acarInst.instMtx);
			wasPlaying = g_acarInst.isPlaying;
			CastAcarClearClientMac();
			pthread_mutex_unlock(&g_acarInst.instMtx);
			if (wasPlaying) {
				hccast_acar_projected_stop();
			}
			CastAcarProjectionReset(true);
			break;
		}
		case HCCAST_ACAR_EVT_START_FIRST_FRAME_DISP: {
			hsvc_log(HSVC_LL_NOTICE, "HCCAST_ACAR_EVT_START_FIRST_FRAME_DISP\n");
			notify.notifyType = HSVC_CAST_ACAR_NOTIFY_START_FIRST_FRAME_DISP;
			SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
			break;
		}
		default:
			break;
	}

	return ret;
}

static void CastAcarCloseSession(int32_t sessionId, void *cookie)
{
	(void)sessionId;
	(void)cookie;
	sem_post(&g_acarInst.stopSem);
	sem_post(&g_acarInst.startSem);
	sem_post(&g_acarInst.sceneSwitchSem);
	pthread_mutex_lock(&g_acarInst.instMtx);
	g_acarInst.isAutoConnect = false;
	g_acarInst.isPlaying = false;
	g_acarInst.curAcarMode = ACAR_CONNECT_IDLE;
	pthread_mutex_unlock(&g_acarInst.instMtx);
	pthread_mutex_lock(&g_acarInst.svcMtx);
	g_acarInst.isBtSvcEnable = false;
	g_acarInst.isUmSvcEnable = false;
	g_acarInst.sppConnected = false;
	pthread_mutex_unlock(&g_acarInst.svcMtx);
	CastAcarProjectionReset(false);
	CastAcarStopBtService();
	CastAcarStopUmService();
	sem_destroy(&g_acarInst.stopSem);
	sem_destroy(&g_acarInst.startSem);
	sem_destroy(&g_acarInst.sceneSwitchSem);
	CastAcarSubscribeBtNotify(false);
	CastAcarSubscribeNetmgrNotify(false);
	CastAcarSubDisplayNotifyTopic(false);
}

static void CastAcarGetBtSppConnectedCallback(const Request *request, const Response *response)
{
	(void)request;

	if (response->data == NULL)
		return;

	HsvcBtSppUuid *sppUuid = (HsvcBtSppUuid *)response->data;
	if (response->len < sizeof(*sppUuid)) {
		g_acarInst.sppConnected = false;
		return;
	}

	pthread_mutex_lock(&g_acarInst.instMtx);
	g_acarInst.sppConnected = (memcmp(g_acarUuid, sppUuid->uuid, sizeof(g_acarUuid)) == 0);
	pthread_mutex_unlock(&g_acarInst.instMtx);
}

static void CastAcarGetBtSppConnected(void)
{
	Request request = {0};
	request.msgId = HSVC_BT_MSG_GET_SPP_CONNECTED;
	SAMGR_SendRequestSync((const Identity *)&g_acarInst.btId, &request, CastAcarGetBtSppConnectedCallback);
}

static int CastAcarOpenSession(int sessionId)
{
	if (sessionId == INVALID_SESSION_ID)
		return -EINVAL;

	sem_init(&g_acarInst.startSem, 0, 0);
	sem_init(&g_acarInst.stopSem, 0, 0);
	sem_init(&g_acarInst.sceneSwitchSem, 0, 0);
	CastAcarSubscribeBtNotify(true);
	CastAcarGetBtSppConnected();
	CastAcarSubscribeNetmgrNotify(true);
	CastAcarSubDisplayNotifyTopic(true);
	CastAcarSubscribeNotifys();
	pthread_mutex_lock(&g_acarInst.instMtx);
	g_acarInst.curAcarMode = ACAR_CONNECT_IDLE;
	g_acarInst.isPlaying = 0;
	pthread_mutex_unlock(&g_acarInst.instMtx);

	Binder binder = {
		.OnSessionClosed = CastAcarCloseSession,
		.cookie = NULL,
	};
	SAMGR_AddSessionBinder(sessionId, &binder, "CastAcar");
	return 0;
}

static void CastAcarGetNetInfoCallback(const Request *request, const Response *response)
{
	(void)request;
	(void)response;
	HsvcNetMgrNetInfo *resp = (HsvcNetMgrNetInfo *)response->data;
	char apSsid[sizeof(g_acarInst.apSsid)] = {0};

	if (resp) {
		CastAcarConnectSnapshot snapshot = {0};
		Request request = {0};
		if (resp->state != HSVC_NETMGR_STATE_AP_MODE
			&& resp->state != HSVC_NETMGR_STATE_P2PAP_MODE) {
			request.msgId = HSVC_NETMGR_MSG_ACAR_START_SVC;
			SAMGR_SendRequest((const Identity *)&g_acarInst.netMgrId, &request, NULL);
			return;
		}

		CastAcarSetDefaultResolution();

		pthread_mutex_lock(&g_acarInst.instMtx);
		g_acarInst.apCh = Freq2Channel(resp->ap.freq);
		memcpy(g_acarInst.wifiMac, resp->mac, sizeof(g_acarInst.wifiMac));
		memcpy(g_acarInst.apSsid, resp->ap.ssid, sizeof(g_acarInst.apSsid));
		memcpy(g_acarInst.apPwd, resp->ap.passwd, sizeof(g_acarInst.apPwd));
		memcpy(g_acarInst.apIp, resp->ap.ip, sizeof(g_acarInst.apIp));
		memcpy(apSsid, g_acarInst.apSsid, sizeof(apSsid));
		pthread_mutex_unlock(&g_acarInst.instMtx);

		HsvcBtConfigReq *req = malloc(sizeof(*req));
		if (!req)
			return;
		memset(req, 0, sizeof(*req));
		memcpy(req->name, apSsid, sizeof(req->name));
		req->role = HSVC_BT_ROLE_SLAVE;

		request.len = sizeof(*req);
		request.data = (void *)req;
		request.msgId = HSVC_BT_MSG_SET_CONFIG;
		SAMGR_SendRequest((const Identity *)&g_acarInst.btId, &request, NULL);

		pthread_mutex_lock(&g_acarInst.instMtx);
		CastAcarGetConnectSnapshotLocked(&snapshot);
		pthread_mutex_unlock(&g_acarInst.instMtx);

		if (g_acarInst.sppConnected && snapshot.btSvcEnabled && snapshot.btValid &&
			snapshot.mode == ACAR_CONNECT_IDLE) {
			CastAcarTriggerWirelessConnect("net-info-ready");
		}
	}
}

static int CastAcarStartBtService()
{
	Request request = {0};

	CastAcarInitProperty();
	CastAcarInitSceneSwitch();
	CastAcarInitAirNotify();
	CastAcarInitUmNotify();

	request.msgId = HSVC_NETMGR_MSG_GET_NET_INFO;
	SAMGR_SendRequest((const Identity *)&g_acarInst.netMgrId, &request, CastAcarGetNetInfoCallback);
	return 0;
}

static int CastAcarStartUmService()
{
	CastAcarInitProperty();
	CastAcarInitSceneSwitch();
	CastAcarInitAirNotify();
	CastAcarInitUmNotify();

	CastAcarSetDefaultResolution();

	hccast_acar_args_t configs;
	CastAcarFillConfigs(&configs, NETIF_NAME_USB, false);
	hccast_acar_usb_start(&configs);
	return 0;
}

static int CastAcarStopBtService(void)
{
	Request request = {
		.msgId = HSVC_NETMGR_MSG_ACAR_STOP_SVC,
	};

	int result = SAMGR_SendRequest((const Identity *)&g_acarInst.netMgrId, &request, NULL);

	if (result != EC_SUCCESS) {
		printf("[HSVC_NETMGR_MSG_ACAR_STOP_SVC SendRequest errCode = %d]\r\n", result);
	}

	hccast_acar_bt_stop();
	return 0;
}

static int CastAcarStopUmService(void)
{
	hccast_acar_usb_stop();
	return 0;
}

static const char *GetName(Service *service)
{
	(void)service;
	return HSVC_CAST_ACAR_SERVICE;
}

static BOOL Initialize(Service *service, Identity identity)
{
	(void)service;
	(void)identity;
	CastAcarInstanceInit();
#if defined(CONFIG_HSVC_CAST_ACAR_WIRELESS_ONLY)
	hccast_acar_init(CastAcarEvtCallback, HCCAST_ACAR_FEATURE_WIRELESS_ONLY);
#elif defined(CONFIG_HSVC_CAST_ACAR_WIRED_ONLY)
	hccast_acar_init(CastAcarEvtCallback, HCCAST_ACAR_FEATURE_WIRED_ONLY);
#else
	hccast_acar_init(CastAcarEvtCallback, HCCAST_ACAR_FEATURE_WIRELESS_AND_WIRED);
#endif
	return TRUE;
}

static BOOL MessageHandle(Service *service, Request *msg)
{
	int32_t sessionId = (int32_t)msg->msgValue;
	(void)service;

	switch (msg->msgId) {
	case HSVC_CAST_ACAR_MSG_OPEN_SESSION: {
		GetMultiDisSetting(MULTI_DIS_CAST_WIFI, &g_acarInst.disSetting);
		int ret = CastAcarOpenSession(sessionId);
		Response response = { .data = (void *)ret, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_CAST_ACAR_MSG_START_BT_SVC: {
		bool serviceEnabled = false;
		printf("%s(Acar), line:%d. Recv start wireless svc.\n", __func__, __LINE__);
		pthread_mutex_lock(&g_acarInst.svcMtx);
		if (g_acarInst.isBtSvcEnable == false) {
			g_acarInst.isBtSvcEnable = true;
			CastAcarStartBtService();
		}
		serviceEnabled = g_acarInst.isBtSvcEnable;
		pthread_mutex_unlock(&g_acarInst.svcMtx);
		pthread_mutex_lock(&g_acarInst.instMtx);
		g_acarInst.isAutoConnect = true;
		pthread_mutex_unlock(&g_acarInst.instMtx);

		/* Refresh SPP state to ensure btValid/sppConnected flags reflect actual status */
		CastAcarGetBtSppConnected();

		// if (serviceEnabled) {
		// 	CastAcarTriggerWirelessConnect("menu-entry");
		// }
		break;
	}

	case HSVC_CAST_ACAR_MSG_STOP_BT_SVC: {
		printf("%s(Acar), line:%d. Recv stop wireless svc.\n", __func__, __LINE__);
		pthread_mutex_lock(&g_acarInst.svcMtx);
		if (g_acarInst.isBtSvcEnable) {
			g_acarInst.isBtSvcEnable = false;
			hccast_acar_projected_stop();
			CastAcarStopBtService();
			CastAcarApDeauthenticate();
		}
		pthread_mutex_unlock(&g_acarInst.svcMtx);
		pthread_mutex_lock(&g_acarInst.instMtx);
		g_acarInst.isAutoConnect = false;
		pthread_mutex_unlock(&g_acarInst.instMtx);
		break;
	}

	case HSVC_CAST_ACAR_MSG_START_UM_SVC: {
		printf("%s(Acar), line:%d. Recv start um svc.\n", __func__, __LINE__);
		pthread_mutex_lock(&g_acarInst.svcMtx);
		if (g_acarInst.isUmSvcEnable == false) {
			g_acarInst.isUmSvcEnable = true;
			CastAcarStartUmService();
		}
		pthread_mutex_unlock(&g_acarInst.svcMtx);
		break;
	}

	case HSVC_CAST_ACAR_MSG_STOP_UM_SVC: {
		printf("%s(Acar), line:%d. Recv stop um svc.\n", __func__, __LINE__);
		pthread_mutex_lock(&g_acarInst.svcMtx);
		if (g_acarInst.isUmSvcEnable) {
			g_acarInst.isUmSvcEnable = false;
			CastAcarStopUmService();
		}
		pthread_mutex_unlock(&g_acarInst.svcMtx);
		break;
	}

	// case HSVC_CAST_ACAR_MSG_STOP_PLAYING: {
	// 	CastAcarSceneStopService();
	// 	break;
	// }

	case HSVC_CAST_ACAR_MSG_TRIGGER_START_PLAY: {
		hsvc_log(HSVC_LL_NOTICE, "%s(ACar), line:%d. Recv trigger start play.\n", __func__, __LINE__);
		sem_post(&g_acarInst.startSem);
		break;
	}

	case HSVC_CAST_ACAR_MSG_TRIGGER_STOP_PLAY: {
		hsvc_log(HSVC_LL_NOTICE, "%s(ACar), line:%d. Recv trigger stop play.\n", __func__, __LINE__);
		sem_post(&g_acarInst.stopSem);
		break;
	}

	case HSVC_CAST_ACAR_MSG_IS_WIRED_DEMO: {
		Response response = { .data = (void *)g_acarInst.isWiredDemo, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_CAST_ACAR_MSG_IS_WIRELESS_DEMO: {
		Response response = { .data = (void *)g_acarInst.isWirelessDemo, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_CAST_ACAR_MSG_BACK_TO_HOME_MENU: {
		hccast_acar_video_focus_request(HCCAST_ACAR_VIDEO_FOCUS_NATIV);
		break;
	}

	case HSVC_CAST_ACAR_MSG_BACK_TO_ACAR: {
		if (CastAcarRefreshDisplayDirty()) {
			hccast_acar_avplayer_take_video_set(HCCAST_ACAR_VIDEO_FOCUS_PROJECTED);
			CastAcarRequestProjectionReconfigure();
		} else {
			hccast_acar_video_focus_request(HCCAST_ACAR_VIDEO_FOCUS_PROJECTED);
		}
		break;
	}

	case HSVC_CAST_ACAR_MSG_SET_RESOLUTION: {
		HsvcCastAcarRes *res = (HsvcCastAcarRes *)msg->data;
		AcarConnectMode mode = ACAR_CONNECT_IDLE;
		if (res) {
			pthread_mutex_lock(&g_acarInst.instMtx);
			g_acarInst.settingWidth = res->width;
			g_acarInst.settingHeight = res->height;
			CastAcarRefreshDisplayDirtyLocked();
			mode = g_acarInst.curAcarMode;
			pthread_mutex_unlock(&g_acarInst.instMtx);
			if (mode != ACAR_CONNECT_IDLE)
				CastAcarApplyDisplayConfig();
			hsvc_log(HSVC_LL_NOTICE, "Set acar res: %dx%d\n", res->width, res->height);
		}
		break;
	}

	case HSVC_CAST_ACAR_MSG_SET_SCREEN_VERTICAL: {
		int isVscreenSet = (int *)msg->data;
		AcarConnectMode mode = ACAR_CONNECT_IDLE;
		int width;
		int height;

		CastAcarSetDefaultResolution();
		pthread_mutex_lock(&g_acarInst.instMtx);
		if (isVscreenSet)
		{
			if (g_acarInst.settingWidth > g_acarInst.settingHeight) {
				width = g_acarInst.settingWidth;
				g_acarInst.settingWidth = g_acarInst.settingHeight;
				g_acarInst.settingHeight = width;
			}
		} else {
			if (g_acarInst.settingHeight > g_acarInst.settingWidth) {
				height = g_acarInst.settingHeight;
				g_acarInst.settingHeight = g_acarInst.settingWidth;
				g_acarInst.settingWidth = height;
			}
		}

		CastAcarRefreshDisplayDirtyLocked();
		mode = g_acarInst.curAcarMode;
		pthread_mutex_unlock(&g_acarInst.instMtx);
		if (mode != ACAR_CONNECT_IDLE)
			CastAcarApplyDisplayConfig();

		break;
	}

	case HSVC_CAST_ACAR_MSG_SET_TOUCH_ENABLE:
		g_acarInst.touchEnable = (int *)msg->data;
		hsvc_log(HSVC_LL_NOTICE, "Set acar touch enable: %d\n", g_acarInst.touchEnable);
		break;

	case HSVC_CAST_ACAR_MSG_AUDIO_FOCUS: {
		HsvcCastAcarAudioFocusReq *req = (HsvcCastAcarAudioFocusReq *)msg->data;
		if (req) {
			hsvc_log(HSVC_LL_NOTICE, "audio focus mode: %d, type: %d\n", req->mode, req->type);
			hccast_acar_audio_focus_request((hccast_acar_audio_focus_mode_e)req->mode, (hccast_acar_audio_focus_type_e)req->type);
		}
		break;
	}

	case HSVC_CAST_ACAR_MSG_SET_AUDIO_OUTPUT_MODE: {
		HsvcCastAcarAudioOutputModeReq *req = (HsvcCastAcarAudioOutputModeReq *)msg->data;
		HsvcCastAcarAudioOutputMode prev;
		AcarConnectMode mode = ACAR_CONNECT_IDLE;

		if (!req)
			break;

		if (req->mode != HSVC_CAST_ACAR_AUDIO_OUTPUT_CAR &&
		    req->mode != HSVC_CAST_ACAR_AUDIO_OUTPUT_PHONE) {
			hsvc_log(HSVC_LL_WARNING, "invalid audio output mode: %d\n", req->mode);
			break;
		}

		pthread_mutex_lock(&g_acarInst.instMtx);
		prev = g_acarInst.audioOutputMode;
		g_acarInst.audioOutputMode = req->mode;
		mode = g_acarInst.curAcarMode;
		pthread_mutex_unlock(&g_acarInst.instMtx);

		/* sticky into libhcar-aa (survives re-projection bootstrap) */
		hccast_acar_audio_output_set((hccast_acar_audio_output_e)req->mode);

		hsvc_log(HSVC_LL_NOTICE, "audio output: %s -> %s (mode=%d)\n",
			 prev == HSVC_CAST_ACAR_AUDIO_OUTPUT_CAR ? "CAR" : "PHONE",
			 req->mode == HSVC_CAST_ACAR_AUDIO_OUTPUT_CAR ? "CAR" : "PHONE",
			 mode);

		if (mode != ACAR_CONNECT_IDLE && prev != req->mode) {
			CastAcarRequestProjectionReconfigure();
		}

		printf("audio output: %d -> %d (mode=%d)\n", prev, req->mode, mode);
		break;
	}

	case HSVC_CAST_ACAR_MSG_SET_DRIVER_POSITION: {
		HsvcCastAcarDriverPositionReq *req = (HsvcCastAcarDriverPositionReq *)msg->data;
		if (req) {
			hsvc_log(HSVC_LL_NOTICE, "Set drive position type: %d\n", req->type);
			if (g_acarInst.acarProperty.driverPosition != req->type) {
				g_acarInst.acarProperty.driverPosition = req->type;
				g_acarInst.needReconfigure = true;
			}

			pthread_mutex_lock(&g_acarInst.instMtx);
			AcarConnectMode mode = g_acarInst.curAcarMode;
			pthread_mutex_unlock(&g_acarInst.instMtx);
			if (mode != ACAR_CONNECT_IDLE)
				CastAcarApplyDisplayConfig();
		}
		break;
	}

	case HSVC_CAST_ACAR_MSG_SEND_BUTTON_EVENT: {
		HsvcCastAcarButtonEventReq *req = (HsvcCastAcarButtonEventReq *)msg->data;
		if (req) {
			hsvc_log(HSVC_LL_NOTICE, "[ACAR] button event: code=%d pressed=%d longpress=%d\n",
				req->code, req->pressed, req->longpress);
			hccast_acar_hid_button_send_ex((hccast_acar_key_e)req->code,
				req->pressed, req->longpress);
		}
		break;
	}

	case HSVC_CAST_ACAR_MSG_SET_VIDEO_DENSITY: {
		HsvcCastAcarVideoDensityReq *req = (HsvcCastAcarVideoDensityReq *)msg->data;
		if (req) {
			hsvc_log(HSVC_LL_NOTICE, "Set video density: %d\n", req->density);
			g_acarInst.videoDensity = req->density;
		}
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

static Service g_castAcarService = { GetName, Initialize, MessageHandle, GetTaskConfig };

static void Init(void)
{
	SAMGR_GetInstance()->RegisterService(&g_castAcarService);
	hsvc_log(HSVC_LL_INFO, "Register Cast Acar Service");
}

SYSEX_SERVICE_INIT(Init);

#if 0

static int CastAcarSetAudioOutput(int argc, char *argv[])
{
	Identity id = SAMGR_GetIdentity(HSVC_CAST_ACAR_SERVICE, NULL);
	HsvcCastAcarAudioOutputModeReq req;
	Request request = {
		.msgId = HSVC_CAST_ACAR_MSG_SET_AUDIO_OUTPUT_MODE,
		.data = &req
	};

	if (argc < 2) {
		printf("Usage: acar_audio_output <0|1>\n");
		printf("  0=CAR (media projected to HU)\n");
		printf("  1=PHONE (media on MD speaker; re-projection)\n");
		return 0;
	}

	req.mode = (HsvcCastAcarAudioOutputMode)atoi(argv[1]);
	SAMGR_SendRequest((const Identity *)&id, &request, NULL);
	return 0;
}

static int CastAcarTakeAv(int argc, char *argv[])
{
	if (argc < 2) {
		printf("Usage: takeav <0: audio/1: video> <0: native/1: projected>\n");
		return 0;
	}

	int type = atoi(argv[1]);
	int mode = atoi(argv[2]);

	if (type == 0) {
		hccast_acar_audio_focus_request(mode, HCCAST_ACAR_AUDIO_FOCUS_TYPE_ALL);
	} else {
		hccast_acar_video_focus_request(mode);
	}

	return 0;
}

static int CastAcarSetDriverPosition(int argc, char *argv[])
{
	if (argc < 2) {
		printf("Usage: dp 0/1/2\n");
		return 0;
	}
	Identity id = SAMGR_GetIdentity(HSVC_CAST_ACAR_SERVICE, NULL);

	HsvcCastAcarDriverPositionReq req = {
		.type = atoi(argv[1])
	};

	Request request = {
		.msgId = HSVC_CAST_ACAR_MSG_SET_DRIVER_POSITION,
		.data = &req,
	};

	SAMGR_SendRequest((const Identity *)&id, &request, NULL);

	return 0;
}

static int CastAcarStopBt(int argc, char *argv[])
{
	Identity id = SAMGR_GetIdentity(HSVC_CAST_ACAR_SERVICE, NULL);
	Request request = {
		.msgId = HSVC_CAST_ACAR_MSG_STOP_BT_SVC,
	};

	SAMGR_SendRequest((const Identity *)&id, &request, NULL);

	return 0;
}

static int CastAcarStartBt(int argc, char *argv[])
{
	Identity id = SAMGR_GetIdentity(HSVC_CAST_ACAR_SERVICE, NULL);
	Request request = {
		.msgId = HSVC_CAST_ACAR_MSG_START_BT_SVC,
	};

	SAMGR_SendRequest((const Identity *)&id, &request, NULL);

	return 0;
}

static int CastAcarStopUm(int argc, char *argv[])
{
	Identity id = SAMGR_GetIdentity(HSVC_CAST_ACAR_SERVICE, NULL);
	Request request = {
		.msgId = HSVC_CAST_ACAR_MSG_STOP_UM_SVC,
	};

	SAMGR_SendRequest((const Identity *)&id, &request, NULL);

	return 0;
}

static int CastAcarStartUm(int argc, char *argv[])
{
	Identity id = SAMGR_GetIdentity(HSVC_CAST_ACAR_SERVICE, NULL);
	Request request = {
		.msgId = HSVC_CAST_ACAR_MSG_START_UM_SVC,
	};

	SAMGR_SendRequest((const Identity *)&id, &request, NULL);

	return 0;
}

static int CastAcarSendKeyEvent(int argc, char *argv[])
{
	static const struct {
		const char *name;
		hccast_acar_key_e key;
	} keyNames[] = {
		{ "play",       HCCAST_ACAR_KEY_PLAY_PAUSE },
		{ "pause",      HCCAST_ACAR_KEY_PLAY_PAUSE },
		{ "prev",       HCCAST_ACAR_KEY_PREV },
		{ "previous",   HCCAST_ACAR_KEY_PREV },
		{ "next",       HCCAST_ACAR_KEY_NEXT },
		{ "vol_up",     HCCAST_ACAR_KEY_VOLUME_UP },
		{ "vol_down",   HCCAST_ACAR_KEY_VOLUME_DOWN },
		{ "home",       HCCAST_ACAR_KEY_HOME },
		{ "phone",      HCCAST_ACAR_KEY_PHONE },
		{ "call",       HCCAST_ACAR_KEY_PHONE },
		{ "endcall",    HCCAST_ACAR_KEY_CALL_END },
		{ "up",         HCCAST_ACAR_KEY_UP },
		{ "down",       HCCAST_ACAR_KEY_DOWN },
		{ "left",       HCCAST_ACAR_KEY_LEFT },
		{ "right",      HCCAST_ACAR_KEY_RIGHT },
		{ "enter",      HCCAST_ACAR_KEY_ENTER },
		{ "ok",         HCCAST_ACAR_KEY_ENTER },
		{ "back",       HCCAST_ACAR_KEY_BACK },
		{ "search",     HCCAST_ACAR_KEY_SEARCH },
		{ "stop",       HCCAST_ACAR_KEY_MEDIA_STOP },
		{ "ff",         HCCAST_ACAR_KEY_MEDIA_FAST_FORWARD },
		{ "media",      HCCAST_ACAR_KEY_MEDIA },
		{ "navigation", HCCAST_ACAR_KEY_NAVIGATION },
		{ "nav",        HCCAST_ACAR_KEY_NAVIGATION },
		{ "radio",      HCCAST_ACAR_KEY_RADIO },
		{ "tel",        HCCAST_ACAR_KEY_TEL },
	};

	if (argc < 3) {
		printf("Usage: key_event <key> <pressed> [long]\n");
		printf("  media: play|pause|prev|next|stop|ff\n");
		printf("  nav:   up|down|left|right|enter|back|home|search\n");
		printf("  app:   media|navigation|radio|tel (AA function keys)\n");
		printf("  misc:  vol_up|vol_down|phone|endcall, or numeric code\n");
		printf("  long:  mark event as long press (default short press)\n");
		return 0;
	}

	hccast_acar_key_e key = HCCAST_ACAR_KEY_NONE;
	if (argv[1][0] >= '0' && argv[1][0] <= '9') {
		/* numeric form must resolve to a defined key; holes (15/19-22) rejected */
		int num = atoi(argv[1]);
		for (size_t i = 0; i < sizeof(keyNames) / sizeof(keyNames[0]); i++) {
			if (keyNames[i].key == num) {
				key = keyNames[i].key;
				break;
			}
		}
	} else {
		for (size_t i = 0; i < sizeof(keyNames) / sizeof(keyNames[0]); i++) {
			if (strcmp(argv[1], keyNames[i].name) == 0) {
				key = keyNames[i].key;
				break;
			}
		}
	}

	if (key <= HCCAST_ACAR_KEY_NONE || key > HCCAST_ACAR_KEY_MAX) {
		printf("[ACAR] unknown key: %s\n", argv[1]);
		return 0;
	}

	int pressed = atoi(argv[2]);
	bool longpress = (argc >= 4) && (strcmp(argv[3], "long") == 0);

	printf("[ACAR] key_event: code=%d pressed=%d longpress=%d\n", key, pressed, longpress);

	HsvcCastAcarButtonEventReq req = {
		.code = key,
		.pressed = pressed != 0,
		.longpress = longpress,
	};

	Identity id = SAMGR_GetIdentity(HSVC_CAST_ACAR_SERVICE, NULL);
	Request request = {
		.msgId = HSVC_CAST_ACAR_MSG_SEND_BUTTON_EVENT,
		.data = &req
	};

	SAMGR_SendRequest((const Identity *)&id, &request, NULL);

	return 0;
}

static int CastAcarSetVideoDensity(int argc, char *argv[])
{
	if (argc < 2) {
		printf("Usage: video_density <density>\n");
		return 0;
	}

	int density = atoi(argv[1]);
	printf("Set video density: %d\n", density);

	Identity id = SAMGR_GetIdentity(HSVC_CAST_ACAR_SERVICE, NULL);
	HsvcCastAcarVideoDensityReq *req = (HsvcCastAcarVideoDensityReq *)malloc(sizeof(*req));
	if (!req) {
		printf("Failed to allocate memory for video density request\n");
		return 0;
	}

	req->density = density;
	Request request = {
		.msgId = HSVC_CAST_ACAR_MSG_SET_VIDEO_DENSITY,
		.data = req,
		.len = sizeof(*req)
	};

	SAMGR_SendRequest((const Identity *)&id, &request, NULL);

	return 0;
}

#include <kernel/lib/console.h>
CONSOLE_CMD(acar, NULL, NULL, CONSOLE_CMD_MODE_SELF, "acar entry")
CONSOLE_CMD(audio_output, "acar", CastAcarSetAudioOutput, CONSOLE_CMD_MODE_SELF, "set acar audio output 0=HU 1=PHONE")
CONSOLE_CMD(takeav, "acar", CastAcarTakeAv, CONSOLE_CMD_MODE_SELF, "take av")
CONSOLE_CMD(stop_bt, "acar", CastAcarStopBt, CONSOLE_CMD_MODE_SELF, "set acar audio focus <mode> <type>")
CONSOLE_CMD(start_bt, "acar", CastAcarStartBt, CONSOLE_CMD_MODE_SELF, "set acar audio focus <mode> <type>")
CONSOLE_CMD(stop_um, "acar", CastAcarStopUm, CONSOLE_CMD_MODE_SELF, "set acar audio focus <mode> <type>")
CONSOLE_CMD(start_um, "acar", CastAcarStartUm, CONSOLE_CMD_MODE_SELF, "set acar audio focus <mode> <type>")
CONSOLE_CMD(driver_position, "acar", CastAcarSetDriverPosition, CONSOLE_CMD_MODE_SELF, "set acar driver position 0=LEFT 1=RIGHT 2=CENTER")
CONSOLE_CMD(key_event, "acar", CastAcarSendKeyEvent, CONSOLE_CMD_MODE_SELF, "send key event")
CONSOLE_CMD(video_density, "acar", CastAcarSetVideoDensity, CONSOLE_CMD_MODE_SELF, "set acar video density")
#endif
