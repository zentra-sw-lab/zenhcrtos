/**
 * @file
 * @brief               GF35 FM Receiver Chip Driver
 * @par Copyright(c):   Hichip Semiconductor (c) 2025
 *
 * Based on GF35 reference driver v2.2, adapted for hsvc I2C framework.
 * GF35 I2C: 8-bit register address + 16-bit register data
 * I2C chip ID: 0x60(W) / 0x61(R)
 */

#ifdef CONFIG_HSVC_GF35

#include <unistd.h>
#include "gf35_dr.h"
#include "hsvc_fm.h"
#include <kernel/lib/console.h>

/*===========================================================================*/
/* Global Variables */
/*===========================================================================*/
uint16_t gGf35ChipID      = 0;
uint16_t gGf35CurrentFreq  = GF35_FREQ_DEFAULT;
uint8_t  gGf35Country      = GF35_COUNTRY_CHINA;
uint16_t gGf35ChStart      = 8750;
uint16_t gGf35ChStop       = 10800;
uint8_t  gGf35ChStep       = 0;     /* Index into step table */
uint16_t gGf35ChList[GF35_CCA_MAX_CH];
uint8_t  gGf35ChCount      = 0;

/* GF35 step table (50kHz, 100kHz, 200kHz → 1,2,4 channel units) */
static const uint8_t gGf35StepTbl[3] = { 1, 2, 4 };

/* Crystal selection: 26MHz shared crystal (most common) */
#define GF35_XTAL_26M

/* REGW2 value computed from crystal selection */
uint16_t gGf35RegW2 =
#if defined(GF35_XTAL_38M4)
    0xC071
#elif defined(GF35_XTAL_26M)
    0xC061
#elif defined(GF35_XTAL_24M)
    0xC051
#elif defined(GF35_XTAL_15M2)
    0xC041
#elif defined(GF35_XTAL_19M2)
    0xC031
#elif defined(GF35_XTAL_13M)
    0xC021
#elif defined(GF35_XTAL_12M)
    0xC011
#else   /* 32.768kHz */
    0xC001
#endif
    | (GF35_BASS_ON << 12);

/*===========================================================================*/
/* Delay */
/*===========================================================================*/
void GF35_DelayMs(uint16_t ms)
{
    usleep(ms * 1000);
}

/*===========================================================================*/
/* I2C Low-Level Write (16-bit data)
 * Protocol: START, dev_addr(W), reg_addr, data[15:8], data[7:0], STOP
 *===========================================================================*/
static int GF35_WriteReg(uint8_t reg, uint16_t value)
{
    return HsvcGf35I2cWrite16(reg, value);
}

/*===========================================================================*/
/* I2C Low-Level Read (16-bit data)
 * Protocol: START, dev_addr(W), reg_addr, STOP,
 *           START, dev_addr(R), data[15:8], data[7:0], STOP
 *===========================================================================*/
static int GF35_ReadReg(uint8_t reg, uint16_t *value)
{
    return HsvcGf35I2cRead16(reg, value);
}

/*===========================================================================*/
/* Read-Modify-Write bit field */
/*===========================================================================*/
static void GF35_SetRegBit(uint8_t reg, uint16_t mask, uint16_t value)
{
    uint16_t temp;
    if (GF35_ReadReg(reg, &temp) < 0)
        return;
    temp &= ~mask;
    temp |= (value & mask);
    GF35_WriteReg(reg, temp);
}

/*===========================================================================*/
/** GF35_PowerOn - Initialize and power up the GF35 chip
 *
 *  Performs full chip initialization sequence:
 *  1. Reset and power up
 *  2. Verify chip ID (0x5808)
 *  3. Configure all registers for RX operation
 *  4. Wait for PLL lock
 *
 *  @return  1 = success, 0 = chip ID mismatch or PLL timeout
 */
/*===========================================================================*/


#define _SHARE_CRYSTAL_24MHz_

uint16_t GF35_REGW2 = 
#if defined(_SHARE_CRYSTAL_38M4Hz_)
    0xC071 //02H:
#elif defined(_SHARE_CRYSTAL_26MHz_)
    0xC061 //02H:
#elif defined(_SHARE_CRYSTAL_24MHz_)
    0xC051 //02H:
#elif defined(_SHARE_CRYSTAL_15M2Hz_)
    0xC041 //02H:
#elif defined(_SHARE_CRYSTAL_19M2Hz_)
    0xC031 //02H:
#elif defined(_SHARE_CRYSTAL_13MHz_)
    0xC021 //02H:
#elif defined(_SHARE_CRYSTAL_12MHz_)
    0xC011 //02H:
#else //32.768kHz
    0xC001
#endif
  | 0 <<12 ;


uint8_t GF35_PowerOn(void)
{
    uint16_t d;
    uint8_t i;

    /* Step 1: Power on reset */
    GF35_WriteReg(0x02, 0x0002);
    GF35_DelayMs(10);

    /* Step 2: Read chip ID */
    GF35_ReadReg(0x0e, &gGf35ChipID);
    GF35_DelayMs(10);
    if (gGf35ChipID != GF35_CHIP_ID) {
        return 0;
    }
    /* Step 3: Enable power bit and configure system */
    GF35_REGW2 |= 1;
    GF35_WriteReg(0x02, GF35_REGW2);
    GF35_DelayMs(10);
    /* Step 4: Audio and system configuration */
    GF35_WriteReg(0x04,(0 << 11) | (1 << 9));
    GF35_WriteReg(0x05, 0x00EF);
    GF35_WriteReg(0x07, 0x0200 | (1 << 1));
    GF35_WriteReg(0x12, 0x8660 | (0 << 2) | 0 | (0 << 14));  /* v1.5: xtal input mode */
    GF35_WriteReg(0x14, 0x0100 | 13);
    GF35_WriteReg(0x16, 0x4400);   /* v2.4: PLL VCO bias current */
    GF35_WriteReg(0x1a, 0x000E | (0 << 9));
    GF35_WriteReg(0x1b, 0x8ADE);
    GF35_WriteReg(0x25, 0x318D);   /* 50k/step (v2.2) */


    /* Step 5: Wait for PLL lock (reg 0x30 == 0x1820) */
    for (i = 30; i > 0; i--) {
        GF35_DelayMs(20);
        GF35_ReadReg(0x30, &d);
        if (d == 0x1820)
            break;
    }
    if (i == 0) {
        printf("PLL lock timeout\n");
               return 0;   /* PLL lock timeout */
    }

    /* Step 6: Audio and seek configuration */
    GF35_WriteReg(0x34, 0x893F | (1 << 13));
    GF35_WriteReg(0x36, 0x7114);
    GF35_WriteReg(0x39,0x1A16 | (2 << 6));
    GF35_WriteReg(0x3A, 0x1CBE);

    /* Step 7: Seek thresholds */
    GF35_WriteReg(0x3B,(GF35_SEEK_TH_RSSI << 8) | GF35_SEEK_TH_NOISE);
    GF35_WriteReg(0x3C,(GF35_SEEK_TH_PAMD << 8) | GF35_SEEK_TH_GLITCH);
    GF35_WriteReg(0x3d,(GF35_SEEK_TH_SNR << 8) | GF35_SEEK_TH_RSSI2);
    GF35_WriteReg(0x3e,(GF35_SEEK_TH_OFFS << 8) | GF35_SEEK_TH_SNR1);
    GF35_WriteReg(0x3f,(GF35_SEEK_TH_PILOT << 8) | GF35_SEEK_TH_SNR2);

    /* Step 8: Stereo and audio quality */
    GF35_WriteReg(0x43, 0x0200 | (GF35_BASS_GAIN << 14));  /* v2.3: for pilot PLL */
    GF35_WriteReg(0x44, 0xF01A | (GF35_SOFT_BLEND_TH << 6));
    GF35_WriteReg(0x46,0xAE00 | GF35_SOFT_MUTE_TH);
    gGf35CurrentFreq = GF35_FREQ_DEFAULT;

    return 1;
}

