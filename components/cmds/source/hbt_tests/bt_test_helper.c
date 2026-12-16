/**
 * @file bt_test_helper.c
 * @brief Test helper functions implementation
 * 
 * This module provides wrapper functions for test-specific operations that
 * require access to low-level stack APIs. These functions are only used
 * within the test program and are not part of the public API.
 */

#include <stdio.h>
#include "bt_test_helper.h"
#include <hbt/bt_adapter.h>
#include <hbt/bt_classic_hfp.h>

// External device list function (defined in main.c)
extern void FlushDeviceList(void);

int bt_test_get_cod(uint32_t *cod)
{
	// Use public API
	return bt_adapter_get_cod(cod);
}

int bt_test_set_cod_car_audio(void)
{
	// Car Audio COD: {Service, Major, Minor}
	// Service Class: 0x64 = Rendering(0x04) + Audio(0x20) + Telephony(0x40)
	// Major Class: 0x04 = Audio/Video
	// Minor Class: 0x20 = Car Audio
	// Full COD: 0x640420
	uint32_t car_audio_cod = 0x640420;

	int status = bt_adapter_set_cod(car_audio_cod);
	if (status == 0) {
		// Re-register HFP service to ensure SDP records are properly published
		// This is critical for phone to recognize the device as HFP-capable
		// Use public API instead of direct low-level call
		int hfp_status = bt_hfp_reregister_service();
		if (hfp_status == 0) {
			printf("[bt_test_helper] HFP service re-registered successfully\n");
		} else {
			printf("[bt_test_helper] WARNING: Failed to re-register HFP service: %d\n", hfp_status);
		}
		return 0;
	}

	return -1;
}

int bt_test_set_discoverable(int mode)
{
	bt_scan_mode_t scan_mode;

	switch (mode) {
	case 0:
		scan_mode = BT_SCAN_MODE_NONE;
		break;
	case 1:
		scan_mode = BT_SCAN_MODE_CONNECTABLE;
		break;
	case 2:
	default:
		scan_mode = BT_SCAN_MODE_CONNECTABLE_DISCOVERABLE;
		break;
	}

	// Use adapter API to set scan mode
	return bt_adapter_set_scan_mode(scan_mode);
}

void bt_test_clear_device_list(void)
{
	FlushDeviceList();
}
