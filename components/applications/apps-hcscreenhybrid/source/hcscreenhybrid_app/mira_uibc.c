#include "app_config.h"

#ifdef MIRACAST_SUPPORT
#ifdef HID_SUPPORT
#include <stdio.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <sys/socket.h>
#include <arpa/inet.h>
#include <netinet/tcp.h>
#include <sys/socket.h>
#include <sys/unistd.h>
#include <netinet/in.h>
#include <unistd.h>
#include <fcntl.h>

#include <hccast/hccast_wifi_mgr.h>
#include <hccast/hccast_mira.h>
#include <hidalgo/hccast_hid.h>

#ifdef __HCRTOS__
#include <kernel/lib/fdt_api.h>
#endif

#include "usb_hid.h"
#include "cast_hid.h"

typedef enum
{
    GENERIC_NONE = -1,
    GENERIC_DOWN = 0,
    GENERIC_UP,
    GENERIC_MOVE,
    GENERIC_KEY_DOWN,
    GENERIC_KEY_UP,
    GENERIC_ZOOM,
    GENERIC_VSCROLL,
    GENERIC_HSCROLL,
    GENERIC_ROTATE,
} generic_type_e;

typedef struct
{
    char *data;
    size_t data_len;
    bool data_valid;
} uibc_message_t;

typedef struct
{
    int sock;
    hccast_mira_cat_t cat; // no use
} uibc_conn_t;

uibc_conn_t g_uibc_conn = {-1, HCCAST_MIRA_CAT_NONE};
cast_hid_event_feed g_funckey_feed = NULL;
static int g_uibc_enable = 0;

static const char *g_uibc_generic2_list[] =
{
    "Galaxy",
    "Samsung",
    NULL
};

static bool uibc_use_generic_per_contact(void)
{
    const char *peer_name = hccast_wifi_mgr_p2p_get_peer_device_name();

    if (!peer_name || peer_name[0] == '\0')
        return false;

    for (int i = 0; g_uibc_generic2_list[i] != NULL; i++)
    {
        if (strcasestr(peer_name, g_uibc_generic2_list[i]) != NULL)
        {
            printf("UIBC Generic2: %s\n", peer_name);
            return true;
        }
    }

    return false;
}

static const unsigned char g_kbd_report_desc[]  =
{
    0x05, 0x01,        // Usage Page (Generic Desktop Ctrls)
    0x09, 0x06,        // Usage (Keyboard)
    0xA1, 0x01,        // Collection (Application)
    0x05, 0x07,        //   Usage Page (Kbrd/Keypad)
    0x19, 0xE0,        //   Usage Minimum (0xE0)
    0x29, 0xE7,        //   Usage Maximum (0xE7)
    0x15, 0x00,        //   Logical Minimum (0)
    0x25, 0x01,        //   Logical Maximum (1)
    0x75, 0x01,        //   Report Size (1)
    0x95, 0x08,        //   Report Count (8)
    0x81, 0x02,        //   Input (Data,Var,Abs,No Wrap,Linear,Preferred State,No Null Position)
    0x95, 0x01,        //   Report Count (1)
    0x75, 0x08,        //   Report Size (8)
    0x81, 0x03,        //   Input (Const,Var,Abs,No Wrap,Linear,Preferred State,No Null Position)
    0x95, 0x05,        //   Report Count (5)
    0x75, 0x01,        //   Report Size (1)
    0x05, 0x08,        //   Usage Page (LEDs)
    0x19, 0x01,        //   Usage Minimum (Num Lock)
    0x29, 0x05,        //   Usage Maximum (Kana)
    0x91, 0x02,        //   Output (Data,Var,Abs,No Wrap,Linear,Preferred State,No Null Position,Non-volatile)
    0x95, 0x01,        //   Report Count (1)
    0x75, 0x03,        //   Report Size (3)
    0x91, 0x03,        //   Output (Const,Var,Abs,No Wrap,Linear,Preferred State,No Null Position,Non-volatile)
    0x95, 0x06,        //   Report Count (6)
    0x75, 0x08,        //   Report Size (8)
    0x15, 0x00,        //   Logical Minimum (0)
    0x25, 0x65,        //   Logical Maximum (101)
    0x05, 0x07,        //   Usage Page (Kbrd/Keypad)
    0x19, 0x00,        //   Usage Minimum (0x00)
    0x29, 0x65,        //   Usage Maximum (0x65)
    0x81, 0x00,        //   Input (Data,Array,Abs,No Wrap,Linear,Preferred State,No Null Position)
    0xC0,              // End Collection
    // 63 bytes
};

static const unsigned char g_mouse_report_desc[] =
{
    0x05, 0x01,        // Usage Page (Generic Desktop Ctrls)
    0x09, 0x02,        // Usage (Mouse)
    0xA1, 0x01,        // Collection (Application)
    0x09, 0x01,        //   Usage (Pointer)
    0xA1, 0x00,        //   Collection (Physical)
    0x05, 0x09,        //     Usage Page (Button)
    0x19, 0x01,        //     Usage Minimum (0x01)
    0x29, 0x03,        //     Usage Maximum (0x03)
    0x15, 0x00,        //     Logical Minimum (0)
    0x25, 0x01,        //     Logical Maximum (1)
    0x95, 0x03,        //     Report Count (3)
    0x75, 0x01,        //     Report Size (1)
    0x81, 0x02,        //     Input (Data,Var,Abs,No Wrap,Linear,Preferred State,No Null Position)
    0x95, 0x01,        //     Report Count (1)
    0x75, 0x05,        //     Report Size (5)
    0x81, 0x01,        //     Input (Const,Array,Abs,No Wrap,Linear,Preferred State,No Null Position)
    0x05, 0x01,        //     Usage Page (Generic Desktop Ctrls)
    0x09, 0x30,        //     Usage (X)
    0x09, 0x31,        //     Usage (Y)
    0x09, 0x38,        //     Usage (Wheel)
    0x15, 0x81,        //     Logical Minimum (-127)
    0x25, 0x7F,        //     Logical Maximum (127)
    0x75, 0x08,        //     Report Size (8)
    0x95, 0x03,        //     Report Count (3)
    0x81, 0x06,        //     Input (Data,Var,Rel,No Wrap,Linear,Preferred State,No Null Position)
    0xC0,              //   End Collection
    0xC0,              // End Collection
    // 52 bytes
};

