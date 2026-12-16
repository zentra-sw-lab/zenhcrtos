/**
 * @file bt_adapter.h
 * @brief Bluetooth adapter management interface
 */

#ifndef BT_ADAPTER_H
#define BT_ADAPTER_H

// Include bt_api_types.h for type definitions
// Note: Do not include hardware/bluetooth.h here - it should only be included in .cc files
#include "bt_api_types.h"
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Adapter callback function structure
 */
typedef struct {
    /**
     * @brief Adapter state changed callback
     * @param state New state (BT_STATE_OFF or BT_STATE_ON)
     */
    void (*on_state_changed)(bt_state_t state);
    
    /**
     * @brief Adapter property changed callback
     * @param property_type Property type (bt_api_property_type_t), e.g. BT_API_PROPERTY_BDNAME
     * @param value Property value pointer (format depends on property_type, same as HAL)
     */
    void (*on_property_changed)(int property_type, const void* value);
} bt_adapter_callbacks_t;

/**
 * @brief Initialize adapter
 * @param callbacks Callback function structure, can be NULL
 * @return 0 on success, negative on failure
 */
int bt_adapter_init(const bt_adapter_callbacks_t* callbacks);

/**
 * @brief Cleanup adapter
 * @return 0 on success, negative on failure
 */
int bt_adapter_deinit(void);

/**
 * @brief Enable Bluetooth adapter
 * @return 0 on success, negative on failure
 */
int bt_adapter_enable(void);

/**
 * @brief Disable Bluetooth adapter
 * @return 0 on success, negative on failure
 */
int bt_adapter_disable(void);

/**
 * @brief Check if adapter is enabled
 * @param enabled Output parameter, true if enabled
 * @return 0 on success, negative on failure
 */
int bt_adapter_is_enabled(bool* enabled);

/**
 * @brief Get adapter name
 * @param name Output buffer
 * @param len Buffer size
 * @return 0 on success, negative on failure
 */
int bt_adapter_get_name(char* name, size_t len);

/**
 * @brief Set adapter name
 * @param name Name string
 * @return 0 on success, negative on failure
 */
int bt_adapter_set_name(const char* name);

/**
 * @brief Get adapter address
 * @param addr Output address structure
 * @return 0 on success, negative on failure
 */
int bt_adapter_get_address(bt_addr_t* addr);

/**
 * @brief Get scan mode
 * @param mode Output scan mode
 * @return 0 on success, negative on failure
 */
int bt_adapter_get_scan_mode(bt_scan_mode_t* mode);

/**
 * @brief Set scan mode
 * @param mode Scan mode
 * @return 0 on success, negative on failure
 */
int bt_adapter_set_scan_mode(bt_scan_mode_t mode);

/**
 * @brief Get Class of Device (COD)
 * @param cod Output parameter for COD value (0xSSMMmm format: Service, Major, Minor)
 * @return 0 on success, negative on failure
 */
int bt_adapter_get_cod(uint32_t *cod);

/**
 * @brief Set Class of Device (COD)
 * @param cod COD value (0xSSMMmm format: Service, Major, Minor)
 * @return 0 on success, negative on failure
 */
int bt_adapter_set_cod(uint32_t cod);

/**
 * @brief Set BLE Appearance
 * @param appearance 16-bit appearance value (as defined in Bluetooth SIG)
 * @return 0 on success, negative on failure
 */
int bt_adapter_set_appearance(uint16_t appearance);

/**
 * @brief Set adapter property (generic)
 * @param property Property structure (type, length, value)
 * @return 0 on success, negative on failure
 */
int bt_adapter_set_property(const bt_api_property_t* property);

/**
 * @brief Ask HCI monitor_socket reader to exit cooperatively (USB unplug/debug).
 * Writes one byte to socketpair ctrl fd; monitor_socket should see ctrl_ready and return.
 * @param reason Short tag for debug logs, may be NULL.
 */
void bt_hci_request_reader_exit(const char* reason);

/**
 * @brief Mark upcoming stack disable as USB-unplug fast teardown.
 * Skips BTA DM ACL wait timers and HCI scan-mode commands (transport already dead).
 * Cleared automatically when bta_dm_disable() consumes it.
 */
void bt_stack_set_usb_transport_fast_teardown(int enabled);

#ifdef __cplusplus
}
#endif

#endif // BT_ADAPTER_H
