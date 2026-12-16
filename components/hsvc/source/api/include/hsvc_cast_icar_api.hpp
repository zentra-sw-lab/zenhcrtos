#pragma once
#include "hsvc_api.hpp"
#include "hsvc_cast_icar.h"
#include <vector>

namespace HSVC {

class CastIcarApi : public BaseApi {
public:
	CastIcarApi();
	~CastIcarApi() = default;

	int OpenSession(uint32 sessionId);
	int StartBtService(void);
	int StopBtService(void);
	int StartUmService(void);
	int StopUmService(void);
	int BackToHomeMenu(void);
	int BackToIcar(void);
	int TakeVideo(HsvcCastIcarCtrlConstraint constraint);
	int UnTakeVideo(void);
	int TakeAudio(HsvcCastIcarCtrlConstraint constraint);
	int UnTakeAudio(void);
	int SetResolution(int width, int height, int fps);
	int SetScreenVertical(int vscreen);
	int SetTouchEnable(int enable);
	int SetRightHandDrive(int enable);
	int SetAudioOutputMode(HsvcCastIcarAudioOutputMode mode);
	int SendMediaButton(int press, HsvcCastIcarHidMediaType type);
	int SendTelephony(int press, HsvcCastIcarHidTelephonyType type);

	int TrigerStartPlay(void);
	int TrigerStopPlay(void);

	int IsWiredDemo(void);
	int IsWirelessDemo(void);
};

}  // namespace HSVC
