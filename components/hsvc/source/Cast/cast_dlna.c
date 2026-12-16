#include <dirent.h>
#include <errno.h>
#include <sys/stat.h>
#include <stdbool.h>
#include <stdlib.h>

#include <string.h>
#ifdef __linux__
#include <ctype.h>
#else
#include <linux/ctype.h>
#endif
#include <stdint.h>
#include <stdio.h>
#include <stddef.h>
#include <stdlib.h>
#include <unistd.h>
#include <pthread.h>
#include <semaphore.h>
#include <arpa/inet.h>

#include <log_inner.h>
#include <hsvc_av.h>
#include <hsvc_property.h>
#include <hsvc_cast_dlna.h>
#include <hsvc_net_mgr.h>
#include <hsvc_display_mgr.h>
#include <hsvc_com_inner.h>
#include "cast_scene.h"
#include "cast_qplay.h"
#include <hccast2/hccast_dlna.h>
#include <hudi/hudi_display.h>

#define CAST_DLNA_THREAD_STACK_SIZE         (0x2000)
#define CAST_DLNA_P2P_ENABLE_AUTO_TIMEOUT   (8000)
#define CAST_DLNA_SERVICE_SUFFIX            "_dlna"

static const char g_qplay_default_mid[] = "20260903";
static const char g_qplay_default_did[] = "hccast";
static const unsigned char g_qplay_default_psk[] = {
	0x00, 0x01, 0x02, 0x03,
	0x04, 0x05, 0x06, 0x07,
	0x08, 0x09, 0x0a, 0x0b,
	0x0c, 0x0d, 0x0e, 0x0f,
};

/**
 * @brief Starts the DLNA service.
 *
 * Initializes properties, scene switching, and network manager notifications.
 * It then retrieves network info and starts the hccast_dlna service if the network is ready.
 * @return Returns 0 on success.
 */
static int CastDlnaStartService(void);

/**
 * @brief Stops the DLNA service.
 *
 * Stops the hccast_dlna service and notifies the network manager.
 * @return Returns 0 on success.
 */
static int CastDlnaStopService(void);
static void *CastDlnaStopServiceThread(void *arg);
static int CastDlnaMediaStop(void);
static int CastDlnaQplayLoadCurrentTrack(void);

typedef struct {
	char ext[16];
	char mimeType[32];
	HsvcCastDlnaMediaType mediaType;
} DlnaMetaContentType;

typedef struct {
	int volume;
} DlnaProperty;

typedef struct {
	int32_t sessionId;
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
	bool dlnaPlayStopping;
	bool dlnaSwitching;
	bool dlnaSwitchFail;
	bool dlnaPlaying;
	bool svcIsEnable;
	bool closeSession;
	bool isP2pOnlySupported;
	unsigned int dlnaMediaDuration;
	unsigned int dlnaMediaPosition;
	bool dlnaMediaIsLive;
	unsigned short avPlayIdx;
	HsvcNetMgrState netState;
	DlnaProperty dlnaProperty;
	hccast_dlna_state_e dlnaMediaStatus;
	bool uriValid;
	HsvcMultiDisSetting disSetting;
	HsvcAvSetPlayerArgsReq playerArgs;

	char qplayMid[CAST_QPLAY_ID_LEN];
	char qplayDid[CAST_QPLAY_ID_LEN];
	unsigned char qplayPsk[CAST_QPLAY_PSK_MAX_LEN];
	int qplayPskLen;
	bool qplayTrackLoading;
} DlnaInstance;

static DlnaInstance g_dlnaInst = {0};

static void CastDlnaPublishNotify(HsvcCastDlnaNotifyTopic *notify, size_t len)
{
	if (notify == NULL) {
		return;
	}

	notify->sessionId = g_dlnaInst.sessionId;
	Topic topic = TOPIC_HSVC_CAST_DLNA_NOTIFY;
	SAMGR_Publish(&topic, (uint8_t *)notify, len);
}

static HsvcAvSetPlayerArgsReq CastDlnaDefaultPlayerArgs(void)
{
	HsvcAvSetPlayerArgsReq args = HSVC_AV_SET_PLAYER_ARGS_REQ_DEFAULT_INITER;
	args.previewEnable = true;
	args.closeVp = 1;
	args.fillBlack = 0;
	args.bufferingEnable = 1;
	args.bufferingStart = 500;
	args.bufferingEnd = 5000;
	args.disableAudio = 0;
	return args;
}

static const char g_mimeSupportList[][64] = {
	"audio/quicktime",
	"audio/mpegurl",
	"audio/mpeg",
	"audio/mpeg3",
	"audio/mp3",
	"audio/ogg",
	"audio/x-flac",
	"audio/x-mpegurl",
	"audio/x-aac",
	"application/ogg",
	"image/jpeg",
	"image/png",
	"video/avi",
	"video/mpeg",
	"video/flv",
	"video/quicktime",
	"video/mp4",
	"video/mkv",
	"video/MP2T",
	"video/x-mkv",
	"video/x-ms-wmv",
	"video/x-ms-avi",
	"video/x-flv",
	"video/x-ms-asf",
	"video/3gpp",
	"video/x-vnd.on2.vp8",
	"video/webm",
};

static DlnaMetaContentType g_MetaContentTypeList[] = {
	{ ".mpeg",      "video/mpeg",                  HSVC_CAST_DLNA_MEDIA_MOVIE },
	{ ".mkv",       "video/x-mkv",                 HSVC_CAST_DLNA_MEDIA_MOVIE },
	{ ".mkv",       "video/webm",                  HSVC_CAST_DLNA_MEDIA_MOVIE },
	{ ".ts",        "video/vnd.dlna.mpeg-tts",     HSVC_CAST_DLNA_MEDIA_MOVIE },
	{ ".mp4",       "video/x-ms-bye3",             HSVC_CAST_DLNA_MEDIA_MOVIE },
	{ ".3gpp",      "video/3gpp",                  HSVC_CAST_DLNA_MEDIA_MOVIE },
	{ ".avi",       "video/avi",                   HSVC_CAST_DLNA_MEDIA_MOVIE },
	{ ".flv",       "video/flv",                   HSVC_CAST_DLNA_MEDIA_MOVIE },
	{ ".wmv",       "video/x-ms-wmv",              HSVC_CAST_DLNA_MEDIA_MOVIE },
	{ ".mov",       "video/quicktime",             HSVC_CAST_DLNA_MEDIA_MOVIE },
	{ ".m4v",       "video/x-m4v",                 HSVC_CAST_DLNA_MEDIA_MOVIE },
	{ ".asf",       "video/x-ms-asf",              HSVC_CAST_DLNA_MEDIA_MOVIE },
	{ ".asf",       "video/x-ms-asf-plugin",       HSVC_CAST_DLNA_MEDIA_MOVIE },
	{ ".wvx",       "video/x-ms-wvx",              HSVC_CAST_DLNA_MEDIA_MOVIE },
	{ ".dat",       "video/mp2t",                  HSVC_CAST_DLNA_MEDIA_MOVIE },
	{ ".mp4",       "video/mp2p",                  HSVC_CAST_DLNA_MEDIA_MOVIE },
	{ ".mkv",       "video/x-matroska",            HSVC_CAST_DLNA_MEDIA_MOVIE },
	{ ".mp4",       "video/mp4",                   HSVC_CAST_DLNA_MEDIA_MOVIE },
	{ ".mkv",       "video/mkv",                   HSVC_CAST_DLNA_MEDIA_MOVIE },
	{ ".ts",        "video/MP2T",                  HSVC_CAST_DLNA_MEDIA_MOVIE },
	{ ".avi",       "video/x-ms-avi",              HSVC_CAST_DLNA_MEDIA_MOVIE },
	{ ".flv",       "video/x-flv",                 HSVC_CAST_DLNA_MEDIA_MOVIE },
	{ ".vp8",       "video/x-vnd.on2.vp8",         HSVC_CAST_DLNA_MEDIA_MOVIE },
	{ ".mpeg",      "application/vnd.apple.mpeg",  HSVC_CAST_DLNA_MEDIA_MOVIE },
	{ ".flv",       "video/*",                     HSVC_CAST_DLNA_MEDIA_MOVIE },
	{ ".mp4",       "video/*",                     HSVC_CAST_DLNA_MEDIA_MOVIE },
	{ ".mp4",       "application/vnd.app",         HSVC_CAST_DLNA_MEDIA_MOVIE },

	{ ".mp3",       "audio/mpeg",                  HSVC_CAST_DLNA_MEDIA_MUSIC },
	{ ".mp3",       "audio/mp3",                   HSVC_CAST_DLNA_MEDIA_MUSIC },
	{ ".ogg",       "audio/x-ogg",                 HSVC_CAST_DLNA_MEDIA_MUSIC },
	{ ".ogg",       "audio/ogg",                   HSVC_CAST_DLNA_MEDIA_MUSIC },
	{ ".aac",       "audio/x-aac",                 HSVC_CAST_DLNA_MEDIA_MUSIC },
	{ ".aac",       "audio/aac",                   HSVC_CAST_DLNA_MEDIA_MUSIC },
	{ ".aac",       "audio/quicktime",             HSVC_CAST_DLNA_MEDIA_MUSIC },
	{ ".wav",       "audio/wav",                   HSVC_CAST_DLNA_MEDIA_MUSIC },
	{ ".flac",      "audio/x-flac",                HSVC_CAST_DLNA_MEDIA_MUSIC },
	{ ".flac",      "audio/flac",                  HSVC_CAST_DLNA_MEDIA_MUSIC },
	{ ".m4a",       "audio/*",                     HSVC_CAST_DLNA_MEDIA_MUSIC },

	{ ".jpg",       "image/jpeg",                  HSVC_CAST_DLNA_MEDIA_PHOTO },
	{ ".jpeg",      "image/jpeg",                  HSVC_CAST_DLNA_MEDIA_PHOTO },
	{ ".png",       "image/png",                   HSVC_CAST_DLNA_MEDIA_PHOTO },
	{ ".photo",     "image/*",                     HSVC_CAST_DLNA_MEDIA_PHOTO },
};

