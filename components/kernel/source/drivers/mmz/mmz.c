#include <malloc.h>
#include <stdio.h>
#include <string.h>
#include <asm-generic/page.h>
#include <kernel/vfs.h>
#include <hcuapi/mmz.h>
#include <kernel/module.h>
#include <kernel/completion.h>
#include <kernel/io.h>
#include <cpu_func.h>
#include <hcuapi/pixfmt.h>
#include <linux/minmax.h>

#define av_builtin_constant_p __builtin_constant_p
/* Fast a/(1<<b) rounded toward +inf. Assume a>=0 and b>=0 */
#define AV_CEIL_RSHIFT(a, b) (!av_builtin_constant_p(b) ? -((-(a)) >> (b)) : ((a) + (1 << (b)) - 1) >> (b))

static inline int log2_alignment(int x)
{
	if (!x)
		return 0;
	int r = (31 - __builtin_clz((x) | 1));
	if (x != 1 << r)
		r++;
	return r;
}

static inline int ceil_align_log2(int x, int alignment_log2)
{
	const int mask = (1 << alignment_log2) - 1;
	return (x + mask) & ~mask;
}

static SemaphoreHandle_t mmzlock;

typedef struct AVPixFmtDescriptor {
	int pix_fmt;

	/**
	 * Amount to shift the luma width right to find the chroma width.
	 * For YV12 this is 1 for example.
	 * chroma_width = AV_CEIL_RSHIFT(luma_width, chroma_ver_log2)
	 * The note above is needed to ensure rounding up.
	 * This value only refers to the chroma components.
	 */
	uint8_t chroma_ver_log2;

	/**
	 * Amount to shift the luma height right to find the chroma height.
	 * For YV12 this is 1 for example.
	 * chroma_height= AV_CEIL_RSHIFT(luma_height, log2_chroma_h)
	 * The note above is needed to ensure rounding up.
	 * This value only refers to the chroma components.
	 */
	uint8_t log2_chroma_h;
} AVPixFmtDescriptor;

static const AVPixFmtDescriptor av_pix_fmt_descriptors[4] = {
	{
		.pix_fmt = FF_PIX_FMT_NV12,
		.chroma_ver_log2 = 1,
		.log2_chroma_h = 1,
	},
	{
		.pix_fmt = FF_PIX_FMT_NV16,
		.chroma_ver_log2 = 1,
		.log2_chroma_h = 1,
	},
	{
		.pix_fmt = FF_PIX_FMT_BGRA,
		.chroma_ver_log2 = 0,
		.log2_chroma_h = 0,
	},
	{
		.pix_fmt = FF_PIX_FMT_NONE,
		.chroma_ver_log2 = 1,
		.log2_chroma_h = 0,
	},
};

struct video_buf_pool {
	int nframes;
	struct completion completion;
	struct list_head vfbs;
};

struct video_buf_queue {
	struct completion completion;
	struct list_head vfbs;
};

struct video_frame_buf {
	int mmzid;
	struct list_head pool;
	struct list_head queue;
	unsigned int refcount;
	unsigned int flags;
	int pix_fmt;
	int width;
	int height;
	int linesize_y;
	int linesize_c;
	int size_y;
	int size_c;
	void *buf_y;
	void *buf_c;
	struct video_buf_pool *vbp;
	int64_t pts_ms;
};

static inline void __mmz_semtake(void)
{
	if (!uxInterruptNesting && !vTaskIsInCritical())
		xSemaphoreTake(mmzlock, portMAX_DELAY);
}

static inline void __mmz_semgive(void)
{
	if (!uxInterruptNesting && !vTaskIsInCritical())
		xSemaphoreGive(mmzlock);
}

