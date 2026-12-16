#ifndef __HCCAST_HCAR_HOTPLUG_H__
#define __HCCAST_HCAR_HOTPLUG_H__

#include <libusb.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum
{
    HCCAST_HCAR_DEV_TYPE_CP = 1,
    HCCAST_HCAR_DEV_TYPE_AA,
} hccast_hcar_dev_type_e;

typedef enum
{
    HCCAST_HCAR_HOTPLUG_EVENT_DEVICE_ARRIVED,
    HCCAST_HCAR_HOTPLUG_EVENT_DEVICE_LEFT,
} hccast_hcar_hotplug_event_e;

typedef struct
{
    libusb_device *dev;
    libusb_device_handle *handle;
} hccast_hcar_libusb_dev_t;

typedef int (*hccast_hcar_hotplug_cb)(hccast_hcar_hotplug_event_e event, void *libusb_dev, void *libusb_handle);

int hccast_hcar_hotplug_start(hccast_hcar_dev_type_e type, hccast_hcar_hotplug_cb cb);
int hccast_hcar_hotplug_stop(hccast_hcar_dev_type_e type);
int hccast_hcar_hotplug_is_running(void);

#ifdef __cplusplus
}
#endif

#endif
