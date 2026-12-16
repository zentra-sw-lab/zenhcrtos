#pragma once
#include "hsvc_service.h"

namespace HSVC {

struct CallbackResult {
	int ret;
	CallbackResult(int ret) : ret(ret) {}
};

class BaseApi {
public:
	BaseApi();
	~BaseApi();

	bool IsServiceValid() const;

	uint32 GetSessionId() const;

	Identity GetIdentity() const;

	// Note: Users need to cast the returned pointer to the appropriate derived type
	static BaseApi *GetApi(uint32 sessionId, const char *serviceName, const char *featureName = nullptr);
	static BaseApi *GetApi(const char *sessionName, const char *serviceName, const char *featureName = nullptr);

protected:
	int SimpleRequest(int32 msgId, void *data = nullptr, uint32 len = 0) const;
	int SimpleRequest(int32 msgId, Handler handler, CallbackResult &result, void *data = nullptr, uint32 len = 0) const;
	
	Identity mIdentity;
	uint32 mSessionId;
};

}  // namespace HSVC