static int __vfb_create(struct mmz_vfb_create *arg)
{
	struct video_frame_buf *vfb;
	struct mmz_vfb_req *req;
	const struct AVPixFmtDescriptor *pf_desc;
	unsigned i;

	if (arg == NULL)
		return MMZ_VFB_BAD_PARAM;

	arg->vfb = 0;
	req = &arg->req;
	if (req->width == 0 || req->height == 0)
		return MMZ_VFB_BAD_PARAM;

	for (i = 0; i < ARRAY_SIZE(av_pix_fmt_descriptors); i++) {
		if (arg->req.pix_fmt == av_pix_fmt_descriptors[i].pix_fmt)
			break;
	}

	if (i == ARRAY_SIZE(av_pix_fmt_descriptors))
		return MMZ_VFB_BAD_PARAM;

	pf_desc = &av_pix_fmt_descriptors[i];

	vfb = calloc(1, sizeof(*vfb));
	if (!vfb)
		return MMZ_VFB_NO_MEM;

	vfb->mmzid = req->id;
	vfb->pix_fmt = req->pix_fmt;
	vfb->width = req->width;
	vfb->height = req->height;
	vfb->flags = req->flags;

	int req_alignment_log2 = log2_alignment(req->alignment);
	int hw_alignment_log2 = 4;
	int height_alignment_log2 = 0;
	if (pf_desc->pix_fmt == FF_PIX_FMT_NV16) {
		height_alignment_log2 = 5;
	}
	int y_height_align = ceil_align_log2(req->height, height_alignment_log2);

	int alignment_log2 = max(req_alignment_log2, hw_alignment_log2);
	if (pf_desc->pix_fmt == FF_PIX_FMT_BGRA)
		vfb->linesize_y = req->width * 4;
	else
		vfb->linesize_y = ceil_align_log2(req->width, alignment_log2);

	vfb->size_y = ALIGN(vfb->linesize_y * y_height_align, (unsigned)PAGE_SIZE);
	vfb->size_y += 32*1024;
	vfb->buf_y = mmz_memalign(vfb->mmzid, 512, vfb->size_y);
	if (!vfb->buf_y)
		goto err_nomem;
#if defined(CONFIG_DRV_MMZ_FOR_DUALCORE_SLAVE)
	vPortCacheFlush(vfb->buf_y, vfb->size_y - 32*1024);
	//vPortCacheInvalidate(vfb->buf_y, vfb->size_y);
#endif
	if (pf_desc->pix_fmt == FF_PIX_FMT_NV12 || pf_desc->pix_fmt == FF_PIX_FMT_NV16) {
		alignment_log2 = max(req_alignment_log2, hw_alignment_log2);
		int width_c = AV_CEIL_RSHIFT(req->width, pf_desc->chroma_ver_log2);
		int height_c = AV_CEIL_RSHIFT(req->height, pf_desc->log2_chroma_h);
		height_c += (1 << pf_desc->log2_chroma_h) - 1;
		vfb->linesize_c = ceil_align_log2(width_c * 2, alignment_log2);
		int c_height_align = ceil_align_log2(height_c, height_alignment_log2);
		vfb->size_c = ALIGN(vfb->linesize_c * c_height_align, (unsigned)PAGE_SIZE);
		vfb->size_c += 32*1024;
		vfb->buf_c = mmz_memalign(vfb->mmzid, 512, vfb->size_c);
		if (!vfb->buf_c)
			goto err_nomem;
#if defined(CONFIG_DRV_MMZ_FOR_DUALCORE_SLAVE)
		vPortCacheFlush(vfb->buf_c, vfb->size_c - 32*1024);
		//vPortCacheInvalidate(vfb->buf_c, vfb->size_c);
#endif
	}

	INIT_LIST_HEAD(&vfb->pool);
	INIT_LIST_HEAD(&vfb->queue);
	vfb->refcount = 1;
	arg->vfb = (uint32_t)vfb;
	return MMZ_VFB_OK;

err_nomem:
	if (vfb->buf_y)
		mmz_free(vfb->mmzid, vfb->buf_y);
	free(vfb);
	return MMZ_VFB_NO_BUF_MEM;
}

static int __vfb_ref(struct video_frame_buf *vfb)
{
	if (vfb) {
		vfb->refcount++;
	}
	return MMZ_VFB_OK;
}

