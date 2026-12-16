//-----------------------------------------------------------------------
//						Copyright (c) 2025 .						
//						ALL RIGHTS RESERVED						
//-----------------------------------------------------------------------
//FileName: E:/docxtoh_exe/saradc_reg.h
//Script Author: BillWhang
//Created On: 2025-11-21
//-----------------------------------------------------------------------

/* SAR Module Register Definitions */

#ifndef __SAR_H__
#define __SAR_H__

//----------------------------------------------------------------------

/* Virtual Address      */
#define VA (0xA0000000)

/* Base Addresses */
#define SAR_BASE (VA + 0x18845000U)

/* Register List */
#define SAR_ACR (SAR_BASE + 0x0010)
#define SAR_IDR (SAR_BASE + 0x0014)
#define SAR_SDR (SAR_BASE + 0x0018)
#define SAR_SWAR0 (SAR_BASE + 0x0020)
#define SAR_SWAR1 (SAR_BASE + 0x0024)
#define SAR_SWCR0 (SAR_BASE + 0x0028)
#define SAR_SWCR1 (SAR_BASE + 0x002C)
#define SAR_SWCR2 (SAR_BASE + 0x0030)
#define SAR_SWCR3 (SAR_BASE + 0x0034)
#define SAR_SAR_CTRLR (SAR_BASE + 0x0038)
#define SAR_WRFIR (SAR_BASE + 0x0040)
#define SAR_SDCR (SAR_BASE + 0x0070)
#define SAR_SER (SAR_BASE + 0x0074)
#define SAR_SIER (SAR_BASE + 0x0088)
#define SAR_SDCR1 (SAR_BASE + 0x008C)
#define SAR_CETR0 (SAR_BASE + 0x0090)
#define SAR_CETR1 (SAR_BASE + 0x0094)
#define SAR_ACR0 (SAR_BASE + 0x0098)
#define SAR_ACR1 (SAR_BASE + 0x009C)
#define SAR_WDVR0 (SAR_BASE + 0x00A0)
#define SAR_WDVR1 (SAR_BASE + 0x00A4)
#define SAR_WDVR2 (SAR_BASE + 0x00A8)
#define SAR_WDVR3 (SAR_BASE + 0x00AC)
#define SAR_WCVR0 (SAR_BASE + 0x00B0)
#define SAR_WCVR1 (SAR_BASE + 0x00B4)
#define SAR_WCVR2 (SAR_BASE + 0x00B8)
#define SAR_WCVR3 (SAR_BASE + 0x00BC)
#define SAR_CTR0 (SAR_BASE + 0x00C0)
#define SAR_CTR1 (SAR_BASE + 0x00C4)
#define SAR_CTR2 (SAR_BASE + 0x00C8)
#define SAR_CTR3 (SAR_BASE + 0x00CC)
#define SAR_CMOR0 (SAR_BASE + 0x00D0)
#define SAR_CMOR1 (SAR_BASE + 0x00D4)
#define SAR_CMOR2 (SAR_BASE + 0x00D8)
#define SAR_CMOR3 (SAR_BASE + 0x00DC)
#define SAR_WMOR0 (SAR_BASE + 0x00E0)
#define SAR_WMOR1 (SAR_BASE + 0x00E4)
#define SAR_WMOR2 (SAR_BASE + 0x00E8)
#define SAR_WMOR3 (SAR_BASE + 0x00EC)
#define SAR_CMOLR0 (SAR_BASE + 0x00F0)
#define SAR_CMOLR1 (SAR_BASE + 0x00F4)
#define SAR_CMOLR2 (SAR_BASE + 0x00F8)
#define SAR_CMOLR3 (SAR_BASE + 0x00FC)
#define SAR_WMOLR0 (SAR_BASE + 0x0100)
#define SAR_WMOLR1 (SAR_BASE + 0x0104)
#define SAR_WMOLR2 (SAR_BASE + 0x0108)
#define SAR_WMOLR3 (SAR_BASE + 0x010C)
#define SAR_DER0 (SAR_BASE + 0x0130)
#define SAR_DER1 (SAR_BASE + 0x0134)
#define SAR_DER2 (SAR_BASE + 0x0138)
#define SAR_DER3 (SAR_BASE + 0x013C)
#define SAR_CDER0 (SAR_BASE + 0x0140)
#define SAR_CDER1 (SAR_BASE + 0x0144)
#define SAR_CDER2 (SAR_BASE + 0x0148)
#define SAR_CDER3 (SAR_BASE + 0x014C)
#define SAR_NIR (SAR_BASE + 0x0150)

/* Default Value */
#define SAR_ACR_DEFAULT_VAL (0x80001081U)
#define SAR_IDR_DEFAULT_VAL (0x00030000U)
#define SAR_SDR_DEFAULT_VAL (0x00000000U)
#define SAR_SWAR0_DEFAULT_VAL (0x04040404U)
#define SAR_SWAR1_DEFAULT_VAL (0x00040404U)
#define SAR_SWCR0_DEFAULT_VAL (0x00100010U)
#define SAR_SWCR1_DEFAULT_VAL (0x00100010U)
#define SAR_SWCR2_DEFAULT_VAL (0x00100010U)
#define SAR_SWCR3_DEFAULT_VAL (0x00000010U)
#define SAR_SAR_CTRLR_DEFAULT_VAL (0x00020000U)
#define SAR_WRFIR_DEFAULT_VAL (0x00000000U)
#define SAR_SDCR_DEFAULT_VAL (0x06543210U)
#define SAR_SER_DEFAULT_VAL (0x00000000U)
#define SAR_SIER_DEFAULT_VAL (0x00000000U)
#define SAR_SDCR1_DEFAULT_VAL (0x00000000U)
#define SAR_CETR0_DEFAULT_VAL (0x04040404U)
#define SAR_CETR1_DEFAULT_VAL (0x00040404U)
#define SAR_ACR0_DEFAULT_VAL (0x04040404U)
#define SAR_ACR1_DEFAULT_VAL (0x00040404U)
#define SAR_WDVR0_DEFAULT_VAL (0x03FF03FFU)
#define SAR_WDVR1_DEFAULT_VAL (0x03FF03FFU)
#define SAR_WDVR2_DEFAULT_VAL (0x03FF03FFU)
#define SAR_WDVR3_DEFAULT_VAL (0x000003FFU)
#define SAR_WCVR0_DEFAULT_VAL (0x00020002U)
#define SAR_WCVR1_DEFAULT_VAL (0x00020002U)
#define SAR_WCVR2_DEFAULT_VAL (0x00020002U)
#define SAR_WCVR3_DEFAULT_VAL (0x00000002U)
#define SAR_CTR0_DEFAULT_VAL (0x00080008U)
#define SAR_CTR1_DEFAULT_VAL (0x00080008U)
#define SAR_CTR2_DEFAULT_VAL (0x00080008U)
#define SAR_CTR3_DEFAULT_VAL (0x00000008U)
#define SAR_CMOR0_DEFAULT_VAL (0x00000000U)
#define SAR_CMOR1_DEFAULT_VAL (0x00000000U)
#define SAR_CMOR2_DEFAULT_VAL (0x00000000U)
#define SAR_CMOR3_DEFAULT_VAL (0x00000000U)
#define SAR_WMOR0_DEFAULT_VAL (0x00000000U)
#define SAR_WMOR1_DEFAULT_VAL (0x00000000U)
#define SAR_WMOR2_DEFAULT_VAL (0x00000000U)
#define SAR_WMOR3_DEFAULT_VAL (0x00000000U)
#define SAR_CMOLR0_DEFAULT_VAL (0x00000000U)
#define SAR_CMOLR1_DEFAULT_VAL (0x00000000U)
#define SAR_CMOLR2_DEFAULT_VAL (0x00000000U)
#define SAR_CMOLR3_DEFAULT_VAL (0x00000000U)
#define SAR_WMOLR0_DEFAULT_VAL (0x00000000U)
#define SAR_WMOLR1_DEFAULT_VAL (0x00000000U)
#define SAR_WMOLR2_DEFAULT_VAL (0x00000000U)
#define SAR_WMOLR3_DEFAULT_VAL (0x00000000U)
#define SAR_DER0_DEFAULT_VAL (0x00800080U)
#define SAR_DER1_DEFAULT_VAL (0x00800080U)
#define SAR_DER2_DEFAULT_VAL (0x00800080U)
#define SAR_DER3_DEFAULT_VAL (0x00000080U)
#define SAR_CDER0_DEFAULT_VAL (0x00800080U)
#define SAR_CDER1_DEFAULT_VAL (0x00800080U)
#define SAR_CDER2_DEFAULT_VAL (0x00800080U)
#define SAR_CDER3_DEFAULT_VAL (0x00000080U)
#define SAR_NIR_DEFAULT_VAL (0x00000000U)

