#ifndef __HSVC_HDMITX_H__
#define __HSVC_HDMITX_H__

#include "hsvc_com.h"

#ifdef __cplusplus
extern "C" {
#endif

#define HSVC_HDMITX_SERVICE "HDMITX"

typedef enum {
	HSVC_HDMITX_TVMODE_AUTO,
	HSVC_HDMITX_TVMODE_480P,
	HSVC_HDMITX_TVMODE_576P,
	HSVC_HDMITX_TVMODE_720P,
	HSVC_HDMITX_TVMODE_2K,
	HSVC_HDMITX_TVMODE_4K,
} HsvcHdmiTxTvMode;

typedef enum {
	HSVC_HDMITX_MSG_SET_TV_MODE,
} HsvcHdmiTxMsgType;

typedef struct {
	int sessionId;
	HsvcHdmiTxMsgType msgType;
	union {
		unsigned int value;
	};
} HsvcHdmiTxNotifyTopic;

#ifdef __cplusplus
}
#endif

#endif //endif of __HSVC_HDMITX_H__