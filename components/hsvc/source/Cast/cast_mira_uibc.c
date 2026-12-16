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
#include <hccast2/hccast_mira.h>
#include <hidalgo/hccast_hid.h>
#include <hsvc_property.h>
#include <hsvc_cast_hid.h>
#include <hsvc_cast_mira.h>
#include "cast_mira_uibc.h"
#include <hsvc_net_mgr.h>
#include "cast_hid.h"
#include <log_inner.h>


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
} GenericType;

typedef struct
{
	char *data;
	size_t dataLen;
	bool dataValid;
} UibcMessage;

typedef struct
{
	int sock;
	struct sockaddr_in remote;
	hccast_mira_cat_t cat; // no use
} UibcConn;

typedef struct {
	uint32_t tpWidth;
	uint32_t tpHeight;
	uint32_t tpHorInvert;
	uint32_t tpVertInvert;
	uint32_t screenRotate;
} HidDtsInfo;

static UibcConn g_uibcConn = { -1, HCCAST_MIRA_CAT_NONE };
static Identity g_castHidId = { INVALID_INDEX };
static Identity g_netMgrId = { INVALID_INDEX };

CastHidEventCallback g_funckeyFeed = NULL;

static const char *g_uibcGeneric2List[] = {
	"Galaxy",
	"Samsung",
	NULL
};

static bool UibcUseGenericPerContact(void)
{
	const char *peerName = hccast_wifi_mgr_p2p_get_peer_device_name();

	if (!peerName || peerName[0] == '\0')
		return false;

	for (int i = 0; g_uibcGeneric2List[i] != NULL; i++) {
		if (strcasestr(peerName, g_uibcGeneric2List[i]) != NULL) {
			hsvc_log(HSVC_LL_NOTICE, "UIBC Generic2: %s", peerName);
			return true;
		}
	}

	return false;
}

static const unsigned char g_kbdReportDesc[]  =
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

static const unsigned char g_mouseReportDesc[] =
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

static const unsigned char g_tpReportFeat[] =
{
	0x8, 0x5,
};

static unsigned char g_tpReportDesc[] =
{
	0x05, 0x0D, // Usage Page (Digitizer)
	0x09, 0x04, // Usage (Touch Screen)
	0xA1, 0x01, // Collection (Application)
	0x85, 0x02, //   Report ID (2)         ===>  1 byte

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

static const unsigned char g_funcKeyDesc[] =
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

static void DumpData(char *data, size_t len)
{
	if (!data || len == 0)
		return;

	printf("dump: ");
	for (int i = 0; i < len; i++) {
		printf(" %2.2x", (uint8_t)data[i]);
	}
	printf("\n");
}

static char **StrSplit(char *pStr, const char *pDelim, size_t *size)
{
	char **result    = 0;
	size_t count     = 0;
	char *tmp        = pStr;
	char *tmpStr     = NULL;
	char *lastComma = 0;

	asprintf(&tmpStr, "%s", pStr);

	/* Count how many elements will be extracted. */
	while (*tmp) {
		if (*pDelim == *tmp) {
			count++;
			lastComma = tmp;
		}
		tmp++;
	}

	/* Add space for trailing token. */
	count += lastComma < (pStr + strlen(pStr) - 1) ? 1 : 0;

	result = (char **)malloc(sizeof(char *) * count);

	if(size) *size = count;

	tmp = tmpStr = strdup(pStr);
	size_t idx  = 0;
	char *token;
	while ((token = strsep(&tmp, pDelim)) != NULL) {
		* (result + idx++) = strdup(token);
	}

	free(tmpStr);
	return result;
}

static void ReplaceBytes(unsigned char *array, int length, unsigned char *find, unsigned char *replace, int size)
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
static void CastHidTpResolutionAdjustDefault(short width, short height)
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
	ReplaceBytes(g_tpReportDesc, sizeof(g_tpReportDesc), find, replace, 3);

	/* Update Width Logical Maximum */
	find[0] = 0x26;
	find[1] = 0x80;
	find[2] = 0x07;
	replace[0] = find[0];
	replace[1] = width & 0xff;
	replace[2] = (width >> 8) & 0xff;
	ReplaceBytes(g_tpReportDesc, sizeof(g_tpReportDesc), find, replace, 3);


	/* Update Height Physical Maximum */
	find[0] = 0x46;
	find[1] = 0x38;
	find[2] = 0x04;
	replace[0] = find[0];
	replace[1] = height & 0xff;
	replace[2] = (height >> 8) & 0xff;
	ReplaceBytes(g_tpReportDesc, sizeof(g_tpReportDesc), find, replace, 3);


	/* Update Height Logical Maximum */
	find[0] = 0x26;
	find[1] = 0x38;
	find[2] = 0x04;
	replace[0] = find[0];
	replace[1] = height & 0xff;
	replace[2] = (height >> 8) & 0xff;
	ReplaceBytes(g_tpReportDesc, sizeof(g_tpReportDesc), find, replace, 3);

	return;
}

