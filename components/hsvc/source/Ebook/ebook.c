#include <dirent.h>
#include <errno.h>
#include <sys/stat.h>
#include <stdbool.h>
#include <unistd.h>
#include <string.h>
#include <ffplayer_manager.h>
#include <hcuapi/codec_id.h>
#ifdef __linux__
#include <ctype.h>
#include <sys/msg.h>
#else
#include <linux/ctype.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#endif
#include <stdint.h>
#include <stdio.h>
#include <pthread.h>
#include <hsvc_ebook.h>
#include <log_inner.h>
#include "config.h"
#include "ebook_read.h"
#include "ebook_pdf_renderer.h"

#define MAX_MEMORY_NUM 3
static pthread_mutex_t g_ebookMtx = PTHREAD_MUTEX_INITIALIZER;
static HLIST_HEAD(g_ebookSessionList);

typedef struct {
	struct hlist_head list;
	char *fileName;
	EbookPdfDoc *doc;
	int pageCount;
	int currentPageIndex;
	int displayHeight;
	int displayWidth;
	int dpi;
	uint32_t storeLimitBytes;
	HsvcPdfEbookPixfmt pixfmt;
} PdfBookInfoCache;

typedef struct {
	struct hlist_head list;
	int32_t sessionId;
	struct hlist_head bookList;
	uint32_t numBooks;
	BookInfoCache *currentBook;
	struct hlist_head pdfBookList;
	uint32_t numPdfBooks;
	PdfBookInfoCache *currentPdfBook;
} EbookSession;

static void PdfBookClearRes(PdfBookInfoCache *bookInfoCache)
{
	if (bookInfoCache == NULL)
		return;

	if (bookInfoCache->doc != NULL)
		EbookPdfClose(bookInfoCache->doc);
	free(bookInfoCache->fileName);
	free(bookInfoCache);
}

static int DeleteBookCacheHead(EbookSession *session)
{
	if (!session || session->numBooks == 0) {
		return -1;
	}

	BookInfoCache *bookToRemove = NULL;

	if (!hlist_empty(&session->bookList)) {
		bookToRemove = hlist_first_entry_or_null(&session->bookList, BookInfoCache, list);
		hlist_del(&bookToRemove->list);
		EbookClearRes(bookToRemove);
		session->numBooks--;
	}

	return 0;
}

static int DeletePdfBookCacheHead(EbookSession *session)
{
	PdfBookInfoCache *bookToRemove = NULL;

	if (session == NULL || session->numPdfBooks == 0)
		return -1;

	if (!hlist_empty(&session->pdfBookList)) {
		bookToRemove = hlist_first_entry_or_null(&session->pdfBookList, PdfBookInfoCache, list);
		hlist_del(&bookToRemove->list);
		PdfBookClearRes(bookToRemove);
		session->numPdfBooks--;
	}

	return 0;
}

static BookInfoCache *GetBookInfoCache(char *fileName, EbookSession *ebookSession)
{
	BookInfoCache *item, *next;
	BookInfoCache *bookInfoCache = NULL;
	hlist_for_each_entry_safe (item, next, &ebookSession->bookList, list) {
		if (!strcmp(fileName, item->fileName)) {
			bookInfoCache = item;
			break;
		}
	}

	return bookInfoCache;
}

static PdfBookInfoCache *GetPdfBookInfoCache(char *fileName, EbookSession *ebookSession)
{
	PdfBookInfoCache *item, *next;
	PdfBookInfoCache *bookInfoCache = NULL;

	hlist_for_each_entry_safe (item, next, &ebookSession->pdfBookList, list) {
		if (!strcmp(fileName, item->fileName)) {
			bookInfoCache = item;
			break;
		}
	}

	return bookInfoCache;
}

static EbookSession *GetEbookSession(int32_t sessionId)
{
	EbookSession *item, *next;
	EbookSession *EbookSession = NULL;

	pthread_mutex_lock(&g_ebookMtx);
	hlist_for_each_entry_safe (item, next, &g_ebookSessionList, list) {
		if (item->sessionId == sessionId) {
			EbookSession = item;
			break;
		}
	}
	pthread_mutex_unlock(&g_ebookMtx);

	return EbookSession;
}

