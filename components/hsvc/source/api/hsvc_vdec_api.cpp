#include <stdio.h>
#include <cerrno>
#include <cstring>
#include <cstdlib>
#include <utility>
#include "hsvc_vdec_api.hpp"

namespace HSVC
{

VdecApi::VdecApi()
{
	mIdentity = SAMGR_GetIdentity(HSVC_VDEC_SERVICE, NULL);
}

int VdecApi::OpenSession(uint32 sessionId)
{
	mSessionId = sessionId;
	return SimpleRequest(HSVC_VDEC_MSG_OPEN_SESSION);
}

int VdecApi::LogoOn(HsvcVideoLogoType logoType, HsvcDisType disType, HsvcDisLayer disLayer, HsvcMultiDisMode disMode)
{
	if (HSVC_LOGO_TYPE_USER_DEFINE == logoType)
		return -1;
	HsvcVdecLogoReq *req = (HsvcVdecLogoReq *)::malloc(sizeof(HsvcVdecLogoReq));
	if (!req)
		return -ENOMEM;

	::memset(req, 0, sizeof(HsvcVdecLogoReq));
	req->logoType = logoType;
	req->disType = disType;
	req->disLayer = disLayer;
	req->disMode = disMode;

	return SimpleRequest(HSVC_VDEC_MSG_LOGO_ON, req, sizeof(*req));
}

int VdecApi::LogoOn(char *buffer, int length, HsvcDisType disType, HsvcDisLayer disLayer, HsvcMultiDisMode disMode)
{
	if (!buffer)
		return -1;
	HsvcVdecLogoReq *req = (HsvcVdecLogoReq *)::malloc(sizeof(HsvcVdecLogoReq));
	if (!req)
		return -ENOMEM;

	::memset(req, 0, sizeof(HsvcVdecLogoReq));
	req->logoType = HSVC_LOGO_TYPE_USER_DEFINE;
	req->disType = disType;
	req->disLayer = disLayer;
	req->buffer = buffer;
	req->length = length;
	req->disMode = disMode;

	return SimpleRequest(HSVC_VDEC_MSG_LOGO_ON, req, sizeof(*req));
}

int VdecApi::LogoOn(char *logoFile, HsvcDisType disType, HsvcDisLayer disLayer, HsvcMultiDisMode disMode)
{
	if (!logoFile)
		return -1;

	int reqLen = sizeof(HsvcVdecLogoReq) + strlen(logoFile) +1;
	HsvcVdecLogoReq *req = (HsvcVdecLogoReq *)::malloc(reqLen);
	if (!req)
		return -ENOMEM;

	::memset(req, 0, reqLen);
	req->logoType = HSVC_LOGO_TYPE_USER_DEFINE;
	req->disType = disType;
	req->disLayer = disLayer;
	req->disMode = disMode;

	strcpy(req->filePath, logoFile);

	return SimpleRequest(HSVC_VDEC_MSG_LOGO_ON, req, sizeof(*req));
}

int VdecApi::LogoOn(int logoId, HsvcDisType disType, HsvcDisLayer disLayer, HsvcMultiDisMode disMode)
{
	HsvcVdecLogoReq *req = (HsvcVdecLogoReq *)::malloc(sizeof(HsvcVdecLogoReq));
	if (!req)
		return -ENOMEM;
	::memset(req, 0, sizeof(HsvcVdecLogoReq));
	req->logoType = HSVC_LOGO_TYPE_JPEG_ID;
	req->logoId = logoId;
	req->disType = disType;
	req->disLayer = disLayer;
	req->disMode = disMode;
	return SimpleRequest(HSVC_VDEC_MSG_LOGO_ON, req, sizeof(*req));
}
int VdecApi::LogoOff(int keepLogo)
{
	return SimpleRequest(HSVC_VDEC_MSG_LOGO_OFF, (void*)keepLogo, 0);
}

}
