#include <stdio.h>
#include <cstring>
#include <cstdlib>
#include "hsvc_property_api.hpp"

namespace HSVC
{
/* Implementation of the PropertyApiCommon class */
struct GetPorpertyResult : CallbackResult {
	vector<char> &data;
	GetPorpertyResult(vector<char> &data, int ret = -1)
		: data(data)
		, CallbackResult(ret) { }
};

PropertyApiCommon::PropertyApiCommon()
{
	mIdentity = SAMGR_GetIdentity(HSVC_PROPERTY_SERVICE, NULL);
}

int PropertyApiCommon::PutProperty(const char *name, void *data, uint32 dataLen)
{
	/* Key length without \\0 to match property.c PropNameLen (sizeof-1) */
	int nameLen = (int)std::strlen(name);
	if (nameLen > HSVC_PROPERTY_MAX_NAME_LEN)
		return -1;
	HsvcPropertyPutReq *req = (HsvcPropertyPutReq *)::malloc(sizeof(*req) + dataLen);
	std::memset(req, 0, sizeof(*req) + dataLen);
	std::memcpy(req->name, name, (size_t)nameLen + 1);
	req->nameLen = (uint16_t)nameLen;
	req->valueLen = dataLen;
	if (req->valueLen > 0)
		std::memcpy(req->value, data, dataLen);
	return SimpleRequest(HSVC_PROPERTY_MSG_PUT, req, sizeof(*req) + dataLen);
}

int PropertyApiCommon::GetProperty(const char *name, vector<char> &data) const
{
	/* Key length without \\0 to match property.c PropNameLen (sizeof-1) */
	int nameLen = (int)std::strlen(name);
	if (nameLen > HSVC_PROPERTY_MAX_NAME_LEN)
		return -1;
	HsvcPropertyGetReq *req = (HsvcPropertyGetReq *)::malloc(sizeof(*req));
	std::memset(req, 0, sizeof(*req));
	std::memcpy(req->name, name, (size_t)nameLen + 1);
	req->nameLen = (uint16_t)nameLen;

	GetPorpertyResult result(data);
	Handler handler = [](const Request *request, const Response *response) {
		HsvcPropertyGetResp *resp = (HsvcPropertyGetResp *)response->data;
		auto r = static_cast<GetPorpertyResult *>((void *)request->opaque);
		if (resp == NULL) {
			printf("[PropertyGet failed]\r\n");
			return;
		}
		if (resp->valueLen < 0) {
			r->ret = resp->valueLen;
			return;
		}
		r->ret = 0;
		r->data.resize(resp->valueLen);
		std::memcpy(r->data.data(), resp->value, resp->valueLen);
	};
	return SimpleRequest(HSVC_PROPERTY_MSG_GET, handler, result, req, sizeof(*req) + nameLen);
}

void PropertyApiCommon::SaveAll() const
{
	SimpleRequest(HSVC_PROPERTY_MSG_SAVE);
}

int PropertyApiCommon::FactoryReset()
{
	return SimpleRequest(HSVC_PROPERTY_MSG_FACTORY_RESET);
}

/* Implementation of the AudioPropertyApi class */
struct GetAudioOutputTowToneParamResult : CallbackResult {
	HsvcPropertyTwoToneParam &param;
	GetAudioOutputTowToneParamResult(HsvcPropertyTwoToneParam &param, int ret = -1)
		: param(param)
		, CallbackResult(ret) {}
};

struct GetAudioOutputEqParamResult : CallbackResult {
    HsvcPropertyEqParam &param;
	GetAudioOutputEqParamResult(HsvcPropertyEqParam &param, int ret = -1)
		: param(param)
		, CallbackResult(ret) {}
};

AudioPropertyApi::AudioPropertyApi()
{

}

void AudioPropertyApi::SetAudioOutputDevice(unsigned char outputDevice)
{
	SimpleRequest(HSVC_PROPERTY_MSG_SET_AUDIO_OUTPUT_DEVICE, (void *)outputDevice);
}

unsigned char AudioPropertyApi::GetAudioOutputDevice() const
{
	return (unsigned char)SimpleRequest(HSVC_PROPERTY_MSG_GET_AUDIO_OUTPUT_DEVICE);
}

void AudioPropertyApi::SetAudioDigitalOutputFormat(unsigned char digitalOutputFormat)
{
	SimpleRequest(HSVC_PROPERTY_MSG_SET_AUDIO_DIGITAL_OUTPUT_FORMAT, (void *)digitalOutputFormat);
}

unsigned char AudioPropertyApi::GetAudioDigitalOutputFormat() const
{
	return (unsigned char)SimpleRequest(HSVC_PROPERTY_MSG_GET_AUDIO_DIGITAL_OUTPUT_FORMAT);
}

void AudioPropertyApi::SetAudioOutputVolume(unsigned char volume)
{
	SimpleRequest(HSVC_PROPERTY_MSG_SET_AUDIO_OUTPUT_VOLUME, (void *)volume);
}

unsigned char AudioPropertyApi::GetAudioOutputVolume() const
{
	return (unsigned char)SimpleRequest(HSVC_PROPERTY_MSG_GET_AUDIO_OUTPUT_VOLUME);
}

void AudioPropertyApi::SetAudioOutputDuplicateMode(unsigned char mode)
{
	SimpleRequest(HSVC_PROPERTY_MSG_SET_AUDIO_OUTPUT_DUPLICATE_MODE, (void *)mode);
}

unsigned char AudioPropertyApi::GetAudioOutputDuplicateMode() const
{
	return (unsigned char)SimpleRequest(HSVC_PROPERTY_MSG_GET_AUDIO_OUTPUT_DUPLICATE_MODE);
}

void AudioPropertyApi::SetAudioOutputLrBalanceOnOff(unsigned char onOff)
{
	SimpleRequest(HSVC_PROPERTY_MSG_SET_AUDIO_OUTPUT_LR_BALANCE_ONOFF, (void *)onOff);
}

unsigned char AudioPropertyApi::GetAudioOutputLrBalanceOnOff() const
{
	return (unsigned char)SimpleRequest(HSVC_PROPERTY_MSG_GET_AUDIO_OUTPUT_LR_BALANCE_ONOFF);
}

void AudioPropertyApi::SetAudioOutputLrBalanceParam(int balance)
{
	SimpleRequest(HSVC_PROPERTY_MSG_SET_AUDIO_OUTPUT_LR_BALANCE_PARAM, (void *)balance);
}

int AudioPropertyApi::GetAudioOutputLrBalanceParam() const
{
	return SimpleRequest(HSVC_PROPERTY_MSG_GET_AUDIO_OUTPUT_LR_BALANCE_PARAM);
}

void AudioPropertyApi::SetAudioOutputEqOnOff(unsigned char onOff)
{
	SimpleRequest(HSVC_PROPERTY_MSG_SET_AUDIO_OUTPUT_EQ_ONOFF, (void *)onOff);
}

unsigned char AudioPropertyApi::GetAudioOutputEqOnOff() const
{
	return (unsigned char)SimpleRequest(HSVC_PROPERTY_MSG_GET_AUDIO_OUTPUT_EQ_ONOFF);
}

void AudioPropertyApi::SetAudioOutputEqMode(unsigned char mode)
{
	SimpleRequest(HSVC_PROPERTY_MSG_SET_AUDIO_OUTPUT_EQ_MODE, (void *)mode);
}

unsigned char AudioPropertyApi::GetAudioOutputEqMode() const
{
	return (unsigned char)SimpleRequest(HSVC_PROPERTY_MSG_GET_AUDIO_OUTPUT_EQ_MODE);
}

void AudioPropertyApi::SetAudioOutputEqParam(const HsvcPropertyEqParam &param)
{
	HsvcPropertyEqParam *reqData = (HsvcPropertyEqParam *)::malloc(sizeof(HsvcPropertyEqParam));
	*reqData = param;
	SimpleRequest(HSVC_PROPERTY_MSG_SET_AUDIO_OUTPUT_EQ_PARAM, (void *)reqData, sizeof(HsvcPropertyEqParam));
}

void AudioPropertyApi::GetAudioOutputEqParam(HsvcPropertyEqParam &param) const
{
	GetAudioOutputEqParamResult result(param);
	Handler handler = [](const Request *request, const Response *response) {
		auto r = static_cast<GetAudioOutputEqParamResult *>((void *)request->opaque);
		HsvcPropertyEqParam *eqParam = (HsvcPropertyEqParam *)response->data;
		if (!eqParam)
			return;
		r->ret = 0;
		r->param = *eqParam;
	};
	SimpleRequest(HSVC_PROPERTY_MSG_GET_AUDIO_OUTPUT_EQ_PARAM, handler, result);
}

void AudioPropertyApi::SetAudioOutputEqDefaultParam(const HsvcPropertyEqParam &param)
{
	HsvcPropertyEqParam *reqData = (HsvcPropertyEqParam *)::malloc(sizeof(HsvcPropertyEqParam));
	*reqData = param;
	SimpleRequest(HSVC_PROPERTY_MSG_SET_AUDIO_OUTPUT_EQ_DEFAULT_PARAM, (void *)reqData, sizeof(HsvcPropertyEqParam));
}

void AudioPropertyApi::GetAudioOutputEqDefaultParam(HsvcPropertyEqParam &param) const
{
	GetAudioOutputEqParamResult result(param);
	Handler handler = [](const Request *request, const Response *response) {
		auto r = static_cast<GetAudioOutputEqParamResult *>((void *)request->opaque);
		HsvcPropertyEqParam *eqParam = (HsvcPropertyEqParam *)response->data;
		if (!eqParam)
			return;
		r->ret = 0;
		r->param = *eqParam;
	};
	SimpleRequest(HSVC_PROPERTY_MSG_GET_AUDIO_OUTPUT_EQ_DEFAULT_PARAM, handler, result);
}

void AudioPropertyApi::SetAudioOutputTwoToneOnOff(unsigned char onOff)
{
	SimpleRequest(HSVC_PROPERTY_MSG_SET_AUDIO_OUTPUT_TWO_TONE_ONOFF, (void *)onOff);
}

unsigned char AudioPropertyApi::GetAudioOutputTwoToneOnOff() const
{
	return (unsigned char)SimpleRequest(HSVC_PROPERTY_MSG_GET_AUDIO_OUTPUT_TWO_TONE_ONOFF);
}

void AudioPropertyApi::SetAudioOutputTwoToneParam(const HsvcPropertyTwoToneParam &param)
{
	HsvcPropertyTwoToneParam *reqData = (HsvcPropertyTwoToneParam *)::malloc(sizeof(HsvcPropertyTwoToneParam));
	*reqData = param;
	SimpleRequest(HSVC_PROPERTY_MSG_SET_AUDIO_OUTPUT_TWO_TONE_PARAM, (void *)reqData, sizeof(HsvcPropertyTwoToneParam));
}

void AudioPropertyApi::GetAudioOutputTwoToneParam(HsvcPropertyTwoToneParam &param) const
{
	GetAudioOutputTowToneParamResult result(param);
	Handler handler = [](const Request *request, const Response *response) {
		auto r = static_cast<GetAudioOutputTowToneParamResult *>((void *)request->opaque);
		HsvcPropertyTwoToneParam *twoToneParam = (HsvcPropertyTwoToneParam *)response->data;
		if (!twoToneParam)
			return ;
		r->ret = 0;
		r->param = *twoToneParam;
	};
	SimpleRequest(HSVC_PROPERTY_MSG_GET_AUDIO_OUTPUT_TWO_TONE_PARAM, handler, result);
}

/* Implementation of the DisplayPropertyApi class */
DisplayPropertyApi::DisplayPropertyApi()
{

}

int DisplayPropertyApi::SetDisplayMode(unsigned char mode)
{
	return SimpleRequest(HSVC_PROPERTY_MSG_SET_DISPLAY_MODE, (void *)mode);
}

unsigned char DisplayPropertyApi::GetDisplayMode() const
{
	return (unsigned char)SimpleRequest(HSVC_PROPERTY_MSG_GET_DISPLAY_MODE);
}

int DisplayPropertyApi::SetDisplayContrast(unsigned char contrast)
{
	return SimpleRequest(HSVC_PROPERTY_MSG_SET_DISPLAY_CONTRAST, (void *)contrast);
}

unsigned char DisplayPropertyApi::GetDisplayContrast() const
{
	return (unsigned char)SimpleRequest(HSVC_PROPERTY_MSG_GET_DISPLAY_CONTRAST);
}

int DisplayPropertyApi::SetDisplayBrightness(unsigned char brightness)
{
	return SimpleRequest(HSVC_PROPERTY_MSG_SET_DISPLAY_BRIGHTNESS, (void *)brightness);
}

unsigned char DisplayPropertyApi::GetDisplayBrightness() const
{
	return (unsigned char)SimpleRequest(HSVC_PROPERTY_MSG_GET_DISPLAY_BRIGHTNESS);
}

int DisplayPropertyApi::SetDisplaySharpness(unsigned char sharpness)
{
	return SimpleRequest(HSVC_PROPERTY_MSG_SET_DISPLAY_SHARPNESS, (void *)sharpness);
}

unsigned char DisplayPropertyApi::GetDisplaySharpness() const
{
	return (unsigned char)SimpleRequest(HSVC_PROPERTY_MSG_GET_DISPLAY_SHARPNESS);
}

int DisplayPropertyApi::SetDisplayColor(unsigned char color)
{
	return SimpleRequest(HSVC_PROPERTY_MSG_SET_DISPLAY_COLOR, (void *)color);
}

unsigned char DisplayPropertyApi::GetDisplayColor() const
{
	return (unsigned char)SimpleRequest(HSVC_PROPERTY_MSG_GET_DISPLAY_COLOR);
}

int DisplayPropertyApi::SetDisplayHue(unsigned char hue)
{
	return SimpleRequest(HSVC_PROPERTY_MSG_SET_DISPLAY_HUE, (void *)hue);
}

unsigned char DisplayPropertyApi::GetDisplayHue() const
{
	return (unsigned char)SimpleRequest(HSVC_PROPERTY_MSG_GET_DISPLAY_HUE);
}

int DisplayPropertyApi::SetDisplayColorTemp(unsigned char saturation)
{
	return SimpleRequest(HSVC_PROPERTY_MSG_SET_DISPLAY_COLOR_TEMP, (void *)saturation);
}

unsigned char DisplayPropertyApi::GetDisplayColorTemp() const
{
	return (unsigned char)SimpleRequest(HSVC_PROPERTY_MSG_GET_DISPLAY_COLOR_TEMP);
}

int DisplayPropertyApi::SetDisplayCvbsGain(unsigned char gain)
{
	return SimpleRequest(HSVC_PROPERTY_MSG_SET_DISPLAY_CVBS_GAIN, (void *)gain);
}

unsigned char DisplayPropertyApi::GetDisplayCvbsGain() const
{
	return (unsigned char)SimpleRequest(HSVC_PROPERTY_MSG_GET_DISPLAY_CVBS_GAIN);
}

int DisplayPropertyApi::SetDisplaySystemDisAspect(unsigned char aspect)
{
	return SimpleRequest(HSVC_PROPERTY_MSG_SET_DISPLAY_SYSDISASPECT, (void *)aspect);
}

unsigned char DisplayPropertyApi::GetDisplaySystemDisAspect() const
{
	return (unsigned char)SimpleRequest(HSVC_PROPERTY_MSG_GET_DISPLAY_SYSDISASPECT);
}

int DisplayPropertyApi::SetDisplaySystemZoomFactor(float factor)
{
	return SimpleRequest(HSVC_PROPERTY_MSG_SET_DISPLAY_SYSZOOMFACTOR, (void *)*(uint32_t *)&factor);
}

float DisplayPropertyApi::GetDisplaySystemZoomFactor() const
{
	int ret = SimpleRequest(HSVC_PROPERTY_MSG_GET_DISPLAY_SYSZOOMFACTOR);
	return *(float *)&ret;
}

int DisplayPropertyApi::SetDisplayAvAspect(unsigned char aspect)
{
	return SimpleRequest(HSVC_PROPERTY_MSG_SET_DISPLAY_AVASPECT, (void *)aspect);
}

unsigned char DisplayPropertyApi::GetDisplayAvAspect() const
{
	return (unsigned char)SimpleRequest(HSVC_PROPERTY_MSG_GET_DISPLAY_AVASPECT);
}

int DisplayPropertyApi::ResetSystemScale()
{
	return SimpleRequest(HSVC_PROPERTY_MSG_RESET_SYSTEM_SCALE);
}

int DisplayPropertyApi::SetDisplayPqOnoff(int enable)
{
	return SimpleRequest(HSVC_PROPERTY_MSG_SET_DISPLAY_PQ_ONOFF, (void *)enable);
}

int DisplayPropertyApi::GetDisplayPqOnoff() const
{
	return SimpleRequest(HSVC_PROPERTY_MSG_GET_DISPLAY_PQ_ONOFF);
}

int DisplayPropertyApi::SetDisplayDynContrastOnoff(int enable)
{
	return SimpleRequest(HSVC_PROPERTY_MSG_SET_DISPLAY_DYN_CONTRAST_ONOFF, (void *)enable);
}

int DisplayPropertyApi::GetDisplayDynContrastOnoff() const
{
	return SimpleRequest(HSVC_PROPERTY_MSG_GET_DISPLAY_DYN_CONTRAST_ONOFF);
}

int DisplayPropertyApi::SetDisplayFactoryVideoMode(const HsvcPropertyDisFactoryParam &param)
{
	HsvcPropertyDisFactoryParam *reqData = (HsvcPropertyDisFactoryParam *)::malloc(sizeof(HsvcPropertyDisFactoryParam));
	*reqData = param;
	return SimpleRequest(HSVC_PROPERTY_MSG_SET_DISPLAY_FACTORY_VIDEO_MODE, (void *)reqData, sizeof(HsvcPropertyDisFactoryParam));
}

unsigned char DisplayPropertyApi::GetDisplayFactoryVideoMode(int channel) const
{
	return SimpleRequest(HSVC_PROPERTY_MSG_GET_DISPLAY_FACTORY_VIDEO_MODE, (void *)channel);
}

int DisplayPropertyApi::SetDisplayFactoryVideoContrast(const HsvcPropertyDisFactoryParam &param)
{
	HsvcPropertyDisFactoryParam *reqData = (HsvcPropertyDisFactoryParam *)::malloc(sizeof(HsvcPropertyDisFactoryParam));
	*reqData = param;
	return SimpleRequest(HSVC_PROPERTY_MSG_SET_DISPLAY_FACTORY_VIDEO_CONTRAST, (void *)reqData, sizeof(HsvcPropertyDisFactoryParam));
}

unsigned char DisplayPropertyApi::GetDisplayFactoryVideoContrast(int channel) const
{
	return SimpleRequest(HSVC_PROPERTY_MSG_GET_DISPLAY_FACTORY_VIDEO_CONTRAST, (void *)channel);
}

int DisplayPropertyApi::SetDisplayFactoryVideoBrightness(const HsvcPropertyDisFactoryParam &param)
{
	HsvcPropertyDisFactoryParam *reqData = (HsvcPropertyDisFactoryParam *)::malloc(sizeof(HsvcPropertyDisFactoryParam));
	*reqData = param;
	return SimpleRequest(HSVC_PROPERTY_MSG_SET_DISPLAY_FACTORY_VIDEO_BRIGHTNESS, (void *)reqData, sizeof(HsvcPropertyDisFactoryParam));
}

unsigned char DisplayPropertyApi::GetDisplayFactoryVideoBrightness(int channel) const
{
	return SimpleRequest(HSVC_PROPERTY_MSG_GET_DISPLAY_FACTORY_VIDEO_BRIGHTNESS, (void *)channel);
}

int DisplayPropertyApi::SetDisplayFactoryVideoSharpness(const HsvcPropertyDisFactoryParam &param)
{
	HsvcPropertyDisFactoryParam *reqData = (HsvcPropertyDisFactoryParam *)::malloc(sizeof(HsvcPropertyDisFactoryParam));
	*reqData = param;
	return SimpleRequest(HSVC_PROPERTY_MSG_SET_DISPLAY_FACTORY_VIDEO_SHARPNESS, (void *)reqData, sizeof(HsvcPropertyDisFactoryParam));
}

unsigned char DisplayPropertyApi::GetDisplayFactoryVideoSharpness(int channel) const
{
	return SimpleRequest(HSVC_PROPERTY_MSG_GET_DISPLAY_FACTORY_VIDEO_SHARPNESS, (void *)channel);
}

int DisplayPropertyApi::SetDisplayFactoryVideoColor(const HsvcPropertyDisFactoryParam &param)
{
	HsvcPropertyDisFactoryParam *reqData = (HsvcPropertyDisFactoryParam *)::malloc(sizeof(HsvcPropertyDisFactoryParam));
	*reqData = param;
	return SimpleRequest(HSVC_PROPERTY_MSG_SET_DISPLAY_FACTORY_VIDEO_COLOR, (void *)reqData, sizeof(HsvcPropertyDisFactoryParam));
}

unsigned char DisplayPropertyApi::GetDisplayFactoryVideoColor(int channel) const
{
	return SimpleRequest(HSVC_PROPERTY_MSG_GET_DISPLAY_FACTORY_VIDEO_COLOR, (void *)channel);
}

int DisplayPropertyApi::SetDisplayFactoryVideoHue(const HsvcPropertyDisFactoryParam &param)
{
	HsvcPropertyDisFactoryParam *reqData = (HsvcPropertyDisFactoryParam *)::malloc(sizeof(HsvcPropertyDisFactoryParam));
	*reqData = param;
	return SimpleRequest(HSVC_PROPERTY_MSG_SET_DISPLAY_FACTORY_VIDEO_HUE, (void *)reqData, sizeof(HsvcPropertyDisFactoryParam));
}

unsigned char DisplayPropertyApi::GetDisplayFactoryVideoHue(int channel) const
{
	return SimpleRequest(HSVC_PROPERTY_MSG_GET_DISPLAY_FACTORY_VIDEO_HUE, (void *)channel);
}

int DisplayPropertyApi::SetDisplayFactoryVideoColorTemp(const HsvcPropertyDisFactoryParam &param)
{
	HsvcPropertyDisFactoryParam *reqData = (HsvcPropertyDisFactoryParam *)::malloc(sizeof(HsvcPropertyDisFactoryParam));
	*reqData = param;
	return SimpleRequest(HSVC_PROPERTY_MSG_SET_DISPLAY_FACTORY_VIDEO_COLOR_TEMP, (void *)reqData, sizeof(HsvcPropertyDisFactoryParam));
}

unsigned char DisplayPropertyApi::GetDisplayFactoryVideoColorTemp(int channel) const
{
	return SimpleRequest(HSVC_PROPERTY_MSG_GET_DISPLAY_FACTORY_VIDEO_COLOR_TEMP, (void *)channel);
}

int DisplayPropertyApi::SetDisplayCvbsAef(int value)
{
	return SimpleRequest(HSVC_PROPERTY_MSG_SET_DISPLAY_CVBS_AEF, (void *)value);
}

int DisplayPropertyApi::GetDisplayCvbsAef() const
{
	return SimpleRequest(HSVC_PROPERTY_MSG_GET_DISPLAY_CVBS_AEF);
}

int DisplayPropertyApi::SetDisplayMultiConfig(const HsvcMultiDisCfg &param)
{
	HsvcMultiDisCfg *reqData = (HsvcMultiDisCfg *)::malloc(sizeof(HsvcMultiDisCfg));
	*reqData = param;
	return SimpleRequest(HSVC_PROPERTY_MSG_SET_DISPLAY_MULTI_CONFIG, (void *)reqData, sizeof(HsvcMultiDisCfg));
}

struct GetMultiCfgCallbackResult : CallbackResult
{
	HsvcMultiDisCfg &param;
	GetMultiCfgCallbackResult(HsvcMultiDisCfg &param, int ret = -1)
		: param(param)
		, CallbackResult(ret) {}
};

int DisplayPropertyApi::GetDisplayMultiConfig(HsvcMultiDisCfg &param)
{
	GetMultiCfgCallbackResult result(param);
	Handler handler = [](const Request *request, const Response *response)
	{
		auto r = static_cast<GetMultiCfgCallbackResult *>((void *)request->opaque);
		HsvcMultiDisCfg *param = (HsvcMultiDisCfg*)response->data;
		if (!param) {
			r->ret = -1;
			return;
		}
		r->ret = 0;
		r->param = *param;
	};
	return SimpleRequest(HSVC_PROPERTY_MSG_GET_DISPLAY_MULTI_CONFIG, handler, result);
}

int DisplayPropertyApi::SetDisplayMultiScreen(const HsvcMultiDisSrc &param)
{
	HsvcMultiDisSrc *reqData = (HsvcMultiDisSrc *)::malloc(sizeof(HsvcMultiDisSrc));
	*reqData = param;
	return SimpleRequest(HSVC_PROPERTY_MSG_SET_DISPLAY_MULTI_SCREEN, (void *)reqData, sizeof(HsvcMultiDisSrc));
}

struct GetMultiScreenCallbackResult : CallbackResult
{
	HsvcMultiDisSrc &param;
	GetMultiScreenCallbackResult(HsvcMultiDisSrc &param, int ret = -1)
		: param(param)
		, CallbackResult(ret) {}
};

int DisplayPropertyApi::GetDisplayMultiScreen(const HsvcPropertyMultiDisSrc multiSrc, HsvcMultiDisSrc &param)
{
	GetMultiScreenCallbackResult result(param);
	Handler handler = [](const Request *request, const Response *response)
	{
		auto r = static_cast<GetMultiScreenCallbackResult *>((void *)request->opaque);
		HsvcMultiDisSrc *param = (HsvcMultiDisSrc*)response->data;
		if (!param) {
			r->ret = -1;
			return;
		}
		r->ret = 0;
		r->param = *param;
	};
	return SimpleRequest(HSVC_PROPERTY_MSG_GET_DISPLAY_MULTI_SCREEN, handler, result, (void *)multiSrc);
}

/* Implementation of the SystemPropertyApi class */
SystemPropertyApi::SystemPropertyApi()
{

}

int SystemPropertyApi::SetSystemLanguage(unsigned char language)
{
	return SimpleRequest(HSVC_PROPERTY_MSG_SET_SYSTEM_LANGUAGE, (void *)language);
}

unsigned char SystemPropertyApi::GetSystemLanguage() const
{
	return SimpleRequest(HSVC_PROPERTY_MSG_GET_SYSTEM_LANGUAGE);
}

int SystemPropertyApi::SetSystemTimeFormat(unsigned char timeformat)
{
	return SimpleRequest(HSVC_PROPERTY_MSG_SET_SYSTEM_TIMEFORMAT, (void *)timeformat);
}

unsigned char SystemPropertyApi::GetSystemTimeFormat() const
{
	return SimpleRequest(HSVC_PROPERTY_MSG_GET_SYSTEM_TIMEFORMAT);
}

int SystemPropertyApi::SetSystemFlipMode(unsigned char flipMode)
{
	return SimpleRequest(HSVC_PROPERTY_MSG_SET_SYSTEM_FLIP_MODE, (void *)flipMode);
}
unsigned char SystemPropertyApi::GetSystemTimeData(vector<char> &data) const
{
	GetPorpertyResult result(data);
	Handler handler = [](const Request *request, const Response *response) {
		char *data = (char *)response->data;
		size_t len = response->len;
		auto r = static_cast<GetPorpertyResult *>((void *)request->opaque);
		if (data == NULL) {
			printf("[Get SystemProductId failed]\r\n");
			return;
		}
		r->ret = 0;
		r->data.resize(len);
		memcpy(r->data.data(), data, len);
	};
	return SimpleRequest(HSVC_PROPERTY_MSG_GET_SYSTEM_TIMEDATA, handler, result);
}

int SystemPropertyApi::SetSystemTimeData(const char *timeData)
{
	if (timeData == nullptr) {
		return -1; // ���ʵ��Ĵ�����
	}
	size_t len = strlen(timeData) + 1;
	char *reqData = (char *)::malloc(len);
	if (reqData == nullptr) {
		return -1; // �ڴ����ʧ��
	}
	memcpy(reqData, timeData, len);
	return SimpleRequest(HSVC_PROPERTY_MSG_SET_SYSTEM_TIMEDATA, (void *)reqData, len);
}

unsigned char SystemPropertyApi::GetSystemReversingTrack(vector<char> &data) const
{
	GetPorpertyResult result(data);
	Handler handler = [](const Request *request, const Response *response) {
		char *data = (char *)response->data;
		size_t len = response->len;
		auto r = static_cast<GetPorpertyResult *>((void *)request->opaque);
		if (data == NULL) {
			printf("[Get SystemProductId failed]\r\n");
			return;
		}
		r->ret = 0;
		r->data.resize(len);
		memcpy(r->data.data(), data, len);
	};
	return SimpleRequest(HSVC_PROPERTY_MSG_GET_SYSTEM_REVERSING_TRACK, handler, result);
}

int SystemPropertyApi::SetSystemReversingTrack(const char *trackData)
{
	if (trackData == nullptr) {
		return -1;
	}
	size_t len = strlen(trackData) + 1;
	char *reqData = (char *)::malloc(len);
	if (reqData == nullptr) {
		return -1;
	}
	memcpy(reqData, trackData, len);
	return SimpleRequest(HSVC_PROPERTY_MSG_SET_SYSTEM_REVERSING_TRACK, (void *)reqData, len);
}

unsigned char SystemPropertyApi::GetSystemFlipMode() const
{
	return SimpleRequest(HSVC_PROPERTY_MSG_GET_SYSTEM_FLIP_MODE);
}

int SystemPropertyApi::SetSystemUiLayout(unsigned char uiLayout)
{
	return SimpleRequest(HSVC_PROPERTY_MSG_SET_SYSTEM_UI_LAYOUT, (void *)uiLayout);
}

unsigned char SystemPropertyApi::GetSystemUiLayout() const
{
	return SimpleRequest(HSVC_PROPERTY_MSG_GET_SYSTEM_UI_LAYOUT);
}

int SystemPropertyApi::SetLcdPwmBlight(unsigned char pwmBlight)
{
	return SimpleRequest(HSVC_PROPERTY_MSG_SET_LCD_PWM_BLIGHT, (void *)pwmBlight);
}

unsigned char SystemPropertyApi::GetLcdPwmBlight() const
{
	return SimpleRequest(HSVC_PROPERTY_MSG_GET_LCD_PWM_BLIGHT);
}
int SystemPropertyApi::SetLcdVcom(unsigned int vcom)
{
	return SimpleRequest(HSVC_PROPERTY_MSG_SET_LCD_VCOM, (void *)vcom);
}

unsigned int SystemPropertyApi::GetLcdVcom() const
{
	return SimpleRequest(HSVC_PROPERTY_MSG_GET_LCD_VCOM);
}
int SystemPropertyApi::SetSystemTimeAutoSleep(unsigned char time)
{
	return SimpleRequest(HSVC_PROPERTY_MSG_SET_SYSTEM_TIME_AUTO_SLEEP, (void *)time);
}

unsigned char SystemPropertyApi::GetSystemTimeAutoSleep() const
{
	return SimpleRequest(HSVC_PROPERTY_MSG_GET_SYSTEM_TIME_AUTO_SLEEP);
}

int SystemPropertyApi::SetSystemTimeMenuShow(unsigned char time)
{
	return SimpleRequest(HSVC_PROPERTY_MSG_SET_SYSTEM_TIME_MENU_SHOW, (void *)time);
}

unsigned char SystemPropertyApi::GetSystemTimeMenuShow() const
{
	return SimpleRequest(HSVC_PROPERTY_MSG_GET_SYSTEM_TIME_MENU_SHOW);
}

int SystemPropertyApi::SetAirP2pEn(unsigned char airP2pEn)
{
	return SimpleRequest(HSVC_PROPERTY_MSG_SET_SYSTEM_AIRP2P_EN, (void *)airP2pEn);
}

unsigned char SystemPropertyApi::GetAirP2pEn() const
{
	return SimpleRequest(HSVC_PROPERTY_MSG_GET_SYSTEM_AIRP2P_EN);
}

int SystemPropertyApi::GetSystemProductId(vector<char> &data) const
{
	GetPorpertyResult result(data);
	Handler handler = [](const Request *request, const Response *response) {
		char *data = (char *)response->data;
		size_t len = response->len;
		auto r = static_cast<GetPorpertyResult *>((void *)request->opaque);
		if (data == NULL) {
			printf("[Get SystemProductId failed]\r\n");
			return;
		}
		r->ret = 0;
		r->data.resize(len);
		memcpy(r->data.data(), data, len);
	};
	return SimpleRequest(HSVC_PROPERTY_MSG_GET_SYSTEM_PRODUCT_ID, handler, result);
}

int SystemPropertyApi::GetSystemFirmwareVersion() const
{
	return SimpleRequest(HSVC_PROPERTY_MSG_GET_SYSTEM_FIRMWARE_VER);
}

/* Implementation of the CastPropertyApi class */
CastPropertyApi::CastPropertyApi()
{

}

int CastPropertyApi::SetAircastMode(HsvcPropertyCastAircastMode mode)
{
	return SimpleRequest(HSVC_PROPERTY_MSG_SET_CAST_AIRCAST_MODE, (void *)mode);
}

int CastPropertyApi::GetAircastMode() const
{
	return SimpleRequest(HSVC_PROPERTY_MSG_GET_CAST_AIRCAST_MODE);
}

int CastPropertyApi::SetMirrorMode(HsvcPropertyCastMirrorMode mode)
{
	return SimpleRequest(HSVC_PROPERTY_MSG_SET_CAST_MIRROR_MODE, (void *)mode);
}

int CastPropertyApi::GetMirrorMode() const
{
	return SimpleRequest(HSVC_PROPERTY_MSG_GET_CAST_MIRROR_MODE);
}

int CastPropertyApi::SetBrowserLang(HsvcPropertyCastBrowserLang lang)
{
	return SimpleRequest(HSVC_PROPERTY_MSG_SET_CAST_BROWSER_LANGUAGE, (void *)lang);
}

int CastPropertyApi::GetBrowserLang() const
{
	return SimpleRequest(HSVC_PROPERTY_MSG_GET_CAST_BROWSER_LANGUAGE);
}

int CastPropertyApi::SetMirrorRotate(HsvcPropertyCastMirrorRotate rotate)
{
	return SimpleRequest(HSVC_PROPERTY_MSG_SET_CAST_MIRROR_ROTATE, (void *)rotate);
}

int CastPropertyApi::GetMirrorRotate() const
{
	return SimpleRequest(HSVC_PROPERTY_MSG_GET_CAST_MIRROR_ROTATE);
}

int CastPropertyApi::SetMirrorAutoRotate(int autoRotate)
{
	return SimpleRequest(HSVC_PROPERTY_MSG_SET_CAST_MIRROR_AUTO_ROTATE, (void *)autoRotate);
}

int CastPropertyApi::GetMirrorAutoRotate() const
{
	return SimpleRequest(HSVC_PROPERTY_MSG_GET_CAST_MIRROR_AUTO_ROTATE);
}

int CastPropertyApi::SetMirrorFullScreen(int mirrorFullScreen)
{
	return SimpleRequest(HSVC_PROPERTY_MSG_SET_CAST_MIRROR_FULL_SCREEN, (void *)mirrorFullScreen);
}

int CastPropertyApi::GetMirrorFullScreen() const
{
	return SimpleRequest(HSVC_PROPERTY_MSG_GET_CAST_MIRROR_FULL_SCREEN);
}

int CastPropertyApi::SetAirP2pChannel(int airP2pChannel)
{
	return SimpleRequest(HSVC_PROPERTY_MSG_SET_AIRP2P_CHANNEL, (void *)airP2pChannel);
}

int CastPropertyApi::GetAirP2pChannel() const
{
	return SimpleRequest(HSVC_PROPERTY_MSG_GET_AIRP2P_CHANNEL);
}

int CastPropertyApi::GetAirp2pPin(vector<char> &data) const
{
	GetPorpertyResult result(data);
	Handler handler = [](const Request *request, const Response *response) {
		char *data = (char *)response->data;
		size_t len = 5;
		auto r = static_cast<GetPorpertyResult *>((void *)request->opaque);
		if (data == NULL) {
			printf("[Get SystemProductId failed]\r\n");
			return;
		}
		r->ret = 0;
		r->data.resize(len);
		memcpy(r->data.data(), data, len);
	};
	return SimpleRequest(HSVC_PROPERTY_MSG_GET_AIRP2P_PIN, handler, result);
}

/* Implementation of the NetPropertyApi class */
NetPropertyApi::NetPropertyApi()
{

}

int NetPropertyApi::SetWifiParam(const HsvcPropertyWifiParam &param)
{
	HsvcPropertyWifiParam *reqData = (HsvcPropertyWifiParam *)::malloc(sizeof(HsvcPropertyWifiParam));
	*reqData = param;
	return SimpleRequest(HSVC_PROPERTY_MSG_SET_WIFI_PARAM, (void *)reqData, sizeof(HsvcPropertyWifiParam));
}

int NetPropertyApi::GetWifiParam(HsvcPropertyWifiParam &param) const
{
	return SimpleRequest(HSVC_PROPERTY_MSG_GET_WIFI_PARAM, (void *)&param, sizeof(param));
}

int NetPropertyApi::SetWifiOnOff(unsigned char onOff)
{
	return SimpleRequest(HSVC_PROPERTY_MSG_SET_WIFI_ONOFF, (void *)&onOff);
}

unsigned char NetPropertyApi::GetWifiOnOff() const
{
	return SimpleRequest(HSVC_PROPERTY_MSG_GET_WIFI_ONOFF);
}

/* Implementation of the BtPropertyApi class */
struct GetBtParamResult : public CallbackResult
{
	vector<HsvcBtDeviceItem> &deviceList;
	GetBtParamResult(vector<HsvcBtDeviceItem> &deviceList, int ret = -1)
		: deviceList(deviceList)
		, CallbackResult(ret) {}
};

BtPropertyApi::BtPropertyApi()
{

}

int BtPropertyApi::SetBtParam(const HsvcPropertyBtParam &param)
{
	HsvcPropertyBtParam *reqData = (HsvcPropertyBtParam *)::malloc(sizeof(HsvcPropertyBtParam));
	*reqData = param;
	return SimpleRequest(HSVC_PROPERTY_MSG_SET_BT_PARAM, (void *)reqData, sizeof(HsvcPropertyBtParam));
}

int BtPropertyApi::GetBtParam(vector<HsvcBtDeviceItem> &deviceList) const
{
	GetBtParamResult result(deviceList);
	Handler handler = [](const Request *request, const Response *response) {
		HsvcPropertyBtParam *btparam = (HsvcPropertyBtParam *)response->data;
		if (btparam->num == 0) {
			return;
		}
		auto r = static_cast<GetBtParamResult *>((void *)request->opaque);
		r->deviceList.resize(btparam->num);
		for (int i = 0; i < btparam->num; i++) {
			memcpy(r->deviceList.at(i).mac, btparam->info[i].mac,
				   sizeof(btparam->info[i].mac));
			memcpy(r->deviceList.at(i).name, btparam->info[i].name,
				   sizeof(btparam->info[i].name));
		}
		r->ret = 0;
	};
	return SimpleRequest(HSVC_PROPERTY_MSG_GET_BT_PARAM, handler, result);
}

int BtPropertyApi::SetBtOnOff(unsigned char onOff)
{
	return SimpleRequest(HSVC_PROPERTY_MSG_SET_BT_ONOFF, (void *)&onOff);
}

unsigned char BtPropertyApi::GetBtOnOff() const
{
	return SimpleRequest(HSVC_PROPERTY_MSG_GET_BT_ONOFF);
}

int BtPropertyApi::SetBtVideoDelayMs(int delayMs)
{
	SimpleRequest(HSVC_PROPERTY_MSG_SET_BT_VIDEO_DELAY, (void *)delayMs);
}

int BtPropertyApi::GetBtVideoDelayMs() const
{
	return SimpleRequest(HSVC_PROPERTY_MSG_GET_BT_VIDEO_DELAY);
}

AppPropertyApi::AppPropertyApi()
{

}

int AppPropertyApi::SetAppScreenId(int screenId)
{
	return SimpleRequest(HSVC_PROPERTY_MSG_SET_APP_SCREEN_ID, (void *)screenId);
}

int AppPropertyApi::GetAppScreenId() const
{
	return SimpleRequest(HSVC_PROPERTY_MSG_GET_APP_SCREEN_ID);
}

int AppPropertyApi::SetAppHdmiPort(int port)
{
	return SimpleRequest(HSVC_PROPERTY_MSG_SET_APP_HDMI_PORT, (void *)port);
}

int AppPropertyApi::GetAppHdmiPort() const
{
	return SimpleRequest(HSVC_PROPERTY_MSG_GET_APP_HDMI_PORT);
}

CarPropertyApi::CarPropertyApi()
{
	
}

int CarPropertyApi::SetCarCurBgLogoId(int logoId)
{
	return SimpleRequest(HSVC_PROPERTY_MSG_SET_CAR_CUR_BG_LOGO_ID, (void *)logoId);
}

int CarPropertyApi::GetCarCurBgLogoId() const
{
	return SimpleRequest(HSVC_PROPERTY_MSG_GET_CAR_CUR_BG_LOGO_ID);
}

int CarPropertyApi::SetCarReverseCarTrackLineOnOff(unsigned char onoff)
{
	return SimpleRequest(HSVC_PROPERTY_MSG_SET_CAR_REVERSE_CAR_TRACK_LINE_ONOFF, (void *)onoff);
}

unsigned char CarPropertyApi::GetCarReverseCarTrackLineOnOff() const
{
	return SimpleRequest(HSVC_PROPERTY_MSG_GET_CAR_REVERSE_CAR_TRACK_LINE_ONOFF);
}

int CarPropertyApi::SetCarSuspensionOnoff(unsigned char onoff)
{
	return SimpleRequest(HSVC_PROPERTY_MSG_SET_CAR_SUSPENSION_ONOFF, (void *)onoff);
}

unsigned char CarPropertyApi::GetCarSuspensionOnoff() const
{
	return SimpleRequest(HSVC_PROPERTY_MSG_GET_CAR_SUSPENSION_ONOFF);
}

int CarPropertyApi::SetCarDriveMode(unsigned char onoff)
{
	return SimpleRequest(HSVC_PROPERTY_MSG_SET_CAR_DRIVE_MODE, (void *)onoff);
}

unsigned char CarPropertyApi::GetCarDriveMode() const
{
	return SimpleRequest(HSVC_PROPERTY_MSG_GET_CAR_DRIVE_MODE);
}

int CarPropertyApi::SetCarDefaultPhonelinkType(unsigned char cast)
{
	return SimpleRequest(HSVC_PROPERTY_MSG_SET_CAR_DEFAULT_PHONELINK_TYPE, (void*)cast);
}

unsigned char CarPropertyApi::GetCarDefaultPhonelinkType() const
{
	return SimpleRequest(HSVC_PROPERTY_MSG_GET_CAR_DEFAULT_PHONELINK_TYPE);
}

int CarPropertyApi::SetCarDefualtAudioOutput(unsigned char audioOutput)
{
	return SimpleRequest(HSVC_PROPERTY_MSG_SET_CAR_DEFAULT_AUDIO_OUTPUT, (void*)audioOutput);
}

unsigned char CarPropertyApi::GetCarDefaultAudioOutput() const
{
	return SimpleRequest(HSVC_PROPERTY_MSG_GET_CAR_DEFAULT_AUDIO_OUTPUT);
}

int CarPropertyApi::SetCarFmtxFrequency(uint16_t freq)
{
	return SimpleRequest(HSVC_PROPERTY_MSG_SET_CAR_FMTX_FREQUENCY, (void*)freq);
}

uint16_t CarPropertyApi::GetCarFmtxFrequency() const
{
	return SimpleRequest(HSVC_PROPERTY_MSG_GET_CAR_FMTX_FREQUENCY);
}

int CarPropertyApi::SetCarLastSceneId(int screenId)
{
	return SimpleRequest(HSVC_PROPERTY_MSG_SET_CAR_LAST_SCENE, (void*)screenId);
}

int CarPropertyApi::GetCarLastSceneId() const
{
	return SimpleRequest(HSVC_PROPERTY_MSG_GET_CAR_LAST_SCENE);
}

int CarPropertyApi::SetCarReverseFlipMode(unsigned char flipMode)
{
	return SimpleRequest(HSVC_PROPERTY_MSG_SET_CAR_REVERSE_FLIP_MODE, (void*)flipMode);
}

unsigned char CarPropertyApi::GetCarReverseFlipMode() const
{
	return SimpleRequest(HSVC_PROPERTY_MSG_GET_CAR_REVERSE_FLIP_MODE);
}

} // namespace HSVC

