/**
 * @file
 * @brief                Bluetooth music service interface
 * @par Copyright(c):    Hichip Semiconductor (c) 2023
 */

#ifndef __HSVC_BTMUSIC_H__
#define __HSVC_BTMUSIC_H__

#include "hsvc_com_3rdparty.h"

#ifdef __cplusplus
extern "C" {
#endif

#define HSVC_BTMUSIC_SERVICE "BtMusic"
#define HSVC_BTMUSIC_MESSAGE_BUFFER_LEN (256 * 1024)

typedef enum {
	HSVC_BTMUSIC_NOTIFY_POWER_ON,
	HSVC_BTMUSIC_NOTIFY_POWER_OFF,
	HSVC_BTMUSIC_NOTIFY_PLAY,
	HSVC_BTMUSIC_NOTIFY_PAUSE,
	HSVC_BTMUSIC_NOTIFY_CHARGING,
	HSVC_BTMUSIC_NOTIFY_UNCHARGING,
	HSVC_BTMUSIC_NOTIFY_SWITCH_TO_BLUETOOTH_MODE,
	HSVC_BTMUSIC_NOTIFY_SWITCH_TO_WHITE_NOISE_MODE,
	HSVC_BTMUSIC_NOTIFY_BLUETOOTH_PAIRED,
	HSVC_BTMUSIC_NOTIFY_BLUETOOTH_CONNECTED,

	HSVC_BTMUSIC_NOTIFY_BLUETOOTH_PLAY_PREV,
	HSVC_BTMUSIC_NOTIFY_BLUETOOTH_PLAY_NEXT,

	HSVC_BTMUSIC_NOTIFY_TIMER_START,
	HSVC_BTMUSIC_NOTIFY_TIMER_STOP,

	HSVC_BTMUSIC_NOTIFY_SET_TIMER,

	HSVC_BTMUSIC_NOTIFY_SET_DATE,
	HSVC_BTMUSIC_NOTIFY_SET_BATTERY,

	HSVC_BTMUSIC_NOTIFY_CAPTION,
	HSVC_BTMUSIC_NOTIFY_FILENAME,
} HsvcBtMusicNotifyType;

typedef enum {
	HSVC_BTMUSIC_MSG_POWER_OFF,
} HsvcBtMusicMsgType;

typedef struct {
	HsvcBtMusicNotifyType notifyType;
	uint8_t date[6];
	union {
		uint16_t battery;
		uint8_t time;
	};

	uint32_t msg_len;
	char msg[1];
} HsvcBtMusicNotifyTopic;

#ifdef __cplusplus
}
#endif

#endif /* __HSVC_BTMUSIC_H__ */
