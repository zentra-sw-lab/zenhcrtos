#pragma once
#include "hsvc_api.hpp"
#include <vector>

namespace HSVC {

class EbookApi : public BaseApi {
public:
	EbookApi();
	~EbookApi() = default;

	int OpenSession(uint32 sessionId);
	int Create(const char *uri, int fontHeight, int fontWidth, int displayHeight, int displayWidth);
	int CurPage(std::vector<char> &pageContent, float &percent);
	int NextPage(std::vector<char> &pageContent, float &percent);
	int PrevPage(std::vector<char> &pageContent, float &percent);

private:
	int GetPage(int32 msgId, std::vector<char> &pageContent, float &percent);
};

class PdfEbookApi : public BaseApi {
public:
	struct PageInfo {
		int pageCount = 0;
		int pageIndex = 0;
		float percent = 0.0f;
		int width = 0;
		int height = 0;
		int stride = 0;
		int size = 0;
		HsvcPdfEbookPixfmt format = HSVC_PDF_EBOOK_PIXFMT_BGRA8888;
	};

	PdfEbookApi();
	~PdfEbookApi() = default;

	int OpenSession(uint32 sessionId);
	int Create(const char *uri, int displayHeight, int displayWidth, int dpi = 0,
		   HsvcPdfEbookPixfmt format = HSVC_PDF_EBOOK_PIXFMT_BGRA8888,
		   uint32_t storeLimitBytes = 0);
	int GetInfo(HsvcPdfEbookInfoResp &info);
	int CurPage(PageInfo &pageInfo, std::vector<unsigned char> &pageData);
	int NextPage(PageInfo &pageInfo, std::vector<unsigned char> &pageData);
	int PrevPage(PageInfo &pageInfo, std::vector<unsigned char> &pageData);
	int GotoPage(int pageIndex, PageInfo &pageInfo, std::vector<unsigned char> &pageData);

private:
	int GetPage(int32 msgId, PageInfo &pageInfo, std::vector<unsigned char> &pageData, int pageIndex = -1);
};

}  // namespace HSVC