#if 1 //property api test

#include <unistd.h>
#include <kernel/lib/console.h>
static void TestSetDisplayMultiConfig(HsvcMultiDisCfg *param)
{
	HSVC::DisplayPropertyApi prop_api;
	HsvcMultiDisCfg disCfg = *param;

	prop_api.SetDisplayMultiConfig(disCfg);
}

static void GetDisplayMultiCallback(const Request *request, const Response *response)
{
	uint16_t msgId = request->msgId;

	if (msgId == HSVC_PROPERTY_MSG_GET_DISPLAY_MULTI_CONFIG) {
		HsvcMultiDisCfg *disCfg = (HsvcMultiDisCfg*)response->data;
		printf("%s(), line:%d. Display mode:%s, Display effect:%s\n", __func__, __LINE__,
			disCfg->disMode == HSVC_MULTIDIS_OFF ? "off" :
			disCfg->disMode == HSVC_MULTIDIS_DUAL_DEC_DUAL_OUTPUT ? "dual dec dual output" :
			disCfg->disMode == HSVC_MULTIDIS_SINGLE_DEC_DUAL_OUTPUT ? "single dec dual output" :
			"dual dec single output",
			disCfg->disRotateEffect == HSVC_DIS_ROTATE_EFFECT_ALL ? "all" :
			disCfg->disRotateEffect == HSVC_DIS_ROTATE_EFFECT_PRIMARY ? "primary" :
			"second"
			);
	}
}

