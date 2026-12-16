/**
* @file
* @brief                Hichip Video decoder Service
* @par Copyright(c):    Hichip Semiconductor (c) 2023
*/

#ifndef __HSVC_VDEC_H__
#define __HSVC_VDEC_H__

#include "hsvc_com.h"

#ifdef __cplusplus
extern "C" {
#endif

#define HSVC_VDEC_SERVICE "VideoDecoder"

typedef enum {
	HSVC_VDEC_MSG_OPEN_SESSION,
	HSVC_VDEC_MSG_LOGO_ON,
	HSVC_VDEC_MSG_LOGO_OFF,
} HsvcVideoDecMsgType;

typedef enum {
	HSVC_LOGO_TYPE_USER_DEFINE, //User must set buffer or file path of logo
	HSVC_LOGO_TYPE_CAST_ENTRY,  //Show cast entry logo in the service
	HSVC_LOGO_TYPE_MUSIC,       //Show music logo in the service
	HSVC_LOGO_TYPE_JPEG_ID,     //Show "<logo jpg dir>/<logoId>.jpg" by id(1~16) in the service
} HsvcVideoLogoType;

typedef struct {
	HsvcDisType  disType;
	HsvcDisLayer disLayer;
	HsvcMultiDisMode disMode;
	HsvcVideoLogoType logoType;
	char *buffer; //Logo data buffer, set NULL if use logo file!!
	int length;   //Length of logo data buffer
	int logoId;   //Boot logo id(1~16), only for HSVC_LOGO_TYPE_JPEG_ID
	char filePath[0]; //For string of logo file name, must allocate
} HsvcVdecLogoReq;

#ifdef __cplusplus
}
#endif

#endif //end of __HSVC_VDEC_H__
