#include <stdint.h>
#include <stdio.h>
#include <unistd.h>
#include <string.h>
#include <stdlib.h>
#include <errno.h>
#include <stdbool.h>
#include <pthread.h>
#include <assert.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <sys/time.h>
#include <wpa_ctrl.h>

#ifdef __linux__
#include <sys/prctl.h>
#endif

#include "sys/unistd.h"
#include "hccast_log.h"
#include "hccast_dhcpd.h"
#include "hccast_p2p_ctrl.h"
#include "hccast_wifi_ctrl.h"
#include "hccast_wifi_mgr.h"
#include "hccast_net.h"

typedef enum _hccast_wifi_p2p_op_mode_e_
{
    HCCAST_P2P_OP_NONE = 0,
    HCCAST_P2P_OP_WEXT,
    HCCAST_P2P_OP_NL,
} hccast_wifi_p2p_op_mode_e;

static struct wpa_ctrl *g_p2p_ifrecv = NULL;
static pthread_t g_p2p_tid = 0;
static pthread_mutex_t g_p2p_mutex = PTHREAD_MUTEX_INITIALIZER;
static bool g_p2p_thread_running = false;
static bool g_p2p_device_is_go = false;
static bool g_p2p_enable = false;
struct in_addr g_ip_addr;
static int64_t timestamp_listen = 0;
static bool g_p2p_connect = false;
static hccast_wifi_p2p_op_mode_e g_p2p_op_mode = HCCAST_P2P_OP_NONE;
static char g_peer_device_name[128] = {0};
static char g_peer_mac[32] = {0};

/* ***************************************** */

int p2p_ctrl_set_p2p_op_mode(int type)
{
    switch (type)
    {
#ifdef HC_RTOS
        case HCCAST_NET_WIFI_8800D:
        case HCCAST_NET_WIFI_ECR6600U:
        case HCCAST_NET_WIFI_ATBM6132C:
        case HCCAST_NET_WIFI_NXP8987:
            g_p2p_op_mode = HCCAST_P2P_OP_NL;
            break;
        case HCCAST_NET_WIFI_8733BU:
        case HCCAST_NET_WIFI_8733BS:
        case HCCAST_NET_WIFI_8188FTV:
        case HCCAST_NET_WIFI_8811FTV:
        case HCCAST_NET_WIFI_8822CU:
            g_p2p_op_mode = HCCAST_P2P_OP_WEXT;
            break;
        case HCCAST_NET_WIFI_NONE:
            g_p2p_op_mode = HCCAST_P2P_OP_NONE;
            break;
        default:
            g_p2p_op_mode = HCCAST_P2P_OP_WEXT;
            break;
#else
        case HCCAST_NET_WIFI_8800D:
        case HCCAST_NET_WIFI_8733BU:
        case HCCAST_NET_WIFI_8811FTV:
        case HCCAST_NET_WIFI_8188FTV:
        case HCCAST_NET_WIFI_ECR6600U:
        case HCCAST_NET_WIFI_8822CU:
            g_p2p_op_mode = HCCAST_P2P_OP_NL;
            break;
        case HCCAST_NET_WIFI_NONE:
            g_p2p_op_mode = HCCAST_P2P_OP_NONE;
            break;
        default:
            g_p2p_op_mode = HCCAST_P2P_OP_NL;
            break;
#endif
    }

    return g_p2p_op_mode;
}

int p2p_ctrl_send_cmd(char *cmd)
{
    return wifi_ctrl_p2p_send_cmd(cmd);
}

void p2p_ctrl_device_init()
{
    if (g_p2p_op_mode == HCCAST_P2P_OP_WEXT)
    {
        p2p_ctrl_wext_device_init();
    }
    else if (g_p2p_op_mode == HCCAST_P2P_OP_NL)
    {
        p2p_ctrl_nl_device_init();
    }

    return;
}

void p2p_ctrl_set_peer_device_name(const char *name)
{
    if (name)
    {
        snprintf(g_peer_device_name, sizeof(g_peer_device_name), "%s", name);
    }
}

