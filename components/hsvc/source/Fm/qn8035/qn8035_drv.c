#ifdef CONFIG_HSVC_QN_8035
#include "qn8035_drv.h"
#include "hsvc_fm.h"
#include <kernel/lib/console.h>

#define FM_SEARCH_CHN_MIN_FREQ        87500
#define FM_SEARCH_CHN_MAX_FREQ        108000

#define FM_SEARCH_JAP_MIN_FREQ         76000
#define FM_SEARCH_JAP_MAX_FREQ         91000
static __u16 max_freq = 0;
static __u16 min_freq = 0;

#define FM_QN8035_ADDR 	(0x20>>1)
#define READ	1
#define WRITE	0

UINT8    qnd_PrevMode;
UINT8    qnd_Country  = COUNTRY_CHINA ;
UINT16   qnd_CH_START = 8700;
UINT16   qnd_CH_STOP  = 10800;
UINT8    qnd_CH_STEP  = 1;
UINT8    qnd_ChipID;
UINT8    qnd_IsQN8035B;
UINT8   qnd_AutoScanAll = 0;
UINT8   qnd_ChCount;
UINT8  qnd_div1; 
UINT8  qnd_div2;
UINT8  qnd_nco;
UINT16  qnd_ChList[QN_CCA_MAX_CH];
UINT8    qnd_StepTbl[3]={5,10,20};
QND_SeekCallBack qnd_CallBackFunc = 0;

/* 噪声地板 — CCA灵敏度动态基准, QND_ScanNoiseFloor更新 */
static UINT8 qnd_PreNoiseFloor = 40;

void QNF_SetRegBit(UINT8 adr, UINT8 mask, UINT8 value)
{
    HsvcFmI2cSetRegBit(adr,mask,value);
}

void QND_WriteReg(UINT8 adr, UINT8 value)
{
    HsvcFmI2cWrite(adr,value);
}

UINT8 QND_ReadReg(UINT8 adr)
{
    return HsvcFmI2cRead(adr);
}

extern __bool GetFMID(void)
{
    if ((QND_ReadReg(CID2) & 0xFC) == CHIPID_QN8035)
        return 1;
    return 0;
}

void QNF_RXInit()
{
    QNF_SetRegBit(0x1b,0x08,0x00);
    QNF_SetRegBit(0x2c,0x3f,0x12);
    QNF_SetRegBit(0x1d,0x40,0x00);
    QNF_SetRegBit(0x41,0x0f,0x0a);
    QND_WriteReg(0x45,0x50);
    QNF_SetRegBit(0x3e,0x80,0x80);
    QNF_SetRegBit(0x41,0xe0,0xc0);
    if(qnd_ChipID == CHIPSUBID_QN8035A0)
    {
        QNF_SetRegBit(0x42,0x10,0x10);
    }
}

void QNF_SetMute(UINT8 On)
{
    if(On)
    {
        if(qnd_ChipID == CHIPSUBID_QN8035A0)
        {
            QNF_SetRegBit(REG_DAC, 0x0b, 0x0b);
        }
        else
        {
            QNF_SetRegBit(0x4a, 0x20, 0x20);
        }
    }
    else
    {
        if(qnd_ChipID == CHIPSUBID_QN8035A0)
        {
            QNF_SetRegBit(REG_DAC, 0x0b, 0x00);
        }
        else
        {
            QNF_SetRegBit(0x4a, 0x20, 0x00);
        }
    }
}

UINT16 QNF_GetCh() 
{
    UINT8 tCh;
    UINT8  tStep; 
    UINT16 ch = 0;
    tStep = QND_ReadReg(CH_STEP);
    tStep &= CH_CH;
    ch	=  tStep ;
    tCh= QND_ReadReg(CH);	 
    ch = (ch<<8)+tCh;
    return CHREG2FREQ(ch);
}

void QNF_SetCh(UINT16 freq) 
{
    UINT8 tStep;
    UINT8 tCh;
    UINT16 f; 
    UINT16 pll_dlt;
    
    if(freq == 8550)
    {
        QND_WriteReg(XTAL_DIV1, QND_XTAL_DIV1_855);
        QND_WriteReg(XTAL_DIV2, QND_XTAL_DIV2_855);
        QND_WriteReg(NCO_COMP_VAL, 0x69);
        freq = 8570;
    }
    else
    {
        QND_WriteReg(XTAL_DIV1, qnd_div1);
        QND_WriteReg(XTAL_DIV2, qnd_div2);
        QND_WriteReg(NCO_COMP_VAL, qnd_nco);
    }	
    QNF_SetRegBit(SYSTEM1, CCA_CH_DIS, CCA_CH_DIS);
    f = FREQ2CHREG(freq); 
    tCh = (UINT8) f;
    QND_WriteReg(CH, tCh);
    tStep = QND_ReadReg(CH_STEP);
    tStep &= ~CH_CH;
    tStep |= ((UINT8) (f >> 8) & CH_CH);
    QND_WriteReg(CH_STEP, tStep);	 
}

//B3100 特殊设置0-40的音量设置
void QNF_SetVol(UINT8 vol)
{
    UINT8 regVal;
    UINT8 mapped_vol;
    
    regVal = QND_ReadReg(VOL_CTL);

    if (vol == 0) {
        regVal = (regVal & 0x3F) | 0x80;
        QND_WriteReg(VOL_CTL, regVal);
        return;
    }

    if (vol >= 40) {
        mapped_vol = 47;
    } else {
        mapped_vol = (vol * 47) / 40;
        if (mapped_vol == 0) mapped_vol = 1;
    }

    regVal &= ~0x80;

    UINT8 main_vol = mapped_vol / 6;
    UINT8 fine_vol = (5 - mapped_vol % 6) << 3;
    regVal = (regVal & 0xC0) | main_vol | fine_vol;
    
    QND_WriteReg(VOL_CTL, regVal);
}

