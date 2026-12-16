#ifndef __HSVC_SCREENSHOT_H__
#define __HSVC_SCREENSHOT_H__


#define HSVC_SCREENSHOT_SERVICE "SCREENSHOT"

#define HSVC_SCREENSHOT_NO_CARD 0
#define HSVC_SCREENSHOT_STORAGE_SD 1
#define HSVC_SCREENSHOT_STORAGE_USB 2
#define HSVC_SCREENSHOT_STORAGE_FULL 3

typedef enum {
	HSVC_SCREENSHOT_MSG_START,
	HSVC_SCREENSHOT_MSG_STOP,
	HSVC_SD_MSG_TRUE,
	HSVC_SD_MSG_FAIL,
} HsvcScreenshotMsgType;

typedef enum HsvcScreenshotNotifyType {
	HSVC_Screenshto_NOTIFY_Return,

} HsvcScreenshotNotifyType;

typedef struct {

	char dat;
} HsvcScreenshotData;

typedef struct {
	HsvcScreenshotNotifyType notifyType;
	union {
		HsvcScreenshotData screenshotdata;

	};
} HsvcScreenshotNotifyTopic;


#endif