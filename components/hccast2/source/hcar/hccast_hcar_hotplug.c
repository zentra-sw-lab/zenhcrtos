#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <stdarg.h>
#include <unistd.h>
#include <fcntl.h>
#include <time.h>
#include <sys/time.h>
#include <pthread.h>

#include <hccast_log.h>
#include "hccast_hcar_hotplug.h"
#include "hccast_hcar_msg.h"
#include "hccast_acar_vid.h"

/*
 * callback function to check is iphone device then send msg to set configuration
 */
#define VID_APPLE                   0x05ac
#define PID_RANGE_LOW               0x1290
#define PID_RANGE_MAX               0x12af
#define PID_APPLE_T2_COPROCESSOR    0x8600

#define HOTPLUG_REG_CP              (1 << 1)
#define HOTPLUG_REG_AA              (1 << 2)

typedef struct
{
    unsigned int    plug_event;
    void        *libusb_context;
    void        *libusb_device;
    void        *user_data;
} hcar_hotplug_msg_t;

typedef struct
{
    hccast_hcar_libusb_dev_t *udev;
    struct libusb_device_descriptor desc;
} hcar_hotplug_dev_t;

static pthread_t g_hcar_notify_tid = 0;
static pthread_t g_hcar_process_tid = 0;
static pthread_mutex_t g_hcar_hotplug_mutex = PTHREAD_MUTEX_INITIALIZER;
static libusb_hotplug_callback_handle g_hcar_hotplug_cb_hdl;
static hcar_hotplug_dev_t g_hcar_udev[4];
static unsigned int g_hcar_notify_run = 0;
static unsigned int g_hcar_process_run = 0;
static unsigned int g_hcar_msg_id = HCAR_INVALID_MSG_ID;
static unsigned char g_hcar_usb_port = 0;
static unsigned int g_hotplug_reg = 0;
static hccast_hcar_hotplug_cb g_cp_plug_cb = NULL;
static hccast_hcar_hotplug_cb g_aa_plug_cb = NULL;

static int hccast_hcar_hotplug_vendor_is_aa(uint16_t vendor)
{
    int count = sizeof(g_aa_vid_list) / sizeof(hccast_acar_vid_t);

    for (int i = 0; i < count; i ++)
    {
        if (vendor == g_aa_vid_list[i].id)
        {
            hccast_log(LL_NOTICE, "USB Vendor: %s\n", g_aa_vid_list[i].name);
            return 1;
        }
    }

    return 0;
}

static int hccast_hcar_hotplug_del_device(libusb_device *device)
{
    int i;

    for (i = 0; i < 4; i ++)
    {
        if (g_hcar_udev[i].udev && device == g_hcar_udev[i].udev->dev)
        {
            if (g_cp_plug_cb && (VID_APPLE == g_hcar_udev[i].desc.idVendor))
            {
                g_cp_plug_cb(HCCAST_HCAR_HOTPLUG_EVENT_DEVICE_LEFT, g_hcar_udev[i].udev->dev, g_hcar_udev[i].udev->handle);
            }

            if (g_aa_plug_cb && hccast_hcar_hotplug_vendor_is_aa(g_hcar_udev[i].desc.idVendor))
            {
                g_aa_plug_cb(HCCAST_HCAR_HOTPLUG_EVENT_DEVICE_LEFT, g_hcar_udev[i].udev->dev, g_hcar_udev[i].udev->handle);
            }

            if (g_hcar_udev[i].udev->handle)
            {
                libusb_close(g_hcar_udev[i].udev->handle);
            }
            free(g_hcar_udev[i].udev);
            g_hcar_udev[i].udev = NULL;
            memset(&g_hcar_udev[i].desc, 0, sizeof(struct libusb_device_descriptor));
        }
    }

    return 0;
}

static int hccast_hcar_hotplug_add_device_cp(hcar_hotplug_dev_t *p_udev,
                                             libusb_device *device,
                                             struct libusb_device_descriptor *desc)
{
    hccast_hcar_libusb_dev_t *udev = NULL;
    libusb_device_handle *handle;
    int res;

