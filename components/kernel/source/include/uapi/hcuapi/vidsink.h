#ifndef _HCUAPI_VIDSINK_H_
#define _HCUAPI_VIDSINK_H_

#include <hcuapi/iocbase.h>
#include <hcuapi/pixfmt.h>
#include <hcuapi/vidmp.h>
#include <hcuapi/dis.h>
#ifdef __HCRTOS__
#include <stdint.h>
#endif

//gamma
enum ColorTransferFunction {
	TRANSFER_FORBIDDEN = 0,
	TRANSFER_BT709 = 1,
	TRANSFER_UNKWOWN = 2,
	TRANSFER_RESEVERD3 = 3,
	TRANSFER_BT470M = 4,
	TRANSFER_BT470BG = 5,
	TRANSFER_SMPTE170M = 6,
	TRANSFER_SMPTE240M = 7,
	TRANSFER_LINEAR = 8,
	TRANSFER_LOG_100 = 9,
	TRANSFER_LOG_316 = 10,
	TRANSFER_IEC61966_2_1 = 13,
};

//matrix
enum ColorMatrixCoeff {
	MATRIX_FORBIDDEN = 0,
	MATRIX_BT709 = 1,
	MATRIX_UNKWOWN = 2,
	MATRIX_RESEVERD3 = 3,
	MATRIX_FCC = 4,
	MATRIX_BT470BG = 5,
	MATRIX_SMPTE170M = 6,
	MATRIX_SMPTE240M = 7,
};

enum ColorRange {
	RANGE_LIMITED = 0,
	RANGE_FULL,
};

struct vframe_info {
	/* pixel format defined in enum AVPixelFormat */
	enum FFPixelFormat pixfmt;

	/* picture width & height */
	int16_t width, height;

	/* original width & height of video source */
	int16_t src_width, src_height;

	/**
	 * this is filled in with a pointer to the locked pixels, appropriately offset by the locked area;
	 * sizeof(pixels[i]) = pitch[i] * height;
	 */
	uint8_t *pixels[4];

	/* this is filled in with the pitch of the locked pixels; the pitch is the length of one row in bytes */
	int pitch[4];

	enum IMG_DIS_MODE mode;

	enum ROTATE_TYPE angle;

	enum MIRROR_TYPE mirror;

	image_effect_t img_effect;

	/*
	 * enable preview
	 */
	struct av_area src_area;
	struct av_area dst_area;
	bool preview_enable;

	/*
	 * back ground effection, default: enable
	 */
	bool bg_disable;

	struct video_transcode_config transcode_config;
	video_pbp_mode_e pbp_mode;
	dis_type_e dis_type;   //!< dis_type_e
	dis_layer_e dis_layer; //!< dis_layer_e

	enum ColorTransferFunction matrix_cofficients;
	enum ColorMatrixCoeff gamma;
	enum ColorRange video_full_range_flag;

	multi_grid_t multi_grid;
};

struct vframe_display_info {
	dis_type_e dis_type;   //!< dis_type_e
	dis_layer_e dis_layer; //!< dis_layer_e
	video_pbp_mode_e pbp_mode;
	int frame_rate;        //!< Hz * 1000
	struct video_transcode_config transcode_config; //!< transcode param
	enum ColorTransferFunction matrix_cofficients;
	enum ColorMatrixCoeff gamma;
	enum ColorRange video_full_range_flag;
};

struct vidsink_dq_proc_t {
	image_effect_t img_effect;
	struct av_area dst_area;  //!< target output param
	struct av_area dst_area_second;  //!< target output param for second screen
	bool preview_enable;      //!< enable target output
	multi_grid_t multi_grid;  //!< play pic support multi grid
	enum ROTATE_TYPE rotate; //!< rotate param for multi grid
	enum MIRROR_TYPE mirror; //!< mirror param for multi grid
};

struct vidsink_dque_info_t {
	struct vframe_display_info dis_info;
	struct vidsink_dq_proc_t process;
	void *hudi_mmz_vbq;
};

struct vidsink_grid_info_t {
	dis_type_e dis_type;
	dis_layer_e dis_layer;
	multi_grid_t multi_grid;
	struct av_area dst_area;
	enum ROTATE_TYPE rotate; //!< rotate param for multi grid
	enum MIRROR_TYPE mirror; //!< mirror param for multi grid
	uint8_t window_index;    //!< current effect index
	struct av_area win_rect; //!< current post-processing area
	uint16_t canvas_w;       //!< canvas width
	uint16_t canvas_h;       //!< canvas height
};

struct vidsink_de_scale_limit_t {
	struct av_area display_area;    //!< input display area in virtual 1920x1080 space
	dis_type_e dis_type;            //!< input display type
	dis_layer_e dis_layer;          //!< input display layer
	struct av_area buffer_max_area; //!< output max DE buffer area in real screen pixels
};

#define VIDSINK_DISPLAY_FRAME		_IOW(VIDSINK_IOCBASE, 0, struct vframe_info)
#define VIDSINK_ENABLE_IMG_EFFECT	_IO(VIDSINK_IOCBASE, 1)
#define VIDSINK_DISABLE_IMG_EFFECT	_IO(VIDSINK_IOCBASE, 2)
#define VIDSINK_DISABLE_IMG_EFFECT2	_IOW(VIDSINK_IOCBASE, 2, struct vframe_display_info)
#define VIDSINK_CHECK_EOS		_IOR(VIDSINK_IOCBASE, 3, int)

#define VIDSINK_DQ_INIT			_IOW(VIDSINK_IOCBASE, 4, struct vidsink_dque_info_t)
#define VIDSINK_DQ_STOP			_IO(VIDSINK_IOCBASE, 5)
#define VIDSINK_GET_GRID_INFO		_IOWR(DIS_IOCBASE, 6, struct vidsink_grid_info_t)
#define VIDSINK_RLS			_IO(VIDSINK_IOCBASE, 7)
#define VIDSINK_GET_DE_SCALE_LIMIT	_IOWR(VIDSINK_IOCBASE, 8, struct vidsink_de_scale_limit_t)

#endif /* _HCUAPI_VIDSINK_H_ */
