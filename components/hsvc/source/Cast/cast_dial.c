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
#include <pthread.h>
#include <semaphore.h>
#include <log_inner.h>
#include <hsvc_av.h>
#include <hsvc_cast_dial.h>
#include <hsvc_net_mgr.h>
#include <hsvc_display_mgr.h>
#include <hsvc_com_inner.h>
#include "cast_scene.h"
#include <hccast2/hccast_dial.h>
#include <hudi/hudi_display.h>

#define CAST_DIAL_THREAD_STACK_SIZE         (0x2000)
#define CAST_DIAL_P2P_ENABLE_AUTO_TIMEOUT   (8000)
#define CAST_DIAL_SERVICE_SUFFIX            "_dial"

/**
 * @brief Starts the Dial service.
 *
 * This function initializes necessary properties, scene switching, and network manager components,
 * then requests network information to start the hccast_dial service.
 * @return Returns 0 on success.
 */
static int CastDialStartService(void);

/**
 * @brief Stops the Dial service.
 *
 * This function stops the hccast_dial service and notifies the network manager.
 * @return Returns 0 on success.
 */
static int CastDialStopService(void);
static void *CastDialStopServiceThread(void *arg);
static int CastDialMediaStop(void);

typedef struct {
	int volume;
} DialProperty;

typedef struct {
	sem_t startPlaySem;
	sem_t stopPlaySem;
	sem_t sceneSwitchSem;
	int avSessionId;
	Identity avId;
	Identity sceneId;
	Identity propId;
	Identity netMgrId;
	Identity displayId;
	pthread_t sceneStopTid;
	pthread_mutex_t instMtx;
	pthread_mutex_t svcMtx;
	HsvcCastSceneType sceneType[HSVC_CAST_SCENE_MAX];
	bool isDemo;
	bool dialPlayStopping;
	bool dialSwitching;
	bool dialSwitchFail;
	bool dialPlaying;
	bool dialSeek;
	bool svcIsEnable;
	bool closeSession;
	bool isP2pOnlySupported;
	uint32_t dialMediaDuration;
	uint32_t dialMediaPosition;
	bool dialMediaIsLive;
	unsigned short avPlayIdx;
	HsvcNetMgrState netState;
	DialProperty dialProperty;
	hccast_dial_state_e dialMediaStatus;
	HsvcMultiDisSetting disSetting;
	bool isCastPlayer;
	bool phoneConnected;
} dialInstance;

static dialInstance g_dialInst = {0};

/**
 * @brief Initializes the Dial instance structure.
 *
 * This function initializes mutexes and resets key state variables for the global Dial instance.
 * @return Returns 0 on success.
 */
static int CastDialInstanceInit(void)
{
	pthread_mutex_init(&g_dialInst.instMtx, NULL);
	pthread_mutex_init(&g_dialInst.svcMtx, NULL);
	g_dialInst.isDemo = false;
	g_dialInst.avSessionId = INVALID_SESSION_ID;
	g_dialInst.avId.serviceId = INVALID_INDEX;
	g_dialInst.sceneId.serviceId = INVALID_INDEX;
	g_dialInst.propId.serviceId = INVALID_INDEX;
	g_dialInst.netMgrId.serviceId = INVALID_INDEX;
	g_dialInst.displayId.serviceId = INVALID_INDEX;
	return 0;
}

/**
 * @brief Resets the playback state variables.
 *
 * This function resets media duration, position, status, and increments the playback index
 * to prepare for a new media session.
 * @return Returns 0 on success.
 */
static int CastDialPlayStateInit(void)
{
	g_dialInst.dialMediaDuration = 0;
	g_dialInst.dialMediaPosition = 0;
	g_dialInst.dialMediaIsLive = false;
	g_dialInst.dialMediaStatus = HCCAST_DIAL_STATUS_STOPPED;
	g_dialInst.avPlayIdx++;
	return 0;
}

static int CastDialWaitPlayStartReady(void)
{
	sem_wait(&g_dialInst.startPlaySem);
	printf("%s(), done.\n", __func__);
	return 0;
}

static int CastDialWaitPlayEndReady(void)
{
	sem_wait(&g_dialInst.stopPlaySem);
	printf("%s(), done.\n", __func__);
	return 0;
}

static void CastDialSetAspectMode(dis_tv_mode_e ratio, dis_mode_e disMode, dis_scale_avtive_mode_e activeMode)
{
	hudi_handle disHdl = NULL;

	if (hudi_display_open(&disHdl) == 0) {
		dis_aspect_mode_t aspect = {0};
		aspect.distype = g_dialInst.disSetting.disType;//DIS_TYPE_HD;
		aspect.layer = g_dialInst.disSetting.disLayer;
		aspect.tv_mode = ratio;
		aspect.dis_mode = disMode;
		aspect.active_mode = activeMode;
		hudi_display_aspect_set(disHdl, &aspect);
		hudi_display_close(disHdl);
	}
}


static void CastDialSetDisResetZoomCallback(const Request *request, const Response *response)
{
	(void)request;
	(void)response;
}

static void CastDialSetDisResetZoom(void)
{
	if (g_dialInst.displayId.serviceId == INVALID_INDEX) {
		g_dialInst.displayId = SAMGR_GetIdentity(HSVC_DISPLAYMGR_SERVICE, NULL);
	}

	if (g_dialInst.displayId.serviceId != INVALID_INDEX) {
		Request request = {0};
		request.msgId = HSVC_DISPLAYMGR_MSG_RESET_PLAYER_ZOOM_PARAM;
		SAMGR_SendRequestSync((const Identity *)&g_dialInst.displayId, &request, CastDialSetDisResetZoomCallback);
	}
}

static void CastDialDisableP2p(void)
{
	Request request = { .msgId = HSVC_NETMGR_MSG_P2P_DISENABLE_AUTO, .len = 0, .data = NULL, .msgValue = 0 };
	SAMGR_SendRequest((const Identity *)&g_dialInst.netMgrId, &request, NULL);
}

static void CastDialAutoEnableP2p(void)
{
	if (!g_dialInst.isP2pOnlySupported) {
		Request request = { .msgId = HSVC_NETMGR_MSG_P2P_ENABLE_AUTO, .len = 0, .data = (void *)CAST_DIAL_P2P_ENABLE_AUTO_TIMEOUT, .msgValue = 0 };
		SAMGR_SendRequest((const Identity *)&g_dialInst.netMgrId, &request, NULL);
	}
}

static void CastDialSendSceneStopPlayingMsg(void)
{
	if (g_dialInst.sceneId.serviceId == INVALID_SESSION_ID)
		return;
	for (int i = 0; i < HSVC_CAST_SCENE_MAX; i++) {
		if (!g_dialInst.sceneType[i])
			continue;
		g_dialInst.sceneType[i] = 0;
		Request request = {0};
		request.msgId = HSVC_CAST_SCENE_STATE_DIAL_PLAY_STOPPED;
		request.data = (void *)i;
		SAMGR_SendRequest((const Identity *)&g_dialInst.sceneId, &request, NULL);
	}
}

static void *CastDialSceneStopPlayingThread(void *arg)
{
	(void)arg;
	pthread_mutex_lock(&g_dialInst.instMtx);

	if (g_dialInst.avId.serviceId != INVALID_INDEX && g_dialInst.dialPlaying) {
		Request new_request = {
			.msgId = HSVC_AV_MSG_STOP,
			.len = 0,
			.data = NULL,
			.msgValue = (uint32)g_dialInst.avSessionId,
		};
		SAMGR_SendRequestSync((const Identity *)&g_dialInst.avId, &new_request, NULL);

		Topic topic = TOPIC_HSVC_CAST_DIAL_NOTIFY;
		HsvcCastDialNotifyTopic notify;
		notify.notifyType = HSVC_CAST_DIAL_NOTIFY_MEDIA_PREPARE_STOP;
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));

		g_dialInst.dialMediaStatus = HCCAST_DIAL_STATUS_STOPPED;
		g_dialInst.dialPlaying = false;
		g_dialInst.isCastPlayer = false;
		CastDialWaitPlayEndReady();
		CastDialSendSceneStopPlayingMsg();
		CastDialSetDisResetZoom();
	}

	g_dialInst.sceneStopTid = 0;
	g_dialInst.dialPlayStopping = false;
	pthread_mutex_unlock(&g_dialInst.instMtx);
	return NULL;
}

