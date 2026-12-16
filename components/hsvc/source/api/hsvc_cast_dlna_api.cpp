#include <stdio.h>
#include <cerrno>
#include <cstring>
#include <cstdlib>
#include <vector>
#include <utility>
#include "hsvc_cast_dlna_api.hpp"

namespace HSVC
{

CastDlnaApi::CastDlnaApi()
{
	mIdentity = SAMGR_GetIdentity(HSVC_CAST_DLNA_SERVICE, NULL);
}

int CastDlnaApi::OpenSession(uint32 sessionId)
{
	mSessionId = sessionId;
	return SimpleRequest(HSVC_CAST_DLNA_MSG_OPEN_SESSION);
}

int CastDlnaApi::OpenSession(uint32 sessionId, HsvcAvSetPlayerArgsReq &args)
{
	mSessionId = sessionId;
	HsvcAvSetPlayerArgsReq *req = (HsvcAvSetPlayerArgsReq *)::malloc(sizeof(HsvcAvSetPlayerArgsReq));
	if (!req)
		return -ENOMEM;
	*req = args;
	return SimpleRequest(HSVC_CAST_DLNA_MSG_OPEN_SESSION, req, sizeof(*req));
}

int CastDlnaApi::StartService(void)
{
	return SimpleRequest(HSVC_CAST_DLNA_MSG_START_SVC);
}

int CastDlnaApi::StopService(void)
{
	return SimpleRequest(HSVC_CAST_DLNA_MSG_STOP_SVC);
}

int CastDlnaApi::Stop(void)
{
	return SimpleRequest(HSVC_CAST_DLNA_MSG_STOP_PLAYING);
}

int CastDlnaApi::Pause(void)
{
	return SimpleRequest(HSVC_CAST_DLNA_MSG_PAUSE_MEDIA);
}

int CastDlnaApi::Resume(void)
{
	return SimpleRequest(HSVC_CAST_DLNA_MSG_RESUME_MEDIA);
}

int CastDlnaApi::Seek(unsigned int seconds)
{
	return SimpleRequest(HSVC_CAST_DLNA_MSG_SEEK_MEDIA, (void *)seconds);
}

int CastDlnaApi::SetPlayRate(float rate)
{
	return SimpleRequest(HSVC_CAST_DLNA_MSG_SET_PLAY_RATE, (void *)(*(uint32_t *)&rate));
}

int CastDlnaApi::SetAudioTrack(int track)
{
	return SimpleRequest(HSVC_CAST_DLNA_MSG_SET_AUDIO_TRACK, (void *)track);
}

int CastDlnaApi::SetSubttTrack(int track)
{
	return SimpleRequest(HSVC_CAST_DLNA_MSG_SET_SUBTT_TRACK, (void *)track);
}

unsigned int CastDlnaApi::GetPosition(void)
{
	return (unsigned int)SimpleRequest(HSVC_CAST_DLNA_MSG_GET_MEDIA_POSITION);
}

unsigned int CastDlnaApi::GetDuration(void)
{
	return (unsigned int)SimpleRequest(HSVC_CAST_DLNA_MSG_GET_MEDIA_DURATION);
}

struct CastDlnaGetAvInfoCallbackResult : CallbackResult
{
	CastDlnaApi::GetAvInfoResult &avInfo;
	CastDlnaGetAvInfoCallbackResult(CastDlnaApi::GetAvInfoResult &avInfo, int ret = -1)
		: avInfo(avInfo)
		, CallbackResult(ret) {}
};

int CastDlnaApi::GetAvInfo(GetAvInfoResult &avInfo)
{
	CastDlnaGetAvInfoCallbackResult result(avInfo);
	Handler handler = [](const Request *request, const Response *response)
	{
		auto r = static_cast<CastDlnaGetAvInfoCallbackResult *>((void *)request->opaque);
		HsvcAvGetAvInfoResp *resp = (HsvcAvGetAvInfoResp *)response->data;
		if (!resp)
			return;
		r->ret = 0;
		r->avInfo.duration = resp->duration;
		r->avInfo.fileSize = resp->fileSize;
		r->avInfo.bitRate = resp->bitRate;
		r->avInfo.numOfVideo = resp->numOfVideo;
		r->avInfo.numOfAudio = resp->numOfAudio;
		r->avInfo.numOfSubtt = resp->numOfSubtt;
		r->avInfo.currVideo = resp->currVideo;
		r->avInfo.currAudio = resp->currAudio;
		r->avInfo.currSubtt = resp->currSubtt;
		int num = r->avInfo.numOfVideo + r->avInfo.numOfAudio + r->avInfo.numOfSubtt;
		r->avInfo.avInfo.resize(num);
		for (auto i = 0; i < num; i++)
			r->avInfo.avInfo[i] = resp->avInfo[i];
	};
	return SimpleRequest(HSVC_CAST_DLNA_MSG_GET_AV_INFO, handler, result);
}

bool CastDlnaApi::IsLive(void)
{
	return (bool)SimpleRequest(HSVC_CAST_DLNA_MSG_GET_MEDIA_IS_LIVE);
}

int CastDlnaApi::TrigerStartPlay(void)
{
	return SimpleRequest(HSVC_CAST_DLNA_MSG_TRIGGER_START_PLAY);
}

int CastDlnaApi::TrigerStopPlay(void)
{
	return SimpleRequest(HSVC_CAST_DLNA_MSG_TRIGGER_STOP_PLAY);
}

}
