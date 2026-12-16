#include <stdio.h>
#include <cerrno>
#include <cstring>
#include <cstdlib>
#include <vector>
#include <utility>
#include "hsvc_cast_hclink_api.hpp"

namespace HSVC
{

CastHclinkApi::CastHclinkApi()
{
	mIdentity = SAMGR_GetIdentity(HSVC_CAST_HCLINK_SERVICE, NULL);
}

int CastHclinkApi::OpenSession(uint32 sessionId)
{
	mSessionId = sessionId;
	return SimpleRequest(HSVC_CAST_HCLINK_MSG_OPEN_SESSION);
}

int CastHclinkApi::StartService(void)
{
	return SimpleRequest(HSVC_CAST_HCLINK_MSG_START_SVC);
}

int CastHclinkApi::WaitStartService(void)
{
	return SimpleRequest(HSVC_CAST_HCLINK_MSG_WAIT_START_SVC);
}

int CastHclinkApi::StopService(void)
{
	return SimpleRequest(HSVC_CAST_HCLINK_MSG_STOP_SVC);
}

int CastHclinkApi::Stop(void)
{
	return SimpleRequest(HSVC_CAST_HCLINK_MSG_STOP_PLAYING);
}

int CastHclinkApi::TrigerStartPlay(void)
{
	return SimpleRequest(HSVC_CAST_HCLINK_MSG_TRIGGER_START_PLAY);
}

int CastHclinkApi::TrigerStopPlay(void)
{
	return SimpleRequest(HSVC_CAST_HCLINK_MSG_TRIGGER_STOP_PLAY);
}

int CastHclinkApi::SetArgs(HsvcCastHclinkSetArgsReq &args)
{
	HsvcCastHclinkSetArgsReq *req = (HsvcCastHclinkSetArgsReq *)::malloc(sizeof(HsvcCastHclinkSetArgsReq));
	if (!req)
		return -ENOMEM;
	*req = args;
	return SimpleRequest(HSVC_CAST_HCLINK_MSG_SET_ARGS, req, sizeof(*req));
}

int CastHclinkApi::UpgStart(const char *filePath)
{
	int fileLen = 0;
	if (filePath)
		fileLen = strlen(filePath);

	int reqLen = sizeof(HsvcCastHclinkApkUpgArgs) + fileLen + 1;
	HsvcCastHclinkApkUpgArgs *upgArgs = (HsvcCastHclinkApkUpgArgs *)::malloc(reqLen);
	if (!upgArgs)
		return -ENOMEM;

	::memset(upgArgs, 0, sizeof(HsvcCastHclinkApkUpgArgs));
	if (filePath) {
		upgArgs->saveType = HSVC_CAST_HCLINK_APKUPG_SAVE_TYPE_FILE;
		upgArgs->fileLen = fileLen;
		strcpy(upgArgs->filePath, filePath);
	}
	else {
		upgArgs->saveType = HSVC_CAST_HCLINK_APKUPG_SAVE_TYPE_MEM;
	}

	return SimpleRequest(HSVC_CAST_HCLINK_MSG_APK_UPGRADE_START, upgArgs, reqLen);
}

int CastHclinkApi::UpgStop(void)
{
	return SimpleRequest(HSVC_CAST_HCLINK_MSG_APK_UPGRADE_STOP);
}

}
