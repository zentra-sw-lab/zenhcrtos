/**
 * @file cast_api.h
 * @author your name (you@domain.com)
 * @brief 
 * @version 0.1
 * @date 2022-01-20
 * 
 * @copyright Copyright (c) 2022
 * 
 */

#ifndef __CAST_API_H__
#define __CAST_API_H__

#ifdef USBMIRROR_SUPPORT
#include <hccast/hccast_um.h>
#endif

#include <hccast/hccast_scene.h>

#ifdef SUPPORT_HID
#include <hidalgo/hccast_hid.h>
#endif


#ifdef __cplusplus
extern "C" {
#endif

int cast_init(void);
int cast_deinit(void);
bool cast_is_demo(void);
bool cast_hid_is_demo(void);
bool cast_hidm_is_demo(void);

#ifdef SUPPORT_HID
int hccast_hid_callback_event(hccast_hid_report_evt_e event, char *data, unsigned int len);
#endif

int cast_usb_mirror_init(void);
int cast_usb_mirror_deinit(void);
int cast_usb_mirror_start(void);
int cast_usb_mirror_stop(void);

#ifdef __cplusplus
} /*extern "C"*/
#endif

#endif


