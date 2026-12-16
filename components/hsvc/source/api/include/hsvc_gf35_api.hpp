#pragma once
#include "hsvc_api.hpp"
namespace HSVC
{
class Gf35Api : public BaseApi {
public:
    Gf35Api(void);
    ~Gf35Api() = default;

    int Init(void);
    int Deinit(void);
    int SetFreq(u16 freq);
    int Seek(u16 freq);
    int GetRssi(void);
    int SetVolume(u8 level);
    int SetMute(u8 mute);
    int SetStereo(u8 stereo);
};
}