static void TestGetDisplayMultiConfig(void)
{
	HSVC::DisplayPropertyApi prop_api;
	HsvcMultiDisCfg disCfg;

	prop_api.GetDisplayMultiConfig(disCfg);

	printf("%s(), line:%d. Display mode:%s, Display effect:%s\n", __func__, __LINE__,
		disCfg.disMode == HSVC_MULTIDIS_OFF ? "off" :
		disCfg.disMode == HSVC_MULTIDIS_DUAL_DEC_DUAL_OUTPUT ? "dual dec dual output" :
		disCfg.disMode == HSVC_MULTIDIS_SINGLE_DEC_DUAL_OUTPUT ? "single dec dual output" :
		"dual dec single output",
		disCfg.disRotateEffect == HSVC_DIS_ROTATE_EFFECT_ALL ? "all" :
		disCfg.disRotateEffect == HSVC_DIS_ROTATE_EFFECT_PRIMARY ? "primary" :
		"second"
		);

}

static void TestSetDisplayMultiScreen(HsvcMultiDisSrc *param)
{
	HSVC::DisplayPropertyApi prop_api;
	HsvcMultiDisSrc disSrc = *param;

	prop_api.SetDisplayMultiScreen(disSrc);
}

static char *multiSrcMap[] = {
	"",
	"DIS_UI1",
	"DIS_UI2",
	"DIS_HDMI_TX",
	"DIS_HDMI_RX",
	"DIS_CVBS_RX",
	"DIS_MP1",
	"DIS_MP2",
	"DIS_DLNA",
	"DIS_CAST_WIFI",
	"DIS_CAST_USB",
	"DIS_IPTV",
};
#define SRC_MAP_COUNT	(sizeof(multiSrcMap)/sizeof(multiSrcMap[0]))