static const unsigned char g_tp_report_feat0[] =
{
    0x8, 0x5,
};

static unsigned char g_tp_report_desc[] =
{
    0x05, 0x0D, // Usage Page (Digitizer)
    0x09, 0x04, // Usage (Touch Screen)
    0xA1, 0x01, // Collection (Application)
    0x85, 0x02, //   Report ID (2)       ===>  1 byte

    0x09, 0x22, //   Usage (Finger)
    0xA1, 0x02, //   Collection (Logical)
    0x09, 0x42, //     Usage (Tip Switch)
    0x15, 0x00, //     Logical Minimum (0)
    0x25, 0x01, //     Logical Maximum (1)
    0x75, 0x01, //     Report Size (1)
    0x95, 0x01, //     Report Count (1)
    0x81, 0x02, //     Input (Data,Var,Abs,No Wrap,Linear,Preferred State,No Null Position)
    0x09, 0x47, //     Usage (0x47  Touch Valid)
    0x81, 0x02, //     Input (Data,Var,Abs,No Wrap,Linear,Preferred State,No Null Position)
    0x95, 0x06, //     Report Count (6)      ===> byte 1 : bit[2:6] = 0
    0x81, 0x03, //     Input (Const,Var,Abs,No Wrap,Linear,Preferred State,No Null Position)
    0x75, 0x08, //     Report Size (8)
    0x09, 0x51, //     Usage (0x51  Contact Identifier)
    0x26, 0xFF, 0x00, //     Logical Maximum (255)
    0x95, 0x01, //     Report Count (1)      ===>  byte 2 (0x51)
    0x81, 0x02, //     Input (Data,Var,Abs,No Wrap,Linear,Preferred State,No Null Position)
    0x05, 0x01, //     Usage Page (Generic Desktop Ctrls)
    0x75, 0x10, //     Report Size (16)
    0x55, 0x0E, //     Unit Exponent (-2)
    0x65, 0x11, //     Unit (System: SI Linear, Length: Centimeter)

    0x09, 0x30, //     Usage (X)
    0x26, 0x80, 0x07,  //     Logical Maximum (1920)
    0x35, 0x00, //     Physical Minimum (0)
    0x46, 0x80, 0x07,  //     Physical Maximum (1920)
    0x81, 0x02, //     Input (Data,Var,Abs,No Wrap,Linear,Preferred State,No Null Position)
    0x46, 0x38, 0x04,  //     Physical Maximum (1080)
    0x09, 0x31, //     Usage (Y)
    0x26, 0x38, 0x04,  //     Logical Maximum (1080)
    0x81, 0x02, //     Input (Data,Var,Abs,No Wrap,Linear,Preferred State,No Null Position)
    0x05, 0x0D, //     Usage Page (Digitizer)
    0x95, 0x02, //     Report Count (2)
    0x75, 0x10, //     Report Size (16)
    0x09, 0x48, //     Usage (0x48  Width)
    0x09, 0x49, //     Usage (0x49  Height)
    0x81, 0x02, //     Input (Data,Var,Abs,No Wrap,Linear,Preferred State,No Null Position)
    0xC0, //   End Collection

    0x05, 0x0D, //   Usage Page (Digitizer)
    0x09, 0x22, //   Usage (Finger)
    0xA1, 0x02, //   Collection (Logical)
    0x09, 0x42, //     Usage (Tip Switch)
    0x15, 0x00, //     Logical Minimum (0)
    0x25, 0x01, //     Logical Maximum (1)
    0x75, 0x01, //     Report Size (1)
    0x95, 0x01, //     Report Count (1)
    0x81, 0x02, //     Input (Data,Var,Abs,No Wrap,Linear,Preferred State,No Null Position)
    0x09, 0x47, //     Usage (0x47)
    0x81, 0x02, //     Input (Data,Var,Abs,No Wrap,Linear,Preferred State,No Null Position)
    0x95, 0x06, //     Report Count (6)
    0x81, 0x03, //     Input (Const,Var,Abs,No Wrap,Linear,Preferred State,No Null Position)  // 1 byte
    0x75, 0x08, //     Report Size (8)
    0x09, 0x51, //     Usage (0x51)
    0x26, 0xFF, 0x00, //     Logical Maximum (255)
    0x95, 0x01, //     Report Count (1)
    0x81, 0x02, //     Input (Data,Var,Abs,No Wrap,Linear,Preferred State,No Null Position)  // 1 byte
    0x05, 0x01, //     Usage Page (Generic Desktop Ctrls)
    0x75, 0x10, //     Report Size (16)
    0x55, 0x0E, //     Unit Exponent (-2)
    0x65, 0x11, //     Unit (System: SI Linear, Length: Centimeter)
    0x09, 0x30, //     Usage (X)
    0x26, 0x80, 0x07,  //     Logical Maximum (1920)
    0x35, 0x00, //     Physical Minimum (0)
    0x46, 0x80, 0x07,  //     Physical Maximum (1920)
    0x81, 0x02, //     Input (Data,Var,Abs,No Wrap,Linear,Preferred State,No Null Position)  // 2 bytes
    0x46, 0x38, 0x04,  //     Physical Maximum (1080)
    0x09, 0x31, //     Usage (Y)
    0x26, 0x38, 0x04,  //     Logical Maximum (1080)
    0x81, 0x02, //     Input (Data,Var,Abs,No Wrap,Linear,Preferred State,No Null Position)    // 2 bytes
    0x05, 0x0D, //     Usage Page (Digitizer)
    0x95, 0x02, //     Report Count (2)
    0x75, 0x10, //     Report Size (16)
    0x09, 0x48, //     Usage (0x48)
    0x09, 0x49, //     Usage (0x49)
    0x81, 0x02, //     Input (Data,Var,Abs,No Wrap,Linear,Preferred State,No Null Position)   // 2 bytes
    0xC0, //   End Collection

    0x05, 0x0D, //   Usage Page (Digitizer)
    0x09, 0x22, //   Usage (Finger)
    0xA1, 0x02, //   Collection (Logical)
    0x09, 0x42, //     Usage (Tip Switch)
    0x15, 0x00, //     Logical Minimum (0)
    0x25, 0x01, //     Logical Maximum (1)
    0x75, 0x01, //     Report Size (1)
    0x95, 0x01, //     Report Count (1)
    0x81, 0x02, //     Input (Data,Var,Abs,No Wrap,Linear,Preferred State,No Null Position)
    0x09, 0x47, //     Usage (0x47)
    0x81, 0x02, //     Input (Data,Var,Abs,No Wrap,Linear,Preferred State,No Null Position)
    0x95, 0x06, //     Report Count (6)
    0x81, 0x03, //     Input (Const,Var,Abs,No Wrap,Linear,Preferred State,No Null Position)
    0x75, 0x08, //     Report Size (8)
    0x09, 0x51, //     Usage (0x51)
    0x26, 0xFF, 0x00, //     Logical Maximum (255)
    0x95, 0x01, //     Report Count (1)
    0x81, 0x02, //     Input (Data,Var,Abs,No Wrap,Linear,Preferred State,No Null Position)
    0x05, 0x01, //     Usage Page (Generic Desktop Ctrls)
    0x75, 0x10, //     Report Size (16)
    0x55, 0x0E, //     Unit Exponent (-2)
    0x65, 0x11, //     Unit (System: SI Linear, Length: Centimeter)
    0x09, 0x30, //     Usage (X)
    0x26, 0x80, 0x07,  //     Logical Maximum (1920)
    0x35, 0x00, //     Physical Minimum (0)
    0x46, 0x80, 0x07,  //     Physical Maximum (1920)
    0x81, 0x02, //     Input (Data,Var,Abs,No Wrap,Linear,Preferred State,No Null Position)
    0x46, 0x38, 0x04,  //     Physical Maximum (1080)
    0x09, 0x31, //     Usage (Y)
    0x26, 0x38, 0x04,  //     Logical Maximum (1080)
    0x81, 0x02, //     Input (Data,Var,Abs,No Wrap,Linear,Preferred State,No Null Position)
    0x05, 0x0D, //     Usage Page (Digitizer)
    0x95, 0x02, //     Report Count (2)
    0x75, 0x10, //     Report Size (16)
    0x09, 0x48, //     Usage (0x48)
    0x09, 0x49, //     Usage (0x49)
    0x81, 0x02, //     Input (Data,Var,Abs,No Wrap,Linear,Preferred State,No Null Position)
    0xC0, //   End Collection

    0x05, 0x0D, //   Usage Page (Digitizer)
    0x09, 0x22, //   Usage (Finger)
    0xA1, 0x02, //   Collection (Logical)
    0x09, 0x42, //     Usage (Tip Switch)
    0x15, 0x00, //     Logical Minimum (0)
    0x25, 0x01, //     Logical Maximum (1)
    0x75, 0x01, //     Report Size (1)
    0x95, 0x01, //     Report Count (1)
    0x81, 0x02, //     Input (Data,Var,Abs,No Wrap,Linear,Preferred State,No Null Position)
    0x09, 0x47, //     Usage (0x47)
    0x81, 0x02, //     Input (Data,Var,Abs,No Wrap,Linear,Preferred State,No Null Position)
    0x95, 0x06, //     Report Count (6)
    0x81, 0x03, //     Input (Const,Var,Abs,No Wrap,Linear,Preferred State,No Null Position)
    0x75, 0x08, //     Report Size (8)
    0x09, 0x51, //     Usage (0x51)
    0x26, 0xFF, 0x00, //     Logical Maximum (255)
    0x95, 0x01, //     Report Count (1)
    0x81, 0x02, //     Input (Data,Var,Abs,No Wrap,Linear,Preferred State,No Null Position)
    0x05, 0x01, //     Usage Page (Generic Desktop Ctrls)
    0x75, 0x10, //     Report Size (16)
    0x55, 0x0E, //     Unit Exponent (-2)
    0x65, 0x11, //     Unit (System: SI Linear, Length: Centimeter)
    0x09, 0x30, //     Usage (X)
    0x26, 0x80, 0x07,  //     Logical Maximum (1920)
    0x35, 0x00, //     Physical Minimum (0)
    0x46, 0x80, 0x07,  //     Physical Maximum (1920)
    0x81, 0x02, //     Input (Data,Var,Abs,No Wrap,Linear,Preferred State,No Null Position)
    0x46, 0x38, 0x04,  //     Physical Maximum (1080)
    0x09, 0x31, //     Usage (Y)
    0x26, 0x38, 0x04,  //     Logical Maximum (1080)
    0x81, 0x02, //     Input (Data,Var,Abs,No Wrap,Linear,Preferred State,No Null Position)
    0x05, 0x0D, //     Usage Page (Digitizer)
    0x95, 0x02, //     Report Count (2)
    0x75, 0x10, //     Report Size (16)
    0x09, 0x48, //     Usage (0x48)
    0x09, 0x49, //     Usage (0x49)
    0x81, 0x02, //     Input (Data,Var,Abs,No Wrap,Linear,Preferred State,No Null Position)
    0xC0, //   End Collection

    0x05, 0x0D, //   Usage Page (Digitizer)
    0x09, 0x22, //   Usage (Finger)
    0xA1, 0x02, //   Collection (Logical)
    0x09, 0x42, //     Usage (Tip Switch)
    0x15, 0x00, //     Logical Minimum (0)
    0x25, 0x01, //     Logical Maximum (1)
    0x75, 0x01, //     Report Size (1)
    0x95, 0x01, //     Report Count (1)
    0x81, 0x02, //     Input (Data,Var,Abs,No Wrap,Linear,Preferred State,No Null Position)
    0x09, 0x47, //     Usage (0x47)
    0x81, 0x02, //     Input (Data,Var,Abs,No Wrap,Linear,Preferred State,No Null Position)
    0x95, 0x06, //     Report Count (6)
    0x81, 0x03, //     Input (Const,Var,Abs,No Wrap,Linear,Preferred State,No Null Position)
    0x75, 0x08, //     Report Size (8)
    0x09, 0x51, //     Usage (0x51)
    0x26, 0xFF, 0x00, //     Logical Maximum (255)
    0x95, 0x01, //     Report Count (1)
    0x81, 0x02, //     Input (Data,Var,Abs,No Wrap,Linear,Preferred State,No Null Position)
    0x05, 0x01, //     Usage Page (Generic Desktop Ctrls)
    0x75, 0x10, //     Report Size (16)
    0x55, 0x0E, //     Unit Exponent (-2)
    0x65, 0x11, //     Unit (System: SI Linear, Length: Centimeter)
    0x09, 0x30, //     Usage (X)
    0x26, 0x80, 0x07,  //     Logical Maximum (1920)
    0x35, 0x00, //     Physical Minimum (0)
    0x46, 0x80, 0x07,  //     Physical Maximum (1920)
    0x81, 0x02, //     Input (Data,Var,Abs,No Wrap,Linear,Preferred State,No Null Position)
    0x46, 0x38, 0x04,  //     Physical Maximum (1080)
    0x09, 0x31, //     Usage (Y)
    0x26, 0x38, 0x04,  //     Logical Maximum (1080)
    0x81, 0x02, //     Input (Data,Var,Abs,No Wrap,Linear,Preferred State,No Null Position)
    0x05, 0x0D, //     Usage Page (Digitizer)
    0x95, 0x02, //     Report Count (2)
    0x75, 0x10, //     Report Size (16)
    0x09, 0x48, //     Usage (0x48)
    0x09, 0x49, //     Usage (0x49)
    0x81, 0x02, //     Input (Data,Var,Abs,No Wrap,Linear,Preferred State,No Null Position)
    0xC0, //   End Collection

    0x05, 0x0D, //   Usage Page (Digitizer)
    0x15, 0x00, //   Logical Minimum (0)
    0x27, 0xFF, 0xFF, 0x00, 0x00, //   Logical Maximum (65534)
    0x25, 0x0A, //   Logical Maximum (10)
    0x75, 0x08, //   Report Size (8)
    0x95, 0x01, //   Report Count (1)
    0x09, 0x54, //   Usage (0x54  Contact Count)
    0x81, 0x02, //   Input (Data,Var,Abs,No Wrap,Linear,Preferred State,No Null Position)  ==> 1 byte
    0x27, 0xFF, 0xFF, 0x00,
    0x00, //   Logical Maximum (65534)
    0x55, 0x0C, //   Unit Exponent (-4)
    0x66, 0x01, 0x10, //   Unit (System: SI Linear, Time: Seconds)
    0x75, 0x10, //   Report Size (16)
    0x09, 0x56, //   Usage (0x56  Scan Time)
    0x35, 0x00, //   Physical Minimum (0)
    0x47, 0xFF, 0xFF, 0x00, 0x00, //   Physical Maximum (65534)
    0x81, 0x02, //   Input (Data,Var,Abs,No Wrap,Linear,Preferred State,No Null Position)  ==> 2 byte

    0x85, 0x08, //   Report ID (8)
    0x09, 0x55, //   Usage (0x55)
    0x25, 0x14, //   Logical Maximum (20)
    0x75, 0x08, //   Report Size (8)
    0x95, 0x01, //   Report Count (1)
    0xB1, 0x02, //   Feature (Data,Var,Abs,No Wrap,Linear,Preferred State,No Null Position,Non-volatile)

    0x85, 0x0B, //   Report ID (11)
    0x06, 0x00, 0xFF, //   Usage Page (Vendor Defined 0xFF00)
    0x09, 0xC5, //   Usage (0xC5)
    0x15, 0x00, //   Logical Minimum (0)
    0x26, 0xFF, 0x00, //   Logical Maximum (255)
    0x75, 0x08, //   Report Size (8)
    0x96, 0x00, 0x01, //   Report Count (256)
    0xB1, 0x02, //   Feature (Data,Var,Abs,No Wrap,Linear,Preferred State,No Null Position,Non-volatile)
    0xC0, // End Collection

    // 480 bytes
};

