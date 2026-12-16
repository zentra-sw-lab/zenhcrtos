/*actions_pq.c*/
//the display PQ(picture quality) setting data
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <errno.h>
#include <stdint.h>
#include <pthread.h>
#include <time.h>
#include <unistd.h>
#include <hsvc/hsvc_api.hpp>
#include "actions_public.hpp"

#ifndef ACTION_PQ_BLOB_USE_FILE
#define ACTION_PQ_BLOB_USE_FILE 1
#endif

#define ACTION_PQ_BLOB_DIR "/hcdemo_files/"
#define ACTION_PQ_AUTO_IMPORT_ROOT "/media"
#define ACTION_PQ_AUTO_IMPORT_FILE "pq.bin"
#define ACTION_PQ_AUTO_IMPORT_SUPPRESS_MS 1000
#define ACTION_PQ_AUTO_IMPORT_MOUNT_POINT_MAX 48
#define ACTION_PQ_AUTO_IMPORT_PATH_MAX 128

#ifndef COLOR_TEMP_PQ_AUTO_IMPORT_ENABLE
#define COLOR_TEMP_PQ_AUTO_IMPORT_ENABLE 1
#endif

static const uint8_t pq_blob_empty[] = { 0 };

#ifndef PQ_COLD_BLOB_DATA
#define PQ_COLD_BLOB_DATA pq_blob_empty
#define PQ_COLD_BLOB_SIZE 0
#endif

#ifndef PQ_STANDARD_BLOB_DATA
#define PQ_STANDARD_BLOB_DATA pq_blob_empty
#define PQ_STANDARD_BLOB_SIZE 0
#endif

#ifndef PQ_WARM_BLOB_DATA
#define PQ_WARM_BLOB_DATA pq_blob_empty
#define PQ_WARM_BLOB_SIZE 0
#endif

typedef struct {
	char *name;
	bool pq_en;
	bool igam_en;
	bool mtx_en;
	bool gntf_en;
	bool slmt_en;
	bool gam_en;
	//6
	bool linear_region_enable;
	unsigned int linear_region;
	unsigned int linear_slope;
	//15
	int mtx_c00;
	int mtx_c01;
	//23
	int mtx_c02;
	int mtx_c10;
	//31
	int mtx_c11;
	int mtx_c12;
	//39
	int mtx_c20;
	int mtx_c21;
	//47
	int mtx_c22;
	//51
	unsigned int gntf_gain_r;
	unsigned int gntf_gain_g;
	unsigned int gntf_gain_b;
	//63
	int gntf_offset_r;
	int gntf_offset_g;
	int gntf_offset_b;
	//75
	bool slmt_neg_en;
	bool slmt_max_en;
	unsigned int slmt_neg_oftgn;
	unsigned int slmt_slope;
	int slmt_delta;
	//89
	int invgamma_lut_r[67];
	int invgamma_lut_g[67];
	int invgamma_lut_b[67];

	int gamma_lut_r[131];
	int gamma_lut_g[131];
	int gamma_lut_b[131];

} display_pq_setting;

