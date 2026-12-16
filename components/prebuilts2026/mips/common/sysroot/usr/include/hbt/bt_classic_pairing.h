/**
 * @file bt_classic_pairing.h
 * @brief Classic Bluetooth SSP pairing interface
 */

#ifndef BT_CLASSIC_PAIRING_H
#define BT_CLASSIC_PAIRING_H

// Include bt_api_types.h for type definitions
// Note: Do not include hardware/bluetooth.h here - it should only be included in .cc files
#include "bt_api_types.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Pairing type
 */
typedef enum {
    BT_PAIRING_TYPE_PIN = 0,                          /**< Legacy PIN pairing */
    BT_PAIRING_TYPE_PASSKEY = 1,                     /**< Passkey pairing */
    BT_PAIRING_TYPE_SSP_JUST_WORKS = 2,              /**< SSP Just Works */
    BT_PAIRING_TYPE_SSP_NUMERIC_COMPARISON = 3,      /**< SSP Numeric Comparison */
    BT_PAIRING_TYPE_SSP_PASSKEY_ENTRY = 4,           /**< SSP Passkey Entry */
    BT_PAIRING_TYPE_SSP_PASSKEY_NOTIFICATION = 5,     /**< SSP Passkey Notification */
} bt_pairing_type_t;

// bt_io_cap_t is defined in bt_api_types.h

/**
 * @brief Pairing complete reason (on_pairing_complete reason when success=false)
 * reason is int, values align with bt_status_t; stack may return other implementation-defined values.
 */
typedef enum {
    BT_PAIRING_REASON_SUCCESS         = 0,   /**< Success (when success=true) */
    BT_PAIRING_REASON_FAIL            = 1,   /**< Generic failure */
    BT_PAIRING_REASON_NOT_READY       = 2,   /**< Adapter not ready */
    BT_PAIRING_REASON_AUTH_FAILURE    = 9,   /**< Authentication failure (wrong key/Passkey, etc.) */
    BT_PAIRING_REASON_RMT_DEV_DOWN    = 10,  /**< Remote device disconnected or unreachable */
    BT_PAIRING_REASON_AUTH_REJECTED   = 11,  /**< Remote device rejected pairing */
    BT_PAIRING_REASON_TIMEOUT         = 15,  /**< Pairing timeout */
} bt_pairing_reason_t;

/**
 * @brief Pairing callback function structure
 */
typedef struct {
    /**
     * @brief Pairing request callback
     * @param addr Device address
     * @param type Pairing type
     * @param passkey Passkey value (for SSP variants that need it)
     * @param io_cap Remote device IO capability (bt_io_cap_t), BT_IO_CAP_UNKNOWN if not available
     */
    void (*on_pairing_request)(const bt_addr_t* addr, bt_pairing_type_t type, uint32_t passkey, bt_io_cap_t io_cap);
    
    /**
     * @brief PIN request callback (Legacy pairing)
     * @param addr Device address
     * @param min_16_digit Whether 16-digit PIN is required
     */
    void (*on_pin_request)(const bt_addr_t* addr, bool min_16_digit);
    
    /**
     * @brief Passkey request callback
     * @param addr Device address
     */
    void (*on_passkey_request)(const bt_addr_t* addr);
    
    /**
     * @brief Pairing complete callback
     * @param addr Device address
     * @param success true if pairing succeeded
     * @param reason BT_PAIRING_REASON_SUCCESS(0) when success; one of bt_pairing_reason_t or
     *               other implementation-defined values when failed (treat unknown as BT_PAIRING_REASON_FAIL)
     */
    void (*on_pairing_complete)(const bt_addr_t* addr, bool success, int reason);
} bt_pairing_callbacks_t;

/**
 * @brief Register pairing callbacks
 * @param callbacks Callback function structure, can be NULL
 * @return 0 on success, negative on failure
 */
int bt_classic_register_pairing_callbacks(const bt_pairing_callbacks_t* callbacks);

/**
 * @brief Start pairing with device
 * @param addr Device address
 * @return 0 on success, negative on failure
 */
int bt_classic_start_pairing(const bt_addr_t* addr);

/**
 * @brief Accept or reject pairing request
 * @param addr Device address
 * @param accept true to accept, false to reject
 * @return 0 on success, negative on failure
 */
int bt_classic_accept_pairing(const bt_addr_t* addr, bool accept);

/**
 * @brief Reply to PIN request (Legacy pairing)
 * @param addr Device address
 * @param accept true to accept, false to reject
 * @param pin PIN code (if accept is true)
 * @param pin_len PIN code length (1-16)
 * @return 0 on success, negative on failure
 */
int bt_classic_pin_reply(const bt_addr_t* addr, bool accept, const uint8_t* pin, uint8_t pin_len);

/**
 * @brief Reply to Passkey request
 * @param addr Device address
 * @param accept true to accept, false to reject
 * @param passkey Passkey value (0-999999)
 * @return 0 on success, negative on failure
 */
int bt_classic_passkey_reply(const bt_addr_t* addr, bool accept, uint32_t passkey);

/**
 * @brief Reply to SSP pairing request
 * @param addr Device address
 * @param variant SSP variant
 * @param accept true to accept, false to reject
 * @param passkey Passkey value (for variants that need it)
 * @return 0 on success, negative on failure
 */
int bt_classic_ssp_reply(const bt_addr_t* addr, bt_ssp_variant_t variant, bool accept, uint32_t passkey);

#ifdef __cplusplus
}
#endif

#endif // BT_CLASSIC_PAIRING_H