    if ((desc->idProduct != PID_APPLE_T2_COPROCESSOR) &&
        ((desc->idProduct < PID_RANGE_LOW) ||
         (desc->idProduct > PID_RANGE_MAX)))
    {
        hccast_log(LL_WARNING, "Not wanted device, ignore it.\n");
        return -1;
    }

    udev = malloc(sizeof(hccast_hcar_libusb_dev_t));
    udev->dev = device;
    if ((res = libusb_open(device, &udev->handle)) != 0)
    {
        hccast_log(LL_ERROR, "Could not open device %s\n", libusb_error_name(res));
        return -1;
    }
    hccast_log(LL_NOTICE, "bcdDevice: %.4X\n", desc->bcdDevice);

    if (g_cp_plug_cb && (0 == g_cp_plug_cb(HCCAST_HCAR_HOTPLUG_EVENT_DEVICE_ARRIVED, udev->dev, udev->handle)))
    {
        g_hcar_usb_port = libusb_get_bus_number(udev->dev);
        p_udev->udev = udev;
        memcpy(&p_udev->desc, desc, sizeof(struct libusb_device_descriptor));
        hccast_hcar_hotplug_del_device(udev->dev);
    }
    else
    {
        libusb_close(udev->handle);
        free(udev);
    }
}

static int hccast_hcar_hotplug_add_device_aa(hcar_hotplug_dev_t *p_udev,
                                             libusb_device *device,
                                             struct libusb_device_descriptor *desc)
{
    hccast_hcar_libusb_dev_t *udev = NULL;
    libusb_device_handle *handle;
    int res;

    udev = malloc(sizeof(hccast_hcar_libusb_dev_t));
    udev->dev = device;
    if ((res = libusb_open(device, &udev->handle)) != 0)
    {
        hccast_log(LL_ERROR, "Could not open device %s\n", libusb_error_name(res));
        return -1;
    }
    hccast_log(LL_NOTICE, "bcdDevice: %.4X\n", desc->bcdDevice);

    if (g_aa_plug_cb && (0 == g_aa_plug_cb(HCCAST_HCAR_HOTPLUG_EVENT_DEVICE_ARRIVED, udev->dev, udev->handle)))
    {
        g_hcar_usb_port = libusb_get_bus_number(udev->dev);
        p_udev->udev = udev;
        memcpy(&p_udev->desc, desc, sizeof(struct libusb_device_descriptor));
    }
    else
    {
        libusb_close(udev->handle);
        free(udev);
    }
}

static int hccast_hcar_hotplug_add_device(libusb_device *device, struct libusb_device_descriptor *desc)
{
    int i;

    for (i = 0; i < 4; i ++)
    {
        if (!g_hcar_udev[i].udev)
        {
            if (VID_APPLE == desc->idVendor)
            {
                hccast_hcar_hotplug_add_device_cp(&g_hcar_udev[i], device, desc);
            }
            else if (hccast_hcar_hotplug_vendor_is_aa(desc->idVendor))
            {
                hccast_hcar_hotplug_add_device_aa(&g_hcar_udev[i], device, desc);
            }

            break;
        }
    }

    return 0;
}

static void *hccast_hcar_hotplug_notify_thread(void* arg)
{
    hcar_hotplug_msg_t notify_msg;
    struct libusb_device_descriptor desc;
    int ret, rc;

    while (g_hcar_notify_run)
    {
        ret = hccast_hcar_msg_recv(g_hcar_msg_id, &notify_msg, sizeof(notify_msg));
        if (ret != 0)
        {
            usleep(10 * 1000);
            continue;
        }

        pthread_mutex_lock(&g_hcar_hotplug_mutex);

        if (LIBUSB_HOTPLUG_EVENT_DEVICE_ARRIVED == notify_msg.plug_event)
        {
            rc = libusb_get_device_descriptor(notify_msg.libusb_device, &desc);
            if (LIBUSB_SUCCESS != rc)
            {
                hccast_log(LL_ERROR, "Error getting device descriptor\n");
            }
            hccast_log(LL_NOTICE, "USB plug-in %.8x(%.2x-%.2x): %.4x:%.2x\n", notify_msg.libusb_device, libusb_get_bus_number(notify_msg.libusb_device),
                       libusb_get_port_number(notify_msg.libusb_device), desc.idVendor, desc.bDeviceClass);

            hccast_hcar_hotplug_add_device(notify_msg.libusb_device, &desc);
        }
        else if (LIBUSB_HOTPLUG_EVENT_DEVICE_LEFT == notify_msg.plug_event)
        {
            hccast_log(LL_NOTICE, "USB plug-out %.8x(%.2x-%.2x)\n", notify_msg.libusb_device,
                       libusb_get_bus_number(notify_msg.libusb_device), libusb_get_port_number(notify_msg.libusb_device));

            hccast_hcar_hotplug_del_device(notify_msg.libusb_device);

            if (g_hcar_usb_port == libusb_get_bus_number(notify_msg.libusb_device))
            {
                g_hcar_usb_port = 0;
            }
        }
        else
        {
            hccast_log(LL_NOTICE, "Unhandled event %d\n", notify_msg.plug_event);
        }

        pthread_mutex_unlock(&g_hcar_hotplug_mutex);
    }

    hccast_log(LL_NOTICE, "hotplug notify thread exit.\n");

    return NULL;
}

