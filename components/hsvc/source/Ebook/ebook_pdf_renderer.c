#include "ebook_pdf_renderer.h"

#ifdef CONFIG_HSVC_EBOOK_PDF

#include <mupdf/fitz.h>
#include <stdlib.h>
#include <string.h>

#define EBOOK_PDF_DEFAULT_STORE_LIMIT_BYTES (8U * 1024U * 1024U)

struct EbookPdfDoc {
	fz_context *ctx;
	fz_document *doc;
	int pageCount;
};

static int EbookPdfBytesPerPixel(int format)
{
	switch (format) {
	case 2:
		return 2;
	case 1:
		return 3;
	case 0:
		return 4;
	default:
		return 0;
	}
}

static void EbookPdfZeroImage(EbookPdfImage *image)
{
	if (image == NULL)
		return;

	memset(image, 0, sizeof(*image));
}

static int EbookPdfLayoutDocument(EbookPdfDoc *doc)
{
	if (doc == NULL || doc->ctx == NULL || doc->doc == NULL)
		return -1;

	fz_try(doc->ctx) {
		if (fz_is_document_reflowable(doc->ctx, doc->doc))
			fz_layout_document(doc->ctx, doc->doc, FZ_DEFAULT_LAYOUT_W, FZ_DEFAULT_LAYOUT_H,
					   FZ_DEFAULT_LAYOUT_EM);
		doc->pageCount = fz_count_pages(doc->ctx, doc->doc);
	}
	fz_catch(doc->ctx) {
		return -1;
	}

	return 0;
}

static void EbookPdfPurgeStore(EbookPdfDoc *doc)
{
	if (doc == NULL || doc->ctx == NULL)
		return;

	fz_try(doc->ctx) {
		fz_empty_store(doc->ctx);
	}
	fz_catch(doc->ctx) {
	}
}

int EbookPdfOpen(const char *path, uint32_t storeLimitBytes, EbookPdfDoc **outDoc)
{
	EbookPdfDoc *doc = NULL;
	uint32_t storeLimit = storeLimitBytes ? storeLimitBytes : EBOOK_PDF_DEFAULT_STORE_LIMIT_BYTES;

	if (path == NULL || outDoc == NULL)
		return -1;

	*outDoc = NULL;
	doc = calloc(1, sizeof(*doc));
	if (doc == NULL)
		return -12;

	doc->ctx = fz_new_context(NULL, NULL, storeLimit);
	if (doc->ctx == NULL) {
		free(doc);
		return -12;
	}

	fz_try(doc->ctx) {
		fz_register_document_handlers(doc->ctx);
		doc->doc = fz_open_document(doc->ctx, path);
	}
	fz_catch(doc->ctx) {
		if (doc->doc != NULL)
			fz_drop_document(doc->ctx, doc->doc);
		fz_drop_context(doc->ctx);
		free(doc);
		return -2;
	}

	if (EbookPdfLayoutDocument(doc) != 0) {
		fz_drop_document(doc->ctx, doc->doc);
		fz_drop_context(doc->ctx);
		free(doc);
		return -3;
	}

	*outDoc = doc;
	return 0;
}

void EbookPdfClose(EbookPdfDoc *doc)
{
	if (doc == NULL)
		return;

	if (doc->doc != NULL)
		fz_drop_document(doc->ctx, doc->doc);
	if (doc->ctx != NULL)
		fz_drop_context(doc->ctx);
	free(doc);
}

int EbookPdfGetPageCount(EbookPdfDoc *doc)
{
	if (doc == NULL)
		return -1;

	return doc->pageCount;
}

int EbookPdfGetPageImageInfo(EbookPdfDoc *doc, int pageIndex, int dpi, int format, EbookPdfImage *outImage)
{
	fz_page *page = NULL;
	fz_rect bounds;
	fz_irect bbox;
	fz_matrix ctm;
	float scale;
	int bpp;

	if (doc == NULL || outImage == NULL || dpi <= 0)
		return -1;
	if (pageIndex < 0 || pageIndex >= doc->pageCount)
		return -5;

	bpp = EbookPdfBytesPerPixel(format);
	if (bpp == 0)
		return -1;

	EbookPdfZeroImage(outImage);
	scale = (float)dpi / 72.0f;
	ctm = fz_scale(scale, scale);
	fz_var(page);

	fz_try(doc->ctx) {
		page = fz_load_page(doc->ctx, doc->doc, pageIndex);
		bounds = fz_bound_page(doc->ctx, page);
		bbox = fz_round_rect(fz_transform_rect(bounds, ctm));
	}
	fz_catch(doc->ctx) {
		if (page != NULL)
			fz_drop_page(doc->ctx, page);
		return -6;
	}

	fz_drop_page(doc->ctx, page);
	outImage->width = bbox.x1 - bbox.x0;
	outImage->height = bbox.y1 - bbox.y0;
	outImage->stride = outImage->width * bpp;
	outImage->size = outImage->stride * outImage->height;
	return 0;
}

