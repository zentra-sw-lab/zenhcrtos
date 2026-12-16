#include <stdio.h>
#include <cerrno>
#include <cstring>
#include <cstdlib>
#include <vector>
#include <utility>
#include "hsvc_cast_hid_api.hpp"

namespace HSVC
{

CastHidApi::CastHidApi()
{
	mIdentity = SAMGR_GetIdentity(HSVC_CAST_HID_SERVICE, NULL);
}

int CastHidApi::OpenSession(uint32 sessionId)
{
	mSessionId = sessionId;
	return SimpleRequest(HSVC_CAST_HID_MSG_OPEN_SESSION);
}

int CastHidApi::StartService(void)
{
	return SimpleRequest(HSVC_CAST_HID_MSG_START_SERVICE);
}

int CastHidApi::StopService(void)
{
	return SimpleRequest(HSVC_CAST_HID_MSG_STOP_SERVICE);
}

int CastHidApi::SetTouchEnable(bool enable)
{
	return SimpleRequest(HSVC_CAST_HID_MSG_SET_TOUCH_ENABLE, (void *)enable, 0);
}

int CastHidApi::FeedEvent(HsvcCastHidFeedInputEventReq &args)
{
	HsvcCastHidFeedInputEventReq *req = (HsvcCastHidFeedInputEventReq *)::malloc(sizeof(HsvcCastHidFeedInputEventReq));
	if (!req)
		return -ENOMEM;
	*req = args;
	return SimpleRequest(HSVC_CAST_HID_MSG_FEED_EVENT, req, sizeof(*req));
}

int CastHidApi::FeedFuncKey(HsvcCastHidFeedFuncKeyReq &args)
{
	HsvcCastHidFeedFuncKeyReq *req = (HsvcCastHidFeedFuncKeyReq *)::malloc(sizeof(HsvcCastHidFeedFuncKeyReq));
	if (!req)
		return -ENOMEM;
	*req = args;
	return SimpleRequest(HSVC_CAST_HID_MSG_FEED_FUNC_KEY, req, sizeof(*req));
}

int CastHidApi::SetIgnoreArea(HsvcCastHidSetIgnoreAreaReq &args)
{
	HsvcCastHidSetIgnoreAreaReq *req = (HsvcCastHidSetIgnoreAreaReq *)::malloc(sizeof(HsvcCastHidSetIgnoreAreaReq));
	if (!req)
		return -ENOMEM;
	*req = args;
	return SimpleRequest(HSVC_CAST_HID_MSG_SET_IGNORE_AREA, req, sizeof(*req));
}

int CastHidApi::IsTpDemo(void)
{
	return SimpleRequest(HSVC_CAST_HID_MSG_IS_TP_DEMO);
}

int CastHidApi::IsTpmDemo(void)
{
	return SimpleRequest(HSVC_CAST_HID_MSG_IS_TPM_DEMO);
}

}
