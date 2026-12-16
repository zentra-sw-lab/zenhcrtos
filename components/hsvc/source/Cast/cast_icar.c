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
#include <stdlib.h>
#include <pthread.h>
#include <log_inner.h>
#include <semaphore.h>

#include <hsvc_bt.h>
#include <hsvc_cast_air.h>
#include <hsvc_cast_icar.h>
#include <hsvc_cast_um.h>
#include <hsvc_net_mgr.h>
#include <hsvc_property.h>
#include <hsvc_display_mgr.h>
#include <hsvc_com_inner.h>
#include <hudi/hudi_display.h>
#include <hccast2/hccast_icar.h>
#include <hsvc_cast_hid.h>
#include <hidalgo/hccast_hid.h>
#include "cast_scene.h"
#include "cast_icar_cp3959.h"

#define PROP_ICAR_PAIR_PARAM    "icar.pair.param"
#define NETIF_NAME_WL           "wlan0"
#define NETIF_NAME_USB          "usb0"
#define UM_VIDEO_FPS            (30)

static int CastIcarStartBtService(void);
static int CastIcarStopBtService(void);
static int CastIcarStartUmService();
static int CastIcarStopUmService();
static void CastIcarStartWirelessService(void);
static void CastIcarStopWirelessService(void);
static void CastIcarStartIapService(void);
static void CastIcarStopIapService(void);
static int CastIcarSceneSwitch(void);
static void CastIcarTryStartWirelessService(void);
static int CastIcarInstallSppRxCb(void);
static int CastIcarStartWirelessCheckThread(void);
static void CastIcarReconnectService(void);
#ifdef CONFIG_HSVC_BT_HBT_USB
static void CastIcarResetAuthWifiGate(void);
static void CastIcarMaybeArmIcarWifi(void);
static void CastIcarScheduleAuthFailRetry(void);
#endif

#define CAST_ICAR_THREAD_STACK_SIZE          (0x2000)
#ifdef CONFIG_HSVC_BT_HBT_USB
/* STA settle before one-shot wireless re-arm after AUTH (early-STA race). */
#define CAST_ICAR_STA_SETTLE_MS              (300)
/* After AUTH with early-STA/kick: wait for phone to rejoin AP before re-arm. */
#define CAST_ICAR_STA_WAIT_AFTER_AUTH_MS     (12000)
/* After hostap kick: brief wait so Icar stack does not Bonjour-connect early. */
#define CAST_ICAR_KICK_SETTLE_MS             (400)
#define CAST_ICAR_AUTH_FAIL_RETRY_MAX        (2)
#define CAST_ICAR_MIRROR_WAIT_AFTER_AUTH_MS  (8000)
#endif

typedef enum {
	ICAR_CONNECT_IDLE,
	ICAR_CONNECT_BT,
	ICAR_CONNECT_WIRED,
} IcarConnectMode;

typedef struct {
	int pairDataLen;
	char pairData[10240];
} IcarPairParam;

typedef struct {
	int mirrorFullScreen;
	int mirrorAutoRotate;
	unsigned int tvType;
	HsvcZoomInfo zoomInfo;
	HsvcDisplayMgrFlipParam flipParam;
	HsvcPropertyCastMirrorRotate mirrorRotate;
	IcarPairParam pairParam;
} IcarProperty;

typedef struct {
	int settingWidth;
	int settingHeight;
	int settingFps;
	int rightHandDrive;
	int disableAudio;
	int effectWidth;
	int effectHeight;
	int effectRightHandDrive;
	int apCh;
	int keyChainLen;
	int apNum;
	char apPwd[64];
	char apSsid[64];
	unsigned int icarDisMode;
	unsigned char btMac[6];
	unsigned char wifiMac[6];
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
	pthread_t checkTid;
	bool isWiredDemo;
	bool isWirelessDemo;
	bool isBtSvcEnable;
	bool isUmSvcEnable;
	bool isPlaying;
	bool isBtValid;
	bool PlayStopping;
	bool Switching;
	bool SwitchFail;
	bool usbConnected;
	bool isReconnect;
	bool touchEnable;
	bool isAtHomeMenu;
	bool sppConnected;
	bool HostapRestart;
	bool WifiReady;
	bool semInited;
	bool retryed;
	bool sessionStart;
	bool autoPlayMusic;
	#ifdef CONFIG_HSVC_BT_HBT_USB
	/* Wireless Icar gate: AUTH before STA-driven restart / Control re-arm. */
	bool authPassed;
	bool wifiArmed;
	bool staBeforeAuth;   /* phone joined AP before AUTH_PASS */
	bool authArmPending;
	bool authFailRetryPending;
	int authFailRetryCount;
	unsigned int staReadyTick;
	unsigned int authPassTick;
	#endif
	HsvcCastSceneType sceneType[HSVC_CAST_SCENE_MAX];
	IcarConnectMode curIcarMode;
	IcarProperty icarProperty;
	HsvcMultiDisSetting disSetting;
	hccast_icar_play_mode_state_t playModeState;
	HsvcCastHidSetVideoInfoReq lastIcarVideoInfo;
	unsigned char clientMac[6];
} IcarInstance;

IcarInstance g_icarInst = {0};
static char g_icarUuid[16] = {0xec, 0x88, 0x43, 0x48, 0xcd, 0x41, 0x40, 0xa2, 0x97, 0x27, 0x57, 0x5d, 0x50, 0xbf, 0x1f, 0xd3};

#ifdef BR2_PACKAGE_HSVC_ICAR_AUTH_INSIDE

#ifndef BR2_PACKAGE_HSVC_ICAR_AUTH_CERT_PATH
#define BR2_PACKAGE_HSVC_ICAR_AUTH_CERT_PATH    "/hcdemo_files/icar_auth_cert.der"
#endif
#ifndef BR2_PACKAGE_HSVC_ICAR_AUTH_KEY_PATH
#define BR2_PACKAGE_HSVC_ICAR_AUTH_KEY_PATH     "/hcdemo_files/icar_auth_key.der"
#endif

#ifdef BR2_PACKAGE_HSVC_ICAR_AUTH_INSIDE_ENC
#define ICAR_AUTH_INSIDE_DATA_ENC	1
#else
#define ICAR_AUTH_INSIDE_DATA_ENC	0
#endif

static unsigned char *g_icarAuthCertData;
static unsigned int g_icarAuthCertLen;
static unsigned char *g_icarAuthKeyData;
static unsigned int g_icarAuthKeyLen;
static int g_icarAuthLoaded;
static pthread_mutex_t g_icarAuthMtx;

#else
#define CastIcarSetupAuthInside(configs)	do { } while (0)
#endif

static int CastIcarInstanceInit(void)
{
	memset(&g_icarInst, 0, sizeof(IcarInstance));
	pthread_mutex_init(&g_icarInst.instMtx, NULL);
	pthread_mutex_init(&g_icarInst.svcMtx, NULL);
#ifdef BR2_PACKAGE_HSVC_ICAR_AUTH_INSIDE
	pthread_mutex_init(&g_icarAuthMtx, NULL);
#endif
	g_icarInst.propId.serviceId = INVALID_INDEX;
	g_icarInst.displayId.serviceId = INVALID_INDEX;
	g_icarInst.castHidId.serviceId = INVALID_INDEX;
	g_icarInst.sceneId.serviceId = INVALID_INDEX;
	g_icarInst.btId = SAMGR_GetIdentity(HSVC_BT_SERVICE, NULL);
	g_icarInst.netMgrId = SAMGR_GetIdentity(HSVC_NETMGR_SERVICE, NULL);
	g_icarInst.isWiredDemo = false;
	g_icarInst.isWirelessDemo = false;
	g_icarInst.isBtSvcEnable = false;
	g_icarInst.isUmSvcEnable = false;
	g_icarInst.curIcarMode = ICAR_CONNECT_IDLE;
	g_icarInst.touchEnable = true;
	g_icarInst.isAtHomeMenu = false;
	g_icarInst.settingWidth = BR2_PACKAGE_HSVC_ICAR_WIDTH_RES;
	g_icarInst.settingHeight = BR2_PACKAGE_HSVC_ICAR_HEIGHT_RES;
	g_icarInst.settingFps = BR2_PACKAGE_HSVC_ICAR_FPS;
	g_icarInst.rightHandDrive = 0;
	return 0;
}

static unsigned int CastIcarGetTick(void)
{
	unsigned int cur_tick;
	struct timespec time;

	clock_gettime(CLOCK_MONOTONIC, &time);
	cur_tick = (time.tv_sec * 1000) + (time.tv_nsec / 1000000);

	return (cur_tick);
}

static void CastIcarSemInit(void)
{
	if (!g_icarInst.semInited) {
		sem_init(&g_icarInst.stopSem, 0, 0);
		sem_init(&g_icarInst.startSem, 0, 0);
		sem_init(&g_icarInst.sceneSwitchSem, 0, 0);
		g_icarInst.semInited = true;
		printf("%s\n", __func__);
	}
}

static void CastIcarSemDeinit(void)
{
	if (g_icarInst.semInited) {
		sem_destroy(&g_icarInst.stopSem);
		sem_destroy(&g_icarInst.startSem);
		sem_destroy(&g_icarInst.sceneSwitchSem);
		g_icarInst.semInited = false;
		printf("%s\n", __func__);
	}
}

static int CastIcarWaitPlayStartReady(void)
{
	sem_wait(&g_icarInst.startSem);
	printf("Icar playstart wait done.\n", __func__);
	return 0;
}

static int CastIcarWaitPlayEndReady(void)
{
	sem_wait(&g_icarInst.stopSem);
	printf("Icar playend wait done.\n", __func__);
	return 0;
}

static int CastIcarWaitSceneReady(void)
{
	sem_wait(&g_icarInst.sceneSwitchSem);
	printf("Icar scene wait done.\n");
	return 0;
}

static void CastIcarWakeUpPlayStartWait(void)
{
	if (g_icarInst.semInited) {
		sem_post(&g_icarInst.startSem);
		printf("Icar playstart wakeup.\n");
	}
}

static void CastIcarWakeUpPlayEndWait(void)
{
	if (g_icarInst.semInited) {
		sem_post(&g_icarInst.stopSem);
		printf("Icar playstop wakeup.\n");
	}
}

static void CastIcarWakeUpSceneWait(void)
{
	if (g_icarInst.semInited) {
		printf("Icar scene wakeup.\n");
		sem_post(&g_icarInst.sceneSwitchSem);
	}
}

