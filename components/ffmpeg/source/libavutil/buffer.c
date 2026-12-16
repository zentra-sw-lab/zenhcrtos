/*
 * This file is part of FFmpeg.
 *
 * FFmpeg is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 *
 * FFmpeg is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with FFmpeg; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA
 */

#include <stdatomic.h>
#include <stdint.h>
#include <string.h>

#include "avassert.h"
#include "buffer_internal.h"
#include "common.h"
#include "mem.h"
#include "thread.h"

static int mmz_pix_fmt_has_chroma_plane(int pix_fmt)
{
    return pix_fmt == FF_PIX_FMT_NV12 || pix_fmt == FF_PIX_FMT_NV16;
}

static int mmz_hcbuf_map_vfb(hudi_handle hudi, HCBuffer *hcbuf)
{
    struct mmz_vfb_info info = { 0 };
    int ret;

    ret = hudi_mmz_vfb_mmap(hudi, hcbuf->vfb, 0, &hcbuf->ybuf, &hcbuf->ybuf_size);
    if (ret != MMZ_VFB_OK)
        return ret;

    ret = hudi_mmz_vfb_info(hudi, hcbuf->vfb, &info);
    if (ret != MMZ_VFB_OK)
        return ret;

    if (mmz_pix_fmt_has_chroma_plane(info.pix_fmt)) {
        ret = hudi_mmz_vfb_mmap(hudi, hcbuf->vfb, 1, &hcbuf->cbuf, &hcbuf->cbuf_size);
        if (ret != MMZ_VFB_OK)
            return ret;
    }

    return MMZ_VFB_OK;
}

hudi_mmz_vbp_t *av_get_mmz_frame_pool(int width, int height, int pool_depth, int pix_fmt)
{
    int ret;
    hudi_handle hudi = NULL;
    hudi_mmz_vbp_t *pool;
    mmz_vbp_status_t vbp_ret;
    struct mmz_vfb_req hudi_mmz_req = { 0 };

    if (pix_fmt < 0)
        pix_fmt = FF_PIX_FMT_NV12;

    ret = hudi_mmz_open(&hudi);
    if (ret < 0) {
        printf("open mmz failed\n");
        return NULL;
    }
    
    hudi_mmz_req.width = width;
    hudi_mmz_req.height = height;
    hudi_mmz_req.alignment = 32;
    hudi_mmz_req.pix_fmt = pix_fmt;
    hudi_mmz_req.flags = 0;
    hudi_mmz_req.id = 0;
    vbp_ret = hudi_mmz_vbp_create(hudi,
        (const struct mmz_vfb_req *)&hudi_mmz_req, pool_depth, &pool);
    if (vbp_ret != MMZ_VBP_OK) {
        av_log(NULL, AV_LOG_ERROR, "pool init fail:%d\n", vbp_ret);
        hudi_mmz_close(hudi);
        return NULL;
    }

    hudi_mmz_close(hudi);
    return pool;
}

void av_rls_mmz_frame_pool(hudi_mmz_vbp_t **pool)
{
    hudi_handle hudi;
    int ret;

    if (!pool || !*pool)
        return;

    ret = hudi_mmz_open(&hudi);
    if (ret < 0) {
        printf("open mmz failed\n");
        return;
    }

    hudi_mmz_vbp_free(hudi, *pool);
    *pool = NULL;
    hudi_mmz_close(hudi);
}

static void mmz_frame_buffer_free(HCBuffer *buffer)
{
    hudi_handle hudi = NULL;
    int ret = hudi_mmz_open(&hudi);
    if (ret < 0) {
        printf("open mmz failed\n");
        return;
    }

    if (buffer->vfb) {
        if (buffer->ybuf) {
            hudi_mmz_vfb_munmap(hudi, buffer->vfb, 0, buffer->ybuf);
        }
        if (buffer->cbuf) {
            hudi_mmz_vfb_munmap(hudi, buffer->vfb, 1, buffer->cbuf);
        }
        hudi_mmz_vfb_unref(hudi, &buffer->vfb);
    }

    hudi_mmz_close(hudi);
}