static int SendUibcMessage(UibcMessage *msg, int sockfd)
{
	size_t n = 0;
	ssize_t r = 0;
	int retries = 0;
	int maxRetries = 10;
	int backoffMs = 100;
	int maxBackoffMs = 10000;

	fd_set writeFds;
	struct timeval timeout = {0, 0};

	if (msg == NULL) {
		printf("uibc message is NULL\n");
		return -1;
	}

	do {
		FD_ZERO(&writeFds);
		FD_SET(sockfd, &writeFds);

		timeout.tv_sec = (backoffMs * (1 << retries) * 1000) / 1000000;
		timeout.tv_usec = (backoffMs * (1 << retries) * 1000) % 1000000;

		if (timeout.tv_usec > maxBackoffMs) {
			timeout.tv_usec = maxBackoffMs;
		}

		r = select(sockfd + 1, NULL, &writeFds, NULL, &timeout);
		if (r < 0) {
			if (errno == EINTR){
				continue;
			} else {
				printf("select SOCKET ERROR(%d)\n", errno);
				return -1;
			}
		}
		else if (r == 0) {
			if (retries > maxRetries) {
				printf("write max retries reached)\n");
				break;
			}

			retries++;
			continue;
		}

		r = write(sockfd, msg->data + n, msg->dataLen - n);
		if (r < 0) {
			if (errno == EINTR) {
				continue;
			} else {
				printf("write SOCKET ERROR(%ld/%d)\n", r, errno);
				return -1;
			}
		} else if (r == 0) {
			return 0;
		}
		else {
			n += r;
		}
	}
	while (n < msg->dataLen);

	return 0;
}

static void BuildGenericPacket(const unsigned char *inEventDesc, UibcMessage *msg)
{
	char* outData;
	int32_t typeId = 0;
	int32_t numberOfPointers = 0;
	size_t uibcBodyLen = 0;
	int32_t genericPacketLen = 0;
	int32_t temp = 0;
	size_t size = 0;

	char** splitStr = StrSplit((char*)inEventDesc, ",", &size);

	int offsetSplit = 0;
	typeId = atoi(*(splitStr + offsetSplit++));
	numberOfPointers = atoi(*(splitStr + offsetSplit++));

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
	for (int i = 0; i < numberOfPointers; i++) {
		int split_offset = offsetSplit + (i * 3);
		temp = atoi(*(splitStr + split_offset++));
		offset = offset_header + ( i * 5);
		outData[offset++] = temp & 0xFF;

		temp = atoi(*(splitStr + split_offset++));
		outData[offset++] = (temp >> 8) & 0xFF;
		outData[offset++] = temp & 0xFF;

		temp = atoi(*(splitStr + split_offset++));
		outData[offset++] = (temp >> 8) & 0xFF;
		outData[offset++] = temp & 0xFF;
	}

	for (int i = 0; i < size; i++) {
		free(*(splitStr + i));
	}
	free(splitStr);

	msg->dataValid = true;
	msg->data = outData;
	msg->dataLen = uibcBodyLen;
}

static UibcMessage BuildUibcGenericMessage(const char type, const unsigned char *pBuf, int bufLen)
{
	(void)bufLen;
	UibcMessage msg;
	msg.data = NULL;
	msg.dataLen = 0;
	msg.dataValid = false;

	switch(type)
	{
		case GENERIC_DOWN:
		case GENERIC_UP:
		case GENERIC_MOVE:
			BuildGenericPacket(pBuf, &msg);
			break;
		default:
			break;
	}

	return msg;
}

static int UibcGenericMessage2Send(int sock, const char type, const unsigned char *pBuf, int len)
{
	int ret = 0;
	UibcMessage msg = {0};

	if (sock > 0) {
		msg = BuildUibcGenericMessage(type, pBuf, len);
		if (msg.dataLen) {
			//DumpData(msg.data, msg.dataLen);
			ret = SendUibcMessage(&msg, sock);
			free(msg.data);
		}
	}

	return ret;
}

