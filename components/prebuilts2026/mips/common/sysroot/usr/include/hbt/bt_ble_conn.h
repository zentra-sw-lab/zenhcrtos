/**
 * @file bt_ble_conn.h
 * @brief BLE connection management interface
 */

#ifndef BT_BLE_CONN_H
#define BT_BLE_CONN_H

// Include bt_api_types.h for type definitions
// Note: Do not include hardware/bluetooth.h here - it should only be included in .cc files
#include "bt_api_types.h"
#include <stddef.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief BLE connection state
 */
typedef enum {
    BT_BLE_CONN_STATE_DISCONNECTED = 0,
    BT_BLE_CONN_STATE_CONNECTING = 1,
    BT_BLE_CONN_STATE_CONNECTED = 2,
    BT_BLE_CONN_STATE_DISCONNECTING = 3,
} bt_ble_conn_state_t;

/**
 * @brief BLE connection parameters
 */
typedef struct {
    uint16_t min_conn_interval;  /**< Minimum connection interval (units of 1.25ms) */
    uint16_t max_conn_interval;  /**< Maximum connection interval */
    uint16_t conn_latency;       /**< Connection latency */
    uint16_t sup_timeout;        /**< Supervision timeout (units of 10ms) */
} bt_ble_conn_params_t;

/**
 * @brief BLE security level
 */
typedef enum {
    BT_BLE_SECURITY_LEVEL_UNKNOWN = 0,  /**< Unknown or not set */
    BT_BLE_SECURITY_LEVEL_1 = 1,        /**< No encryption */
    BT_BLE_SECURITY_LEVEL_2 = 2,        /**< Encrypted */
    BT_BLE_SECURITY_LEVEL_3 = 3,        /**< Encrypted + Authenticated */
    BT_BLE_SECURITY_LEVEL_4 = 4,        /**< LE Secure Connections */
} bt_ble_security_level_t;

/**
 * @brief BLE connection status information
 */
typedef struct {
    bt_addr_t peer_addr;         /**< Peer device address */
    bt_ble_conn_state_t state;   /**< Connection state */
    uint16_t conn_handle;        /**< Connection handle */
    uint16_t mtu;                /**< MTU size */
    uint8_t phy;                 /**< PHY: 1=1M, 2=2M, 3=Coded */
    uint16_t conn_interval;      /**< Connection interval */
    uint16_t conn_latency;       /**< Connection latency */
    uint16_t conn_timeout;       /**< Connection timeout */
    bt_ble_security_level_t security_level;  /**< Security level (if set via bt_ble_set_security_level) */
    uint8_t disconnect_reason;   /**< Reason for disconnection (when state is DISCONNECTED) */
} bt_ble_conn_status_t;

/**
 * @brief BLE connection callback function structure
 */
typedef struct {
    /**
     * @brief Connection state changed callback
     * @param status Connection status information
     */
    void (*on_conn_state_changed)(const bt_ble_conn_status_t* status);
    
    /**
     * @brief MTU changed callback
     * @param addr Device address
     * @param mtu New MTU value
     */
    void (*on_mtu_changed)(const bt_addr_t* addr, uint16_t mtu);
    
    /**
     * @brief PHY changed callback
     * @param addr Device address
     * @param tx_phy New TX PHY value
     * @param rx_phy New RX PHY value
     */
    void (*on_phy_changed)(const bt_addr_t* addr, uint8_t tx_phy, uint8_t rx_phy);

    /**
     * @brief Connection parameters changed callback
     * @param status Connection status information with updated parameters
     */
    void (*on_conn_params_changed)(const bt_ble_conn_status_t* status);
} bt_ble_conn_callbacks_t;

/**
 * @brief Register BLE connection callbacks
 * @param callbacks Callback function structure, can be NULL
 * @return 0 on success, negative on failure
 */
int bt_ble_register_conn_callbacks(const bt_ble_conn_callbacks_t* callbacks);

/**
 * @brief Connect to BLE device
 * @param addr Device address
 * @param params Connection parameters, NULL for default
 * @return 0 on success, negative on failure
 */
int bt_ble_connect(const bt_addr_t* addr, const bt_ble_conn_params_t* params);

/**
 * @brief Disconnect from BLE device
 * @param addr Device address
 * @return 0 on success, negative on failure
 */
int bt_ble_disconnect(const bt_addr_t* addr);

/**
 * @brief Get connection information
 * @param addr Device address
 * @param info Output connection status information
 * @return 0 on success, negative on failure
 */
