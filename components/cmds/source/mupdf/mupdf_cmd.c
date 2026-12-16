#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <sys/time.h>
#include <fcntl.h>
#include <unistd.h>

#include <kernel/lib/console.h>

#include "hc_mupdf.h"

struct bmp_file_header {
	uint16_t bfType;
	uint32_t bfSize;
	uint16_t bfReserved1;
	uint16_t bfReserved2;
	uint32_t bfOffBits;
} __attribute__((packed));

struct bmp_info_header {
	uint32_t biSize;
	int32_t biWidth;
	int32_t biHeight;
	uint16_t biPlanes;
	uint16_t biBitCount;
	uint32_t biCompression;
	uint32_t biSizeImage;
	int32_t biXPelsPerMeter;
	int32_t biYPelsPerMeter;
	uint32_t biClrUsed;
	uint32_t biClrImportant;
} __attribute__((packed));

static void mupdf_usage(void)
{
	printf("mupdf info <file>\n");
	printf("mupdf render <file> <page_no> <dpi> <output.bmp>\n");
	printf("mupdf bench <file> <dpi> [rgba8888|rgb888|rgb565] [store_limit_bytes]\n");
	printf("page_no is 1-based\n");
}

static int write_all(int fd, const void *buf, size_t len)
{
	const uint8_t *p = buf;

	while (len > 0) {
		ssize_t ret = write(fd, p, len);
		if (ret <= 0)
			return -1;
		p += ret;
		len -= (size_t)ret;
	}

	return 0;
}

static int save_bmp32(const char *path, const hc_mupdf_image_t *image)
{
	struct bmp_file_header file_hdr;
	struct bmp_info_header info_hdr;
	int fd;
	size_t pixel_size;

	if (path == NULL || image == NULL || image->pixels == NULL)
		return -1;

	fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0666);
	if (fd < 0) {
		perror("open");
		return -1;
	}

	pixel_size = (size_t)image->stride * (size_t)image->height;

	memset(&file_hdr, 0, sizeof(file_hdr));
	memset(&info_hdr, 0, sizeof(info_hdr));

	file_hdr.bfType = 0x4d42;
	file_hdr.bfOffBits = sizeof(file_hdr) + sizeof(info_hdr);
	file_hdr.bfSize = file_hdr.bfOffBits + (uint32_t)pixel_size;

	info_hdr.biSize = sizeof(info_hdr);
	info_hdr.biWidth = image->width;
	info_hdr.biHeight = -image->height;
	info_hdr.biPlanes = 1;
	info_hdr.biBitCount = 32;
	info_hdr.biCompression = 0;
	info_hdr.biSizeImage = (uint32_t)pixel_size;
	info_hdr.biXPelsPerMeter = 2835;
	info_hdr.biYPelsPerMeter = 2835;

	if (write_all(fd, &file_hdr, sizeof(file_hdr)) != 0 ||
	    write_all(fd, &info_hdr, sizeof(info_hdr)) != 0 ||
	    write_all(fd, image->pixels, pixel_size) != 0) {
		perror("write");
		close(fd);
		return -1;
	}

	close(fd);
	return 0;
}

static hc_mupdf_pixfmt_t parse_pixfmt(const char *name)
{
	if (name == NULL || strcmp(name, "rgba8888") == 0)
		return HC_MUPDF_PIXFMT_RGBA8888;
	if (strcmp(name, "rgb888") == 0)
		return HC_MUPDF_PIXFMT_RGB888;
	if (strcmp(name, "rgb565") == 0)
		return HC_MUPDF_PIXFMT_RGB565;
	return (hc_mupdf_pixfmt_t)-1;
}

static unsigned long elapsed_ms(const struct timeval *start, const struct timeval *end)
{
	unsigned long sec = (unsigned long)(end->tv_sec - start->tv_sec);
	long usec = end->tv_usec - start->tv_usec;

	if (usec < 0) {
		sec--;
		usec += 1000000L;
	}

	return sec * 1000UL + (unsigned long)(usec / 1000L);
}

static int mupdf_info_cmd(int argc, char **argv)
{
	hc_mupdf_doc_t *doc = NULL;
	int ret;
	int pages;

	if (argc != 2) {
		mupdf_usage();
		return -1;
	}

	ret = hc_mupdf_open(argv[1], &doc);
	if (ret != HC_MUPDF_OK) {
		printf("mupdf: open failed: %s\n", hc_mupdf_strerror(ret));
		return -1;
	}

	pages = hc_mupdf_page_count(doc);
	printf("pages: %d\n", pages);

	hc_mupdf_close(doc);
	return 0;
}

