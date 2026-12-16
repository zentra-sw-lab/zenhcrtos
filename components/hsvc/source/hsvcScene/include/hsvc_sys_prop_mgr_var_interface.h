#ifndef SYS_PROP_MGR_VAR_INTERFACE_H
#define SYS_PROP_MGR_VAR_INTERFACE_H

#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @interface get_var
 * @var idv_sys_prop_output_device
 * @discription 获取音频输出设备
 */
int32_t get_var_idv_sys_prop_output_device();

/**
 * @interface set_var
 * @var idv_sys_prop_output_device
 * @discription 设置音频输出设备
 */
void set_var_idv_sys_prop_output_device(int32_t value);

/**
 * @interface get_var
 * @var idv_sys_prop_mapped_output_device
 * @discription 获取映射音频输出设备
 */
int32_t get_var_idv_sys_prop_mapped_output_device();

/**
 * @interface set_var
 * @var idv_sys_prop_mapped_output_device
 * @discription 设置映射音频输出设备
 */
void set_var_idv_sys_prop_mapped_output_device(int32_t value);

/**
 * @interface get_var
 * @var idv_sys_prop_digital_output_format
 * @discription 获取数字音频输出格式
 */
int32_t get_var_idv_sys_prop_digital_output_format();

/**
 * @interface set_var
 * @var idv_sys_prop_digital_output_format
 * @discription 设置数字音频输出格式
 */
void set_var_idv_sys_prop_digital_output_format(int32_t value);

/**
 * @interface get_var
 * @var idv_sys_prop_volume
 * @discription 获取音量
 */
int32_t get_var_idv_sys_prop_volume();

/**
 * @interface set_var
 * @var idv_sys_prop_volume
 * @discription 设置音量
 */
void set_var_idv_sys_prop_volume(int32_t value);

/**
 * @interface get_var
 * @var idv_sys_prop_mute
 * @discription 获取静音状态
 */
int32_t get_var_idv_sys_prop_mute();

/**
 * @interface set_var
 * @var idv_sys_prop_mute
 * @discription 设置静音状态
 */
void set_var_idv_sys_prop_mute(int32_t value);

/**
 * @interface get_var
 * @var idv_sys_prop_output_duplicate_mode
 * @discription 获取音频输出重复模式
 */
int32_t get_var_idv_sys_prop_output_duplicate_mode();

/**
 * @interface set_var
 * @var idv_sys_prop_output_duplicate_mode
 * @discription 设置音频输出重复模式
 */
void set_var_idv_sys_prop_output_duplicate_mode(int32_t value);

/**
 * @interface get_var
 * @var idv_sys_prop_lr_balance_onoff
 * @discription 获取左右平衡开关状态
 */
int32_t get_var_idv_sys_prop_lr_balance_onoff();

/**
 * @interface set_var
 * @var idv_sys_prop_lr_balance_onoff
 * @discription 设置左右平衡开关状态
 */
void set_var_idv_sys_prop_lr_balance_onoff(int32_t value);

/**
 * @interface get_var
 * @var idv_sys_prop_eq_onoff
 * @discription 获取均衡器开关状态
 */
int32_t get_var_idv_sys_prop_eq_onoff();

/**
 * @interface set_var
 * @var idv_sys_prop_eq_onoff
 * @discription 设置均衡器开关状态
 */
void set_var_idv_sys_prop_eq_onoff(int32_t value);

/**
 * @interface get_var
 * @var idv_sys_prop_eq_mode
 * @discription 获取均衡器模式
 */
int32_t get_var_idv_sys_prop_eq_mode();

/**
 * @interface set_var
 * @var idv_sys_prop_eq_mode
 * @discription 设置均衡器模式
 */
void set_var_idv_sys_prop_eq_mode(int32_t value);

/**
 * @interface get_var
 * @var idv_sys_prop_two_tone_onoff
 * @discription 获取双音调节开关状态
 */
int32_t get_var_idv_sys_prop_two_tone_onoff();

/**
 * @interface set_var
 * @var idv_sys_prop_two_tone_onoff
 * @discription 设置双音调节开关状态
 */