static int CastDlnaInstanceInit(void)
{
	pthread_mutex_init(&g_dlnaInst.instMtx, NULL);
	pthread_mutex_init(&g_dlnaInst.svcMtx, NULL);
	g_dlnaInst.sessionId = INVALID_SESSION_ID;
	g_dlnaInst.avSessionId = INVALID_SESSION_ID;
	g_dlnaInst.avId.serviceId = INVALID_INDEX;
	g_dlnaInst.sceneId.serviceId = INVALID_INDEX;
	g_dlnaInst.propId.serviceId = INVALID_INDEX;
	g_dlnaInst.netMgrId.serviceId = INVALID_INDEX;
	g_dlnaInst.displayId.serviceId = INVALID_INDEX;
	g_dlnaInst.playerArgs = CastDlnaDefaultPlayerArgs();

	CastQplaySetAuthParam(g_qplay_default_mid, "hccast",
		g_qplay_default_psk, sizeof(g_qplay_default_psk));
	snprintf(g_dlnaInst.qplayMid, sizeof(g_dlnaInst.qplayMid), "%s", g_qplay_default_mid);
	snprintf(g_dlnaInst.qplayDid, sizeof(g_dlnaInst.qplayDid), "%s", g_qplay_default_did);
	memcpy(g_dlnaInst.qplayPsk, g_qplay_default_psk, sizeof(g_qplay_default_psk));
	g_dlnaInst.qplayPskLen = sizeof(g_qplay_default_psk);

	return 0;
}

static int CastDlnaPlayStateInit(void)
{
	g_dlnaInst.dlnaMediaDuration = 0;
	g_dlnaInst.dlnaMediaPosition = 0;
	g_dlnaInst.dlnaMediaIsLive = false;
	g_dlnaInst.dlnaMediaStatus = HCCAST_DLNA_STATUS_STOPPED;
	g_dlnaInst.avPlayIdx++;
	return 0;
}

static int CastDlnaWaitPlayStartReady(void)
{
	sem_wait(&g_dlnaInst.startPlaySem);
	printf("%s(), done.\n", __func__);
	return 0;
}

static int CastDlnaWaitPlayEndReady(void)
{
	sem_wait(&g_dlnaInst.stopPlaySem);
	printf("%s(), done.\n", __func__);
	return 0;
}

static void CastDlnaSetAspectMode(dis_tv_mode_e ratio, dis_mode_e disMode, dis_scale_avtive_mode_e activeMode)
{
	hudi_handle disHdl = NULL;

	if (hudi_display_open(&disHdl) == 0) {
		dis_aspect_mode_t aspect = {0};
		aspect.distype = g_dlnaInst.disSetting.disType;//DIS_TYPE_HD;
		aspect.layer = g_dlnaInst.disSetting.disLayer;
		aspect.tv_mode = ratio;
		aspect.dis_mode = disMode;
		aspect.active_mode = activeMode;
		hudi_display_aspect_set(disHdl, &aspect);
		hudi_display_close(disHdl);
	}
}

static void CastDlnaSetDisResetZoomCallback(const Request *request, const Response *response)
{
	(void) request;
	(void) response;
}

static void CastDlnaSetDisResetZoom(void)
{
	if (g_dlnaInst.displayId.serviceId == INVALID_INDEX) {
		g_dlnaInst.displayId = SAMGR_GetIdentity(HSVC_DISPLAYMGR_SERVICE, NULL);
	}

	if (g_dlnaInst.displayId.serviceId != INVALID_INDEX) {
		Request request = {0};
		request.msgId = HSVC_DISPLAYMGR_MSG_RESET_PLAYER_ZOOM_PARAM;
		SAMGR_SendRequestSync((const Identity *)&g_dlnaInst.displayId, &request, CastDlnaSetDisResetZoomCallback);
	}
}

static void CastDlnaDisableP2p(void)
{
	Request request = { .msgId = HSVC_NETMGR_MSG_P2P_DISENABLE_AUTO, .len = 0, .data = NULL, .msgValue = 0 };
	SAMGR_SendRequest((const Identity *)&g_dlnaInst.netMgrId, &request, NULL);
}

static void CastDlnaAutoEnableP2p(void)
{
	if (!g_dlnaInst.isP2pOnlySupported) {
		Request request = { .msgId = HSVC_NETMGR_MSG_P2P_ENABLE_AUTO, .len = 0, .data = (void *)CAST_DLNA_P2P_ENABLE_AUTO_TIMEOUT, .msgValue = 0 };
		SAMGR_SendRequest((const Identity *)&g_dlnaInst.netMgrId, &request, NULL);
	}
}

static void CastDlnaSendSceneStopPlayingMsg(void)
{
	if (g_dlnaInst.sceneId.serviceId != INVALID_SESSION_ID) {
		for (int i = 0; i < HSVC_CAST_SCENE_MAX; i++) {
			if (g_dlnaInst.sceneType[i]) {
				g_dlnaInst.sceneType[i] = 0;
				Request request = {0};
				request.msgId = HSVC_CAST_SCENE_STATE_DLNA_PLAY_STOPPED;
				request.data = (void *)i;
				SAMGR_SendRequest((const Identity *)&g_dlnaInst.sceneId, &request, NULL);
			}
		}
	}
}

static void *CastDlnaSceneStopPlayingThread(void *arg)
{
	(void) arg;
	pthread_mutex_lock(&g_dlnaInst.instMtx);
	if (g_dlnaInst.avId.serviceId != INVALID_INDEX && g_dlnaInst.dlnaPlaying) {
		Request new_request = {
			.msgId = HSVC_AV_MSG_STOP,
			.len = 0,
			.data = NULL,
			.msgValue = (uint32)g_dlnaInst.avSessionId,
		};
		SAMGR_SendRequestSync((const Identity *)&g_dlnaInst.avId, &new_request, NULL);

		HsvcCastDlnaNotifyTopic notify = { 0 };
		notify.notifyType = HSVC_CAST_DLNA_NOTIFY_MEDIA_PREPARE_STOP;
		CastDlnaPublishNotify(&notify, sizeof(notify));

		g_dlnaInst.dlnaMediaStatus = HCCAST_DLNA_STATUS_STOPPED;
		g_dlnaInst.dlnaPlaying = false;
		CastDlnaWaitPlayEndReady();
		CastDlnaSendSceneStopPlayingMsg();
	}

	g_dlnaInst.sceneStopTid = 0;
	g_dlnaInst.dlnaPlayStopping = false;
	CastDlnaAutoEnableP2p();
	pthread_mutex_unlock(&g_dlnaInst.instMtx);
	return NULL;
}

static int CastDlnaSceneStopPlaying(void)
{
	if (g_dlnaInst.sceneStopTid > 0) {
		printf("%s(), line:%d. Warn.\n", __func__, __LINE__);
		return 0;
	}

	g_dlnaInst.dlnaPlayStopping = true;

	pthread_attr_t attr;
	pthread_attr_init(&attr);
	pthread_attr_setstacksize(&attr, CAST_DLNA_THREAD_STACK_SIZE);
	pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
	pthread_create(&g_dlnaInst.sceneStopTid, &attr, CastDlnaSceneStopPlayingThread, NULL);
	pthread_attr_destroy(&attr);
	return 0;
}

static void CastDlnaSceneNotifyCallback(Consumer *consumer, const Topic *topic, const Request *request)
{
	HsvcCastSceneNotifyTopic *notify = (HsvcCastSceneNotifyTopic *)request->data;
	(void)consumer;
	(void)topic;

	switch (notify->notifyType) {
	case HSVC_CAST_SCENE_SWITCHING: {
		if (notify->sceneType != HSVC_CAST_SCENE_DLNA) {
			pthread_mutex_lock(&g_dlnaInst.instMtx);
			printf("%s(), line:%d. Switching type: %d\n", __func__, __LINE__, notify->sceneType);
			if (g_dlnaInst.dlnaSwitching) {
				printf("%s(), line:%d. Switching not stop playing.\n", __func__, __LINE__);
			} else {
				if (g_dlnaInst.dlnaPlaying) {
					g_dlnaInst.sceneType[notify->sceneType] = 1;
					CastDlnaSceneStopPlaying();
				} else {
					Request request = {0};
					request.msgId = HSVC_CAST_SCENE_STATE_DLNA_PLAY_STOPPED;
					request.data = (void *)notify->sceneType;
					SAMGR_SendRequest((const Identity *)&g_dlnaInst.sceneId, &request, NULL);
				}
			}
			pthread_mutex_unlock(&g_dlnaInst.instMtx);
		}

		switch (notify->sceneType) {
			case HSVC_CAST_SCENE_AIR: {
				hccast_dlna_service_set_playback_medium(HCCAST_PLAYBACK_MEDIUM_AIRCAST);
				break;
			}
			case HSVC_CAST_SCENE_DIAL: {
				hccast_dlna_service_set_playback_medium(HCCAST_PLAYBACK_MEDIUM_DIAL);
				break;
			}
			default: {
				break;
			}
		}

		break;
	}

	case HSVC_CAST_SCENE_SWITCH_DONE: {
		if (notify->sceneType == HSVC_CAST_SCENE_DLNA) {
			printf("%s(), line:%d. Dlna switch done.\n", __func__, __LINE__);
			sem_post(&g_dlnaInst.sceneSwitchSem);
		}
		break;
	}

	case HSVC_CAST_SCENE_SWITCH_FAIL: {
		if (notify->sceneType == HSVC_CAST_SCENE_DLNA) {
			printf("%s(), line:%d. Dlna switch fail.\n", __func__, __LINE__);
			g_dlnaInst.dlnaSwitchFail = true;
			sem_post(&g_dlnaInst.sceneSwitchSem);
		}
		break;
	}

	default:
		break;
	}
}

