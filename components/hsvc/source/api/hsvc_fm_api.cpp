#include <stdio.h>
#include <cerrno>
#include <cstring>
#include <cstdlib>
#include <vector>
#include <utility>
#include "hsvc_fm_api.hpp"

namespace HSVC
{
	FmApi::FmApi(void)
	{
		mIdentity = SAMGR_GetIdentity(HSVC_FM_SERVICE, NULL);
	}

	FmApi::FmApi(HSVC_FM_I2C_ID index)
	{
		mIdentity = SAMGR_GetIdentity(HSVC_FM_SERVICE, NULL);
	}

	int FmApi::OpenSession(uint32 sessionId)
	{
		mSessionId = sessionId;
		return SimpleRequest(HSVC_FM_MSG_OPEN_SESSION);
	}

	int FmApi::Open(HSVC_FM_I2C_ID index) 
	{
		id = index;
		SimpleRequest(HSVC_FM_I2C_MSG_OPEN, (void *)id, 0);
		return 0;
	}

	int FmApi::Close(void)
	{
		SimpleRequest(HSVC_FM_I2C_MSG_CLOSE, (void *)id, 0);
		return 0;
	}

	int FmApi::Write(void)
	{
		SimpleRequest(HSVC_FM_I2C_MSG_WRITE, (void *)id, 0);
		return 0;
	}

	int FmApi::Read(void)
	{
		SimpleRequest(HSVC_FM_I2C_MSG_READ, (void *)id, 0);
		return 0;
	}

	int FmApi::DevInit(void)
	{
		SimpleRequest(HSVC_FM_MSG_DEV_INIT, (void *)id, 0);
		return 0;
	}

	int FmApi::DevExit(void)
	{
		return SimpleRequest(HSVC_FM_MSG_DEV_STOP);
	}

	int FmApi::SetFreq(uint32_t freq)
	{
		SimpleRequest(HSVC_FM_MSG_SET_FREQ, (void *)freq, 0);
		return 0;
	}

	int FmApi::SetMute(uint8_t On)
	{
		SimpleRequest(HSVC_FM_MSG_SET_MUTE, (void *)On, 0);
		return 0;
	}

	int FmApi::SetVol(uint8_t vol)
	{
		SimpleRequest(HSVC_FM_MSG_SET_VOL, (void *)vol, 0);
		return 0;
	}

	int FmApi::SeekUp(void)
	{
		SimpleRequest(HSVC_FM_MSG_SEEK_UP, (void *)id, 0);
		return 0;
	}

	int FmApi::SeekDown(void)
	{
		SimpleRequest(HSVC_FM_MSG_SEEK_DOWN, (void *)id, 0);
		return 0;
	}

	int FmApi::ScanAllChannels(uint32_t start_freq)
	{
		SimpleRequest(HSVC_FM_MSG_SCAN_ALL_CHANNELS, (void *)start_freq, 0);
		return 0;
	}

	int FmApi::RxSeekChannel(void)
	{
		SimpleRequest(HSVC_FM_MSG_RX_SEEK_CHANNEL, (void *)id, 0);
		return 0;
	}

    int FmApi::RxQuickSeekChannel(void)
	{
		SimpleRequest(HSVC_FM_MSG_RX_QUICK_SEEK_CHANNEL, (void *)id, 0);
		return 0;
	}

    int FmApi::CheckChannelisValid(uint16_t freq)
	{
		SimpleRequest(HSVC_FM_MSG_CHECK_CHANNEL_IS_VALID, (void *)freq, 0);
		return 0;
	}

    int FmApi::SetSensitivity(uint8_t rate)
	{
		SimpleRequest(HSVC_FM_MSG_SET_SENSITIVITY, (void *)rate, 0);
		return 0;
	}

    struct GetLocalNameCallbackResult : CallbackResult
    {
        FM_ChannelInfo_t &args;
        GetLocalNameCallbackResult(FM_ChannelInfo_t &args, int ret = -1)
            : args(args)
            , CallbackResult(ret) {}
    };
	
    int FmApi::GetChannelFreq(FM_ChannelInfo_t &args)
    {
        GetLocalNameCallbackResult result(args);
        Handler handler = [](const Request *request, const Response *response)
        {
            auto r = static_cast<GetLocalNameCallbackResult *>((void *)request->opaque);
            FM_ChannelInfo_t *respName = (FM_ChannelInfo_t *)response->data;
            r->args = *respName;
        };
        return SimpleRequest(HSVC_FM_MSG_GET_CHANNEL_FREQ, handler, result);
    }