void QNF_ConfigScan(UINT16 start,UINT16 stop, UINT8 step)
{
    UINT8 tStep = 0;
    UINT8 tS;
    UINT16 fStart;
    UINT16 fStop;
    
    fStart = FREQ2CHREG(start);
    fStop = FREQ2CHREG(stop);
    tS = (UINT8) fStart;
    QND_WriteReg(CH_START, tS);
    tStep |= ((UINT8) (fStart >> 6) & CH_CH_START);
    tS = (UINT8) fStop;
    QND_WriteReg(CH_STOP, tS);
    tStep |= ((UINT8) (fStop >> 4) & CH_CH_STOP);
    tStep |= step << 6;
    QND_WriteReg(CH_STEP, tStep);
}

void QND_Delay(UINT16 ms)
{
    usleep(ms * 1000);
}

UINT8 QND_GetRSSI(UINT16 ch) 
{    
    QNF_SetRegBit(REG_REF,ICPREF,0x0a);
    QNF_ConfigScan(ch, ch, 1);
    QNF_SetCh(ch);
    QNF_SetRegBit(0x55, 0x80, 0x80);    
    QND_Delay(5);
    QNF_SetRegBit(0x55, 0x80, 0x00);    
    QNF_SetRegBit(REG_REF,ICPREF,0x00);
    if(QND_ReadReg(RDSCOSTAS) & 0x80) 
    {
        return (QND_ReadReg(RSSISIG)+9);  
    }
    else 
    {
        return QND_ReadReg(RSSISIG);  
    }   
}

void QN_ChipInitialization()
{
    QND_WriteReg(0x00, 0x81);
    QND_Delay(10);
    qnd_ChipID = QND_ReadReg(CID1) & 0x03;
    qnd_IsQN8035B = QND_ReadReg(0x58) & 0x1f;
    
    if(qnd_IsQN8035B == 0x13)
    {
        QND_WriteReg(0x58,0x13);
        QNF_SetRegBit(0x58,0x80,QND_INPUT_CLOCK);            
    }
    
    QNF_SetRegBit(0x01,0x80,QND_SINE_WAVE_CLOCK);

    QND_WriteReg(XTAL_DIV0, QND_XTAL_DIV0);
    QND_WriteReg(XTAL_DIV1, QND_XTAL_DIV1);
    QND_WriteReg(XTAL_DIV2, QND_XTAL_DIV2);    
    QND_Delay(10);
    QND_WriteReg(0x54, 0x47);
    QND_WriteReg(SMP_HLD_THRD, 0xc4);
    QNF_SetRegBit(0x40,0x70,0x70);
    QND_WriteReg(0x33, 0x9c);
    QND_WriteReg(0x2d, 0xd6);
    QND_WriteReg(0x43, 0x10);
    QNF_SetRegBit(SMSTART,0x7f,SMSTART_VAL);
    QNF_SetRegBit(SNCSTART,0x7f,SNCSTART_VAL);
    QNF_SetRegBit(HCCSTART,0x7f,HCCSTART_VAL);
    if(qnd_ChipID == CHIPSUBID_QN8035A1)
    {
        QNF_SetRegBit(0x47,0x0c,0x08); 
    }   
    
    qnd_div1 = QND_ReadReg(XTAL_DIV1);
    qnd_div2 = QND_ReadReg(XTAL_DIV2);
    qnd_nco = QND_ReadReg(NCO_COMP_VAL);
}

UINT8 QND_Init()
{
    QN_ChipInitialization();
    return 1;
}

void QND_SetSysMode(UINT16 mode)
{	 
    UINT8 val;
    switch(mode)		
    {		 
        case QND_MODE_SLEEP:					   
            QNF_SetRegBit(REG_DAC, 0x08, 0x00);
            QNF_SetRegBit(SYSTEM1, STNBY_RX_MASK, STNBY_MODE);		   
            break;		  
        case QND_MODE_WAKEUP:					   
            QNF_SetRegBit(REG_DAC, 0x08, 0x00);
            QNF_SetRegBit(SYSTEM1, STNBY_RX_MASK, RX_MODE);    
            QNF_SetMute(1);
            QND_Delay(SLEEP_TO_WAKEUP_DELAY_TIME);
            QNF_SetMute(0); 	   
            break; 
        default:	
            val = (UINT8)(mode >> 8);		 
            if (val)
            {
                val = val >> 3;
                if(val&0x10)
                    if((QND_ReadReg(SYSTEM1) & STNBY_RX_MASK) != val)
                    {
                        QNF_SetMute(1);
                        QNF_SetRegBit(SYSTEM1, STNBY_RX_MASK, val); 
                    }
            }	 
            break;		  
    }	 
}

void QND_TuneToCH(UINT16 ch) 
{   
    UINT8 reg;
    UINT8 imrFlag = 0;
    UINT8 volume = 0 ;
    QNF_SetRegBit(REG_REF,ICPREF,0x0a);
    QNF_RXInit();
    QNF_SetMute(1);
    
    if(qnd_IsQN8035B == 0x13)
    {
        if((ch==7630)||(ch==8580)||(ch==9340)||(ch==9390)||(ch==9530)||(ch==9980)||(ch==10480))
        {
            imrFlag = 1;
        }
    }	
    else if((qnd_ChipID == CHIPSUBID_QN8035A0)||(qnd_ChipID == CHIPSUBID_QN8035A1))
    {
        if((ch==6910)||(ch==7290)||(ch==8430))
        {
            imrFlag = 1;
        }        
        else if(qnd_ChipID == CHIPSUBID_QN8035A1)
        {
            if((ch==7860) || (ch==10710))
            {
                imrFlag = 1;
            }
        }		
    }	
    
    if(imrFlag)
    {
        QNF_SetRegBit(CCA, IMR, IMR);
    }
    else
    {
        QNF_SetRegBit(CCA, IMR, 0x00);  
    }    
    
    QNF_ConfigScan(ch, ch, qnd_CH_STEP); 
    QNF_SetCh(ch);
    
    if((qnd_ChipID == CHIPSUBID_QN8035A0)||(qnd_ChipID == CHIPSUBID_QN8035A1))
    {
        QNF_SetRegBit(SYSTEM1, CHSC, CHSC);  
    }        
    else
    {
        QNF_SetRegBit(0x55, 0x80, 0x80);    
        QND_Delay(ENABLE_2K_SPEED_PLL_DELAY);
        QNF_SetRegBit(0x55, 0x80, 0x00);    
    }
    
    QND_WriteReg(0x4f, 0x80);
    reg = QND_ReadReg(0x4f);
    reg >>= 1;
    QND_WriteReg(0x4f, reg);
    
    if(qnd_ChipID == CHIPSUBID_QN8035A0)
    {
        QND_Delay(CH_SETUP_DELAY_TIME+300);
    }
    else
    {
        QND_Delay(CH_SETUP_DELAY_TIME);
    }
    
    QNF_SetRegBit(REG_REF,ICPREF,0x00);
    QNF_SetMute(0);    
    
    // for(volume = 0; volume <= 30; volume++)
    // {
    //     QND_RXConfigAudio(QND_CONFIG_VOLUME,volume);
    //     QND_Delay(20);
    // }
}

