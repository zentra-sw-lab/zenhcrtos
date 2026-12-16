
#ifndef _HSVC_CS2313_H_
#define _HSVC_CS2313_H_

typedef unsigned char   u8;
typedef unsigned short  u16;
typedef unsigned int    u32;

#define HSVC_CS2313_SERVICE "CS2313"
#define ON                      1
#define OFF                     0
#define CS2313_Addr             0x88          // 芯片地址
#define Stereo1                 0x00          // 音源通道选择
#define Stereo2                 0x01
#define Stereo3                 0x02
#define Stereo4                 0x03
#define VolCtrlCmd              0x00          // 控制命令
#define ATTRLCtrlCmd            0xc0
#define ATTRRCtrlCmd            0xe0
#define ATTFLCtrlCmd            0x80
#define ATTFRCtrlCmd            0xa0
#define SwitchCtrlCmd           0x40
#define BassCtrlCmd             0x60
#define TreblwCtrlCmd           0x70
#define GAIN0                   0x18          //0dB
#define GAIN1                   0x10          //0.75dB
#define GAIN2                   0x08          //7.5dB
#define GAIN3                   0x00          //12.25dB
#define LOUDON                  0x00
#define LOUDOFF                 0x04
#define Volume_Default          45//10            // 默认值
#define Treble_Default          20//7
#define Bass_Default            20//7
#define Vol_Max_Val             60//20
 
#define MAIN_VOL_MAX            60 //主音量最大值
#define MAIN_VOL_DEFAULT        45 //主音量默认值
#define BAS_TRE_MAX             14 //高低音最大值(0~14共15档, 7为中心0dB)
#define BAS_TRE_DEFAULT         7  //高低音默认值(中心)
 
#define USER                    0x00          // 音效
#define POP                     0x01
#define CLAS                    0x02
#define ROCK                    0x03
#define JAZZ                    0x04
#define NORMAL                  0x05
 
// 极限控制，用于判断指定值是否超过一维数组大小，若超过则修改成数组大小
#define GETARRSIZE(arr) ((sizeof(arr)/sizeof(arr[0])))
#define ISVal(variable, _arr) (variable > GETARRSIZE(_arr) - 1 ? variable = GETARRSIZE(_arr) - 1 : variable)
 
 
#define CS2313_MAIN_CH          Stereo1 //BT/MUSIC
#define CS2313_FM_CH            Stereo2 //FM通道Stereo3
#define CS2313_AUX_CH           Stereo3 //AUX通道
#define CS2313_MUTE_CH          Stereo1 //静音---设置到空的通道
#define CS2313_GAIN_DEFAULE     GAIN0   //默认增益12.25dB
#define CS2313_FM_INPUT_CH      3       //应用层 FM 实际使用的逻辑通道
#define CS2313_FM_INPUT_GAIN    GAIN0   //FM 输入增益 +0dB
 
 
#define IIC_DATA                2       //PB2
#define IIC_CLK                 1       //PB1
#define DATA_DE                 GPIOBDE
#define CLK_DE                  GPIOBDE
#define DATA_DIR                GPIOBDIR
#define CLK_DIR                 GPIOBDIR
#define DATA_PU                 GPIOBPU
#define CLK_PU                  GPIOBPU
#define DATA_PORT               GPIOB
#define CLK_PORT                GPIOB
 
#define IIC_DATA_CLK_OUT()      DATA_DE |= BIT(IIC_DATA);CLK_DE |= BIT(IIC_CLK);\
                                DATA_PU &= ~BIT(IIC_DATA);CLK_PU &= ~BIT(IIC_CLK);\
                                DATA_DIR &= ~BIT(IIC_DATA);DATA_DIR &= ~BIT(IIC_CLK);delay_us(10);
#define IIC_DATA_IN()           DATA_DIR |= BIT(IIC_DATA);DATA_PU |= BIT(IIC_DATA);
#define IIC_DATA_OUT()          DATA_PU |= BIT(IIC_DATA); DATA_DIR &= ~BIT(IIC_DATA);
#define IIC_DATA_CLK_HIGH()     DATA_PORT |= BIT(IIC_DATA);DATA_PORT |= BIT(IIC_CLK);
#define IIC_DATA_HIGH()         DATA_PORT |= BIT(IIC_DATA);
#define IIC_DATA_LOW()          DATA_PORT &= ~BIT(IIC_DATA);
#define IIC_CLK_HIGH()          CLK_PORT |= BIT(IIC_CLK);
#define IIC_CLK_LOW()           CLK_PORT &= ~BIT(IIC_CLK);
#define IIC_DATA_IS_HIGH()      (DATA_PORT & BIT(IIC_DATA))
 
typedef struct
{
    u8 CrtAudioCh;  //音频通道
    u8 LoudnessSta; //响度
    u8 MasterVolVal;//主音量
    //u8 TempVolVal;  //
    u8 TrebleVal;   //高音
    u8 BassVal;     //低音
    u8 FadeVal;     //增益
    u8 BalVal;      //均衡
    u8 EQ;          //EQ
    u8 LoudFR;      //声道1(FR)响度缓存
    u8 LoudFL;      //声道2(FL)响度缓存
    u8 LoudRR;      //声道3(RR)响度缓存
    u8 LoudRL;      //声道4(RL)响度缓存
} CS2313_type;
extern CS2313_type CS2313_ctl;

typedef struct {
	u8 ch;
	u8 val;
} HsvcLoudnessReq;
 
// void set_CS2313_channel(u8 channel);
// void CS2313_set_volume(u8 val);
// void CS2313_set_treble(u8 val);
// void CS2313_set_bass(u8 val);
// void CS2313_init(void);
 
typedef enum {
    HSVC_CS2313_I2C_ID_NONE,
    HSVC_CS2313_I2C_ID_0,  
    HSVC_CS2313_I2C_ID_1,    
    HSVC_CS2313_I2C_ID_2,      
    HSVC_CS2313_I2C_ID_3,     
}HSVC_CS2313_I2C_ID;

typedef enum {
    HSVC_CS2313_MSG_INIT,
    HSVC_CS2313_MSG_SET_VOLUME,
    HSVC_CS2313_MSG_SET_TREBLE,
    HSVC_CS2313_MSG_SET_BASS,
    HSVC_CS2313_MSG_SET_MUTE,
    HSVC_CS2313_MSG_SET_LOUDNESS,
    HSVC_CS2313_MSG_SET_EQ,
    HSVC_CS2313_MSG_SET_AUDIO_SWITCH,
    HSVC_CS2313_MSG_SET_LOUDNESS_SET,
}HsvcCs2313MsgType;

#endif //#ifndef _CS2313_H_
 