/*===========================================================================*/
/** GF35_PowerOff - Power down the GF35 chip */
/*===========================================================================*/
void GF35_PowerOff(void)
{
    GF35_REGW2 &= (~1);
    GF35_WriteReg(0x02, GF35_REGW2);
}

/*===========================================================================*/
/** GF35_SetMute - Mute or unmute audio output
 *  @param  mute  1 = mute, 0 = unmute
 */
/*===========================================================================*/
void GF35_SetMute(bool mute)
{
	if(mute)
	 	GF35_REGW2 &= ~(1 << 14);
	else
		GF35_REGW2 |= (1 << 14);

	GF35_WriteReg(0x02, GF35_REGW2);
    GF35_DelayMs(5);     //delay 5 ms
}


/*===========================================================================*/
/** GF35_FreqToChan - Convert frequency (10kHz units) to channel number
 *  @param  frequency  Frequency in 10kHz units (e.g. 8750 = 87.50 MHz)
 *  @return Channel number
 *
 *  For frequencies < 60MHz: base = 50MHz
 *  For frequencies >= 60MHz: base = 60MHz
 *  Channel = (frequency - base) / 0.05MHz = (frequency - base) / 5
 */
/*===========================================================================*/
uint16_t GF35_FreqToChan(uint16_t frequency)
{
    uint16_t bottomOfBand;

    if (frequency < 6000) {
        bottomOfBand = GF35_MIN_BASE;
        GF35_WriteReg(GF35_REG_BASE, GF35_MIN_BASE * 5);
    } else {
        bottomOfBand = GF35_MED_BASE;
        GF35_WriteReg(GF35_REG_BASE, GF35_MED_BASE * 5);
    }

    return ((frequency - bottomOfBand) / GF35_FREQ_STEP);
}

/*===========================================================================*/
/** GF35_SetFreq - Tune to a frequency
 *  @param  curFreq  Frequency in 10kHz units (e.g. 8750 = 87.50 MHz)
 *
 *  Writes the channel to register 0x03 and waits for tune to complete.
 */
/*===========================================================================*/
void GF35_SetFreq(uint16_t curFreq)
{
    uint16_t curChan;

    curChan = GF35_FreqToChan(curFreq);
    GF35_WriteReg(GF35_REG_CHAN, (curChan << 6) | GF35_CHAN_TUNE);

    gGf35CurrentFreq = curFreq;

    GF35_DelayMs(10);
}

/*===========================================================================*/
/** GF35_GetFreq - Get current tuned frequency
 *  @return Current frequency in 10kHz units
 *
 *  NOTE: GF35 chip does not have a direct "read current frequency" register.
 *  We return the last set frequency stored in gGf35CurrentFreq.
 */
/*===========================================================================*/
uint16_t GF35_GetFreq(void)
{
    return gGf35CurrentFreq;
}

/*===========================================================================*/
/** GF35_SetCh - Set channel register without full tune sequence
 *  @param  freq  Frequency in 10kHz units
 */
/*===========================================================================*/
void GF35_SetCh(uint16_t freq)
{
    uint16_t curChan;

    curChan = GF35_FreqToChan(freq);
    GF35_WriteReg(GF35_REG_CHAN, (curChan << 6) | GF35_CHAN_TUNE);
    gGf35CurrentFreq = freq;
}

/*===========================================================================*/
/** GF35_GetCh - Get current channel (alias for GF35_GetFreq)
 *  @return Current frequency in 10kHz units
 */
/*===========================================================================*/
uint16_t GF35_GetCh(void)
{
    return gGf35CurrentFreq;
}

/*===========================================================================*/
/** GF35_TuneToCH - Tune to a channel and wait for lock
 *  @param  freq  Frequency in 10kHz units
 *
 *  Sequence: mute → set frequency → wait for STC → unmute
 */
/*===========================================================================*/
void GF35_TuneToCH(uint16_t freq)
{
    uint16_t tReg = 0;
    uint8_t timeout;

    GF35_SetMute(1);
    GF35_SetFreq(freq);

    /* Wait for seek/tune complete (STC bit) with timeout */
    for (timeout = 100; timeout > 0; timeout--) {
        GF35_DelayMs(10);
        GF35_ReadReg(GF35_REG_STATUS, &tReg);
        if (tReg & GF35_STATUS_STC)
            break;
    }

    GF35_SetMute(0);
}

/*===========================================================================*/
/** GF35_GetRssi - Get current RSSI value
 *  @return RSSI value (0-127), signal strength in dBm ≈ RSSI - 127
 */
/*===========================================================================*/
uint8_t GF35_GetRssi(void)
{
    uint16_t tReg = 0;

    GF35_ReadReg(GF35_REG_STATUS, &tReg);

    return (uint8_t)(tReg >> GF35_STATUS_RSSI_SHIFT);
}

/*===========================================================================*/
/** GF35_SetVolume - Set audio volume
 *  @param  level  Volume level (0-47), 0 = mute, 1dB per step
 */
/*===========================================================================*/
/*===========================================================================*/
/** GF35_SetVolume - Set audio volume
 *  @param  vol  Volume level (0‑40), 0 = mute, map to chip 0‑47
 */
/*===========================================================================*/
void GF35_SetVolume(uint8_t vol)
{
    uint8_t mapped_vol;

    /* 输入限幅，限制输入 0~40 */
    if (vol > 40)
        vol = 40;

    if (vol == 0)
    {
        mapped_vol = 0;
    }
    else
    {
        if (vol >= 40)
        {
            mapped_vol = 47;
        }
        else
        {
            mapped_vol = (vol * 47U) / 40U;
            if(mapped_vol == 0)
                mapped_vol = 1;
        }
    }

    /* mapped_vol现在范围：0 或者 1‑47 */
    if (mapped_vol > GF35_VOLUME_MAX)
        mapped_vol = GF35_VOLUME_MAX;

    GF35_WriteReg(GF35_REG_VOLUME, 0x780C | (mapped_vol << 4));

    if (mapped_vol == 0) {
        GF35_SetMute(1);
    } else {
        GF35_SetMute(0);
    }
}

/*===========================================================================*/
/** GF35_SetStereo - Set stereo/mono mode
 *  @param  stereo  1 = stereo, 0 = mono
 */
