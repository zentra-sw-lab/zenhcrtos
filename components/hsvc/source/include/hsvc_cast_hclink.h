/**
* @file
* @brief                Hichip Cast Hclink Service
* @par Copyright(c):    Hichip Semiconductor (c) 2023
*/

#ifndef __HSVC_CAST_HCLINK_H__
#define __HSVC_CAST_HCLINK_H__

#include "hsvc_com.h"

#ifdef __cplusplus
extern "C" {
#endif

#define HSVC_CAST_HCLINK_SERVICE "CastHclink"

typedef enum HsvcCastHclinkMsgType {
	HSVC_CAST_HCLINK_MSG_OPEN_SESSION,
	HSVC_CAST_HCLINK_MSG_START_SVC,
	HSVC_CAST_HCLINK_MSG_WAIT_START_SVC,
	HSVC_CAST_HCLINK_MSG_STOP_SVC,
	HSVC_CAST_HCLINK_MSG_RESET_SVC,
	HSVC_CAST_HCLINK_MSG_STOP_PLAYING,
	HSVC_CAST_HCLINK_MSG_TRIGGER_START_PLAY,
	HSVC_CAST_HCLINK_MSG_TRIGGER_STOP_PLAY,
	HSVC_CAST_HCLINK_MSG_SET_ARGS,
	HSVC_CAST_HCLINK_MSG_APK_UPGRADE_START,
	HSVC_CAST_HCLINK_MSG_APK_UPGRADE_STOP,
} HsvcCastHclinkMsgType;

typedef enum {
	HSVC_CAST_HCLINK_NOTIFY_MEDIA_PREPARE_START,
	HSVC_CAST_HCLINK_NOTIFY_MEDIA_PREPARE_STOP,
	HSVC_CAST_HCLINK_NOTIFY_UPGRADE_START,
	HSVC_CAST_HCLINK_NOTIFY_UPGRADE_DOWNLOAD_PROGRESS,
	HSVC_CAST_HCLINK_NOTIFY_UPGRADE_DOWNLOAD_FINISH,
	HSVC_CAST_HCLINK_NOTIFY_APK_PACKAGE_URL,
	HSVC_CAST_HCLINK_NOTIFY_SCREEN_LOCK,
	HSVC_CAST_HCLINK_NOTIFY_SCREEN_UNLOCK,
} HsvcCastHclinkNotifyType;

typedef struct {
	char *data;
	uint32_t size;
} HsvcCasthclinkUpgSaveArgs;

typedef struct {
	int32_t sessionId;
	HsvcCastHclinkNotifyType notifyType;
	union {
		uint32_t value;
		char apkPackageUrl[256];
		HsvcCasthclinkUpgSaveArgs saveBuff;
	};
	int length;
	char saveFile[0];
} HsvcCastHclinkNotifyTopic;

typedef struct {
	unsigned int firmwareVer;
	char productId[16];
	char upgConfigUrl[256];
} HsvcCastHclinkSetArgsReq;

typedef enum {
	HSVC_CAST_HCLINK_APKUPG_SAVE_TYPE_MEM, //donwload to memory
	HSVC_CAST_HCLINK_APKUPG_SAVE_TYPE_FILE, //download to file
} HsvcCastHclinkApkUpgSaveType;

typedef struct {
	HsvcCastHclinkApkUpgSaveType saveType;
	int fileLen; 
	char filePath[0]; //download to the filePath, else if download to memory!
} HsvcCastHclinkApkUpgArgs;

#ifdef __cplusplus
}
#endif

#endif
