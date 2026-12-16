/**
* @file
* @brief                hudi mmz interface
* @par Copyright(c):    Hichip Semiconductor (c) 2024
*/

#ifndef __HUDI_MMZ_H__
#define __HUDI_MMZ_H__

#include <stdint.h>
#include <hcuapi/mmz.h>
#include <hcuapi/pixfmt.h>
#include "hudi_com.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct hudi_mmz_vfb hudi_mmz_vfb_t;
typedef struct hudi_mmz_vbp hudi_mmz_vbp_t;
typedef struct hudi_mmz_vbq hudi_mmz_vbq_t;

/**
* @brief       Open a hudi mmz module instance
* @param[out]  handle  Output the handle of the instance
* @retval      0       Success
* @retval      other   Error to open /dev/mmz
*/
int hudi_mmz_open(hudi_handle *handle);

/**
* @brief       Close a hudi dsc module instance
* @param[in]   handle  Handle of the instance to be closed
* @retval      0       Success
* @retval      other   Error
*/
int hudi_mmz_close(hudi_handle handle);

/**
* @brief       Create a video frame buffer
* @param[in]   handle  Handle of the instance
* @param[in]   req     The video frame buffer requirement
* @param[out]  vfb     vfb Pointer to video frame buffer object
* @details             vfb is set to NULL in case of failure
* @retval      MMZ_VFB_OK  Create video frame buffer success
* @retval      MMZ_VFB_BAD_PARAM Bad input parameter in req
* @retval      MMZ_VFB_NO_BUF_MEM Fail to allocate video frame buffer from MMZ
* @retval      MMZ_VFB_NO_MEM Fail to allocate internal vfb objector from system heap
*/
mmz_vfb_status_t hudi_mmz_vfb_create(hudi_handle handle, const struct mmz_vfb_req *req, hudi_mmz_vfb_t **vfb);

/**
* @brief       read video frame buffer out to ybuf & cbuf
* @param[in]   handle  Handle of the instance
* @param[in]   vfb     The video frame buffer to reference
* @param[out]  buf_y   Pointer to ybuf, need malloc by user
* @param[out]  buf_c   Pointer to cbuf, need malloc by user
* @retval      MMZ_VFB_OK  Read video frame buffer success
* @retval      MMZ_VFB_BAD_PARAM Bad input parameter
* @retval      MMZ_VFB_MAP_ERR mmap err
*/
mmz_vfb_status_t hudi_mmz_vfb_read(hudi_handle handle, hudi_mmz_vfb_t *vfb, void *buf_y, void *buf_c);

/**
* @brief       Claim reference to a video frame buffer
* @param[in]   handle  Handle of the instance
* @param[in]   vfb     The video frame buffer to reference
* @details             No op if vfb is NULL
* @retval      MMZ_VFB_OK  Success
* @retval      Other   Fail
*/
mmz_vfb_status_t hudi_mmz_vfb_ref(hudi_handle handle, hudi_mmz_vfb_t *vfb);

/**
* @brief       Remove reference to a video frame buffer
* @param[in]   handle  Handle of the instance
* @param[inout] vfb    The video frame buffer to reference
*                      vfb is set to NULL when function returns
* @details             No op if vfb is NULL
* @details             When no one refernce a video frame buffer, it is freed
* @retval      MMZ_VFB_OK  Always return success
*/
mmz_vfb_status_t hudi_mmz_vfb_unref(hudi_handle handle, hudi_mmz_vfb_t **vfb);

/**
* @brief       Get data pointer and stride from video frame buffer object
* @param[in]   handle  Handle of the instance
* @param[in]   vfb     Pointer to the video frame buffer
* @param[in]   plane   Which plane to get. The plane can be 0 or 1
* @param[out]  ptr     Pointer to buffer
* @param[out]  stride_in_byte Buffer stride in byte
* @retval      MMZ_VFB_OK  Success
* @retval      MMZ_VFB_MAP_ERR Fail to map buffer to address-space
* @retval      MMZ_VFB_BAD_PARAM Bad parameter of plane
*/
mmz_vfb_status_t hudi_mmz_vfb_mmap(hudi_handle handle, hudi_mmz_vfb_t *vfb, int plane, uint8_t **ptr, int *stride_in_byte);

