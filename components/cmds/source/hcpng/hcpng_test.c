#include <unistd.h>
#include <fcntl.h>
#include <stdio.h>
#include <sys/stat.h>
#include <kernel/lib/hcpng/png_api.h>
#include <kernel/lib/console.h>

static int read_file(const char *filename, uint8_t **raw_data, size_t *file_size)
{
	int fd = open(filename, O_RDONLY);
	if (fd == -1) {
		perror("open");
		return -1;
	}

	struct stat st;
	if (fstat(fd, &st) == -1) {
		perror("fstat");
		close(fd);
		return -1;
	}

	*file_size = st.st_size;
	*raw_data = malloc(*file_size);
	if (!*raw_data) {
		perror("malloc");
		close(fd);
		return -1;
	}

	ssize_t bytes_read = read(fd, (*raw_data), *file_size);
	if (bytes_read == -1) {
		perror("read");
		free(*raw_data);
		close(fd);
		return -1;
	}

	close(fd);
	return bytes_read;
}

static int hcpng_testdec(int argc, char *argv[])
{
	if (argc < 2) {
		printf("Usage: %s <png_file> or %s <png_file> <output format>\r\n", argv[0], argv[0]);
		return -1;
	}
	uint8_t *raw_data = NULL;
	size_t file_size = 0;
	uint8_t *pxl_data = NULL;
	size_t pxl_size = 0;
	read_file(argv[1], &raw_data, &file_size);

	int ret = hcpng_open();
	if (ret == -1) {
		printf("hcpng open failed\r\n");
		return -1;
	}
	hcpng_opts_t opts = { 0 };
	opts.ofmt = argc == 3 ? atoi(argv[2]) : 0;
	uint32_t w, h;
	hcpng_dec(&pxl_data, &w, &h, raw_data, file_size, &opts);
	hcpng_close();
	free(pxl_data);
	free(raw_data);
	return 0;
}

static int testlz77(int argc, char *argv[])
{
	if (argc < 3) {
		printf("Usage: %s <lz77_file>\r\n", argv[0]);
		return -1;
	}
	uint8_t *in_data = NULL;
	size_t in_size = 0;
	size_t out_size = atoi(argv[2]);
	uint8_t *out_data = malloc(out_size);
	read_file(argv[1], &in_data, &in_size);

	int ret = hcpng_open();
	if (ret == -1) {
		printf("hcpng open failed\r\n");
		return -1;
	}
	lz77BuffToBuffDecompress(out_data, &out_size, in_data, in_size);
	hcpng_close();
	free(out_data);
	printf("decompress size: %lu\r\n", out_size);
}

CONSOLE_CMD(png, NULL, NULL, CONSOLE_CMD_MODE_SELF, "hcpng test entry")
CONSOLE_CMD(testdec, "png", hcpng_testdec, CONSOLE_CMD_MODE_SELF, "test png decoder, testdec <png_file> <output format>")
CONSOLE_CMD(testlz77, "png", testlz77, CONSOLE_CMD_MODE_SELF, "test lz77 decompress, testlz77 <lz77_file> <decompress_size>")
