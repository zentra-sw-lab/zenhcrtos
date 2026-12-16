#include <stdio.h>
#include <cerrno>
#include <cstring>
#include <cstdlib>
#include <utility>
#include "hsvc_hdmirx_api.hpp"

namespace HSVC
{

HdmiRxApi::HdmiRxApi()
{
	mIdentity = SAMGR_GetIdentity(HSVC_HDMIRX_SERVICE, NULL);
}

int HdmiRxApi::OpenSession(uint32 sessionId)
{
	mSessionId = sessionId;
	return SimpleRequest(HSVC_HDMIRX_MSG_OPEN_SESSION);
}

int HdmiRxApi::Start(HsvcHdmiRxInitArgs &args)
{
	HsvcHdmiRxInitArgs *req = (HsvcHdmiRxInitArgs *)::malloc(sizeof(HsvcHdmiRxInitArgs));
	if (!req)
		return -ENOMEM;
	*req = args;
	return SimpleRequest(HSVC_HDMIRX_MSG_START, req, sizeof(*req));
}

int HdmiRxApi::Stop(void)
{
	return SimpleRequest(HSVC_HDMIRX_MSG_STOP);
}

int HdmiRxApi::Exit(void)
{
	return SimpleRequest(HSVC_HDMIRX_MSG_EXIT);
}

struct GetStatusCallbackResult : CallbackResult
{
	HsvcHdmiRxStatus &status;
	GetStatusCallbackResult(HsvcHdmiRxStatus &status, int ret = -1)
		: status(status)
		, CallbackResult(ret) {}
};

int HdmiRxApi::GetStatus(HsvcHdmiRxStatus &status)
{
	GetStatusCallbackResult result(status);
	Handler handler = [](const Request *request, const Response *response)
	{
		auto r = static_cast<GetStatusCallbackResult *>((void *)request->opaque);
		HsvcHdmiRxStatus *status = (HsvcHdmiRxStatus*)response->data;
		if (!status) {
			r->ret = -1;
			return;
		}
		r->ret = 0;
		r->status = *status;
	};
	return SimpleRequest(HSVC_HDMIRX_MSG_GET_STATUS, handler, result);
}

bool HdmiRxApi::CecIsActive(void)
{
	int rc = SimpleRequest(HSVC_HDMIRX_CEC_MSG_GET_ACTIVE);
	if (rc > 0)
		return true;
	else
		return false;
}

int HdmiRxApi::CecKeyVolUP(void)
{
	return SimpleRequest(HSVC_HDMIRX_CEC_MSG_KEY_VOL_UP);
}

int HdmiRxApi::CecKeyVolDown(void)
{
	return SimpleRequest(HSVC_HDMIRX_CEC_MSG_KEY_VOL_DOWN);
}

int HdmiRxApi::CecKeyMute(void)
{
	return SimpleRequest(HSVC_HDMIRX_CEC_MSG_KEY_MUTE);
}

int HdmiRxApi::CecKeyUp(void)
{
	return SimpleRequest(HSVC_HDMIRX_CEC_MSG_KEY_UP);
}

int HdmiRxApi::CecKeyDown(void)
{
	return SimpleRequest(HSVC_HDMIRX_CEC_MSG_KEY_DOWN);
}

int HdmiRxApi::CecKeyLeft(void)
{
	return SimpleRequest(HSVC_HDMIRX_CEC_MSG_KEY_LEFT);
}

int HdmiRxApi::CecKeyRight(void)
{
	return SimpleRequest(HSVC_HDMIRX_CEC_MSG_KEY_RIGHT);
}

int HdmiRxApi::CecKeyEnter(void)
{
	return SimpleRequest(HSVC_HDMIRX_CEC_MSG_KEY_ENTER);
}

int HdmiRxApi::CecKeyExit(void)
{
	return SimpleRequest(HSVC_HDMIRX_CEC_MSG_KEY_EXIT);
}

int HdmiRxApi::CecStandby(void)
{
	return SimpleRequest(HSVC_HDMIRX_CEC_MSG_STANDBY);
}

}
