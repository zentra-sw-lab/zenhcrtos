//-----------------------------------------------------------------------
//						Copyright (c) 2025 .						
//						ALL RIGHTS RESERVED						
//-----------------------------------------------------------------------
//FileName: .\h17xx_png_reg.h
//Script Author: BillWhang
//Created On: 2025-10-13
//-----------------------------------------------------------------------

/* PNG Module Register Definitions */

#ifndef __PNG_H__
#define __PNG_H__

//----------------------------------------------------------------------

/* Virtual Address      */
#define VA (0xA0000000)

/* Base Addresses */
#define PNG_BASE (VA + 0x18807000U)

/* Register List */
#define PNG_VER (PNG_BASE + 0x0000)
#define PNG_START_CTRL (PNG_BASE + 0x0004)
#define PNG_FMT_CFG (PNG_BASE + 0x0008)
#define PNG_SWIN_LENS (PNG_BASE + 0x000c)
#define PNG_BYTE_LENS (PNG_BASE + 0x0010)
#define PNG_TB_UPDATE (PNG_BASE + 0x0014)
#define PNG_ADLER32 (PNG_BASE + 0x0020)
#define PNG_DEC_BYTE_LENS (PNG_BASE + 0x0024)
#define PNG_PXL_WH (PNG_BASE + 0x0030)
#define PNG_PXL_PITCH (PNG_BASE + 0x0034)
#define PNG_PXL_START_ADDR (PNG_BASE + 0x0038)
#define PNG_TB_START_ADDR (PNG_BASE + 0x003c)
#define PNG_SWIN_START_ADDR (PNG_BASE + 0x0040)
#define PNG_CKEY_COLOR (PNG_BASE + 0x0050)
#define PNG_BG_COLOR (PNG_BASE + 0x0054)
#define PNG_BS_BIT_OFFSET (PNG_BASE + 0x0060)
#define PNG_BS_BIT_LENS (PNG_BASE + 0x0064)
#define PNG_BS_CFG (PNG_BASE + 0x0068)
#define PNG_HW_BIT_OFFSET (PNG_BASE + 0x006c)
#define PNG_HW_REMAIN_BITS (PNG_BASE + 0x0070)
#define PNG_DEC_INT (PNG_BASE + 0x0080)
#define PNG_DEC_STATUS (PNG_BASE + 0x0084)
#define PNG_CUR_PXL_XY (PNG_BASE + 0x0088)

/* Default Value */
#define PNG_VER_DEFAULT_VAL (0x00000000U)
#define PNG_START_CTRL_DEFAULT_VAL (0x00000000U)
#define PNG_FMT_CFG_DEFAULT_VAL (0x00000000U)
#define PNG_SWIN_LENS_DEFAULT_VAL (0x00000000U)
#define PNG_BYTE_LENS_DEFAULT_VAL (0x00000000U)
#define PNG_TB_UPDATE_DEFAULT_VAL (0x00000000U)
#define PNG_ADLER32_DEFAULT_VAL (0x00000000U)
#define PNG_DEC_BYTE_LENS_DEFAULT_VAL (0x00000000U)
#define PNG_PXL_WH_DEFAULT_VAL (0x00000000U)
#define PNG_PXL_PITCH_DEFAULT_VAL (0x00000000U)
#define PNG_PXL_START_ADDR_DEFAULT_VAL (0x00000000U)
#define PNG_TB_START_ADDR_DEFAULT_VAL (0x00000000U)
#define PNG_SWIN_START_ADDR_DEFAULT_VAL (0x00000000U)
#define PNG_CKEY_COLOR_DEFAULT_VAL (0x00000000U)
#define PNG_BG_COLOR_DEFAULT_VAL (0x00000000U)
#define PNG_BS_BIT_OFFSET_DEFAULT_VAL (0x00000000U)
#define PNG_BS_BIT_LENS_DEFAULT_VAL (0x00000000U)
#define PNG_BS_CFG_DEFAULT_VAL (0x00000000U)
#define PNG_HW_BIT_OFFSET_DEFAULT_VAL (0x00000000U)
#define PNG_HW_REMAIN_BITS_DEFAULT_VAL (0x00000000U)
#define PNG_DEC_INT_DEFAULT_VAL (0x00000000U)
#define PNG_DEC_STATUS_DEFAULT_VAL (0x00000000U)
#define PNG_CUR_PXL_XY_DEFAULT_VAL (0x00000000U)

