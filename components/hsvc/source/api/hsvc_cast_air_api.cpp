#include <stdio.h>
#include <cerrno>
#include <cstring>
#include <cstdlib>
#include <vector>
#include <utility>
#include "hsvc_cast_air_api.hpp"

namespace HSVC
{

CastAirApi::CastAirApi()
{
	mIdentity = SAMGR_GetIdentity(HSVC_CAST_AIR_SERVICE, NULL);
}

int CastAirApi::OpenSession(uint32 sessionId)
{
	mSessionId = sessionId;
	return SimpleRequest(HSVC_CAST_AIR_MSG_OPEN_SESSION);
}

int CastAirApi::StartAirService(void)
{
	return SimpleRequest(HSVC_CAST_AIR_MSG_START_SVC);
}

int CastAirApi::StopAirService(void)
{
	return SimpleRequest(HSVC_CAST_AIR_MSG_STOP_SVC);
}

int CastAirApi::StartAirp2pService(void)
{
	return SimpleRequest(HSVC_CAST_AIR_MSG_START_P2P_SVC);
}

int CastAirApi::StopAirp2pService(void)
{
	return SimpleRequest(HSVC_CAST_AIR_MSG_STOP_P2P_SVC);
}

int CastAirApi::Stop(void)
{
	return SimpleRequest(HSVC_CAST_AIR_MSG_STOP_PLAYING);
}

int CastAirApi::Pause(void)
{
	return SimpleRequest(HSVC_CAST_AIR_MSG_PAUSE_MEDIA);
}

int CastAirApi::Resume(void)
{
	return SimpleRequest(HSVC_CAST_AIR_MSG_RESUME_MEDIA);
}

int CastAirApi::Seek(unsigned int seconds)
{
	return SimpleRequest(HSVC_CAST_AIR_MSG_SEEK_MEDIA, (void *)seconds);
}

unsigned int CastAirApi::GetPosition(void)
{
	return (unsigned int)SimpleRequest(HSVC_CAST_AIR_MSG_GET_MEDIA_POSITION);
}

unsigned int CastAirApi::GetDuration(void)
{
	return (unsigned int)SimpleRequest(HSVC_CAST_AIR_MSG_GET_MEDIA_DURATION);
}

bool CastAirApi::IsLive(void)
{
	return (bool)SimpleRequest(HSVC_CAST_AIR_MSG_GET_MEDIA_IS_LIVE);
}

int CastAirApi::TrigerStartPlay(void)
{
	return SimpleRequest(HSVC_CAST_AIR_MSG_TRIGGER_START_PLAY);
}

int CastAirApi::TrigerStopPlay(void)
{
	return SimpleRequest(HSVC_CAST_AIR_MSG_TRIGGER_STOP_PLAY);
}

int CastAirApi::IsDemo(void)
{
	return SimpleRequest(HSVC_CAST_AIR_MSG_IS_DEMO);
}

int CastAirApi::IsP2pDemo(void)
{
	return SimpleRequest(HSVC_CAST_AIR_MSG_IS_P2P_DEMO);
}

int CastAirApi::IsHidDemo(void)
{
	return SimpleRequest(HSVC_CAST_AIR_MSG_IS_HID_DEMO);
}

int CastAirApi::IsHidmDemo(void)
{
	return SimpleRequest(HSVC_CAST_AIR_MSG_IS_HIDM_DEMO);
}

int CastAirApi::TakeVideo(void)
{
    return SimpleRequest(HSVC_CAST_AIR_MSG_TAKE_VIDEO);
}

int CastAirApi::UnTakeVideo(void)
{
    return SimpleRequest(HSVC_CAST_AIR_MSG_UNTAKE_VIDEO);
}

int CastAirApi::TakeAudio(void)
{
    return SimpleRequest(HSVC_CAST_AIR_MSG_TAKE_AUDIO);
}

int CastAirApi::UnTakeAudio(void)
{
    return SimpleRequest(HSVC_CAST_AIR_MSG_UNTAKE_AUDIO);
}

}
