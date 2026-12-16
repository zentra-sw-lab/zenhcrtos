#pragma once
#include "hsvc_api.hpp"
#include <vector>

namespace HSVC {

class CastAirApi : public BaseApi {
public:
	CastAirApi();
	~CastAirApi() = default;

	int OpenSession(uint32 sessionId);
	int StartAirService(void);
	int StopAirService(void);
	int StartAirp2pService(void);
	int StopAirp2pService(void);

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
	int IsP2pDemo(void);
	int IsHidDemo(void);
	int IsHidmDemo(void);

	int TakeVideo(void);
	int UnTakeVideo(void);
	int TakeAudio(void);
	int UnTakeAudio(void);
};

}  // namespace HSVC
