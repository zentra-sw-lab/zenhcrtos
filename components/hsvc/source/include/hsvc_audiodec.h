/**
* @file
* @brief                Hichip Audio decoder Service
* @par Copyright(c):    Hichip Semiconductor (c) 2023
*/

#ifndef __HSVC_AUDIODEC_H__
#define __HSVC_AUDIODEC_H__

#ifdef __cplusplus
extern "C" {
#endif

#define HSVC_AUDIODEC_SERVICE "AudioDecoder"

typedef enum {
	HSVC_AUDIODEC_MSG_OPEN_SESSION,
	HSVC_AUDIODEC_MSG_PLAY_WAV,
} HsvcAudioDecMsgType;

#ifdef __cplusplus
}
#endif

#endif // end of __HSVC_AUDIODEC_H__