const char *p2p_ctrl_get_peer_device_name(void)
{
    return g_peer_device_name;
}

void p2p_ctrl_set_peer_mac(const char *mac)
{
    if (mac && mac[0])
    {
        snprintf(g_peer_mac, sizeof(g_peer_mac), "%s", mac);
        hccast_log(LL_NOTICE, "p2p peer mac: %s\n", g_peer_mac);
    }
}

const char *p2p_ctrl_get_peer_mac(void)
{
    if (g_peer_mac[0] == '\0')
    {
        char mac[32] = {0};

        p2p_ctrl_get_peer_ifa(NULL, 0, NULL, 0, mac, sizeof(mac) - 1);
        if (mac[0])
            p2p_ctrl_set_peer_mac(mac);
    }
    return g_peer_mac;
}

void p2p_ctrl_clear_peer_info(void)
{
    g_peer_device_name[0] = '\0';
    g_peer_mac[0] = '\0';
}

static int p2p_ctrl_is_persistent_current_network(char *ssid)
{
    bool ret = false;

    hccast_wifi_list_net_result_t *res = NULL;
    res = (hccast_wifi_list_net_result_t *)calloc(1, sizeof(hccast_wifi_list_net_result_t));
    if (res == NULL)
    {
        hccast_log(LL_ERROR, "%s %d calloc fail\n", __func__, __LINE__);
        return ret;
    }

    char ifname[32] = {0};
    wifi_ctrl_get_p2p_ifname(ifname, sizeof(ifname));

    wifi_ctrl_get_list_net(ifname, res);
    for (int i = 0; i < res->net_num; i++)
    {
        if (strstr(res->netinfo[i].ssid, ssid))
        {
            if (strstr(res->netinfo[i].flags, "[P2P-PERSISTENT]"))
            {
                ret = true;
                break;
            }
        }
    }

    free(res);
    return ret;
}

static int p2p_ctrl_get_current_bssid(char *bssid, unsigned int len)
{
    char found = 0;
    int ret = HCCAST_WIFI_ERR_NO_ERROR;

    if (!bssid || len == 0)
    {
        return HCCAST_WIFI_ERR_CMD_PARAMS_ERROR;
    }

    hccast_wifi_status_result_t *res = NULL;
    res = (hccast_wifi_status_result_t *)calloc(1, sizeof(hccast_wifi_status_result_t));
    if (res == NULL)
    {
        hccast_log(LL_ERROR, "%s %d calloc fail\n", __func__, __LINE__);
        return HCCAST_WIFI_ERR_MEM;
    }

    char ifname[32] = {0};
    wifi_ctrl_get_p2p_ifname(ifname, sizeof(ifname));

    ret = wifi_ctrl_get_status(ifname, HCCAST_WIFI_MODE_STA, res);
    if (ret < 0)
    {
        hccast_log(LL_ERROR, "wifi_ctrl_get_status failed!\n");
        free(res);
        return ret;
    }

    strncpy(bssid, res->bssid, strlen(res->bssid) > len ? len : strlen(res->bssid));

    free(res);
    return ret;
}

static int p2p_ctrl_get_current_ssid(char *ssid, unsigned int len)
{
    char found = 0;
    int ret = HCCAST_WIFI_ERR_NO_ERROR;
    unsigned int real_len = 0;

    if (!ssid || len == 0)
    {
        return HCCAST_WIFI_ERR_CMD_PARAMS_ERROR;
    }

    hccast_wifi_status_result_t *res = NULL;
    res = (hccast_wifi_status_result_t *)calloc(1, sizeof(hccast_wifi_status_result_t));
    if (res == NULL)
    {
        hccast_log(LL_ERROR, "%s %d calloc fail\n", __func__, __LINE__);
        return HCCAST_WIFI_ERR_MEM;
    }

    char ifname[32] = {0};
    wifi_ctrl_get_p2p_ifname(ifname, sizeof(ifname));

    ret = wifi_ctrl_get_status(ifname, HCCAST_WIFI_MODE_STA, res);
    if (ret < 0)
    {
        hccast_log(LL_ERROR, "wifi_ctrl_get_status failed!\n");
        free(res);
        return ret;
    }

    real_len = strlen(res->ssid) > (len - 1) ? (len - 1) : strlen(res->ssid);
    strncpy(ssid, res->ssid, real_len);
    ssid[real_len + 1] = '\0';

    free(res);
    return ret;
}