static int mupdf_render_cmd(int argc, char **argv)
{
	hc_mupdf_doc_t *doc = NULL;
	hc_mupdf_image_t image;
	int ret;
	int page_no;
	int dpi;

	if (argc != 5) {
		mupdf_usage();
		return -1;
	}

	page_no = atoi(argv[2]);
	dpi = atoi(argv[3]);
	if (page_no <= 0 || dpi <= 0) {
		printf("mupdf: invalid page_no or dpi\n");
		return -1;
	}

	ret = hc_mupdf_open(argv[1], &doc);
	if (ret != HC_MUPDF_OK) {
		printf("mupdf: open failed: %s\n", hc_mupdf_strerror(ret));
		return -1;
	}

	ret = hc_mupdf_render_page(doc, page_no - 1, dpi, &image);
	if (ret != HC_MUPDF_OK) {
		printf("mupdf: render failed: %s\n", hc_mupdf_strerror(ret));
		hc_mupdf_close(doc);
		return -1;
	}

	ret = save_bmp32(argv[4], &image);
	if (ret != 0) {
		printf("mupdf: save bmp failed\n");
		hc_mupdf_free_image(&image);
		hc_mupdf_close(doc);
		return -1;
	}

	printf("rendered: %s page=%d dpi=%d size=%dx%d out=%s\n",
	       argv[1], page_no, dpi, image.width, image.height, argv[4]);

	hc_mupdf_free_image(&image);
	hc_mupdf_close(doc);
	return 0;
}

static int mupdf_bench_cmd(int argc, char **argv)
{
	hc_mupdf_doc_t *doc = NULL;
	hc_mupdf_image_t info;
	hc_mupdf_image_t image;
	hc_mupdf_open_config_t open_cfg;
	hc_mupdf_open_config_t *open_cfg_ptr = NULL;
	hc_mupdf_pixfmt_t format;
	struct timeval t0;
	struct timeval t1;
	unsigned char *buffer = NULL;
	unsigned int capacity = 0;
	unsigned int needed;
	unsigned int store_limit_bytes = 0;
	unsigned long total_ms;
	int ret;
	int dpi;
	int pages;
	int i;

	if (argc < 3 || argc > 5) {
		mupdf_usage();
		return -1;
	}

	dpi = atoi(argv[2]);
	if (dpi <= 0) {
		printf("mupdf: invalid dpi\n");
		return -1;
	}

	format = parse_pixfmt(argc >= 4 ? argv[3] : "rgb565");
	if ((int)format < 0) {
		printf("mupdf: invalid pixel format\n");
		return -1;
	}

	if (argc == 5) {
		store_limit_bytes = (unsigned int)strtoul(argv[4], NULL, 0);
		if (store_limit_bytes == 0) {
			printf("mupdf: invalid store_limit_bytes\n");
			return -1;
		}
		open_cfg.store_limit_bytes = store_limit_bytes;
		open_cfg_ptr = &open_cfg;
	}

	ret = hc_mupdf_open_with_config(argv[1], open_cfg_ptr, &doc);
	if (ret != HC_MUPDF_OK) {
		printf("mupdf: open failed: %s\n", hc_mupdf_strerror(ret));
		return -1;
	}

	pages = hc_mupdf_page_count(doc);
	gettimeofday(&t0, NULL);

	for (i = 0; i < pages; i++) {
		ret = hc_mupdf_get_page_image_info(doc, i, dpi, format, &info);
		if (ret != HC_MUPDF_OK) {
			printf("mupdf: page info failed at page %d: %s\n", i + 1, hc_mupdf_strerror(ret));
			free(buffer);
			hc_mupdf_close(doc);
			return -1;
		}

		needed = (unsigned int)(info.stride * info.height);
		if (needed > capacity) {
			unsigned char *new_buffer = realloc(buffer, needed);
			if (new_buffer == NULL) {
				printf("mupdf: bench buffer alloc failed\n");
				free(buffer);
				hc_mupdf_close(doc);
				return -1;
			}
			buffer = new_buffer;
			capacity = needed;
		}

		ret = hc_mupdf_render_page_to_buffer(doc, i, dpi, format, buffer, capacity, &image);
		if (ret != HC_MUPDF_OK) {
			printf("mupdf: render failed at page %d: %s\n", i + 1, hc_mupdf_strerror(ret));
			free(buffer);
			hc_mupdf_close(doc);
			return -1;
		}
	}

	gettimeofday(&t1, NULL);
	total_ms = elapsed_ms(&t0, &t1);
	printf("bench: file=%s pages=%d dpi=%d fmt=%s store_limit=%u total=%lums avg=%lums\n",
	       argv[1], pages, dpi, argc >= 4 ? argv[3] : "rgb565",
	       store_limit_bytes, total_ms,
	       pages > 0 ? (total_ms / (unsigned long)pages) : 0);

	free(buffer);
	hc_mupdf_close(doc);
	return 0;
}

CONSOLE_CMD(mupdf, NULL, NULL, CONSOLE_CMD_MODE_SELF, "mupdf test entry")
CONSOLE_CMD(info, "mupdf", mupdf_info_cmd, CONSOLE_CMD_MODE_SELF, "mupdf info <file>")
CONSOLE_CMD(render, "mupdf", mupdf_render_cmd, CONSOLE_CMD_MODE_SELF, "mupdf render <file> <page_no> <dpi> <output.bmp>")
CONSOLE_CMD(bench, "mupdf", mupdf_bench_cmd, CONSOLE_CMD_MODE_SELF, "mupdf bench <file> <dpi> [rgba8888|rgb888|rgb565]")
