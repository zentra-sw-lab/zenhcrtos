#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "hsvc_hdmi_net_display_api.hpp"

namespace HSVC
{

template <typename T> struct HdmiNetDisplayCallbackResult : CallbackResult {
	T &data;
	HdmiNetDisplayCallbackResult(T &rData, int ret = -1)
		: data(rData)
		, CallbackResult(ret) {}
};

HdmiNetDisplayApi::HdmiNetDisplayApi()
{
	mIdentity = SAMGR_GetIdentity(HSVC_HDMI_NET_DISPLAY_SERVICE, NULL);
}

int HdmiNetDisplayApi::StartSource(const HsvcHdmiNetDisplaySourceStartReq &req)
{
	HsvcHdmiNetDisplaySourceStartReq *reqData = (HsvcHdmiNetDisplaySourceStartReq *)::malloc(sizeof(*reqData));
	if (reqData == NULL)
		return -ENOMEM;
	*reqData = req;
	return SimpleRequest(HSVC_HDMI_NET_DISPLAY_MSG_START_SOURCE, reqData, sizeof(*reqData));
}

int HdmiNetDisplayApi::StartSink(const HsvcHdmiNetDisplaySinkStartReq &req)
{
	HsvcHdmiNetDisplaySinkStartReq *reqData = (HsvcHdmiNetDisplaySinkStartReq *)::malloc(sizeof(*reqData));
	if (reqData == NULL)
		return -ENOMEM;
	*reqData = req;
	return SimpleRequest(HSVC_HDMI_NET_DISPLAY_MSG_START_SINK, reqData, sizeof(*reqData));
}

int HdmiNetDisplayApi::UpdateH264EncParam(const HsvcHdmiNetDisplayH264EncParamReq &req)
{
	HsvcHdmiNetDisplayH264EncParamReq *reqData = (HsvcHdmiNetDisplayH264EncParamReq *)::malloc(sizeof(*reqData));
	if (reqData == NULL)
		return -ENOMEM;
	*reqData = req;
	return SimpleRequest(HSVC_HDMI_NET_DISPLAY_MSG_SET_H264_ENC_PARAM, reqData, sizeof(*reqData));
}

int HdmiNetDisplayApi::SetH264AdaptFieldMask(uint32_t fieldMask)
{
	HsvcHdmiNetDisplayH264AdaptFieldReq *reqData =
		(HsvcHdmiNetDisplayH264AdaptFieldReq *)::malloc(sizeof(*reqData));
	if (reqData == NULL)
		return -ENOMEM;
	reqData->fieldMask = fieldMask;
	return SimpleRequest(HSVC_HDMI_NET_DISPLAY_MSG_SET_H264_ADAPT_FIELDS, reqData,
			     sizeof(*reqData));
}

int HdmiNetDisplayApi::RequestH264Idr()
{
	return SimpleRequest(HSVC_HDMI_NET_DISPLAY_MSG_REQUEST_H264_IDR);
}

int HdmiNetDisplayApi::SetViddecShowMosaicOnErr(int enable)
{
	HsvcHdmiNetDisplayViddecShowMosaicOnErrReq *reqData =
		(HsvcHdmiNetDisplayViddecShowMosaicOnErrReq *)::malloc(sizeof(*reqData));
	if (reqData == NULL)
		return -ENOMEM;
	reqData->enable = enable;
	return SimpleRequest(HSVC_HDMI_NET_DISPLAY_MSG_SET_VIDDEC_SHOW_MOSAIC_ON_ERR, reqData,
			     sizeof(*reqData));
}

int HdmiNetDisplayApi::SetApB2uFlags(uint8_t srcFlags, uint8_t fwdFlags)
{
	HsvcHdmiNetDisplayApB2uFlagsReq *reqData =
		(HsvcHdmiNetDisplayApB2uFlagsReq *)::malloc(sizeof(*reqData));
	if (reqData == NULL)
		return -ENOMEM;
	reqData->srcFlags = srcFlags;
	reqData->fwdFlags = fwdFlags;
	return SimpleRequest(HSVC_HDMI_NET_DISPLAY_MSG_SET_AP_B2U_FLAGS, reqData, sizeof(*reqData));
}

int HdmiNetDisplayApi::PairInjectEdid(const char *ssid)
{
	HsvcHdmiNetDisplayPairInjectEdidReq *reqData =
		(HsvcHdmiNetDisplayPairInjectEdidReq *)::malloc(sizeof(*reqData));
	if (reqData == NULL)
		return -ENOMEM;
	memset(reqData, 0, sizeof(*reqData));
	if (ssid != NULL)
		snprintf(reqData->ssid, sizeof(reqData->ssid), "%s", ssid);
	return SimpleRequest(HSVC_HDMI_NET_DISPLAY_MSG_PAIR_INJECT_EDID, reqData,
			     sizeof(*reqData));
}

int HdmiNetDisplayApi::PairReadSsid(char *ssid, size_t ssidSize)
{
	HsvcHdmiNetDisplayPairReadSsidResp resp;

	memset(&resp, 0, sizeof(resp));
	resp.result = -1;
	HdmiNetDisplayCallbackResult<HsvcHdmiNetDisplayPairReadSsidResp> cbResult(resp);
	Handler handler = [](const Request *request, const Response *response) {
		auto *cb = reinterpret_cast<
			HdmiNetDisplayCallbackResult<HsvcHdmiNetDisplayPairReadSsidResp> *>(
			reinterpret_cast<void *>(request->opaque));
		auto *data = reinterpret_cast<HsvcHdmiNetDisplayPairReadSsidResp *>(
			response->data);
		if (data == NULL)
			return;
		cb->ret = 0;
		cb->data = *data;
	};
	int apiRet = SimpleRequest(HSVC_HDMI_NET_DISPLAY_MSG_PAIR_READ_SSID, handler,
				   cbResult);
	if (apiRet != 0)
		return apiRet;
	if (ssid != NULL && ssidSize > 0) {
		ssid[0] = '\0';
		if (resp.result == 0)
			snprintf(ssid, ssidSize, "%s", resp.ssid);
	}
	return resp.result;
}

int HdmiNetDisplayApi::Stop()
{
	return SimpleRequest(HSVC_HDMI_NET_DISPLAY_MSG_STOP);
}

int HdmiNetDisplayApi::GetStatus(HsvcHdmiNetDisplayStatus &status)
{
	HdmiNetDisplayCallbackResult<HsvcHdmiNetDisplayStatus> cbResult(status);
	Handler handler = [](const Request *request, const Response *response)
	{
		auto *cb = reinterpret_cast<HdmiNetDisplayCallbackResult<HsvcHdmiNetDisplayStatus> *>(
			reinterpret_cast<void *>(request->opaque));
		auto *resp = reinterpret_cast<HsvcHdmiNetDisplayStatus *>(response->data);
		if (resp == NULL)
			return;
		cb->ret = 0;
		cb->data = *resp;
	};
	return SimpleRequest(HSVC_HDMI_NET_DISPLAY_MSG_GET_STATUS, handler, cbResult);
}

int HdmiNetDisplayApi::SetDebugMask(uint32_t mask)
{
	HsvcHdmiNetDisplayDebugReq *reqData =
		(HsvcHdmiNetDisplayDebugReq *)::malloc(sizeof(*reqData));
	if (reqData == NULL)
		return -ENOMEM;
	reqData->mask = mask;
	return SimpleRequest(HSVC_HDMI_NET_DISPLAY_MSG_SET_DEBUG, reqData, sizeof(*reqData));
}

} // namespace HSVC