static int CastIcarWakeUpAllSem(void)
{
	CastIcarWakeUpPlayStartWait();
	CastIcarWakeUpPlayEndWait();
	CastIcarWakeUpSceneWait();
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

static void CastIcarSetDefaultResolution(void)
{
	if (!g_icarInst.settingWidth || !g_icarInst.settingHeight || !g_icarInst.settingFps) {
		g_icarInst.settingWidth = BR2_PACKAGE_HSVC_ICAR_WIDTH_RES;
		g_icarInst.settingHeight = BR2_PACKAGE_HSVC_ICAR_HEIGHT_RES;
		g_icarInst.settingFps = BR2_PACKAGE_HSVC_ICAR_FPS;
	}
}

static void CastIcarDiconnectBt(void)
{
	Request request = {0};
	request.msgId = HSVC_BT_MSG_DISCONNECT_DEVICE;
	request.data = NULL;
	SAMGR_SendRequest((const Identity *)&g_icarInst.btId, &request, NULL);
}

static void CastIcarReconnectBt(void)
{
	Request request = {0};
	request.msgId = HSVC_BT_MSG_RECONNECT;
	request.data = NULL;
	SAMGR_SendRequest((const Identity *)&g_icarInst.btId, &request, NULL);
}

static void CastIcarDisableHostap(void)
{
	Request request = {0};
	request.msgId = HSVC_NETMGR_MSG_HOSTAP_DISABLE;
	request.data = NULL;
	SAMGR_SendRequest((const Identity *)&g_icarInst.netMgrId, &request, NULL);
}

static void CastIcarEnableHostap(void)
{
	Request request = {0};
	request.msgId = HSVC_NETMGR_MSG_HOSTAP_ENABLE;
	request.data = NULL;
	SAMGR_SendRequest((const Identity *)&g_icarInst.netMgrId, &request, NULL);
}

static void CastIcarKickOutHostap(void)
{
	Request request = {0};
	request.msgId = HSVC_NETMGR_MSG_HOSTAP_DEAUTHENTICATE;
	request.data = NULL;
	SAMGR_SendRequest((const Identity *)&g_icarInst.netMgrId, &request, NULL);
}

static void CastIcarRestartService()
{
	pthread_mutex_lock(&g_icarInst.svcMtx);
	if (g_icarInst.isUmSvcEnable) {
		CastIcarStartUmService();
	}

	if (g_icarInst.isBtSvcEnable)
		g_icarInst.isBtValid = true;
	pthread_mutex_unlock(&g_icarInst.svcMtx);
}

static void CastIcarInitCPFunc(hccast_icar_cp_func_t *cp_func)
{
	cp_func->_cp_dev_open = CastIcarCP3959DevOpen;
	cp_func->_cp_dev_close = CastIcarCP3959DevClose;
	cp_func->_cp_dev_info_get = CastIcarCP3959DeviceInfoGet;
	cp_func->_cp_certificate_get = CastIcarCP3959CertificateGet;
	cp_func->_cp_signature_get = CastIcarCP3959SignatureGet;
}

#ifdef BR2_PACKAGE_HSVC_ICAR_AUTH_INSIDE
static int CastIcarLoadAuthFile(const char *path, unsigned char **dataBuf, unsigned int *dataLen)
{
	FILE *fp;
	long fileSize;
	unsigned char *buf;
	size_t readLen;

	fp = fopen(path, "rb");
	if (fp == NULL) {
		return -1;
	}

	if (fseek(fp, 0, SEEK_END) != 0 || (fileSize = ftell(fp)) <= 0) {
		fclose(fp);
		return -1;
	}
	rewind(fp);

	buf = malloc(fileSize);
	if (buf == NULL) {
		fclose(fp);
		return -1;
	}

	readLen = fread(buf, 1, fileSize, fp);
	fclose(fp);

	if (readLen != (size_t)fileSize) {
		hsvc_log(HSVC_LL_ERROR, "icar auth file %s read fail, %u/%ld\n",
			path, (unsigned int)readLen, fileSize);
		free(buf);
		return -1;
	}

	*dataBuf = buf;
	*dataLen = (unsigned int)fileSize;
	return 0;
}

static void CastIcarSetupAuthInside(hccast_icar_args_t *configs)
{
	pthread_mutex_lock(&g_icarAuthMtx);
	if (!g_icarAuthLoaded) {
		if ((CastIcarLoadAuthFile(BR2_PACKAGE_HSVC_ICAR_AUTH_CERT_PATH,
				&g_icarAuthCertData, &g_icarAuthCertLen) == 0) &&
			(CastIcarLoadAuthFile(BR2_PACKAGE_HSVC_ICAR_AUTH_KEY_PATH,
				&g_icarAuthKeyData, &g_icarAuthKeyLen) == 0)) {
			g_icarAuthLoaded = 1;
			hsvc_log(HSVC_LL_NOTICE, "icar auth inside loaded, cert %u bytes, key %u bytes\n",
				g_icarAuthCertLen, g_icarAuthKeyLen);
		} else {
			free(g_icarAuthCertData);
			g_icarAuthCertData = NULL;
			g_icarAuthCertLen = 0;
			free(g_icarAuthKeyData);
			g_icarAuthKeyData = NULL;
			g_icarAuthKeyLen = 0;
			hsvc_log(HSVC_LL_NOTICE, "icar auth inside file not found, use i2c auth chip\n");
		}
	}

	if (g_icarAuthLoaded) {
		configs->auth_inside.cert_data = g_icarAuthCertData;
		configs->auth_inside.cert_len = g_icarAuthCertLen;
		configs->auth_inside.key_data = g_icarAuthKeyData;
		configs->auth_inside.key_len = g_icarAuthKeyLen;
		configs->auth_inside.flag = ICAR_AUTH_INSIDE_DATA_ENC;
	}
	pthread_mutex_unlock(&g_icarAuthMtx);
}
#endif

static int CastIcarConvertDrvRotateTypeToIcar(rotate_type_e rotateType)
{
	const int drvRotateTypeToIcarMap[] = {
		[ROTATE_TYPE_0] = HCCAST_ICAR_SCREEN_ROTATE_0,
		[ROTATE_TYPE_90] = HCCAST_ICAR_SCREEN_ROTATE_90,
		[ROTATE_TYPE_180] = HCCAST_ICAR_SCREEN_ROTATE_180,
		[ROTATE_TYPE_270] = HCCAST_ICAR_SCREEN_ROTATE_270,
	};
	return rotateType <= ROTATE_TYPE_270 ? drvRotateTypeToIcarMap[rotateType] : HCCAST_ICAR_SCREEN_ROTATE_0;
}

static int CastIcarConvertSetingRotateTypeToDrv(HsvcPropertyCastMirrorRotate setingRotateType)
{
	const int rotateTypeToDrvMap[] = {
		[HSVC_PROPERTY_CAST_MIRROR_ROTATE_0] = ROTATE_TYPE_0,
		[HSVC_PROPERTY_CAST_MIRROR_ROTATE_90] = ROTATE_TYPE_90,
		[HSVC_PROPERTY_CAST_MIRROR_ROTATE_180] = ROTATE_TYPE_180,
		[HSVC_PROPERTY_CAST_MIRROR_ROTATE_270] = ROTATE_TYPE_270,
	};
	return setingRotateType <= HSVC_PROPERTY_CAST_MIRROR_ROTATE_270 ? rotateTypeToDrvMap[setingRotateType] : ROTATE_TYPE_0;
}

static int CastIcarConvertDrvFlipTypeToIcar(mirror_type_e mirrorType)
{
	const int drvFlipTypeToIcarMap[] = {
		[MIRROR_TYPE_NONE] = HCCAST_ICAR_SCREEN_FLIP_NONE,
		[MIRROR_TYPE_LEFTRIGHT] = HCCAST_ICAR_SCREEN_FLIP_LEFTRIGHT,
		[MIRROR_TYPE_UPDOWN] = HCCAST_ICAR_SCREEN_FLIP_UPDOWN,
	};
	return mirrorType <= MIRROR_TYPE_UPDOWN ? drvFlipTypeToIcarMap[mirrorType] : HCCAST_ICAR_SCREEN_FLIP_NONE;
}

static void CastIcarSetAspectMode(dis_tv_mode_e ratio, dis_mode_e disMode, dis_scale_avtive_mode_e activeMode)
{
	hudi_handle disHdl = NULL;

	if (hudi_display_open(&disHdl) == 0) {
		dis_aspect_mode_t aspect = {0};
		aspect.distype = g_icarInst.disSetting.disType;//DIS_TYPE_HD; 
		aspect.layer = g_icarInst.disSetting.disLayer;
		aspect.tv_mode = ratio;
		aspect.dis_mode = disMode;
		aspect.active_mode = activeMode;
		hudi_display_aspect_set(disHdl, &aspect);
		hudi_display_close(disHdl);
	}
}

static void CastIcarGetSystemFlipInfoCallback(const Request *request, const Response *response)
{
	(void)request;
	if (response->data == NULL)
		return;
	memcpy(&g_icarInst.icarProperty.flipParam, response->data, sizeof(HsvcDisplayMgrFlipParam));
}

static void CastIcarGetSystemFlipInfo(void)
{
	if (g_icarInst.displayId.serviceId == INVALID_INDEX) {
		g_icarInst.displayId = SAMGR_GetIdentity(HSVC_DISPLAYMGR_SERVICE, NULL);
	}

	if (g_icarInst.displayId.serviceId != INVALID_SESSION_ID) {
		Request request = {0};
		request.msgId = HSVC_DISPLAYMGR_MSG_GET_FLIP_PARAM;
		if (DIS_TYPE_HD == g_icarInst.disSetting.disType)
			request.data = (void*)HSVC_DIS_TYPE_HD;
		else
			request.data = (void*)HSVC_DIS_TYPE_UHD;
		SAMGR_SendRequestSync((const Identity *)&g_icarInst.displayId, &request, CastIcarGetSystemFlipInfoCallback);
	}
}

static void CastIcarDisplayNotifyCallback(Consumer *consumer, const Topic *topic, const Request *request)
{
	(void)consumer;
	(void)topic;
	HsvcDisplayMgrNotifyTopic *notify = (HsvcDisplayMgrNotifyTopic *)request->data;

	switch (notify->msgType) {
	case HSVC_DISPLAYMGR_NOTIFY_SET_FLIP_PARAM: {
		if (DIS_TYPE_HD == g_icarInst.disSetting.disType)
			memcpy(&g_icarInst.icarProperty.flipParam, &notify->flipInfo.params[0], sizeof(HsvcDisplayMgrFlipParam));
		else
			memcpy(&g_icarInst.icarProperty.flipParam, &notify->flipInfo.params[1], sizeof(HsvcDisplayMgrFlipParam));

		break;
	}

	case HSVC_DISPLAYMGR_MSG_SET_SYSTEM_ZOOM: {
		memcpy(&g_icarInst.icarProperty.zoomInfo, &notify->zoomInfo, sizeof(HsvcZoomInfo));

		if (DIS_LAYER_AUXP == g_icarInst.disSetting.disLayer) {
			//Set the fixed output zoom for auxp layer.
			HsvcPropertyDisArea area;
			if (!GetAuxLayerZoomScreen(g_icarInst.disSetting.disType, &area)) {
				g_icarInst.icarProperty.zoomInfo.dstRect.x = area.x;
				g_icarInst.icarProperty.zoomInfo.dstRect.y = area.y;
				g_icarInst.icarProperty.zoomInfo.dstRect.w = area.w;
				g_icarInst.icarProperty.zoomInfo.dstRect.h = area.h;
			}
		}
		break;
	}

	default:
		break;
	}
}

static void CastIcarSubDisplayNotifyTopic(bool subscribe)
{
	Topic topic = TOPIC_HSVC_DISPLAY_NOTIFY;
	Consumer c1 = { .identity = INVALID_IDENTITY, .Notify = CastIcarDisplayNotifyCallback };
	if (subscribe)
		SAMGR_SubscribeTopic(&topic, &c1);
	else
		SAMGR_UnsubscribeTopic(&topic, &c1);
}

static void CastIcarGetDisplayZoomInfoCallback(const Request *request, const Response *response)
{
	(void)request;
	if (response->data == NULL)
		return;
	memcpy(&g_icarInst.icarProperty.zoomInfo, response->data, sizeof(HsvcZoomInfo));

	if (DIS_LAYER_AUXP == g_icarInst.disSetting.disLayer) {
		//Set the fixed output zoom for auxp layer.
		HsvcPropertyDisArea area;
		if (!GetAuxLayerZoomScreen(g_icarInst.disSetting.disType, &area)) {
			g_icarInst.icarProperty.zoomInfo.dstRect.x = area.x;
			g_icarInst.icarProperty.zoomInfo.dstRect.y = area.y;
			g_icarInst.icarProperty.zoomInfo.dstRect.w = area.w;
			g_icarInst.icarProperty.zoomInfo.dstRect.h = area.h;
		}
	}
}

static void CastIcarGetDisplayZoomInfo(void)
{
	if (g_icarInst.displayId.serviceId == INVALID_INDEX) {
		g_icarInst.displayId = SAMGR_GetIdentity(HSVC_DISPLAYMGR_SERVICE, NULL);
	}

	if (g_icarInst.displayId.serviceId != INVALID_SESSION_ID) {
		Request request = {0};
		request.msgId = HSVC_DISPLAYMGR_MSG_GET_SYSTEM_ZOOM;
		SAMGR_SendRequestSync((const Identity *)&g_icarInst.displayId, &request, CastIcarGetDisplayZoomInfoCallback);
	}
}

static int CastIcarHidEventFeed(unsigned int type, char *data, unsigned int len)
{
	if (type == HCCAST_HID_EVT_TP_ICAR && g_icarInst.touchEnable \
		&& g_icarInst.playModeState.screen == HCCAST_ICAR_PLAY_OWNERSHIP_PHONE) {
		int down = data[0] ? 1 : 0;
		unsigned short x = (unsigned char)data[1] | ((unsigned char)data[2] << 8);
		unsigned short y = (unsigned char)data[3] | ((unsigned char)data[4] << 8);

		int down1 = data[5] ? 1 : 0;
		unsigned short x1 = (unsigned char)data[6] | ((unsigned char)data[7] << 8);
		unsigned short y2 = (unsigned char)data[8] | ((unsigned char)data[9] << 8);
		hccast_icar_hid_multi_touch_send(down, x, y, down1, x1, y2);
	}

	return 0;
}

static int CastIcarStartHidService(void)
{
	Request request = { 0 };
	HsvcCastHidStartServiceReq *req = NULL;
	memset(&g_icarInst.lastIcarVideoInfo, 0, sizeof(HsvcCastHidSetVideoInfoReq));

	if (g_icarInst.castHidId.serviceId == INVALID_INDEX) {
		g_icarInst.castHidId = SAMGR_GetIdentity(HSVC_CAST_HID_SERVICE, NULL);
	}

	if (g_icarInst.castHidId.serviceId != INVALID_INDEX) {
		req = (HsvcCastHidStartServiceReq *)malloc(sizeof(HsvcCastHidStartServiceReq));
		if (!req)
			return -1;
		req->svc = HSVC_CAST_HID_SERVICE_ICAR;
		req->channel = HSVC_CAST_HID_CHANNEL_NONE;
		req->evtCallback = CastIcarHidEventFeed;

		request.msgId = HSVC_CAST_HID_MSG_START_SERVICE;
		request.data = (void *)req;
		request.len = sizeof(*req);
		SAMGR_SendRequest((const Identity*)&g_icarInst.castHidId, &request, NULL);
		hsvc_log(HSVC_LL_NOTICE, "%s", __func__);
	}

	return 0;
}

static int CastIcarStopHidService(void)
{
	Request request = { 0 };
	request.msgId = HSVC_CAST_HID_MSG_STOP_SERVICE;
	SAMGR_SendRequest((const Identity*)&g_icarInst.castHidId, &request, NULL);
	return 0;
}

static void CastIcarPropertyNotifyCallback(Consumer *consumer, const Topic *topic, const Request *request)
{
	HsvcPropertyNotifyTopic *notify = (HsvcPropertyNotifyTopic *)request->data;
	(void)consumer;
	(void)topic;

	int16 msgType = notify->msgType;
	if (msgType == HSVC_PROPERTY_MSG_SET_CAST_MIRROR_ROTATE) {
		if (g_icarInst.icarProperty.mirrorRotate != (unsigned int)notify->value) {
			g_icarInst.icarProperty.mirrorRotate = (unsigned int)notify->value;
		}
	} else if (msgType == HSVC_PROPERTY_MSG_SET_CAST_MIRROR_FULL_SCREEN) {
		if (g_icarInst.icarProperty.mirrorFullScreen != (int)notify->value) {
			g_icarInst.icarProperty.mirrorFullScreen = (int)notify->value;
		}
	} else if (msgType == HSVC_PROPERTY_MSG_SET_CAST_MIRROR_AUTO_ROTATE) {
		if (g_icarInst.icarProperty.mirrorAutoRotate != (int)notify->value) {
			g_icarInst.icarProperty.mirrorAutoRotate = (int)notify->value;
		}
	} else if (msgType == HSVC_PROPERTY_MSG_SET_SYSTEM_TV_TYPE) {
		if (g_icarInst.icarProperty.tvType != (int)notify->value) {
			CastIcarSetDefaultResolution();
			g_icarInst.icarProperty.tvType = (int)notify->value;
		}
	}
}

static void CastIcarGetPropertyCallback(const Request *request, const Response *response)
{
	uint16_t msgId = request->msgId;

	if (msgId == HSVC_PROPERTY_MSG_GET) {
		if (response->data == NULL) {
			int len = sizeof(HsvcPropertyPutReq) + sizeof(g_icarInst.icarProperty.pairParam);
			HsvcPropertyPutReq *req = (HsvcPropertyPutReq *)calloc(1, len);
			strncpy(req->name, PROP_ICAR_PAIR_PARAM, HSVC_PROPERTY_MAX_NAME_LEN);
			req->nameLen = strlen(PROP_ICAR_PAIR_PARAM);
			req->valueLen = sizeof(g_icarInst.icarProperty.pairParam);

			Request request = { 0 };
			request.msgId = HSVC_PROPERTY_MSG_PUT;
			request.data = (void *)req;
			request.len = len;
			SAMGR_SendRequest((const Identity*)&g_icarInst.propId, &request, NULL);

			request.msgId = HSVC_PROPERTY_MSG_SAVE;
			request.data = NULL;
			request.len = 0;
			SAMGR_SendRequest((const Identity *)&g_icarInst.propId, &request, NULL);
		} else {
			HsvcPropertyGetResp *resp = (HsvcPropertyGetResp *)response->data;
			memcpy(&g_icarInst.icarProperty.pairParam, resp->value, sizeof(IcarPairParam));
		}
	} else if (msgId == HSVC_PROPERTY_MSG_GET_CAST_MIRROR_ROTATE)
		g_icarInst.icarProperty.mirrorRotate = (unsigned int)response->data;
	else if (msgId == HSVC_PROPERTY_MSG_GET_CAST_MIRROR_AUTO_ROTATE)
		g_icarInst.icarProperty.mirrorAutoRotate = (unsigned int)response->data;
	else if (msgId == HSVC_PROPERTY_MSG_GET_CAST_MIRROR_FULL_SCREEN)
		g_icarInst.icarProperty.mirrorFullScreen = (unsigned int)response->data;
	else if (msgId == HSVC_PROPERTY_MSG_GET_SYSTEM_TV_TYPE)
		g_icarInst.icarProperty.tvType = (unsigned int)response->data;
}

static int CastIcarInitProperty(void)
{
	if (g_icarInst.propId.serviceId == INVALID_INDEX) {
		g_icarInst.propId = SAMGR_GetIdentity(HSVC_PROPERTY_SERVICE, NULL);
		Request request = { 0 };
		request.msgId = HSVC_PROPERTY_MSG_GET;

		HsvcPropertyGetReq *req = (HsvcPropertyGetReq *)calloc(1, sizeof(HsvcPropertyGetReq));
		strncpy(req->name, PROP_ICAR_PAIR_PARAM, HSVC_PROPERTY_MAX_NAME_LEN);
		req->nameLen = strlen(PROP_ICAR_PAIR_PARAM);
		request.data = req;
		request.len = sizeof(HsvcPropertyGetReq);
		SAMGR_SendRequestSync((const Identity*)&g_icarInst.propId, &request, CastIcarGetPropertyCallback);

		memset(&request, 0, sizeof(request));
		request.msgId = HSVC_PROPERTY_MSG_GET_CAST_MIRROR_ROTATE;
		SAMGR_SendRequestSync((const Identity *)&g_icarInst.propId, &request, CastIcarGetPropertyCallback);
		request.msgId = HSVC_PROPERTY_MSG_GET_CAST_MIRROR_AUTO_ROTATE;
		SAMGR_SendRequestSync((const Identity *)&g_icarInst.propId, &request, CastIcarGetPropertyCallback);
		request.msgId = HSVC_PROPERTY_MSG_GET_CAST_MIRROR_FULL_SCREEN;
		SAMGR_SendRequestSync((const Identity *)&g_icarInst.propId, &request, CastIcarGetPropertyCallback);
		request.msgId = HSVC_PROPERTY_MSG_GET_SYSTEM_TV_TYPE;
		SAMGR_SendRequestSync((const Identity *)&g_icarInst.propId, &request, CastIcarGetPropertyCallback);
	}

	return 0;
}
#ifdef CONFIG_HSVC_BT_HBT_USB
static void CastIcarResetAuthWifiGate(void)
{
	g_icarInst.authPassed = false;
	g_icarInst.wifiArmed = false;
	g_icarInst.staBeforeAuth = false;
	g_icarInst.authArmPending = false;
	g_icarInst.authFailRetryPending = false;
	g_icarInst.authFailRetryCount = 0;
	g_icarInst.staReadyTick = 0;
	g_icarInst.authPassTick = 0;
}

static void *CastIcarArmWifiThread(void *arg)
{
	(void)arg;
	unsigned int wait_ms = CAST_ICAR_STA_SETTLE_MS;
	unsigned int elapsed;
	unsigned int waited = 0;
	bool early_sta;

	pthread_mutex_lock(&g_icarInst.svcMtx);
	early_sta = g_icarInst.staBeforeAuth;
	/*
	 * After kick, AUTH often lands while apNum==0. Wait for rejoin before
	 * deciding skip / re-arm (otherwise Control PCB stays half-open forever).
	 */
	while (early_sta && g_icarInst.apNum < 1 && g_icarInst.authPassed
		&& g_icarInst.sppConnected && !g_icarInst.isPlaying
		&& g_icarInst.isBtSvcEnable
		&& waited < CAST_ICAR_STA_WAIT_AFTER_AUTH_MS) {
		pthread_mutex_unlock(&g_icarInst.svcMtx);
		usleep(200 * 1000);
		waited += 200;
		pthread_mutex_lock(&g_icarInst.svcMtx);
		early_sta = g_icarInst.staBeforeAuth;
	}

	if (g_icarInst.staReadyTick) {
		elapsed = CastIcarGetTick() - g_icarInst.staReadyTick;
		if (elapsed < CAST_ICAR_STA_SETTLE_MS)
			wait_ms = CAST_ICAR_STA_SETTLE_MS - elapsed;
		else
			wait_ms = 0;
	} else {
		wait_ms = early_sta ? CAST_ICAR_STA_SETTLE_MS : 0;
	}
	pthread_mutex_unlock(&g_icarInst.svcMtx);

	if (wait_ms)
		usleep(wait_ms * 1000);

	pthread_mutex_lock(&g_icarInst.svcMtx);
	g_icarInst.authArmPending = false;
	if (!g_icarInst.authPassed || g_icarInst.apNum < 1 || !g_icarInst.sppConnected
		|| g_icarInst.isPlaying || g_icarInst.wifiArmed || !g_icarInst.isBtSvcEnable) {
		printf("%s: skip arm auth=%d ap=%d spp=%d play=%d armed=%d early=%d waited=%u\n",
			__func__,
			g_icarInst.authPassed, g_icarInst.apNum, g_icarInst.sppConnected,
			g_icarInst.isPlaying, g_icarInst.wifiArmed,
			g_icarInst.staBeforeAuth ? 1 : 0, waited);
		pthread_mutex_unlock(&g_icarInst.svcMtx);
		return NULL;
	}

	/*
	 * Early-STA: phone was on AP before AUTH (typical after head-unit reboot).
	 * One-shot Stop/Start resets a half-open IcarControl PCB from the
	 * premature Bonjour connect. AUTH already passed; iAP2 SPP stays up.
	 */
	if (g_icarInst.staBeforeAuth) {
		printf("%s: AUTH+early STA, re-arm wireless (reset IcarControl)\n",
			__func__);
		g_icarInst.wifiArmed = true;
		g_icarInst.staBeforeAuth = false;
		g_icarInst.HostapRestart = false;
		g_icarInst.authPassed = false; /* expect AUTH_PASS again after restart */
		CastIcarStopWirelessService();
		pthread_mutex_unlock(&g_icarInst.svcMtx);
		usleep(200 * 1000);
		pthread_mutex_lock(&g_icarInst.svcMtx);
		if (g_icarInst.sppConnected && g_icarInst.isBtSvcEnable && !g_icarInst.isPlaying)
			CastIcarStartWirelessService();
		pthread_mutex_unlock(&g_icarInst.svcMtx);
		return NULL;
	}

	g_icarInst.wifiArmed = true;
	printf("%s: AUTH+STA settled, wifiArmed=1 early_sta=0\n", __func__);
	pthread_mutex_unlock(&g_icarInst.svcMtx);
	return NULL;
}

static void CastIcarMaybeArmIcarWifi(void)
{
	pthread_t tid;
	pthread_attr_t attr;

	pthread_mutex_lock(&g_icarInst.svcMtx);
	/*
	 * Allow arm when early-STA/kick left apNum==0 at AUTH: arm thread waits
	 * for rejoin. Still require AUTH + SPP + not mirroring.
	 */
	if (!g_icarInst.authPassed || !g_icarInst.sppConnected
		|| g_icarInst.isPlaying || g_icarInst.wifiArmed || g_icarInst.authArmPending
		|| !g_icarInst.isBtSvcEnable
		|| (g_icarInst.apNum < 1 && !g_icarInst.staBeforeAuth)) {
		pthread_mutex_unlock(&g_icarInst.svcMtx);
		return;
	}
	g_icarInst.authArmPending = true;
	pthread_mutex_unlock(&g_icarInst.svcMtx);

	pthread_attr_init(&attr);
	pthread_attr_setstacksize(&attr, CAST_ICAR_THREAD_STACK_SIZE);
	pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
	if (pthread_create(&tid, &attr, CastIcarArmWifiThread, NULL) != 0) {
		pthread_mutex_lock(&g_icarInst.svcMtx);
		g_icarInst.authArmPending = false;
		pthread_mutex_unlock(&g_icarInst.svcMtx);
	}
	pthread_attr_destroy(&attr);
}

static void *CastIcarAuthFailRetryThread(void *arg)
{
	(void)arg;

	usleep(200 * 1000);

	pthread_mutex_lock(&g_icarInst.svcMtx);
	g_icarInst.authFailRetryPending = false;
	if (!g_icarInst.sppConnected || !g_icarInst.isBtSvcEnable || g_icarInst.isPlaying
		|| g_icarInst.authPassed
		|| g_icarInst.authFailRetryCount > CAST_ICAR_AUTH_FAIL_RETRY_MAX) {
		printf("%s: skip retry spp=%d svc=%d play=%d auth=%d count=%d\n", __func__,
			g_icarInst.sppConnected, g_icarInst.isBtSvcEnable, g_icarInst.isPlaying,
			g_icarInst.authPassed, g_icarInst.authFailRetryCount);
		pthread_mutex_unlock(&g_icarInst.svcMtx);
		return NULL;
	}

	printf("%s: AUTH_FAIL retry %d/%d\n", __func__,
		g_icarInst.authFailRetryCount, CAST_ICAR_AUTH_FAIL_RETRY_MAX);
	g_icarInst.wifiArmed = false;
	g_icarInst.authArmPending = false;
	CastIcarStopWirelessService();
	pthread_mutex_unlock(&g_icarInst.svcMtx);

	usleep(150 * 1000);

	pthread_mutex_lock(&g_icarInst.svcMtx);
	if (g_icarInst.sppConnected && g_icarInst.isBtSvcEnable && !g_icarInst.isPlaying
		&& !g_icarInst.authPassed)
		CastIcarStartWirelessService();
	pthread_mutex_unlock(&g_icarInst.svcMtx);
	return NULL;
}

static void CastIcarScheduleAuthFailRetry(void)
{
	pthread_t tid;
	pthread_attr_t attr;

	pthread_mutex_lock(&g_icarInst.svcMtx);
	if (g_icarInst.authFailRetryPending
		|| g_icarInst.authFailRetryCount >= CAST_ICAR_AUTH_FAIL_RETRY_MAX
		|| !g_icarInst.sppConnected || !g_icarInst.isBtSvcEnable) {
		printf("%s: skip schedule pending=%d count=%d spp=%d\n", __func__,
			g_icarInst.authFailRetryPending, g_icarInst.authFailRetryCount,
			g_icarInst.sppConnected);
		pthread_mutex_unlock(&g_icarInst.svcMtx);
		return;
	}
	g_icarInst.authFailRetryCount++;
	g_icarInst.authFailRetryPending = true;
	g_icarInst.authPassed = false;
	g_icarInst.wifiArmed = false;
	pthread_mutex_unlock(&g_icarInst.svcMtx);

	pthread_attr_init(&attr);
	pthread_attr_setstacksize(&attr, CAST_ICAR_THREAD_STACK_SIZE);
	pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
	if (pthread_create(&tid, &attr, CastIcarAuthFailRetryThread, NULL) != 0) {
		pthread_mutex_lock(&g_icarInst.svcMtx);
		g_icarInst.authFailRetryPending = false;
		pthread_mutex_unlock(&g_icarInst.svcMtx);
	}
	pthread_attr_destroy(&attr);
}
#endif

static bool g_isStaAuthorized = false;

static void CastIcarIsStaAuthorizedCallback(const Request *request, const Response *response)
{
	(void)request;
	g_isStaAuthorized = ((int)response->data != 0);
}

static bool CastIcarIsMacAuthorized(const unsigned char mac[6])
{
	HsvcNetMgrHostapIsStaAuthorizedReq req;
	Request request = { 0 };

	memcpy(req.mac, mac, 6);
	request.msgId = HSVC_NETMGR_MSG_HOSTAP_IS_STA_AUTHORIZED;
	request.data = &req;
	request.len = 0;

	g_isStaAuthorized = false;
	SAMGR_SendRequestSync((const Identity *)&g_icarInst.netMgrId, &request, CastIcarIsStaAuthorizedCallback);
	return g_isStaAuthorized;
}

static void *CastIcarHostapUpdateThread(void *arg)
{
	int num = (int)arg;
	#ifdef CONFIG_HSVC_BT_HBT_USB
	int prev_ap;
	bool auth_passed;
	bool playing;
	#endif
	pthread_mutex_lock(&g_icarInst.svcMtx);
	#ifdef CONFIG_HSVC_BT_HBT_USB	
	prev_ap = g_icarInst.apNum;
	auth_passed = g_icarInst.authPassed;
	playing = g_icarInst.isPlaying;
	#endif
	printf("%s(), line:%d: num: %d\n", __func__, __LINE__, num);

	if (num) {
		#ifndef CONFIG_HSVC_BT_HBT_USB
		if (g_icarInst.isBtSvcEnable && (g_icarInst.curIcarMode == ICAR_CONNECT_BT)) {
		#else
		/*
		 * Before AUTH_PASS: only track STA count. Do NOT Stop/Start wireless 
		 * that races IcarControl while iAP2 auth is still running.
		 */
		if (auth_passed && !playing && g_icarInst.isBtSvcEnable
			&& (g_icarInst.curIcarMode == ICAR_CONNECT_BT)
			&& (prev_ap > num)) {
		#endif
		#ifndef CONFIG_HSVC_BT_HBT_USB
			if (g_icarInst.apNum > num) {
				/* Check if the Icar client is still connected */
				bool stillConnected = false;
				if (g_icarInst.sessionStart &&
				    (g_icarInst.clientMac[0] | g_icarInst.clientMac[1] |
				     g_icarInst.clientMac[2] | g_icarInst.clientMac[3] |
				     g_icarInst.clientMac[4] | g_icarInst.clientMac[5]) != 0) {
					stillConnected = CastIcarIsMacAuthorized(g_icarInst.clientMac);
					printf("%s(), line:%d: Icar client MAC %02X:%02X:%02X:%02X:%02X:%02X %s authorized\n",
						__func__, __LINE__,
						g_icarInst.clientMac[0], g_icarInst.clientMac[1],
						g_icarInst.clientMac[2], g_icarInst.clientMac[3],
						g_icarInst.clientMac[4], g_icarInst.clientMac[5],
						stillConnected ? "still" : "NOT");
				}
				if (!stillConnected) {
					printf("%s(), line:%d: Restart icar.\n", __func__, __LINE__);
		#endif
					g_icarInst.isReconnect = false;
					g_icarInst.isAtHomeMenu = false;
					CastIcarStopWirelessService();
					CastIcarStartWirelessService();
		#ifndef CONFIG_HSVC_BT_HBT_USB
				} else {
					printf("%s(), line:%d: Skip restart, Icar phone still connected.\n", __func__, __LINE__);
				}
			}
		#endif
		}
	} else {
	  #ifdef CONFIG_HSVC_BT_HBT_USB
		if (!auth_passed) {
			printf("%s(), line:%d: STA gone before AUTH, skip wireless restart.\n",
				__func__, __LINE__);
		} else if (!g_icarInst.HostapRestart && g_icarInst.isBtSvcEnable
			&& (g_icarInst.curIcarMode != ICAR_CONNECT_WIRED) && !playing) {
		#else
		if (!g_icarInst.HostapRestart && g_icarInst.isBtSvcEnable && (g_icarInst.curIcarMode != ICAR_CONNECT_WIRED)) {
		#endif
			g_icarInst.isReconnect = false;
			g_icarInst.isAtHomeMenu = false;
			CastIcarStopWirelessService();
			if (g_icarInst.sppConnected) {
				usleep(100 * 1000);
				CastIcarStartWirelessService();
			}
		}
	}

	g_icarInst.apNum = num;
	#ifdef CONFIG_HSVC_BT_HBT_USB
	if (num > 0 && prev_ap == 0) {
		g_icarInst.staReadyTick = CastIcarGetTick();
		if (!g_icarInst.authPassed)
			g_icarInst.staBeforeAuth = true;
		/* intentional kick completed; allow normal STA-drop handling again */
		g_icarInst.HostapRestart = false;
	} else if (num == 0) {
		g_icarInst.staReadyTick = 0;
		if (!g_icarInst.HostapRestart) {
			g_icarInst.staBeforeAuth = false;
			g_icarInst.wifiArmed = false;
		}
	}
	#endif
	pthread_mutex_unlock(&g_icarInst.svcMtx);
	#ifdef CONFIG_HSVC_BT_HBT_USB
	if (num > 0)
		CastIcarMaybeArmIcarWifi();
	#endif
	return NULL;
}

static void CastIcarHostapUpdate(int num)
{
	pthread_t tid;
	pthread_attr_t attr;
	pthread_attr_init(&attr);
	pthread_attr_setstacksize(&attr, 0x2000);
	pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
	pthread_create(&tid, &attr, CastIcarHostapUpdateThread, (void *)num);
	pthread_attr_destroy(&attr);
}

static void CastIcarNetmgrNotifyCallback(Consumer *consumer, const Topic *topic, const Request *request)
{
	(void)consumer;
	(void)topic;
	HsvcNetMgrNotifyTopic *notify = (HsvcNetMgrNotifyTopic *)request->data;
	int16 msgType = notify->notifyType;
	hsvc_log(HSVC_LL_NOTICE, "%s() msgType: %d\n", __func__, msgType);

	switch (msgType) {
	case HSVC_NETMGR_NOTIFY_DEVICE_ACTIVATED:
	case HSVC_NETMGR_NOTIFY_WPAS_STARTED:
	case HSVC_NETMGR_NOTIFY_HOSTAP_ENABLE: {
		pthread_mutex_lock(&g_icarInst.svcMtx);
		if (g_icarInst.isBtSvcEnable) {
			CastIcarStartBtService();
		}
		pthread_mutex_unlock(&g_icarInst.svcMtx);
		break;
	}
	case HSVC_NETMGR_NOTIFY_HOSTAP_UPDATE_STA_NUM: {
		CastIcarHostapUpdate(notify->value);
		break;
	}
	default:
		break;
	}
}

static void CastIcarSubscribeNetmgrNotify(bool subscribe)
{
	Topic topic = TOPIC_HSVC_NETMGR_NOTIFY;
	Consumer c1 = { .identity = INVALID_IDENTITY, .Notify = CastIcarNetmgrNotifyCallback };
	if (subscribe)
		SAMGR_SubscribeTopic(&topic, &c1);
	else
		SAMGR_UnsubscribeTopic(&topic, &c1);
}

static void CastIcarWifiConfigurationInfoDetect(const char *buf, int length)
{
	if ((length > 16) && (buf[13] == 0x57) && (buf[14] == 0x03)) {
		printf("ICAR response wifi information.\n");
		CastIcarStartWirelessCheckThread();
#if 0
		if (g_icarInst.apNum > 0) {
			printf("ICAR kick out hostap connect!!!.\n");
			g_icarInst.HostapRestart = true;
			CastIcarKickOutHostap();
		}
#endif
	}
}

static void CastIcardumpHex(char *prefix, unsigned char *buf, int len)
{
	printf("[%s %d]:", prefix, len);
	int i = 0;

	for (i = 0; i < len; i ++) {
		if (0 == i % 32) {
			printf("\n");
		}
		if (i == len) {
			break;
		}
		printf("%.2x ", buf[i]);
	}
	printf("\n");
}

static int CastIcarBtIap2WriteHc(const char *buf, int length)
{
	if (g_icarInst.sppConnected) {
		//CastIcardumpHex("IAP write:", buf, length);
		//CastIcarWifiConfigurationInfoDetect(buf, length);
		HsvcBtSppData *req = malloc(sizeof(*req));
		memset(req, 0, sizeof(*req));
		req->buf = buf;
		req->length = length;
		Request request = { .msgId = HSVC_BT_MSG_SPP_WRITE, .data = (void *)req, .len = sizeof(*req) };
		SAMGR_SendRequestSync((const Identity *)&g_icarInst.btId, &request, NULL);
	}
	return 0;
}

static int CastIcarBtIap2ReadHc(unsigned char *data, unsigned int len)
{
	int ret = 0;
	if (g_icarInst.sppConnected) {
		//CastIcardumpHex("IAP read:", data, len);
		if ((len == 16) && (data[13] == 0x57) && (data[14] == 0x02)) {
			printf("ICAR request wifi information.\n");
			CastIcarStartWirelessCheckThread();
		}

		ret = hccast_icar_bt_feed(data, len);
	}
    return ret;
}

static void CastIcarStartWirelessService(void)
{
	hccast_icar_args_t configs;
	#ifdef CONFIG_HSVC_BT_HBT_USB
	/*
	 * Reboot / early-STA race: phone may still be associated to AP before iAP2
	 * AUTH. IcarControl then Bonjour-connects immediately and can stick on
	 * tcp_connect CLOSED. Kick STA so Control waits until AUTH + rejoin.
	 * Mark staBeforeAuth even if DEAUTH fails - AUTH arm must still re-arm.
	 */
	if (g_icarInst.apNum > 0 && !g_icarInst.authPassed) {
		printf("%s: early STA apNum=%d before AUTH, kick hostap\n",
			__func__, g_icarInst.apNum);
		g_icarInst.HostapRestart = true;
		g_icarInst.staBeforeAuth = true;
		CastIcarKickOutHostap();
		/* Let STA leave before starting Icar/Bonjour (reduce premature Control). */
		usleep(CAST_ICAR_KICK_SETTLE_MS * 1000);
	}
	#endif
	memset(&configs, 0, sizeof(configs));
	snprintf(configs.icar_ssid, sizeof(configs.icar_ssid), "%s", g_icarInst.apSsid);
	snprintf(configs.auth_i2c_dev, sizeof(configs.auth_i2c_dev), "%s", CONFIG_HSVC_NETMGR_ICAR_I2C_DEV);
	snprintf(configs.wifi_ssid, sizeof(configs.wifi_ssid), "%s", g_icarInst.apSsid);
	snprintf(configs.wifi_passwd, sizeof(configs.wifi_passwd), "%s", g_icarInst.apPwd);
	CastIcarInitCPFunc(&configs.cp_func);
	CastIcarSetupAuthInside(&configs);
	memcpy(configs.bt_mac, g_icarInst.btMac, sizeof(g_icarInst.btMac));
	configs.wifi_ch = g_icarInst.apCh;
	configs.width_pixel = g_icarInst.settingWidth;
	configs.height_pixel = g_icarInst.settingHeight;
	configs.max_fps = g_icarInst.settingFps;
	configs.right_hand_drive = g_icarInst.rightHandDrive;
	configs.disable_audio = g_icarInst.disableAudio;
#ifdef BR2_PACKAGE_HSVC_CAST_ICAR_ICON
	configs.oem_icon.oem_icon_visible = 1;
	strncpy(configs.oem_icon.oem_icon_path, BR2_PACKAGE_HSVC_ICAR_ICON_PATH, sizeof(configs.oem_icon.oem_icon_path));
	strncpy(configs.oem_icon.oem_icon_label, BR2_PACKAGE_HSVC_ICAR_ICON_NAME, sizeof(configs.oem_icon.oem_icon_label));
#endif
	strncpy(configs.netif_name, NETIF_NAME_WL, sizeof(configs.netif_name));
	hsvc_log(HSVC_LL_NOTICE, "icar_ssid: %s\nauth_i2c_dev:%s\nwifi_ssid: %s\nwifi_pwd: %s\nwifi_ch: %d\nbt_mac: %.2X:%.2X:%.2X:%.2X:%.2X:%.2X\n",
			configs.icar_ssid, configs.auth_i2c_dev, configs.wifi_ssid, configs.wifi_passwd, configs.wifi_ch,
			configs.bt_mac[0], configs.bt_mac[1], configs.bt_mac[2], configs.bt_mac[3], configs.bt_mac[4], configs.bt_mac[5]);
	hccast_icar_bt_start(&configs, CastIcarBtIap2WriteHc);
}

static void CastIcarStopWirelessService(void)
{
	hccast_icar_bt_stop();
	Topic topic = TOPIC_HSVC_CAST_ICAR_NOTIFY;
	HsvcCastIcarNotifyTopic notify = {0};
	notify.notifyType = HSVC_CAST_ICAR_NOTIFY_WIRELESS_STOPPED;
	SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
}

static void CastIcarStartIapService(void)
{
	hccast_icar_args_t configs;
	memset(&configs, 0, sizeof(configs));
	snprintf(configs.icar_ssid, sizeof(configs.icar_ssid), "%s", g_icarInst.apSsid);
	snprintf(configs.auth_i2c_dev, sizeof(configs.auth_i2c_dev), "%s", CONFIG_HSVC_NETMGR_ICAR_I2C_DEV);
	snprintf(configs.wifi_ssid, sizeof(configs.wifi_ssid), "%s", g_icarInst.apSsid);
	snprintf(configs.wifi_passwd, sizeof(configs.wifi_passwd), "%s", g_icarInst.apPwd);
	configs.wifi_ch = g_icarInst.apCh;
	CastIcarInitCPFunc(&configs.cp_func);
	CastIcarSetupAuthInside(&configs);
	memcpy(configs.bt_mac, g_icarInst.btMac, sizeof(g_icarInst.btMac));
	hccast_icar_iap_start(&configs, CastIcarBtIap2WriteHc);
}

static void CastIcarStopIapService(void)
{
	hccast_icar_iap_stop();
}

static int CastIcarInstallSppRxCb(void)
{
	HsvcBtSetSppRxCbReq *cbReq = (HsvcBtSetSppRxCbReq *)malloc(sizeof(HsvcBtSetSppRxCbReq));
	if (cbReq == NULL) {
		return -1;
	}

	cbReq->sppRxPacket = CastIcarBtIap2ReadHc;
	Request request = {
		.msgId = HSVC_BT_MSG_SET_SPP_RX_CB,
		.data = (void *)cbReq,
		.len = sizeof(HsvcBtSetSppRxCbReq)
	};

	return SAMGR_SendRequestSync((const Identity *)&g_icarInst.btId, &request, NULL);
}

static void *CastIcarWirelessServiceThread(void *arg)
{
	(void)arg;
	printf("%s Runninng.\n", __func__);
	if (CastIcarSceneSwitch() == 0) {
		if ((g_icarInst.curIcarMode == ICAR_CONNECT_IDLE) && g_icarInst.isBtValid) {
			if (CastIcarInstallSppRxCb() == EC_SUCCESS) {
				CastIcarStartWirelessService();
			}
		}
	}

	pthread_mutex_lock(&g_icarInst.instMtx);
	g_icarInst.wlStartTid = 0;
	pthread_mutex_unlock(&g_icarInst.instMtx);
	printf("%s Done.\n", __func__);
	return NULL;
}

static int CastIcarStartWirelessServiceThread(void)
{
	pthread_attr_t attr;
	pthread_attr_init(&attr);
	pthread_attr_setstacksize(&attr, CAST_ICAR_THREAD_STACK_SIZE);
	pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
	pthread_create(&g_icarInst.wlStartTid, &attr, CastIcarWirelessServiceThread, NULL);
	pthread_attr_destroy(&attr);
	return 0;
}

static void CastIcarTryStartWirelessService(void)
{
	pthread_mutex_lock(&g_icarInst.instMtx);
	if ((g_icarInst.curIcarMode == ICAR_CONNECT_IDLE)
		&& g_icarInst.isBtValid
		&& g_icarInst.sppConnected
		&& g_icarInst.WifiReady) {
		if (g_icarInst.wlStartTid > 0) {
			printf("%s(), line:%d. Warn.\n", __func__, __LINE__);
		} else {
			CastIcarStartWirelessServiceThread();
		}
	} else {
		printf("%s() State: %d %d %d.\n", __func__, g_icarInst.isBtValid, g_icarInst.sppConnected, g_icarInst.WifiReady);
	}
	pthread_mutex_unlock(&g_icarInst.instMtx);
}

static void *CastIcarWirelessCheckThread(void *arg)
{
	(void)arg;
	printf("%s Running.\n", __func__);
	#ifdef CONFIG_HSVC_BT_HBT_USB
		unsigned int startTick = CastIcarGetTick();
	unsigned int nowTick;
	bool did_restart = false;

	while (1) {
		if (!g_icarInst.sppConnected || !g_icarInst.isBtSvcEnable || g_icarInst.isPlaying) {
			printf("%s: exit spp=%d svc=%d play=%d\n", __func__,
				g_icarInst.sppConnected ? 1 : 0,
				g_icarInst.isBtSvcEnable ? 1 : 0,
				g_icarInst.isPlaying ? 1 : 0);
			break;
		}

		nowTick = CastIcarGetTick();

		/* AUTH passed + STA up: wait for mirror; one restart if stuck. */
		if (g_icarInst.authPassed && g_icarInst.apNum > 0) {
			unsigned int base = g_icarInst.authPassTick ? g_icarInst.authPassTick : startTick;
			if ((nowTick - base) >= CAST_ICAR_MIRROR_WAIT_AFTER_AUTH_MS) {
				pthread_mutex_lock(&g_icarInst.svcMtx);
				if (g_icarInst.isBtSvcEnable && !g_icarInst.isPlaying
					&& g_icarInst.sppConnected) {
					printf("%s(), line:%d: Restart icar after AUTH+STA no mirror %u.\n",
						__func__, __LINE__, nowTick - base);
					CastIcarStopWirelessService();
					CastIcarStartWirelessService();
					did_restart = true;
				}
				pthread_mutex_unlock(&g_icarInst.svcMtx);
				break;
			}
		} else if (g_icarInst.authPassed && !g_icarInst.apNum) {
			/* AUTH ok, waiting rejoin after kick - give STA more time. */
			unsigned int base = g_icarInst.authPassTick ? g_icarInst.authPassTick : startTick;
			if ((nowTick - base) >= CAST_ICAR_STA_WAIT_AFTER_AUTH_MS) {
				pthread_mutex_lock(&g_icarInst.svcMtx);
				if (g_icarInst.isBtSvcEnable && !g_icarInst.isPlaying
					&& g_icarInst.sppConnected) {
					printf("%s(), line:%d: Restart icar after AUTH no STA %u.\n",
						__func__, __LINE__, nowTick - base);
					g_icarInst.staBeforeAuth = true;
					CastIcarStopWirelessService();
					CastIcarStartWirelessService();
					did_restart = true;
				}
				pthread_mutex_unlock(&g_icarInst.svcMtx);
				break;
			}
		} else if (!g_icarInst.apNum) {
			/* No STA yet: legacy 10s timeout restart. */
			if ((nowTick - startTick) >= 10 * 1000) {
				pthread_mutex_lock(&g_icarInst.svcMtx);
				if (g_icarInst.isBtSvcEnable) {
					printf("%s(), line:%d: Restart icar %d.\n",
						__func__, __LINE__, nowTick - startTick);
					CastIcarStopWirelessService();
					CastIcarStartWirelessService();
					did_restart = true;
				}
				pthread_mutex_unlock(&g_icarInst.svcMtx);
				break;
			}
		}
		/* STA present but AUTH not yet: wait, do not exit early. */

		usleep(200 * 1000);
	}

	(void)did_restart;
	#else
	int retryCount = 0;
	const int maxRetry = 5;
	unsigned int startTick, nowTick;

	startTick = CastIcarGetTick();

	while (retryCount < maxRetry) {
		/* sessionStart already true, no need to retry */
		if (g_icarInst.sessionStart)
			break;

		bool timeout = false;

		/* Wait up to 10 seconds for sessionStart to become true */
		while (1) {
			if (!g_icarInst.sppConnected || !g_icarInst.isBtSvcEnable)
				goto exit_thread;

			if (g_icarInst.sessionStart) {
				printf("%s: sessionStart became true.\n", __func__);
				goto exit_thread;
			}

			nowTick = CastIcarGetTick();
			if ((nowTick - startTick) >= 15 * 1000) {
				timeout = true;
				break;
			}

			usleep(200 * 1000);
		}

		/* Timeout: sessionStart still false after 10s, restart wireless service */
		if (timeout) {
			retryCount++;
			pthread_mutex_lock(&g_icarInst.svcMtx);
			if (g_icarInst.isBtSvcEnable) {
				printf("%s(), line:%d: Restart iap %d, retry %d/%d.\n",
					__func__, __LINE__, nowTick - startTick, retryCount, maxRetry);
				CastIcarStopIapService();
				usleep(100 * 1000);
				CastIcarStartIapService();
				startTick = CastIcarGetTick();
			}
			pthread_mutex_unlock(&g_icarInst.svcMtx);
		}
	}

	if (retryCount >= maxRetry && !g_icarInst.sessionStart)
		printf("%s: Max retries (%d) reached, sessionStart still false, exiting.\n", __func__, maxRetry);

exit_thread:
	#endif
	g_icarInst.checkTid = 0;
	printf("%s Done.\n", __func__);
	return NULL;
}

static int CastIcarStartWirelessCheckThread(void)
{
	if (g_icarInst.retryed || (g_icarInst.checkTid > 0) || (g_icarInst.curIcarMode != ICAR_CONNECT_IDLE)) {
		printf("%s warn:%d %p %d\n", __func__, g_icarInst.retryed, g_icarInst.checkTid, g_icarInst.curIcarMode);
		return -1;
	}

	g_icarInst.retryed = true;
	pthread_attr_t attr;
	pthread_attr_init(&attr);
	pthread_attr_setstacksize(&attr, CAST_ICAR_THREAD_STACK_SIZE);
	pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
	pthread_create(&g_icarInst.checkTid, &attr, CastIcarWirelessCheckThread, NULL);
	pthread_attr_destroy(&attr);
	return 0;
}

static void CastIcarBtNotifyCallback(Consumer *consumer, const Topic *topic, const Request *request)
{
	(void)consumer;
	(void)topic;
	HsvcBtNotifyTopic *notify = (HsvcBtNotifyTopic *)request->data;
	int16 msgType = notify->notifyType;
	hsvc_log(HSVC_LL_NOTICE, "%s() msgType: %d\n", __func__, msgType);

	switch (msgType) {
	case HSVC_BT_NOTIFY_DEV_STATUS_ACTIVE: {
		HsvcBtGetInfoResp *info = &notify->info;
		memcpy(g_icarInst.btMac, info->mac, sizeof(g_icarInst.btMac));
		break;
	}

	case HSVC_BT_NOTIFY_SPP_CONNECTED: {
		#ifdef CONFIG_HSVC_BT_HBT_USB
		char got_hex[33];
		int i;
		bool is_iap2;

		for (i = 0; i < 16; i++) {
			snprintf(got_hex + i * 2, 3, "%02X",
				(i < (int)notify->sppUuid.length) ?
					(unsigned char)notify->sppUuid.uuid[i] : 0);
		}
		#endif
		pthread_mutex_lock(&g_icarInst.instMtx);
		#ifdef CONFIG_HSVC_BT_HBT_USB
		if (!CastIcarSppUuidMatch(notify->sppUuid.uuid, (int)notify->sppUuid.length)) {
			pthread_mutex_unlock(&g_icarInst.instMtx);
			hsvc_log(HSVC_LL_NOTICE,
				"[ICAR] SPP UUID mismatch len=%d got=%s (need iCar/EC88 or iAP2)\n",
				notify->sppUuid.length, got_hex);
			return;
		}
		is_iap2 = (memcmp(g_iap2Uuid, notify->sppUuid.uuid, sizeof(g_iap2Uuid)) == 0);
		#else
		if (memcmp(g_icarUuid, notify->sppUuid.uuid, sizeof(g_icarUuid)) != 0) {
			pthread_mutex_unlock(&g_icarInst.instMtx);
			return;
		}
		#endif
		g_icarInst.sppConnected = true;
		g_icarInst.HostapRestart = false;
		hsvc_log(HSVC_LL_NOTICE, "%s() mode: %d %d\n", __func__, g_icarInst.curIcarMode, g_icarInst.isPlaying);
		if ((g_icarInst.curIcarMode == ICAR_CONNECT_BT)/* || g_icarInst.isPlaying*/) {
			CastIcarDiconnectBt();
			pthread_mutex_unlock(&g_icarInst.instMtx);
			return;
		}

		pthread_mutex_unlock(&g_icarInst.instMtx);

		CastIcarTryStartWirelessService();
		break;
	}

	case HSVC_BT_NOTIFY_SPP_DISCONNECT:
		pthread_mutex_lock(&g_icarInst.instMtx);
		if (g_icarInst.curIcarMode == ICAR_CONNECT_BT && !g_icarInst.isPlaying) {
			g_icarInst.curIcarMode = ICAR_CONNECT_IDLE;
		}
		g_icarInst.sppConnected = false;
		g_icarInst.HostapRestart = false;
		g_icarInst.retryed = false;
		#ifdef CONFIG_HSVC_BT_HBT_USB
		CastIcarResetAuthWifiGate();
		#endif
		pthread_mutex_unlock(&g_icarInst.instMtx);
		break;

	default:
		break;
	}
}

static void CastIcarSubscribeBtNotify(bool subscribe)
{
	Topic topic = TOPIC_HSVC_BT_NOTIFY;
	Consumer c1 = { .identity = INVALID_IDENTITY, .Notify = CastIcarBtNotifyCallback };
	if (subscribe)
		SAMGR_SubscribeTopic(&topic, &c1);
	else
		SAMGR_UnsubscribeTopic(&topic, &c1);
}

static void CastIcarSendSceneStopPlayingMsg(void)
{
	if (g_icarInst.sceneId.serviceId != INVALID_SESSION_ID) {
		for (int i = 0; i < HSVC_CAST_SCENE_MAX; i++) {
			if (g_icarInst.sceneType[i]) {
				g_icarInst.sceneType[i] = 0;
				Request request = {0};
				request.msgId = HSVC_CAST_SCENE_STATE_ICAR_PLAY_STOPPED;
				request.data = (void *)i;
				SAMGR_SendRequest((const Identity *)&g_icarInst.sceneId, &request, NULL);
			}
		}
	}
}

static void *CastIcarSceneStopServiceThread(void *arg)
{
	(void)arg;

	pthread_mutex_lock(&g_icarInst.svcMtx);
	if (g_icarInst.isBtSvcEnable) {
		hccast_icar_bt_stop();
		g_icarInst.isBtValid = false;
	}

	if (g_icarInst.isUmSvcEnable) {
		hccast_icar_usb_stop();
	}
	pthread_mutex_unlock(&g_icarInst.svcMtx);

	pthread_mutex_lock(&g_icarInst.instMtx);
	g_icarInst.sceneTid = 0;
	CastIcarSendSceneStopPlayingMsg();
	pthread_mutex_unlock(&g_icarInst.instMtx);
	return NULL;
}

static int CastIcarSceneStopService(void)
{
	if (g_icarInst.sceneTid > 0) {
		printf("%s(), line:%d. Warn.\n", __func__, __LINE__);
		return 0;
	}

	pthread_attr_t attr;
	pthread_attr_init(&attr);
	pthread_attr_setstacksize(&attr, CAST_ICAR_THREAD_STACK_SIZE);
	pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
	pthread_create(&g_icarInst.sceneTid, &attr, CastIcarSceneStopServiceThread, NULL);
	pthread_attr_destroy(&attr);
	return 0;
}

static void CastIcarSceneNotifyCallback(Consumer *consumer, const Topic *topic, const Request *request)
{
	HsvcCastSceneNotifyTopic *notify = (HsvcCastSceneNotifyTopic *)request->data;
	(void)consumer;
	(void)topic;

	if (g_icarInst.sceneId.serviceId == INVALID_INDEX)
		return;

	switch (notify->notifyType) {
	case HSVC_CAST_SCENE_SWITCHING: {
		if (notify->sceneType != HSVC_CAST_SCENE_ICAR) {
			pthread_mutex_lock(&g_icarInst.instMtx);
			printf("%s(), line:%d. Switching type: %d\n", __func__, __LINE__, notify->sceneType);
			if (g_icarInst.Switching) {
				printf("%s(), line:%d. Switching not stop playing.\n", __func__, __LINE__);
			} else {
				g_icarInst.sceneType[notify->sceneType] = 1;
				CastIcarSceneStopService();
			}
			pthread_mutex_unlock(&g_icarInst.instMtx);
		}
		break;
	}

	case HSVC_CAST_SCENE_SWITCH_DONE: {
		if (notify->sceneType == HSVC_CAST_SCENE_ICAR) {
			printf("%s(), line:%d. Icar switch done.\n", __func__, __LINE__);
			CastIcarWakeUpSceneWait();
		}
		break;
	}

	case HSVC_CAST_SCENE_SWITCH_FAIL: {
		if (notify->sceneType == HSVC_CAST_SCENE_ICAR) {
			printf("%s(), line:%d. Icar switch fail.\n", __func__, __LINE__);
			g_icarInst.SwitchFail = true;
			CastIcarWakeUpSceneWait();
		}
		break;
	}

	default:
		break;
	}
}

static int CastIcarSceneSwitch(void)
{
	Request request = {0};

	if (g_icarInst.sceneId.serviceId != INVALID_SESSION_ID) {
		pthread_mutex_lock(&g_icarInst.instMtx);
		if (g_icarInst.PlayStopping) {
			pthread_mutex_unlock(&g_icarInst.instMtx);
			return -1;
		}

		g_icarInst.isPlaying = true;
		g_icarInst.Switching = true;
		request.msgId = HSVC_CAST_SCENE_SWITCH_TO_ICAR;
		SAMGR_SendRequest((const Identity *)&g_icarInst.sceneId, &request, NULL);
		pthread_mutex_unlock(&g_icarInst.instMtx);
		CastIcarSemInit();
		CastIcarWaitSceneReady();

		g_icarInst.Switching = false;
		if (g_icarInst.SwitchFail) {
			printf("[%s] Not need switch.\n", __func__);
			g_icarInst.SwitchFail = false;
			g_icarInst.isPlaying = false;
			return -1;
		}
		#ifdef CONFIG_HSVC_BT_HBT_USB
		g_icarInst.isPlaying = false;
		#endif
	}

	return 0;
}

static void CastIcarInitSceneSwitch(void)
{
	static int sceneSwitchInited = 0;
	Request request = {0};
	Topic topic = TOPIC_HSVC_CAST_SCENE_NOTIFY;

	if (sceneSwitchInited)
		return;

	g_icarInst.sceneId = SAMGR_GetIdentity(HSVC_CAST_SCENE_SERVICE, NULL);
	if (g_icarInst.sceneId.serviceId != INVALID_SESSION_ID) {
		request.msgId = HSVC_CAST_SCENE_REGISTER_SVC;
		request.data = (void *)HSVC_CAST_SCENE_ICAR;
		SAMGR_SendRequest((const Identity *)&g_icarInst.sceneId, &request, NULL);
	}

	sceneSwitchInited = 1;
}

static void CastIcarAirNotifyCallback(Consumer *consumer, const Topic *topic, const Request *request)
{
	HsvcCastAirNotifyTopic *notify = (HsvcCastAirNotifyTopic *)request->data;
	(void)consumer;
	(void)topic;

	switch (notify->notifyType) {
	case HSVC_CAST_AIR_NOTIFY_MIRROR_PREPARE_STOP: {
		CastIcarRestartService();
		break;
	}

	default:
		break;
	}
}

static void CastIcarUmNotifyCallback(Consumer *consumer, const Topic *topic, const Request *request)
{
	HsvcCastUmNotifyTopic *notify = (HsvcCastUmNotifyTopic *)request->data;
	(void)consumer;
	(void)topic;

	switch (notify->notifyType) {
	case HSVC_CAST_UM_NOTIFY_AUM_DISCONNECTED:
	case HSVC_CAST_UM_NOTIFY_IUM_DISCONNECTED: {
		CastIcarRestartService();
		break;
	}

	default:
		break;
	}
}

static void CastIcarSubscribeSvrNotifys()
{
	static int Inited = 0;

	if (Inited)
		return;

	Topic topic = TOPIC_HSVC_CAST_UM_NOTIFY;
	Consumer c1 = { .identity = INVALID_IDENTITY, .Notify = CastIcarUmNotifyCallback };
	SAMGR_SubscribeTopic(&topic, &c1);
	g_icarInst.umId = SAMGR_GetIdentity(HSVC_CAST_UM_SERVICE, NULL);

	topic = TOPIC_HSVC_CAST_AIR_NOTIFY;
	Consumer c2 = { .identity = INVALID_IDENTITY, .Notify = CastIcarAirNotifyCallback };
	SAMGR_SubscribeTopic(&topic, &c2);
	g_icarInst.airId = SAMGR_GetIdentity(HSVC_CAST_AIR_SERVICE, NULL);

	topic = TOPIC_HSVC_CAST_SCENE_NOTIFY;
	Consumer c3 = { .identity = INVALID_IDENTITY, .Notify = CastIcarSceneNotifyCallback };
	SAMGR_SubscribeTopic(&topic, &c3);
	g_icarInst.sceneId = SAMGR_GetIdentity(HSVC_CAST_SCENE_SERVICE, NULL);

	topic = TOPIC_HSVC_PROPERTY_NOTIFY;
	Consumer c4 = { .identity = INVALID_IDENTITY, .Notify = CastIcarPropertyNotifyCallback };
	SAMGR_SubscribeTopic(&topic, &c4);

	Inited = true;
}

static void CastIcarSetDisMode(int rotate, int width, int height)
{
	int mirrorFullScreen = g_icarInst.icarProperty.mirrorFullScreen;
	int disScaleActiveType;
	int disMode;

	if (rotate == HSVC_PROPERTY_CAST_MIRROR_ROTATE_0) {
		if (height > width)
			disMode = DIS_PILLBOX;
		else
			disMode = DIS_NORMAL_SCALE;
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

	if (disMode != g_icarInst.icarDisMode) {
		g_icarInst.icarDisMode = disMode;
		CastIcarSetAspectMode(DIS_TV_16_9, disMode, disScaleActiveType);
	}
}

static int CastIcarGetRotateInfo(hccast_icar_event_args_u *arg)
{
	rotate_type_e finalRotateAngle = ROTATE_TYPE_0;
	HsvcPropertyCastMirrorRotate setingAngle = g_icarInst.icarProperty.mirrorRotate;
	int mirrorAutoScreen = g_icarInst.icarProperty.mirrorAutoRotate;
	int sysFlipRotate = g_icarInst.icarProperty.flipParam.disRotateMode;
	int sysFlipMirror = g_icarInst.icarProperty.flipParam.horizontalMirror;
	int width;
	int height;

	if (!arg) {
		return -1;
	}

	if (!arg->rotation.video_src_w || !arg->rotation.video_src_h) {
		width = g_icarInst.effectWidth;
		height = g_icarInst.effectHeight;
	} else {
		width = arg->rotation.video_src_w;
		height = arg->rotation.video_src_h;
	}

	if (setingAngle == HSVC_PROPERTY_CAST_MIRROR_ROTATE_90 || setingAngle == HSVC_PROPERTY_CAST_MIRROR_ROTATE_270) {
		if ((width >= height) && mirrorAutoScreen)
			setingAngle = HSVC_PROPERTY_CAST_MIRROR_ROTATE_0;
	}

	CastIcarSetDisMode(setingAngle, width, height);
	finalRotateAngle = (sysFlipRotate + CastIcarConvertSetingRotateTypeToDrv(setingAngle)) % 4;

	arg->rotation.rotate_angle = CastIcarConvertDrvRotateTypeToIcar(finalRotateAngle);
	arg->rotation.flip_mode = CastIcarConvertDrvFlipTypeToIcar(sysFlipMirror);

	Request request = {0};
	HsvcCastHidSetVideoInfoReq *req = {0};
	req = (HsvcCastHidSetVideoInfoReq *)calloc(1, sizeof(*req));
	if (!req)
		return 0;

	req->width = width;
	req->height = height;
	req->castType = HCCAST_HID_SERV_ICAR;
	req->rotate = finalRotateAngle;
	req->flip = sysFlipMirror;
	req->fullScreen = 1;

	if (!memcmp(req, &g_icarInst.lastIcarVideoInfo, sizeof(HsvcCastHidSetVideoInfoReq))) {
		free(req);
		return 0;
	}
	memcpy(&g_icarInst.lastIcarVideoInfo, req, sizeof(HsvcCastHidSetVideoInfoReq));

	request.msgId = HSVC_CAST_HID_MSG_SET_VIDEO_INFO;
	request.data = (void *)req;
	request.len = sizeof(*req);
	SAMGR_SendRequestSync((const Identity*)&g_icarInst.castHidId, &request, NULL);

	return 0;
}

int CastIcarEvtCallback(hccast_icar_event_e evt, hccast_icar_event_args_u *arg)
{
	Topic topic = TOPIC_HSVC_CAST_ICAR_NOTIFY;
	HsvcCastIcarNotifyTopic notify = {0};
	int ret = 0;

	switch (evt)
	{
		case HCCAST_ICAR_EVT_MIRROR_START:
			hsvc_log(HSVC_LL_NOTICE, "HCCAST_ICAR_EVT_MIRROR_START\n");

			g_icarInst.sessionStart = true;
			if (arg) {
				memcpy(g_icarInst.clientMac, arg->client_mac.mac, 6);
				hsvc_log(HSVC_LL_NOTICE, "Icar client WiFi MAC: %02X:%02X:%02X:%02X:%02X:%02X\n",
					g_icarInst.clientMac[0], g_icarInst.clientMac[1],
					g_icarInst.clientMac[2], g_icarInst.clientMac[3],
					g_icarInst.clientMac[4], g_icarInst.clientMac[5]);
			}

			if (!g_icarInst.isReconnect || !g_icarInst.isAtHomeMenu) {
				notify.notifyType = HSVC_CAST_ICAR_NOTIFY_MIRROR_START;
				SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
				CastIcarWaitPlayStartReady();
			} else {
				if (g_icarInst.isReconnect && g_icarInst.isAtHomeMenu) {
					notify.notifyType = HSVC_CAST_ICAR_NOTIFY_RECONNECT_DONE;
					SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
					if (g_icarInst.disableAudio) {
						g_icarInst.autoPlayMusic = true;
					}
				}
			}

			pthread_mutex_lock(&g_icarInst.instMtx);
			g_icarInst.icarDisMode = -1;
			g_icarInst.isPlaying = true;
			g_icarInst.isReconnect = false;
			g_icarInst.HostapRestart = false;
			#ifdef CONFIG_HSVC_BT_HBT_USB
			g_icarInst.authPassed = true;
			g_icarInst.wifiArmed = true;
			g_icarInst.authFailRetryCount = 0;
			#endif
			g_icarInst.effectWidth = g_icarInst.settingWidth;
			g_icarInst.effectHeight = g_icarInst.settingHeight;
			g_icarInst.effectRightHandDrive = g_icarInst.rightHandDrive;
			if (g_icarInst.usbConnected) {
				if (g_icarInst.curIcarMode == ICAR_CONNECT_IDLE)
					g_icarInst.curIcarMode = ICAR_CONNECT_WIRED;
			} else {
				if (g_icarInst.curIcarMode == ICAR_CONNECT_IDLE)
					g_icarInst.curIcarMode = ICAR_CONNECT_BT;
			}

			pthread_mutex_unlock(&g_icarInst.instMtx);
			CastIcarGetSystemFlipInfo();
			CastIcarGetDisplayZoomInfo();
			CastIcarStartHidService();
			break;
		case HCCAST_ICAR_EVT_MIRROR_STOP:
			hsvc_log(HSVC_LL_NOTICE, "HCCAST_ICAR_EVT_MIRROR_STOP\n");
			g_icarInst.sessionStart = false;
			memset(g_icarInst.clientMac, 0, sizeof(g_icarInst.clientMac));
			CastIcarStopHidService();
			pthread_mutex_lock(&g_icarInst.instMtx);
			if (g_icarInst.curIcarMode == ICAR_CONNECT_BT) {
				if (!g_icarInst.isReconnect)
					CastIcarReconnectBt();
				g_icarInst.curIcarMode = ICAR_CONNECT_IDLE;
			}
			//g_icarInst.isPlaying = false;
			#ifdef CONFIG_HSVC_BT_HBT_USB
			CastIcarResetAuthWifiGate();
			#endif
			pthread_mutex_unlock(&g_icarInst.instMtx);

			if (!g_icarInst.isReconnect || !g_icarInst.isAtHomeMenu) {
				g_icarInst.isAtHomeMenu = false;
				notify.notifyType = HSVC_CAST_ICAR_NOTIFY_MIRROR_STOP;
				SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
				if (g_icarInst.isPlaying)
					CastIcarWaitPlayEndReady();
			}
			g_icarInst.isPlaying = false;
			g_icarInst.autoPlayMusic = false;
			break;
		case HCCAST_ICAR_EVT_AUTH_PASS:
			hsvc_log(HSVC_LL_NOTICE, "HCCAST_ICAR_EVT_AUTH_PASS\n");
			#ifdef CONFIG_HSVC_BT_HBT_USB
			pthread_mutex_lock(&g_icarInst.instMtx);
			g_icarInst.authPassed = true;
			g_icarInst.authPassTick = CastIcarGetTick();
			g_icarInst.authFailRetryCount = 0;
			g_icarInst.retryed = false; /* allow mirror-wait check after AUTH */
			/*
			 * Early-STA / kick: keep or set staBeforeAuth so arm thread waits
			 * for rejoin and Stop/Start-resets IcarControl (even if apNum==0
			 * right now because kick succeeded).
			 */
			if (g_icarInst.apNum > 0 || g_icarInst.HostapRestart
				|| g_icarInst.staBeforeAuth)
				g_icarInst.staBeforeAuth = true;
			printf("%s: AUTH_PASS ap=%d early_sta=%d hostap_restart=%d play=%d\n",
				__func__, g_icarInst.apNum,
				g_icarInst.staBeforeAuth ? 1 : 0,
				g_icarInst.HostapRestart ? 1 : 0,
				g_icarInst.isPlaying ? 1 : 0);
			pthread_mutex_unlock(&g_icarInst.instMtx);
			#endif
			notify.notifyType = HSVC_CAST_ICAR_NOTIFY_AUTH_PASS;
			SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
			break;
		case HCCAST_ICAR_EVT_AUTH_FAIL:
			hsvc_log(HSVC_LL_NOTICE, "HCCAST_ICAR_EVT_AUTH_FAIL\n");
			pthread_mutex_lock(&g_icarInst.instMtx);
			g_icarInst.curIcarMode = ICAR_CONNECT_IDLE;
			#ifdef CONFIG_HSVC_BT_HBT_USB
			g_icarInst.authPassed = false;
			g_icarInst.wifiArmed = false;
			#endif
			pthread_mutex_unlock(&g_icarInst.instMtx);
			notify.notifyType = HSVC_CAST_ICAR_NOTIFY_AUTH_FAIL;
			SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
			#ifdef CONFIG_HSVC_BT_HBT_USB
			CastIcarScheduleAuthFailRetry();
			#endif
			break;
		case HCCAST_ICAR_EVT_IDENT_FAIL:
			hsvc_log(HSVC_LL_NOTICE, "HCCAST_ICAR_EVT_IDENT_FAIL\n");
			pthread_mutex_lock(&g_icarInst.instMtx);
			g_icarInst.curIcarMode = ICAR_CONNECT_IDLE;
			pthread_mutex_unlock(&g_icarInst.instMtx);
			notify.notifyType = HSVC_CAST_ICAR_NOTIFY_IDENT_FAIL;
			SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
			break;
		case HCCAST_ICAR_EVT_KEYCHAIN_READ:
			hsvc_log(HSVC_LL_NOTICE, "HCCAST_ICAR_EVT_KEYCHAIN_READ\n");
			if (g_icarInst.icarProperty.pairParam.pairDataLen > 0) {
				arg->keychain.len = g_icarInst.icarProperty.pairParam.pairDataLen;
				arg->keychain.data = g_icarInst.icarProperty.pairParam.pairData;
			}
			break;
		case HCCAST_ICAR_EVT_KEYCHAIN_WRITE: {
			hsvc_log(HSVC_LL_NOTICE, "HCCAST_ICAR_EVT_KEYCHAIN_WRITE\n");

			int len;
			if (arg->keychain.len <= sizeof(g_icarInst.icarProperty.pairParam.pairData)) {
				g_icarInst.icarProperty.pairParam.pairDataLen = arg->keychain.len;
				memcpy(g_icarInst.icarProperty.pairParam.pairData, arg->keychain.data, arg->keychain.len);
				len = sizeof(HsvcPropertyPutReq) + sizeof(g_icarInst.icarProperty.pairParam);
				HsvcPropertyPutReq *req = (HsvcPropertyPutReq *)calloc(1, len);

				strncpy(req->name, PROP_ICAR_PAIR_PARAM, HSVC_PROPERTY_MAX_NAME_LEN);
				req->nameLen = strlen(PROP_ICAR_PAIR_PARAM);
				memcpy(req->value, &g_icarInst.icarProperty.pairParam, sizeof(g_icarInst.icarProperty.pairParam));
				req->valueLen = sizeof(g_icarInst.icarProperty.pairParam);

				Request request = { 0 };
				request.msgId = HSVC_PROPERTY_MSG_PUT;
				request.data = (void *)req;
				request.len = len;
				SAMGR_SendRequest((const Identity*)&g_icarInst.propId, &request, NULL);

				request.msgId = HSVC_PROPERTY_MSG_SAVE;
				request.data = NULL;
				request.len = 0;
				SAMGR_SendRequest((const Identity *)&g_icarInst.propId, &request, NULL);
			}

			break;
		}

		case HCCAST_ICAR_EVT_GET_ROTATION_INFO:
			CastIcarGetRotateInfo((hccast_icar_event_args_u *)arg);
			break;
		case HCCAST_ICAR_EVT_USB_DEVICE_ADD:
			hsvc_log(HSVC_LL_NOTICE, "HCCAST_ICAR_EVT_USB_DEVICE_ADD\n");
			if (CastIcarSceneSwitch() < 0)
			    return -1;
			pthread_mutex_lock(&g_icarInst.instMtx);
			g_icarInst.curIcarMode = ICAR_CONNECT_WIRED;
			g_icarInst.usbConnected = true;
			notify.notifyType = HSVC_CAST_ICAR_NOTIFY_USB_DEVICE_ADD;
			SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
			pthread_mutex_unlock(&g_icarInst.instMtx);
			break;
		case HCCAST_ICAR_EVT_USB_DEVICE_REMOVE:
			hsvc_log(HSVC_LL_NOTICE, "HCCAST_ICAR_EVT_USB_DEVICE_REMOVE\n");
			pthread_mutex_lock(&g_icarInst.instMtx);
			if (g_icarInst.curIcarMode == ICAR_CONNECT_WIRED) {
				g_icarInst.curIcarMode = ICAR_CONNECT_IDLE;
				g_icarInst.isReconnect = false;
				g_icarInst.isAtHomeMenu = false;
				if (g_icarInst.isBtSvcEnable)
					CastIcarReconnectBt();
			}

			g_icarInst.usbConnected = false;
			notify.notifyType = HSVC_CAST_ICAR_NOTIFY_USB_DEVICE_REMOVE;
			SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
			pthread_mutex_unlock(&g_icarInst.instMtx);
			break;
		case HCCAST_ICAR_EVT_INVALID_CERT_WIRED:
			g_icarInst.isWiredDemo = true;
			printf("%s(), line:%d. HCCAST_ICAR_EVT_INVALID_CERT_WIRED\n", __func__, __LINE__);
			notify.notifyType = HSVC_CAST_ICAR_NOTIFY_INVALID_CERT_WIRED;
			SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
			break;
		case HCCAST_ICAR_EVT_INVALID_CERT_WIRELESS:
			g_icarInst.isWirelessDemo = true;
			printf("%s(), line:%d. HCCAST_ICAR_EVT_INVALID_CERT_WIRELESS\n", __func__, __LINE__);
			notify.notifyType = HSVC_CAST_ICAR_NOTIFY_INVALID_CERT_WIRELESS;
			SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
			break;
		case HCCAST_ICAR_EVT_BACK_TO_HOME_MENU:
			notify.notifyType = HSVC_CAST_ICAR_NOTIFY_BACK_TO_HOME_MENU;
			SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
			break;
		case HCCAST_ICAR_EVT_PLAY_MODE_STATE_CHANGED:
			if ((g_icarInst.playModeState.screen != arg->play_mode_state.screen)
				&& (arg->play_mode_state.screen == HCCAST_ICAR_PLAY_OWNERSHIP_PHONE)) {
				notify.notifyType = HSVC_CAST_ICAR_NOTIFY_OWNERSHIP_PHONE;
				SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
			}

			if (g_icarInst.playModeState.phone_call != arg->play_mode_state.phone_call) {
				if (arg->play_mode_state.phone_call == HCCAST_ICAR_PLAY_OWNERSHIP_PHONE) {
					printf("Icar phone start.\n");
					notify.notifyType = HSVC_CAST_ICAR_NOTIFY_PHONE_CALL;
					SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
				} else if ((arg->play_mode_state.phone_call == HCCAST_ICAR_PLAY_OWNERSHIP_NA)
					|| (arg->play_mode_state.phone_call == HCCAST_ICAR_PLAY_OWNERSHIP_CAR)) {
					printf("Icar phone stop.\n");
					notify.notifyType = HSVC_CAST_ICAR_NOTIFY_PHONE_CALL_STOP;
					SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
				}
			}

			if (g_icarInst.autoPlayMusic) {
				g_icarInst.autoPlayMusic = false;
				hccast_icar_hid_media_button_send(1, HCCAST_ICAR_HID_MEDIA_PLAY);
				hccast_icar_hid_media_button_send(0, HCCAST_ICAR_HID_MEDIA_PLAY);
			}

			memcpy(&g_icarInst.playModeState, &arg->play_mode_state, sizeof(g_icarInst.playModeState));
			break;
		case HCCAST_ICAR_EVT_DISABLE_BLUETOOTH:
			CastIcarDiconnectBt();
			if (g_icarInst.curIcarMode == ICAR_CONNECT_BT)
				hccast_icar_iap_stop();
			break;
		case HCCAST_ICAR_EVT_TIME_UPDATE:
			hsvc_log(HSVC_LL_NOTICE, "HCCAST_ICAR_EVT_TIME_UPDATE\n");
			//unsigned long long unixTime = arg->time_info.utc_time + arg->time_info.time_zone_offset_sec;
			//printf("%llu %d Converted Unix time: %s", arg->time_info.utc_time, arg->time_info.time_zone_offset_sec, ctime(&unixTime));

			notify.notifyType = HSVC_CAST_ICAR_NOTIFY_TIME_UPDATE;
			notify.timeInfo.isDst = arg->time_info.is_dst;
			notify.timeInfo.timeZoneOffsetSec = arg->time_info.time_zone_offset_sec;
			notify.timeInfo.utcTime = arg->time_info.utc_time;
			SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
			break;
		case HCCAST_ICAR_EVT_FIRST_FRAME_SHOWED:
			notify.notifyType = HSVC_CAST_ICAR_NOTIFY_FIRST_FRAME_SHOWED;
			SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
			break;
		default:
			break;
	}

	return ret;
}

static void CastIcarCloseSession(int32_t sessionId, void *cookie)
{
	(void)sessionId;
	(void)cookie;
	CastIcarWakeUpAllSem();
	g_icarInst.isBtValid = false;
	g_icarInst.isBtSvcEnable = false;
	g_icarInst.isUmSvcEnable = false;
	g_icarInst.sppConnected = false;
	g_icarInst.WifiReady = false;
	#ifdef CONFIG_HSVC_BT_HBT_USB
	CastIcarResetAuthWifiGate();
	#endif
	CastIcarStopBtService();
	CastIcarStopUmService();
	CastIcarSemDeinit();
	CastIcarSubscribeBtNotify(false);
	CastIcarSubscribeNetmgrNotify(false);
	CastIcarSubDisplayNotifyTopic(false);
}

static void CastIcarGetBtSppConnectedCallback(const Request *request, const Response *response)
{
	(void)request;

	if (response->data == NULL)
		return;

	HsvcBtSppUuid *sppUuid = (HsvcBtSppUuid *)response->data;
	if (response->len < sizeof(*sppUuid)) {
		g_icarInst.sppConnected = false;
		return;
	}
	#ifdef CONFIG_HSVC_BT_HBT_USB
	g_icarInst.sppConnected = CastIcarSppUuidMatch(sppUuid->uuid, (int)sppUuid->length);
	#else
	g_icarInst.sppConnected = (memcmp(g_icarUuid, sppUuid->uuid, sizeof(g_icarUuid)) == 0);
	printf("CastIcarGetBtSppConnectedCallback: %d\n", g_icarInst.sppConnected);
	#endif
}

static void CastIcarGetBtSppConnected(void)
{
	Request request = {0};
	request.msgId = HSVC_BT_MSG_GET_SPP_CONNECTED;
	SAMGR_SendRequestSync((const Identity *)&g_icarInst.btId, &request, CastIcarGetBtSppConnectedCallback);
}

static int CastIcarOpenSession(int sessionId)
{
	if (sessionId == INVALID_SESSION_ID)
		return -EINVAL;

	printf("%s Beging...\n", __func__);
	CastIcarSemInit();
	CastIcarSubscribeBtNotify(true);
	CastIcarGetBtSppConnected();
	CastIcarSubscribeNetmgrNotify(true);
	CastIcarSubscribeSvrNotifys();
	CastIcarSubDisplayNotifyTopic(true);
	g_icarInst.curIcarMode = ICAR_CONNECT_IDLE;
	g_icarInst.isPlaying = 0;

	Binder binder = {
		.OnSessionClosed = CastIcarCloseSession,
		.cookie = NULL,
	};
	SAMGR_AddSessionBinder(sessionId, &binder, "CastIcar");
	return 0;
}

static void CastIcarGetNetInfoCallback(const Request *request, const Response *response)
{
	(void)request;
	(void)response;
	HsvcNetMgrNetInfo *resp = (HsvcNetMgrNetInfo *)response->data;
	Request req = {0};

	if (resp) {
		Request request = {0};
		if (resp->state != HSVC_NETMGR_STATE_AP_MODE
			&& resp->state != HSVC_NETMGR_STATE_P2PAP_MODE) {
			g_icarInst.WifiReady = false;
			request.msgId = HSVC_NETMGR_MSG_ICAR_START_SVC;
			SAMGR_SendRequest((const Identity *)&g_icarInst.netMgrId, &request, NULL);
			return;
		}

		CastIcarSetDefaultResolution();

		g_icarInst.apCh = Freq2Channel(resp->ap.freq);
		memcpy(g_icarInst.wifiMac, resp->mac, sizeof(g_icarInst.wifiMac));
		memcpy(g_icarInst.apSsid, resp->ap.ssid, sizeof(g_icarInst.apSsid));
		memcpy(g_icarInst.apPwd, resp->ap.passwd, sizeof(g_icarInst.apSsid));
		g_icarInst.WifiReady = true;

		HsvcBtConfigReq *req = malloc(sizeof(*req));
		if (!req)
			return;
		memset(req, 0, sizeof(*req));
		memcpy(req->name, g_icarInst.apSsid, sizeof(req->name));
		req->role = HSVC_BT_ROLE_SLAVE;

		request.len = sizeof(*req);
		request.data = (void *)req;
		request.msgId = HSVC_BT_MSG_SET_CONFIG;
		SAMGR_SendRequest((const Identity *)&g_icarInst.btId, &request, NULL);
		CastIcarTryStartWirelessService();
	}
}

static int CastIcarStartBtService()
{
	Request request = {0};

	CastIcarInitProperty();
	CastIcarInitSceneSwitch();
	g_icarInst.WifiReady = false;

	request.msgId = HSVC_NETMGR_MSG_GET_NET_INFO;
	SAMGR_SendRequest((const Identity *)&g_icarInst.netMgrId, &request, CastIcarGetNetInfoCallback);
	return 0;
}

static int CastIcarStopBtService(void)
{
	Request request = {
		.msgId = HSVC_NETMGR_MSG_ICAR_STOP_SVC,
	};

	g_icarInst.WifiReady = false;

	int result = SAMGR_SendRequest((const Identity *)&g_icarInst.netMgrId, &request, NULL);

	if (result != EC_SUCCESS) {
		printf("[HSVC_NETMGR_MSG_ICAR_STOP_SVC SendRequest errCode = %d]\r\n", result);
	}

	hccast_icar_bt_stop();
	return 0;
}

static int CastIcarStartUmService()
{
	CastIcarInitProperty();
	CastIcarInitSceneSwitch();

	CastIcarSetDefaultResolution();

	hccast_icar_args_t configs;
	memset(&configs, 0, sizeof(configs));
	snprintf(configs.icar_ssid, sizeof(configs.icar_ssid), "%s", BR2_PACKAGE_HSVC_NETMGR_ICAR_PREFIX);
	snprintf(configs.auth_i2c_dev, sizeof(configs.auth_i2c_dev), "%s", CONFIG_HSVC_NETMGR_ICAR_I2C_DEV);
	CastIcarInitCPFunc(&configs.cp_func);
	CastIcarSetupAuthInside(&configs);
	configs.width_pixel = g_icarInst.settingWidth;
	configs.height_pixel = g_icarInst.settingHeight;
	configs.max_fps = UM_VIDEO_FPS;
	configs.right_hand_drive = g_icarInst.rightHandDrive;
	configs.disable_audio = g_icarInst.disableAudio;
#ifdef BR2_PACKAGE_HSVC_CAST_ICAR_ICON
	configs.oem_icon.oem_icon_visible = 1;
	strncpy(configs.oem_icon.oem_icon_path, BR2_PACKAGE_HSVC_ICAR_ICON_PATH, sizeof(configs.oem_icon.oem_icon_path));
	strncpy(configs.oem_icon.oem_icon_label, BR2_PACKAGE_HSVC_ICAR_ICON_NAME, sizeof(configs.oem_icon.oem_icon_label));
#endif
	strncpy(configs.netif_name, NETIF_NAME_USB, sizeof(configs.netif_name));
	hccast_icar_usb_start(&configs);
	return 0;
}

static int CastIcarStopUmService(void)
{
	hccast_icar_usb_stop();
	return 0;
}

static void CastIcarReconenctWirelessService(void)
{
	hccast_icar_args_t configs;
	memset(&configs, 0, sizeof(configs));
	snprintf(configs.icar_ssid, sizeof(configs.icar_ssid), "%s", g_icarInst.apSsid);
	snprintf(configs.auth_i2c_dev, sizeof(configs.auth_i2c_dev), "%s", CONFIG_HSVC_NETMGR_ICAR_I2C_DEV);
	snprintf(configs.wifi_ssid, sizeof(configs.wifi_ssid), "%s", g_icarInst.apSsid);
	snprintf(configs.wifi_passwd, sizeof(configs.wifi_passwd), "%s", g_icarInst.apPwd);
	CastIcarInitCPFunc(&configs.cp_func);
	CastIcarSetupAuthInside(&configs);
	memcpy(configs.bt_mac, g_icarInst.btMac, sizeof(g_icarInst.btMac));
	configs.wifi_ch = g_icarInst.apCh;
	configs.width_pixel = g_icarInst.settingWidth;
	configs.height_pixel = g_icarInst.settingHeight;
	configs.max_fps = g_icarInst.settingFps;
	configs.right_hand_drive = g_icarInst.rightHandDrive;
	configs.disable_audio = g_icarInst.disableAudio;
#ifdef BR2_PACKAGE_HSVC_CAST_ICAR_ICON
	configs.oem_icon.oem_icon_visible = 1;
	strncpy(configs.oem_icon.oem_icon_path, BR2_PACKAGE_HSVC_ICAR_ICON_PATH, sizeof(configs.oem_icon.oem_icon_path));
	strncpy(configs.oem_icon.oem_icon_label, BR2_PACKAGE_HSVC_ICAR_ICON_NAME, sizeof(configs.oem_icon.oem_icon_label));
#endif
	strncpy(configs.netif_name, NETIF_NAME_WL, sizeof(configs.netif_name));
	hccast_icar_bt_reconnect(&configs);
	hsvc_log(HSVC_LL_NOTICE, "icar wireless reconenct.\n");
}

static int CastIcarReconenctUmService()
{
	CastIcarSetDefaultResolution();

	hccast_icar_args_t configs;
	memset(&configs, 0, sizeof(configs));
	snprintf(configs.icar_ssid, sizeof(configs.icar_ssid), "%s", BR2_PACKAGE_HSVC_NETMGR_ICAR_PREFIX);
	snprintf(configs.auth_i2c_dev, sizeof(configs.auth_i2c_dev), "%s", CONFIG_HSVC_NETMGR_ICAR_I2C_DEV);
	CastIcarInitCPFunc(&configs.cp_func);
	CastIcarSetupAuthInside(&configs);
	configs.width_pixel = g_icarInst.settingWidth;
	configs.height_pixel = g_icarInst.settingHeight;
	configs.max_fps = UM_VIDEO_FPS;
	configs.right_hand_drive = g_icarInst.rightHandDrive;
	configs.disable_audio = g_icarInst.disableAudio;
#ifdef BR2_PACKAGE_HSVC_CAST_ICAR_ICON
	configs.oem_icon.oem_icon_visible = 1;
	strncpy(configs.oem_icon.oem_icon_path, BR2_PACKAGE_HSVC_ICAR_ICON_PATH, sizeof(configs.oem_icon.oem_icon_path));
	strncpy(configs.oem_icon.oem_icon_label, BR2_PACKAGE_HSVC_ICAR_ICON_NAME, sizeof(configs.oem_icon.oem_icon_label));
#endif
	strncpy(configs.netif_name, NETIF_NAME_USB, sizeof(configs.netif_name));
	hccast_icar_usb_reconnect(&configs);
	hsvc_log(HSVC_LL_NOTICE, "icar usb reconenct.\n");
	return 0;
}

static void CastIcarReconnectService(void)
{
	if (g_icarInst.curIcarMode == ICAR_CONNECT_BT) {
		g_icarInst.isReconnect = true;
		CastIcarWakeUpPlayEndWait();
		CastIcarReconenctWirelessService();
	} else if (g_icarInst.curIcarMode == ICAR_CONNECT_WIRED) {
		g_icarInst.isReconnect = true;
		CastIcarWakeUpPlayEndWait();
		CastIcarReconenctUmService();
	}
}

static const char *GetName(Service *service)
{
	(void)service;
	return HSVC_CAST_ICAR_SERVICE;
}

static BOOL Initialize(Service *service, Identity identity)
{
	(void)service;
	(void)identity;
	CastIcarInstanceInit();
#if defined(CONFIG_HSVC_CAST_ICAR_WIRELESS_ONLY)
	hccast_icar_init(CastIcarEvtCallback, HCCAST_ICAR_FEATURE_WIRELESS_ONLY);
#elif defined(CONFIG_HSVC_CAST_ICAR_WIRED_ONLY)
	hccast_icar_init(CastIcarEvtCallback, HCCAST_ICAR_FEATURE_WIRED_ONLY);
#else
	hccast_icar_init(CastIcarEvtCallback, HCCAST_ICAR_FEATURE_WIRELESS_AND_WIRED);
#endif
	return TRUE;
}

static BOOL MessageHandle(Service *service, Request *msg)
{
	int32_t sessionId = (int32_t)msg->msgValue;
	(void)service;

	switch (msg->msgId) {
	case HSVC_CAST_ICAR_MSG_OPEN_SESSION: {
		GetMultiDisSetting(MULTI_DIS_CAST_WIFI, &g_icarInst.disSetting);
		int ret = CastIcarOpenSession(sessionId);
		Response response = { .data = (void *)ret, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_CAST_ICAR_MSG_START_BT_SVC: {
		printf("%s(Icar), line:%d. Recv start wireless svc.\n", __func__, __LINE__);
		pthread_mutex_lock(&g_icarInst.svcMtx);
		if (g_icarInst.isBtSvcEnable == false) {
			g_icarInst.isBtSvcEnable = true;
			g_icarInst.isBtValid = true;
			CastIcarSemInit();
			CastIcarStartBtService();
		}
		pthread_mutex_unlock(&g_icarInst.svcMtx);
		break;
	}

	case HSVC_CAST_ICAR_MSG_STOP_BT_SVC: {
		printf("%s(Icar), line:%d. Recv stop wireless svc.\n", __func__, __LINE__);
		pthread_mutex_lock(&g_icarInst.svcMtx);
		if (g_icarInst.isBtSvcEnable) {
			g_icarInst.isBtSvcEnable = false;
			g_icarInst.isBtValid = false;
			g_icarInst.retryed = false;
			#ifdef CONFIG_HSVC_BT_HBT_USB
			CastIcarResetAuthWifiGate();
			#endif
			CastIcarWakeUpAllSem();
			CastIcarStopBtService();
			CastIcarSemDeinit();
		}
		pthread_mutex_unlock(&g_icarInst.svcMtx);
		break;
	}

	case HSVC_CAST_ICAR_MSG_START_UM_SVC: {
		printf("%s(Icar), line:%d. Recv start um svc.\n", __func__, __LINE__);
		pthread_mutex_lock(&g_icarInst.svcMtx);
		if (g_icarInst.isUmSvcEnable == false) {
			g_icarInst.isUmSvcEnable = true;
			CastIcarSemInit();
			CastIcarStartUmService();
		}
		pthread_mutex_unlock(&g_icarInst.svcMtx);
		break;
	}

	case HSVC_CAST_ICAR_MSG_STOP_UM_SVC: {
		printf("%s(Icar), line:%d. Recv stop um svc.\n", __func__, __LINE__);
		pthread_mutex_lock(&g_icarInst.svcMtx);
		if (g_icarInst.isUmSvcEnable) {
			g_icarInst.isUmSvcEnable = false;
			CastIcarWakeUpAllSem();
			CastIcarStopUmService();
			CastIcarSemDeinit();
		}
		pthread_mutex_unlock(&g_icarInst.svcMtx);
		break;
	}

	case HSVC_CAST_ICAR_MSG_TRIGGER_START_PLAY: {
		hsvc_log(HSVC_LL_NOTICE, "%s(ICar), line:%d. Recv trigger start play.\n", __func__, __LINE__);
		CastIcarWakeUpPlayStartWait();
		break;
	}

	case HSVC_CAST_ICAR_MSG_TRIGGER_STOP_PLAY: {
		hsvc_log(HSVC_LL_NOTICE, "%s(ICar), line:%d. Recv trigger stop play.\n", __func__, __LINE__);
		CastIcarWakeUpPlayEndWait();
		break;
	}

	case HSVC_CAST_ICAR_MSG_IS_WIRED_DEMO: {
		Response response = { .data = (void *)g_icarInst.isWiredDemo, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_CAST_ICAR_MSG_IS_WIRELESS_DEMO: {
		Response response = { .data = (void *)g_icarInst.isWirelessDemo, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_CAST_ICAR_MSG_BACK_TO_HOME_MENU: {
	    hsvc_log(HSVC_LL_NOTICE, "icar back to home meun: isAtHomeMenu: %d\n", g_icarInst.isAtHomeMenu);
		if (!g_icarInst.isAtHomeMenu) {
			g_icarInst.isAtHomeMenu = true;
			hccast_icar_ctrl_screen_take(HCCAST_ICAR_CTRL_CONSTRAINT_NEVER);
		}
		break;
	}

	case HSVC_CAST_ICAR_MSG_BACK_TO_ICAR: {
		hsvc_log(HSVC_LL_NOTICE, "icar back to icar: isAtHomeMenu: %d\n", g_icarInst.isAtHomeMenu);
		if (g_icarInst.isAtHomeMenu) {
			g_icarInst.isAtHomeMenu = false;
			if ((g_icarInst.effectWidth != g_icarInst.settingWidth)
				|| (g_icarInst.effectHeight != g_icarInst.settingHeight)
				|| (g_icarInst.effectRightHandDrive != g_icarInst.rightHandDrive)) {
				hccast_icar_video_disable_clear();
				CastIcarReconnectService();
			} else {
				hccast_icar_ctrl_screen_untake();
			}
		}
		break;
	}

	case HSVC_CAST_ICAR_MSG_TAKE_VIDEO: {
		hsvc_log(HSVC_LL_NOTICE, "icar take video: isAtHomeMenu: %d %d\n", g_icarInst.isAtHomeMenu, g_icarInst.isPlaying);
		if (!g_icarInst.isAtHomeMenu && g_icarInst.isPlaying) {
			g_icarInst.isAtHomeMenu = true;
			hccast_icar_ctrl_screen_take((int)msg->data);
		}
		break;
	}

	case HSVC_CAST_ICAR_MSG_UNTAKE_VIDEO: {
		hsvc_log(HSVC_LL_NOTICE, "icar untake video: isAtHomeMenu: %d\n", g_icarInst.isAtHomeMenu);
		if (g_icarInst.isAtHomeMenu) {
			g_icarInst.isAtHomeMenu = false;
			if ((g_icarInst.effectWidth != g_icarInst.settingWidth)
			|| (g_icarInst.effectHeight != g_icarInst.settingHeight)
			|| (g_icarInst.effectRightHandDrive != g_icarInst.rightHandDrive)) {
			    hccast_icar_video_disable_clear();
				CastIcarReconnectService();
			} else {
				hccast_icar_ctrl_screen_untake();
			}
		}
		break;
	}

	case HSVC_CAST_ICAR_MSG_TAKE_AUDIO: {
		hsvc_log(HSVC_LL_NOTICE, "icar take audio.\n");
		hccast_icar_ctrl_audio_take((int)msg->data);
		break;
	}

	case HSVC_CAST_ICAR_MSG_UNTAKE_AUDIO: {
		hsvc_log(HSVC_LL_NOTICE, "icar untake audio.\n");
		hccast_icar_ctrl_audio_untake();
		break;
	}

	case HSVC_CAST_ICAR_MSG_SET_RESOLUTION: {
		HsvcCastIcarRes *res = (HsvcCastIcarRes *)msg->data;
		if (res) {
			g_icarInst.settingWidth = res->width;
			g_icarInst.settingHeight = res->height;
			g_icarInst.settingFps = res->fps;
			hccast_icar_resolution_set(g_icarInst.settingWidth, g_icarInst.settingHeight, UM_VIDEO_FPS);
			hsvc_log(HSVC_LL_NOTICE, "Set icar res: %dx%d\n", g_icarInst.settingWidth, g_icarInst.settingHeight);
		}
		break;
	}

	case HSVC_CAST_ICAR_MSG_SET_SCREEN_VERTICAL: {
		int isVscreenSet = (int)msg->data;
		int width;
		int height;

		if (isVscreenSet) {
			if (g_icarInst.settingWidth > g_icarInst.settingHeight) {
				width = g_icarInst.settingWidth;
				g_icarInst.settingWidth = g_icarInst.settingHeight;
				g_icarInst.settingHeight = width;
			}
		} else {
			if (g_icarInst.settingHeight > g_icarInst.settingWidth) {
				height = g_icarInst.settingHeight;
				g_icarInst.settingHeight = g_icarInst.settingWidth;
				g_icarInst.settingWidth = height;
			}
		}

		hccast_icar_resolution_set(g_icarInst.settingWidth, g_icarInst.settingHeight, UM_VIDEO_FPS);
		break;
	}

	case HSVC_CAST_ICAR_MSG_SET_TOUCH_ENABLE:
		g_icarInst.touchEnable = (int)msg->data;
		hsvc_log(HSVC_LL_NOTICE, "Set icar touch enable: %d\n", g_icarInst.touchEnable);
		break;

	case HSVC_CAST_ICAR_MSG_SET_RIGHT_HAND_DRIVE: {
		int enable = (unsigned int)msg->data;
		if (enable != g_icarInst.rightHandDrive) {
			g_icarInst.rightHandDrive = enable;
			hccast_icar_right_hand_drive_set(enable);
			hsvc_log(HSVC_LL_NOTICE, "Set icar right hand drive: %u\n", enable);
			if (g_icarInst.isPlaying && !g_icarInst.isAtHomeMenu && g_icarInst.curIcarMode != ICAR_CONNECT_IDLE) {
				CastIcarReconnectService();
			}
		}
		break;
	}

	case HSVC_CAST_ICAR_MSG_SEND_MEDIA_BUTTON: {
		int val = (int)msg->data;
		int press = val & 0xff;
		int type = (val >> 8) & 0xff;
		hccast_icar_hid_media_button_send(press, type);
		hsvc_log(HSVC_LL_DEBUG, "Send media button: press=%d type=%d\n", press, type);
		break;
	}

	case HSVC_CAST_ICAR_MSG_SEND_TELEPHONY: {
		int val = (int)msg->data;
		int press = val & 0xff;
		int type = (val >> 8) & 0xff;
		hccast_icar_hid_telephony_send(press, type);
		hsvc_log(HSVC_LL_DEBUG, "Send telephony: press=%d type=%d\n", press, type);
		break;
	}

	case HSVC_CAST_ICAR_MSG_SET_AUDIO_OUTPUT_MODE: {
		int mode = (unsigned int)msg->data;
		int disableAudio = (mode == HSVC_CAST_ICAR_AUDIO_OUTPUT_PHONE) ? 1 : 0;

		hsvc_log(HSVC_LL_NOTICE, "Set icar audio output mode: %u (disable_audio=%d)\n", mode, g_icarInst.disableAudio);

		if (disableAudio != g_icarInst.disableAudio) {
			g_icarInst.disableAudio = disableAudio;
			CastIcarReconnectService();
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

static Service g_castIcarService = { GetName, Initialize, MessageHandle, GetTaskConfig };

static void Init(void)
{
	SAMGR_GetInstance()->RegisterService(&g_castIcarService);
	hsvc_log(HSVC_LL_INFO, "Register Cast Icar Service");
}

SYSEX_SERVICE_INIT(Init);

#if 0
static int CastIcarSetVolume(int argc, char *argv[])
{
	Request request = {0};
	request.msgId = HSVC_PROPERTY_MSG_SET_CAST_AUDIO_OUTPUT_VOLUME;
	request.data = (void *)atoi(argv[1]);
	SAMGR_SendRequest((const Identity *)&g_icarInst.propId, &request, NULL);

	request.msgId = HSVC_PROPERTY_MSG_SAVE;
	request.data = (void *)0;
	SAMGR_SendRequest((const Identity *)&g_icarInst.propId, &request, NULL);
	return 0;
}

static int CastIcarTakeScreen(int argc, char *argv[])
{
	if (argc >= 2) {
		hccast_icar_ctrl_screen_take(atoi(argv[1]));
	}

	return 0;
}

static int CastIcarUnakeScreen(int argc, char *argv[])
{
	hccast_icar_ctrl_screen_untake();

	return 0;
}

static int CastIcarTakeAudio(int argc, char *argv[])
{
	if (argc >= 2) {
		Identity id = SAMGR_GetIdentity(HSVC_CAST_ICAR_SERVICE, NULL);

		Request request = {
			.msgId = HSVC_CAST_ICAR_MSG_TAKE_AUDIO,
			.len = 0,
			.data = (void *)(uintptr_t)atoi(argv[1]),
		};

		SAMGR_SendRequest((const Identity *)&id, &request, NULL);
	}

	return 0;
}

static int CastIcarUnakeAudio(int argc, char *argv[])
{
	Identity id = SAMGR_GetIdentity(HSVC_CAST_ICAR_SERVICE, NULL);

	Request request = {
		.msgId = HSVC_CAST_ICAR_MSG_UNTAKE_AUDIO,
		.len = 0,
		.data = NULL,
	};

	SAMGR_SendRequest((const Identity *)&id, &request, NULL);

	return 0;
}

static int CastIcarChangePhoneCall(int argc, char *argv[])
{
	if (argc >= 2) {
		hccast_icar_ctrl_phone_call_change(atoi(argv[1]));
	}

	return 0;
}

static int CastIcarChangeSpeechMode(int argc, char *argv[])
{
	if (argc >= 2) {
		hccast_icar_ctrl_speech_mode_change(atoi(argv[1]));
	}

	return 0;
}

static int CastIcarSetRes(int argc, char *argv[])
{
	Identity id = SAMGR_GetIdentity(HSVC_CAST_ICAR_SERVICE, NULL);
	HsvcCastIcarRes *req = malloc(sizeof(*req));
	memset(req, 0, sizeof(*req));

	req->width = atoi(argv[1]);
	req->height = atoi(argv[2]);
	req->fps = atoi(argv[3]);

	Request request = {
		.msgId = HSVC_CAST_ICAR_MSG_SET_RESOLUTION,
		.len = sizeof(*req),
		.data = (void *)req,
	};

	SAMGR_SendRequest((const Identity *)&id, &request, NULL);
	return 0;
}

static int CastIcarSetVscreen(int argc, char *argv[])
{
	Identity id = SAMGR_GetIdentity(HSVC_CAST_ICAR_SERVICE, NULL);

	Request request = {
		.msgId = HSVC_CAST_ICAR_MSG_SET_SCREEN_VERTICAL,
		.len = 0,
		.data = (void *)atoi(argv[1]),
	};

	SAMGR_SendRequest((const Identity *)&id, &request, NULL);
	return 0;
}

static int CastIcarSetTouch(int argc, char *argv[])
{
	Identity id = SAMGR_GetIdentity(HSVC_CAST_ICAR_SERVICE, NULL);

	Request request = {
		.msgId = HSVC_CAST_ICAR_MSG_SET_TOUCH_ENABLE,
		.len = 0,
		.data = (void *)atoi(argv[1]),
	};

	SAMGR_SendRequest((const Identity *)&id, &request, NULL);
	return 0;
}

static int CastIcarSetRightHandDrive(int argc, char *argv[])
{
	Identity id = SAMGR_GetIdentity(HSVC_CAST_ICAR_SERVICE, NULL);

	Request request = {
		.msgId = HSVC_CAST_ICAR_MSG_SET_RIGHT_HAND_DRIVE,
		.len = 0,
		.data = (void *)(uintptr_t)atoi(argv[1]),
	};

	SAMGR_SendRequest((const Identity *)&id, &request, NULL);
	return 0;
}

static int CastIcarSetAudioOutputMode(int argc, char *argv[])
{
	Identity id = SAMGR_GetIdentity(HSVC_CAST_ICAR_SERVICE, NULL);

	Request request = {
		.msgId = HSVC_CAST_ICAR_MSG_SET_AUDIO_OUTPUT_MODE,
		.len = 0,
		.data = (void *)(uintptr_t)atoi(argv[1]),
	};

	SAMGR_SendRequest((const Identity *)&id, &request, NULL);
	return 0;
}

static int CastIcarSendMediaButton(int argc, char *argv[])
{
	Identity id = SAMGR_GetIdentity(HSVC_CAST_ICAR_SERVICE, NULL);
	int press = atoi(argv[1]);
	int type = atoi(argv[2]);

	Request request = {
		.msgId = HSVC_CAST_ICAR_MSG_SEND_MEDIA_BUTTON,
		.len = 0,
		.data = (void *)(((type & 0xff) << 8) | (press & 0xff)),
	};

	SAMGR_SendRequest((const Identity *)&id, &request, NULL);
	return 0;
}

static int CastIcarSendTelephony(int argc, char *argv[])
{
	Identity id = SAMGR_GetIdentity(HSVC_CAST_ICAR_SERVICE, NULL);
	int press = atoi(argv[1]);
	int type = atoi(argv[2]);

	Request request = {
		.msgId = HSVC_CAST_ICAR_MSG_SEND_TELEPHONY,
		.len = 0,
		.data = (void *)(((type & 0xff) << 8) | (press & 0xff)),
	};

	SAMGR_SendRequest((const Identity *)&id, &request, NULL);
	return 0;
}

static int CastIcarCmdOpenSession(int argc, char *argv[])
{
	Identity id = SAMGR_GetIdentity(HSVC_CAST_ICAR_SERVICE, NULL);

	Request request = {
		.msgId = HSVC_CAST_ICAR_MSG_OPEN_SESSION,
		.len = 0,
		.data = NULL,
	};

	SAMGR_SendRequest((const Identity *)&id, &request, NULL);
	return 0;
}

static int CastIcarStartBt(int argc, char *argv[])
{
	Identity id = SAMGR_GetIdentity(HSVC_CAST_ICAR_SERVICE, NULL);

	Request request = {
		.msgId = HSVC_CAST_ICAR_MSG_START_BT_SVC,
		.len = 0,
		.data = NULL,
	};

	SAMGR_SendRequest((const Identity *)&id, &request, NULL);
	return 0;
}

static int CastIcarStopBt(int argc, char *argv[])
{
	Identity id = SAMGR_GetIdentity(HSVC_CAST_ICAR_SERVICE, NULL);

	Request request = {
		.msgId = HSVC_CAST_ICAR_MSG_STOP_BT_SVC,
		.len = 0,
		.data = NULL,
	};

	SAMGR_SendRequest((const Identity *)&id, &request, NULL);
	return 0;
}

static int CastIcarStartUm(int argc, char *argv[])
{
	Identity id = SAMGR_GetIdentity(HSVC_CAST_ICAR_SERVICE, NULL);

	Request request = {
		.msgId = HSVC_CAST_ICAR_MSG_START_UM_SVC,
		.len = 0,
		.data = NULL,
	};

	SAMGR_SendRequest((const Identity *)&id, &request, NULL);
	return 0;
}

static int CastIcarStopUm(int argc, char *argv[])
{
	Identity id = SAMGR_GetIdentity(HSVC_CAST_ICAR_SERVICE, NULL);

	Request request = {
		.msgId = HSVC_CAST_ICAR_MSG_STOP_UM_SVC,
		.len = 0,
		.data = NULL,
	};

	SAMGR_SendRequest((const Identity *)&id, &request, NULL);
	return 0;
}

static int CastIcarPlay(int argc, char *argv[])
{
	Identity id = SAMGR_GetIdentity(HSVC_CAST_ICAR_SERVICE, NULL);

	Request request = {
		.msgId = HSVC_CAST_ICAR_MSG_TRIGGER_START_PLAY,
		.len = 0,
		.data = NULL,
	};

	SAMGR_SendRequest((const Identity *)&id, &request, NULL);
	return 0;
}

#include <kernel/lib/console.h>
CONSOLE_CMD(icar, NULL, NULL, CONSOLE_CMD_MODE_SELF, "icar")
CONSOLE_CMD(open_session, "icar", CastIcarCmdOpenSession, CONSOLE_CMD_MODE_SELF, "start bt")
CONSOLE_CMD(start_bt, "icar", CastIcarStartBt, CONSOLE_CMD_MODE_SELF, "start bt")
CONSOLE_CMD(stop_bt, "icar", CastIcarStopBt, CONSOLE_CMD_MODE_SELF, "stop bt")
CONSOLE_CMD(start_um, "icar", CastIcarStartUm, CONSOLE_CMD_MODE_SELF, "start um")
CONSOLE_CMD(stop_um, "icar", CastIcarStopUm, CONSOLE_CMD_MODE_SELF, "stop um")
CONSOLE_CMD(play, "icar", CastIcarPlay, CONSOLE_CMD_MODE_SELF, "trigger start play")
CONSOLE_CMD(set_volume, "icar", CastIcarSetVolume, CONSOLE_CMD_MODE_SELF, "icar set volume")
CONSOLE_CMD(take_screen, "icar", CastIcarTakeScreen, CONSOLE_CMD_MODE_SELF, "back to ui")
CONSOLE_CMD(untake_screen, "icar", CastIcarUnakeScreen, CONSOLE_CMD_MODE_SELF, "back to icar")
CONSOLE_CMD(take_audio, "icar", CastIcarTakeAudio, CONSOLE_CMD_MODE_SELF, "stop icar audio")
CONSOLE_CMD(untake_audio, "icar", CastIcarUnakeAudio, CONSOLE_CMD_MODE_SELF, "resume icar audio")
CONSOLE_CMD(phone_call, "icar", CastIcarChangePhoneCall, CONSOLE_CMD_MODE_SELF, "tell the icar external is on the phone")
CONSOLE_CMD(speech_mode, "icar", CastIcarChangeSpeechMode, CONSOLE_CMD_MODE_SELF, "tell the icar external speech mode change")
CONSOLE_CMD(set_res, "icar", CastIcarSetRes, CONSOLE_CMD_MODE_SELF, "set icar res")
CONSOLE_CMD(set_vscreen, "icar", CastIcarSetVscreen, CONSOLE_CMD_MODE_SELF, "set icar vscreen")
CONSOLE_CMD(set_touch, "icar", CastIcarSetTouch, CONSOLE_CMD_MODE_SELF, "set icar vscreen")
CONSOLE_CMD(set_rhd, "icar", CastIcarSetRightHandDrive, CONSOLE_CMD_MODE_SELF, "set icar right hand drive (0=left, 1=right)")
CONSOLE_CMD(set_audio_out, "icar", CastIcarSetAudioOutputMode, CONSOLE_CMD_MODE_SELF, "set icar audio output mode (0=car, 1=phone)")
CONSOLE_CMD(media_btn, "icar", CastIcarSendMediaButton, CONSOLE_CMD_MODE_SELF, "send media button (press type)")
CONSOLE_CMD(telephony, "icar", CastIcarSendTelephony, CONSOLE_CMD_MODE_SELF, "send telephony (press type)")
#endif