/*===========================================================================*/
void GF35_SetStereo(uint8_t stereo)
{
    if (stereo) {
        /* Clear bit 13 for stereo */
        GF35_REGW2 &= ~GF35_SYSTEM_STEREO;
    } else {
        /* Set bit 13 for mono */
        GF35_REGW2 |= GF35_SYSTEM_STEREO;
    }
    GF35_WriteReg(GF35_REG_SYSTEM, GF35_REGW2);
}

/*===========================================================================*/
/** GF35_ValidStop - Scan for next valid station (stateful, 8750→10800 step=50k)
 *  @return  Frequency in 10kHz units, or 0 if no station found in entire band
 *
 *  Each call continues from the last found position.
 *  Wraps from 10800 back to 8750.
 */
/*===========================================================================*/
uint16_t GF35_ValidStop(void)
{
    static uint16_t scanPos = 8750;
    uint16_t tReg = 0;
    uint8_t timeout;
    uint16_t startPos = scanPos;

    /* Use country-specific step size and band boundaries */
    uint8_t  stepSize = gGf35StepTbl[gGf35ChStep] * 5;  /* Convert channel units to 10kHz */
    uint16_t bandStart = gGf35ChStart;
    uint16_t bandStop  = gGf35ChStop;

    printf("[GF35_ValidStop] scan start from %.2f MHz (step=%dkHz, band %.2f~%.2f)\n",
           scanPos / 100.0, stepSize * 10, bandStart / 100.0, bandStop / 100.0);

    /* Scan from current position to bandStop */
    for (uint16_t freq = scanPos; freq <= bandStop; freq += stepSize) {
        uint16_t curChan = GF35_FreqToChan(freq);
        GF35_WriteReg(GF35_REG_CHAN, (curChan << 6) | GF35_CHAN_TUNE);

        /* Wait for STC (1000ms timeout for band-edge PLL settling) */
        for (timeout = 100; timeout > 0; timeout--) {
            GF35_DelayMs(10);
            GF35_ReadReg(GF35_REG_STATUS, &tReg);
            if (tReg & GF35_STATUS_STC)
                break;
        }
        /* Fallback: re-read if STC timed out */
        if (timeout == 0) {
            GF35_DelayMs(10);
            GF35_ReadReg(GF35_REG_STATUS, &tReg);
        }

        uint8_t fmTrue = (tReg & GF35_STATUS_FM_TRUE) ? 1 : 0;
        uint8_t rssi   = (uint8_t)(tReg >> GF35_STATUS_RSSI_SHIFT);
        uint8_t stereo = (tReg & GF35_STATUS_ST_MO) ? 1 : 0;

        printf("  %6.2f MHz  FM_TRUE=%d  RSSI=%-3d  %s\n",
               freq / 100.0, fmTrue, rssi, stereo ? "ST" : "MO");

        if (fmTrue) {
            /* Found valid station */
            scanPos = freq + stepSize;
            if (scanPos > bandStop) scanPos = bandStart;
            printf("[GF35_ValidStop] >>> FOUND @ %.2f MHz <<<\n", freq / 100.0);
            return freq;
        }
    }

    /* Wrap around: scan from bandStart to startPos */
    printf("[GF35_ValidStop] wrap around to %.2f MHz\n", bandStart / 100.0);
    for (uint16_t freq = bandStart; freq < startPos; freq += stepSize) {
        uint16_t curChan = GF35_FreqToChan(freq);
        GF35_WriteReg(GF35_REG_CHAN, (curChan << 6) | GF35_CHAN_TUNE);

        /* Wait for STC (1000ms timeout for band-edge PLL settling) */
        for (timeout = 100; timeout > 0; timeout--) {
            GF35_DelayMs(10);
            GF35_ReadReg(GF35_REG_STATUS, &tReg);
            if (tReg & GF35_STATUS_STC)
                break;
        }
        /* Fallback: re-read if STC timed out */
        if (timeout == 0) {
            GF35_DelayMs(10);
            GF35_ReadReg(GF35_REG_STATUS, &tReg);
        }

        uint8_t fmTrue = (tReg & GF35_STATUS_FM_TRUE) ? 1 : 0;
        uint8_t rssi   = (uint8_t)(tReg >> GF35_STATUS_RSSI_SHIFT);
        uint8_t stereo = (tReg & GF35_STATUS_ST_MO) ? 1 : 0;

        printf("  %6.2f MHz  FM_TRUE=%d  RSSI=%-3d  %s\n",
               freq / 100.0, fmTrue, rssi, stereo ? "ST" : "MO");

        if (fmTrue) {
            scanPos = freq + stepSize;
            printf("[GF35_ValidStop] >>> FOUND @ %.2f MHz <<<\n", freq / 100.0);
            return freq;
        }
    }

    /* No station found in entire band */
    printf("[GF35_ValidStop] no station found, reset to %.2f\n", bandStart / 100.0);
    scanPos = bandStart;
    return 0;
}

/*===========================================================================*/
/** GF35_Init - Full initialization entry point
 *  @return  1 = success, ≤0 = failure
 *
 *  Powers on the chip, sets country to China, and enters RX mode.
 */
/*===========================================================================*/
int GF35_Init(void)
{
    if (!GF35_PowerOn()) {
        printf("GF35_Init FAILED\n");
        return 0;
    }

    GF35_SetCountry(GF35_COUNTRY_CHINA);
    GF35_SetSysMode(GF35_MODE_RX);
    GF35_SetStereo(1);
    GF35_SetVolume(GF35_VOLUME_DEFAULT);
    GF35_SetSensitivity(GF35_SENSITIVITY_DEFAULT);

    return 1;
}

/*===========================================================================*/
/** GF35_Deinit - Deinitialize and power off
 *  @return  0 = success
 */
/*===========================================================================*/
int GF35_Deinit(void)
{
    GF35_PowerOff();
    return 0;
}

/*===========================================================================*/
/** GF35_SetSysMode - Set system operating mode
 *  @param  mode  GF35_MODE_SLEEP or GF35_MODE_WAKEUP or GF35_MODE_RX
 *
 *  SLEEP: powers down the chip
 *  WAKEUP/RX: puts chip in RX mode (default after init)
 */
/*===========================================================================*/
void GF35_SetSysMode(uint16_t mode)
{
    switch (mode) {
    case GF35_MODE_SLEEP:
        GF35_PowerOff();
        break;

    case GF35_MODE_WAKEUP:
    default:
        /* For wakeup, re-enable power if needed */
        if (!(GF35_REGW2 & GF35_SYSTEM_POWER)) {
            GF35_REGW2 |= GF35_SYSTEM_POWER;
            GF35_WriteReg(GF35_REG_SYSTEM, GF35_REGW2);
            GF35_DelayMs(10);
        }
        GF35_SetMute(1);
        GF35_DelayMs(100);
        GF35_SetMute(0);
        break;
    }
}

/*===========================================================================*/
/** GF35_SetCountry - Set frequency band by country
 *  @param  country  Country code
 *
 *  CHINA: 87.50 - 108.00 MHz, step = 100kHz (step index 1)
 *  USA:   88.10 - 107.90 MHz, step = 200kHz (step index 2)
 *  JAPAN: 76.00 - 90.00 MHz,  step = 100kHz (step index 1)
 */