static int CastDialSceneStopPlaying(void)
{
	if (g_dialInst.sceneStopTid > 0) {
		printf("%s(), line:%d. Warn.\n", __func__, __LINE__);
		return 0;
	}

	g_dialInst.dialPlayStopping = true;

	pthread_attr_t attr;
	pthread_attr_init(&attr);
	pthread_attr_setstacksize(&attr, CAST_DIAL_THREAD_STACK_SIZE);
	pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
	pthread_create(&g_dialInst.sceneStopTid, &attr, CastDialSceneStopPlayingThread, NULL);
	pthread_attr_destroy(&attr);
	return 0;
}

static void CastDialSceneNotifyCallback(Consumer *consumer, const Topic *topic, const Request *request)
{
	HsvcCastSceneNotifyTopic *notify = (HsvcCastSceneNotifyTopic *)request->data;
	(void)consumer;
	(void)topic;

	switch (notify->notifyType) {
	case HSVC_CAST_SCENE_SWITCHING: {
		if (notify->sceneType != HSVC_CAST_SCENE_DIAL) {
			pthread_mutex_lock(&g_dialInst.instMtx);
			printf("%s(), line:%d. Switching type: %d\n", __func__, __LINE__, notify->sceneType);
			if (g_dialInst.dialSwitching) {
				printf("%s(), line:%d. Switching not stop playing.\n", __func__, __LINE__);
			} else {
				if (g_dialInst.dialPlaying) {
					g_dialInst.sceneType[notify->sceneType] = 1;
					CastDialSceneStopPlaying();
				} else {
					Request request = {0};
					request.msgId = HSVC_CAST_SCENE_STATE_DIAL_PLAY_STOPPED;
					request.data = (void *)notify->sceneType;
					SAMGR_SendRequest((const Identity *)&g_dialInst.sceneId, &request, NULL);
				}
			}
			pthread_mutex_unlock(&g_dialInst.instMtx);
		}
		break;
	}

	case HSVC_CAST_SCENE_SWITCH_DONE: {
		if (notify->sceneType == HSVC_CAST_SCENE_DIAL) {
			printf("%s(), line:%d. dial switch done.\n", __func__, __LINE__);
			sem_post(&g_dialInst.sceneSwitchSem);
		}
		break;
	}

	case HSVC_CAST_SCENE_SWITCH_FAIL: {
		if (notify->sceneType == HSVC_CAST_SCENE_DIAL) {
			printf("%s(), line:%d. dial switch fail.\n", __func__, __LINE__);
			g_dialInst.dialSwitchFail = true;
			sem_post(&g_dialInst.sceneSwitchSem);
		}
		break;
	}

	default:
		break;
	}
}

static void CastDialSceneSwitchInit(void)
{
	static int sceneSwitchInited = 0;
	Request request = {0};
	Topic topic = TOPIC_HSVC_CAST_SCENE_NOTIFY;

	if (sceneSwitchInited)
		return;

	g_dialInst.sceneId = SAMGR_GetIdentity(HSVC_CAST_SCENE_SERVICE, NULL);

	if (g_dialInst.sceneId.serviceId != INVALID_SESSION_ID) {
		HsvcCastSceneRegisterReq *req = (HsvcCastSceneRegisterReq *)calloc(1, sizeof(HsvcCastSceneRegisterReq));
		request.msgId = HSVC_CAST_SCENE_REGISTER_SVC;
		request.data = (void *)HSVC_CAST_SCENE_DIAL;
		SAMGR_SendRequest((const Identity *)&g_dialInst.sceneId, &request, NULL);
		Consumer c1 = { .identity = INVALID_IDENTITY, .Notify = CastDialSceneNotifyCallback };
		SAMGR_SubscribeTopic(&topic, &c1);
	}

	sceneSwitchInited = 1;
}

/**
 * @brief Switches the system scene to Dial.
 *
 * This function sends a request to the scene manager to switch to the Dial scene.
 * It waits for the switch to complete and handles potential failures.
 * @return Returns 0 on successful scene switch, -1 on failure or if a stop is in progress.
 */
static int CastDialSceneSwitch(void)
{
	Request request = {0};

	if (g_dialInst.sceneId.serviceId != INVALID_SESSION_ID) {
		pthread_mutex_lock(&g_dialInst.instMtx);

		if (g_dialInst.dialPlayStopping) {
			pthread_mutex_unlock(&g_dialInst.instMtx);
			return -1;
		}

		g_dialInst.dialPlaying = true;
		request.msgId = HSVC_CAST_SCENE_SWITCH_TO_DIAL;
		SAMGR_SendRequest((const Identity *)&g_dialInst.sceneId, &request, NULL);
		g_dialInst.dialSwitching = true;
		pthread_mutex_unlock(&g_dialInst.instMtx);
		sem_wait(&g_dialInst.sceneSwitchSem);

		g_dialInst.dialSwitching = false;
		if (g_dialInst.dialSwitchFail) {
			g_dialInst.dialSwitchFail = false;
			g_dialInst.dialPlaying = false;
			return -1;
		}
	}

	return 0;
}

static void CastDialGetAvInfoCallback(const Request *request, const Response *response)
{
	(void)request;

	if (!response || !response->data)
		return;

	HsvcAvGetAvInfoResp *avInfo = (HsvcAvGetAvInfoResp *)response->data;
	g_dialInst.dialMediaIsLive = avInfo->isLive ? true : false;
}

static void CastDialGetAvInfo(void)
{
	Request request = {
		.msgId = HSVC_AV_MSG_GET_AV_INFO,
		.len = 0,
		.data = NULL,
		.msgValue = (uint32)g_dialInst.avSessionId,
	};

	if (g_dialInst.avId.serviceId != INVALID_INDEX && g_dialInst.avSessionId != INVALID_SESSION_ID)
		SAMGR_SendRequestSync((const Identity *)&g_dialInst.avId, &request, CastDialGetAvInfoCallback);
}

static void CastDialGetDurationCallback(const Request *request, const Response *response)
{
	(void)request;

	if (response == NULL)
		return;
	Topic topic = TOPIC_HSVC_CAST_DIAL_NOTIFY;
	HsvcCastDialNotifyTopic notify;

	g_dialInst.dialMediaDuration = (uint32_t)response->data;
	notify.notifyType = HSVC_CAST_DIAL_NOTIFY_MEDIA_STATE_READY;
	SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
}

static int CastDialGetDuration(void)
{
	Request request = {
		.msgId = HSVC_AV_MSG_GET_DURATION,
		.len = 0,
		.data = NULL,
		.msgValue = (uint32)g_dialInst.avSessionId,
	};
	SAMGR_SendRequest((const Identity *)&g_dialInst.avId, &request, CastDialGetDurationCallback);
	return 0;
}

