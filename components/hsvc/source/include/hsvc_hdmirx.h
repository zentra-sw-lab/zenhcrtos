/**
* @file
* @brief                Hichip System Manager Service
* @par Copyright(c):    Hichip Semiconductor (c) 2023
*/

#ifndef __HSVC_HDMIRX_H__
#define __HSVC_HDMIRX_H__

#include "hsvc_com.h"

#ifdef __cplusplus
extern "C" {
#endif

#define HSVC_HDMIRX_SERVICE "HDMIRX"

#define HSVC_SET_HDMIRX_GPIO(number, active)	((number << 8) | active)
#define HSVC_GET_HDMIRX_GPIO_NO(gpio)		(gpio >> 8)
#define HSVC_GET_HDMIRX_GPIO_ACTIVE(gpio)	(gpio & 0xff)

typedef enum {
	HSVC_HDMIRX_MSG_OPEN_SESSION,
	HSVC_HDMIRX_MSG_START,
	HSVC_HDMIRX_MSG_STOP,
	HSVC_HDMIRX_MSG_EXIT,
	HSVC_HDMIRX_MSG_GET_HDCP_STATUS,
	HSVC_HDMIRX_MSG_SET_HDCP_KEY,
	HSVC_HDMIRX_MSG_GET_STATUS,

	HSVC_HDMIRX_CEC_MSG_GET_ACTIVE,
	HSVC_HDMIRX_CEC_MSG_KEY_VOL_UP,
	HSVC_HDMIRX_CEC_MSG_KEY_VOL_DOWN,
	HSVC_HDMIRX_CEC_MSG_KEY_MUTE,
	HSVC_HDMIRX_CEC_MSG_KEY_UP,
	HSVC_HDMIRX_CEC_MSG_KEY_DOWN,
	HSVC_HDMIRX_CEC_MSG_KEY_LEFT,
	HSVC_HDMIRX_CEC_MSG_KEY_RIGHT,
	HSVC_HDMIRX_CEC_MSG_KEY_ENTER,
	HSVC_HDMIRX_CEC_MSG_KEY_EXIT,
	HSVC_HDMIRX_CEC_MSG_STANDBY,
} HsvcHdmiRxMsgType;

typedef enum {
	HSVC_HDMIRX_NOTIFY_STATUS_PLUGIN,
	HSVC_HDMIRX_NOTIFY_STATUS_PLUGOUT,
} HsvcHdmiRxNotifyType;

typedef enum {
	/* bypass output group */
	HSVC_HDMIRX_AUDIO_DEFAULT = 0,		//No audio path from user, set by hdmi rx service.
	HSVC_HDMIRX_AUDIO_BYPASS_TO_HDMI_TX,		//<! bypass to hdmi tx, CAN NOT control volume
	HSVC_HDMIRX_AUDIO_BYPASS_TO_I2SO,			//<! bypass to i2so, CAN NOT control volume
	HSVC_HDMIRX_AUDIO_BYPASS_TO_SPDIF_OUT,		//<! bypass to spdif out, CAN NOT control volume
	HSVC_HDMIRX_AUDIO_TO_I2SI_THEN_BYPASS_TO_HDMI_TX, //<! bypass to hdmi through i2si, CAN control volume
	HSVC_HDMIRX_AUDIO_TO_I2SI_THEN_BYPASS_TO_HDMI_TX_AND_SPDIF_OUT, //<! bypass to spdif through i2si, CAN control volume
	HSVC_HDMIRX_AUDIO_BYPASS_TO_HDMI_TX_AND_SPDIF_OUT,

	/* output via i2si dma group, CAN control volume */
	HSVC_HDMIRX_AUDIO_TO_I2SI_AND_KSHM,
	HSVC_HDMIRX_AUDIO_TO_I2SI_AND_KSHM_AND_BYPASS_TO_HDMI_TX,
	HSVC_HDMIRX_AUDIO_TO_I2SI_AND_KSHM_AND_BYPASS_TO_SPDIF_OUT,
	HSVC_HDMIRX_AUDIO_TO_I2SI_AND_KSHM_AND_I2SO,
	HSVC_HDMIRX_AUDIO_TO_I2SI_AND_KSHM_AND_I2SO_AND_HDMI_TX,
	HSVC_HDMIRX_AUDIO_TO_I2SI_AND_KSHM_AND_I2SO_AND_HDMI_TX_AND_SPDIF_OUT,
	HSVC_HDMIRX_AUDIO_TO_I2SI_AND_I2SO,
	HSVC_HDMIRX_AUDIO_TO_I2SI_AND_I2SO_AND_HDMI_TX,
	HSVC_HDMIRX_AUDIO_TO_I2SI_AND_I2SO_AND_HDMI_TX_AND_SPDIF_OUT,

	/* output via spdif-in dma group, CAN control volume */
	HSVC_HDMIRX_AUDIO_TO_SPDIF_IN_AND_KSHM,
	HSVC_HDMIRX_AUDIO_TO_SPDIF_IN_AND_KSHM_AND_BYPASS_TO_HDMI_TX,
	HSVC_HDMIRX_AUDIO_TO_SPDIF_IN_AND_KSHM_AND_BYPASS_TO_SPDIF_OUT,
	HSVC_HDMIRX_AUDIO_TO_SPDIF_IN_AND_KSHM_AND_I2SO,
	HSVC_HDMIRX_AUDIO_TO_SPDIF_IN_AND_KSHM_AND_I2SO_AND_HDMI_TX,
	HSVC_HDMIRX_AUDIO_TO_SPDIF_IN_AND_KSHM_AND_I2SO_AND_HDMI_TX_AND_SPDIF_OUT,
	HSVC_HDMIRX_AUDIO_TO_SPDIF_IN_AND_I2SO,
	HSVC_HDMIRX_AUDIO_TO_SPDIF_IN_AND_I2SO_AND_HDMI_TX,
	HSVC_HDMIRX_AUDIO_TO_SPDIF_IN_AND_I2SO_AND_HDMI_TX_AND_SPDIF_OUT,
	HSVC_HDMIRX_AUDIO_DISABLE,
} HsvcHdmiRxAudioDataPath;

typedef struct {
	HsvcHdmiRxNotifyType notifyType;
	union {
		unsigned int value;
	};
} HsvcHdmiRxNotifyTopic;

typedef enum {
	HSVC_HDMIRX_SWITCH_TYPE_NONE,
	HSVC_HDMIRX_SWITCH_TYPE_GPIO,
	HSVC_HDMIRX_SWITCH_TYPE_MS9601,
	HSVC_HDMIRX_SWITCH_TYPE_SOC, // switch hdmi rx by chip soc
} HsvcHdmiRxSwitchType;

typedef enum {
	HSVC_HDMIRX_STATUS_STOP,
	HSVC_HDMIRX_STATUS_START,
	HSVC_HDMIRX_STATUS_PLAY,
	HSVC_HDMIRX_STATUS_PAUSE,
} HsvcHdmiRxPlayStatus;

typedef struct {
	int hdmiRxPort; //0, port0; 1, port1
	int plugIn; //0, plut out; 1, plugin.
	int cecSupport;
	HsvcHdmiRxPlayStatus playStatus;
	HsvcHdmiRxSwitchType switchType;
} HsvcHdmiRxStatus;

typedef struct {
	HsvcHdmiRxAudioDataPath audioPath;

	int hdmiSwitchPort; //0, port 0; 1, port 1. Only valid switchType!=HSVC_HDMIRX_SWITCH_TYPE_NONE
	int hdmiSwitchGpio; //gpio infor, gpio numnber(bit8-bit31) + gpio active(bit0-bit7).
						//Only valid switchType=HSVC_HDMIRX_SWITCH_TYPE_GPIO
} HsvcHdmiRxInitArgs;

#ifdef __cplusplus
}
#endif

#endif //endif of __HSVC_HDMIRX_H__
