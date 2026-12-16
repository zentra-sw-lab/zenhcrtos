#pragma once
#include "hsvc_api.hpp"

namespace HSVC {

class SysMgrApi : public BaseApi {
public:
	SysMgrApi();
	~SysMgrApi() = default;

	int OpenSession(uint32 sessionId);
	int Reboot(void);
	int Standby(void);
	int WatchdogStart(void);
	int WatchdogFeed(void);
	int WatchdogStop(void);
	int GetHwInfo(HsvcSysMgrHwInfo &hwInfo);
	int GetChipId(HsvcChipId &chipId);
};

}  // namespace HSVC
