#pragma once
#include "hsvc_api.hpp"
#include <vector>

namespace HSVC {

class HttpdApi : public BaseApi {
public:
	HttpdApi();
	~HttpdApi() = default;

	int OpenSession(uint32 sessionId);
	int StartService(void);
	int StopService(void);
};

}  // namespace HSVC