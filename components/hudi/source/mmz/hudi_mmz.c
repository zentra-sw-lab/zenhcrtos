/**
* @file
* @brief                hudi mmz operation interface
* @par Copyright(c):    Hichip Semiconductor (c) 2024
*/

#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <errno.h>
#include <unistd.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <pthread.h>
#include <hcuapi/mmz.h>
#include <hudi_com.h>
#include <hudi_log.h>
#include <hudi_mmz.h>
#ifndef __HCRTOS__
#include <sys/mman.h>
#endif

static pthread_mutex_t g_hudi_mmz_mutex = PTHREAD_MUTEX_INITIALIZER;
static int mmz_ref = 0;
static int fd = -1;
int hudi_mmz_open(hudi_handle *handle)
{
    if (mmz_ref == 0) {
        fd = open("/dev/mmz", O_RDWR);
        if (fd < 0) {
            return -ENODEV;
        }
    }

    *handle = (hudi_handle)fd;
    mmz_ref++;
    return 0;
}

int hudi_mmz_close(hudi_handle handle)
{
    int ret = -1;

    if (fd == (int)handle) {
        mmz_ref--;
    }

    if (0 == mmz_ref && (int)handle > 0) {
       ret = close((int)handle);
    }

    return ret;
}

mmz_vfb_status_t hudi_mmz_vfb_create(hudi_handle handle, const struct mmz_vfb_req *req, hudi_mmz_vfb_t **vfb)
{
    int fd = (int)handle;
    struct mmz_vfb_create arg = { 0 };
    mmz_vfb_status_t rc;

    if (vfb == NULL)
        return MMZ_VFB_BAD_PARAM;

    arg.req = *req;
    rc = (mmz_vfb_status_t)ioctl(fd, MMZ_VFB_CREATE, (unsigned long)&arg);
    *vfb = (hudi_mmz_vfb_t *)arg.vfb;

    return rc;
}

mmz_vfb_status_t hudi_mmz_vfb_ref(hudi_handle handle, hudi_mmz_vfb_t *vfb)
{
    int fd = (int)handle;
    return (mmz_vfb_status_t)ioctl(fd, MMZ_VFB_REF, (unsigned long)vfb);
}

mmz_vfb_status_t hudi_mmz_vfb_unref(hudi_handle handle, hudi_mmz_vfb_t **vfb)
{
    int fd = (int)handle;
    mmz_vfb_status_t rc;

    if (vfb == NULL)
        return MMZ_VFB_OK;

    rc = (mmz_vfb_status_t)ioctl(fd, MMZ_VFB_UNREF, (unsigned long)*vfb);
    *vfb = 0;

    return rc;
}

