#include "ebook_encoding_manager.h"
#include <stdio.h>
static HLIST_HEAD(g_encodingList);

int RegisterEncodingOpr(EncodingOp *ptEncodingOp)
{
	INIT_HLIST_HEAD(&ptEncodingOp->list);
	hlist_add_tail(&ptEncodingOp->list, &g_encodingList);
	return 0;
}

void ShowEncodingOpr(void)
{
	int i = 0;
	EncodingOp *item, *next;
	hlist_for_each_entry_safe (item, next, &g_encodingList, list) {
		printf("%02d %s\r\n", i++, item->name);
	}
}

static int is_valid_utf8(const unsigned char *data, size_t len)
{
	int expected_remaining = 0;
	for (size_t i = 0; i < len; i++) {
		unsigned char c = data[i];
		if (expected_remaining == 0) {
			if (c <= 0x7F)
				continue;
			if (c >= 0xC2 && c <= 0xDF) {
				expected_remaining = 1;
			} else if (c >= 0xE0 && c <= 0xEF) {
				expected_remaining = 2;
			} else if (c >= 0xF0 && c <= 0xF4) {
				expected_remaining = 3;
			} else {
				return 0; // 非法UTF-8起始字节
			}
		} else {
			if ((c & 0xC0) != 0x80)
				return 0;
			expected_remaining--;
		}
	}
	return (expected_remaining == 0);
}

static EncodingType detect_encoding(unsigned char *pBufHead, size_t bufSize)
{
	if (!pBufHead)
		return EC_ERROR;

	// 检测BOM标记
	if (bufSize >= 2) {
		if (pBufHead[0] == 0xFF && pBufHead[1] == 0xFE)
			return UTF16LE_BOM;
		if (pBufHead[0] == 0xFE && pBufHead[1] == 0xFF)
			return UTF16BE_BOM;
	}
	if (bufSize >= 3 && pBufHead[0] == 0xEF && pBufHead[1] == 0xBB && pBufHead[2] == 0xBF) {
		return UTF8_BOM;
	}

	// UTF-16无BOM检测（需统计模式）
	if (bufSize % 2 == 0) {
		int le_score = 0, be_score = 0;
		for (int i = 0; i < (bufSize & ~1); i += 2) {
			if (pBufHead[i] == 0 && pBufHead[i + 1] != 0)
				be_score++;
			if (pBufHead[i + 1] == 0 && pBufHead[i] != 0)
				le_score++;
		}
		if (le_score > be_score)
			return UTF16LE_NOBOM;
		if (be_score > le_score)
			return UTF16BE_NOBOM;
	}
	// UTF-8检测
	if (is_valid_utf8(pBufHead, bufSize)) {
		return UTF8_NOBOM;
	}

	return ASCII_GBK;
}

EncodingOp *SelectEncodingOprForFile(unsigned char *pFileBufHead, size_t bufSize)
{
	EncodingOp *item, *next;
	EncodingType eType = detect_encoding(pFileBufHead, bufSize);
	hlist_for_each_entry_safe (item, next, &g_encodingList, list) {
		if (item->isSupport(eType))
			return item;
	}

	return NULL;
}

int EbookEncodingInit(void)
{
	int iError = 0;

#ifdef CONFIG_HSVC_EBOOK_ENCODER_UTF16BE
	iError = Utf16beEncodingInit();
	if (iError) {
		printf("Utf16beEncodingInit error!\n");
		return -1;
	}
#endif

#ifdef CONFIG_HSVC_EBOOK_ENCODER_UTF16LE
	iError = Utf16leEncodingInit();
	if (iError) {
		printf("Utf16leEncodingInit error!\n");
		return -1;
	}
#endif

#ifdef CONFIG_HSVC_EBOOK_ENCODER_UTF8
	iError = Utf8EncodingInit();
	if (iError) {
		printf("Utf8EncodingInit error!\n");
		return -1;
	}
#endif

#ifdef CONFIG_HSVC_EBOOK_ENCODER_GBK
	iError = AsciiEncodingInit();
	if (iError) {
		printf("AsciiEncodingInit error!\n");
		return -1;
	}
#endif
	return 0;
}