/* Register Bit Def */
#define SAR_ACR_ANATEST_OFFSET (28)
#define SAR_ACR_ANATEST_MASK (0xf)
#define SAR_ACR_CLK_DELAY_NUM_OFFSET (8)
#define SAR_ACR_CLK_DELAY_NUM_MASK (0xff)
#define SAR_ACR_SW_LDO_VOUT_SEL_OFFSET (6)
#define SAR_ACR_SW_LDO_VOUT_SEL_MASK (0x3)
#define SAR_ACR_SW_LDO_EN_OFFSET (5)
#define SAR_ACR_SW_LDO_EN_MASK (0x1)
#define SAR_ACR_PWD_OFFSET (0)
#define SAR_ACR_PWD_MASK (0x1)
#define SAR_IDR_ID_OFFSET (0)
#define SAR_IDR_ID_MASK (0xffffffff)
#define SAR_SDR_SAR_DOUT_D2_OFFSET (16)
#define SAR_SDR_SAR_DOUT_D2_MASK (0x3ff)
#define SAR_SDR_SAR_DOUT_OFFSET (0)
#define SAR_SDR_SAR_DOUT_MASK (0x3ff)
#define SAR_SWAR0_WAIT_CH3_AVE_COUNTER_OFFSET (24)
#define SAR_SWAR0_WAIT_CH3_AVE_COUNTER_MASK (0xff)
#define SAR_SWAR0_WAIT_CH2_AVE_COUNTER_OFFSET (16)
#define SAR_SWAR0_WAIT_CH2_AVE_COUNTER_MASK (0xff)
#define SAR_SWAR0_WAIT_CH1_AVE_COUNTER_OFFSET (8)
#define SAR_SWAR0_WAIT_CH1_AVE_COUNTER_MASK (0xff)
#define SAR_SWAR0_WAIT_CH0_AVE_COUNTER_OFFSET (0)
#define SAR_SWAR0_WAIT_CH0_AVE_COUNTER_MASK (0xff)
#define SAR_SWAR1_WAIT_CH6_AVE_COUNTER_OFFSET (16)
#define SAR_SWAR1_WAIT_CH6_AVE_COUNTER_MASK (0xff)
#define SAR_SWAR1_WAIT_CH5_AVE_COUNTER_OFFSET (8)
#define SAR_SWAR1_WAIT_CH5_AVE_COUNTER_MASK (0xff)
#define SAR_SWAR1_WAIT_CH4_AVE_COUNTER_OFFSET (0)
#define SAR_SWAR1_WAIT_CH4_AVE_COUNTER_MASK (0xff)
#define SAR_SWCR0_WAIT_CH1_COUNTER_OFFSET (16)
#define SAR_SWCR0_WAIT_CH1_COUNTER_MASK (0x3ff)
#define SAR_SWCR0_WAIT_CH0_COUNTER_OFFSET (0)
#define SAR_SWCR0_WAIT_CH0_COUNTER_MASK (0x3ff)
#define SAR_SWCR1_WAIT_CH3_COUNTER_OFFSET (16)
#define SAR_SWCR1_WAIT_CH3_COUNTER_MASK (0x3ff)
#define SAR_SWCR1_WAIT_CH2_COUNTER_OFFSET (0)
#define SAR_SWCR1_WAIT_CH2_COUNTER_MASK (0x3ff)
#define SAR_SWCR2_WAIT_CH5_COUNTER_OFFSET (16)
#define SAR_SWCR2_WAIT_CH5_COUNTER_MASK (0x3ff)
#define SAR_SWCR2_WAIT_CH4_COUNTER_OFFSET (0)
#define SAR_SWCR2_WAIT_CH4_COUNTER_MASK (0x3ff)
#define SAR_SWCR3_WAIT_CH6_COUNTER_OFFSET (0)
#define SAR_SWCR3_WAIT_CH6_COUNTER_MASK (0x3ff)
#define SAR_SAR_CTRLR_OUT_PAD_DATA_SEL_OFFSET (24)
#define SAR_SAR_CTRLR_OUT_PAD_DATA_SEL_MASK (0x1f)
#define SAR_SAR_CTRLR_VREF_PWD_CORE_OFFSET (17)
#define SAR_SAR_CTRLR_VREF_PWD_CORE_MASK (0x1)
#define SAR_SAR_CTRLR_SW_CTL_CORE_OFFSET (16)
#define SAR_SAR_CTRLR_SW_CTL_CORE_MASK (0x1)
#define SAR_SAR_CTRLR_START_CTRL_OFFSET (8)
#define SAR_SAR_CTRLR_START_CTRL_MASK (0x3)
#define SAR_SAR_CTRLR_DOUT_SEL_OFFSET (0)
#define SAR_SAR_CTRLR_DOUT_SEL_MASK (0x1)
#define SAR_WRFIR_CH6_WAIT_FALL_INT_ST_OFFSET (30)
#define SAR_WRFIR_CH6_WAIT_FALL_INT_ST_MASK (0x1)
#define SAR_WRFIR_CH5_WAIT_FALL_INT_ST_OFFSET (29)
#define SAR_WRFIR_CH5_WAIT_FALL_INT_ST_MASK (0x1)
#define SAR_WRFIR_CH4_WAIT_FALL_INT_ST_OFFSET (28)
#define SAR_WRFIR_CH4_WAIT_FALL_INT_ST_MASK (0x1)
#define SAR_WRFIR_CH3_WAIT_FALL_INT_ST_OFFSET (27)
#define SAR_WRFIR_CH3_WAIT_FALL_INT_ST_MASK (0x1)
#define SAR_WRFIR_CH2_WAIT_FALL_INT_ST_OFFSET (26)
#define SAR_WRFIR_CH2_WAIT_FALL_INT_ST_MASK (0x1)
#define SAR_WRFIR_CH1_WAIT_FALL_INT_ST_OFFSET (25)
#define SAR_WRFIR_CH1_WAIT_FALL_INT_ST_MASK (0x1)
#define SAR_WRFIR_CH0_WAIT_FALL_INT_ST_OFFSET (24)
#define SAR_WRFIR_CH0_WAIT_FALL_INT_ST_MASK (0x1)
#define SAR_WRFIR_CH6_WAIT_RISE_INT_ST_OFFSET (22)
#define SAR_WRFIR_CH6_WAIT_RISE_INT_ST_MASK (0x1)
#define SAR_WRFIR_CH5_WAIT_RISE_INT_ST_OFFSET (21)
#define SAR_WRFIR_CH5_WAIT_RISE_INT_ST_MASK (0x1)
#define SAR_WRFIR_CH4_WAIT_RISE_INT_ST_OFFSET (20)
#define SAR_WRFIR_CH4_WAIT_RISE_INT_ST_MASK (0x1)
#define SAR_WRFIR_CH3_WAIT_RISE_INT_ST_OFFSET (19)
#define SAR_WRFIR_CH3_WAIT_RISE_INT_ST_MASK (0x1)
#define SAR_WRFIR_CH2_WAIT_RISE_INT_ST_OFFSET (18)
#define SAR_WRFIR_CH2_WAIT_RISE_INT_ST_MASK (0x1)
#define SAR_WRFIR_CH1_WAIT_RISE_INT_ST_OFFSET (17)
#define SAR_WRFIR_CH1_WAIT_RISE_INT_ST_MASK (0x1)
#define SAR_WRFIR_CH0_WAIT_RISE_INT_ST_OFFSET (16)
#define SAR_WRFIR_CH0_WAIT_RISE_INT_ST_MASK (0x1)
#define SAR_WRFIR_CH6_WAIT_FALL_INT_EN_OFFSET (14)
#define SAR_WRFIR_CH6_WAIT_FALL_INT_EN_MASK (0x1)
#define SAR_WRFIR_CH5_WAIT_FALL_INT_EN_OFFSET (13)
#define SAR_WRFIR_CH5_WAIT_FALL_INT_EN_MASK (0x1)
#define SAR_WRFIR_CH4_WAIT_FALL_INT_EN_OFFSET (12)
#define SAR_WRFIR_CH4_WAIT_FALL_INT_EN_MASK (0x1)
#define SAR_WRFIR_CH3_WAIT_FALL_INT_EN_OFFSET (11)
#define SAR_WRFIR_CH3_WAIT_FALL_INT_EN_MASK (0x1)
#define SAR_WRFIR_CH2_WAIT_FALL_INT_EN_OFFSET (10)
#define SAR_WRFIR_CH2_WAIT_FALL_INT_EN_MASK (0x1)
#define SAR_WRFIR_CH1_WAIT_FALL_INT_EN_OFFSET (9)
#define SAR_WRFIR_CH1_WAIT_FALL_INT_EN_MASK (0x1)
#define SAR_WRFIR_CH0_WAIT_FALL_INT_EN_OFFSET (8)
#define SAR_WRFIR_CH0_WAIT_FALL_INT_EN_MASK (0x1)
#define SAR_WRFIR_CH6_WAIT_RISE_INT_EN_OFFSET (6)
#define SAR_WRFIR_CH6_WAIT_RISE_INT_EN_MASK (0x1)
#define SAR_WRFIR_CH5_WAIT_RISE_INT_EN_OFFSET (5)
#define SAR_WRFIR_CH5_WAIT_RISE_INT_EN_MASK (0x1)
#define SAR_WRFIR_CH4_WAIT_RISE_INT_EN_OFFSET (4)
#define SAR_WRFIR_CH4_WAIT_RISE_INT_EN_MASK (0x1)
#define SAR_WRFIR_CH3_WAIT_RISE_INT_EN_OFFSET (3)
#define SAR_WRFIR_CH3_WAIT_RISE_INT_EN_MASK (0x1)
#define SAR_WRFIR_CH2_WAIT_RISE_INT_EN_OFFSET (2)
#define SAR_WRFIR_CH2_WAIT_RISE_INT_EN_MASK (0x1)
#define SAR_WRFIR_CH1_WAIT_RISE_INT_EN_OFFSET (1)
#define SAR_WRFIR_CH1_WAIT_RISE_INT_EN_MASK (0x1)
#define SAR_WRFIR_CH0_WAIT_RISE_INT_EN_OFFSET (0)
#define SAR_WRFIR_CH0_WAIT_RISE_INT_EN_MASK (0x1)
#define SAR_SDCR_AVERAGE_SEL_OFFSET (28)
#define SAR_SDCR_AVERAGE_SEL_MASK (0x1)
#define SAR_SDCR_CHANNEL_SEL_OFFSET (0)
#define SAR_SDCR_CHANNEL_SEL_MASK (0xfffffff)
#define SAR_SER_SAR_EN_OFFSET (0)
#define SAR_SER_SAR_EN_MASK (0x1)
#define SAR_SIER_SAR_CH6_END_INT_ST_OFFSET (30)
#define SAR_SIER_SAR_CH6_END_INT_ST_MASK (0x1)
#define SAR_SIER_SAR_CH5_END_INT_ST_OFFSET (29)
#define SAR_SIER_SAR_CH5_END_INT_ST_MASK (0x1)
#define SAR_SIER_SAR_CH4_END_INT_ST_OFFSET (28)
#define SAR_SIER_SAR_CH4_END_INT_ST_MASK (0x1)
#define SAR_SIER_SAR_CH3_END_INT_ST_OFFSET (27)
#define SAR_SIER_SAR_CH3_END_INT_ST_MASK (0x1)
#define SAR_SIER_SAR_CH2_END_INT_ST_OFFSET (26)
#define SAR_SIER_SAR_CH2_END_INT_ST_MASK (0x1)
#define SAR_SIER_SAR_CH1_END_INT_ST_OFFSET (25)
#define SAR_SIER_SAR_CH1_END_INT_ST_MASK (0x1)
#define SAR_SIER_SAR_CH0_END_INT_ST_OFFSET (24)
#define SAR_SIER_SAR_CH0_END_INT_ST_MASK (0x1)
#define SAR_SIER_OUT_WAIT_END_INT_ST_OFFSET (23)
#define SAR_SIER_OUT_WAIT_END_INT_ST_MASK (0x1)
#define SAR_SIER_WAIT_CH6_END_INT_ST_OFFSET (22)
#define SAR_SIER_WAIT_CH6_END_INT_ST_MASK (0x1)
#define SAR_SIER_WAIT_CH5_END_INT_ST_OFFSET (21)
#define SAR_SIER_WAIT_CH5_END_INT_ST_MASK (0x1)
#define SAR_SIER_WAIT_CH4_END_INT_ST_OFFSET (20)
#define SAR_SIER_WAIT_CH4_END_INT_ST_MASK (0x1)
#define SAR_SIER_WAIT_CH3_END_INT_ST_OFFSET (19)
#define SAR_SIER_WAIT_CH3_END_INT_ST_MASK (0x1)
#define SAR_SIER_WAIT_CH2_END_INT_ST_OFFSET (18)
#define SAR_SIER_WAIT_CH2_END_INT_ST_MASK (0x1)
#define SAR_SIER_WAIT_CH1_END_INT_ST_OFFSET (17)
#define SAR_SIER_WAIT_CH1_END_INT_ST_MASK (0x1)
#define SAR_SIER_WAIT_CH0_END_INT_ST_OFFSET (16)
#define SAR_SIER_WAIT_CH0_END_INT_ST_MASK (0x1)
#define SAR_SIER_SAR_CH6_END_INT_EN_OFFSET (14)
#define SAR_SIER_SAR_CH6_END_INT_EN_MASK (0x1)
#define SAR_SIER_SAR_CH5_END_INT_EN_OFFSET (13)
#define SAR_SIER_SAR_CH5_END_INT_EN_MASK (0x1)
#define SAR_SIER_SAR_CH4_END_INT_EN_OFFSET (12)
#define SAR_SIER_SAR_CH4_END_INT_EN_MASK (0x1)
#define SAR_SIER_SAR_CH3_END_INT_EN_OFFSET (11)
#define SAR_SIER_SAR_CH3_END_INT_EN_MASK (0x1)
#define SAR_SIER_SAR_CH2_END_INT_EN_OFFSET (10)
#define SAR_SIER_SAR_CH2_END_INT_EN_MASK (0x1)
#define SAR_SIER_SAR_CH1_END_INT_EN_OFFSET (9)
#define SAR_SIER_SAR_CH1_END_INT_EN_MASK (0x1)
#define SAR_SIER_SAR_CH0_END_INT_EN_OFFSET (8)
#define SAR_SIER_SAR_CH0_END_INT_EN_MASK (0x1)
#define SAR_SIER_OUT_WAIT_END_INT_EN_OFFSET (7)
#define SAR_SIER_OUT_WAIT_END_INT_EN_MASK (0x1)
#define SAR_SIER_WAIT_CH6_END_INT_EN_OFFSET (6)
#define SAR_SIER_WAIT_CH6_END_INT_EN_MASK (0x1)
#define SAR_SIER_WAIT_CH5_END_INT_EN_OFFSET (5)
#define SAR_SIER_WAIT_CH5_END_INT_EN_MASK (0x1)
#define SAR_SIER_WAIT_CH4_END_INT_EN_OFFSET (4)
#define SAR_SIER_WAIT_CH4_END_INT_EN_MASK (0x1)
#define SAR_SIER_WAIT_CH3_END_INT_EN_OFFSET (3)
#define SAR_SIER_WAIT_CH3_END_INT_EN_MASK (0x1)
#define SAR_SIER_WAIT_CH2_END_INT_EN_OFFSET (2)
#define SAR_SIER_WAIT_CH2_END_INT_EN_MASK (0x1)
#define SAR_SIER_WAIT_CH1_END_INT_EN_OFFSET (1)
#define SAR_SIER_WAIT_CH1_END_INT_EN_MASK (0x1)
#define SAR_SIER_WAIT_CH0_END_INT_EN_OFFSET (0)
#define SAR_SIER_WAIT_CH0_END_INT_EN_MASK (0x1)
#define SAR_SDCR1_DEFAULT_VALUE_DIS_CH6_OFFSET (30)
#define SAR_SDCR1_DEFAULT_VALUE_DIS_CH6_MASK (0x1)
#define SAR_SDCR1_DEFAULT_VALUE_DIS_CH5_OFFSET (29)
#define SAR_SDCR1_DEFAULT_VALUE_DIS_CH5_MASK (0x1)
#define SAR_SDCR1_DEFAULT_VALUE_DIS_CH4_OFFSET (28)
#define SAR_SDCR1_DEFAULT_VALUE_DIS_CH4_MASK (0x1)
#define SAR_SDCR1_DEFAULT_VALUE_DIS_CH3_OFFSET (27)
#define SAR_SDCR1_DEFAULT_VALUE_DIS_CH3_MASK (0x1)
#define SAR_SDCR1_DEFAULT_VALUE_DIS_CH2_OFFSET (26)
#define SAR_SDCR1_DEFAULT_VALUE_DIS_CH2_MASK (0x1)
#define SAR_SDCR1_DEFAULT_VALUE_DIS_CH1_OFFSET (25)
#define SAR_SDCR1_DEFAULT_VALUE_DIS_CH1_MASK (0x1)
#define SAR_SDCR1_DEFAULT_VALUE_DIS_CH0_OFFSET (24)
#define SAR_SDCR1_DEFAULT_VALUE_DIS_CH0_MASK (0x1)
#define SAR_SDCR1_CH6_WAIT_VAL_OFFSET (22)
#define SAR_SDCR1_CH6_WAIT_VAL_MASK (0x1)
#define SAR_SDCR1_CH5_WAIT_VAL_OFFSET (21)
#define SAR_SDCR1_CH5_WAIT_VAL_MASK (0x1)
#define SAR_SDCR1_CH4_WAIT_VAL_OFFSET (20)
#define SAR_SDCR1_CH4_WAIT_VAL_MASK (0x1)
#define SAR_SDCR1_CH3_WAIT_VAL_OFFSET (19)
#define SAR_SDCR1_CH3_WAIT_VAL_MASK (0x1)
#define SAR_SDCR1_CH2_WAIT_VAL_OFFSET (18)
#define SAR_SDCR1_CH2_WAIT_VAL_MASK (0x1)
#define SAR_SDCR1_CH1_WAIT_VAL_OFFSET (17)
#define SAR_SDCR1_CH1_WAIT_VAL_MASK (0x1)
#define SAR_SDCR1_CH0_WAIT_VAL_OFFSET (16)
#define SAR_SDCR1_CH0_WAIT_VAL_MASK (0x1)
#define SAR_SDCR1_SW_SEL_DEBUG_OFFSET (14)
#define SAR_SDCR1_SW_SEL_DEBUG_MASK (0x1)
#define SAR_SDCR1_SW_DRIVER_SEL_REG_OFFSET (13)
#define SAR_SDCR1_SW_DRIVER_SEL_REG_MASK (0x1)
#define SAR_SDCR1_SW_DRIVER_SEL_SOURCE_OFFSET (12)
#define SAR_SDCR1_SW_DRIVER_SEL_SOURCE_MASK (0x1)
#define SAR_SDCR1_SW_DRIVER_STBY_REG_OFFSET (11)
#define SAR_SDCR1_SW_DRIVER_STBY_REG_MASK (0x1)
#define SAR_SDCR1_SW_DRIVER_STBY_SOURCE_OFFSET (10)
#define SAR_SDCR1_SW_DRIVER_STBY_SOURCE_MASK (0x1)
#define SAR_SDCR1_SW_DRIVER_EN_REG_OFFSET (9)
#define SAR_SDCR1_SW_DRIVER_EN_REG_MASK (0x1)
#define SAR_SDCR1_SW_DRIVER_EN_SOURCE_OFFSET (8)
#define SAR_SDCR1_SW_DRIVER_EN_SOURCE_MASK (0x1)
#define SAR_SDCR1_SW_SEL_SOURCE_OFFSET (7)
#define SAR_SDCR1_SW_SEL_SOURCE_MASK (0x1)
#define SAR_SDCR1_SW_SEL_REG_OFFSET (4)
#define SAR_SDCR1_SW_SEL_REG_MASK (0x7)
#define SAR_SDCR1_SW_DRIVER_INV_OFFSET (3)
#define SAR_SDCR1_SW_DRIVER_INV_MASK (0x1)
#define SAR_SDCR1_TURN_DISABLE_OFFSET (2)
#define SAR_SDCR1_TURN_DISABLE_MASK (0x1)
#define SAR_SDCR1_TOUCH_PANEL_MDOE_SEL_OFFSET (0)
#define SAR_SDCR1_TOUCH_PANEL_MDOE_SEL_MASK (0x3)
#define SAR_CETR0_CH3_COUNTER_END_THRE_OFFSET (24)
#define SAR_CETR0_CH3_COUNTER_END_THRE_MASK (0xff)
#define SAR_CETR0_CH2_COUNTER_END_THRE_OFFSET (16)
#define SAR_CETR0_CH2_COUNTER_END_THRE_MASK (0xff)
#define SAR_CETR0_CH1_COUNTER_END_THRE_OFFSET (8)
#define SAR_CETR0_CH1_COUNTER_END_THRE_MASK (0xff)
#define SAR_CETR0_CH0_COUNTER_END_THRE_OFFSET (0)
#define SAR_CETR0_CH0_COUNTER_END_THRE_MASK (0xff)
#define SAR_CETR1_CH6_COUNTER_END_THRE_OFFSET (16)
#define SAR_CETR1_CH6_COUNTER_END_THRE_MASK (0xff)
#define SAR_CETR1_CH5_COUNTER_END_THRE_OFFSET (8)
#define SAR_CETR1_CH5_COUNTER_END_THRE_MASK (0xff)
#define SAR_CETR1_CH4_COUNTER_END_THRE_OFFSET (0)
#define SAR_CETR1_CH4_COUNTER_END_THRE_MASK (0xff)
#define SAR_ACR0_CH3_AVE_COUNTER_OFFSET (24)
#define SAR_ACR0_CH3_AVE_COUNTER_MASK (0xff)
#define SAR_ACR0_CH2_AVE_COUNTER_OFFSET (16)
#define SAR_ACR0_CH2_AVE_COUNTER_MASK (0xff)
#define SAR_ACR0_CH1_AVE_COUNTER_OFFSET (8)
#define SAR_ACR0_CH1_AVE_COUNTER_MASK (0xff)
#define SAR_ACR0_CH0_AVE_COUNTER_OFFSET (0)
#define SAR_ACR0_CH0_AVE_COUNTER_MASK (0xff)
#define SAR_ACR1_CH6_AVE_COUNTER_OFFSET (16)
#define SAR_ACR1_CH6_AVE_COUNTER_MASK (0xff)
#define SAR_ACR1_CH5_AVE_COUNTER_OFFSET (8)
#define SAR_ACR1_CH5_AVE_COUNTER_MASK (0xff)
#define SAR_ACR1_CH4_AVE_COUNTER_OFFSET (0)
#define SAR_ACR1_CH4_AVE_COUNTER_MASK (0xff)
#define SAR_WDVR0_DEFAULT_VALUE_CH1_OFFSET (16)
#define SAR_WDVR0_DEFAULT_VALUE_CH1_MASK (0x3ff)
#define SAR_WDVR0_DEFAULT_VALUE_CH0_OFFSET (0)
#define SAR_WDVR0_DEFAULT_VALUE_CH0_MASK (0x3ff)
#define SAR_WDVR1_DEFAULT_VALUE_CH3_OFFSET (16)
#define SAR_WDVR1_DEFAULT_VALUE_CH3_MASK (0x3ff)
#define SAR_WDVR1_DEFAULT_VALUE_CH2_OFFSET (0)
#define SAR_WDVR1_DEFAULT_VALUE_CH2_MASK (0x3ff)
#define SAR_WDVR2_DEFAULT_VALUE_CH5_OFFSET (16)
#define SAR_WDVR2_DEFAULT_VALUE_CH5_MASK (0x3ff)
#define SAR_WDVR2_DEFAULT_VALUE_CH4_OFFSET (0)
#define SAR_WDVR2_DEFAULT_VALUE_CH4_MASK (0x3ff)
#define SAR_WDVR3_DEFAULT_VALUE_CH6_OFFSET (0)
#define SAR_WDVR3_DEFAULT_VALUE_CH6_MASK (0x3ff)
#define SAR_WCVR0_CMP_DEFAULT_VALUE_CH1_OFFSET (16)
#define SAR_WCVR0_CMP_DEFAULT_VALUE_CH1_MASK (0x3ff)
#define SAR_WCVR0_CMP_DEFAULT_VALUE_CH0_OFFSET (0)
#define SAR_WCVR0_CMP_DEFAULT_VALUE_CH0_MASK (0x3ff)
#define SAR_WCVR1_CMP_DEFAULT_VALUE_CH3_OFFSET (16)
#define SAR_WCVR1_CMP_DEFAULT_VALUE_CH3_MASK (0x3ff)
#define SAR_WCVR1_CMP_DEFAULT_VALUE_CH2_OFFSET (0)
#define SAR_WCVR1_CMP_DEFAULT_VALUE_CH2_MASK (0x3ff)
#define SAR_WCVR2_CMP_DEFAULT_VALUE_CH5_OFFSET (16)
#define SAR_WCVR2_CMP_DEFAULT_VALUE_CH5_MASK (0x3ff)
#define SAR_WCVR2_CMP_DEFAULT_VALUE_CH4_OFFSET (0)
#define SAR_WCVR2_CMP_DEFAULT_VALUE_CH4_MASK (0x3ff)
#define SAR_WCVR3_CMP_DEFAULT_VALUE_CH6_OFFSET (0)
#define SAR_WCVR3_CMP_DEFAULT_VALUE_CH6_MASK (0x3ff)
#define SAR_CTR0_CH1_COUNTER_THRE_OFFSET (16)
#define SAR_CTR0_CH1_COUNTER_THRE_MASK (0x3ff)
#define SAR_CTR0_CH0_COUNTER_THRE_OFFSET (0)
#define SAR_CTR0_CH0_COUNTER_THRE_MASK (0x3ff)
#define SAR_CTR1_CH3_COUNTER_THRE_OFFSET (16)
#define SAR_CTR1_CH3_COUNTER_THRE_MASK (0x3ff)
#define SAR_CTR1_CH2_COUNTER_THRE_OFFSET (0)
#define SAR_CTR1_CH2_COUNTER_THRE_MASK (0x3ff)
#define SAR_CTR2_CH5_COUNTER_THRE_OFFSET (16)
#define SAR_CTR2_CH5_COUNTER_THRE_MASK (0x3ff)
#define SAR_CTR2_CH4_COUNTER_THRE_OFFSET (0)
#define SAR_CTR2_CH4_COUNTER_THRE_MASK (0x3ff)
#define SAR_CTR3_CH0_COUNTER_THRE_OFFSET (0)
#define SAR_CTR3_CH0_COUNTER_THRE_MASK (0x3ff)
#define SAR_CMOR0_CH1_MEAS_STATS_DATA_D2_OFFSET (16)
#define SAR_CMOR0_CH1_MEAS_STATS_DATA_D2_MASK (0x3ff)
#define SAR_CMOR0_CH0_MEAS_STATS_DATA_D2_OFFSET (0)
#define SAR_CMOR0_CH0_MEAS_STATS_DATA_D2_MASK (0x3ff)
#define SAR_CMOR1_CH3_MEAS_STATS_DATA_D2_OFFSET (16)
#define SAR_CMOR1_CH3_MEAS_STATS_DATA_D2_MASK (0x3ff)
#define SAR_CMOR1_CH2_MEAS_STATS_DATA_D2_OFFSET (0)
#define SAR_CMOR1_CH2_MEAS_STATS_DATA_D2_MASK (0x3ff)
#define SAR_CMOR2_CH5_MEAS_STATS_DATA_D2_OFFSET (16)
#define SAR_CMOR2_CH5_MEAS_STATS_DATA_D2_MASK (0x3ff)
#define SAR_CMOR2_CH4_MEAS_STATS_DATA_D2_OFFSET (0)
#define SAR_CMOR2_CH4_MEAS_STATS_DATA_D2_MASK (0x3ff)
#define SAR_CMOR3_CH6_MEAS_STATS_DATA_D2_OFFSET (0)
#define SAR_CMOR3_CH6_MEAS_STATS_DATA_D2_MASK (0x3ff)
#define SAR_WMOR0_CH1_STATS_DATA_D2_OFFSET (16)
#define SAR_WMOR0_CH1_STATS_DATA_D2_MASK (0x3ff)
#define SAR_WMOR0_CH0_STATS_DATA_D2_OFFSET (0)
#define SAR_WMOR0_CH0_STATS_DATA_D2_MASK (0x3ff)
#define SAR_WMOR1_CH3_STATS_DATA_D2_OFFSET (16)
#define SAR_WMOR1_CH3_STATS_DATA_D2_MASK (0x3ff)
#define SAR_WMOR1_CH2_STATS_DATA_D2_OFFSET (0)
#define SAR_WMOR1_CH2_STATS_DATA_D2_MASK (0x3ff)
#define SAR_WMOR2_CH5_STATS_DATA_D2_OFFSET (16)
#define SAR_WMOR2_CH5_STATS_DATA_D2_MASK (0x3ff)
#define SAR_WMOR2_CH4_STATS_DATA_D2_OFFSET (0)
#define SAR_WMOR2_CH4_STATS_DATA_D2_MASK (0x3ff)
#define SAR_WMOR3_CH6_STATS_DATA_D2_OFFSET (0)
#define SAR_WMOR3_CH6_STATS_DATA_D2_MASK (0x3ff)
#define SAR_CMOLR0_CH1_MEAS_STATS_DATA_D3_OFFSET (16)
#define SAR_CMOLR0_CH1_MEAS_STATS_DATA_D3_MASK (0x3ff)
#define SAR_CMOLR0_CH0_MEAS_STATS_DATA_D3_OFFSET (0)
#define SAR_CMOLR0_CH0_MEAS_STATS_DATA_D3_MASK (0x3ff)
#define SAR_CMOLR1_CH3_MEAS_STATS_DATA_D3_OFFSET (16)
#define SAR_CMOLR1_CH3_MEAS_STATS_DATA_D3_MASK (0x3ff)
#define SAR_CMOLR1_CH2_MEAS_STATS_DATA_D3_OFFSET (0)
#define SAR_CMOLR1_CH2_MEAS_STATS_DATA_D3_MASK (0x3ff)
#define SAR_CMOLR2_CH5_MEAS_STATS_DATA_D3_OFFSET (16)
#define SAR_CMOLR2_CH5_MEAS_STATS_DATA_D3_MASK (0x3ff)
#define SAR_CMOLR2_CH4_MEAS_STATS_DATA_D3_OFFSET (0)
#define SAR_CMOLR2_CH4_MEAS_STATS_DATA_D3_MASK (0x3ff)
#define SAR_CMOLR3_CH6_MEAS_STATS_DATA_D3_OFFSET (0)
#define SAR_CMOLR3_CH6_MEAS_STATS_DATA_D3_MASK (0x3ff)
#define SAR_WMOLR0_CH1_STATS_DATA_D3_OFFSET (16)
#define SAR_WMOLR0_CH1_STATS_DATA_D3_MASK (0x3ff)
#define SAR_WMOLR0_CH0_STATS_DATA_D3_OFFSET (0)
#define SAR_WMOLR0_CH0_STATS_DATA_D3_MASK (0x3ff)
#define SAR_WMOLR1_CH3_STATS_DATA_D3_OFFSET (16)
#define SAR_WMOLR1_CH3_STATS_DATA_D3_MASK (0x3ff)
#define SAR_WMOLR1_CH2_STATS_DATA_D3_OFFSET (0)
#define SAR_WMOLR1_CH2_STATS_DATA_D3_MASK (0x3ff)
#define SAR_WMOLR2_CH5_STATS_DATA_D3_OFFSET (16)
#define SAR_WMOLR2_CH5_STATS_DATA_D3_MASK (0x3ff)
#define SAR_WMOLR2_CH4_STATS_DATA_D3_OFFSET (0)
#define SAR_WMOLR2_CH4_STATS_DATA_D3_MASK (0x3ff)
#define SAR_WMOLR3_CH6_STATS_DATA_D3_OFFSET (0)
#define SAR_WMOLR3_CH6_STATS_DATA_D3_MASK (0x3ff)
#define SAR_DER0_DEFAULT_NEED_CH1_OFFSET (16)
#define SAR_DER0_DEFAULT_NEED_CH1_MASK (0x3ff)
#define SAR_DER0_DEFAULT_NEED_CH0_OFFSET (0)
#define SAR_DER0_DEFAULT_NEED_CH0_MASK (0x3ff)
#define SAR_DER1_DEFAULT_NEED_CH3_OFFSET (16)
#define SAR_DER1_DEFAULT_NEED_CH3_MASK (0x3ff)
#define SAR_DER1_DEFAULT_NEED_CH2_OFFSET (0)
#define SAR_DER1_DEFAULT_NEED_CH2_MASK (0x3ff)
#define SAR_DER2_DEFAULT_NEED_CH5_OFFSET (16)
#define SAR_DER2_DEFAULT_NEED_CH5_MASK (0x3ff)
#define SAR_DER2_DEFAULT_NEED_CH4_OFFSET (0)
#define SAR_DER2_DEFAULT_NEED_CH4_MASK (0x3ff)
#define SAR_DER3_DEFAULT_NEED_CH6_OFFSET (0)
#define SAR_DER3_DEFAULT_NEED_CH6_MASK (0x3ff)
#define SAR_CDER0_COMPARE_DEFAULT_NEED_CH1_OFFSET (16)
#define SAR_CDER0_COMPARE_DEFAULT_NEED_CH1_MASK (0x3ff)
#define SAR_CDER0_COMPARE_DEFAULT_NEED_CH0_OFFSET (0)
#define SAR_CDER0_COMPARE_DEFAULT_NEED_CH0_MASK (0x3ff)
#define SAR_CDER1_COMPARE_DEFAULT_NEED_CH3_OFFSET (16)
#define SAR_CDER1_COMPARE_DEFAULT_NEED_CH3_MASK (0x3ff)
#define SAR_CDER1_COMPARE_DEFAULT_NEED_CH2_OFFSET (0)
#define SAR_CDER1_COMPARE_DEFAULT_NEED_CH2_MASK (0x3ff)
#define SAR_CDER2_COMPARE_DEFAULT_NEED_CH5_OFFSET (16)
#define SAR_CDER2_COMPARE_DEFAULT_NEED_CH5_MASK (0x3ff)
#define SAR_CDER2_COMPARE_DEFAULT_NEED_CH4_OFFSET (0)
#define SAR_CDER2_COMPARE_DEFAULT_NEED_CH4_MASK (0x3ff)
#define SAR_CDER3_COMPARE_DEFAULT_NEED_CH6_OFFSET (0)
#define SAR_CDER3_COMPARE_DEFAULT_NEED_CH6_MASK (0x3ff)
#define SAR_NIR_NEED_CH6_COUNTER_END_INT_ST_OFFSET (22)
#define SAR_NIR_NEED_CH6_COUNTER_END_INT_ST_MASK (0x1)
#define SAR_NIR_NEED_CH5_COUNTER_END_INT_ST_OFFSET (21)
#define SAR_NIR_NEED_CH5_COUNTER_END_INT_ST_MASK (0x1)
#define SAR_NIR_NEED_CH4_COUNTER_END_INT_ST_OFFSET (20)
#define SAR_NIR_NEED_CH4_COUNTER_END_INT_ST_MASK (0x1)
#define SAR_NIR_NEED_CH3_COUNTER_END_INT_ST_OFFSET (19)
#define SAR_NIR_NEED_CH3_COUNTER_END_INT_ST_MASK (0x1)
#define SAR_NIR_NEED_CH2_COUNTER_END_INT_ST_OFFSET (18)
#define SAR_NIR_NEED_CH2_COUNTER_END_INT_ST_MASK (0x1)
#define SAR_NIR_NEED_CH1_COUNTER_END_INT_ST_OFFSET (17)
#define SAR_NIR_NEED_CH1_COUNTER_END_INT_ST_MASK (0x1)
#define SAR_NIR_NEED_CH0_COUNTER_END_INT_ST_OFFSET (16)
#define SAR_NIR_NEED_CH0_COUNTER_END_INT_ST_MASK (0x1)
#define SAR_NIR_NEED_CH6_COUNTER_END_INT_EN_OFFSET (6)
#define SAR_NIR_NEED_CH6_COUNTER_END_INT_EN_MASK (0x1)
#define SAR_NIR_NEED_CH5_COUNTER_END_INT_EN_OFFSET (5)
#define SAR_NIR_NEED_CH5_COUNTER_END_INT_EN_MASK (0x1)
#define SAR_NIR_NEED_CH4_COUNTER_END_INT_EN_OFFSET (4)
#define SAR_NIR_NEED_CH4_COUNTER_END_INT_EN_MASK (0x1)
#define SAR_NIR_NEED_CH3_COUNTER_END_INT_EN_OFFSET (3)
#define SAR_NIR_NEED_CH3_COUNTER_END_INT_EN_MASK (0x1)
#define SAR_NIR_NEED_CH2_COUNTER_END_INT_EN_OFFSET (2)
#define SAR_NIR_NEED_CH2_COUNTER_END_INT_EN_MASK (0x1)
#define SAR_NIR_NEED_CH1_COUNTER_END_INT_EN_OFFSET (1)
#define SAR_NIR_NEED_CH1_COUNTER_END_INT_EN_MASK (0x1)
#define SAR_NIR_NEED_CH0_COUNTER_END_INT_EN_OFFSET (0)
#define SAR_NIR_NEED_CH0_COUNTER_END_INT_EN_MASK (0x1)

