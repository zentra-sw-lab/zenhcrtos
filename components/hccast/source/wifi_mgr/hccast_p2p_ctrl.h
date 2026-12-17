#ifndef _P2P_CTRL_H_
#define _P2P_CTRL_H_

#include <stdbool.h>
#include "hccast_wifi_mgr.h"

#define MIRA_RTSP_PORT (7236)

#define HCCAST_P2P_PIN_MAX_LEN     9    /* 8 digits + NUL: pins never exceed this */

typedef int (*p2p_ctrl_state_callback)(int state);
typedef int (*p2p_ctrl_set_res_callback)(int state);

typedef struct _p2p_in_param_st
{
    char wifi_ifname[64];                            // wifi interface name
    char p2p_ifname[64];                             // p2p interface name
    char device_name[64];                            // p2p device name
    int  listen_channel;                             // p2p listen channel
    int  oper_channel;                               // p2p oper channel
    p2p_ctrl_state_callback state_update_func;       // p2p stat update func
    p2p_ctrl_set_res_callback res_set_func;          // p2p set resolution
    bool disable_wfd;                              // advertise plain Wi-Fi Direct
} p2p_param_st;

typedef struct _p2p_peer_result_st_
{
    char device_name[64];
    char wfd_subelems[64];
    int config_methods;
    int dev_capab;
    int group_capab;
    int listen_freq;
} p2p_peer_result_st;

/*Copied from wifi.h; ensure both files are synchronized when changes are made.*/
typedef enum _E_P2P_STATE {
    P2P_STATE_NONE = 0,                     // P2P disable
    P2P_STATE_IDLE = 1,                     // P2P had enabled and do nothing
    P2P_STATE_LISTEN = 2,                   // In pure listen state
    P2P_STATE_SCAN = 3,                     // In scan phase
    P2P_STATE_FIND_PHASE_LISTEN = 4,        // In the listen state of find phase
    P2P_STATE_FIND_PHASE_SEARCH = 5,        // In the search state of find phase
    P2P_STATE_TX_PROVISION_DIS_REQ = 6,     // In P2P provisioning discovery
    P2P_STATE_RX_PROVISION_DIS_RSP = 7,
    P2P_STATE_RX_PROVISION_DIS_REQ = 8,
    P2P_STATE_GONEGO_ING = 9,               // Doing the group owner negoitation handshake
    P2P_STATE_GONEGO_OK = 10,               // finish the group negoitation handshake with success
    P2P_STATE_GONEGO_FAIL = 11,             // finish the group negoitation handshake with failure
    P2P_STATE_RECV_INVITE_REQ_MATCH = 12,   // receiving the P2P Inviation request and match with the profile.
    P2P_STATE_PROVISIONING_ING = 13,        // Doing the P2P WPS
    P2P_STATE_PROVISIONING_DONE = 14,       // Finish the P2P WPS
    P2P_STATE_TX_INVITE_REQ = 15,           // Transmit the P2P Invitation request
    P2P_STATE_RX_INVITE_RESP_OK = 16,       // Receiving the P2P Invitation response
    P2P_STATE_RECV_INVITE_REQ_DISMATCH = 17, //receiving the P2P Inviation request and dismatch with the profile.
    P2P_STATE_RECV_INVITE_REQ_GO = 18,      // receiving the P2P Inviation request and this wifi is GO.
    P2P_STATE_RECV_INVITE_REQ_JOIN = 19,    // receiving the P2P Inviation request to join an existing P2P Group.
    P2P_STATE_RX_INVITE_RESP_FAIL = 20,     // recveing the P2P Inviation response with failure
    P2P_STATE_RX_INFOR_NOREADY = 21,        // receiving p2p negoitation response with information is not available
    P2P_STATE_TX_INFOR_NOREADY = 22,        // sending p2p negoitation response with information is not available
    P2P_STATE_RECV_INVITE_CONNECT_FAIL = 23,
} E_P2P_STATE;

int p2p_ctrl_init(p2p_param_st *params);
int p2p_ctrl_uninit(void);

/* WPS pairing method / pin, shared state kept in the p2p_ctrl dispatcher so
 * every backend reads the same source of truth. Values: 0 = PBC (default),
 * HCCAST_P2P_CONNECT_PIN_DISPLAY for PIN pairing (see hccast_wifi_mgr.h). */
int p2p_ctrl_set_connect_method(int method);
int p2p_ctrl_get_connect_method(void);
int p2p_ctrl_set_pin(const char *pin);        /* 4 or 8 digits, stored verbatim */
void p2p_ctrl_get_pin_buf(char *out, unsigned int outlen); /* locked copy; internal use only */

void p2p_ctrl_device_init(void);
int p2p_ctrl_device_is_go(void);
void p2p_ctrl_device_enable(void);
void p2p_ctrl_device_disable(void);

bool p2p_ctrl_get_enable(void);
bool p2p_ctrl_set_enable(bool enable);
unsigned int p2p_ctrl_get_device_ip(void);
int p2p_ctrl_get_device_rtsp_port(void);

