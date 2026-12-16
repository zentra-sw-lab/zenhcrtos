#pragma once
#include "hsvc_api.hpp"


// #define HSVC_REVERSE_SERVICE "REVERSE"

namespace HSVC
{

class ReverseApi : public BaseApi {
    public:
	ReverseApi();
	~ReverseApi() = default;
	int ReverseStart(HsvcReverseInitArgs &args);
	int ReversePrepare(void);
	int ReverseStop(void);
	int ReverseDisplayInit(HsvcReverseDisInitArgs &args);
	char GetReversePreview(void);
	char GetReverseDetect(void);
	int SetReversePowerOn(void);
	int SetReversePowerOff(void);
	char GetCameraIsOutput(void);
	int SetServiceReady(void);
	int SetNormalCvbsSwitch(bool enabled);
};

} // namespace HSVC