static int TestSetDisMulti(int argc, char *argv[])
{
	int opt;
	opterr = 0;
	optind = 0;
	HSVC::DisplayPropertyApi prop_api;

	bool cfgSet = false;
	int multiSrc = -1;
	int disType = -1;
	int disLayer = -1;

	HsvcMultiDisCfg disConfig;
	prop_api.GetDisplayMultiConfig(disConfig);

	while ((opt = getopt(argc, &argv[0], "m:e:s:d:l:")) != EOF) {
		switch (opt) {
		case 'm':
			disConfig.disMode = (HsvcMultiDisMode)atoi(optarg);
			cfgSet = true;
			break;
		case 'e':
			disConfig.disRotateEffect = (HsvcRotateEffect)atoi(optarg);
			cfgSet = true;
			break;
		case 's':
			multiSrc = (HsvcPropertyMultiDisSrc)atoi(optarg);
			break;
		case 'd':
			disType = (HsvcDisType)atoi(optarg);
			break;
		case 'l':
			disLayer = (HsvcDisLayer)atoi(optarg);
			break;
		default:
			break;
		}
    }

	if (cfgSet)
		prop_api.SetDisplayMultiConfig(disConfig);

	if (multiSrc >= 0) {
		HsvcMultiDisSrc disSrc;
		prop_api.GetDisplayMultiScreen((HsvcPropertyMultiDisSrc)multiSrc,disSrc);

		disSrc.multiSrc = (HsvcPropertyMultiDisSrc)multiSrc;
		if (disType >= 0)
			disSrc.disType = (HsvcDisType)disType;
		if (disLayer >= 0)
			disSrc.disLayer = (HsvcDisLayer)disLayer;

		TestSetDisplayMultiScreen(&disSrc);
	}

    return 0;
}

