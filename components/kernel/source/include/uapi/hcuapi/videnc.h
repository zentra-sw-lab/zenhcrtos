#ifndef _HCUAPI_VIDENC_H_
#define _HCUAPI_VIDENC_H_
#include <hcuapi/iocbase.h>
#include "jpeg_enc.h"
#include "h264_enc.h"

#define OUTPUT_BUF_CNT 2
typedef enum _E_VIDENC_TYPE_ {
	VIDENC_TYPE_JPEG,
	VIDENC_TYPE_H264,
} videnc_type_e;

typedef union videnc_param {
	h264_enc_param_t h264enc_param;
	jpeg_enc_param_t jpegenc_param;
} videnc_param_t;

typedef struct videnc_buf_info {
	uint32_t input_buf_y_addr;
	uint32_t input_buf_u_addr;
	uint32_t input_buf_v_addr;
	uint32_t output_buf_addr;
	uint32_t output_buf_size;
	uint32_t output_stream_len;
} videnc_buf_info_t;

typedef struct videnc_req_buf_info {
	uint32_t buf_cnt;
	uint32_t buf_size;
	uint32_t buf_addr[OUTPUT_BUF_CNT];
} videnc_req_buf_info_t;

typedef struct videnc_quant_tbl {
	uint8_t dec_quant_y[64];
	uint8_t dec_quant_c[64];
	uint16_t enc_quant_y[64];
	uint16_t enc_quant_c[64];
} videnc_quant_tbl_t;

typedef struct videnc_h264_slice_cfg {
	h264_slice_cfg_t slice_cfg;
	uint32_t video_kshm_handle; //<! opaque kernel kshm handle, set by in-kernel caller
} videnc_h264_slice_cfg_t;

#define VIDENC_START			_IOW (VIDEO_ENC_IOCBASE, 0, union videnc_param)
#define VIDENC_STOP			_IO  (VIDEO_ENC_IOCBASE, 1)
#define VIDENC_ENC_FRAME		_IOWR(VIDEO_ENC_IOCBASE, 2, struct videnc_buf_info)
#define VIDENC_REQ_OUT_BUF		_IOWR(VIDEO_ENC_IOCBASE, 3, struct videnc_req_buf_info)
#define VIDENC_SET_QUANT_TBL		_IOW (VIDEO_ENC_IOCBASE, 4, struct videnc_quant_tbl)
#define VIDENC_SET_PARAM		_IOW (VIDEO_ENC_IOCBASE, 5, union videnc_param)
#define VIDENC_GET_PARAM		_IOR (VIDEO_ENC_IOCBASE, 6, union videnc_param)
#define VIDENC_REQUEST_H264_IDR		_IO  (VIDEO_ENC_IOCBASE, 7)
#define VIDENC_SET_H264_SLICE_CFG	_IOW (VIDEO_ENC_IOCBASE, 8, struct videnc_h264_slice_cfg)

#endif
