#pragma once
#include <vector>
#include "hsvc_api.hpp"

namespace HSVC
{

using std::vector;

class PropertyApiCommon : public BaseApi {
public:
	PropertyApiCommon();
	~PropertyApiCommon() = default;

	int PutProperty(const char *name, void *data, uint32 dataLen);
	int GetProperty(const char *name, vector<char> &data) const;
	void SaveAll() const;
	int FactoryReset();
};

class AudioPropertyApi : public PropertyApiCommon {
public:
	AudioPropertyApi();
	~AudioPropertyApi() = default;

	void SetAudioOutputDevice(unsigned char outputDevice);
	unsigned char GetAudioOutputDevice() const;
	void SetAudioDigitalOutputFormat(unsigned char outputFormat);
	unsigned char GetAudioDigitalOutputFormat() const;
	void SetAudioOutputVolume(unsigned char volume);
	unsigned char GetAudioOutputVolume() const;
	void SetAudioOutputDuplicateMode(unsigned char mode);
	unsigned char GetAudioOutputDuplicateMode() const;
	void SetAudioOutputLrBalanceOnOff(unsigned char onOff);
	unsigned char GetAudioOutputLrBalanceOnOff() const;
	void SetAudioOutputLrBalanceParam(int balance);
	int GetAudioOutputLrBalanceParam() const;
	void SetAudioOutputEqOnOff(unsigned char onOff);
	unsigned char GetAudioOutputEqOnOff() const;
	void SetAudioOutputEqMode(unsigned char mode);
	unsigned char GetAudioOutputEqMode() const;
	void SetAudioOutputEqParam(const HsvcPropertyEqParam &param);
	void GetAudioOutputEqParam(HsvcPropertyEqParam &param) const;
	void SetAudioOutputEqDefaultParam(const HsvcPropertyEqParam &param);
	void GetAudioOutputEqDefaultParam(HsvcPropertyEqParam &param) const;
	void SetAudioOutputTwoToneOnOff(unsigned char onOff);
	unsigned char GetAudioOutputTwoToneOnOff() const;
	void SetAudioOutputTwoToneParam(const HsvcPropertyTwoToneParam &param);
	void GetAudioOutputTwoToneParam(HsvcPropertyTwoToneParam &param) const;
};

class DisplayPropertyApi : public PropertyApiCommon {
public:
	DisplayPropertyApi();
	~DisplayPropertyApi() = default;

	int SetDisplayMode(unsigned char mode);
	unsigned char GetDisplayMode() const;
	int SetDisplayContrast(unsigned char contrast);
	unsigned char GetDisplayContrast() const;
	int SetDisplayBrightness(unsigned char brightness);
	unsigned char GetDisplayBrightness() const;
	int SetDisplaySharpness(unsigned char sharpness);
	unsigned char GetDisplaySharpness() const;
	int SetDisplayColor(unsigned char color);
	unsigned char GetDisplayColor() const;
	int SetDisplayHue(unsigned char hue);
	unsigned char GetDisplayHue() const;
	int SetDisplayColorTemp(unsigned char colorTemp);
	unsigned char GetDisplayColorTemp() const;
	int SetDisplayCvbsGain(unsigned char cvbsGain);
	unsigned char GetDisplayCvbsGain() const;
	int SetDisplaySystemDisAspect(unsigned char systemDisAspect);
	unsigned char GetDisplaySystemDisAspect() const;
	int SetDisplaySystemZoomFactor(float factor);
	float GetDisplaySystemZoomFactor() const;
	int SetDisplayAvAspect(unsigned char avAspect);
	unsigned char GetDisplayAvAspect() const;
	int ResetSystemScale();
	int SetDisplayPqOnoff(int enable);
	int GetDisplayPqOnoff() const;
	int SetDisplayDynContrastOnoff(int enable);
	int GetDisplayDynContrastOnoff() const;
	int SetDisplayFactoryVideoMode(const HsvcPropertyDisFactoryParam &param);
	unsigned char GetDisplayFactoryVideoMode(int channel) const;
	int SetDisplayFactoryVideoContrast(const HsvcPropertyDisFactoryParam &param);
	unsigned char GetDisplayFactoryVideoContrast(int channelm) const;
	int SetDisplayFactoryVideoBrightness(const HsvcPropertyDisFactoryParam &param);
	unsigned char GetDisplayFactoryVideoBrightness(int channel) const;
	int SetDisplayFactoryVideoSharpness(const HsvcPropertyDisFactoryParam &param);
	unsigned char GetDisplayFactoryVideoSharpness(int channel) const;
	int SetDisplayFactoryVideoColor(const HsvcPropertyDisFactoryParam &param);
	unsigned char GetDisplayFactoryVideoColor(int channel) const;
	int SetDisplayFactoryVideoHue(const HsvcPropertyDisFactoryParam &param);
	unsigned char GetDisplayFactoryVideoHue(int channel) const;
	int SetDisplayFactoryVideoColorTemp(const HsvcPropertyDisFactoryParam &param);
	unsigned char GetDisplayFactoryVideoColorTemp(int channel) const;
	int SetDisplayCvbsAef(int value);
	int GetDisplayCvbsAef() const;
	int SetDisplayMultiConfig(const HsvcMultiDisCfg &param);
	int GetDisplayMultiConfig(HsvcMultiDisCfg &param);
	int SetDisplayMultiScreen(const HsvcMultiDisSrc &param);
	int GetDisplayMultiScreen(const HsvcPropertyMultiDisSrc multiSrc, HsvcMultiDisSrc &param);
};

class SystemPropertyApi : public PropertyApiCommon {
public:
	SystemPropertyApi();
	~SystemPropertyApi() = default;