static int EbookStop(int32_t sessionId)
{
	EbookSession *ebookSession = GetEbookSession(sessionId);
	if (ebookSession == NULL)
		return -EINVAL;

	BookInfoCache *item, *next;
	hlist_for_each_entry_safe (item, next, &ebookSession->bookList, list) {
		hlist_del(&item->list);
		EbookClearRes(item);
	}

	PdfBookInfoCache *pdfItem, *pdfNext;
	hlist_for_each_entry_safe (pdfItem, pdfNext, &ebookSession->pdfBookList, list) {
		hlist_del(&pdfItem->list);
		PdfBookClearRes(pdfItem);
	}

	return 0;
}

static void OnSessionCloseEbook(int32_t sessionId, void *cookie)
{
	EbookSession *ebookSession;

	if (cookie)
		ebookSession = (EbookSession *)cookie;
	else
		ebookSession = GetEbookSession(sessionId);

	if (ebookSession == NULL)
		return;

	EbookStop(sessionId);

	pthread_mutex_lock(&g_ebookMtx);
	hlist_del(&ebookSession->list);
	free(ebookSession);
	if (hlist_empty(&g_ebookSessionList)) {
		EbookFreeDataMem();
	}
	pthread_mutex_unlock(&g_ebookMtx);
}

static int EbookOpenSession(int32_t sessionID)
{
	if (sessionID == INVALID_SESSION_ID) {
		return -EINVAL;
	}

	if (GetEbookSession(sessionID)) {
		return 0;
	}
	EbookSession *ebookSession = malloc(sizeof(EbookSession));
	if (ebookSession == NULL) {
		return -ENOMEM;
	}
	pthread_mutex_lock(&g_ebookMtx);
	if (EbookMallocDataMem()) {
		free(ebookSession);
		pthread_mutex_unlock(&g_ebookMtx);
		return -ENOMEM;
	}

	memset(ebookSession, 0, sizeof(EbookSession));
	INIT_HLIST_HEAD(&ebookSession->list);
	INIT_HLIST_HEAD(&ebookSession->bookList);
	INIT_HLIST_HEAD(&ebookSession->pdfBookList);
	ebookSession->sessionId = sessionID;
	ebookSession->numBooks = 0;
	ebookSession->numPdfBooks = 0;
	hlist_add_tail(&ebookSession->list, &g_ebookSessionList);
	pthread_mutex_unlock(&g_ebookMtx);
	Binder binder = {
		.OnSessionClosed = OnSessionCloseEbook,
		.cookie = ebookSession,
	};
	SAMGR_AddSessionBinder(sessionID, &binder, "EbookPlayer");
	return 0;
}

static int EbookCreate(int32_t sessionId, HsvcEbookCreateReq *req)
{
	EbookSession *ebookSession = GetEbookSession(sessionId);
	if (ebookSession == NULL || req == NULL || !req->offsetUri)
		return NULL;
	int ret = 0;
	int fontHeight = req->fontHeight;
	int fontWidth = req->fontWidth;
	int displayHeight = req->displayHeight;
	int displayWidth = req->displayWidth;
	char *textFile = (void *)req + req->offsetUri;
	BookInfoCache *bookInfoCache;

	bookInfoCache = GetBookInfoCache(textFile, ebookSession);
	if (bookInfoCache == NULL) {
		if (ebookSession->numBooks >= MAX_MEMORY_NUM) {
			DeleteBookCacheHead(ebookSession);
		}
		ret = EbookInitBookInfoCache(&bookInfoCache, textFile, fontHeight, fontWidth, displayHeight,
					     displayWidth);
		if (ret) {
			ebookInfo("InitBookInfoCache error!\n");
			return NULL;
		}

		ret = EbookOpenTextFile(bookInfoCache);
		if(ret){
			EbookClearRes(bookInfoCache);
			return NULL;
		}
		ebookSession->currentBook = bookInfoCache;
		hlist_add_tail(&bookInfoCache->list, &ebookSession->bookList);
		ebookSession->numBooks++;
		EbookShowNextPage(ebookSession->currentBook);
	} else {
		ebookSession->currentBook = bookInfoCache;
	}

	return ebookSession->currentBook->fileSize;
}

