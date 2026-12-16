#include "hsvc_api_manager.hpp"
#include "hsvc_base_api.hpp"
#include <algorithm>
#include <pthread.h>

namespace HSVC {

ApiManager &ApiManager::GetInstance() {
	static ApiManager instance;
	return instance;
}

ApiManager::ApiManager() {
	pthread_mutex_init(&m_mutex, NULL);
}

ApiManager::~ApiManager() {
	pthread_mutex_destroy(&m_mutex);
}

void ApiManager::RegisterApi(BaseApi *api) {
	pthread_mutex_lock(&m_mutex);
	auto it = std::find(m_apis.begin(), m_apis.end(), api);

	if (it == m_apis.end()) {
		m_apis.push_back(api);
	}
	pthread_mutex_unlock(&m_mutex);
}

void ApiManager::UnRegisterApi(BaseApi *api) {
	pthread_mutex_lock(&m_mutex);
	m_apis.erase(
		std::remove(m_apis.begin(), m_apis.end(), api),
		m_apis.end());
	pthread_mutex_unlock(&m_mutex);
}

BaseApi *ApiManager::GetApi(uint32_t sessionId, Identity identity) {
	pthread_mutex_lock(&m_mutex);
	auto it = std::find_if(m_apis.begin(), m_apis.end(),
		[sessionId, identity](const BaseApi *api) {
			return api->GetSessionId() == sessionId
				&& api->GetIdentity().serviceId == identity.serviceId
				&& api->GetIdentity().featureId == identity.featureId;
		});

	BaseApi *result = (it != m_apis.end()) ? *it : nullptr;
	pthread_mutex_unlock(&m_mutex);
	return result;
}

} // namespace HSVC
