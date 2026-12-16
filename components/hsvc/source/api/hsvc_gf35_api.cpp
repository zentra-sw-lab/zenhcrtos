#include <stdio.h>
#include <cerrno>
#include <cstring>
#include <cstdlib>
#include <vector>
#include <utility>
#include "hsvc_fm_api.hpp"

namespace HSVC
{

Gf35Api::Gf35Api(void)
{
    mIdentity = SAMGR_GetIdentity(HSVC_GF35_SERVICE, NULL);
}

int Gf35Api::Init(void)
{
    int id = 0;
    SimpleRequest(HSVC_GF35_MSG_INIT, (void *)id, 0);
    return 0;
}

int Gf35Api::Deinit(void)
{
    int id = 0;
    SimpleRequest(HSVC_GF35_MSG_DEINIT, (void *)id, 0);
    return 0;
}

int Gf35Api::SetFreq(u16 freq)
{
    SimpleRequest(HSVC_GF35_MSG_SET_FREQ, (void *)(uintptr_t)freq, 0);
    return 0;
}

int Gf35Api::Seek(u16 freq)
{
    return SimpleRequest(HSVC_GF35_MSG_SEEK, (void *)(uintptr_t)freq, 0);
}

int Gf35Api::GetRssi(void)
{
    return SimpleRequest(HSVC_GF35_MSG_GET_RSSI, NULL, 0);
}

int Gf35Api::SetVolume(u8 level)
{
    SimpleRequest(HSVC_GF35_MSG_SET_VOLUME, (void *)(uintptr_t)level, 0);
    return 0;
}

int Gf35Api::SetMute(u8 mute)
{
    SimpleRequest(HSVC_GF35_MSG_SET_MUTE, (void *)(uintptr_t)mute, 0);
    return 0;
}

int Gf35Api::SetStereo(u8 stereo)
{
    SimpleRequest(HSVC_GF35_MSG_SET_STEREO, (void *)(uintptr_t)stereo, 0);
    return 0;
}

}
