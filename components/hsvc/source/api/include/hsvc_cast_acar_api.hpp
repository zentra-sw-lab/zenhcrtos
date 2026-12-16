#pragma once
#include "hsvc_api.hpp"
#include <vector>

namespace HSVC {

class CastAcarApi : public BaseApi {
public:
	CastAcarApi();
	~CastAcarApi() = default;

	int OpenSession(uint32 sessionId);
	int StartBtService(void);
	int StopBtService(void);
	int StartUmService(void);
	int StopUmService(void);
	int BackToHomeMenu(void);
	int BackToAcar(void);
	int SetResolution(int width, int height);
	int SetScreenVertical(int vscreen);
	int SetTouchEnable(int enable);
	int AudioFocus(HsvcCastAcarAudioFocusMode mode, HsvcCastAcarAudioFocusType type);
	int SetDiverPostion(HsvcCastAcarDriverPositionType type);
	int SetAudioOutputMode(HsvcCastAcarAudioOutputMode mode);
	int SendButtonEvent(HsvcCastAcarButtonEventType code, bool pressed, bool longpress = false);
	int SetVideoDensity(int density);

	int TrigerStartPlay(void);
	int TrigerStopPlay(void);

	int IsWiredDemo(void);
	int IsWirelessDemo(void);
};

}  // namespace HSVC
