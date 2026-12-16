/**
* @file
* @brief                Hichip Video Manager Service
* @par Copyright(c):    Hichip Semiconductor (c) 2023
*/

#ifndef __HSVC_VIDEOMGR_H__
#define __HSVC_VIDEOMGR_H__

#include "hsvc_com.h"

#ifdef __cplusplus
extern "C" {
#endif

#define HSVC_VIDEOMGR_SERVICE "VideoMgr"

typedef enum HsvcVideoMgrMsgType {
	HSVC_VIDEOMGR_MSG_OPEN_SESSION,
} HsvcVideoMgrMsgType;

#ifdef __cplusplus
}
#endif

#endif
