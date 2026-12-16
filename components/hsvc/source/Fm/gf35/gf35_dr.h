/**
 * @file
 * @brief               GF35 FM Receiver Chip Driver
 * @par Copyright(c):   Hichip Semiconductor (c) 2025
 *
 * GF35 I2C protocol: 8-bit register address + 16-bit register data
 * I2C chip ID: 0x60 (write) / 0x61 (read)
 */

#ifndef _GF35_DRV_H_
#define _GF35_DRV_H_

#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/*===========================================================================*/
/* GF35 I2C Address */
/*===========================================================================*/
#define GF35_I2C_ADDR               0x60
#ifndef GF35_I2C_ADDR_SHIFTED
#define GF35_I2C_ADDR_SHIFTED       (GF35_I2C_ADDR >> 1)    /* 0x30 */
#endif

/*===========================================================================*/
/* Frequency Constants (unit: 10kHz) */
/*===========================================================================*/
#define GF35_MIN_BASE               5000    /* 50.00 MHz */
#define GF35_MED_BASE               6000    /* 60.00 MHz */
#define GF35_FREQ_MIN               5000
#define GF35_FREQ_MAX               10800
#define GF35_FREQ_DEFAULT           8750    /* 87.50 MHz */
#define GF35_FREQ_STEP              5       /* 50kHz per channel step (v2.2) */

/*===========================================================================*/
/* Volume Range */
/*===========================================================================*/
#define GF35_VOLUME_MAX             47
#define GF35_VOLUME_MIN             0
#define GF35_VOLUME_DEFAULT         47

/*===========================================================================*/
/* RSSI Range */
/*===========================================================================*/
#define GF35_RSSI_MAX               127
#define GF35_RSSI_MIN               0

/*===========================================================================*/
/* Chip ID */
/*===========================================================================*/
#define GF35_CHIP_ID                0x5808

/*===========================================================================*/
/* Country Codes */
/*===========================================================================*/
#define GF35_COUNTRY_CHINA          0
#define GF35_COUNTRY_USA            1
#define GF35_COUNTRY_JAPAN          2

/*===========================================================================*/
/* System Modes */
/*===========================================================================*/
#define GF35_MODE_SLEEP             0
#define GF35_MODE_WAKEUP            1
#define GF35_MODE_RX                0x10

/*===========================================================================*/
/* Seek Direction */
/*===========================================================================*/
#define GF35_SEEK_UP                1
#define GF35_SEEK_DOWN              0

/*===========================================================================*/
/* Max Channels for Auto-Scan */
/*===========================================================================*/
#define GF35_CCA_MAX_CH             50

/*===========================================================================*/
/* Register Map */
/*===========================================================================*/
#define GF35_REG_SYSTEM             0x02    /* System config (power/mute/stereo/xtal) */
#define GF35_REG_CHAN               0x03    /* Channel setting */
#define GF35_REG_AUDIO_CTL          0x04    /* De-emphasis, soft mute */
#define GF35_REG_VOL_MAX            0x05    /* Max volume */
#define GF35_REG_BLEND              0x07    /* Base direct, soft blend */
#define GF35_REG_BASE               0x08    /* Base frequency for channel calc */
#define GF35_REG_STATUS             0x0B    /* Status: RSSI, FM_TRUE, STC, ST/MO */
#define GF35_REG_CHIP_ID            0x0E    /* Chip ID (0x5808) */
#define GF35_REG_SOFTMUTE_CFG       0x12    /* Soft mute rate/atten, XTAL input mode */
#define GF35_REG_DAC_GAIN           0x14    /* DAC gain */
#define GF35_REG_VCO_IBIT           0x16    /* PLL VCO bias current (v2.4) */
#define GF35_REG_DAC_IBIT           0x1A    /* DAC IBIT */
#define GF35_REG_DIG_PWR            0x1B    /* Digital power, LDO */
#define GF35_REG_STEP_CFG           0x25    /* 50k/step config (v2.2) */
#define GF35_REG_PLL_LOCK           0x30    /* PLL lock status */
#define GF35_REG_VOLUME             0x31    /* Volume control */
#define GF35_REG_BASS               0x34    /* Bass Q */
#define GF35_REG_AFC                0x36    /* AFC setting */
#define GF35_REG_SEEK_MODE          0x39    /* Seek mode config */
#define GF35_REG_SEEK_TIME          0x3A    /* Seek time */
#define GF35_REG_SEEK_TH_RSSI_NOISE 0x3B    /* RSSI_TH[7:0] | NOISE_TH[7:0] */
#define GF35_REG_SEEK_TH_PAMD_GLITCH 0x3C   /* PAMD_TH[7:0] | GLITCH_TH[7:0] */
#define GF35_REG_SEEK_TH_SNR_RSSI2  0x3D    /* SNR_TH[7:0] | RSSI2_TH[7:0] */
#define GF35_REG_SEEK_TH_OFFS_SNR1  0x3E    /* OFFS_TH[7:0] | SNR1_TH[7:0] */
#define GF35_REG_SEEK_TH_PILOT_SNR2 0x3F    /* PILOT_TH[7:0] | SNR2_TH[7:0] */
#define GF35_REG_STEREO_CFG         0x43    /* Stereo separation, bass gain */
#define GF35_REG_SOFT_BLEND_TH      0x44    /* Soft blend threshold */
#define GF35_REG_SOFT_MUTE_TH       0x46    /* Soft mute threshold */