static void BuildHidPacket(HidType type, char usage, const unsigned char *pack, int packLen, UibcMessage *msg)
{
	size_t out_len = packLen + 9;   // 2 + 2 + 1 + 1 + 1 + 2 + (HIDC value)
	char *out = (char *)malloc(out_len);
	if (out == NULL) {
		printf("malloc error\n");
		return;
	}

	memset(out, 0, out_len);

	int offset = 0;
	// UIBC header Octets
	//Version (3 bits),T (1 bit),Reserved(8 bits),Input Category (4 bits)
	out[offset++] = 0x00; // 000 0 0000
	out[offset++] = 0x01; // 0000 0001 HIDC

	// Total Length 2 octets
	out[offset++] = (out_len >> 8) & 0xFF;   // first 8 bytes
	out[offset++] = out_len & 0xFF;          // last 8 bytes

	// HIDC Input Body Format
	out[offset++] = 1;       // InputPath,  USB
	out[offset++] = type;    // Type, mouse
	out[offset++] = usage;   // Usage, input report (0x0) or input report descriptor (0x1)

	// HIDC value Length, 2 octets
	out[offset++] = (packLen >> 8) & 0xFF;    // first 8 bytes
	out[offset++] = packLen & 0xFF;           //last 8 bytes

	// HIDC value
	for (int i = 0; i < packLen;)
		out[offset++] = pack[i++];

	msg->data = out;
	msg->dataValid = true;
	msg->dataLen = out_len;
}

static UibcMessage BuildUibcHidMessage(HidType type, char usage, const unsigned char *pBuf, int bufLen)
{
	UibcMessage msg;
	msg.data = NULL;
	msg.dataLen = 0;
	msg.dataValid = false;

	if (type >= HID_KEYBOARD && type <= HID_REMOTE_CONTROL)
		BuildHidPacket(type, usage, pBuf, bufLen, &msg);

	return msg;
}

static int UibcHidMessage2Send(int sock, const char type, char usage, const unsigned char *pBuf, int len)
{
	int ret = 0;
	UibcMessage msg = {0};

	if (sock > 0) {
		msg = BuildUibcHidMessage(type, usage, pBuf, len);
		if (msg.dataLen) {
			//DumpData(msg.data, msg.dataLen);
			ret = SendUibcMessage(&msg, sock);
			free(msg.data);
		}
	}

	return ret;
}

static int UibcHidMessageSend(HidType hidType, const unsigned char *report, int reportLen)
{
	int ret = 0;
	switch (hidType)
	{
		case HID_MOUSE:
		case HID_KEYBOARD:
		case HID_MULTI_TOUCH:
			ret = UibcHidMessage2Send(g_uibcConn.sock, hidType, 0, report, reportLen);
			break;
		default:
			printf("unsupported hid type!\n");
			break;
	}

	return ret;
}

static int UibcGenericMessageSend(GenericType type, const unsigned char *report, int reportLen)
{
	int ret = 0;
	switch (type)
	{
		case GENERIC_DOWN:
		case GENERIC_UP:
		case GENERIC_MOVE:
			ret = UibcGenericMessage2Send(g_uibcConn.sock, type, report, reportLen);
			break;
		case GENERIC_KEY_DOWN:
		case GENERIC_KEY_UP:
		case GENERIC_ZOOM:
		case GENERIC_VSCROLL:
		case GENERIC_HSCROLL:
		case GENERIC_ROTATE:
		default:
			printf("unsupported generic type (%d)!\n", type);
			break;
	}

	return ret;
}

static int UibcMessageSend(unsigned int type, char *data, unsigned int len)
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

	if (_cat == HCCAST_MIRA_CAT_GENERIC && GENERIC_DOWN == _type) {
		UibcGenericMessageSend(_type, (const unsigned char*)data, len);
	} else if (_cat == HCCAST_MIRA_CAT_HID && (HID_KEYBOARD == _type || HID_MOUSE == _type || HID_MULTI_TOUCH == _type)) {
		UibcHidMessageSend(_type, (const unsigned char*)data, len);
	} else if (HCCAST_HID_EVT_FUNCKEY == type) {
#ifdef CONFIG_HSVC_CAST_HID
		CastHidEventInqueue(type, data, len);
#endif
	}

	return 0;
}


