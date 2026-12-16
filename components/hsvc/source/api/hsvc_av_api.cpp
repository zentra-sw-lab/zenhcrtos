#include <stdio.h>
#include <cerrno>
#include <cstring>
#include <cstdlib>
#include <vector>
#include <utility>
#include "hsvc_av_api.hpp"
#include "hsvc_av.h"

namespace HSVC
{

AvApi::AvApi()
{
	mIdentity = SAMGR_GetIdentity(HSVC_AV_SERVICE, NULL);
}

int AvApi::OpenSession(uint32 sessionId)
{
	mSessionId = sessionId;
	return SimpleRequest(HSVC_AV_MSG_OPEN_SESSION);
}

int AvApi::OpenSession(uint32 sessionId, HsvcAvSetPlayerArgsReq &args)
{
	mSessionId = sessionId;
	HsvcAvSetPlayerArgsReq *req = (HsvcAvSetPlayerArgsReq *)::malloc(sizeof(HsvcAvSetPlayerArgsReq));
	if (!req)
		return -ENOMEM;
	*req = args;
	return SimpleRequest(HSVC_AV_MSG_OPEN_SESSION, req, sizeof(*req));
}

int AvApi::Create(const char *uri, unsigned int numSubtt, const char *const *subtt,
	const char *uri2nd, HsvcAvType avType, unsigned int numExtAudio,
	const char *const *extAudio, const char *defaultAudioPath)
{
	uint32 len = sizeof(HsvcAvCreateReq);
	uint32 offset = sizeof(HsvcAvCreateReq);
	uint32 uri_len, uri2nd_len = 0, default_audio_len = 0;
	std::vector<int> subtt_len(numSubtt);
	std::vector<int> ext_audio_len(numExtAudio);

	uri_len = strlen(uri) + 1;
	len += uri_len;
	if (uri2nd) {
		uri2nd_len = strlen(uri2nd) + 1;
		len += uri2nd_len;
	}
	for (auto i = 0; i < numSubtt; i++) {
		subtt_len[i] = strlen(subtt[i]) + 1;
		len += subtt_len[i];
	}
	for (auto i = 0; i < numExtAudio; i++) {
		ext_audio_len[i] = strlen(extAudio[i]) + 1;
		len += ext_audio_len[i];
	}
	if (defaultAudioPath) {
		default_audio_len = strlen(defaultAudioPath) + 1;
		len += default_audio_len;
	}
	HsvcAvCreateReq *req = (HsvcAvCreateReq *)::malloc(len);
	if (!req)
		return -ENOMEM;
	memset(req, 0, len);
	req->numSubtt = numSubtt;
	req->numExtAudio = numExtAudio;
	req->offsetUri = offset;
	req->mediaType = avType;
	char *buf = req->buf;
	strcpy(buf, uri);
	buf += uri_len;
	offset += uri_len;
	if (uri2nd) {
		req->offsetUri2nd = offset;
		strcpy(buf, uri2nd);
		buf += uri2nd_len;
		offset += uri2nd_len;
	}

	for (auto i = 0; i < numSubtt; i++) {
		req->offsetSubtt[i] = offset;
		strcpy(buf, subtt[i]);
		buf += subtt_len[i];
		offset += subtt_len[i];
	}

	for (auto i = 0; i < numExtAudio; i++) {
		req->offsetExtAudio[i] = offset;
		strcpy(buf, extAudio[i]);
		buf += ext_audio_len[i];
		offset += ext_audio_len[i];
	}

	if (defaultAudioPath) {
		req->offsetDefaultAudio = offset;
		strcpy(buf, defaultAudioPath);
	}

	return SimpleRequest(HSVC_AV_MSG_CREATE, req, len);
}

int AvApi::Play(void)
{
	return SimpleRequest(HSVC_AV_MSG_PLAY);
}

int AvApi::CreateAndPlay(const char *uri, unsigned int numSubtt, const char *const *subtt,
	const char *uri2nd, HsvcAvType avType, unsigned int numExtAudio,
	const char *const *extAudio, const char *defaultAudioPath)
{
	int ret = Create(uri, numSubtt, subtt, uri2nd, avType, numExtAudio, extAudio, defaultAudioPath);
	if (ret == 0)
		ret = Play();
	return ret;
}

int AvApi::Stop(void)
{
	return SimpleRequest(HSVC_AV_MSG_STOP);
}

int AvApi::Stop(const HsvcAvStopReq& args)
{
	HsvcAvStopReq *req = (HsvcAvStopReq*)std::malloc(sizeof(HsvcAvStopReq));
	if(!req)
		return -ENOMEM;
	*req = args;
	return SimpleRequest(HSVC_AV_MSG_STOP, req, sizeof(*req));
}

int AvApi::Pause(void)
{
	return SimpleRequest(HSVC_AV_MSG_PAUSE);
}

int AvApi::Resume(void)
{
	return SimpleRequest(HSVC_AV_MSG_RESUME);
}

int AvApi::Seek(unsigned int seconds)
{
	return SimpleRequest(HSVC_AV_MSG_SEEK, (void *)seconds);
}

int AvApi::SetPlayRate(float rate)
{
	return SimpleRequest(HSVC_AV_MSG_SET_PLAY_RATE, (void *)(*(uint32_t *)&rate));
}

int AvApi::SetAudioTrack(int track)
{
	return SimpleRequest(HSVC_AV_MSG_SET_AUDIO_TRACK, (void *)track);
}

int AvApi::SetVideoTrack(int track)
{
	return SimpleRequest(HSVC_AV_MSG_SET_VIDEO_TRACK, (void *)track);
}

int AvApi::SetVideoEnable(bool enable)
{
	return SimpleRequest(HSVC_AV_MSG_SET_VIDEO_ENABLE, (void *)(intptr_t)enable);
}

int AvApi::SetSubttTrack(int track)
{
	return SimpleRequest(HSVC_AV_MSG_SET_SUBTT_TRACK, (void *)track);
}

unsigned int AvApi::GetPosition(void)
{
	return (unsigned int)SimpleRequest(HSVC_AV_MSG_GET_POSITION);
}

unsigned int AvApi::GetDuration(void)
{
	return (unsigned int)SimpleRequest(HSVC_AV_MSG_GET_DURATION);
}

struct GetAvInfoCallbackResult : CallbackResult
{
	AvApi::GetAvInfoResult &avInfo;
	GetAvInfoCallbackResult(AvApi::GetAvInfoResult &avInfo, int ret = -1)
		: avInfo(avInfo)
		, CallbackResult(ret) {}
};

int AvApi::GetAvInfo(GetAvInfoResult &avInfo)
{
	GetAvInfoCallbackResult result(avInfo);
	Handler handler = [](const Request *request, const Response *response)
	{
		auto r = static_cast<GetAvInfoCallbackResult *>((void *)request->opaque);
		HsvcAvGetAvInfoResp *resp = (HsvcAvGetAvInfoResp *)response->data;
		if (!resp)
			return;
		r->ret = 0;
		r->avInfo.duration = resp->duration;
		r->avInfo.fileSize = resp->fileSize;
		r->avInfo.bitRate = resp->bitRate;
		r->avInfo.isLive = resp->isLive;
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
	return SimpleRequest(HSVC_AV_MSG_GET_AV_INFO, handler, result);
}

struct GetCurrentVideoInfoCallbackResult : CallbackResult
{
	HsvcAvInfo &info;
	GetCurrentVideoInfoCallbackResult(HsvcAvInfo &info, int ret = -1)
		: info(info)
		, CallbackResult(ret) {}
};

int AvApi::GetCurrentVideoInfo(HsvcAvInfo &info)
{
	GetCurrentVideoInfoCallbackResult result(info);
	Handler handler = [](const Request *request, const Response *response)
	{
		auto r = static_cast<GetCurrentVideoInfoCallbackResult *>((void *)request->opaque);
		HsvcAvInfo *info = (HsvcAvInfo *)response->data;
		if (!info)
			return;
		r->ret = 0;
		r->info = *info;
	};

	return SimpleRequest(HSVC_AV_MSG_GET_CURRENT_VIDEO_INFO, handler, result);
}

struct GetMusicMetaInfoCallbackResult : CallbackResult
{
	HsvcAvGetMusicMetaInfoResp &info;
	GetMusicMetaInfoCallbackResult(HsvcAvGetMusicMetaInfoResp &info, int ret = -1)
		: info(info)
		, CallbackResult(ret) {}
};

int AvApi::GetMusicMetaInfo(HsvcAvGetMusicMetaInfoResp &info)
{
	GetMusicMetaInfoCallbackResult result(info);
	Handler handler = [](const Request *request, const Response *response)
	{
		auto r = static_cast<GetMusicMetaInfoCallbackResult *>((void *)request->opaque);
		HsvcAvGetMusicMetaInfoResp *info = (HsvcAvGetMusicMetaInfoResp *)response->data;
		if (!info)
			return;
		r->ret = 0;
		r->info = *info;
	};
	return SimpleRequest(HSVC_AV_MSG_GET_MUSIC_META_INFO, handler, result);
}

struct GetPhotoMetaInfoCallbackResult : CallbackResult
{
	HsvcAvGetPhotoMetaInfoResp &info;
	GetPhotoMetaInfoCallbackResult(HsvcAvGetPhotoMetaInfoResp &info, int ret = -1)
		: info(info)
		, CallbackResult(ret) {}
};

int AvApi::GetPhotoMetaInfo(HsvcAvGetPhotoMetaInfoResp &info)
{
	GetPhotoMetaInfoCallbackResult result(info);
	Handler handler = [](const Request *request, const Response *response)
	{
		auto r = static_cast<GetPhotoMetaInfoCallbackResult *>((void *)request->opaque);
		HsvcAvGetPhotoMetaInfoResp *info = (HsvcAvGetPhotoMetaInfoResp *)response->data;
		if (!info)
			return;
		r->ret = 0;
		r->info = *info;
	};
	return SimpleRequest(HSVC_AV_MSG_GET_PHOTO_META_INFO, handler, result);
}

struct GetAttachmentCallbackResult : CallbackResult
{
	std::vector<unsigned char> &mjpg;
	GetAttachmentCallbackResult(std::vector<unsigned char> &mjpg, int ret = -1)
		: mjpg(mjpg)
		, CallbackResult(ret) {}
};

int AvApi::GetAttachment(std::vector<unsigned char> &mjpg)
{
	GetAttachmentCallbackResult result(mjpg);
	Handler handler = [](const Request *request, const Response *response)
	{
		auto r = static_cast<GetAttachmentCallbackResult *>((void *)request->opaque);
		HsvcAvGetAttachmentResp *resp = (HsvcAvGetAttachmentResp *)response->data;
		if (!resp)
			return;
		r->ret = 0;
		r->mjpg.resize(resp->mjpgSize);
		std::memcpy(r->mjpg.data(), resp->mjpg, resp->mjpgSize);
	};
	return SimpleRequest(HSVC_AV_MSG_GET_ATTACHMENT, handler, result);
}

struct TranscodeSyncResult : CallbackResult
{
	AvApi::TranscodeResult &out;
	std::vector<unsigned char> &data;
	TranscodeSyncResult(AvApi::TranscodeResult &out, std::vector<unsigned char> &data, int ret = -1)
		: out(out)
		, data(data)
		, CallbackResult(ret) {}
};

int AvApi::TranscodeSync(HsvcAvTranscodeReq &inReq, TranscodeResult &out, std::vector<unsigned char> &data)
{
	HsvcAvTranscodeReq *req = (HsvcAvTranscodeReq *)::malloc(sizeof(*req));
	if (!req)
		return -ENOMEM;
	*req = inReq;
	TranscodeSyncResult result(out, data);
	Handler handler = [](const Request *request, const Response *response)
	{
		auto r = static_cast<TranscodeSyncResult *>((void *)request->opaque);
		HsvcAvTranscodeResp *resp = (HsvcAvTranscodeResp *)response->data;
		if (!resp)
			return;
		r->ret = 0;
		r->out = *resp;
		r->data.resize(r->out.size);
		std::memcpy(r->data.data(), resp->data, r->out.size);
	};
	return SimpleRequest(HSVC_AV_MSG_TRANSCODE_SYNC, handler, result, req, sizeof(*req));
}

int AvApi::TranscodeAsync(HsvcAvTranscodeReq &inReq)
{
	HsvcAvTranscodeReq *req = (HsvcAvTranscodeReq *)::malloc(sizeof(*req));
	if (!req)
		return -ENOMEM;
	*req = inReq;
	return SimpleRequest(HSVC_AV_MSG_TRANSCODE_ASYNC, req, sizeof(*req));
}

int AvApi::TranscodeAsyncWithPrio(HsvcAvTranscodeReq &inReq)
{
	HsvcAvTranscodeReq *req = (HsvcAvTranscodeReq *)::malloc(sizeof(*req));
	if (!req)
		return -ENOMEM;
	*req = inReq;
	return SimpleRequest(HSVC_AV_MSG_TRANSCODE_ASYNC_WITH_PRIO, req, sizeof(*req));
}

int AvApi::TranscodeAsyncSetQueueSize(int size)
{
	return SimpleRequest(HSVC_AV_MSG_TRANSCODE_ASYNC_SET_QUEUE_SIZE, (void *)size);
}

int AvApi::TranscodeAsyncCancel(void)
{
	return SimpleRequest(HSVC_AV_MSG_TRANSCODE_ASYNC_CANCEL);
}

int AvApi::TranscodeAsyncStop(void)
{
	return SimpleRequest(HSVC_AV_MSG_TRANSCODE_ASYNC_STOP);
}

int AvApi::SpectrumStart(void)
{
	return SimpleRequest(HSVC_AV_MSG_SPECTRUM_START);
}

int AvApi::SpectrumStart(int numCol, int refreshInterval)
{
	HsvcSpectrumArgs *req = (HsvcSpectrumArgs *)malloc(sizeof(*req));
	if (!req)
		return -ENOMEM;
	req->sessionId = mSessionId;
	req->numCol = numCol;
	req->refreshInterval = refreshInterval;
	return SimpleRequest(HSVC_AV_MSG_SPECTRUM_START, req, sizeof(*req));
}

int AvApi::SpectrumStop(void)
{
	return SimpleRequest(HSVC_AV_MSG_SPECTRUM_STOP);
}

int AvApi::SetEffect(HsvcPhotoEffectType effect)
{
	return SimpleRequest(HSVC_AV_MSG_SET_EFFECT, (void *)effect);
}

int AvApi::SetPhotoSwipeInteractive(bool enable)
{
	return SimpleRequest(HSVC_AV_MSG_SET_PHOTO_SWIPE,
		HSVC_AV_PHOTO_SWIPE_PACK(HSVC_AV_PHOTO_SWIPE_CMD_INTERACTIVE, enable ? 1 : 0));
}

int AvApi::SetPhotoSwipeProgress(int percent)
{
	return SimpleRequest(HSVC_AV_MSG_SET_PHOTO_SWIPE,
		HSVC_AV_PHOTO_SWIPE_PACK(HSVC_AV_PHOTO_SWIPE_CMD_PROGRESS, percent));
}

int AvApi::FinishPhotoSwipe(bool commit)
{
	return SimpleRequest(HSVC_AV_MSG_SET_PHOTO_SWIPE,
		HSVC_AV_PHOTO_SWIPE_PACK(HSVC_AV_PHOTO_SWIPE_CMD_FINISH, commit ? 1 : 0));
}

int AvApi::SetPhotoNeighbors(const char *prevUri, const char *nextUri)
{
	size_t prevLen = (prevUri && prevUri[0]) ? strlen(prevUri) + 1 : 0;
	size_t nextLen = (nextUri && nextUri[0]) ? strlen(nextUri) + 1 : 0;
	size_t len = sizeof(HsvcAvSetPhotoNeighborsReq) + prevLen + nextLen;
	HsvcAvSetPhotoNeighborsReq *req = (HsvcAvSetPhotoNeighborsReq *)::malloc(len);
	if (!req)
		return -ENOMEM;
	memset(req, 0, len);
	char *buf = req->buf;
	unsigned int offset = sizeof(HsvcAvSetPhotoNeighborsReq);
	if (prevLen) {
		req->offsetPrev = offset;
		memcpy(buf, prevUri, prevLen);
		buf += prevLen;
		offset += prevLen;
	}
	if (nextLen) {
		req->offsetNext = offset;
		memcpy(buf, nextUri, nextLen);
	}
	return SimpleRequest(HSVC_AV_MSG_SET_PHOTO_NEIGHBORS, req, (uint32)len);
}

int AvApi::PhotoForegroundDecoding(void)
{
	return SimpleRequest(HSVC_AV_MSG_GET_PHOTO_FOREGROUND_DECODING);
}

int AvApi::SetDisplayMode(HsvcPhotoDisplayMode mode)
{
	return SimpleRequest(HSVC_AV_MSG_SET_DISPLAY_MODE, (void *)mode);
}

int AvApi::SetMultiGridMode(HsvcPhotoMultiGridMode grid)
{
	return SimpleRequest(HSVC_AV_MSG_SET_MULTI_GRID_MODE, (void *)grid);
}

int AvApi::PhotoClockwise(void)
{
	return SimpleRequest(HSVC_AV_MSG_PHOTO_CLOCKWISE);
}

int AvApi::PhotoAntiClockwise(void)
{
	return SimpleRequest(HSVC_AV_MSG_PHOTO_ANTICLOCKWISE);
}

struct GetPhotoInfoCallbackResult : CallbackResult
{
	HsvcAvGetPhotoInfoResp &info;
	GetPhotoInfoCallbackResult(HsvcAvGetPhotoInfoResp &info, int ret = -1)
		: info(info)
		, CallbackResult(ret) {}
};

int AvApi::GetPhotoInfo(HsvcAvGetPhotoInfoResp &info)
{
	GetPhotoInfoCallbackResult result(info);
	Handler handler = [](const Request *request, const Response *response)
	{
		auto r = static_cast<GetPhotoInfoCallbackResult *>((void *)request->opaque);
		HsvcAvGetPhotoInfoResp *info = (HsvcAvGetPhotoInfoResp *)response->data;
		if (!info)
			return;
		r->ret = 0;
		r->info = *info;
	};
	return SimpleRequest(HSVC_AV_MSG_GET_PHOTO_INFO, handler, result);
}

int AvApi::SetPlayerArgs(HsvcAvSetPlayerArgsReq &args)
{
	HsvcAvSetPlayerArgsReq *req = (HsvcAvSetPlayerArgsReq *)::malloc(sizeof(HsvcAvSetPlayerArgsReq));
	if (!req)
		return -ENOMEM;
	*req = args;
	return SimpleRequest(HSVC_AV_MSG_SET_PLAYER_ARGS, req, sizeof(*req));
}

struct GetPlayerArgsCallbackResult : CallbackResult
{
	HsvcAvSetPlayerArgsReq &args;
	GetPlayerArgsCallbackResult(HsvcAvSetPlayerArgsReq &args, int ret = -1)
		: args(args)
		, CallbackResult(ret) {}
};

int AvApi::GetPlayerArgs(HsvcAvSetPlayerArgsReq &args)
{
	GetPlayerArgsCallbackResult result(args);
	Handler handler = [](const Request *request, const Response *response)
	{
		auto r = static_cast<GetPlayerArgsCallbackResult *>((void *)request->opaque);
		HsvcAvSetPlayerArgsReq *resp = (HsvcAvSetPlayerArgsReq *)response->data;
		if (!resp)
			return;
		r->ret = 0;
		r->args = *resp;
	};
	return SimpleRequest(HSVC_AV_MSG_GET_PLAYER_ARGS, handler, result);
}

int AvApi::GetRotateType(void)
{
	return SimpleRequest(HSVC_AV_MSG_GET_ROTATE_TYPE);
}

int AvApi::GetlistIsEmpty(void)
{
	return SimpleRequest(HSVC_AV_MSG_GET_LIST_IS_EMPTY);
}

}