	int SetSystemLanguage(unsigned char language);
	unsigned char GetSystemLanguage() const;
	int SetSystemTimeFormat(unsigned char timeformat);
    unsigned char GetSystemTimeFormat() const;
	int SetSystemFlipMode(unsigned char flipMode);
	unsigned char GetSystemFlipMode() const;
	int SetSystemTimeData(const char *timeData);
	unsigned char GetSystemTimeData(vector<char> &data) const;
	unsigned char GetSystemReversingTrack(vector<char> &data) const;
	int SetSystemReversingTrack(const char *trackData);
	int SetSystemUiLayout(unsigned char uiLayout);
	unsigned char GetSystemUiLayout() const;
	int SetLcdPwmBlight(unsigned char pwmBlight);
	unsigned char GetLcdPwmBlight() const;
	int SetLcdVcom(unsigned int vcom);
	unsigned int GetLcdVcom() const;
	int SetSystemTimeAutoSleep(unsigned char time);
	unsigned char GetSystemTimeAutoSleep() const;
	int SetSystemTimeMenuShow(unsigned char time);
	unsigned char GetSystemTimeMenuShow() const;
	int SetAirP2pEn(unsigned char airP2pEn);
	unsigned char GetAirP2pEn() const;
	int GetSystemProductId(vector<char> &data) const;
	int GetSystemFirmwareVersion() const;
};

class CastPropertyApi : public PropertyApiCommon {
public:
	CastPropertyApi();
	~CastPropertyApi() = default;

	int SetAircastMode(HsvcPropertyCastAircastMode mode);
	int GetAircastMode() const;
	int SetMirrorMode(HsvcPropertyCastMirrorMode mode);
	int GetMirrorMode() const;
	int SetMirrorRotate(HsvcPropertyCastMirrorRotate rotate);
	int GetMirrorRotate() const;
	int SetMirrorAutoRotate(int autoRotate);
	int GetMirrorAutoRotate() const;
	int SetMirrorFullScreen(int mirrorFullScreen);
	int GetMirrorFullScreen() const;
	int SetBrowserLang(HsvcPropertyCastBrowserLang lang);
	int GetBrowserLang() const;
	int SetAirP2pChannel(int airP2pChannel);
	int GetAirP2pChannel() const;
	int GetAirp2pPin(vector<char> &data) const;
};

class NetPropertyApi : public PropertyApiCommon {
public:
	NetPropertyApi();
	~NetPropertyApi() = default;

	int SetWifiParam(const HsvcPropertyWifiParam &param);
	int GetWifiParam(HsvcPropertyWifiParam &param) const;
	int SetWifiOnOff(unsigned char onOff);
	unsigned char GetWifiOnOff() const;
};

class BtPropertyApi : public PropertyApiCommon {
public:
	BtPropertyApi();
	~BtPropertyApi() = default;

	int SetBtParam(const HsvcPropertyBtParam &param);
	int GetBtParam(vector<HsvcBtDeviceItem> &deviceList) const;
	int SetBtOnOff(unsigned char onOff);
	unsigned char GetBtOnOff() const;
	int SetBtVideoDelayMs(int delayMs);
	int GetBtVideoDelayMs() const;
};

class AppPropertyApi : public PropertyApiCommon {
public:
	AppPropertyApi();
	~AppPropertyApi() = default;

	int SetAppScreenId(int screenId);
	int GetAppScreenId() const;
	int SetAppHdmiPort(int port);
	int GetAppHdmiPort() const;

};


class CarPropertyApi : public PropertyApiCommon {
public:
	CarPropertyApi();
	~CarPropertyApi() = default;

	int SetCarCurBgLogoId(int logoId);
	int GetCarCurBgLogoId() const;
	int SetCarReverseCarTrackLineOnOff(unsigned char onoff);
	unsigned char GetCarReverseCarTrackLineOnOff() const;
	int SetCarSuspensionOnoff(unsigned char onoff);
	unsigned char GetCarSuspensionOnoff() const;
	int SetCarDriveMode(unsigned char onoff);
	unsigned char GetCarDriveMode() const;
	int SetCarDefaultPhonelinkType(unsigned char cast);
	unsigned char GetCarDefaultPhonelinkType() const;
	int SetCarDefualtAudioOutput(unsigned char audioOutput);
	unsigned char GetCarDefaultAudioOutput() const;
	int SetCarFmtxFrequency(uint16_t freq);
	uint16_t GetCarFmtxFrequency() const;
	int SetCarLastSceneId(int screenId);
	int GetCarLastSceneId() const;
	int SetCarReverseFlipMode(unsigned char flipMode);
	unsigned char GetCarReverseFlipMode() const;
};

} // namespace HSVC