static const unsigned char g_func_key[] =
{
    0x05, 0x0C,        // Usage Page (Consumer)
    0x09, 0x01,        // Usage (Consumer Control)
    0xA1, 0x01,        // Collection (Application)
    0x85, 0x02,        //   Report ID (2)
    0x15, 0x00,        //   Logical Minimum (0)
    0x25, 0x01,        //   Logical Maximum (1)
    0x75, 0x01,        //   Report Size (1)
    0x95, 0x01,        //   Report Count (1)
    0x09, 0x94,        //   Usage (Quit)
    0x81, 0x06,        //   Input (Data,Var,Rel,No Wrap,Linear,Preferred State,No Null Position)
    0x09, 0x95,        //   Usage (Help)
    0x81, 0x06,        //   Input (Data,Var,Rel,No Wrap,Linear,Preferred State,No Null Position)
    0x09, 0xEA,        //   Usage (Volume Decrement)
    0x81, 0x06,        //   Input (Data,Var,Rel,No Wrap,Linear,Preferred State,No Null Position)
    0x09, 0xE9,        //   Usage (Volume Increment)
    0x81, 0x06,        //   Input (Data,Var,Rel,No Wrap,Linear,Preferred State,No Null Position)
    0x09, 0xCB,        //   Usage (Tracking Decrement)
    0x81, 0x06,        //   Input (Data,Var,Rel,No Wrap,Linear,Preferred State,No Null Position)
    0x09, 0xCA,        //   Usage (Tracking Increment)
    0x81, 0x06,        //   Input (Data,Var,Rel,No Wrap,Linear,Preferred State,No Null Position)
    0x09, 0xB6,        //   Usage (Scan Previous Track)
    0x81, 0x06,        //   Input (Data,Var,Rel,No Wrap,Linear,Preferred State,No Null Position)
    0x09, 0xB5,        //   Usage (Scan Next Track)
    0x81, 0x06,        //   Input (Data,Var,Rel,No Wrap,Linear,Preferred State,No Null Position)
    0x09, 0xB1,        //   Usage (Pause)
    0x81, 0x06,        //   Input (Data,Var,Rel,No Wrap,Linear,Preferred State,No Null Position)
    0x09, 0xB0,        //   Usage (Play)
    0x81, 0x06,        //   Input (Data,Var,Rel,No Wrap,Linear,Preferred State,No Null Position)
    0x75, 0x01,        //   Report Size (1)
    0x95, 0x06,        //   Report Count (6)
    0x81, 0x07,        //   Input (Const,Var,Rel,No Wrap,Linear,Preferred State,No Null Position)
    0xC0,              // End Collection
};

