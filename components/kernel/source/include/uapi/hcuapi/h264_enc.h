#ifndef _HCUAPI_H264_ENC_H_
#define _HCUAPI_H264_ENC_H_
#include <hcuapi/iocbase.h>
#include <stdint.h>
#include <stdbool.h>

#define MAX_BPS_ADJUST 20

typedef enum H264_ENC_QUALITY_TYPE {
	H264_ENC_QUALITY_TYPE_NORMAL,
	H264_ENC_QUALITY_TYPE_LOW_BITRATE,
	H264_ENC_QUALITY_TYPE_HIGH_QUALITY,
	H264_ENC_QUALITY_TYPE_ULTRA_HIGH_QUALITY,
	H264_ENC_QUALITY_TYPE_USER_DEFINE,
	H264_ENC_QUALITY_TYPE_NUM,
} h264_enc_quality_type_e;

typedef struct h264_enc_param {
	int width;                  //<! Width of encoded output image.
	int height;                 //<! Height of encoded output image
	int lumWidthSrc;            //<! Width of source image
	int lumHeightSrc;           //<! Height of source image
	int horOffsetSrc;           //<! Output image horizontal cropping offset
	int verOffsetSrc;           //<! Output image vertical cropping offset
	int outputRateNumer;        //<! Output picture rate numerator
	int outputRateDenom;        //<! Output picture rate denominator
	int inputRateNumer;         //<! Input picture rate numerator
	int inputRateDenom;         //<! Input picture rate denominator
	int level;                  //<! H264 Level
	int hrdConformance;         //<! HRD conformance
	int cpbSize;                //<! HRD Coded Picture Buffer size in bits
	int intraPicRate;           //<! Intra picture rate in frames
	int constIntraPred;         //<! Constrained intra prediction flag
	int disableDeblocking;      //<! Value of disable_deblocking_filter_idc
	int mbRowPerSlice;          //<! Slice size in macroblock rows
	int qpHdr;                  //<! Initial target QP
	int qpMin;                  //<! Minimum frame header QP
	int qpMax;                  //<! Maximum frame header QP
	int bitPerSecond;           //<! target bitrate for rate control
	int picRc;                  //<! Picture rate control
	int mbRc;                   //<! Macroblock rate control
	int picSkip;                //<! Picture skip rate control
	int rotation;               //<! Rotate input image
	int inputFormat;            //<! Input YUV format
	int colorConversion;        //<! RGB to YCbCr color conversion type
	int videoBufferSize;
	int videoRange;             //<! Video signal sample range value in H.264 stream
	int chromaQpOffset;         //<! Chroma QP offset
	int filterOffsetA;          //<! Deblocking filter offset A
	int filterOffsetB;          //<! Deblocking filter offset B
	int trans8x8;               //<! 0=OFF, 1=Adaptive, 2=ON
	int enableCabac;            //<! 0=OFF (CAVLC), 1=ON (CABAC)
	int cabacInitIdc;           //<! Initialization value for CABAC
	int burst;
	int bursttype;
	int quarterPixelMv;         //<! 0=OFF, 1=Adaptive, 2=ON
	int sei;                    //<! Enable SEI messages (buffering period + picture timing)
	int byteStream;             //<! Stream type
	int videoStab;              //<! Enable video stabilization or scene change detection
	int gopLength;              //<! Group Of Pictures length in frames,
	int intraQpDelta;           //<! Intra QP delta
	int fixedIntraQp;           //<! Fixed Intra QP
	int mbQpAdjustment;         //<! MAD based MB QP adjustment
	int iFrameBitsRatioPct;
	int mvPredictor;
	int cirStart;               //<! start:interval for Cyclic Intra Refresh
	int cirInterval;
	int intraSliceMap1;         //<! 32b hex bitmap for forcing slices 0..31
	int intraSliceMap2;         //<! 32b hex bitmap for forcing slices 32..63
	int intraSliceMap3;         //<! 32b hex bitmap for forcing slices 64..95
	int intraAreaEnable;        //<! intraAreaEnable
	int intraAreaTop;           //<! intraAreaTop
	int intraAreaLeft;          //<! intraAreaLeft
	int intraAreaBottom;        //<! intraAreaBottom
	int intraAreaRight;         //<! intraAreaRight
	int roi1AreaEnable;         //<! roi1AreaEnable
	int roi2AreaEnable;         //<! roi2AreaEnable
	int roi1AreaTop;            //<! roi1AreaTop
	int roi1AreaLeft;           //<! roi1AreaLeft
	int roi1AreaBottom;         //<! roi1AreaBottom
	int roi1AreaRight;          //<! roi1AreaRight
	int roi2AreaTop;            //<! roi2AreaTop
	int roi2AreaLeft;           //<! roi2AreaLeft
	int roi2AreaBottom;         //<! roi2AreaBottom
	int roi2AreaRight;          //<! roi2AreaRight
	int roi1DeltaQp;            //<! roi1DeltaQp
	int roi2DeltaQp;            //<! roi2DeltaQp
	int viewMode;               //<! viewMode
	int psnr;                   //<! psnr
	int bpsAdjustFrame[MAX_BPS_ADJUST];
	int bpsAdjustBitrate[MAX_BPS_ADJUST];
	/*
	 * Max bitrate (optional), x264-like VBV maxrate hint.
	 * 0 or DEFAULT(-1): disabled (legacy behaviour).
	 * >0: soft peak cap, enforced in outer shim using MA/inst bytes.
	 */
	int maxBitPerSecond;
	int disablePolicy;    		//<! 1:disable RC policy in drvier.
} h264_enc_param_t;

typedef struct h264_slice_cfg {
	uint8_t enable_low_latency;   //<! 0: frame output, 1: slice low-latency output
	uint32_t slice_count_per_frame; //<! desired slice count per frame, auto-clamped by resolution
} h264_slice_cfg_t;

#endif
