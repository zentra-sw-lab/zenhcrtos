#ifndef _HCCAST_WIFI_CTRL_H_
#define _HCCAST_WIFI_CTRL_H_

#include <stdbool.h>
#include "hccast_wifi_mgr.h"

#define WIFI_CTRL_PATH_HOSTAP   "/var/run/hostapd"
#define WIFI_CTRL_PATH_STA      "/var/run/wpa_supplicant"


#define CHANNEL_1_FREQ    2412
#define CHANNEL_14_FREQ   2484
#define CHANNEL_36_FREQ   5180

#define FREQ_TO_CHANNEL(freq) \
    ((freq < 5000) ? \
        ((freq - CHANNEL_1_FREQ) / 5) : \
        ((freq - CHANNEL_36_FREQ) / 20 + 36))

#define CHANNEL_TO_FREQ(channel) \
    ((channel <= 14) ? \
        (CHANNEL_1_FREQ + (channel-1)*5) : \
        (CHANNEL_36_FREQ + (channel-36)*20))

/**
 * It runs a command on the wpa_supplicant or hostapd process
 *
 * @param ifname the interface name of the wireless network card, such as wlan0, p2p0, etc.
 * @param mode HCCAST_WIFI_MODE_HOSTAP or HCCAST_WIFI_MODE_STA
 * @param cmd the command to be executed
 * @param result the result of the command execution
 * @param len the length of the result buffer
 *
 * @return The return value  0 - success, other - failed.
 *
 * common CMD:
 *  "STATUS-NO_EVENTS"
 *  "STATUS-DRIVER"
 *  "STATUS-VERBOSE"
 *  "SIGNAL_POLL"
 *  ""
 */
int wifi_ctrl_run_cmd(const char *ifname, hccast_wifi_mode_e mode, char *cmd, char *result, unsigned int *len);

/**
 * It gets the current status of the WiFi interface
 *
 * @param ifname the interface name, such as wlan0, p2p0, etc.
 * @param mode the mode of the interface, STA or AP
 * @param result the result of the query
 */
int wifi_ctrl_get_status(const char* ifname, hccast_wifi_mode_e mode, hccast_wifi_status_result_t *result);

/**
 * It gets the signal strength of the current connection
 *
 * @param result the result of the signal poll
 */
int wifi_ctrl_get_signal_poll(hccast_wifi_signal_poll_result_t *result);

/**
 * This function is used to get the list of APs that the device connected (save)
 *
 * @param ifname network interface name
 *
 * @param info_res The structure of the networks information returned by the function
 *
 * @return
 */
int wifi_ctrl_get_list_net(char* ifname, hccast_wifi_list_net_result_t *res);

/**
 * It removes a network from the wpa_supplicant.conf file.
 *
 * @param ifname network interface name
 *
 * @param net_id the network id of the network to be removed.
 *
 * @return The return value is the network id of the newly created network.
 */
int wifi_ctrl_do_remove_net_by_id(char* ifname, char* net_id);

/**
 * It removes all the networks from the interface.
 *
 * @param ifname the interface name of the wifi device, such as wlan0
 *
 * @return The return value is the number of networks that were removed.
 */
int wifi_ctrl_do_remove_net_all(char* ifname);

/**
 * It connects to a WiFi AP
 *
 * @param ap_info the structure of the AP information, including the SSID and password of the AP.
 *
 * @return The return value is the number of bytes that were written to the file.
 */
int wifi_ctrl_do_ap_connect(const hccast_wifi_ap_info_t *ap_info);

/**
 * This function is used to disconnect APs
 */
int wifi_ctrl_do_ap_disconnect(void);

int wifi_ctrl_get_connect_status(void);

/**
 * This function is used to scan the available APs
 */
int wifi_ctrl_do_scan(void);

int wifi_ctrl_get_scan_status(void);

/**
 * It removes all the networks from the interface.
 *
 * @param ifname the interface name of the wifi device, such as wlan0
 *
 * @return The return value is the number of networks that were removed.
 */
int wifi_ctrl_do_abort_scan(char *ifname);

int wifi_ctrl_do_abort_ap_connect(void);

