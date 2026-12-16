#include "ebook_encoding_manager.h"
#ifndef _DRAW_H
#define _DRAW_H
#ifdef __cplusplus
extern "C" {
#endif

#define __EBOOK_DEBUG

#ifdef __EBOOK_DEBUG
#define ebookInfo(format, ...) printf("[" __FILE__ "][Line: %d][%s]: " format "\r\n", __LINE__, __func__, ##__VA_ARGS__)
#else
#define ebookInfo(format, ...)
#endif

#define EBOOK_PAGE_CONTENT_LENGTH 4096
#define EBOOK_DATA_MEM_LENGTH 4096

typedef struct {
	struct hlist_head list;
	int32_t iFirstPosAtFile;
	int32_t iNextPageFirstPosAtFile;
} PageDesc;

typedef struct {
	int curOriginX;
	int curOriginY;
	int nextOriginX;
} FontBitMap;

typedef struct {
	int fontHeight; // 字体的高度
	int fontWidth; // 字体的宽度
	int displayWidth; // 显示区域的宽
	int displayHeight; // 显示区域的高
} FontParameters;

typedef struct {
	struct hlist_head list;
	char *fileName;
	int32_t fileSize;
	struct hlist_head pageList;
	PageDesc *curPage;
	EncodingOp *ptEncodingOpForFile;
	FontParameters *fontParameters;
} BookInfoCache;

int EbookInitBookInfoCache(BookInfoCache **ptBookInfoCache, char *fileName, int fontHeight, int fontWidth, int displayHeight, int displayWidth);
int EbookOpenTextFile(BookInfoCache *ptBookInfoCache);
int EbookShowCurPage(BookInfoCache *ptBookInfoCache);
int EbookShowNextPage(BookInfoCache *ptBookInfoCache);
int EbookShowPrePage(BookInfoCache *ptBookInfoCache);
int EbookGetPageContent(char *pContent);
int EbookGetPageContentLen(int *pLength);
float EbookGetPercent(BookInfoCache *ptBookInfoCache);
int EbookClearRes(BookInfoCache *ptBookInfoCache);
int EbookMallocDataMem(void);
int EbookFreeDataMem(void);

#ifdef __cplusplus
} /* extern "C" */
#endif
#endif