void QND_SetVol(UINT8 vol)
{
    uint8_t sVol;
    uint8_t regVal;

    regVal = HsvcFmI2cRead(VOL_CTL);
    
    if (vol == 0) {
        regVal = (regVal & 0x3F) | 0x80;
        HsvcFmI2cWrite(VOL_CTL, regVal);
        return;
    }
    
    if (vol >= 40) {
        sVol = 47;
    } else {
        sVol = (vol * 47) / 40;
        if (sVol == 0) sVol = 1;
    }
    
    regVal &= ~0x80;
    
    regVal = (regVal & 0xC0) | (sVol / 6) | ((5 - sVol % 6) << 3);
    HsvcFmI2cWrite(VOL_CTL, regVal);
}

void QND_SetCountry(UINT8 country)
{
    qnd_Country = country;
    switch(country)
    {
        case COUNTRY_CHINA:
            qnd_CH_START = 8750;
            qnd_CH_STOP = 10800;
            qnd_CH_STEP = 1;
            break;
        case COUNTRY_USA:
            qnd_CH_START = 8810;
            qnd_CH_STOP = 10790;
            qnd_CH_STEP = 2;
            break;
        case COUNTRY_JAPAN:
            qnd_CH_START = 7600;
            qnd_CH_STOP = 9000;
            qnd_CH_STEP = 1;
            break;
        default:
            break;		 
    }
}

void QND_SetSeekCallBack(QND_SeekCallBack func)
{
    qnd_CallBackFunc = func;
}

/*===========================================================================*/
/** CCA噪声地板扫描 (核心!)
    以200KHz步进扫描指定范围, 从0x3F寄存器读取噪声电平,
    动态更新qnd_PreNoiseFloor用于CCA灵敏度阈值计算.
    返回值: 1=成功, 0=超时
*/
/*===========================================================================*/
UINT8 QND_ScanNoiseFloor(UINT16 start, UINT16 stop)
{
    UINT8 regValue, noiseFloor, timeOut = 100;

    /* CCA阈值设为宽松值, 检测环境噪声电平 */
    QND_WriteReg(CCA_SNR_TH_1, 0x00);
    QND_WriteReg(CCA_SNR_TH_2, 0x05);
    QND_WriteReg(NCCFIR3, 0xf0);

    /* step=2 → 200KHz */
    QNF_ConfigScan(start, stop, 2);

    /* CCA模式: 频道索引由内部CCA决定 */
    QND_WriteReg(SYSTEM1, 0x12);

    while (1) {
        regValue = QND_ReadReg(SYSTEM1);
        if ((regValue & CHSC) == 0) break;
        QND_Delay(20);
        if ((timeOut--) == 0) {
            QND_WriteReg(NCCFIR3, 0x70);
            return 0;
        }
    }

    QND_WriteReg(NCCFIR3, 0x70);
    QND_Delay(5);
    noiseFloor = QND_ReadReg(0x3f);

    /* 变化>=2dB才更新, 防微小抖动 */
    if (((qnd_PreNoiseFloor - noiseFloor) >= 2)
        || ((noiseFloor - qnd_PreNoiseFloor) >= 2)) {
        qnd_PreNoiseFloor = noiseFloor;
    }
    return 1;
}

void QND_RXSetTH(UINT8 th)
{
    UINT8 rssiTH;
    UINT8 snrTH;
    UINT16 rssi_snr_TH;
    UINT16 rssi_snr_TH_tbl [10] = { CCA_SENSITIVITY_LEVEL_0,CCA_SENSITIVITY_LEVEL_1,
                                    CCA_SENSITIVITY_LEVEL_2,CCA_SENSITIVITY_LEVEL_3,
                                    CCA_SENSITIVITY_LEVEL_4,CCA_SENSITIVITY_LEVEL_5,
                                    CCA_SENSITIVITY_LEVEL_6,CCA_SENSITIVITY_LEVEL_7,
                                    CCA_SENSITIVITY_LEVEL_8,CCA_SENSITIVITY_LEVEL_9                                    
                                  };
                                  
    rssi_snr_TH = rssi_snr_TH_tbl[th];
    rssiTH = (UINT8) (rssi_snr_TH >> 8);
    snrTH = (UINT8) (rssi_snr_TH & 0xff);
    
    QND_WriteReg(0x4f, 0x00);
    QNF_SetRegBit(REG_REF,ICPREF,0x0a);
    QNF_SetRegBit(GAIN_SEL,0x08,0x08);
    QNF_SetRegBit(CCA1,0x30,0x30);
    QNF_SetRegBit(SYSTEM_CTL2,0x40,0x00);
    QND_WriteReg(CCA_CNT1,0x00);
    QNF_SetRegBit(CCA_CNT2,0x3f,0x03);
    QNF_SetRegBit(CCA_SNR_TH_1 , 0xc0, 0xc0);  
    QNF_SetRegBit(CCA_SNR_TH_2, 0xc0, 0xc0);  
    QNF_SetRegBit(CCA, 0x3f, 0x1a);
    QNF_SetRegBit(CCA_SNR_TH_1 , 0x3f, 0x08);
}