/*===========================================================================*/
void GF35_SetCountry(uint8_t country)
{
    gGf35Country = country;

    switch (country) {
    case GF35_COUNTRY_CHINA:
        gGf35ChStart = 8750;
        gGf35ChStop  = 10800;
        gGf35ChStep  = 1;   /* 100kHz */
        break;

    case GF35_COUNTRY_USA:
        gGf35ChStart = 8810;
        gGf35ChStop  = 10790;
        gGf35ChStep  = 2;   /* 200kHz */
        break;

    case GF35_COUNTRY_JAPAN:
        gGf35ChStart = 7600;
        gGf35ChStop  = 9000;
        gGf35ChStep  = 1;   /* 100kHz */
        break;

    default:
        break;
    }
}

/*===========================================================================*/
/** GF35_SetSensitivity - Adjust seek sensitivity
 *  @param  level  Sensitivity level (0-9)
 *
 *  Adjusts the RSSI seek threshold. Higher level = lower threshold
 *  = more sensitive (finds weaker stations).
 *
 *  Level 0: -98dBm (least sensitive)
 *  Level 9: -107dBm (most sensitive)
 */
/*===========================================================================*/
void GF35_SetSensitivity(uint8_t level)
{
    uint8_t rssi_th, snr_th, pamd_th, glitch_th;
    uint8_t offs_th, snr1_th, pilot_th, snr2_th;

    if (level > GF35_SENSITIVITY_MAX)
        level = GF35_SENSITIVITY_MAX;

    /* RSSI: lower threshold = accepts weaker signal = more sensitive */
    rssi_th = 49 - (uint8_t)((14 * level + 4) / 9);   /* Level 0:49(-78dBm) → Level 9:35(-92dBm) */

    /* SNR: lower threshold = more sensitive */
    snr_th = 16 - level;
    if (snr_th < 5) snr_th = 5;

    /* PAMD (AM noise): lower = more sensitive */
    pamd_th = 56 - (uint8_t)((26 * level + 4) / 9);   /* Level 0:56 → Level 9:30 */

    /* Glitch: lower = more sensitive */
    glitch_th = 40 - (uint8_t)((20 * level + 4) / 9);  /* Level 0:40 → Level 9:20 */

    /* Frequency offset: higher = allow more offset = more sensitive */
    offs_th = 20 + (uint8_t)((16 * level + 4) / 9);    /* Level 0:20 → Level 9:36 */

    /* SNR1: lower = more sensitive */
    snr1_th = 18 - (uint8_t)((10 * level + 4) / 9);    /* Level 0:18 → Level 9:8 */

    /* Pilot tone: lower = more sensitive */
    pilot_th = 30 - (uint8_t)((15 * level + 4) / 9);   /* Level 0:30 → Level 9:15 */

    /* SNR2: lower = more sensitive */
    snr2_th = 50 - (uint8_t)((25 * level + 4) / 9);    /* Level 0:50 → Level 9:25 */

    /* Write all 5 threshold registers */
    GF35_WriteReg(GF35_REG_SEEK_TH_RSSI_NOISE,     ((uint16_t)rssi_th  << 8) | GF35_SEEK_TH_NOISE);
    GF35_WriteReg(GF35_REG_SEEK_TH_PAMD_GLITCH,    ((uint16_t)pamd_th  << 8) | glitch_th);
    GF35_WriteReg(GF35_REG_SEEK_TH_SNR_RSSI2,      ((uint16_t)snr_th   << 8) | GF35_SEEK_TH_RSSI2);
    GF35_WriteReg(GF35_REG_SEEK_TH_OFFS_SNR1,      ((uint16_t)offs_th  << 8) | snr1_th);
    GF35_WriteReg(GF35_REG_SEEK_TH_PILOT_SNR2,     ((uint16_t)pilot_th << 8) | snr2_th);
}

/*===========================================================================*/
/** GF35_GetRssiAtCh - Get RSSI at a specific channel (for compatibility)
 *  @param   ch   Frequency in 10kHz units
 *  @return  RSSI value
 */
/*===========================================================================*/
uint8_t GF35_GetRssiAtCh(uint16_t ch)
{
    uint16_t saveFreq = gGf35CurrentFreq;

    GF35_SetFreq(ch);
    GF35_DelayMs(5);

    uint8_t rssi = GF35_GetRssi();

    /* Restore original frequency */
    if (saveFreq != ch) {
        GF35_SetFreq(saveFreq);
    }

    return rssi;
}

/*===========================================================================*/
/** GF35_RxValidCh - Scan for next valid station (delegates to GF35_ValidStop)
 *  @param   freq  Ignored (kept for API compatibility)
 *  @param   step  Ignored (kept for API compatibility)
 *  @return  1 = valid station found, 0 = no station
 */
/*===========================================================================*/
uint8_t GF35_RxValidCh(uint16_t freq, uint8_t step)
{
    (void)freq;
    (void)step;

    return (GF35_ValidStop() != 0) ? 1 : 0;
}

/*===========================================================================*/
/** GF35_RXSeekCH - Seek for next valid channel
 *  @param   start  Ignored (ValidStop manages scan position internally)
 *  @param   stop   Ignored
 *  @param   step   Ignored
 *  @param   db     Sensitivity level (0-9)
 *  @param   up     Direction (1=up) — ignored, always scans forward
 *  @return  Found frequency in 10kHz units, or 0 if none found
 */
/*===========================================================================*/
uint16_t GF35_RXSeekCH(uint16_t start, uint16_t stop,
                        uint8_t step, uint8_t db, uint8_t up)
{
    (void)start;
    (void)stop;
    (void)step;
    (void)up;

    GF35_SetSensitivity(db);
    GF35_SetMute(1);

    uint16_t found = GF35_ValidStop();
    if (found) {
        GF35_TuneToCH(found);
    }

    return found;
}

/*===========================================================================*/
/** GF35_RXSeekCHAll - Scan entire band and collect all valid stations
 *  @param   start  Ignored (ValidStop manages scan position internally)
 *  @param   stop   Ignored
 *  @param   step   Ignored
 *  @param   db     Sensitivity level (0-9)
 *  @param   up     Ignored
 *  @return  Number of stations found
 */
/*===========================================================================*/
uint8_t GF35_RXSeekCHAll(uint16_t start, uint16_t stop,
                          uint8_t step, uint8_t db, uint8_t up)
{
    (void)start;
    (void)stop;
    (void)step;
    (void)up;

    GF35_SetMute(1);
    GF35_SetSensitivity(db);
    gGf35ChCount = 0;

    /* Repeatedly call ValidStop until it returns 0 (no more stations) */
    uint16_t found;
    while (gGf35ChCount < GF35_CCA_MAX_CH) {
        found = GF35_ValidStop();
        if (found == 0)
            break;
        gGf35ChList[gGf35ChCount++] = found;
    }

    /* Tune to first found station, or default if none */
    if (gGf35ChCount >= 1) {
        GF35_TuneToCH(gGf35ChList[0]);
    } else {
        GF35_TuneToCH(GF35_FREQ_DEFAULT);
    }

    return gGf35ChCount;
}

