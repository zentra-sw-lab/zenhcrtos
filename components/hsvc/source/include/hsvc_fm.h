
#ifndef __HSVC_FM_H__
#define __HSVC_FM_H__

#include <stdint.h>
#include <stdbool.h>
#include <stdlib.h>

#ifdef __cplusplus
extern "C" {
#endif

//#define CONFIG_HSVC_QN_8035 1

#define HSVC_FM_SERVICE "MYFM"
#define MAX_CHANNELS 18
#define SCAN_STEP 50
#define RSSI_THRESHOLD 100
#define DEFAULT_FREQ 9510

/* Common FM mode constants (works across both QN8035 and GF35) */
#define FM_MODE_SLEEP                   0
#define FM_MODE_WAKEUP                  1        

typedef struct {
    uint16_t freq;       
    uint8_t rssi;        
    uint8_t stereo;       
    uint8_t quality;     
    uint8_t valid;   
}FM_ChannelInfo_t;
static FM_ChannelInfo_t g_channels[MAX_CHANNELS]; 
static uint8_t g_channel_count = 0;               
static uint8_t g_current_index = 0;               
static uint16_t g_current_freq = DEFAULT_FREQ;    

typedef enum {
    HSVC_FM_I2C_MSG_OPEN,
    HSVC_FM_I2C_MSG_CLOSE,
	HSVC_FM_I2C_MSG_TRANSFER,
	HSVC_FM_I2C_MSG_WRITE,
    HSVC_FM_I2C_MSG_READ,
    HSVC_FM_MSG_OPEN_SESSION,
    HSVC_FM_MSG_DEV_STOP,
	HSVC_FM_MSG_DEV_INIT,
	HSVC_FM_MSG_SET_FREQ,
	HSVC_FM_MSG_SET_MUTE,
	HSVC_FM_MSG_SET_VOL,
	HSVC_FM_MSG_SEEK_UP,
	HSVC_FM_MSG_SEEK_DOWN,
	HSVC_FM_MSG_SCAN_ALL_CHANNELS,
	HSVC_FM_MSG_RX_SEEK_CHANNEL,
	HSVC_FM_MSG_GET_CHANNEL_FREQ,
	HSVC_FM_MSG_RX_QUICK_SEEK_CHANNEL,
    HSVC_FM_MSG_CHECK_CHANNEL_IS_VALID,
    HSVC_FM_MSG_SET_SENSITIVITY,
    HSVC_FM_MSG_SET_COUNTRY,
    HSVC_FM_MSG_SET_STEREO,
}HsvcFmMsgType;

typedef enum {
    HSVC_FM_NOTIFY_INIT_FAILED ,     
    HSVC_FM_NOTIFY_SCAN_COMPLETE,       
    HSVC_FM_NOTIFY_CHANNEL_CHANGED,     
} HsvcFmNotifyType;

typedef enum {
    HSVC_FM_I2C_ID_NONE,
    HSVC_FM_I2C_ID_0,  
    HSVC_FM_I2C_ID_1,    
    HSVC_FM_I2C_ID_2,      
    HSVC_FM_I2C_ID_3,     
}HSVC_FM_I2C_ID;

typedef struct {
    uint16_t addr;      
    uint16_t flags;   
    uint16_t length;    
}HsvcFmI2cMsg;

typedef struct {
    int id;            
    int msgc;           
    HsvcFmI2cMsg msgv[3]; 
    uint8_t *buffer;   
}HsvcFmI2cReq;

typedef struct {
    uint8_t type;         
    uint8_t reserved[3];  
    uint32_t data[2];      
}FmMessageData;

struct HsvcFmsetscanRange{
	uint32_t start_freq;
	uint32_t end_freq;
};

typedef struct {
    uint8_t HsvcFmI2cReadData[256];  
} HsvcFmI2cTransferResp;

int HsvcFmI2cWrite(uint8_t reg, uint8_t value);
uint8_t HsvcFmI2cRead(uint8_t reg);
int HsvcFmI2cSetRegBit(uint8_t reg, uint8_t bitMask, uint8_t data_val);

/* GF35 16-bit I2C functions (implemented in hsvc_fm.c) */
#define GF35_I2C_ADDR_SHIFTED          0x30    /* 0x60 >> 1 */
int  HsvcGf35I2cWrite16(uint8_t reg, uint16_t value);
int  HsvcGf35I2cRead16(uint8_t reg, uint16_t *value);
int  HsvcGf35I2cOpen(void);
int  HsvcGf35I2cClose(void);

/*===========================================================================*/
/* Driver function mapping macros
 * These map _Fm_* abstract functions to the selected chip driver.
 *===========================================================================*/
#if defined(CONFIG_HSVC_QN_8035) && defined(CONFIG_HSVC_GF35)
    #error "Only one FM chip can be selected."
#elif defined(CONFIG_HSVC_QN_8035)
    #define _Fm_SetMute        QNF_SetMute
    #define _Fm_SetVol         QNF_SetVol
    #define _Fm_GetCh          QNF_GetCh
    #define _Fm_SetCh          QNF_SetCh
    #define _Fm_GetChFrq       QNF_GetCh
    #define _Fm_TuneToCH       QND_TuneToCH
    #define _Fm_GetRssi        QND_GetRSSI
    #define _Fm_SetSensitivity QND_RXSetTH
    #define _Fm_Init           fm_init
    #define _Fm_SetSysMode     QND_SetSysMode
    #define _Fm_RxValidCh      QND_RXValidCH
    #define _Fm_RXSeekCH       QND_RXSeekCH
    #define _Fm_RXSeekCHAll    QND_RXSeekCHAll
    #define _Fm_SetCountry     QND_SetCountry
    #define _Fm_SetStereo      QND_RXConfigAudio

#elif defined(CONFIG_HSVC_GF35)
    #define _Fm_SetMute        GF35_SetMute
    #define _Fm_SetVol         GF35_SetVolume
    #define _Fm_GetCh          GF35_GetCh
    #define _Fm_SetCh          GF35_SetCh
    #define _Fm_GetChFrq       GF35_GetFreq
    #define _Fm_TuneToCH       GF35_TuneToCH
    #define _Fm_GetRssi        GF35_GetRssiAtCh
    #define _Fm_SetSensitivity GF35_SetSensitivity
    #define _Fm_Init           GF35_Init
    #define _Fm_SetSysMode     GF35_SetSysMode
    #define _Fm_RxValidCh      GF35_RxValidCh
    #define _Fm_RXSeekCH       GF35_RXSeekCH
    #define _Fm_RXSeekCHAll    GF35_RXSeekCHAll
    #define _Fm_SetCountry     GF35_SetCountry
    #define _Fm_SetStereo      GF35_RXConfigAudio

#endif

#ifdef __cplusplus
}
#endif

#endif /* __HSVC_FM_H__ */