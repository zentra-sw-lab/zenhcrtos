#include <stdio.h>
#include <cerrno>
#include <cstring>
#include <cstdlib>
#include <vector>
#include <utility>
#include "hsvc_cast_icar_api.hpp"

namespace HSVC
{

CastIcarApi::CastIcarApi()
{
	mIdentity = SAMGR_GetIdentity(HSVC_CAST_ICAR_SERVICE, NULL);
}

int CastIcarApi::OpenSession(uint32 sessionId)
{
	mSessionId = sessionId;
	return SimpleRequest(HSVC_CAST_ICAR_MSG_OPEN_SESSION);
}

int CastIcarApi::StartBtService(void)
{
	return SimpleRequest(HSVC_CAST_ICAR_MSG_START_BT_SVC);
}

int CastIcarApi::StopBtService(void)
{
	return SimpleRequest(HSVC_CAST_ICAR_MSG_STOP_BT_SVC);
}

int CastIcarApi::StartUmService(void)
{
	return SimpleRequest(HSVC_CAST_ICAR_MSG_START_UM_SVC);
}

int CastIcarApi::StopUmService(void)
{
	return SimpleRequest(HSVC_CAST_ICAR_MSG_STOP_UM_SVC);
}

int CastIcarApi::TrigerStartPlay(void)
{
	return SimpleRequest(HSVC_CAST_ICAR_MSG_TRIGGER_START_PLAY);
}

int CastIcarApi::TrigerStopPlay(void)
{
	return SimpleRequest(HSVC_CAST_ICAR_MSG_TRIGGER_STOP_PLAY);
}

int CastIcarApi::IsWiredDemo(void)
{
	return SimpleRequest(HSVC_CAST_ICAR_MSG_IS_WIRED_DEMO);
}

int CastIcarApi::IsWirelessDemo(void)
{
	return SimpleRequest(HSVC_CAST_ICAR_MSG_IS_WIRELESS_DEMO);
}

int CastIcarApi::BackToHomeMenu(void)
{
	return SimpleRequest(HSVC_CAST_ICAR_MSG_BACK_TO_HOME_MENU);
}

int CastIcarApi::BackToIcar(void)
{
	return SimpleRequest(HSVC_CAST_ICAR_MSG_BACK_TO_ICAR);
}

int CastIcarApi::TakeVideo(HsvcCastIcarCtrlConstraint constraint)
{
	return SimpleRequest(HSVC_CAST_ICAR_MSG_TAKE_VIDEO, (void *)constraint);
}

int CastIcarApi::UnTakeVideo(void)
{
	return SimpleRequest(HSVC_CAST_ICAR_MSG_UNTAKE_VIDEO);
}

int CastIcarApi::TakeAudio(HsvcCastIcarCtrlConstraint constraint)
{
	return SimpleRequest(HSVC_CAST_ICAR_MSG_TAKE_AUDIO, (void *)constraint);
}

int CastIcarApi::UnTakeAudio(void)
{
	return SimpleRequest(HSVC_CAST_ICAR_MSG_UNTAKE_AUDIO);
}

int CastIcarApi::SetResolution(int width, int height, int fps)
{
	HsvcCastIcarRes *req = (HsvcCastIcarRes *)malloc(sizeof(*req));
	if (!req)
		return -ENOMEM;
	req->width = width;
	req->height = height;
	req->fps = fps;
	return SimpleRequest(HSVC_CAST_ICAR_MSG_SET_RESOLUTION, req, sizeof(*req));
}

int CastIcarApi::SetScreenVertical(int vscreen)
{
	return SimpleRequest(HSVC_CAST_ICAR_MSG_SET_SCREEN_VERTICAL, (void *)vscreen);
}

int CastIcarApi::SetTouchEnable(int enable)
{
	return SimpleRequest(HSVC_CAST_ICAR_MSG_SET_TOUCH_ENABLE, (void *)enable);
}

int CastIcarApi::SetRightHandDrive(int enable)
{
	return SimpleRequest(HSVC_CAST_ICAR_MSG_SET_RIGHT_HAND_DRIVE, (void *)enable);
}

int CastIcarApi::SetAudioOutputMode(HsvcCastIcarAudioOutputMode mode)
{
	return SimpleRequest(HSVC_CAST_ICAR_MSG_SET_AUDIO_OUTPUT_MODE, (void *)mode);
}

int CastIcarApi::SendMediaButton(int press, HsvcCastIcarHidMediaType type)
{
	return SimpleRequest(HSVC_CAST_ICAR_MSG_SEND_MEDIA_BUTTON, (void *)(((int)type << 8) | press));
}

int CastIcarApi::SendTelephony(int press, HsvcCastIcarHidTelephonyType type)
{
	return SimpleRequest(HSVC_CAST_ICAR_MSG_SEND_TELEPHONY, (void *)(((int)type << 8) | press));
}

}
