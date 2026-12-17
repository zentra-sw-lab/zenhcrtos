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
static p2p_param_st g_mira_param;
static int64_t timestamp_listen = 0;
static bool g_p2p_connect = false;
static hccast_wifi_p2p_op_mode_e g_p2p_op_mode = HCCAST_P2P_OP_NONE;
static char g_peer_device_name[128] = {0};
static char g_peer_mac[32] = {0};
static char g_peer_dev_addr[32] = {0};
static int g_p2p_connect_method = HCCAST_P2P_CONNECT_PBC;
static char g_p2p_pin[HCCAST_P2P_PIN_MAX_LEN] = {0};

/* ***************************************** */

/*
 * Pin format validation: the pin's integrity -- including the WPS checksum
 * digit of an 8-digit pin -- is OWNED BY THE UPPER LAYER. The middleware
 * stores exactly what it is given: no normalization, no checksum fix-ups,
 * no default fill-in. Accepted input: 4 digits (product default format;
 * some peers reject them) or 8 digits (checksum supplied by the caller).
 * Returns the pin length, or -1 on invalid input.
 */
static int p2p_pin_validate(const char *in, char *out, unsigned int outlen)
{
    unsigned int n = 0;

    if (!in)
        return -1;

    while (in[n])
    {
        if (in[n] < '0' || in[n] > '9')
            return -1;
        n++;
    }

    if (n != 4 && n != 8)
        return -1;

    snprintf(out, outlen, "%s", in);
    return (int)n;
}

static void p2p_ctrl_method_store(int method)
{
    if (method != HCCAST_P2P_CONNECT_PBC && method != HCCAST_P2P_CONNECT_PIN_DISPLAY)
    {
        hccast_log(LL_ERROR, "p2p connect method %d invalid, fall back to pbc\n", method);
        method = HCCAST_P2P_CONNECT_PBC;
    }

    /* pin read under the pin lock, aligned with the hccast2 write */
    pthread_mutex_lock(&g_p2p_mutex);
    g_p2p_connect_method = method;
    if (method == HCCAST_P2P_CONNECT_PIN_DISPLAY && !g_p2p_pin[0])
        hccast_log(LL_WARNING, "p2p pin method without a pin set: pairing "
                   "will be refused until the upper layer calls set_pin\n");

    hccast_log(LL_NOTICE, "p2p connect method: %s, pin: %s\n",
               method == HCCAST_P2P_CONNECT_PIN_DISPLAY ? "pin" : "pbc",
               g_p2p_pin[0] ? g_p2p_pin : "<none>");
    pthread_mutex_unlock(&g_p2p_mutex);
}

int p2p_ctrl_set_connect_method(int method)
{
    if (method != HCCAST_P2P_CONNECT_PBC && method != HCCAST_P2P_CONNECT_PIN_DISPLAY)
    {
        hccast_log(LL_ERROR, "%s: unsupported method %d\n", __func__, method);
        return HCCAST_WIFI_ERR_CMD_PARAMS_ERROR;
    }

    if (method == g_p2p_connect_method)
        return HCCAST_WIFI_ERR_NO_ERROR;

    p2p_ctrl_method_store(method);

    /* Re-apply on the fly so the new method takes effect immediately
     * (same disable/enable cycle the state thread runs on disconnect). */
    if (p2p_ctrl_get_enable())
    {
        hccast_log(LL_NOTICE, "%s: method changed while enabled, re-arm p2p\n", __func__);
        p2p_ctrl_set_enable(false);
        p2p_ctrl_set_enable(true);
    }

    return HCCAST_WIFI_ERR_NO_ERROR;
}

int p2p_ctrl_get_connect_method(void)
{
    return g_p2p_connect_method;
}

/* Group-list persistence dispatch for the upper layer: forward to the
 * active backend's accessor (only one backend runs per boot). */
int p2p_ctrl_get_network_list(p2p_network_list_st *out)
{
    if (!out)
        return HCCAST_WIFI_ERR_CMD_PARAMS_ERROR;

    if (g_p2p_op_mode == HCCAST_P2P_OP_WEXT)
        p2p_ctrl_wext_get_network_list(out);
    else if (g_p2p_op_mode == HCCAST_P2P_OP_NL)
        p2p_ctrl_nl_get_network_list(out);
    else
        return HCCAST_WIFI_ERR_CMD_RUN_FAILED;

    return HCCAST_WIFI_ERR_NO_ERROR;
}

