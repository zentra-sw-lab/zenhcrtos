/**
 * @file bt_debug.h
 * @brief Bluetooth debug and trace utilities
 */

#ifndef BT_DEBUG_H
#define BT_DEBUG_H

// Include bt_api_types.h for type definitions
// Note: Do not include hardware/bluetooth.h here - it should only be included in .cc files
#include "bt_api_types.h"
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Trace module types
 */
typedef enum {
    BT_DEBUG_TRACE_MODULE_BTM = 0,      /**< Bluetooth Manager */
    BT_DEBUG_TRACE_MODULE_HCI,          /**< HCI layer */
    BT_DEBUG_TRACE_MODULE_L2CAP,        /**< L2CAP layer */
    BT_DEBUG_TRACE_MODULE_RFCOMM,       /**< RFCOMM layer */
    BT_DEBUG_TRACE_MODULE_AVDT,         /**< AVDTP layer */
    BT_DEBUG_TRACE_MODULE_AVRC,         /**< AVRCP layer */
    BT_DEBUG_TRACE_MODULE_A2DP,         /**< A2DP layer */
    BT_DEBUG_TRACE_MODULE_SDP,          /**< SDP layer */
    BT_DEBUG_TRACE_MODULE_SMP,          /**< SMP layer */
    BT_DEBUG_TRACE_MODULE_BTAPP,        /**< Application layer */
    BT_DEBUG_TRACE_MODULE_ALL           /**< All modules */
} bt_debug_trace_module_t;

/**
 * @brief Trace level values
 */
typedef enum {
    BT_DEBUG_TRACE_LEVEL_NONE = 0,      /**< No trace messages */
    BT_DEBUG_TRACE_LEVEL_ERROR,         /**< Error condition trace messages */
    BT_DEBUG_TRACE_LEVEL_WARNING,      /**< Warning condition trace messages */
    BT_DEBUG_TRACE_LEVEL_API,           /**< API traces */
    BT_DEBUG_TRACE_LEVEL_EVENT,        /**< Debug messages for events */
    BT_DEBUG_TRACE_LEVEL_DEBUG,         /**< Full debug messages */
    BT_DEBUG_TRACE_LEVEL_VERBOSE       /**< Verbose messages */
} bt_debug_trace_level_t;

/**
 * @brief Trace level information structure
 */
typedef struct {
    uint8_t btm;        /**< BTM trace level */
    uint8_t hci;        /**< HCI trace level */
    uint8_t l2cap;      /**< L2CAP trace level */
    uint8_t rfcomm;     /**< RFCOMM trace level */
    uint8_t avdt;       /**< AVDTP trace level */
    uint8_t avrc;       /**< AVRCP trace level */
    uint8_t a2dp;       /**< A2DP trace level */
    uint8_t sdp;        /**< SDP trace level */
    uint8_t smp;        /**< SMP trace level */
    uint8_t btapp;      /**< Application trace level */
} bt_debug_trace_levels_t;

/**
 * @brief Dump Bluetooth stack state information
 * @param fd File descriptor to write dump output (use -1 for stdout)
 * @return 0 on success, negative on failure
 * 
 * @note This function requires access to the low-level Bluetooth interface.
 *       If the interface is not available, this function will return an error.
 */
int bt_debug_dump_stack(int fd);

/**
 * @brief Set trace level for a specific module
 * @param module Module to set trace level for
 * @param level Trace level (0-6)
 * @return Previous trace level on success, negative on failure
 */
int bt_debug_set_trace_level(bt_debug_trace_module_t module, uint8_t level);

/**
 * @brief Get current trace levels for all modules
 * @param levels Output structure to store trace levels
 * @return 0 on success, negative on failure
 */
int bt_debug_get_trace_levels(bt_debug_trace_levels_t* levels);

/**
 * @brief Get trace level for a specific module
 * @param module Module to get trace level for
 * @return Current trace level (0-6), or negative on failure
 */
int bt_debug_get_trace_level(bt_debug_trace_module_t module);

#ifdef __cplusplus
}
#endif

#endif // BT_DEBUG_H
