#pragma once

#include "hsvc_api.hpp"

namespace HSVC {

class DisplayLinkApi : public BaseApi {
public:
	DisplayLinkApi();
	~DisplayLinkApi() = default;

	int Start(void);
	int Stop(void);
	int SetAudioMode(HsvcDisplayLinkAudioMode mode);
	int SetVdecProfile(HsvcDisplayLinkVdecProfile profile);
	int GetRuntimeStatus(HsvcDisplayLinkRuntimeStatus &status);
};

} // namespace HSVC