static void CastDialAVMsgTranslate(HsvcAvNotifyType avMsgType, HsvcCastDialNotifyTopic *notify)
{
	switch (avMsgType) {
	case HSVC_AV_NOTIFY_STATE_EOS: {
		notify->notifyType = HSVC_CAST_DIAL_NOTIFY_MEDIA_STATE_EOS;
		break;
	}

	case HSVC_AV_NOTIFY_READ_TIMEOUT: {
		notify->notifyType = HSVC_CAST_DIAL_NOTIFY_MEDIA_STATE_READ_TIMEOUT;
		break;
	}

	case HSVC_AV_NOTIFY_OPEN_FILE_FAILED:
	case HSVC_AV_NOTIFY_UNSUPPORT_FORMAT:
	case HSVC_AV_NOTIFY_ERR_UNDEFINED: {
		notify->notifyType = HSVC_CAST_DIAL_NOTIFY_MEDIA_STATE_NOT_SUPPORT;
		snprintf(notify->extraInfo, sizeof(notify->extraInfo), "%d-%d", avMsgType, 0);
		break;
	}

	default: {
		notify->notifyType = HSVC_CAST_DIAL_NOTIFY_MEDIA_STATE_EOS;
		break;
	}
	}
}

static void *CastDialAVEosThread(void *arg)
{
	Topic topic = TOPIC_HSVC_CAST_DIAL_NOTIFY;
	HsvcCastDialNotifyTopic notify;
	unsigned int opaque = (unsigned int)arg;
	unsigned short avNotifyType = (opaque >> 16) & 0xFFFF;
	unsigned short avPlayIdx = opaque & 0xFFFF;

	pthread_mutex_lock(&g_dialInst.instMtx);
	if (g_dialInst.avSessionId != INVALID_SESSION_ID && g_dialInst.avPlayIdx == avPlayIdx) {
		CastDialAVMsgTranslate(avNotifyType, &notify);
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		g_dialInst.dialPlaying = false;
		g_dialInst.dialMediaStatus = HCCAST_DIAL_STATUS_STOPPED;
		CastDialSendSceneStopPlayingMsg();
		if (!g_dialInst.phoneConnected) {
			CastDialAutoEnableP2p();
		}
	}
	pthread_mutex_unlock(&g_dialInst.instMtx);
	return NULL;
}

static int CastDialAVEosStartThread(unsigned int opaque)
{
	pthread_t tid;
	pthread_attr_t attr;
	pthread_attr_init(&attr);
	pthread_attr_setstacksize(&attr, CAST_DIAL_THREAD_STACK_SIZE);
	pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);

	pthread_create(&tid, &attr, CastDialAVEosThread, (void*)opaque);
	pthread_attr_destroy(&attr);
	return 0;
}

static void CastDialAVEosCallback(const Request *request, const Response *response)
{
	CastDialAVEosStartThread(request->opaque);
}

static int CastDialAVEos(HsvcAvNotifyType avMsgType, unsigned short avPlayIdx)
{
	unsigned int opaque = (avMsgType << 16) | avPlayIdx;

	Request request = {
		.msgId = HSVC_AV_MSG_STOP,
		.len = 0,
		.data = NULL,
		.opaque = (unsigned int)opaque,
		.msgValue = (uint32)g_dialInst.avSessionId,
	};
	SAMGR_SendRequest((const Identity *)&g_dialInst.avId, &request, CastDialAVEosCallback);
	return 0;
}

static void CastDialAVSeekCallback(const Request *request, const Response *response)
{
	(void)request;
	(void)response;
	g_dialInst.dialSeek = true;
}

static void CastDialAVSeek(unsigned int position, int sync)
{
	if (g_dialInst.dialMediaIsLive)
		return;

	Request request = {0};
	request.msgId = HSVC_AV_MSG_SEEK;
	request.msgValue = (uint32)g_dialInst.avSessionId;
	request.data = (void *)position;

	if (g_dialInst.avId.serviceId != INVALID_INDEX && g_dialInst.avSessionId != INVALID_SESSION_ID) {
		if (sync)
			SAMGR_SendRequestSync((const Identity *)&g_dialInst.avId, &request, CastDialAVSeekCallback);
		else
			SAMGR_SendRequest((const Identity *)&g_dialInst.avId, &request, CastDialAVSeekCallback);
	}
}

static void CastDialAVPauseCallback(const Request *request, const Response *response)
{
	(void)request;
	(void)response;
	g_dialInst.dialMediaStatus = HCCAST_DIAL_STATUS_PAUSED;
}

static void CastDialAVPause(int sync)
{
	if (g_dialInst.dialMediaIsLive)
		return;

	Request request = {0};
	request.msgId = HSVC_AV_MSG_PAUSE;
	request.msgValue = (uint32)g_dialInst.avSessionId;

	if (g_dialInst.avId.serviceId != INVALID_INDEX && g_dialInst.avSessionId != INVALID_SESSION_ID) {
		if (sync)
			SAMGR_SendRequestSync((const Identity *)&g_dialInst.avId, &request, CastDialAVPauseCallback);
		else
			SAMGR_SendRequest((const Identity *)&g_dialInst.avId, &request, CastDialAVPauseCallback);
	}
}

static void CastDialAVResumeCallback(const Request *request, const Response *response)
{
	(void)request;
	(void)response;
	g_dialInst.dialMediaStatus = HCCAST_DIAL_STATUS_PLAYING;
}

static void CastDialAVResume(int sync)
{
	if (g_dialInst.dialMediaIsLive)
		return;

	Request request = {0};
	request.msgId = HSVC_AV_MSG_RESUME;
	request.msgValue = (uint32)g_dialInst.avSessionId;

	if (g_dialInst.avId.serviceId != INVALID_INDEX && g_dialInst.avSessionId != INVALID_SESSION_ID) {
		if (sync)
			SAMGR_SendRequestSync((const Identity *)&g_dialInst.avId, &request, CastDialAVResumeCallback);
		else
			SAMGR_SendRequest((const Identity *)&g_dialInst.avId, &request, CastDialAVResumeCallback);
	}
}

static void CastDialAVGetPositionCallback(const Request *request, const Response *response)
{
	(void)request;
	uint32_t position = 0;
	if ((int)response->data < 0)
		return;
	position = (uint32_t)response->data;
	g_dialInst.dialMediaPosition = position;
}

static void CastDialAVGetPosition(int sync)
{
	Request request = {0};
	request.msgId = HSVC_AV_MSG_GET_POSITION;
	request.msgValue = (uint32)g_dialInst.avSessionId;

	if (g_dialInst.avId.serviceId != INVALID_INDEX && g_dialInst.avSessionId != INVALID_SESSION_ID) {
		if (sync)
			SAMGR_SendRequestSync((const Identity *)&g_dialInst.avId, &request, CastDialAVGetPositionCallback);
		else
			SAMGR_SendRequest((const Identity *)&g_dialInst.avId, &request, CastDialAVGetPositionCallback);
	}
}