static int hccast_hcar_hotplug_func(libusb_context *ctx, libusb_device *device,
                                    libusb_hotplug_event event, void *user_data)
{
    hcar_hotplug_msg_t notify_msg;

    notify_msg.libusb_context = ctx;
    notify_msg.libusb_device = device;
    notify_msg.user_data = user_data;
    notify_msg.plug_event = event;

    if (g_hcar_msg_id > 0)
    {
        if (0 != hccast_hcar_msg_send(g_hcar_msg_id, &notify_msg, sizeof(notify_msg)))
        {
            hccast_log(LL_ERROR, "osal_msgqueue_send got fail.");
            return -1;
        }
    }

    return 0;
}

static int hccast_hcar_hotplug_libusb_init(void)
{
    int res;
    const struct libusb_version* libusb_version_info;

    libusb_version_info = libusb_get_version();
    hccast_log(LL_NOTICE, "Using libusb %d.%d.%d\n", libusb_version_info->major,
               libusb_version_info->minor, libusb_version_info->micro);

    res = libusb_init(NULL);

    libusb_set_option(NULL, LIBUSB_OPTION_LOG_LEVEL, LIBUSB_LOG_LEVEL_WARNING);

    if (res != 0)
    {
        hccast_log(LL_ERROR, "libusb_init failed: %s\n", libusb_error_name(res));
        return -1;
    }

    if (libusb_has_capability(LIBUSB_CAP_HAS_HOTPLUG))
    {
        hccast_log(LL_NOTICE, "Registering for libusb hotplug events\n");
        res = libusb_hotplug_register_callback(NULL, LIBUSB_HOTPLUG_EVENT_DEVICE_ARRIVED | LIBUSB_HOTPLUG_EVENT_DEVICE_LEFT,
                                               LIBUSB_HOTPLUG_ENUMERATE, LIBUSB_HOTPLUG_MATCH_ANY,
                                               LIBUSB_HOTPLUG_MATCH_ANY, LIBUSB_HOTPLUG_MATCH_ANY,
                                               hccast_hcar_hotplug_func, NULL, &g_hcar_hotplug_cb_hdl);
        if (res == LIBUSB_SUCCESS)
        {
            hccast_log(LL_NOTICE, "Register libusb hotplug success\n");
        }
        else
        {
            hccast_log(LL_ERROR, "ERROR: Could not register for libusb hotplug events. %s\n", libusb_error_name(res));
        }
    }
    else
    {
        hccast_log(LL_NOTICE, "libusb does not support hotplug events\n");
    }

    return 0;
}

static void* hccast_hcar_hotplug_process_thread(void* arg)
{
    struct timeval tv;
    int rc;

    tv.tv_sec = 0;
    tv.tv_usec = 100 * 1000;

    while (g_hcar_process_run)
    {
        rc = libusb_handle_events_timeout_completed(NULL, &tv, NULL);
        if (rc < 0)
        {
            hccast_log(LL_ERROR, "libusb_handle_events() failed: %s\n", libusb_error_name(rc));
        }
    }

    hccast_log(LL_NOTICE, "hotplug thread exit.\n");
    return NULL;
}

