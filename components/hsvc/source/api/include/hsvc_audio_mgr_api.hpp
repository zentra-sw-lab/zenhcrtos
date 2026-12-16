#pragma once
#include "hsvc_api.hpp"

namespace HSVC {

class AudioMgrApi : public BaseApi {
public:
	AudioMgrApi();
	~AudioMgrApi() = default;

	int SetOutputMute(bool isMute);
};

}  // namespace HSVC
