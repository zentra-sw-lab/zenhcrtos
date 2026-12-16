#ifndef _HCUAPI_MMZ_H_
#define _HCUAPI_MMZ_H_

#include <hcuapi/iocbase.h>

#define MMZ_NR_POOL_MMZ		(10)
#define MMZ_NR_POOL		(MMZ_NR_POOL_MMZ + 1)
#define MMZ_ID_SYSMEM		(MMZ_NR_POOL - 1)

typedef enum {
	MMZ_VFB_OK,
	MMZ_VFB_BAD_PARAM, // bad parameter in mmz_vfb_req
	MMZ_VFB_NO_BUF_MEM, // failed to allocate video frame buffer
	MMZ_VFB_NO_MEM, // failed to allocate VideoFrameBuf object
	MMZ_VFB_MAP_ERR, // failed to map buffer to address space
} mmz_vfb_status_t;

typedef enum {
	MMZ_VBP_OK,
	MMZ_VBP_BAD_PARAM, // same as VFB_BAD_PARAM
	MMZ_VBP_OUT_OF_MEMORY, // same as VFB_NO_BUF_MEM or VFB_NO_MEM
	MMZ_VBP_OUT_OF_FRAMEBUF, // MMZ_VFB_GET_PTR fail
} mmz_vbp_status_t;

typedef enum {
	MMZ_VBQ_OK,
	MMZ_VBQ_NO_MEM,
	MMZ_VBQ_QUEUE_EMPTY,
} mmz_vbq_status_t;

struct mmz_blk {
	int id;			//<! mmz ID to request memory
	size_t alignment;	//<! alignment of memory to request
	int size;		//<! Size of memory to request
	uint32_t addr;		//<! Address to return or address to free
};

struct mmz_vfb_req {
	int id;
	int pix_fmt;
	int width;
	int height;
	int alignment;
	uint32_t flags;
};

struct mmz_vfb_info {
	uint32_t vfb;
	int pix_fmt;
	int width;
	int height;
	int size_y;
	int size_c;
	uint32_t flags;
	int64_t pts_ms;
};

struct mmz_vfb_create {
	struct mmz_vfb_req req;
	uint32_t vfb;
};

struct mmz_vfb_mmap {
	uint32_t vfb;
	int plane;
	unsigned long ptr;
	int size;
	int stride_in_bytes;
};

struct mmz_vfb_munmap {
	uint32_t vfb;
	int plane;
	int size;
};

struct mmz_vbp_create {
	struct mmz_vfb_req req;
	int nframes;
	uint32_t vbp;
};

struct mmz_vbp_get_buf {
	uint32_t vbp;
	int timeout_ms;
	uint32_t vfb;
};

struct mmz_vbp_avail_buf {
	uint32_t vbp;
	int avail;
};

struct mmz_vbq_queue {
	uint32_t vbq;
	uint32_t vfb;
	int timeout_ms;
};

struct mmz_vfb_ycbuf {
	uint32_t vfb;
	uint32_t ybuf;
	uint32_t cbuf;
};

#define MMZ_TOTAL		_IOWR(MMZ_IOCBASE,  0, struct mmz_blk)
#define MMZ_MEMALIGN		_IOWR(MMZ_IOCBASE,  1, struct mmz_blk)
#define MMZ_FREE		_IOWR(MMZ_IOCBASE,  2, struct mmz_blk)
#define MMZ_FLUSH_CACHE		_IOWR(MMZ_IOCBASE,  3, struct mmz_blk)

#define MMZ_VFB_CREATE		_IOWR(MMZ_IOCBASE,  4, struct mmz_vfb_create)
#define MMZ_VFB_REF		_IO  (MMZ_IOCBASE,  5) //<! param: vfb handle
#define MMZ_VFB_UNREF		_IO  (MMZ_IOCBASE,  6) //<! param: vfb handle
#define MMZ_VFB_MMAP		_IOWR(MMZ_IOCBASE,  7, struct mmz_vfb_mmap)
#define MMZ_VFB_MUNMAP		_IOWR(MMZ_IOCBASE,  8, struct mmz_vfb_munmap)
#define MMZ_VFB_INFO		_IOWR(MMZ_IOCBASE,  9, struct mmz_vfb_info)
#define MMZ_VFB_SET_INFO	_IOW (MMZ_IOCBASE,  10, struct mmz_vfb_info)

#define MMZ_VBP_CREATE		_IOWR(MMZ_IOCBASE,  11, struct mmz_vbp_create)
#define MMZ_VBP_FREE		_IO  (MMZ_IOCBASE,  12) //<! param: vbp handle
#define MMZ_VBP_GET_BUF		_IOWR(MMZ_IOCBASE,  13, struct mmz_vbp_get_buf)
#define MMZ_VBP_AVAIL_BUF	_IOWR(MMZ_IOCBASE,  19, struct mmz_vbp_avail_buf)

#define MMZ_VBQ_CREATE		_IOWR(MMZ_IOCBASE,  14, uint32_t) //<! out: vbq handle
#define MMZ_VBQ_DELETE		_IO  (MMZ_IOCBASE,  15) //<! param: vbq handle
#define MMZ_VBQ_ENQUEUE		_IOWR(MMZ_IOCBASE,  16, struct mmz_vbq_queue)
#define MMZ_VBQ_DEQUEUE		_IOWR(MMZ_IOCBASE,  17, struct mmz_vbq_queue)
#define MMZ_VFB_READ		_IOWR(MMZ_IOCBASE,  18, struct mmz_vfb_ycbuf)

size_t system_mem_total(void);
size_t system_mem_free(void);
size_t mem_total(void);
size_t mmz_total(int id);
void mmz_free(int id, void *ptr);
void *mmz_memalign(int id, size_t alignment, size_t size);

#ifdef __HCRTOS__
void *mmz_malloc(int id, size_t size);
void *mmz_zalloc(int id, size_t size);
void *mmz_calloc(int id, size_t nmemb, size_t size);
void *mmz_realloc(int id, void *ptr, size_t size);
int mmz_create(void *start, size_t size);
int mmz_delete(int id);
int mmz_name2id(const char *name);
size_t mmz_available(int id);
#endif

#endif /* _HCUAPI_MMZ_H_ */