static void dump_data(char *data, size_t len)
{
    if (!data || len == 0)
        return;

    printf("dump: ");
    for (int i = 0; i < len; i++)
    {
        printf(" %2.2x", (uint8_t)data[i]);
    }
    printf("\n");
}

static char **str_split(char *pStr, const char *pDelim, size_t *size)
{
    char **result    = 0;
    size_t count     = 0;
    char *tmp        = pStr;
    char *tmpStr     = NULL;
    char *last_comma = 0;

    asprintf(&tmpStr, "%s", pStr);

    /* Count how many elements will be extracted. */
    while (*tmp)
    {
        if (*pDelim == *tmp)
        {
            count++;
            last_comma = tmp;
        }
        tmp++;
    }

    /* Add space for trailing token. */
    count += last_comma < (pStr + strlen(pStr) - 1) ? 1 : 0;

    result = (char **)malloc(sizeof(char *) * count);

    if(size) *size = count;

    tmp = tmpStr = strdup(pStr);
    size_t idx  = 0;
    char *token;
    while ((token = strsep(&tmp, pDelim)) != NULL)
    {
        * (result + idx++) = strdup(token);
    }

    free(tmpStr);
    return result;
}

static void replace_bytes(unsigned char *array, int length, unsigned char *find, unsigned char *replace, int size)
{
    int i;
    for (i = 0; i <= length - size; i++) {
        if (memcmp(&array[i], find, size) == 0) {
            memcpy(&array[i], replace, size);
        }
    }
}

