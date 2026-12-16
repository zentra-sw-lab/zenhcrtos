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
#include <hsvc_cast_air.h>
#include <hsvc_cast_dlna.h>
#include <hsvc_cast_dial.h>
#include <hsvc_cast_icar.h>
#include <hsvc_cast_acar.h>
#include <hsvc_cast_um.h>
#include "cast_scene.h"

typedef struct {
	int sceneSwitchSvcNum;
	int sceneReadyCount[HSVC_CAST_SCENE_MAX];
	int curSwitchingScene;
	sem_t sceneSwitchSem;
	Identity airId;
	Identity dlnaId;
	Identity dialId;
	Identity icarId;
	Identity acarId;
	Identity umId;
} CastSceneInstance;

static CastSceneInstance g_castSceneInst = {0};

static int CastSceneInstanceInit(void)
{
	memset(&g_castSceneInst.sceneReadyCount, 0, sizeof(g_castSceneInst.sceneReadyCount));
	g_castSceneInst.sceneSwitchSvcNum = 0;
	sem_init(&g_castSceneInst.sceneSwitchSem, 0, 0);
	g_castSceneInst.airId.serviceId = INVALID_INDEX;
	g_castSceneInst.dlnaId.serviceId = INVALID_INDEX;
	g_castSceneInst.dialId.serviceId = INVALID_INDEX;
	g_castSceneInst.icarId.serviceId = INVALID_INDEX;
	g_castSceneInst.umId.serviceId = INVALID_INDEX;
	g_castSceneInst.curSwitchingScene = -1;
	return 0;
}

static void CastSceneInit(void)
{
	static int sceneSwitchInited = 0;

	if (sceneSwitchInited)
		return;

	CastSceneInstanceInit();
	sceneSwitchInited = 1;
}

static void CastSceneRegisterSvcType(Request *msg)
{
	HsvcCastSceneType sceneType = (HsvcCastSceneType)msg->data;

	CastSceneInit();

	switch (sceneType) {
	case HSVC_CAST_SCENE_AIR: {
		if (g_castSceneInst.airId.serviceId == INVALID_SESSION_ID) {
			g_castSceneInst.airId = SAMGR_GetIdentity(HSVC_CAST_AIR_SERVICE, NULL);
			g_castSceneInst.sceneSwitchSvcNum++;
		}
		break;
	}

	case HSVC_CAST_SCENE_DLNA: {
		if (g_castSceneInst.dlnaId.serviceId == INVALID_SESSION_ID) {
			g_castSceneInst.dlnaId = SAMGR_GetIdentity(HSVC_CAST_DLNA_SERVICE, NULL);
			g_castSceneInst.sceneSwitchSvcNum++;
		}
		break;
	}

	case HSVC_CAST_SCENE_DIAL: {
		if (g_castSceneInst.dialId.serviceId == INVALID_SESSION_ID) {
			g_castSceneInst.dialId = SAMGR_GetIdentity(HSVC_CAST_DIAL_SERVICE, NULL);
			g_castSceneInst.sceneSwitchSvcNum++;
		}
		break;
	}

	case HSVC_CAST_SCENE_ICAR: {
		if (g_castSceneInst.icarId.serviceId == INVALID_SESSION_ID) {
			g_castSceneInst.icarId = SAMGR_GetIdentity(HSVC_CAST_ICAR_SERVICE, NULL);
			g_castSceneInst.sceneSwitchSvcNum++;
		}
		break;
	}

	case HSVC_CAST_SCENE_ACAR: {
		if (g_castSceneInst.acarId.serviceId == INVALID_SESSION_ID) {
			g_castSceneInst.acarId = SAMGR_GetIdentity(HSVC_CAST_ACAR_SERVICE, NULL);
			g_castSceneInst.sceneSwitchSvcNum++;
		}
		break;
	}

	case HSVC_CAST_SCENE_UM: {
		if (g_castSceneInst.umId.serviceId == INVALID_SESSION_ID) {
			g_castSceneInst.umId = SAMGR_GetIdentity(HSVC_CAST_UM_SERVICE, NULL);
			g_castSceneInst.sceneSwitchSvcNum++;
		}
		break;
	}

	default:
		break;
	}
}

static void CastSceneStartSwitch(HsvcCastSceneType sceneType)
{
	Topic topic = TOPIC_HSVC_CAST_SCENE_NOTIFY;
	HsvcCastSceneNotifyTopic notify;

	CastSceneInit();

	if (g_castSceneInst.curSwitchingScene != -1) {
		notify.notifyType = HSVC_CAST_SCENE_SWITCH_FAIL;
		notify.sceneType = g_castSceneInst.curSwitchingScene;
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
	}

	g_castSceneInst.curSwitchingScene = sceneType;
	g_castSceneInst.sceneReadyCount[sceneType] = 0;

	if (g_castSceneInst.sceneSwitchSvcNum > 1) {
		notify.notifyType = HSVC_CAST_SCENE_SWITCHING;
		notify.sceneType = sceneType;
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
	} else {
		g_castSceneInst.curSwitchingScene = -1;
		notify.notifyType = HSVC_CAST_SCENE_SWITCH_DONE;
		notify.sceneType = sceneType;
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
	}
}

