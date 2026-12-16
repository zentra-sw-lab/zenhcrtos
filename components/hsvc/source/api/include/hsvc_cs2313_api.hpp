#pragma once
#include "hsvc_api.hpp"
namespace HSVC
{
class Cs2313Api : public BaseApi {
public:
	Cs2313Api(void);
	~Cs2313Api() = default;
	int Init(void);
	int SetVolume(u8 val);
	int SetTreble(u8 val);
	int SetBass(u8 val);
	int SetMute(u8 val);
	int SetEq(u8 val);
	int SetLoudness(u8 ch, u8 val);
	int SetAudioSwitch(u8 val);
	int SetBalance(u8 val);
	};
} 