int EbookPdfRenderPageToBuffer(EbookPdfDoc *doc, int pageIndex, int dpi, int format, void *buffer,
			       uint32_t bufferSize, EbookPdfImage *outImage)
{
	EbookPdfImage info;
	fz_pixmap *pix = NULL;
	unsigned char *src;
	unsigned char *dst;
	int width;
	int height;
	int srcStride;
	int dstStride;
	int bpp;
	int x;
	int y;
	float scale;
	fz_matrix ctm;

	if (doc == NULL || outImage == NULL || buffer == NULL || dpi <= 0)
		return -1;
	if (pageIndex < 0 || pageIndex >= doc->pageCount)
		return -5;

	bpp = EbookPdfBytesPerPixel(format);
	if (bpp == 0)
		return -1;

	if (EbookPdfGetPageImageInfo(doc, pageIndex, dpi, format, &info) != 0)
		return -6;
	if ((uint32_t)info.size > bufferSize)
		return -7;

	scale = (float)dpi / 72.0f;
	ctm = fz_scale(scale, scale);
	fz_var(pix);
	fz_var(src);
	fz_var(width);
	fz_var(height);
	fz_var(srcStride);

	fz_try(doc->ctx) {
		pix = fz_new_pixmap_from_page_number(doc->ctx, doc->doc, pageIndex, ctm, fz_device_rgb(doc->ctx), 0);
		width = fz_pixmap_width(doc->ctx, pix);
		height = fz_pixmap_height(doc->ctx, pix);
		srcStride = fz_pixmap_stride(doc->ctx, pix);
		src = fz_pixmap_samples(doc->ctx, pix);
	}
	fz_catch(doc->ctx) {
		if (pix != NULL)
			fz_drop_pixmap(doc->ctx, pix);
		EbookPdfPurgeStore(doc);
		return -6;
	}

	dst = buffer;
	dstStride = info.stride;
	for (y = 0; y < height; y++) {
		const unsigned char *row = src + (size_t)y * (size_t)srcStride;
		unsigned char *out = dst + (size_t)y * (size_t)dstStride;

		if (format == 1) {
			memcpy(out, row, (size_t)width * 3U);
			continue;
		}

		for (x = 0; x < width; x++) {
			if (format == 0) {
				out[0] = row[2];
				out[1] = row[1];
				out[2] = row[0];
				out[3] = 255;
				out += 4;
			} else {
				unsigned short rgb565 = (unsigned short)(((row[0] & 0xF8) << 8) |
									 ((row[1] & 0xFC) << 3) |
									 (row[2] >> 3));
				out[0] = (unsigned char)(rgb565 & 0xFF);
				out[1] = (unsigned char)(rgb565 >> 8);
				out += 2;
			}
			row += 3;
		}
	}

	fz_drop_pixmap(doc->ctx, pix);
	EbookPdfPurgeStore(doc);

	outImage->width = width;
	outImage->height = height;
	outImage->stride = dstStride;
	outImage->size = dstStride * height;
	outImage->pixels = buffer;
	return 0;
}

const char *EbookPdfStrError(int err)
{
	switch (err) {
	case 0:
		return "ok";
	case -1:
		return "invalid argument";
	case -2:
		return "failed to open document";
	case -3:
		return "failed to layout document";
	case -5:
		return "page index out of range";
	case -6:
		return "failed to render page";
	case -7:
		return "buffer too small";
	case -12:
		return "out of memory";
	default:
		return "unknown error";
	}
}

#else

int EbookPdfOpen(const char *path, uint32_t storeLimitBytes, EbookPdfDoc **outDoc)
{
	(void)path;
	(void)storeLimitBytes;
	(void)outDoc;
	return -38;
}

void EbookPdfClose(EbookPdfDoc *doc)
{
	(void)doc;
}

int EbookPdfGetPageCount(EbookPdfDoc *doc)
{
	(void)doc;
	return -38;
}

int EbookPdfGetPageImageInfo(EbookPdfDoc *doc, int pageIndex, int dpi, int format, EbookPdfImage *outImage)
{
	(void)doc;
	(void)pageIndex;
	(void)dpi;
	(void)format;
	(void)outImage;
	return -38;
}

int EbookPdfRenderPageToBuffer(EbookPdfDoc *doc, int pageIndex, int dpi, int format, void *buffer,
			       uint32_t bufferSize, EbookPdfImage *outImage)
{
	(void)doc;
	(void)pageIndex;
	(void)dpi;
	(void)format;
	(void)buffer;
	(void)bufferSize;
	(void)outImage;
	return -38;
}

const char *EbookPdfStrError(int err)
{
	(void)err;
	return "pdf support disabled";
}

#endif