/* Register Structures */

typedef struct sar_acr_reg {
    union {
        volatile uint32_t val; /* 0x0010 */
        struct {
            uint32_t pwd : 1;
            uint32_t rsvd_4_1 : 4;
            uint32_t sw_ldo_en : 1;
            uint32_t sw_ldo_vout_sel : 2;
            uint32_t clk_delay_num : 8;
            uint32_t rsvd_27_16 : 12;
            uint32_t anatest : 4;
        } bits;
    };
} sar_acr_reg_t;

typedef struct sar_idr_reg {
    union {
        volatile uint32_t val; /* 0x0014 */
        struct {
            uint32_t id : 32;
        } bits;
    };
} sar_idr_reg_t;

typedef struct sar_sdr_reg {
    union {
        volatile uint32_t val; /* 0x0018 */
        struct {
            uint32_t sar_dout : 10;
            uint32_t rsvd_15_10 : 6;
            uint32_t sar_dout_d2 : 10;
            uint32_t rsvd_31_26 : 6;
        } bits;
    };
} sar_sdr_reg_t;

typedef struct sar_swar_reg {
    union {
        volatile uint8_t val; /* 0x0020 */
        struct {
            uint8_t wait_ch_ave_counter : 8;
        } bits;
    };
} sar_swar_reg_t;

