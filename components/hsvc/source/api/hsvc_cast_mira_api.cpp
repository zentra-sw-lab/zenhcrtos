#include <stdio.h>
#include <cerrno>
#include <cstring>
#include <cstdlib>
#include <vector>
#include <utility>
#include "hsvc_cast_mira_api.hpp"

namespace HSVC
{

CastMiraApi::CastMiraApi()
{
	mIdentity = SAMGR_GetIdentity(HSVC_CAST_MIRA_SERVICE, NULL);
}

int CastMiraApi::OpenSession(uint32 sessionId)
{
	mSessionId = sessionId;
	return SimpleRequest(HSVC_CAST_MIRA_MSG_OPEN_SESSION);
}

int CastMiraApi::StartService(void)
{
	return SimpleRequest(HSVC_CAST_MIRA_MSG_START_SVC);
}

int CastMiraApi::WaitStartService(void)
{
	return SimpleRequest(HSVC_CAST_MIRA_MSG_WAIT_START_SVC);
}

int CastMiraApi::StopService(void)
{
	return SimpleRequest(HSVC_CAST_MIRA_MSG_STOP_SVC);
}

int CastMiraApi::Stop(void)
{
	return SimpleRequest(HSVC_CAST_MIRA_MSG_STOP_PLAYING);
}

int CastMiraApi::TrigerStartPlay(void)
{
	return SimpleRequest(HSVC_CAST_MIRA_MSG_TRIGGER_START_PLAY);
}

int CastMiraApi::TrigerStopPlay(void)
{
	return SimpleRequest(HSVC_CAST_MIRA_MSG_TRIGGER_STOP_PLAY);
}

int CastMiraApi::TakeVideo(void)
{
	return SimpleRequest(HSVC_CAST_MIRA_MSG_TAKE_VIDEO);
}

int CastMiraApi::UnTakeVideo(void)
{
	return SimpleRequest(HSVC_CAST_MIRA_MSG_UNTAKE_VIDEO);
}

int CastMiraApi::TakeAudio(void)
{
	return SimpleRequest(HSVC_CAST_MIRA_MSG_TAKE_AUDIO);
}

int CastMiraApi::UnTakeAudio(void)
{
	return SimpleRequest(HSVC_CAST_MIRA_MSG_UNTAKE_AUDIO);
}

int CastMiraApi::ReqIDR(void)
{
	return SimpleRequest(HSVC_CAST_MIRA_MSG_REQUEST_IDR);
}

}