static display_pq_setting pq_set[] =
{
	{
		NULL,//"Cold",

		true, true, true, true, true, true,

		true, 21, 228,

		984, -42,

		-14, 2,

		1022, -6,

		8, 29,

		1338,

		128, 128, 128,

		0, 0, 0,

		true, true, 4, 8, 29,

		{ -3, 0, 4, 7, 11, 14, 18, 21, 25, 30, 35, 40, 46, 52, 58, 65, 72, 80, 88, 97, 106, 115, 125, 136, 147, 158, 170, 182, 195, 208, 222, 236, 250, 266, 281, 297, 314, 331, 349, 367, 385, 405, 424, 444, 465, 486, 508, 530, 553, 576, 600, 625, 650, 675, 701, 728, 755, 782, 810, 839, 868, 898, 929, 959, 991, 1023, 1056 },
		{ -3, 0, 4, 7, 11, 14, 18, 21, 25, 30, 35, 40, 46, 52, 58, 65, 72, 80, 88, 97, 106, 115, 125, 136, 147, 158, 170, 182, 195, 208, 222, 236, 250, 266, 281, 297, 314, 331, 349, 367, 385, 405, 424, 444, 465, 486, 508, 530, 553, 576, 600, 625, 650, 675, 701, 728, 755, 782, 810, 839, 868, 898, 929, 959, 991, 1023, 1056 },
		{ -3, 0, 4, 7, 11, 14, 18, 21, 25, 30, 35, 40, 46, 52, 58, 65, 72, 80, 88, 97, 106, 115, 125, 136, 147, 158, 170, 182, 195, 208, 222, 236, 250, 266, 281, 297, 314, 331, 349, 367, 385, 405, 424, 444, 465, 486, 508, 530, 553, 576, 600, 625, 650, 675, 701, 728, 755, 782, 810, 839, 868, 898, 929, 959, 991, 1023, 1056 },

		{ -23, 0, 23, 32, 40, 46, 51, 56, 60, 65, 68, 72, 76, 79, 82, 85, 88, 91, 94, 96, 99, 102, 104, 107, 109, 111, 114, 116, 118, 120, 122, 124, 126, 128, 130, 132, 134, 136, 138, 140, 142, 143, 145, 147, 149, 150, 152, 154, 155, 157, 158, 160, 162, 163, 165, 166, 168, 169, 171, 172, 174, 175, 177, 178, 180, 181, 182, 184, 185, 186, 188, 189, 190, 192, 193, 194, 196, 197, 198, 200, 201, 202, 203, 205, 206, 207, 208, 209, 211, 212, 213, 214, 215, 217, 218, 219, 220, 221, 222, 223, 225, 226, 227, 228, 229, 230, 231, 232, 233, 235, 236, 237, 238, 239, 240, 241, 242, 243, 244, 245, 246, 247, 248, 249, 250, 251, 252, 253, 254, 255, 256 },
		{ -23, 0, 23, 32, 40, 46, 51, 56, 60, 65, 68, 72, 76, 79, 82, 85, 88, 91, 94, 96, 99, 102, 104, 107, 109, 111, 114, 116, 118, 120, 122, 124, 126, 128, 130, 132, 134, 136, 138, 140, 142, 143, 145, 147, 149, 150, 152, 154, 155, 157, 158, 160, 162, 163, 165, 166, 168, 169, 171, 172, 174, 175, 177, 178, 180, 181, 182, 184, 185, 186, 188, 189, 190, 192, 193, 194, 196, 197, 198, 200, 201, 202, 203, 205, 206, 207, 208, 209, 211, 212, 213, 214, 215, 217, 218, 219, 220, 221, 222, 223, 225, 226, 227, 228, 229, 230, 231, 232, 233, 235, 236, 237, 238, 239, 240, 241, 242, 243, 244, 245, 246, 247, 248, 249, 250, 251, 252, 253, 254, 255, 256 },
		{ -23, 0, 23, 32, 40, 46, 51, 56, 60, 65, 68, 72, 76, 79, 82, 85, 88, 91, 94, 96, 99, 102, 104, 107, 109, 111, 114, 116, 118, 120, 122, 124, 126, 128, 130, 132, 134, 136, 138, 140, 142, 143, 145, 147, 149, 150, 152, 154, 155, 157, 158, 160, 162, 163, 165, 166, 168, 169, 171, 172, 174, 175, 177, 178, 180, 181, 182, 184, 185, 186, 188, 189, 190, 192, 193, 194, 196, 197, 198, 200, 201, 202, 203, 205, 206, 207, 208, 209, 211, 212, 213, 214, 215, 217, 218, 219, 220, 221, 222, 223, 225, 226, 227, 228, 229, 230, 231, 232, 233, 235, 236, 237, 238, 239, 240, 241, 242, 243, 244, 245, 246, 247, 248, 249, 250, 251, 252, 253, 254, 255, 256 }
	},
	{
		NULL,//"Standard",

		true, true, true, true, true, true,
		//6
		true, 21, 228,
		//15
		1038, 30,
		//23
		0, -1,
		//31
		1010, 0,
		//39
		1, 3,
		//47
		1056,
		//51
		128, 128, 128,
		//63
		0, 0, 0,
		//75
		true, true, 4, 8, 29,
		//89
		{ -3, 0, 4, 7, 11, 14, 18, 21, 25, 30, 35, 40, 46, 52, 58, 65, 72, 80, 88, 97, 106, 115, 125, 136, 147, 158, 170, 182, 195, 208, 222, 236, 250, 266, 281, 297, 314, 331, 349, 367, 385, 405, 424, 444, 465, 486, 508, 530, 553, 576, 600, 625, 650, 675, 701, 728, 755, 782, 810, 839, 868, 898, 929, 959, 991, 1023, 1056 },
		{ -3, 0, 4, 7, 11, 14, 18, 21, 25, 30, 35, 40, 46, 52, 58, 65, 72, 80, 88, 97, 106, 115, 125, 136, 147, 158, 170, 182, 195, 208, 222, 236, 250, 266, 281, 297, 314, 331, 349, 367, 385, 405, 424, 444, 465, 486, 508, 530, 553, 576, 600, 625, 650, 675, 701, 728, 755, 782, 810, 839, 868, 898, 929, 959, 991, 1023, 1056 },
		{ -3, 0, 4, 7, 11, 14, 18, 21, 25, 30, 35, 40, 46, 52, 58, 65, 72, 80, 88, 97, 106, 115, 125, 136, 147, 158, 170, 182, 195, 208, 222, 236, 250, 266, 281, 297, 314, 331, 349, 367, 385, 405, 424, 444, 465, 486, 508, 530, 553, 576, 600, 625, 650, 675, 701, 728, 755, 782, 810, 839, 868, 898, 929, 959, 991, 1023, 1056 },

		{ -23, 0, 23, 32, 40, 46, 51, 56, 60, 65, 68, 72, 76, 79, 82, 85, 88, 91, 94, 96, 99, 102, 104, 107, 109, 111, 114, 116, 118, 120, 122, 124, 126, 128, 130, 132, 134, 136, 138, 140, 142, 143, 145, 147, 149, 150, 152, 154, 155, 157, 158, 160, 162, 163, 165, 166, 168, 169, 171, 172, 174, 175, 177, 178, 180, 181, 182, 184, 185, 186, 188, 189, 190, 192, 193, 194, 196, 197, 198, 200, 201, 202, 203, 205, 206, 207, 208, 209, 211, 212, 213, 214, 215, 217, 218, 219, 220, 221, 222, 223, 225, 226, 227, 228, 229, 230, 231, 232, 233, 235, 236, 237, 238, 239, 240, 241, 242, 243, 244, 245, 246, 247, 248, 249, 250, 251, 252, 253, 254, 255, 256 },
		{ -23, 0, 23, 32, 40, 46, 51, 56, 60, 65, 68, 72, 76, 79, 82, 85, 88, 91, 94, 96, 99, 102, 104, 107, 109, 111, 114, 116, 118, 120, 122, 124, 126, 128, 130, 132, 134, 136, 138, 140, 142, 143, 145, 147, 149, 150, 152, 154, 155, 157, 158, 160, 162, 163, 165, 166, 168, 169, 171, 172, 174, 175, 177, 178, 180, 181, 182, 184, 185, 186, 188, 189, 190, 192, 193, 194, 196, 197, 198, 200, 201, 202, 203, 205, 206, 207, 208, 209, 211, 212, 213, 214, 215, 217, 218, 219, 220, 221, 222, 223, 225, 226, 227, 228, 229, 230, 231, 232, 233, 235, 236, 237, 238, 239, 240, 241, 242, 243, 244, 245, 246, 247, 248, 249, 250, 251, 252, 253, 254, 255, 256 },
		{ -23, 0, 23, 32, 40, 46, 51, 56, 60, 65, 68, 72, 76, 79, 82, 85, 88, 91, 94, 96, 99, 102, 104, 107, 109, 111, 114, 116, 118, 120, 122, 124, 126, 128, 130, 132, 134, 136, 138, 140, 142, 143, 145, 147, 149, 150, 152, 154, 155, 157, 158, 160, 162, 163, 165, 166, 168, 169, 171, 172, 174, 175, 177, 178, 180, 181, 182, 184, 185, 186, 188, 189, 190, 192, 193, 194, 196, 197, 198, 200, 201, 202, 203, 205, 206, 207, 208, 209, 211, 212, 213, 214, 215, 217, 218, 219, 220, 221, 222, 223, 225, 226, 227, 228, 229, 230, 231, 232, 233, 235, 236, 237, 238, 239, 240, 241, 242, 243, 244, 245, 246, 247, 248, 249, 250, 251, 252, 253, 254, 255, 256 }
	},
	{
		NULL,//"Warm",

		true, true, true, true, true, true,

		true, 21, 228,

		1228, 336,

		37, -15,

		921, 9,

		-14, -46,

		476,

		128, 128, 128,

		0, 0, 0,

		true, true, 4, 8, 29,

		{ -3, 0, 4, 7, 11, 14, 18, 21, 25, 30, 35, 40, 46, 52, 58, 65, 72, 80, 88, 97, 106, 115, 125, 136, 147, 158, 170, 182, 195, 208, 222, 236, 250, 266, 281, 297, 314, 331, 349, 367, 385, 405, 424, 444, 465, 486, 508, 530, 553, 576, 600, 625, 650, 675, 701, 728, 755, 782, 810, 839, 868, 898, 929, 959, 991, 1023, 1056 },
		{ -3, 0, 4, 7, 11, 14, 18, 21, 25, 30, 35, 40, 46, 52, 58, 65, 72, 80, 88, 97, 106, 115, 125, 136, 147, 158, 170, 182, 195, 208, 222, 236, 250, 266, 281, 297, 314, 331, 349, 367, 385, 405, 424, 444, 465, 486, 508, 530, 553, 576, 600, 625, 650, 675, 701, 728, 755, 782, 810, 839, 868, 898, 929, 959, 991, 1023, 1056 },
		{ -3, 0, 4, 7, 11, 14, 18, 21, 25, 30, 35, 40, 46, 52, 58, 65, 72, 80, 88, 97, 106, 115, 125, 136, 147, 158, 170, 182, 195, 208, 222, 236, 250, 266, 281, 297, 314, 331, 349, 367, 385, 405, 424, 444, 465, 486, 508, 530, 553, 576, 600, 625, 650, 675, 701, 728, 755, 782, 810, 839, 868, 898, 929, 959, 991, 1023, 1056 },

		{ -23, 0, 23, 32, 40, 46, 51, 56, 60, 65, 68, 72, 76, 79, 82, 85, 88, 91, 94, 96, 99, 102, 104, 107, 109, 111, 114, 116, 118, 120, 122, 124, 126, 128, 130, 132, 134, 136, 138, 140, 142, 143, 145, 147, 149, 150, 152, 154, 155, 157, 158, 160, 162, 163, 165, 166, 168, 169, 171, 172, 174, 175, 177, 178, 180, 181, 182, 184, 185, 186, 188, 189, 190, 192, 193, 194, 196, 197, 198, 200, 201, 202, 203, 205, 206, 207, 208, 209, 211, 212, 213, 214, 215, 217, 218, 219, 220, 221, 222, 223, 225, 226, 227, 228, 229, 230, 231, 232, 233, 235, 236, 237, 238, 239, 240, 241, 242, 243, 244, 245, 246, 247, 248, 249, 250, 251, 252, 253, 254, 255, 256 },
		{ -23, 0, 23, 32, 40, 46, 51, 56, 60, 65, 68, 72, 76, 79, 82, 85, 88, 91, 94, 96, 99, 102, 104, 107, 109, 111, 114, 116, 118, 120, 122, 124, 126, 128, 130, 132, 134, 136, 138, 140, 142, 143, 145, 147, 149, 150, 152, 154, 155, 157, 158, 160, 162, 163, 165, 166, 168, 169, 171, 172, 174, 175, 177, 178, 180, 181, 182, 184, 185, 186, 188, 189, 190, 192, 193, 194, 196, 197, 198, 200, 201, 202, 203, 205, 206, 207, 208, 209, 211, 212, 213, 214, 215, 217, 218, 219, 220, 221, 222, 223, 225, 226, 227, 228, 229, 230, 231, 232, 233, 235, 236, 237, 238, 239, 240, 241, 242, 243, 244, 245, 246, 247, 248, 249, 250, 251, 252, 253, 254, 255, 256 },
		{ -23, 0, 23, 32, 40, 46, 51, 56, 60, 65, 68, 72, 76, 79, 82, 85, 88, 91, 94, 96, 99, 102, 104, 107, 109, 111, 114, 116, 118, 120, 122, 124, 126, 128, 130, 132, 134, 136, 138, 140, 142, 143, 145, 147, 149, 150, 152, 154, 155, 157, 158, 160, 162, 163, 165, 166, 168, 169, 171, 172, 174, 175, 177, 178, 180, 181, 182, 184, 185, 186, 188, 189, 190, 192, 193, 194, 196, 197, 198, 200, 201, 202, 203, 205, 206, 207, 208, 209, 211, 212, 213, 214, 215, 217, 218, 219, 220, 221, 222, 223, 225, 226, 227, 228, 229, 230, 231, 232, 233, 235, 236, 237, 238, 239, 240, 241, 242, 243, 244, 245, 246, 247, 248, 249, 250, 251, 252, 253, 254, 255, 256 }
	}

};

