THIRDPARTYNUTTXMTD=../../third_party/nuttx/drivers/pwm

_pwm-y := pwm.o

pwm-y := $(addprefix $(THIRDPARTYNUTTXMTD)/,$(_pwm-y))
pwm-y += pwm.o

pwm-$(CONFIG_17XX_CONTINUOUS_PWM) += hc_17xx_continuous_pwm.o
pwm-$(CONFIG_17XX_DC_MOTOR_PWM) += hc_17xx_dc_pwm.o
pwm-$(CONFIG_17XX_STEP_MOTOR_PWM) += hc_17xx_step_pwm.o
pwm-$(CONFIG_17XX_PULSE_PWM) += hc_17xx_pulse_pwm.o
pwm-$(CONFIG_17XX_GROUP_PWM) += hc_17xx_group_pwm.o
pwm-$(CONFIG_17XX_COMPLEMENTRAY_PWM) += hc_17xx_complementary_pwm.o
pwm-$(CONFIG_17XX_INPUT_DETECT_RISE_FALL_PWM) += hc_17xx_input_detect_rise_fall_pwm.o
pwm-$(CONFIG_17XX_INPUT_DETECT_PULSE_WIDTH_PWM) += hc_17xx_input_detect_pulse_width_pwm.o

obj-y += pwm.o
