#ifdef __linux__
#include <fcntl.h>
#include <linux/fb.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#include <upgrade_inner.h>

#define UPGRADE_APP_TEMP_OTA_BIN "/tmp/hcfota.bin"

typedef struct{
    int fd;
    void *buff;
    unsigned long size;
}HsvcUpgradeMmap;

static HsvcUpgradeMmap g_upgrade_mmap = 
{
    .fd = -1,
};

void *UpgradeBufferAlloc(unsigned long size)
{
    int fd = -1;

    fd = open(UPGRADE_APP_TEMP_OTA_BIN, O_RDWR | O_CREAT | O_TRUNC, 0644);    
    if (fd < 0) {
        printf("%s(), line:%d. open %s fail!\n", __func__, __LINE__, UPGRADE_APP_TEMP_OTA_BIN);
        return NULL;
    }

    if (ftruncate(fd, size) < 0) { // set the create file size
        printf("%s(), line:%d. ftruncate %s fail!\n", __func__, __LINE__, UPGRADE_APP_TEMP_OTA_BIN);
        close(fd);
        return NULL;
    }

    struct stat statBuf;
    if (fstat(fd, &statBuf) == -1) {
        printf("%s(), line:%d. fstat %s fail!\n", __func__, __LINE__, UPGRADE_APP_TEMP_OTA_BIN);
        close(fd);
        return NULL;
    }

    void *mappedArea = mmap(NULL, statBuf.st_size, PROT_WRITE, MAP_SHARED, fd, 0);
    if (mappedArea == MAP_FAILED) {
        printf("%s(), line:%d. mmap fail!\n", __func__, __LINE__);
        close(fd);
        return NULL;
    }

    g_upgrade_mmap.fd = fd;
    g_upgrade_mmap.buff = mappedArea;
    g_upgrade_mmap.size = statBuf.st_size;

    return mappedArea;
}

void UpgradeBufferSync(void)
{
    if (g_upgrade_mmap.fd < 0 || !g_upgrade_mmap.buff)
        return;

    if (g_upgrade_mmap.buff && msync(g_upgrade_mmap.buff, g_upgrade_mmap.size, MS_SYNC) == -1) {
        printf("%s(), line:%d. msync fail!\n", __func__, __LINE__);
        return;
    }

    if (munmap(g_upgrade_mmap.buff, g_upgrade_mmap.size) == -1) {
        printf("%s(), line:%d. munmap fail!\n", __func__, __LINE__);
        return;
    }

    close(g_upgrade_mmap.fd);
    g_upgrade_mmap.fd = -1;
    g_upgrade_mmap.buff = NULL;
}

void UpgradeBufferFree(void *ptr)
{
    (void)ptr;

    UpgradeBufferSync();
    remove(UPGRADE_APP_TEMP_OTA_BIN);
}
#endif