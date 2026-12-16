#ifndef __HCCAST_HID_H__
#define __HCCAST_HID_H__

#include <hcuapi/input.h>

#define HCCAST_HID_DESC_KBD_MOUSE       (1)
#define HCCAST_HID_DESC_GROUP           (2)

typedef enum
{
    HCCAST_HID_FEATURE_KEY_MOUSE = 1,
    HCCAST_HID_FEATURE_TOUCH_SINGLE,
    HCCAST_HID_FEATURE_TOUCH_MULTI,
} hccast_hid_feature_e;

typedef enum
{
    HCCAST_HID_SERV_IUM = 1,
    HCCAST_HID_SERV_AUM,
    HCCAST_HID_SERV_ICAR,
    HCCAST_HID_SERV_AIR,
    HCCAST_HID_SERV_MIRA,   // Coordinates include black borders
    HCCAST_HID_SERV_MIRA2,  // Coordinates do not include black borders
} hccast_hid_serv_type_e;

typedef enum
{
    HCCAST_HID_TP_MULTI = 1,
    HCCAST_HID_TP_UIBC,
    HCCAST_HID_TP_GENERIC,
    HCCAST_HID_TP_GENERIC2, // Galaxy
    HCCAST_HID_TP_ICAR,
    HCCAST_HID_TP_ACAR,
} hccast_hid_tp_type_e;

typedef enum
{
    HCCAST_HID_EVT_MOUSE = 1,
    HCCAST_HID_EVT_KEYBOARD,
    HCCAST_HID_EVT_FUNCKEY,
    HCCAST_HID_EVT_TP_UIBC,
    HCCAST_HID_EVT_TP_GENERIC,
    HCCAST_HID_EVT_TP_ICAR,
    HCCAST_HID_EVT_TP_MULTI,
    HCCAST_HID_EVT_TP_INVALID,
    HCCAST_HID_EVT_TPM_INVALID,
} hccast_hid_report_evt_e;

typedef enum
{
    HCCAST_HID_CONSUMER_EVT_QUIT = 1,
    HCCAST_HID_CONSUMER_EVT_HELP,
    HCCAST_HID_CONSUMER_EVT_VOLUME_DOWN,
    HCCAST_HID_CONSUMER_EVT_VOLUME_UP,
    HCCAST_HID_CONSUMER_EVT_TRACK_DEC,
    HCCAST_HID_CONSUMER_EVT_TRACK_INC,
    HCCAST_HID_CONSUMER_EVT_SCAN_PREV,
    HCCAST_HID_CONSUMER_EVT_SCAN_NEXT,
    HCCAST_HID_CONSUMER_EVT_PAUSE,
    HCCAST_HID_CONSUMER_EVT_PLAY,
    HCCAST_HID_CONSUMER_EVT_ZOOM_IN,
    HCCAST_HID_CONSUMER_EVT_ZOOM_OUT,
    HCCAST_HID_CONSUMER_EVT_VCR_PLUS,
    HCCAST_HID_CONSUMER_EVT_MODE_STEP,
    HCCAST_HID_CONSUMER_EVT_HOME,
    HCCAST_HID_CONSUMER_EVT_MENU,
    HCCAST_HID_CONSUMER_EVT_ZOOM_IN2,       // simulate
    HCCAST_HID_CONSUMER_EVT_ZOOM_OUT2,      // simulate
} hccast_hid_funckey_e;

typedef struct
{
    hccast_hid_tp_type_e tp_type;
    unsigned int tp_width;
    unsigned int tp_height;
    unsigned int tp_h_inv;
    unsigned int tp_v_inv;
    unsigned int scr_rotate;
    unsigned int no_convert;
    unsigned int bypass;
} hccast_hid_tp_info_t;

typedef struct
{
    unsigned short w;
    unsigned short h;
    unsigned short src_w;
    unsigned short src_h;
    unsigned int full_screen;
    unsigned int cast_type;
    unsigned int rotate;
    unsigned int flip;
} hccast_hid_video_info_t;

typedef struct
{
    unsigned short cut_x;
    unsigned short cut_y;
    unsigned short cut_w;
    unsigned short cut_h;
    unsigned short src_w;
    unsigned short src_h;
    unsigned int enable;
} hccast_hid_video_cut_info_t;

typedef struct
{
    int enable;          // 1: Enable ignore area sorting, 0: Disable
    unsigned int x;      // Ignore area start X coordinate
    unsigned int y;      // Ignore area start Y coordinate
    unsigned int w;      // Ignore area width
    unsigned int h;      // Ignore area height
} hccast_hid_ignore_area_t;

typedef int (*hccast_hid_event_cb)(hccast_hid_report_evt_e, char *, unsigned int);

// sf_type: 0 - spi-nor; 1 - spi-nand.
int hccast_hid_init(hccast_hid_feature_e feature, hccast_hid_event_cb evt_cb,
                    unsigned int sf_type, unsigned int sf_addr);
int hccast_hid_start(hccast_hid_serv_type_e serv_type, hccast_hid_event_cb evt_cb);
int hccast_hid_stop(void);
int hccast_hid_is_started(void);
int hccast_hid_tp_init(hccast_hid_tp_info_t *arg);
int hccast_hid_ignore_area_set(hccast_hid_ignore_area_t *area);
int hccast_hid_desc_append(int desc_type, char *data, int len);

int hccast_hid_video_info_set(hccast_hid_video_info_t *video_info);
int hccast_hid_video_invert_set(unsigned int x_invert, unsigned int y_invert);
int hccast_hid_video_cut_info_set(hccast_hid_video_cut_info_t *video_cut_info);

int hccast_hid_tp_feed(struct input_event *event);
int hccast_hid_kbd_feed(struct input_event *event);
int hccast_hid_mouse_feed(struct input_event *event);
int hccast_hid_funckey_feed(hccast_hid_funckey_e evt, int status);

#endif
