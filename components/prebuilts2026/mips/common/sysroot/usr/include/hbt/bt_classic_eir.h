/**
 * @file bt_classic_eir.h
 * @brief Classic Bluetooth EIR (Extended Inquiry Response) interface
 */

#ifndef BT_CLASSIC_EIR_H
#define BT_CLASSIC_EIR_H

#include "bt_api_types.h"
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief EIR data structure (binary format)
 */
typedef struct {
    uint8_t* data;      /**< EIR data (binary) */
    size_t length;       /**< Data length */
} bt_eir_data_t;

/**
 * @brief EIR fields structure (structured format)
 */
typedef struct {
    char name[249];                    /**< Device name */
    uint8_t manufacturer_data[32];    /**< Manufacturer Data */
    size_t manufacturer_data_len;      /**< Manufacturer Data length */
    uint16_t service_uuids[16];       /**< Service UUID list (16-bit) */
    uint8_t service_uuid_count;       /**< Number of service UUIDs */
} bt_eir_fields_t;

/** Max 16-bit UUIDs in parsed EIR output */
#define BT_EIR_PARSED_UUID_MAX 16
/** Max manufacturer data bytes in parsed EIR output */
#define BT_EIR_PARSED_MFG_MAX 64

/**
 * @brief Parsed EIR result (output of bt_classic_parse_eir)
 */
typedef struct {
    char name[249];                           /**< Device name (Complete or Shortened Local Name); empty if not present */
    uint8_t manufacturer_data[BT_EIR_PARSED_MFG_MAX]; /**< Manufacturer Specific Data */
    size_t manufacturer_data_len;              /**< Manufacturer data length (0 if not present) */
    uint16_t service_uuids[BT_EIR_PARSED_UUID_MAX];  /**< 16-bit Service UUID list */
    uint8_t service_uuid_count;                /**< Number of service UUIDs (0 if not present) */
} bt_eir_parsed_t;

/**
 * @brief Set EIR fields (structured format)
 * @param fields EIR fields structure
 * @return 0 on success, negative on failure
 */
int bt_classic_set_eir_fields(const bt_eir_fields_t* fields);

/**
 * @brief Set EIR data (binary format)
 * @param data EIR data structure
 * @return 0 on success, negative on failure
 */
int bt_classic_set_eir_data(const bt_eir_data_t* data);

/**
 * @brief Get remote device EIR data
 * @param addr Device address
 * @param eir Output EIR data structure (caller must free data pointer)
 * @return 0 on success, negative on failure
 */
int bt_classic_get_remote_eir(const bt_addr_t* addr, bt_eir_data_t* eir);

/**
 * @brief Parse raw EIR data into structured fields
 * @param eir Raw EIR binary (length/type/value format per Bluetooth spec)
 * @param len Length of eir in bytes
 * @param out Output structure; will be zeroed first, then filled with name,
 *            manufacturer_data, service_uuids where present
 * @return 0 on success, BT_STATUS_PARM_INVALID if eir/out NULL or len 0
 *
 * Parses: Complete (0x09) and Shortened (0x08) Local Name, Manufacturer
 * Specific (0xFF), Complete (0x03) and Incomplete (0x02) 16-bit UUID list.
 * Later occurrences of the same type override earlier (e.g. Complete name
 * overrides Shortened). Caller can use this for device_found EIR or
 * bt_classic_get_remote_eir result.
 */
int bt_classic_parse_eir(const uint8_t* eir, size_t len, bt_eir_parsed_t* out);

/**
 * @brief Add a custom 128-bit UUID to EIR (Extended Inquiry Response).
 *        Used for CarPlay/iAP2 discovery (e.g. index 0 = CarPlay, 1 = iAP2).
 * @param uuid_128be 128-bit UUID in big-endian order (16 bytes)
 * @param index Slot index 0-7 (BTA_EIR_SERVER_NUM_CUSTOM_UUID)
 * @return 0 on success, negative on failure (BT_STATUS_*)
 */
int bt_classic_eir_add_custom_uuid(const uint8_t uuid_128be[16], uint8_t index);

/**
 * @brief Remove a custom UUID from EIR at the given index.
 * @param index Slot index 0-7
 * @return 0 on success, negative on failure (BT_STATUS_*)
 */
int bt_classic_eir_remove_custom_uuid(uint8_t index);

#ifdef __cplusplus
}
#endif

#endif // BT_CLASSIC_EIR_H