    int FmApi::SetCountry(uint8_t country)
	{
		SimpleRequest(HSVC_FM_MSG_SET_COUNTRY, (void *)country, 0);
		return 0;
	}

    int FmApi::SetStereo(uint8_t stereo)
	{
		SimpleRequest(HSVC_FM_MSG_SET_STEREO, (void *)stereo, 0);
		return 0;
	}

}

#if 0
static int Test_init(int argc, char **argv){
	printf("\n=== Test FM Mute Function ===\n");
    HSVC::FmApi *fmtest = new HSVC::FmApi(HSVC_FM_I2C_ID_1);
    
    if (fmtest->Open(HSVC_FM_I2C_ID_1) != 0) {
        printf("ERROR: Cannot open I2C bus\n");
        delete fmtest;
        return -1;
    }
    unsigned char freq = 0;
    if (argc >= 2) {
        freq = atoi(argv[1]);
    }
	fmtest->DevInit();
	fmtest->Close();
	delete fmtest;
}

static int Test_Setvol(int argc, char **argv)
{
	printf("\n=== Test FM Volume Function ===\n");
    HSVC::FmApi *fmtest = new HSVC::FmApi(HSVC_FM_I2C_ID_1);

    if (fmtest->Open(HSVC_FM_I2C_ID_1) != 0) {
        printf("ERROR: Cannot open I2C bus\n");
        delete fmtest;
        return -1;
    }
    unsigned char vol = 0;
    if (argc >= 2) {
        vol = atoi(argv[1]);
    }
	fmtest->SetVol(vol);
	fmtest->Close();
	delete fmtest;
}

static int Test_SetMute(int argc, char **argv)
{
	printf("\n=== Test FM Mute Function ===\n");
    HSVC::FmApi *fmtest = new HSVC::FmApi(HSVC_FM_I2C_ID_1);
    
    if (fmtest->Open(HSVC_FM_I2C_ID_1) != 0) {
        printf("ERROR: Cannot open I2C bus\n");
        delete fmtest;
        return -1;
    }
    unsigned char mute = 0;
    if (argc >= 2) {
        mute = atoi(argv[1]);
    }
    if (mute == 1) {
      	fmtest->SetMute(1);	
    } else {
		fmtest->SetMute(0);
    }
	fmtest->Close();
	delete fmtest;
}

static int Test_SetFreq(int argc, char **argv)
{
	printf("\n=== Test FM Mute Function ===\n");
    HSVC::FmApi *fmtest = new HSVC::FmApi(HSVC_FM_I2C_ID_1);
    
    if (fmtest->Open(HSVC_FM_I2C_ID_1) != 0) {
        printf("ERROR: Cannot open I2C bus\n");
        delete fmtest;
        return -1;
    }
    unsigned int freq = 0;
    if (argc >= 2) {
        freq = atoi(argv[1]);
    }
	fmtest->SetFreq(freq);
	fmtest->Close();
	delete fmtest;

}

static int Test_FmScanAll(int argc, char **argv)
{
    printf("\n=== FM全频段扫描测试 ===\n");
    HSVC::FmApi *fmtest = new HSVC::FmApi(HSVC_FM_I2C_ID_1);
    
    if (fmtest->Open(HSVC_FM_I2C_ID_1) != 0) {
        printf("ERROR: Cannot open I2C bus\n");
        delete fmtest;
        return -1;
    }
	fmtest->ScanAllChannels(8750);
	fmtest->Close();
	delete fmtest;
}

static int Test_Seekup(int argc, char **argv)
{
    printf("\n=== FM搜索上一个频道测试 ===\n");
    HSVC::FmApi *fmtest = new HSVC::FmApi(HSVC_FM_I2C_ID_1);
    
    if (fmtest->Open(HSVC_FM_I2C_ID_1) != 0) {
        printf("ERROR: Cannot open I2C bus\n");
        delete fmtest;
        return -1;
    }
	fmtest->SeekUp();
	fmtest->Close();
	delete fmtest;
}

static int Test_Seekdown(int argc, char **argv)
{
    printf("\n=== FM搜索上一个频道测试 ===\n");
    HSVC::FmApi *fmtest = new HSVC::FmApi(HSVC_FM_I2C_ID_1);
    
    if (fmtest->Open(HSVC_FM_I2C_ID_1) != 0) {
        printf("ERROR: Cannot open I2C bus\n");
        delete fmtest;
        return -1;
    }
	fmtest->SeekDown();
	fmtest->Close();
	delete fmtest;
}