static int __vfb_unref(struct video_frame_buf *vfb)
{
	if (!vfb)
		return MMZ_VFB_OK;

	if (vfb->refcount > 0)
		vfb->refcount--;

	if (vfb->refcount == 0) {
		list_del_init(&vfb->pool);
		list_del_init(&vfb->queue);
		mmz_free(vfb->mmzid, vfb->buf_y);
		if (vfb->buf_c) {
			mmz_free(vfb->mmzid, vfb->buf_c);
		}
		free(vfb);
	} else if (vfb->refcount == 1 && vfb->vbp) {
		complete(&vfb->vbp->completion);
	}

	return MMZ_VFB_OK;
}

static int __vfb_mmap(struct mmz_vfb_mmap *arg)
{
	struct video_frame_buf *vfb = (struct video_frame_buf *)arg->vfb;
	if (arg->plane == 0) {
		arg->ptr = (uint32_t)vfb->buf_y;
		arg->stride_in_bytes = vfb->linesize_y;
		arg->size = vfb->size_y;
	} else if (arg->plane == 1) {
		arg->ptr = (uint32_t)vfb->buf_c;
		arg->stride_in_bytes = vfb->linesize_c;
		arg->size = vfb->size_c;
	} else {
		return MMZ_VFB_BAD_PARAM;
	}

	return MMZ_VFB_OK;
}

static int __vfb_munmap(struct mmz_vfb_munmap *arg)
{
	struct video_frame_buf *vfb = (struct video_frame_buf *)arg->vfb;
	if (arg->plane == 0) {
		arg->size = vfb->size_y;
	} else if (arg->plane == 1) {
		arg->size = vfb->size_c;
	} else {
		return MMZ_VFB_BAD_PARAM;
	}

	return MMZ_VFB_OK;
}

static int __vfb_info(struct mmz_vfb_info *arg)
{
	struct video_frame_buf *vfb = (struct video_frame_buf *)arg->vfb;

	arg->pix_fmt = vfb->pix_fmt;
	arg->width = vfb->width;
	arg->height = vfb->height;
	arg->size_y = vfb->size_y;
	arg->size_c = vfb->size_c;
	arg->flags = vfb->flags;
	arg->pts_ms = vfb->pts_ms;

	return MMZ_VFB_OK;
}

static int __vfb_set_info(struct mmz_vfb_info *arg)
{
	struct video_frame_buf *vfb = (struct video_frame_buf *)arg->vfb;

//	vfb->pix_fmt = arg->pix_fmt;
	vfb->width = arg->width;
	vfb->height = arg->height;
	vfb->flags = arg->flags;
	vfb->pts_ms = arg->pts_ms;

	return MMZ_VFB_OK;
}

static inline int __vfb2vbp_errcode(int rc)
{
	if (rc == MMZ_VFB_BAD_PARAM)
		return MMZ_VBP_BAD_PARAM;
	else if (rc == MMZ_VFB_NO_BUF_MEM || rc == MMZ_VFB_NO_MEM)
		return MMZ_VBP_OUT_OF_MEMORY;
	return rc;
}

static int __vbp_free(struct video_buf_pool *vbp)
{
	struct video_frame_buf *vfb, *next;

	if (!vbp)
		return MMZ_VBP_OK;

	list_for_each_entry_safe (vfb, next, &vbp->vfbs, pool) {
		list_del_init(&vfb->pool);
		vfb->vbp = NULL;
		__vfb_unref(vfb);
	}
	free(vbp);
	return MMZ_VBP_OK;
}

