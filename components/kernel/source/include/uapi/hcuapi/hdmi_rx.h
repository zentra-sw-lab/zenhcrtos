#ifndef __HCUAPI_HDMI_RX_H_
#define __HCUAPI_HDMI_RX_H_

#include <hcuapi/iocbase.h>
#include <hcuapi/kshm.h>
#include <hcuapi/jpeg_enc.h>
#include <hcuapi/dis.h>
#include <hcuapi/viddec.h>
#include <hcuapi/hdmi_cec.h>
#include <hcuapi/videnc.h>
#include <hcuapi/h264_enc.h>

#define EDID_DATA_LEN 256
#define HDCP_KEY_LEN 286

typedef enum HDMI_RX_VIDEO_DATA_PATH {
	HDMI_RX_VIDEO_TO_HDMI_TX,
	HDMI_RX_VIDEO_TO_DE,
	HDMI_RX_VIDEO_TO_OSD,
	HDMI_RX_VIDEO_TO_KSHM,
	HDMI_RX_VIDEO_TO_DE_ROTATE,
	HDMI_RX_VIDEO_TO_DE_AND_KSHM,
	HDMI_RX_VIDEO_TO_DE_ROTATE_AND_KSHM,
} hdmi_rx_video_data_path_e;

#if 0
/*
 * Deprecated
 */
typedef enum HDMI_RX_AUDIO_DATA_PATH {
	HDMI_RX_AUDIO_TO_HDMI_TX,		//<! bypass to hdmi tx
	HDMI_RX_AUDIO_TO_I2SO,			//<! bypass to i2so
	HDMI_RX_AUDIO_TO_SPDIF_OUT,		//<! bypass to spdif out
	HDMI_RX_AUDIO_TO_I2SI,
	HDMI_RX_AUDIO_TO_I2SI_AND_BYPASS_TO_HDMI_TX,
	HDMI_RX_AUDIO_TO_I2SI_AND_I2SO,
	HDMI_RX_AUDIO_TO_SPDIF_IN,
	HDMI_RX_AUDIO_TO_SPDIF_IN_AND_BYPASS_TO_HDMI_TX,
	HDMI_RX_AUDIO_TO_SPDIF_IN_AND_I2SO,
} hdmi_rx_audio_data_path_e;

/*
 * Just for backward compatible
 */
#define HDMI_RX_AUDIO_TO_KSHM				HDMI_RX_AUDIO_TO_I2SI
#define HDMI_RX_AUDIO_TO_KSHM_AND_HDMI_TX		HDMI_RX_AUDIO_TO_I2SI_AND_BYPASS_TO_HDMI_TX
#endif

/*
 * NOTE: All the pathes with 'bypass' are not able to set/adjust the output volume
 */