/* !If the width and height of the touch screen are equal,
please modify the variable value directly instead of using
this function to modify it */
static void cast_hid_tp_resolution_adjust_default(short width, short height)
{
    uint8_t find[3];
    uint8_t replace[3];

    /* Update Width Physical Maximum */
    find[0] = 0x46;
    find[1] = 0x80;
    find[2] = 0x07;
    replace[0] = find[0];
    replace[1] = width & 0xff;
    replace[2] = (width >> 8) & 0xff;
    replace_bytes(g_tp_report_desc, sizeof(g_tp_report_desc), find, replace, 3);

    /* Update Width Logical Maximum */
    find[0] = 0x26;
    find[1] = 0x80;
    find[2] = 0x07;
    replace[0] = find[0];
    replace[1] = width & 0xff;
    replace[2] = (width >> 8) & 0xff;
    replace_bytes(g_tp_report_desc, sizeof(g_tp_report_desc), find, replace, 3);


    /* Update Height Physical Maximum */
    find[0] = 0x46;
    find[1] = 0x38;
    find[2] = 0x04;
    replace[0] = find[0];
    replace[1] = height & 0xff;
    replace[2] = (height >> 8) & 0xff;
    replace_bytes(g_tp_report_desc, sizeof(g_tp_report_desc), find, replace, 3);


    /* Update Height Logical Maximum */
    find[0] = 0x26;
    find[1] = 0x38;
    find[2] = 0x04;
    replace[0] = find[0];
    replace[1] = height & 0xff;
    replace[2] = (height >> 8) & 0xff;
    replace_bytes(g_tp_report_desc, sizeof(g_tp_report_desc), find, replace, 3);

    return;
}

