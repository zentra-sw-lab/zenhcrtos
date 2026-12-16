/**
 * @file bt_api_types.h
 * @brief Bluetooth basic type definitions for API layer
 */

#ifndef BT_API_TYPES_H
#define BT_API_TYPES_H

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Bluetooth address type
 * Note: This is always defined for our API, regardless of ANDROID_INCLUDE_BLUETOOTH_H
 */
typedef struct {
    uint8_t addr[6];      /**< Bluetooth address (6 bytes) */
    uint8_t type;         /**< Address type: 0=Public, 1=Random */
} bt_addr_t;

// Only define these types if they haven't been defined by hardware/bluetooth.h
#ifndef ANDROID_INCLUDE_BLUETOOTH_H

/**
 * @brief Bluetooth status code
 */
typedef enum {
    BT_STATUS_SUCCESS = 0,
    BT_STATUS_FAIL,
    BT_STATUS_NOT_READY,
    BT_STATUS_NOMEM,
    BT_STATUS_BUSY,
    BT_STATUS_DONE,          /**< Request already completed */
    BT_STATUS_UNSUPPORTED,
    BT_STATUS_PARM_INVALID,
    BT_STATUS_UNHANDLED,
    BT_STATUS_AUTH_FAILURE,
    BT_STATUS_RMT_DEV_DOWN,
    BT_STATUS_AUTH_REJECTED,
    BT_STATUS_JNI_ENVIRONMENT_ERROR,
    BT_STATUS_JNI_THREAD_ATTACH_ERROR,
    BT_STATUS_WAKELOCK_ERROR,
    BT_STATUS_TIMEOUT,
    BT_STATUS_PENDING,           /**< Operation is pending */
    BT_STATUS_BOND_NOT_FOUND,    /**< Device not in bonded list (e.g. bt_device_delete_bonded_device) */
} bt_status_t;

/**
 * @brief Bluetooth adapter state
 */
typedef enum {
    BT_STATE_OFF = 0,
    BT_STATE_ON
} bt_state_t;

/**
 * @brief Bluetooth adapter scan mode
 */
typedef enum {
    BT_SCAN_MODE_NONE = 0,
    BT_SCAN_MODE_CONNECTABLE,
    BT_SCAN_MODE_CONNECTABLE_DISCOVERABLE
} bt_scan_mode_t;

/**
 * @brief Device type
 * Note: Our API uses BT_DEVICE_TYPE_* constants, while HAL uses BT_DEVICE_DEVTYPE_*
 */
typedef enum {
    BT_DEVICE_TYPE_BREDR = 1,      /**< Classic Bluetooth */
    BT_DEVICE_TYPE_BLE = 2,        /**< BLE */
    BT_DEVICE_TYPE_DUAL = 3,       /**< Dual mode */
} bt_device_type_t;

// Ensure constants are available even if enum is skipped
#ifndef BT_DEVICE_TYPE_BREDR
#define BT_DEVICE_TYPE_BREDR    1
#define BT_DEVICE_TYPE_BLE      2
#define BT_DEVICE_TYPE_DUAL     3
#endif

/**
 * @brief IO capability
 */
typedef enum {
    BT_IO_CAP_OUT = 0,      /**< DisplayOnly */
    BT_IO_CAP_IO,           /**< DisplayYesNo */
    BT_IO_CAP_IN,           /**< KeyboardOnly */
    BT_IO_CAP_NONE,         /**< NoInputNoOutput */
    BT_IO_CAP_KBDISP,       /**< Keyboard display */
    BT_IO_CAP_MAX,
    BT_IO_CAP_UNKNOWN = 0xFF /**< Unknown value */
} bt_io_cap_t;

/**
 * @brief SSP variant type
 */
typedef enum {
    BT_SSP_VARIANT_PASSKEY_CONFIRMATION = 0,
    BT_SSP_VARIANT_PASSKEY_ENTRY,
    BT_SSP_VARIANT_CONSENT,
    BT_SSP_VARIANT_PASSKEY_NOTIFICATION
} bt_ssp_variant_t;

/**
 * @brief Bluetooth property type (API layer definition)
 *
 * Used in on_property_changed, BT_EVENT_ADAPTER_PROPERTY_CHANGED, and bt_api_property_t.
 * Isolated from HAL's bt_property_type_t; conversion at app_api/HAL boundary via
 * bt_property_convert.h.
 */
