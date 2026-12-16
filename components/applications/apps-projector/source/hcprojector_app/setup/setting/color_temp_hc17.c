#include "app_config.h"

#ifdef APP_SOC_HC17XX

#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <pthread.h>
#include <time.h>
#include <unistd.h>

#include <hcuapi/dis.h>

#include "factory_setting.h"

#ifndef COLOR_TEMP_PQ_BLOB_USE_FILE
#define COLOR_TEMP_PQ_BLOB_USE_FILE 1
#endif

#define COLOR_TEMP_PQ_BLOB_DIR "/hcdemo_files/"

#ifndef COLOR_TEMP_PQ_AUTO_IMPORT_ENABLE
#define COLOR_TEMP_PQ_AUTO_IMPORT_ENABLE 1
#endif

#define COLOR_TEMP_PQ_AUTO_IMPORT_ROOT "/media"
#define COLOR_TEMP_PQ_AUTO_IMPORT_FILE "pq.bin"
#define COLOR_TEMP_PQ_AUTO_IMPORT_SUPPRESS_MS 1000
#define COLOR_TEMP_PQ_AUTO_IMPORT_PATH_MAX 128
#define COLOR_TEMP_PQ_AUTO_IMPORT_MOUNT_MAX 64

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
    const char *name;
    const char *path;
    const uint8_t *data;
    size_t size;
} color_temp_pq_blob_setting_t;

typedef struct {
    const char *name;
    uint8_t *data;
    size_t size;
    int need_free;
} color_temp_pq_blob_data_t;

typedef struct {
    char mount_path[COLOR_TEMP_PQ_AUTO_IMPORT_MOUNT_MAX];
} color_temp_pq_auto_import_param_t;

static const color_temp_pq_blob_setting_t pq_blob_set[] = {
	{ "pq_data", COLOR_TEMP_PQ_BLOB_DIR "pq.bin", PQ_COLD_BLOB_DATA, PQ_COLD_BLOB_SIZE },
};

static int color_temp_pq_blob_load_file(const char *path, uint8_t **out_data, size_t *out_size)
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

static pthread_mutex_t g_color_temp_pq_auto_import_mutex = PTHREAD_MUTEX_INITIALIZER;
static uint64_t g_color_temp_pq_auto_import_suppress_until_ms = 0;
static int g_color_temp_pq_auto_import_in_progress = 0;

