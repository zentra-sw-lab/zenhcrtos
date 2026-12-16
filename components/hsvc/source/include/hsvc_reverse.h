#ifndef __HSVC_REVERSE_H__
#define __HSVC_REVERSE_H__

#define REVERSEGEAR_ON 1
#define REVERSEGEAR_OFF 0


#define HSVC_REVERSE_SERVICE "REVERSE"

typedef enum {
	HSVC_REVERSE_MSG_START,
	HSVC_REVERSE_MSG_STOP,
	HSVC_REVERSE_MSG_INQUIRY_PREVIEW,
	HSVC_REVERSE_MSG_DETECT,
	HSVC_DISPLAY_DISPLAY,
	HSVC_REVERSE_MSG_SET_POWER_ON,
	HSVC_REVERSE_MSG_SET_POWER_OFF,
	HSVC_REVERSE_MSG_PREPARE,
	HSVC_REVERSE_MSG_GET_CAMERA_IS_OUTPUT,
	HSVC_REVERSE_MSG_READY,
	HSVC_REVERSE_MSG_SET_NORMAL_CVBS_SWITCH,
} HsvcReverseMsgType;



typedef struct {

	char dat;
} HsvcReverseData;

typedef enum HsvcReverseNotifyType {
	HSVC_Reverse_NOTIFY_GPIO_RES,

} HsvcReverseNotifyType;


typedef struct {
	HsvcReverseNotifyType notifyType;
	union {
		HsvcReverseData serverdata;

	};
} HsvcReverseNotifyTopic;



typedef struct {
	char audioPath; //0, normal: cvbs audio --> speaker;
					//1, cvbs audio--> ADC --> i2si-->i2so --> speaker
} HsvcReverseInitArgs;

typedef struct {
	char rotate; //0, normal: cvbs audio --> speaker;
	char mirror;				//1, cvbs audio--> ADC --> i2si-->i2so --> speaker
	HsvcDisLayer dis_layer;
	char ispause;
} HsvcReverseDisInitArgs;



#endif