static void CastDialAVNotifyCallback(Consumer *consumer, const Topic *topic, const Request *request)
{
	Topic castTopic = TOPIC_HSVC_CAST_DIAL_NOTIFY;
	HsvcCastDialNotifyTopic dialNotify;
	HsvcAvNotifyTopic *notify = (HsvcAvNotifyTopic *)request->data;
	unsigned short avPlayIdx = g_dialInst.avPlayIdx;
	(void)consumer;
	(void)topic;

	if (g_dialInst.avSessionId == INVALID_SESSION_ID || notify->sessionId != g_dialInst.avSessionId) {
		return;
	}

	switch (notify->notifyType) {
	case HSVC_AV_NOTIFY_STATE_PLAYING: {
		printf("%s(), line:%d. HSVC_AV_NOTIFY_STATE_PLAYING\n", __func__, __LINE__);
		dialNotify.notifyType = HSVC_CAST_DIAL_NOTIFY_MEDIA_STATE_PLAYING;
		SAMGR_Publish(&castTopic, (uint8_t *)&dialNotify, sizeof(dialNotify));
		break;
	}

	case HSVC_AV_NOTIFY_STATE_PAUSED: {
		printf("%s(), line:%d. HSVC_AV_NOTIFY_STATE_PAUSED\n", __func__, __LINE__);
		break;
	}

	case HSVC_AV_NOTIFY_STATE_READY: {
		printf("%s(), line:%d. HSVC_AV_NOTIFY_STATE_READY\n", __func__, __LINE__);
		CastDialGetDuration();
		break;
	}

	case HSVC_AV_NOTIFY_BUFFERING: {
		int percent = atoi(notify->extraInfo);
		if (percent < 100) {
			g_dialInst.dialMediaStatus = HCCAST_DIAL_STATUS_LOADING;
		} else {
			g_dialInst.dialMediaStatus = HCCAST_DIAL_STATUS_PLAYING;
		}
		memcpy(dialNotify.extraInfo, notify->extraInfo, sizeof(dialNotify.extraInfo));
		dialNotify.notifyType = HSVC_CAST_DIAL_NOTIFY_MEDIA_STATE_BUFFERING;
		SAMGR_Publish(&castTopic, (uint8_t *)&dialNotify, sizeof(dialNotify));
		break;
	}

	case HSVC_AV_NOTIFY_HTTP_FORBIDDEN:
	case HSVC_AV_NOTIFY_OPEN_FILE_FAILED:
	case HSVC_AV_NOTIFY_UNSUPPORT_FORMAT:
	case HSVC_AV_NOTIFY_ERR_UNDEFINED:
	case HSVC_AV_NOTIFY_READ_TIMEOUT:
	case HSVC_AV_NOTIFY_STATE_EOS: {
		printf("%s(), line:%d. HSVC_AV_NOTIFY_STATE_EOS type - %d\n", __func__, __LINE__, notify->notifyType);
		CastDialAVEos(notify->notifyType, avPlayIdx);
		break;
	}

	case HSVC_AV_NOTIFY_UNSUPPORT_ALL_VIDEO: {
		int codecId = 0;
		char codecStr[32] = { 0 };
		sscanf(notify->extraInfo, "Unsupport Video(%d)(%31[^)])", &codecId, codecStr);
		snprintf(dialNotify.extraInfo, sizeof(dialNotify.extraInfo), "%d-%d", notify->notifyType, codecId);
		dialNotify.notifyType = HSVC_CAST_DIAL_NOTIFY_MEDIA_STATE_UNSUPPORT_FORMAT;
		printf("[video-media]:no supported video track: %s\n", codecStr);
		SAMGR_Publish(&castTopic, (uint8_t *)&dialNotify, sizeof(dialNotify));
		break;
	}

	case HSVC_AV_NOTIFY_UNSUPPORT_ALL_AUDIO: {
		int codecId = 0;
		char codecStr[32] = { 0 };
		sscanf(notify->extraInfo, "Unsupport Audio(%d)(%31[^)])", &codecId, codecStr);
		snprintf(dialNotify.extraInfo, sizeof(dialNotify.extraInfo), "%d-%d", notify->notifyType, codecId);
		dialNotify.notifyType = HSVC_CAST_DIAL_NOTIFY_MEDIA_STATE_UNSUPPORT_FORMAT;
		printf("[video-media]:no supported audio track: %s\n", codecStr);
		SAMGR_Publish(&castTopic, (uint8_t *)&dialNotify, sizeof(dialNotify));
		break;
	}

	case HSVC_AV_NOTIFY_VIDEO_DECODE_ERR:
	case HSVC_AV_NOTIFY_AUDIO_DECODE_ERR: {
		snprintf(dialNotify.extraInfo, sizeof(dialNotify.extraInfo), "%d-%d", notify->notifyType, 0);
		dialNotify.notifyType = HSVC_CAST_DIAL_NOTIFY_MEDIA_STATE_UNSUPPORT_FORMAT;
		SAMGR_Publish(&castTopic, (uint8_t *)&dialNotify, sizeof(dialNotify));
		break;
	}

	default:
		break;
	}
}

static void CastDialSubscribeAVNotifyTopic(bool subscribe)
{
	Topic topic = TOPIC_HSVC_AV_NOTIFY;
	Consumer c1 = { .identity = INVALID_IDENTITY, .Notify = CastDialAVNotifyCallback };

	if (subscribe)
		SAMGR_SubscribeTopic(&topic, &c1);
	else
		SAMGR_UnsubscribeTopic(&topic, &c1);
}

static void CastDialMediaSetUriCallback(const Request *request, const Response *response)
{
	(void)request;
	(void)response;
	printf("[Dial][Set uri] done.\n");
}

/**
 * @brief Sets the media URI and starts playback.
 *
 * This function handles the entire process of starting a Dial playback session. It switches
 * the scene to Dial, prepares the AV player, parses the URI for audio/video streams,
 * sets player arguments, and creates the playback instance.
 * @param uri The media URI to be played. It can be in av://, a://+v://, or hls:// format.
 * @param metaInfo (Unused) Additional meta information.
 * @param meta (Unused) Additional metadata.
 */
static void CastDialMediaSetUri(const char *uri, void *metaInfo, const void *meta)
{
	(void)metaInfo;
	(void)meta;
	Topic topic = TOPIC_HSVC_CAST_DIAL_NOTIFY;
	HsvcCastDialNotifyTopic notify;
	int len = 0;
	HsvcAvCreateReq *req = NULL;

	printf("[Dial][Set uri]%s\n", uri);
	if (CastDialSceneSwitch() < 0) {
		return;
	}

	pthread_mutex_lock(&g_dialInst.instMtx);
	notify.notifyType = HSVC_CAST_DIAL_NOTIFY_MEDIA_PREPARE_START;
	SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
	CastDialWaitPlayStartReady();
	if (g_dialInst.closeSession) {
		pthread_mutex_unlock(&g_dialInst.instMtx);
		return;
	}

	CastDialDisableP2p();
	CastDialSetAspectMode(DIS_TV_16_9, DIS_PILLBOX, DIS_SCALE_ACTIVE_NEXTFRAME);
	g_dialInst.isCastPlayer = true;
	CastDialSetDisResetZoom();

	if (g_dialInst.avId.serviceId == INVALID_INDEX) {
		g_dialInst.avId = SAMGR_GetIdentity(HSVC_AV_SERVICE, NULL);
	}

	if (g_dialInst.avSessionId == INVALID_SESSION_ID) {
		g_dialInst.avSessionId = SAMGR_CreateSession("avplay");
		CastDialSubscribeAVNotifyTopic(true);

		Request request = {0};
		request.msgId = HSVC_AV_MSG_OPEN_SESSION;
		request.msgValue = (uint32)g_dialInst.avSessionId;
		SAMGR_SendRequest((const Identity *)&g_dialInst.avId, &request, NULL);
	}

	len = sizeof(HsvcAvCreateReq);
	char *a_url  = strstr(uri, "a://");
	char *v_url  = strstr(uri, "v://");
	char *av_url = strstr(uri, "av://");
	char *hls_url = strstr(uri, "hls://");
	const char *tmpUri = NULL;
	const char *tmpUri2nd = NULL;

	if (a_url && v_url) {
		*v_url = '\0';
		tmpUri  = v_url + strlen("v://");
		len += strlen(tmpUri);
		printf("video url:\n[%s]\n", tmpUri);
		tmpUri2nd = a_url + strlen("a://");
		len += strlen(tmpUri2nd);
		printf("audio url:\n[%s]\n", tmpUri2nd);
		req = (HsvcAvCreateReq *)calloc(1, len + 2);

		if (!req) {
			CastDialAutoEnableP2p();
			pthread_mutex_unlock(&g_dialInst.instMtx);
			return;
		}
		strcat(req->buf, tmpUri);
		req->offsetUri = sizeof(*req);
		strcat(req->buf + strlen(tmpUri) + 1, tmpUri2nd);
		req->offsetUri2nd = sizeof(*req) + strlen(tmpUri) + 1;
	} else if (hls_url) {
		tmpUri = uri + strlen("hls://");
		printf("hls url:\n[%s]\n", tmpUri);
		len += strlen(tmpUri);
		req = (HsvcAvCreateReq *)calloc(1, len + 1);
		strcat(req->buf, tmpUri);
		req->offsetUri = sizeof(*req);
	} else if (av_url) {
		tmpUri = uri + strlen("av://");
		printf("av url:\n[%s]\n", tmpUri);
		len += strlen(tmpUri);
		req = (HsvcAvCreateReq *)calloc(1, len + 1);
		strcat(req->buf, tmpUri);
		req->offsetUri = sizeof(*req);
	} else {
		printf("no url!\n\n");
		CastDialAutoEnableP2p();
		pthread_mutex_unlock(&g_dialInst.instMtx);
		return;
	}

	HsvcAvSetPlayerArgsReq *argsReq = (HsvcAvSetPlayerArgsReq *)calloc(1, sizeof(HsvcAvSetPlayerArgsReq));
	if (!argsReq) {
		CastDialAutoEnableP2p();
		pthread_mutex_unlock(&g_dialInst.instMtx);
		return;
	}

	*argsReq = HSVC_AV_SET_PLAYER_ARGS_REQ_DEFAULT_INITER;
	argsReq->closeVp = 1;
	argsReq->fillBlack = 0;
	argsReq->bufferingEnable = 1;
	argsReq->bufferingStart = 500;
	argsReq->bufferingEnd = 5000;
	argsReq->multiSrc = MULTI_DIS_DLNA;

	Request avArgsRequest = {0};
	avArgsRequest.msgId = HSVC_AV_MSG_SET_PLAYER_ARGS;
	avArgsRequest.msgValue = (uint32)g_dialInst.avSessionId;
	avArgsRequest.data = (void *)argsReq;
	avArgsRequest.len = sizeof(HsvcAvSetPlayerArgsReq);
	SAMGR_SendRequest((const Identity *)&g_dialInst.avId, &avArgsRequest, NULL);


	Request new_request = {
		.msgId = HSVC_AV_MSG_CREATE_AND_PLAY,
		.len = len,
		.data = req,
		.msgValue = (uint32)g_dialInst.avSessionId,
	};
	SAMGR_SendRequestSync((const Identity *)&g_dialInst.avId, &new_request, CastDialMediaSetUriCallback);
	CastDialPlayStateInit();
	g_dialInst.dialMediaStatus = HCCAST_DIAL_STATUS_LOADING;
	pthread_mutex_unlock(&g_dialInst.instMtx);
}

