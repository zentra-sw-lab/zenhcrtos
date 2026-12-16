#ifndef __HUDI_BLUETOOTH_HBT_USB_AUDIO_SCO_H__
#define __HUDI_BLUETOOTH_HBT_USB_AUDIO_SCO_H__

#ifdef HUDI_BLUETOOTH_USE_HBT_USB
#include <hbt/bt_classic_sco_audio.h>
int hudi_bluetooth_hbt_usb_sco_audio_callbacks_get(const bt_sco_audio_callbacks_t **callbacks);
#endif

void hudi_bluetooth_hbt_usb_sco_audio_cleanup(void);

#endif
