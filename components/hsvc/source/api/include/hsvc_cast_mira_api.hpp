#pragma once
#include "hsvc_api.hpp"
#include <vector>

namespace HSVC {

class CastMiraApi : public BaseApi {
public:
	CastMiraApi();
	~CastMiraApi() = default;

	int OpenSession(uint32 sessionId);
	int StartService(void);
	int WaitStartService(void);
	int StopService(void);

	int Stop(void);

	int TrigerStartPlay(void);
	int TrigerStopPlay(void);
	int TakeVideo(void);
	int UnTakeVideo(void);
	int TakeAudio(void);
	int UnTakeAudio(void);
	int ReqIDR(void);
};

}  // namespace HSVC