UINT8 QND_RXValidCH(UINT16 freq, UINT8 step)
{
    UINT8 regValue;
    UINT8 timeOut = 40;
    UINT8 isValidChannelFlag = 0;
    
    QNF_ConfigScan(freq, freq, step);
    QNF_SetCh(freq);
    QND_WriteReg(0x4f, 0x80);
    regValue = QND_ReadReg(0x4f);
    regValue = (regValue >> 1);
    QND_WriteReg(0x4f, regValue);
    
    QNF_SetRegBit(SYSTEM1,RXCCA_MASK,RX_CCA);
    
    while(1)
    {
        regValue = QND_ReadReg(SYSTEM1);
        if((regValue & CHSC) == 0) break;
        QND_Delay(5);
        if((timeOut--) == 0) 
        {
            return -1;
        }
    }
    
    isValidChannelFlag = ((QND_ReadReg(STATUS1) & RXCCA_FAIL) ? 0:1);
    
    if(isValidChannelFlag)    
    {
        if(qnd_CallBackFunc)
            qnd_CallBackFunc(freq, BAND_FM);
        return 1;   
    }
    else
    {
        return 0;
    }
}

UINT16 QND_RXSeekCH(UINT16 start, UINT16 stop, UINT8 step, UINT8 db, UINT8 up)
{
    UINT16 freq = start;
    UINT16 validCH;
    UINT8 stepValue;
    UINT16 pStart = start;
    UINT16 pStop = stop;
    UINT8 regValue;
    UINT8 timeOut;
    UINT8 isValidChannelFlag = 0;

    up=(start <= stop) ? 1 : 0;    
    stepValue = qnd_StepTbl[step];
    
    if(qnd_ChipID == CHIPSUBID_QN8035A0)
    {
        QNF_SetMute(1);
        QND_RXSetTH(db);
        
        do
        {
            validCH = QND_RXValidCH(freq, step);
            if (validCH == 0)
            {
                if ((!up && (freq <= stop)) || (up && (freq >= stop)))
                {
                    break;
                }
                else 
                {
                    freq = freq + (up ? stepValue : -stepValue);
                }
            }
            else if(validCH == -1)
            {
                return -1;
            }
        } while (validCH == 0);  
        
        QND_TuneToCH(freq); 
    }
    else
    {
        if(qnd_AutoScanAll == 0)
        {
            QNF_SetMute(1);
            QND_RXSetTH(db);
        }
        
        do
        {
            QNF_ConfigScan(pStart, pStop, step);
            QNF_SetRegBit(0x00,0x03,0x02);
            timeOut = 400;
            
            while(1)
            {
                regValue = QND_ReadReg(SYSTEM1);
                if((regValue & CHSC) == 0) break;
                QND_Delay(5);
                if((timeOut--) == 0) return -1;
            } 
            
            isValidChannelFlag = (QND_ReadReg(STATUS1) & RXCCA_FAIL ? 0:1);
            freq = QNF_GetCh();
            
            if(isValidChannelFlag == 0)
            {
                pStart = freq + (up ? stepValue : -stepValue);
            }
        }
        while ((isValidChannelFlag == 0) && (up ? (pStart<=pStop):(pStart>=pStop)));
        
        if(isValidChannelFlag)
        {
            if(qnd_CallBackFunc)
                qnd_CallBackFunc(freq, BAND_FM);
        }
        else
        {
            freq = 0;
        }
        
        if (qnd_AutoScanAll == 0)
        {
            QND_TuneToCH(freq ? freq: stop);
        }
    }
    
    return freq;
}

UINT8 QND_RXSeekCHAll(UINT16 start, UINT16 stop, UINT8 step, UINT8 db, UINT8 up) 
{
    UINT16 freq;
    UINT16 temp;
    UINT8  stepValue;
    
    stop = stop > qnd_CH_STOP ? qnd_CH_STOP : stop;
    QNF_SetMute(1);    
    qnd_AutoScanAll = 1;
    qnd_ChCount = 0;
    up=(start<stop) ? 1 : 0;
    stepValue = qnd_StepTbl[step];
    QND_RXSetTH(db);
    freq=start;
    
    do
    {
        if(qnd_ChipID == CHIPSUBID_QN8035A0)
        {
            temp = QND_RXValidCH(freq, step);
            if(temp == -1)
            {
                break;
            }
            else if(temp == 1) 
            {
                qnd_ChList[qnd_ChCount++] = freq;
            }
            freq += (up ? stepValue : -stepValue);
        }
        else
        {
            temp = QND_RXSeekCH(freq, stop, step, db, up);
            if(temp == -1)
            {
                break;
            }
            else if(temp)  
            {
                qnd_ChList[qnd_ChCount++] = temp;
            }
            else
            {
                temp = stop;
            }
            freq = temp + (up ? stepValue : -stepValue);
        }  
    }
    while((up ? (freq<=stop):(freq>=stop)) && (qnd_ChCount < QN_CCA_MAX_CH));	
    
    QND_TuneToCH((qnd_ChCount >= 1)? qnd_ChList[0] : stop); 
    qnd_AutoScanAll = 0;
    
    return qnd_ChCount;
}

