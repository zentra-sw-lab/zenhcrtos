#include <stdio.h>
#include <cerrno>
#include <cstring>
#include <cstdlib>
#include <utility>
#include "hsvc_sys_mgr_api.hpp"

namespace HSVC
{

static int g_wdtStart = 0;

SysMgrApi::SysMgrApi()
{
	mIdentity = SAMGR_GetIdentity(HSVC_SYSMGR_SERVICE, NULL);
}

int SysMgrApi::OpenSession(uint32 sessionId)
{
	mSessionId = sessionId;
	return SimpleRequest(HSVC_SYSMGR_MSG_OPEN_SESSION);
}

int SysMgrApi::Reboot(void)
{
	return SimpleRequest(HSVC_SYSMGR_MSG_REBOOT);
}

int SysMgrApi::Standby(void)
{
	return SimpleRequest(HSVC_SYSMGR_MSG_STANDBY);
}

int SysMgrApi::WatchdogStart(void)
{
	if (g_wdtStart)
		return -1;

	int rc = SimpleRequest(HSVC_SYSMGR_MSG_WATCHDOG_START);
	if (!rc)
		g_wdtStart = 1;

	return rc;
}

int SysMgrApi::WatchdogFeed(void)
{
	if (!g_wdtStart)
		return -1;

	return SimpleRequest(HSVC_SYSMGR_MSG_WATCHDOG_FEED);
}

int SysMgrApi::WatchdogStop(void)
{
	if (!g_wdtStart)
		return -1;

	g_wdtStart = 0;

	return SimpleRequest(HSVC_SYSMGR_MSG_WATCHDOG_STOP);
}

struct GetHwInfoResult : CallbackResult
{
	HsvcSysMgrHwInfo &hwInfo;
	GetHwInfoResult(HsvcSysMgrHwInfo &hwInfo, int ret = -1)
		: hwInfo(hwInfo)
		, CallbackResult(ret) {}
};

int SysMgrApi::GetHwInfo(HsvcSysMgrHwInfo &hwInfo)
{
	GetHwInfoResult result(hwInfo);
	Handler handler = [](const Request *request, const Response *response)
	{
		auto r = static_cast<GetHwInfoResult *>((void *)request->opaque);
		HsvcSysMgrHwInfo *hwInfo = (HsvcSysMgrHwInfo*)response->data;
		if (!hwInfo) {
			r->ret = -1;
			return;
		}
		r->ret = 0;
		r->hwInfo = *hwInfo;
	};
	return SimpleRequest(HSVC_SYSMGR_MSG_GET_HW_INFO, handler, result);
}

struct GetChipIdResult : CallbackResult
{
	HsvcChipId &chipId;
	GetChipIdResult(HsvcChipId &chipId, int ret = -1)
		: chipId(chipId)
		, CallbackResult(ret) {}
};

int SysMgrApi::GetChipId(HsvcChipId &chipId)
{
	GetChipIdResult result(chipId);
	Handler handler = [](const Request *request, const Response *response)
	{
		auto r = static_cast<GetChipIdResult *>((void *)request->opaque);
		r->chipId = (HsvcChipId)(uintptr_t)response->data;
		r->ret = 0;
	};
	return SimpleRequest(HSVC_SYSMGR_MSG_GET_CHIP_ID, handler, result);
}
}
