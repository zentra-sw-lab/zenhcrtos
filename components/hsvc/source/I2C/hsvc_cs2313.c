#include <dirent.h>
#include <errno.h>
#include <stdbool.h>
#include <unistd.h>
#include <stdint.h>
#include <stdio.h>
#include <pthread.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <string.h>
#include <stdlib.h>
#include <time.h>
#ifdef __linux__
#include <ctype.h>
#else
#include <linux/ctype.h>
#include <nuttx/mtd/mtd.h>
#include <sys/mount.h>
#endif
#include <log_inner.h>
#include "hsvc_fm.h"
#include "hsvc_com.h"
#include <nuttx/i2c/i2c_master.h>
#include "hsvc_fm.h"
#include "hsvc_cs2313.h"
#include "hsvc_i2c.h"

static int fd_group[4] = { -1, -1, -1, -1 };
static int fd_refs[4] = { 0 };
#define ARRAY_SIZE(a) (sizeof(a)/sizeof(a[0]))
CS2313_type CS2313_ctl;
const unsigned char ToneTbl[BAS_TRE_MAX+1]=
{
    /* 共15档，索引0~14对应滑条值-7~+7，索引7(滑条0)为中心0dB */
    0x00,//-14dB  滑条-7
    0x01,//-12dB  滑条-6
    0x02,//-10dB  滑条-5
    0x03,//-8dB   滑条-4
    0x04,//-6dB   滑条-3
    0x05,//-4dB   滑条-2
    0x06,//-2dB   滑条-1
    0x07,//0dB    滑条 0 (中心)
    0x0e,//+2dB   滑条+1
    0x0d,//+4dB   滑条+2
    0x0c,//+6dB   滑条+3
    0x0b,//+8dB   滑条+4
    0x0a,//+10dB  滑条+5
    0x09,//+12dB  滑条+6
    0x08,//+14dB  滑条+7
};

/* 音效 */
const unsigned char SoundEffect[5][2]=
{
    /*  bass   treble  effect */
    {0x0e,0x0d},  /*  02db   04db    pop   流行 */
    {0x0e,0x0e},  /*  02db   02db    clas  古典 */
    {0x0c,0x07},  /*  06db   00db    rock  摇滚 */
    {0x0a,0x0e},  /*  10db   02db    jazz  爵士 */
    {0x07,0x07},  /*  00db   00db    normal正常 */
};

unsigned char MasterVolTbl[]=  
{
    0x3f,//-78.75dB 声音从小到大
    0x20,//-40.00dB
    0x1e,//-37.50dB
    0x1c,//-35.00dB
    0x1a,//-32.50dB
    0x18,//-30.00dB
    0x16,//-27.50dB
    0x14,//-25.00dB
    0x12,//-22.50dB
    0x10,//-20.00dB
    0x0e,//-17.50dB
    0x0c,//-15.00dB
    0x0a,//-12.50dB
    0x08,//-10.00dB
    0x06,//-7.50dB
    0x04,//-5.00dB
    0x02,//-2.50dB
    0x00,//-0.00dB
};

const unsigned char BalanceFaderTbl[13][2]=
{
    //rear  front……fader
    //right left ……balance
    {0x06,0x00},
    {0x05,0x00},
    {0x04,0x00},
    {0x03,0x00},
    {0x02,0x00},
    {0x01,0x00},
    {0x00,0x00},
    {0x00,0x01},
    {0x00,0x02},
    {0x00,0x03},
    {0x00,0x04},
    {0x00,0x05},
    {0x00,0x06},
};
const unsigned char ATT_TBL[13]=
{
    0x00,
    0x03,
    0x06,
    0x09,
    0x0c,
    0x0f,
    0x1f,
    0x1f,
    0x1f,
    0x1f,
    0x1f,
    0x1f,
    0x1f,
};

const unsigned char ATT[14] = {
    0x00,   // 0dB
    0x01,   // -1.25dB
    0x02,   // -2.5dB
    0x03,   // -3.75dB
    0x04,   // -5dB
    0x05,   // -6.25dB
    0x06,   // -7.5dB
    0x07,   // -8.75dB
    0x08,   // -10dB
    0x10,   // -20dB
    0x13,   // -25dB
    0x18,   // -30dB
    0x1e,   //-37.50dB
    0x1F,   // 静音
};
 
static int HsvcCs2313cOpen(HSVC_CS2313_I2C_ID id)
{
	int index = id - 1;
	int fd;
	char path[32] = {0};

	if (id == HSVC_I2C_ID_NONE)
		return -1;

	if (fd_group[index] >= 0) {
		fd_refs[index]++;
		return 0;
	} 

	sprintf(path, "/dev/i2c%d", index);
	fd = open(path, O_RDWR);
	if (fd < 0) {
		printf("can't open %s\n", path);
		return -2;
	}

	fd_group[index] = fd;
	fd_refs[index]++;

	return 0;
}