typedef struct sar_swcr_reg {
    union {
        volatile uint16_t val; /* 0x0028 */
        struct {
            uint16_t wait_ch_counter_threshold : 10;
            uint16_t rsvd_15_10 : 6;
        } bits;
    };
} sar_swcr_reg_t;

typedef struct sar_swcr1_reg {
    union {
        volatile uint32_t val; /* 0x002c */
        struct {
            uint32_t wait_ch2_counter : 10;
            uint32_t rsvd_15_10 : 6;
            uint32_t wait_ch3_counter : 10;
            uint32_t rsvd_31_26 : 6;
        } bits;
    };
} sar_swcr1_reg_t;

typedef struct sar_swcr2_reg {
    union {
        volatile uint32_t val; /* 0x0030 */
        struct {
            uint32_t wait_ch4_counter : 10;
            uint32_t rsvd_15_10 : 6;
            uint32_t wait_ch5_counter : 10;
            uint32_t rsvd_31_26 : 6;
        } bits;
    };
} sar_swcr2_reg_t;

typedef struct sar_swcr3_reg {
    union {
        volatile uint32_t val; /* 0x0034 */
        struct {
            uint32_t wait_ch6_counter : 10;
            uint32_t rsvd_31_10 : 22;
        } bits;
    };
} sar_swcr3_reg_t;