typedef enum {
    /** Device name; adapter GET/SET, remote GET; val: bt_bdname_t */
    BT_API_PROPERTY_BDNAME = 0x01,
    /** Device address; GET only; val: RawAddress (6 bytes) */
    BT_API_PROPERTY_BDADDR = 0x02,
    /** Service 128-bit UUIDs; GET only; val: array of Uuid, size = len/sizeof(Uuid) */
    BT_API_PROPERTY_UUIDS = 0x03,
    /** Class of Device; GET only; val: uint32_t (0xSSMMmm: Service, Major, Minor) */
    BT_API_PROPERTY_CLASS_OF_DEVICE = 0x04,
    /** Device type (BR/EDR, BLE, DUAL); GET only; val: bt_device_type_t */
    BT_API_PROPERTY_TYPE_OF_DEVICE = 0x05,
    /** Service record; GET only; val: bt_service_record_t */
    BT_API_PROPERTY_SERVICE_RECORD = 0x06,
    /** Adapter scan mode; GET/SET; val: bt_scan_mode_t */
    BT_API_PROPERTY_ADAPTER_SCAN_MODE = 0x07,
    /** Bonded devices list; GET only; val: array of RawAddress, size = len/sizeof(RawAddress) */
    BT_API_PROPERTY_ADAPTER_BONDED_DEVICES = 0x08,
    /** Discovery timeout (seconds); GET/SET; val: uint32_t */
    BT_API_PROPERTY_ADAPTER_DISCOVERY_TIMEOUT = 0x09,
    /** Remote friendly name; GET/SET; val: bt_bdname_t */
    BT_API_PROPERTY_REMOTE_FRIENDLY_NAME = 0x0A,
    /** Remote RSSI; GET only; val: int8_t */
    BT_API_PROPERTY_REMOTE_RSSI = 0x0B,
    /** Remote version info; GET/SET; val: bt_remote_version_t */
    BT_API_PROPERTY_REMOTE_VERSION_INFO = 0x0C,
    /** Local LE features; GET only; val: bt_local_le_features_t */
    BT_API_PROPERTY_LOCAL_LE_FEATURES = 0x0D,
    /** Local IO caps (classic); GET/SET; val: bt_io_cap_t */
    BT_API_PROPERTY_LOCAL_IO_CAPS = 0x0E,
    /** Local IO caps (BLE); GET/SET; val: bt_io_cap_t */
    BT_API_PROPERTY_LOCAL_IO_CAPS_BLE = 0x0F,
    /** Remote EIR (Extended Inquiry Response) raw; GET only (e.g. in device_found); val: uint8_t[], max 240 */
    BT_API_PROPERTY_REMOTE_EIR = 0x10,
    /** Remote device timestamp (internal/storage); val format is platform-specific */
    BT_API_PROPERTY_REMOTE_DEVICE_TIMESTAMP = 0xFF
} bt_api_property_type_t;

/**
 * @brief Bluetooth property structure (API layer definition)
 *
 * type: bt_api_property_type_t. len: byte length of val. val: pointer to value; layout
 * per type (see bt_api_property_type_t). Used in BT_EVENT_ADAPTER_PROPERTY_CHANGED
 * and internally at app_api/HAL boundary (convert to/from bt_property_t via
 * bt_property_convert.h).
 */
typedef struct {
    bt_api_property_type_t type;  /**< Property type (bt_api_property_type_t) */
    int len;                       /**< Byte length of val (required for array/opaque types) */
    void* val;                     /**< Pointer to value; interpretation depends on type */
} bt_api_property_t;

/**
 * @brief Bluetooth device name structure (API layer definition)
 * Note: This is defined separately from hardware/bluetooth.h to avoid conflicts
 */
typedef struct {
    uint8_t name[249];  /**< Device name (null-terminated) */
} __attribute__((packed)) bt_api_bdname_t;

/**
 * @brief Bluetooth PIN code structure (API layer definition)
 * Note: This is defined separately from hardware/bluetooth.h to avoid conflicts
 */
typedef struct {
    uint8_t pin[16];  /**< PIN code */
} __attribute__((packed)) bt_api_pin_code_t;

/**
 * @brief Bluetooth bond state (API layer definition)
 */
typedef enum {
    BT_API_BOND_STATE_NONE = 0,
    BT_API_BOND_STATE_BONDING,
    BT_API_BOND_STATE_BONDED
} bt_api_bond_state_t;

/**
 * @brief Bluetooth discovery state (API layer definition)
 */
typedef enum {
    BT_API_DISCOVERY_STOPPED = 0,
    BT_API_DISCOVERY_STARTED
} bt_api_discovery_state_t;

/**
 * @brief Bluetooth ACL connection state (API layer definition)
 */
typedef enum {
    BT_API_ACL_STATE_CONNECTED = 0,
    BT_API_ACL_STATE_DISCONNECTED
} bt_api_acl_state_t;

/**
 * @brief HAL interface pointer (opaque, use void* to avoid including hardware/bluetooth.h)
 * Note: In implementation files, this should be cast to/from bt_interface_t* from hardware/bluetooth.h
 */
typedef void* bt_api_interface_t;

/**
 * @brief HAL callbacks pointer (opaque, use void* to avoid including hardware/bluetooth.h)
 * Note: In implementation files, this should be cast to/from bt_callbacks_t* from hardware/bluetooth.h
 */
typedef void* bt_api_callbacks_t;

#else
// If ANDROID_INCLUDE_BLUETOOTH_H is defined, types are already defined by hardware/bluetooth.h
// But we still need to ensure our API-specific types are available
// Note: bt_addr_t is already defined above, outside the conditional block