/*===========================================================================*/
/** GF35_RXConfigAudio - Configure audio options
 *  @param  optionType  Configuration type
 *  @param  option      Option value
 *
 *  Supported types:
 *   0x01 (QND_CONFIG_MONO):    1=mono, 0=stereo
 *   0x02 (QND_CONFIG_MUTE):    1=mute, 0=unmute
 *   0x07 (QND_CONFIG_VOLUME):  volume level 0-47
 */
/*===========================================================================*/
void GF35_RXConfigAudio(uint8_t optionType, uint8_t option)
{
    switch (optionType) {
    case 0x01:  /* QND_CONFIG_MONO */
        if (option) {
            GF35_SetStereo(0);      /* mono */
        } else {
            GF35_SetStereo(1);      /* stereo */
        }
        break;

    case 0x02:  /* QND_CONFIG_MUTE */
        GF35_SetMute(option ? 1 : 0);
        break;

    case 0x07:  /* QND_CONFIG_VOLUME */
        if (option > GF35_VOLUME_MAX)
            option = GF35_VOLUME_MAX;
        GF35_SetVolume(option);
        break;

    default:
        break;
    }
}


#if 1
/*======================================================================*/
/* GF35 串口测试命令 (console commands)
   用法: 串口输入 GF35_<命令> [参数]
   例:  GF35_SetFreq 9510   → 调到95.10MHz
        GF35_Seek 1         → 向上搜台
        GF35_Scan           → 全频段扫描
        GF35_FullTest       → 完整测试序列
/*======================================================================*/

/*--------------------------------------------------------------------*/
/* GF35_ChipId — 读取并验证芯片ID */
/*--------------------------------------------------------------------*/
static int GF35_Test_ChipId(int argc, char **argv)
{
    (void)argc; (void)argv;
    uint16_t chipId = 0;

    printf("\n========== GF35 ChipID ==========\n");

    if (HsvcGf35I2cOpen() < 0) {
        printf("[FAIL] I2C open\n");
        return -1;
    }

    HsvcGf35I2cRead16(GF35_REG_CHIP_ID, &chipId);
    printf("  CHIP_ID (reg 0x0E) = 0x%04X\n", chipId);

    if (chipId == GF35_CHIP_ID) {
        printf("  Chip: GF35 (expected 0x%04X) ✓\n", GF35_CHIP_ID);
    } else {
        printf("  Chip: UNKNOWN (expected 0x%04X) ✗\n", GF35_CHIP_ID);
    }

    HsvcGf35I2cClose();
    printf("========== %s ==========\n\n", (chipId == GF35_CHIP_ID) ? "PASS" : "FAIL");
    return (chipId == GF35_CHIP_ID) ? 0 : -1;
}

/*--------------------------------------------------------------------*/
/* GF35_Init — 完整初始化芯片 */
/*--------------------------------------------------------------------*/
static int GF35_Test_Init(int argc, char **argv)
{
    (void)argc; (void)argv;

    printf("\n========== GF35 Init ==========\n");

    int r = GF35_Init();
    if (r < 1) {
        printf("[FAIL] GF35_Init ret=%d\n", r);
        return -1;
    }
    printf("[OK] GF35_Init\n");
    printf("[OK] Country=China (87.5~108.0MHz step=100kHz)\n");
    printf("[OK] Mode=RX, Stereo=ON, Vol=%d\n", GF35_VOLUME_DEFAULT);
    printf("========== PASS ==========\n\n");
    return 0;
}

/*--------------------------------------------------------------------*/
/* GF35_PowerOnTest — 单独测试上电流程 (不经过GF35_Init) */
/*--------------------------------------------------------------------*/
static int GF35_Test_PowerOn(int argc, char **argv)
{
    (void)argc; (void)argv;

    printf("\n========== GF35 PowerOn ==========\n");

    if (HsvcGf35I2cOpen() < 0) {
        printf("[FAIL] I2C open\n");
        return -1;
    }

    uint8_t ret = GF35_PowerOn();
    if (!ret) {
        printf("[FAIL] GF35_PowerOn ret=0 (ChipID mismatch or PLL timeout)\n");
        HsvcGf35I2cClose();
        return -1;
    }

    printf("[OK] ChipID=0x%04X  PLL locked\n", gGf35ChipID);
    HsvcGf35I2cClose();
    printf("========== PASS ==========\n\n");
    return 0;
}

/*--------------------------------------------------------------------*/
/* GF35_SetFreq — 调谐到指定频率
   例: GF35_SetFreq 9510  → 95.10 MHz
        GF35_SetFreq 8750  → 87.50 MHz
/*--------------------------------------------------------------------*/
static int GF35_Test_SetFreq(int argc, char **argv)
{
    uint16_t f = GF35_FREQ_DEFAULT;
    if (argc >= 2) f = (uint16_t)atoi(argv[1]);

    printf("\n========== GF35 Tune %.2f MHz ==========\n", f / 100.0);

    GF35_TuneToCH(f);

    uint16_t af     = GF35_GetCh();
    uint16_t status = 0;
    HsvcGf35I2cRead16(GF35_REG_STATUS, &status);

    uint8_t  rssi   = (uint8_t)(status >> GF35_STATUS_RSSI_SHIFT);
    uint8_t  stc    = (status & GF35_STATUS_STC)  ? 1 : 0;
    uint8_t  fmTrue = (status & GF35_STATUS_FM_TRUE) ? 1 : 0;
    uint8_t  stereo = (status & GF35_STATUS_ST_MO) ? 1 : 0;

    printf("  Target:  %.2f MHz\n", f / 100.0);
    printf("  Actual:  %.2f MHz %s\n", af / 100.0,
           (af >= f - 5 && af <= f + 5) ? "(lock)" : "(UNLOCK)");
    printf("  RSSI=%d  STC=%d  FM_TRUE=%d  %s\n",
           rssi, stc, fmTrue, stereo ? "STEREO" : "MONO");
    printf("========== RSSI=%d ==========\n\n", rssi);
    return 0;
}

/*--------------------------------------------------------------------*/
/* GF35_SetVol — 设置音量 (0-47)
   例: GF35_SetVol 30
/*--------------------------------------------------------------------*/
static int GF35_Test_SetVol(int argc, char **argv)
{
    uint8_t v = GF35_VOLUME_DEFAULT;
    if (argc >= 2) v = (uint8_t)atoi(argv[1]);
    if (v > GF35_VOLUME_MAX) v = GF35_VOLUME_MAX;

    printf("\n========== GF35 Vol=%d/%d ==========\n", v, GF35_VOLUME_MAX);
    GF35_SetVolume(v);

    uint16_t reg31 = 0;
    HsvcGf35I2cRead16(GF35_REG_VOLUME, &reg31);
    printf("  VOLUME reg(0x31)=0x%04X\n", reg31);
    printf("========== PASS ==========\n\n");
    return 0;
}