static int TestSave(int argc, char *argv[])
{
	printf("%s()\n", __func__);

	HSVC::DisplayPropertyApi prop_api;
	prop_api.SaveAll();

	return 0;
}

static void TestGetDisplayMultiScreen(uint32_t multiSrc)
{
	HSVC::DisplayPropertyApi prop_api;
	HsvcMultiDisSrc disSrc;

	prop_api.GetDisplayMultiScreen((HsvcPropertyMultiDisSrc)multiSrc, disSrc);

	int i = (int)multiSrc;
	printf("%s(), line:%d. Scerrn Src:%s[%d], type:%s, layer:%s\n", __func__, __LINE__,
		multiSrcMap[i], i,
		disSrc.disType == HSVC_DIS_TYPE_HD ? "HD" : "UHD",
		disSrc.disLayer == HSVC_DIS_LAYER_MAIN ? "Main" : "Aux"
		);
}

static int TestGetDisMulti(int argc, char *argv[])
{
	TestGetDisplayMultiConfig();

	if (argc == 2 ) {
		uint32_t multiSrc = atoi(argv[1]);
		TestGetDisplayMultiScreen(multiSrc);
	} else {
		int i;
		for (i = 1; i < SRC_MAP_COUNT; i++) {
			TestGetDisplayMultiScreen(i);
		}
	}

	return 0;
}