int p2p_ctrl_restore_network_list(const p2p_network_list_st *in)
{
    if (!in)
        return HCCAST_WIFI_ERR_CMD_PARAMS_ERROR;

    if (g_p2p_op_mode == HCCAST_P2P_OP_WEXT)
        p2p_ctrl_wext_restore_network_list(in);
    else if (g_p2p_op_mode == HCCAST_P2P_OP_NL)
        p2p_ctrl_nl_restore_network_list(in);
    else
        return HCCAST_WIFI_ERR_CMD_RUN_FAILED;

    return HCCAST_WIFI_ERR_NO_ERROR;
}

int p2p_ctrl_set_pin(const char *pin)
{
    char norm[HCCAST_P2P_PIN_MAX_LEN];

    if (p2p_pin_validate(pin, norm, sizeof(norm)) < 0)
    {
        hccast_log(LL_ERROR, "%s: invalid pin '%s' (4 or 8 digits; checksum "
                   "digit is the caller's responsibility)\n",
                   __func__, pin ? pin : "");
        return HCCAST_WIFI_ERR_CMD_PARAMS_ERROR;
    }

    pthread_mutex_lock(&g_p2p_mutex);
    snprintf(g_p2p_pin, sizeof(g_p2p_pin), "%s", norm);
    pthread_mutex_unlock(&g_p2p_mutex);
    hccast_log(LL_NOTICE, "p2p pin set to %s\n", norm);

    return HCCAST_WIFI_ERR_NO_ERROR;
}

/* Copy the effective pin into the caller buffer under the pin lock: the
 * backend threads build P2P_CONNECT / WPS_PIN strings from it while upper
 * threads set/rotate the pin, so a bare pointer read can tear. */
void p2p_ctrl_get_pin_buf(char *out, unsigned int outlen)
{
    if (!out || outlen == 0)
        return;

    pthread_mutex_lock(&g_p2p_mutex);
    snprintf(out, outlen, "%s", g_p2p_pin);
    pthread_mutex_unlock(&g_p2p_mutex);
}

static int p2p_ctrl_ssid_is_direct(const char *ssid)
{
    const char *pfx = "direct-";
    int i;

    if (!ssid || !ssid[0])
        return 0;

    for (i = 0; pfx[i]; i++)
    {
        unsigned char c = (unsigned char)ssid[i];

        if (c >= 'A' && c <= 'Z')
            c = (unsigned char)(c - 'A' + 'a');
        if (c != (unsigned char)pfx[i])
            return 0;
    }
    return 1;
}
void p2p_ctrl_set_peer_device_name(const char *name)
{
    if (name)
    {
        snprintf(g_peer_device_name, sizeof(g_peer_device_name), "%s", name);
    }
}