typedef struct sar_sar_ctrlr_reg {
    union {
        volatile uint32_t val; /* 0x0038 */
        struct {
            uint32_t dout_sel : 1;
            uint32_t rsvd_7_1 : 7;
            uint32_t start_ctrl : 2;
            uint32_t rsvd_15_10 : 6;
            uint32_t sw_ctl_core : 1;
            uint32_t vref_pwd_core : 1;
            uint32_t rsvd_23_18 : 6;
            uint32_t out_pad_data_sel : 5;
            uint32_t rsvd_31_29 : 3;
        } bits;
    };
} sar_sar_ctrlr_reg_t;

typedef struct sar_wrfir_reg {
    union {
        volatile uint32_t val; /* 0x0040 */
        struct {
            uint32_t ch0_wait_rise_int_en : 1;
            uint32_t ch1_wait_rise_int_en : 1;
            uint32_t ch2_wait_rise_int_en : 1;
            uint32_t ch3_wait_rise_int_en : 1;
            uint32_t ch4_wait_rise_int_en : 1;
            uint32_t ch5_wait_rise_int_en : 1;
            uint32_t ch6_wait_rise_int_en : 1;
            uint32_t rsvd_7 : 1;
            uint32_t ch0_wait_fall_int_en : 1;
            uint32_t ch1_wait_fall_int_en : 1;
            uint32_t ch2_wait_fall_int_en : 1;
            uint32_t ch3_wait_fall_int_en : 1;
            uint32_t ch4_wait_fall_int_en : 1;
            uint32_t ch5_wait_fall_int_en : 1;
            uint32_t ch6_wait_fall_int_en : 1;
            uint32_t rsvd_15 : 1;
            uint32_t ch0_wait_rise_int_st : 1;
            uint32_t ch1_wait_rise_int_st : 1;
            uint32_t ch2_wait_rise_int_st : 1;
            uint32_t ch3_wait_rise_int_st : 1;
            uint32_t ch4_wait_rise_int_st : 1;
            uint32_t ch5_wait_rise_int_st : 1;
            uint32_t ch6_wait_rise_int_st : 1;
            uint32_t rsvd_23 : 1;
            uint32_t ch0_wait_fall_int_st : 1;
            uint32_t ch1_wait_fall_int_st : 1;
            uint32_t ch2_wait_fall_int_st : 1;
            uint32_t ch3_wait_fall_int_st : 1;
            uint32_t ch4_wait_fall_int_st : 1;
            uint32_t ch5_wait_fall_int_st : 1;
            uint32_t ch6_wait_fall_int_st : 1;
            uint32_t rsvd_31 : 1;
        } bits;
    };
} sar_wrfir_reg_t;

