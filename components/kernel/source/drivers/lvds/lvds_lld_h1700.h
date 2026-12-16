#ifndef _LVDS_HAL_H_1700_
#define _LVDS_HAL_H_1700_

#include "lvds.h"
#include <hcuapi/lvds.h>
#include "lvds_hal.h"

//DIGTAL
typedef volatile struct lvds_ctrl_reg
{
	union//offset 0X0
	{
		struct
		{
			uint32_t channel_mode : 1;
			uint32_t map_mode : 1;
			uint32_t reserved_1 : 6;
			uint32_t ch0_invert_clk_sel : 1;
			uint32_t ch1_invert_clk_sel : 1;
			uint32_t ch0_clk_gate : 1;
			uint32_t ch1_clk_gate : 1;
			uint32_t reserved_2 : 4;
			uint32_t hsync_polarity : 1;
			uint32_t vsync_polarity : 1;
			uint32_t de_polarity : 1;
			uint32_t reserved_3 : 5;
			uint32_t sync_mode : 2	;
			uint32_t sync_auto : 1;
			uint32_t sync_disable : 1;
			uint32_t chx_swap_ctrl : 2;
			uint32_t reserved_4 : 1;
			uint32_t lvds_en : 1;
		};
		uint32_t val;
	} cfg;
	union//offset 0X4
	{
		struct
		{
			uint32_t trigger_en : 1;
			uint32_t reserved_1 : 31;
		};
		uint32_t val;
	} trig;
	union//offset 0X8
	{
		struct
		{
			uint32_t lvds_de_odd_cntr : 12;
			uint32_t lvds_hs_odd_cntr : 12;
			uint32_t lvds_vs_odd_cntr : 7;
			uint32_t lvds_err_det : 1;
		};
		uint32_t val;
	} debug;
} lvds_ctrl_reg_t;

// PHY
typedef volatile struct lvds_phy_reg
{
	union//offset 0X0 - T_LVDS_MODE_EN
	{
		struct
		{
			unsigned char lane_clk_en : 6;
			unsigned char ttl_mode_en : 1;
			unsigned char lvds_mode_en : 1;
		};
		uint8_t val;
	} reg00;
	union//offset 0X1 - T_LVDS_LANE_CLK_BIAS_EN
	{
		struct
		{
			unsigned char lane_clk_bias_en : 6;
			unsigned char reserve : 2;
		};
		uint8_t val;
	} reg01;
	union//offset 0X2 - T_LVDS_LANE_CLK_LVDS_MODE_EN
	{
		struct
		{
			unsigned char reserve : 1;
			unsigned char lane_clk_lvds_mode_en : 6;
			unsigned char reserve_1 : 1;
		};
		uint8_t val;
	} reg02;
	uint8_t reserved_03;
	union//offset 0X4 - T_LVDS_LANE_CLK_TTL_MODE_EN
	{
		struct
		{
			unsigned char lane_clk_ttl_mode_en : 6;
			unsigned char reserve : 2;
		};
		uint8_t val;
	} reg04;
	union//offset 0X5 - T_LVDS_LANE_CLK_TTL_DATA_TRANS_EN
	{
		struct
		{
			unsigned char lane_clk_ttl_data_trans_en : 6;
			unsigned char reserve_1 : 2;
		};
		uint8_t val;
	} reg05;
	uint8_t reserved_06;
	uint8_t reserved_07;
	union//offset 0X8 - T_LVDS_PHY_DRIVING_CAPABILITY
	{
		struct
		{
			unsigned char reserve0 : 2;
			unsigned char driving_capability : 2;
			unsigned char reserve1 : 4;
		};
		uint8_t val;
	} reg08;
	uint8_t reserved_09;
	uint8_t reserved_0a;
	uint8_t reserved_0b;
	union//offset 0Xc - T_LVDS_PLL_EN
	{
		struct
		{
			unsigned char reserve : 3;
			unsigned char pll_en : 1;
			unsigned char reserve_1 : 4;
		};
		uint8_t val;
	} reg0c;
	union {
		struct {
			unsigned char reserve: 8;
		};
		uint8_t val;
	} reg0d;
	union//offset 0Xe - T_LVDS_PHY_TTL_DRIVING_CAPABILITY
	{
		struct
		{
			unsigned char ttl_driving_capability : 8;
		};
		uint8_t val;
	} reg0e;
	uint8_t reserved[0x21 - 0xe - 1];
	union//offset 0X21 - T_LVDS_PHY_DIGITER_INTERNAL
	{
		struct
		{
			unsigned char reserve : 7;
			unsigned char digital_internal_en : 1;
		};
		uint8_t val;
	} reg21;
} lvds_phy_reg_t;

#endif // _LVDS_HAL_H_1700_
