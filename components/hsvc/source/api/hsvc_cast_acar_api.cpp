#include <stdio.h>
#include <cerrno>
#include <cstring>
#include <cstdlib>
#include <vector>
#include <utility>
#include "hsvc_cast_acar_api.hpp"

namespace HSVC
{

CastAcarApi::CastAcarApi()
{
	mIdentity = SAMGR_GetIdentity(HSVC_CAST_ACAR_SERVICE, NULL);
}

int CastAcarApi::OpenSession(uint32 sessionId)
{
	mSessionId = sessionId;
	return SimpleRequest(HSVC_CAST_ACAR_MSG_OPEN_SESSION);
}

int CastAcarApi::StartBtService(void)
{
	return SimpleRequest(HSVC_CAST_ACAR_MSG_START_BT_SVC);
}

int CastAcarApi::StopBtService(void)
{
	return SimpleRequest(HSVC_CAST_ACAR_MSG_STOP_BT_SVC);
}

int CastAcarApi::StartUmService(void)
{
	return SimpleRequest(HSVC_CAST_ACAR_MSG_START_UM_SVC);
}

int CastAcarApi::StopUmService(void)
{
	return SimpleRequest(HSVC_CAST_ACAR_MSG_STOP_UM_SVC);
}

int CastAcarApi::TrigerStartPlay(void)
{
	return SimpleRequest(HSVC_CAST_ACAR_MSG_TRIGGER_START_PLAY);
}

int CastAcarApi::TrigerStopPlay(void)
{
	return SimpleRequest(HSVC_CAST_ACAR_MSG_TRIGGER_STOP_PLAY);
}

int CastAcarApi::IsWiredDemo(void)
{
	return SimpleRequest(HSVC_CAST_ACAR_MSG_IS_WIRED_DEMO);
}

int CastAcarApi::IsWirelessDemo(void)
{
	return SimpleRequest(HSVC_CAST_ACAR_MSG_IS_WIRELESS_DEMO);
}

int CastAcarApi::BackToHomeMenu(void)
{
	return SimpleRequest(HSVC_CAST_ACAR_MSG_BACK_TO_HOME_MENU);
}

int CastAcarApi::BackToAcar(void)
{
	return SimpleRequest(HSVC_CAST_ACAR_MSG_BACK_TO_ACAR);
}

int CastAcarApi::SetResolution(int width, int height)
{
	HsvcCastAcarRes *req = (HsvcCastAcarRes *)malloc(sizeof(*req));
	if (!req)
		return -ENOMEM;
	req->width = width;
	req->height = height;
	return SimpleRequest(HSVC_CAST_ACAR_MSG_SET_RESOLUTION, req, sizeof(*req));
}

int CastAcarApi::SetScreenVertical(int vscreen)
{
	return SimpleRequest(HSVC_CAST_ACAR_MSG_SET_SCREEN_VERTICAL, (void *)vscreen);
}

int CastAcarApi::SetTouchEnable(int enable)
{
	return SimpleRequest(HSVC_CAST_ACAR_MSG_SET_TOUCH_ENABLE, (void *)enable);
}

int CastAcarApi::AudioFocus(HsvcCastAcarAudioFocusMode mode, HsvcCastAcarAudioFocusType type)
{
	HsvcCastAcarAudioFocusReq *req = (HsvcCastAcarAudioFocusReq *)malloc(sizeof(*req));
	if (!req)
		return -ENOMEM;
	req->mode = mode;
	req->type = type;
	return SimpleRequest(HSVC_CAST_ACAR_MSG_AUDIO_FOCUS, req, sizeof(*req));
}

int CastAcarApi::SetDiverPostion(HsvcCastAcarDriverPositionType type)
{
	HsvcCastAcarDriverPositionReq *req = (HsvcCastAcarDriverPositionReq *)malloc(sizeof(*req));
	if (!req)
		return -ENOMEM;
	req->type = type;
	return SimpleRequest(HSVC_CAST_ACAR_MSG_SET_DRIVER_POSITION, req, sizeof(*req));
}

int CastAcarApi::SetAudioOutputMode(HsvcCastAcarAudioOutputMode mode)
{
	HsvcCastAcarAudioOutputModeReq *req = (HsvcCastAcarAudioOutputModeReq *)malloc(sizeof(*req));
	if (!req)
		return -ENOMEM;
	req->mode = mode;
	return SimpleRequest(HSVC_CAST_ACAR_MSG_SET_AUDIO_OUTPUT_MODE, req, sizeof(*req));
}

int CastAcarApi::SendButtonEvent(HsvcCastAcarButtonEventType code, bool pressed, bool longpress)
{
	HsvcCastAcarButtonEventReq *req = (HsvcCastAcarButtonEventReq *)malloc(sizeof(*req));
	if (!req)
		return -ENOMEM;
	req->code = code;
	req->pressed = pressed;
	req->longpress = longpress;
	return SimpleRequest(HSVC_CAST_ACAR_MSG_SEND_BUTTON_EVENT, req, sizeof(*req));
}

int CastAcarApi::SetVideoDensity(int density)
{
	HsvcCastAcarVideoDensityReq *req = (HsvcCastAcarVideoDensityReq *)malloc(sizeof(*req));
	if (!req)
		return -ENOMEM;
	req->density = density;
	return SimpleRequest(HSVC_CAST_ACAR_MSG_SET_VIDEO_DENSITY, req, sizeof(*req));
}

}