typedef struct sar_sdcr_reg {
    union {
        volatile uint32_t val; /* 0x0070 */
        struct {
            uint32_t channel_sel : 28;
            uint32_t average_sel : 1;
            uint32_t rsvd_31_29 : 3;
        } bits;
    };
} sar_sdcr_reg_t;

typedef struct sar_ser_reg {
    union {
        volatile uint32_t val; /* 0x0074 */
        struct {
            uint32_t sar_en : 1;
            uint32_t rsvd_31_1 : 31;
        } bits;
    };
} sar_ser_reg_t;

typedef struct sar_sier_reg {
    union {
        volatile uint16_t val; /* 0x0088 */
        struct {
            uint16_t wait_ch0_end_int_en : 1;
            uint16_t wait_ch1_end_int_en : 1;
            uint16_t wait_ch2_end_int_en : 1;
            uint16_t wait_ch3_end_int_en : 1;
            uint16_t wait_ch4_end_int_en : 1;
            uint16_t wait_ch5_end_int_en : 1;
            uint16_t wait_ch6_end_int_en : 1;
            uint16_t out_wait_end_int_en : 1;
            uint16_t sar_ch0_end_int_en : 1;
            uint16_t sar_ch1_end_int_en : 1;
            uint16_t sar_ch2_end_int_en : 1;
            uint16_t sar_ch3_end_int_en : 1;
            uint16_t sar_ch4_end_int_en : 1;
            uint16_t sar_ch5_end_int_en : 1;
            uint16_t sar_ch6_end_int_en : 1;
            uint16_t rsvd_15 : 1;
        } bits;
    };
} sar_sier_reg_t;

