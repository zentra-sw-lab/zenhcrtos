#ifndef MUPDF_HC_MUPDF_H
#define MUPDF_HC_MUPDF_H

#ifdef __cplusplus
extern "C" {
#endif

typedef struct hc_mupdf_doc hc_mupdf_doc_t;

typedef struct {
	unsigned int store_limit_bytes;
} hc_mupdf_open_config_t;

typedef enum {
	HC_MUPDF_PIXFMT_RGBA8888 = 0,
	HC_MUPDF_PIXFMT_RGB888,
	HC_MUPDF_PIXFMT_RGB565,
} hc_mupdf_pixfmt_t;

typedef enum {
	HC_MUPDF_OK = 0,
	HC_MUPDF_ERR_INVAL = -1,
	HC_MUPDF_ERR_NOMEM = -2,
	HC_MUPDF_ERR_OPEN = -3,
	HC_MUPDF_ERR_LAYOUT = -4,
	HC_MUPDF_ERR_PAGE_RANGE = -5,
	HC_MUPDF_ERR_RENDER = -6,
	HC_MUPDF_ERR_BUFSIZE = -7,
} hc_mupdf_status_t;

typedef struct {
	int width;
	int height;
	int stride;
	int owns_pixels;
	hc_mupdf_pixfmt_t format;
	void *pixels;
} hc_mupdf_image_t;

int hc_mupdf_open(const char *path, hc_mupdf_doc_t **out_doc);
int hc_mupdf_open_with_config(const char *path, const hc_mupdf_open_config_t *config,
			      hc_mupdf_doc_t **out_doc);
void hc_mupdf_close(hc_mupdf_doc_t *doc);

int hc_mupdf_page_count(hc_mupdf_doc_t *doc);

/*
 * page_index is zero-based.
 * dpi must be > 0.
 */
int hc_mupdf_render_page(hc_mupdf_doc_t *doc, int page_index, int dpi, hc_mupdf_image_t *out_image);
int hc_mupdf_get_page_image_info(hc_mupdf_doc_t *doc, int page_index, int dpi,
				 hc_mupdf_pixfmt_t format, hc_mupdf_image_t *out_image);
int hc_mupdf_render_page_to_buffer(hc_mupdf_doc_t *doc, int page_index, int dpi,
				   hc_mupdf_pixfmt_t format, void *buffer,
				   unsigned int buffer_size, hc_mupdf_image_t *out_image);

void hc_mupdf_free_image(hc_mupdf_image_t *image);
const char *hc_mupdf_strerror(int err);

#ifdef __cplusplus
}
#endif

#endif