static int Test_RxSeekChannel(int argc, char **argv)
{
    printf("\n=== FM搜索上一个频道测试 ===\n");
    HSVC::FmApi *fmtest = new HSVC::FmApi(HSVC_FM_I2C_ID_1);
    
    if (fmtest->Open(HSVC_FM_I2C_ID_1) != 0) {
        printf("ERROR: Cannot open I2C bus\n");
        delete fmtest;
        return -1;
    }
	fmtest->RxSeekChannel();
	fmtest->Close();
	delete fmtest;
}

static int Test_GetChannelFreq(int argc, char **argv)
{
    printf("\n=== FM获取当前频道频率测试 ===\n");
    HSVC::FmApi *fmtest = new HSVC::FmApi(HSVC_FM_I2C_ID_1);
    
    if (fmtest->Open(HSVC_FM_I2C_ID_1) != 0) {
        printf("ERROR: Cannot open I2C bus\n");
        delete fmtest;
        return -1;
    }
	FM_ChannelInfo_t args;
	fmtest->GetChannelFreq(args);
	fmtest->Close();
	delete fmtest;
}

static int Test_RxQuickSeekChannel(int argc, char **argv)
{
    printf("\n=== FM快速搜索频道测试 ===\n");
    HSVC::FmApi *fmtest = new HSVC::FmApi(HSVC_FM_I2C_ID_1);
    
    if (fmtest->Open(HSVC_FM_I2C_ID_1) != 0) {
        printf("ERROR: Cannot open I2C bus\n");
        delete fmtest;
        return -1;
    }
	fmtest->RxQuickSeekChannel();
	fmtest->Close();
	delete fmtest;
}   

static int Test_CheckChannelisValid(int argc, char **argv)
{
    printf("\n=== FM检查频道是否有效测试 ===\n");
    HSVC::FmApi *fmtest = new HSVC::FmApi(HSVC_FM_I2C_ID_1);
    
    if (fmtest->Open(HSVC_FM_I2C_ID_1) != 0) {
        printf("ERROR: Cannot open I2C bus\n");
        delete fmtest;
        return -1;
    }
    unsigned int freq = 0;
    if (argc >= 2) {
        freq = atoi(argv[1]);
    }
	fmtest->CheckChannelisValid(freq);
	fmtest->Close();
	delete fmtest;
}



#include <kernel/lib/console.h>
CONSOLE_CMD(FM8035_Test_Init, "FM8035_Init", Test_init,CONSOLE_CMD_MODE_SELF, "初始化")
CONSOLE_CMD(FM8035_Test_SetVol, "FM8035_SetVol", Test_Setvol,CONSOLE_CMD_MODE_SELF, "设置音量")
CONSOLE_CMD(FM8035_Test_SetMute, "FM8035_SetMute", Test_SetMute,CONSOLE_CMD_MODE_SELF, "设置静音")
CONSOLE_CMD(FM8035_Test_SetFreq, "FM8035_SetFreq", Test_SetFreq,CONSOLE_CMD_MODE_SELF, "设置频率")
CONSOLE_CMD(FM8035_Test_ScanAll, "FM scan all", Test_FmScanAll,CONSOLE_CMD_MODE_SELF, "全频段扫描并选择最佳")
CONSOLE_CMD(FM8035_Test_SeekUp, "FM seek up", Test_Seekup,CONSOLE_CMD_MODE_SELF, "搜索上一个频道")
CONSOLE_CMD(FM8035_Test_SeekDown, "FM seek down", Test_Seekdown,CONSOLE_CMD_MODE_SELF, "搜索下一个频道")
CONSOLE_CMD(FM8035_Test_RxSeekChannel, "FM rx seek channel", Test_RxSeekChannel,CONSOLE_CMD_MODE_SELF, "搜索频道")
CONSOLE_CMD(FM8035_Test_GetChannelFreq, "FM get channel freq", Test_GetChannelFreq,CONSOLE_CMD_MODE_SELF, "获取当前频道频率")
CONSOLE_CMD(FM8035_Test_RxQuickSeekChannel, "FM rx quick seek channel", Test_RxQuickSeekChannel,CONSOLE_CMD_MODE_SELF, "快速搜索频道")
CONSOLE_CMD(FM8035_Test_CheckChannelisValid, "FM check channel valid", Test_CheckChannelisValid,CONSOLE_CMD_MODE_SELF, "检查频道是否有效")
#endif


