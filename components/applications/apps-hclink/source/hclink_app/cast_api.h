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

#ifdef HCLINK_SUPPORT
#include <hccast/hccast_hclink.h>
#endif

#include <hccast/hccast_scene.h>

#ifdef HID_SUPPORT
#include <hidalgo/hccast_hid.h>
#endif


#ifdef __cplusplus
extern "C" {
#endif

#ifdef WIFI_AIC8800D_SUPPORT
#define AIRP2P_INTF "wlan2"
#else
#define AIRP2P_INTF "wlan0"
#endif

#ifndef  CONFIG_HTTP_UPGRADE_URL
#define  CONFIG_HTTP_UPGRADE_URL "http://172.16.12.81:80"
#endif    

#ifdef __linux__
#define APK_UPG_CONIG_URL    (CONFIG_HTTP_UPGRADE_URL "/hccast/linux/%s/hclink/HCFOTA.json")
#else
#define APK_UPG_CONIG_URL    (CONFIG_HTTP_UPGRADE_URL "/hccast/rtos/%s/hclink/HCFOTA.json")
#endif
#define HCLINK_APK_URL      "https://apk.hichiptech.com/apk/download/hclink/?version=1.3.6"

typedef enum{
    CAST_TYPE_AIRCAST = 0,
    CAST_TYPE_DLNA,
    CAST_TYPE_MIRACAST,

    CAST_TYPE_NONE,
}cast_type_t;

#ifdef HCLINK_SUPPORT
typedef enum
{
    CAST_HCLINK_MODE_AP = 0,
    CAST_HCLINK_MODE_P2P,
}cast_hclink_mode_e;
#endif

typedef struct {
    int desc_type;
    int rf_onoff;
    int status;
    char device_name[32];
    void *ble_handle;
} cast_ble_info_t;

int cast_get_service_name(cast_type_t cast_type, char *service_name, int length);
int cast_init(void);
int cast_deinit(void);
bool cast_hid_is_demo(void);
bool cast_hidm_is_demo(void);

#ifdef HID_SUPPORT
int hccast_hid_callback_event(hccast_hid_report_evt_e event, char *data, unsigned int len);
#endif

bool cast_api_get_play_request_flag(void);
void cast_api_set_play_request_flag(bool val);
int cast_set_drv_hccast_type(cast_type_t type);
int cast_get_flip_info(int *rotate_type, int *flip_type);

#ifdef BLUETOOTH_HID_SUPPORT
int cast_ble_hid_init(void);
int cast_ble_hid_deinit(void);
int cast_ble_hid_device_connect_status_get(void);
cast_ble_info_t* cast_ble_hid_info_get(void);
int cast_ble_hid_event_feed(unsigned int type, char *data, unsigned int len);
#endif

#ifdef HCLINK_SUPPORT
int hccast_hclink_callback_func(hccast_hclink_event_e event, hccast_hclink_event_args_u *param);
void cast_hclink_mirror_rotate_init(void);
int cast_hclink_service_start(void);
int cast_hclink_service_stop(void);
bool cast_hclink_is_demo(void);

#endif

#ifdef __cplusplus
} /*extern "C"*/
#endif

#endif


