/**
 * @file bt_ble_hid_device.h
 * @brief BLE HID Device (HOGP Server) interface
 */

#ifndef BT_BLE_HID_DEVICE_H
#define BT_BLE_HID_DEVICE_H

#include "bt_api_types.h"

#ifdef __cplusplus
extern "C" {
#endif

/** HID Protocol Mode */
#define BT_BLE_HID_PROTOCOL_MODE_BOOT    0
#define BT_BLE_HID_PROTOCOL_MODE_REPORT  1

/**
 * @brief HID Device Configuration
 */
typedef struct {
    uint16_t vid;            /**< Vendor ID */
    uint16_t pid;            /**< Product ID */
    uint16_t version;        /**< Device Version */
    uint8_t device_subclass; /**< HID Device Subclass (e.g., Keyboard, Mouse) */
    uint8_t input_report_id; /**< HOGP Input Report Reference ID; 0xff = derive from Report Map */
} bt_ble_hid_config_t;

/**
 * @brief HID Output Report Callback
 * @param report Report data
 * @param length Report length
 */
typedef void (*bt_ble_hid_output_report_cb_t)(const uint8_t *report, uint16_t length);

/**
 * @brief Initialize BLE HID Device profile
 * @param config HID configuration
 * @return 0 on success, negative on failure
 */
int bt_ble_hid_init(const bt_ble_hid_config_t *config);

/**
 * @brief Reset BLE HID Device runtime state after the Bluetooth/GATT stack is torn down
 * @return 0 on success, negative on failure
 */
int bt_ble_hid_reset(void);

/**
 * @brief Set HID Report Descriptor
 * @param descriptor Raw report descriptor data
 * @param len Descriptor length
 * @return 0 on success, negative on failure
 */
int bt_ble_hid_set_report_descriptor(const uint8_t *descriptor, uint16_t len);

/**
 * @brief Update primary input Report Reference ID used for routing (after descriptor change).
 */
int bt_ble_hid_set_primary_input_report_id(uint8_t report_id);

/**
 * @brief Send HID Input Report (e.g., key press, mouse move)
 * @param report Report data buffer
 * @param len Report length
 * @return 0 on success, negative on failure
 */
int bt_ble_hid_send_input_report(const uint8_t *report, uint16_t len);

/**
 * @brief Send 8-byte boot keyboard report without a Report ID prefix
 * @param report Boot keyboard report data buffer
 * @param len Report length, must be 8
 * @return 0 on success, negative on failure
 */
int bt_ble_hid_send_boot_keyboard_report(const uint8_t *report, uint16_t len);

/**
 * @brief Register callback for HID Output Reports (e.g., Keyboard LEDs)
 * @param cb Callback function
 * @return 0 on success, negative on failure
 */
int bt_ble_hid_register_output_callback(bt_ble_hid_output_report_cb_t cb);

/**
 * @brief Return whether current HID configuration should be exposed as keyboard HOGP
 * @return true when current HID subclass is keyboard or combo, false otherwise
 */
bool bt_ble_hid_is_keyboard_mode(void);

#ifdef __cplusplus
}
#endif

#endif // BT_BLE_HID_DEVICE_H
