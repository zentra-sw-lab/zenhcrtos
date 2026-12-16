#include <stdio.h>
#include <cerrno>
#include <cstring>
#include <cstdlib>
#include <vector>
#include <utility>
#include "hsvc_ebook_api.hpp"

namespace HSVC
{

EbookApi::EbookApi()
{
	mIdentity = SAMGR_GetIdentity(HSVC_EBOOK_SERVICE, NULL);
}

int EbookApi::OpenSession(uint32 sessionId)
{
	mSessionId = sessionId;
	return SimpleRequest(HSVC_EBOOK_MSG_OPEN_SESSION);
}

int EbookApi::Create(const char *uri, int fontHeight, int fontWidth, int displayHeight, int displayWidth)
{
	int16 len = sizeof(HsvcEbookCreateReq) + strlen(uri) + 1;
	HsvcEbookCreateReq *req = (HsvcEbookCreateReq *)::malloc(len);
	if (!req)
		return -ENOMEM;

	memset(req, 0, len);
	req->fontHeight = fontHeight;
	req->fontWidth = fontWidth;
	req->displayHeight = displayHeight;
	req->displayWidth = displayWidth;
	req->offsetUri = offsetof(HsvcEbookCreateReq, buf);
	strcat(req->buf, uri);
	return SimpleRequest(HSVC_EBOOK_MSG_CREATE, req, len);
}

struct CutPageCallbackResult : CallbackResult
{
	float &percent;
	std::vector<char> &pageContent;
	CutPageCallbackResult(float &percent, std::vector<char> &pageContent, int ret = -1)
		: percent(percent)
		, pageContent(pageContent)
		, CallbackResult(ret) {}

};

int EbookApi::GetPage(int32 msgId, std::vector<char> &pageContent, float &percent)
{
	CutPageCallbackResult result(percent, pageContent);

	Handler handler = [](const Request *request, const Response *response)
	{
		auto r = static_cast<CutPageCallbackResult *>((void *)request->opaque);
		HsvcEbookCutPageResp *resp = (HsvcEbookCutPageResp *)response->data;
		if (!resp) {
			return;
		}
		r->ret = 0;
		r->percent = resp->percent;
		size_t len = strlen(resp->buf) + 1;
		r->pageContent.resize(len);
		std::copy(resp->buf, resp->buf + len, r->pageContent.begin());
	};

	return SimpleRequest(msgId, handler, result);
}

int EbookApi::CurPage(std::vector<char> &pageContent, float &percent)
{
	return GetPage(HSVC_EBOOK_MSG_CUR_PAGE, pageContent, percent);
}

int EbookApi::NextPage(std::vector<char> &pageContent, float &percent)
{
	return GetPage(HSVC_EBOOK_MSG_NEXT_PAGE, pageContent, percent);
}

int EbookApi::PrevPage(std::vector<char> &pageContent, float &percent)
{
	return GetPage(HSVC_EBOOK_MSG_PRE_PAGE, pageContent, percent);
}

PdfEbookApi::PdfEbookApi()
{
	mIdentity = SAMGR_GetIdentity(HSVC_EBOOK_SERVICE, NULL);
}

int PdfEbookApi::OpenSession(uint32 sessionId)
{
	mSessionId = sessionId;
	return SimpleRequest(HSVC_EBOOK_MSG_OPEN_SESSION);
}

int PdfEbookApi::Create(const char *uri, int displayHeight, int displayWidth, int dpi,
			HsvcPdfEbookPixfmt format, uint32_t storeLimitBytes)
{
	int16 len = sizeof(HsvcPdfEbookCreateReq) + strlen(uri) + 1;
	HsvcPdfEbookCreateReq *req = (HsvcPdfEbookCreateReq *)::malloc(len);
	if (!req)
		return -ENOMEM;

	memset(req, 0, len);
	req->displayHeight = displayHeight;
	req->displayWidth = displayWidth;
	req->dpi = dpi;
	req->storeLimitBytes = storeLimitBytes;
	req->pixfmt = format;
	req->offsetUri = offsetof(HsvcPdfEbookCreateReq, buf);
	strcat(req->buf, uri);
	return SimpleRequest(HSVC_EBOOK_MSG_PDF_CREATE, req, len);
}

struct PdfGetInfoCallbackResult : CallbackResult
{
	HsvcPdfEbookInfoResp &info;
	PdfGetInfoCallbackResult(HsvcPdfEbookInfoResp &info, int ret = -1)
		: info(info)
		, CallbackResult(ret) {}
};

int PdfEbookApi::GetInfo(HsvcPdfEbookInfoResp &info)
{
	PdfGetInfoCallbackResult result(info);

	Handler handler = [](const Request *request, const Response *response)
	{
		auto r = static_cast<PdfGetInfoCallbackResult *>((void *)request->opaque);
		HsvcPdfEbookInfoResp *resp = (HsvcPdfEbookInfoResp *)response->data;
		if (!resp)
			return;
		r->ret = 0;
		r->info = *resp;
	};

	return SimpleRequest(HSVC_EBOOK_MSG_PDF_GET_INFO, handler, result);
}

struct PdfPageCallbackResult : CallbackResult
{
	PdfEbookApi::PageInfo &pageInfo;
	std::vector<unsigned char> &pageData;
	PdfPageCallbackResult(PdfEbookApi::PageInfo &pageInfo, std::vector<unsigned char> &pageData, int ret = -1)
		: pageInfo(pageInfo)
		, pageData(pageData)
		, CallbackResult(ret) {}
};

int PdfEbookApi::GetPage(int32 msgId, PageInfo &pageInfo, std::vector<unsigned char> &pageData, int pageIndex)
{
	PdfPageCallbackResult result(pageInfo, pageData);
	HsvcPdfEbookPageReq *req = NULL;
	uint32_t len = 0;

	if (msgId == HSVC_EBOOK_MSG_PDF_GOTO_PAGE) {
		req = (HsvcPdfEbookPageReq *)::malloc(sizeof(*req));
		if (!req)
			return -ENOMEM;
		req->pageIndex = pageIndex;
		len = sizeof(*req);
	}

	Handler handler = [](const Request *request, const Response *response)
	{
		auto r = static_cast<PdfPageCallbackResult *>((void *)request->opaque);
		HsvcPdfEbookPageImageResp *resp = (HsvcPdfEbookPageImageResp *)response->data;
		if (!resp)
			return;
		r->ret = 0;
		r->pageInfo.pageCount = resp->pageCount;
		r->pageInfo.pageIndex = resp->pageIndex;
		r->pageInfo.percent = resp->percent;
		r->pageInfo.width = resp->width;
		r->pageInfo.height = resp->height;
		r->pageInfo.stride = resp->stride;
		r->pageInfo.size = resp->size;
		r->pageInfo.format = resp->format;
		r->pageData.resize(resp->size);
		std::memcpy(r->pageData.data(), resp->data, resp->size);
	};

	return SimpleRequest(msgId, handler, result, req, len);
}

int PdfEbookApi::CurPage(PageInfo &pageInfo, std::vector<unsigned char> &pageData)
{
	return GetPage(HSVC_EBOOK_MSG_PDF_CUR_PAGE, pageInfo, pageData);
}

int PdfEbookApi::NextPage(PageInfo &pageInfo, std::vector<unsigned char> &pageData)
{
	return GetPage(HSVC_EBOOK_MSG_PDF_NEXT_PAGE, pageInfo, pageData);
}

int PdfEbookApi::PrevPage(PageInfo &pageInfo, std::vector<unsigned char> &pageData)
{
	return GetPage(HSVC_EBOOK_MSG_PDF_PRE_PAGE, pageInfo, pageData);
}

int PdfEbookApi::GotoPage(int pageIndex, PageInfo &pageInfo, std::vector<unsigned char> &pageData)
{
	return GetPage(HSVC_EBOOK_MSG_PDF_GOTO_PAGE, pageInfo, pageData, pageIndex);
}

}
