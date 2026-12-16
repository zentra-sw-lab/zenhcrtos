/**
* @file
* @brief                Hichip Cast Scene Service
* @par Copyright(c):    Hichip Semiconductor (c) 2023
*/

#ifndef __HSVC_CAST_SCENE_H__
#define __HSVC_CAST_SCENE_H__

#include "hsvc_com.h"

#ifdef __cplusplus
extern "C" {
#endif

#define HSVC_CAST_SCENE_SERVICE "CastScene"

typedef enum {
	HSVC_CAST_SCENE_AIR,
	HSVC_CAST_SCENE_DLNA,
	HSVC_CAST_SCENE_DIAL,
	HSVC_CAST_SCENE_ICAR,
	HSVC_CAST_SCENE_ACAR,
	HSVC_CAST_SCENE_UM,
	HSVC_CAST_SCENE_MAX,
} HsvcCastSceneType;

typedef enum {
	HSVC_CAST_SCENE_REGISTER_SVC,
	HSVC_CAST_SCENE_SWITCH_TO_AIR,
	HSVC_CAST_SCENE_SWITCH_TO_DLNA,
	HSVC_CAST_SCENE_SWITCH_TO_DIAL,
	HSVC_CAST_SCENE_SWITCH_TO_ICAR,
	HSVC_CAST_SCENE_SWITCH_TO_ACAR,
	HSVC_CAST_SCENE_SWITCH_TO_UM,
	HSVC_CAST_SCENE_STATE_AIR_PLAY_STOPPED,
	HSVC_CAST_SCENE_STATE_DLNA_PLAY_STOPPED,
	HSVC_CAST_SCENE_STATE_DIAL_PLAY_STOPPED,
	HSVC_CAST_SCENE_STATE_ICAR_PLAY_STOPPED,
	HSVC_CAST_SCENE_STATE_ACAR_PLAY_STOPPED,
	HSVC_CAST_SCENE_STATE_UM_PLAY_STOPPED,
} HsvcCastSceneMsgType;

typedef enum {
	HSVC_CAST_SCENE_SWITCHING,
	HSVC_CAST_SCENE_SWITCH_DONE,
	HSVC_CAST_SCENE_SWITCH_FAIL,
} HsvcCastSceneNotifyType;

typedef struct {
	HsvcCastSceneNotifyType notifyType;
	HsvcCastSceneType sceneType;
} HsvcCastSceneNotifyTopic;

typedef struct {
	HsvcCastSceneType sceneType;
} HsvcCastSceneStateReq;

typedef struct {
	HsvcCastSceneType sceneType;
} HsvcCastSceneRegisterReq;

#ifdef __cplusplus
}
#endif

#endif
