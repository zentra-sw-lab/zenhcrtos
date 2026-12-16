#pragma once
#include "hsvc_api.hpp"
#include <vector>

namespace HSVC {

class IptvMgrApi : public BaseApi {
public:
	IptvMgrApi();
	~IptvMgrApi() = default;

	int OpenSession(uint32 sessionId);

	int GetCateItems(void);
	int GetSearchAVItems(const char *searchKey, unsigned int itemNum = 4);
	int GetCateAVItems(const char *cateId, unsigned int itemNum = 4);
	int GetPageAVItems(HsvcIptvMgrPageDirection direction);
	int GetThumb(unsigned int index, HsvcIptvMgrThumbType thumbType = HSVC_IPTVMGR_THUMB_DEFAULT);
	int GetThumbAbortAll(void);
	int GetAVLink(unsigned int index);
	int GetAbort(void);
	int GetConfig(HsvcIptvMgrGetConfigResp &config);
	int SetRegion(char *region);
	int SetQualityType(HsvcIptvMgrQualityType qualityType);
	int IsDemo(void);
	int FactoryReset(void);
};

} // namespace HSVC
