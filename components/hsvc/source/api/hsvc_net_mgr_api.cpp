#include <stdio.h>
#include <cerrno>
#include <cstring>
#include <cstdlib>
#include <vector>
#include <utility>
#include <memory>
#include "hsvc_net_mgr_api.hpp"

namespace HSVC
{
NetMgrApi::NetMgrApi()
{
	mIdentity = SAMGR_GetIdentity(HSVC_NETMGR_SERVICE, NULL);
}

template <typename CbData> struct NetMgrCallbackResult : CallbackResult {
	CbData &data;
	NetMgrCallbackResult(CbData &rData, int ret = -1)
		: data(rData)
		, CallbackResult(ret) { }
};

int NetMgrApi::Active(bool scanEnable)
{
	return SimpleRequest(HSVC_NETMGR_MSG_ACTIVE_DEVICE, (void *)scanEnable);
}

int NetMgrApi::Inactive()
{
	return SimpleRequest(HSVC_NETMGR_MSG_INACTIVE_DEVICE);
}

int NetMgrApi::Scan()
{
	return SimpleRequest(HSVC_NETMGR_MSG_SCAN);
}

int NetMgrApi::ScanAbort()
{
	return SimpleRequest(HSVC_NETMGR_MSG_SCAN_ABORT);
}

int NetMgrApi::Connect(const HsvcNetMgrWifiConnectReq &con)
{
	HsvcNetMgrWifiConnectReq *req = (HsvcNetMgrWifiConnectReq *)::malloc(sizeof(HsvcNetMgrWifiConnectReq));
	if (req == NULL)
		return -ENOMEM;
	*req = con;
	return SimpleRequest(HSVC_NETMGR_MSG_CONNECT, (void *)req, sizeof(HsvcNetMgrWifiConnectReq));
}

int NetMgrApi::ConnectAbort(void)
{
	return SimpleRequest(HSVC_NETMGR_MSG_CONNECT_ABORT);
}

int NetMgrApi::HostapEnable()
{
	return SimpleRequest(HSVC_NETMGR_MSG_HOSTAP_ENABLE);
}

int NetMgrApi::HostapDisable()
{
	return SimpleRequest(HSVC_NETMGR_MSG_HOSTAP_DISABLE);
}

int NetMgrApi::Disconnect(const HsvcNetMgrWifiDisConnectReq &req)
{
	HsvcNetMgrWifiDisConnectReq *reqData = (HsvcNetMgrWifiDisConnectReq *)::malloc(sizeof(HsvcNetMgrWifiDisConnectReq));
	if (reqData == NULL)
		return -ENOMEM;
	*reqData = req;
	return SimpleRequest(HSVC_NETMGR_MSG_DISCONNECT, (void *)reqData, sizeof(HsvcNetMgrWifiDisConnectReq));
}

int NetMgrApi::Disconnect(void)
{
	return SimpleRequest(HSVC_NETMGR_MSG_DISCONNECT);
}

int NetMgrApi::DelSaveAP(const HsvcNetMgrWifiDelSaveApReq &req)
{
	HsvcNetMgrWifiDelSaveApReq *reqData = (HsvcNetMgrWifiDelSaveApReq *)::malloc(sizeof(HsvcNetMgrWifiDelSaveApReq));
	if (reqData == NULL)
		return -ENOMEM;
	*reqData = req;
	return SimpleRequest(HSVC_NETMGR_MSG_DEL_SAVE_AP, (void *)reqData, sizeof(HsvcNetMgrWifiDelSaveApReq));
}

int NetMgrApi::GetAPLIST(std::vector<HsvcNetMgrWifiApInfo> &apList)
{
	NetMgrCallbackResult<std::vector<HsvcNetMgrWifiApInfo> > cbResult(apList);
	Handler handler = [](const Request *request, const Response *response)
	{
		auto *cbResult = reinterpret_cast<NetMgrCallbackResult<std::vector<HsvcNetMgrWifiApInfo> > *>(
				static_cast<uint64>(request->opaque));  // 这里修复

		auto *responseData = reinterpret_cast<HsvcNetMgrWifiApList *>(response->data);
		if (!responseData)
			return;
		cbResult->ret = 0;
		cbResult->data.clear();
		cbResult->data.reserve(responseData->apNum);
		for (int i = 0; i < responseData->apNum; ++i) {
			cbResult->data.push_back(responseData->apInfo[i]);
		}
	};
	return SimpleRequest(HSVC_NETMGR_MSG_GET_APLIST_INFO, handler, cbResult);
}

int NetMgrApi::GetNetInfo(HsvcNetMgrNetInfo &info)
{
	NetMgrCallbackResult<HsvcNetMgrNetInfo> cbResult(info);
	Handler handler = [](const Request *request, const Response *response)
	{
		auto *cbResult = reinterpret_cast<NetMgrCallbackResult<HsvcNetMgrNetInfo> *>(
				static_cast<uint64>(request->opaque));  // 这里修复

		auto *responseData = reinterpret_cast<HsvcNetMgrNetInfo *>(response->data);
		if (!responseData)
			return;
		cbResult->ret = 0;
		cbResult->data = *responseData;
	};
	return SimpleRequest(HSVC_NETMGR_MSG_GET_NET_INFO, handler, cbResult);
}

int NetMgrApi::P2pEnable()
{
	return SimpleRequest(HSVC_NETMGR_MSG_P2P_ENABLE);
}

int NetMgrApi::P2pDisable()
{
	return SimpleRequest(HSVC_NETMGR_MSG_P2P_DISABLE);
}

int NetMgrApi::SetP2pAirP2pCoexistAllowed(bool allowed)
{
	auto *req = (HsvcNetMgrWifiCapsCfgReq *)::malloc(sizeof(HsvcNetMgrWifiCapsCfgReq));
	if (!req)
		return -ENOMEM;
	req->isP2pAirP2pCoexistAllowed = allowed;
	return SimpleRequest(HSVC_NETMGR_MSG_SET_P2PAIRP2P_COEXIST_ALLOWED, req, sizeof(*req));
}

int NetMgrApi::ApDeauthenticate()
{
	return SimpleRequest(HSVC_NETMGR_MSG_HOSTAP_DEAUTHENTICATE);
}

int NetMgrApi::SetApAcsConfig(const HsvcNetMgrAcsConfigReq &inReq)
{
	HsvcNetMgrAcsConfigReq *req = (HsvcNetMgrAcsConfigReq *)::malloc(sizeof(HsvcNetMgrAcsConfigReq));
	if (!req)
		return -ENOMEM;
	*req = inReq;
	return SimpleRequest(HSVC_NETMGR_MSG_SET_AP_ACS_CONFIG, req, sizeof(HsvcNetMgrAcsConfigReq));
}

int NetMgrApi::GetApAcsConfig(HsvcNetMgrAcsConfig &cfg)
{
	NetMgrCallbackResult<HsvcNetMgrAcsConfig> cbResult(cfg);
	Handler handler = [](const Request *request, const Response *response)
	{
		auto *cbResult = static_cast<NetMgrCallbackResult<HsvcNetMgrAcsConfig> *>(
				(void *)request->opaque);
		if (response == NULL || response->len < sizeof(HsvcNetMgrAcsConfig) ||
		    response->data == NULL)
			return;
		cbResult->ret = 0;
		cbResult->data = *reinterpret_cast<HsvcNetMgrAcsConfig *>(response->data);
	};
	return SimpleRequest(HSVC_NETMGR_MSG_GET_AP_ACS_CONFIG, handler, cbResult);
}

int NetMgrApi::GetApAcsCaps(HsvcNetMgrAcsCaps &caps)
{
	NetMgrCallbackResult<HsvcNetMgrAcsCaps> cbResult(caps);
	Handler handler = [](const Request *request, const Response *response)
	{
		auto *cbResult = static_cast<NetMgrCallbackResult<HsvcNetMgrAcsCaps> *>(
				(void *)request->opaque);
		if (response == NULL || response->len < sizeof(HsvcNetMgrAcsCaps) ||
		    response->data == NULL)
			return;
		cbResult->ret = 0;
		cbResult->data = *reinterpret_cast<HsvcNetMgrAcsCaps *>(response->data);
	};
	return SimpleRequest(HSVC_NETMGR_MSG_GET_AP_ACS_CAPS, handler, cbResult);
}

int NetMgrApi::TriggerAcs(const HsvcNetMgrAcsApplyReq &inReq)
{
	HsvcNetMgrAcsApplyReq *req = (HsvcNetMgrAcsApplyReq *)::malloc(sizeof(HsvcNetMgrAcsApplyReq));
	if (!req)
		return -ENOMEM;
	*req = inReq;
	return SimpleRequest(HSVC_NETMGR_MSG_TRIGGER_ACS, req, sizeof(HsvcNetMgrAcsApplyReq));
}

int NetMgrApi::SwitchBandAndTriggerAcs(const HsvcNetMgrSwitchBandAcsReq &inReq)
{
	HsvcNetMgrSwitchBandAcsReq *req = (HsvcNetMgrSwitchBandAcsReq *)::malloc(sizeof(HsvcNetMgrSwitchBandAcsReq));
	if (!req)
		return -ENOMEM;
	*req = inReq;
	return SimpleRequest(HSVC_NETMGR_MSG_SWITCH_BAND_ACS, req, sizeof(HsvcNetMgrSwitchBandAcsReq));
}

int NetMgrApi::GetAcsStatus(HsvcNetMgrAcsStatus &status)
{
	NetMgrCallbackResult<HsvcNetMgrAcsStatus> cbResult(status);
	Handler handler = [](const Request *request, const Response *response)
	{
		auto *cbResult = static_cast<NetMgrCallbackResult<HsvcNetMgrAcsStatus> *>(
				(void *)request->opaque);
		if (response == NULL || response->len < sizeof(HsvcNetMgrAcsStatus) ||
		    response->data == NULL)
			return;
		cbResult->ret = 0;
		cbResult->data = *reinterpret_cast<HsvcNetMgrAcsStatus *>(response->data);
	};
	return SimpleRequest(HSVC_NETMGR_MSG_GET_ACS_STATUS, handler, cbResult);
}

int NetMgrApi::HostapWpsPbc(const HsvcNetMgrWpsPbcReq &inReq)
{
	HsvcNetMgrWpsPbcReq *req = (HsvcNetMgrWpsPbcReq *)::malloc(sizeof(*req));
	if (!req)
		return -ENOMEM;
	*req = inReq;
	return SimpleRequest(HSVC_NETMGR_MSG_HOSTAP_WPS_PBC, req, sizeof(*req));
}

int NetMgrApi::StaWpsPbc(const HsvcNetMgrWpsPbcReq &inReq)
{
	HsvcNetMgrWpsPbcReq *req = (HsvcNetMgrWpsPbcReq *)::malloc(sizeof(*req));
	if (!req)
		return -ENOMEM;
	*req = inReq;
	return SimpleRequest(HSVC_NETMGR_MSG_STA_WPS_PBC, req, sizeof(*req));
}

int NetMgrApi::WpsPbcCancel(void)
{
	return SimpleRequest(HSVC_NETMGR_MSG_WPS_PBC_CANCEL);
}

int NetMgrApi::Debug(const HsvcNetMgrDebugReq &inReq)
{
	HsvcNetMgrDebugReq *req = (HsvcNetMgrDebugReq *)::malloc(sizeof(*req));
	if (!req)
		return -ENOMEM;
	*req = inReq;
	return SimpleRequest(HSVC_NETMGR_MSG_DEBUG, req, sizeof(*req));
}
} // namespace HSVC