typedef struct {
	const char *name;
	const char *path;
	const uint8_t *data;
	size_t size;
} display_pq_blob_setting;

typedef struct {
	const char *name;
	uint8_t *data;
	size_t size;
	bool need_free;
} display_pq_blob_data;

static display_pq_blob_setting pq_blob_set[] =
{
	{ "pq_data", ACTION_PQ_BLOB_DIR "pq.bin", PQ_COLD_BLOB_DATA, PQ_COLD_BLOB_SIZE },
};

static display_pq_setting *dis_pq_data_get(int index)
{
	if (index < 0 || index >= (int)(sizeof(pq_set)/sizeof(pq_set[0])))
		return NULL;

	printf("%s(), %s\n", __func__, 
		index == 0 ? "Color Cold!" :
		index == 1 ? "Color Standard!" :
		"Color Warm!" 
		);

	if (0 == index) // Cold
		return &pq_set[0];
	else if ( 1 == index) // Standard
		return &pq_set[1];
	else 				  // Warm
		return &pq_set[2];
}

static int pq_blob_load_file(const char *path, uint8_t **out_data, size_t *out_size)
{
	FILE *fp = NULL;
	long file_size = 0;

	if (path == NULL || out_data == NULL || out_size == NULL)
		return -1;

	fp = fopen(path, "rb");
	if (fp == NULL) {
		printf("%s: open %s failed: %s\n", __func__, path, strerror(errno));
		return -1;
	}

	if (fseek(fp, 0, SEEK_END) != 0) {
		fclose(fp);
		return -1;
	}

	file_size = ftell(fp);
	if (file_size <= 0) {
		fclose(fp);
		return -1;
	}

	rewind(fp);
	*out_data = (uint8_t *)malloc((size_t)file_size);
	if (*out_data == NULL) {
		fclose(fp);
		return -1;
	}

	if (fread(*out_data, 1, (size_t)file_size, fp) != (size_t)file_size) {
		free(*out_data);
		*out_data = NULL;
		fclose(fp);
		return -1;
	}

	fclose(fp);
	*out_size = (size_t)file_size;
	return 0;
}

