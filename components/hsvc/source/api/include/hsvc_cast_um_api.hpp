#pragma once
#include "hsvc_api.hpp"
#include <vector>

namespace HSVC {

class CastUmApi : public BaseApi {
public:
	CastUmApi();
	~CastUmApi() = default;

	int OpenSession(uint32 sessionId);
	int StartIumService(void);
	int StopIumService(void);
	int StartAumService(void);
	int StopAumService(void);

	int Stop(void);
	int SetAumArgs(HsvcCastUmSetAumArgsReq &args);
	int GetAumArgs(HsvcCastUmGetAumArgsResp &args);

	int TrigerStartPlay(void);
	int TrigerStopPlay(void);

	int IsDemo(void);
	int IsHidDemo(void);
	int IsHidmDemo(void);
	int FactoryReset(void);
	int ApkUpgStart(const char *filePath);
	int ApkUpgStop(void);
	int SetTouchEnable(int enable);
	int TakeVideo(void);
	int UnTakeVideo(void);
	int TakeAudio(void);
	int UnTakeAudio(void);
};

}  // namespace HSVC