typedef enum HDMI_RX_AUDIO_DATA_PATH {
	/* bypass output group */
	HDMI_RX_AUDIO_BYPASS_TO_HDMI_TX = 0,		//<! bypass to hdmi tx, CAN NOT control volume
	HDMI_RX_AUDIO_BYPASS_TO_I2SO,			//<! bypass to i2so, CAN NOT control volume
	HDMI_RX_AUDIO_BYPASS_TO_SPDIF_OUT,		//<! bypass to spdif out, CAN NOT control volume
	HDMI_RX_AUDIO_TO_I2SI_THEN_BYPASS_TO_HDMI_TX, //<! bypass to hdmi through i2si, CAN control volume
	HDMI_RX_AUDIO_TO_I2SI_THEN_BYPASS_TO_HDMI_TX_AND_SPDIF_OUT, //<! bypass to spdif through i2si, CAN control volume
	HDMI_RX_AUDIO_BYPASS_TO_HDMI_TX_AND_SPDIF_OUT,

	/* output via i2si dma group, CAN control volume */
	HDMI_RX_AUDIO_TO_I2SI_AND_KSHM = 100,
	HDMI_RX_AUDIO_TO_I2SI_AND_KSHM_AND_BYPASS_TO_HDMI_TX,
	HDMI_RX_AUDIO_TO_I2SI_AND_KSHM_AND_BYPASS_TO_SPDIF_OUT,
	HDMI_RX_AUDIO_TO_I2SI_AND_KSHM_AND_I2SO,
	HDMI_RX_AUDIO_TO_I2SI_AND_KSHM_AND_I2SO_AND_HDMI_TX = HDMI_RX_AUDIO_TO_I2SI_AND_KSHM_AND_I2SO,
	HDMI_RX_AUDIO_TO_I2SI_AND_KSHM_AND_I2SO_AND_HDMI_TX_AND_SPDIF_OUT,
	HDMI_RX_AUDIO_TO_I2SI_AND_I2SO,
	HDMI_RX_AUDIO_TO_I2SI_AND_I2SO_AND_HDMI_TX = HDMI_RX_AUDIO_TO_I2SI_AND_I2SO,
	HDMI_RX_AUDIO_TO_I2SI_AND_I2SO_AND_HDMI_TX_AND_SPDIF_OUT,

	/* output via spdif-in dma group, CAN control volume */
	HDMI_RX_AUDIO_TO_SPDIF_IN_AND_KSHM = 200,
	HDMI_RX_AUDIO_TO_SPDIF_IN_AND_KSHM_AND_BYPASS_TO_HDMI_TX,
	HDMI_RX_AUDIO_TO_SPDIF_IN_AND_KSHM_AND_BYPASS_TO_SPDIF_OUT,
	HDMI_RX_AUDIO_TO_SPDIF_IN_AND_KSHM_AND_I2SO,
	HDMI_RX_AUDIO_TO_SPDIF_IN_AND_KSHM_AND_I2SO_AND_HDMI_TX = HDMI_RX_AUDIO_TO_SPDIF_IN_AND_KSHM_AND_I2SO,
	HDMI_RX_AUDIO_TO_SPDIF_IN_AND_KSHM_AND_I2SO_AND_HDMI_TX_AND_SPDIF_OUT,
	HDMI_RX_AUDIO_TO_SPDIF_IN_AND_I2SO,
	HDMI_RX_AUDIO_TO_SPDIF_IN_AND_I2SO_AND_HDMI_TX = HDMI_RX_AUDIO_TO_SPDIF_IN_AND_I2SO,
	HDMI_RX_AUDIO_TO_SPDIF_IN_AND_I2SO_AND_HDMI_TX_AND_SPDIF_OUT,
	HDMI_RX_AUDIO_DISABLE = 0xFFFF,
} hdmi_rx_audio_data_path_e;

/*
 * Shift for audio input bits. If output bits need more space on new chips,
 * adjust this shift and keep compatibility for output_type encoding.
 */
#define HDMI_RX_AUDIO_INPUT_SHIFT (16u)
#define HDMI_RX_AUDIO_OUTPUT_MASK ((1u << HDMI_RX_AUDIO_INPUT_SHIFT) - 1u)
#define HDMI_RX_AUDIO_INPUT_MASK  (0x7FFFFFFFu & ~HDMI_RX_AUDIO_OUTPUT_MASK)
#define HDMI_RX_AUDIO_INPUT_SHIFTED(v) ((uint32_t)(v) << HDMI_RX_AUDIO_INPUT_SHIFT)

/* audio input / sampling (shifted by HDMI_RX_AUDIO_INPUT_SHIFT in output_type) */
#define AUDIO_INPUT_DIRECT     (0)
#define AUDIO_INPUT_I2SI       (1 << 0)
#define AUDIO_INPUT_I2SIB      (1 << 1)
#define AUDIO_INPUT_SPDIF      (1 << 2)

