#pragma once
#include "hsvc_api.hpp"

namespace HSVC {

class AudioDecApi : public BaseApi {
public:
	AudioDecApi();
	~AudioDecApi() = default;

	int OpenSession(uint32 sessionId);
	int PlayWav(bool play);
};

}  // namespace HSVC