static void CastDlnaInitSceneSwitch(void)
{
	static int sceneSwitchInited = 0;
	Request request = {0};
	Topic topic = TOPIC_HSVC_CAST_SCENE_NOTIFY;

	if (sceneSwitchInited)
		return;

	g_dlnaInst.sceneId = SAMGR_GetIdentity(HSVC_CAST_SCENE_SERVICE, NULL);
	if (g_dlnaInst.sceneId.serviceId != INVALID_SESSION_ID) {
		HsvcCastSceneRegisterReq *req = (HsvcCastSceneRegisterReq *)calloc(1, sizeof(HsvcCastSceneRegisterReq));
		request.msgId = HSVC_CAST_SCENE_REGISTER_SVC;
		request.data = (void *)HSVC_CAST_SCENE_DLNA;
		SAMGR_SendRequest((const Identity *)&g_dlnaInst.sceneId, &request, NULL);
		Consumer c1 = { .identity = INVALID_IDENTITY, .Notify = CastDlnaSceneNotifyCallback };
		SAMGR_SubscribeTopic(&topic, &c1);
	}

	sceneSwitchInited = 1;
}

/**
 * @brief Switches the system scene to DLNA.
 *
 * Sends a request to the scene manager to switch to the DLNA scene and waits for completion.
 * Handles potential failures during the switch.
 * @return Returns 0 on successful scene switch, -1 on failure.
 */
static int CastDlnaSceneSwitch(void)
{
	Request request = {0};

	if (g_dlnaInst.sceneId.serviceId != INVALID_SESSION_ID) {
		pthread_mutex_lock(&g_dlnaInst.instMtx);
		if (g_dlnaInst.dlnaPlayStopping) {
			pthread_mutex_unlock(&g_dlnaInst.instMtx);
			return -1;
		}

		g_dlnaInst.dlnaPlaying = true;
		request.msgId = HSVC_CAST_SCENE_SWITCH_TO_DLNA;
		SAMGR_SendRequest((const Identity *)&g_dlnaInst.sceneId, &request, NULL);
		g_dlnaInst.dlnaSwitching = true;
		pthread_mutex_unlock(&g_dlnaInst.instMtx);
		sem_wait(&g_dlnaInst.sceneSwitchSem);

		g_dlnaInst.dlnaSwitching = false;
		if (g_dlnaInst.dlnaSwitchFail) {
			g_dlnaInst.dlnaSwitchFail = false;
			g_dlnaInst.dlnaPlaying = false;
			return -1;
		} else if (g_dlnaInst.closeSession) {
			g_dlnaInst.dlnaPlaying = false;
			return -1;
		}
	}

	return 0;
}

static void CastDlnaGetAvInfoCallback(const Request *request, const Response *response)
{
	(void)request;

	if (!response || !response->data)
		return;

	HsvcAvGetAvInfoResp *avInfo = (HsvcAvGetAvInfoResp *)response->data;
	g_dlnaInst.dlnaMediaIsLive = avInfo->isLive ? true : false;
}

static void CastDlnaGetAvInfo(void)
{
	Request request = {
		.msgId = HSVC_AV_MSG_GET_AV_INFO,
		.len = 0,
		.data = NULL,
		.msgValue = (uint32)g_dlnaInst.avSessionId,
	};

	if (g_dlnaInst.avId.serviceId != INVALID_INDEX && g_dlnaInst.avSessionId != INVALID_SESSION_ID)
		SAMGR_SendRequestSync((const Identity *)&g_dlnaInst.avId, &request, CastDlnaGetAvInfoCallback);
}

static void CastDlnaGetDurationCallback(const Request *request, const Response *response)
{
	(void)request;
	if (response == NULL)
		return;
	HsvcCastDlnaNotifyTopic notify = { 0 };

	g_dlnaInst.dlnaMediaDuration = (unsigned int)response->data;
	g_dlnaInst.dlnaMediaStatus = HCCAST_DLNA_STATUS_PLAYING;
	notify.notifyType = HSVC_CAST_DLNA_NOTIFY_MEDIA_STATE_READY;
	CastDlnaPublishNotify(&notify, sizeof(notify));
}

static int CastDlnaGetDuration(void)
{
	Request request = {
		.msgId = HSVC_AV_MSG_GET_DURATION,
		.len = 0,
		.data = NULL,
		.msgValue = (uint32)g_dlnaInst.avSessionId,
	};
	SAMGR_SendRequest((const Identity *)&g_dlnaInst.avId, &request, CastDlnaGetDurationCallback);
	return 0;
}

static void CastDlnaAVMsgTranslate(HsvcAvNotifyType avMsgType, HsvcCastDlnaNotifyTopic *notify)
{
	switch (avMsgType) {
	case HSVC_AV_NOTIFY_STATE_EOS: {
		notify->notifyType = HSVC_CAST_DLNA_NOTIFY_MEDIA_STATE_EOS;
		break;
	}

	case HSVC_AV_NOTIFY_READ_TIMEOUT: {
		notify->notifyType = HSVC_CAST_DLNA_NOTIFY_MEDIA_STATE_READ_TIMEOUT;
		break;
	}

	case HSVC_AV_NOTIFY_HTTP_FORBIDDEN:
	case HSVC_AV_NOTIFY_OPEN_FILE_FAILED:
	case HSVC_AV_NOTIFY_UNSUPPORT_FORMAT:
	case HSVC_AV_NOTIFY_ERR_UNDEFINED: {
		notify->notifyType = HSVC_CAST_DLNA_NOTIFY_MEDIA_STATE_NOT_SUPPORT;
		snprintf(notify->extraInfo, sizeof(notify->extraInfo), "%d-%d", avMsgType, 0);
		break;
	}

	default: {
		notify->notifyType = HSVC_CAST_DLNA_NOTIFY_MEDIA_STATE_EOS;
		break;
	}
	}
}

static void *CastDlnaAVEosThread(void *arg)
{
	HsvcCastDlnaNotifyTopic notify = { 0 };
	unsigned int opaque = (unsigned int)arg;
	unsigned short avNotifyType = (opaque >> 16) & 0xFFFF;
	unsigned short avPlayIdx = opaque & 0xFFFF;

	pthread_mutex_lock(&g_dlnaInst.instMtx);
	if (g_dlnaInst.avSessionId != INVALID_SESSION_ID && g_dlnaInst.avPlayIdx == avPlayIdx) {
		CastDlnaAVMsgTranslate((HsvcAvNotifyType)avNotifyType, &notify);
		CastDlnaPublishNotify(&notify, sizeof(notify));

		g_dlnaInst.dlnaPlaying = false;
		g_dlnaInst.dlnaMediaStatus = HCCAST_DLNA_STATUS_STOPPED;
		CastDlnaSendSceneStopPlayingMsg();
		CastDlnaAutoEnableP2p();
	}
	pthread_mutex_unlock(&g_dlnaInst.instMtx);
	return NULL;
}

static int CastDlnaAVEosStartThread(unsigned int opaque)
{
	pthread_t tid;
	pthread_attr_t attr;
	pthread_attr_init(&attr);
	pthread_attr_setstacksize(&attr, CAST_DLNA_THREAD_STACK_SIZE);
	pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);

	pthread_create(&tid, &attr, CastDlnaAVEosThread, (void*)opaque);
	pthread_attr_destroy(&attr);
	return 0;
}

static void CastDlnaAVEosCallback(const Request *request, const Response *response)
{
    CastDlnaAVEosStartThread(request->opaque);
}

static int CastDlnaAVEos(HsvcAvNotifyType avMsgType, unsigned short avPlayIdx)
{
	unsigned int opaque = (avMsgType << 16) | avPlayIdx;

	Request request = {
		.msgId = HSVC_AV_MSG_STOP,
		.len = 0,
		.data = NULL,
		.opaque = (unsigned int)opaque,
		.msgValue = (uint32)g_dlnaInst.avSessionId,
	};

	SAMGR_SendRequest((const Identity *)&g_dlnaInst.avId, &request, CastDlnaAVEosCallback);
	return 0;
}

static void CastDlnaAVSeekCallback(const Request *request, const Response *response)
{
	(void)request;
	(void)response;
}

static void CastDlnaAVSeek(unsigned int position, int sync)
{
	if (g_dlnaInst.dlnaMediaIsLive)
		return;

	Request request = {0};
	request.msgId = HSVC_AV_MSG_SEEK;
	request.msgValue = (uint32)g_dlnaInst.avSessionId;
	request.data = (void *)position;

	if (g_dlnaInst.avId.serviceId != INVALID_INDEX && g_dlnaInst.avSessionId != INVALID_SESSION_ID) {
		if (sync)
			SAMGR_SendRequestSync((const Identity *)&g_dlnaInst.avId, &request, CastDlnaAVSeekCallback);
		else
			SAMGR_SendRequestSync((const Identity *)&g_dlnaInst.avId, &request, CastDlnaAVSeekCallback);
	}
}

