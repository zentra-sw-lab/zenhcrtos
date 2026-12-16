#ifndef __1700_PWM_REG_STRUCT_H__
#define __1700_PWM_REG_STRUCT_H__

#ifndef __KERNEL__
#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>
#endif

typedef volatile struct _reg {

	union {
		struct {
			/**
			bitpos: [[7:0]]
			 */
			uint8_t comple_out_en:			8;
			/**
			bitpos: [[15:8]]
			 */
			uint8_t group_pair_en:			8;
			/**
			bitpos: [[23:16]]
			 */
			uint8_t dc_motor_en:			8;
			/**
			bitpos: [[31:24]]
			 */
			uint8_t step_motor_en:			8;
		};
		uint32_t val;
	} pwm_mode0;	/* REG_PWM_BASE + 0x0 */

	union {
		struct {
			/**
			bitpos: [[0]]
			 */
			uint8_t stepm0_step_mode:			1;
			/**
			bitpos: [[1]]
			 */
			uint8_t stepm1_step_mode:			1;

			uint32_t reserved_4:				6;
			/**
			bitpos: [[15:8]]
			 */
			uint8_t input_det_en:			8;
			/**
			bitpos: [[23:16]]
			 */
			uint8_t pwm_clk_en:			8;
			/**
			bitpos: [[31:24]]
			 */
			uint8_t pwm_out_sel:			8;
		};
		uint32_t val;
	} pwm_mode1;	/* REG_PWM_BASE + 0x4 */

	union {
		struct {
			/**
			bitpos: [[0]]
			 */
			uint8_t stepm_en:			1;
			/**
			bitpos: [[1]]
			 */
			uint8_t reserved0:			1;
			/**
			bitpos: [[2]]
			 */
			uint8_t dcm_en:				1;
			/**
			bitpos: [[3]]
			 */
			uint8_t reserved1:			1;
			/**
			bitpos: [[4]]
			 */
			uint8_t reserved2:			1;
			/**
			bitpos: [[5]]
			 */
			uint8_t reserved3:			1;

			uint32_t reserved:			26;
		};
		uint32_t val;
	} pwm_mode2;	/* REG_PWM_BASE + 0x8 */

	union {
		struct {
			uint8_t stepm_clk_sel:			3;
			uint32_t reserved0:			5;

			uint8_t dcm_clk_sel:			3;
			uint32_t reserved2:			21;
		};
		uint32_t val;
	} pwm_mode3;	/* REG_PWM_BASE + 0xc */

	union {
		struct {
			/**
			bitpos: [[0]]
			 */
			uint32_t pwm_en:			1;
			uint32_t reserved25:			15;
			uint32_t pwm_in0_sel:			4;
			uint32_t pwm_in1_sel:			4;
			uint32_t reserved8:			8;
		};
		uint32_t val;
	} pwm_con;	/* REG_PWM_BASE + 0x10 */

	union {
		struct {
			/**
			bitpos: [[0]]
			 */
			uint8_t pwm_en:			1;
			uint8_t reserved1:			3;
			/**
			bitpos: [[4]]
			 */
			uint8_t pwm_pol:			1;
			uint8_t reserved5:			3;
		};
		uint8_t val;
	} pwm_en[8];	/* REG_PWM_BASE + 0x14 */

	union {
		struct {
			/**
			bitpos: [[0]]
			 */
			uint16_t pwm_out_mode:			1;
			uint16_t reserved1:			7;
			/**
			bitpos: [[8]]
			 */
			uint16_t pwm_pul_mode_str:			1;
			uint16_t reserved9:			7;
		};
		uint16_t val;
	} pwm_mode[8];	/* REG_PWM_BASE + 0x1c */

#if 0
	uint16_t reserved_1e; /* REG_PWM_BASE + 0x1e */
	uint32_t reserved_20; /* REG_PWM_BASE + 0x20 */
	uint32_t reserved_24; /* REG_PWM_BASE + 0x24 */
	uint32_t reserved_28; /* REG_PWM_BASE + 0x28 */
#endif

	union {
		struct {
			/**
			bitpos: [[15:0]]
			 */
			uint16_t pwm_pul_num:			16;
		};
		uint16_t val;
	} pwm_pul_num[8];	/* REG_PWM_BASE + 0x2c */

#if 0
	uint16_t reserved_2e; /* REG_PWM_BASE + 0x2e */
	uint32_t reserved_30; /* REG_PWM_BASE + 0x30 */
	uint32_t reserved_34; /* REG_PWM_BASE + 0x34 */
	uint32_t reserved_38; /* REG_PWM_BASE + 0x38 */
#endif

	union {
		struct {
			/**
			bitpos: [[15:0]]
			 */
			uint32_t pwm_cyc:			16;
			/**
			bitpos: [[31:16]]
			 */
			uint32_t pwm_clksel:			16;
		};
		uint32_t val;
	} pwm_frquency[8];	/* REG_PWM_BASE + 0x3c */

	union {
		struct {
			/**
			bitpos: [[15:0]]
			 */
			uint16_t pwm_h_lvl_w:			16;
		};
		uint16_t val;
	} pwm_pulse_width[8];	/* REG_PWM_BASE + 0x5c */

	union {
		struct {
			/**
			bitpos: [[0]]
			 */
			uint32_t pwm0_clk_sel:			1;
			/**
			bitpos: [[1]]
			 */
			uint32_t pwm1_clk_sel:			1;
			/**
			bitpos: [[2]]
			 */
			uint32_t pwm2_clk_sel:			1;
			/**
			bitpos: [[3]]
			 */
			uint32_t pwm3_clk_sel:			1;
			/**
			bitpos: [[4]]
			 */
			uint32_t pwm4_clk_sel:			1;
			/**
			bitpos: [[5]]
			 */
			uint32_t pwm5_clk_sel:			1;
			/**
			bitpos: [[6]]
			 */
			uint32_t pwm6_clk_sel:			1;
			/**
			bitpos: [[7]]
			 */
			uint32_t pwm7_clk_sel:			1;
			uint32_t reserved8:			24;
		};
		uint32_t val;
	} pwm_clk_sel;	/* REG_PWM_BASE + 0x6c */

	union {
		struct {
			/**
			bitpos: [[7:0]]
			 */
			uint8_t stepm_pwm_out0_sel:			8;
			/**
			bitpos: [[15:8]]
			 */
			uint8_t stepm_pwm_out1_sel:			8;
			/**
			bitpos: [[23:16]]
			 */
			uint8_t stepm_pwm_out2_sel:			8;
			/**
			bitpos: [[31:24]]
			 */
			uint8_t stepm_pwm_out3_sel:			8;
		};
		uint8_t stepm_pwm_out_sel[4];
//		uint32_t val;
	} stepm_pwm_out_sel;	/* REG_PWM_BASE + 0x70*/

	uint32_t reserved_74;

	union {
		struct {
			/**
			bitpos: [[7:0]]
			 */
			uint8_t dcm_pwm_out0_sel:			8;
			/**
			bitpos: [[15:8]]
			 */
			uint8_t dcm_pwm_out1_sel:			8;
		};
		uint16_t val;
	} dcm_pwm_out_sel;	/* REG_PWM_BASE + 0x78 */

	uint16_t reserved_7a[3];	/* REG_PWM_BASE + 0x7a - 0x7C */

	union {
		struct {
			/**
			bitpos: [[31:0]]
			 */
			uint32_t stepm_gap_time:			32;
		};
		uint32_t val;
	} pwm_gap_time;	/* REG_PWM_BASE + 0x80*/

	uint8_t reserved_84;	/* REG_PWM_BASE + 0x84 */

	union {
		struct {
			/**
			bitpos: [[31:0]]
			 */
			uint32_t stepm_delay_time:			32;
		};
		uint32_t val;
	} pwm_delay_time; /* REG_PWM_BASE + 0x88 */

	uint8_t reserved_8c;	/* REG_PWM_BASE + 0x8c */

	union {
		struct {
			/**
			bitpos: [[1:0]]
			 */
			uint32_t stepm_toggle_mode:			2;
			uint32_t reserved0:				6;
			/**
			bitpos: [[8]]
			 */
			uint32_t dcm_toggle_mode:			2;
			uint32_t reserved2:				12;

		};
		uint32_t val;
	} pwm_motor_toggle_mode;	/* REG_PWM_BASE + 0x90 */

	union {
		struct {
			/**
			bitpos: [[8]]
			 */
			uint32_t forward_en:			1;
			/**
			bitpos: [[9]]
			 */
			uint32_t reverse_en:			1;
			/**
			bitpos: [[10]]
			 */
			uint32_t standby_en:			1;
			/**
			bitpos: [[11]]
			 */
			uint32_t brake_en:			1;
			uint32_t reserved12:			4;
			/**
			bitpos: [[16]]
			 */
			uint32_t restart_en:			1;
			uint32_t reserved17:			7;
			/**
			bitpos: [[24]]
			 */
			uint32_t start_en:			1;
			uint32_t reserved25:			7;
		};
		uint32_t val;
	} stepm_pwm_motor_mode;	/* REG_PWM_BASE + 0x94 */

	uint32_t reserved_98;	/* REG_PWM_BASE + 0x98 */

	union {
		struct {
			/**
			bitpos: [[8]]
			 */
			uint32_t forward_en:			1;
			/**
			bitpos: [[9]]
			 */
			uint32_t reverse_en:			1;
			/**
			bitpos: [[10]]
			 */
			uint32_t standby_en:			1;
			/**
			bitpos: [[11]]
			 */
			uint32_t brake_en:			1;
			uint32_t reserved12:			4;
			/**
			bitpos: [[16]]
			 */
			uint32_t restart_en:			1;
			uint32_t reserved17:			7;
			/**
			bitpos: [[24]]
			 */
			uint32_t start_en:			1;
			uint32_t reserved25:			7;
		};
		uint32_t val;
	} dcm_pwm_motor_mode;	/* REG_PWM_BASE + 0x9c */

	uint32_t reserved_a0[3];	/* REG_PWM_BASE + 0xa0 & 0xa4 & 0xa8 */

	union {
		struct {
			/**
			bitpos: [[7:0]]
			 */
			uint8_t step:			8;
		};
		uint8_t val;
	} stepm_pwm_rotation_sequence[8];	/* REG_PWM_BASE + 0xac & 0xb0 */

	union {
		struct {
			/**
			bitpos: [[7:0]]
			 */
			uint8_t step:			8;
		};
		uint8_t val;
	} stepm1_pwm_rotation_sequence[8];	/* REG_PWM_BASE + 0xb4 & 0xb8 */

	union {
		struct {
			/**
			bitpos: [[31:0]]
			 */
			uint32_t stepm_step_cnt:			32;
		};
		uint32_t val;
	} stepm_pwm_step_counter;	/* REG_PWM_BASE + 0xbc */

	uint32_t reserved_c0;	/* REG_PWM_BASE + 0xc0 */

	union {
		struct {
			/**
			bitpos: [[31:0]]
			 */
			uint32_t stepm_reload_time:			32;
		};
		uint32_t val;
	} stepm_pwm_reload_time;	/* REG_PWM_BASE + 0xc4 */

	uint32_t reserved_c8;	/* REG_PWM_BASE + 0xc8 */

	union {
		struct {
			/**
			bitpos: [[31:0]]
			 */
			uint32_t dcm_step_cnt:			32;
		};
		uint32_t val;
	} dcm_pwm_step_counter;	/* REG_PWM_BASE + 0xcc */

	union {
		struct {
			uint8_t pwm_cp_out0_sel: 			4;
			uint8_t pwm_cp_out1_sel: 			4;
		};

		uint8_t val;
	} pwm_cp_out_sel[2];	/* REG_PWM_BASE + 0xd0 + 0xd1 */

	union {
		struct {
			uint8_t pwm_cp_clk_sel: 			3;
			uint8_t reserved0:				5;
		};

		uint8_t val;
	} pwm_cp_clk_sel[2];	/* REG_PWM_BASE + 0xd2 + 0xd3 */

	union {
		struct {
			uint16_t pwm_cp_cyc: 			16;
		};

		uint16_t val;
	} pwm_cp_cyc[2];	/* REG_PWM_BASE + 0xd4 */

	union {
		struct {
			uint16_t pwm_cp_h_lvl_w: 			16;
		};

		uint16_t val;
	} pwm_cp_h_lvl_w[2];	/* REG_PWM_BASE + 0xd8 */

	union {
		struct {
			uint32_t pwm_grp_en:			1;
			uint32_t Reserve:			7;
			uint32_t pwm_grp_clk_sel:		3;
			uint32_t Reserve1:			5;
			uint32_t pwm_grp_out0_sel:		4;
			uint32_t pwm_grp_out1_sel:		4;
			uint32_t pwm_grp_out2_sel:		4;
			uint32_t pwm_grp_out3_sel:		4;
		};
		uint32_t val;
	} pwm_group_en;	/* REG_PWM_BASE + 0xdc */

	union {
		struct {
			/**
			bitpos: [[0]]
			 */
			uint8_t pwm_cp_pair_en:			1;
			uint8_t reserved1:			3;
			/**
			bitpos: [[4]]
			 */
			uint8_t pwm_cp_death_time_en:			1;
			uint8_t reserved5:			3;
		};
		uint8_t val;
	} pwm_complementary_output_pair[2];	/* REG_PWM_BASE + 0xe0 ~ 0xe1*/

	union {
		struct {
			/**
			bitpos: [[0]]
			 */
			uint8_t pwm_cp_brake_en:			1;
			uint8_t reserved1:			3;
			/**
			bitpos: [[4]]
			 */
			uint8_t pwm_cp_brake_pol:			1;
			uint8_t reserved5:			3;
		};
		uint8_t val;
	} pwm_cp_brake[2];	/* REG_PWM_BASE + 0xe2 ~ 0xe3*/

	union {
		struct {
			/**
			bitpos: [[7:0]]
			 */
			uint8_t pwm_death_time:			8;
		};
		uint8_t val;
	} pwm_death_period[2];	/* REG_PWM_BASE + 0xe4 */

	uint8_t reserved_e6;	/* REG_PWM_BASE + 0xe6 */
	uint8_t reserved_e7;	/* REG_PWM_BASE + 0xe7 */

	union {
		struct {
			/**
			bitpos: [[15:0]]
			 */
			uint16_t pwm_grp_phs_ofst:			16;
		};
		uint16_t val;
	} pwm_phase_offset[4];	/* REG_PWM_BASE + 0xe8 */

	union {
		struct {
			uint16_t pwm_grp_cyc:				16;
			uint16_t pwm_grp_h_lvl_w:			16;
		};
		uint32_t val;
	} pwm_group_set;	/* REG_PWM_BASE + 0xf0 */

	uint32_t reserved_f4;	/* REG_PWM_BASE + 0xf4 */

	uint32_t reserved_f8;	/* REG_PWM_BASE + 0xf8 */

	union {
		struct {
			/**
			bitpos: [[0]]
			 */
			uint32_t pwm0_inout_sel:			1;
			/**
			bitpos: [[1]]
			 */
			uint32_t pwm1_inout_sel:			1;
			/**
			bitpos: [[2]]
			 */
			uint32_t pwm2_inout_sel:			1;
			/**
			bitpos: [[3]]
			 */
			uint32_t pwm3_inout_sel:			1;
			/**
			bitpos: [[4]]
			 */
			uint32_t pwm4_inout_sel:			1;
			/**
			bitpos: [[5]]
			 */
			uint32_t pwm5_inout_sel:			1;
			/**
			bitpos: [[6]]
			 */
			uint32_t pwm6_inout_sel:			1;
			/**
			bitpos: [[7]]
			 */
			uint32_t pwm7_inout_sel:			1;
			uint32_t reserved8:			24;
		};
		uint32_t val;
	} pwm_inout_sel;	/* REG_PWM_BASE + 0xfc */

	union {
		struct {
			/**
			bitpos: [[2:0]]
			 */
			uint8_t pwm_glitch_v:				3;
			/**
			bitpos: [[3]]
			 */
			uint8_t pwm_suppress_glitch_mode:		1;
			/**
			bitpos: [[7:4]]
			 */
			uint8_t pwm_value_r:				4;
		};
		uint8_t val;
	} pwm_input_suppress_glitch[2];	/* REG_PWM_BASE + 0x100 ~ 0x101 */

	uint8_t reserved_0x102[6]; /* REG_PWM_BASE + 0x102 ~ 0x107 */

	union {
		struct {
			/**
			bitpos: [[15:0]]
			 */
			uint16_t pul_fsh_int_thr:			16;
		};
		uint16_t val;
	} pwm_pul_fsh_int_thr[2];	/* REG_PWM_BASE + 0x108 ~ 0x10c */

	uint16_t reserved_0x10d[6]; /* REG_PWM_BASE + 0x10d ~ 0x117 */

	union {
		struct {
			/**
			bitpos: [[7:0]]
			 */
			uint8_t pwm_rs_edge_det_clr:			8;
			/**
			bitpos: [[15:8]]
			 */
			uint8_t pwm_fll_edge_det_clr:			8;
			/**
			bitpos: [[23:16]]
			 */
			uint8_t pwm_pul_w_ms_en:			8;
			/**
			bitpos: [[31:24]]
			 */
			uint8_t pwm_cyc_w_ms_en:			8;
		};
		uint32_t val;
	} pwm_measure;	/* REG_PWM_BASE + 0x118 */

	uint32_t reserved;	/* REG_PWM_BASE + 0x11c */

	union {
		struct {
			/**
			bitpos: [[0]]
			 */
			uint8_t stepm_cnter_fsh_int_en:			1;
			/**
			bitpos: [[1]]
			 */
			uint8_t reserved0:					1;

			uint8_t dcm0_cnter_fsh_int_en:				1;
			uint8_t dcm1_cnter_fsh_int_en:				1;
			uint8_t dcm2_cnter_fsh_int_en:				1;
			uint8_t dcm3_cnter_fsh_int_en:				1;

			uint8_t reserved:					2;
		};
		uint8_t val;
	} pwm_int_en;	/* REG_PWM_BASE + 0x120 */

	union {
		struct {
			uint8_t pwm_pul_cnter_fsh_int_en:			8;
		};
		uint8_t val;
	} pwm_pul_cnter_fsh_int_en;	/* REG_PWM_BASE + 0x121 */

	union {
		struct {
			uint8_t pwm_rs_edge_det_int_en:				8;
		};
		uint8_t val;
	} pwm_rs_edge_det_int_en;	/* REG_PWM_BASE + 0x122 */

	union {
		struct {
			uint8_t pwm_fll_edge_det_int_en:			8;
		};
		uint8_t val;
	} pwm_fll_edge_det_int_en;	/* REG_PWM_BASE + 0x123 */

	union {
		struct {
			uint8_t pwm_rs_edge_rch_int_en:				8;
		};
		uint8_t val;
	} pwm_rs_edge_rch_int_en;	/* REG_PWM_BASE + 0x124 */

	union {
		struct {
			uint8_t pwm_fll_edge_rch_int_en:			8;
		};
		uint8_t val;
	} pwm_fll_edge_rch_int_en;	/* REG_PWM_BASE + 0x125 */

	union {
		struct {
			uint8_t pwm_pul_w_rch_int_en:				8;
		};
		uint8_t val;
	} pwm_pul_w_rch_int_en;	/* REG_PWM_BASE + 0x126 */

	union {
		struct {
			uint8_t pwm_cyc_w_rch_int_en:				8;
		};
		uint8_t val;
	} pwm_cyc_w_rch_int_en;	/* REG_PWM_BASE + 0x127 */

	union {
		struct {
			/**
			bitpos: [[0]]
			 */
			uint8_t stepm_cnter_fsh_int_status:			1;
			uint8_t reserved0:					1;

			uint8_t dcm_cnter_fsh_int_status:			1;
			uint8_t reserved1:					5;
		};
		uint8_t val;
	} pwm_int_status;	/* REG_PWM_BASE + 0x128 */

	union {
		struct {
			uint8_t pwm_pul_cnter_fsh_int_status:			8;
		};
		uint8_t val;
	} pwm_pul_cnter_fsh_int_status;	/* REG_PWM_BASE + 0x129 */

	union {
		struct {
			uint8_t pwm_rs_edge_det_int_status:				8;
		};
		uint8_t val;
	} pwm_rs_edge_det_int_status;	/* REG_PWM_BASE + 0x12a */

	union {
		struct {
			uint8_t pwm_fll_edge_det_int_status:			8;
		};
		uint8_t val;
	} pwm_fll_edge_det_int_status;	/* REG_PWM_BASE + 0x12b */

	union {
		struct {
			uint8_t pwm_rs_edge_rch_int_status:				8;
		};
		uint8_t val;
	}  pwm_rs_edge_rch_int_status;	/* REG_PWM_BASE + 0x12c */

	union {
		struct {
			uint8_t pwm_fll_edge_rch_int_status:			8;
		};
		uint8_t val;
	}  pwm_fll_edge_rch_int_status;	/* REG_PWM_BASE + 0x12d */

	union {
		struct {
			uint8_t pwm_pul_w_rch_int_status:				8;
		};
		uint8_t val;
	} pwm_pul_w_rch_int_status;	/* REG_PWM_BASE + 0x12e */

	union {
		struct {
			uint8_t  pwm_cyc_w_rch_int_status:				8;
		};
		uint8_t val;
	} pwm_cyc_w_rch_int_status;	/* REG_PWM_BASE + 0x12f */

	union {
		struct {
			/**
			bitpos: [[31:0]]
			 */
			uint32_t stepm_motor_fsh_int_thr:			32;
		};
		uint32_t val;
	} stepm_pwm_int_threshold;	/* REG_PWM_BASE + 0x130 */

	uint32_t reserved_134; /* REG_PWM_BASE + 0x13c */

	union {
		struct {
			/**
			bitpos: [[31:0]]
			 */
			uint32_t dcm_motor_fsh_int_thr:			32;
		};
		uint32_t val;
	} dcm_pwm_int_threshold;	/* REG_PWM_BASE + 0x138 */

	uint32_t reserved_124; /* REG_PWM_BASE + 0x13c */

	union {
		struct {
			uint32_t pwm_pul_w_measur_done_int_en:			8;
			uint32_t pwm_cyc_w_measur_done_int_en:			8;
		};
		uint32_t val;
	} w_measur_done_int_en;	/* REG_PWM_BASE + 0x140 */

	union {
		struct {
			uint32_t pwm_pul_w_measur_done_int_raw:			8;
			uint32_t pwm_cyc_w_measur_done_int_raw:			8;
		};
		uint32_t val;
	} w_measur_done_int_raw;	/* REG_PWM_BASE + 0x140 */

	union {
		struct {
			/**
			bitpos: [[31:0]]
			 */
			uint32_t rs_edge_num:			32;
		};
		uint32_t val;
	} pwm_rs_int_threshold[2];	/* REG_PWM_BASE + 0x148 ~ 0x14f */

	uint32_t reserved_150_3[6];	/* REG_PWM_BASE + 0x150 ~ 0x167 */

	union {
		struct {
			/**
			bitpos: [[31:0]]
			 */
			uint32_t fll_edge_num:			32;
		};
		uint32_t val;
	} pwm_fll_int_threshold[2];	/* REG_PWM_BASE + 0x168 ~ 0x16f */

	uint32_t reserved_170_3[6];	/* REG_PWM_BASE + 0x170 ~ 0x187 */

	union {
		struct {
			/**
			bitpos: [[31:0]]
			 */
			uint32_t pul_w_trg_lvl:			32;
		};
		uint32_t val;
	} pwm_pul_w_int_threshold[2];	/* REG_PWM_BASE + 0x188 ~ 0x18f */

	uint32_t reserved_190_3[6];	/* REG_PWM_BASE + 0x190 ~ 0x1a7 */

	union {
		struct {
			/**
			bitpos: [[31:0]]
			 */
			uint32_t cyc_w_trg_lvl:			32;
		};
		uint32_t val;
	} pwm_cyc_w_int_threshold[2];	/* REG_PWM_BASE + 0x1a8 ~ 0x1af */

	uint32_t reserved_1b0_3[6];	/* REG_PWM_BASE + 0x1b0 ~ 0x1c7 */

	union {
		struct {
			/**
			bitpos: [[31:0]]
			 */
			uint32_t dcm_reload_time:			32;
		};
		uint32_t val;
	} dcm_reload_time;	/* REG_PWM_BASE + 0x1c8 */

	uint32_t reserved_1cc_1;	/* REG_PWM_BASE + 0x1cc */
	uint32_t reserved_1d0_2;	/* REG_PWM_BASE + 0x1d0 */
	uint32_t reserved_1d4_3;	/* REG_PWM_BASE + 0x1d4 */

	union {
		struct {
			uint8_t pwm_rs_cnter_clr:			8;
			uint8_t pwm_fll_cnter_clr:			8;
			uint8_t pwm_pul_w_measur_clr:			8;
			uint8_t pwm_cyc_w_measur_clr:			8;
		};
		uint32_t val;
	} rs_fll_cnter_clr;	/* REG_PWM_BASE + 0x1d8 */

	union {
		struct {
			uint8_t pwm_rs_edge_det_en:			8;
			uint8_t pwm_fll_edge_det_en:			8;
			uint8_t pwm_rs_cnter_en:			8;
			uint8_t pwm_fll_cnter_en:			8;
		};
		uint32_t val;
	} rs_fll_detect_en;	/* REG_PWM_BASE + 0x1dc */

	union {
		struct {
			uint32_t step_motor0_con_fsm:			4;
			uint32_t step_motor1_con_fsm:			4;
			uint32_t dc_motor0_con_fsm:			2;
			uint32_t dc_motor1_con_fsm:			2;
			uint32_t dc_motor2_con_fsm:			2;
			uint32_t dc_motor3_con_fsm:			2;
			uint32_t reserved18:				16;
		};
		uint32_t val;
	} motor_fsm_status;	/* REG_PWM_BASE + 0x200 */

	uint32_t reserved_139[3]; /* REG_PWM_BASE + 0x204 */

	uint32_t reserved_140[8]; /* REG_PWM_BASE + 0x204 */

	union {
		struct {
			/**
			bitpos: [[31:0]]
			 */
			uint32_t in_rs_edge_cnt:			32;
		};
		uint32_t val;
	} input_rs_det_counter[8];	/* REG_PWM_BASE + 0x210 ~ 0x22f */

	union {
		struct {
			/**
			bitpos: [[31:0]]
			 */
			uint32_t in_fll_edge_cnt:			32;
		};
		uint32_t val;
	} input_fll_det_counter[8];	/* REG_PWM_BASE + 0x230 ~ 0x24c */

	union {
		struct {
			/**
			bitpos: [[31:0]]
			 */
			uint32_t pul_w_measur:			32;
		};
		uint32_t val;
	} pul_det_measur[8];	/* REG_PWM_BASE + 0x250 ~ 0x26c */

	union {
		struct {
			/**
			bitpos: [[31:0]]
			 */
			uint32_t cyc_w_measur:			32;
		};
		uint32_t val;
	} cyc_det_measur[8];	/* REG_PWM_BASE + 0x270 ~ 0x28c */

	union {
		struct {
			/**
			bitpos: [[31:0]]
			 */
			uint32_t step_cnter:			32;
		};
		uint32_t val;
	} step_counter;	/* REG_PWM_BASE + 0x290 */

	uint32_t reserved_294; /* REG_PWM_BASE + 0x2ac */

	union {
		struct {
			/**
			bitpos: [[31:0]]
			 */
			uint32_t dc_beat_cnter:			32;
		};
		uint32_t val;
	} dc_beat_counter;	/* REG_PWM_BASE + 0x298 ~ 0x2a7 */

	uint32_t reserved_142[4]; /* REG_PWM_BASE + 0x2ac */
	uint32_t reserved_143; /* REG_PWM_BASE + 0x2ac */

	union {
		struct {
			/**
			bitpos: [[15:0]]
			 */
			uint16_t pwm_pul_cnter:			16;
		};
		uint16_t val;
	} pwm_pul_counter[8];	/* REG_PWM_BASE + 0x2b0 */

} pwm_reg_t;


#ifndef __KERNEL__
#ifdef __cplusplus
}
#endif
#endif

#endif  /* __1700_PWM_REG_STRUCT_H__ */
