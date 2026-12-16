#include "hsvc_av_photo_mmz.h"

#ifdef __linux__

#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdint.h>
#include <string.h>
#include <sys/cachectl.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>

#include <hcuapi/mmz.h>

#define HSVC_PHOTO_MMZ_MAP_MAX 64

struct HsvcPhotoMmzMap {
    void *virt;
    uint32_t phys;
    size_t size;
    int id;
};

static int g_photoMmzFd = -1;
static pthread_mutex_t g_photoMmzLock = PTHREAD_MUTEX_INITIALIZER;
static struct HsvcPhotoMmzMap g_photoMmzMaps[HSVC_PHOTO_MMZ_MAP_MAX];

static int photo_mmz_ensure_open(void)
{
    if (g_photoMmzFd >= 0) {
        return 0;
    }
    g_photoMmzFd = open("/dev/mmz", O_RDWR);
    return g_photoMmzFd < 0 ? -1 : 0;
}

static struct HsvcPhotoMmzMap *photo_mmz_find(const void *ptr)
{
    const uint8_t *addr = (const uint8_t *)ptr;
    for (int i = 0; i < HSVC_PHOTO_MMZ_MAP_MAX; ++i) {
        struct HsvcPhotoMmzMap *map = &g_photoMmzMaps[i];
        const uint8_t *base = (const uint8_t *)map->virt;
        if (map->virt && addr >= base && addr < base + map->size) {
            return map;
        }
    }
    return NULL;
}

static struct HsvcPhotoMmzMap *photo_mmz_slot(void)
{
    for (int i = 0; i < HSVC_PHOTO_MMZ_MAP_MAX; ++i) {
        if (!g_photoMmzMaps[i].virt) {
            return &g_photoMmzMaps[i];
        }
    }
    return NULL;
}

void *mmz_memalign(int id, size_t alignment, size_t size)
{
    struct mmz_blk arg = {0};
    struct HsvcPhotoMmzMap *slot;
    void *virt;

    if (size == 0) {
        return NULL;
    }

    pthread_mutex_lock(&g_photoMmzLock);
    if (photo_mmz_ensure_open() < 0) {
        pthread_mutex_unlock(&g_photoMmzLock);
        return NULL;
    }

    slot = photo_mmz_slot();
    if (!slot) {
        pthread_mutex_unlock(&g_photoMmzLock);
        return NULL;
    }

    arg.id = id;
    arg.alignment = alignment ? alignment : 32;
    arg.size = (int)size;
    if (ioctl(g_photoMmzFd, MMZ_MEMALIGN, &arg) != 0 || arg.addr == 0 || arg.size <= 0) {
        pthread_mutex_unlock(&g_photoMmzLock);
        return NULL;
    }

    virt = mmap(NULL, (size_t)arg.size, PROT_READ | PROT_WRITE, MAP_SHARED, g_photoMmzFd, 0);
    if (virt == MAP_FAILED) {
        ioctl(g_photoMmzFd, MMZ_FREE, &arg);
        pthread_mutex_unlock(&g_photoMmzLock);
        return NULL;
    }

    slot->virt = virt;
    slot->phys = arg.addr & 0x1fffffffU;
    slot->size = (size_t)arg.size;
    slot->id = id;
    pthread_mutex_unlock(&g_photoMmzLock);
    return virt;
}

void mmz_free(int id, void *ptr)
{
    struct mmz_blk arg = {0};
    struct HsvcPhotoMmzMap *slot;
    size_t size = 0;

    if (!ptr) {
        return;
    }

    pthread_mutex_lock(&g_photoMmzLock);
    slot = photo_mmz_find(ptr);
    if (slot && slot->virt == ptr) {
        size = slot->size;
        id = slot->id;
    }
    arg.id = id;
    arg.addr = (uint32_t)(uintptr_t)ptr;
    if (g_photoMmzFd >= 0) {
        if (ioctl(g_photoMmzFd, MMZ_FREE, &arg) == 0 && arg.size > 0) {
            size = (size_t)arg.size;
        }
    }
    if (slot && slot->virt == ptr) {
        memset(slot, 0, sizeof(*slot));
    }
    pthread_mutex_unlock(&g_photoMmzLock);

    if (size > 0) {
        munmap(ptr, size);
    }
}

unsigned long hsvc_mmz_virt_to_phys(const void *ptr)
{
    unsigned long phys = 0;

    if (!ptr) {
        return 0;
    }

    pthread_mutex_lock(&g_photoMmzLock);
    struct HsvcPhotoMmzMap *slot = photo_mmz_find(ptr);
    if (slot) {
        phys = (unsigned long)slot->phys + (unsigned long)((const uint8_t *)ptr - (const uint8_t *)slot->virt);
    }
    pthread_mutex_unlock(&g_photoMmzLock);

    if (phys == 0) {
        /* Not allocated through this adapter (e.g. a decoder output frame
         * mapped through another /dev/mmz fd): let the kernel walk this
         * process' mmz mappings. */
        struct mmz_v2p v2p = {0};
        v2p.virt = (uint32_t)(uintptr_t)ptr;
        if (photo_mmz_ensure_open() == 0 &&
            ioctl(g_photoMmzFd, MMZ_VIRT_TO_PHYS, &v2p) == 0) {
            phys = v2p.phys;
        }
    }
    return phys;
}

void hsvc_mmz_cache_clean(const void *ptr, size_t size)
{
    if (!ptr || size == 0 || size > (size_t)0x7fffffff) {
        return;
    }
    cacheflush((void *)ptr, (int)size, DCACHE);
}

#endif
