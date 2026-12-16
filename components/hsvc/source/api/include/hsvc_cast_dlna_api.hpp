#pragma once
#include "hsvc_base_api.hpp"
#include "hsvc_av.h"
#include <vector>

namespace HSVC {

class CastDlnaApi : public BaseApi {
public:
	CastDlnaApi();
	~CastDlnaApi() = default;

	int OpenSession(uint32 sessionId);
	int OpenSession(uint32 sessionId, HsvcAvSetPlayerArgsReq &args);
	int StartService(void);
	int StopService(void);

	int Stop(void);
	int Pause(void);
	int Resume(void);
	int Seek(unsigned int seconds);
	int SetPlayRate(float rate);
	int SetAudioTrack(int track);
	int SetSubttTrack(int track);
	unsigned int GetPosition(void);
	unsigned int GetDuration(void);

	struct GetAvInfoResult {
		uint32_t duration;
		int64_t fileSize;
		int64_t bitRate;
		int numOfVideo;
		int numOfAudio;
		int numOfSubtt;
		int currVideo;
		int currAudio;
		int currSubtt;
		std::vector<HsvcAvInfo> avInfo;
		void clear()
		{
			duration = 0;
			fileSize = 0;
			bitRate = 0;
			numOfVideo = 0;
			numOfAudio = 0;
			numOfSubtt = 0;
			currVideo = 0;
			currAudio = 0;
			currSubtt = 0;
			avInfo.clear();
		}
	};
	int GetAvInfo(GetAvInfoResult &avInfo);

	bool IsLive(void);


	int TrigerStartPlay(void);
	int TrigerStopPlay(void);
};

}  // namespace HSVC
