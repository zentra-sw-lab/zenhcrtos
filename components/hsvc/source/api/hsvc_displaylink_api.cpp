#include "hsvc_displaylink_api.hpp"

#include <cerrno>
#include <cstdint>
#include <cstdlib>

namespace HSVC
{

template <typename T> struct DisplayLinkCallbackResult : CallbackResult {
	T &data;
	DisplayLinkCallbackResult(T &rData, int ret = -1)
		: data(rData)
		, CallbackResult(ret) {}
};

DisplayLinkApi::DisplayLinkApi()
{
	mIdentity = SAMGR_GetIdentity(HSVC_DISPLAYLINK_SERVICE, NULL);
}

int DisplayLinkApi::Start(void)
{
	return SimpleRequest(HSVC_DISPLAYLINK_MSG_START);
}

int DisplayLinkApi::Stop(void)
{
	return SimpleRequest(HSVC_DISPLAYLINK_MSG_STOP);
}

int DisplayLinkApi::SetAudioMode(HsvcDisplayLinkAudioMode mode)
{
	HsvcDisplayLinkSetAudioModeReq *reqData =
		(HsvcDisplayLinkSetAudioModeReq *)::malloc(sizeof(*reqData));
	if (reqData == NULL)
		return -ENOMEM;
	reqData->mode = mode;
	return SimpleRequest(HSVC_DISPLAYLINK_MSG_SET_AUDIO_MODE, reqData, sizeof(*reqData));
}

int DisplayLinkApi::SetVdecProfile(HsvcDisplayLinkVdecProfile profile)
{
	HsvcDisplayLinkSetVdecProfileReq *reqData =
		(HsvcDisplayLinkSetVdecProfileReq *)::malloc(sizeof(*reqData));
	if (reqData == NULL)
		return -ENOMEM;
	reqData->profile = profile;
	return SimpleRequest(HSVC_DISPLAYLINK_MSG_SET_VDEC_PROFILE, reqData, sizeof(*reqData));
}

int DisplayLinkApi::GetRuntimeStatus(HsvcDisplayLinkRuntimeStatus &status)
{
	DisplayLinkCallbackResult<HsvcDisplayLinkRuntimeStatus> cbResult(status);
	Handler handler = [](const Request *request, const Response *response)
	{
		auto *cb =
			reinterpret_cast<DisplayLinkCallbackResult<HsvcDisplayLinkRuntimeStatus> *>(
				reinterpret_cast<void *>(request->opaque));
		auto *resp = reinterpret_cast<HsvcDisplayLinkRuntimeStatus *>(response->data);
		if (response == NULL)
			return;
		if (response->len < sizeof(HsvcDisplayLinkRuntimeStatus) || resp == NULL) {
			cb->ret = static_cast<int>(reinterpret_cast<intptr_t>(response->data));
			return;
		}
		cb->ret = 0;
		cb->data = *resp;
	};
	return SimpleRequest(HSVC_DISPLAYLINK_MSG_GET_RUNTIME_STATUS, handler, cbResult);
}

} // namespace HSVC