static void *UibcCreateConnectionThread(void *arg)
{
	(void)arg;
	int sockfd = -1;
	int r;
	int opt;
	int timeout = 5;
	int cat = HCCAST_MIRA_CAT_HID;

	sockfd = socket(AF_INET, SOCK_STREAM, 0);
	if (sockfd < 0) {
		printf("ERROR opening socket\n");
		goto EXIT;
	}

	opt = 1;
	r = setsockopt(sockfd, IPPROTO_TCP, TCP_NODELAY, &opt, sizeof(opt));
	if (r < 0) {
		printf("ERROR set socket\n");
		goto EXIT;
	}

#ifdef __linux__ // lwip dont support TCP_QUICKACK
	r = setsockopt(sockfd, IPPROTO_TCP, TCP_QUICKACK, &opt, sizeof(opt));
	if (r < 0) {
		printf("ERROR set socket\n");
		goto EXIT;
	}
#endif

	int tos = (46 << 2);    // DSCP: EF PHB, ECN: Not-ECT
	// int tos = (56 << 2);    // DSCP: CS7, ECN: Not-ECT. CS7 > EF
	setsockopt(sockfd, IPPROTO_IP, IP_TOS, &tos, sizeof(tos));
#if 0
	if (g_netMgrId.serviceId == INVALID_INDEX) {
		g_netMgrId = SAMGR_GetIdentity(HSVC_NETMGR_SERVICE, NULL);
	}

	Request request = {0};                                                                                       
	request.msgId = HSVC_NETMGR_MSG_GET_NET_INFO;
	SAMGR_SendRequestSync((const Identity *)&g_netMgrId, &request, UibcGetNetInfoCallback);
#endif
	struct sockaddr_in remote;
	memset(&remote, 0, sizeof(remote));
	remote.sin_family = AF_INET;
	remote.sin_addr.s_addr = hccast_mira_get_ipaddr();
	remote.sin_port = htons(hccast_mira_uibc_get_port());

	int flags = fcntl(sockfd, F_GETFL, 0);
	if (flags == -1) {
		perror("fcntl get");
		goto EXIT;
	}

	if (fcntl(sockfd, F_SETFL, flags | O_NONBLOCK) == -1) {
		perror("fcntl set");
		goto EXIT;
	}

	do {
		cat = hccast_mira_uibc_get_supported(NULL);
		int ret = connect(sockfd, (struct sockaddr *)&remote, sizeof(remote));
		if (ret < 0) {
			if (errno == EINPROGRESS) {
				printf("uibc Connection in progress...\n");

				fd_set fdset;
				struct timeval tv;
				FD_ZERO(&fdset);
				FD_SET(sockfd, &fdset);
				tv.tv_sec = 1;
				tv.tv_usec = 0;

				ret = select(sockfd + 1, NULL, &fdset, NULL, &tv);
				if (ret > 0) {
					int so_error;
					socklen_t len = sizeof(so_error);

					if (getsockopt(sockfd, SOL_SOCKET, SO_ERROR, &so_error, &len) < 0) {
						perror("getsockopt");
						goto EXIT;
					}

					if (so_error == 0) {
						printf("uibc Connected successfully\n");
						break;
					} else {
						printf("uibc Connection failed: %s\n", strerror(so_error));
						//goto EXIT;
					}
				} else if (ret == 0) {
					if (timeout-- > 0) {
						continue;
					}

					printf("uibc Connection timed out\n");
					goto EXIT;
				} else {
					perror("select");
					goto EXIT;
				}
			} else {
				perror("connect");
				goto EXIT;
			}
		} else {
			printf("uibc Connected immediately\n");
			break;
		}
	} while (cat);

	g_uibcConn.sock = sockfd;

	if ((cat & HCCAST_MIRA_CAT_HID) == HCCAST_MIRA_CAT_HID) {
		int devCat = hccast_mira_uibc_get_device_cat(HID_MULTI_TOUCH);
		if (HCCAST_MIRA_CAT_HID == devCat) {
			UibcHidMessage2Send(sockfd, HID_MULTI_TOUCH, 1, g_tpReportDesc, sizeof(g_tpReportDesc));
			usleep(1000u);
			UibcHidMessage2Send(sockfd, HID_MULTI_TOUCH, 0, g_tpReportFeat, sizeof(g_tpReportFeat));
		}

		devCat = hccast_mira_uibc_get_device_cat(HID_MOUSE);
		if (HCCAST_MIRA_CAT_HID == devCat) {
			usleep(1000u);
			UibcHidMessage2Send(sockfd, HID_MOUSE, 1, g_mouseReportDesc, sizeof(g_mouseReportDesc));
		}

		devCat = hccast_mira_uibc_get_device_cat(HID_KEYBOARD);
		if (HCCAST_MIRA_CAT_HID == devCat) {
			usleep(1000u);
			UibcHidMessage2Send(sockfd, HID_KEYBOARD, 1, g_kbdReportDesc, sizeof(g_kbdReportDesc));
		}
		return NULL;
	}

	return NULL;

EXIT:
	if (sockfd > 0) close(sockfd);
	sockfd = -1;

	return NULL;
}