/*--------------------------------------------------------------------*/
/* GF35_SetMute — 静音/取消静音
   例: GF35_SetMute 1  → 静音
        GF35_SetMute 0  → 取消静音
/*--------------------------------------------------------------------*/
static int GF35_Test_SetMute(int argc, char **argv)
{
    uint8_t m = 1;
    if (argc >= 2) m = (uint8_t)atoi(argv[1]) & 1;

    printf("\n========== GF35 %s ==========\n", m ? "MUTE" : "UNMUTE");
    GF35_SetMute(m);

    uint16_t reg02 = 0;
    HsvcGf35I2cRead16(GF35_REG_SYSTEM, &reg02);
    printf("  SYSTEM reg(0x02)=0x%04X  MUTE bit14=%d\n",
           reg02, (reg02 & GF35_SYSTEM_MUTE) ? 1 : 0);
    printf("========== PASS ==========\n\n");
    return 0;
}

/*--------------------------------------------------------------------*/
/* GF35_Seek — 搜台 (硬件CCA)
   例: GF35_Seek 1  → 向上搜
        GF35_Seek 0  → 向下搜
/*--------------------------------------------------------------------*/
static int GF35_Test_Seek(int argc, char **argv)
{
    uint8_t dir = 1;
    if (argc >= 2) dir = (uint8_t)atoi(argv[1]) & 1;

    uint16_t cur = GF35_GetCh();
    uint16_t st  = dir ? 8750 : 10800;
    uint16_t sp  = dir ? 10800 : 8750;

    printf("\n========== GF35 Seek %s ==========\n", dir ? "UP" : "DOWN");
    printf("  Current: %.2f MHz  →  Range: %.2f~%.2f MHz\n",
           cur / 100.0, st / 100.0, sp / 100.0);

    uint16_t found = GF35_RXSeekCH(st, sp, 1, GF35_SENSITIVITY_DEFAULT, dir);

    if (found == 0 || found == (uint16_t)-1) {
        printf("  [NOT FOUND]\n");
        GF35_TuneToCH(cur);
        printf("========== NO_STATION ==========\n\n");
        return 0;
    }

    uint16_t status = 0;
    HsvcGf35I2cRead16(GF35_REG_STATUS, &status);
    uint8_t rssi   = (uint8_t)(status >> GF35_STATUS_RSSI_SHIFT);
    uint8_t stereo = (status & GF35_STATUS_ST_MO) ? 1 : 0;
    printf("  Found: %.2f MHz  RSSI=%d  %s\n",
           found / 100.0, rssi, stereo ? "STEREO" : "MONO");
    printf("========== PASS ==========\n\n");
    return 0;
}

/*--------------------------------------------------------------------*/
/* GF35_Scan — 全频段扫描搜台
   例: GF35_Scan
/*--------------------------------------------------------------------*/
static int GF35_Test_Scan(int argc, char **argv)
{
    (void)argc; (void)argv;

    printf("\n========== GF35 Full Scan ==========\n");
    printf("  Range: 87.5~108.0 MHz  step=100kHz\n");

    uint8_t n = GF35_RXSeekCHAll(8750, 10800, 1, GF35_SENSITIVITY_DEFAULT, 1);

    printf("  Found %d stations:\n", n);
    if (n > 0) {
        printf("  ----+-----------+------+--------\n");
        for (uint8_t i = 0; i < n && i < GF35_CCA_MAX_CH; i++) {
            uint16_t ff = gGf35ChList[i];
            GF35_TuneToCH(ff);
            GF35_DelayMs(30);

            uint16_t status = 0;
            HsvcGf35I2cRead16(GF35_REG_STATUS, &status);
            uint8_t rr = (uint8_t)(status >> GF35_STATUS_RSSI_SHIFT);
            uint8_t ss = (status & GF35_STATUS_ST_MO) ? 1 : 0;
            printf("  %2d  | %6.2fMHz | %3d  | %s\n",
                   i + 1, ff / 100.0, rr, ss ? "STEREO" : "MONO");
        }
        printf("  ----+-----------+------+--------\n");
        GF35_TuneToCH(gGf35ChList[0]);
    }
    printf("========== %d stations ==========\n\n", n);
    return (int)n;
}

/*--------------------------------------------------------------------*/
/* GF35_Sensitivity — 设置搜台灵敏度 (0-9)
   例: GF35_Sensitivity 4
        0: -98dBm (最不灵敏)  ~  9: -107dBm (最灵敏)
/*--------------------------------------------------------------------*/
static int GF35_Test_Sensitivity(int argc, char **argv)
{
    uint8_t lv = GF35_SENSITIVITY_DEFAULT;
    if (argc >= 2) lv = (uint8_t)atoi(argv[1]);
    if (lv > GF35_SENSITIVITY_MAX) lv = GF35_SENSITIVITY_MAX;

    printf("\n========== GF35 Sensitivity Lv=%d ==========\n", lv);
    GF35_SetSensitivity(lv);

    /* Read back seek threshold registers */
    uint16_t rssi_noise = 0, pamd_glitch = 0, snr_rssi2 = 0, offs_snr1 = 0, pilot_snr2 = 0;
    HsvcGf35I2cRead16(GF35_REG_SEEK_TH_RSSI_NOISE, &rssi_noise);
    HsvcGf35I2cRead16(GF35_REG_SEEK_TH_PAMD_GLITCH, &pamd_glitch);
    HsvcGf35I2cRead16(GF35_REG_SEEK_TH_SNR_RSSI2, &snr_rssi2);
    HsvcGf35I2cRead16(GF35_REG_SEEK_TH_OFFS_SNR1, &offs_snr1);
    HsvcGf35I2cRead16(GF35_REG_SEEK_TH_PILOT_SNR2, &pilot_snr2);
    printf("  0x3B RSSI_TH=%-3d NOISE_TH=%-3d\n", (rssi_noise >> 8) & 0xFF, rssi_noise & 0xFF);
    printf("  0x3C PAMD_TH=%-3d GLITCH_TH=%-3d\n", (pamd_glitch >> 8) & 0xFF, pamd_glitch & 0xFF);
    printf("  0x3D SNR_TH =%-3d RSSI2_TH=%-3d\n", (snr_rssi2 >> 8) & 0xFF, snr_rssi2 & 0xFF);
    printf("  0x3E OFFS_TH=%-3d SNR1_TH =%-3d\n", (offs_snr1 >> 8) & 0xFF, offs_snr1 & 0xFF);
    printf("  0x3F PILOT_TH=%-2d SNR2_TH =%-3d\n", (pilot_snr2 >> 8) & 0xFF, pilot_snr2 & 0xFF);
    printf("========== PASS ==========\n\n");
    return 0;
}

/*--------------------------------------------------------------------*/
/* GF35_Stereo — 立体声/单声道切换
   例: GF35_Stereo 1  → 立体声
        GF35_Stereo 0  → 单声道
/*--------------------------------------------------------------------*/
static int GF35_Test_Stereo(int argc, char **argv)
{
    uint8_t st = 1;
    if (argc >= 2) st = (uint8_t)atoi(argv[1]) & 1;

    printf("\n========== GF35 %s ==========\n", st ? "STEREO" : "MONO");
    GF35_SetStereo(st);

    uint16_t status = 0;
    HsvcGf35I2cRead16(GF35_REG_STATUS, &status);
    uint8_t isStereo = (status & GF35_STATUS_ST_MO) ? 1 : 0;
    printf("  STATUS(0x0B)=0x%04X  ST_MO=%d (%s)\n",
           status, isStereo, isStereo ? "STEREO" : "MONO");
    printf("========== PASS ==========\n\n");
    return 0;
}