static int p2p_ctrl_get_current_network_id_bssid(char *ssid, char *bssid)
{
    int id = -1;
    int i  = 0;
    hccast_wifi_list_net_result_t *res = NULL;
    res = (hccast_wifi_list_net_result_t *)calloc(1, sizeof(hccast_wifi_list_net_result_t));
    if (res == NULL)
    {
        hccast_log(LL_ERROR, "%s %d calloc fail\n", __func__, __LINE__);
        return id;
    }

    char ifname[32] = {0};
    wifi_ctrl_get_p2p_ifname(ifname, sizeof(ifname));

    wifi_ctrl_get_list_net(ifname, res);
    for (i = 0; i < res->net_num; i++)
    {
        if (strstr(res->netinfo[i].flags, "[CURRENT]"))
        {
            continue;
        }
        if (strstr(res->netinfo[i].ssid, ssid))
        {
            id = strtol(res->netinfo[i].net_id, NULL, 10);
            break;
        }
    }

    if (i < res->net_num)
    {
        memcpy(bssid, res->netinfo[i].bssid, WIFI_MAX_SSID_LEN);
        free(res);
        return id;
    }

    for (i = 0; i < res->net_num; i++)
    {
        if (strstr(res->netinfo[i].flags, "[CURRENT]"))
        {
            id = strtol(res->netinfo[i].net_id, NULL, 10);
            break;
        }
    }

    memcpy(bssid, res->netinfo[i].bssid, WIFI_MAX_SSID_LEN);
    free(res);
    return id;
}

int p2p_ctrl_p2p_store_network(p2p_network_list_st *list)
{
    int ret = HCCAST_WIFI_ERR_NO_ERROR;
    char ssid[WIFI_MAX_SSID_LEN] = {0};

    if (!list)
    {
        hccast_log(LL_ERROR, "%s %d param error!\n", __func__, __LINE__);
        return HCCAST_WIFI_ERR_CMD_PARAMS_ERROR;
    }

    p2p_ctrl_get_current_ssid(ssid, sizeof(ssid));
    bool isPersistent = p2p_ctrl_is_persistent_current_network(ssid);
    if (isPersistent)
    {
        char bssid[WIFI_MAX_SSID_LEN] = {0};
        char mac[WIFI_MAX_SSID_LEN] = {0};
        char psk[WIFI_MAX_SSID_LEN] = {0};
        char pairwise[WIFI_MAX_PWD_LEN] = {0};

        p2p_ctrl_get_peer_ifa(NULL, 0, NULL, 0, mac, sizeof(mac) - 1);
        p2p_ctrl_get_current_bssid(bssid, sizeof(bssid));

        int id = p2p_ctrl_get_current_network_id_bssid(ssid, bssid);
        if (id >= 0)
        {
            wifi_ctrl_p2p_get_network_psk(id, psk, sizeof(psk));
            wifi_ctrl_p2p_get_network_pairwise(id, pairwise, sizeof(pairwise));
        }
        else
        {
            hccast_log(LL_ERROR, "[%s %d]: get network id failed!\n", __func__, __LINE__);
            return HCCAST_WIFI_ERR_CMD_RUN_FAILED;
        }

        bool found = false;
        int fill_id = -1;
        unsigned long last_time = time(NULL);

        for (int i = P2P_MAX_NETWORK_LIST - 1; i >= 0; i--)
        {
            if (!memcmp(list->network[i].bssid, bssid, sizeof(list->network[i].bssid)) ||
                !memcmp(list->network[i].ssid, ssid, sizeof(list->network[i].ssid)))
            {
                fill_id = i;
                list->network[i].last_time = time(NULL);
                break;
            }

            if (list->network[i].last_time <= last_time)
            {
                fill_id = i;
                last_time = list->network[i].last_time;
            }
        }

        if (fill_id >= 0)
        {
            memcpy(list->network[fill_id].bssid, bssid, sizeof(list->network[fill_id].bssid));
            memcpy(list->network[fill_id].ssid, ssid, sizeof(list->network[fill_id].ssid));
            memcpy(list->network[fill_id].psk, psk, sizeof(list->network[fill_id].psk));
            memcpy(list->network[fill_id].pairwise, pairwise, sizeof(list->network[fill_id].pairwise));
            memcpy(list->network[fill_id].mac, mac, sizeof(list->network[fill_id].mac));
            list->network[fill_id].last_time = time(NULL);
        }
    }

    return ret;
}