void set_var_idv_sys_prop_two_tone_onoff(int32_t value);

/**
 * @interface get_var
 * @var idv_sys_prop_lr_balance_param
 * @discription 获取左右平衡参数
 */
int32_t get_var_idv_sys_prop_lr_balance_param();

/**
 * @interface set_var
 * @var idv_sys_prop_lr_balance_param
 * @discription 设置左右平衡参数
 */
void set_var_idv_sys_prop_lr_balance_param(int32_t value);

/**
 * @interface get_var
 * @var idv_sys_prop_eq_gain_32hz
 * @discription 获取eq32hz的增益
 */
int32_t get_var_idv_sys_prop_eq_gain_32hz();

/**
 * @interface set_var
 * @var idv_sys_prop_eq_gain_32hz
 * @discription 设置eq32hz的增益
 */
void set_var_idv_sys_prop_eq_gain_32hz(int32_t value);

/**
 * @interface get_var
 * @var idv_sys_prop_eq_gain_64hz
 * @discription 获取eq64hz的增益
 */
int32_t get_var_idv_sys_prop_eq_gain_64hz();

/**
 * @interface set_var
 * @var idv_sys_prop_eq_gain_64hz
 * @discription 设置eq64hz的增益
 */
void set_var_idv_sys_prop_eq_gain_64hz(int32_t value);

/**
 * @interface get_var
 * @var idv_sys_prop_eq_gain_125hz
 * @discription 获取eq125hz的增益
 */
int32_t get_var_idv_sys_prop_eq_gain_125hz();

/**
 * @interface set_var
 * @var idv_sys_prop_eq_gain_125hz
 * @discription 设置eq125hz的增益
 */
void set_var_idv_sys_prop_eq_gain_125hz(int32_t value);

/**
 * @interface get_var
 * @var idv_sys_prop_eq_gain_250hz
 * @discription 获取eq250hz的增益
 */
int32_t get_var_idv_sys_prop_eq_gain_250hz();

/**
 * @interface set_var
 * @var idv_sys_prop_eq_gain_250hz
 * @discription 设置eq250hz的增益
 */
void set_var_idv_sys_prop_eq_gain_250hz(int32_t value);

/**
 * @interface get_var
 * @var idv_sys_prop_eq_gain_500hz
 * @discription 获取eq500hz的增益
 */
int32_t get_var_idv_sys_prop_eq_gain_500hz();

/**
 * @interface set_var
 * @var idv_sys_prop_eq_gain_500hz
 * @discription 设置eq500hz的增益
 */
void set_var_idv_sys_prop_eq_gain_500hz(int32_t value);

/**
 * @interface get_var
 * @var idv_sys_prop_eq_gain_1khz
 * @discription 获取eq1khz的增益
 */
int32_t get_var_idv_sys_prop_eq_gain_1khz();

/**
 * @interface set_var
 * @var idv_sys_prop_eq_gain_1khz
 * @discription 设置eq1khz的增益
 */
void set_var_idv_sys_prop_eq_gain_1khz(int32_t value);

/**
 * @interface get_var
 * @var idv_sys_prop_eq_gain_2khz
 * @discription 获取eq2khz的增益
 */
int32_t get_var_idv_sys_prop_eq_gain_2khz();

/**
 * @interface set_var
 * @var idv_sys_prop_eq_gain_2khz
 * @discription 设置eq2khz的增益
 */
void set_var_idv_sys_prop_eq_gain_2khz(int32_t value);

/**
 * @interface get_var
 * @var idv_sys_prop_eq_gain_4khz
 * @discription 获取eq4khz的增益
 */
int32_t get_var_idv_sys_prop_eq_gain_4khz();

/**
 * @interface set_var
 * @var idv_sys_prop_eq_gain_4khz
 * @discription 设置eq4khz的增益
 */
void set_var_idv_sys_prop_eq_gain_4khz(int32_t value);

/**
 * @interface get_var
 * @var idv_sys_prop_eq_gain_8khz
 * @discription 获取eq8khz的增益
 */
