#include <stdio.h>
#include <cerrno>
#include <cstring>
#include <cstdlib>
#include <vector>
#include <utility>
#include "hsvc_cast_dial_api.hpp"

namespace HSVC
{

CastDialApi::CastDialApi()
{
	mIdentity = SAMGR_GetIdentity(HSVC_CAST_DIAL_SERVICE, NULL);
}

int CastDialApi::OpenSession(uint32 sessionId)
{
	mSessionId = sessionId;
	return SimpleRequest(HSVC_CAST_DIAL_MSG_OPEN_SESSION);
}

int CastDialApi::StartService(void)
{
	return SimpleRequest(HSVC_CAST_DIAL_MSG_START_SVC);
}

int CastDialApi::StopService(void)
{
	return SimpleRequest(HSVC_CAST_DIAL_MSG_STOP_SVC);
}

int CastDialApi::Stop(void)
{
	return SimpleRequest(HSVC_CAST_DIAL_MSG_STOP_PLAYING);
}

int CastDialApi::Pause(void)
{
	return SimpleRequest(HSVC_CAST_DIAL_MSG_PAUSE_MEDIA);
}

int CastDialApi::Resume(void)
{
	return SimpleRequest(HSVC_CAST_DIAL_MSG_RESUME_MEDIA);
}

int CastDialApi::Seek(unsigned int seconds)
{
	return SimpleRequest(HSVC_CAST_DIAL_MSG_SEEK_MEDIA, (void *)seconds);
}

unsigned int CastDialApi::GetPosition(void)
{
	return (unsigned int)SimpleRequest(HSVC_CAST_DIAL_MSG_GET_MEDIA_POSITION);
}

unsigned int CastDialApi::GetDuration(void)
{
	return (unsigned int)SimpleRequest(HSVC_CAST_DIAL_MSG_GET_MEDIA_DURATION);
}

bool CastDialApi::IsLive(void)
{
	return (bool)SimpleRequest(HSVC_CAST_DIAL_MSG_GET_MEDIA_IS_LIVE);
}

int CastDialApi::TrigerStartPlay(void)
{
	return SimpleRequest(HSVC_CAST_DIAL_MSG_TRIGGER_START_PLAY);
}

int CastDialApi::TrigerStopPlay(void)
{
	return SimpleRequest(HSVC_CAST_DIAL_MSG_TRIGGER_STOP_PLAY);
}

int CastDialApi::IsDemo(void)
{
	return SimpleRequest(HSVC_CAST_DIAL_MSG_IS_DEMO);
}

}
