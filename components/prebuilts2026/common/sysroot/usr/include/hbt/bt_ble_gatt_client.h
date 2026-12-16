/**
 * @file bt_ble_gatt_client.h
 * @brief BLE GATT Client interface
 */

#ifndef BT_BLE_GATT_CLIENT_H
#define BT_BLE_GATT_CLIENT_H

// Include bt_api_types.h for type definitions
// Note: Do not include hardware/bluetooth.h here - it should only be included in .cc files
#include "bt_api_types.h"
#include "hbt/bt_ble_conn.h"  /* for bt_ble_conn_params_t when params is used */
#include <stddef.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief GATT service information
 */
typedef struct {
    uint16_t start_handle;  /**< Service start handle */
    uint16_t end_handle;    /**< Service end handle */
    uint16_t uuid;           /**< Service UUID (16-bit) */
} bt_gatt_service_info_t;

/**
 * @brief GATT characteristic information
 */
typedef struct {
    uint16_t handle;        /**< Characteristic handle */
    uint16_t value_handle;  /**< Characteristic value handle */
    uint16_t uuid;          /**< Characteristic UUID (16-bit) */
    uint8_t properties;     /**< Characteristic properties */
} bt_gatt_char_info_t;

/**
 * @brief GATT notification callback function type
 * @param addr Device address
 * @param char_handle Characteristic handle
 * @param data Notification data
 * @param length Data length
 */
typedef void (*bt_gatt_notify_cb)(const bt_addr_t* addr, uint16_t char_handle, const uint8_t* data, uint16_t length);

/**
 * @brief Connect to GATT device
 * @param addr Device address
 * @param params Optional connection parameters; NULL to use stack defaults. When non-NULL,
 *               a connection parameter update may be requested after the link is established.
 * @return 0 on success, negative on failure
 */
int bt_ble_gatt_connect(const bt_addr_t* addr, const bt_ble_conn_params_t* params);

/**
 * @brief Disconnect from GATT device
 * @param addr Device address
 * @return 0 on success, negative on failure
 */
int bt_ble_gatt_disconnect(const bt_addr_t* addr);

/**
 * @brief Discover services on remote device
 * @param addr Device address
 * @param services Output buffer for services
 * @param count Input: buffer size, Output: actual count
 * @return 0 on success, negative on failure
 */
int bt_ble_gatt_discover_services(const bt_addr_t* addr, bt_gatt_service_info_t* services, uint8_t* count);

/**
 * @brief Discover characteristics in a service
 * @param addr Device address
 * @param service_handle Service handle
 * @param chars Output buffer for characteristics
 * @param count Input: buffer size, Output: actual count
 * @return 0 on success, negative on failure
 */
int bt_ble_gatt_discover_characteristics(const bt_addr_t* addr, uint16_t service_handle, bt_gatt_char_info_t* chars, uint8_t* count);

/**
 * @brief Read characteristic value
 * @param addr Device address
 * @param char_handle Characteristic handle
 * @param data Output buffer for data
 * @param length Input: buffer size, Output: actual length
 * @return 0 on success, negative on failure
 */
int bt_ble_gatt_read_characteristic(const bt_addr_t* addr, uint16_t char_handle, uint8_t* data, uint16_t* length);

/**
 * @brief Write characteristic value
 * @param addr Device address
 * @param char_handle Characteristic handle
 * @param data Data to write
 * @param length Data length
 * @param with_response true for write with response, false for write without response
 * @return 0 on success, negative on failure
 */
int bt_ble_gatt_write_characteristic(const bt_addr_t* addr, uint16_t char_handle, const uint8_t* data, uint16_t length, bool with_response);

/**
 * @brief Subscribe to characteristic notifications
 * @param addr Device address
 * @param char_handle Characteristic handle
 * @param callback Notification callback function
 * @return 0 on success, negative on failure
 */
int bt_ble_gatt_subscribe_notification(const bt_addr_t* addr, uint16_t char_handle, bt_gatt_notify_cb callback);

/**
 * @brief Request MTU exchange
 * @param addr Device address
 * @param mtu Requested MTU size
 * @return 0 on success, negative on failure
 */
int bt_ble_gatt_request_mtu(const bt_addr_t* addr, uint16_t mtu);

#ifdef __cplusplus
}
#endif

#endif // BT_BLE_GATT_CLIENT_H