static float PdfGetPercent(PdfBookInfoCache *bookInfoCache)
{
	if (bookInfoCache == NULL || bookInfoCache->pageCount <= 0)
		return 0.0f;
	if (bookInfoCache->pageCount == 1)
		return 1.0f;
	return (float)bookInfoCache->currentPageIndex / (float)(bookInfoCache->pageCount - 1);
}

static int PdfResolveDpi(PdfBookInfoCache *bookInfoCache, int pageIndex)
{
	EbookPdfImage image;
	int dpi;
	int dpiByWidth;
	int dpiByHeight;
	int ret;

	if (bookInfoCache == NULL || bookInfoCache->doc == NULL)
		return -EINVAL;
	if (bookInfoCache->dpi > 0)
		return bookInfoCache->dpi;

	ret = EbookPdfGetPageImageInfo(bookInfoCache->doc, pageIndex, 72, bookInfoCache->pixfmt, &image);
	if (ret)
		return ret;

	dpi = 72;
	if (bookInfoCache->displayWidth > 0 && image.width > 0) {
		dpiByWidth = (bookInfoCache->displayWidth * 72) / image.width;
		if (dpiByWidth > 0)
			dpi = dpiByWidth;
	}

	if (bookInfoCache->displayHeight > 0 && image.height > 0) {
		dpiByHeight = (bookInfoCache->displayHeight * 72) / image.height;
		if (dpiByHeight > 0)
			dpi = (dpi < dpiByHeight) ? dpi : dpiByHeight;
	}

	if (dpi <= 0)
		dpi = 72;
	return dpi;
}

static int EbookPdfCreate(int32_t sessionId, HsvcPdfEbookCreateReq *req)
{
	EbookSession *ebookSession = GetEbookSession(sessionId);
	PdfBookInfoCache *bookInfoCache;
	char *pdfFile;
	int ret;

	if (ebookSession == NULL || req == NULL || !req->offsetUri)
		return -EINVAL;

	pdfFile = (void *)req + req->offsetUri;
	bookInfoCache = GetPdfBookInfoCache(pdfFile, ebookSession);
	if (bookInfoCache == NULL) {
		bookInfoCache = calloc(1, sizeof(*bookInfoCache));
		if (bookInfoCache == NULL)
			return -ENOMEM;

		bookInfoCache->fileName = malloc(strlen(pdfFile) + 1);
		if (bookInfoCache->fileName == NULL) {
			PdfBookClearRes(bookInfoCache);
			return -ENOMEM;
		}
		strcpy(bookInfoCache->fileName, pdfFile);

		if (ebookSession->numPdfBooks >= MAX_MEMORY_NUM)
			DeletePdfBookCacheHead(ebookSession);

		ret = EbookPdfOpen(pdfFile, req->storeLimitBytes, &bookInfoCache->doc);
		if (ret) {
			ebookInfo("Open pdf failed: %s\n", EbookPdfStrError(ret));
			PdfBookClearRes(bookInfoCache);
			return ret;
		}

		bookInfoCache->pageCount = EbookPdfGetPageCount(bookInfoCache->doc);
		bookInfoCache->currentPageIndex = 0;
		INIT_HLIST_HEAD(&bookInfoCache->list);
		hlist_add_tail(&bookInfoCache->list, &ebookSession->pdfBookList);
		ebookSession->numPdfBooks++;
	}

	bookInfoCache->displayHeight = req->displayHeight;
	bookInfoCache->displayWidth = req->displayWidth;
	bookInfoCache->dpi = req->dpi;
	bookInfoCache->storeLimitBytes = req->storeLimitBytes;
	bookInfoCache->pixfmt = req->pixfmt;
	bookInfoCache->currentPageIndex = 0;
	ebookSession->currentPdfBook = bookInfoCache;
	return bookInfoCache->pageCount;
}