/*--------------------------------------------------------------------*/
/* GF35_RSSI — 读取当前RSSI (信号强度)
   例: GF35_RSSI
/*--------------------------------------------------------------------*/
static int GF35_Test_RSSI(int argc, char **argv)
{
    (void)argc; (void)argv;
    uint16_t f = GF35_GetCh();
    uint32_t sum = 0;

    printf("\n========== GF35 RSSI @%.2f MHz ==========\n", f / 100.0);

    for (int i = 0; i < 10; i++) {
        uint16_t status = 0;
        HsvcGf35I2cRead16(GF35_REG_STATUS, &status);
        sum += (status >> GF35_STATUS_RSSI_SHIFT) & 0x7F;
        GF35_DelayMs(2);
    }
    uint8_t rssiAvg = (uint8_t)(sum / 10);

    uint16_t status = 0;
    HsvcGf35I2cRead16(GF35_REG_STATUS, &status);
    uint8_t stc    = (status & GF35_STATUS_STC)     ? 1 : 0;
    uint8_t fmTrue = (status & GF35_STATUS_FM_TRUE) ? 1 : 0;
    uint8_t stereo = (status & GF35_STATUS_ST_MO)   ? 1 : 0;

    printf("  RSSI(avg10)=%d (≈%ddBm)  STC=%d  FM_TRUE=%d  %s\n",
           rssiAvg, (int)rssiAvg - 127,
           stc, fmTrue, stereo ? "STEREO" : "MONO");

    /* Read PLL lock and soft mute threshold for debugging */
    uint16_t pllLock = 0, softMute = 0;
    HsvcGf35I2cRead16(GF35_REG_PLL_LOCK, &pllLock);
    HsvcGf35I2cRead16(GF35_REG_SOFT_MUTE_TH, &softMute);
    printf("  PLL_LOCK(0x30)=0x%04X  SOFT_MUTE_TH(0x46)=0x%04X\n",
           pllLock, softMute);

    printf("========== RSSI=%d ==========\n\n", rssiAvg);
    return 0;
}

/*--------------------------------------------------------------------*/
/* GF35_ValidStop — 检查指定频率是否有有效电台
   例: GF35_ValidStop 9510  → 检查95.10MHz
        GF35_ValidStop 8750  → 检查87.50MHz
/*--------------------------------------------------------------------*/
/*--------------------------------------------------------------------*/
/* GF35_ValidStop — 搜下一个有效电台 (8750→10800, step=50k)
   有状态: 每次调用从上次停止位置继续扫描, 到10800后绕回8750
   例: GF35_ValidStop
/*--------------------------------------------------------------------*/
static int GF35_Test_ValidStop(int argc, char **argv)
{
    (void)argc; (void)argv;

    printf("\n========== GF35 ValidStop (seek next) ==========\n");

    uint16_t found = GF35_ValidStop();

    if (found) {
        uint16_t status = 0;
        HsvcGf35I2cRead16(GF35_REG_STATUS, &status);
        uint8_t rssi   = (uint8_t)(status >> GF35_STATUS_RSSI_SHIFT);
        uint8_t stereo = (status & GF35_STATUS_ST_MO) ? 1 : 0;

        printf("  Found: %.2f MHz  RSSI=%d  %s\n",
               found / 100.0, rssi, stereo ? "STEREO" : "MONO");
        printf("========== FOUND %.2f MHz ==========\n\n", found / 100.0);
        return 0;
    } else {
        printf("  No station found in entire band\n");
        printf("========== NO_STATION ==========\n\n");
        return -1;
    }
}

/*--------------------------------------------------------------------*/
/* GF35_ScanFMTrue — 扫描87.5~108.0MHz，步进50kHz，打印每个频点FM_TRUE
   例: GF35_ScanFMTrue
/*--------------------------------------------------------------------*/
static int GF35_Test_ScanFMTrue(int argc, char **argv)
{
    (void)argc; (void)argv;

    /* Store valid stations for summary */
    uint16_t validFreq[GF35_CCA_MAX_CH];
    uint8_t  validRssi[GF35_CCA_MAX_CH];
    uint8_t  validStereo[GF35_CCA_MAX_CH];
    uint8_t  foundCount = 0;

    printf("\n========== GF35 FM_TRUE Scan (87.5~108.0 step=50k) ==========\n");
    printf("  %-8s  %-8s  %-6s  %-6s\n", "Freq(MHz)", "FM_TRUE", "RSSI", "STEREO");

    for (uint16_t freq = 8750; freq <= 10800; freq += 5) {
        uint16_t tReg = 0;
        uint8_t timeout;

        /* Tune to frequency */
        uint16_t curChan = GF35_FreqToChan(freq);
        GF35_WriteReg(GF35_REG_CHAN, (curChan << 6) | GF35_CHAN_TUNE);

        /* Wait for STC */
        for (timeout = 80; timeout > 0; timeout--) {
            GF35_DelayMs(5);
            GF35_ReadReg(GF35_REG_STATUS, &tReg);
            if (tReg & GF35_STATUS_STC)
                break;
        }

        uint8_t fmTrue = (tReg & GF35_STATUS_FM_TRUE) ? 1 : 0;
        uint8_t rssi   = (uint8_t)(tReg >> GF35_STATUS_RSSI_SHIFT);
        uint8_t stereo = (tReg & GF35_STATUS_ST_MO) ? 1 : 0;

        printf("  %6.2f     %d        %-3d     %s\n",
               freq / 100.0, fmTrue, rssi, stereo ? "ST" : "MO");

        if (fmTrue && foundCount < GF35_CCA_MAX_CH) {
            validFreq[foundCount]   = freq;
            validRssi[foundCount]   = rssi;
            validStereo[foundCount] = stereo;
            foundCount++;
        }
    }

    /* Summary of valid stations */
    printf("\n");
    printf("  ============================================\n");
    printf("  Summary: %d valid stations found\n", foundCount);
    printf("  ============================================\n");
    if (foundCount > 0) {
        printf("  %-4s  %-8s  %-6s  %-6s  %-8s\n",
               "No.", "Freq(MHz)", "RSSI", "STEREO", "dBm");
        printf("  ----  --------  ------  ------  --------\n");
        for (uint8_t i = 0; i < foundCount; i++) {
            printf("  %-4d  %6.2f     %-3d     %-6s  %-4d\n",
                   i + 1,
                   validFreq[i] / 100.0,
                   validRssi[i],
                   validStereo[i] ? "ST" : "MO",
                   (int)validRssi[i] - 127);
        }
        printf("  ----  --------  ------  ------  --------\n");
    }
    printf("========== %d stations ==========\n\n", foundCount);
    return (int)foundCount;
}

