/**
 * @file bt_event.h
 * @brief Bluetooth event definitions
 */

#ifndef BT_EVENT_H
#define BT_EVENT_H

// Include bt_api_types.h for type definitions
// Note: Do not include hardware/bluetooth.h here - it should only be included in .cc files
#include "bt_api_types.h"
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Event type
 */
typedef enum {
    BT_EVENT_ADAPTER_STATE_CHANGED = 0,
    BT_EVENT_ADAPTER_PROPERTY_CHANGED,
    BT_EVENT_DEVICE_FOUND,
    BT_EVENT_DEVICE_CONNECTED,
    BT_EVENT_DEVICE_DISCONNECTED,
    BT_EVENT_PAIRING_REQUEST,
    BT_EVENT_PAIRING_COMPLETE,
    BT_EVENT_DISCOVERY_STATE_CHANGED,
    BT_EVENT_MAX
} bt_event_type_t;

/**
 * @brief Event callback function type
 */
typedef void (*bt_event_callback_t)(bt_event_type_t type, const void* data, size_t data_size);

/**
 * @brief Register event callback
 * @param type Event type
 * @param callback Callback function
 * @return 0 on success, negative on failure
 */
int bt_event_register(bt_event_type_t type, bt_event_callback_t callback);

/**
 * @brief Unregister event callback
 * @param type Event type
 * @param callback Callback function
 * @return 0 on success, negative on failure
 */
int bt_event_unregister(bt_event_type_t type, bt_event_callback_t callback);

/**
 * @brief Dispatch event (internal use)
 * @param type Event type
 * @param data Event data
 * @param data_size Data size
 */
void bt_event_dispatch(bt_event_type_t type, const void* data, size_t data_size);

#ifdef __cplusplus
}
#endif

#endif // BT_EVENT_H