typedef struct sar_sisr_reg {
    union {
        volatile uint16_t val; /* 0x008a */
        struct {
            uint16_t wait_ch0_end_int_st : 1;
            uint16_t wait_ch1_end_int_st : 1;
            uint16_t wait_ch2_end_int_st : 1;
            uint16_t wait_ch3_end_int_st : 1;
            uint16_t wait_ch4_end_int_st : 1;
            uint16_t wait_ch5_end_int_st : 1;
            uint16_t wait_ch6_end_int_st : 1;
            uint16_t out_wait_end_int_st : 1;
            uint16_t sar_ch0_end_int_st : 1;
            uint16_t sar_ch1_end_int_st : 1;
            uint16_t sar_ch2_end_int_st : 1;
            uint16_t sar_ch3_end_int_st : 1;
            uint16_t sar_ch4_end_int_st : 1;
            uint16_t sar_ch5_end_int_st : 1;
            uint16_t sar_ch6_end_int_st : 1;
            uint16_t rsvd_31 : 1;
        } bits;
    };
} sar_sisr_reg_t;

typedef struct sar_sdcr1_reg {
    union {
        volatile uint32_t val; /* 0x008c */
        struct {
            uint32_t touch_panel_mode_sel : 2;
            uint32_t turn_disable : 1;
            uint32_t sw_driver_inv : 1;
            uint32_t sw_sel_reg : 3;
            uint32_t sw_sel_source : 1;
            uint32_t sw_driver_en_source : 1;
            uint32_t sw_driver_en_reg : 1;
            uint32_t sw_driver_stby_source : 1;
            uint32_t sw_driver_stby_reg : 1;
            uint32_t sw_driver_sel_source : 1;
            uint32_t sw_driver_sel_reg : 1;
            uint32_t sw_sel_debug : 1;
            uint32_t rsvd_15 : 1;
            uint32_t ch0_wait_val : 1;
            uint32_t ch1_wait_val : 1;
            uint32_t ch2_wait_val : 1;
            uint32_t ch3_wait_val : 1;
            uint32_t ch4_wait_val : 1;
            uint32_t ch5_wait_val : 1;
            uint32_t ch6_wait_val : 1;
            uint32_t rsvd_23 : 1;
            uint32_t default_value_dis_ch0 : 1;
            uint32_t default_value_dis_ch1 : 1;
            uint32_t default_value_dis_ch2 : 1;
            uint32_t default_value_dis_ch3 : 1;
            uint32_t default_value_dis_ch4 : 1;
            uint32_t default_value_dis_ch5 : 1;
            uint32_t default_value_dis_ch6 : 1;
            uint32_t rsvd_31 : 1;
        } bits;
    };
} sar_sdcr1_reg_t;

typedef struct sar_cetr_reg {
    union {
        volatile uint8_t val; /* 0x0090 */
        struct {
            uint8_t ch_counter_end_thre : 8;
        } bits;
    };
} sar_cetr_reg_t;

typedef struct sar_acr0_reg {
    union {
        volatile uint8_t val; /* 0x0098 */
        struct {
            uint8_t ch_ave_counter : 8;
        } bits;
    };
} sar_acr0_reg_t;

typedef struct sar_wdvr_reg {
    union {
        volatile uint16_t val; /* 0x00a0 */
        struct {
            uint16_t default_value_ch : 10;
            uint16_t rsvd_15_10 : 6;
        } bits;
    };
} sar_wdvr_reg_t;

typedef struct sar_wcvr_reg {
    union {
        volatile uint16_t val; /* 0x00b0 */
        struct {
            uint16_t cmp_default_value_ch : 10;
            uint16_t rsvd_15_10 : 6;
        } bits;
    };
} sar_wcvr_reg_t;

typedef struct sar_ctr_reg {
    union {
        volatile uint16_t val; /* 0x00c0 */
        struct {
            uint16_t ch_counter_thre : 10;
            uint16_t rsvd_15_10 : 6;
        } bits;
    };
} sar_ctr_reg_t;

typedef struct sar_cmor_reg {
    union {
        volatile uint16_t val; /* 0x00d0 */
        struct {
            uint16_t ch_meas_stats_data_d : 10;
            uint16_t rsvd_15_10 : 6;
        } bits;
    };
} sar_cmor_reg_t;

typedef struct sar_wmor0_reg {
    union {
        volatile uint16_t val; /* 0x00e0 */
        struct {
            uint16_t ch_stats_data_d2 : 10;
            uint16_t rsvd_15_10 : 6;
        } bits;
    };
} sar_wmor0_reg_t;

typedef struct sar_cmolr0_reg {
    union {
        volatile uint32_t val; /* 0x00f0 */
        struct {
            uint32_t ch0_meas_stats_data_d3 : 10;
            uint32_t rsvd_15_10 : 6;
            uint32_t ch1_meas_stats_data_d3 : 10;
            uint32_t rsvd_31_26 : 6;
        } bits;
    };
} sar_cmolr0_reg_t;

typedef struct sar_cmolr1_reg {
    union {
        volatile uint32_t val; /* 0x00f4 */
        struct {
            uint32_t ch2_meas_stats_data_d3 : 10;
            uint32_t rsvd_15_10 : 6;
            uint32_t ch3_meas_stats_data_d3 : 10;
            uint32_t rsvd_31_26 : 6;
        } bits;
    };
} sar_cmolr1_reg_t;

typedef struct sar_cmolr2_reg {
    union {
        volatile uint32_t val; /* 0x00f8 */
        struct {
            uint32_t ch4_meas_stats_data_d3 : 10;
            uint32_t rsvd_15_10 : 6;
            uint32_t ch5_meas_stats_data_d3 : 10;
            uint32_t rsvd_31_26 : 6;
        } bits;
    };
} sar_cmolr2_reg_t;

typedef struct sar_cmolr3_reg {
    union {
        volatile uint32_t val; /* 0x00fc */
        struct {
            uint32_t ch6_meas_stats_data_d3 : 10;
            uint32_t rsvd_31_10 : 22;
        } bits;
    };
} sar_cmolr3_reg_t;

typedef struct sar_wmolr0_reg {
    union {
        volatile uint32_t val; /* 0x0100 */
        struct {
            uint32_t ch0_stats_data_d3 : 10;
            uint32_t rsvd_15_10 : 6;
            uint32_t ch1_stats_data_d3 : 10;
            uint32_t rsvd_31_26 : 6;
        } bits;
    };
} sar_wmolr0_reg_t;

typedef struct sar_wmolr1_reg {
    union {
        volatile uint32_t val; /* 0x0104 */
        struct {
            uint32_t ch2_stats_data_d3 : 10;
            uint32_t rsvd_15_10 : 6;
            uint32_t ch3_stats_data_d3 : 10;
            uint32_t rsvd_31_26 : 6;
        } bits;
    };
} sar_wmolr1_reg_t;

typedef struct sar_wmolr2_reg {
    union {
        volatile uint32_t val; /* 0x0108 */
        struct {
            uint32_t ch4_stats_data_d3 : 10;
            uint32_t rsvd_15_10 : 6;
            uint32_t ch5_stats_data_d3 : 10;
            uint32_t rsvd_31_26 : 6;
        } bits;
    };
} sar_wmolr2_reg_t;

