#include <stdio.h>
#ifdef __linux__
#include <termios.h>
#include <signal.h>
#include "../console.h"
#include <linux/input.h>
#else
#include <hcuapi/input.h>
#include <kernel/lib/console.h>
#include <kernel/lib/fdt_api.h>

#include <kernel/drivers/hcusb.h>
#include <kernel/notify.h>
#include <linux/notifier.h>
#include <hcuapi/sys-blocking-notify.h>
#endif
#include <fcntl.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include <hidalgo/hccast_hid.h>

static int g_slave_fd = -1;
static int g_slave_hpd_enable = 0;

static int hid_event_feed(unsigned int type, char *data, unsigned int len)
{
    if (type == HCCAST_HID_EVT_MOUSE || type == HCCAST_HID_EVT_TP_MULTI ||
        type == HCCAST_HID_EVT_FUNCKEY || type == HCCAST_HID_EVT_KEYBOARD)
    {
        if (g_slave_fd >= 0)
        {
#if 0
            printf("hid_msg");
            for(int i = 0; i < (int)len; i++)
            {
                printf(" %02x", (uint8_t)data[i]);
            }
            printf("\n");
#endif
            write(g_slave_fd, data, len);
        }
    }
    return 0;
}

#ifdef __HCRTOS__

static int hid_start(hccast_hid_serv_type_e svc_type, hccast_hid_event_cb evt_feed_cb)
{
    int np;
    int ret = 0;
    unsigned int rotate = 0;
    hccast_hid_tp_info_t arg = {0};
    hccast_hid_serv_type_e serv_type = 0;
    hccast_hid_event_cb hid_evt_cb = evt_feed_cb;

#ifdef __HCRTOS__
    np = fdt_node_probe_by_path("/hcrtos/tp-info");
    if (np >= 0)
    {
        fdt_get_property_u_32_index(np, "width", 0, &arg.tp_width);
        fdt_get_property_u_32_index(np, "height", 0, &arg.tp_height);
        fdt_get_property_u_32_index(np, "h-invert", 0, &arg.tp_h_inv);
        fdt_get_property_u_32_index(np, "v-invert", 0, &arg.tp_v_inv);
        printf("TP info (%dx%d) %d %d\n", arg.tp_width, arg.tp_height, arg.tp_h_inv, arg.tp_v_inv);
    }

    np = fdt_node_probe_by_path("/hcrtos/rotate");
    if (np >= 0)
    {
        fdt_get_property_u_32_index(np, "rotate", 0, &rotate);
        arg.scr_rotate = rotate / 90;
    }
#else
    arg.tp_width = api_dts_uint32_get("/proc/device-tree/tp-info/width");
    arg.tp_height = api_dts_uint32_get("/proc/device-tree/tp-info/height");
    arg.tp_h_inv = api_dts_uint32_get("/proc/device-tree/tp-info/h-invert");
    arg.tp_v_inv = api_dts_uint32_get("/proc/device-tree/tp-info/v-invert");
    arg.scr_rotate = api_dts_uint32_get("/proc/device-tree/hcrtos/rotate/rotate");
    arg.scr_rotate /= 90;
    printf("TP info (%dx%d) %d %d\n", arg.tp_width, arg.tp_height, arg.tp_h_inv, arg.tp_v_inv);
#endif

    serv_type = svc_type;
    arg.tp_type = HCCAST_HID_TP_MULTI;

    hccast_hid_start(serv_type, hid_evt_cb);
// #if defined(HID_SINGLE_TOUCH_SUPPORT) || defined(HID_MULTI_TOUCH_SUPPORT)
#if 1
    hccast_hid_tp_init(&arg);
#endif

    // hos
    // CastHidInputInit();
    // no hos
    // hc_evdev_event_cb_register(api_touchpad_evdev_handle_get(), _cast_hid_feed_tp, NULL);

    return 0;
}

static int hid_video_info_set(void)
{
    hccast_hid_video_info_t hid_video_info = {0};
    hid_video_info.w = 480;
    hid_video_info.h = 1080;
    hid_video_info.cast_type = HCCAST_HID_SERV_AUM;
    hid_video_info.full_screen = 0;
    hid_video_info.rotate = 0;
    hid_video_info.flip = 0;
    hccast_hid_video_info_set(&hid_video_info);

    return 0;
}

static int hid_stop(void)
{
    hccast_hid_stop();

    return 0;
}

static int slave_hotplug_notify(struct notifier_block *self, unsigned long action, void *dev)
{
    (void)self;
    struct removable_notify_info *info = (struct removable_notify_info *)dev;

    switch (action)
    {
        case USB_GADGET_NOTIFY_CONNECT:
            printf("Gadget plugin (%s)\n", info->devname);
            hid_start(HCCAST_HID_SERV_AUM, hid_event_feed);
            hid_video_info_set();
            break;
        case USB_GADGET_NOTIFY_DISCONNECT:
            printf("Gadget plugout (%s)\n", info->devname);
            hid_stop();
            break;
        default:
            break;
    }
}

static struct notifier_block slave_hotplug_nb =
{
    .notifier_call = slave_hotplug_notify,
};

static int slave_gadget_init(unsigned char usb_port, const char *udc_name)
{
    if (!g_slave_hpd_enable)
    {
        sys_register_notify(&slave_hotplug_nb);
        g_slave_hpd_enable = 1;
    }

    hcusb_set_mode(usb_port, MUSB_PERIPHERAL);
    printf("Init gadget [%d: %s] -> usb\n", usb_port, udc_name);
    hcusb_gadget_hidg_tp_specified_init(udc_name);

    g_slave_fd = open("/dev/hidg-tp", O_RDWR);
    if (g_slave_fd < 0)
    {
        printf("Device open error");
        return -1;
    }

    return 0;
}

int slave_detect_stop(void)
{
    if (g_slave_hpd_enable)
    {
        sys_unregister_notify(&slave_hotplug_nb);
        g_slave_hpd_enable = 0;
    }

    return 0;
}

int slave_gadget_deinit(unsigned char usb_port)
{
    close(g_slave_fd);

    slave_detect_stop();
    hcusb_gadget_hidg_tp_deinit();
    hcusb_set_mode(usb_port, MUSB_HOST);

    return 0;
}

static int usb_hid_exam_init(int argc, char *argv[])
{
    (void)argc;
    (void)argv;
    slave_gadget_init(1, get_udc_name(USB_PORT_1));
    // slave_gadget_init(0, get_udc_name(USB_PORT_0));
}

static int usb_hid_exam_deinit(int argc, char *argv[])
{
    (void)argc;
    (void)argv;
    slave_gadget_deinit(1);
    // slave_gadget_deinit(0);
}

CONSOLE_CMD(hudi_usb_hid, NULL, NULL, CONSOLE_CMD_MODE_SELF, "enter hudi usb hid test");
CONSOLE_CMD(init, "hudi_usb_hid", usb_hid_exam_init, CONSOLE_CMD_MODE_SELF, "hudi usb hid test init");
CONSOLE_CMD(deinit, "hudi_usb_hid", usb_hid_exam_deinit, CONSOLE_CMD_MODE_SELF, "hudi usb hid test deinit");
#endif