static void CastDlnaAVPauseCallback(const Request *request, const Response *response)
{
	(void)request;
	(void)response;
	g_dlnaInst.dlnaMediaStatus = HCCAST_DLNA_STATUS_PAUSED;
}

static void CastDlnaAVPause(int sync)
{
	if (g_dlnaInst.dlnaMediaIsLive)
		return;

	Request request = {0};
	request.msgId = HSVC_AV_MSG_PAUSE;
	request.msgValue = (uint32)g_dlnaInst.avSessionId;

	if (g_dlnaInst.avId.serviceId != INVALID_INDEX && g_dlnaInst.avSessionId != INVALID_SESSION_ID) {
		if (sync)
			SAMGR_SendRequestSync((const Identity *)&g_dlnaInst.avId, &request, CastDlnaAVPauseCallback);
		else
			SAMGR_SendRequest((const Identity *)&g_dlnaInst.avId, &request, CastDlnaAVPauseCallback);
	}
}

static void CastDlnaAVResumeCallback(const Request *request, const Response *response)
{
	(void)request;
	(void)response;
	g_dlnaInst.dlnaMediaStatus = HCCAST_DLNA_STATUS_PLAYING;
}

static void CastDlnaAVResume(int sync)
{
	if (g_dlnaInst.dlnaMediaIsLive)
		return;

	Request request = {0};
	request.msgId = HSVC_AV_MSG_RESUME;
	request.msgValue = (uint32)g_dlnaInst.avSessionId;

	if (g_dlnaInst.avId.serviceId != INVALID_INDEX && g_dlnaInst.avSessionId != INVALID_SESSION_ID) {
		if (sync)
			SAMGR_SendRequestSync((const Identity *)&g_dlnaInst.avId, &request, CastDlnaAVResumeCallback);
		else
			SAMGR_SendRequest((const Identity *)&g_dlnaInst.avId, &request, CastDlnaAVResumeCallback);
	}
}

static void CastDlnaAVGetPositionCallback(const Request *request, const Response *response)
{
	(void)request;
	(void)response;
	unsigned int position = 0;
	if ((int)response->data < 0)
		return;
	position = (unsigned int)response->data;
	g_dlnaInst.dlnaMediaPosition = position;
}

static void CastDlnaAVGetPosition(int sync)
{
	Request request = {0};
	request.msgId = HSVC_AV_MSG_GET_POSITION;
	request.msgValue = (uint32)g_dlnaInst.avSessionId;

	if (g_dlnaInst.avId.serviceId != INVALID_INDEX && g_dlnaInst.avSessionId != INVALID_SESSION_ID) {
		if (sync)
			SAMGR_SendRequestSync((const Identity *)&g_dlnaInst.avId, &request, CastDlnaAVGetPositionCallback);
		else
			SAMGR_SendRequest((const Identity *)&g_dlnaInst.avId, &request, CastDlnaAVGetPositionCallback);
	}
}

static void CastDlnaSendIntResponse(const Request *msg, int ret)
{
	if (msg == NULL) {
		return;
	}

	Response response = { .data = (void *)ret, .len = 0 };
	SAMGR_SendResponse(msg, &response);
}

typedef struct {
	Response response;
	bool hasResponse;
} CastDlnaForwardAvResult;

static void CastDlnaForwardAvResponseCallback(const Request *request, const Response *response)
{
	CastDlnaForwardAvResult *result = (CastDlnaForwardAvResult *)request->opaque;
	if (result == NULL || response == NULL) {
		return;
	}

	result->response.len = response->len;
	result->response.data = response->data;
	if (response->len > 0) {
		if (response->data == NULL) {
			return;
		}
		result->response.data = malloc(response->len);
		if (result->response.data == NULL) {
			result->response.len = 0;
			return;
		}
		memcpy(result->response.data, response->data, response->len);
	}
	result->hasResponse = true;
}

static int CastDlnaForwardAvRequest(const Request *origin, HsvcAvMsgType msgId, void *data)
{
	if (origin == NULL) {
		return -1;
	}
	if (g_dlnaInst.avId.serviceId == INVALID_INDEX || g_dlnaInst.avSessionId == INVALID_SESSION_ID) {
		CastDlnaSendIntResponse(origin, -1);
		return -1;
	}

	Request request = {0};
	CastDlnaForwardAvResult result = {0};
	request.msgId = msgId;
	request.msgValue = (uint32)g_dlnaInst.avSessionId;
	request.data = data;
	request.opaque = (void *)&result;
	SAMGR_SendRequestSync((const Identity *)&g_dlnaInst.avId, &request, CastDlnaForwardAvResponseCallback);
	if (result.hasResponse) {
		/* When len > 0, SAMGR owns result.response.data after SendResponse. */
		SAMGR_SendResponse(origin, &result.response);
	} else {
		CastDlnaSendIntResponse(origin, -1);
	}
	return 0;
}

static void CastDlnaPublishSubtitleNotify(const HsvcAvNotifyTopic *notify, HsvcCastDlnaNotifyType notifyType)
{
	if (notify == NULL) {
		return;
	}

	int subttSize = 0;
	if (notifyType == HSVC_CAST_DLNA_NOTIFY_SUBTITLE_ON && notify->subtt.size > 0) {
		subttSize = notify->subtt.size;
	}
	size_t payloadLen = offsetof(HsvcCastDlnaNotifyTopic, subtt.data) + subttSize;
	HsvcCastDlnaNotifyTopic *dlnaNotify = (HsvcCastDlnaNotifyTopic *)calloc(1, payloadLen);
	if (dlnaNotify == NULL) {
		return;
	}

	dlnaNotify->notifyType = notifyType;
	if (notifyType == HSVC_CAST_DLNA_NOTIFY_SUBTITLE_ON) {
		dlnaNotify->subtt.type = notify->subtt.type;
		dlnaNotify->subtt.width = notify->subtt.width;
		dlnaNotify->subtt.height = notify->subtt.height;
		dlnaNotify->subtt.size = subttSize;
		if (subttSize > 0 && notify->subtt.data != NULL) {
			memcpy(dlnaNotify->subtt.data, notify->subtt.data, subttSize);
		}
	}

	CastDlnaPublishNotify(dlnaNotify, payloadLen);
	free(dlnaNotify);
}

static void CastDlnaAVNotifyCallback(Consumer *consumer, const Topic *topic, const Request *request)
{
	HsvcCastDlnaNotifyTopic dlnaNotify = { 0 };
	HsvcAvNotifyTopic *notify = (HsvcAvNotifyTopic *)request->data;
	unsigned short avPlayIdx = g_dlnaInst.avPlayIdx;
	(void)consumer;
	(void)topic;

	if (g_dlnaInst.avSessionId == INVALID_SESSION_ID || notify->sessionId != g_dlnaInst.avSessionId) {
		return;
	}

	switch (notify->notifyType) {
	case HSVC_AV_NOTIFY_STATE_PLAYING: {
		printf("%s(), line:%d. HSVC_AV_NOTIFY_STATE_PLAYING\n", __func__, __LINE__);
		dlnaNotify.notifyType = HSVC_CAST_DLNA_NOTIFY_MEDIA_STATE_PLAYING;
		CastDlnaPublishNotify(&dlnaNotify, sizeof(dlnaNotify));
		break;
	}

	case HSVC_AV_NOTIFY_STATE_PAUSED: {
		printf("%s(), line:%d. HSVC_AV_NOTIFY_STATE_PAUSED\n", __func__, __LINE__);
		break;
	}

	case HSVC_AV_NOTIFY_STATE_READY: {
		printf("%s(), line:%d. HSVC_AV_NOTIFY_STATE_READY\n", __func__, __LINE__);
		CastDlnaGetDuration();
		break;
	}

	case HSVC_AV_NOTIFY_MEDIA_INFO_UPDATED: {
		dlnaNotify.notifyType = HSVC_CAST_DLNA_NOTIFY_MEDIA_INFO_UPDATED;
		CastDlnaPublishNotify(&dlnaNotify, sizeof(dlnaNotify));
		break;
	}

	case HSVC_AV_NOTIFY_BUFFERING: {
		memcpy(dlnaNotify.extraInfo, notify->extraInfo, sizeof(dlnaNotify.extraInfo));
		dlnaNotify.notifyType = HSVC_CAST_DLNA_NOTIFY_MEDIA_STATE_BUFFERING;
		CastDlnaPublishNotify(&dlnaNotify, sizeof(dlnaNotify));
		break;
	}

	case HSVC_AV_NOTIFY_SUBTITLE_OFF: {
		CastDlnaPublishSubtitleNotify(notify, HSVC_CAST_DLNA_NOTIFY_SUBTITLE_OFF);
		break;
	}

	case HSVC_AV_NOTIFY_SUBTITLE_ON: {
		CastDlnaPublishSubtitleNotify(notify, HSVC_CAST_DLNA_NOTIFY_SUBTITLE_ON);
		break;
	}

	case HSVC_AV_NOTIFY_HTTP_FORBIDDEN:
	case HSVC_AV_NOTIFY_OPEN_FILE_FAILED:
	case HSVC_AV_NOTIFY_UNSUPPORT_FORMAT:
	case HSVC_AV_NOTIFY_ERR_UNDEFINED:
	case HSVC_AV_NOTIFY_READ_TIMEOUT:
	case HSVC_AV_NOTIFY_STATE_EOS: {
		printf("%s(), line:%d. HSVC_AV_NOTIFY_STATE_EOS type - %d\n", __func__, __LINE__, notify->notifyType);
		CastDlnaAVEos(notify->notifyType, avPlayIdx);
		break;
	}

	case HSVC_AV_NOTIFY_UNSUPPORT_ALL_VIDEO: {
		int codecId = 0;
		char codecStr[32] = { 0 };
		sscanf(notify->extraInfo, "Unsupport Video(%d)(%31[^)])", &codecId, codecStr);
		snprintf(dlnaNotify.extraInfo, sizeof(dlnaNotify.extraInfo), "%d-%d", notify->notifyType, codecId);
		dlnaNotify.notifyType = HSVC_CAST_DLNA_NOTIFY_MEDIA_STATE_UNSUPPORT_FORMAT;
		printf("[video-media]:no supported video track: %s\n", codecStr);
		CastDlnaPublishNotify(&dlnaNotify, sizeof(dlnaNotify));
		break;
	}

	case HSVC_AV_NOTIFY_UNSUPPORT_ALL_AUDIO: {
		int codecId = 0;
		char codecStr[32] = { 0 };
		sscanf(notify->extraInfo, "Unsupport Audio(%d)(%31[^)])", &codecId, codecStr);
		snprintf(dlnaNotify.extraInfo, sizeof(dlnaNotify.extraInfo), "%d-%d", notify->notifyType, codecId);
		dlnaNotify.notifyType = HSVC_CAST_DLNA_NOTIFY_MEDIA_STATE_UNSUPPORT_FORMAT;
		printf("[video-media]:no supported audio track: %s\n", codecStr);
		CastDlnaPublishNotify(&dlnaNotify, sizeof(dlnaNotify));
		break;
	}

	case HSVC_AV_NOTIFY_VIDEO_DECODE_ERR:
	case HSVC_AV_NOTIFY_AUDIO_DECODE_ERR: {
		snprintf(dlnaNotify.extraInfo, sizeof(dlnaNotify.extraInfo), "%d-%d", notify->notifyType, 0);
		dlnaNotify.notifyType = HSVC_CAST_DLNA_NOTIFY_MEDIA_STATE_UNSUPPORT_FORMAT;
		CastDlnaPublishNotify(&dlnaNotify, sizeof(dlnaNotify));
		break;
	}

	default:
		break;
	}
}

