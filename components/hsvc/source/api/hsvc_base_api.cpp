#include <stdio.h>
#include <cerrno>
#include <cstring>
#include <cstdlib>
#include <vector>
#include <utility>
#include "hsvc_base_api.hpp"
#include "hsvc_api_manager.hpp"

namespace HSVC
{

BaseApi::BaseApi() : mSessionId(INVALID_SESSION_ID)
{
	ApiManager::GetInstance().RegisterApi(this);
}

BaseApi::~BaseApi() 
{
	ApiManager::GetInstance().UnRegisterApi(this);
}

BaseApi *BaseApi::GetApi(uint32 sessionId, const char *serviceName, const char *featureName)
{
	Identity identity = SAMGR_GetIdentity(serviceName, featureName);
	return ApiManager::GetInstance().GetApi(sessionId, identity);
}

BaseApi *BaseApi::GetApi(const char *sessionName, const char *serviceName, const char *featureName)
{
	uint32_t sessionId = SAMGR_GetSession(sessionName);
	return BaseApi::GetApi(sessionId, serviceName, featureName);
}

static void Callback(const Request *request, const Response *response)
{
	auto r = static_cast<CallbackResult *>((void *)request->opaque);
	r->ret = (int)response->data;
}

bool BaseApi::IsServiceValid() const
{
	return (mIdentity.serviceId != INVALID_INDEX);
}

uint32 BaseApi::GetSessionId() const
{
	return mSessionId;
}

Identity BaseApi::GetIdentity() const
{
	return mIdentity;
}

int BaseApi::SimpleRequest(int32 msgId, void *data, uint32 len) const
{
	CallbackResult result = { -1 };
	Request request = {
		.msgId = msgId,
		.len = len,
		.data = data,
		.msgValue = (uint32)mSessionId,
		.opaque = (uint32)&result,
	};
	SAMGR_SendRequestSync((const Identity *)&mIdentity, &request, Callback);
	return result.ret;
}

int BaseApi::SimpleRequest(int32 msgId, Handler handler, CallbackResult &result, void *data, uint32 len) const
{
	Request request = {
		.msgId = msgId,
		.len = len,
		.data = data,
		.msgValue = (uint32)mSessionId,
		.opaque = (uint32)&result,
	};
	SAMGR_SendRequestSync((const Identity *)&mIdentity, &request, handler);
	return result.ret;
}

} // namespace HSVC