int HsvcCs2313cWrite(uint8_t reg, uint8_t value)
{
    const uint8_t CS2313_CHIP_ADDR = 0x88;
    uint8_t write_buf[1] = {value};
    struct i2c_msg_s msg = {0};
    struct i2c_transfer_s xfer = {0};
    (void)reg;
    
    msg.addr = CS2313_CHIP_ADDR >> 1;
    msg.flags = 0;           
    msg.length = sizeof(write_buf);
    msg.buffer = (char *)write_buf; 
    
    xfer.msgc = 1;             
    xfer.msgv = &msg;
    int ret = ioctl(fd_group[2], I2CIOC_TRANSFER, &xfer);
    if (ret < 0) {
        hsvc_log(HSVC_LL_DEBUG, "  ERROR: ioctl failed, ret=%d, errno=%d (%s)\n", ret, errno, strerror(errno));
        return -1;
    }
    return 0;
}

void AudioSwitch(unsigned char channel)
{
    unsigned char temp = 0;
    unsigned char input_gain = CS2313_GAIN_DEFAULE;

    /* 通道范围限制: 1~3 (Stereo1/BT, Stereo2/FM, Stereo3/AUX) */
    if (channel < 1) channel = 1;
    if (channel > 3) channel = 3;

    /* 追踪当前选中的输入通道 */
    CS2313_ctl.CrtAudioCh = channel;

    switch(channel)
    {
        case 1:
            temp = SwitchCtrlCmd | Stereo1;
            break;
        case 2:
            temp = SwitchCtrlCmd | Stereo2;
            break;
        case 3:
            temp = SwitchCtrlCmd | Stereo3;
            break;
        default:
            temp = SwitchCtrlCmd | Stereo1;
            break;
    }

    if (channel == CS2313_FM_INPUT_CH)
        input_gain = CS2313_FM_INPUT_GAIN;
    temp |= input_gain;

    if(CS2313_ctl.LoudnessSta == OFF)
        temp |= LOUDOFF;
    else
        temp |= LOUDON;

    HsvcCs2313cWrite(CS2313_Addr, temp);

    // /* 切通道后恢复应用层最近一次设置的声道响度值 */
    SetlodnessControl(1, CS2313_ctl.LoudFR);
    SetlodnessControl(3, CS2313_ctl.LoudRR);
    SetlodnessControl(4, CS2313_ctl.LoudRL);
    SetlodnessControl(2, CS2313_ctl.LoudFL);

}

void BassControl(void)
{
    unsigned char temp;
    unsigned char eq = CS2313_ctl.EQ;

    if(eq == USER)
    {
        ISVal(CS2313_ctl.BassVal, ToneTbl);      
        temp = ToneTbl[CS2313_ctl.BassVal];
    }
    else
    {
        /* EQ values 1~5 map to SoundEffect indices 0~4; do not mutate EQ state. */
        if (eq > NORMAL)
            eq = NORMAL;
        temp = SoundEffect[eq - 1][0];
    }

    temp = BassCtrlCmd | temp;
    HsvcCs2313cWrite(CS2313_Addr,temp);
}

void TrebleControl(void)
{
    unsigned char temp;
    unsigned char eq = CS2313_ctl.EQ;

    if(eq == USER)
    {
        ISVal(CS2313_ctl.TrebleVal, ToneTbl);       
        temp = ToneTbl[CS2313_ctl.TrebleVal];
    }
    else
    {
        /* EQ values 1~5 map to SoundEffect indices 0~4; do not mutate EQ state. */
        if (eq > NORMAL)
            eq = NORMAL;
        temp = SoundEffect[eq - 1][1];
    }
 
    temp = TreblwCtrlCmd | temp;
    HsvcCs2313cWrite(CS2313_Addr,temp);
}

void BalanceFaderControl(void)
{
    unsigned char temp;
    unsigned char BR;
    unsigned char BL;
    unsigned char FF;
    unsigned char FR;
   
    ISVal(CS2313_ctl.BalVal, BalanceFaderTbl);           
    ISVal(CS2313_ctl.FadeVal, BalanceFaderTbl);          
 
    BR = BalanceFaderTbl[CS2313_ctl.BalVal][0];
    FF = BalanceFaderTbl[CS2313_ctl.FadeVal][1];
    BL = BalanceFaderTbl[CS2313_ctl.BalVal][1];
    FR = BalanceFaderTbl[CS2313_ctl.FadeVal][0];

    temp = ATT_TBL[FF+BR];
    temp = ATTFRCtrlCmd | temp;
    HsvcCs2313cWrite(CS2313_Addr,temp);
    temp = ATT_TBL[FF+BL];
    temp = ATTFLCtrlCmd | temp;
    HsvcCs2313cWrite(CS2313_Addr,temp);

    temp = ATT_TBL[FR+BL];
    temp = ATTRRCtrlCmd | temp;
    HsvcCs2313cWrite(CS2313_Addr,temp);
    temp = ATT_TBL[FR+BR];
    temp = ATTRLCtrlCmd | temp;
    HsvcCs2313cWrite(CS2313_Addr,temp);

}

