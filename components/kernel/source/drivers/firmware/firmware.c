#include <sys/errno.h>
#include <sys/mount.h>
#include <_ansi.h>
#include <stdio.h>
#include <hcuapi/sys-blocking-notify.h>
#include <freertos/FreeRTOS.h>
#include <kernel/lib/fdt_api.h>
#include <linux/firmware.h>
#include <stdlib.h>
#include <string.h>

#define FIRMWAIRE_MOUNT_POINT "/firmware"
#define PARTITION_DTS_PATH "/hcrtos/sfspi/spi_nor_flash/partitions"
#define FW_DBG 0
#if FW_DBG
#define FW_PRINT printf
#else
#define FW_PRINT(...) do{}while(0)
#endif

static int get_mtdblock_devpath(char *devpath, int len, const char *partname)
{
    static u32 part_num = 0;
    u32 i = 1;
    const char *label;
    char property[32];
    int np = fdt_get_node_offset_by_path(PARTITION_DTS_PATH);

    if (np < 0)
        return -1;

    if (part_num == 0) {
        if (fdt_get_property_u_32_index(np, "part-num", 0, &part_num) < 0) {
            return -1;
        }
    }

    for (i = 1; i <= part_num; i++) {
        snprintf(property, sizeof(property), "part%d-label", i);
        if (!fdt_get_property_string_index(np, property, 0, &label) &&
            !strcmp(label, partname)) {
            snprintf(devpath, len, "/dev/mtdblock%d", i);
            FW_PRINT("devpath: %s\n", devpath);
            return i;
        }
    }
    printf("%s:%d firmware partition cannot be found\n", __func__, __LINE__);
    return -1;
}

static u8 *get_firmware(const char *path, uint32_t *sz)
{
    static int m_mount = 0;
    char devpath[64];
    char fw_path[256];
    u8 *data = NULL;
    FILE *file = NULL;
    int ret;

    ret = get_mtdblock_devpath(devpath, sizeof(devpath), "eromfs");
    if (ret >= 0) {
        ret = mount(devpath, FIRMWAIRE_MOUNT_POINT, "romfs", MS_RDONLY, NULL);
        if (ret >= 0) {
            FW_PRINT("mount ok!\n");
            m_mount = 1;
        } else {
            printf("%s:%d mount failed\n", __func__, __LINE__);
            return NULL;
        }
    } else {
        printf("%s:%d get_mtdblock_devpath failed\n", __func__, __LINE__);
        return NULL;
    }

    snprintf(fw_path, sizeof(fw_path), "%s/%s", FIRMWAIRE_MOUNT_POINT, path);
    FW_PRINT("fw_path: %s\n", fw_path);

    file = fopen(fw_path, "rb");
    if (!file) {
        printf("%s:%d error fopen!  %s\n", __func__, __LINE__, path);
        return NULL;
    }

    fseek(file, 0, SEEK_END);
    long size = ftell(file);
    if (size == -1) {
        printf("%s:%d Error getting file size", __func__, __LINE__);
        fclose(file);
        return NULL;
    }

    rewind(file);
    data = malloc(size);
    if (!data) {
        printf("%s:%d not enough memory\n", __func__, __LINE__);
        fclose(file);
        return NULL;
    }

    size_t read_size = fread(data, sizeof(char), size, file);
    if ((long)read_size != size) {
        printf("%s:%d fread failed: read %zu bytes, expected %ld\n", __func__, __LINE__, read_size, size);
        free(data);
        fclose(file);
        return NULL;
    }

    *sz = size;
    fclose(file);
    return data;
}

int request_firmware(const struct firmware **fw, const char *name, struct device *device)
{
    (void)device;
    if (!fw || !name)
        return -1;

    uint32_t size = 0;
    u8 *data = get_firmware(name, &size);
    if (size == 0) {
        printf("%s:%d %s don't exist.\n", __func__, __LINE__, name);
        return -1;
    }

    FW_PRINT("%s: size: %lu\n", __func__, size);
    struct firmware *p = calloc(1, sizeof(struct firmware));
    if (!p) {
        free(data);
        return -1;
    }

    p->size = size;
    p->data = data;
    *fw = p;

    return 0;
}

void release_firmware(const struct firmware *fw)
{
    if (fw) {
        if (fw->data)
            free((void *)fw->data);
        free((void *)fw);
        umount(FIRMWAIRE_MOUNT_POINT);
    }
}