static void CastDlnaSubscribeAVNotifyTopic(bool subscribe)
{
	Topic topic = TOPIC_HSVC_AV_NOTIFY;
	Consumer c1 = { .identity = INVALID_IDENTITY, .Notify = CastDlnaAVNotifyCallback };
	if (subscribe)
		SAMGR_SubscribeTopic(&topic, &c1);
	else
		SAMGR_UnsubscribeTopic(&topic, &c1);
}

/**
 * @brief Determines the media type from URI and metadata.
 *
 * Analyzes the URI and DLNA metadata string to determine if the content is
 * a movie, music, or photo.
 * @param uri The media URI.
 * @param meta The DLNA metadata string.
 * @return The determined media type (HsvcCastDlnaMediaType).
 */
static HsvcCastDlnaMediaType CastDlnaGetMediaType(const char *uri, const char *meta)
{
	HsvcCastDlnaMediaType mediaType = HSVC_CAST_DLNA_MEDIA_INVALID;
	unsigned int i = 0;
	char metaStr[32] = {0};

	if (meta == NULL)
		return mediaType;

	if (strstr(meta, "protocolInfo=\"http-get:") != NULL) {
		char *ptr = strstr(meta, "protocolInfo=\"");
		memset(metaStr, '\0', sizeof(metaStr));
		if (sscanf(ptr, "protocolInfo=\"%30[^\"]\"", metaStr) == 1) {
			for (i = 0; i < sizeof(g_MetaContentTypeList) / sizeof(DlnaMetaContentType); i++) {
				if (strcasestr(metaStr, g_MetaContentTypeList[i].mimeType)) {
					mediaType = g_MetaContentTypeList[i].mediaType;
					break;
				}
			}

			if (mediaType == HSVC_CAST_DLNA_MEDIA_INVALID) {
				if ((strstr(metaStr, "*:*/*:*") != NULL)) {
					mediaType = HSVC_CAST_DLNA_MEDIA_MOVIE;
				} else if (strstr(metaStr, "*:*:*") != NULL) {
					if (strstr(uri, ".mp3") != NULL)
						mediaType = HSVC_CAST_DLNA_MEDIA_MUSIC;
					else
						mediaType = HSVC_CAST_DLNA_MEDIA_MOVIE;
				} else if (strstr(uri, "rtsp://") != NULL || strstr(uri, "RTSP://") != NULL) {
					mediaType = HSVC_CAST_DLNA_MEDIA_MOVIE;
				} else {
					mediaType = HSVC_CAST_DLNA_MEDIA_MOVIE;
				}
			}
		}
	} else if (strstr(meta, "<upnp:class>") != NULL) {
		char *ptr = strstr(meta, "object.item.");
		memset(metaStr, '\0', sizeof(metaStr));
		if (sscanf(ptr, "object.item.%30[^<]", metaStr) == 1) {
			if (strcasestr(metaStr, "imageItem"))
				mediaType = HSVC_CAST_DLNA_MEDIA_PHOTO;
			else if (strcasestr(metaStr, "videoItem"))
				mediaType = HSVC_CAST_DLNA_MEDIA_MOVIE;
			else if (strcasestr(metaStr, "audioItem"))
				mediaType = HSVC_CAST_DLNA_MEDIA_MUSIC;
			else
				mediaType = HSVC_CAST_DLNA_MEDIA_MOVIE;
		}
	} else {
		mediaType = HSVC_CAST_DLNA_MEDIA_MOVIE;
		for (i = 0; i < sizeof(g_MetaContentTypeList) / sizeof(DlnaMetaContentType); i++) {
			if (strcasestr(uri, g_MetaContentTypeList[i].ext)) {
				mediaType = g_MetaContentTypeList[i].mediaType;
				break;
			}
		}
	}

	return mediaType;
}

static void IsValidUriFormAP(const Request *request, const Response *response)
{
	char *uri = (char *)request->data;
	char *host = malloc(256);
	if (!host) return;

	if (sscanf(uri, "%*[^:]://%255[^:/]", host) == 1 ||
	    sscanf(uri, "%*[^:]://%255[^:/]:%*d", host) == 1 ||
	    sscanf(uri, "%255[^:/]", host) == 1) {

		struct in_addr localAddr, localNetmask, uriAddr, uriNetwork, localNetwork;
		HsvcNetMgrNetInfo *netInfo = (HsvcNetMgrNetInfo *)response->data;
		inet_pton(AF_INET, netInfo->ap.ip, &localAddr);
		inet_pton(AF_INET, netInfo->ap.netmask, &localNetmask);

		g_dlnaInst.uriValid = ((inet_addr(host) & inet_addr(netInfo->ap.netmask)) == (inet_addr(netInfo->ap.ip)&inet_addr(netInfo->ap.netmask)));

		printf("uriValid: %d\n", g_dlnaInst.uriValid);
	}

	free(host);
	return;
}

static void CastDlnaMediaSetUriCallback(const Request *request, const Response *response)
{
	(void)request;
	(void)response;
	printf("[DLNA][Set uri] done.\n");
}

static void GetSystemZoomCallback(const Request *request, const Response *response)
{
	HsvcZoomInfo *zoomInfo = (HsvcZoomInfo*)response->data;
	HsvcAvSetPlayerArgsReq *args = (HsvcAvSetPlayerArgsReq *)request->opaque;
	args->srcArea = zoomInfo->srcRect;
	args->dstArea = zoomInfo->dstRect;
	args->multiSrc = MULTI_DIS_DLNA;
}

/**
 * @brief Sets the media URI for DLNA playback.
 *
 * This function orchestrates the process of starting a DLNA playback. It handles scene switching,
 * player initialization, URI validation, and media player creation.
 * @param uri The media URI to be played.
 * @param metaInfo (Unused) Additional meta information.
 * @param meta The DLNA metadata associated with the URI.
 */