static void mmz_frame_buffer_replace(HCBufferRef **dst, HCBufferRef **src)
{
    HCBuffer *b;

    b = (*dst)->buffer;

    if (src) {
        **dst = **src;
        av_freep(src);
    } else {
        //printf("free HCBufferRef %p\n", *dst);
        av_freep(dst);
    }

    if (atomic_fetch_sub_explicit(&b->refcount, 1, memory_order_acq_rel) == 1) {
        //printf("free HCBuffer %p\n", b);
        mmz_frame_buffer_free(b);
        av_freep(&b);
    }
}

void av_mmz_frame_buffer_unref(HCBufferRef **hcbufref)
{
    if (!hcbufref || !*hcbufref)
        return;

    //printf("av_mmz_frame_buffer_unref %p, vfb %p, cnt %d\n",
    //    *hcbufref, (*hcbufref)->buffer->vfb, (*hcbufref)->buffer->refcount - 1);
    mmz_frame_buffer_replace(hcbufref, NULL);
}

HCBufferRef *av_mmz_frame_buffer_ref(HCBufferRef *hcbufref)
{
    HCBufferRef *ret = av_mallocz(sizeof(*ret));

    if (!ret)
        return NULL;

    *ret = *hcbufref;

    //printf("av_mmz_frame_buffer_ref %p -> %p, vfb %p, cnt %d\n",
    //    hcbufref, ret, hcbufref->buffer->vfb, hcbufref->buffer->refcount + 1);
    atomic_fetch_add_explicit(&hcbufref->buffer->refcount, 1, memory_order_relaxed);

    return ret;
}

HCBufferRef *av_mmz_frame_buffer_create(hudi_mmz_vbp_t *pool)
{
    int ret;
    mmz_vbp_status_t vbp_ret;
    hudi_handle hudi = NULL;
    HCBuffer *hcbuf = NULL;
    HCBufferRef *hcbufref = NULL;

    hcbuf = av_mallocz(sizeof(struct HCBuffer));
    if (!hcbuf) {
        av_log(NULL, AV_LOG_ERROR, "no mem in heap\n");
        goto failed;
    }

    hcbufref = av_mallocz(sizeof(struct HCBufferRef));
    if (!hcbufref) {
        av_log(NULL, AV_LOG_ERROR, "no mem in heap\n");
        goto failed;
    }

    ret = hudi_mmz_open(&hudi);
    if (ret < 0) {
        printf("open mmz failed\n");
        goto failed;
    }

    vbp_ret = hudi_mmz_vbp_get_buf(hudi, pool, 500, &hcbuf->vfb);
    if (vbp_ret != MMZ_VBP_OK) {
        av_log(NULL, AV_LOG_ERROR, "init fail:%d\n", vbp_ret);
        goto failed;
    }

    ret = mmz_hcbuf_map_vfb(hudi, hcbuf);
    if (ret != MMZ_VFB_OK) {
        av_log(NULL, AV_LOG_ERROR, "mmz_hcbuf_map_vfb fail:%d\n", ret);
        goto failed;
    }
    hudi_mmz_close(hudi);

    atomic_init(&hcbuf->refcount, 1);

    hcbufref->buffer = hcbuf;
    hcbufref->ybuf = hcbuf->ybuf;
    hcbufref->ybuf_size = hcbuf->ybuf_size;
    hcbufref->cbuf = hcbuf->cbuf;
    hcbufref->cbuf_size = hcbuf->cbuf_size;

    //printf("av_mmz_frame_buffer_create %p, vfb %p\n", hcbufref, hcbufref->buffer->vfb);
    return hcbufref;

failed:
    if (hudi) {
        hudi_mmz_close(hudi);
    }

    if (hcbuf) {
        mmz_frame_buffer_free(hcbuf);
        av_free(hcbuf);
    }

    if (hcbufref) {
        av_free(hcbufref);
    }

    return NULL;
}

