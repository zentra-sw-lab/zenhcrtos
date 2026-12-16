#pragma once
#include "hsvc_api_3rdparty.hpp"
#include <vector>

namespace HSVC {

class BtMusicApi : public BaseApi {
public:
	BtMusicApi();
	~BtMusicApi() = default;

	int PowerOff();
};

}  // namespace HSVC
