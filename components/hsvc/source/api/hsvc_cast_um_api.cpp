#include <stdio.h>
#include <cerrno>
#include <cstring>
#include <cstdlib>
#include <vector>
#include <utility>
#include "hsvc_cast_um_api.hpp"

namespace HSVC
{

CastUmApi::CastUmApi()
{
	mIdentity = SAMGR_GetIdentity(HSVC_CAST_UM_SERVICE, NULL);
}

int CastUmApi::OpenSession(uint32 sessionId)
{
	mSessionId = sessionId;
	return SimpleRequest(HSVC_CAST_UM_MSG_OPEN_SESSION);
}

int CastUmApi::StartIumService(void)
{
	return SimpleRequest(HSVC_CAST_UM_MSG_START_IUM_SVC);
}

int CastUmApi::StopIumService(void)
{
	return SimpleRequest(HSVC_CAST_UM_MSG_STOP_IUM_SVC);
}

int CastUmApi::StartAumService(void)
{
	return SimpleRequest(HSVC_CAST_UM_MSG_START_AUM_SVC);
}

int CastUmApi::StopAumService(void)
{
	return SimpleRequest(HSVC_CAST_UM_MSG_STOP_AUM_SVC);
}

int CastUmApi::Stop(void)
{
	return SimpleRequest(HSVC_CAST_UM_MSG_STOP_PLAYING);
}

int CastUmApi::SetAumArgs(HsvcCastUmSetAumArgsReq &args)
{
	HsvcCastUmSetAumArgsReq *req = (HsvcCastUmSetAumArgsReq *)::malloc(sizeof(HsvcCastUmSetAumArgsReq));
	if (!req)
		return -ENOMEM;
	*req = args;
	return SimpleRequest(HSVC_CAST_UM_MSG_SET_AUM_ARGS, req, sizeof(*req));
}

int CastUmApi::TrigerStartPlay(void)
{
	return SimpleRequest(HSVC_CAST_UM_MSG_TRIGGER_START_PLAY);
}

int CastUmApi::TrigerStopPlay(void)
{
	return SimpleRequest(HSVC_CAST_UM_MSG_TRIGGER_STOP_PLAY);
}

int CastUmApi::IsDemo(void)
{
	return SimpleRequest(HSVC_CAST_UM_MSG_IS_DEMO);
}

int CastUmApi::IsHidDemo(void)
{
	return SimpleRequest(HSVC_CAST_UM_MSG_IS_HID_DEMO);
}

int CastUmApi::IsHidmDemo(void)
{
	return SimpleRequest(HSVC_CAST_UM_MSG_IS_HIDM_DEMO);
}

int CastUmApi::FactoryReset(void)
{
	return SimpleRequest(HSVC_CAST_UM_MSG_FACTORY_RESET);
}

int CastUmApi::ApkUpgStart(const char *filePath)
{
	int fileLen = 0;
	if (filePath)
		fileLen = strlen(filePath);

	int reqLen = sizeof(HsvcCastUmApkUpgArgs) + fileLen + 1;
	HsvcCastUmApkUpgArgs *upgArgs = (HsvcCastUmApkUpgArgs *)::malloc(reqLen);
	if (!upgArgs)
		return -ENOMEM;

	::memset(upgArgs, 0, sizeof(HsvcCastUmApkUpgArgs));
	if (filePath) {
		upgArgs->saveType = HSVC_CAST_UM_APKUPG_SAVE_TYPE_FILE;
		upgArgs->fileLen = fileLen;
		strcpy(upgArgs->filePath, filePath);
	}
	else {
		upgArgs->saveType = HSVC_CAST_UM_APKUPG_SAVE_TYPE_MEM;
	}

	return SimpleRequest(HSVC_CAST_UM_MSG_APK_UPGRADE_START, upgArgs, reqLen);
}

int CastUmApi::ApkUpgStop(void)
{
	return SimpleRequest(HSVC_CAST_UM_MSG_APK_UPGRADE_STOP);
}

int CastUmApi::SetTouchEnable(int enable)
{
	return SimpleRequest(HSVC_CAST_UM_MSG_SET_TOUCH_ENABLE, (void *)enable);
}

struct GetAumArgsCallbackResult : CallbackResult
{
	HsvcCastUmGetAumArgsResp &args;
	GetAumArgsCallbackResult(HsvcCastUmGetAumArgsResp &args, int ret = -1)
		: args(args)
		, CallbackResult(ret) {}
};

int CastUmApi::GetAumArgs(HsvcCastUmGetAumArgsResp &args)
{
	GetAumArgsCallbackResult result(args);
	Handler handler = [](const Request *request, const Response *response)
	{
		auto r = static_cast<GetAumArgsCallbackResult *>((void *)request->opaque);
		HsvcCastUmGetAumArgsResp *args = (HsvcCastUmGetAumArgsResp *)response->data;
		if (!args)
			return;
		r->ret = 0;
		r->args = *args;
	};

	return SimpleRequest(HSVC_CAST_UM_MSG_GET_AUM_ARGS, handler, result);
}

int CastUmApi::TakeVideo(void)
{
	return SimpleRequest(HSVC_CAST_UM_MSG_TAKE_VIDEO);
}

int CastUmApi::UnTakeVideo(void)
{
	return SimpleRequest(HSVC_CAST_UM_MSG_UNTAKE_VIDEO);
}

int CastUmApi::TakeAudio(void)
{
	return SimpleRequest(HSVC_CAST_UM_MSG_TAKE_AUDIO);
}

int CastUmApi::UnTakeAudio(void)
{
	return SimpleRequest(HSVC_CAST_UM_MSG_UNTAKE_AUDIO);
}

}
