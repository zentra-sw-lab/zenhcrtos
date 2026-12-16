/**
 * @file bt_ble_pairing.h
 * @brief BLE pairing interface
 */

#ifndef BT_BLE_PAIRING_H
#define BT_BLE_PAIRING_H

// Include bt_api_types.h for type definitions
// Note: Do not include hardware/bluetooth.h here - it should only be included in .cc files
#include "bt_api_types.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief BLE pairing callback function structure
 */
typedef struct {
    /**
     * @brief Pairing request callback
     * @param addr Device address
     * @param io_cap IO capability
     */
    void (*on_pairing_request)(const bt_addr_t* addr, bt_io_cap_t io_cap);
    
    /**
     * @brief Passkey request callback (Input required)
     * @param addr Device address
     */
    void (*on_passkey_request)(const bt_addr_t* addr);

    /**
     * @brief Passkey display callback (Display to user)
     * @param addr Device address
     * @param passkey Passkey value to display
     */
    void (*on_passkey_display)(const bt_addr_t* addr, uint32_t passkey);
    
    /**
     * @brief Pairing complete callback
     * @param addr Device address
     * @param status Pairing status (0=success, negative=failure)
     */
    void (*on_pairing_complete)(const bt_addr_t* addr, int status);
} bt_ble_pairing_callbacks_t;

/**
 * @brief Register BLE pairing callbacks
 * @param callbacks Callback function structure, can be NULL
 * @return 0 on success, negative on failure
 */
int bt_ble_register_pairing_callbacks(const bt_ble_pairing_callbacks_t* callbacks);

/**
 * @brief Start BLE pairing with device
 * @param addr Device address
 * @return 0 on success, negative on failure
 */
int bt_ble_start_pairing(const bt_addr_t* addr);

/**
 * @brief Accept or reject pairing request
 * @param addr Device address
 * @param accept true to accept, false to reject
 * @return 0 on success, negative on failure
 */
int bt_ble_accept_pairing(const bt_addr_t* addr, bool accept);

/**
 * @brief Input passkey for pairing
 * @param addr Device address
 * @param passkey Passkey value (0-999999)
 * @return 0 on success, negative on failure
 */
int bt_ble_input_passkey(const bt_addr_t* addr, uint32_t passkey);

/**
 * @brief Confirm pairing (for Numeric Comparison)
 * @param addr Device address
 * @param accept true to accept, false to reject
 * @return 0 on success, negative on failure
 */
int bt_ble_confirm_pairing(const bt_addr_t* addr, bool accept);

#ifdef __cplusplus
}
#endif

#endif // BT_BLE_PAIRING_H