void SetlodnessControlSingle(unsigned char ch, unsigned char val)
{
    unsigned char temp;
    if(ch == 1){
        temp = ATT[val];
        temp = ATTFRCtrlCmd | temp;
        HsvcCs2313cWrite(CS2313_Addr,temp);
        CS2313_ctl.LoudFR = val;
        usleep(2000);
    } else if(ch == 2){
        temp = ATT[val];
        temp = ATTFLCtrlCmd | temp;
        HsvcCs2313cWrite(CS2313_Addr,temp);
        CS2313_ctl.LoudFL = val;
        usleep(2000);
    } else if(ch == 3){
        temp = ATT[val];
        temp = ATTRRCtrlCmd | temp;
        HsvcCs2313cWrite(CS2313_Addr,temp);
        CS2313_ctl.LoudRR = val;
        usleep(2000);
    } else if(ch == 4){
        temp = ATT[val];
        temp = ATTRLCtrlCmd | temp;
        HsvcCs2313cWrite(CS2313_Addr,temp);
        CS2313_ctl.LoudRL = val;
        usleep(2000);
    }
}

void SetlodnessControl(unsigned char ch, unsigned char val)
{
    /* 如果指定了具体通道，直接设置单个通道 */
    if (ch != 0)
        SetlodnessControlSingle(ch, val);
        //printf("SetlodnessControlSingle: %d, %d\n", ch, val);
                /* 最后单独设置通道2(FL) */
}


/*
 * 每通道音量控制 (音量语义: vol=0静音, vol=13最大声0dB)
 * 内部映射到 ATT 表: atten = 13 - vol
 *   ch: 1=FR(前右) 2=FL(前左) 3=RR(后右) 4=RL(后左)
 */
#define CHANNEL_VOL_MAX  13
void CS2313_set_channel_volume(unsigned char ch, unsigned char vol)
{
    if (vol > CHANNEL_VOL_MAX) vol = CHANNEL_VOL_MAX;
    /* 音量→衰减反向映射: vol=13→ATT[0]=0dB(max), vol=0→ATT[13]=0x1F(mute) */
    unsigned char atten = CHANNEL_VOL_MAX - vol;
    SetlodnessControl(ch, atten);
}

int MasterVolControl(unsigned char Val)
{
    unsigned char temp;
    int ret;
    temp = MasterVolTbl[Val];
    temp = VolCtrlCmd | temp;
    ret = HsvcCs2313cWrite(CS2313_Addr, temp);
    BalanceFaderControl();

    /* 调节音量后重选输入通道，确保输入级保持0dB增益不衰减 */
    AudioSwitch(CS2313_ctl.CrtAudioCh);
    return ret;
}

void AudioMute(char MuteOn)
{
    unsigned char temp;
    if(MuteOn)                                
    {
        temp = ATTRLCtrlCmd | 0x1f;
        HsvcCs2313cWrite(CS2313_Addr, temp);
 
        temp = ATTRRCtrlCmd | 0x1f;
        HsvcCs2313cWrite(CS2313_Addr, temp);
 
        temp = ATTFLCtrlCmd | 0x1f;
        HsvcCs2313cWrite(CS2313_Addr, temp);
 
        temp = ATTFRCtrlCmd | 0x1f;
        HsvcCs2313cWrite(CS2313_Addr, temp);
    }
    else
    {
        BassControl();
        TrebleControl();
        BalanceFaderControl();
        MasterVolControl(CS2313_ctl.MasterVolVal);
    }
}
 
void set_CS2313_channel(unsigned char channel)
{
    AudioSwitch(channel);                          
}

int CS2313_set_volume(unsigned char val)
{
    CS2313_ctl.MasterVolVal = val;
    return MasterVolControl(val);
}

void CS2313_set_treble(unsigned char val)
{
    /* 滑条值(-7~+7) + 7 = ToneTbl索引(0~14) */
    int8_t sval = (int8_t)val;
    int idx = sval + 7;
    if (idx < 0) idx = 0;
    if (idx > 14) idx = 14;
    CS2313_ctl.TrebleVal = idx;
    TrebleControl();
}

void CS2313_set_bass(unsigned char val)
{
    /* 滑条值(-7~+7) + 7 = ToneTbl索引(0~14) */
    int8_t sval = (int8_t)val;
    int idx = sval + 7;
    if (idx < 0) idx = 0;
    if (idx > 14) idx = 14;
    CS2313_ctl.BassVal = idx;
    BassControl();
}

void CS2313_set_eq(unsigned char val)    
{
    if (val > NORMAL)
        val = NORMAL;
    CS2313_ctl.EQ = val;
    /* Set both tone registers so an EQ change cannot leave the previous treble. */
    BassControl();
    TrebleControl();
}

void CS2313_set_LoudnessSta(unsigned char val)
{
    CS2313_ctl.LoudnessSta = val;
    /* 仅更新当前通道的响度设置，不改变已选中的输入通道 */
    AudioSwitch(CS2313_ctl.CrtAudioCh);
}


