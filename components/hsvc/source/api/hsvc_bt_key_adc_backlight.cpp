#include "hsvc_bt_key_adc_backlight.h"
#include <cerrno>

extern "C" {

__attribute__((weak)) void hsvc_bt_key_adc_backlight_mode_changed(int is_night)
{
	(void)is_night;
}

__attribute__((weak)) void hsvc_bt_key_adc_backlight_set_params(
	const struct hsvc_bt_key_adc_backlight_params *params)
{
	(void)params;
}

__attribute__((weak)) int hsvc_bt_key_adc_backlight_on_event(int is_night)
{
	(void)is_night;
	return 0;
}

__attribute__((weak)) int hsvc_bt_key_adc_backlight_apply_duty(int duty)
{
	(void)duty;
	return -ENOTSUP;
}

__attribute__((weak)) void hsvc_bt_extio_brake_gpi_log(int pinpad, int value)
{
	(void)pinpad;
	(void)value;
}

__attribute__((weak)) void app_night_mode_adc_event(int value)
{
	(void)value;
}
} /* extern "C" */
