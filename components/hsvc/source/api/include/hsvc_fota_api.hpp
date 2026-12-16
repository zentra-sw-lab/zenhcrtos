#pragma once
#include "hsvc_api.hpp"

namespace HSVC {

class FotaApi : public BaseApi {
public:
	FotaApi();
	~FotaApi() = default;

	int OpenSession(uint32 sessionId);
	int UpgradeCheck(const char *urlPath, uint32_t userData);
	int UpgradeCheck(const char *buffer, uint32_t bufLength, uint32_t userData);
	int UpgradeStart(const char *urlPath, uint32_t userData);
	int UpgradeStart(const char *buffer, uint32_t bufLength, uint32_t userData);
	int UpgradeGetDiskCount(void);
	int UpgradeUrlPathNameGet(char *fullPath);
};

}  // namespace HSVC