static uint64_t color_temp_pq_get_time_ms(void)
{
    struct timespec ts = { 0, 0 };

    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

static int color_temp_pq_auto_import_is_suppressed(void)
{
    return g_color_temp_pq_auto_import_in_progress ||
        color_temp_pq_get_time_ms() < g_color_temp_pq_auto_import_suppress_until_ms;
}

static int color_temp_pq_auto_import_path_make(const char *mount_path, char *path, size_t path_size)
{
    if (mount_path == NULL || mount_path[0] == '\0' || path == NULL || path_size == 0)
        return -1;

    if (mount_path[0] == '/')
        return snprintf(path, path_size, "%s/%s", mount_path, COLOR_TEMP_PQ_AUTO_IMPORT_FILE);

    return snprintf(path, path_size, "%s/%s/%s",
        COLOR_TEMP_PQ_AUTO_IMPORT_ROOT, mount_path, COLOR_TEMP_PQ_AUTO_IMPORT_FILE);
}

static int color_temp_pq_blob_data_get(const char *pq_file, color_temp_pq_blob_data_t *blob)
{
    const color_temp_pq_blob_setting_t *setting = NULL;

    if (blob == NULL)
        return -1;

    memset(blob, 0, sizeof(*blob));

    if (pq_file) {
        blob->name = "user_pq";
    } else {
        setting = &pq_blob_set[0];
        blob->name = setting->name;
        pq_file = setting->path;
    }

#if COLOR_TEMP_PQ_BLOB_USE_FILE
    if (color_temp_pq_blob_load_file(pq_file, &blob->data, &blob->size) != 0) {
        printf("%s: %s config invalid\n", __func__, pq_file);
        return -1;
    }
    blob->need_free = 1;
#else
    if (setting == NULL) {
        printf("%s: user pq file unsupported when COLOR_TEMP_PQ_BLOB_USE_FILE=0\n", __func__);
        return -1;
    }

    if (setting->data == NULL || setting->size == 0) {
        printf("%s: %s array config invalid\n", __func__, setting->name);
        return -1;
    }
    blob->data = (uint8_t *)setting->data;
    blob->size = setting->size;
    blob->need_free = 0;
#endif

    return 0;
}

static int color_temp_pq_blob_abort(int fd, enum DIS_TYPE distype)
{
    struct dis_pq_blob_xfer xfer = { 0 };

    xfer.distype = distype;
    xfer.cmd = DIS_PQ_BLOB_CMD_ABORT;

    return ioctl(fd, DIS_SET_PQ_BLOB, &xfer);
}

static int color_temp_pq_blob_send(int fd, enum DIS_TYPE distype,
                                   const uint8_t *data, size_t size)
{
    struct dis_pq_blob_xfer xfer = { 0 };
    uint32_t offset = 0;
    int ret = 0;

    if (data == NULL || size == 0 || size > UINT32_MAX)
        return -1;

    xfer.distype = distype;
    xfer.cmd = DIS_PQ_BLOB_CMD_BEGIN;
    xfer.total_size = (uint32_t)size;
    ret = ioctl(fd, DIS_SET_PQ_BLOB, &xfer);
    if (ret != 0)
        return ret;

    while (offset < size) {
        uint32_t chunk = (uint32_t)size - offset;

        if (chunk > DIS_PQ_BLOB_DATA_MAX)
            chunk = DIS_PQ_BLOB_DATA_MAX;

        memset(&xfer, 0, sizeof(xfer));
        xfer.distype = distype;
        xfer.cmd = DIS_PQ_BLOB_CMD_WRITE;
        xfer.offset = offset;
        xfer.size = chunk;
        memcpy(xfer.data, data + offset, chunk);

        ret = ioctl(fd, DIS_SET_PQ_BLOB, &xfer);
        if (ret != 0) {
            color_temp_pq_blob_abort(fd, distype);
            return ret;
        }

        offset += chunk;
    }

    memset(&xfer, 0, sizeof(xfer));
    xfer.distype = distype;
    xfer.cmd = DIS_PQ_BLOB_CMD_FINISH;
    ret = ioctl(fd, DIS_SET_PQ_BLOB, &xfer);
    if (ret != 0)
        color_temp_pq_blob_abort(fd, distype);

    return ret;
}

int color_temp_import_pq_data_from_file(const char *pq_file)
{
    color_temp_pq_blob_data_t blob;
    int fd = -1;
    int ret = -1;

    if (color_temp_pq_blob_data_get(pq_file, &blob) != 0)
        return -1;

    fd = open("/dev/dis", O_WRONLY);
    if (fd < 0) {
        printf("%s: open /dev/dis failed: %s\n", __func__, strerror(errno));
        ret = -1;
        goto out;
    }

    ret = color_temp_pq_blob_send(fd, DIS_TYPE_HD, blob.data, blob.size);
    if (ret == 0)
        printf("%s: %s pq blob applied ok, size=%zu\n", __func__, blob.name, blob.size);

out:
    if (fd >= 0)
        close(fd);
    if (blob.need_free)
        free(blob.data);

    return ret;
}

int color_temp_import_pq_data(void)
{
    return color_temp_import_pq_data_from_file(NULL);
}

static void *color_temp_pq_auto_import_task(void *arg)
{
    color_temp_pq_auto_import_param_t *param = (color_temp_pq_auto_import_param_t *)arg;
    char pq_path[COLOR_TEMP_PQ_AUTO_IMPORT_PATH_MAX] = {0};
    int len = 0;

    if (param == NULL)
        return NULL;

    len = color_temp_pq_auto_import_path_make(param->mount_path, pq_path, sizeof(pq_path));
    if (len <= 0 || len >= (int)sizeof(pq_path)) {
        free(param);
        return NULL;
    }

    if (access(pq_path, R_OK) != 0) {
        free(param);
        return NULL;
    }

    pthread_mutex_lock(&g_color_temp_pq_auto_import_mutex);
    if (color_temp_pq_auto_import_is_suppressed()) {
        pthread_mutex_unlock(&g_color_temp_pq_auto_import_mutex);
        free(param);
        return NULL;
    }
    g_color_temp_pq_auto_import_suppress_until_ms =
        color_temp_pq_get_time_ms() + COLOR_TEMP_PQ_AUTO_IMPORT_SUPPRESS_MS;
    g_color_temp_pq_auto_import_in_progress = 1;
    pthread_mutex_unlock(&g_color_temp_pq_auto_import_mutex);

    printf("%s: import pq data from %s\n", __func__, pq_path);
    color_temp_import_pq_data_from_file(pq_path);

    pthread_mutex_lock(&g_color_temp_pq_auto_import_mutex);
    g_color_temp_pq_auto_import_in_progress = 0;
    pthread_mutex_unlock(&g_color_temp_pq_auto_import_mutex);

    free(param);
    return NULL;
}

int color_temp_auto_import_pq_data_from_mount(const char *mount_path)
{
#if COLOR_TEMP_PQ_AUTO_IMPORT_ENABLE
    pthread_t thread;
    color_temp_pq_auto_import_param_t *param = NULL;

    if (mount_path == NULL || mount_path[0] == '\0')
        return -1;

    pthread_mutex_lock(&g_color_temp_pq_auto_import_mutex);
    if (color_temp_pq_auto_import_is_suppressed()) {
        pthread_mutex_unlock(&g_color_temp_pq_auto_import_mutex);
        return 0;
    }
    pthread_mutex_unlock(&g_color_temp_pq_auto_import_mutex);

    param = (color_temp_pq_auto_import_param_t *)malloc(sizeof(*param));
    if (param == NULL)
        return -1;

    memset(param, 0, sizeof(*param));
    strncpy(param->mount_path, mount_path, sizeof(param->mount_path) - 1);

    if (pthread_create(&thread, NULL, color_temp_pq_auto_import_task, param) != 0) {
        free(param);
        return -1;
    }

    pthread_detach(thread);
#endif
    return 0;
}

int sharpness_get_count(void)
{
    int fd = -1;
    int ret = -1;
    dis_pq_sharpness_count_t sharpness_count = { 0 };

    fd = open("/dev/dis", O_RDWR);
    if (fd < 0) {
        printf("%s: open /dev/dis failed: %s\n", __func__, strerror(errno));
        return -1;
    }

    sharpness_count.distype = DIS_TYPE_HD;
    ret = ioctl(fd, DIS_GET_SHARPNESS_COUNT, &sharpness_count);
    close(fd);
    if (ret != 0 || sharpness_count.count == 0)
        return -1;

    return (int)sharpness_count.count;
}

int sharpness_clamp_value(int sharpness)
{
    int count = sharpness_get_count();

    if (count <= 0)
        return sharpness;

    if (sharpness < 0)
        return 0;
    if (sharpness >= count)
        return count - 1;

    return sharpness;
}

int sharpness_apply_backend(int sharpness)
{
    int fd = -1;
    int ret = -1;

    do {
        fd = open("/dev/dis", O_WRONLY);
        if (fd < 0) {
            printf("%s: open /dev/dis failed: %s\n", __func__, strerror(errno));
            ret = -1;
            break;
        }

        dis_pq_sharpness_index_t sharpness_index;
        sharpness_index.distype = DIS_TYPE_HD;
        sharpness_index.index = (uint32_t)sharpness;
        ret = ioctl(fd, DIS_SET_SHARPNESS_INDEX, &sharpness_index);
	printf("%s(), sharpness_index=%d %s\n", __func__, sharpness, ret ? "fail" : "OK");
    } while(0);

    if (fd >= 0)
        close(fd);
    return ret;
}

//0: cold; 1: standard; 2: warm
int color_temp_apply_backend(int mode)
{
    int fd = -1;
    int ret = -1;

    do {
        fd = open("/dev/dis", O_WRONLY);
        if (fd < 0) {
            printf("%s: open /dev/dis failed: %s\n", __func__, strerror(errno));
            ret = -1;
            break;
        }

        dis_pq_color_temp_index_t color_temp_index;
        color_temp_index.distype = DIS_TYPE_HD;
        uint32_t sel = mode == 0 ? 2 : mode == 1 ? 0 : 1;
        color_temp_index.index = sel;
        //0: standard; 1: warm; 2: cold
        ret = ioctl(fd, DIS_SET_DISP_COLOR_TEMP_INDEX, &color_temp_index);
printf("%s(), line:%d. color temp:%d, ret:%d\n", __func__, __LINE__, sel, ret);
    } while(0);

    if (fd >= 0)
        close(fd);


    return ret;
}

#endif //end of #ifdef APP_SOC_HC17XX