/* audio output (bits 0-(HDMI_RX_AUDIO_INPUT_SHIFT-1) in output_type) */
#define AUDIO_OUTPUT_BYPASS_TO_HDMI_TX   (1 << 0)   /* hdmi rx -> hdmi tx bypass */
#define AUDIO_OUTPUT_BYPASS_TO_I2SO      (1 << 1)   /* hdmi rx -> i2so bypass */
#define AUDIO_OUTPUT_BYPASS_TO_I2SOB     (1 << 2)   /* hdmi rx -> i2sob bypass */
#define AUDIO_OUTPUT_BYPASS_TO_SPDIF     (1 << 3)   /* hdmi rx -> spdif bypass */
#define AUDIO_OUTPUT_I2SI_BYPASS_TO_I2SO (1 << 4)   /* via i2si -> i2so bypass */
#define AUDIO_OUTPUT_I2SI_BYPASS_TO_SPIDF (1 << 5)  /* via i2si -> i2so+spo bypass, i2so data to spdif */
#define AUDIO_OUTPUT_I2SI_BYPASS_TO_HDMI_TX (1 << 6) /* via i2sib -> i2so bypass (i2so feeds hdmi tx) */
#define AUDIO_OUTPUT_I2SIB_BYPASS_TO_I2SOB  (1 << 7)  /* via i2sib -> i2sob bypass */
#define AUDIO_OUTPUT_I2SIB_BYPASS_TO_SPIDF  (1 << 8)  /* via i2sib -> i2sob+spo bypass */
#define AUDIO_OUTPUT_I2SIB_BYPASS_TO_HDMI_TX (1 << 9) /* via i2sib -> i2sob bypass (i2sob feeds hdmi tx) */
#define AUDIO_OUTPUT_KSHM                (1 << 10)  /* kernel shared memory */
#define AUDIO_OUTPUT_HDMI_TX             (1 << 11)  /* write to audsink -> i2so+hdmi tx */
#define AUDIO_OUTPUT_I2SO                (1 << 12)  /* write to audsink -> /dev/sndC0i2so, also to hdmi tx */
#define AUDIO_OUTPUT_I2SOB               (1 << 13)  /* reserved, not implemented yet */
#define AUDIO_OUTPUT_SPDIF               (1 << 14)  /* need spo; audsink snd_devs includes SPO */

#define HDMI_RX_AUDIO_NEW_FRAMEWORK_FLAG (0x80000000)

/*
 * New output_type bitmask (uint32_t), when (output_type & HDMI_RX_AUDIO_NEW_FRAMEWORK_FLAG):
 *   - bits [0:(HDMI_RX_AUDIO_INPUT_SHIFT-1)]: audio output (AUDIO_OUTPUT_*)
 *   - bits [HDMI_RX_AUDIO_INPUT_SHIFT:30]:   audio input (AUDIO_INPUT_* << HDMI_RX_AUDIO_INPUT_SHIFT)
 *   - bit 31:                                new framework flag
 * Use hdmi_rx_audio_start() with output_type having bit 31 set to dispatch to the new logic.
 */
typedef uint32_t hdmi_rx_audio_data_path_new_t;

/*
 * Helper function to create new framework audio data path.
 * Usage: hdmi_rx_audio_data_path_new_t apath = hdmi_rx_audio_data_path_new(
 *            AUDIO_INPUT_I2SI,
 *            AUDIO_OUTPUT_KSHM | AUDIO_OUTPUT_I2SO);
 */
static inline hdmi_rx_audio_data_path_new_t hdmi_rx_audio_data_path_new(uint32_t input, uint32_t output)
{
    return HDMI_RX_AUDIO_NEW_FRAMEWORK_FLAG | output | HDMI_RX_AUDIO_INPUT_SHIFTED(input);
}

typedef enum HDMI_RX_VIDEO_COLOR_FORMAT {
	HDMI_RX_VIDEO_FORMAT_RGB,
	HDMI_RX_VIDEO_FORMAT_422,
	HDMI_RX_VIDEO_FORMAT_444,
	HDMI_RX_VIDEO_FORMAT_NUM,
} hdmi_rx_video_color_format_e;

typedef enum HDMI_RX_DATA_RANGE {
	HDMI_RX_DATA_RANGE_FULL,		//!< Full range is  [0, 255]
	HDMI_RX_DATA_RANGE_LIMIT,		//!< Limit range is [16,235]
} hdmi_rx_data_range_e;

typedef struct hdmi_rx_video_info {
	enum HDMI_RX_VIDEO_COLOR_FORMAT color_format;
	int width;
	int height;
	hdmi_rx_data_range_e range;
	int frame_rate;
	int b_progressive;
	bool hdcp_onoff;
} hdmi_rx_video_info_t;

enum {
	/* screen: unblanked */
	HDMI_RX_VIDEO_BLANK_UNBLANK,

	/* screen: blanked */
	HDMI_RX_VIDEO_BLANK_NORMAL,
};

typedef struct hdmi_rx_hdcp_key {
	uint8_t hdcp_key[HDCP_KEY_LEN];
	uint8_t b_encrypted;
	uint32_t seed;
} hdmi_rx_hdcp_key_t;