void CS2313_init(void)
{
    CS2313_ctl.LoudnessSta = OFF;
    CS2313_ctl.EQ = USER;
    CS2313_ctl.MasterVolVal = 17;
    CS2313_ctl.CrtAudioCh = 1;                  /* 默认选中 BT/MUSIC 通道 */

    /* USER 模式下 ToneTbl[7] 才是 0dB；结构体零值对应 -14dB。 */
    CS2313_ctl.BassVal = BAS_TRE_DEFAULT;
    CS2313_ctl.TrebleVal = BAS_TRE_DEFAULT;
    CS2313_ctl.FadeVal= 6;
    CS2313_ctl.BalVal = 6;

    /* 声道响度缓存初始化为 0dB */
    CS2313_ctl.LoudFR = 0;
    CS2313_ctl.LoudFL = 0;
    CS2313_ctl.LoudRR = 0;
    CS2313_ctl.LoudRL = 0;

    AudioSwitch(CS2313_ctl.CrtAudioCh);         /* 选中输入通道，输入增益0dB不衰减 */
    MasterVolControl(CS2313_ctl.MasterVolVal);
    BassControl();
    TrebleControl();
    BalanceFaderControl();

    SetlodnessControl(1, 0);
    SetlodnessControl(3, 0);
    SetlodnessControl(4, 0);
    SetlodnessControl(2, 0);


}
 
static const char *GetName(Service *service)
{
	(void)service;
	return HSVC_CS2313_SERVICE;
}

static BOOL Initialize(Service *service, Identity identity)
{
    (void)service;
    // HsvcCs2313cOpen(HSVC_CS2313_I2C_ID_0);
    // HsvcCs2313cOpen(HSVC_CS2313_I2C_ID_3);
    HsvcCs2313cOpen(HSVC_CS2313_I2C_ID_2);
    //HsvcCs2313cOpen(HSVC_CS2313_I2C_ID_1);
    CS2313_init();
    CS2313_set_volume(17);
    Topic topic = TOPIC_HSVC_CS2313_NOTIFY;
    SAMGR_AddTopic(&topic);

    return true;
}

static BOOL MessageHandle(Service *service, Request *msg)
{
	switch (msg->msgId) {
    case HSVC_CS2313_MSG_INIT: {
		int ret;
        HsvcCs2313cOpen(HSVC_CS2313_I2C_ID_2);
        CS2313_init();
		Response response = { .data = (void*)ret, .len = 0, };
		SAMGR_SendResponse(msg, &response);
		break; 
	}

    case HSVC_CS2313_MSG_SET_VOLUME: {
        int vol_ret = CS2313_set_volume((uint8_t)msg->data);
        Response response = { .data = (void *)(intptr_t)vol_ret, .len = 0, };
        SAMGR_SendResponse(msg, &response); 
        break;
    }

    case HSVC_CS2313_MSG_SET_TREBLE: {
        CS2313_set_treble((uint8_t)msg->data);
        Response response = { .data = (void*)msg->data, .len = 0, };
        SAMGR_SendResponse(msg, &response); 
        break;
    }

    case HSVC_CS2313_MSG_SET_BASS: {
        CS2313_set_bass((uint8_t)msg->data);
        Response response = { .data = (void*)msg->data, .len = 0, };
        SAMGR_SendResponse(msg, &response); 
        break;
    }
    
    case HSVC_CS2313_MSG_SET_MUTE: {
        AudioMute((uint8_t)msg->data);
        Response response = { .data = (void*)msg->data, .len = 0, };
        SAMGR_SendResponse(msg, &response); 
        break;
    }

    case HSVC_CS2313_MSG_SET_EQ: {
        CS2313_set_eq((uint8_t)msg->data);
        Response response = { .data = (void*)msg->data, .len = 0, };
        SAMGR_SendResponse(msg, &response); 
        break;
	}

    case HSVC_CS2313_MSG_SET_LOUDNESS: {
        HsvcLoudnessReq *req = (HsvcLoudnessReq *)msg->data;
        SetlodnessControl((uint8_t)req->ch, (uint8_t)req->val);
        Response response = { .data = (void *)(intptr_t)0, .len = 0, };
        SAMGR_SendResponse(msg, &response); 
        break;
    }

    case HSVC_CS2313_MSG_SET_AUDIO_SWITCH: {
        AudioSwitch((uint8_t)msg->data);
       // printf("AudioSwitch = %d\n", (uint8_t)msg->data);
        Response response = { .data = (void *)(intptr_t)0, .len = 0, };
        SAMGR_SendResponse(msg, &response); 
        break;
    }

    case HSVC_CS2313_MSG_SET_LOUDNESS_SET: {
        CS2313_set_LoudnessSta((uint8_t)msg->data);
        //BassControl();
        Response response = { .data = (void*)msg->data, .len = 0, };
        SAMGR_SendResponse(msg, &response); 
        break;
    }
    
	default:
		break;
	}
    
	return TRUE;
}

static TaskConfig GetTaskConfig(Service *service)
{
	TaskConfig config = { LEVEL_HIGH, PRI_NORMAL, 0x800, 20, SHARED_TASK };
	(void)service;
	return config;
}

static Service g_Cs2313Service = { GetName, Initialize, MessageHandle, GetTaskConfig };

static void ServiceInit(void)
{
    SAMGR_GetInstance()->RegisterService(&g_Cs2313Service);
    hsvc_log(HSVC_LL_INFO, "Register CS2313 Service");
}

