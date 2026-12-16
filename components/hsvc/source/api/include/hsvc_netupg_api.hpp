#pragma once
#include "hsvc_api.hpp"

namespace HSVC {

class NetUpgApi : public BaseApi {
public:
	NetUpgApi();
	~NetUpgApi() = default;

	int NetUpgStart(HsvcNetUpgUrlReqType reqType, void *userData, const char *url=NULL);
	int NetUpgStart(HsvcNetUpgArgs &args);
	int NetUpgStop();
};

}  // namespace HSVC
