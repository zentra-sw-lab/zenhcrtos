#include "hsvc_api.hpp"
#include "hsvc_sys_prop_mgr.hpp"

namespace HSVC::SYS_PROP_MGR {
/* AudioProp */
AudioProp::AudioProp()
{
	mOutputDevice = mAudioApi.GetAudioOutputDevice();
	mMappedOutputDevice = mAudioApi.GetAudioOutputDevice();
	mDigitalOutputFormat = mAudioApi.GetAudioDigitalOutputFormat();
	mVolume = mAudioApi.GetAudioOutputVolume();
	mMute = 0;  // Default to unmuted
	mOutputDuplicateMode = mAudioApi.GetAudioOutputDuplicateMode();
	mLrBalanceOnOff = mAudioApi.GetAudioOutputLrBalanceOnOff();
	mEqOnOff = mAudioApi.GetAudioOutputEqOnOff();
	mEqMode = mAudioApi.GetAudioOutputEqMode();
	mTwoToneOnOff = mAudioApi.GetAudioOutputTwoToneOnOff();
	mLrBalanceParam = mAudioApi.GetAudioOutputLrBalanceParam();
	mAudioApi.GetAudioOutputEqParam(mEqParam);
	mAudioApi.SetAudioOutputEqDefaultParam(mEqParam);
	mAudioApi.GetAudioOutputTwoToneParam(mTwoToneParam);
}

/* DisplayProp */
DisProp::DisProp()
{
	mContrast = mDisplayApi.GetDisplayContrast();
	mBrightness = mDisplayApi.GetDisplayBrightness();
	mColor = mDisplayApi.GetDisplayColor();
	mSharpness = mDisplayApi.GetDisplaySharpness();
	mHue = mDisplayApi.GetDisplayHue();
	mFlipMode = mSystemApi.GetSystemFlipMode();
	mUiLayout = mSystemApi.GetSystemUiLayout();
	mPwmBlight = mSystemApi.GetLcdPwmBlight();
	mVcom = mSystemApi.GetLcdVcom();
}

/* StateMgr */
StateMgr::StateMgr()
{
	if (!mAudioProp)
		mAudioProp = new AudioProp();
	if (!mDisProp)
		mDisProp = new DisProp();
}

StateMgr::~StateMgr()
{
	if (mAudioProp)
		delete mAudioProp;
	if (mDisProp)
		delete mDisProp;
}

void StateMgr::ReloadFromProperty()
{
	if (mAudioProp) {
		delete mAudioProp;
		mAudioProp = nullptr;
	}
	if (mDisProp) {
		delete mDisProp;
		mDisProp = nullptr;
	}
	mAudioProp = new AudioProp();
	mDisProp = new DisProp();
}
}

#if 1
#include <kernel/lib/console.h>
#include "hsvc_sys_prop_mgr_var_interface.h"

using SysSt = HSVC::SYS_PROP_MGR::StateMgr;

int TestSetVolume(int argc, char **argv)
{
	if (argc < 2) {
		printf("Usage: %s <volume>\n", argv[0]);
	}
	set_var_idv_sys_prop_volume(atoi(argv[1]));
	return 0;
}

int TestSetContrast(int argc, char **argv)
{
	if (argc < 2) {
		printf("Usage: %s <contrast>\n", argv[0]);
	}
	set_var_idv_sys_prop_display_contrast(atoi(argv[1]));
	return 0;
}

int TestSetBrightness(int argc, char **argv)
{
	if (argc < 2) {
		printf("Usage: %s <brightness>\n", argv[0]);
	}
	set_var_idv_sys_prop_display_brightness(atoi(argv[1]));
	return 0;
}

int TestSetColor(int argc, char **argv)
{
	if (argc < 2) {
		printf("Usage: %s <color>\n", argv[0]);
	}
	set_var_idv_sys_prop_display_color(atoi(argv[1]));
	return 0;
}

int TestSetSharpness(int argc, char **argv)
{
	if (argc < 2) {
		printf("Usage: %s <sharpness>\n", argv[0]);
	}
	set_var_idv_sys_prop_display_sharpness(atoi(argv[1]));
	return 0;
}

