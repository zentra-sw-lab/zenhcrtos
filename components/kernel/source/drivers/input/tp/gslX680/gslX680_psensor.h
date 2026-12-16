#ifndef __TP_PSENSOR_H__
#define __TP_PSENSOR_H__

#define TP_PS_DEVICE 		"adc_proximity"
#define TP_PS_INPUT_DEV		"gslX680_tp"

#define ADC_PROXIMITY_IOCTL_MAGIC 				'0x38'
#define ADC_PROXIMITY_IOCTL_GET_ENABLED  		_IOR(ADC_PROXIMITY_IOCTL_MAGIC, 1, int)
#define ADC_PROXIMITY_IOCTL_ENABLE   			_IOW(ADC_PROXIMITY_IOCTL_MAGIC, 2, int)

typedef  struct _tp_ps_t{
	struct input_dev *input;
}tp_ps_t;


#endif //__TP_PSENSOR_H__