int32_t get_var_idv_sys_prop_eq_gain_8khz();

/**
 * @interface set_var
 * @var idv_sys_prop_eq_gain_8khz
 * @discription 设置eq8khz的增益
 */
void set_var_idv_sys_prop_eq_gain_8khz(int32_t value);

/**
 * @interface get_var
 * @var idv_sys_prop_eq_gain_16khz
 * @discription 获取eq16khz的增益
 */
int32_t get_var_idv_sys_prop_eq_gain_16khz();

/**
 * @interface set_var
 * @var idv_sys_prop_eq_gain_16khz
 * @discription 设置eq16khz的增益
 */
void set_var_idv_sys_prop_eq_gain_16khz(int32_t value);

/**
 * @interface get_var
 * @var idv_sys_prop_display_contrast
 * @discription 获取显示对比度
 */
int32_t get_var_idv_sys_prop_display_contrast();

/**
 * @interface set_var
 * @var idv_sys_prop_display_contrast
 * @discription 设置显示对比度
 */
void set_var_idv_sys_prop_display_contrast(int32_t value);

/**
 * @interface get_var
 * @var idv_sys_prop_display_brightness
 * @discription 获取显示亮度
 */
int32_t get_var_idv_sys_prop_display_brightness();

/**
 * @interface set_var
 * @var idv_sys_prop_display_brightness
 * @discription 设置显示亮度
 */
void set_var_idv_sys_prop_display_brightness(int32_t value);

/**
 * @interface get_var
 * @var idv_sys_prop_display_color
 * @discription 获取显示颜色
 */
int32_t get_var_idv_sys_prop_display_color();

/**
 * @interface set_var
 * @var idv_sys_prop_display_color
 * @discription 设置显示颜色
 */
void set_var_idv_sys_prop_display_color(int32_t value);

/**
 * @interface get_var
 * @var idv_sys_prop_display_sharpness
 * @discription 获取显示锐度
 */
int32_t get_var_idv_sys_prop_display_sharpness();

/**
 * @interface set_var
 * @var idv_sys_prop_display_sharpness
 * @discription 设置显示锐度
 */
void set_var_idv_sys_prop_display_sharpness(int32_t value);

/**
 * @interface get_var
 * @var idv_sys_prop_display_hue
 * @discription 获取显示色调
 */
int32_t get_var_idv_sys_prop_display_hue();

/**
 * @interface set_var
 * @var idv_sys_prop_display_hue
 * @discription 设置显示色调
 */
void set_var_idv_sys_prop_display_hue(int32_t value);

/**
 * @interface get_var
 * @var idv_sys_prop_flip_mode
 * @discription 获取投影翻转模式
 */
int32_t get_var_idv_sys_prop_flip_mode();

/**
 * @interface set_var
 * @var idv_sys_prop_flip_mode
 * @discription 设置投影翻转模式
 */
void set_var_idv_sys_prop_flip_mode(int32_t value);

/**
 * @interface get_var
 * @var idv_sys_prop_ui_layout
 * @discription 获取UI布局模式(0=横屏, 1=竖屏)
 */
int32_t get_var_idv_sys_prop_ui_layout();

/**
 * @interface set_var
 * @var idv_sys_prop_ui_layout
 * @discription 设置UI布局模式(0=横屏, 1=竖屏)
 */
void set_var_idv_sys_prop_ui_layout(int32_t value);

/**
 * @interface get_var
 * @var idv_sys_prop_lcd_pwm_blight
 * @discription 获取LCD背光PWM值
 */
int32_t get_var_idv_sys_prop_lcd_pwm_blight();

/**
 * @interface set_var
 * @var idv_sys_prop_lcd_pwm_blight
 * @discription 设置LCD背光PWM值
 */
void set_var_idv_sys_prop_lcd_pwm_blight(int32_t value);

void hsvc_sys_prop_mgr_reload_from_property(void);
#ifdef __cplusplus
}
#endif

#endif // SYS_PROP_MGR_VAR_INTERFACE_H