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
}cast_hid_type_e;

typedef enum
{
    CAST_HID_CHANNEL_USB = 1,
    CAST_HID_CHANNEL_AUM,
    CAST_HID_CHANNEL_BT,
    CAST_HID_CHANNEL_UIBC,
}cast_hid_channel_e;

typedef int (*cast_hid_event_feed) (unsigned int type, char *data, unsigned int len);

int cast_hid_start(cast_hid_type_e hid_type, cast_hid_channel_e hid_channel, cast_hid_event_feed evt_feed_cb);
int cast_hid_stop(void);
int cast_hid_running(void);

int cast_hid_feed_mouse(void* handle, struct input_event *evt, void *arg, void *user_data);
int cast_hid_feed_key(void* handle, struct input_event *evt, void *arg, void *user_data);
int cast_hid_feed_funckey(void* handle, struct input_event *evt, void *arg, void *user_data);

#endif
