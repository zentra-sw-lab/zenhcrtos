/**
 * @file bt_test_helper.h
 * @brief Test helper functions for accessing low-level Bluetooth APIs
 * 
 * This module provides wrapper functions for test-specific operations that
 * require access to low-level stack APIs. These functions are only used
 * within the test program and are not part of the public API.
 */

#ifndef BT_TEST_HELPER_H
#define BT_TEST_HELPER_H

#include <hbt/bt_api_types.h>
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Get current Class of Device (COD)
 * @param cod Output parameter for COD value (0xSSMMmm format)
 * @return 0 on success, negative on failure
 */
int bt_test_get_cod(uint32_t *cod);

/**
 * @brief Set Class of Device (COD) to Car Audio
 * @return 0 on success, negative on failure
 */
int bt_test_set_cod_car_audio(void);

/**
 * @brief Set discoverable mode
 * @param mode 0=none, 1=connectable, 2=discoverable
 * @return 0 on success, negative on failure
 */
int bt_test_set_discoverable(int mode);

/**
 * @brief Clear device list (helper function)
 */
void bt_test_clear_device_list(void);

#ifdef __cplusplus
}
#endif

#endif // BT_TEST_HELPER_H