SYSEX_SERVICE_INIT(ServiceInit);

/* ==================== CS2313 测试命令 ==================== */
#include <kernel/lib/console.h>

/* 确保 I2C 已打开 */
static int cs2313_test_ensure_open(void)
{
    if (fd_group[2] < 0) {
        HsvcCs2313cOpen(HSVC_CS2313_I2C_ID_2);
        if (fd_group[2] < 0) {
            printf("CS2313: ERROR - cannot open /dev/i2c2\n");
            return -1;
        }
    }
    return 0;
}

/* cs2313_init - 初始化 CS2313 */
static int cs2313_test_init(int argc, char **argv)
{
    (void)argc; (void)argv;
    if (cs2313_test_ensure_open() < 0) return -1;
    CS2313_init();
    CS2313_set_volume(17);
    printf("CS2313: init done (vol=17, fade=center, bal=center, EQ=USER, loudness=ON)\n");
    return 0;
}

/* cs2313_vol [0~17] - 设置/查看主音量 (MasterVolTbl 索引 0~17) */
static int cs2313_test_vol(int argc, char **argv)
{
    if (cs2313_test_ensure_open() < 0) return -1;
    if (argc >= 2) {
        int vol = atoi(argv[1]);
        if (vol < 0) vol = 0;
        if (vol > 17) vol = 17;
        CS2313_set_volume((unsigned char)vol);
        printf("CS2313: set volume = %d (reg=0x%02X)\n", vol, MasterVolTbl[vol]);
    } else {
        printf("CS2313: current volume = %d (reg=0x%02X)\n",
               CS2313_ctl.MasterVolVal, MasterVolTbl[CS2313_ctl.MasterVolVal]);
    }
    return 0;
}

/* cs2313_ch <1|2|3> - 切换音源通道 (1=BT/MUSIC, 2=FM, 3=AUX) */
static int cs2313_test_ch(int argc, char **argv)
{
    if (cs2313_test_ensure_open() < 0) return -1;
    if (argc >= 2) {
        int ch = atoi(argv[1]);
        if (ch < 1) ch = 1;
        if (ch > 3) ch = 3;
        AudioSwitch(ch);
        printf("CS2313: switch audio source to ch%d (Stereo%d)\n", ch, ch - 1);
    } else {
        printf("Usage: cs2313_ch <1|2|3>\n");
        printf("  1=Stereo0(BT/MUSIC)  2=Stereo1(FM)  3=Stereo2(AUX)\n");
    }
    return 0;
}

/* cs2313_ch4 <ch> <val> - 测试4个声道衰减 (ch:1=FR,2=FL,3=RR,4=RL, val:0~13)
   不带参数则打印4个声道当前状态 */
static int cs2313_test_ch4(int argc, char **argv)
{
    if (cs2313_test_ensure_open() < 0) return -1;
    if (argc >= 3) {
        int ch = atoi(argv[1]);
        int val = atoi(argv[2]);
        if (ch < 1) ch = 1;
        if (ch > 4) ch = 4;
        if (val < 0) val = 0;
        if (val > 13) val = 13;
        SetlodnessControl((unsigned char)ch, (unsigned char)val);
        printf("CS2313: set ch%d (", ch);
        switch(ch) { case 1: printf("FR"); break; case 2: printf("FL"); break;
                     case 3: printf("RR"); break; case 4: printf("RL"); break; }
        printf(") attenuation = %d (reg=0x%02X, ~%.2fdB)\n", val, ATT[val],
               val == 0 ? 0.0 : val == 13 ? -99.0 : -(val * 1.25));
    } else if (argc >= 2) {
        /* 单个参数: 同时设置4个声道到相同值 */
        int val = atoi(argv[1]);
        if (val < 0) val = 0;
        if (val > 13) val = 13;
        for (int ch = 1; ch <= 4; ch++) {
            SetlodnessControl((unsigned char)ch, (unsigned char)val);
        }
        printf("CS2313: set ALL 4 channels attenuation = %d (reg=0x%02X)\n", val, ATT[val]);
    } else {
        printf("CS2313: 4-channel status:\n");
        printf("  FadeVal=%d  BalVal=%d  LoudnessSta=%d  EQ=%d\n",
               CS2313_ctl.FadeVal, CS2313_ctl.BalVal,
               CS2313_ctl.LoudnessSta, CS2313_ctl.EQ);
        printf("  Current ATT table values depend on last BalanceFaderControl or SetLoudness call\n");
        printf("Usage:\n");
        printf("  cs2313_ch4              - show status\n");
        printf("  cs2313_ch4 <val>        - set ALL 4 ch to same val (0~13)\n");
        printf("  cs2313_ch4 <ch> <val>   - set ch(1=FR,2=FL,3=RR,4=RL) to val\n");
    }
    return 0;
}

/* cs2313_chvol <ch> <vol> - 每通道音量控制 (vol:0=静音, 13=最大声0dB)
   ch:1=FR(前右), 2=FL(前左), 3=RR(后右), 4=RL(后左)
   不带参数则打印用法 */
