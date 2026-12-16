#include <unistd.h>
#include "ebook_read.h"
#include "ebook_encoding_manager.h"
#include <string.h>
#include <stdio.h>
#include <errno.h>

// 解码前原始数据
static unsigned char *g_pTextFileMem;
static unsigned char *g_pTextFileMemEnd;
static int32_t g_iLcdNextPosAtFile;

// 解码后的数据
static char *g_pPageContent;
static int g_iPageContentIndex;

int EbookClearRes(BookInfoCache *ptBookInfoCache)
{
	if (!ptBookInfoCache) {
		return -1;
	}

	PageDesc *item, *next;
	hlist_for_each_entry_safe (item, next, &ptBookInfoCache->pageList, list) {
		hlist_del(&item->list);
		free(item);
	}

	if (ptBookInfoCache->fileName) {
		free(ptBookInfoCache->fileName);
	}

	if (ptBookInfoCache->fontParameters) {
		free(ptBookInfoCache->fontParameters);
	}

	free(ptBookInfoCache);

	return 0;
}

static int MapMemoryFromFile(char *fileName, int32_t fileSize, int32_t iReadStart, int32_t iReadEnd)
{
	FILE *fp = fopen(fileName, "rb");
	if (!fp) {
		ebookInfo("fopen failed %s", fileName);
		return -1;
	}

	memset(g_pTextFileMem, 0, EBOOK_DATA_MEM_LENGTH);

	if (iReadEnd >= fileSize)
		iReadEnd = fileSize;
	int32_t ReadLength = iReadEnd - iReadStart;

	if (iReadStart >= fileSize || ReadLength <= 0) {
		ebookInfo("Invalid read range\n");
		fclose(fp);
		return -1;
	}

	fseek(fp, iReadStart, SEEK_SET);
	if (fread(g_pTextFileMem, 1, ReadLength, fp) != ReadLength) {
		ebookInfo("fread failed");
		fclose(fp);
		return -1;
	}

	g_pTextFileMemEnd = g_pTextFileMem + ReadLength;

	fclose(fp);

	g_iLcdNextPosAtFile = iReadStart;
	return 0;
}

int EbookOpenTextFile(BookInfoCache *ptBookInfoCache)
{
	// 计算文件大小
	FILE *fp = fopen(ptBookInfoCache->fileName, "rb");
	if (!fp) {
		ebookInfo("fopen failed %s", ptBookInfoCache->fileName);
		return -1;
	}
	fseek(fp, 0, SEEK_END);
	ptBookInfoCache->fileSize = ftell(fp);
	fclose(fp);

	/* 首次先映射文件的前4096个字节内容到内存上 */
	if (MapMemoryFromFile(ptBookInfoCache->fileName, ptBookInfoCache->fileSize, 0, EBOOK_DATA_MEM_LENGTH)) {
		ebookInfo("map memory from file failed");
		return -1;
	}

	/* 选择符合该显示文件解码文件 */
	int readEnd = EBOOK_DATA_MEM_LENGTH;
	if (EBOOK_DATA_MEM_LENGTH >= ptBookInfoCache->fileSize)
		readEnd = ptBookInfoCache->fileSize;
	int32_t readLength = readEnd - 0;
	EncodingOp *encodingOp = SelectEncodingOprForFile(g_pTextFileMem, readLength);

	if (encodingOp) {
		g_iLcdNextPosAtFile = encodingOp->HeadLen;
		ptBookInfoCache->ptEncodingOpForFile = encodingOp;
		return 0;
	} else {
		ebookInfo("SelectEncodingOprForFile failed\r\n");
		return -1;
	}
}