/* Register Bit Def */
#define VER_ver_offset (0)
#define VER_ver_mask (0xffffffff)
#define START_CTRL_png_next_start_offset (1)
#define START_CTRL_png_next_start_mask (0x1)
#define START_CTRL_png_start_offset (0)
#define START_CTRL_png_start_mask (0x1)
#define FMT_CFG_dither_mode_offset (23)
#define FMT_CFG_dither_mode_mask (0x3)
#define FMT_CFG_dither_en_offset (22)
#define FMT_CFG_dither_en_mask (0x1)
#define FMT_CFG_ckey_en_offset (21)
#define FMT_CFG_ckey_en_mask (0x1)
#define FMT_CFG_clut_en_offset (20)
#define FMT_CFG_clut_en_mask (0x1)
#define FMT_CFG_lz77_only_offset (17)
#define FMT_CFG_lz77_only_mask (0x1)
#define FMT_CFG_compr_mode_offset (16)
#define FMT_CFG_compr_mode_mask (0x1)
#define FMT_CFG_color_type_offset (8)
#define FMT_CFG_color_type_mask (0x7)
#define FMT_CFG_bit_depth_offset (0)
#define FMT_CFG_bit_depth_mask (0x3)
#define SWIN_LENS_slide_win_lens_offset (0)
#define SWIN_LENS_slide_win_lens_mask (0xf)
#define BYTE_LENS_lz77_byte_lens_offset (0)
#define BYTE_LENS_lz77_byte_lens_mask (0xffffffff)
#define TB_UPDATE_plte_table_upd_offset (1)
#define TB_UPDATE_plte_table_upd_mask (0x1)
#define TB_UPDATE_lz77_table_upd_offset (0)
#define TB_UPDATE_lz77_table_upd_mask (0x1)
#define ADLER32_adler_32_offset (0)
#define ADLER32_adler_32_mask (0xffffffff)
#define DEC_BYTE_LENS_dec_byte_lens_offset (0)
#define DEC_BYTE_LENS_dec_byte_lens_mask (0xffffffff)
#define PXL_WH_height_offset (16)
#define PXL_WH_height_mask (0x1fff)
#define PXL_WH_width_offset (0)
#define PXL_WH_width_mask (0x1fff)
#define PXL_PITCH_output_fmt_offset (16)
#define PXL_PITCH_output_fmt_mask (0x7)
#define PXL_PITCH_pic_pitch_offset (0)
#define PXL_PITCH_pic_pitch_mask (0xffff)
#define PXL_START_ADDR_pxl_start_addr_offset (0)
#define PXL_START_ADDR_pxl_start_addr_mask (0xffffffff)
#define TB_START_ADDR_tb_start_addr_offset (5)
#define TB_START_ADDR_tb_start_addr_mask (0x7ffffff)
#define SWIN_START_ADDR_swin_start_addr_offset (5)
#define SWIN_START_ADDR_swin_start_addr_mask (0x7ffffff)
#define CKEY_COLOR_color_red_offset (16)
#define CKEY_COLOR_color_red_mask (0xff)
#define CKEY_COLOR_color_green_offset (8)
#define CKEY_COLOR_color_green_mask (0xff)
#define CKEY_COLOR_color_blue_offset (0)
#define CKEY_COLOR_color_blue_mask (0xff)
#define BG_COLOR_bg_alpha_offset (24)
#define BG_COLOR_bg_alpha_mask (0xff)
#define BG_COLOR_bg_red_offset (16)
#define BG_COLOR_bg_red_mask (0xff)
#define BG_COLOR_bg_green_offset (8)
#define BG_COLOR_bg_green_mask (0xff)
#define BG_COLOR_bg_blue_offset (0)
#define BG_COLOR_bg_blue_mask (0xff)
#define BS_BIT_OFFSET_bs_bit_offset_offset (0)
#define BS_BIT_OFFSET_bs_bit_offset_mask (0xffffffff)
#define BS_BIT_LENS_bs_bit_lens_offset (0)
#define BS_BIT_LENS_bs_bit_lens_mask (0xffffffff)
#define BS_CFG_bs_last_offset (1)
#define BS_CFG_bs_last_mask (0x1)
#define BS_CFG_bs_first_offset (0)
#define BS_CFG_bs_first_mask (0x1)
#define HW_BIT_OFFSET_hw_bs_bit_offset_offset (0)
#define HW_BIT_OFFSET_hw_bs_bit_offset_mask (0xffffffff)
#define HW_REMAIN_BITS_hw_remain_bits_offset (0)
#define HW_REMAIN_BITS_hw_remain_bits_mask (0xffffffff)
#define DEC_INT_lit_end_int_offset (11)
#define DEC_INT_lit_end_int_mask (0x1)
#define DEC_INT_bs_req_int_offset (10)
#define DEC_INT_bs_req_int_mask (0x1)
#define DEC_INT_err_int_offset (9)
#define DEC_INT_err_int_mask (0x1)
#define DEC_INT_finish_int_offset (8)
#define DEC_INT_finish_int_mask (0x1)
#define DEC_INT_lit_end_int_en_offset (3)
#define DEC_INT_lit_end_int_en_mask (0x1)
#define DEC_INT_bs_req_int_en_offset (2)
#define DEC_INT_bs_req_int_en_mask (0x1)
#define DEC_INT_err_int_en_offset (1)
#define DEC_INT_err_int_en_mask (0x1)
#define DEC_INT_finish_int_en_offset (0)
#define DEC_INT_finish_int_en_mask (0x1)
#define DEC_STATUS_wbc_err_offset (19)
#define DEC_STATUS_wbc_err_mask (0x1)
#define DEC_STATUS_flt_err_offset (18)
#define DEC_STATUS_flt_err_mask (0x1)
#define DEC_STATUS_lz77_err_offset (17)
#define DEC_STATUS_lz77_err_mask (0x1)
#define DEC_STATUS_bs_err_offset (16)
#define DEC_STATUS_bs_err_mask (0x1)
#define DEC_STATUS_wbc_busy_offset (6)
#define DEC_STATUS_wbc_busy_mask (0x1)
#define DEC_STATUS_flt_busy_offset (5)
#define DEC_STATUS_flt_busy_mask (0x1)
#define DEC_STATUS_lz77_out_busy_offset (4)
#define DEC_STATUS_lz77_out_busy_mask (0x1)
#define DEC_STATUS_lz77_dec_busy_offset (3)
#define DEC_STATUS_lz77_dec_busy_mask (0x1)
#define DEC_STATUS_bs_busy_offset (2)
#define DEC_STATUS_bs_busy_mask (0x1)
#define DEC_STATUS_tb_upd_busy_offset (1)
#define DEC_STATUS_tb_upd_busy_mask (0x1)
#define DEC_STATUS_png_busy_offset (0)
#define DEC_STATUS_png_busy_mask (0x1)
#define CUR_PXL_XY_cur_pxl_y_offset (16)
#define CUR_PXL_XY_cur_pxl_y_mask (0x1fff)
#define CUR_PXL_XY_cur_pxl_x_offset (0)
#define CUR_PXL_XY_cur_pxl_x_mask (0x1fff)

