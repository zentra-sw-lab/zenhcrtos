#ifdef CONFIG_HSVC_EBOOK_ENCODER_UTF16BE
#include "ebook_encoding_manager.h"
#include <string.h>

static int isUtf16beCoding(EncodingType etype);
static int Utf16beGetCodeFrmBuf(unsigned char *pBufStart, unsigned char *pBufEnd, unsigned int *pCode);

static EncodingOp s_tUtf16beEncodingOpr = {
	.name = "utf-16be",
	.HeadLen = 2,
	.isSupport = isUtf16beCoding,
	.GetCodeFrmBuf = Utf16beGetCodeFrmBuf,
};

static int isUtf16beCoding(EncodingType etype)
{
	if (etype == UTF16BE_BOM) {
		s_tUtf16beEncodingOpr.HeadLen = 2;
		return 1;
	} else if (etype == UTF16BE_NOBOM) {
		s_tUtf16beEncodingOpr.HeadLen = 0;
		return 1;
	} else {
		return 0;
	}
}

static int Utf16beGetCodeFrmBuf(unsigned char *pBufStart, unsigned char *pBufEnd, unsigned int *pCode)
{
	if (pBufStart + 1 < pBufEnd) {
		*pCode = (((unsigned int)pBufStart[0]) << 8) + pBufStart[1];
		return 2;
	} else {
		/* 文件结束 */
		return 0;
	}
}

int Utf16beEncodingInit(void)
{
	return RegisterEncodingOpr(&s_tUtf16beEncodingOpr);
}
#endif