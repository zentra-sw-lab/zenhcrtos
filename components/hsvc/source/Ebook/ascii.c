
#ifdef CONFIG_HSVC_EBOOK_ENCODER_GBK
#include "ebook_encoding_manager.h"
#include <hsvc_com.h>
#include <string.h>

static int isAsciiCoding(EncodingType etype);
static int AsciiGetCodeFrmBuf(unsigned char *pBufStart, unsigned char *pBufEnd, unsigned int *pCode);

static EncodingOp s_tAsciiEncodingOpr = {
	.name = "ascii",
	.HeadLen = 0,
	.isSupport = isAsciiCoding,
	.GetCodeFrmBuf = AsciiGetCodeFrmBuf,
};

/* 判断是否支持该编码格式 */
static int isAsciiCoding(EncodingType etype)
{
	if(etype == ASCII_GBK){
		return 1;
	}else{
		return 0;
	}

}

/* 从源文件中获取编码数据 */
static int AsciiGetCodeFrmBuf(unsigned char *pBufStart, unsigned char *pBufEnd, unsigned int *pCode)
{
	unsigned char *pBuf = pBufStart;
	unsigned char c = *pBuf;

	if ((pBuf < pBufEnd) && (c < (unsigned char)0x80)) {
		/* 返回ASCII码 */
		*pCode = (unsigned int)c;
		return 1;
	}

	if (((pBuf + 1) < pBufEnd) && (c >= (unsigned char)0x80)) {
		/* 返回GBK码 */
		unsigned int convData = pBuf[0] + (((unsigned int)pBuf[1]) << 8);
		convData = HsvcCommGBK2Unicode(pBuf[0], pBuf[1]);
		*pCode = convData;
		return 2;
	}

	if (pBuf < pBufEnd) {
		/* 可能文件有损坏, 但是还是返回一个码, 即使它是错误的 */
		*pCode = (unsigned int)c;
		return 1;
	} else {
		/* 文件处理完毕 */
		return 0;
	}
}

int AsciiEncodingInit(void)
{
	/* 注册该编码格式        */
	return RegisterEncodingOpr(&s_tAsciiEncodingOpr);
}
#endif
