/**
 * GCP (Graphics Composition Processor) register structure
 */

#ifndef _GCP_REG_STRUCT_H_
#define _GCP_REG_STRUCT_H_

#include <stdint.h>

#define GCP_PIC_EN_REG				0x4 // 0xB8808004
#define GCP_LUT_BASE_ADDR			0x20 // 0xB8808020
#define GCP_FLT_RGB_UPDATE			0x28 // 0xB8808028


#define GCP_COEF_H_OFFSET			(2002)
#define GCP_COEF_V_OFFSET			(2034)

/* Pixel format definitions */
typedef enum {
	GCP_PXL_FMT_RGB888        = 0x00,
	GCP_PXL_FMT_ARGB8888      = 0x01,
	GCP_PXL_FMT_RGB444        = 0x02,
	GCP_PXL_FMT_ARGB4444      = 0x03,
	GCP_PXL_FMT_RGB555        = 0x04,
	GCP_PXL_FMT_ARGB1555      = 0x05,
	GCP_PXL_FMT_RGB565        = 0x06,
	GCP_PXL_FMT_ARGB2101010   = 0x08,
	GCP_PXL_FMT_RGBA1010102   = 0x09
} gcp_pixel_format_t;

	/* RGB order definitions */
	typedef enum {
	GCP_RGB_ORDER_RGB         = 0x0,  /* RGB or ARGB (B at lower bits) */
	GCP_RGB_ORDER_BGR         = 0x1,  /* BGR or ABGR */
	GCP_RGB_ORDER_RGBA        = 0x2,  /* RGBA */
	GCP_RGB_ORDER_BGRA        = 0x3   /* BGRA */
} gcp_rgb_order_t;

#pragma pack(push, 1)

/**
 * GCP register structure - strictly ordered as per xlsx document
 */