HCBufferRef *av_mmz_frame_buffer_create2(hudi_mmz_vfb_t *vfb)
{
    HCBufferRef *hcbufref = NULL;
    HCBuffer *hcbuf = NULL;

    hcbuf = av_mallocz(sizeof(struct HCBuffer));
    if (!hcbuf) {
        av_log(NULL, AV_LOG_ERROR, "no mem in heap\n");
        return NULL;
    }

    hcbufref = av_mallocz(sizeof(struct HCBufferRef));
    if (!hcbufref) {
        av_log(NULL, AV_LOG_ERROR, "no mem in heap\n");
        av_free(hcbuf);
        return NULL;
    }

    hcbuf->vfb = vfb;
    atomic_init(&hcbuf->refcount, 1);

    hcbufref->buffer = hcbuf;
    return hcbufref;
}

HCBufferRef *av_mmz_frame_buffer_create3(int width, int height, int pix_fmt)
{
    int ret;
    mmz_vbp_status_t vbp_ret;
    hudi_handle hudi = NULL;
    HCBuffer *hcbuf = NULL;
    HCBufferRef *hcbufref = NULL;
    const struct mmz_vfb_req req =
    {
        .id = 0,
        .pix_fmt = pix_fmt < 0 ? FF_PIX_FMT_NV12 : pix_fmt,
        .width = width,
        .height = height,
        .alignment = 32,
        .flags = 0,
    };

    hcbuf = av_mallocz(sizeof(struct HCBuffer));
    if (!hcbuf) {
        av_log(NULL, AV_LOG_ERROR, "no mem in heap\n");
        goto failed;
    }

    hcbufref = av_mallocz(sizeof(struct HCBufferRef));
    if (!hcbufref) {
        av_log(NULL, AV_LOG_ERROR, "no mem in heap\n");
        goto failed;
    }

    ret = hudi_mmz_open(&hudi);
    if (ret < 0) {
        printf("open mmz failed\n");
        goto failed;
    }

    vbp_ret = hudi_mmz_vfb_create(hudi, &req, &hcbuf->vfb);
    if (vbp_ret != MMZ_VBP_OK) {
        av_log(NULL, AV_LOG_ERROR, "hudi_mmz_vfb_create3 failed: %d\n", vbp_ret);
        goto failed;
    }

    ret = mmz_hcbuf_map_vfb(hudi, hcbuf);
    if (ret != MMZ_VFB_OK) {
        av_log(NULL, AV_LOG_ERROR, "mmz_hcbuf_map_vfb fail:%d\n", ret);
        goto failed;
    }
    hudi_mmz_close(hudi);

    atomic_init(&hcbuf->refcount, 1);

    hcbufref->buffer = hcbuf;
    hcbufref->ybuf = hcbuf->ybuf;
    hcbufref->ybuf_size = hcbuf->ybuf_size;
    hcbufref->cbuf = hcbuf->cbuf;
    hcbufref->cbuf_size = hcbuf->cbuf_size;

    //printf("av_mmz_frame_buffer_create3 %p\n", hcbufref);
    return hcbufref;

failed:
    if (hudi) {
        hudi_mmz_close(hudi);
    }

    if (hcbuf) {
        mmz_frame_buffer_free(hcbuf);
        av_free(hcbuf);
    }

    if (hcbufref) {
        av_free(hcbufref);
    }

    return NULL;
}

HCBufferRef *av_mmz_frame_buffer_create4(int size)
{
	int ret;
	mmz_vbp_status_t vbp_ret;
	hudi_handle hudi = NULL;
	HCBuffer *hcbuf = NULL;
	HCBufferRef *hcbufref = NULL;
	const struct mmz_vfb_req req =
	{
		.id = 0,
		.pix_fmt = FF_PIX_FMT_NONE,
		.width = size,
		.height = 1,
		.alignment = 2,
		.flags = 0,
	};

	hcbuf = av_mallocz(sizeof(struct HCBuffer));
	if (!hcbuf) {
		av_log(NULL, AV_LOG_ERROR, "no mem in heap\n");
		goto failed;
	}

	hcbufref = av_mallocz(sizeof(struct HCBufferRef));
	if (!hcbufref) {
		av_log(NULL, AV_LOG_ERROR, "no mem in heap\n");
		goto failed;
	}

	ret = hudi_mmz_open(&hudi);
	if (ret < 0) {
		printf("open mmz failed\n");
		goto failed;
	}

	vbp_ret = hudi_mmz_vfb_create(hudi, &req, &hcbuf->vfb);
	if (vbp_ret != MMZ_VBP_OK) {
		av_log(NULL, AV_LOG_ERROR, "hudi_mmz_vfb_create3 failed: %d\n", vbp_ret);
		goto failed;
	}

	ret = hudi_mmz_vfb_mmap(hudi, hcbuf->vfb, 0, &hcbuf->ybuf, &hcbuf->ybuf_size);
	if (ret != MMZ_VFB_OK) {
		av_log(NULL, AV_LOG_ERROR, "hudi_mmz_vfb_mmap ybuf fail:%d\n", ret);
		goto failed;
	}

	hudi_mmz_close(hudi);

	atomic_init(&hcbuf->refcount, 1);

	hcbufref->buffer = hcbuf;
	hcbufref->ybuf = hcbuf->ybuf;
	hcbufref->ybuf_size = hcbuf->ybuf_size;

	return hcbufref;

failed:
	if (hudi) {
		hudi_mmz_close(hudi);
	}

	if (hcbuf) {
		mmz_frame_buffer_free(hcbuf);
		av_free(hcbuf);
	}

	if (hcbufref) {
		av_free(hcbufref);
	}

	return NULL;
}