static int CastDialMediaPlay(void *param)
{
	(void)param;
	Topic topic = TOPIC_HSVC_CAST_DIAL_NOTIFY;
	HsvcCastDialNotifyTopic notify;
	CastDialAVResume(true);
	notify.notifyType = HSVC_CAST_DIAL_NOTIFY_MEDIA_STATE_PLAYING;
	SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
	return 0;
}

static int CastDialMediaPause(void)
{
	Topic topic = TOPIC_HSVC_CAST_DIAL_NOTIFY;
	HsvcCastDialNotifyTopic notify;
	CastDialAVPause(true);
	notify.notifyType = HSVC_CAST_DIAL_NOTIFY_MEDIA_STATE_PAUSED;
	SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
	return 0;
}

static int CastDialMediaSeek(unsigned long long positionMs)
{
	Topic topic = TOPIC_HSVC_CAST_DIAL_NOTIFY;
	HsvcCastDialNotifyTopic notify;
	int seekPosition = positionMs / 1000;

	printf("%s(Dial), line:%d. Seek position: %d\n", __func__, __LINE__, seekPosition);
	CastDialAVSeek(seekPosition, true);
	notify.seekPosition = seekPosition;
	notify.notifyType = HSVC_CAST_DIAL_NOTIFY_MEDIA_STATE_SEEK;
	SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
	return 0;
}

static int CastDialMediaStop(void)
{
	printf("[dial][Stop uri]\n");
	pthread_mutex_lock(&g_dialInst.instMtx);
	if (g_dialInst.avId.serviceId != INVALID_INDEX && g_dialInst.dialPlaying) {
		Request new_request = {
			.msgId = HSVC_AV_MSG_STOP,
			.len = 0,
			.data = NULL,
			.msgValue = (uint32)g_dialInst.avSessionId,
		};
		SAMGR_SendRequestSync((const Identity *)&g_dialInst.avId, &new_request, NULL);

		Topic topic = TOPIC_HSVC_CAST_DIAL_NOTIFY;
		HsvcCastDialNotifyTopic notify;
		notify.notifyType = HSVC_CAST_DIAL_NOTIFY_MEDIA_PREPARE_STOP;
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));

		g_dialInst.dialPlaying = false;
		g_dialInst.dialMediaStatus = HCCAST_DIAL_STATUS_STOPPED;
		g_dialInst.isCastPlayer = false;
		CastDialWaitPlayEndReady();
		CastDialSendSceneStopPlayingMsg();
		CastDialAutoEnableP2p();
		CastDialSetDisResetZoom();
	}
	pthread_mutex_unlock(&g_dialInst.instMtx);
	return 0;
}

static int CastDialMediaGetStatus(hccast_dial_state_e *status)
{
	if (g_dialInst.dialSeek) {
		if (status) *status = HCCAST_DIAL_STATUS_LOADING;
		g_dialInst.dialSeek = false;
	} else {
		if (status) *status = g_dialInst.dialMediaStatus;
	}
	return 0;
}

static int CastDialMediaGetPosition(uint64_t *durationMs, uint64_t *positionMs)
{
	CastDialAVGetPosition(false);

	if (positionMs) {
		*positionMs = (uint32_t)g_dialInst.dialMediaPosition * 1000;
	}

	if (durationMs) {
		*durationMs = (uint32_t)g_dialInst.dialMediaDuration * 1000;
	}

	return 0;
}

static int CastDialMediaGetVolume(int *volume)
{
	if (volume)
		*volume = g_dialInst.dialProperty.volume;

	return 0;
}

static int CastDialMediaSetvolume(int volume)
{
	Request request = {0};
	request.msgId = HSVC_PROPERTY_MSG_SET_CAST_AUDIO_OUTPUT_VOLUME;
	request.data = (void *)volume;
	SAMGR_SendRequest((const Identity *)&g_dialInst.propId, &request, NULL);

	request.msgId = HSVC_PROPERTY_MSG_SAVE;
	request.data = (void *)0;
	SAMGR_SendRequest((const Identity *)&g_dialInst.propId, &request, NULL);
	g_dialInst.dialProperty.volume = volume;
	return 0;
}

static int CastDialMediaGetMute(int *mute)
{
	if (mute) {
		if (g_dialInst.dialProperty.volume == 0)
			*mute = true;
		else
			*mute = false;
	}
	return 0;
}

static int CastDialMediaSetMute(int mute)
{
	static int backupVol = 0;
	Request request = {0};

	if (mute) {
		backupVol = g_dialInst.dialProperty.volume;
		g_dialInst.dialProperty.volume = 0;
		request.data = (void *)0;
		request.msgId = HSVC_PROPERTY_MSG_SET_CAST_AUDIO_OUTPUT_VOLUME;
		SAMGR_SendRequest((const Identity *)&g_dialInst.propId, &request, NULL);
	} else {
		if (g_dialInst.dialProperty.volume == 0) {
			request.data = (void *)backupVol;
			request.msgId = HSVC_PROPERTY_MSG_SET_CAST_AUDIO_OUTPUT_VOLUME;
			SAMGR_SendRequest((const Identity *)&g_dialInst.propId, &request, NULL);
		}
	}
	return 0;
}

