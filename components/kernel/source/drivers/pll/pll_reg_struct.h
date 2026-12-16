#ifndef __PLL_REG_STRUCT_H__
#define __PLL_REG_STRUCT_H__

#ifndef __KERNEL__
#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>
#endif

typedef volatile struct pll_reg {

	union {
		struct {
			/**
			bitpos: [[0]]
			 */
			uint32_t foutvcopd_core:			1;
			/**
			bitpos: [[1]]
			 */
			uint32_t fout4phasepd_core:			1;
			/**
			bitpos: [[2]]
			 */
			uint32_t foutpostdivpd_core:			1;
			/**
			bitpos: [[3]]
			 */
			uint32_t dsmpd_core:			1;
			/**
			bitpos: [[4]]
			 */
			uint32_t dacpd_core:			1;
			/**
			bitpos: [[5]]
			 */
			uint32_t pd_core:			1;
			/**
			bitpos: [[6]]
			 */
			uint32_t ssg_enable:			1;
			/**
			bitpos: [[7]]
			 */
			uint32_t ip_ctrl_en:			1;
			/**
			bitpos: [[8]]
			 */
			uint32_t ip_add_dec_inv:			1;
			/**
			bitpos: [[9]]
			 */
			uint32_t clksscg_sel:			1;
			uint32_t reserved10:			6;
			/**
			bitpos: [[18:16]]
			 */
			uint32_t postdiv1_core:			3;
			uint32_t reserved19:			1;
			/**
			bitpos: [[22:20]]
			 */
			uint32_t postdiv2_core:			3;
			uint32_t reserved23:			1;
			/**
			bitpos: [[31:24]]
			 */
			uint32_t ssg_conter_tar:			8;
		};
		uint32_t val;
	} ctrl_reg1;	/* REG_PLL_BASE + 0x0 */

	union {
		struct {
			/**
			bitpos: [[23:0]]
			 */
			uint32_t frac_core:			24;
			uint32_t reserved24:			8;
		};
		uint32_t val;
	} ctrl_reg2;	/* REG_PLL_BASE + 0x4 */

	union {
		struct {
			/**
			bitpos: [[5:0]]
			 */
			uint32_t refdiv_core:			6;
			uint32_t reserved6:			10;
			/**
			bitpos: [[27:16]]
			 */
			uint32_t fbdiv_core:			12;
			uint32_t reserved28:			4;
		};
		uint32_t val;
	} ctrl_reg3;	/* REG_PLL_BASE + 0x8 */

	union {
		struct {
			/**
			bitpos: [[23:0]]
			 */
			uint32_t frac_core_add:			24;
			/**
			bitpos: [[31:24]]
			 */
			uint32_t ssg_level_tar:			8;
		};
		uint32_t val;
	} ctrl_reg4;	/* REG_PLL_BASE + 0xc */

} pll_reg_t;

extern pll_reg_t PLL0;

#ifndef __KERNEL__
#ifdef __cplusplus
}
#endif
#endif

#endif  /* __PLL_REG_STRUCT_H__ */
