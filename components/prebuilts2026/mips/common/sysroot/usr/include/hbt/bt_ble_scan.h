/**
 * @file bt_ble_scan.h
 * @brief BLE scanning interface
 */

#ifndef BT_BLE_SCAN_H
#define BT_BLE_SCAN_H

// Include bt_api_types.h for type definitions
// Note: Do not include hardware/bluetooth.h here - it should only be included in .cc files
#include "bt_api_types.h"
#include <stddef.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief BLE scan parameters
 */
typedef struct {
    uint16_t scan_interval;       /**< Scan interval (units of 0.625ms) */
    uint16_t scan_window;         /**< Scan window (units of 0.625ms) */
    bool active_scan;             /**< true=active scan, false=passive scan */
    bool filter_duplicates;       /**< Filter duplicate devices */
    /** If true, only scan for devices in the controller whitelist (when supported by stack). */
    bool use_whitelist;
    /** Optional 16-bit service UUID filter; only report adverts containing any of these UUIDs.
     *  Ignored when uuid_filter_count is 0. Stack support is platform-dependent. */
    uint16_t uuid_filter[8];
    uint8_t uuid_filter_count;    /**< Number of entries in uuid_filter; 0 = no UUID filtering */
    int8_t rssi_threshold;        /**< RSSI threshold for deduplication (only report if RSSI diff > threshold); 0 to disable */
} bt_ble_scan_params_t;

/**
 * @brief BLE device information
 */
typedef struct {
    bt_addr_t addr;             /**< Device address */
    char name[249];             /**< Device name */
    int8_t rssi;                /**< Signal strength (RSSI) */
    uint8_t* adv_data;         /**< Advertisement data (caller must free) */
    size_t adv_data_len;       /**< Advertisement data length */
    uint16_t service_uuids[16]; /**< Service UUID list (16-bit) */
    uint8_t service_uuid_count; /**< Number of service UUIDs */
    uint8_t* manufacturer_data; /**< Manufacturer Data (caller must free) */
    size_t manufacturer_data_len; /**< Manufacturer Data length */
} bt_ble_device_info_t;

/**
 * @brief BLE scan callback function structure
 */
typedef struct {
    /**
     * @brief Device found callback
     * @param device Device information
     */
    void (*on_device_found)(const bt_ble_device_info_t* device);
    
    /**
     * @brief Scan state changed callback
     * @param scanning true if scanning, false if stopped
     */
    void (*on_scan_state_changed)(bool scanning);
} bt_ble_scan_callbacks_t;

/**
 * @brief Start BLE scan
 * @param params Scan parameters, NULL for default
 * @param callbacks Callback functions, can be NULL
 * @return 0 on success, negative on failure
 */
int bt_ble_start_scan(const bt_ble_scan_params_t* params, const bt_ble_scan_callbacks_t* callbacks);

/**
 * @brief Stop BLE scan
 * @return 0 on success, negative on failure
 */
int bt_ble_stop_scan(void);

/**
 * @brief Check if BLE scan is in progress
 * @param scanning Output parameter, true if scanning
 * @return 0 on success, negative on failure
 */
int bt_ble_is_scanning(bool* scanning);

/**
 * @brief Add device to controller LE white list (for use_whitelist scan).
 * @param addr Device address (addr.type: BT_ADDR_TYPE_PUBLIC or BT_ADDR_TYPE_RANDOM)
 * @return 0 on success, negative on failure
 */
int bt_ble_whitelist_add(const bt_addr_t* addr);

/**
 * @brief Remove device from controller LE white list.
 * @param addr Device address
 * @return 0 on success, negative on failure
 */
int bt_ble_whitelist_remove(const bt_addr_t* addr);

/**
 * @brief Clear controller LE white list. Note: list is shared (e.g. with
 *        BLE background connection); clearing affects all users.
 * @return 0 on success, negative on failure
 */
int bt_ble_whitelist_clear(void);

#ifdef __cplusplus
}
#endif

#endif // BT_BLE_SCAN_H