/**
* @brief       Release access of the plane ptr
* @param[in]   handle  Handle of the instance
* @param[in]   vfb     Pointer to the video frame buffer
* @param[in]   plane   Which plane to get. The plane can be 0 or 1
* @param[in]   ptr     Pointer to buffer that got by hudi_mmz_vfb_mmap()
* @retval      MMZ_VFB_OK  Success
*/
mmz_vfb_status_t hudi_mmz_vfb_munmap(hudi_handle handle, hudi_mmz_vfb_t *vfb, int plane, uint8_t *ptr);

/**
* @brief       Get video frame buffer info
* @param[in]   handle  Handle of the instance
* @param[in]   vfb     Pointer to the video frame buffer
* @param[inout] info   Pointer to the video frame buffer info
* @retval      MMZ_VFB_OK  Success
* @retval      Other   Fail
*/
mmz_vfb_status_t hudi_mmz_vfb_info(hudi_handle handle, hudi_mmz_vfb_t *vfb, struct mmz_vfb_info *info);

/**
* @brief       Set video frame buffer info
* @param[in]   handle  Handle of the instance
* @param[in]   vfb     Pointer to the video frame buffer
* @param[inout] info   Pointer to the video frame buffer info
* @retval      MMZ_VFB_OK  Success
* @retval      Other   Fail
*/
mmz_vfb_status_t hudi_mmz_vfb_set_info(hudi_handle handle, hudi_mmz_vfb_t *vfb, struct mmz_vfb_info *info);

/**
* @brief       Create a pool with nframes
* @param[in]   handle  Handle of the instance
* @param[in]   req     The video frame buffer requirement
* @param[in]   nframes Number of video frames to create
* @param[out]  pool    Pointer to pool object
* @details             pool is set to NULL in case of failure
* @retval      MMZ_VFB_OK  Success
* @retval      MMZ_VBP_BAD_PARAM Bad input parameter in req
* @retval      MMZ_VBP_OUT_OF_MEMORY Fail to allocate memory from MMZ or system heap
*/
mmz_vbp_status_t hudi_mmz_vbp_create(hudi_handle handle, const struct mmz_vfb_req *req, int nframes, hudi_mmz_vbp_t **pool);

/**
* @brief       De-refernce all the video frame buffers in the pool, and release the pool
* @param[in]   handle  Handle of the instance
* @param[in]   pool    Pointer to pool object
* @retval      MMZ_VFB_OK  Always return success
*/
mmz_vbp_status_t hudi_mmz_vbp_free(hudi_handle handle, hudi_mmz_vbp_t *pool);

/**
* @brief       Get an unused video frame buffer from the pool, increase the refcount
* @param[in]   handle  Handle of the instance
* @param[in]   pool    Pointer to pool object
* @param[in]   timeout_ms The wait timeout in ms when video frame buffer is not available
* @param[out]  vfb     vfb Pointer to video frame buffer object
* @retval      MMZ_VBP_OK Sucess
* @retval      MMZ_VBP_OUT_OF_FRAMEBUF No available video frame buffer
*/
mmz_vbp_status_t hudi_mmz_vbp_get_buf(hudi_handle handle, hudi_mmz_vbp_t *pool, int timeout_ms, hudi_mmz_vfb_t **vfb);

/**
* @brief       Get the number of unused video frame buffers in the pool
* @param[in]   handle  Handle of the instance
* @param[in]   pool    Pointer to pool object
* @param[out]  avail   Number of buffers with refcount == 1 (available for get_buf)
* @retval      MMZ_VBP_OK Success
* @retval      MMZ_VBP_BAD_PARAM Bad input parameter
*/
mmz_vbp_status_t hudi_mmz_vbp_avail_bufs(hudi_handle handle, hudi_mmz_vbp_t *pool, int *avail);

