/**
 * B3100 等 key-adc 夜视背光：在 HSVC 层完成 BtApi SetExtioPwm、去抖及（可选）0x32 GPI 日志。
 * SetExtioPwm 的 duty 与 hudi 0x33 为反相（hudi: duty_value=100-duty），全亮时 app 传 0、线 0x64。
 */
#ifndef HSVC_BT_KEY_ADC_BACKLIGHT_H
#define HSVC_BT_KEY_ADC_BACKLIGHT_H

#ifdef __cplusplus
extern "C" {
#endif

struct hsvc_bt_key_adc_backlight_params {
	int pinpad;
	int freq_param;      /**< 0x33 频率参数，如 100 对应 100Hz 档 */
	int hsvc_duty_night; /**< 传 SetExtioPwm: 0-100，夜档 */
	int hsvc_duty_day;   /**< 传 SetExtioPwm: 昼全亮用 0 → 线占空 100% */
};

/** 可选：板级在首次 on_event 前设置；不调用则使用默认（PA6 pinpad=6, 频 100, 夜 10/昼 0） */
void hsvc_bt_key_adc_backlight_set_params(const struct hsvc_bt_key_adc_backlight_params *p);

/**
 * @param is_night 1=夜 0=昼
 * @return 0 成功，负数与 SetExtioPwm/会话失败一致
 */
int hsvc_bt_key_adc_backlight_on_event(int is_night);

/**
 * 应用层可覆盖该弱符号，用于同步白天/黑夜 UI 状态。
 * @param is_night 1=夜 0=昼
 */
void hsvc_bt_key_adc_backlight_mode_changed(int is_night);

/**
 * AC6951 专用：与 key-adc 夜视同一路，LCD 背光系统属性经 Bt SetExtioPwm 输出（非 mSystemApi SetLcdPwmBlight）。
 * @param duty 0-100，与 hsvc_duty 语义、线 0x33 与 hudi 反相同 hsvc_bt_key_adc_backlight 注释
 * @return 0 成功，负数为 SetExtioPwm/会话错误
 */
int hsvc_bt_key_adc_backlight_apply_duty(int duty);
/** HSVC_BT_NOTIFY_GPIO_INPUT_STATUS 等：仅过滤 PC4 并打日志，业务仍在应用层扩展 */
void hsvc_bt_extio_brake_gpi_log(int pinpad, int value);

/**
 * 与历史应用符号兼容，内部调 hsvc_bt_key_adc_backlight_on_event
 */
void app_night_mode_adc_event(int value);

#ifdef __cplusplus
}
#endif

#endif /* HSVC_BT_KEY_ADC_BACKLIGHT_H */