// Define our API-specific device type constants (different from HAL's BT_DEVICE_DEVTYPE_*)
// These are used in our API layer
// Note: When ANDROID_INCLUDE_BLUETOOTH_H is defined, we need to define these as enum values
// to match the enum type, not as macros
#if defined(ANDROID_INCLUDE_BLUETOOTH_H) && !defined(BT_DEVICE_TYPE_BREDR)
// Define as enum to match bt_device_type_t type
enum {
    BT_DEVICE_TYPE_BREDR = 1,
    BT_DEVICE_TYPE_BLE = 2,
    BT_DEVICE_TYPE_DUAL = 3
};
#endif

// Ensure extended status codes exist when ANDROID_INCLUDE_BLUETOOTH_H is defined
// (HAL enum may not include these)
#ifndef BT_STATUS_TIMEOUT
#define BT_STATUS_TIMEOUT 16
#endif
#ifndef BT_STATUS_PENDING
#define BT_STATUS_PENDING 18  // Operation is pending
#endif
#ifndef BT_STATUS_BOND_NOT_FOUND
#define BT_STATUS_BOND_NOT_FOUND 19  // Device not in bonded list
#endif

// API property types: always define (HAL has bt_property_t/bt_property_type_t; these are distinct)
/**
 * @brief Bluetooth property type (API layer definition). See main #ifndef block for per-value notes.
 */
typedef enum {
    BT_API_PROPERTY_BDNAME = 0x01,
    BT_API_PROPERTY_BDADDR = 0x02,
    BT_API_PROPERTY_UUIDS = 0x03,
    BT_API_PROPERTY_CLASS_OF_DEVICE = 0x04,
    BT_API_PROPERTY_TYPE_OF_DEVICE = 0x05,
    BT_API_PROPERTY_SERVICE_RECORD = 0x06,
    BT_API_PROPERTY_ADAPTER_SCAN_MODE = 0x07,
    BT_API_PROPERTY_ADAPTER_BONDED_DEVICES = 0x08,
    BT_API_PROPERTY_ADAPTER_DISCOVERY_TIMEOUT = 0x09,
    BT_API_PROPERTY_REMOTE_FRIENDLY_NAME = 0x0A,
    BT_API_PROPERTY_REMOTE_RSSI = 0x0B,
    BT_API_PROPERTY_REMOTE_VERSION_INFO = 0x0C,
    BT_API_PROPERTY_LOCAL_LE_FEATURES = 0x0D,
    BT_API_PROPERTY_LOCAL_IO_CAPS = 0x0E,
    BT_API_PROPERTY_LOCAL_IO_CAPS_BLE = 0x0F,
    BT_API_PROPERTY_REMOTE_EIR = 0x10,
    BT_API_PROPERTY_REMOTE_DEVICE_TIMESTAMP = 0xFF
} bt_api_property_type_t;

typedef struct {
    bt_api_property_type_t type;
    int len;
    void* val;
} bt_api_property_t;

// Define opaque pointer types even when hardware/bluetooth.h is included
// These are needed for API layer function signatures
/**
 * @brief HAL interface pointer (opaque, use void* to avoid including hardware/bluetooth.h)
 * Note: In implementation files, this should be cast to/from bt_interface_t* from hardware/bluetooth.h
 */
typedef void* bt_api_interface_t;

/**
 * @brief HAL callbacks pointer (opaque, use void* to avoid including hardware/bluetooth.h)
 * Note: In implementation files, this should be cast to/from bt_callbacks_t* from hardware/bluetooth.h
 */
typedef void* bt_api_callbacks_t;

#endif // !ANDROID_INCLUDE_BLUETOOTH_H

/**
 * @brief Address type constants
 */
#define BT_ADDR_TYPE_PUBLIC    0
#define BT_ADDR_TYPE_RANDOM    1

/**
 * @brief Address string length ("XX:XX:XX:XX:XX:XX" + '\0')
 */
#define BT_ADDR_STR_LEN        18

/**
 * @brief Convert bt_addr_t to string
 * @param addr Bluetooth address
 * @param str Output string buffer (at least BT_ADDR_STR_LEN bytes)
 * @return 0 on success, negative on failure
 */
int bt_addr_to_string(const bt_addr_t* addr, char* str);

/**
 * @brief Parse bt_addr_t from string
 * @param str Address string (format: "XX:XX:XX:XX:XX:XX")
 * @param addr Output Bluetooth address
 * @return 0 on success, negative on failure
 */
int bt_addr_from_string(const char* str, bt_addr_t* addr);

/**
 * @brief Compare two Bluetooth addresses
 * @param addr1 Address 1
 * @param addr2 Address 2
 * @return true if equal, false otherwise
 */
bool bt_addr_equal(const bt_addr_t* addr1, const bt_addr_t* addr2);

/**
 * @brief Copy Bluetooth address
 * @param dst Destination address
 * @param src Source address
 */
void bt_addr_copy(bt_addr_t* dst, const bt_addr_t* src);

#ifdef __cplusplus
}
#endif

#endif // BT_API_TYPES_H