static void CastDlnaMediaSetUri(const char *uri, void *metaInfo, const char *meta)
{
	(void)metaInfo;
	HsvcCastDlnaNotifyTopic notify = { 0 };
	int len = 0;

	printf("[DLNA][Set uri]%s\n", uri);

	if (strlen(uri) == 0)
		return;

	if (g_dlnaInst.netState == HSVC_NETMGR_STATE_P2PAP_MODE) {
		Request request = {0};
		request.msgId = HSVC_NETMGR_MSG_GET_NET_INFO;
		request.data = (void *)uri;
		Response response = {0};
		SAMGR_SendRequestSync((const Identity *)&g_dlnaInst.netMgrId, &request, IsValidUriFormAP);

		if (!g_dlnaInst.uriValid)
			return;
	}

	if (strstr(uri, "qplay://")) {
		CastQplaySetQueueId(uri);
		CastDlnaMediaStop();
		return;
	}
	if (!g_dlnaInst.qplayTrackLoading) {
		CastQplaySetQueueId("");
	}

	if (CastDlnaSceneSwitch() < 0) {
		return;
	}

	pthread_mutex_lock(&g_dlnaInst.instMtx);
	notify.notifyType = HSVC_CAST_DLNA_NOTIFY_MEDIA_PREPARE_START;
	notify.mediaType = CastDlnaGetMediaType(uri, meta);
	CastDlnaPublishNotify(&notify, sizeof(notify));
	CastDlnaWaitPlayStartReady();
	if (g_dlnaInst.closeSession) {
		pthread_mutex_unlock(&g_dlnaInst.instMtx);
		return;
	}

	CastDlnaDisableP2p();
	CastDlnaSetAspectMode(DIS_TV_16_9, DIS_PILLBOX, DIS_SCALE_ACTIVE_IMMEDIATELY);
	CastDlnaSetDisResetZoom();

	if (g_dlnaInst.avId.serviceId == INVALID_INDEX) {
		g_dlnaInst.avId = SAMGR_GetIdentity(HSVC_AV_SERVICE, NULL);
	}

	if (g_dlnaInst.avSessionId == INVALID_SESSION_ID) {
		g_dlnaInst.avSessionId = SAMGR_CreateSession("avplay");
		CastDlnaSubscribeAVNotifyTopic(true);

		Request request = {0};
		request.msgId = HSVC_AV_MSG_OPEN_SESSION;
		request.msgValue = (uint32)g_dlnaInst.avSessionId;
		SAMGR_SendRequest((const Identity *)&g_dlnaInst.avId, &request, NULL);
	}

	len = sizeof(HsvcAvSetPlayerArgsReq);
	HsvcAvSetPlayerArgsReq *argsReq = (HsvcAvSetPlayerArgsReq *)calloc(1, len);
	if (!argsReq) {
		CastDlnaAutoEnableP2p();
		pthread_mutex_unlock(&g_dlnaInst.instMtx);
		return;
	}

	*argsReq = g_dlnaInst.playerArgs;

	Request systemZoomRequest = {0};
	systemZoomRequest.msgId = HSVC_DISPLAYMGR_MSG_GET_SYSTEM_ZOOM;
	systemZoomRequest.opaque = (void *)argsReq;
	SAMGR_SendRequestSync((const Identity *)&g_dlnaInst.displayId, &systemZoomRequest, GetSystemZoomCallback);

	if (notify.mediaType == HSVC_CAST_DLNA_MEDIA_PHOTO)
		argsReq->imgDisHoldTime = 60 * 60 * 1000;

	Request avArgsRequest = {0};
	avArgsRequest.msgId = HSVC_AV_MSG_SET_PLAYER_ARGS;
	avArgsRequest.msgValue = (uint32)g_dlnaInst.avSessionId;
	avArgsRequest.data = (void *)argsReq;
	avArgsRequest.len = len;
	SAMGR_SendRequest((const Identity *)&g_dlnaInst.avId, &avArgsRequest, NULL);

	len = sizeof(HsvcAvCreateReq) + strlen(uri) + 1;
	HsvcAvCreateReq *req = (HsvcAvCreateReq *)calloc(1, len);
	if (!req) {
		CastDlnaAutoEnableP2p();
		pthread_mutex_unlock(&g_dlnaInst.instMtx);
		return;
	}
	req->offsetUri = sizeof(*req);
	strcat(req->buf, uri);

	Request avCreateRequest = {0};
	avCreateRequest.msgId = HSVC_AV_MSG_CREATE_AND_PLAY;
	avCreateRequest.msgValue = (uint32)g_dlnaInst.avSessionId;
	avCreateRequest.data = (void *)req;
	avCreateRequest.len = len;
	SAMGR_SendRequestSync((const Identity *)&g_dlnaInst.avId, &avCreateRequest, CastDlnaMediaSetUriCallback);
	CastDlnaPlayStateInit();
	g_dlnaInst.dlnaMediaStatus = HCCAST_DLNA_STATUS_BUFFERING;
	pthread_mutex_unlock(&g_dlnaInst.instMtx);
}

static void CastDlnaMediaSetNextUri(const char *uri, const char *meta)
{
	(void)uri;
	(void)meta;
}

static int CastDlnaMediaPlay(void *param)
{
	(void)param;
	HsvcCastDlnaNotifyTopic notify = { 0 };

	if (g_dlnaInst.dlnaMediaStatus == HCCAST_DLNA_STATUS_STOPPED) {
		return CastDlnaQplayLoadCurrentTrack();
	}

	CastDlnaAVResume(true);
	notify.notifyType = HSVC_CAST_DLNA_NOTIFY_MEDIA_STATE_PLAYING;
	CastDlnaPublishNotify(&notify, sizeof(notify));
	return 0;
}

static int CastDlnaMediaPause(void)
{
	HsvcCastDlnaNotifyTopic notify = { 0 };

	CastDlnaAVPause(true);
	notify.notifyType = HSVC_CAST_DLNA_NOTIFY_MEDIA_STATE_PAUSED;
	CastDlnaPublishNotify(&notify, sizeof(notify));
	return 0;
}

static int CastDlnaMediaSeek(unsigned long long positionNs)
{
	HsvcCastDlnaNotifyTopic notify = { 0 };
	int seekPosition = positionNs / 1000000000;

	printf("%s(Dlna), line:%d. Seek position: %d\n", __func__, __LINE__, seekPosition);
	CastDlnaAVSeek(seekPosition, true);
	notify.notifyType = HSVC_CAST_DLNA_NOTIFY_MEDIA_STATE_SEEK;
	notify.seekPosition = seekPosition;
	CastDlnaPublishNotify(&notify, sizeof(notify));

	return 0;
}

static int CastDlnaQplayLoadCurrentTrack(void)
{
	char *uri = NULL;
	int ret = CastQplayGetUri(&uri);
	if (ret < 0 || !uri || !uri[0]) {
		free(uri);
		return -1;
	}

	g_dlnaInst.qplayTrackLoading = true;
	CastDlnaMediaSetUri(uri, NULL, "");
	g_dlnaInst.qplayTrackLoading = false;
	free(uri);
	return 0;
}

static int CastDlnaMediaPlayNext(void)
{
	if (CastQplayPlayNext() < 0) {
		return -1;
	}

	return CastDlnaQplayLoadCurrentTrack();
}

static int CastDlnaMediaSeekNr(char *trackNr)
{
	if (!trackNr) {
		return -1;
	}

	CastDlnaMediaStop();
	if (CastQplayPlayNr(trackNr) < 0) {
		return -1;
	}

	return CastDlnaQplayLoadCurrentTrack();
}

static int CastDlnaMediaStop(void)
{
	char queueId[128] = {0};

	CastQplayGetQueueId(queueId, sizeof(queueId));
	if (strcmp(queueId, "Removed") == 0) {
		printf("[DLNA][Stop uri skip]\n");
		return 0;
	}

	printf("[DLNA][Stop uri]\n");

	pthread_mutex_lock(&g_dlnaInst.instMtx);
	if (g_dlnaInst.avId.serviceId != INVALID_INDEX && g_dlnaInst.dlnaPlaying) {
		Request new_request = {
			.msgId = HSVC_AV_MSG_STOP,
			.len = 0,
			.data = NULL,
			.msgValue = (uint32)g_dlnaInst.avSessionId,
		};
		SAMGR_SendRequestSync((const Identity *)&g_dlnaInst.avId, &new_request, NULL);

		HsvcCastDlnaNotifyTopic notify = { 0 };
		notify.notifyType = HSVC_CAST_DLNA_NOTIFY_MEDIA_PREPARE_STOP;
		CastDlnaPublishNotify(&notify, sizeof(notify));

		g_dlnaInst.dlnaPlaying = false;
		g_dlnaInst.dlnaMediaStatus = HCCAST_DLNA_STATUS_STOPPED;
		CastDlnaWaitPlayEndReady();
		CastDlnaSendSceneStopPlayingMsg();
		CastDlnaAutoEnableP2p();
	}

	pthread_mutex_unlock(&g_dlnaInst.instMtx);
	printf("[DLNA][Stop uri done]\n");
	return 0;
}

static int CastDlnaMediaGetStatus(int *status)
{
	if (status) {
		*status = (int)g_dlnaInst.dlnaMediaStatus;
	}

	return 0;
}

static int CastDlnaMediaGetPosition(unsigned long long *durationNs, unsigned long long *positionNs)
{
	CastDlnaAVGetPosition(false);

	if (positionNs) {
		*positionNs = (unsigned long long)g_dlnaInst.dlnaMediaPosition * 1000000000;
	}

	if (durationNs) {
		*durationNs = (unsigned long long)g_dlnaInst.dlnaMediaDuration * 1000000000;
	}

	return 0;
}

static int CastDlnaMediaGetVolume(int *volume)
{
	if (volume)
		*volume = g_dlnaInst.dlnaProperty.volume;
	return 0;
}

static int CastDlnaMediaSetvolume(int volume)
{
	Request request = {0};
	request.msgId = HSVC_PROPERTY_MSG_SET_CAST_AUDIO_OUTPUT_VOLUME;
	request.data = (void *)volume;
	SAMGR_SendRequest((const Identity *)&g_dlnaInst.propId, &request, NULL);

	request.msgId = HSVC_PROPERTY_MSG_SAVE;
	request.data = (void *)0;
	SAMGR_SendRequest((const Identity *)&g_dlnaInst.propId, &request, NULL);
	g_dlnaInst.dlnaProperty.volume = volume;
	return 0;
}

static int CastDlnaMediaGetMute(int *mute)
{
	if (mute) {
		if (g_dlnaInst.dlnaProperty.volume == 0)
			*mute = true;
		else
			*mute = false;
	}
	return 0;
}

static int CastDlnaMediaSetMute(int mute)
{
	static int backupVol = 0;
	Request request = {0};

	if (mute) {
		backupVol = g_dlnaInst.dlnaProperty.volume;
		g_dlnaInst.dlnaProperty.volume = 0;
		request.data = (void *)0;
		request.msgId = HSVC_PROPERTY_MSG_SET_CAST_AUDIO_OUTPUT_VOLUME;
		SAMGR_SendRequest((const Identity *)&g_dlnaInst.propId, &request, NULL);
	} else {
		if (g_dlnaInst.dlnaProperty.volume == 0) {
			request.data = (void *)backupVol;
			request.msgId = HSVC_PROPERTY_MSG_SET_CAST_AUDIO_OUTPUT_VOLUME;
			SAMGR_SendRequest((const Identity *)&g_dlnaInst.propId, &request, NULL);
		}
	}
	return 0;
}