static int send_uibc_message(uibc_message_t *msg, int sockfd)
{
    size_t n = 0;
    ssize_t r = 0;
    int retries = 0;
    int max_retries = 10;
    int backoff_ms = 100;
    int max_backoff_ms = 10000;

    fd_set write_fds;
    struct timeval timeout = {0, 0};

    if (msg == NULL)
    {
        printf("uibc message is NULL\n");
        return -1;
    }

    do
    {
        FD_ZERO(&write_fds);
        FD_SET(sockfd, &write_fds);

        timeout.tv_sec = (backoff_ms * (1 << retries) * 1000) / 1000000;
        timeout.tv_usec = (backoff_ms * (1 << retries) * 1000) % 1000000;

        if (timeout.tv_usec > max_backoff_ms)
        {
            timeout.tv_usec = max_backoff_ms;
        }

        r = select(sockfd + 1, NULL, &write_fds, NULL, &timeout);
        if (r < 0)
        {
            if (errno == EINTR)
            {
                continue;
            }
            else
            {
                printf("select SOCKET ERROR(%d)\n", errno);
                return -1;
            }
        }
        else if (r == 0)
        {
            if (retries > max_retries)
            {
                printf("write max retries reached)\n");
                break;
            }

            retries++;
            continue;
        }

        r = write(sockfd, msg->data + n, msg->data_len - n);
        if (r < 0)
        {
            if (errno == EINTR)
            {
                continue;
            }
            else
            {
                printf("write SOCKET ERROR(%ld/%d)\n", r, errno);
                return -1;
            }
        }
        else if (r == 0)
        {
            return 0;
        }
        else
        {
            n += r;
        }
    }
    while (n < msg->data_len);

    return 0;
}

static void build_generic_packet(const unsigned char *inEventDesc, uibc_message_t *msg)
{
    char* outData;
    int32_t typeId = 0;
    int32_t numberOfPointers = 0;
    size_t uibcBodyLen = 0;
    int32_t genericPacketLen = 0;
    int32_t temp = 0;
    size_t size = 0;

    char** split_str = str_split((char*)inEventDesc, ",", &size);

    int offset_split = 0;
    typeId = atoi(*(split_str + offset_split++));
    numberOfPointers = atoi(*(split_str + offset_split++));

    genericPacketLen = numberOfPointers * 5 + 1;
    uibcBodyLen = genericPacketLen + 7; // Generic header length = 7
    /* Generic UIBC packets are padded to an even number of octets. */
    uibcBodyLen = (uibcBodyLen % 2 == 0) ? uibcBodyLen : (uibcBodyLen + 1);

    outData = (char*)malloc(uibcBodyLen);
    memset(outData, 0, uibcBodyLen);
    // UIBC header Octets
    int offset_header = 0;
    //Version (3 bits),T (1 bit),Reserved(8 bits),Input Category (4 bits)
    outData[offset_header++] = 0x00; // 000 0 0000
    outData[offset_header++] = 0x00; // 0000 0000

    //Length(16 bits)
    outData[offset_header++] = (uibcBodyLen >> 8) & 0xFF; // first 8 bytes
    outData[offset_header++] = uibcBodyLen & 0xFF; // last 8 bytes

    //Generic Input Body Format
    outData[offset_header++] = typeId & 0xFF; // type ID, 1 octet

    // Length, 2 octets
    outData[offset_header++] = (genericPacketLen >> 8) & 0xFF; // first 8 bytes
    outData[offset_header++] = genericPacketLen & 0xFF; //last 8 bytes

    // Number of pointers, 1 octet
    outData[offset_header++] = numberOfPointers & 0xFF;

    int offset = 0;
    for (int i = 0; i < numberOfPointers; i++)
    {
        int split_offset = offset_split + (i * 3);
        temp = atoi(*(split_str + split_offset++));
        offset = offset_header + ( i * 5);
        outData[offset++] = temp & 0xFF;

        temp = atoi(*(split_str + split_offset++));
        outData[offset++] = (temp >> 8) & 0xFF;
        outData[offset++] = temp & 0xFF;

        temp = atoi(*(split_str + split_offset++));
        outData[offset++] = (temp >> 8) & 0xFF;
        outData[offset++] = temp & 0xFF;
    }

    for (int i = 0; i < size; i++)
    {
        free(*(split_str + i));
    }
    free(split_str);

    msg->data_valid = true;
    msg->data = outData;
    msg->data_len = uibcBodyLen;
}

static uibc_message_t build_uibc_generic_message(const char type, const unsigned char *pBuf, int buf_len)
{
    (void)buf_len;
    uibc_message_t msg;
    msg.data = NULL;
    msg.data_len = 0;
    msg.data_valid = false;

    switch(type)
    {
        case GENERIC_DOWN:
        case GENERIC_UP:
        case GENERIC_MOVE:
            build_generic_packet(pBuf, &msg);
            break;
        default:
            break;
    }

    return msg;
}

static int uibc_generic_message2_send(int sock, const char type, const unsigned char *pBuf, int len)
{
    int ret = 0;
    uibc_message_t msg = {0};

    if (sock > 0)
    {
        msg = build_uibc_generic_message(type, pBuf, len);
        if (msg.data_len)
        {
            //dump_data(msg.data, msg.data_len);
            ret = send_uibc_message(&msg, sock);
            free(msg.data);
        }
    }

    return ret;
}

static void build_hidc_packet(hid_type_e type, char usage, const unsigned char *pack, int pack_len, uibc_message_t *msg)
{
    size_t out_len = pack_len + 9;   // 2 + 2 + 1 + 1 + 1 + 2 + (HIDC value)
    char *out = (char *)malloc(out_len);
    if (out == NULL)
    {
        printf("malloc error\n");
        return;
    }

    memset(out, 0, out_len);

    int offset = 0;
    // UIBC header Octets
    //Version (3 bits),T (1 bit),Reserved(8 bits),Input Category (4 bits)
    out[offset++] = 0x00; // 000 0 0000
    out[offset++] = 0x01; // 0000 0001 HIDC

    // Total Length 2 octetss
    out[offset++] = (out_len >> 8) & 0xFF;   // first 8 bytes
    out[offset++] = out_len & 0xFF;          // last 8 bytes

    // HIDC Input Body Format
    out[offset++] = 1;       // InputPath,  USB
    out[offset++] = type;    // Type, mouse
    out[offset++] = usage;   // Usage, input report (0x0) or input report descriptor (0x1)

    // HIDC value Length, 2 octetss
    out[offset++] = (pack_len >> 8) & 0xFF;    // first 8 bytes
    out[offset++] = pack_len & 0xFF;           //last 8 bytes

    // HIDC value
    for (int i = 0; i < pack_len;)
        out[offset++] = pack[i++];

    msg->data = out;
    msg->data_valid = true;
    msg->data_len = out_len;
}