/* Register Structures */

typedef struct PNG_VER_Reg {
    union {
        volatile uint32_t val; /* 0x0000 */
        struct {
            uint32_t ver : 32;
        } bits;
    };
} PNG_VER_Reg_t;

typedef struct PNG_START_CTRL_Reg {
    union {
        volatile uint32_t val; /* 0x0004 */
        struct {
            uint32_t png_start : 1;
            uint32_t png_next_start : 1;
            uint32_t rsvd_31_2 : 30;
        } bits;
    };
} PNG_START_CTRL_Reg_t;

typedef struct PNG_FMT_CFG_Reg {
    union {
        volatile uint32_t val; /* 0x0008 */
        struct {
            uint32_t bit_depth : 2;
            uint32_t rsvd_7_2 : 6;
            uint32_t color_type : 3;
            uint32_t rsvd_15_11 : 5;
            uint32_t compr_mode : 1;
            uint32_t lz77_only : 1;
            uint32_t rsvd_19_18 : 2;
            uint32_t clut_en : 1;
            uint32_t ckey_en : 1;
            uint32_t dither_en : 1;
            uint32_t dither_mode : 2;
            uint32_t rsvd_31_25 : 7;
        } bits;
    };
} PNG_FMT_CFG_Reg_t;

typedef struct PNG_SWIN_LENS_Reg {
    union {
        volatile uint32_t val; /* 0x000c */
        struct {
            uint32_t slide_win_lens : 4;
            uint32_t rsvd_31_4 : 28;
        } bits;
    };
} PNG_SWIN_LENS_Reg_t;

typedef struct PNG_BYTE_LENS_Reg {
    union {
        volatile uint32_t val; /* 0x0010 */
        struct {
            uint32_t lz77_byte_lens : 32;
        } bits;
    };
} PNG_BYTE_LENS_Reg_t;