typedef struct hdmi_rx_edid_data {
	uint8_t edid_data[EDID_DATA_LEN];
} hdmi_rx_edid_data_t;

typedef struct hdmi_rx_display_info {
	enum DIS_TYPE dis_type;
	enum DIS_LAYER dis_layer;
} hdmi_rx_display_info_t;

/*
 * HDMI_RX_GET_BBD_INFO — retrieve detected black-border thicknesses.
 *
 *  Returns struct hdmi_rx_bbd_info holding the four border widths
 *  (top / bottom / left / right) in pixels.  Must be called after
 *  VIN has been started and WBC / BBD has been enabled via
 *  vin_api_set_wbc_enable().
 *
 *  The detection itself is synchronous and blocking; it typically
 *  takes log2(max(w,h)) frames (~10–12 frames at 1080p).
 */
struct hdmi_rx_bbd_info {
	uint32_t border_top;    // top border thickness in pixels
	uint32_t border_bottom; // bottom border thickness in pixels
	uint32_t border_left;   // left border thickness in pixels
	uint32_t border_right;  // right border thickness in pixels

	bool v_screen; // Portrait set TRUE , Landscape set FALSE
};


#define HDMI_RX_START				_IO (HDMI_RX_IOCBASE, 0)
#define HDMI_RX_STOP				_IO (HDMI_RX_IOCBASE, 1)
#define HDMI_RX_SET_VIDEO_DATA_PATH		_IO(HDMI_RX_IOCBASE, 2)
#define HDMI_RX_SET_AUDIO_DATA_PATH		_IO(HDMI_RX_IOCBASE, 3)
#define HDMI_RX_VIDEO_KSHM_ACCESS		_IOR(HDMI_RX_IOCBASE, 4, struct kshm_info)
#define HDMI_RX_AUDIO_KSHM_ACCESS		_IOR(HDMI_RX_IOCBASE, 5, struct kshm_info)
#define HDMI_RX_SET_VIDEO_ROTATE_MODE		_IO (HDMI_RX_IOCBASE, 6)
#define HDMI_RX_SET_VIDEO_STOP_MODE		_IO (HDMI_RX_IOCBASE, 7) //<! param: Keep last frame: 1, Black screen: 0

#define HDMI_RX_NOTIFY_CONNECT			_IO (HDMI_RX_IOCBASE, 8)
#define HDMI_RX_NOTIFY_DISCONNECT		_IO (HDMI_RX_IOCBASE, 9)

#define HDMI_RX_GET_VIDEO_INFO			_IOR(HDMI_RX_IOCBASE, 10, struct hdmi_rx_video_info)
#define HDMI_RX_VIDEO_BLANK			_IO (HDMI_RX_IOCBASE, 11) //<! param: HDMI_RX_VIDEO_BLANK_*
#define HDMI_RX_NOTIFY_ERR_INPUT		_IO (HDMI_RX_IOCBASE, 12)
#define HDMI_RX_SET_HDCP_KEY			_IOW(HDMI_RX_IOCBASE, 13, struct hdmi_rx_hdcp_key)
/*
 * HDMI_RX_SET_VIDEO_MIRROR_MODE is only valid when
 * VPATH       = HDMI_RX_VIDEO_TO_DE_ROTATE or HDMI_RX_VIDEO_TO_DE_ROTATE_AND_KSHM
 * MIRROR_TYPE = MIRROR_TYPE_LEFTRIGHT
 *
 * In the other cases, HDMI_RX_SET_VIDEO_MIRROR_MODE is invalid and will won't take effect
 */
#define HDMI_RX_SET_VIDEO_MIRROR_MODE		_IO (HDMI_RX_IOCBASE, 14)
#define HDMI_RX_SET_EDID			_IOW(HDMI_RX_IOCBASE, 15, struct hdmi_rx_edid_data)
#define HDMI_RX_SET_BUF_YUV2RGB_ONOFF		_IO (HDMI_RX_IOCBASE, 16) //<! param: On: 1, Off: 0
#define HDMI_RX_SET_VIDEO_ENC_QUALITY		_IO (HDMI_RX_IOCBASE, 17) //<! param: jpeg_enc_quality_type_e
#define HDMI_RX_PAUSE				_IO (HDMI_RX_IOCBASE, 18) //<! Keep the HDMI RX connection, but don't receive data
#define HDMI_RX_RESUME				_IO (HDMI_RX_IOCBASE, 19) //<! Resume receiving data from HDMI RX if the interface is paused. It is faster

