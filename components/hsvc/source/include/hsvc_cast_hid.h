/**
* @file
* @brief                Hichip Cast Hid Service
* @par Copyright(c):    Hichip Semiconductor (c) 2023
*/

#ifndef __HSVC_CAST_HID_H__
#define __HSVC_CAST_HID_H__

#include "hsvc_com.h"

#ifdef __cplusplus
extern "C" {
#endif

#define HSVC_CAST_HID_SERVICE "CastHid"

typedef int (*CastHidEventCallback)(unsigned int, char *, unsigned int);

typedef enum {
	HSVC_CAST_HID_MSG_OPEN_SESSION,
	HSVC_CAST_HID_MSG_START_SERVICE,
	HSVC_CAST_HID_MSG_STOP_SERVICE,
	HSVC_CAST_HID_MSG_FEED_EVENT,
	HSVC_CAST_HID_MSG_SET_VIDEO_INFO,
	HSVC_CAST_HID_MSG_IS_DEMO,
	HSVC_CAST_HID_MSG_FEED_FUNC_KEY,
	HSVC_CAST_HID_MSG_SET_TOUCH_ENABLE,
	HSVC_CAST_HID_MSG_SET_IGNORE_AREA,
	HSVC_CAST_HID_MSG_IS_TP_DEMO,
	HSVC_CAST_HID_MSG_IS_TPM_DEMO,
} HsvcCastHidMsgType;

typedef enum {
	HSVC_CAST_HID_CHANNEL_NONE,
	HSVC_CAST_HID_CHANNEL_USB,
	HSVC_CAST_HID_CHANNEL_BLE,
	HSVC_CAST_HID_CHANNEL_MIRA_UIBC_HID,
	HSVC_CAST_HID_CHANNEL_MIRA_UIBC_GENERIC,
	HSVC_CAST_HID_CHANNEL_MIRA_UIBC_GENERIC2,
} HsvcCastHidChannel;

typedef enum {
	HSVC_CAST_HID_SERVICE_NONE,
	HSVC_CAST_HID_SERVICE_IUM,
	HSVC_CAST_HID_SERVICE_AUM,
	HSVC_CAST_HID_SERVICE_MIRA,
	HSVC_CAST_HID_SERVICE_MIRA2,
	HSVC_CAST_HID_SERVICE_AIR,
	HSVC_CAST_HID_SERVICE_ICAR,
	HSVC_CAST_HID_SERVICE_ACAR,
} HsvcCastHidServiceType;

typedef enum {
	HSVC_CAST_HID_CONSUMER_QUIT,
	HSVC_CAST_HID_CONSUMER_HELP,
	HSVC_CAST_HID_CONSUMER_VOL_DOWN,
	HSVC_CAST_HID_CONSUMER_VOL_UP,
	HSVC_CAST_HID_CONSUMER_TRACK_DEC,
	HSVC_CAST_HID_CONSUMER_TRACK_INC,
	HSVC_CAST_HID_CONSUMER_SCAN_PREV,
	HSVC_CAST_HID_CONSUMER_SCAN_NEXT,
	HSVC_CAST_HID_CONSUMER_PAUSE,
	HSVC_CAST_HID_CONSUMER_PLAY,
	HSVC_CAST_HID_CONSUMER_ZOOM_IN,
	HSVC_CAST_HID_CONSUMER_ZOOM_OUT,
	HSVC_CAST_HID_CONSUMER_VCR_PLUS,
	HSVC_CAST_HID_CONSUMER_MODE_STEP,
	HSVC_CAST_HID_CONSUMER_HOME,
	HSVC_CAST_HID_CONSUMER_MENU,
	HSVC_CAST_HID_CONSUMER_ZOOM_IN2, // simulate
	HSVC_CAST_HID_CONSUMER_ZOOM_OUT2 // simulate
} HsvcCastHidFuncKey;

typedef enum {
	HSVC_CAST_HID_NOTIFY_TP_INVALID_CERT,
	HSVC_CAST_HID_NOTIFY_TPM_INVALID_CERT,
} HsvcCastHidNotifyType;

typedef struct {
	HsvcCastHidServiceType svc;
	HsvcCastHidChannel channel;
	CastHidEventCallback evtCallback;
	CastHidEventCallback evtCallback2;
} HsvcCastHidStartServiceReq;

typedef struct {
	uint16_t type;
	uint16_t code;
	int32_t value;
} HsvcCastHidFeedInputEventReq;

typedef struct {
	unsigned short width;
	unsigned short height;
	unsigned short srcWidth;
	unsigned short srcHeight;
	unsigned int fullScreen;
	unsigned int castType;
	unsigned int rotate;
	unsigned int flip;
} HsvcCastHidSetVideoInfoReq;

typedef struct {
	HsvcCastHidFuncKey evt;
	int status;
} HsvcCastHidFeedFuncKeyReq;

typedef struct {
	uint8_t enable;
	uint16_t x;
	uint16_t y;
	uint16_t w;
	uint16_t h;
} HsvcCastHidSetIgnoreAreaReq;

typedef struct {
	HsvcCastHidNotifyType notifyType;
} HsvcCastHidNotifyTopic;

#ifdef __cplusplus
}
#endif

#endif
