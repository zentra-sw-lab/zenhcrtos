/**
 * @file bt_hid_host.h
 * @brief HID Host report callback registration (RTOS, no Linux uhid)
 *
 * When building with bta_hh_co_stub (no linux/uhid), the stack receives HID
 * reports but has nowhere to deliver them. Register a callback here so reports
 * are passed to the application.
 *
 * === Report parsing ===
 * Use sub_class and protocol_mode to decide how to parse report[]:
 *
 * 1) Boot Protocol (protocol_mode == BT_HID_HOST_PROTOCOL_MODE_BOOT):
 *    - sub_class BT_HID_HOST_SUBCLASS_KEYBOARD: len usually 8.
 *      report[0] = modifier (bit0=Left Ctrl, bit1=Left Shift, bit2=Left Alt,
 *                 bit3=Left GUI, bit4=Right Ctrl, ... bit7=Right GUI).
 *      report[1] = reserved (0).
 *      report[2..7] = key codes (0 = no key, 1-6 = keys held, max 6 keys).
 *      See USB HID Usage Tables "Keyboard/Keypad Page" for key code values.
 *    - sub_class BT_HID_HOST_SUBCLASS_POINTING: len 4 or 5.
 *      report[0] = buttons (bit0=Left, bit1=Right, bit2=Middle).
 *      report[1] = X delta (-127..127).
 *      report[2] = Y delta (-127..127).
 *      report[3] = wheel (optional, -127..127).
 *
 * 2) Report Protocol (protocol_mode == BT_HID_HOST_PROTOCOL_MODE_REPORT):
 *    Format is defined by the device's HID descriptor. Parse by report ID
 *    (if report[0] is report ID) and device-specific usage pages, or forward
 *    raw report to a HID parser / OS.
 */

#ifndef BT_HID_HOST_H
#define BT_HID_HOST_H

#include "bt_api_types.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Protocol mode: 0=Report, 1=Boot */
#define BT_HID_HOST_PROTOCOL_MODE_REPORT  0
#define BT_HID_HOST_PROTOCOL_MODE_BOOT    1

/** HID device subclass (from SDP / callback sub_class) */
#define BT_HID_HOST_SUBCLASS_NONE      0
#define BT_HID_HOST_SUBCLASS_KEYBOARD  1
#define BT_HID_HOST_SUBCLASS_POINTING  2  /* mouse, tablet, etc. */
#define BT_HID_HOST_SUBCLASS_COMBO    3   /* keyboard + pointing */

/** Boot keyboard modifier bits (report[0]) */
#define BT_HID_HOST_KBD_MOD_LCTRL   (1u << 0)
#define BT_HID_HOST_KBD_MOD_LSHIFT  (1u << 1)
#define BT_HID_HOST_KBD_MOD_LALT    (1u << 2)
#define BT_HID_HOST_KBD_MOD_LGUI    (1u << 3)
#define BT_HID_HOST_KBD_MOD_RCTRL   (1u << 4)
#define BT_HID_HOST_KBD_MOD_RSHIFT  (1u << 5)
#define BT_HID_HOST_KBD_MOD_RALT    (1u << 6)
#define BT_HID_HOST_KBD_MOD_RGUI    (1u << 7)

/** Boot mouse button bits (report[0]) */
#define BT_HID_HOST_MOUSE_BTN_LEFT   (1u << 0)
#define BT_HID_HOST_MOUSE_BTN_RIGHT  (1u << 1)
#define BT_HID_HOST_MOUSE_BTN_MIDDLE (1u << 2)

/**
 * @brief Callback for incoming HID report (keyboard/mouse/other input).
 * @param addr    Remote device address (read-only).
 * @param report  Report data (read-only, valid only during callback).
 * @param len     Report length in bytes.
 * @param protocol_mode  BT_HID_HOST_PROTOCOL_MODE_REPORT or BOOT.
 * @param sub_class      BT_HID_HOST_SUBCLASS_* (keyboard/mouse/combo).
 */
typedef void (*bt_hid_host_report_cb_t)(const bt_addr_t* addr,
                                        const uint8_t* report,
                                        uint16_t len,
                                        uint8_t protocol_mode,
                                        uint8_t sub_class);

/**
 * @brief Register callback for HID Host report data (RTOS stub only).
 * Pass NULL to unregister.
 */
void bt_hid_host_register_report_callback(bt_hid_host_report_cb_t cb);

#ifdef __cplusplus
}
#endif

#endif /* BT_HID_HOST_H */
