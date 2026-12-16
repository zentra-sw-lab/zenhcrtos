#include <mupdf/fitz.h>

#include <stdlib.h>
#include <string.h>

#include "hc_mupdf.h"

#define HC_MUPDF_DEFAULT_STORE_LIMIT_BYTES (32U * 1024U * 1024U)

struct hc_mupdf_doc {
	fz_context *ctx;
	fz_document *doc;
	int page_count;
};

static int hc_mupdf_bytes_per_pixel(hc_mupdf_pixfmt_t format)
{
	switch (format) {
	case HC_MUPDF_PIXFMT_RGB565:
		return 2;
	case HC_MUPDF_PIXFMT_RGB888:
		return 3;
	case HC_MUPDF_PIXFMT_RGBA8888:
		return 4;
	default:
		return 0;
	}
}

static void hc_mupdf_zero_image(hc_mupdf_image_t *image)
{
	if (image == NULL)
		return;

	image->width = 0;
	image->height = 0;
	image->stride = 0;
	image->owns_pixels = 0;
	image->format = HC_MUPDF_PIXFMT_RGBA8888;
	image->pixels = NULL;
}

static int hc_mupdf_layout_document(hc_mupdf_doc_t *doc)
{
	if (doc == NULL || doc->ctx == NULL || doc->doc == NULL)
		return HC_MUPDF_ERR_INVAL;

	fz_try(doc->ctx) {
		if (fz_is_document_reflowable(doc->ctx, doc->doc))
			fz_layout_document(doc->ctx, doc->doc, FZ_DEFAULT_LAYOUT_W, FZ_DEFAULT_LAYOUT_H, FZ_DEFAULT_LAYOUT_EM);
		doc->page_count = fz_count_pages(doc->ctx, doc->doc);
	}
	fz_catch(doc->ctx) {
		return HC_MUPDF_ERR_LAYOUT;
	}

	return HC_MUPDF_OK;
}

static void hc_mupdf_purge_store(hc_mupdf_doc_t *doc)
{
	if (doc == NULL || doc->ctx == NULL)
		return;

	fz_try(doc->ctx) {
		fz_empty_store(doc->ctx);
	}
	fz_catch(doc->ctx) {
	}
}

int hc_mupdf_open_with_config(const char *path, const hc_mupdf_open_config_t *config,
			      hc_mupdf_doc_t **out_doc)
{
	hc_mupdf_doc_t *doc = NULL;
	unsigned int store_limit = HC_MUPDF_DEFAULT_STORE_LIMIT_BYTES;

	if (path == NULL || out_doc == NULL)
		return HC_MUPDF_ERR_INVAL;

	*out_doc = NULL;

	if (config != NULL && config->store_limit_bytes > 0)
		store_limit = config->store_limit_bytes;

	doc = calloc(1, sizeof(*doc));
	if (doc == NULL)
		return HC_MUPDF_ERR_NOMEM;

	doc->ctx = fz_new_context(NULL, NULL, store_limit);
	if (doc->ctx == NULL) {
		free(doc);
		return HC_MUPDF_ERR_NOMEM;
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
		return HC_MUPDF_ERR_OPEN;
	}

	if (hc_mupdf_layout_document(doc) != HC_MUPDF_OK) {
		fz_drop_document(doc->ctx, doc->doc);
		fz_drop_context(doc->ctx);
		free(doc);
		return HC_MUPDF_ERR_LAYOUT;
	}

	*out_doc = doc;
	return HC_MUPDF_OK;
}

int hc_mupdf_open(const char *path, hc_mupdf_doc_t **out_doc)
{
	return hc_mupdf_open_with_config(path, NULL, out_doc);
}

void hc_mupdf_close(hc_mupdf_doc_t *doc)
{
	if (doc == NULL)
		return;

	if (doc->doc != NULL)
		fz_drop_document(doc->ctx, doc->doc);
	if (doc->ctx != NULL)
		fz_drop_context(doc->ctx);

	free(doc);
}

int hc_mupdf_page_count(hc_mupdf_doc_t *doc)
{
	if (doc == NULL)
		return HC_MUPDF_ERR_INVAL;

	return doc->page_count;
}

int hc_mupdf_get_page_image_info(hc_mupdf_doc_t *doc, int page_index, int dpi,
				 hc_mupdf_pixfmt_t format, hc_mupdf_image_t *out_image)
{
	fz_page *page = NULL;
	fz_rect bounds;
	fz_irect bbox;
	fz_matrix ctm;
	int bpp;
	float scale;

	if (doc == NULL || out_image == NULL || dpi <= 0)
		return HC_MUPDF_ERR_INVAL;

	if (page_index < 0 || page_index >= doc->page_count)
		return HC_MUPDF_ERR_PAGE_RANGE;

	bpp = hc_mupdf_bytes_per_pixel(format);
	if (bpp == 0)
		return HC_MUPDF_ERR_INVAL;

	hc_mupdf_zero_image(out_image);
	scale = (float)dpi / 72.0f;
	ctm = fz_scale(scale, scale);
	fz_var(page);

	fz_try(doc->ctx) {
		page = fz_load_page(doc->ctx, doc->doc, page_index);
		bounds = fz_bound_page(doc->ctx, page);
		bbox = fz_round_rect(fz_transform_rect(bounds, ctm));
	}
	fz_catch(doc->ctx) {
		if (page != NULL)
			fz_drop_page(doc->ctx, page);
		return HC_MUPDF_ERR_RENDER;
	}

	fz_drop_page(doc->ctx, page);

	out_image->width = bbox.x1 - bbox.x0;
	out_image->height = bbox.y1 - bbox.y0;
	out_image->stride = out_image->width * bpp;
	out_image->format = format;
	out_image->pixels = NULL;
	out_image->owns_pixels = 0;

	return HC_MUPDF_OK;
}