typedef struct {
	/* 0x00: gcp0_ctrl */
	union {
		struct {
			uint32_t reserved0      : 5;   /* [4:0] reserved */
			uint32_t rdma_en        : 1;   /* [5] rdma enable signal */
			uint32_t reserved1       : 4;   /* [9:6] reserved */
			uint32_t intp_en        : 1;   /* [10] interpolation enable signal */
			uint32_t reserved2       : 5;   /* [15:11] reserved */
			uint32_t ccm2_en        : 1;   /* [16] ccm2 module enable signal */
			uint32_t l1d_en         : 1;   /* [17] l1d module enable signal */
			uint32_t reserved3       : 1;   /* [18] reserved */
			uint32_t premult_en     : 1;   /* [19] premult enable signal */
			uint32_t depremult_en   : 1;   /* [20] depremult enable signal */
			uint32_t ckey_en        : 1;   /* [21] ckey module enable signal */
			uint32_t reserved4      : 10;  /* [31:22] reserved */
		} bits;
		uint32_t value;
	} gcp0_ctrl;                          /* 0x00 */

	/* 0x04: Hardware register selection */
	union {
		struct {
			uint32_t reserved       : 31;  /* [30:0] reserved */
			uint32_t hw_reg_sel     : 1;   /* [31] Select which set (sw and hw) */
		} bits;
		uint32_t value;
	} gcp_hw_reg_sel;                     /* 0x04 */

	/* 0x08: gcp_pic_en */
	union {
		struct {
			uint32_t gcp_pic0_en    : 1;   /* [0] pic0 enable */
			uint32_t gcp_pic1_en    : 1;   /* [1] pic1 enable */
			uint32_t gcp_pic2_en    : 1;   /* [2] pic2 enable */
			uint32_t gcp_pic3_en    : 1;   /* [3] pic3 enable */
			uint32_t reserved       : 28;  /* [31:4] reserved */
		} bits;
		uint32_t value;
	} gcp_pic_en;                         /* 0x08 */

	/* 0x0C: gcp0_pxl_fmt */
	union {
		struct {
			uint32_t pic_pxl_fmt    : 6;   /* [5:0] pixel format, view gcp_pixel_format_t */
			uint32_t reserved0      : 2;   /* [7:6] reserved */
			uint32_t pic_rgb_order  : 2;   /* [9:8] RGB order, view gcp_rgb_order_t*/
			uint32_t reserved1      : 6;   /* [15:10] reserved */
			uint32_t gcp0_flt_2x2_en : 1;  /* [16] 0:2x2 1:4x4 */
			uint32_t gcp0_flt_duplicate : 1; /* [17] 0:normal 1:duplicate */
			uint32_t reserved2      : 14;  /* [31:18] reserved */
		} bits;
		uint32_t value;
	} gcp0_pxl_fmt;                       /* 0x0C */

	/* 0x10: gcp0_src_inc */
	union {
		struct {
			uint32_t gcp0_src_hinc  : 16;  /* [15:0] source horizontal increment*/
			uint32_t gcp0_src_vinc  : 16;  /* [31:16] source vertical increment*/
		} bits;
		uint32_t value;
	} gcp0_src_inc;                       /* 0x10 */

	/* 0x14: gcp0_cmb_size */
	union {
		struct {
			uint32_t gcp0_cmb_h     : 12;  /* [11:0] source composition width */
			uint32_t reserved0      : 4;   /* [15:12] reserved */
			uint32_t gcp0_cmb_v     : 12;  /* [27:16] source composition height */
			uint32_t reserved1      : 4;   /* [31:28] reserved */
		} bits;
		uint32_t value;
	} gcp0_cmb_size;                      /* 0x14 */

	/* 0x18: gcp0_cmb_dst_min */
	union {
		struct {
			uint32_t gcp0_cmb_dst_hmin : 12; /* [11:0] composition horizontal start position */
			uint32_t reserved0        : 4;   /* [15:12] reserved */
			uint32_t gcp0_cmb_dst_vmin : 12; /* [27:16] composition vertical start position */
			uint32_t reserved1        : 4;   /* [31:28] reserved */
		} bits;
		uint32_t value;
	} gcp0_cmb_dst_min;                   /* 0x18 */

	/* 0x1C: gcp0_cmb_dst_max */
	union {
		struct {
			uint32_t gcp0_cmb_dst_hmax : 12; /* [11:0] composition horizontal end position */
			uint32_t reserved0        : 4;   /* [15:12] reserved */
			uint32_t gcp0_cmb_dst_vmax : 12; /* [27:16] composition vertical end position */
			uint32_t reserved1        : 4;   /* [31:28] reserved */
		} bits;
		uint32_t value;
	} gcp0_cmb_dst_max;                   /* 0x1C */

	/* 0x20: gcp0_pic0_base */
	uint32_t gcp0_pic0_base;              /* pic0 base address */

	/* 0x24: gcp0_pic0_pitch */
	union {
		struct {
			uint32_t gcp0_pic0_pitch : 16;  /* [15:00] pitch (in bytes) */
			uint32_t reserved        : 16;  /* [31:16] reserved */
		} bits;
		uint32_t value;
	} gcp0_pic0_pitch;                    /* 0x24 */

	/* 0x28: gcp0_pic0_src_ofs */
	union {
		struct {
			uint32_t gcp0_pic0_src_hofs : 14; /* [13:0] pic0 source horizontal offset */
			uint32_t reserved0          : 2;   /* [15:14] reserved */
			uint32_t gcp0_pic0_src_vofs : 14; /* [29:16] pic0 source vertical offset */
			uint32_t reserved1          : 2;   /* [31:30] reserved */
		} bits;
		uint32_t value;
	} gcp0_pic0_src_ofs;                  /* 0x28 */

	/* 0x2C: gcp0_pic0_cmb_vcfg */
	union {
		struct {
			uint32_t gcp0_pic0_cmb_vmin : 12; /* [11:0] pic0 composition vertical start position */
			uint32_t reserved0          : 4;   /* [15:12] reserved */
			uint32_t gcp0_pic0_cmb_vmax : 12; /* [27:16] pic0 composition vertical end position */
			uint32_t reserved1          : 4;   /* [31:28] reserved */
		} bits;
		uint32_t value;
	} gcp0_pic0_cmb_vcfg;                 /* 0x2C */
} gcp_regs_t;

#pragma pack(pop)

struct InterpCoef {
	uint32_t coef[32];
};

struct InterpDesc {
	struct InterpCoef coef_h;
	struct InterpCoef coef_v;
};

/* Register access macro */
#define GCP_REGS ((volatile gcp_regs_t *)GCP_BASE_ADDRESS)

#endif /* _GCP_REG_STRUCT_H_ */