/**
 * This function is used to set scan duration.
 *
 * @param timeout time (ms).
 */
int wifi_ctrl_set_scan_duration(int timeout);

/**
 * This function is used to set wpa scan total timeout.
 *
 * @param timeout time (s).
 */
int wifi_ctrl_set_scan_timeout(int timeout);

/**
 * Get the scan result of the AP list
 *
 * @param scan_res the pointer to the structure of the scan result
 */
int wifi_ctrl_get_scan_result(hccast_wifi_scan_result_t *scan_res);

/**
 * It gets the capability of the wifi device
 *
 * @param type the type of capability to get.
 * @param res the result of the command
 * @param res_len the length of the buffer pointed to by res.
 *
 * @return The reply is a string of the form:
 */
int wifi_ctrl_get_capability(char* type, char* res, size_t res_len);

/**
 * It enables or disables the hostap interface
 *
 * @param enable 1 for enable, 0 for disable
 *
 * @return 0: success, < 0 failed.
 */
int wifi_ctrl_hostap_interface_enable(bool enable);

/**
 * It gets the status of the hostapd
 *
 * @param result the result of the command execution
 *
 * @return the status of the hostapd.
 */
int wifi_ctrl_hostap_get_status(hccast_wifi_hostap_status_result_t *result);

/**
 * It sets the hostapd configuration
 *
 * @param conf the configuration of the AP
 *
 * @return The return value is the result of the command.
 */
int wifi_ctrl_hostap_set_conf(hccast_wifi_hostap_conf_t *conf);

/**
 * It changes the wifi mode to the specified mode
 *
 * @param mode the frequency mode of the wifi, which can be 5G, 60G, or 24G.
 *
 * @return The return value is the return value of the function wifi_ctrl_run_cmd.
 */
int wifi_ctrl_hostap_switch_mode(hccast_wifi_freq_mode_e mode);

/**
 * It changes the wifi mode to the specified mode
 *
 * @param mode the frequency mode of the wifi, which can be 5G, 60G, or 24G.
 *
 * @param channel the frequency for channel (Must correspond to mode)
 *
 * @flag hostap option (res)
 *
 * @return The return value is the return value of the function wifi_ctrl_run_cmd.
 */
int wifi_ctrl_hostap_switch_mode_ex(hccast_wifi_freq_mode_e mode, int channel, int flag);

/**
 * It changes the hostap wifi channel to the specified mode
 *
 * @param channel the channel of the wifi, which can be 5G, 60G, or 24G channel list.
 *
 * @return The return value is the return value of the function wifi_ctrl_run_cmd.
 */
int wifi_ctrl_hostap_switch_channel(int channel);

/**
* It converts a string like "\xE4\xB8\xAD\xE6\x96\x87" to "中文" and
* removes the escape symbols for characters '\\' '"'
*
* @param srcStr The string to be converted.
*
* @return the address of the first character in the string.
*/
char *wifi_ctrl_chinese_conversion(char *srcStr);

int wifi_ctrl_init(hccast_wifi_mgr_event_callback func);

int wifi_ctrl_uninit(void);

int wifi_ctrl_hostap_get_sta_num();

int wifi_ctrl_hostap_is_sta_authorized(const unsigned char mac[6]);

int wifi_ctrl_set_sta_ifname(char *ifname);
int wifi_ctrl_get_sta_ifname(char *ifname, int len);
int wifi_ctrl_set_ap_ifname(char *ifname);
int wifi_ctrl_get_ap_ifname(char *ifname, int len);
int wifi_ctrl_set_p2p_ifname(char *ifname);
int wifi_ctrl_get_p2p_ifname(char *ifname, int len);

int get_line_from_buf(int index, char *line, char *buf);
int result_get(char *str, const char *delim, char *key, char *val, int val_len);

int wifi_ctrl_set_active_wifi_api(int wifi_model);

int wifi_ctrl_p2p_send_cmd(char *cmd);

int wifi_ctrl_set_scan_deny(char *reg);
int wifi_ctrl_set_country_code(char *reg);