int EbookInitBookInfoCache(BookInfoCache **ptBookInfoCache, char *fileName, int fontHeight, int fontWidth,
			   int displayHeight, int displayWidth)
{
	BookInfoCache *bookInfoCache = (BookInfoCache *)malloc(sizeof(BookInfoCache));
	if (bookInfoCache == NULL) {
		return -1;
	}

	bookInfoCache->fileName = (char *)malloc(strlen(fileName) + 1);
	if (bookInfoCache->fileName == NULL) {
		free(bookInfoCache);
		return -1;
	}
	strcpy(bookInfoCache->fileName, fileName);

	bookInfoCache->fontParameters = (FontParameters *)malloc(sizeof(FontParameters));
	if (bookInfoCache->fontParameters == NULL) {
		free(bookInfoCache->fileName);
		free(bookInfoCache);
	}
	bookInfoCache->fontParameters->fontHeight = fontHeight;
	bookInfoCache->fontParameters->fontWidth = fontWidth;
	bookInfoCache->fontParameters->displayHeight = displayHeight;
	bookInfoCache->fontParameters->displayWidth = displayWidth;

	bookInfoCache->curPage = NULL;

	INIT_HLIST_HEAD(&bookInfoCache->pageList);
	INIT_HLIST_HEAD(&bookInfoCache->list);
	*ptBookInfoCache = bookInfoCache;

	return 0;
}

static int IncLcdY(FontParameters *fontParameters, int Y)
{
	if (Y + fontParameters->fontHeight < fontParameters->displayHeight)
		return (Y + fontParameters->fontHeight);
	else
		return 0;
}

static GetFontBitmap(FontBitMap *ptFontBitMap, int fontWidth)
{
	int PenX = ptFontBitMap->curOriginX;
	ptFontBitMap->nextOriginX = PenX + fontWidth;

	return 0;
}

static int RelocateFontPos(FontBitMap *ptFontBitMap, FontParameters *fontParameters)
{
	int LcdY;
	int DeltaX;
	int DeltaY;

	/* 超过LCD最右边 */
	if (ptFontBitMap->nextOriginX > fontParameters->displayWidth) {
		/* 换行 */
		LcdY = IncLcdY(fontParameters, ptFontBitMap->curOriginY);
		if (0 == LcdY) {
			/* 满页了 */
			return -1;
		} else {
			/* 没满页 */
			DeltaX = 0 - ptFontBitMap->curOriginX;

			ptFontBitMap->curOriginX = 0;
			ptFontBitMap->nextOriginX = ptFontBitMap->nextOriginX + DeltaX;
			ptFontBitMap->curOriginY = LcdY;
			return 0;
		}
	}

	return 0;
}

static int TranscodeUnicodeToUTF8(unsigned int Code)
{
	if (g_iPageContentIndex < EBOOK_PAGE_CONTENT_LENGTH - 4) {
		if (Code <= 0x7F) {
			g_pPageContent[g_iPageContentIndex++] = (char)Code;
		} else if (Code <= 0x7FF) {
			g_pPageContent[g_iPageContentIndex++] = (char)(0xC0 | ((Code >> 6) & 0x1F));
			g_pPageContent[g_iPageContentIndex++] = (char)(0x80 | (Code & 0x3F));
		} else if (Code <= 0xFFFF) {
			g_pPageContent[g_iPageContentIndex++] = (char)(0xE0 | ((Code >> 12) & 0x0F));
			g_pPageContent[g_iPageContentIndex++] = (char)(0x80 | ((Code >> 6) & 0x3F));
			g_pPageContent[g_iPageContentIndex++] = (char)(0x80 | (Code & 0x3F));
		} else if (Code <= 0x10FFFF) {
			g_pPageContent[g_iPageContentIndex++] = (char)(0xF0 | ((Code >> 18) & 0x07));
			g_pPageContent[g_iPageContentIndex++] = (char)(0x80 | ((Code >> 12) & 0x3F));
			g_pPageContent[g_iPageContentIndex++] = (char)(0x80 | ((Code >> 6) & 0x3F));
			g_pPageContent[g_iPageContentIndex++] = (char)(0x80 | (Code & 0x3F));
		} else {
			return -1;
		}
		return 0;
	} else {
		return -1;
	}
}

