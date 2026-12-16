#pragma once
#include "hsvc_api.hpp"
#include <string>
#include <vector>

namespace HSVC
{

class NetMgrApi : public BaseApi {
    public:
	NetMgrApi();
	~NetMgrApi() = default;

	int Active(bool scanEnable = true);
	int Inactive(void);
	int Scan(void);
	int ScanAbort(void);
	int Connect(const HsvcNetMgrWifiConnectReq &con);
	int ConnectAbort(void);
	int HostapEnable(void);
	int HostapDisable(void);
	int Disconnect(void);
	int Disconnect(const HsvcNetMgrWifiDisConnectReq &req);
	int DelSaveAP(const HsvcNetMgrWifiDelSaveApReq &req);
	int GetAPLIST(std::vector<HsvcNetMgrWifiApInfo> &apList);
	int GetNetInfo(HsvcNetMgrNetInfo &info);
	int P2pEnable(void);
	int P2pDisable(void);
	int SetP2pAirP2pCoexistAllowed(bool allowed);
	int ApDeauthenticate(void);
	int SetApAcsConfig(const HsvcNetMgrAcsConfigReq &req);
	int GetApAcsConfig(HsvcNetMgrAcsConfig &cfg);
	int GetApAcsCaps(HsvcNetMgrAcsCaps &caps);
	int TriggerAcs(const HsvcNetMgrAcsApplyReq &req);
	int SwitchBandAndTriggerAcs(const HsvcNetMgrSwitchBandAcsReq &req);
	int GetAcsStatus(HsvcNetMgrAcsStatus &status);

	int HostapWpsPbc(const HsvcNetMgrWpsPbcReq &req);
	int StaWpsPbc(const HsvcNetMgrWpsPbcReq &req);
	int WpsPbcCancel(void);

	int Debug(const HsvcNetMgrDebugReq &req);
};

} // namespace HSVC