mmz_vfb_status_t hudi_mmz_vfb_mmap(hudi_handle handle, hudi_mmz_vfb_t *vfb, int plane, uint8_t **ptr, int *stride_in_byte)
{
    int fd = (int)handle;
    struct mmz_vfb_mmap arg = { 0 };
    mmz_vfb_status_t rc;

    arg.vfb = (uint32_t)vfb;
    arg.plane = plane;

    pthread_mutex_lock(&g_hudi_mmz_mutex);

    rc = (mmz_vfb_status_t)ioctl(fd, MMZ_VFB_MMAP, (unsigned long)&arg);

    if (rc == MMZ_VFB_OK) {
#ifdef __HCRTOS__
        *ptr = (uint8_t *)arg.ptr;
        *stride_in_byte = arg.stride_in_bytes;
#else
        void *paddr = mmap(NULL, arg.size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
        if (paddr == MAP_FAILED) {
            hudi_log(HUDI_LL_ERROR, "Bug: mmap failed for mmz memory!\n");
            rc = -1;
        } else {
            *ptr = paddr;
            *stride_in_byte = arg.stride_in_bytes;
        }
#endif
    }

    pthread_mutex_unlock(&g_hudi_mmz_mutex);

    return rc;
}

mmz_vfb_status_t hudi_mmz_vfb_munmap(hudi_handle handle, hudi_mmz_vfb_t *vfb, int plane, uint8_t *ptr)
{
    int fd = (int)handle;
    struct mmz_vfb_munmap arg = { 0 };
    mmz_vfb_status_t rc;

    arg.vfb = (uint32_t)vfb;
    arg.plane = plane;

    rc = (mmz_vfb_status_t)ioctl(fd, MMZ_VFB_MUNMAP, (unsigned long)&arg);
#ifndef __HCRTOS__
    munmap(ptr, arg.size);
#endif

    return rc;
}

mmz_vfb_status_t hudi_mmz_vfb_info(hudi_handle handle, hudi_mmz_vfb_t *vfb, struct mmz_vfb_info *info)
{
    int fd = (int)handle;
    mmz_vfb_status_t rc;

    info->vfb = (uint32_t)vfb;

    rc = (mmz_vfb_status_t)ioctl(fd, MMZ_VFB_INFO, (unsigned long)info);

    return rc;
}

mmz_vfb_status_t hudi_mmz_vfb_set_info(hudi_handle handle, hudi_mmz_vfb_t *vfb, struct mmz_vfb_info *info)
{
    int fd = (int)handle;
    mmz_vfb_status_t rc;

    info->vfb = (uint32_t)vfb;

    rc = (mmz_vfb_status_t)ioctl(fd, MMZ_VFB_SET_INFO, (unsigned long)info);

    return rc;
}

mmz_vbp_status_t hudi_mmz_vbp_create(hudi_handle handle, const struct mmz_vfb_req *req, int nframes, hudi_mmz_vbp_t **pool)
{
    int fd = (int)handle;
    struct mmz_vbp_create arg = { 0 };
    mmz_vbp_status_t rc;

    arg.req = *req;
    arg.nframes = nframes;

    rc = (mmz_vbp_status_t)ioctl(fd, MMZ_VBP_CREATE, (unsigned long)&arg);
    if (rc == MMZ_VBP_OK)
        *pool = (hudi_mmz_vbp_t *)arg.vbp;
    else
        *pool = NULL;

    return rc;
}

mmz_vfb_status_t hudi_mmz_vfb_read(hudi_handle handle, hudi_mmz_vfb_t *vfb, void *buf_y, void *buf_c)
{
    struct mmz_vfb_ycbuf arg = { 0 };
    mmz_vfb_status_t rc;
    int fd = (int)handle;

    if (vfb == NULL)
        return MMZ_VFB_BAD_PARAM;

    if (buf_y == NULL && buf_c == NULL)
        return MMZ_VFB_BAD_PARAM;

    arg.vfb = (uint32_t)vfb;
    arg.ybuf = (uint32_t)buf_y;
    arg.cbuf = (uint32_t)buf_c;
    rc = (mmz_vfb_status_t)ioctl(fd, MMZ_VFB_READ, (unsigned long)&arg);

    return rc;
}

mmz_vbp_status_t hudi_mmz_vbp_free(hudi_handle handle, hudi_mmz_vbp_t *pool)
{
    int fd = (int)handle;
    mmz_vbp_status_t rc;

    rc = (mmz_vbp_status_t)ioctl(fd, MMZ_VBP_FREE, (unsigned long)pool);

    return rc;
}

mmz_vbp_status_t hudi_mmz_vbp_get_buf(hudi_handle handle, hudi_mmz_vbp_t *pool, int timeout_ms, hudi_mmz_vfb_t **vfb)
{
    int fd = (int)handle;
    mmz_vbp_status_t rc;
    struct mmz_vbp_get_buf arg = { 0 };

    arg.vbp = (uint32_t)pool;
    arg.timeout_ms = timeout_ms;

    rc = (mmz_vbp_status_t)ioctl(fd, MMZ_VBP_GET_BUF, (unsigned long)&arg);
    if (rc == MMZ_VBP_OK) {
        *vfb = (hudi_mmz_vfb_t *)arg.vfb;
    }

    return rc;
}

mmz_vbp_status_t hudi_mmz_vbp_avail_bufs(hudi_handle handle, hudi_mmz_vbp_t *pool, int *avail)
{
    int fd = (int)handle;
    struct mmz_vbp_avail_buf arg = { 0 };
    mmz_vbp_status_t rc;

    if (pool == NULL || avail == NULL)
        return MMZ_VBP_BAD_PARAM;

    arg.vbp = (uint32_t)pool;
    rc = (mmz_vbp_status_t)ioctl(fd, MMZ_VBP_AVAIL_BUF, (unsigned long)&arg);
    if (rc == MMZ_VBP_OK)
        *avail = arg.avail;

    return rc;
}

mmz_vbq_status_t hudi_mmz_vbq_create(hudi_handle handle, hudi_mmz_vbq_t **queue)
{
    int fd = (int)handle;
    uint32_t vbq = 0;
    mmz_vbq_status_t rc;

    rc = (mmz_vbq_status_t)ioctl(fd, MMZ_VBQ_CREATE, (unsigned long)&vbq);
    if (rc == MMZ_VBQ_OK) {
        *queue = (hudi_mmz_vbq_t *)vbq;
    }

    return rc;
}

mmz_vbq_status_t hudi_mmz_vbq_delete(hudi_handle handle, hudi_mmz_vbq_t *queue)
{
    int fd = (int)handle;
    mmz_vbq_status_t rc;

    rc = (mmz_vbq_status_t)ioctl(fd, MMZ_VBQ_DELETE, (unsigned long)queue);

    return rc;
}

mmz_vbq_status_t hudi_mmz_vbq_deque(hudi_handle handle, hudi_mmz_vbq_t *queue, int timeout_ms, hudi_mmz_vfb_t **vfb)
{
    int fd = (int)handle;
    struct mmz_vbq_queue arg = { 0 };
    mmz_vbq_status_t rc;

    arg.vbq = (uint32_t)queue;
    arg.timeout_ms = timeout_ms;
    rc = (mmz_vbq_status_t)ioctl(fd, MMZ_VBQ_DEQUEUE, (unsigned long)&arg);
    if (rc == MMZ_VBP_OK && arg.vfb) {
        *vfb = (hudi_mmz_vfb_t *)arg.vfb;
        return rc;
    } else {
        return MMZ_VFB_NO_BUF_MEM;
    }
}

mmz_vbq_status_t hudi_mmz_vbq_deque_nonblocking(hudi_handle handle, hudi_mmz_vbq_t *queue, hudi_mmz_vfb_t **vfb)
{
    return hudi_mmz_vbq_deque(handle, queue, 0, vfb);
}

mmz_vbq_status_t hudi_mmz_vbq_enque_nonblocking(hudi_handle handle, hudi_mmz_vbq_t *queue, hudi_mmz_vfb_t *vfb)
{
    int fd = (int)handle;
    struct mmz_vbq_queue arg = { 0 };
    mmz_vbq_status_t rc;

    arg.vbq = (uint32_t)queue;
    arg.vfb = (uint32_t)vfb;
    rc = (mmz_vbq_status_t)ioctl(fd, MMZ_VBQ_ENQUEUE, (unsigned long)&arg);

    return rc;
}

int hudi_mmz_total(hudi_handle handle, int id, size_t *total)
{
    int fd = (int)handle;
    struct mmz_blk arg = { 0 };
    int rc;

    arg.id = id;
    rc = ioctl(fd, MMZ_TOTAL, &arg);
    if (rc == 0) {
        *total = (size_t)arg.size;
    }

    return rc;
}

int hudi_mmz_memalign(hudi_handle handle, int id, size_t alignment, size_t size, void **ptr)
{
    int fd = (int)handle;
    struct mmz_blk arg = { 0 };
    int rc;

    arg.id = id;
    arg.alignment = alignment;
    arg.size = size;

    pthread_mutex_lock(&g_hudi_mmz_mutex);

    rc = ioctl(fd, MMZ_MEMALIGN, &arg);
    if (rc == 0) {
#ifdef __HCRTOS__
        *ptr = (void *)arg.addr;
#else
        void *paddr = mmap(NULL, arg.size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
        if (paddr == MAP_FAILED) {
            hudi_log(HUDI_LL_ERROR, "Bug: mmap failed for mmz memory!\n");
            ioctl(fd, MMZ_FREE, &arg);
            rc = -1;
        } else {
            *ptr = paddr;
        }
#endif
    }

    pthread_mutex_unlock(&g_hudi_mmz_mutex);

    return rc;
}

int hudi_mmz_free(hudi_handle handle, int id, void *ptr)
{
    int fd = (int)handle;
    struct mmz_blk arg = { 0 };
    int rc;

    arg.id = id;
    arg.addr = (uint32_t)ptr;

    rc = ioctl(fd, MMZ_FREE, &arg);
    if (rc == 0) {
#ifndef __HCRTOS__
        munmap(ptr, arg.size);
#endif
    } else {
            hudi_log(HUDI_LL_ERROR, "free mmz failed!\n");
    }

    return rc;
}
