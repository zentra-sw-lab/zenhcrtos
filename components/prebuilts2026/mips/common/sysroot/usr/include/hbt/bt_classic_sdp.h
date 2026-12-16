/**
 * @file bt_classic_sdp.h
 * @brief Classic Bluetooth SDP (Service Discovery Protocol) interface
 */

#ifndef BT_CLASSIC_SDP_H
#define BT_CLASSIC_SDP_H

// Include bt_api_types.h for type definitions
// Note: Do not include hardware/bluetooth.h here - it should only be included in .cc files
#include "bt_api_types.h"
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief SDP service record structure
 */
typedef struct {
    uint16_t service_uuid;          /**< ServiceClass UUID (16-bit) */
    uint16_t profile_uuid;          /**< Profile UUID (16-bit, 0 if not used) */
    uint8_t rfcomm_channel;         /**< RFCOMM channel (0 means dynamic allocation) */
    uint16_t l2cap_psm;             /**< L2CAP PSM (0 means not used) */
    char service_name[256];         /**< Service name */
} bt_sdp_service_record_t;

/**
 * @brief SDP query result structure
 */
typedef struct {
    uint16_t service_uuid;          /**< ServiceClass UUID */
    uint8_t rfcomm_channel;         /**< RFCOMM channel (0 if not found) */
    uint16_t l2cap_psm;             /**< L2CAP PSM (0 if not found) */
    char service_name[256];         /**< Service name */
    bool found;                     /**< Whether service was found */
} bt_sdp_query_result_t;

/**
 * @brief Add SDP service record (Server)
 * @param record Service record structure
 * @param handle Output parameter for record handle
 * @return 0 on success, negative on failure
 */
int bt_classic_sdp_add_service(const bt_sdp_service_record_t* record, uint32_t* handle);

/**
 * @brief Remove SDP service record (Server)
 * @param handle Record handle returned from bt_classic_sdp_add_service
 * @return 0 on success, negative on failure
 */
int bt_classic_sdp_remove_service(uint32_t handle);

/**
 * @brief Query remote SDP service (Client, 16-bit UUID)
 * @param addr Remote device address
 * @param uuid Service UUID to query (16-bit)
 * @param result Output query result
 * @return 0 on success, negative on failure
 */
int bt_classic_sdp_query_service(const bt_addr_t* addr, uint16_t uuid, bt_sdp_query_result_t* result);

/**
 * @brief Query remote SDP service (Client, 128-bit UUID)
 * @param addr Remote device address
 * @param uuid128 Service UUID (128-bit, 16 bytes, big-endian)
 * @param result Output query result (service_uuid set to 0 when using 128-bit)
 * @return 0 on success, negative on failure
 */
int bt_classic_sdp_query_service_uuid128(const bt_addr_t* addr, const uint8_t* uuid128, bt_sdp_query_result_t* result);

#ifdef __cplusplus
}
#endif

#endif // BT_CLASSIC_SDP_H
