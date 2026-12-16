#ifndef __CAST_HID_H__
#define __CAST_HID_H__

#define CAST_HID_TYPE_TOUCHPAD      (1)

#define CAST_HID_CHANNEL_IUM        (1)
#define CAST_HID_CHANNEL_AUMH       (2)
#define CAST_HID_CHANNEL_AUMD       (3)
#define CAST_HID_CHANNEL_BT         (4)

typedef enum
{
    CAST_HID_CONSUMER_EVT_QUIT,
    CAST_HID_CONSUMER_EVT_HELP,
    CAST_HID_CONSUMER_EVT_VOL_DOWN,
    CAST_HID_CONSUMER_EVT_VOL_UP,
    CAST_HID_CONSUMER_EVT_TRACK_DEC,
    CAST_HID_CONSUMER_EVT_TRACK_INC,
    CAST_HID_CONSUMER_EVT_SCAN_PREV,
    CAST_HID_CONSUMER_EVT_SCAN_NEXT,
    CAST_HID_CONSUMER_EVT_PAUSE,
    CAST_HID_CONSUMER_EVT_PLAY,
    CAST_HID_CONSUMER_EVT_ZOOM_IN,
    CAST_HID_CONSUMER_EVT_ZOOM_OUT,
    CAST_HID_CONSUMER_EVT_VCR_PLUS,
    CAST_HID_CONSUMER_EVT_MODE_STEP,
    CAST_HID_CONSUMER_EVT_HOME,
    CAST_HID_CONSUMER_EVT_MENU,
    CAST_HID_CONSUMER_EVT_ZOOM_IN2,
    CAST_HID_CONSUMER_EVT_ZOOM_OUT2,
}cast_hid_funckey_evt_e;


int cast_hid_probe(void);
int cast_hid_release(void);
int cast_hid_start(unsigned int channel);
int cast_hid_stop(void);
int cast_hid_feed_funckey(void* handle, cast_hid_funckey_evt_e evt, int status);
#endif
