#ifndef _ENCODING_MANAGER_H
#define _ENCODING_MANAGER_H
#include "hsvc_com.h"
#ifdef __cplusplus
extern "C" {
#endif
typedef enum {
    UTF8_BOM,
    UTF8_NOBOM,
    UTF16LE_BOM,
    UTF16BE_BOM,
    UTF16LE_NOBOM,
    UTF16BE_NOBOM,
    ASCII_GBK,
    EC_ERROR,
} EncodingType;

typedef struct {
	struct hlist_head list;
	char *name;
	int HeadLen;
	int (*isSupport)(EncodingType eType);
	int (*GetCodeFrmBuf)(unsigned char *pBufStart, unsigned char *pBufEnd, unsigned int *pCode);
} EncodingOp;

int RegisterEncodingOpr(EncodingOp *ptEncodingOp);
void ShowEncodingOpr(void);
EncodingOp *SelectEncodingOprForFile(unsigned char *pFileBufHead, size_t bufSize);
int EbookEncodingInit(void);
int AsciiEncodingInit(void);
int Utf16beEncodingInit(void);
int Utf16leEncodingInit(void);
int Utf8EncodingInit(void);

#ifdef __cplusplus
}
#endif

#endif