static int ShowOnePage(BookInfoCache *pBookInfoCache, unsigned char *pTextFileMemCurPos)
{
	int Len;
	int error;
	unsigned char *pBufStart;
	unsigned int Code;
	FontBitMap tFontBitMap;
	FontParameters *fontParameters = pBookInfoCache->fontParameters;
	EncodingOp *encodingOpForFile = pBookInfoCache->ptEncodingOpForFile;
	int HasGetCode = 0;
	tFontBitMap.curOriginX = 0;
	tFontBitMap.curOriginY = fontParameters->fontHeight;
	pBufStart = pTextFileMemCurPos;

	g_iPageContentIndex = 0;
	memset(g_pPageContent, 0, EBOOK_PAGE_CONTENT_LENGTH);

	while (1) {
		Len = encodingOpForFile->GetCodeFrmBuf(pBufStart, g_pTextFileMemEnd, &Code);
		if (Len == 0) {
			if (!HasGetCode) {
				return -1;
			} else {
				break;
			}
		}

		HasGetCode = 1;
		pBufStart += Len;

		/* 有些文本, \n\r两个一起才表示回车换行
         * 碰到这种连续的\n\r, 只处理一次
         */
		if (Code == '\n') {
			g_iLcdNextPosAtFile += Len;
			TranscodeUnicodeToUTF8(Code);
			/* 回车换行 */
			tFontBitMap.curOriginY = IncLcdY(fontParameters, tFontBitMap.curOriginY);
			if (0 == tFontBitMap.curOriginY) {
				/* 显示完当前一屏了 */
				break;
			} else {
				tFontBitMap.curOriginX = 0;
				tFontBitMap.nextOriginX = 0;
				continue;
			}
		} else if (Code == '\r') {
			g_iLcdNextPosAtFile += Len;
			continue;
		} else if (Code == '\t') {
			/* TAB键用一个空格代替 */
			g_iLcdNextPosAtFile += Len;
			Code = ' ';
			GetFontBitmap(&tFontBitMap, fontParameters->fontWidth);
			TranscodeUnicodeToUTF8(Code);
		}

		GetFontBitmap(&tFontBitMap, fontParameters->fontWidth);

		if (RelocateFontPos(&tFontBitMap, fontParameters)) {
			/* 剩下的display不能满足显示这个字符 */
			break;
		}
		g_iLcdNextPosAtFile += Len;
		tFontBitMap.curOriginX = tFontBitMap.nextOriginX;
		TranscodeUnicodeToUTF8(Code);
	}
	g_pPageContent[g_iPageContentIndex++] = '\0'; // 确保字符串末尾有'\0'
	return 0;
}

int EbookShowCurPage(BookInfoCache *ptBookInfoCache)
{
	int error;
	char *fileName = ptBookInfoCache->fileName;
	int32_t fileSize = ptBookInfoCache->fileSize;
	PageDesc *ptCurPage = ptBookInfoCache->curPage;

	if (!ptCurPage) {
		return -1;
	}

	MapMemoryFromFile(fileName, fileSize, ptCurPage->iFirstPosAtFile, ptCurPage->iNextPageFirstPosAtFile);

	error = ShowOnePage(ptBookInfoCache, g_pTextFileMem);
	return error;
}

