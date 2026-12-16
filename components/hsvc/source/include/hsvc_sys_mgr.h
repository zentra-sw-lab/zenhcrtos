/**
* @file
* @brief                Hichip System Manager Service
* @par Copyright(c):    Hichip Semiconductor (c) 2023
*/

#ifndef __HSVC_SYSMGR_H__
#define __HSVC_SYSMGR_H__

#include "hsvc_com.h"

#ifdef __cplusplus
extern "C" {
#endif

#define HSVC_SYSMGR_SERVICE "SYSMGR"

typedef struct {
	char info[256];
} HsvcSysMgrHwInfo;

/* Chip ID definitions */
typedef enum {
	HSVC_CHIP_ID_HC15XX = 0x15,
	HSVC_CHIP_ID_HC16XX,
	HSVC_CHIP_ID_HC17XX,
}HsvcChipId;

typedef enum HsvcSysMgrMsgType {
	HSVC_SYSMGR_MSG_OPEN_SESSION,
	
	HSVC_SYSMGR_MSG_REBOOT,
	HSVC_SYSMGR_MSG_STANDBY,
	HSVC_SYSMGR_MSG_WATCHDOG_START,
	HSVC_SYSMGR_MSG_WATCHDOG_FEED,
	HSVC_SYSMGR_MSG_WATCHDOG_STOP,
	HSVC_SYSMGR_MSG_GET_HW_INFO,
	HSVC_SYSMGR_MSG_GET_CHIP_ID,
} HsvcSysMgrMsgType;

#ifdef __cplusplus
}
#endif

#endif