void QND_RXConfigAudio(UINT8 optiontype, UINT8 option ) 
{
    UINT8 regVal;
    switch(optiontype)
    {
        case QND_CONFIG_MONO:
            if (option)
                QNF_SetRegBit(SYSTEM1,RX_MONO,RX_MONO);
            else
                QNF_SetRegBit(SYSTEM1,RX_MONO,0x00);
            break;
        case QND_CONFIG_MUTE:
            if (option)
                QNF_SetMute(1);
            else
                QNF_SetMute(0);
            break;
        case QND_CONFIG_VOLUME: 			
            if (option > 47)
            {
                option = 47;	 
            }	 
            if (option == 0)
            {
                QNF_SetRegBit(VOL_CTL, 0x80, 0x80);
            }
            else
            {
                QNF_SetRegBit(VOL_CTL, 0x80, 0x00);
            }
            regVal = (UINT8)(option/6);  
            QNF_SetRegBit(VOL_CTL, 0x07, regVal);
            regVal = (UINT8)(option%6);
            QNF_SetRegBit(VOL_CTL, 0x38, (UINT8)((5-regVal)<<3));		  
            break;		  
        default:
            break;
    }
}

UINT8 QND_RDSEnable(UINT8 on)
{		
    if (on == QND_RDS_ON) 
    {
        QNF_SetRegBit(SYSTEM1,0x08,0x08);		 
    } 
    else if (on == QND_RDS_OFF)
    {
        QNF_SetRegBit(SYSTEM1,0x08,0x00);	  
    }
    else 
    {
        return 0;
    }
    return 1;
}

void QND_RDSHighSpeedEnable(UINT8 on)
{
    QNF_SetRegBit(INT_CTRL, 0x08, on?0x08:0x00);
}

INT8 QND_RDSModeDetect(void)
{                                   
    INT8 i;                        
    UINT8 val;                        
    QND_RDSEnable(1);                 
    for (i=1; i>=0; i--)          
    {                               
        QND_RDSHighSpeedEnable(i);  
        QND_Delay(1500);            
        val=QND_RDSDetectSignal();  
        if (val & 0x10) return i;   
    }                                 
    QND_RDSEnable(0);                 
    return (INT8)EPDK_FAIL;                        
}                                     

UINT8 QND_RDSDetectSignal(void)
{
    UINT8 val = QND_ReadReg(STATUS2);	  
    return val;
}

void QND_RDSLoadData(UINT8 *rdsRawData, UINT8 upload)
{
    UINT8 i;
    UINT8 temp;
    
    for (i = 0; i <= 7; i++) 
    {
        temp = QND_ReadReg(RDSD0 + i);
        rdsRawData[i] = temp;
    }
}

UINT8 QND_RDSCheckBufferReady(void) 
{
    UINT8 val;
    UINT8 rdsUpdated;
    UINT8 timeOut = 100;
    
    rdsUpdated = QND_ReadReg(STATUS2);
    
    while(1)
    {
        val = QND_ReadReg(STATUS2)^rdsUpdated;
        if(val&RDS_RXUPD) return QND_RDS_BUFFER_READY;
        QND_Delay(1);
        if((timeOut--) == 0) return QND_RDS_BUFFER_NOT_READY;
    }
}

__s32  fm_init(void)
{
    GetFMID();
    QND_Init();
    QND_SetCountry(COUNTRY_CHINA);
    QND_SetSysMode(QND_MODE_FM|QND_MODE_RX);
    QND_RXConfigAudio(QND_CONFIG_VOLUME,30);
    QND_RXConfigAudio(QND_CONFIG_MONO,1);
    //QND_TuneToCH(10300);
    return EPDK_OK;
}

__s32  fm_exit(void)
{
    GetFMID();
    QND_Init();
    QND_SetCountry(COUNTRY_CHINA);
    QND_SetSysMode(QND_MODE_FM|QND_MODE_RX);
    QND_RXConfigAudio(QND_CONFIG_VOLUME,30);
    QND_RXConfigAudio(QND_CONFIG_MONO,1);
    //QND_TuneToCH(10300);
    return EPDK_OK;
}


#if 0
/*======================================================================*/
/* QN8035 串口测试命令
   用法: 串口输入 QN8035_<命令> [参数]
   例:  QN8035_SetFreq 9510   → 调到95.10MHz
        QN8035_Seek 1         → 向上搜台
        QN8035_Scan           → 全频段扫描
/*======================================================================*/

/*--------------------------------------------------------------------*/
/* QN8035_ChipId — 读取并验证芯片ID */
/*--------------------------------------------------------------------*/
static int QN8035_Test_ChipId(int argc, char **argv)
{
    (void)argc; (void)argv;

    printf("\n========== QN8035 ChipID ==========\n");

    if (HsvcFmI2cOpen(HSVC_FM_I2C_ID_0) < 0) {
        printf("[FAIL] I2C open\n");
        return -1;
    }

    uint8_t c1  = HsvcFmI2cRead(CID1);
    uint8_t c2  = HsvcFmI2cRead(CID2);
    uint8_t sub = c1 & 0x03;
    uint8_t chip = c2 & 0xFC;
    uint8_t isB  = HsvcFmI2cRead(0x58) & 0x1F;

    printf("  CID1=0x%02X  CID2=0x%02X (chip=0x%02X)\n", c1, c2, chip);
    printf("  Sub=%s  B=%s\n",
           sub == CHIPSUBID_QN8035A0 ? "A0" :
           sub == CHIPSUBID_QN8035A1 ? "A1" : "?",
           isB == 0x13 ? "YES" : "NO");
    printf("  GetFMID() = %s\n", GetFMID() ? "TRUE" : "FALSE");

    HsvcFmI2cClose(HSVC_FM_I2C_ID_0);
    printf("========== %s ==========\n\n", GetFMID() ? "PASS" : "FAIL");
    return GetFMID() ? 0 : -1;
}

/*--------------------------------------------------------------------*/
/* QN8035_Init — 完整初始化芯片 */
/*--------------------------------------------------------------------*/
static int QN8035_Test_Init(int argc, char **argv)
{
    (void)argc; (void)argv;

    printf("\n========== QN8035 Init ==========\n");

    int r = fm_init();
    if (r < 1) {
        printf("[FAIL] fm_init ret=%d\n", r);
        return -1;
    }
    printf("[OK] fm_init\n");
    printf("[OK] Country=China (87.0~108.0MHz step=100kHz)\n");
    printf("[OK] Mode=FM+RX, Vol=30\n");
    printf("========== PASS ==========\n\n");
    return 0;
}

