#pragma once
#include "hsvc_api.hpp"
#include <vector>

namespace HSVC {

class CastHidApi : public BaseApi {
public:
	CastHidApi();
	~CastHidApi() = default;

	int OpenSession(uint32 sessionId);
	int StartService(void);
	int StopService(void);
	int SetTouchEnable(bool enable);
	int FeedEvent(HsvcCastHidFeedInputEventReq &args);
	int FeedFuncKey(HsvcCastHidFeedFuncKeyReq &args);
	int SetIgnoreArea(HsvcCastHidSetIgnoreAreaReq &args);
	int IsTpDemo(void);
	int IsTpmDemo(void);
};

}  // namespace HSVC
