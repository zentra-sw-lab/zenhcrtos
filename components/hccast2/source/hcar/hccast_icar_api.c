#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <pthread.h>
#include <errno.h>

#include <hccast_com.h>
#include <hccast_log.h>
#include <hccast_icar.h>
#include <hcar/icar_api.h>

int __attribute__((weak)) icar_init(icar_evt_notifer notifier, unsigned int feature)
{
    printf("[WEAK] %s\n", __func__);
    return 0;
}

int __attribute__((weak)) icar_deinit(void)
{
    printf("[WEAK] %s\n", __func__);
    return 0;
}

int __attribute__((weak)) icar_bt_start(icar_args_t *config, icar_iap_write_f write_func)
{
    printf("[WEAK] %s\n", __func__);
    return 0;
}
int __attribute__((weak)) icar_bt_stop(void)
{
    printf("[WEAK] %s\n", __func__);
    return 0;
}

int __attribute__((weak)) icar_bt_feed(unsigned char *data, unsigned int len)
{
    printf("[WEAK] %s\n", __func__);
    return 0;
}

int __attribute__((weak)) icar_bt_reconnect(icar_args_t *config)
{
    printf("[WEAK] %s\n", __func__);
    return 0;
}

int __attribute__((weak)) icar_iap_start(icar_args_t *config, icar_iap_write_f write_func)
{
    printf("[WEAK] %s\n", __func__);
    return 0;
}

int __attribute__((weak)) icar_iap_stop(void)
{
    printf("[WEAK] %s\n", __func__);
    return 0;
}

int __attribute__((weak)) icar_usb_start(icar_args_t *config, void *libusb_dev, void *libusb_handle)
{
    printf("[WEAK] %s\n", __func__);
    return 0;
}

int __attribute__((weak)) icar_usb_stop(void)
{
    printf("[WEAK] %s\n", __func__);
    return 0;
}

int __attribute__((weak)) icar_usb_reconnect(icar_args_t *config)
{
    printf("[WEAK] %s\n", __func__);
    return 0;
}

int __attribute__((weak)) icar_ctrl_nightmode_switch(int on)
{
    printf("[WEAK] %s\n", __func__);
    return 0;
}

int __attribute__((weak)) icar_ctrl_keyframe_fetch(void)
{
    printf("[WEAK] %s\n", __func__);
    return 0;
}

int __attribute__((weak)) icar_ctrl_screen_take(icar_ctrl_constraint_e type)
{
    printf("[WEAK] %s\n", __func__);
    return 0;
}

int __attribute__((weak)) icar_ctrl_screen_untake(void)
{
    printf("[WEAK] %s\n", __func__);
    return 0;
}

int __attribute__((weak)) icar_ctrl_audio_take(icar_ctrl_constraint_e type)
{
    printf("[WEAK] %s\n", __func__);
    return 0;
}

int __attribute__((weak)) icar_ctrl_audio_untake(void)
{
    printf("[WEAK] %s\n", __func__);
    return 0;
}

int __attribute__((weak)) icar_ctrl_phone_call_change(int on_phone)
{
    printf("[WEAK] %s\n", __func__);
    return 0;
}

int __attribute__((weak)) icar_ctrl_speech_mode_change(icar_speech_mode_e speech_mode)
{
    printf("[WEAK] %s\n", __func__);
    return 0;
}

int __attribute__((weak)) icar_hid_multi_touch_send(int press, unsigned short x, unsigned short y, int press1, unsigned short x1, unsigned short y1)
{
    printf("[WEAK] %s\n", __func__);
    return 0;
}