static int CastDlnaMediaInit(void)
{
	int mineNum = sizeof(g_mimeSupportList) / sizeof(g_mimeSupportList[0]);
	hccast_dlna_mime_init(mineNum, g_mimeSupportList);
	return 0;
}

static void CastDlnaMediaDeinit(void)
{

}

/**
 * @brief Processes events from the hccast_dlna service.
 *
 * This callback handles events from the underlying DLNA library.
 * @param event The event type.
 * @param param1 (Unused) First event parameter.
 * @param param2 (Unused) Second event parameter.
 * @return Returns 0.
 */
static int CastDlnaEventProcess(int event, void *param1, void *param2)
{
	(void)param1;
	(void)param2;

	switch (event) {
	case HCCAST_DLNA_INVALID_CERT: {
		printf("%s(), line:%d. HCCAST_DLNA_INVALID_CERT\n", __func__, __LINE__);
		break;
	}

	default:
		break;
	}
	return 0;
}

static void CastDlnaPropertyNotifyCallback(Consumer *consumer, const Topic *topic, const Request *request)
{
	HsvcPropertyNotifyTopic *notify = (HsvcPropertyNotifyTopic *)request->data;
	(void)consumer;
	(void)topic;

	int16 msgType = notify->msgType;
	if (msgType == HSVC_PROPERTY_MSG_SET_AUDIO_OUTPUT_VOLUME
	    || msgType == HSVC_PROPERTY_MSG_SET_CAST_AUDIO_OUTPUT_VOLUME) {
		if (g_dlnaInst.dlnaProperty.volume != (int)notify->value) {
			g_dlnaInst.dlnaProperty.volume = (int)notify->value;
		}
	}
}

static void CastDlnaGetPropertyCallback(const Request *request, const Response *response)
{
	uint16_t msgId = request->msgId;
	if (msgId == HSVC_PROPERTY_MSG_GET_AUDIO_OUTPUT_VOLUME)
		g_dlnaInst.dlnaProperty.volume = (int)response->data;
}

static int CastDlnaInitProperty(void)
{
	if (g_dlnaInst.propId.serviceId == INVALID_INDEX) {
		g_dlnaInst.propId = SAMGR_GetIdentity(HSVC_PROPERTY_SERVICE, NULL);
		Topic topic = TOPIC_HSVC_PROPERTY_NOTIFY;
		Consumer c1 = { .identity = INVALID_IDENTITY, .Notify = CastDlnaPropertyNotifyCallback };
		SAMGR_SubscribeTopic(&topic, &c1);

		Request request = { 0 };
		request.msgId = HSVC_PROPERTY_MSG_GET_AUDIO_OUTPUT_VOLUME;
		SAMGR_SendRequestSync((const Identity *)&g_dlnaInst.propId, &request, CastDlnaGetPropertyCallback);
	}

	return 0;
}

static void *CastDlnaHostapUpdateThread(void *arg)
{
	int num = (int)arg;
	pthread_mutex_lock(&g_dlnaInst.svcMtx);
	printf("%s(), line:%d: num: %d\n", __func__, __LINE__, num);
	if (num) {
		if (g_dlnaInst.svcIsEnable && !hccast_dlna_service_is_started()) {
			CastDlnaStartService();
		}
	} else {
		if (g_dlnaInst.svcIsEnable && hccast_dlna_service_is_started()) {
			CastDlnaStopService();
		}
	}
	pthread_mutex_unlock(&g_dlnaInst.svcMtx);
	return NULL;
}

static void CastDlnaHostapUpdate(int num)
{
	pthread_t tid;
	pthread_attr_t attr;
	pthread_attr_init(&attr);
	pthread_attr_setstacksize(&attr, CAST_DLNA_THREAD_STACK_SIZE);
	pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
	pthread_create(&tid, &attr, CastDlnaHostapUpdateThread, (void *)num);
	pthread_attr_destroy(&attr);
}

static void CastDlnaNetmgrNotifyCallback(Consumer *consumer, const Topic *topic, const Request *request)
{
	HsvcNetMgrNotifyTopic *notify = (HsvcNetMgrNotifyTopic *)request->data;
	(void)consumer;
	(void)topic;
	int16 msgType = notify->notifyType;

	switch (msgType) {
	case HSVC_NETMGR_NOTIFY_HOSTAP_UPDATE_STA_NUM: {
		CastDlnaHostapUpdate(notify->value);
		break;
	}
	case HSVC_NETMGR_NOTIFY_WIFI_CONNECT_SUCCESS: {
		pthread_mutex_lock(&g_dlnaInst.svcMtx);
		if (g_dlnaInst.svcIsEnable && !hccast_dlna_service_is_started()) {
			CastDlnaStartService();
		}
		pthread_mutex_unlock(&g_dlnaInst.svcMtx);
		break;
	}
	case HSVC_NETMGR_NOTIFY_DEVICE_REMOVED:
	case HSVC_NETMGR_NOTIFY_WIFI_DISCONNECTED:
	case HSVC_NETMGR_NOTIFY_WIFI_CONNECTING: // include timeout, failed, etc.
	case HSVC_NETMGR_NOTIFY_P2P_CONNECTING: {
		pthread_mutex_lock(&g_dlnaInst.svcMtx);
		if (g_dlnaInst.svcIsEnable && hccast_dlna_service_is_started()) {
			pthread_t tid;
			pthread_attr_t attr;
			pthread_attr_init(&attr);
			pthread_attr_setstacksize(&attr, CAST_DLNA_THREAD_STACK_SIZE);
			pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
			pthread_create(&tid, &attr, CastDlnaStopServiceThread, NULL);
			pthread_attr_destroy(&attr);
		}
		pthread_mutex_unlock(&g_dlnaInst.svcMtx);
		break;
	}
	default:
		break;
	}
}

static void CastDlnaInitNetMgrNotify(void)
{
	if (g_dlnaInst.netMgrId.serviceId == INVALID_INDEX) {
		g_dlnaInst.netMgrId = SAMGR_GetIdentity(HSVC_NETMGR_SERVICE, NULL);
		Topic topic = TOPIC_HSVC_NETMGR_NOTIFY;
		Consumer c1 = { .identity = INVALID_IDENTITY, .Notify = CastDlnaNetmgrNotifyCallback };
		SAMGR_SubscribeTopic(&topic, &c1);
	}
}

static void CastDlnaUpdateQplayAuth()
{
	CastQplaySetAuthParam(g_dlnaInst.qplayMid, g_dlnaInst.qplayDid,
		g_dlnaInst.qplayPsk, g_dlnaInst.qplayPskLen);
}

static void CastDlnaSetServiceParam(char *deviceName, char *ifname)
{
	hccast_dlna_param_t dlnaParam = {0};

	dlnaParam.output.init = CastDlnaMediaInit;
	dlnaParam.output.deinit = CastDlnaMediaDeinit;
	dlnaParam.output.set_uri = CastDlnaMediaSetUri;
	dlnaParam.output.set_next_uri = CastDlnaMediaSetNextUri;
	dlnaParam.output.play = CastDlnaMediaPlay;
	dlnaParam.output.play_next = CastDlnaMediaPlayNext;
	dlnaParam.output.pause = CastDlnaMediaPause;
	dlnaParam.output.seek = CastDlnaMediaSeek;
	dlnaParam.output.seek_nr = CastDlnaMediaSeekNr;
	dlnaParam.output.stop = CastDlnaMediaStop;
	dlnaParam.output.get_status = CastDlnaMediaGetStatus;
	dlnaParam.output.get_position = CastDlnaMediaGetPosition;
	dlnaParam.output.get_volume = CastDlnaMediaGetVolume;
	dlnaParam.output.set_volume = CastDlnaMediaSetvolume;
	dlnaParam.output.get_mute = CastDlnaMediaGetMute;
	dlnaParam.output.set_mute = CastDlnaMediaSetMute;
	dlnaParam.output_qplay = output_qplay;

	CastDlnaUpdateQplayAuth();
	strncpy(dlnaParam.ifname, ifname, sizeof(dlnaParam.ifname));
	snprintf(dlnaParam.svcname, sizeof(dlnaParam.svcname), "%s%s", deviceName, CAST_DLNA_SERVICE_SUFFIX);
	hccast_dlna_service_set_param(&dlnaParam);
}

static void CastDlnaGetNetInfoCallback(const Request *request, const Response *response)
{
	(void)request;
	HsvcNetMgrNetInfo *resp = (HsvcNetMgrNetInfo *)response->data;
	char ifname[32] = {0};

	if (resp) {
		Request request = {0};
		g_dlnaInst.isP2pOnlySupported = resp->isP2pOnlySupported;
		if (resp->state != HSVC_NETMGR_STATE_P2PAP_MODE \
		    && resp->state != HSVC_NETMGR_STATE_P2PSTA_CONNECTED \
		    && resp->state != HSVC_NETMGR_STATE_AP_MODE \
		    && resp->state != HSVC_NETMGR_STATE_STA_CONNECTED \
		   ) {
			request.msgId = HSVC_NETMGR_MSG_DLNA_START_SVC;
			SAMGR_SendRequest((const Identity *)&g_dlnaInst.netMgrId, &request, NULL);
			return;
		}

		if ((resp->state == HSVC_NETMGR_STATE_AP_MODE \
		     || resp->state == HSVC_NETMGR_STATE_P2PAP_MODE) \
		    && resp->ap.staNum == 0) {
			return;
		}

		if (resp->state == HSVC_NETMGR_STATE_AP_MODE \
		    || resp->state == HSVC_NETMGR_STATE_P2PAP_MODE) {
			snprintf(ifname, sizeof(ifname), "%s", resp->ap.ifname);
		} else {
			snprintf(ifname, sizeof(ifname), "%s", resp->sta.ifname);
		}

		request.msgId = HSVC_NETMGR_MSG_DLNA_START_SVC;
		SAMGR_SendRequest((const Identity *)&g_dlnaInst.netMgrId, &request, NULL);

		CastDlnaSetServiceParam(resp->devName, ifname);
		g_dlnaInst.netState = resp->state;
		hccast_dlna_service_start();
	}
}