static uibc_message_t build_uibc_hidc_message(hid_type_e type, char usage, const unsigned char *pBuf, int buf_len)
{
    uibc_message_t msg;
    msg.data = NULL;
    msg.data_len = 0;
    msg.data_valid = false;

    if (type >= HID_KEYBOARD && type <= HID_REMOTE_CONTROL)
        build_hidc_packet(type, usage, pBuf, buf_len, &msg);

    return msg;
}

static int uibc_hid_message2_send(int sock, const char type, char usage, const unsigned char *pBuf, int len)
{
    int ret = 0;
    uibc_message_t msg = {0};

    if (sock > 0)
    {
        msg = build_uibc_hidc_message(type, usage, pBuf, len);
        if (msg.data_len)
        {
            //dump_data(msg.data, msg.data_len);
            ret = send_uibc_message(&msg, sock);
            free(msg.data);
        }
    }

    return ret;
}

static int uibc_hid_message_send(hid_type_e hid_type, const unsigned char *report, int report_len)
{
    int ret = 0;
    switch (hid_type)
    {
        case HID_MOUSE:
        case HID_KEYBOARD:
        case HID_MULTI_TOUCH:
            ret = uibc_hid_message2_send(g_uibc_conn.sock, hid_type, 0, report, report_len);
            break;
        default:
            printf("unsupported hid type!\n");
            break;
    }

    return ret;
}

static int uibc_generic_message_send(generic_type_e gen_type, const unsigned char *report, int report_len)
{
    int ret = 0;
    switch (gen_type)
    {
        case GENERIC_DOWN:
        case GENERIC_UP:
        case GENERIC_MOVE:
            ret = uibc_generic_message2_send(g_uibc_conn.sock, gen_type, report, report_len);
            break;
        case GENERIC_KEY_DOWN:
        case GENERIC_KEY_UP:
        case GENERIC_ZOOM:
        case GENERIC_VSCROLL:
        case GENERIC_HSCROLL:
        case GENERIC_ROTATE:
        default:
            printf("unsupported generic type (%d)!\n", gen_type);
            break;
    }

    return ret;
}

static int uibc_message_send(unsigned int type, char *data, unsigned int len)
{
    int ret = 0, _type = -1, _cat = 0;
    switch (type)
    {
        case HCCAST_HID_EVT_TP_GENERIC:
            _type = GENERIC_DOWN;
            _cat = HCCAST_MIRA_CAT_GENERIC;
            break;
        case HCCAST_HID_EVT_KEYBOARD:
            _type = HID_KEYBOARD;
            _cat = HCCAST_MIRA_CAT_HID;
            break;
        case HCCAST_HID_EVT_MOUSE:
            _type = HID_MOUSE;
            _cat = HCCAST_MIRA_CAT_HID;
            break;
        case HCCAST_HID_EVT_TP_UIBC:
            _type = HID_MULTI_TOUCH;
            _cat = HCCAST_MIRA_CAT_HID;
            break;
        case HCCAST_HID_EVT_FUNCKEY:
            break;
        default:
            printf("unsupported evt type\n");
            return -1;
    }

    if (_cat == HCCAST_MIRA_CAT_GENERIC && GENERIC_DOWN == _type)
    {
        uibc_generic_message_send(_type, (const unsigned char*)data, len);
    }
    else if (_cat == HCCAST_MIRA_CAT_HID && (HID_KEYBOARD == _type || HID_MOUSE == _type || HID_MULTI_TOUCH == _type))
    {
        uibc_hid_message_send(_type, (const unsigned char*)data, len);
    }
    if (HCCAST_HID_EVT_FUNCKEY == type)
    {
        g_funckey_feed(type, data, len);
    }

    return 0;
}