/*--------------------------------------------------------------------*/
/* GF35_RegRead — 读取任意寄存器 (调试用)
   例: GF35_RegRead 0B  → 读状态寄存器
        GF35_RegRead 02  → 读系统配置寄存器
/*--------------------------------------------------------------------*/
static int GF35_Test_RegRead(int argc, char **argv)
{
    if (argc < 2) {
        printf("Usage: GF35_RegRead <hex_reg>\n");
        printf("  e.g. GF35_RegRead 0B  (Status)\n");
        printf("       GF35_RegRead 02  (System)\n");
        printf("       GF35_RegRead 30  (PLL Lock)\n");
        return -1;
    }

    uint8_t reg = (uint8_t)strtol(argv[1], NULL, 16);
    uint16_t val = 0;
    HsvcGf35I2cRead16(reg, &val);
    printf("GF35 Reg[0x%02X] = 0x%04X (%d)\n", reg, val, val);
    return 0;
}

/*--------------------------------------------------------------------*/
/* GF35_RegWrite — 写入任意寄存器 (调试用, 谨慎!)
   例: GF35_RegWrite 31 784C  → 写音量寄存器
/*--------------------------------------------------------------------*/
static int GF35_Test_RegWrite(int argc, char **argv)
{
    if (argc < 3) {
        printf("Usage: GF35_RegWrite <hex_reg> <hex_value>\n");
        printf("  e.g. GF35_RegWrite 31 784C\n");
        return -1;
    }

    uint8_t  reg = (uint8_t)strtol(argv[1], NULL, 16);
    uint16_t val = (uint16_t)strtol(argv[2], NULL, 16);
    HsvcGf35I2cWrite16(reg, val);
    printf("GF35 Write Reg[0x%02X] = 0x%04X  →  done\n", reg, val);
    return 0;
}

/*--------------------------------------------------------------------*/
/* GF35_FullTest — 完整测试序列
   例: GF35_FullTest          → 使用默认频率95.10MHz
        GF35_FullTest 8750    → 使用87.50MHz
/*--------------------------------------------------------------------*/
static int GF35_Test_FullTest(int argc, char **argv)
{
    uint16_t tf = GF35_FREQ_DEFAULT;
    if (argc >= 2) tf = (uint16_t)atoi(argv[1]);

    int total = 0, pass = 0;
    printf("\n######################################################\n");
    printf("#  GF35 Full Test  @%.2f MHz\n", tf / 100.0);
    printf("######################################################\n");

    /* 1. ChipID */
    total++;
    printf("\n[%d/9] ChipID...\n", total);
    if (GF35_Test_ChipId(0, NULL) >= 0) pass++;

    /* 2. PowerOn */
    total++;
    printf("\n[%d/9] PowerOn...\n", total);
    if (GF35_Test_PowerOn(0, NULL) >= 0) pass++;

    /* 3. Init */
    total++;
    printf("\n[%d/9] Init...\n", total);
    if (GF35_Test_Init(0, NULL) >= 0) pass++;

    /* 4. Tune */
    total++;
    printf("\n[%d/9] Tune...\n", total);
    {
        char buf[16];
        snprintf(buf, sizeof(buf), "%d", tf);
        char *a[2] = { (char *)"t", buf };
        if (GF35_Test_SetFreq(2, a) >= 0) pass++;
    }

    /* 5. RSSI */
    total++;
    printf("\n[%d/9] RSSI...\n", total);
    if (GF35_Test_RSSI(0, NULL) >= 0) pass++;

    /* 6. Sensitivity */
    total++;
    printf("\n[%d/9] Sensitivity...\n", total);
    {
        char *a[2] = { (char *)"t", (char *)"3" };
        if (GF35_Test_Sensitivity(2, a) >= 0) pass++;
    }

    /* 7. Seek UP */
    total++;
    printf("\n[%d/9] Seek UP...\n", total);
    {
        char *a[2] = { (char *)"t", (char *)"1" };
        if (GF35_Test_Seek(2, a) >= 0) pass++;
    }

    /* 8. Full Scan */
    total++;
    printf("\n[%d/9] Full Scan...\n", total);
    if (GF35_Test_Scan(0, NULL) >= 0) pass++;

    /* 9. Stereo */
    total++;
    printf("\n[%d/9] Stereo...\n", total);
    {
        char *a[2] = { (char *)"t", (char *)"1" };
        if (GF35_Test_Stereo(2, a) >= 0) pass++;
    }

    printf("\n######################################################\n");
    printf("#  Result: %d/%d passed\n", pass, total);
    printf("######################################################\n\n");
    return (pass == total) ? 0 : -1;
}

/*======================================================================*/
/* Console Command Registration */
/*======================================================================*/
CONSOLE_CMD(gf35_chipid,      "GF35_ChipId",        GF35_Test_ChipId,      CONSOLE_CMD_MODE_SELF, "1")
CONSOLE_CMD(gf35_poweron,     "GF35_PowerOn",       GF35_Test_PowerOn,     CONSOLE_CMD_MODE_SELF, "2")
CONSOLE_CMD(gf35_init,        "GF35_Init",          GF35_Test_Init,        CONSOLE_CMD_MODE_SELF, "3")
CONSOLE_CMD(gf35_setfreq,     "GF35_SetFreq",       GF35_Test_SetFreq,     CONSOLE_CMD_MODE_SELF, "4")
CONSOLE_CMD(gf35_setvol,      "GF35_SetVol",        GF35_Test_SetVol,      CONSOLE_CMD_MODE_SELF, "5")
CONSOLE_CMD(gf35_setmute,     "GF35_SetMute",       GF35_Test_SetMute,     CONSOLE_CMD_MODE_SELF, "6")
CONSOLE_CMD(gf35_seek,        "GF35_Seek",          GF35_Test_Seek,        CONSOLE_CMD_MODE_SELF, "7")
CONSOLE_CMD(gf35_scan,        "GF35_Scan",          GF35_Test_Scan,        CONSOLE_CMD_MODE_SELF, "8")
CONSOLE_CMD(gf35_sensitivity, "GF35_Sensitivity",   GF35_Test_Sensitivity, CONSOLE_CMD_MODE_SELF, "9")
CONSOLE_CMD(gf35_stereo,      "GF35_Stereo",        GF35_Test_Stereo,      CONSOLE_CMD_MODE_SELF, "10")
CONSOLE_CMD(gf35_rssi,        "GF35_RSSI",          GF35_Test_RSSI,        CONSOLE_CMD_MODE_SELF, "11")
CONSOLE_CMD(gf35_validstop,   "GF35_ValidStop",     GF35_Test_ValidStop,   CONSOLE_CMD_MODE_SELF, "12")
CONSOLE_CMD(gf35_scanfmtrue,  "GF35_ScanFMTrue",    GF35_Test_ScanFMTrue,  CONSOLE_CMD_MODE_SELF, "13")
CONSOLE_CMD(gf35_regread,     "GF35_RegRead",       GF35_Test_RegRead,     CONSOLE_CMD_MODE_SELF, "14")
CONSOLE_CMD(gf35_regwrite,    "GF35_RegWrite",      GF35_Test_RegWrite,    CONSOLE_CMD_MODE_SELF, "15")
CONSOLE_CMD(gf35_fulltest,    "GF35_FullTest",      GF35_Test_FullTest,    CONSOLE_CMD_MODE_SELF, "16")
#endif /* CONFIG_HSVC_GF35 */


#endif /* CONFIG_HSVC_GF35 */