CONSOLE_CMD(propertyapi, NULL, NULL, CONSOLE_CMD_MODE_SELF, "property entry")
CONSOLE_CMD(setdismulti, "propertyapi", TestSetDisMulti, CONSOLE_CMD_MODE_SELF,
	"set property multi display\n"
	"\t\tsetdismulti -m 0 -e 0 -s 1 -d 0 -l 0\n"
	"\t\t\t -m: display mode. 0, off; 1, DUAL_DEC_DUAL_OUTPUT; 2, SINGLE_DEC_DUAL_OUTPUT\n"
	"\t\t\t -e: effect mode. 0, effect all display; 1, effect primary; 2, effec second\n"
	"\t\t\t -s: multi source.\n"
	"\t\t\t -d: display seclect. 0, HD; 1, UHD\n"
	"\t\t\t -l: display layer. 0, main layer; 1, aux layer\n"
	)
CONSOLE_CMD(getdismulti, "propertyapi", TestGetDisMulti, CONSOLE_CMD_MODE_SELF,
	"Get property multi display.\n"
	"\t\tgetdismulti <n>\n"
	"\t\t\t getdismulti 5: get source <5> multi display information.\n"
	)

CONSOLE_CMD(save, "propertyapi", TestSave, CONSOLE_CMD_MODE_SELF,
	"Save property.\n"
	)



#endif