static void *uibc_conn_create(void *arg)
{
    (void)arg;
    int sockfd = -1;
    int r;
    int opt_sw;
    int timeout = 5;
    int cat = HCCAST_MIRA_CAT_HID;

    sockfd = socket(AF_INET, SOCK_STREAM, 0);
    if (sockfd < 0)
    {
        printf("ERROR opening socket\n");
        goto EXIT;
    }

    opt_sw = 1;
    r = setsockopt(sockfd, IPPROTO_TCP, TCP_NODELAY, &opt_sw, sizeof(opt_sw));
    if (r < 0)
    {
        printf("ERROR set socket\n");
        goto EXIT;
    }

#ifdef __linux__ // lwip dont support TCP_QUICKACK
    r = setsockopt(sockfd, IPPROTO_TCP, TCP_QUICKACK, &opt_sw, sizeof(opt_sw));
    if (r < 0)
    {
        printf("ERROR set socket\n");
        goto EXIT;
    }
#endif

    int tos = (46 << 2);    // DSCP: EF PHB, ECN: Not-ECT
    // int tos = (56 << 2);    // DSCP: CS7, ECN: Not-ECT. CS7 > EF
    setsockopt(sockfd, IPPROTO_IP, IP_TOS, &tos, sizeof(tos));

    struct sockaddr_in remote;
    memset(&remote, 0, sizeof(remote));
    remote.sin_family = AF_INET;
    //remote.sin_addr.s_addr = inet_addr(ip);
    remote.sin_addr.s_addr = hccast_wifi_mgr_p2p_get_ip();
    remote.sin_port = htons(hccast_mira_uibc_get_port());

    int flags = fcntl(sockfd, F_GETFL, 0);
    if (flags == -1)
    {
        perror("fcntl get");
        goto EXIT;
    }

    if (fcntl(sockfd, F_SETFL, flags | O_NONBLOCK) == -1)
    {
        perror("fcntl set");
        goto EXIT;
    }

    do
    {
        cat = hccast_mira_uibc_get_supported(NULL);
        int ret = connect(sockfd, (struct sockaddr *)&remote, sizeof(remote));
        if (ret < 0)
        {
            if (errno == EINPROGRESS)
            {
                printf("uibc Connection in progress...\n");

                fd_set fdset;
                struct timeval tv;
                FD_ZERO(&fdset);
                FD_SET(sockfd, &fdset);
                tv.tv_sec = 1;
                tv.tv_usec = 0;

                ret = select(sockfd + 1, NULL, &fdset, NULL, &tv);
                if (ret > 0)
                {
                    int so_error;
                    socklen_t len = sizeof(so_error);

                    if (getsockopt(sockfd, SOL_SOCKET, SO_ERROR, &so_error, &len) < 0)
                    {
                        perror("getsockopt");
                        goto EXIT;
                    }

                    if (so_error == 0)
                    {
                        printf("uibc Connected successfully\n");
                        break;
                    }
                    else
                    {
                        printf("uibc Connection failed: %s\n", strerror(so_error));
                        //goto EXIT;
                    }
                }
                else if (ret == 0)
                {
                    if (timeout-- > 0)
                    {
                        continue;
                    }

                    printf("uibc Connection timed out\n");
                    goto EXIT;
                }
                else
                {
                    perror("select");
                    goto EXIT;
                }
            }
            else
            {
                perror("connect");
                goto EXIT;
            }
        }
        else
        {
            printf("uibc Connected immediately\n");
            break;
        }
    }
    while (cat);

    g_uibc_conn.sock = sockfd;

    if ((cat & HCCAST_MIRA_CAT_HID) == HCCAST_MIRA_CAT_HID)
    {
        int dev_cat = hccast_mira_uibc_get_device_cat(HID_MULTI_TOUCH);
        if (HCCAST_MIRA_CAT_HID == dev_cat)
        {
            uibc_hid_message2_send(sockfd, HID_MULTI_TOUCH, 1, g_tp_report_desc, sizeof(g_tp_report_desc));
            usleep(1000u);
            uibc_hid_message2_send(sockfd, HID_MULTI_TOUCH, 0, g_tp_report_feat0, sizeof(g_tp_report_feat0));
        }

        dev_cat = hccast_mira_uibc_get_device_cat(HID_MOUSE);
        if (HCCAST_MIRA_CAT_HID == dev_cat)
        {
            usleep(1000u);
            uibc_hid_message2_send(sockfd, HID_MOUSE, 1, g_mouse_report_desc, sizeof(g_mouse_report_desc));
        }

        dev_cat = hccast_mira_uibc_get_device_cat(HID_KEYBOARD);
        if (HCCAST_MIRA_CAT_HID == dev_cat)
        {
            usleep(1000u);
            uibc_hid_message2_send(sockfd, HID_KEYBOARD, 1, g_kbd_report_desc, sizeof(g_kbd_report_desc));
            // kdb or func key
            //uibc_hid_message2_send(sockfd, HID_KEYBOARD, 1, g_func_key, sizeof(g_func_key));
        }
        return NULL;
    }

    return NULL;

EXIT:
    if (sockfd > 0) close(sockfd);
    sockfd = -1;

    return NULL;
}

static int uibc_conn_destroy()
{
    if (g_uibc_conn.sock > 0) close(g_uibc_conn.sock);
    g_uibc_conn.sock = -1;

    return 0;
}

int uibc_hid_enable()
{
    if (g_uibc_enable)
        return -1;

#ifdef __HCRTOS__
    int np = fdt_node_probe_by_path("/hcrtos/tp-info");
    if (np >= 0)
    {
        unsigned int width = 1280, height = 800;
        fdt_get_property_u_32_index(np, "width", 0, &width);
        fdt_get_property_u_32_index(np, "height", 0, &height);

        cast_hid_tp_resolution_adjust_default(width, height);
    }
#endif

    pthread_t tid;
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, 0x2000);
    pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
    if (pthread_create(&tid, &attr, uibc_conn_create, NULL) != 0)
    {
        pthread_attr_destroy(&attr);
        return -1;
    }
    pthread_attr_destroy(&attr);

    int cat = hccast_mira_uibc_get_device_cat(HID_MULTI_TOUCH);
    if (HCCAST_MIRA_CAT_GENERIC == cat)
    {
        cast_hid_type_e hid_type = uibc_use_generic_per_contact() ? CAST_HID_TYPE_TP_GENERIC2 : CAST_HID_TYPE_TP_GENERIC;

        cast_hid_start(CAST_HID_SVC_TYPE_MIRA, hid_type, CAST_HID_CHANNEL_UIBC, uibc_message_send);
    }
    else
    {
        cast_hid_start(CAST_HID_SVC_TYPE_MIRA, CAST_HID_TYPE_TP_NORMAL, CAST_HID_CHANNEL_UIBC, uibc_message_send);
    }
    g_uibc_enable = 1;

    return 0;
}

int uibc_hid_disable()
{
    if (!g_uibc_enable)
        return -1;
    uibc_conn_destroy();
    cast_hid_stop();
    g_uibc_enable = 0;
    return 0;
}

int uibc_funckey_callback_register(void* feed)
{
    g_funckey_feed = (cast_hid_event_feed)feed;
    return 0;
}
#endif
#endif
