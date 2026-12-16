#include <hudi_log.h>

#include "hudi_bluetooth_hbt_usb_audio.h"
#include "hudi_bluetooth_hbt_usb_audio_a2dp.h"
#include "hudi_bluetooth_hbt_usb_audio_sco.h"

#ifdef HUDI_BLUETOOTH_USE_HBT_USB
#include <hbt/bt_api.h>
#include <hbt/bt_classic_a2dp.h>
#include <hbt/bt_classic_sco_audio.h>
#endif

int hudi_bluetooth_hbt_usb_audio_register_callbacks(void)
{
#ifdef HUDI_BLUETOOTH_USE_HBT_USB
    const bt_a2dp_audio_callbacks_t *a2dp_audio_callbacks = NULL;
    const bt_sco_audio_callbacks_t *sco_audio_callbacks = NULL;
    int ret = 0;

    ret = hudi_bluetooth_hbt_usb_a2dp_audio_callbacks_get(&a2dp_audio_callbacks);
    if (ret != 0 || !a2dp_audio_callbacks) {
        hudi_log(HUDI_LL_WARNING, "hbt usb a2dp callback get failed: %d\n", ret);
    } else {
        ret = bt_a2dp_register_audio_callbacks(a2dp_audio_callbacks);
        if (ret != BT_STATUS_SUCCESS) {
            hudi_log(HUDI_LL_WARNING, "bt_a2dp_register_audio_callbacks failed: %d\n", ret);
        }
    }

    ret = hudi_bluetooth_hbt_usb_sco_audio_callbacks_get(&sco_audio_callbacks);
    if (ret != 0 || !sco_audio_callbacks) {
        hudi_log(HUDI_LL_WARNING, "hbt usb sco callback get failed: %d\n", ret);
    } else {
        ret = bt_sco_register_audio_callbacks(sco_audio_callbacks);
        if (ret != BT_STATUS_SUCCESS) {
            hudi_log(HUDI_LL_WARNING, "bt_sco_register_audio_callbacks failed: %d\n", ret);
        }
    }
#endif
    return 0;
}

void hudi_bluetooth_hbt_usb_audio_cleanup(void)
{
    hudi_bluetooth_hbt_usb_a2dp_audio_cleanup();
    hudi_bluetooth_hbt_usb_sco_audio_cleanup();
}
