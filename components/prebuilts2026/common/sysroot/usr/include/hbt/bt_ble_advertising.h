/**
 * @file bt_ble_advertising.h
 * @brief BLE advertising interface
 */

#ifndef BT_BLE_ADVERTISING_H
#define BT_BLE_ADVERTISING_H

// Include bt_api_types.h for type definitions
#include "bt_api_types.h"
#include <stddef.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief BLE advertising parameters
 */
typedef struct {
    uint16_t adv_interval_min;    /**< Minimum advertising interval (units of 0.625ms) */
    uint16_t adv_interval_max;    /**< Maximum advertising interval (units of 0.625ms) */
    uint8_t adv_type;              /**< Advertising type (0=connectable undirected, 1=connectable directed, etc.) */
    uint8_t own_addr_type;         /**< Own address type (0=public, 1=random) */
    uint8_t channel_map;           /**< Channel map (bitmask, 0x07 = all channels) */
    uint8_t adv_filter_policy;     /**< Advertising filter policy */
} bt_ble_adv_params_t;

/**
 * @brief BLE advertising callback function structure
 */
typedef struct {
    /**
     * @brief Advertising state changed callback
     * @param advertising true if advertising, false if stopped
     */
    void (*on_adv_state_changed)(bool advertising);
} bt_ble_adv_callbacks_t;

/**
 * @brief Start BLE advertising
 * @param params Advertising parameters, NULL for default
 * @param callbacks Callback functions, can be NULL
 * @return 0 on success, negative on failure
 */
int bt_ble_start_advertising(const bt_ble_adv_params_t* params, const bt_ble_adv_callbacks_t* callbacks);

/**
 * @brief Stop BLE advertising
 * @return 0 on success, negative on failure
 */
int bt_ble_stop_advertising(void);

/**
 * @brief Force reset BLE advertiser instance state (unregister stale instance)
 * @return 0 on success, negative on failure
 */
int bt_ble_reset_advertiser(void);

/**
 * @brief Check if BLE advertising is active
 * @param advertising Output parameter, true if advertising
 * @return 0 on success, negative on failure
 */
int bt_ble_is_advertising(bool* advertising);

/**
 * @brief Set BLE advertising data
 * @param data Advertising data buffer
 * @param len Data length (max 31 bytes for Legacy Adv)
 * @return 0 on success, negative on failure
 */
int bt_ble_set_adv_data(const uint8_t* data, size_t len);

/**
 * @brief Set BLE scan response data
 * @param data Scan response data buffer
 * @param len Data length (max 31 bytes)
 * @return 0 on success, negative on failure
 */
int bt_ble_set_scan_rsp_data(const uint8_t* data, size_t len);

/**
 * @brief Set BLE advertising Flags: dual-mode (LE+BR/EDR) or BLE-only
 * Affects default advertising data when not using custom bt_ble_set_adv_data().
 * @param dual_mode true = Flags 0x0A (Simultaneous LE and BR/EDR), false = 0x06 (BR/EDR Not Supported)
 */
void bt_ble_set_adv_flags_dual_mode(bool dual_mode);

/**
 * @brief Get current BLE advertising Flags mode
 * @param dual_mode Output: true if dual-mode flags, false if BLE-only
 */
void bt_ble_get_adv_flags_dual_mode(bool* dual_mode);

/**
 * @brief Abort in-flight start_advertising waits (USB BT unplug / ENODEV).
 *        Wakes blocked set_parameters/set_data/enable semaphores.
 */
void bt_ble_advertising_abort_pending_ops(void);

/** @brief Clear transport abort after USB BT stack re-attach. */
void bt_ble_advertising_clear_transport_abort(void);

#ifdef __cplusplus
}
#endif

#endif // BT_BLE_ADVERTISING_H