static int CastDialMediaInit(void)
{
	return 0;
}

static void CastDialMediaDeinit(void)
{
}

/**
 * @brief Processes events from the hccast_dial service.
 *
 * This function acts as a callback to handle various events from the underlying Dial library,
 * such as connection status changes and user interactions. It translates these events into
 * system-wide notifications.
 * @param event The event type from hccast_dial_event_e.
 * @param param1 (Unused) First event parameter.
 * @param param2 Second event parameter, often carrying device connection info.
 * @return Returns 0.
 */
static int CastDialEventProcess(int event, void *param1, void *param2)
{
	(void) param1;
	(void) param2;
	Topic topic = TOPIC_HSVC_CAST_DIAL_NOTIFY;
	HsvcCastDialNotifyTopic notify;

	switch (event) {
	case HCCAST_DIAL_CTRL_INVALID_CERT: {
		printf("%s(), line:%d. HCCAST_dial_INVALID_CERT\n", __func__, __LINE__);
		g_dialInst.isDemo = true;
		notify.notifyType = HSVC_CAST_DIAL_NOTIFY_INVALID_CERT;
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		break;
	}

	case HCCAST_DIAL_CONN_CONNECTING: {
		printf("%s(), line:%d. HCCAST_dial_CONNECTING\n", __func__, __LINE__);
		Request request = {.msgId = HSVC_NETMGR_MSG_P2P_DISENABLE_AUTO, .len = 0, .data = NULL};
		SAMGR_SendRequest((const Identity *)&g_dialInst.netMgrId, &request, NULL);
		hccast_dial_device_conn_st *dev = (hccast_dial_device_conn_st *)param2;
		if (dev) {
			if (dev->userName && strlen(dev->userName) < sizeof(notify.deviceInfo.userName))
				snprintf(notify.deviceInfo.userName, sizeof(notify.deviceInfo.userName), "%s", dev->userName);

			if (dev->userAvatarUri && strlen(dev->userAvatarUri) < sizeof(notify.deviceInfo.userAvatarUri))
				snprintf(notify.deviceInfo.userAvatarUri, sizeof(notify.deviceInfo.userAvatarUri), "%s", dev->userAvatarUri);

			snprintf(notify.deviceInfo.name, sizeof(notify.deviceInfo.name), "%s", dev->device_name);
			snprintf(notify.deviceInfo.id, sizeof(notify.deviceInfo.id), "%s", dev->device_id);
		}
		notify.notifyType = HSVC_CAST_DIAL_NOTIFY_CONNECTING;
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		break;
	}

	case HCCAST_DIAL_CONN_CONNECTED: {
		printf("%s(), line:%d. HCCAST_dial_CONNECTED\n", __func__, __LINE__);
		size_t len = 0;
		g_dialInst.phoneConnected = true;
		notify.notifyType = HSVC_CAST_DIAL_NOTIFY_CONNECTED;
		hccast_dial_device_conn_st *dev = (hccast_dial_device_conn_st *)param2;
		if (dev) {
			if (dev->userName && strlen(dev->userName) < sizeof(notify.deviceInfo.userName))
				snprintf(notify.deviceInfo.userName, sizeof(notify.deviceInfo.userName), "%s", dev->userName);

			if (dev->userAvatarUri && strlen(dev->userAvatarUri) < sizeof(notify.deviceInfo.userAvatarUri))
				snprintf(notify.deviceInfo.userAvatarUri, sizeof(notify.deviceInfo.userAvatarUri), "%s", dev->userAvatarUri);

			snprintf(notify.deviceInfo.name, sizeof(notify.deviceInfo.name), "%s", dev->device_name);
			snprintf(notify.deviceInfo.id, sizeof(notify.deviceInfo.id), "%s", dev->device_id);
		}
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		break;
	}

	case HCCAST_DIAL_CONN_DISCONNECTED: {
		printf("%s(), line:%d. HCCAST_dial_DISCONNECTED\n", __func__, __LINE__);
		notify.notifyType = HSVC_CAST_DIAL_NOTIFY_DISCONNECTED;
		hccast_dial_device_conn_st *dev = (hccast_dial_device_conn_st *)param2;
		if (dev) {
			if (dev->userName && strlen(dev->userName) < sizeof(notify.deviceInfo.userName))
				snprintf(notify.deviceInfo.userName, sizeof(notify.deviceInfo.userName), "%s", dev->userName);

			if (dev->userAvatarUri && strlen(dev->userAvatarUri) < sizeof(notify.deviceInfo.userAvatarUri))
				snprintf(notify.deviceInfo.userAvatarUri, sizeof(notify.deviceInfo.userAvatarUri), "%s", dev->userAvatarUri);

			snprintf(notify.deviceInfo.name, sizeof(notify.deviceInfo.name), "%s", dev->device_name);
			snprintf(notify.deviceInfo.id, sizeof(notify.deviceInfo.id), "%s", dev->device_id);
		}
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		break;
	}

	case HCCAST_DIAL_CONN_DISCONNECTED_ALL: {
		int *flag = (int *)param2;
		g_dialInst.phoneConnected = false;
		printf("%s(), line:%d. HCCAST_dial_DISCONNECTED_ALL, flag: %d\n", __func__, __LINE__, *flag);
		if (flag && *flag == 1) { // 1: phone actively disconnects, 0: phone passively disconnects
			CastDialMediaStop();
			CastDialAutoEnableP2p();
		}
		notify.notifyType = HSVC_CAST_DIAL_NOTIFY_DISCONNECTED_ALL;
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		printf("%s(), line:%d. HCCAST_dial_DISCONNECTED_ALL\n", __func__, __LINE__);
		break;
	}

	case HCCAST_DIAL_CONN_CONNECTED_FAILED: {
		printf("%s(), line:%d. HCCAST_dial_CONNECTED_FAILED\n", __func__, __LINE__);
		notify.notifyType = HSVC_CAST_DIAL_NOTIFY_CONNECT_FAILED;
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		break;
	}

	case HCCAST_DIAL_USER_ADD_VIDEO: {
		printf("%s(), line:%d. HCCAST_dial_USER_ADD_VIDEO\n", __func__, __LINE__);
		notify.notifyType = HSVC_CAST_DIAL_NOTIFY_ADD_VIDEO;
		hccast_dial_device_conn_st *dev = (hccast_dial_device_conn_st *)param2;
		if (dev) {
			if (dev->userName && strlen(dev->userName) < sizeof(notify.deviceInfo.userName))
				snprintf(notify.deviceInfo.userName, sizeof(notify.deviceInfo.userName), "%s", dev->userName);

			if (dev->userAvatarUri && strlen(dev->userAvatarUri) < sizeof(notify.deviceInfo.userAvatarUri))
				snprintf(notify.deviceInfo.userAvatarUri, sizeof(notify.deviceInfo.userAvatarUri), "%s", dev->userAvatarUri);

			snprintf(notify.deviceInfo.name, sizeof(notify.deviceInfo.name), "%s", dev->device_name);
			snprintf(notify.deviceInfo.id, sizeof(notify.deviceInfo.id), "%s", dev->device_id);
		}
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		break;
	}

	case HCCAST_DIAL_USER_DEL_VIDEO: {
		printf("%s(), line:%d. HCCAST_dial_USER_REMOVE_VIDEO\n", __func__, __LINE__);
		notify.notifyType = HSVC_CAST_DIAL_NOTIFY_DEL_VIDEO;
		hccast_dial_device_conn_st *dev = (hccast_dial_device_conn_st *)param2;
		if (dev) {
			if (dev->userName && strlen(dev->userName) < sizeof(notify.deviceInfo.userName))
				snprintf(notify.deviceInfo.userName, sizeof(notify.deviceInfo.userName), "%s", dev->userName);

			if (dev->userAvatarUri && strlen(dev->userAvatarUri) < sizeof(notify.deviceInfo.userAvatarUri))
				snprintf(notify.deviceInfo.userAvatarUri, sizeof(notify.deviceInfo.userAvatarUri), "%s", dev->userAvatarUri);

			snprintf(notify.deviceInfo.name, sizeof(notify.deviceInfo.name), "%s", dev->device_name);
			snprintf(notify.deviceInfo.id, sizeof(notify.deviceInfo.id), "%s", dev->device_id);
		}
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		break;
	}

	case HCCAST_DIAL_USER_ADD_PLAYLIST: {
		printf("%s(), line:%d. HCCAST_dial_USER_ADD_PLAYLIST\n", __func__, __LINE__);
		notify.notifyType = HSVC_CAST_DIAL_NOTIFY_ADD_PLAYLIST;
		hccast_dial_device_conn_st *dev = (hccast_dial_device_conn_st *)param2;
		if (dev) {
			if (dev->userName && strlen(dev->userName) < sizeof(notify.deviceInfo.userName))
				snprintf(notify.deviceInfo.userName, sizeof(notify.deviceInfo.userName), "%s", dev->userName);

			if (dev->userAvatarUri && strlen(dev->userAvatarUri) < sizeof(notify.deviceInfo.userAvatarUri))
				snprintf(notify.deviceInfo.userAvatarUri, sizeof(notify.deviceInfo.userAvatarUri), "%s", dev->userAvatarUri);

			snprintf(notify.deviceInfo.name, sizeof(notify.deviceInfo.name), "%s", dev->device_name);
			snprintf(notify.deviceInfo.id, sizeof(notify.deviceInfo.id), "%s", dev->device_id);
		}
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		break;
	}

	case HCCAST_DIAL_USER_DEL_PLAYLIST: {
		printf("%s(), line:%d. HCCAST_dial_USER_REMOVE_PLAYLIST\n", __func__, __LINE__);
		notify.notifyType = HSVC_CAST_DIAL_NOTIFY_DEL_PLAYLIST;
		hccast_dial_device_conn_st *dev = (hccast_dial_device_conn_st *)param2;
		if (dev) {
			if (dev->userName && strlen(dev->userName) < sizeof(notify.deviceInfo.userName))
				snprintf(notify.deviceInfo.userName, sizeof(notify.deviceInfo.userName), "%s", dev->userName);

			if (dev->userAvatarUri && strlen(dev->userAvatarUri) < sizeof(notify.deviceInfo.userAvatarUri))
				snprintf(notify.deviceInfo.userAvatarUri, sizeof(notify.deviceInfo.userAvatarUri), "%s", dev->userAvatarUri);

			snprintf(notify.deviceInfo.name, sizeof(notify.deviceInfo.name), "%s", dev->device_name);
			snprintf(notify.deviceInfo.id, sizeof(notify.deviceInfo.id), "%s", dev->device_id);
		}
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		break;
	}

	default:
		break;
	}
}

