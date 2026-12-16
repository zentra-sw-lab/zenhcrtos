#pragma once
#include "hsvc_api.hpp"
#include <vector>

namespace HSVC {

class CastHclinkApi : public BaseApi {
public:
	CastHclinkApi();
	~CastHclinkApi() = default;

	int OpenSession(uint32 sessionId);
	int StartService(void);
	int WaitStartService(void);
	int StopService(void);

	int Stop(void);

	int TrigerStartPlay(void);
	int TrigerStopPlay(void);
	int SetArgs(HsvcCastHclinkSetArgsReq &args);
	int UpgStart(const char *filePath);
	int UpgStop(void);
};

}  // namespace HSVC
