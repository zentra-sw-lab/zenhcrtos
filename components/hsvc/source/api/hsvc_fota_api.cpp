#include <stdio.h>
#include <cerrno>
#include <cstring>
#include <cstdlib>
#include <utility>
#include "hsvc_fota_api.hpp"

#define MOUNT_ROOT_DIR ("/media")

namespace HSVC
{

FotaApi::FotaApi()
{
	mIdentity = SAMGR_GetIdentity(HSVC_FOTA_SERVICE, NULL);
}

int FotaApi::OpenSession(uint32 sessionId)
{
	mSessionId = sessionId;
	return SimpleRequest(HSVC_FOTA_MSG_OPEN_SESSION);
}


int FotaApi::UpgradeCheck(const char *urlPath, uint32_t userData)
{
	int reqLen = sizeof(HsvcFotaUrlArgs);
	if (urlPath)
		reqLen += strlen(urlPath) +1;

	HsvcFotaUrlArgs *req = (HsvcFotaUrlArgs *)::malloc(reqLen);
	if (!req)
		return -ENOMEM;

	::memset(req, 0, reqLen);
	if (urlPath) {
		strcpy(req->urlPath, urlPath);
		req->urlLength = strlen(urlPath);
	}
	req->userData = userData;

	return SimpleRequest(HSVC_FOTA_MSG_URL_CHECK, req, sizeof(*req));
}

int FotaApi::UpgradeCheck(const char *buffer, uint32_t bufLength, uint32_t userData)
{
	if (!buffer || !bufLength)
		return -1;

	HsvcFotaMemArgs *req = (HsvcFotaMemArgs *)::malloc(sizeof(HsvcFotaMemArgs));
	if (!req)
		return -ENOMEM;

	::memset(req, 0, sizeof(HsvcFotaMemArgs));
	req->buffer = buffer;
	req->bufLength = bufLength;
	req->userData = userData;

	return SimpleRequest(HSVC_FOTA_MSG_MEM_CHECK, req, sizeof(*req));
}

int FotaApi::UpgradeStart(const char *urlPath, uint32_t userData)
{
	int reqLen = sizeof(HsvcFotaUrlArgs);
	if (urlPath)
		reqLen += strlen(urlPath) +1;

	HsvcFotaUrlArgs *req = (HsvcFotaUrlArgs *)::malloc(reqLen);
	if (!req)
		return -ENOMEM;

	::memset(req, 0, reqLen);
	if (urlPath) {
		strcpy(req->urlPath, urlPath);
		req->urlLength = strlen(urlPath);
	}
	req->userData = userData;

	return SimpleRequest(HSVC_FOTA_MSG_URL_START, req, sizeof(*req));
}

int FotaApi::UpgradeStart(const char *buffer, uint32_t bufLength, uint32_t userData)
{
	if (!buffer || !bufLength)
		return -1;

	HsvcFotaMemArgs *req = (HsvcFotaMemArgs *)::malloc(sizeof(HsvcFotaMemArgs));
	if (!req)
		return -ENOMEM;

	::memset(req, 0, sizeof(HsvcFotaMemArgs));
	req->buffer = buffer;
	req->bufLength = bufLength;
	req->userData = userData;

	return SimpleRequest(HSVC_FOTA_MSG_MEM_START, req, sizeof(*req));
}

int FotaApi::UpgradeGetDiskCount(void)
{
	return SimpleRequest(HSVC_FOTA_MSG_GET_DISK_COUNT);
}

struct GetUpgUrlPathNameCallbackResult : CallbackResult
{
	char *fullPath;
	GetUpgUrlPathNameCallbackResult(char *fullPath, int ret = -1)
		: fullPath(fullPath)
		, CallbackResult(ret) {}
};

int FotaApi::UpgradeUrlPathNameGet(char *fullPath)
{
	GetUpgUrlPathNameCallbackResult result(fullPath);
	Handler handler = [](const Request *request, const Response *response)
	{
		auto r = static_cast<GetUpgUrlPathNameCallbackResult *>((void *)request->opaque);
		HsvcFotaUrlArgs *resp = (HsvcFotaUrlArgs *)response->data;
		if (!resp)
			return;

		r->ret = 0;
		r->fullPath[0] = '\0';
		strncpy(r->fullPath, resp->urlPath, resp->urlLength);
	};

	return SimpleRequest(HSVC_FOTA_MSG_URL_PATH_NAME_GET, handler, result);
}


}