static void CastSceneSwitchDone(Request *msg)
{
	Topic topic = TOPIC_HSVC_CAST_SCENE_NOTIFY;
	HsvcCastSceneNotifyTopic notify;
	HsvcCastSceneType sceneType = (HsvcCastSceneType)msg->data;

	g_castSceneInst.sceneReadyCount[sceneType]++;
	if (g_castSceneInst.sceneReadyCount[sceneType] == (g_castSceneInst.sceneSwitchSvcNum - 1)) {
		notify.notifyType = HSVC_CAST_SCENE_SWITCH_DONE;
		notify.sceneType = sceneType;
		SAMGR_Publish(&topic, (uint8_t *)&notify, sizeof(notify));
		g_castSceneInst.sceneReadyCount[sceneType] = 0;
		g_castSceneInst.curSwitchingScene = -1;
	}
}

static const char *GetName(Service *service)
{
	(void)service;
	return HSVC_CAST_SCENE_SERVICE;
}

static BOOL Initialize(Service *service, Identity identity)
{
	(void)service;
	(void)identity;
	return TRUE;
}

static BOOL MessageHandle(Service *service, Request *msg)
{
	(void)service;
	switch (msg->msgId) {
	case HSVC_CAST_SCENE_REGISTER_SVC: {
		CastSceneRegisterSvcType(msg);
		break;
	}

	case HSVC_CAST_SCENE_SWITCH_TO_AIR: {
		printf("Switch to air.\n");
		CastSceneStartSwitch(HSVC_CAST_SCENE_AIR);
		break;
	}

	case HSVC_CAST_SCENE_SWITCH_TO_DLNA: {
		printf("Switch to dlna.\n");
		CastSceneStartSwitch(HSVC_CAST_SCENE_DLNA);
		break;
	}

	case HSVC_CAST_SCENE_SWITCH_TO_DIAL: {
		printf("Switch to dial.\n");
		CastSceneStartSwitch(HSVC_CAST_SCENE_DIAL);
		break;
	}

	case HSVC_CAST_SCENE_SWITCH_TO_ICAR: {
		printf("Switch to icar.\n");
		CastSceneStartSwitch(HSVC_CAST_SCENE_ICAR);
		break;
	}

	case HSVC_CAST_SCENE_SWITCH_TO_ACAR: {
		printf("Switch to acar.\n");
		CastSceneStartSwitch(HSVC_CAST_SCENE_ACAR);
		break;
	}

	case HSVC_CAST_SCENE_SWITCH_TO_UM: {
		printf("Switch to um.\n");
		CastSceneStartSwitch(HSVC_CAST_SCENE_UM);
		break;
	}

	case HSVC_CAST_SCENE_STATE_AIR_PLAY_STOPPED: {
		printf("Scene Air stopped.\n");
		CastSceneSwitchDone(msg);
		break;
	}

	case HSVC_CAST_SCENE_STATE_DLNA_PLAY_STOPPED: {
		printf("Scene Dlna stopped.\n");
		CastSceneSwitchDone(msg);
		break;
	}

	case HSVC_CAST_SCENE_STATE_DIAL_PLAY_STOPPED: {
		printf("Scene Dial stopped.\n");
		CastSceneSwitchDone(msg);
		break;
	}

	case HSVC_CAST_SCENE_STATE_ICAR_PLAY_STOPPED: {
		printf("Scene Icar stopped.\n");
		CastSceneSwitchDone(msg);
		break;
	}

	case HSVC_CAST_SCENE_STATE_ACAR_PLAY_STOPPED: {
		printf("Scene Acar stopped.\n");
		CastSceneSwitchDone(msg);
		break;
	}

	case HSVC_CAST_SCENE_STATE_UM_PLAY_STOPPED: {
		printf("Scene um stopped.\n");
		CastSceneSwitchDone(msg);
		break;
	}

	default:
		break;
	}

	return TRUE;
}

static TaskConfig GetTaskConfig(Service *service)
{
	TaskConfig config = { LEVEL_HIGH, PRI_NORMAL, 0x2000, 20, SINGLE_TASK };
	(void)service;
	return config;
}

static Service g_castSceneService = { GetName, Initialize, MessageHandle, GetTaskConfig };

static void Init(void)
{
	SAMGR_GetInstance()->RegisterService(&g_castSceneService);
	hsvc_log(HSVC_LL_INFO, "Register Cast Scene Service");
}

SYSEX_SERVICE_INIT(Init);