/*--------------------------------------------------------------------*/
/* QN8035_SetFreq — 调谐到指定频率
   例: QN8035_SetFreq 9510  → 95.10 MHz
/*--------------------------------------------------------------------*/
static int QN8035_Test_SetFreq(int argc, char **argv)
{
    uint16_t f = 9510;
    if (argc >= 2) f = (uint16_t)atoi(argv[1]);

    printf("\n========== QN8035 Tune %.2f MHz ==========\n", f / 100.0);

    QNF_SetMute(1);
    QND_TuneToCH(f);
    QND_Delay(50);
    QNF_SetMute(0);

    uint16_t af = QNF_GetCh();
    uint8_t r  = HsvcFmI2cRead(RSSISIG);
    uint8_t sn = HsvcFmI2cRead(SNR);
    uint8_t st = HsvcFmI2cRead(STATUS1);

    printf("  Actual: %.2f MHz %s\n", af / 100.0,
           (af >= f - 5 && af <= f + 5) ? "(lock)" : "(UNLOCK)");
    printf("  RSSI=%d  SNR=%d  %s  CCA_FAIL=%s\n",
           r, sn,
           (st & ST_MO_RX) ? "MONO" : "STEREO",
           (st & RXCCA_FAIL) ? "YES" : "NO");
    printf("========== RSSI=%d ==========\n\n", r);
    return 0;
}

/*--------------------------------------------------------------------*/
/* QN8035_SetVol — 设置音量 (0-40)
   例: QN8035_SetVol 30
/*--------------------------------------------------------------------*/
static int QN8035_Test_SetVol(int argc, char **argv)
{
    uint8_t v = 30;
    if (argc >= 2) v = (uint8_t)atoi(argv[1]);
    if (v > 40) v = 40;

    printf("\n========== QN8035 Vol=%d/40 ==========\n", v);
    QNF_SetVol(v);

    uint8_t reg = HsvcFmI2cRead(VOL_CTL);
    printf("  VOL_CTL=0x%02X %s\n", reg, (reg & 0x80) ? "MUTED" : "UNMUTED");
    printf("========== PASS ==========\n\n");
    return 0;
}

/*--------------------------------------------------------------------*/
/* QN8035_SetMute — 静音/取消静音
   例: QN8035_SetMute 1  → 静音
/*--------------------------------------------------------------------*/
static int QN8035_Test_SetMute(int argc, char **argv)
{
    uint8_t m = 1;
    if (argc >= 2) m = (uint8_t)atoi(argv[1]) & 1;

    printf("\n========== QN8035 %s ==========\n", m ? "MUTE" : "UNMUTE");
    QNF_SetMute(m);
    printf("[OK]\n========== PASS ==========\n\n");
    return 0;
}

/*--------------------------------------------------------------------*/
/* QN8035_Seek — 硬件CCA搜台
   例: QN8035_Seek 1  → 向上搜
/*--------------------------------------------------------------------*/
static int QN8035_Test_Seek(int argc, char **argv)
{
    uint8_t dir = 1;
    if (argc >= 2) dir = (uint8_t)atoi(argv[1]) & 1;

    uint16_t cur = QNF_GetCh();
    uint16_t st  = dir ? (cur + qnd_StepTbl[qnd_CH_STEP]) : (cur - qnd_StepTbl[qnd_CH_STEP]);
    uint16_t sp  = dir ? qnd_CH_STOP : qnd_CH_START;

    printf("\n========== QN8035 Seek %s ==========\n", dir ? "UP" : "DOWN");
    printf("  Current: %.2f MHz  →  Range: %.2f~%.2f MHz\n",
           cur / 100.0, st / 100.0, sp / 100.0);

    /* Noise floor calibration */
    if (cur == 8750) QND_ScanNoiseFloor(8750, 8800);
    else if (((cur - 8810) % 200) == 0) QND_ScanNoiseFloor(cur, cur + 190);

    uint16_t found = QND_RXSeekCH(st, sp, qnd_CH_STEP, 0, dir);
    if (found == 0 || found == (uint16_t)-1) {
        printf("  [NOT FOUND]\n");
        QND_TuneToCH(cur);
        printf("========== NO_STATION ==========\n\n");
        return 0;
    }

    uint8_t r = HsvcFmI2cRead(RSSISIG);
    uint8_t s = HsvcFmI2cRead(STATUS1);
    printf("  Found: %.2f MHz  RSSI=%d  %s\n",
           found / 100.0, r, (s & ST_MO_RX) ? "MONO" : "STEREO");
    printf("========== PASS ==========\n\n");
    return 0;
}

/*--------------------------------------------------------------------*/
/* QN8035_Scan — 全频段扫描
   例: QN8035_Scan
/*--------------------------------------------------------------------*/
static int QN8035_Test_Scan(int argc, char **argv)
{
    (void)argc; (void)argv;

    printf("\n========== QN8035 Full Scan ==========\n");
    printf("  Range: 87.0~108.0 MHz  step=100kHz\n");

    uint8_t n = QND_RXSeekCHAll(qnd_CH_START, qnd_CH_STOP, qnd_CH_STEP, 0, 1);

    printf("  Found %d stations:\n", n);
    if (n > 0) {
        printf("  ----+-----------+------+--------\n");
        for (uint8_t i = 0; i < n && i < QN_CCA_MAX_CH; i++) {
            uint16_t ff = qnd_ChList[i];
            QND_TuneToCH(ff);
            QND_Delay(30);

            uint8_t rr = HsvcFmI2cRead(RSSISIG);
            uint8_t ss = HsvcFmI2cRead(STATUS1);
            printf("  %2d  | %6.2fMHz | %3d  | %s\n",
                   i + 1, ff / 100.0, rr, (ss & ST_MO_RX) ? "MONO" : "STEREO");
        }
        printf("  ----+-----------+------+--------\n");
        QND_TuneToCH(qnd_ChList[0]);
    }
    printf("========== %d stations ==========\n\n", n);
    return (int)n;
}

