#include <stdio.h>
#include <cerrno>
#include <cstring>
#include <cstdlib>
#include <vector>
#include <utility>
#include "hsvc_httpd_mgr_api.hpp"

namespace HSVC
{

HttpdApi::HttpdApi()
{
	mIdentity = SAMGR_GetIdentity(HSVC_HTTPDMGR_SERVICE, NULL);
}

int HttpdApi::OpenSession(uint32 sessionId)
{
	mSessionId = sessionId;
	return SimpleRequest(HSVC_HTTPDMGR_MSG_OPEN_SESSION);
}

int HttpdApi::StartService(void)
{
	return SimpleRequest(HSVC_HTTPDMGR_MSG_START_SVC);
}

int HttpdApi::StopService(void)
{
	return SimpleRequest(HSVC_HTTPDMGR_MSG_STOP_SVC);
}

}
