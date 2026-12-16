#ifndef _HCUAPI_IMGDEC_H_
#define _HCUAPI_IMGDEC_H_
#include <hcuapi/iocbase.h>
#include <hcuapi/vidmp.h>
#include <stdint.h>

#define IMGDEC_DEVICE_NAME "imgdec"

struct imgdec_config {
	uint32_t codec_id;           /**< codec id */
	uint32_t width;              /**< origin pic width */
	uint32_t height;             /**< origin pic height */
};

struct imgdec_fmt {
	uint32_t desired_buf_length; /**< desired pkt buf length*/
	int desired_scale_factor; /**< desired scale factor: 1 2 4 8*/
	int rotate_mode;          /**< enum ROTATE_TYPE*/
	int mirror_enable;        /**< mirror enable: 0,disable 1,enable*/
};

struct imgdec_que {
	void *buf_que;    /**< use hudi_mmz to get pkt buf*/
	void *input_que;  /**< use hudi_mmz to enque pkt data*/
	void *output_que; /**< use hudi_mmz to deque decoded data*/
};

enum IMGDEC_INPUT_BUFF_FLAGS {
	IMGDEC_IB_DEFAULT = 0, /**< pkt data do not include eos*/
	IMGDEC_IB_EOS     = 1, /**< pkt data include eos*/
};

enum IMGDEC_OUTPUT_BUFF_FLAGS {
	IMGDEC_OB_SUCCESS_FULL_SCREEN = 0, /**< successfully decoded pkt, be show with FULL SCREEN mode*/
	IMGDEC_OB_SUCCESS_REAL_SIZE = 1,   /**< successfully decoded pkt, be show with REAL SIZE mode*/
	IMGDEC_OB_FAIL = -1,               /**< decoding data failed*/
};

#define IMGDEC_INIT				_IOW (IMAGE_IOCBASE, 0, struct imgdec_config)
#define IMGDEC_REQQUES				_IOR (IMAGE_IOCBASE, 1, struct imgdec_que)
#define IMGDEC_SET_FMT				_IOW (IMAGE_IOCBASE, 2, struct imgdec_fmt)
#define IMGDEC_RLS				_IO  (IMAGE_IOCBASE, 3)
#endif