static HsvcPdfEbookInfoResp *EbookPdfGetInfo(int32_t sessionId, size_t *size)
{
	EbookSession *ebookSession = GetEbookSession(sessionId);
	HsvcPdfEbookInfoResp *resp;

	if (size == NULL || ebookSession == NULL || ebookSession->currentPdfBook == NULL)
		return NULL;

	resp = malloc(sizeof(*resp));
	if (resp == NULL)
		return NULL;

	resp->pageCount = ebookSession->currentPdfBook->pageCount;
	resp->pageIndex = ebookSession->currentPdfBook->currentPageIndex;
	resp->percent = PdfGetPercent(ebookSession->currentPdfBook);
	*size = sizeof(*resp);
	return resp;
}

static HsvcPdfEbookPageImageResp *EbookPdfCutPage(int32_t sessionId, size_t *size, int cutPageOp,
						  HsvcPdfEbookPageReq *req)
{
	EbookSession *ebookSession = GetEbookSession(sessionId);
	PdfBookInfoCache *bookInfoCache;
	HsvcPdfEbookPageImageResp *resp;
	EbookPdfImage image;
	int ret;
	int dpi;
	int pageIndex;

	if (size == NULL || ebookSession == NULL || ebookSession->currentPdfBook == NULL)
		return NULL;

	bookInfoCache = ebookSession->currentPdfBook;
	pageIndex = bookInfoCache->currentPageIndex;

	switch (cutPageOp) {
	case HSVC_EBOOK_MSG_PDF_CUR_PAGE:
		break;
	case HSVC_EBOOK_MSG_PDF_NEXT_PAGE:
		if (pageIndex < bookInfoCache->pageCount - 1)
			pageIndex++;
		break;
	case HSVC_EBOOK_MSG_PDF_PRE_PAGE:
		if (pageIndex > 0)
			pageIndex--;
		break;
	case HSVC_EBOOK_MSG_PDF_GOTO_PAGE:
		if (req == NULL || req->pageIndex < 0 || req->pageIndex >= bookInfoCache->pageCount)
			return NULL;
		pageIndex = req->pageIndex;
		break;
	default:
		return NULL;
	}

	dpi = PdfResolveDpi(bookInfoCache, pageIndex);
	if (dpi <= 0)
		return NULL;

	ret = EbookPdfGetPageImageInfo(bookInfoCache->doc, pageIndex, dpi, bookInfoCache->pixfmt, &image);
	if (ret) {
		ebookInfo("Get pdf page info failed: %s\n", EbookPdfStrError(ret));
		return NULL;
	}

	*size = sizeof(*resp) + image.size;
	resp = malloc(*size);
	if (resp == NULL)
		return NULL;

	ret = EbookPdfRenderPageToBuffer(bookInfoCache->doc, pageIndex, dpi, bookInfoCache->pixfmt, resp->data,
					 image.size, &image);
	if (ret) {
		ebookInfo("Render pdf page failed: %s\n", EbookPdfStrError(ret));
		free(resp);
		return NULL;
	}

	bookInfoCache->currentPageIndex = pageIndex;
	resp->pageCount = bookInfoCache->pageCount;
	resp->pageIndex = pageIndex;
	resp->percent = PdfGetPercent(bookInfoCache);
	resp->width = image.width;
	resp->height = image.height;
	resp->stride = image.stride;
	resp->size = image.size;
	resp->format = bookInfoCache->pixfmt;
	return resp;
}

static HsvcEbookCutPageResp *EbookCutPage(int32_t sessionId, size_t *size, int cutPageOp)
{
	EbookSession *ebookSession = GetEbookSession(sessionId);
	int error;
	int iContentLen;
	float percent;
	if (ebookSession == NULL)
		return NULL;

	switch (cutPageOp) {
	case HSVC_EBOOK_CUT_PAGE_CUR:
		error = EbookShowCurPage(ebookSession->currentBook);
		break;
	case HSVC_EBOOK_CUT_PAGE_NEXT:
		error = EbookShowNextPage(ebookSession->currentBook);
		break;
	case HSVC_EBOOK_CUT_PAGE_PRE:
		error = EbookShowPrePage(ebookSession->currentBook);
		break;
	default:
		return NULL;
	}

	if (error) {
		ebookInfo("Error to show page");
		return NULL;
	}

	EbookGetPageContentLen(&iContentLen);
	*size = sizeof(HsvcEbookCutPageResp) + iContentLen;
	HsvcEbookCutPageResp *resp = (HsvcEbookCutPageResp *)malloc(*size);
	if (resp == NULL)
		return NULL;
	resp->percent = EbookGetPercent(ebookSession->currentBook);
	if (EbookGetPageContent(resp->buf)) {
		free(resp);
		return NULL;
	}

	return resp;
}