static int hccast_hcar_hotplug_close_device()
{
    int i;

    for (i = 0; i < 4; i ++)
    {
        if (g_hcar_udev[i].udev && g_hcar_udev[i].udev->handle)
        {
            libusb_close(g_hcar_udev[i].udev->handle);
            if (g_hcar_udev[i].udev)
            {
                free(g_hcar_udev[i].udev);
                g_hcar_udev[i].udev = NULL;
            }
            memset(&g_hcar_udev[i].desc, 0, sizeof(struct libusb_device_descriptor));
        }
    }

    return 0;
}

#ifdef HC_RTOS
#include <kernel/drivers/hcusb.h>

static void hccast_hcar_hotplug_reset_usb(unsigned char port)
{
    uint8_t usb_port = 0;

    hccast_log(LL_NOTICE, "Reset USB port %.2x\n", port);

    if (1 == port)
    {
        usb_port = 0;
    }
    else if (2 == port)
    {
        usb_port = 1;
    }
    else
    {
        return ;
    }

    hcusb_set_mode(usb_port, MUSB_PERIPHERAL);
    usleep(100 * 1000);
    hcusb_set_mode(usb_port, MUSB_HOST);
}
#else
static void hccast_hcar_hotplug_reset_usb(unsigned char port)
{
    int fd = -1;

    if (1 == port)
    {
        fd = open("/sys/devices/platform/soc/18844000.usb/musb-hdrc.0.auto/mode", O_RDWR);
    }
    else if (2 == port)
    {
        fd = open("/sys/devices/platform/soc/18850000.usb/musb-hdrc.1.auto/mode", O_RDWR);
    }

    if (fd < 0)
    {
        return ;
    }

    hccast_log(LL_NOTICE, "Reset USB port %.2x\n", port);

    write(fd, "peripheral", strlen("peripheral"));
    usleep(100 * 1000);
    write(fd, "host", strlen("host"));
    close(fd);
}
#endif

static void hccast_hcar_hotplug_enumerate_device(int plug_type)
{
    libusb_device **devs;
    struct libusb_device_descriptor desc;
    int cnt;
    int ret;

    cnt = libusb_get_device_list(NULL, &devs);
    if (cnt > 0)
    {
        for (int i = 0; i < cnt; i++)
        {
            ret = libusb_get_device_descriptor(devs[i], &desc);
            if (ret != LIBUSB_SUCCESS)
            {
                hccast_log(LL_ERROR, "Error getting enumerate device descriptor\n");
                continue;
            }

            if ((plug_type == HCCAST_HCAR_DEV_TYPE_CP) && (VID_APPLE == desc.idVendor))
            {
                hccast_hcar_hotplug_func(NULL, devs[i], LIBUSB_HOTPLUG_EVENT_DEVICE_ARRIVED, NULL);
            }
            else if ((plug_type == HCCAST_HCAR_DEV_TYPE_AA) && hccast_hcar_hotplug_vendor_is_aa(desc.idVendor))
            {
                hccast_hcar_hotplug_func(NULL, devs[i], LIBUSB_HOTPLUG_EVENT_DEVICE_ARRIVED, NULL);
            }
        }

        libusb_free_device_list(devs, 1);
    }
}