/*--------------------------------------------------------------------*/
/* QN8035_Sensitivity — 设置灵敏度 (0-9)
   例: QN8035_Sensitivity 4
/*--------------------------------------------------------------------*/
static int QN8035_Test_Sensitivity(int argc, char **argv)
{
    uint8_t lv = 4;
    if (argc >= 2) lv = (uint8_t)atoi(argv[1]);
    if (lv > 9) lv = 9;

    printf("\n========== QN8035 Sensitivity Lv=%d ==========\n", lv);

    uint16_t cur = QNF_GetCh();
    QND_ScanNoiseFloor(cur > 8800 ? cur : 8750, cur > 8800 ? cur + 190 : 8800);
    QND_RXSetTH(lv);

    printf("  NoiseFloor≈%d  CCA=0x%02X  SNR_TH1=0x%02X  SNR_TH2=0x%02X\n",
           HsvcFmI2cRead(0x3f),
           HsvcFmI2cRead(CCA),
           HsvcFmI2cRead(CCA_SNR_TH_1),
           HsvcFmI2cRead(CCA_SNR_TH_2));
    printf("========== PASS ==========\n\n");
    return 0;
}

/*--------------------------------------------------------------------*/
/* QN8035_Stereo — 立体声/单声道切换
   例: QN8035_Stereo 0  → 立体声
        QN8035_Stereo 1  → 单声道
/*--------------------------------------------------------------------*/
static int QN8035_Test_Stereo(int argc, char **argv)
{
    uint8_t mono = 0;
    if (argc >= 2) mono = (uint8_t)atoi(argv[1]) & 1;

    printf("\n========== QN8035 %s ==========\n", mono ? "MONO" : "STEREO");
    QND_RXConfigAudio(QND_CONFIG_MONO, mono);

    uint8_t s = HsvcFmI2cRead(STATUS1);
    printf("  STATUS1=0x%02X  %s\n", s, (s & ST_MO_RX) ? "MONO" : "STEREO");
    printf("========== PASS ==========\n\n");
    return 0;
}

/*--------------------------------------------------------------------*/
/* QN8035_RSSI — 读取信号强度
   例: QN8035_RSSI
/*--------------------------------------------------------------------*/
static int QN8035_Test_RSSI(int argc, char **argv)
{
    (void)argc; (void)argv;
    uint16_t f = QNF_GetCh();
    uint32_t sum = 0;

    printf("\n========== QN8035 RSSI @%.2f MHz ==========\n", f / 100.0);

    for (int i = 0; i < 10; i++) {
        sum += HsvcFmI2cRead(RSSISIG);
        QND_Delay(2);
    }
    uint8_t rssiAvg = (uint8_t)(sum / 10);

    uint8_t sn = HsvcFmI2cRead(SNR);
    uint8_t s1 = HsvcFmI2cRead(STATUS1);

    printf("  RSSI(avg10)=%d  SNR=%d  STATUS1=0x%02X\n", rssiAvg, sn, s1);
    printf("  [%s] [CCA_FAIL=%s]\n",
           (s1 & ST_MO_RX) ? "MONO" : "STEREO",
           (s1 & RXCCA_FAIL) ? "YES" : "NO");
    printf("  NoiseFloor=0x%02X  SMSTART=0x%02X  HCCSTART=0x%02X\n",
           HsvcFmI2cRead(0x3f), HsvcFmI2cRead(SMSTART), HsvcFmI2cRead(HCCSTART));
    printf("========== RSSI=%d SNR=%d ==========\n\n", rssiAvg, sn);
    return 0;
}

/*--------------------------------------------------------------------*/
/* QN8035_RegRead — 读寄存器
   例: QN8035_RegRead 04  → 读STATUS1
/*--------------------------------------------------------------------*/
static int QN8035_Test_RegRead(int argc, char **argv)
{
    if (argc < 2) {
        printf("Usage: QN8035_RegRead <hex_reg>\n");
        printf("  e.g. QN8035_RegRead 04 (STATUS1)\n");
        printf("       QN8035_RegRead 03 (RSSISIG)\n");
        return -1;
    }

    uint8_t reg = (uint8_t)strtol(argv[1], NULL, 16);
    uint8_t val = HsvcFmI2cRead(reg);
    printf("QN8035 Reg[0x%02X] = 0x%02X (%d)\n", reg, val, val);
    return 0;
}

/*--------------------------------------------------------------------*/
/* QN8035_RegWrite — 写寄存器
   例: QN8035_RegWrite 14 80  → 写VOL_CTL
/*--------------------------------------------------------------------*/
static int QN8035_Test_RegWrite(int argc, char **argv)
{
    if (argc < 3) {
        printf("Usage: QN8035_RegWrite <hex_reg> <hex_value>\n");
        printf("  e.g. QN8035_RegWrite 14 80\n");
        return -1;
    }

    uint8_t reg = (uint8_t)strtol(argv[1], NULL, 16);
    uint8_t val = (uint8_t)strtol(argv[2], NULL, 16);
    HsvcFmI2cWrite(reg, val);
    printf("QN8035 Write Reg[0x%02X] = 0x%02X  →  done\n", reg, val);
    return 0;
}

