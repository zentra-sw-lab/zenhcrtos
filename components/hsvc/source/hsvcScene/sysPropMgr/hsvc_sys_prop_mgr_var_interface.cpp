#include "hsvc_sys_prop_mgr.hpp"
#include <hsvc_bt.h>
#include <errno.h>
#include <string.h>
#include <hsvc_bt_key_adc_backlight.h>

using SysSt = HSVC::SYS_PROP_MGR::StateMgr;
using HSVC::SYS_PROP_MGR::AudioProp;

#ifdef __cplusplus
extern "C" {
#endif

__attribute__((weak)) int hsvc_app_volume_get(int32_t *value)
{
	(void)value;
	return -ENOTSUP;
}
__attribute__((weak)) int hsvc_app_volume_set(int32_t value)
{
	(void)value;
	return -ENOTSUP;
}
/**
 * @interface get_var
 * @var idv_sys_prop_output_device
 * @discription 获取音频输出设备
 */
int32_t get_var_idv_sys_prop_output_device()
{
	if (SysSt::Instance().GetAudioProp()) {
		return SysSt::Instance().GetAudioProp()->mOutputDevice;
	}
	return 0;
}

static void SetFmVol(int vol)
{
	HSVC::FmApi fm;
	fm.SetVol(vol);
}

static void SetBluetoothVol(int vol)
{
	HSVC::BtApi bt;
	bt.SetVolume(vol);
}

/**
 * @interface get_var
 * @var idv_sys_prop_mute
 * @discription 设置音频静音状态
 */
void set_var_idv_sys_prop_mute(int32_t value)
{
	uint8_t currentVol = 0;
	if (SysSt::Instance().GetAudioProp()) {
		SysSt::Instance().GetAudioProp()->mMute = (unsigned char)value;
	}

	if (value) {
		SetFmVol(4);
		SetBluetoothVol(0);
		SysSt::Instance().GetAudioProp()->mAudioApi.SetAudioOutputVolume(0);
	} else {

		if (SysSt::Instance().GetAudioProp()) {
			currentVol = SysSt::Instance().GetAudioProp()->mVolume;
		}
		SetFmVol(currentVol);
		SetBluetoothVol(currentVol);
		SysSt::Instance().GetAudioProp()->mAudioApi.SetAudioOutputVolume(currentVol);
	}
}

/**
 * @interface get_var
 * @var idv_sys_prop_mapped_output_device
 * @discription 获取映射音频输出设备
 */
int32_t get_var_idv_sys_prop_mapped_output_device()
{
	if (SysSt::Instance().GetAudioProp()) {
		return SysSt::Instance().GetAudioProp()->mMappedOutputDevice;
	}
	return 0;
}

/**
 * @interface set_var
 * @var idv_sys_prop_mapped_output_device
 * @discription 设置映射音频输出设备
 */
void set_var_idv_sys_prop_mapped_output_device(int32_t value)
{
	if (SysSt::Instance().GetAudioProp()) {
		SysSt::Instance().GetAudioProp()->mMappedOutputDevice = (unsigned char)value;
	}
}

/**
 * @interface get_var
 * @var idv_sys_prop_digital_output_format
 * @discription 获取数字音频输出格式
 */
int32_t get_var_idv_sys_prop_digital_output_format()
{
	if (SysSt::Instance().GetAudioProp()) {
		return SysSt::Instance().GetAudioProp()->mDigitalOutputFormat;
	}
	return 0;
}

/**
 * @interface set_var
 * @var idv_sys_prop_digital_output_format
 * @discription 设置数字音频输出格式
 */
void set_var_idv_sys_prop_digital_output_format(int32_t value)
{
	if (SysSt::Instance().GetAudioProp()) {
		SysSt::Instance().GetAudioProp()->mDigitalOutputFormat = (unsigned char)value;
		SysSt::Instance().GetAudioProp()->mAudioApi.SetAudioDigitalOutputFormat((unsigned char)value);
	}
}

/**
 * @interface get_var
 * @var idv_sys_prop_volume
 * @discription 获取音量
 */
int32_t get_var_idv_sys_prop_volume()
{
	int32_t appVolume;
	if (hsvc_app_volume_get(&appVolume) == 0)
		return appVolume;
	if (SysSt::Instance().GetAudioProp()) {
		return SysSt::Instance().GetAudioProp()->mVolume;
	}
	return 0;
}

/**
 * @interface set_var
 * @var idv_sys_prop_volume
 * @discription 设置音量
 */
void set_var_idv_sys_prop_volume(int32_t value)
{
	if (value < 0) {
		value = 0;
	}
	if (value > 100) {
		value = 100;
	}
	if (hsvc_app_volume_set(value) == 0)
		return;
	if (SysSt::Instance().GetAudioProp()) {
		SysSt::Instance().GetAudioProp()->mVolume = (unsigned char)value;
		// SysSt::Instance().GetAudioProp()->mAudioApi.SetAudioOutputVolume((unsigned char)value);
		SysSt::Instance().GetAudioProp()->mMute = value == 0;
	}
}

/**
 * @interface get_var
 * @var idv_sys_prop_mute
 * @discription 获取静音状态
 */
int32_t get_var_idv_sys_prop_mute()
{
	if (SysSt::Instance().GetAudioProp()) {
		return SysSt::Instance().GetAudioProp()->mMute;
	}
	return 0;
}

/**
 * @interface get_var
 * @var idv_sys_prop_output_duplicate_mode
 * @discription 获取音频输出重复模式
 */
int32_t get_var_idv_sys_prop_output_duplicate_mode()
{
	if (SysSt::Instance().GetAudioProp()) {
		return SysSt::Instance().GetAudioProp()->mOutputDuplicateMode;
	}
	return 0;
}

/**
 * @interface set_var
 * @var idv_sys_prop_output_duplicate_mode
 * @discription 设置音频输出重复模式
 */
void set_var_idv_sys_prop_output_duplicate_mode(int32_t value)
{
	if (SysSt::Instance().GetAudioProp()) {
		SysSt::Instance().GetAudioProp()->mOutputDuplicateMode = (unsigned char)value;
		SysSt::Instance().GetAudioProp()->mAudioApi.SetAudioOutputDuplicateMode((unsigned char)value);
	}
}

/**
 * @interface get_var
 * @var idv_sys_prop_lr_balance_onoff
 * @discription 获取左右平衡开关状态
 */
int32_t get_var_idv_sys_prop_lr_balance_onoff()
{
	if (SysSt::Instance().GetAudioProp()) {
		return SysSt::Instance().GetAudioProp()->mLrBalanceOnOff;
	}
	return 0;
}

/**
 * @interface set_var
 * @var idv_sys_prop_lr_balance_onoff
 * @discription 设置左右平衡开关状态
 */
void set_var_idv_sys_prop_lr_balance_onoff(int32_t value)
{
	if (SysSt::Instance().GetAudioProp()) {
		SysSt::Instance().GetAudioProp()->mLrBalanceOnOff = (unsigned char)value;
		SysSt::Instance().GetAudioProp()->mAudioApi.SetAudioOutputLrBalanceOnOff((unsigned char)value);
	}
}

/**
 * @interface get_var
 * @var idv_sys_prop_eq_onoff
 * @discription 获取均衡器开关状态
 */
int32_t get_var_idv_sys_prop_eq_onoff()
{
	if (SysSt::Instance().GetAudioProp()) {
		return SysSt::Instance().GetAudioProp()->mEqOnOff;
	}
	return 0;
}

/**
 * @interface set_var
 * @var idv_sys_prop_eq_onoff
 * @discription 设置均衡器开关状态
 */
void set_var_idv_sys_prop_eq_onoff(int32_t value)
{
	if (SysSt::Instance().GetAudioProp()) {
		SysSt::Instance().GetAudioProp()->mEqOnOff = (unsigned char)value;
		SysSt::Instance().GetAudioProp()->mAudioApi.SetAudioOutputEqOnOff((unsigned char)value);
	}
}

/**
 * @interface get_var
 * @var idv_sys_prop_eq_mode
 * @discription 获取均衡器模式
 */
int32_t get_var_idv_sys_prop_eq_mode()
{
	if (SysSt::Instance().GetAudioProp()) {
		return SysSt::Instance().GetAudioProp()->mEqMode;
	}
	return 0;
}

/**
 * @interface set_var
 * @var idv_sys_prop_eq_mode
 * @discription 设置均衡器模式
 */
void set_var_idv_sys_prop_eq_mode(int32_t value)
{
	if (SysSt::Instance().GetAudioProp()) {
		SysSt::Instance().GetAudioProp()->mEqMode = (unsigned char)value;
		SysSt::Instance().GetAudioProp()->mAudioApi.SetAudioOutputEqMode((unsigned char)value);
	}
}

/**
 * @interface get_var
 * @var idv_sys_prop_two_tone_onoff
 * @discription 获取双音调节开关状态
 */
int32_t get_var_idv_sys_prop_two_tone_onoff()
{
	if (SysSt::Instance().GetAudioProp()) {
		return SysSt::Instance().GetAudioProp()->mTwoToneOnOff;
	}
	return 0;
}

/**
 * @interface set_var
 * @var idv_sys_prop_two_tone_onoff
 * @discription 设置双音调节开关状态
 */
void set_var_idv_sys_prop_two_tone_onoff(int32_t value)
{
	if (SysSt::Instance().GetAudioProp()) {
		SysSt::Instance().GetAudioProp()->mTwoToneOnOff = (unsigned char)value;
		SysSt::Instance().GetAudioProp()->mAudioApi.SetAudioOutputTwoToneOnOff((unsigned char)value);
	}
}

/**
 * @interface get_var
 * @var idv_sys_prop_lr_balance_param
 * @discription 获取左右平衡参数
 */
int32_t get_var_idv_sys_prop_lr_balance_param()
{
	if (SysSt::Instance().GetAudioProp()) {
		return SysSt::Instance().GetAudioProp()->mLrBalanceParam;
	}
	return 0;
}

/**
 * @interface set_var
 * @var idv_sys_prop_lr_balance_param
 * @discription 设置左右平衡参数
 */
void set_var_idv_sys_prop_lr_balance_param(int32_t value)
{
	if (SysSt::Instance().GetAudioProp()) {
		SysSt::Instance().GetAudioProp()->mLrBalanceParam = (char)value;
		SysSt::Instance().GetAudioProp()->mAudioApi.SetAudioOutputLrBalanceParam(value);
	}
}

static inline int32_t get_eq_gain(int idx)
{
	if (SysSt::Instance().GetAudioProp()) {
		AudioProp *audio = SysSt::Instance().GetAudioProp();
		return -(int32_t)audio->mEqParam.bandInfo[audio->mEqMode][idx].gain;
	}
	return 0;
}

static inline void set_eq_gain(int idx, int32_t value)
{
	if (SysSt::Instance().GetAudioProp()) {
		AudioProp *audio = SysSt::Instance().GetAudioProp();
		audio->mEqParam.bandInfo[audio->mEqMode][idx].gain = -(int32_t)value;
		if (!audio->mEqOnOff) {
			audio->mEqOnOff = 1;
			audio->mAudioApi.SetAudioOutputEqOnOff(1);
		}
		HsvcPropertyEqParam eqParam;
		SysSt::Instance().GetAudioProp()->mAudioApi.SetAudioOutputEqParam(audio->mEqParam);
	}
}

/**
 * @interface get_var
 * @var idv_sys_prop_eq_gain_32hz
 * @discription 获取eq32hz的增益
 */
int32_t get_var_idv_sys_prop_eq_gain_32hz()
{
	return get_eq_gain(0);
}

/**
 * @interface set_var
 * @var idv_sys_prop_eq_gain_32hz
 * @discription 设置eq32hz的增益
 */
void set_var_idv_sys_prop_eq_gain_32hz(int32_t value)
{
	set_eq_gain(0, value);
}

/**
 * @interface get_var
 * @var idv_sys_prop_eq_gain_64hz
 * @discription 获取eq64hz的增益
 */
int32_t get_var_idv_sys_prop_eq_gain_64hz()
{
	return get_eq_gain(1);
}

/**
 * @interface set_var
 * @var idv_sys_prop_eq_gain_64hz
 * @discription 设置eq64hz的增益
 */
void set_var_idv_sys_prop_eq_gain_64hz(int32_t value)
{
	set_eq_gain(1, value);
}

/**
 * @interface get_var
 * @var idv_sys_prop_eq_gain_125hz
 * @discription 获取eq125hz的增益
 */
int32_t get_var_idv_sys_prop_eq_gain_125hz()
{
	return get_eq_gain(2);
}

/**
 * @interface set_var
 * @var idv_sys_prop_eq_gain_125hz
 * @discription 设置eq125hz的增益
 */
void set_var_idv_sys_prop_eq_gain_125hz(int32_t value)
{
	set_eq_gain(2, value);
}

/**
 * @interface get_var
 * @var idv_sys_prop_eq_gain_250hz
 * @discription 获取eq250hz的增益
 */
int32_t get_var_idv_sys_prop_eq_gain_250hz()
{
	return get_eq_gain(3);
}

/**
 * @interface set_var
 * @var idv_sys_prop_eq_gain_250hz
 * @discription 设置eq250hz的增益
 */
void set_var_idv_sys_prop_eq_gain_250hz(int32_t value)
{
	set_eq_gain(3, value);
}

/**
 * @interface get_var
 * @var idv_sys_prop_eq_gain_500hz
 * @discription 获取eq500hz的增益
 */
int32_t get_var_idv_sys_prop_eq_gain_500hz()
{
	return get_eq_gain(4);
}

/**
 * @interface set_var
 * @var idv_sys_prop_eq_gain_500hz
 * @discription 设置eq500hz的增益
 */
void set_var_idv_sys_prop_eq_gain_500hz(int32_t value)
{
	set_eq_gain(4, value);
}

/**
 * @interface get_var
 * @var idv_sys_prop_eq_gain_1khz
 * @discription 获取eq1khz的增益
 */
int32_t get_var_idv_sys_prop_eq_gain_1khz()
{
	return get_eq_gain(5);
}

/**
 * @interface set_var
 * @var idv_sys_prop_eq_gain_1khz
 * @discription 设置eq1khz的增益
 */
void set_var_idv_sys_prop_eq_gain_1khz(int32_t value)
{
	set_eq_gain(5, value);
}

/**
 * @interface get_var
 * @var idv_sys_prop_eq_gain_2khz
 * @discription 获取eq2khz的增益
 */
int32_t get_var_idv_sys_prop_eq_gain_2khz()
{
	return get_eq_gain(6);
}

/**
 * @interface set_var
 * @var idv_sys_prop_eq_gain_2khz
 * @discription 设置eq2khz的增益
 */
void set_var_idv_sys_prop_eq_gain_2khz(int32_t value)
{
	set_eq_gain(6, value);
}

/**
 * @interface get_var
 * @var idv_sys_prop_eq_gain_4khz
 * @discription 获取eq4khz的增益
 */
int32_t get_var_idv_sys_prop_eq_gain_4khz()
{
	return get_eq_gain(7);
}

/**
 * @interface set_var
 * @var idv_sys_prop_eq_gain_4khz
 * @discription 设置eq4khz的增益
 */
void set_var_idv_sys_prop_eq_gain_4khz(int32_t value)
{
	set_eq_gain(7, value);
}

/**
 * @interface get_var
 * @var idv_sys_prop_eq_gain_8khz
 * @discription 获取eq8khz的增益
 */
int32_t get_var_idv_sys_prop_eq_gain_8khz()
{
	return get_eq_gain(8);
}

/**
 * @interface set_var
 * @var idv_sys_prop_eq_gain_8khz
 * @discription 设置eq8khz的增益
 */
void set_var_idv_sys_prop_eq_gain_8khz(int32_t value)
{
	set_eq_gain(8, value);
}

/**
 * @interface get_var
 * @var idv_sys_prop_eq_gain_16khz
 * @discription 获取eq16khz的增益
 */
int32_t get_var_idv_sys_prop_eq_gain_16khz()
{
	return get_eq_gain(9);
}

/**
 * @interface set_var
 * @var idv_sys_prop_eq_gain_16khz
 * @discription 设置eq16khz的增益
 */
void set_var_idv_sys_prop_eq_gain_16khz(int32_t value)
{
	set_eq_gain(9, value);
}

/**
 * @interface get_var
 * @var idv_sys_prop_display_contrast
 * @discription 获取显示对比度
 */
int32_t get_var_idv_sys_prop_display_contrast()
{
	if (SysSt::Instance().GetDisProp()) {
		return SysSt::Instance().GetDisProp()->mContrast;
	}
	return 0;
}

/**
 * @interface set_var
 * @var idv_sys_prop_display_contrast
 * @discription 设置显示对比度
 */
void set_var_idv_sys_prop_display_contrast(int32_t value)
{
	if (SysSt::Instance().GetDisProp()) {
		SysSt::Instance().GetDisProp()->mContrast = (unsigned char)value;
		SysSt::Instance().GetDisProp()->mDisplayApi.SetDisplayContrast((unsigned char)value);
	}
}

/**
 * @interface get_var
 * @var idv_sys_prop_display_brightness
 * @discription 获取显示亮度
 */
int32_t get_var_idv_sys_prop_display_brightness()
{
	if (SysSt::Instance().GetDisProp()) {
		return SysSt::Instance().GetDisProp()->mBrightness;
	}
	return 0;
}

/**
 * @interface set_var
 * @var idv_sys_prop_display_brightness
 * @discription 设置显示亮度
 */
void set_var_idv_sys_prop_display_brightness(int32_t value)
{
	if (SysSt::Instance().GetDisProp()) {
		SysSt::Instance().GetDisProp()->mBrightness = (unsigned char)value;
		SysSt::Instance().GetDisProp()->mDisplayApi.SetDisplayBrightness((unsigned char)value);
	}
}

/**
 * @interface get_var
 * @var idv_sys_prop_display_color
 * @discription 获取显示颜色
 */
int32_t get_var_idv_sys_prop_display_color()
{
	if (SysSt::Instance().GetDisProp()) {
		return SysSt::Instance().GetDisProp()->mColor;
	}
	return 0;
}

/**
 * @interface set_var
 * @var idv_sys_prop_display_color
 * @discription 设置显示颜色
 */
void set_var_idv_sys_prop_display_color(int32_t value)
{
	if (SysSt::Instance().GetDisProp()) {
		SysSt::Instance().GetDisProp()->mColor = (unsigned char)value;
		SysSt::Instance().GetDisProp()->mDisplayApi.SetDisplayColor((unsigned char)value);
	}
}

/**
 * @interface get_var
 * @var idv_sys_prop_display_sharpness
 * @discription 获取显示锐度
 */
int32_t get_var_idv_sys_prop_display_sharpness()
{
	if (SysSt::Instance().GetDisProp()) {
		return SysSt::Instance().GetDisProp()->mSharpness;
	}
	return 0;
}

/**
 * @interface set_var
 * @var idv_sys_prop_display_sharpness
 * @discription 设置显示锐度
 */
void set_var_idv_sys_prop_display_sharpness(int32_t value)
{
	if (SysSt::Instance().GetDisProp()) {
		SysSt::Instance().GetDisProp()->mSharpness = (unsigned char)value;
		SysSt::Instance().GetDisProp()->mDisplayApi.SetDisplaySharpness((unsigned char)value);
	}
}

/**
 * @interface get_var
 * @var idv_sys_prop_display_hue
 * @discription 获取显示色调
 */
int32_t get_var_idv_sys_prop_display_hue()
{
	if (SysSt::Instance().GetDisProp()) {
		return SysSt::Instance().GetDisProp()->mHue;
	}
	return 0;
}

/**
 * @interface set_var
 * @var idv_sys_prop_display_hue
 * @discription 设置显示色调
 */
void set_var_idv_sys_prop_display_hue(int32_t value)
{
	if (SysSt::Instance().GetDisProp()) {
		SysSt::Instance().GetDisProp()->mHue = (unsigned char)value;
		SysSt::Instance().GetDisProp()->mDisplayApi.SetDisplayHue((unsigned char)value);
	}
}

/**
 * @interface get_var
 * @var idv_sys_prop_flip_mode
 * @discription 获取投影翻转模式
 */
int32_t get_var_idv_sys_prop_flip_mode()
{
	if (SysSt::Instance().GetDisProp()) {
		return SysSt::Instance().GetDisProp()->mFlipMode;
	}
	return 0;
}

/**
 * @interface set_var
 * @var idv_sys_prop_flip_mode
 * @discription 设置投影翻转模式
 */
void set_var_idv_sys_prop_flip_mode(int32_t value)
{
	if (SysSt::Instance().GetDisProp()) {
		SysSt::Instance().GetDisProp()->mFlipMode = (unsigned char)value;
		SysSt::Instance().GetDisProp()->mSystemApi.SetSystemFlipMode((unsigned char)value);
	}
}

/**
 * @interface get_var
 * @var idv_sys_prop_ui_layout
 * @discription 获取UI布局模式(0=横屏, 1=竖屏)
 */
int32_t get_var_idv_sys_prop_ui_layout()
{
	if (SysSt::Instance().GetDisProp()) {
		return SysSt::Instance().GetDisProp()->mUiLayout;
	}
	return 0;
}

/**
 * @interface set_var
 * @var idv_sys_prop_ui_layout
 * @discription 设置UI布局模式(0=横屏, 1=竖屏)
 */
void set_var_idv_sys_prop_ui_layout(int32_t value)
{
	if (SysSt::Instance().GetDisProp()) {
		SysSt::Instance().GetDisProp()->mUiLayout = (unsigned char)value;
		SysSt::Instance().GetDisProp()->mSystemApi.SetSystemUiLayout((unsigned char)value);
	}
}

int32_t get_var_idv_sys_lcd_vcom()
{
	return SysSt::Instance().GetDisProp()->mVcom;
}

void set_var_idv_sys_lcd_vcom(int32_t value)
{
	auto *dp = SysSt::Instance().GetDisProp();

	if (!dp)
		return;
	dp->mVcom = (unsigned int)value;

	(void)dp->mSystemApi.SetLcdVcom((unsigned int)value);

	dp->mSystemApi.SaveAll();
}
/**
 * @interface get_var
 * @var idv_sys_prop_lcd_pwm_blight
 * @discription 获取LCD背光PWM值
 */
int32_t get_var_idv_sys_prop_lcd_pwm_blight()
{
	if (SysSt::Instance().GetDisProp()) {
		return SysSt::Instance().GetDisProp()->mPwmBlight;
	}
	return 0;
}

/**
 * @interface set_var
 * @var idv_sys_prop_lcd_pwm_blight
 * @discription 设置LCD背光PWM值
 */
void set_var_idv_sys_prop_lcd_pwm_blight(int32_t value)
{
	auto *dp = SysSt::Instance().GetDisProp();

	if (!dp)
		return;
	dp->mPwmBlight = (unsigned char)value;
	if (hsvc_bt_key_adc_backlight_apply_duty((int)value) == -ENOTSUP)
		(void)dp->mSystemApi.SetLcdPwmBlight((unsigned char)value);
	dp->mSystemApi.SaveAll();
}

void hsvc_sys_prop_mgr_reload_from_property(void)
{
	SysSt::Instance().ReloadFromProperty();
}
#ifdef __cplusplus
}
#endif