int hccast_hcar_hotplug_start(hccast_hcar_dev_type_e type, hccast_hcar_hotplug_cb cb)
{
    if (!cb)
    {
        return -1;
    }

    pthread_mutex_lock(&g_hcar_hotplug_mutex);

    if (HCCAST_HCAR_DEV_TYPE_CP == type)
    {
        g_cp_plug_cb = cb;
        g_hotplug_reg |= HOTPLUG_REG_CP;
        if (g_hotplug_reg & HOTPLUG_REG_AA)
        {
            hccast_log(LL_NOTICE, "Hotplug already start by AA\n");
            hccast_hcar_hotplug_enumerate_device(HCCAST_HCAR_DEV_TYPE_CP);
            pthread_mutex_unlock(&g_hcar_hotplug_mutex);
            return 0;
        }
    }
    else if (HCCAST_HCAR_DEV_TYPE_AA == type)
    {
        g_aa_plug_cb = cb;
        g_hotplug_reg |= HOTPLUG_REG_AA;
        if (g_hotplug_reg & HOTPLUG_REG_CP)
        {
            hccast_log(LL_NOTICE, "Hotplug already start by CP\n");
            hccast_hcar_hotplug_enumerate_device(HCCAST_HCAR_DEV_TYPE_AA);
            pthread_mutex_unlock(&g_hcar_hotplug_mutex);
            return 0;
        }
    }
    else
    {
        pthread_mutex_unlock(&g_hcar_hotplug_mutex);
        return 0;
    }

    memset(g_hcar_udev, 0, sizeof(g_hcar_udev));
    g_hcar_msg_id = hccast_hcar_msg_create(256, sizeof(hcar_hotplug_msg_t));
    if (g_hcar_msg_id == HCAR_INVALID_MSG_ID)
    {
        hccast_log(LL_ERROR, "Hotplug msg create fail\n");
        pthread_mutex_unlock(&g_hcar_hotplug_mutex);
        return -1;
    }

    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, 0x2000);

    g_hcar_notify_run = 1;
    pthread_create(&g_hcar_notify_tid, &attr, (void*)hccast_hcar_hotplug_notify_thread, NULL);

    hccast_hcar_hotplug_libusb_init();

    g_hcar_process_run = 1;
    pthread_create(&g_hcar_process_tid, &attr, (void*)hccast_hcar_hotplug_process_thread, NULL);

    pthread_mutex_unlock(&g_hcar_hotplug_mutex);

    return 0;
}

int hccast_hcar_hotplug_stop(hccast_hcar_dev_type_e type)
{
    pthread_mutex_lock(&g_hcar_hotplug_mutex);

    if (HCCAST_HCAR_DEV_TYPE_CP == type)
    {
        g_cp_plug_cb = NULL;
        g_hotplug_reg &= ~HOTPLUG_REG_CP;
        if (g_hotplug_reg & HOTPLUG_REG_AA)
        {
            hccast_log(LL_NOTICE, "Hotplug also start by AA, don't stop\n");
            pthread_mutex_unlock(&g_hcar_hotplug_mutex);
            return 0;
        }
    }
    else if (HCCAST_HCAR_DEV_TYPE_AA == type)
    {
        g_aa_plug_cb = NULL;
        g_hotplug_reg &= ~HOTPLUG_REG_AA;
        if (g_hotplug_reg & HOTPLUG_REG_CP)
        {
            hccast_log(LL_NOTICE, "Hotplug also start by CP, don't stop\n");
            pthread_mutex_unlock(&g_hcar_hotplug_mutex);
            return 0;
        }
    }

    if (!g_hcar_process_run && g_hcar_process_tid == 0)
    {
        hccast_log(LL_NOTICE, "Hotplug already stopped, skipping\n");
        pthread_mutex_unlock(&g_hcar_hotplug_mutex);
        return 0;
    }

    hccast_log(LL_NOTICE, "Start hotplug deinit\n");

    g_hcar_process_run = 0;
    if (g_hcar_process_tid > 0)
    {
        pthread_join(g_hcar_process_tid, NULL);
        g_hcar_process_tid = 0;
    }

    libusb_hotplug_deregister_callback(NULL, g_hcar_hotplug_cb_hdl);
    hccast_hcar_hotplug_close_device();
    libusb_exit(NULL);

    g_hcar_notify_run = 0;
    if (g_hcar_notify_tid > 0)
    {
        pthread_join(g_hcar_notify_tid, NULL);
        g_hcar_notify_tid = 0;
    }

    if (g_hcar_msg_id != HCAR_INVALID_MSG_ID)
    {
        hccast_hcar_msg_delete(g_hcar_msg_id);
        g_hcar_msg_id = HCAR_INVALID_MSG_ID;
    }

    if ((1 == g_hcar_usb_port) || (2 == g_hcar_usb_port))
    {
        hccast_hcar_hotplug_reset_usb(g_hcar_usb_port);
    }

    pthread_mutex_unlock(&g_hcar_hotplug_mutex);

    return 0;
}

int hccast_hcar_hotplug_is_running(void)
{
    int running;

    pthread_mutex_lock(&g_hcar_hotplug_mutex);
    running = (g_hcar_process_run && g_hcar_process_tid > 0) ? 1 : 0;
    pthread_mutex_unlock(&g_hcar_hotplug_mutex);

    return running;
}
