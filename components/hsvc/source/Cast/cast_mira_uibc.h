
#ifndef __MIRA_UIBC_H__
#define __MIRA_UIBC_H__

typedef enum 
{
    HID_NONE = -1,
    HID_KEYBOARD = 0,
    HID_MOUSE,
    HID_SIGLE_TOUCH,
    HID_MULTI_TOUCH,
    HID_JOYSTICK,
    HID_CAMERA,
    HID_GESTURE,
    HID_REMOTE_CONTROL,
} HidType;

int UibcHidEnable(void);
int UibcHidDisable(void);
int UibcFunckeyCallbackRegister(void* feed);
#endif