// ! The following functions are only for hcrtos
int wifi_ctrl_sta_thread_start(void);
int wifi_ctrl_sta_thread_stop(void);
int wifi_ctrl_hostap_get_config(hccast_wifi_hostap_conf_t *conf);
int wifi_ctrl_hostap_store_config(hccast_wifi_hostap_conf_t *conf);
int wifi_ctrl_hostap_thread_start(void);
int wifi_ctrl_hostap_thread_stop(void);
int wifi_ctrl_hostap_set_best_channel(int ch24G, int ch5G);
int wifi_ctrl_p2p_thread_start(void);
int wifi_ctrl_p2p_thread_stop(void);
int wifi_ctrl_p2p_wps_pbc(void);
int wifi_ctrl_p2p_wps_pbc_ex(char *bssid, char *peer_mac);
int wifi_ctrl_p2p_add_group(int group_id);
int wifi_ctrl_p2p_remove_group(void);
int wifi_ctrl_p2p_get_network_psk(char id, char *psk, unsigned int len);
int wifi_ctrl_p2p_get_network_pairwise(char id, char *pairwise, unsigned int len);
int wifi_ctrl_power_on(hccast_wifi_pm_e mode);
int wifi_ctrl_power_off(hccast_wifi_pm_e mode);

// RTL, common Wifi interface
int wifi_ctrl_wpas_init(hccast_wifi_mgr_event_callback func);
int wifi_ctrl_wpas_uninit(void);
int wifi_ctrl_wpas_set_country_code(char *reg);
int wifi_ctrl_wpas_get_capability(char *type, char *res, size_t res_len);
int wifi_ctrl_wpas_sta_thread_start(void);
int wifi_ctrl_wpas_sta_thread_stop(void);
int wifi_ctrl_wpas_do_ap_connect(const hccast_wifi_ap_info_t *ap_info);
int wifi_ctrl_wpas_do_ap_disconnect(void);
int wifi_ctrl_wpas_get_status(const char *ifname, hccast_wifi_mode_e mode, hccast_wifi_status_result_t *result);
int wifi_ctrl_wpas_get_connect_status(void);
int wifi_ctrl_wpas_get_signal_poll(hccast_wifi_signal_poll_result_t *result);
int wifi_ctrl_wpas_get_list_net(char *ifname, hccast_wifi_list_net_result_t *res);
int wifi_ctrl_wpas_do_scan(void);
int wifi_ctrl_wpas_do_abort_scan(char *ifname);
int wifi_ctrl_wpas_get_scan_status(void);
int wifi_ctrl_wpas_get_aplist(hccast_wifi_scan_result_t *scan_res);
int wifi_ctrl_wpas_set_scan_deny(char *reg);
int wifi_ctrl_wpas_set_scan_duration(int timeout);
int wifi_ctrl_wpas_set_scan_timeout(int timeout);
int wifi_ctrl_wpas_hostap_thread_start(hccast_wifi_hostap_conf_t *conf);
int wifi_ctrl_wpas_hostap_thread_stop(void);
int wifi_ctrl_wpas_hostap_set_conf(hccast_wifi_hostap_conf_t *conf);
void wifi_ctrl_wpas_hostap_mark_pending_enable(void);
int wifi_ctrl_wpas_hostap_switch_mode(hccast_wifi_freq_mode_e mode);
int wifi_ctrl_wpas_hostap_switch_mode_ex(hccast_wifi_freq_mode_e mode, int channel, int flag);
int wifi_ctrl_wpas_hostap_switch_channel(int channel);
int wifi_ctrl_wpas_hostap_set_best_channel(int ch24G, int ch5G, hccast_wifi_hostap_conf_t *conf);
int wifi_ctrl_wpas_hostap_interface_enable(bool enable);
int wifi_ctrl_wpas_hostap_get_sta_num(void);
int wifi_ctrl_wpas_hostap_is_sta_authorized(const unsigned char mac[6]);
int wifi_ctrl_wpas_hostap_get_status(hccast_wifi_hostap_status_result_t *result);
int wifi_ctrl_wpas_p2p_thread_start(void);
int wifi_ctrl_wpas_p2p_thread_stop(void);
int wifi_ctrl_wpas_p2p_wps_pbc(void);
int wifi_ctrl_wpas_p2p_wps_pbc_ex(char *bssid, char *peer_mac);
int wifi_ctrl_wpas_p2p_add_group(int group_id);
int wifi_ctrl_wpas_p2p_remove_group(void);
int wifi_ctrl_wpas_p2p_get_network_psk(char id, char *psk, unsigned int len);
int wifi_ctrl_wpas_p2p_get_network_pairwise(int id, char *pairwise, unsigned int len);
int wifi_ctrl_wpas_p2p_send_cmd(char *cmd);
int wifi_ctrl_wpas_power_on(hccast_wifi_pm_e mode);
int wifi_ctrl_wpas_power_off(hccast_wifi_pm_e mode);
int wifi_ctrl_wpas_hostap_deauthenticate_all(void);