static int cs2313_test_chvol(int argc, char **argv)
{
    if (cs2313_test_ensure_open() < 0) return -1;
    if (argc >= 3) {
        int ch = atoi(argv[1]);
        int vol = atoi(argv[2]);
        if (ch < 1) ch = 1;
        if (ch > 4) ch = 4;
        if (vol < 0) vol = 0;
        if (vol > 13) vol = 13;
        CS2313_set_channel_volume((unsigned char)ch, (unsigned char)vol);
        /* 显示对应的衰减值 */
        int atten = 13 - vol;
        printf("CS2313: set ch%d (", ch);
        switch(ch) { case 1: printf("FR"); break; case 2: printf("FL"); break;
                     case 3: printf("RR"); break; case 4: printf("RL"); break; }
        printf(") volume = %d/13 -> ATT[%d]=0x%02X (~%.1fdB)\n",
               vol, atten, ATT[atten],
               vol == 13 ? 0.0 : vol == 0 ? -99.0 : -(atten * 1.25));
    } else if (argc >= 2) {
        /* 单个参数: 同时设置4个声道到相同音量 */
        int vol = atoi(argv[1]);
        if (vol < 0) vol = 0;
        if (vol > 13) vol = 13;
        for (int ch = 1; ch <= 4; ch++) {
            CS2313_set_channel_volume((unsigned char)ch, (unsigned char)vol);
        }
        int atten = 13 - vol;
        printf("CS2313: set ALL 4 channels volume = %d/13 -> ATT[%d]=0x%02X\n",
               vol, atten, ATT[atten]);
    } else {
        printf("Usage: cs2313_chvol <ch> <vol>  - set channel volume (0=mute, 13=max)\n");
        printf("       cs2313_chvol <vol>       - set ALL 4 channels to same volume\n");
        printf("  ch: 1=FR(前右) 2=FL(前左) 3=RR(后右) 4=RL(后左)\n");
        printf("  vol: 0=静音 ... 13=最大声(0dB)\n");
    }
    return 0;
}

/* cs2313_bal <0~12> - 设置左右平衡 (0=全右, 6=中心, 12=全左) */
static int cs2313_test_bal(int argc, char **argv)
{
    if (cs2313_test_ensure_open() < 0) return -1;
    if (argc >= 2) {
        int val = atoi(argv[1]);
        if (val < 0) val = 0;
        if (val > 12) val = 12;
        CS2313_ctl.BalVal = (unsigned char)val;
        BalanceFaderControl();
        printf("CS2313: set balance = %d (0=full-R, 6=center, 12=full-L)\n", val);
    } else {
        printf("CS2313: current balance = %d\n", CS2313_ctl.BalVal);
    }
    return 0;
}

/* cs2313_fad <0~12> - 设置前后衰减 (0=全后, 6=中心, 12=全前) */
static int cs2313_test_fad(int argc, char **argv)
{
    if (cs2313_test_ensure_open() < 0) return -1;
    if (argc >= 2) {
        int val = atoi(argv[1]);
        if (val < 0) val = 0;
        if (val > 12) val = 12;
        CS2313_ctl.FadeVal = (unsigned char)val;
        BalanceFaderControl();
        printf("CS2313: set fader = %d (0=full-rear, 6=center, 12=full-front)\n", val);
    } else {
        printf("CS2313: current fader = %d\n", CS2313_ctl.FadeVal);
    }
    return 0;
}

/* cs2313_bass <-7~+7> - 设置低音 */
static int cs2313_test_bass(int argc, char **argv)
{
    if (cs2313_test_ensure_open() < 0) return -1;
    if (argc >= 2) {
        int val = atoi(argv[1]);
        if (val < -7) val = -7;
        if (val > 7) val = 7;
        CS2313_set_bass((unsigned char)val);
        printf("CS2313: set bass = %d (ToneTbl[%d]=0x%02X)\n",
               val, val + 7, ToneTbl[val + 7]);
    } else {
        int idx = CS2313_ctl.BassVal;
        printf("CS2313: current bass = %d (ToneTbl[%d]=0x%02X)\n",
               idx - 7, idx, ToneTbl[idx]);
    }
    return 0;
}

/* cs2313_treble <-7~+7> - 设置高音 */
static int cs2313_test_treble(int argc, char **argv)
{
    if (cs2313_test_ensure_open() < 0) return -1;
    if (argc >= 2) {
        int val = atoi(argv[1]);
        if (val < -7) val = -7;
        if (val > 7) val = 7;
        CS2313_set_treble((unsigned char)val);
        printf("CS2313: set treble = %d (ToneTbl[%d]=0x%02X)\n",
               val, val + 7, ToneTbl[val + 7]);
    } else {
        int idx = CS2313_ctl.TrebleVal;
        printf("CS2313: current treble = %d (ToneTbl[%d]=0x%02X)\n",
               idx - 7, idx, ToneTbl[idx]);
    }
    return 0;
}

/* cs2313_mute <0|1> - 静音控制 */
static int cs2313_test_mute(int argc, char **argv)
{
    if (cs2313_test_ensure_open() < 0) return -1;
    if (argc >= 2) {
        int val = atoi(argv[1]);
        AudioMute(val ? 1 : 0);
        printf("CS2313: mute = %d\n", val ? 1 : 0);
    } else {
        printf("Usage: cs2313_mute <0|1>\n");
    }
    return 0;
}

