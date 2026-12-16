/**
 * @file
 * @brief                Hichip Httpd Manager Service
 * @par Copyright(c):    Hichip Semiconductor (c) 2023
 */

#ifndef __HSVC_HTTPDMGR_H__
#define __HSVC_HTTPDMGR_H__

#include "hsvc_com.h"

#ifdef __cplusplus
extern "C" {
#endif

#define HSVC_HTTPDMGR_SERVICE "HttpdMgr"

typedef enum {
	HSVC_HTTPDMGR_GET_UPLOAD_DATA_START,
	HSVC_HTTPDMGR_GET_UPLOAD_DATA_FAIL,
	HSVC_HTTPDMGR_NOTIFY_SHOW_PROGRESS,
	HSVC_HTTPDMGR_NOTIFY_UPLOAD_DATA_SUC,
	HSVC_HTTPDMGR_NOTIFY_UPLOAD_DATA_FAIL,
	HSVC_HTTPDMGR_START_ONLINE_UPGRADE,
} HsvcHttpdMgrNotifyType;

typedef enum {
	HSVC_HTTPDMGR_MSG_OPEN_SESSION,
	HSVC_HTTPDMGR_MSG_START_SVC,
	HSVC_HTTPDMGR_MSG_STOP_SVC,
} HsvcHttpdMgrMsgType;

typedef struct {
	HsvcHttpdMgrNotifyType notifyType;
	int value;
} HsvcHttpdMgrNotifyTopic;

#ifdef __cplusplus
}
#endif

#endif