// ECR Wifi interface
int wifi_ctrl_wpas_ecr_set_scan_duration(int duration);
int wifi_ctrl_wpas_ecr_hostap_thread_start(hccast_wifi_hostap_conf_t *conf);
int wifi_ctrl_wpas_ecr_hostap_thread_stop(void);
int wifi_ctrl_wpas_ecr_hostap_set_conf(hccast_wifi_hostap_conf_t *conf);
int wifi_ctrl_wpas_ecr_hostap_switch_mode(hccast_wifi_freq_mode_e mode);
int wifi_ctrl_wpas_ecr_hostap_switch_mode_ex(hccast_wifi_freq_mode_e mode, int channel, int flag);
int wifi_ctrl_wpas_ecr_hostap_switch_channel(int channel);
int wifi_ctrl_wpas_ecr_hostap_interface_enable(bool enable);
int wifi_ctrl_wpas_ecr_hostap_get_sta_num(void);
int wifi_ctrl_wpas_ecr_hostap_get_status(hccast_wifi_hostap_status_result_t *result);
int wifi_ctrl_wpas_ecr_p2p_thread_start(void);
int wifi_ctrl_wpas_ecr_p2p_thread_stop(void);

// ATBM Wifi interface
int wifi_ctrl_wpas_atbm_sta_thread_start(void);
int wifi_ctrl_wpas_atbm_sta_thread_stop(void);
int wifi_ctrl_wpas_atbm_hostap_thread_start(hccast_wifi_hostap_conf_t *conf);
int wifi_ctrl_wpas_atbm_hostap_thread_stop(void);
int wifi_ctrl_wpas_atbm_p2p_thread_start(void);
int wifi_ctrl_wpas_atbm_p2p_thread_stop(void);

// AIC Wifi interface
int wifi_ctrl_wpas_aic_sta_thread_start(void);
int wifi_ctrl_wpas_aic_sta_thread_stop(void);
int wifi_ctrl_wpas_aic_hostap_thread_start(hccast_wifi_hostap_conf_t *conf);
int wifi_ctrl_wpas_aic_hostap_thread_stop(void);
int wifi_ctrl_wpas_aic_p2p_thread_start(void);
int wifi_ctrl_wpas_aic_p2p_thread_stop(void);

// TXW Wifi interface
int wifi_ctrl_drv_sta_start(void);
int wifi_ctrl_drv_do_ap_connect(const hccast_wifi_ap_info_t *ap_info);
int wifi_ctrl_drv_do_ap_disconnect(void);
int wifi_ctrl_drv_get_status(const char *ifname, hccast_wifi_mode_e mode, hccast_wifi_status_result_t *result);
int wifi_ctrl_drv_get_connect_status(void);
int wifi_ctrl_drv_get_signal_poll(hccast_wifi_signal_poll_result_t *result);
int wifi_ctrl_drv_do_scan(void);
int wifi_ctrl_drv_get_scan_status(void);
int wifi_ctrl_drv_get_aplist(hccast_wifi_scan_result_t *scan_res);
int wifi_ctrl_drv_hostap_start(hccast_wifi_hostap_conf_t *conf);
int wifi_ctrl_drv_hostap_get_status(hccast_wifi_hostap_status_result_t *result);
int wifi_ctrl_drv_hostap_get_sta_num(void);

#endif