/**
 * It initializes the P2P wpas attr interface
 */
void p2p_ctrl_wpas_attr_init()
{
    if (g_p2p_op_mode == HCCAST_P2P_OP_WEXT)
    {
        p2p_ctrl_wext_wpas_attr_init();
    }
    else if (g_p2p_op_mode == HCCAST_P2P_OP_NL)
    {
        p2p_ctrl_nl_wpas_attr_init();
    }

    return;
}

void p2p_ctrl_device_enable()
{
    if (g_p2p_op_mode == HCCAST_P2P_OP_WEXT)
    {
        p2p_ctrl_wext_device_enable();
    }
    else if (g_p2p_op_mode == HCCAST_P2P_OP_NL)
    {
        p2p_ctrl_nl_device_enable();
    }

    return;
}

void p2p_ctrl_device_disable()
{
    if (g_p2p_op_mode == HCCAST_P2P_OP_WEXT)
    {
        p2p_ctrl_wext_device_disable();
    }
    else if (g_p2p_op_mode == HCCAST_P2P_OP_NL)
    {
        p2p_ctrl_nl_device_disable();
    }

    return;
}

#ifdef HC_RTOS // hcrtos

int p2p_ctrl_iwlist_scan_cmd(char *inf)
{
    int ret = -1;

    if (g_p2p_op_mode == HCCAST_P2P_OP_WEXT)
    {
        ret = p2p_ctrl_wext_iwlist_scan_cmd(inf);
    }
    else if (g_p2p_op_mode == HCCAST_P2P_OP_NL)
    {
        ret = p2p_ctrl_nl_iwlist_scan_cmd(inf);
    }

    return ret;
}

int p2p_ctrl_device_power_on(void)
{
    int ret = -1;

    if (g_p2p_op_mode == HCCAST_P2P_OP_WEXT)
    {
        ret = p2p_ctrl_wext_device_power_on();
    }
    else if (g_p2p_op_mode == HCCAST_P2P_OP_NL)
    {
        ret = p2p_ctrl_nl_device_power_on();
    }

    return ret;
}

int p2p_ctrl_device_power_off(void)
{
    int ret = -1;

    if (g_p2p_op_mode == HCCAST_P2P_OP_WEXT)
    {
        ret = p2p_ctrl_wext_device_power_off();
    }
    else if (g_p2p_op_mode == HCCAST_P2P_OP_NL)
    {
        ret = p2p_ctrl_nl_device_power_off();
    }

    return ret;
}

#endif

void p2p_ctrl_device_abort_scan(void)
{
    if (g_p2p_op_mode == HCCAST_P2P_OP_WEXT)
    {
#ifdef HC_RTOS
        if (hccast_wifi_mgr_get_station_status())
#endif
            p2p_ctrl_nl_device_abort_scan();
        p2p_ctrl_wext_device_abort_scan();
    }
    else if (g_p2p_op_mode == HCCAST_P2P_OP_NL)
    {
#ifdef HC_RTOS
        if (hccast_wifi_mgr_get_station_status())
#endif
            p2p_ctrl_nl_device_abort_scan();
    }

    return;
}