static int UibcConnDestroy()
{
	if (g_uibcConn.sock > 0) close(g_uibcConn.sock);
	g_uibcConn.sock = -1;

	return 0;
}

#ifdef __HCRTOS__
static void CastHidDtsInfoGet(HidDtsInfo *dtsInfo)
{
	int np;
	np = fdt_node_probe_by_path("/hcrtos/tp-info");
	if (np >= 0) {
		fdt_get_property_u_32_index(np, "width", 0, &dtsInfo->tpWidth);
		fdt_get_property_u_32_index(np, "height", 0, &dtsInfo->tpHeight);
	}
}
#else
static int GetDtsInt32(const char *path)
{
	int fd = open(path, O_RDONLY);
	int value = -1;
	if (fd >= 0) {
		uint8_t buf[4];
		if (read(fd, buf, 4) != 4) {
			close(fd);
			return value;
		}
		close(fd);
		value = (buf[0] & 0xff) << 24 | (buf[1] & 0xff) << 16 | (buf[2] & 0xff) << 8 | (buf[3] & 0xff);
	}
	return value;
}

static void CastHidDtsInfoGet(HidDtsInfo *dtsInfo)
{
	dtsInfo->tpWidth = GetDtsInt32("/proc/device-tree/tp-info/width");
	dtsInfo->tpHeight = GetDtsInt32("/proc/device-tree/tp-info/height");
}
#endif

int UibcHidEnable()
{
	pthread_t tid;
	pthread_attr_t attr;
	Request request = { 0 };
	HidDtsInfo dtsInfo = { 0 };
	HsvcCastHidStartServiceReq *req = NULL;

	CastHidDtsInfoGet(&dtsInfo);
	CastHidTpResolutionAdjustDefault(dtsInfo.tpWidth, dtsInfo.tpHeight);

	pthread_attr_init(&attr);
	pthread_attr_setstacksize(&attr, 0x2000);
	pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
	if (pthread_create(&tid, &attr, UibcCreateConnectionThread, NULL) != 0) {
		pthread_attr_destroy(&attr);
		return -1;
	}
	pthread_attr_destroy(&attr);

	g_castHidId = SAMGR_GetIdentity(HSVC_CAST_HID_SERVICE, NULL);

	req = (HsvcCastHidStartServiceReq *)malloc(sizeof(HsvcCastHidStartServiceReq));
	if (!req) 
		return -1;

	int cat = hccast_mira_uibc_get_device_cat(HID_MULTI_TOUCH);
	if (HCCAST_MIRA_CAT_GENERIC == cat) {
		req->channel = UibcUseGenericPerContact() ? HSVC_CAST_HID_CHANNEL_MIRA_UIBC_GENERIC2 :
					   HSVC_CAST_HID_CHANNEL_MIRA_UIBC_GENERIC;
	} else {
		req->channel = HSVC_CAST_HID_CHANNEL_MIRA_UIBC_HID;
	}
	req->svc = HSVC_CAST_HID_SERVICE_MIRA;
	req->evtCallback = UibcMessageSend;
	req->evtCallback2 = g_funckeyFeed;

	request.msgId = HSVC_CAST_HID_MSG_START_SERVICE;
	request.data = (void *)req;
	request.len = sizeof(*req);
	SAMGR_SendRequest((const Identity*)&g_castHidId, &request, NULL);

	return 0;
}

int UibcHidDisable()
{
	Request request = { 0 };
	UibcConnDestroy();

	request.msgId = HSVC_CAST_HID_MSG_STOP_SERVICE;
	SAMGR_SendRequest((const Identity*)&g_castHidId, &request, NULL);
	return 0;
}

int UibcFunckeyCallbackRegister(void* feed)
{
	g_funckeyFeed = (CastHidEventCallback)feed;
	return 0;
}
