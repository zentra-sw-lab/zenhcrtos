/**
* @file
* @brief                Hichip Cast Service
* @par Copyright(c):    Hichip Semiconductor (c) 2023
*/

#ifndef __HSVC_CAST_H__
#define __HSVC_CAST_H__

#include "hsvc_com.h"

#ifdef __cplusplus
extern "C" {
#endif

#define HSVC_CAST_SERVICE "Cast"

typedef enum HsvcCastMsgType {
	HSVC_CAST_MSG_OPEN_SESSION,
} HsvcCastMsgType;

#ifdef __cplusplus
}
#endif

#endif