static int dis_pq_blob_data_get(display_pq_blob_setting *setting, display_pq_blob_data *blob)
{
	if (setting == NULL || blob == NULL)
		return -1;

	memset(blob, 0, sizeof(*blob));

	blob->name = setting->name;

	printf("%s(), Color %s!\n", __func__, setting->name);

#if ACTION_PQ_BLOB_USE_FILE
	if (pq_blob_load_file(setting->path, &blob->data, &blob->size) != 0) {
		printf("%s: %s config invalid\n", __func__, setting->path);
		return -1;
	}
	blob->need_free = true;
#else
	if (setting->data == NULL || setting->size == 0) {
		printf("%s: %s array config invalid\n", __func__, setting->name);
		return -1;
	}
	blob->data = (uint8_t *)setting->data;
	blob->size = setting->size;
	blob->need_free = false;
#endif

	return 0;
}

//software PQ correction in lvgl
__attribute__((weak)) void kaf_set_pq_param(const void *pq)
{
	(void)pq;
}

static HSVC::DisMgrApi *g_dis_mgr = nullptr;

typedef struct {
	char mount_point[ACTION_PQ_AUTO_IMPORT_MOUNT_POINT_MAX];
} action_pq_auto_import_param;

static pthread_mutex_t g_pq_auto_import_mutex = PTHREAD_MUTEX_INITIALIZER;
static uint64_t g_pq_auto_import_suppress_until_ms = 0;
static bool g_pq_auto_import_in_progress = false;