int TestSetHue(int argc, char **argv)
{
	if (argc < 2) {
		printf("Usage: %s <hue>\n", argv[0]);
	}
	set_var_idv_sys_prop_display_hue(atoi(argv[1]));
	return 0;
}

int TestGetContrast(int argc, char **argv)
{
	int32_t value = get_var_idv_sys_prop_display_contrast();
	printf("Current contrast: %d\n", value);
	return 0;
}

int TestGetBrightness(int argc, char **argv)
{
	int32_t value = get_var_idv_sys_prop_display_brightness();
	printf("Current brightness: %d\n", value);
	return 0;
}

int TestGetColor(int argc, char **argv)
{
	int32_t value = get_var_idv_sys_prop_display_color();
	printf("Current color: %d\n", value);
	return 0;
}

int TestGetSharpness(int argc, char **argv)
{
	int32_t value = get_var_idv_sys_prop_display_sharpness();
	printf("Current sharpness: %d\n", value);
	return 0;
}

int TestGetHue(int argc, char **argv)
{
	int32_t value = get_var_idv_sys_prop_display_hue();
	printf("Current hue: %d\n", value);
	return 0;
}

int TestSetPwmBlight(int argc, char **argv)
{
	if (argc < 2) {
		printf("Usage: %s <pwm_blight>\n", argv[0]);
	}
	set_var_idv_sys_prop_lcd_pwm_blight(atoi(argv[1]));
	return 0;
}

int TestGetPwmBlight(int argc, char **argv)
{
	int32_t value = get_var_idv_sys_prop_lcd_pwm_blight();
	printf("Current pwm blight: %d\n", value);
	return 0;
}

CONSOLE_CMD(hsvcsyspropmgr, NULL, NULL, CONSOLE_CMD_MODE_SELF, "hsvc scene system property manager entry")
CONSOLE_CMD(setvolume, "hsvcsyspropmgr", TestSetVolume, CONSOLE_CMD_MODE_SELF, "set volume")
CONSOLE_CMD(setcontrast, "hsvcsyspropmgr", TestSetContrast, CONSOLE_CMD_MODE_SELF, "set contrast")
CONSOLE_CMD(setbrightness, "hsvcsyspropmgr", TestSetBrightness, CONSOLE_CMD_MODE_SELF, "set brightness")
CONSOLE_CMD(setcolor, "hsvcsyspropmgr", TestSetColor, CONSOLE_CMD_MODE_SELF, "set color")
CONSOLE_CMD(setsharpness, "hsvcsyspropmgr", TestSetSharpness, CONSOLE_CMD_MODE_SELF, "set sharpness")
CONSOLE_CMD(sethue, "hsvcsyspropmgr", TestSetHue, CONSOLE_CMD_MODE_SELF, "set hue")
CONSOLE_CMD(getcontrast, "hsvcsyspropmgr", TestGetContrast, CONSOLE_CMD_MODE_SELF, "get contrast")
CONSOLE_CMD(getbrightness, "hsvcsyspropmgr", TestGetBrightness, CONSOLE_CMD_MODE_SELF, "get brightness")
CONSOLE_CMD(getcolor, "hsvcsyspropmgr", TestGetColor, CONSOLE_CMD_MODE_SELF, "get color")
CONSOLE_CMD(getsharpness, "hsvcsyspropmgr", TestGetSharpness, CONSOLE_CMD_MODE_SELF, "get sharpness")
CONSOLE_CMD(gethue, "hsvcsyspropmgr", TestGetHue, CONSOLE_CMD_MODE_SELF, "get hue")
CONSOLE_CMD(setpwmblight, "hsvcsyspropmgr", TestSetPwmBlight, CONSOLE_CMD_MODE_SELF, "set lcd pwm blight")
CONSOLE_CMD(getpwmblight, "hsvcsyspropmgr", TestGetPwmBlight, CONSOLE_CMD_MODE_SELF, "get lcd pwm blight")

#endif