/* cs2313_eq <0~5> - 设置音效 (0=USER,1=POP,2=CLASSIC,3=ROCK,4=JAZZ,5=NORMAL) */
static int cs2313_test_eq(int argc, char **argv)
{
    if (cs2313_test_ensure_open() < 0) return -1;
    if (argc >= 2) {
        int val = atoi(argv[1]);
        if (val < 0) val = 0;
        if (val > 5) val = 5;
        CS2313_set_eq((unsigned char)val);
        const char *names[] = {"USER","POP","CLASSIC","ROCK","JAZZ","NORMAL"};
        printf("CS2313: set EQ = %d (%s)\n", val, names[val]);
    } else {
        const char *names[] = {"USER","POP","CLASSIC","ROCK","JAZZ","NORMAL"};
        printf("CS2313: current EQ = %d (%s)\n", CS2313_ctl.EQ, names[CS2313_ctl.EQ]);
    }
    return 0;
}

/* cs2313_loudness <0|1> - 响度开关 */
static int cs2313_test_loudness(int argc, char **argv)
{
    if (cs2313_test_ensure_open() < 0) return -1;
    if (argc >= 2) {
        int val = atoi(argv[1]);
        CS2313_set_LoudnessSta((unsigned char)(val ? 1 : 0));
        printf("CS2313: loudness = %d\n", val ? 1 : 0);
    } else {
        printf("CS2313: current loudness = %d\n", CS2313_ctl.LoudnessSta);
    }
    return 0;
}

/* cs2313_dump - 打印所有关键寄存器值和状态 */
static int cs2313_test_dump(int argc, char **argv)
{
    (void)argc; (void)argv;
    unsigned char input_gain = CS2313_ctl.CrtAudioCh == CS2313_FM_INPUT_CH ?
                               CS2313_FM_INPUT_GAIN : CS2313_GAIN_DEFAULE;
    const char *input_gain_name = input_gain == GAIN0 ? "0dB" :
                                  input_gain == GAIN1 ? "+3.75dB" :
                                  input_gain == GAIN2 ? "+7.50dB" : "+11.25dB";
    printf("\n========== CS2313 Status Dump ==========\n");
    printf("  I2C bus    : /dev/i2c2 (fd=%d)\n", fd_group[2]);
    printf("  Chip addr  : 0x%02X\n", CS2313_Addr);
    printf("  InputGain  : %s (reg bits=0x%02X)\n", input_gain_name, input_gain);
    printf("  MasterVol  : %d (reg=0x%02X)\n",
           CS2313_ctl.MasterVolVal, MasterVolTbl[CS2313_ctl.MasterVolVal]);
    printf("  Bass       : %d (ToneTbl[%d]=0x%02X)\n",
           CS2313_ctl.BassVal - 7, CS2313_ctl.BassVal,
           ToneTbl[CS2313_ctl.BassVal]);
    printf("  Treble     : %d (ToneTbl[%d]=0x%02X)\n",
           CS2313_ctl.TrebleVal - 7, CS2313_ctl.TrebleVal,
           ToneTbl[CS2313_ctl.TrebleVal]);
    printf("  EQ         : %d\n", CS2313_ctl.EQ);
    printf("  Loudness   : %s\n", CS2313_ctl.LoudnessSta ? "ON" : "OFF");
    printf("  Balance    : %d (0=R..6=C..12=L)\n", CS2313_ctl.BalVal);
    printf("  Fader      : %d (0=R..6=C..12=F)\n", CS2313_ctl.FadeVal);
    printf("  AudioCh    : %d\n", CS2313_ctl.CrtAudioCh);

    /* BalanceFaderTbl 当前值 */
    printf("\n  Balance/Fader table lookup:\n");
    printf("    BR(right)=%d  BL(left)=%d  FF(front)=%d  FR(rear)=%d\n",
           BalanceFaderTbl[CS2313_ctl.BalVal][0],
           BalanceFaderTbl[CS2313_ctl.BalVal][1],
           BalanceFaderTbl[CS2313_ctl.FadeVal][1],
           BalanceFaderTbl[CS2313_ctl.FadeVal][0]);
    printf("    FF+BR=%d -> ATT_TBL=%02X (to ATTFRCtrlCmd=0xA0, FR spk)\n",
           BalanceFaderTbl[CS2313_ctl.FadeVal][1] + BalanceFaderTbl[CS2313_ctl.BalVal][0],
           ATT_TBL[BalanceFaderTbl[CS2313_ctl.FadeVal][1] + BalanceFaderTbl[CS2313_ctl.BalVal][0]]);
    printf("    FF+BL=%d -> ATT_TBL=%02X (to ATTFLCtrlCmd=0x80, FL spk)\n",
           BalanceFaderTbl[CS2313_ctl.FadeVal][1] + BalanceFaderTbl[CS2313_ctl.BalVal][1],
           ATT_TBL[BalanceFaderTbl[CS2313_ctl.FadeVal][1] + BalanceFaderTbl[CS2313_ctl.BalVal][1]]);
    printf("    FR+BL=%d -> ATT_TBL=%02X (to ATTRRCtrlCmd=0xE0, RR spk)\n",
           BalanceFaderTbl[CS2313_ctl.FadeVal][0] + BalanceFaderTbl[CS2313_ctl.BalVal][1],
           ATT_TBL[BalanceFaderTbl[CS2313_ctl.FadeVal][0] + BalanceFaderTbl[CS2313_ctl.BalVal][1]]);
    printf("    FR+BR=%d -> ATT_TBL=%02X (to ATTRLCtrlCmd=0xC0, RL spk)\n",
           BalanceFaderTbl[CS2313_ctl.FadeVal][0] + BalanceFaderTbl[CS2313_ctl.BalVal][0],
           ATT_TBL[BalanceFaderTbl[CS2313_ctl.FadeVal][0] + BalanceFaderTbl[CS2313_ctl.BalVal][0]]);
    printf("==========================================\n\n");
    return 0;
}

