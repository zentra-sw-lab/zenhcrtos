#pragma once
#include "hsvc_api.hpp"

namespace HSVC {

class HdmiRxApi : public BaseApi {
public:
	HdmiRxApi();
	~HdmiRxApi() = default;

	int OpenSession(uint32 sessionId);
	int Start(HsvcHdmiRxInitArgs &args);
	int Stop(void);
	int Exit(void);
	int GetStatus(HsvcHdmiRxStatus &status);

	bool CecIsActive(void);
	int CecKeyVolUP(void);
	int CecKeyVolDown(void);
	int CecKeyMute(void);
	int CecKeyUp(void);
	int CecKeyDown(void);
	int CecKeyLeft(void);
	int CecKeyRight(void);
	int CecKeyEnter(void);
	int CecKeyExit(void);
	int CecStandby(void);
};

}  // namespace HSVC
