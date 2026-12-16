#ifndef __VCP1_REG_H__
#define __VCP1_REG_H__

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>

/* VCP1 Register Base Address */
#define VCP1_PIC_EN_REG            0x4 // 0xB8808004

/* Pixel Format Definition */
typedef enum {
	PXL_FMT_RGB888 = 0x00,
	PXL_FMT_ARGB8888 = 0x01,
	PXL_FMT_RGB444 = 0x02,
	PXL_FMT_ARGB4444 = 0x03,
	PXL_FMT_RGB555 = 0x04,
	PXL_FMT_ARGB1555 = 0x05,
	PXL_FMT_RGB565 = 0x06,
	PXL_FMT_RESERVED1 = 0x07,
	PXL_FMT_ARGB2101010 = 0x08,
	PXL_FMT_RGBA1010102 = 0x09,
	PXL_FMT_YUV888_RASTER = 0x10,
	PXL_FMT_YUV8888_RASTER = 0x11,
	PXL_FMT_YUV101010_RASTER = 0x13,
	PXL_FMT_YUYV422_RASTER = 0x15,
	PXL_FMT_YUV444_SEMIPLANAR = 0x18,
	PXL_FMT_YUV422_SEMIPLANAR = 0x19,
	PXL_FMT_YUV420_SEMIPLANAR = 0x1A,
	PXL_FMT_BLOCK_32x16_420 = 0x20,
	PXL_FMT_BLOCK_16x32_422 = 0x24,
	PXL_FMT_BLOCK_16x32_411 = 0x25,
	PXL_FMT_BLOCK_16x32_420 = 0x26,
	PXL_FMT_BLOCK_16x4_COMP_8B = 0x28,
	PXL_FMT_BLOCK_16x4_COMP_10B = 0x29
} vcp1_pixel_format_t;


/* Register Structure Definition */
typedef struct {
	/* 0x00: VCP1 Control Register */
	union {
		struct {
			uint32_t ksc_en           : 1;  /* [0] 4-point keystone correction enable */
			uint32_t ctm_en           : 1;  /* [1] Coordinate transformation enable */
			uint32_t ctm_divider_en   : 1;  /* [2] Coordinate transformation divider enable */
			uint32_t cac_en           : 1;  /* [3] Pixel cache enable */
			uint32_t cbuf_share_en    : 1;  /* [4] */
			uint32_t rdma_en          : 1;  /* [5] RDMA enable */
			uint32_t rdma_cache_en    : 1;  /* [6] RDMA cache enable */
			uint32_t rdma_4line_en    : 1;  /* [7] RDMA read 4 lines each time */
			uint32_t s2d_en           : 1;  /* [8] S2D filter enable */
			uint32_t s1d_en           : 1;  /* [9] S1D filter enable */
			uint32_t intp_en          : 1;  /* [10] Interpolation switch enable */
			uint32_t csc_en           : 1;  /* [11] CSC module gamut conversion enable */
			uint32_t csc_stat_en      : 1;  /* [12] CSC module statistics function enable */
			uint32_t dci_en           : 1;  /* [13] DCI module enable */
			uint32_t ccm1_en          : 1;  /* [14] CCM1 module enable */
			uint32_t l3d_en           : 1;  /* [15] L3D module enable */
			uint32_t ccm2_en          : 1;  /* [16] CCM2 module enable */
			uint32_t l1d_en           : 1;  /* [17] L1D module enable */
			uint32_t grm_en           : 1;  /* [18] GRM2 module enable */
			uint32_t premult_en       : 1;  /* [19] Premult enable */
			uint32_t depremult_en     : 1;  /* [20] Depremult enable */
			uint32_t ckey_en          : 1;  /* [21] CKEY module enable */
			uint32_t reserved_31_22   :10;  /* [31:22] Reserved bits */
		} bits;
		uint32_t value;
	} vcp1_ctrl;
} vcp1_reg_t;

#ifdef __cplusplus
}
#endif

#endif /* __VCP1_REG_H__ */