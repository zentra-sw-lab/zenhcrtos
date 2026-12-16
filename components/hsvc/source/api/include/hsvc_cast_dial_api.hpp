#pragma once
#include "hsvc_api.hpp"
#include <vector>

namespace HSVC {

class CastDialApi : public BaseApi {
public:
	CastDialApi();
	~CastDialApi() = default;

	int OpenSession(uint32 sessionId);
	int StartService(void);
	int StopService(void);

	int Stop(void);
	int Pause(void);
	int Resume(void);
	int Seek(unsigned int seconds);
	unsigned int GetPosition(void);
	unsigned int GetDuration(void);
	bool IsLive(void);

	int TrigerStartPlay(void);
	int TrigerStopPlay(void);

	int IsDemo(void);
};

}  // namespace HSVC