int bt_ble_get_connection_info(const bt_addr_t* addr, bt_ble_conn_status_t* info);

/**
 * @brief Get all active connections
 * @param list Output buffer for connection list
 * @param count Input: buffer size, Output: actual count
 * @return 0 on success, negative on failure
 */
int bt_ble_get_all_connections(bt_ble_conn_status_t* list, uint8_t* count);

/**
 * @brief Notify BLE connection module when GATT server has a client connect/disconnect (peripheral role).
 *        Internal use by GATT server so that bleconnlist shows connections from phones connecting to us.
 * @param addr Remote device address
 * @param conn_id GATT connection ID
 * @param connected true when client connected, false when disconnected
 */
void bt_ble_conn_on_server_connection(const bt_addr_t* addr, uint16_t conn_id, bool connected);

/**
 * @brief Request connection parameter update
 * @param addr Device address
 * @param params New connection parameters
 * @return 0 on success, negative on failure
 */
int bt_ble_request_conn_param_update(const bt_addr_t* addr, const bt_ble_conn_params_t* params);

/**
 * @brief Set security level for connection
 * @param addr Device address
 * @param level Security level
 * @return 0 on success, negative on failure
 */
int bt_ble_set_security_level(const bt_addr_t* addr, bt_ble_security_level_t level);

/**
 * @brief Get security level for connection
 * @param addr Device address
 * @param level Output security level
 * @return 0 on success, negative on failure (e.g. no connection or not set)
 */
int bt_ble_get_security_level(const bt_addr_t* addr, bt_ble_security_level_t* level);

/**
 * @brief Read RSSI of a connected device
 * @param addr Device address
 * @param rssi Output RSSI value
 * @return 0 on success, negative on failure
 */
int bt_ble_read_rssi(const bt_addr_t* addr, int8_t* rssi);

/**
 * @brief BLE link role (local device role on this connection)
 */
typedef enum {
    BT_BLE_LINK_ROLE_CENTRAL = 0,    /**< Local is Central (initiator) */
    BT_BLE_LINK_ROLE_PERIPHERAL = 1, /**< Local is Peripheral (acceptor) */
    BT_BLE_LINK_ROLE_UNKNOWN = 0xff,
} bt_ble_link_role_t;

/**
 * @brief Get local link role for a connected BLE device
 * @param addr Peer device address
 * @param role Output: BT_BLE_LINK_ROLE_CENTRAL, BT_BLE_LINK_ROLE_PERIPHERAL, or BT_BLE_LINK_ROLE_UNKNOWN
 * @return 0 on success, negative on failure (e.g. not connected)
 */
int bt_ble_get_link_role(const bt_addr_t* addr, uint8_t* role);

/**
 * @brief BLE connection priority
 */
typedef enum {
    BT_BLE_CONN_PRIORITY_BALANCED = 0,
    BT_BLE_CONN_PRIORITY_HIGH,
    BT_BLE_CONN_PRIORITY_LOW_POWER,
} bt_ble_conn_priority_t;

/**
 * @brief BLE reconnection policy configuration
 */
typedef struct {
    bool auto_reconnect;        /**< Enable automatic reconnection */
    uint16_t attempts;           /**< Max reconnection attempts, 0 for infinite */
    uint32_t interval_ms;        /**< Interval between attempts in ms */
} bt_ble_reconnect_policy_t;

/**
 * @brief BLE PHY types
 */
#define BT_BLE_PHY_1M      0x01
#define BT_BLE_PHY_2M      0x02
#define BT_BLE_PHY_CODED   0x03

/**
 * @brief Set connection PHY
 * @param addr Device address
 * @param tx_phy preferred TX PHY (1, 2, or 3 for Coded)
 * @param rx_phy preferred RX PHY
 * @param phy_options PHY options (usually 0)
 * @return 0 on success, negative on failure
 */
int bt_ble_set_phy(const bt_addr_t* addr, uint8_t tx_phy, uint8_t rx_phy, uint16_t phy_options);

/**
 * @brief Set connection priority
 * @param addr Device address
 * @param priority Priority level
 * @return 0 on success, negative on failure
 */
int bt_ble_set_connection_priority(const bt_addr_t* addr, bt_ble_conn_priority_t priority);

/**
 * @brief Set reconnection policy for a device
 * @param addr Device address
 * @param policy Policy configuration
 * @return 0 on success, negative on failure
 */
int bt_ble_set_reconnect_policy(const bt_addr_t* addr, const bt_ble_reconnect_policy_t* policy);

#ifdef __cplusplus
}
#endif

#endif // BT_BLE_CONN_H