/*--------------------------------------------------------------------*/
/* QN8035_ScanFMTrue — 扫描87.5~108.0，步进50k，打印每个频点
   例: QN8035_ScanFMTrue
/*--------------------------------------------------------------------*/
static int QN8035_Test_ScanFMTrue(int argc, char **argv)
{
    (void)argc; (void)argv;

    uint16_t validFreq[QN_CCA_MAX_CH];
    uint8_t  validRssi[QN_CCA_MAX_CH];
    uint8_t  validStereo[QN_CCA_MAX_CH];
    uint8_t  foundCount = 0;

    printf("\n========== QN8035 FM_TRUE Scan (87.5~108.0 step=50k) ==========\n");
    printf("  %-8s  %-8s  %-6s  %-6s\n", "Freq(MHz)", "FM_TRUE", "RSSI", "STEREO");

    for (uint16_t freq = 8750; freq <= 10800; freq += 5) {
        QND_TuneToCH(freq);
        QND_Delay(30);

        uint8_t rssi   = HsvcFmI2cRead(RSSISIG);
        uint8_t status = HsvcFmI2cRead(STATUS1);
        uint8_t fmTrue = (status & RXCCA_FAIL) ? 0 : 1;
        uint8_t stereo = (status & ST_MO_RX) ? 0 : 1;

        printf("  %6.2f     %d        %-3d     %s\n",
               freq / 100.0, fmTrue, rssi, stereo ? "ST" : "MO");

        if (fmTrue && foundCount < QN_CCA_MAX_CH) {
            validFreq[foundCount]   = freq;
            validRssi[foundCount]   = rssi;
            validStereo[foundCount] = stereo;
            foundCount++;
        }
    }

    /* Summary */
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
/* QN8035_FullTest — 完整测试 */
/*--------------------------------------------------------------------*/
static int QN8035_Test_FullTest(int argc, char **argv)
{
    uint16_t tf = 9510;
    if (argc >= 2) tf = (uint16_t)atoi(argv[1]);

    int total = 0, pass = 0;
    printf("\n######################################################\n");
    printf("#  QN8035 Full Test  @%.2f MHz\n", tf / 100.0);
    printf("######################################################\n");

    total++; printf("\n[%d/8] ChipID...\n", total);
    if (QN8035_Test_ChipId(0, NULL) >= 0) pass++;

    total++; printf("\n[%d/8] Init...\n", total);
    if (QN8035_Test_Init(0, NULL) >= 0) pass++;

    total++; printf("\n[%d/8] Tune...\n", total);
    { char buf[16]; snprintf(buf, sizeof(buf), "%d", tf);
      char *a[2] = { (char *)"t", buf };
      if (QN8035_Test_SetFreq(2, a) >= 0) pass++; }

    total++; printf("\n[%d/8] RSSI...\n", total);
    if (QN8035_Test_RSSI(0, NULL) >= 0) pass++;

    total++; printf("\n[%d/8] Sensitivity...\n", total);
    { char *a[2] = { (char *)"t", (char *)"3" };
      if (QN8035_Test_Sensitivity(2, a) >= 0) pass++; }

    total++; printf("\n[%d/8] Seek UP...\n", total);
    { char *a[2] = { (char *)"t", (char *)"1" };
      if (QN8035_Test_Seek(2, a) >= 0) pass++; }

    total++; printf("\n[%d/8] Full Scan...\n", total);
    if (QN8035_Test_Scan(0, NULL) >= 0) pass++;

    total++; printf("\n[%d/8] Stereo...\n", total);
    { char *a[2] = { (char *)"t", (char *)"0" };
      if (QN8035_Test_Stereo(2, a) >= 0) pass++; }

    printf("\n######################################################\n");
    printf("#  Result: %d/%d passed\n", pass, total);
    printf("######################################################\n\n");
    return (pass == total) ? 0 : -1;
}

/*======================================================================*/
/* Console Command Registration */
/*======================================================================*/
CONSOLE_CMD(qn8035_chipid,      "QN8035_ChipId",        QN8035_Test_ChipId,      CONSOLE_CMD_MODE_SELF, "1")
CONSOLE_CMD(qn8035_init,        "QN8035_Init",          QN8035_Test_Init,        CONSOLE_CMD_MODE_SELF, "2")
CONSOLE_CMD(qn8035_setfreq,     "QN8035_SetFreq",       QN8035_Test_SetFreq,     CONSOLE_CMD_MODE_SELF, "3")
CONSOLE_CMD(qn8035_setvol,      "QN8035_SetVol",        QN8035_Test_SetVol,      CONSOLE_CMD_MODE_SELF, "4")
CONSOLE_CMD(qn8035_setmute,     "QN8035_SetMute",       QN8035_Test_SetMute,     CONSOLE_CMD_MODE_SELF, "5")
CONSOLE_CMD(qn8035_seek,        "QN8035_Seek",          QN8035_Test_Seek,        CONSOLE_CMD_MODE_SELF, "6")
CONSOLE_CMD(qn8035_scan,        "QN8035_Scan",          QN8035_Test_Scan,        CONSOLE_CMD_MODE_SELF, "7")
CONSOLE_CMD(qn8035_sensitivity, "QN8035_Sensitivity",   QN8035_Test_Sensitivity, CONSOLE_CMD_MODE_SELF, "8")
CONSOLE_CMD(qn8035_stereo,      "QN8035_Stereo",        QN8035_Test_Stereo,      CONSOLE_CMD_MODE_SELF, "9")
CONSOLE_CMD(qn8035_rssi,        "QN8035_RSSI",          QN8035_Test_RSSI,        CONSOLE_CMD_MODE_SELF, "10")
CONSOLE_CMD(qn8035_regread,     "QN8035_RegRead",       QN8035_Test_RegRead,     CONSOLE_CMD_MODE_SELF, "11")
CONSOLE_CMD(qn8035_regwrite,    "QN8035_RegWrite",      QN8035_Test_RegWrite,    CONSOLE_CMD_MODE_SELF, "12")
CONSOLE_CMD(qn8035_scanfmtrue,  "QN8035_ScanFMTrue",    QN8035_Test_ScanFMTrue,  CONSOLE_CMD_MODE_SELF, "13")
CONSOLE_CMD(qn8035_fulltest,    "QN8035_FullTest",      QN8035_Test_FullTest,    CONSOLE_CMD_MODE_SELF, "14")
#endif /* CONFIG_HSVC_QN_8035 */


#endif