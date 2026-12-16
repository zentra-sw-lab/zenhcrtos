#ifndef __CAST_HID_H__
#define __CAST_HID_H__

#ifdef __HCRTOS__
#include <hcuapi/input.h>
#else
#include <linux/input.h>
#endif

typedef enum
{
    CAST_HID_TYPE_TP_MOUSE = 1,
    CAST_HID_TYPE_TP_NORMAL,
    CAST_HID_TYPE_TP_GENERIC,
    CAST_HID_TYPE_KBD_MOUSE,
    CAST_HID_TYPE_TP_MULTI,
    CAST_HID_TYPE_TP_GENERIC2,
}cast_hid_type_e;

typedef enum
{
    CAST_HID_CHANNEL_IUM = 1,
    CAST_HID_CHANNEL_AUMD,
    CAST_HID_CHANNEL_AUMH,
    CAST_HID_CHANNEL_BT,
    CAST_HID_CHANNEL_UIBC,
}cast_hid_channel_e;

typedef enum
{
    CAST_HID_SVC_TYPE_NONE,
    CAST_HID_SVC_TYPE_AUM,
    CAST_HID_SVC_TYPE_IUM,
    CAST_HID_SVC_TYPE_MIRA,
    CAST_HID_SVC_TYPE_MIRA2,
    CAST_HID_SVC_TYPE_AIR,
}cast_hid_svc_type_e;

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


typedef int (*cast_hid_event_feed) (unsigned int type, char *data, unsigned int len);

int cast_hid_start(cast_hid_svc_type_e svc_type, cast_hid_type_e hid_type, cast_hid_channel_e hid_channel, cast_hid_event_feed evt_feed_cb);
int cast_hid_stop(void);
int cast_hid_running(void);

int cast_hid_feed_mouse(void* handle, struct input_event *evt, void *arg, void *user_data);
int cast_hid_feed_kdb(void* handle, struct input_event *evt, void *arg, void *user_data);
int cast_hid_feed_funckey(void* handle, cast_hid_funckey_evt_e evt, int status);

int cast_hid_queue_event_feed(unsigned int type, char *data, unsigned int len);

#endif