AVBufferRef *av_buffer_create(uint8_t *data, buffer_size_t size,
                              void (*free)(void *opaque, uint8_t *data),
                              void *opaque, int flags)
{
    AVBufferRef *ref = NULL;
    AVBuffer    *buf = NULL;

    buf = av_mallocz(sizeof(*buf));
    if (!buf)
        return NULL;

    buf->data     = data;
    buf->size     = size;
    buf->free     = free ? free : av_buffer_default_free;
    buf->opaque   = opaque;

    atomic_init(&buf->refcount, 1);

    buf->flags = flags;

    ref = av_mallocz(sizeof(*ref));
    if (!ref) {
        av_freep(&buf);
        return NULL;
    }

    ref->buffer = buf;
    ref->data   = data;
    ref->size   = size;

    return ref;
}

void av_buffer_default_free2(void *opaque, uint8_t *data)
{
    if (opaque)
        av_mmz_frame_buffer_unref((HCBufferRef **)&opaque);
    else
        av_free(data);
}

AVBufferRef *av_buffer_alloc2(buffer_size_t size)
{
    AVBufferRef *ret = NULL;
    uint8_t    *data = NULL;
    HCBufferRef *ret1 = NULL;

    data = av_malloc(size);
    if (!data) {
        printf("av_malloc %d failed, try alloc from mmz\n", size);
        ret1 = av_mmz_frame_buffer_create4(size);
        if (!ret1) {
            printf("av_mmz_frame_buffer_create4 failed\n");
            return NULL;
        }
        data = ret1->ybuf;
    }

    if (!data)
        return NULL;

    ret = av_buffer_create(data, size, av_buffer_default_free2, (void *)ret1, 0);
    if (!ret) {
        if (ret1)
            av_mmz_frame_buffer_unref(&ret1);
        else
            av_freep(&data);
    }

    return ret;
}

AVBufferRef *av_buffer_allocz2(buffer_size_t size)
{
    AVBufferRef *ret = av_buffer_alloc2(size);
    if (!ret)
        return NULL;

    memset(ret->data, 0, size);
    return ret;
}

void av_buffer_default_free(void *opaque, uint8_t *data)
{
    av_free(data);
}

AVBufferRef *av_buffer_alloc(buffer_size_t size)
{
    AVBufferRef *ret = NULL;
    uint8_t    *data = NULL;

    data = av_malloc(size);
    if (!data)
        return NULL;

    ret = av_buffer_create(data, size, av_buffer_default_free, NULL, 0);
    if (!ret)
        av_freep(&data);

    return ret;
}

AVBufferRef *av_buffer_allocz(buffer_size_t size)
{
    AVBufferRef *ret = av_buffer_alloc(size);
    if (!ret)
        return NULL;

    memset(ret->data, 0, size);
    return ret;
}

AVBufferRef *av_buffer_ref(AVBufferRef *buf)
{
    AVBufferRef *ret = av_mallocz(sizeof(*ret));

    if (!ret)
        return NULL;

    *ret = *buf;

    atomic_fetch_add_explicit(&buf->buffer->refcount, 1, memory_order_relaxed);

    return ret;
}