int hc_mupdf_render_page_to_buffer(hc_mupdf_doc_t *doc, int page_index, int dpi,
				   hc_mupdf_pixfmt_t format, void *buffer,
				   unsigned int buffer_size, hc_mupdf_image_t *out_image)
{
	fz_pixmap *pix = NULL;
	unsigned char *src;
	unsigned char *dst;
	hc_mupdf_image_t info;
	int width;
	int height;
	int src_stride;
	int dst_stride;
	int bpp;
	int x;
	int y;
	float scale;
	fz_matrix ctm;

	if (doc == NULL || out_image == NULL || buffer == NULL || dpi <= 0)
		return HC_MUPDF_ERR_INVAL;

	if (page_index < 0 || page_index >= doc->page_count)
		return HC_MUPDF_ERR_PAGE_RANGE;

	bpp = hc_mupdf_bytes_per_pixel(format);
	if (bpp == 0)
		return HC_MUPDF_ERR_INVAL;

	hc_mupdf_zero_image(out_image);
	if (hc_mupdf_get_page_image_info(doc, page_index, dpi, format, &info) != HC_MUPDF_OK)
		return HC_MUPDF_ERR_RENDER;

	if ((unsigned int)(info.stride * info.height) > buffer_size)
		return HC_MUPDF_ERR_BUFSIZE;

	scale = (float)dpi / 72.0f;
	ctm = fz_scale(scale, scale);
	fz_var(pix);
	fz_var(src);
	fz_var(width);
	fz_var(height);
	fz_var(src_stride);

	fz_try(doc->ctx) {
		pix = fz_new_pixmap_from_page_number(doc->ctx, doc->doc, page_index, ctm, fz_device_rgb(doc->ctx), 0);
		width = fz_pixmap_width(doc->ctx, pix);
		height = fz_pixmap_height(doc->ctx, pix);
		src_stride = fz_pixmap_stride(doc->ctx, pix);
		src = fz_pixmap_samples(doc->ctx, pix);
	}
	fz_catch(doc->ctx) {
		if (pix != NULL)
			fz_drop_pixmap(doc->ctx, pix);
		hc_mupdf_purge_store(doc);
		return HC_MUPDF_ERR_RENDER;
	}

	dst_stride = info.stride;
	dst = buffer;

	for (y = 0; y < height; y++) {
		const unsigned char *row = src + (size_t)y * (size_t)src_stride;
		unsigned char *out = dst + (size_t)y * (size_t)dst_stride;

		if (format == HC_MUPDF_PIXFMT_RGB888) {
			memcpy(out, row, (size_t)width * 3U);
			continue;
		}

		for (x = 0; x < width; x++) {
			if (format == HC_MUPDF_PIXFMT_RGBA8888) {
				out[0] = row[0];
				out[1] = row[1];
				out[2] = row[2];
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
	hc_mupdf_purge_store(doc);

	out_image->width = width;
	out_image->height = height;
	out_image->stride = dst_stride;
	out_image->owns_pixels = 0;
	out_image->format = format;
	out_image->pixels = buffer;

	return HC_MUPDF_OK;
}

int hc_mupdf_render_page(hc_mupdf_doc_t *doc, int page_index, int dpi, hc_mupdf_image_t *out_image)
{
	hc_mupdf_image_t info;
	unsigned char *buffer;
	int ret;

	if (doc == NULL || out_image == NULL || dpi <= 0)
		return HC_MUPDF_ERR_INVAL;

	ret = hc_mupdf_get_page_image_info(doc, page_index, dpi, HC_MUPDF_PIXFMT_RGBA8888, &info);
	if (ret != HC_MUPDF_OK)
		return ret;

	buffer = malloc((size_t)info.stride * (size_t)info.height);
	if (buffer == NULL)
		return HC_MUPDF_ERR_NOMEM;

	ret = hc_mupdf_render_page_to_buffer(doc, page_index, dpi, HC_MUPDF_PIXFMT_RGBA8888,
					     buffer, (unsigned int)(info.stride * info.height),
					     out_image);
	if (ret != HC_MUPDF_OK) {
		free(buffer);
		return ret;
	}

	out_image->owns_pixels = 1;
	return HC_MUPDF_OK;
}

void hc_mupdf_free_image(hc_mupdf_image_t *image)
{
	if (image == NULL)
		return;

	if (image->owns_pixels)
		free(image->pixels);
	hc_mupdf_zero_image(image);
}

const char *hc_mupdf_strerror(int err)
{
	switch (err) {
	case HC_MUPDF_OK:
		return "ok";
	case HC_MUPDF_ERR_INVAL:
		return "invalid argument";
	case HC_MUPDF_ERR_NOMEM:
		return "out of memory";
	case HC_MUPDF_ERR_OPEN:
		return "failed to open document";
	case HC_MUPDF_ERR_LAYOUT:
		return "failed to layout document";
	case HC_MUPDF_ERR_PAGE_RANGE:
		return "page index out of range";
	case HC_MUPDF_ERR_RENDER:
		return "failed to render page";
	case HC_MUPDF_ERR_BUFSIZE:
		return "buffer too small";
	default:
		return "unknown error";
	}
}