static int CastDlnaStartService()
{
	Request request = {0};

	CastDlnaInitProperty();
	CastDlnaInitSceneSwitch();
	CastDlnaInitNetMgrNotify();

	request.msgId = HSVC_NETMGR_MSG_GET_NET_INFO;
	SAMGR_SendRequest((const Identity *)&g_dlnaInst.netMgrId, &request, CastDlnaGetNetInfoCallback);
	return 0;
}

static int CastDlnaStopService(void)
{
	CastQplayClearQueue();
	hccast_dlna_service_stop();
	Request request = {0};
	request.msgId = HSVC_NETMGR_MSG_DLNA_STOP_SVC;
	SAMGR_SendRequest((const Identity *)&g_dlnaInst.netMgrId, &request, NULL);
	return 0;
}

static void *CastDlnaStopServiceThread(void *arg)
{
	(void)arg;
	CastDlnaStopService();
	return NULL;
}

static int CastDlnaServiceInit(void)
{
	Topic topic = TOPIC_HSVC_CAST_DLNA_NOTIFY;
	SAMGR_AddTopic(&topic);
	CastDlnaInstanceInit();
	hccast_dlna_service_init((hccast_dlna_event_callback)CastDlnaEventProcess);
}

static void CastDlnaCloseSession(int32_t sessionId, void *cookie)
{
	(void)sessionId;
	(void)cookie;
	g_dlnaInst.closeSession = true;
	sem_post(&g_dlnaInst.stopPlaySem);
	sem_post(&g_dlnaInst.startPlaySem);
	sem_post(&g_dlnaInst.sceneSwitchSem);
	CastDlnaStopService();
	SAMGR_CloseSession(g_dlnaInst.avSessionId);
	g_dlnaInst.avSessionId = INVALID_SESSION_ID;
	g_dlnaInst.closeSession = false;
	g_dlnaInst.svcIsEnable = false;
	g_dlnaInst.sessionId = INVALID_SESSION_ID;
	sem_destroy(&g_dlnaInst.stopPlaySem);
	sem_destroy(&g_dlnaInst.startPlaySem);
	sem_destroy(&g_dlnaInst.sceneSwitchSem);
}

static int CastDlnaOpenSession(int sessionId)
{
	if (sessionId == INVALID_SESSION_ID)
		return -EINVAL;

	sem_init(&g_dlnaInst.startPlaySem, 0, 0);
	sem_init(&g_dlnaInst.stopPlaySem, 0, 0);
	sem_init(&g_dlnaInst.sceneSwitchSem, 0, 0);

	Binder binder = {
		.OnSessionClosed = CastDlnaCloseSession,
		.cookie = NULL,
	};
	SAMGR_AddSessionBinder(sessionId, &binder, "CastDlna");
	g_dlnaInst.sessionId = sessionId;
	return 0;
}

static const char *GetName(Service *service)
{
	(void)service;
	return HSVC_CAST_DLNA_SERVICE;
}

static BOOL Initialize(Service *service, Identity identity)
{
	(void)service;
	(void)identity;
	CastDlnaServiceInit();
	return TRUE;
}

static BOOL MessageHandle(Service *service, Request *msg)
{
	int32_t sessionId = (int32_t)msg->msgValue;

	(void)service;
	switch (msg->msgId) {
	case HSVC_CAST_DLNA_MSG_OPEN_SESSION: {
		GetMultiDisSetting(MULTI_DIS_DLNA, &g_dlnaInst.disSetting);
		if (msg->data && msg->len == sizeof(HsvcAvSetPlayerArgsReq))
			g_dlnaInst.playerArgs = *(HsvcAvSetPlayerArgsReq *)msg->data;
		else
			g_dlnaInst.playerArgs = CastDlnaDefaultPlayerArgs();
		int ret = CastDlnaOpenSession(sessionId);
		Response response = { .data = (void *)ret, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_CAST_DLNA_MSG_START_SVC: {
		printf("%s(Dlna), line:%d. Recv start svc.\n", __func__, __LINE__);
		pthread_mutex_lock(&g_dlnaInst.svcMtx);
		g_dlnaInst.svcIsEnable = true;
		CastDlnaStartService();
		pthread_mutex_unlock(&g_dlnaInst.svcMtx);
		break;
	}

	case HSVC_CAST_DLNA_MSG_STOP_SVC: {
		printf("%s(Dlna), line:%d. Recv stop svc.\n", __func__, __LINE__);
		pthread_mutex_lock(&g_dlnaInst.svcMtx);
		g_dlnaInst.svcIsEnable = false;
		CastDlnaStopService();
		pthread_mutex_unlock(&g_dlnaInst.svcMtx);
		break;
	}

	case HSVC_CAST_DLNA_MSG_STOP_PLAYING: {
		printf("%s(Dlna), line:%d. Recv stop playing.\n", __func__, __LINE__);
		CastDlnaSceneStopPlaying();
		break;
	}

	case HSVC_CAST_DLNA_MSG_PAUSE_MEDIA: {
		CastDlnaAVPause(true);
		break;
	}

	case HSVC_CAST_DLNA_MSG_RESUME_MEDIA: {
		CastDlnaAVResume(true);
		break;
	}

	case HSVC_CAST_DLNA_MSG_SEEK_MEDIA: {
		printf("%s(Dlna), line:%d. Seek position: %d\n", __func__, __LINE__, (int)msg->data);
		CastDlnaAVSeek((unsigned int)msg->data, false);
		break;
	}

	case HSVC_CAST_DLNA_MSG_SET_PLAY_RATE: {
		CastDlnaForwardAvRequest(msg, HSVC_AV_MSG_SET_PLAY_RATE, msg->data);
		break;
	}

	case HSVC_CAST_DLNA_MSG_SET_AUDIO_TRACK: {
		CastDlnaForwardAvRequest(msg, HSVC_AV_MSG_SET_AUDIO_TRACK, msg->data);
		break;
	}

	case HSVC_CAST_DLNA_MSG_SET_SUBTT_TRACK: {
		CastDlnaForwardAvRequest(msg, HSVC_AV_MSG_SET_SUBTT_TRACK, msg->data);
		break;
	}

	case HSVC_CAST_DLNA_MSG_GET_MEDIA_DURATION: {
		Response response = { .data = (void *)g_dlnaInst.dlnaMediaDuration, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_CAST_DLNA_MSG_GET_MEDIA_IS_LIVE: {
		CastDlnaGetAvInfo();
		Response response = { .data = (void *)(uintptr_t)(g_dlnaInst.dlnaMediaIsLive ? 1 : 0), .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_CAST_DLNA_MSG_GET_MEDIA_POSITION: {
		CastDlnaAVGetPosition(true);
		Response response = { .data = (void *)g_dlnaInst.dlnaMediaPosition, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_CAST_DLNA_MSG_TRIGGER_START_PLAY: {
		printf("%s(Dlna), line:%d. Recv trigger start play.\n", __func__, __LINE__);
		sem_post(&g_dlnaInst.startPlaySem);
		break;
	}

	case HSVC_CAST_DLNA_MSG_TRIGGER_STOP_PLAY: {
		printf("%s(Dlna), line:%d. Recv trigger stop play.\n", __func__, __LINE__);
		sem_post(&g_dlnaInst.stopPlaySem);
		break;
	}

	case HSVC_CAST_DLNA_MSG_GET_PLAY_STATUS: {
		Response response = { .data = (void *)g_dlnaInst.dlnaPlaying, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}

	case HSVC_CAST_DLNA_MSG_GET_AV_INFO: {
		CastDlnaForwardAvRequest(msg, HSVC_AV_MSG_GET_AV_INFO, NULL);
		break;
	}

	case HSVC_CAST_DLNA_MSG_SET_QPLAY_AUTH: {
		HsvcCastDlnaQplayAuth *qplayAuth = (HsvcCastDlnaQplayAuth *)msg->data;
		snprintf(g_dlnaInst.qplayMid, sizeof(g_dlnaInst.qplayMid), "%s", qplayAuth->mid);
		snprintf(g_dlnaInst.qplayDid, sizeof(g_dlnaInst.qplayDid), "%s", qplayAuth->did);
		memcpy(g_dlnaInst.qplayPsk, qplayAuth->psk, qplayAuth->pskLen);
		g_dlnaInst.qplayPskLen = qplayAuth->pskLen;
		CastDlnaUpdateQplayAuth();
		break;
	}

	default:
		break;
	}

	return TRUE;
}

static TaskConfig GetTaskConfig(Service *service)
{
	TaskConfig config = { LEVEL_HIGH, PRI_NORMAL, CAST_DLNA_THREAD_STACK_SIZE, 20, SINGLE_TASK };
	(void)service;
	return config;
}

static Service g_castDlnaService = { GetName, Initialize, MessageHandle, GetTaskConfig };

static void Init(void)
{
	SAMGR_GetInstance()->RegisterService(&g_castDlnaService);
	hsvc_log(HSVC_LL_INFO, "Register CAST DLNA Service");
}

SYSEX_SERVICE_INIT(Init);
