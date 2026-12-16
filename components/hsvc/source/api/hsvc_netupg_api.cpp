#include <stdio.h>
#include <cerrno>
#include <cstring>
#include <cstdlib>
#include <utility>
#include "hsvc_netupg_api.hpp"

namespace HSVC
{

NetUpgApi::NetUpgApi()
{
	mIdentity = SAMGR_GetIdentity(HSVC_NETUPG_SERVICE, NULL);
}

int NetUpgApi::NetUpgStart(HsvcNetUpgUrlReqType reqType, void *userData, const char *filePath)
{
	if (HSVC_NETUPG_URL_REQ_TYPE_RAW == reqType && NULL == filePath) {
		printf("%s(), filePath can not be NULL if down raw data!\n", __func__);
		return -1;
	}

	int fileLen = 0;
	if (filePath)
		fileLen = strlen(filePath);

	int reqLen = sizeof(HsvcNetUpgArgs) + fileLen + 1;
	HsvcNetUpgArgs *upgArgs = (HsvcNetUpgArgs *)::malloc(reqLen);
	if (!upgArgs)
		return -ENOMEM;

	::memset(upgArgs, 0, sizeof(HsvcNetUpgArgs));
	upgArgs->reqType = reqType;
	upgArgs->userData = userData;
	if (filePath) {
		upgArgs->saveType = HSVC_NETUPG_SAVE_TYPE_FILE;
		upgArgs->fileLen = fileLen;
		strcpy(upgArgs->filePath, filePath);
	}
	else {
		upgArgs->saveType = HSVC_NETUPG_SAVE_TYPE_MEM;
	}

	return SimpleRequest(HSVC_NETUPG_MSG_UPGRADE_START, upgArgs, reqLen);
}

int NetUpgApi::NetUpgStop()
{
	return SimpleRequest(HSVC_NETUPG_MSG_UPGRADE_STOP);
}

}