typedef struct PNG_TB_UPDATE_Reg {
    union {
        volatile uint32_t val; /* 0x0014 */
        struct {
            uint32_t lz77_table_upd : 1;
            uint32_t plte_table_upd : 1;
            uint32_t rsvd_31_2 : 30;
        } bits;
    };
} PNG_TB_UPDATE_Reg_t;

typedef struct PNG_ADLER32_Reg {
    union {
        volatile uint32_t val; /* 0x0020 */
        struct {
            uint32_t adler_32 : 32;
        } bits;
    };
} PNG_ADLER32_Reg_t;

typedef struct PNG_DEC_BYTE_LENS_Reg {
    union {
        volatile uint32_t val; /* 0x0024 */
        struct {
            uint32_t dec_byte_lens : 32;
        } bits;
    };
} PNG_DEC_BYTE_LENS_Reg_t;

typedef struct PNG_PXL_WH_Reg {
    union {
        volatile uint32_t val; /* 0x0030 */
        struct {
            uint32_t width : 13;
            uint32_t rsvd_15_13 : 3;
            uint32_t height : 13;
            uint32_t rsvd_31_29 : 3;
        } bits;
    };
} PNG_PXL_WH_Reg_t;

typedef struct PNG_PXL_PITCH_Reg {
    union {
        volatile uint32_t val; /* 0x0034 */
        struct {
            uint32_t pic_pitch : 16;
            uint32_t output_fmt : 3;
            uint32_t rsvd_31_19 : 13;
        } bits;
    };
} PNG_PXL_PITCH_Reg_t;

typedef struct PNG_PXL_START_ADDR_Reg {
    union {
        volatile uint32_t val; /* 0x0038 */
        struct {
            uint32_t pxl_start_addr : 32;
        } bits;
    };
} PNG_PXL_START_ADDR_Reg_t;

typedef struct PNG_TB_START_ADDR_Reg {
    union {
        volatile uint32_t val; /* 0x003c */
        struct {
            uint32_t rsvd_4_0 : 5;
            uint32_t tb_start_addr : 27;
        } bits;
    };
} PNG_TB_START_ADDR_Reg_t;

typedef struct PNG_SWIN_START_ADDR_Reg {
    union {
        volatile uint32_t val; /* 0x0040 */
        struct {
            uint32_t rsvd_4_0 : 5;
            uint32_t swin_start_addr : 27;
        } bits;
    };
} PNG_SWIN_START_ADDR_Reg_t;

typedef struct PNG_CKEY_COLOR_Reg {
    union {
        volatile uint32_t val; /* 0x0050 */
        struct {
            uint32_t color_blue : 8;
            uint32_t color_green : 8;
            uint32_t color_red : 8;
            uint32_t rsvd_31_24 : 8;
        } bits;
    };
} PNG_CKEY_COLOR_Reg_t;

typedef struct PNG_BG_COLOR_Reg {
    union {
        volatile uint32_t val; /* 0x0054 */
        struct {
            uint32_t bg_blue : 8;
            uint32_t bg_green : 8;
            uint32_t bg_red : 8;
            uint32_t bg_alpha : 8;
        } bits;
    };
} PNG_BG_COLOR_Reg_t;

typedef struct PNG_BS_BIT_OFFSET_Reg {
    union {
        volatile uint32_t val; /* 0x0060 */
        struct {
            uint32_t bs_bit_offset : 32;
        } bits;
    };
} PNG_BS_BIT_OFFSET_Reg_t;

typedef struct PNG_BS_BIT_LENS_Reg {
    union {
        volatile uint32_t val; /* 0x0064 */
        struct {
            uint32_t bs_bit_lens : 32;
        } bits;
    };
} PNG_BS_BIT_LENS_Reg_t;

typedef struct PNG_BS_CFG_Reg {
    union {
        volatile uint32_t val; /* 0x0068 */
        struct {
            uint32_t bs_first : 1;
            uint32_t bs_last : 1;
            uint32_t rsvd_31_2 : 30;
        } bits;
    };
} PNG_BS_CFG_Reg_t;

typedef struct PNG_HW_BIT_OFFSET_Reg {
    union {
        volatile uint32_t val; /* 0x006c */
        struct {
            uint32_t hw_bs_bit_offset : 32;
        } bits;
    };
} PNG_HW_BIT_OFFSET_Reg_t;

typedef struct PNG_HW_REMAIN_BITS_Reg {
    union {
        volatile uint32_t val; /* 0x0070 */
        struct {
            uint32_t hw_remain_bits : 32;
        } bits;
    };
} PNG_HW_REMAIN_BITS_Reg_t;

