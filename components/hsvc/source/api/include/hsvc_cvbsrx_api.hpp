#pragma once
#include "hsvc_api.hpp"

namespace HSVC {

class CvbsRxApi : public BaseApi {
public:
	CvbsRxApi();
	~CvbsRxApi() = default;

	int OpenSession(uint32 sessionId);
	int Start(HsvcCvbsRxInitArgs &args);
	int Stop(void);
	int Stop_PND(void);
	int Training(void);
	int IsPlugin(void);
	int GetTvDecStatus(void);
	int GetTvDecIsResumeStatus(void);
	int SetTraningVal(int val);
	unsigned char GetTraningVal(void) const;
};

}  // namespace HSVC