/**
* @brief       Create a video buffer queue for de-queue or en-queue a video frame buffer to the queue
* @param[in]   handle  Handle of the instance
* @param[out]  queue   Pointer to queue object
* @retval      MMZ_VBQ_OK Sucess
* @retval      MMZ_VBQ_NO_MEM No memory from system heap to create the queue
*/
mmz_vbq_status_t hudi_mmz_vbq_create(hudi_handle handle, hudi_mmz_vbq_t **queue);

/**
* @brief       Delete a video buffer queue
* @param[in]   handle  Handle of the instance
* @param[in]   queue   Pointer to queue object
* @retval      MMZ_VBQ_OK Sucess
*/
mmz_vbq_status_t hudi_mmz_vbq_delete(hudi_handle handle, hudi_mmz_vbq_t *queue);

/**
* @brief       Get a video frame buffer from the head of the queue in blocking mode, auto invalidate cache to the memory of the internal video frame buffer
* @param[in]   handle  Handle of the instance
* @param[in]   queue   Pointer to queue object
* @param[in]   timeout_ms The wait timeout in ms when video frame buffer is not available
* @param[out]  vfb     vfb Pointer to video frame buffer object
* @retval      MMZ_VBQ_OK Sucess
* @retval      MMZ_VBQ_QUEUE_EMPTY No video frame buffer in the queue
*/
mmz_vbq_status_t hudi_mmz_vbq_deque(hudi_handle handle, hudi_mmz_vbq_t *queue, int timeout_ms, hudi_mmz_vfb_t **vfb);

/**
* @brief       Get a video frame buffer from the head of the queue in blocking mode, auto invalidate cache to the memory of the internal video frame buffer
* @param[in]   handle  Handle of the instance
* @param[in]   queue   Pointer to queue object
* @param[out]  vfb     vfb Pointer to video frame buffer object
* @retval      MMZ_VBQ_OK Sucess
* @retval      MMZ_VBQ_QUEUE_EMPTY No video frame buffer in the queue
*/
mmz_vbq_status_t hudi_mmz_vbq_deque_nonblocking(hudi_handle handle, hudi_mmz_vbq_t *queue, hudi_mmz_vfb_t **vfb);

/**
* @brief       Put a video frame buffer to the tail of the queue
* @param[in]   handle  Handle of the instance
* @param[in]   queue   Pointer to queue object
* @param[out]  vfb     vfb Pointer to video frame buffer object
* @retval      MMZ_VBQ_OK Always return sucess
*/
mmz_vbq_status_t hudi_mmz_vbq_enque_nonblocking(hudi_handle handle, hudi_mmz_vbq_t *queue, hudi_mmz_vfb_t *vfb);

/**
* @brief       Get the total size of mmz with specific id
* @param[in]   handle  Handle of the instance
* @param[in]   id      The mmz ID
* @param[out]  size    The total size of the mmz
* @retval      0       Sucess
* @retval      Other   Fail
*/
int hudi_mmz_total(hudi_handle handle, int id, size_t *total);

/**
* @brief       Alloc memory from mmz with specific id
* @param[in]   handle  Handle of the instance
* @param[in]   id      The mmz ID
* @param[in]   alignment The address of the allocated memory will be a multiple of alignment, which must be a power of two
* @param[out]  ptr     The allocated memory pointer
* @retval      0       Sucess
* @retval      Other   Fail
*/
int hudi_mmz_memalign(hudi_handle handle, int id, size_t alignment, size_t size, void **ptr);

/**
* @brief       Free the memory allocated by hudi_mmz_memalign()
* @param[in]   handle  Handle of the instance
* @param[in]   id      The mmz ID
* @param[in]   ptr     The mmz memory to free
* @retval      0       Sucess
* @retval      Other   Fail
*/
int hudi_mmz_free(hudi_handle handle, int id, void *ptr);

#ifdef __cplusplus
}
#endif

#endif
