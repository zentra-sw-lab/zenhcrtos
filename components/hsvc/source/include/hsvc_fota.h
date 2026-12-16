/**
* @file
* @brief                Hichip FOTA Service
* @par Copyright(c):    Hichip Semiconductor (c) 2023
*/

#ifndef __HSVC_FOTA_H__
#define __HSVC_FOTA_H__

#include "hsvc_com.h"

#ifdef __cplusplus
extern "C" {
#endif

#define HSVC_FOTA_SERVICE "FOTA"

#define HSVC_FOTA_ERR_HEADER_CRC	(-10)
#define HSVC_FOTA_ERR_PAYLOAD_CRC	(-11)
#define HSVC_FOTA_ERR_DOWNLOAD	(-12)
#define HSVC_FOTA_ERR_LOADFOTA	(-13)
#define HSVC_FOTA_ERR_DECOMPRESSS	(-14)
#define HSVC_FOTA_ERR_UPGRADE	(-15)
#define HSVC_FOTA_ERR_VERSION	(-16)
#define HSVC_FOTA_ERR_UPGRADING	(-17)

typedef enum {
	HSVC_FOTA_NOTIFY_DOWNLOAD_PROGRESS,
	HSVC_FOTA_NOTIFY_UPGRADE_PROGRESS,
} HsvcFotaNotifyType;

typedef enum {
	HSVC_FOTA_MSG_OPEN_SESSION,

	HSVC_FOTA_MSG_URL_CHECK,
	HSVC_FOTA_MSG_MEM_CHECK,
	HSVC_FOTA_MSG_URL_START,
	HSVC_FOTA_MSG_MEM_START,
	HSVC_FOTA_MSG_GET_DISK_COUNT,
	HSVC_FOTA_MSG_URL_PATH_NAME_GET,
} HsvcFotaMsgType;

typedef struct {
	uint32_t userData;
	uint8_t urlLength;
	char urlPath[0];
} HsvcFotaUrlArgs;

typedef struct {
	const char *buffer;
	uint32_t bufLength;
	uint32_t userData;
} HsvcFotaMemArgs;

typedef struct {
	HsvcFotaNotifyType notifyType;
	uint32_t usrData;
	union {
		uint32_t value;
	};
} HsvcFotaNotifyTopic;

#ifdef __cplusplus
}
#endif

#endif
