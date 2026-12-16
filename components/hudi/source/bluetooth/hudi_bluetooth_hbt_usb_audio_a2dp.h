#ifndef __HUDI_BLUETOOTH_HBT_USB_AUDIO_A2DP_H__
#define __HUDI_BLUETOOTH_HBT_USB_AUDIO_A2DP_H__

#ifdef HUDI_BLUETOOTH_USE_HBT_USB
#include <hbt/bt_classic_a2dp.h>
int hudi_bluetooth_hbt_usb_a2dp_audio_callbacks_get(const bt_a2dp_audio_callbacks_t **callbacks);
#endif

void hudi_bluetooth_hbt_usb_a2dp_audio_cleanup(void);

/*
 * HSVC / EX volume_set/get path. Caches 0..100 and applies to i2sitx when the
 * A2DP playback track is open; audio_create reapplies the cached value.
 */
int hudi_bluetooth_hbt_usb_a2dp_volume_set(int vol);
int hudi_bluetooth_hbt_usb_a2dp_volume_get(int *vol);

#endif