int EbookShowNextPage(BookInfoCache *ptBookInfoCache)
{
	int error;
	char *fileName = ptBookInfoCache->fileName;
	int32_t fileSize = ptBookInfoCache->fileSize;
	PageDesc *ptCurPage = ptBookInfoCache->curPage;
	PageDesc *ptPage;
	EncodingOp *ptEncodingOpForFile = ptBookInfoCache->ptEncodingOpForFile;
	unsigned char *pTextFileMemCurPos;
	int32_t iStartIndex;

	if (ptCurPage) {
		iStartIndex = ptCurPage->iNextPageFirstPosAtFile;
		if (MapMemoryFromFile(fileName, fileSize, ptCurPage->iNextPageFirstPosAtFile,
				      ptCurPage->iNextPageFirstPosAtFile + EBOOK_DATA_MEM_LENGTH))
			return -1;
		pTextFileMemCurPos = g_pTextFileMem;
	} else {
		pTextFileMemCurPos = g_pTextFileMem + ptEncodingOpForFile->HeadLen;
		iStartIndex = ptEncodingOpForFile->HeadLen;
	}

	error = ShowOnePage(ptBookInfoCache, pTextFileMemCurPos);
	if (error == 0) {
		if (ptCurPage && (ptCurPage->list.next != &ptBookInfoCache->pageList)) {
			ptBookInfoCache->curPage = hlist_entry(ptCurPage->list.next, PageDesc, list);
			return 0;
		}

		ptPage = malloc(sizeof(PageDesc));
		if (ptPage) {
			ptPage->iFirstPosAtFile = iStartIndex;
			ptPage->iNextPageFirstPosAtFile = g_iLcdNextPosAtFile;
			INIT_HLIST_HEAD(&ptPage->list);
			// 将新页面插入到链表尾部
			hlist_add_tail(&ptPage->list, &ptBookInfoCache->pageList);
			ptBookInfoCache->curPage = ptPage;
			return 0;
		} else {
			return -1;
		}
	}

	return error;
}

int EbookShowPrePage(BookInfoCache *ptBookInfoCache)
{
	int error;
	char *fileName = ptBookInfoCache->fileName;
	int32_t fileSize = ptBookInfoCache->fileSize;
	PageDesc *ptCurPage = ptBookInfoCache->curPage;
	PageDesc *ptPrePage;

	if (!ptCurPage) {
		return -1;
	}

	// 判断是否存在前一个页面
	if (ptCurPage->list.prev != &ptBookInfoCache->pageList) {
		// 获取前一个节点
		ptPrePage = hlist_entry(ptCurPage->list.prev, PageDesc, list);
	} else {
		// 当前页面是链表的第一个节点，没有前一个页面
		return -1;
	}

	MapMemoryFromFile(fileName, fileSize, ptPrePage->iFirstPosAtFile, ptPrePage->iNextPageFirstPosAtFile);

	error = ShowOnePage(ptBookInfoCache, g_pTextFileMem);
	if (error == 0) {
		ptBookInfoCache->curPage = ptPrePage;
	}
	return error;
}

int EbookGetPageContentLen(int *pLength)
{
	*pLength = g_iPageContentIndex;
	return 0;
}

int EbookGetPageContent(char *pContent)
{
	if (pContent == NULL) {
		return -1;
	}

	memcpy(pContent, g_pPageContent, g_iPageContentIndex);

	return 0;
}

float EbookGetPercent(BookInfoCache *ptBookInfoCache)
{
	PageDesc *ptCurPage = ptBookInfoCache->curPage;

	if (!ptCurPage) {
		return -1;
	}

	float speed = ptCurPage->iNextPageFirstPosAtFile * 1.0 / ptBookInfoCache->fileSize;
	return speed;
}

int EbookMallocDataMem(void)
{
	if (!g_pTextFileMem) {
		g_pTextFileMem = malloc(EBOOK_PAGE_CONTENT_LENGTH);
	}
	if (!g_pTextFileMem) {
		return -ENOMEM;
	}

	if (!g_pPageContent) {
		g_pPageContent = malloc(EBOOK_DATA_MEM_LENGTH);
	}
	if (!g_pPageContent) {
		free(g_pTextFileMem);
		return -ENOMEM;
	}
	return 0;
}

int EbookFreeDataMem(void)
{
	if (g_pTextFileMem) {
		free(g_pTextFileMem);
		g_pTextFileMem = NULL;
	}

	if (g_pPageContent) {
		free(g_pPageContent);
		g_pPageContent = NULL;
	}
	return 0;
}