static void buffer_replace(AVBufferRef **dst, AVBufferRef **src)
{
    AVBuffer *b;

    b = (*dst)->buffer;

    if (src) {
        **dst = **src;
        av_freep(src);
    } else
        av_freep(dst);

    if (atomic_fetch_sub_explicit(&b->refcount, 1, memory_order_acq_rel) == 1) {
        b->free(b->opaque, b->data);
        av_freep(&b);
    }
}

void av_buffer_unref(AVBufferRef **buf)
{
    if (!buf || !*buf)
        return;

    buffer_replace(buf, NULL);
}

int av_buffer_is_writable(const AVBufferRef *buf)
{
    if (buf->buffer->flags & AV_BUFFER_FLAG_READONLY)
        return 0;

    return atomic_load(&buf->buffer->refcount) == 1;
}

void *av_buffer_get_opaque(const AVBufferRef *buf)
{
    return buf->buffer->opaque;
}

int av_buffer_get_ref_count(const AVBufferRef *buf)
{
    return atomic_load(&buf->buffer->refcount);
}

int av_buffer_make_writable(AVBufferRef **pbuf)
{
    AVBufferRef *newbuf, *buf = *pbuf;

    if (av_buffer_is_writable(buf))
        return 0;

    newbuf = av_buffer_alloc(buf->size);
    if (!newbuf)
        return AVERROR(ENOMEM);

    memcpy(newbuf->data, buf->data, buf->size);

    buffer_replace(pbuf, &newbuf);

    return 0;
}

int av_buffer_realloc(AVBufferRef **pbuf, buffer_size_t size)
{
    AVBufferRef *buf = *pbuf;
    uint8_t *tmp;
    int ret;

    if (!buf) {
        /* allocate a new buffer with av_realloc(), so it will be reallocatable
         * later */
        uint8_t *data = av_realloc(NULL, size);
        if (!data)
            return AVERROR(ENOMEM);

        buf = av_buffer_create(data, size, av_buffer_default_free, NULL, 0);
        if (!buf) {
            av_freep(&data);
            return AVERROR(ENOMEM);
        }

        buf->buffer->flags_internal |= BUFFER_FLAG_REALLOCATABLE;
        *pbuf = buf;

        return 0;
    } else if (buf->size == size)
        return 0;

    if (!(buf->buffer->flags_internal & BUFFER_FLAG_REALLOCATABLE) ||
        !av_buffer_is_writable(buf) || buf->data != buf->buffer->data) {
        /* cannot realloc, allocate a new reallocable buffer and copy data */
        AVBufferRef *new = NULL;

        ret = av_buffer_realloc(&new, size);
        if (ret < 0)
            return ret;

        memcpy(new->data, buf->data, FFMIN(size, buf->size));

        buffer_replace(pbuf, &new);
        return 0;
    }

    tmp = av_realloc(buf->buffer->data, size);
    if (!tmp)
        return AVERROR(ENOMEM);

    buf->buffer->data = buf->data = tmp;
    buf->buffer->size = buf->size = size;
    return 0;
}

int av_buffer_replace(AVBufferRef **pdst, AVBufferRef *src)
{
    AVBufferRef *dst = *pdst;
    AVBufferRef *tmp;

    if (!src) {
        av_buffer_unref(pdst);
        return 0;
    }

    if (dst && dst->buffer == src->buffer) {
        /* make sure the data pointers match */
        dst->data = src->data;
        dst->size = src->size;
        return 0;
    }

    tmp = av_buffer_ref(src);
    if (!tmp)
        return AVERROR(ENOMEM);

    av_buffer_unref(pdst);
    *pdst = tmp;
    return 0;
}

AVBufferPool *av_buffer_pool_init2(buffer_size_t size, void *opaque,
                                   AVBufferRef* (*alloc)(void *opaque, buffer_size_t size),
                                   void (*pool_free)(void *opaque))
{
    AVBufferPool *pool = av_mallocz(sizeof(*pool));
    if (!pool)
        return NULL;

    ff_mutex_init(&pool->mutex, NULL);

    pool->size      = size;
    pool->opaque    = opaque;
    pool->alloc2    = alloc;
    pool->alloc     = av_buffer_alloc; // fallback
    pool->pool_free = pool_free;

    atomic_init(&pool->refcount, 1);

    return pool;
}