typedef struct sar_wmolr3_reg {
    union {
        volatile uint32_t val; /* 0x010c */
        struct {
            uint32_t ch6_stats_data_d3 : 10;
            uint32_t rsvd_31_10 : 22;
        } bits;
    };
} sar_wmolr3_reg_t;

typedef struct sar_der0_reg {
    union {
        volatile uint32_t val; /* 0x0130 */
        struct {
            uint32_t default_need_ch0 : 10;
            uint32_t rsvd_15_10 : 6;
            uint32_t default_need_ch1 : 10;
            uint32_t rsvd_31_26 : 6;
        } bits;
    };
} sar_der0_reg_t;

typedef struct sar_der1_reg {
    union {
        volatile uint32_t val; /* 0x0134 */
        struct {
            uint32_t default_need_ch2 : 10;
            uint32_t rsvd_15_10 : 6;
            uint32_t default_need_ch3 : 10;
            uint32_t rsvd_31_26 : 6;
        } bits;
    };
} sar_der1_reg_t;

typedef struct sar_der2_reg {
    union {
        volatile uint32_t val; /* 0x0138 */
        struct {
            uint32_t default_need_ch4 : 10;
            uint32_t rsvd_15_10 : 6;
            uint32_t default_need_ch5 : 10;
            uint32_t rsvd_31_26 : 6;
        } bits;
    };
} sar_der2_reg_t;

typedef struct sar_der3_reg {
    union {
        volatile uint32_t val; /* 0x013c */
        struct {
            uint32_t default_need_ch6 : 10;
            uint32_t rsvd_31_10 : 22;
        } bits;
    };
} sar_der3_reg_t;

typedef struct sar_cder0_reg {
    union {
        volatile uint32_t val; /* 0x0140 */
        struct {
            uint32_t compare_default_need_ch0 : 10;
            uint32_t rsvd_15_10 : 6;
            uint32_t compare_default_need_ch1 : 10;
            uint32_t rsvd_31_26 : 6;
        } bits;
    };
} sar_cder0_reg_t;

typedef struct sar_cder1_reg {
    union {
        volatile uint32_t val; /* 0x0144 */
        struct {
            uint32_t compare_default_need_ch2 : 10;
            uint32_t rsvd_15_10 : 6;
            uint32_t compare_default_need_ch3 : 10;
            uint32_t rsvd_31_26 : 6;
        } bits;
    };
} sar_cder1_reg_t;

typedef struct sar_cder2_reg {
    union {
        volatile uint32_t val; /* 0x0148 */
        struct {
            uint32_t compare_default_need_ch4 : 10;
            uint32_t rsvd_15_10 : 6;
            uint32_t compare_default_need_ch5 : 10;
            uint32_t rsvd_31_26 : 6;
        } bits;
    };
} sar_cder2_reg_t;

typedef struct sar_cder3_reg {
    union {
        volatile uint32_t val; /* 0x014c */
        struct {
            uint32_t compare_default_need_ch6 : 10;
            uint32_t rsvd_31_10 : 22;
        } bits;
    };
} sar_cder3_reg_t;

typedef struct sar_nir_reg {
    union {
        volatile uint32_t val; /* 0x0150 */
        struct {
            uint32_t need_ch0_counter_end_int_en : 1;
            uint32_t need_ch1_counter_end_int_en : 1;
            uint32_t need_ch2_counter_end_int_en : 1;
            uint32_t need_ch3_counter_end_int_en : 1;
            uint32_t need_ch4_counter_end_int_en : 1;
            uint32_t need_ch5_counter_end_int_en : 1;
            uint32_t need_ch6_counter_end_int_en : 1;
            uint32_t rsvd_15_7 : 9;
            uint32_t need_ch0_counter_end_int_st : 1;
            uint32_t need_ch1_counter_end_int_st : 1;
            uint32_t need_ch2_counter_end_int_st : 1;
            uint32_t need_ch3_counter_end_int_st : 1;
            uint32_t need_ch4_counter_end_int_st : 1;
            uint32_t need_ch5_counter_end_int_st : 1;
            uint32_t need_ch6_counter_end_int_st : 1;
            uint32_t rsvd_31_23 : 9;
        } bits;
    };
} sar_nir_reg_t;

typedef struct sar_owto_reg {
    union {
        volatile uint32_t val; /* 0x0150 */
        struct {
            uint32_t ch0_out_wait_off_en : 1;
            uint32_t ch1_out_wait_off_en : 1;
            uint32_t ch2_out_wait_off_en : 1;
            uint32_t ch3_out_wait_off_en : 1;
            uint32_t ch4_out_wait_off_en : 1;
            uint32_t ch5_out_wait_off_en : 1;
            uint32_t ch6_out_wait_off_en : 1;
        } bits;
    };
} sar_owto_reg_t;

/* module structure */
typedef struct sar_module {
    uint8_t                         rsvd_00_10[16];             /* 0x0000 */
    sar_acr_reg_t                   acr;                        /* 0x0010 */
    sar_idr_reg_t                   idr;                        /* 0x0014 */
    sar_sdr_reg_t                   sdr;                        /* 0x0018 */
    uint32_t                        rsvd_1c_1c;                 /* 0x001c reserved */
    sar_swar_reg_t                 swar0[7];                      /* 0x0020 */
    uint8_t			    rsvd_27;

    sar_swcr_reg_t                 swcr1[7];                      /* 0x0028 */
    uint16_t			    rsvd_35;

    sar_sar_ctrlr_reg_t             sar_ctrlr;                  /* 0x0038 */
    uint32_t                        rsvd_3c_3c;                 /* 0x003c reserved */
    sar_wrfir_reg_t                 wrfir;                      /* 0x0040 */
    uint32_t                        rsvd_44_6c[11];             /* 0x0044 to 0x006c reserved */
    sar_sdcr_reg_t                  sdcr;                       /* 0x0070 */
    sar_ser_reg_t                   ser;                        /* 0x0074 */
    uint32_t                        rsvd_78_84[4];              /* 0x0078 to 0x0084 reserved */
    sar_sier_reg_t                  sier;                       /* 0x0088 */
    sar_sisr_reg_t                  sisr;                       /* 0x008a */
    sar_sdcr1_reg_t                 sdcr1;                      /* 0x008c */
    sar_cetr_reg_t                  cetr0[7];                      /* 0x0090 - 0x0096 */
    uint8_t			    rsvd_97;

    sar_acr0_reg_t                  acr0[7];                       /* 0x0098 - 0x009e */
    uint8_t			    rsvd_9f;

    sar_wdvr_reg_t                 wdvr[7];                      /* 0x00a0 */
    uint16_t			    rsvd_ae;

    sar_wcvr_reg_t                 wcvr[7];                      /* 0x00b0 */
    uint16_t			    rsvd_be;

    sar_ctr_reg_t                  ctr[7];                       /* 0x00c0 */
    uint16_t			    rsvd_ce;

    sar_cmor_reg_t                 cmor[7];                      /* 0x00d0 */
    uint16_t			    rsvd_de;

    sar_wmor0_reg_t                 wmor0[7];                      /* 0x00e0 */
    uint16_t			    rsvd_ee;
    sar_cmolr0_reg_t                cmolr0;                     /* 0x00f0 */
    sar_cmolr1_reg_t                cmolr1;                     /* 0x00f4 */
    sar_cmolr2_reg_t                cmolr2;                     /* 0x00f8 */
    sar_cmolr3_reg_t                cmolr3;                     /* 0x00fc */
    sar_wmolr0_reg_t                wmolr0;                     /* 0x0100 */
    sar_wmolr1_reg_t                wmolr1;                     /* 0x0104 */
    sar_wmolr2_reg_t                wmolr2;                     /* 0x0108 */
    sar_wmolr3_reg_t                wmolr3;                     /* 0x010c */
    uint32_t                        rsvd_110_12c[8];            /* 0x0110 to 0x012c reserved */
    sar_der0_reg_t                  der0;                       /* 0x0130 */
    sar_der1_reg_t                  der1;                       /* 0x0134 */
    sar_der2_reg_t                  der2;                       /* 0x0138 */
    sar_der3_reg_t                  der3;                       /* 0x013c */
    sar_cder0_reg_t                 cder0;                      /* 0x0140 */
    sar_cder1_reg_t                 cder1;                      /* 0x0144 */
    sar_cder2_reg_t                 cder2;                      /* 0x0148 */
    sar_cder3_reg_t                 cder3;                      /* 0x014c */
    sar_nir_reg_t                   nir;                        /* 0x0150 */
    sar_owto_reg_t                  owto;                        /* 0x0154 */
} sar_module_t;

//----------------------------------------------------------------------

#endif /* __SAR_H__ */
