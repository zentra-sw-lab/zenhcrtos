/**
 * @file bt_ble_ancs.h
 * @brief BLE ANCS (Apple Notification Center Service) Client interface
 */

#ifndef BT_BLE_ANCS_H
#define BT_BLE_ANCS_H

#include "bt_api_types.h"

#ifdef __cplusplus
extern "C" {
#endif

/** ANCS Event IDs */
#define BT_BLE_ANCS_EVENT_ID_ADDED      0
#define BT_BLE_ANCS_EVENT_ID_MODIFIED   1
#define BT_BLE_ANCS_EVENT_ID_REMOVED    2

/** ANCS Category IDs */
#define BT_BLE_ANCS_CATEGORY_ID_OTHER            0
#define BT_BLE_ANCS_CATEGORY_ID_INCOMING_CALL    1
#define BT_BLE_ANCS_CATEGORY_ID_MISSED_CALL      2
#define BT_BLE_ANCS_CATEGORY_ID_VOICEMAIL        3
#define BT_BLE_ANCS_CATEGORY_ID_SOCIAL           4
#define BT_BLE_ANCS_CATEGORY_ID_SCHEDULE         5
#define BT_BLE_ANCS_CATEGORY_ID_EMAIL            6
#define BT_BLE_ANCS_CATEGORY_ID_NEWS             7
#define BT_BLE_ANCS_CATEGORY_ID_HEALTH_FITNESS   8
#define BT_BLE_ANCS_CATEGORY_ID_BUSINESS_FINANCE 9
#define BT_BLE_ANCS_CATEGORY_ID_LOCATION        10
#define BT_BLE_ANCS_CATEGORY_ID_ENTERTAINMENT   11

/**
 * @brief ANCS Notification Data
 */
typedef struct {
    uint32_t notification_uid;
    uint8_t event_id;           /**< Added, Modified, or Removed */
    uint8_t event_flags;        /**< Silent, Important, etc. */
    uint8_t category_id;        /**< IncomingCall, Social, etc. */
    uint8_t category_count;     /**< Number of active notifications in this category */
    char title[128];            /**< Notification Title */
    char subtitle[128];         /**< Notification Subtitle */
    char message[256];          /**< Notification Message/Content */
    char app_id[64];            /**< App Identifier (e.g., com.apple.mobilephone) */
} bt_ble_ancs_notification_t;

/**
 * @brief ANCS Notification Callback
 * @param notif Notification data
 */
typedef void (*bt_ble_ancs_notify_cb_t)(const bt_ble_ancs_notification_t *notif);

/**
 * @brief Initialize ANCS Client
 * @return 0 on success, negative on failure
 */
int bt_ble_ancs_init(void);

/**
 * @brief Register ANCS notification callback
 * @param cb Callback function
 * @return 0 on success, negative on failure
 */
int bt_ble_ancs_register_callback(bt_ble_ancs_notify_cb_t cb);

/**
 * @brief Subscribe to ANCS notifications
 * @param addr Device address
 * @param notif_src_handle Notification Source handle
 * @param data_src_handle Data Source handle
 */
int bt_ble_ancs_subscribe(const bt_addr_t* addr, uint16_t notif_src_handle, uint16_t data_src_handle);

/**
 * @brief Perform action on a notification (e.g., Accept/Reject call)
 * @param notification_uid The UID from the notification
 * @param action_id 0 for Positive, 1 for Negative
 * @return 0 on success, negative on failure
 */
int bt_ble_ancs_perform_action(uint32_t notification_uid, uint8_t action_id);

#ifdef __cplusplus
}
#endif

#endif // BT_BLE_ANCS_H