AVBufferPool *av_buffer_pool_init(buffer_size_t size, AVBufferRef* (*alloc)(buffer_size_t size))
{
    AVBufferPool *pool = av_mallocz(sizeof(*pool));
    if (!pool)
        return NULL;

    ff_mutex_init(&pool->mutex, NULL);

    pool->size     = size;
    pool->alloc    = alloc ? alloc : av_buffer_alloc;

    atomic_init(&pool->refcount, 1);

    return pool;
}

static void buffer_pool_flush(AVBufferPool *pool)
{
    while (pool->pool) {
        BufferPoolEntry *buf = pool->pool;
        pool->pool = buf->next;

        buf->free(buf->opaque, buf->data);
        av_freep(&buf);
    }
}

/*
 * This function gets called when the pool has been uninited and
 * all the buffers returned to it.
 */
static void buffer_pool_free(AVBufferPool *pool)
{
    buffer_pool_flush(pool);
    ff_mutex_destroy(&pool->mutex);

    if (pool->pool_free)
        pool->pool_free(pool->opaque);

    av_freep(&pool);
}

void av_buffer_pool_uninit(AVBufferPool **ppool)
{
    AVBufferPool *pool;

    if (!ppool || !*ppool)
        return;
    pool   = *ppool;
    *ppool = NULL;

    ff_mutex_lock(&pool->mutex);
    buffer_pool_flush(pool);
    ff_mutex_unlock(&pool->mutex);

    if (atomic_fetch_sub_explicit(&pool->refcount, 1, memory_order_acq_rel) == 1)
        buffer_pool_free(pool);
}

static void pool_release_buffer(void *opaque, uint8_t *data)
{
    BufferPoolEntry *buf = opaque;
    AVBufferPool *pool = buf->pool;

    if(CONFIG_MEMORY_POISONING)
        memset(buf->data, FF_MEMORY_POISON, pool->size);

    ff_mutex_lock(&pool->mutex);
    buf->next = pool->pool;
    pool->pool = buf;
    ff_mutex_unlock(&pool->mutex);

    if (atomic_fetch_sub_explicit(&pool->refcount, 1, memory_order_acq_rel) == 1)
        buffer_pool_free(pool);
}

/* allocate a new buffer and override its free() callback so that
 * it is returned to the pool on free */
static AVBufferRef *pool_alloc_buffer(AVBufferPool *pool)
{
    BufferPoolEntry *buf;
    AVBufferRef     *ret;

    av_assert0(pool->alloc || pool->alloc2);

    ret = pool->alloc2 ? pool->alloc2(pool->opaque, pool->size) :
                         pool->alloc(pool->size);
    if (!ret)
        return NULL;

    buf = av_mallocz(sizeof(*buf));
    if (!buf) {
        av_buffer_unref(&ret);
        return NULL;
    }

    buf->data   = ret->buffer->data;
    buf->opaque = ret->buffer->opaque;
    buf->free   = ret->buffer->free;
    buf->pool   = pool;

    ret->buffer->opaque = buf;
    ret->buffer->free   = pool_release_buffer;

    return ret;
}

AVBufferRef *av_buffer_pool_get(AVBufferPool *pool)
{
    AVBufferRef *ret;
    BufferPoolEntry *buf;

    ff_mutex_lock(&pool->mutex);
    buf = pool->pool;
    if (buf) {
        ret = av_buffer_create(buf->data, pool->size, pool_release_buffer,
                               buf, 0);
        if (ret) {
            pool->pool = buf->next;
            buf->next = NULL;
        }
    } else {
        ret = pool_alloc_buffer(pool);
    }
    ff_mutex_unlock(&pool->mutex);

    if (ret)
        atomic_fetch_add_explicit(&pool->refcount, 1, memory_order_relaxed);

    return ret;
}

void *av_buffer_pool_buffer_get_opaque(AVBufferRef *ref)
{
    BufferPoolEntry *buf = ref->buffer->opaque;
    av_assert0(buf);
    return buf->opaque;
}