static const char *GetName(Service *service)
{
	(void)service;
	return HSVC_EBOOK_SERVICE;
}

static BOOL Initialize(Service *service, Identity identity)
{
	(void)service;
	(void)identity;
	Topic topic = TOPIC_HSVC_EBOOK_NOTIFY;
	SAMGR_AddTopic(&topic);

	int error = EbookEncodingInit();
	if (error) {
		printf("EbookEncodingInit error!\n");
		return -1;
	}

	return TRUE;
}

static BOOL MessageHandle(Service *service, Request *msg)
{
	int32_t sessionId = (int32_t)msg->msgValue;

	(void)service;
	switch (msg->msgId) {
	case HSVC_EBOOK_MSG_OPEN_SESSION: {
		int ret = EbookOpenSession(sessionId);
		Response response = { .data = (void *)ret, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_EBOOK_MSG_CREATE: {
		int ret = EbookCreate(sessionId, (HsvcEbookCreateReq *)msg->data);
		Response response = { .data = (void *)ret, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_EBOOK_MSG_CUR_PAGE: {
		size_t size = 0;
		HsvcEbookCutPageResp *resp = EbookCutPage(sessionId, &size, HSVC_EBOOK_CUT_PAGE_CUR);
		Response response = { .data = (void *)resp, .len = size };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_EBOOK_MSG_NEXT_PAGE: {
		size_t size = 0;
		HsvcEbookCutPageResp *resp = EbookCutPage(sessionId, &size, HSVC_EBOOK_CUT_PAGE_NEXT);
		Response response = { .data = (void *)resp, .len = size };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_EBOOK_MSG_PRE_PAGE: {
		size_t size = 0;
		HsvcEbookCutPageResp *resp = EbookCutPage(sessionId, &size, HSVC_EBOOK_CUT_PAGE_PRE);
		Response response = { .data = (void *)resp, .len = size };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_EBOOK_MSG_PDF_CREATE: {
		int ret = EbookPdfCreate(sessionId, (HsvcPdfEbookCreateReq *)msg->data);
		Response response = { .data = (void *)ret, .len = 0 };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_EBOOK_MSG_PDF_GET_INFO: {
		size_t size = 0;
		HsvcPdfEbookInfoResp *resp = EbookPdfGetInfo(sessionId, &size);
		Response response = { .data = (void *)resp, .len = size };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	case HSVC_EBOOK_MSG_PDF_CUR_PAGE:
	case HSVC_EBOOK_MSG_PDF_NEXT_PAGE:
	case HSVC_EBOOK_MSG_PDF_PRE_PAGE:
	case HSVC_EBOOK_MSG_PDF_GOTO_PAGE: {
		size_t size = 0;
		HsvcPdfEbookPageImageResp *resp = EbookPdfCutPage(sessionId, &size, msg->msgId,
								  (HsvcPdfEbookPageReq *)msg->data);
		Response response = { .data = (void *)resp, .len = size };
		SAMGR_SendResponse(msg, &response);
		break;
	}
	default:
		break;
	}

	return TRUE;
}

static TaskConfig GetTaskConfig(Service *service)
{
	TaskConfig config = { LEVEL_HIGH, PRI_NORMAL, 0x800, 20, SHARED_TASK };
	(void)service;
	return config;
}

static Service g_ebookService = { GetName, Initialize, MessageHandle, GetTaskConfig };

static void Init(void)
{
	SAMGR_GetInstance()->RegisterService(&g_ebookService);
	hsvc_log(HSVC_LL_INFO, "Register Ebook Service");
}

SYSEX_SERVICE_INIT(Init);
