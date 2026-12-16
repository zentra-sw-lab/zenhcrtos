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

#ifdef DLNA_SUPPORT
#include <hccast/hccast_dlna.h>
#endif

#ifdef DIAL_SUPPORT
#include <hccast/hccast_dial.h>
#endif

#ifdef AIRCAST_SUPPORT
#include <hccast/hccast_air.h>
#endif

#ifdef MIRACAST_SUPPORT
#include <hccast/hccast_mira.h>
#endif

#ifdef HCLINK_SUPPORT
#include <hccast/hccast_hclink.h>
#endif

#ifdef USBMIRROR_SUPPORT
#include <hccast/hccast_um.h>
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
#define APK_UPG_CONIG_URL    (CONFIG_HTTP_UPGRADE_URL "/hccast/linux/%s/hcscreenhybrid/HCFOTA.json")
#else
#define APK_UPG_CONIG_URL    (CONFIG_HTTP_UPGRADE_URL "/hccast/rtos/%s/hcscreenhybrid/HCFOTA.json")
#endif
#define HCLINK_APK_URL       "https://apk.hichiptech.com/apk/download/hclink/?version=1.3.7"

typedef enum{
    CAST_TYPE_AIRCAST = 0,
    CAST_TYPE_DLNA,
    CAST_TYPE_MIRACAST,

    CAST_TYPE_NONE,
}cast_type_t;

typedef enum
{
    CAST_DIAL_CONN_NONE = 0,
    CAST_DIAL_CONN_CONNECTING,
    CAST_DIAL_CONN_CONNECTED,
}cast_dial_conn_e;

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
void cast_restart_services(void);
int cast_init(void);
int cast_deinit(void);
bool cast_air_is_demo(void);
bool cast_dial_is_demo(void);
bool cast_um_is_demo(void);
bool cast_airp2p_is_demo(void);
bool cast_hid_is_demo(void);
bool cast_hidm_is_demo(void);

#ifdef HID_SUPPORT
int hccast_hid_callback_event(hccast_hid_report_evt_e event, char *data, unsigned int len);
#endif

cast_dial_conn_e cast_dial_connect_state(void);
int cast_mira_set_default_res(void);
int cast_air_set_default_res(void);
int cast_set_drv_hccast_type(cast_type_t type);
void cast_p2p_switch_thread_start(void);
void cast_p2p_switch_thread_stop(void);
int cast_get_p2p_switch_enable(void);
int cast_set_p2p_switch_enable(int enable);
void  cast_p2p_enable_concurrent_mode(void);
int cast_reset_p2p_switch_state(void);
int cast_set_wifi_p2p_state(int enable);
int cast_detect_p2p_exception(void);
int cast_reset_p2p_exception(void);
void cast_air_reset_video(void);
void cast_set_photo_detect_enable(int enable);
int cast_get_flip_info(int *rotate_type, int *flip_type);
int cast_set_cur_airp2p_channel(int channel);
int cast_get_cur_airp2p_channel(void);

#ifdef DLNA_SUPPORT
int hccast_dlna_callback_func(hccast_dlna_event_e event, void* in, void* out);
#ifdef DIAL_SUPPORT
int hccast_dial_callback_func(hccast_dial_event_e event, void* in, void* out);
#else
int hccast_dial_service_uninit(void);
int hccast_dial_service_start(void);
int hccast_dial_service_stop(void);
#endif
#else
int hccast_dlna_service_uninit(void);
int hccast_dlna_service_start(void);
int hccast_dlna_service_stop(void);
#endif

#ifdef MIRACAST_SUPPORT
int hccast_mira_callback_func(hccast_mira_event_e event, void* in, void* out);
#else
int hccast_mira_service_start(void);
int hccast_mira_service_stop(void);
int hccast_mira_player_init(void);
int hccast_mira_get_stat(void);
int hccast_mira_service_uninit(void);
#endif

#ifdef AIRCAST_SUPPORT
int hccast_air_callback_event(hccast_air_event_e event, void* in, void* out);
#else
int hccast_air_audio_state_get(void);
int hccast_air_service_start(void);
int hccast_air_service_stop(void);
int hccast_air_mdnssd_start(void);
int hccast_air_mdnssd_stop(void);
int hccast_air_service_is_start(void);
#endif


#ifdef USBMIRROR_SUPPORT
int cast_usb_mirror_init(void);
int cast_usb_mirror_deinit(void);
int cast_usb_mirror_start(void);
int cast_usb_mirror_stop(void);
int cast_um_dev_is_connected(void);
#else
/*
int hccast_um_init(void);
int hccast_um_deinit(void);
int hccast_um_param_set(hccast_um_param_t *param);
int hccast_ium_start(char *uuid, hccast_um_cb event_cb);
int hccast_ium_stop(void);
int hccast_aum_start(hccast_aum_param_t *param, hccast_um_cb event_cb);
int hccast_aum_stop(void);
*/
#endif

void restart_air_service_by_hdmi_change(void);

#ifdef BLUETOOTH_HID_SUPPORT
int cast_ble_hid_init(void);
int cast_ble_hid_deinit(void);
int cast_ble_hid_device_connect_status_get(void);
cast_ble_info_t *cast_ble_hid_info_get(void);
int cast_ble_hid_event_feed(unsigned int type, char *data, unsigned int len);
#endif

#ifdef HCLINK_SUPPORT
int hccast_hclink_callback_func(hccast_hclink_event_e event, hccast_hclink_event_args_u *param);
void cast_hclink_mirror_rotate_init(void);
int cast_hclink_service_start(void);
int cast_hclink_service_stop(void);
int cast_hclink_is_playing(void);
int cast_hclink_set_mode(int mode);
int cast_hclink_get_mode(void);
bool cast_hclink_is_demo(void);
#endif

#ifdef __cplusplus
} /*extern "C"*/
#endif

#endif


