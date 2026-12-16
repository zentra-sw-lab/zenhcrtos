#include "hsvc_car_prop_mgr.hpp"

using CarSt = HSVC::CAR_PROP_MGR::CarPropMgr;

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @interface get_var
 * @var idv_car_prop_cur_bg_logo_id
 * @discription 获取车机背景图片id
 */
int32_t get_var_idv_car_prop_cur_bg_logo_id()
{
	return CarSt::Instance().mLogoId;
}

/**
 * @interface set_var
 * @var idv_car_prop_cur_bg_logo_id
 * @discription 设置车机背景图片id
 */
void set_var_idv_car_prop_cur_bg_logo_id(int32_t value)
{
	CarSt::Instance().mLogoId = (int)value;
	CarSt::Instance().mCarApi.SetCarCurBgLogoId((int)value);
}

/**
 * @interface get_var
 * @var idv_car_prop_reverse_car_track_line_onoff
 * @discription 获取倒车轨迹线onoff
 */
int32_t get_var_idv_car_prop_reverse_car_track_line_onoff()
{
	return CarSt::Instance().mreverseCarTrackLineOnOff;
}

/**
 * @interface set_var
 * @var idv_car_prop_reverse_car_track_line_onoff
 * @discription 设置倒车轨迹线onoff
 */
void set_var_idv_car_prop_reverse_car_track_line_onoff(int32_t value)
{
	CarSt::Instance().mreverseCarTrackLineOnOff = (unsigned char)value;
	CarSt::Instance().mCarApi.SetCarReverseCarTrackLineOnOff((unsigned char)value);
}

/**
 * @interface get_var
 * @var idv_car_prop_msuspension_onoff
 * @discription 获取悬浮球onoff
 */
int32_t get_var_idv_car_prop_msuspension_onoff()
{
	return CarSt::Instance().msuspensionOnoff;
}

/**
 * @interface set_var
 * @var idv_car_prop_msuspension_onoff
 * @discription 设置悬浮球onoff
 */
void set_var_idv_car_prop_msuspension_onoff(int32_t value)
{
	CarSt::Instance().msuspensionOnoff = (unsigned char)value;
	CarSt::Instance().mCarApi.SetCarSuspensionOnoff((unsigned char)value);
}

/**
 * @interface get_var
 * @var idv_car_prop_drive_mode
 * @discription 获取驾驶模式
 */
int32_t get_var_idv_car_prop_drive_mode()
{
	return CarSt::Instance().mdriveMode;
}

/**
 * @interface set_var
 * @var idv_car_prop_drive_mode
 * @discription 设置驾驶模式
 */
void set_var_idv_car_prop_drive_mode(int32_t value)
{
	CarSt::Instance().mdriveMode = (unsigned char)value;
	CarSt::Instance().mCarApi.SetCarDriveMode((unsigned char)value);
}



/**
 * @interface set_var
 * @var idv_car_prop_default_phonelink_type设置默认打开同屏模式
 */
void set_var_idv_car_prop_default_phonelink_type(int32_t value)
{
	CarSt::Instance().mdefaultPhonelinkType = (unsigned char)value;
	CarSt::Instance().mCarApi.SetCarDefaultPhonelinkType((unsigned char)value);
}

/**
 * @interface get_var
 * @var iidv_car_prop_default_phonelink_type
 * @discription 获取默认打开同屏模式
 */
int32_t get_var_idv_car_prop_default_phonelink_type()
{
	return CarSt::Instance().mdefaultPhonelinkType;
}

/**
 * @interface set_var
 * @var idv_car_prop_default_audio_output
 * @discription 设置默认音频输出方式
 */
void set_var_idv_car_prop_default_audio_output(int32_t value)
{
	CarSt::Instance().mdefaultAudioOutput = (unsigned char)value;
	CarSt::Instance().mCarApi.SetCarDefualtAudioOutput((unsigned char)value);
}

/**
 * @interface get_var
 * @var idv_car_prop_default_audio_output
 * @discription 获取默认音频输出方式
 */
int32_t get_var_idv_car_prop_default_audio_output()
{
	return CarSt::Instance().mdefaultAudioOutput;
}

/**
 * @interface set_var
 * @var idv_car_prop_fmtx_frequency
 * @discription 设置fmtx频率
 */
void set_var_idv_car_prop_fmtx_frequency(int32_t value)
{
	CarSt::Instance().mfmtxFrequency = (uint16_t)value;
	CarSt::Instance().mCarApi.SetCarFmtxFrequency((uint16_t)value);
}

/**
 * @interface get_var
 * @var idv_car_prop_fmtx_frequency
 * @discription 获取fmtx频率
 */
int32_t get_var_idv_car_prop_fmtx_frequency()
{
	return CarSt::Instance().mfmtxFrequency;
}

/**
 * @interface set_var
 * @var idv_car_prop_last_scene_id
 * @discription 设置最后的场景id
 */
void set_var_idv_car_prop_last_scene_id(int32_t value)
{
	CarSt::Instance().mlastSceneId = (int)value;
	CarSt::Instance().mCarApi.SetCarLastSceneId((int)value);
}

/**
 * @interface get_var
 * @var idv_car_prop_last_scene_id
 * @discription 获取最后的场景id
 */
int32_t get_var_idv_car_prop_last_scene_id()
{
	return CarSt::Instance().mlastSceneId;
}

#ifdef __cplusplus
}
#endif