int p2p_ctrl_get_connect_stat(void);
int p2p_ctrl_set_p2p_op_mode(int type);
int p2p_ctrl_set_connect_stat(bool stat);
int p2p_ctrl_set_channel_fuse(unsigned int bitmap);

void p2p_ctrl_device_abort_scan(void);

int p2p_ctrl_add_bonjour_service(char *data);
int p2p_ctrl_del_bonjour_service(char *data);

#ifdef HC_RTOS
/**
 * It sends a command to the driver to abort the p2p scan
 * note: unofficial cmd
 */
int p2p_ctrl_iwlist_scan_cmd(char *inf);
int p2p_ctrl_device_power_on(void);
int p2p_ctrl_device_power_off(void);

/*interface*/
int p2p_ctrl_nl_device_power_on(void);
int p2p_ctrl_nl_device_power_off(void);
int p2p_ctrl_nl_iwlist_scan_cmd(char *inf);

int p2p_ctrl_wext_device_power_on(void);
int p2p_ctrl_wext_device_power_off(void);
int p2p_ctrl_wext_iwlist_scan_cmd(char *inf);
int p2p_ctrl_wext_add_bonjour_service(char *data);
int p2p_ctrl_wext_del_bonjour_service(char *data);
#endif

/*interface*/
#define P2P_MAX_NETWORK_LIST (10)

#define BUFFER_LEN (1024)

typedef struct _p2p_network_st_
{
    char bssid[WIFI_MAX_SSID_LEN];
    char mac[WIFI_MAX_SSID_LEN];
    char ssid[WIFI_MAX_SSID_LEN];
    char psk[WIFI_MAX_SSID_LEN + 1];   /* +1: 64-hex PMK + NUL (raw PMK from GET_NETWORK) */
    char pairwise[WIFI_MAX_PWD_LEN];
    unsigned long last_time;
} p2p_network_st;

typedef struct _p2p_network_list_st_
{
    p2p_network_st network[P2P_MAX_NETWORK_LIST];
} p2p_network_list_st;

int p2p_ctrl_send_cmd(char *cmd);
int p2p_ctrl_p2p_store_network(p2p_network_list_st *list);
/* Upper-layer persistence hooks (see hccast_wifi_mgr_p2p_get/restore_group_list) */
void p2p_ctrl_nl_get_network_list(p2p_network_list_st *out);
void p2p_ctrl_nl_restore_network_list(const p2p_network_list_st *in);
void p2p_ctrl_wext_get_network_list(p2p_network_list_st *out);
void p2p_ctrl_wext_restore_network_list(const p2p_network_list_st *in);
int p2p_ctrl_get_network_list(p2p_network_list_st *out);
int p2p_ctrl_restore_network_list(const p2p_network_list_st *in);
int p2p_ctrl_get_peer_ifa(char *ssid, size_t ssid_len, char *bssid, size_t bssid_len, char *mac, size_t mac_len);
void p2p_ctrl_set_peer_device_name(const char *name);
const char *p2p_ctrl_get_peer_device_name(void);
void p2p_ctrl_set_peer_mac(const char *mac);
const char *p2p_ctrl_get_peer_mac(void);
void p2p_ctrl_set_peer_dev_addr(const char *mac);
const char *p2p_ctrl_get_peer_dev_addr(void);

int p2p_ctrl_nl_uninit(void);
int p2p_ctrl_nl_device_is_go(void);
int p2p_ctrl_nl_get_connect_stat(void);
int p2p_ctrl_nl_init(p2p_param_st *params);
int p2p_ctrl_nl_set_connect_stat(bool stat);
int p2p_ctrl_nl_set_channel_fuse(unsigned int bitmap);
int p2p_ctrl_nl_add_bonjour_service(char *data);
int p2p_ctrl_nl_del_bonjour_service(char *data);
void p2p_ctrl_nl_device_init(void);
void p2p_ctrl_nl_device_enable(void);
void p2p_ctrl_nl_wpas_attr_init(void);
void p2p_ctrl_nl_device_disable(void);
void p2p_ctrl_nl_device_abort_scan(void);
bool p2p_ctrl_nl_get_enable(void);
bool p2p_ctrl_nl_set_enable(bool enable);
unsigned int p2p_ctrl_nl_get_device_ip(void);

int p2p_ctrl_wext_uninit(void);
int p2p_ctrl_wext_device_is_go(void);
int p2p_ctrl_wext_get_connect_stat(void);
int p2p_ctrl_wext_init(p2p_param_st *params);
int p2p_ctrl_wext_set_connect_stat(bool stat);
int p2p_ctrl_wext_set_channel_fuse(unsigned int bitmap);
void p2p_ctrl_wext_device_init(void);
void p2p_ctrl_wext_device_enable(void);
void p2p_ctrl_wext_wpas_attr_init(void);
void p2p_ctrl_wext_device_disable(void);
void p2p_ctrl_wext_device_abort_scan(void);
bool p2p_ctrl_wext_get_enable(void);
bool p2p_ctrl_wext_set_enable(bool enable);
unsigned int p2p_ctrl_wext_get_device_ip(void);

#endif