/* cs2313_test_4ch - 4通道一致性测试: 依次单独打开每个声道 */
static int cs2313_test_4ch_consistency(int argc, char **argv)
{
    (void)argc; (void)argv;
    if (cs2313_test_ensure_open() < 0) return -1;

    printf("\n===== CS2313 4-Channel Consistency Test =====\n");
    printf("Testing each channel individually (val=0=0dB)...\n");

    /* 先全部静音 */
    for (int c = 1; c <= 4; c++)
        SetlodnessControl((unsigned char)c, 13);  /* ATT[13]=0x1F=mute */

    /* 逐个通道测试 */
    const char *names[] = {"", "FR(前右)", "FL(前左)", "RR(后右)", "RL(后左)"};
    for (int c = 1; c <= 4; c++) {
        printf("  Testing ch%d %-12s ... ", c, names[c]);
        SetlodnessControl((unsigned char)c, 0);    /* 0dB = 最大 */
        usleep(500000);
        SetlodnessControl((unsigned char)c, 13);   /* mute */
        printf("done\n");
    }

    /* 恢复: 全部设0dB */
    printf("  Restoring all channels to 0dB...\n");
    for (int c = 1; c <= 4; c++)
        SetlodnessControl((unsigned char)c, 0);
    printf("===== Test complete =====\n\n");
    return 0;
}

/* 注册命令组 */
CONSOLE_CMD(cs2313, NULL, NULL, CONSOLE_CMD_MODE_SELF, "CS2313 audio chip test commands");
CONSOLE_CMD(init,      "cs2313", cs2313_test_init,               CONSOLE_CMD_MODE_SELF, "cs2313_init               - init CS2313 chip");
CONSOLE_CMD(vol,       "cs2313", cs2313_test_vol,                CONSOLE_CMD_MODE_SELF, "cs2313_vol [0~17]         - get/set master volume");
CONSOLE_CMD(ch,        "cs2313", cs2313_test_ch,                 CONSOLE_CMD_MODE_SELF, "cs2313_ch <1|2|3>         - switch audio source (1=BT 2=FM 3=AUX)");
CONSOLE_CMD(ch4,       "cs2313", cs2313_test_ch4,                CONSOLE_CMD_MODE_SELF, "cs2313_ch4 [ch] [val]     - test 4 speaker channels (FR/FL/RR/RL)");
CONSOLE_CMD(bal,       "cs2313", cs2313_test_bal,                CONSOLE_CMD_MODE_SELF, "cs2313_bal <0~12>         - set balance (0=R 6=C 12=L)");
CONSOLE_CMD(fad,       "cs2313", cs2313_test_fad,                CONSOLE_CMD_MODE_SELF, "cs2313_fad <0~12>         - set fader (0=R 6=C 12=F)");
CONSOLE_CMD(bass,      "cs2313", cs2313_test_bass,               CONSOLE_CMD_MODE_SELF, "cs2313_bass <-7~+7>       - set bass tone");
CONSOLE_CMD(treble,    "cs2313", cs2313_test_treble,             CONSOLE_CMD_MODE_SELF, "cs2313_treble <-7~+7>     - set treble tone");
CONSOLE_CMD(mute,      "cs2313", cs2313_test_mute,               CONSOLE_CMD_MODE_SELF, "cs2313_mute <0|1>         - mute/unmute");
CONSOLE_CMD(eq,        "cs2313", cs2313_test_eq,                 CONSOLE_CMD_MODE_SELF, "cs2313_eq <0~5>           - set EQ mode");
CONSOLE_CMD(loudness,  "cs2313", cs2313_test_loudness,           CONSOLE_CMD_MODE_SELF, "cs2313_loudness <0|1>     - loudness on/off");
CONSOLE_CMD(dump,      "cs2313", cs2313_test_dump,               CONSOLE_CMD_MODE_SELF, "cs2313_dump               - dump all registers & status");
CONSOLE_CMD(test4ch,   "cs2313", cs2313_test_4ch_consistency,    CONSOLE_CMD_MODE_SELF, "cs2313_test4ch            - 4-channel consistency test");

