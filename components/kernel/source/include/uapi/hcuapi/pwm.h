#ifndef _HCUAPI_PWM_H_
#define _HCUAPI_PWM_H_

#ifdef __cplusplus
extern "C" {
#endif

#if defined(__linux__)

#include <linux/ioctl.h>
#include <linux/types.h>
#include <stdbool.h>
#include <hcuapi/iocbase.h>

#define PWMIOC_SETCHARACTERISTICS _IOW(PWM_IOCBASE, 0x0001, struct pwm_info_s)
#define PWMIOC_GETCHARACTERISTICS _IOR(PWM_IOCBASE, 0x0002, struct pwm_info_s)
#define PWMIOC_START              _IO(PWM_IOCBASE, 0x0003)
#define PWMIOC_STOP               _IO(PWM_IOCBASE, 0x0004)
#define PWMIOC_MOTOR_IMMEDIATELY_BRAKE   _IO(PWM_IOCBASE, 0x0005)
#define PWMIOC_MOTOR_IMMEDIATELY_STANDBY _IO(PWM_IOCBASE, 0x0006)
#define PWMIOC_MOTOR_IMMEDIATELY_REVERSE _IO(PWM_IOCBASE, 0x0007)
#define PWMIOC_MOTOR_IMMEDIATELY_RESTART _IO(PWM_IOCBASE, 0x0008)
#define PWMIOC_MOTOR_IMMEDIATELY_FORWARD _IO(PWM_IOCBASE, 0x0009)
#define PWMIOC_MOTOR_IMMEDIATELY_START   _IO(PWM_IOCBASE, 0x000a)

enum MOTOR_TOGGLE_MODE {
	MOTOR_TOGGLE_STANDBY_MODE = 0,
	MOTOR_TOGGLE_FORWARD_MODE,
	MOTOR_TOGGLE_REVERSE_MODE,
	MOTOR_TOGGLE_BRAKE_MODE,
};

enum STEP_MOTOR_BEAT_MODE {
	STEP_MOTOR_4_BEAT = 0,
	STEP_MOTOR_8_BEAT,
};

enum STEP_MOTOR_PER_BEAT_TODO {
	STEP_MOTOR_STANDBY_BEAT = 0,
	STEP_MOTOR_A_BEAT,
	STEP_MOTOR_AB_BEAT,
	STEP_MOTOR_B_BEAT,
	STEP_MOTOR_BC_BEAT,
	STEP_MOTOR_C_BEAT,
	STEP_MOTOR_CD_BEAT,
	STEP_MOTOR_D_BEAT,
	STEP_MOTOR_DA_BEAT,
	STEP_MOTOR_BRAKE_BEAT,
};

struct pwm_info_s
{
	__u32 period_ns;
	__u32 duty_ns;
	bool polarity;

	__u32 cnt_num;

	bool pwm_cp_brake_pol;
	__u8 pwm_death_time;
	__u8 motor_toggle_mode;

	__u8 step_per_beat;
	__u8 step_per_beat_todo[8];

	__u32 reload_time;

	__u16 pwm_grp_phs_ofst[4];
};

struct pwm_pulse_input_detect_result_s
{
	__u32 pulse_width;
	__u32 cycle_width;
	__u32 pulse_width_reached;
	__u32 cycle_width_reached;
	__u32 pulse_width_done;
	__u32 cycle_width_done;
};

struct pwm_rise_fall_input_detect_result_s
{
	__u32 rise_counter;
	__u32 fall_counter;
	__u32 rise_reached;
	__u32 fall_reached;
};

#define PWMIOC_GET_PULSE_INPUT_DETECT \
	_IOR(PWM_IOCBASE, 0x000b, struct pwm_pulse_input_detect_result_s)

#define PWMIOC_GET_RISE_FALL_INPUT_DETECT \
	_IOR(PWM_IOCBASE, 0x000c, struct pwm_rise_fall_input_detect_result_s)

#else

#include <nuttx/pwm/pwm.h>

#endif

#ifdef __cplusplus
}
#endif

#endif /* _HCUAPI_PWM_H_ */