bool p2p_ctrl_get_enable(void)
{
    bool ret = 0;

    if (g_p2p_op_mode == HCCAST_P2P_OP_WEXT)
    {
        ret = p2p_ctrl_wext_get_enable();
    }
    else if (g_p2p_op_mode == HCCAST_P2P_OP_NL)
    {
        ret = p2p_ctrl_nl_get_enable();
    }

    return ret;
}

/**
 * It sets the global variable g_p2p_enable to the value of the parameter enable
 *
 * @param enable true to enable, false to disable
 *
 * @return The value of g_p2p_enable
 */
bool p2p_ctrl_set_enable(bool enable)
{
    bool ret = 0;

    if (g_p2p_op_mode == HCCAST_P2P_OP_WEXT)
    {
        ret = p2p_ctrl_wext_set_enable(enable);
    }
    else if (g_p2p_op_mode == HCCAST_P2P_OP_NL)
    {
        ret = p2p_ctrl_nl_set_enable(enable);
    }

    return ret;
}

int p2p_ctrl_device_is_go()
{
    int ret = -1;

    if (g_p2p_op_mode == HCCAST_P2P_OP_WEXT)
    {
        ret = p2p_ctrl_wext_device_is_go();
    }
    else if (g_p2p_op_mode == HCCAST_P2P_OP_NL)
    {
        ret = p2p_ctrl_nl_device_is_go();
    }

    return ret;
}

int p2p_ctrl_get_device_rtsp_port()
{
    return MIRA_RTSP_PORT;
}

int p2p_ctrl_set_channel_fuse(unsigned int bitmap)
{
    int ret = -1;

    if (g_p2p_op_mode == HCCAST_P2P_OP_WEXT)
    {
        ret = p2p_ctrl_wext_set_channel_fuse(bitmap);
    }
    else if (g_p2p_op_mode == HCCAST_P2P_OP_NL)
    {
        ret = p2p_ctrl_nl_set_channel_fuse(bitmap);
    }

    return ret;
}

int p2p_ctrl_add_bonjour_service(char *data)
{
    int ret = -1;

    if (g_p2p_op_mode == HCCAST_P2P_OP_WEXT)
    {
        ret = p2p_ctrl_wext_add_bonjour_service(data);
    }
    else if (g_p2p_op_mode == HCCAST_P2P_OP_NL)
    {
        ret = p2p_ctrl_nl_add_bonjour_service(data);
    }

    return ret;
}

int p2p_ctrl_del_bonjour_service(char *data)
{
    int ret = -1;

    if (g_p2p_op_mode == HCCAST_P2P_OP_WEXT)
    {
        ret = p2p_ctrl_wext_del_bonjour_service(data);
    }
    else if (g_p2p_op_mode == HCCAST_P2P_OP_NL)
    {
        ret = p2p_ctrl_nl_del_bonjour_service(data);
    }

    return ret;
}

/**
 * It creates a thread that runs the p2p_ctrl_thread function
 *
 * @param params: p2p device params
 *
 * @return 0: success, <0: failed.
 */
int p2p_ctrl_init(p2p_param_st *params)
{
    int ret = -1;

    if (g_p2p_op_mode == HCCAST_P2P_OP_WEXT)
    {
        ret = p2p_ctrl_wext_init(params);
    }
    else if (g_p2p_op_mode == HCCAST_P2P_OP_NL)
    {
        ret = p2p_ctrl_nl_init(params);
    }

    return ret;
}

/**
 *  This function is used to stop the p2p thread
 */
int p2p_ctrl_uninit(void)
{
    int ret = -1;

    if (g_p2p_op_mode == HCCAST_P2P_OP_WEXT)
    {
        ret = p2p_ctrl_wext_uninit();
    }
    else if (g_p2p_op_mode == HCCAST_P2P_OP_NL)
    {
        ret = p2p_ctrl_nl_uninit();
    }

    return ret;
}