/*===========================================================================*/
/* Status Register (0x0B) Bit Definitions */
/*===========================================================================*/
#define GF35_STATUS_STC             0x0080  /* Seek/Tune Complete */
#define GF35_STATUS_FM_TRUE         0x0100  /* Valid station detected */
#define GF35_STATUS_RSSI_SHIFT      9       /* RSSI[6:0] at bits 15:9 */
#define GF35_STATUS_RSSI_MASK       0xFE00
#define GF35_STATUS_ST_MO           0x0001  /* Stereo/Mono: 1=stereo */

/*===========================================================================*/
/* System Register (0x02) Bit Definitions */
/*===========================================================================*/
#define GF35_SYSTEM_POWER           0x0001  /* Power enable */
#define GF35_SYSTEM_MUTE            0x4000  /* Mute (bit 14) */
#define GF35_SYSTEM_STEREO          0x2000  /* Stereo enable (bit 13, 0=stereo, 1=mono) */
#define GF35_SYSTEM_BASS            0x1000  /* Bass enable (bit 12) */

/*===========================================================================*/
/* Channel Register (0x03) */
/*===========================================================================*/
#define GF35_CHAN_TUNE              (0x1E)  /* TUNE bit (bits 4:0) */

/*===========================================================================*/
/* Default Configuration Values (from GF35 reference driver v2.2) */
/*===========================================================================*/
#define GF35_DAC_GAIN               13
#define GF35_DAC_IBIT               0
#define GF35_DEEM_50US              0       /* 0:75us, 1:50us */
#define GF35_SOFT_MUTE_EN           1
#define GF35_SOFT_MUTE_TH           (-91 + 147)
#define GF35_SOFT_MUTE_RATE         0       /* 0:fastest, 1:fast, 2:slow, 3:slowest */
#define GF35_SOFT_MUTE_ATTEN        0       /* 0:-16dB, 1:-14dB, 2:-12dB, 3:-10dB */
#define GF35_BASS_ON                0
#define GF35_BASS_GAIN              0
#define GF35_BASS_Q                 1
#define GF35_SOFT_BLEND_EN          1
#define GF35_SOFT_BLEND_TH          ((38 + 40) / 2)
#define GF35_XTAL_INPUT_EN          0       /* v1.5: 0=xtal osc, 1=xtal input direct mode */

/* Seek thresholds (v2.2) */
#define GF35_SEEK_TH_RSSI           (-106 + 147)
#define GF35_SEEK_TH_SNR            16
#define GF35_SEEK_TH_NOISE          56
#define GF35_SEEK_TH_PILOT          30
#define GF35_SEEK_TH_SNR2           50
#define GF35_SEEK_TH_SNR1           18
#define GF35_SEEK_TH_RSSI2          (-77 + 147)
#define GF35_SEEK_TH_PAMD           56
#define GF35_SEEK_TH_GLITCH         40
#define GF35_SEEK_TH_OFFS           20
#define GF35_SEEK_TIMES             2

/* Sensitivity levels (adjust SEEK_TH_RSSI for different levels) */
#define GF35_SENSITIVITY_MAX        9
#define GF35_SENSITIVITY_DEFAULT    5

/*===========================================================================*/
/* External Global Variables */
/*===========================================================================*/
extern uint16_t gGf35ChipID;
extern uint16_t gGf35RegW2;
extern uint16_t gGf35CurrentFreq;
extern uint8_t  gGf35Country;
extern uint16_t gGf35ChStart;
extern uint16_t gGf35ChStop;
extern uint8_t  gGf35ChStep;
extern uint16_t gGf35ChList[GF35_CCA_MAX_CH];
extern uint8_t  gGf35ChCount;

/*===========================================================================*/
/* I2C Communication (implemented in hsvc_fm.c) */
/*===========================================================================*/
int  HsvcGf35I2cWrite16(uint8_t reg, uint16_t value);
int  HsvcGf35I2cRead16(uint8_t reg, uint16_t *value);
int  HsvcGf35I2cOpen(void);
int  HsvcGf35I2cClose(void);

/*===========================================================================*/
/* Delay (implemented in hsvc_fm.c) */
/*===========================================================================*/
void GF35_DelayMs(uint16_t ms);

/*===========================================================================*/
/* Core Driver API */
/*===========================================================================*/
uint8_t  GF35_PowerOn(void);
void     GF35_PowerOff(void);
void     GF35_SetMute(bool mute);
void     GF35_SetFreq(uint16_t freq);
uint16_t GF35_GetFreq(void);
void     GF35_SetCh(uint16_t freq);
uint16_t GF35_GetCh(void);
void     GF35_TuneToCH(uint16_t freq);
uint8_t  GF35_GetRssi(void);
void     GF35_SetVolume(uint8_t level);
void     GF35_SetStereo(uint8_t stereo);
uint16_t GF35_ValidStop(void);
uint16_t GF35_FreqToChan(uint16_t freq);
uint8_t  GF35_GetRssiAtCh(uint16_t ch);

/*===========================================================================*/
/* Extended API (matching QN8035 interface) */
/*===========================================================================*/
int      GF35_Init(void);
int      GF35_Deinit(void);
void     GF35_SetSysMode(uint16_t mode);
void     GF35_SetCountry(uint8_t country);
void     GF35_SetSensitivity(uint8_t level);
uint8_t  GF35_RxValidCh(uint16_t freq, uint8_t step);
uint16_t GF35_RXSeekCH(uint16_t start, uint16_t stop, uint8_t step,
                       uint8_t db, uint8_t up);
uint8_t  GF35_RXSeekCHAll(uint16_t start, uint16_t stop, uint8_t step,
                          uint8_t db, uint8_t up);
void     GF35_RXConfigAudio(uint8_t optionType, uint8_t option);

#ifdef __cplusplus
}
#endif

#endif /* _GF35_DRV_H_ */