static int p2p_ctrl_try_status_ssid(const char *ifname)
{
    hccast_wifi_status_result_t res;

    if (!ifname || !ifname[0])
        return -1;

    memset(&res, 0, sizeof(res));
    if (wifi_ctrl_get_status(ifname, HCCAST_WIFI_MODE_STA, &res) < 0)
        return -1;

    if (!p2p_ctrl_ssid_is_direct(res.ssid))
        return -1;

    p2p_ctrl_set_peer_device_name(res.ssid);
    hccast_log(LL_NOTICE, "p2p peer name from status ssid (%s): %s\n",
               ifname, g_peer_device_name);
    return 0;
}
void p2p_ctrl_parse_ssid_from_event(const char *event)
{
    const char *p;
    char ssid[WIFI_MAX_SSID_LEN];
    int i = 0;

    if (!event || g_peer_device_name[0])
        return;

    p = strstr(event, "ssid=");
    if (!p)
        return;
    p += 5;

    if (*p == '"' || *p == '\'')
    {
        char q = *p++;

        while (*p && *p != q && i < (int)sizeof(ssid) - 1)
            ssid[i++] = *p++;
    }
    else
    {
        while (*p && *p != ' ' && i < (int)sizeof(ssid) - 1)
            ssid[i++] = *p++;
    }
    ssid[i] = '\0';

    if (!p2p_ctrl_ssid_is_direct(ssid))
        return;

    p2p_ctrl_set_peer_device_name(ssid);
    hccast_log(LL_NOTICE, "p2p peer name from group ssid: %s\n", g_peer_device_name);
}
void p2p_ctrl_try_fill_peer_name_from_ssid(void)
{
    char ifname[32] = {0};

    if (g_peer_device_name[0])
        return;

    wifi_ctrl_get_p2p_ifname(ifname, sizeof(ifname));
    if (p2p_ctrl_try_status_ssid(ifname) == 0)
        return;

    memset(ifname, 0, sizeof(ifname));
    wifi_ctrl_get_sta_ifname(ifname, sizeof(ifname));
    p2p_ctrl_try_status_ssid(ifname);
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

void p2p_ctrl_set_peer_dev_addr(const char *mac)
{
    if (!mac || !mac[0])
        return;

    if (g_peer_dev_addr[0] && !strncasecmp(g_peer_dev_addr, mac, 17))
        return;

    snprintf(g_peer_dev_addr, sizeof(g_peer_dev_addr), "%s", mac);
    hccast_log(LL_NOTICE, "p2p peer device addr: %s\n", g_peer_dev_addr);
}

const char *p2p_ctrl_get_peer_dev_addr(void)
{
    return g_peer_dev_addr;
}

void p2p_ctrl_clear_peer_info(void)
{
    g_peer_device_name[0] = '\0';
    g_peer_mac[0] = '\0';
    g_peer_dev_addr[0] = '\0';
}

int p2p_ctrl_set_p2p_op_mode(int type)
{
    switch (type)
    {
#ifdef HC_RTOS
        case HCCAST_NET_WIFI_ECR6600U:
        case HCCAST_NET_WIFI_ATBM6132C:
        case HCCAST_NET_WIFI_NXP8987:
        case HCCAST_NET_WIFI_8800D:
        case HCCAST_NET_WIFI_8800DC:
		case HCCAST_NET_WIFI_SWT6621S:
            g_p2p_op_mode = HCCAST_P2P_OP_NL;
            break;
        case HCCAST_NET_WIFI_8733BU:
        case HCCAST_NET_WIFI_8733BS:
        case HCCAST_NET_WIFI_8822CS:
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
        case HCCAST_NET_WIFI_8800DC:
        case HCCAST_NET_WIFI_8733BU:
        case HCCAST_NET_WIFI_8733BS:
        case HCCAST_NET_WIFI_8822CS:
        case HCCAST_NET_WIFI_8811FTV:
        case HCCAST_NET_WIFI_8188FTV:
        case HCCAST_NET_WIFI_ECR6600U:
        case HCCAST_NET_WIFI_SWT6621S:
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

int p2p_ctrl_get_connect_stat(void)
{
    int ret = -1;

    if (g_p2p_op_mode == HCCAST_P2P_OP_WEXT)
    {
        ret = p2p_ctrl_wext_get_connect_stat();
    }
    else if (g_p2p_op_mode == HCCAST_P2P_OP_NL)
    {
        ret = p2p_ctrl_nl_get_connect_stat();
    }

    return ret;
}

int p2p_ctrl_set_connect_stat(bool stat)
{
    int ret = -1;

    if (g_p2p_op_mode == HCCAST_P2P_OP_WEXT)
    {
        ret = p2p_ctrl_wext_set_connect_stat(stat);
    }
    else if (g_p2p_op_mode == HCCAST_P2P_OP_NL)
    {
        ret = p2p_ctrl_nl_set_connect_stat(stat);
    }

    if (!stat)
        p2p_ctrl_clear_peer_info();

    return ret;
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
        char psk[WIFI_MAX_SSID_LEN + 1] = {0};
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

unsigned int p2p_ctrl_get_device_ip()
{
    unsigned int ret = 0;

    if (g_p2p_op_mode == HCCAST_P2P_OP_WEXT)
    {
        ret = p2p_ctrl_wext_get_device_ip();
    }
    else if (g_p2p_op_mode == HCCAST_P2P_OP_NL)
    {
        ret = p2p_ctrl_nl_get_device_ip();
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

    if (!params)
    {
        return HCCAST_WIFI_ERR_CMD_PARAMS_ERROR;
    }

    /* The pairing method is owned by p2p_ctrl_set_connect_method() only;
     * the init param carries no method field by design. */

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
