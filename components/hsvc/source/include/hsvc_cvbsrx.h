/**
* @file
* @brief                Hichip System Manager Service
* @par Copyright(c):    Hichip Semiconductor (c) 2023
*/

#ifndef __HSVC_CVBSRX_H__
#define __HSVC_CVBSRX_H__

#include "hsvc_com.h"

#ifdef __cplusplus
extern "C" {
#endif

#define HSVC_CVBSRX_SERVICE "CVBSRX"

typedef enum {
	HSVC_CVBSRX_MSG_OPEN_SESSION,
	HSVC_CVBSRX_MSG_START,
	HSVC_CVBSRX_MSG_START_PND,
	HSVC_CVBSRX_MSG_STOP,
	HSVC_CVBSRX_MSG_STOP_PND,
	HSVC_CVBSRX_MSG_TRAINING,
	HSVC_CVBSRX_MSG_GET_PLUGIN,
	HSVC_CVBSRX_MSG_GET_TV_DEC_STATUS,
	HSVC_CVBSRX_MSG_SET_TRAINING_DC,
	HSVC_CVBSRX_MSG_GET_TRAINING_DC,
	HSVC_CVBSRX_MSG_RESUME,
	HSVC_CVBSRX_MSG_PAUSE,
	HSVC_CVBSRX_MSG_GET_TV_DEC_IS_RESUME_STATUS,
} HsvcCvbsRxMsgType;

typedef enum {
	HSVC_CVBSRX_NOTIFY_STATUS_PLUGIN,
	HSVC_CVBSRX_NOTIFY_STATUS_PLUGOUT,
	HSVC_CVBSRX_NOTIFY_STATUS_TRAINING_OK,
	HSVC_CVBSRX_NOTIFY_STATUS_TRAINING_FAIL,
} HsvcCvbsRxNotifyType;

typedef struct {
	HsvcCvbsRxNotifyType status;
	union {
		unsigned int value;
	};
} HsvcCvbsRxNotifyTopic;

typedef struct {
	char audioPath; //0, normal: cvbs audio --> speaker;
					//1, cvbs audio--> ADC --> i2si-->i2so --> speaker
} HsvcCvbsRxInitArgs;

#ifdef __cplusplus
}
#endif

#endif //end of __HSVC_CVBSRX_H__