static int __vbp_create(struct mmz_vbp_create *arg)
{
	struct video_buf_pool *vbp = calloc(1, sizeof(*vbp));
	struct mmz_vfb_create req = { 0 };
	struct video_frame_buf *vfb;
	int rc = MMZ_VBP_OK;

	if (!vbp)
		return MMZ_VBP_OUT_OF_MEMORY;

	if (!arg || arg->nframes == 0)
		return MMZ_VBP_BAD_PARAM;

	arg->vbp = 0;
	INIT_LIST_HEAD(&vbp->vfbs);
	init_completion(&vbp->completion);
	vbp->nframes = arg->nframes;

	req.req = arg->req;
	for (int i = 0; i < vbp->nframes; i++) {
		rc = __vfb_create(&req);
		if (rc != MMZ_VFB_OK) {
			rc = __vfb2vbp_errcode(rc);
			goto error_vbp;
		}
		vfb = (struct video_frame_buf *)req.vfb;
		vfb->vbp = vbp;
		list_add_tail(&vfb->pool, &vbp->vfbs);
	}

	arg->vbp = (uint32_t)vbp;
	return MMZ_VBP_OK;

error_vbp:
	__vbp_free(vbp);
	return rc;
}

static int __vbp_get_buf(struct mmz_vbp_get_buf *arg)
{
	struct video_buf_pool *vbp = (struct video_buf_pool *)arg->vbp;
	struct video_frame_buf *vfb, *next;

	if (list_empty(&vbp->vfbs)) {
		return MMZ_VBP_OUT_OF_FRAMEBUF;
	}

	list_for_each_entry_safe (vfb, next, &vbp->vfbs, pool) {
		if (vfb->refcount == 1) {
			vfb->refcount++;
			arg->vfb = (uint32_t)vfb;
			return MMZ_VBP_OK;
		}
	}

	if (arg->timeout_ms == 0)
		return MMZ_VBP_OUT_OF_FRAMEBUF;

	init_completion(&vbp->completion);
	__mmz_semgive();
	wait_for_completion_timeout(&vbp->completion, arg->timeout_ms);
	__mmz_semtake();
	list_for_each_entry_safe (vfb, next, &vbp->vfbs, pool) {
		if (vfb->refcount == 1) {
			vfb->refcount++;
			arg->vfb = (uint32_t)vfb;
			return MMZ_VBP_OK;
		}
	}

	return MMZ_VBP_OUT_OF_FRAMEBUF;
}

static int __vbp_avail_buf(struct mmz_vbp_avail_buf *arg)
{
	struct video_buf_pool *vbp = (struct video_buf_pool *)arg->vbp;
	struct video_frame_buf *vfb;
	int avail = 0;

	if (!vbp)
		return MMZ_VBP_BAD_PARAM;

	list_for_each_entry(vfb, &vbp->vfbs, pool) {
		if (vfb->refcount == 1)
			avail++;
	}

	arg->avail = avail;
	return MMZ_VBP_OK;
}

static int __vbq_create(uint32_t *arg)
{
	struct video_buf_queue *vbq = calloc(1, sizeof(*vbq));

	if (!vbq)
		return MMZ_VBQ_NO_MEM;

	INIT_LIST_HEAD(&vbq->vfbs);
	init_completion(&vbq->completion);
	*arg = (uint32_t)vbq;

	return MMZ_VBQ_OK;
}

static int __vbq_delete(struct video_buf_queue *vbq)
{
	struct video_frame_buf *vfb, *next;

	list_for_each_entry_safe (vfb, next, &vbq->vfbs, queue) {
		list_del_init(&vfb->queue);
		__vfb_unref(vfb);
	}
	free(vbq);
	return MMZ_VBQ_OK;
}

static int __vbq_enqueue(struct mmz_vbq_queue *arg)
{
	struct video_buf_queue *vbq = (struct video_buf_queue *)arg->vbq;
	struct video_frame_buf *vfb = (struct video_frame_buf *)arg->vfb;

	vfb->refcount++;
	list_add_tail(&vfb->queue, &vbq->vfbs);
	complete(&vbq->completion);
	return MMZ_VBQ_OK;
}

