#ifdef CONFIG_HSVC_EBOOK_ENCODER_UTF16LE
#include "ebook_encoding_manager.h"
#include <string.h>

static int isUtf16leCoding(EncodingType etype);
static int Utf16leGetCodeFrmBuf(unsigned char *pBufStart, unsigned char *pBufEnd, unsigned int *pCode);

static EncodingOp s_tUtf16leEncodingOpr = {
	.name = "utf-16le",
	.HeadLen = 2,
	.isSupport = isUtf16leCoding,
	.GetCodeFrmBuf = Utf16leGetCodeFrmBuf,
};

static int isUtf16leCoding(EncodingType etype)
{
	if (etype == UTF16LE_BOM) {
		s_tUtf16leEncodingOpr.HeadLen = 2;
		return 1;
	} else if (etype == UTF16LE_NOBOM) {
		s_tUtf16leEncodingOpr.HeadLen = 0;
		return 1;
	} else {
		return 0;
	}
}

static int Utf16leGetCodeFrmBuf(unsigned char *pBufStart, unsigned char *pBufEnd, unsigned int *pCode)
{
	if (pBufStart + 1 < pBufEnd) {
		*pCode = (((unsigned int)pBufStart[1]) << 8) + pBufStart[0];
		return 2;
	} else {
		/* 文件结束 */
		return 0;
	}
}

int Utf16leEncodingInit(void)
{
	return RegisterEncodingOpr(&s_tUtf16leEncodingOpr);
}
#endif