static void CastDialPropertyNotifyCallback(Consumer *consumer, const Topic *topic, const Request *request)
{
	HsvcPropertyNotifyTopic *notify = (HsvcPropertyNotifyTopic *)request->data;
	(void)consumer;
	(void)topic;

	int16 msgType = notify->msgType;
	if (msgType == HSVC_PROPERTY_MSG_SET_AUDIO_OUTPUT_VOLUME
	    || msgType == HSVC_PROPERTY_MSG_SET_CAST_AUDIO_OUTPUT_VOLUME) {
		if (g_dialInst.dialProperty.volume != (int)notify->value) {
			g_dialInst.dialProperty.volume = (int)notify->value;
		}
	}
}

static void CastDialGetPropertyCallback(const Request *request, const Response *response)
{
	uint16_t msgId = request->msgId;
	if (msgId == HSVC_PROPERTY_MSG_GET_AUDIO_OUTPUT_VOLUME)
		g_dialInst.dialProperty.volume = (unsigned int)response->data;
}

static int CastDialInitProperty(void)
{
	if (g_dialInst.propId.serviceId == INVALID_INDEX) {
		g_dialInst.propId = SAMGR_GetIdentity(HSVC_PROPERTY_SERVICE, NULL);
		Topic topic = TOPIC_HSVC_PROPERTY_NOTIFY;
		Consumer c1 = { .identity = INVALID_IDENTITY, .Notify = CastDialPropertyNotifyCallback };
		SAMGR_SubscribeTopic(&topic, &c1);

		Request request = { 0 };
		request.msgId = HSVC_PROPERTY_MSG_GET_AUDIO_OUTPUT_VOLUME;
		SAMGR_SendRequestSync((const Identity *)&g_dialInst.propId, &request, CastDialGetPropertyCallback);
	}

	return 0;
}

static void CastDialNetmgrNotifyCallback(Consumer *consumer, const Topic *topic, const Request *request)
{
	HsvcNetMgrNotifyTopic *notify = (HsvcNetMgrNotifyTopic *)request->data;
	(void)consumer;
	(void)topic;
	int16 msgType = notify->notifyType;

	switch (msgType) {
	case HSVC_NETMGR_NOTIFY_WIFI_CONNECT_SUCCESS: {
		pthread_mutex_lock(&g_dialInst.svcMtx);
		if (g_dialInst.svcIsEnable && !hccast_dial_service_is_started()) {
			CastDialStartService();
		}
		pthread_mutex_unlock(&g_dialInst.svcMtx);
		break;
	}

	case HSVC_NETMGR_NOTIFY_DEVICE_REMOVED:
	case HSVC_NETMGR_NOTIFY_WIFI_DISCONNECTED:
	case HSVC_NETMGR_NOTIFY_WIFI_CONNECTING:
	case HSVC_NETMGR_NOTIFY_P2P_CONNECTING: {
		pthread_mutex_lock(&g_dialInst.svcMtx);
		if (g_dialInst.svcIsEnable && hccast_dial_service_is_started()) {
			pthread_attr_t attr;
			pthread_t tid;
			pthread_attr_init(&attr);
			pthread_attr_setstacksize(&attr, CAST_DIAL_THREAD_STACK_SIZE);
			pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
			pthread_create(&tid, &attr, CastDialStopServiceThread, NULL);
			pthread_attr_destroy(&attr);
		}
		pthread_mutex_unlock(&g_dialInst.svcMtx);
		break;
	}

	default:
		break;
	}
}

static void CastDialInitNetMgr(void)
{
	if (g_dialInst.netMgrId.serviceId == INVALID_INDEX) {
		g_dialInst.netMgrId = SAMGR_GetIdentity(HSVC_NETMGR_SERVICE, NULL);
		Topic topic = TOPIC_HSVC_NETMGR_NOTIFY;
		Consumer c1 = { .identity = INVALID_IDENTITY, .Notify = CastDialNetmgrNotifyCallback };
		SAMGR_SubscribeTopic(&topic, &c1);
	}
}

static void CastDialSetServiceParam(char *deviceName)
{
	hccast_dial_param_t dialParam = {0};
	struct dial_output mediaFuc;

	dialParam.output.init = CastDialMediaInit;
	dialParam.output.deinit = CastDialMediaDeinit;
	dialParam.output.set_uri = CastDialMediaSetUri;
	dialParam.output.play = CastDialMediaPlay;
	dialParam.output.pause = CastDialMediaPause;
	dialParam.output.seek = CastDialMediaSeek;
	dialParam.output.stop = CastDialMediaStop;
	dialParam.output.get_status = CastDialMediaGetStatus;
	dialParam.output.get_position = CastDialMediaGetPosition;
	dialParam.output.get_volume = CastDialMediaGetVolume;
	dialParam.output.set_volume = CastDialMediaSetvolume;
	dialParam.output.get_mute = CastDialMediaGetMute;
	dialParam.output.set_mute = CastDialMediaSetMute;
	snprintf(dialParam.svcname, sizeof(dialParam.svcname), "%s%s", deviceName, CAST_DIAL_SERVICE_SUFFIX);
	hccast_dial_service_set_param(&dialParam);
}