static int __vbq_dequeue(struct mmz_vbq_queue *arg)
{
	struct video_buf_queue *vbq = (struct video_buf_queue *)arg->vbq;
	struct video_frame_buf *vfb;

	if (list_empty(&vbq->vfbs)) {
		if (arg->timeout_ms == 0)
			return MMZ_VBQ_QUEUE_EMPTY;

		init_completion(&vbq->completion);
		__mmz_semgive();
		wait_for_completion_timeout(&vbq->completion, arg->timeout_ms);
		__mmz_semtake();
	}

	if (list_empty(&vbq->vfbs))
		return MMZ_VBQ_QUEUE_EMPTY;

	vfb = list_first_entry(&vbq->vfbs, typeof(*vfb), queue);
	list_del_init(&vfb->queue);
	arg->vfb = (uint32_t)vfb;

	return MMZ_VBQ_OK;
}

static int mmz_ioctl(struct file *file , int cmd , unsigned long arg)
{
	int ret = 0;
	struct mmz_blk *mmz;

	__mmz_semtake();

	switch (cmd) {
	case MMZ_TOTAL:
		mmz = (struct mmz_blk *)arg;
		mmz->size = mmz_total(mmz->id);
		break;
	case MMZ_FREE:
		mmz = (struct mmz_blk *)arg;
		mmz_free(mmz->id, (void *)mmz->addr);
		break;
	case MMZ_MEMALIGN:
		mmz = (struct mmz_blk *)arg;
		mmz->addr = (uint32_t)mmz_memalign(mmz->id, mmz->alignment, mmz->size);
		if (!mmz->addr) {
			ret = -1;
			break;
		}
		cache_flush((void *)mmz->addr, mmz->size);
		break;
	case MMZ_VFB_CREATE:
		ret = __vfb_create((struct mmz_vfb_create *)arg);
		break;
	case MMZ_VFB_REF:
		ret = __vfb_ref((struct video_frame_buf *)arg);
		break;
	case MMZ_VFB_UNREF:
		ret = __vfb_unref((struct video_frame_buf *)arg);
		break;
	case MMZ_VFB_MMAP:
		ret = __vfb_mmap((struct mmz_vfb_mmap *)arg);
		break;
	case MMZ_VFB_MUNMAP:
		ret = __vfb_munmap((struct mmz_vfb_munmap *)arg);
		break;
	case MMZ_VFB_INFO:
		ret = __vfb_info((struct mmz_vfb_info *)arg);
		break;
	case MMZ_VFB_SET_INFO:
		ret = __vfb_set_info((struct mmz_vfb_info *)arg);
		break;
	case MMZ_VBP_CREATE:
		ret = __vbp_create((struct mmz_vbp_create *)arg);
		break;
	case MMZ_VBP_FREE:
		ret = __vbp_free((struct video_buf_pool *)arg);
		break;
	case MMZ_VBP_GET_BUF:
		ret = __vbp_get_buf((struct mmz_vbp_get_buf *)arg);
		break;
	case MMZ_VBP_AVAIL_BUF:
		ret = __vbp_avail_buf((struct mmz_vbp_avail_buf *)arg);
		break;
	case MMZ_VBQ_CREATE:
		ret = __vbq_create((uint32_t *)arg);
		break;
	case MMZ_VBQ_DELETE:
		ret = __vbq_delete((struct video_buf_queue *)arg);
		break;
	case MMZ_VBQ_ENQUEUE:
		ret = __vbq_enqueue((struct mmz_vbq_queue *)arg);
		break;
	case MMZ_VBQ_DEQUEUE:
		ret = __vbq_dequeue((struct mmz_vbq_queue *)arg);
		break;
	default: {
		ret = -1;
		break;
	}
	}

	__mmz_semgive();

	return ret;
}

static const struct file_operations mmz_fops = {
	.ioctl = mmz_ioctl,
	.open = dummy_open,
	.close = dummy_close,
	.read = dummy_read,
	.write = dummy_write,
};

int mmz_init(void)
{
	mmzlock = xSemaphoreCreateMutex();
	return register_driver("/dev/mmz" , &mmz_fops , 0666 , NULL);
}

module_driver(mmz, mmz_init, NULL, 0)