static uint64_t action_pq_get_time_ms(void)
{
	struct timespec ts = { 0, 0 };

	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (uint64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

static bool action_pq_auto_import_is_suppressed(void)
{
	return g_pq_auto_import_in_progress ||
		action_pq_get_time_ms() < g_pq_auto_import_suppress_until_ms;
}

static int action_pq_auto_import_path_make(const char *mount_point, char *path, size_t path_size)
{
	if (!mount_point || !mount_point[0] || !path || path_size == 0)
		return -1;

	if (mount_point[0] == '/')
		return snprintf(path, path_size, "%s/%s", mount_point, ACTION_PQ_AUTO_IMPORT_FILE);

	return snprintf(path, path_size, "%s/%s/%s",
		ACTION_PQ_AUTO_IMPORT_ROOT, mount_point, ACTION_PQ_AUTO_IMPORT_FILE);
}

static void *action_pq_auto_import_task(void *arg)
{
	action_pq_auto_import_param *param = (action_pq_auto_import_param *)arg;
	char pq_path[ACTION_PQ_AUTO_IMPORT_PATH_MAX] = {0};
	int len = 0;

	if (!param)
		return NULL;

	len = action_pq_auto_import_path_make(param->mount_point, pq_path, sizeof(pq_path));
	if (len <= 0 || len >= (int)sizeof(pq_path)) {
		free(param);
		return NULL;
	}

	if (access(pq_path, R_OK) != 0) {
		free(param);
		return NULL;
	}

	pthread_mutex_lock(&g_pq_auto_import_mutex);
	if (action_pq_auto_import_is_suppressed()) {
		pthread_mutex_unlock(&g_pq_auto_import_mutex);
		free(param);
		return NULL;
	}
	g_pq_auto_import_suppress_until_ms = action_pq_get_time_ms() + ACTION_PQ_AUTO_IMPORT_SUPPRESS_MS;
	g_pq_auto_import_in_progress = true;
	pthread_mutex_unlock(&g_pq_auto_import_mutex);

	printf("%s: import pq data from %s\n", __func__, pq_path);
	action_import_pq_data(pq_path);

	pthread_mutex_lock(&g_pq_auto_import_mutex);
	g_pq_auto_import_in_progress = false;
	pthread_mutex_unlock(&g_pq_auto_import_mutex);

	free(param);
	return NULL;
}

void action_import_pq_data_from_mount(const char *mount_point)
{
#if COLOR_TEMP_PQ_AUTO_IMPORT_ENABLE
	pthread_t thread;
	action_pq_auto_import_param *param = NULL;

	if (!mount_point || !mount_point[0])
		return;

	pthread_mutex_lock(&g_pq_auto_import_mutex);
	if (action_pq_auto_import_is_suppressed()) {
		pthread_mutex_unlock(&g_pq_auto_import_mutex);
		return;
	}
	pthread_mutex_unlock(&g_pq_auto_import_mutex);

	param = (action_pq_auto_import_param *)malloc(sizeof(*param));
	if (!param)
		return;

	memset(param, 0, sizeof(*param));
	strncpy(param->mount_point, mount_point, sizeof(param->mount_point) - 1);

	if (pthread_create(&thread, NULL, action_pq_auto_import_task, param) != 0) {
		free(param);
		return;
	}

	pthread_detach(thread);
#endif
}

//only for H17 serials, if pq_file is NULL, use pq file in rom fs(pq.bin)
void action_import_pq_data(char *pq_file)
{
	HSVC::DisMgrApi dis_api;
	//Import pq data to driver
	display_pq_blob_data blob;
	display_pq_blob_setting setting = {0,};

	if (pq_file) {
		char pq_name[] = "user_pq";
		setting.name = pq_name;
		setting.path = pq_file;
	} else {
		setting = pq_blob_set[0];
	}
	if (dis_pq_blob_data_get(&setting, &blob) != 0)
		return;

	if (blob.size > UINT32_MAX) {
		if (blob.need_free)
			free(blob.data);
		return;
	}

	dis_api.SetPqBlob(HSVC_DIS_TYPE_HD, blob.data, (uint32)blob.size);
	if (blob.need_free)
		free(blob.data);
}

void action_set_pq_sharpness(int sel)
{
	HSVC::DisMgrApi dis_api;
	if (sel >= 0 && sel < 10) {
		dis_api.SetSharpnessIndex(HSVC_DIS_TYPE_HD, sel);
	}
}

//0: cold; 1: standard; 2: warm
void action_set_pq(int pq_sel)
{
	HSVC::DisMgrApi dis_api;
	if (HSVC_CHIP_ID_HC17XX == actions_get_chip_id()) {
		if(pq_sel >= 0 && pq_sel < 3) {
			//0: standard; 1: warm; 2: cold
			int sel;
			sel = pq_sel == 0 ? 2 : pq_sel == 1 ? 0 : 1;
			dis_api.SetColorTempIndex(HSVC_DIS_TYPE_HD, sel);
		}
	} else {
		display_pq_setting *pq_set = dis_pq_data_get(pq_sel);
		if (NULL == pq_set)
			return;

		//software PQ correction in lvgl
		kaf_set_pq_param(pq_set);
		
		dis_api.SetColorTemp(pq_set, sizeof(display_pq_setting));
	}
}