typedef struct PNG_DEC_INT_Reg {
    union {
        volatile uint32_t val; /* 0x0080 */
        struct {
            uint32_t finish_int_en : 1;
            uint32_t err_int_en : 1;
            uint32_t bs_req_int_en : 1;
            uint32_t lit_end_int_en : 1;
            uint32_t rsvd_7_4 : 4;
            uint32_t finish_int : 1;
            uint32_t err_int : 1;
            uint32_t bs_req_int : 1;
            uint32_t lit_end_int : 1;
            uint32_t rsvd_31_12 : 20;
        } bits;
    };
} PNG_DEC_INT_Reg_t;

typedef struct PNG_DEC_STATUS_Reg {
    union {
        volatile uint32_t val; /* 0x0084 */
        struct {
            uint32_t png_busy : 1;
            uint32_t tb_upd_busy : 1;
            uint32_t bs_busy : 1;
            uint32_t lz77_dec_busy : 1;
            uint32_t lz77_out_busy : 1;
            uint32_t flt_busy : 1;
            uint32_t wbc_busy : 1;
            uint32_t rsvd_15_7 : 9;
            uint32_t bs_err : 1;
            uint32_t lz77_err : 1;
            uint32_t flt_err : 1;
            uint32_t wbc_err : 1;
            uint32_t rsvd_31_20 : 12;
        } bits;
    };
} PNG_DEC_STATUS_Reg_t;

typedef struct PNG_CUR_PXL_XY_Reg {
    union {
        volatile uint32_t val; /* 0x0088 */
        struct {
            uint32_t cur_pxl_x : 13;
            uint32_t rsvd_15_13 : 3;
            uint32_t cur_pxl_y : 13;
            uint32_t rsvd_31_29 : 3;
        } bits;
    };
} PNG_CUR_PXL_XY_Reg_t;

/* Module Structure */
typedef struct PNG_Module {
    PNG_VER_Reg_t   ver; /* 0x0000 */
    PNG_START_CTRL_Reg_t   start_ctrl; /* 0x0004 */
    PNG_FMT_CFG_Reg_t   fmt_cfg; /* 0x0008 */
    PNG_SWIN_LENS_Reg_t   swin_lens; /* 0x000c */
    PNG_BYTE_LENS_Reg_t   byte_lens; /* 0x0010 */
    PNG_TB_UPDATE_Reg_t   tb_update; /* 0x0014 */
    uint32_t   rsvd_18_1c[2]; /* Reserved */
    PNG_ADLER32_Reg_t   adler32; /* 0x0020 */
    PNG_DEC_BYTE_LENS_Reg_t   dec_byte_lens; /* 0x0024 */
    uint32_t   rsvd_28_2c[2]; /* Reserved */
    PNG_PXL_WH_Reg_t   pxl_wh; /* 0x0030 */
    PNG_PXL_PITCH_Reg_t   pxl_pitch; /* 0x0034 */
    PNG_PXL_START_ADDR_Reg_t   pxl_start_addr; /* 0x0038 */
    PNG_TB_START_ADDR_Reg_t   tb_start_addr; /* 0x003c */
    PNG_SWIN_START_ADDR_Reg_t   swin_start_addr; /* 0x0040 */
    uint32_t   rsvd_44_4c[3]; /* Reserved */
    PNG_CKEY_COLOR_Reg_t   ckey_color; /* 0x0050 */
    PNG_BG_COLOR_Reg_t   bg_color; /* 0x0054 */
    uint32_t   rsvd_58_5c[2]; /* Reserved */
    PNG_BS_BIT_OFFSET_Reg_t   bs_bit_offset; /* 0x0060 */
    PNG_BS_BIT_LENS_Reg_t   bs_bit_lens; /* 0x0064 */
    PNG_BS_CFG_Reg_t   bs_cfg; /* 0x0068 */
    PNG_HW_BIT_OFFSET_Reg_t   hw_bit_offset; /* 0x006c */
    PNG_HW_REMAIN_BITS_Reg_t   hw_remain_bits; /* 0x0070 */
    uint32_t   rsvd_74_7c[3]; /* Reserved */
    PNG_DEC_INT_Reg_t   dec_int; /* 0x0080 */
    PNG_DEC_STATUS_Reg_t   dec_status; /* 0x0084 */
    PNG_CUR_PXL_XY_Reg_t   cur_pxl_xy; /* 0x0088 */
} PNG_Module_t;

//----------------------------------------------------------------------

#endif /* __PNG_H__ */
