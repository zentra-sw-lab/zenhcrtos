#pragma once
#include "hsvc_api.hpp"

namespace HSVC {

class VdecApi : public BaseApi {
public:
	VdecApi();
	~VdecApi() = default;

	int OpenSession(uint32 sessionId);
	int LogoOn(HsvcVideoLogoType logoType,
		HsvcDisType disType = HSVC_DIS_TYPE_HD, HsvcDisLayer disLayer = HSVC_DIS_LAYER_MAIN, HsvcMultiDisMode disMode = HSVC_MULTIDIS_OFF);
	int LogoOn(char *buffer, int length,
		HsvcDisType disType = HSVC_DIS_TYPE_HD, HsvcDisLayer disLayer = HSVC_DIS_LAYER_MAIN, HsvcMultiDisMode disMode = HSVC_MULTIDIS_OFF);
	int LogoOn(char *logoFile,
		HsvcDisType disType = HSVC_DIS_TYPE_HD, HsvcDisLayer disLayer = HSVC_DIS_LAYER_MAIN, HsvcMultiDisMode disMode = HSVC_MULTIDIS_OFF);
	int LogoOn(int logoId,
		HsvcDisType disType = HSVC_DIS_TYPE_HD, HsvcDisLayer disLayer = HSVC_DIS_LAYER_MAIN, HsvcMultiDisMode disMode = HSVC_MULTIDIS_OFF);
	int LogoOff(int keepLogo);
};

}  // namespace HSVC