/*
 * if HDMI_RX_SET_VIDEO_ENC_QUALITY is JPEG_ENC_QUALITY_TYPE_USER_DEFINE,
 * need use this api to set enc quant table
*/
#define HDMI_RX_SET_ENC_QUANT			_IOW(HDMI_RX_IOCBASE, 20, struct jpeg_enc_quant)

#define HDMI_RX_GET_ENC_FRAMERATE		_IOR(HDMI_RX_IOCBASE, 22, uint32_t)
#define HDMI_RX_SET_DISPLAY_INFO		_IOW(HDMI_RX_IOCBASE, 23, struct hdmi_rx_display_info)
#define HDMI_RX_SET_DISPLAY_RECT		_IOW(HDMI_RX_IOCBASE, 24, struct vdec_dis_rect)
#define HDMI_RX_SET_PBP_MODE			_IO (HDMI_RX_IOCBASE, 25) //<! param: enum VIDEO_PBP_MODE
#define HDMI_RX_NOTIFY_EQ_RESULT		_IO (HDMI_RX_IOCBASE, 27)
#define HDMI_RX_SET_REC_SAMPLERATE		_IO (HDMI_RX_IOCBASE, 28) //<! param: record samplerate
#define HDMI_RX_CHANGE_AUDIO_DATA_PATH		_IO (HDMI_RX_IOCBASE, 29) //<! param: enum HDMI_RX_AUDIO_DATA_PATH
#define HDMI_RX_SET_WM_PARAM			_IOW(HDMI_RX_IOCBASE, 30, struct wm_param)
#define HDMI_RX_SET_VIDEO_MULTI_SCREEN		_IO (HDMI_RX_IOCBASE, 31) //<! param: enum VIDEO_PBP_SCREEN
#define HDMI_RX_SET_DISPLAY_RECT_EXTENTION	_IOW(HDMI_RX_IOCBASE, 32, struct vdec_de_dis_rect)
#define HDMI_RX_SET_PORT			_IO (HDMI_RX_IOCBASE, 33) //<! param: port
#define HDMI_RX_SET_ENC_TYPE			_IO (HDMI_RX_IOCBASE, 34) //<! param: videnc_type_e
#define HDMI_RX_SET_OUTPUT_COLOR_FORMAT		_IO (HDMI_RX_IOCBASE, 35) //<! param: vin_color_fmt_e
#define HDMI_RX_SET_H264_ENC_PARAM		_IOW(HDMI_RX_IOCBASE, 36, struct h264_enc_param) //<! param: h264_enc_param_t
#define HDMI_RX_GET_H264_ENC_PARAM		_IOR(HDMI_RX_IOCBASE, 37, struct h264_enc_param) //<! param: h264_enc_param_t
#define HDMI_RX_REQUEST_H264_IDR		_IO (HDMI_RX_IOCBASE, 38) //<! next encoded picture as I/IDR
#define HDMI_RX_SET_H264_SLICE_CFG		_IOW(HDMI_RX_IOCBASE, 39, struct h264_slice_cfg) //<! param: h264_slice_cfg_t

#define HDMI_RX_GET_BBD_INFO _IOR(HDMI_RX_IOCBASE, 40, struct hdmi_rx_bbd_info) //<! param: struct hdmi_rx_bbd_info* — border_top/bottom/left/right(px) + v_screen;
#define HDMI_RX_SET_WBC_ENABLE _IOW(HDMI_RX_IOCBASE, 41, uint8_t) //<! enable/disable WBC & DPU meta(BBD0~3/Y-hist/S-hist); 0=disable, non-zero=enable;
#define AVEVENT_HDMI_RX_BBD_CHANGED		_IO  (HDMI_RX_IOCBASE,  42)
#define AVEVENT_HDMI_RX_RES_CHANGED		_IO  (HDMI_RX_IOCBASE,  43)

#endif /* __HCUAPI_HDMI_RX_H_ */
