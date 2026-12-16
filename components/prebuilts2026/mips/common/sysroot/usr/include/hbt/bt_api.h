/**
 * @file bt_api.h
 * @brief Bluetooth API main entry
 */

#ifndef BT_API_H
#define BT_API_H

// Include bt_api_types.h for type definitions
// Note: Do not include hardware/bluetooth.h here - it should only be included in .cc files
#include "bt_api_types.h"
#include "bt_adapter.h"
#include "bt_device.h"
#include "bt_event.h"
#include "bt_classic_pairing.h"
#include "bt_classic_eir.h"
#include "bt_classic_sdp.h"
#include "bt_classic_audio.h"
#include "bt_classic_hfp.h"
#include "bt_classic_a2dp.h"
#include "bt_classic_a2dp_source.h"
#include "bt_classic_avrcp.h"
#include "bt_classic_pbap.h"
#include "bt_ble_scan.h"
#include "bt_ble_pairing.h"
#include "bt_ble_gatt_server.h"
#include "bt_ble_gatt_client.h"
#include "bt_ble_conn.h"
#include "bt_config_path.h"
#include "bt_debug.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Get error description string
 * @param status Status code
 * @return Error description string
 */
const char* bt_get_error_string(bt_status_t status);

#ifdef __cplusplus
}
#endif

#endif // BT_API_H
