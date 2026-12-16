#ifndef __EBOOK_PDF_RENDERER_H__
#define __EBOOK_PDF_RENDERER_H__

#include <stdint.h>

typedef struct EbookPdfDoc EbookPdfDoc;

typedef struct {
	int width;
	int height;
	int stride;
	int size;
	void *pixels;
} EbookPdfImage;

int EbookPdfOpen(const char *path, uint32_t storeLimitBytes, EbookPdfDoc **outDoc);
void EbookPdfClose(EbookPdfDoc *doc);
int EbookPdfGetPageCount(EbookPdfDoc *doc);
int EbookPdfGetPageImageInfo(EbookPdfDoc *doc, int pageIndex, int dpi, int format, EbookPdfImage *outImage);
int EbookPdfRenderPageToBuffer(EbookPdfDoc *doc, int pageIndex, int dpi, int format, void *buffer,
			       uint32_t bufferSize, EbookPdfImage *outImage);
const char *EbookPdfStrError(int err);

#endif
