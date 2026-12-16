/**
 * @file bt_ble_gatt_server.h
 * @brief BLE GATT Server interface
 */

#ifndef BT_BLE_GATT_SERVER_H
#define BT_BLE_GATT_SERVER_H

// Include bt_api_types.h for type definitions
// Note: Do not include hardware/bluetooth.h here - it should only be included in .cc files
#include "bt_api_types.h"
#include <stddef.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief GATT characteristic properties
 */
#define BT_GATT_CHAR_PROP_READ           0x02
#define BT_GATT_CHAR_PROP_WRITE           0x08
#define BT_GATT_CHAR_PROP_NOTIFY          0x10
#define BT_GATT_CHAR_PROP_INDICATE        0x20
#define BT_GATT_CHAR_PROP_WRITE_NO_RESP   0x04

/**
 * @brief GATT permissions (must match stack gatt_api.h GATT_PERM_* bit layout)
 * Stack: READ=bit0, READ_ENCRYPTED=bit1, READ_ENC_MITM=bit2;
 *        WRITE=bit4, WRITE_ENCRYPTED=bit5, WRITE_ENC_MITM=bit6.
 */
#define BT_GATT_PERM_READ                 0x01
#define BT_GATT_PERM_READ_ENCRYPTED       0x02   /* encrypted only, no MITM */
#define BT_GATT_PERM_READ_ENC_MITM        0x04   /* encrypted + MITM required */
#define BT_GATT_PERM_WRITE                0x10   /* stack bit 4 */
#define BT_GATT_PERM_WRITE_ENCRYPTED      0x20   /* stack bit 5 */
#define BT_GATT_PERM_WRITE_ENC_MITM       0x40   /* stack bit 6 */

/**
 * @brief GATT characteristic definition
 */
typedef struct {
    uint16_t uuid;              /**< Characteristic UUID (16-bit) */
    uint8_t properties;         /**< Properties bitmask */
    uint8_t permissions;        /**< Permissions bitmask */
    uint16_t max_length;        /**< Maximum value length */
    /** HOGP/HID: if non-zero, insert Report Reference descriptor (0x2908) before Client Char Config (notify). */
    uint8_t rpt_ref_kind;       /**< 0=none; 1=add 0x2908 after characteristic value */
    uint8_t rpt_ref_id;         /**< Report ID (0 if none in Report Map) */
    uint8_t rpt_ref_type;       /**< 1=Input, 2=Output, 3=Feature */
} bt_gatt_char_def_t;

/**
 * @brief GATT service definition
 */
typedef struct {
    uint16_t uuid;              /**< Service UUID (16-bit, e.g., 0xDD00) */
    bool is_primary;            /**< true=primary service, false=secondary */
    bt_gatt_char_def_t* chars;  /**< Characteristic list */
    uint8_t char_count;         /**< Number of characteristics */
} bt_gatt_service_def_t;

/**
 * @brief GATT read callback function type
 * @param char_handle Characteristic handle
 * @param offset Read offset (for long reads / Read Blob)
 * @param data Output buffer for data
 * @param length Input: buffer size, Output: actual length
 * @return 0 on success, negative on failure
 */
typedef int (*bt_gatt_read_cb)(uint16_t char_handle, uint16_t offset, uint8_t* data, uint16_t* length);

/**
 * @brief GATT write callback function type
 * @param char_handle Characteristic handle
 * @param data Data to write
 * @param length Data length
 * @return 0 on success, negative on failure
 */
typedef int (*bt_gatt_write_cb)(uint16_t char_handle, const uint8_t* data, uint16_t length);

/**
 * @brief GATT connection state callback function type
 * @param addr Device address
 * @param connected true if connected, false if disconnected
 */
typedef void (*bt_gatt_conn_state_cb)(const bt_addr_t* addr, bool connected);

/**
 * @brief GATT server callback function structure
 */
typedef struct {
    /**
     * @brief Connection state changed callback
     * @param addr Device address
     * @param connected true if connected, false if disconnected
     */
    void (*on_connection_state_changed)(const bt_addr_t* addr, bool connected);
} bt_gatt_server_callbacks_t;

/**
 * @brief Explicitly register GATT server app (BTA_GATTS_AppRegister)
 * @return 0 on success, negative on failure
 */
int bt_ble_gatt_register_server_app(void);

/**
 * @brief Explicitly deregister GATT server app (BTA_GATTS_AppDeregister)
 * @return 0 on success, negative on failure
 */
int bt_ble_gatt_deregister_server_app(void);

/**
 * @brief Add GATT service
 * @param service Service definition
 * @param service_handle Output parameter for service handle
 * @param char_handles Optional output array for characteristic handles (must be at least service->char_count in size)
 * @return 0 on success, negative on failure
 */
int bt_ble_gatt_add_service(const bt_gatt_service_def_t* service, uint16_t* service_handle, uint16_t* char_handles);

/**
 * @brief Remove a previously added GATT service by service handle
 * @param service_handle Service handle returned by bt_ble_gatt_add_service()
 * @return 0 on success, negative on failure
 */
int bt_ble_gatt_remove_service(uint16_t service_handle);

/**
 * @brief Register read callback for characteristic
 * @param char_handle Characteristic handle
 * @param callback Read callback function
 * @return 0 on success, negative on failure
 */
int bt_ble_gatt_register_read_callback(uint16_t char_handle, bt_gatt_read_cb callback);

/**
 * @brief Register write callback for characteristic
 * @param char_handle Characteristic handle
 * @param callback Write callback function
 * @return 0 on success, negative on failure
 */
int bt_ble_gatt_register_write_callback(uint16_t char_handle, bt_gatt_write_cb callback);

/**
 * @brief Send NOTIFY to connected clients
 * @param char_handle Characteristic handle
 * @param data Data to send
 * @param length Data length
 * @param addr Target device address, NULL for all connected devices
 * @return 0 on success, negative on failure
 *
 * When ATT/L2CAP is congested (BTA_GATTS_CONGEST_EVT), this call does not
 * push to the stack; it keeps the latest payload and flushes on decongest.
 */
int bt_ble_gatt_notify(uint16_t char_handle, const uint8_t* data, uint16_t length, const bt_addr_t* addr);

/**
 * @brief Send INDICATE to connected clients
 * @param char_handle Characteristic handle
 * @param data Data to send
 * @param length Data length
 * @param addr Target device address, NULL for all connected devices
 * @return 0 on success, negative on failure
 */
int bt_ble_gatt_indicate(uint16_t char_handle, const uint8_t* data, uint16_t length, const bt_addr_t* addr);

/**
 * @brief Register GATT server callbacks
 * @param callbacks Callback function structure, can be NULL
 * @return 0 on success, negative on failure
 */
int bt_ble_gatt_register_server_callbacks(const bt_gatt_server_callbacks_t* callbacks);

#ifdef __cplusplus
}
#endif

#endif // BT_BLE_GATT_SERVER_H
