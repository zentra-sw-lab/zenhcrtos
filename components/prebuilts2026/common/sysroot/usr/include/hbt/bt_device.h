/**
 * @file bt_device.h
 * @brief Bluetooth device management interface
 */

#ifndef BT_DEVICE_H
#define BT_DEVICE_H

// Include bt_api_types.h for type definitions
// Note: Do not include hardware/bluetooth.h here - it should only be included in .cc files
#include "bt_api_types.h"
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Maximum EIR length (HCI Extended Inquiry Response) */
#define BT_DEVICE_EIR_MAX_LEN 240

/**
 * @brief Device information structure
 *
 * When used in on_device_found: eir_data (if non-NULL) is allocated by the API
 * and is valid only during the callback. The application must copy the data
 * if it needs to use it after the callback returns. eir_data is freed by the
 * API after the callback returns.
 */
typedef struct {
    bt_addr_t addr;              /**< Device address */
    char name[249];              /**< Device name */
    int8_t rssi;                /**< Signal strength (RSSI) */
    bt_device_type_t type;      /**< Device type */
    uint32_t class_of_device;    /**< Class of Device */
    /** Raw EIR data (Extended Inquiry Response); NULL if not available. Valid only during on_device_found callback. */
    uint8_t* eir_data;
    /** EIR data length in bytes (0 if eir_data is NULL). */
    size_t eir_len;
} bt_device_info_t;

/**
 * @brief Bonded device information structure
 */
typedef struct {
    bt_addr_t addr;             /**< Device address */
    char name[32];              /**< Device name */
    uint8_t bond_level;         /**< Bond level */
    bt_device_type_t type;      /**< Device type (BR/EDR, BLE, DUAL); 0 if unknown */
} bt_bonded_device_t;

/**
 * @brief Device callback function structure
 */
typedef struct {
    /**
     * @brief Device found callback (during discovery)
     * @param device Device information
     */
    void (*on_device_found)(const bt_device_info_t* device);
    
    /**
     * @brief Device connected callback
     * @param addr Device address
     */
    void (*on_device_connected)(const bt_addr_t* addr);
    
    /**
     * @brief Device disconnected callback
     * @param addr Device address
     * @param reason Disconnect reason code
     */
    void (*on_device_disconnected)(const bt_addr_t* addr, int reason);
    
    /**
     * @brief Discovery state changed callback
     * @param discovering true if discovering, false if stopped
     */
    void (*on_discovery_state_changed)(bool discovering);
} bt_device_callbacks_t;

/**
 * @brief Register device callbacks
 * @param callbacks Callback function structure, can be NULL
 * @return 0 on success, negative on failure
 */
int bt_device_register_callbacks(const bt_device_callbacks_t* callbacks);

/**
 * @brief Start device discovery (Classic Bluetooth)
 * @return 0 on success, negative on failure
 */
int bt_device_start_discovery(void);

/**
 * @brief Cancel device discovery
 * @return 0 on success, negative on failure
 */
int bt_device_cancel_discovery(void);

/**
 * @brief Check if discovery is in progress
 * @param discovering Output parameter, true if discovering
 * @return 0 on success, negative on failure
 */
int bt_device_is_discovering(bool* discovering);

/**
 * @brief Connect to device (establish ACL connection)
 * @param addr Device address
 * @return 0 on success, negative on failure
 */
int bt_device_connect(const bt_addr_t* addr);

/**
 * @brief Disconnect from device
 * @param addr Device address
 * @return 0 on success, negative on failure
 */
int bt_device_disconnect(const bt_addr_t* addr);

/**
 * @brief Check if device is connected
 * @param addr Device address
 * @param connected Output parameter, true if connected
 * @return 0 on success, negative on failure
 */
int bt_device_is_connected(const bt_addr_t* addr, bool* connected);

/**
 * @brief Get bonded devices list
 * @param list Output buffer for bonded devices
 * @param count Input: buffer size, Output: actual count
 * @return 0 on success, negative on failure
 */
int bt_device_get_bonded_devices(bt_bonded_device_t* list, int* count);

/**
 * @brief Delete bonded device
 * @param addr Device address
 * @return BT_STATUS_SUCCESS (0) on success; BT_STATUS_BOND_NOT_FOUND when device
 *         is not in the bonded list (if list was already loaded); other
 *         BT_STATUS_* on failure (e.g. BT_STATUS_NOT_READY, BT_STATUS_PARM_INVALID)
 */
int bt_device_delete_bonded_device(const bt_addr_t* addr);

/**
 * @brief Delete all bonded devices
 * @return 0 on success, negative on failure
 */
int bt_device_delete_all_bonded_devices(void);

/**
 * @brief Get device information
 * @param addr Device address
 * @param info Output device information
 * @return 0 on success, negative on failure
 */
int bt_device_get_info(const bt_addr_t* addr, bt_device_info_t* info);

/**
 * @brief Read remote GAP Device Name after the ACL/HID link is up.
 *        Does not run during pairing. Result is delivered asynchronously.
 * @param addr Peer address
 * @param cb   Optional callback; name may be empty on failure
 * @return 0 if the request was accepted
 */
typedef void (*bt_device_remote_name_cb)(const bt_addr_t* addr, const char* name, int status);
int bt_device_read_remote_name(const bt_addr_t* addr, bt_device_remote_name_cb cb);

#ifdef __cplusplus
}
#endif

#endif // BT_DEVICE_H
