/**
* @file
* @brief                Hichip Ebook Manager Service
* @par Copyright(c):    Hichip Semiconductor (c) 2023
*/

#ifndef __HSVC_BMGR_H__
#define __HSVC_BMGR_H__

#include "hsvc_com.h"

#ifdef __cplusplus
extern "C" {
#endif

#define HSVC_EBOOK_SERVICE "EBOOK"

typedef struct {
	int fontHeight;
	int fontWidth;
	int displayHeight;
	int displayWidth;
	unsigned int offsetUri;
	char buf[0];
} HsvcEbookCreateReq;

typedef struct {
	float percent;
	char buf[0];
} HsvcEbookCutPageResp;

typedef enum {
	HSVC_PDF_EBOOK_PIXFMT_BGRA8888 = 0,
	HSVC_PDF_EBOOK_PIXFMT_ARGB8888 = HSVC_PDF_EBOOK_PIXFMT_BGRA8888,
	HSVC_PDF_EBOOK_PIXFMT_RGBA8888 = HSVC_PDF_EBOOK_PIXFMT_BGRA8888,
	HSVC_PDF_EBOOK_PIXFMT_RGB888,
	HSVC_PDF_EBOOK_PIXFMT_RGB565,
} HsvcPdfEbookPixfmt;

typedef struct {
	int displayHeight;
	int displayWidth;
	int dpi;
	uint32_t storeLimitBytes;
	HsvcPdfEbookPixfmt pixfmt;
	unsigned int offsetUri;
	char buf[0];
} HsvcPdfEbookCreateReq;

typedef struct {
	int pageIndex;
} HsvcPdfEbookPageReq;

typedef struct {
	int pageCount;
	int pageIndex;
	float percent;
} HsvcPdfEbookInfoResp;

typedef struct {
	int pageCount;
	int pageIndex;
	float percent;
	int width;
	int height;
	int stride;
	int size;
	HsvcPdfEbookPixfmt format;
	unsigned char data[0];
} HsvcPdfEbookPageImageResp;

typedef enum {
	HSVC_EBOOK_CUT_PAGE_CUR,
	HSVC_EBOOK_CUT_PAGE_NEXT,
	HSVC_EBOOK_CUT_PAGE_PRE,
} HsvcEbookCutPageType;

typedef enum {
	HSVC_EBOOK_MSG_OPEN_SESSION,
	HSVC_EBOOK_MSG_CREATE,
	HSVC_EBOOK_MSG_CUR_PAGE,
	HSVC_EBOOK_MSG_NEXT_PAGE,
	HSVC_EBOOK_MSG_PRE_PAGE,
	HSVC_EBOOK_MSG_PDF_CREATE,
	HSVC_EBOOK_MSG_PDF_GET_INFO,
	HSVC_EBOOK_MSG_PDF_CUR_PAGE,
	HSVC_EBOOK_MSG_PDF_NEXT_PAGE,
	HSVC_EBOOK_MSG_PDF_PRE_PAGE,
	HSVC_EBOOK_MSG_PDF_GOTO_PAGE,
} HsvcEbookMsgType;

typedef enum {
	HSVC_EBOOK_NOTIFY_STATE_EOS,
} HsvcEbookNotifyType;

typedef struct {
	uint32_t opaque;
	int width;
	int height;
	int size;
	char data[0];
} HsvcEbookTranscodeResp;

typedef struct {
	int32_t sessionId;
	HsvcEbookNotifyType notifyType;
	union {
		char extraInfo[128 - 8];
		HsvcEbookTranscodeResp transcodeResponse;
	};
} HsvcEbookNotifyTopic;

#ifdef __cplusplus
}
#endif

#endif
