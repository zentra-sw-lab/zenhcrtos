#include <stdio.h>
#include <cerrno>
#include <cstring>
#include <cstdlib>
#include <vector>
#include <utility>
#include "hsvc_fm_api.hpp"

namespace HSVC
{

	Cs2313Api::Cs2313Api(void)
	{
		mIdentity = SAMGR_GetIdentity(HSVC_CS2313_SERVICE, NULL);
	}

	int Cs2313Api::Init(void)
	{
        int id = 0;
		SimpleRequest(HSVC_CS2313_MSG_INIT, (void *)id, 0);
		return 0;
	}

	int Cs2313Api::SetVolume(u8 val)
	{
		return SimpleRequest(HSVC_CS2313_MSG_SET_VOLUME, (void *)val, 0);
	}

	int Cs2313Api::SetTreble(u8 val)
	{
		SimpleRequest(HSVC_CS2313_MSG_SET_TREBLE, (void *)val, 0);
		return 0;
	}

    int Cs2313Api::SetBass(u8 val)
	{
		SimpleRequest(HSVC_CS2313_MSG_SET_BASS, (void *)val, 0);
		return 0;
	}
    
    int Cs2313Api::SetMute(u8 val)
	{
		SimpleRequest(HSVC_CS2313_MSG_SET_MUTE, (void *)val, 0);
		return 0;
	}

    int Cs2313Api::SetEq(u8 val)
	{
		SimpleRequest(HSVC_CS2313_MSG_SET_EQ, (void *)val, 0);
		return 0;
	}
    
    int Cs2313Api::SetLoudness(u8 ch, u8 val)
    {
        HsvcLoudnessReq *req = (HsvcLoudnessReq *)::malloc(sizeof(HsvcLoudnessReq));
        if (!req)
            return -ENOMEM;
        memset(req, 0, sizeof(HsvcLoudnessReq));
        req->ch = ch;
        req->val = val;
        return SimpleRequest(HSVC_CS2313_MSG_SET_LOUDNESS, req, sizeof(*req));
    }

    int Cs2313Api::SetAudioSwitch(u8 val)
	{
	return SimpleRequest(HSVC_CS2313_MSG_SET_AUDIO_SWITCH, (void *)val, 0);
	}
    
    int Cs2313Api::SetBalance(u8 val)
	{
		SimpleRequest(HSVC_CS2313_MSG_SET_LOUDNESS_SET, (void *)val, 0);
		return 0;
	}

}

#if 0

static int CS2313_Test_Init(int argc, char **argv)
{
    printf("\n=== Test CS2313 Init Function ===\n");
    HSVC::Cs2313Api *cs2313Test = new HSVC::Cs2313Api();
    if (cs2313Test == nullptr) {
        printf("ERROR: Failed to create Cs2313Api instance\n");
        return -1;
    }

    printf("SUCCESS: Cs2313Api instance created\n");

    int ret = cs2313Test->Init();
    if (ret != 0) {
        printf("ERROR: Cs2313 Init failed (ret=%d)\n", ret);
        delete cs2313Test;
        return -1;
    }
    printf("SUCCESS: Cs2313 Init completed\n");
    return 0;
}

static int CS2313_Test_Volume(int argc, char **argv)
{
    printf("\n=== Test CS2313 Volume Function ===\n");
    if (argc < 2) {
        printf("Usage: CS2313_Test_Volume <volume> (0~100)\n");
        return -1;
    }

    HSVC::Cs2313Api *cs2313Test = new HSVC::Cs2313Api();
    if (cs2313Test == nullptr) {
        printf("ERROR: Failed to create Cs2313Api instance\n");
        return -1;
    }

    u8 vol = atoi(argv[1]);
    cs2313Test->SetVolume(vol);
    printf("Set CS2313 Volume to %d\n", vol);

    delete cs2313Test;
    return 0;
}

#include <kernel/lib/console.h>
CONSOLE_CMD(CS2313_Test_Init, "CS2313_Init", CS2313_Test_Init, CONSOLE_CMD_MODE_SELF, "CS2313初始化+基础功能测试");
CONSOLE_CMD(CS2313_Test_Volume, "CS2313_Volume", CS2313_Test_Volume, CONSOLE_CMD_MODE_SELF, "CS2313音量测试（参数：音量值）");
#endif


