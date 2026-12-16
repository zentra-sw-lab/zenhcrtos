#pragma once

#include <vector>
#include <cstdint>
#include <pthread.h>
#include <algorithm>
#include "hsvc_base_api.hpp"

namespace HSVC {

class ApiManager {
public:
	static ApiManager &GetInstance();

	void RegisterApi(BaseApi *api);

	void UnRegisterApi(BaseApi *api);

	BaseApi *GetApi(uint32_t sessionId, Identity identity);

private:
	ApiManager();
	~ApiManager();

	std::vector<BaseApi*> m_apis;
	pthread_mutex_t m_mutex;
};

} // namespace HSVC