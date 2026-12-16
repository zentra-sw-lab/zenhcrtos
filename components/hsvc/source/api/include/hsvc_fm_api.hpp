#pragma once
#include "hsvc_api.hpp"
namespace HSVC
{
class FmApi : public BaseApi {
public:
	FmApi(void);
	FmApi(HSVC_FM_I2C_ID id);
	~FmApi() = default;

	struct FmI2cTransferData {
		int msgc;
		struct {
			uint16_t addr;
			uint16_t flags;
			ssize_t length;
			uint8_t *buffer;
		} msgv[3];
	};
	int Transfer(FmI2cTransferData &data);
	int Open(HSVC_FM_I2C_ID index);
	int OpenSession(uint32 sessionId);
	int Close(void);
	int Write(void);
	int Read(void);
	int DevInit(void);
	int DevExit(void);
	int SetFreq(uint32_t freq);
	int SetMute(uint8_t On);
	int SetVol(uint8_t vol);
	int SeekUp(void);
	int SeekDown(void);
	int ScanAllChannels(uint32_t start_freq);
	int RxSeekChannel(void);
	int RxQuickSeekChannel(void);
	int GetChannelFreq(FM_ChannelInfo_t &args);
	int CheckChannelisValid(uint16_t freq);
	int SetSensitivity(uint8_t rate);
	int SetCountry(uint8_t country);
	int SetStereo(uint8_t stereo);
	
private:
	int id = HSVC_FM_I2C_ID_1;
	};
} 
