#include <stdio.h>
#include <cerrno>
#include <cstring>
#include <cstdlib>
#include <vector>
#include <utility>
#include "hsvc_iptv_mgr_api.hpp"

namespace HSVC
{

IptvMgrApi::IptvMgrApi()
{
	mIdentity = SAMGR_GetIdentity(HSVC_IPTVMGR_SERVICE, NULL);
}

int IptvMgrApi::OpenSession(uint32 sessionId)
{
	mSessionId = sessionId;
	return SimpleRequest(HSVC_IPTVMGR_MSG_OPEN_SESSION);
}

int IptvMgrApi::GetCateItems(void)
{
	return SimpleRequest(HSVC_IPTVMGR_MSG_GET_CATE_ITEMS);
}

int IptvMgrApi::GetSearchAVItems(const char *searchKey, unsigned int itemNum)
{
	HsvcIptvMgrGetSearchAVItemsReq *req = (HsvcIptvMgrGetSearchAVItemsReq *)::malloc(sizeof(*req));
	if (!req)
		return -ENOMEM;
	memset(req, 0, sizeof(*req));
	req->itemNumPerPage = itemNum;
	strncpy(req->searchKey, searchKey, sizeof(req->searchKey) - 1);
	req->searchKey[sizeof(req->searchKey) - 1] = '\0';
	return SimpleRequest(HSVC_IPTVMGR_MSG_GET_SEARCH_AV_ITEMS, req, sizeof(*req));
}

int IptvMgrApi::GetCateAVItems(const char *cateId, unsigned int itemNum)
{
	HsvcIptvMgrGetCateAVItemsReq *req = (HsvcIptvMgrGetCateAVItemsReq *)::malloc(sizeof(*req));
	if (!req)
		return -ENOMEM;
	memset(req, 0, sizeof(*req));
	strncpy(req->cateId, cateId, sizeof(req->cateId) - 1);
	req->cateId[sizeof(req->cateId) - 1] = '\0';
	req->itemNumPerPage = itemNum;
	return SimpleRequest(HSVC_IPTVMGR_MSG_GET_CATE_AV_ITEMS, req, sizeof(*req));
}

int IptvMgrApi::GetPageAVItems(HsvcIptvMgrPageDirection direction)
{
	HsvcIptvMgrGetPageAVItemsReq *req = (HsvcIptvMgrGetPageAVItemsReq *)::malloc(sizeof(*req));
	if (!req)
		return -ENOMEM;
	memset(req, 0, sizeof(*req));
	req->direction = direction;
	return SimpleRequest(HSVC_IPTVMGR_MSG_GET_PAGE_AV_ITEMS, req, sizeof(*req));
}

int IptvMgrApi::GetThumb(unsigned int index, HsvcIptvMgrThumbType thumbType)
{
	HsvcIptvMgrGetThumbReq *req = (HsvcIptvMgrGetThumbReq *)::malloc(sizeof(*req));
	if (!req)
		return -ENOMEM;
	memset(req, 0, sizeof(*req));
	req->index = index;
	req->thumbType = thumbType;
	return SimpleRequest(HSVC_IPTVMGR_MSG_GET_THUMB, req, sizeof(*req));
}

int IptvMgrApi::GetThumbAbortAll(void)
{
	return SimpleRequest(HSVC_IPTVMGR_MSG_GET_THUMB_ABORT_ALL);
}

int IptvMgrApi::GetAVLink(unsigned int index)
{
	HsvcIptvMgrGetAVLinkReq *req = (HsvcIptvMgrGetAVLinkReq *)::malloc(sizeof(*req));
	if (!req)
		return -ENOMEM;
	memset(req, 0, sizeof(*req));
	req->index = index;
	return SimpleRequest(HSVC_IPTVMGR_MSG_GET_AV_LINK, req, sizeof(*req));
}

int IptvMgrApi::GetAbort(void)
{
	return SimpleRequest(HSVC_IPTVMGR_MSG_GET_ABORT);
}

struct GetConfigCallbackResult : CallbackResult
{
	HsvcIptvMgrGetConfigResp &config;
	GetConfigCallbackResult(HsvcIptvMgrGetConfigResp &config, int ret = -1)
		: config(config)
		, CallbackResult(ret) {}
};

int IptvMgrApi::GetConfig(HsvcIptvMgrGetConfigResp &config)
{
	GetConfigCallbackResult result(config);
	Handler handler = [](const Request *request, const Response *response)
	{
		auto r = static_cast<GetConfigCallbackResult *>((void *)request->opaque);
		HsvcIptvMgrGetConfigResp *config = (HsvcIptvMgrGetConfigResp *)response->data;
		if (!config)
			return;
		r->ret = 0;
		r->config = *config;
	};
	return SimpleRequest(HSVC_IPTVMGR_MSG_GET_CONFIG, handler, result);
}

int IptvMgrApi::SetRegion(char *region)
{
	HsvcIptvMgrSetRegionReq *req = (HsvcIptvMgrSetRegionReq *)::malloc(sizeof(*req));
	if (!req)
		return -ENOMEM;
	memset(req, 0, sizeof(*req));
	strncpy(req->region, region, sizeof(req->region) - 1);
	req->region[sizeof(req->region) - 1] = '\0';
	return SimpleRequest(HSVC_IPTVMGR_MSG_SET_REGION, req, sizeof(*req));
}

int IptvMgrApi::SetQualityType(HsvcIptvMgrQualityType qualityType)
{
	HsvcIptvMgrSetQualityTypeReq *req = (HsvcIptvMgrSetQualityTypeReq *)::malloc(sizeof(*req));
	if (!req)
		return -ENOMEM;
	memset(req, 0, sizeof(*req));
	req->qualityType = qualityType;
	return SimpleRequest(HSVC_IPTVMGR_MSG_SET_QUALITY_TYPE, req, sizeof(*req));
}

int IptvMgrApi::IsDemo(void)
{
	return (unsigned int)SimpleRequest(HSVC_IPTVMGR_MSG_IS_DEMO);
}

int IptvMgrApi::FactoryReset(void)
{
	return SimpleRequest(HSVC_IPTVMGR_MSG_FACTORY_RESET);
}

}