static void CastDialGetNetInfoCallback(const Request *request, const Response *response)
{
	(void)request;
	HsvcNetMgrNetInfo *resp = (HsvcNetMgrNetInfo *)response->data;
	Request req = {0};

	if (resp) {
		g_dialInst.isP2pOnlySupported = resp->isP2pOnlySupported;
		if (resp->state != HSVC_NETMGR_STATE_P2PSTA_CONNECTED \
		    && resp->state != HSVC_NETMGR_STATE_STA_CONNECTED \
		   ) {
			return;
		}

		Request request = {0};
		request.msgId = HSVC_NETMGR_MSG_DIAL_START_SVC;
		SAMGR_SendRequest((const Identity *)&g_dialInst.netMgrId, &request, NULL);

		CastDialSetServiceParam(resp->devName);
		hccast_dial_service_start();
	}
}

static int CastDialStartService(void)
{
	Request request = {0};

	CastDialInitProperty();
	CastDialSceneSwitchInit();
	CastDialInitNetMgr();

	request.msgId = HSVC_NETMGR_MSG_GET_NET_INFO;
	SAMGR_SendRequest((const Identity *)&g_dialInst.netMgrId, &request, CastDialGetNetInfoCallback);

	return 0;
}

static int CastDialStopService(void)
{
	hccast_dial_service_stop();
	Request request = {0};
	request.msgId = HSVC_NETMGR_MSG_DIAL_STOP_SVC;
	SAMGR_SendRequest((const Identity *)&g_dialInst.netMgrId, &request, NULL);
	return 0;
}

static void *CastDialStopServiceThread(void *arg)
{
	(void)arg;
	CastDialStopService();
	return NULL;
}

static int CastDialServiceInit(void)
{
	Topic topic = TOPIC_HSVC_CAST_DIAL_NOTIFY;
	SAMGR_AddTopic(&topic);
	CastDialInstanceInit();
	hccast_dial_service_init((hccast_dial_event_callback)CastDialEventProcess);
}

static void CastDialCloseSession(int32_t sessionId, void *cookie)
{
	(void)sessionId;
	(void)cookie;
	g_dialInst.closeSession = true;
	sem_post(&g_dialInst.stopPlaySem);
	sem_post(&g_dialInst.startPlaySem);
	sem_post(&g_dialInst.sceneSwitchSem);
	CastDialStopService();
	SAMGR_CloseSession(g_dialInst.avSessionId);
	g_dialInst.avSessionId = INVALID_SESSION_ID;
	g_dialInst.closeSession = false;
	g_dialInst.svcIsEnable = false;
	sem_destroy(&g_dialInst.stopPlaySem);
	sem_destroy(&g_dialInst.startPlaySem);
	sem_destroy(&g_dialInst.sceneSwitchSem);
}

static int CastDialOpenSession(int sessionId)
{
	if (sessionId == INVALID_SESSION_ID)
		return -EINVAL;

	sem_init(&g_dialInst.startPlaySem, 0, 0);
	sem_init(&g_dialInst.stopPlaySem, 0, 0);
	sem_init(&g_dialInst.sceneSwitchSem, 0, 0);

	Binder binder = {
		.OnSessionClosed = CastDialCloseSession,
		.cookie = NULL,
	};
	SAMGR_AddSessionBinder(sessionId, &binder, "CastDial");
	return 0;
}

static const char *GetName(Service *service)
{
	(void)service;
	return HSVC_CAST_DIAL_SERVICE;
}

static BOOL Initialize(Service *service, Identity identity)
{
	(void)service;
	(void)identity;
	CastDialServiceInit();
	return TRUE;
}

static BOOL MessageHandle(Service *service, Request *msg)
{
	int32_t sessionId = (int32_t)msg->msgValue;
	(void)service;

	switch (msg->msgId) {
	case HSVC_CAST_DIAL_MSG_OPEN_SESSION: {
		GetMultiDisSetting(MULTI_DIS_CAST_WIFI, &g_dialInst.disSetting);
		int ret = CastDialOpenSession(sessionId);
		Response response = { .data = (void *)ret, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_CAST_DIAL_MSG_START_SVC: {
		pthread_mutex_lock(&g_dialInst.svcMtx);
		g_dialInst.svcIsEnable = true;
		CastDialStartService();
		pthread_mutex_unlock(&g_dialInst.svcMtx);
		break;
	}

	case HSVC_CAST_DIAL_MSG_STOP_SVC: {
		pthread_mutex_lock(&g_dialInst.svcMtx);
		g_dialInst.svcIsEnable = false;
		CastDialStopService();
		pthread_mutex_unlock(&g_dialInst.svcMtx);
		break;
	}

	case HSVC_CAST_DIAL_MSG_STOP_PLAYING: {
		CastDialSceneStopPlaying();
		break;
	}

	case HSVC_CAST_DIAL_MSG_PAUSE_MEDIA: {
		CastDialAVPause(true);
		break;
	}

	case HSVC_CAST_DIAL_MSG_RESUME_MEDIA: {
		CastDialAVResume(true);
		break;
	}

	case HSVC_CAST_DIAL_MSG_SEEK_MEDIA: {
		printf("%s(Dial), line:%d. Seek position: %d\n", __func__, __LINE__, (int)msg->data);
		CastDialAVSeek((unsigned int)msg->data, false);
		break;
	}

	case HSVC_CAST_DIAL_MSG_GET_MEDIA_DURATION: {
		Response response = { .data = (void *)g_dialInst.dialMediaDuration, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_CAST_DIAL_MSG_GET_MEDIA_IS_LIVE: {
		CastDialGetAvInfo();
		Response response = { .data = (void *)(uintptr_t)(g_dialInst.dialMediaIsLive ? 1 : 0), .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_CAST_DIAL_MSG_GET_MEDIA_POSITION: {
		CastDialAVGetPosition(true);
		Response response = { .data = (void *)g_dialInst.dialMediaPosition, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_CAST_DIAL_MSG_TRIGGER_START_PLAY: {
		printf("%s(Dial), line:%d. Recv trigger start play.\n", __func__, __LINE__);
		sem_post(&g_dialInst.startPlaySem);
		break;
	}

	case HSVC_CAST_DIAL_MSG_TRIGGER_STOP_PLAY: {
		printf("%s(Dial), line:%d. Recv trigger stop play.\n", __func__, __LINE__);
		sem_post(&g_dialInst.stopPlaySem);
		break;
	}

	case HSVC_CAST_DIAL_MSG_IS_DEMO: {
		Response response = { .data = (void *)g_dialInst.isDemo, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_CAST_DIAL_MSG_GET_PLAY_STATUS: {
		Response response = { .data = (void *)g_dialInst.dialPlaying, .len = 0 };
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
	TaskConfig config = { LEVEL_HIGH, PRI_NORMAL, CAST_DIAL_THREAD_STACK_SIZE, 20, SINGLE_TASK };
	(void)service;
	return config;
}

static Service g_CastDialService = { GetName, Initialize, MessageHandle, GetTaskConfig };

static void Init(void)
{
	SAMGR_GetInstance()->RegisterService(&g_CastDialService);
	hsvc_log(HSVC_LL_INFO, "Register CAST dial Service");
}

SYSEX_SERVICE_INIT(Init);
