#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>
#include <stdbool.h>
#include <arpa/inet.h>
#include <pthread.h>

#include "hccast_wifi_ctrl.h"
#include "hccast_p2p_ctrl.h"
#include "hccast_log.h"
#include "hccast_wifi_mgr.h"
#include "hccast_dhcpd.h"
#include "hccast_net.h"

hccast_wifi_mgr_event_callback wifi_event_callback = NULL;
static volatile int hostap_en = 0;
static volatile int station_en = 0;
static hccast_net_wifi_model_e g_wifi_model = HCCAST_NET_WIFI_NONE;
static hccast_net_wifi_model_e g_cur_wifi_model = HCCAST_NET_WIFI_NONE;
static pthread_mutex_t g_hostap_mutex = PTHREAD_MUTEX_INITIALIZER;

char HCCAST_HOSTAP_IP[32]   = {"192.168.68.1"};
char HCCAST_HOSTAP_MASK[32] = {"255.255.255.0"};
char HCCAST_HOSTAP_GW[32]   = {"192.168.68.1"};
char HCCAST_P2P_IP[32]      = {"192.168.49.1"};
char HCCAST_P2P_MASK[32]    = {"255.255.255.0"};
char HCCAST_P2P_GW[32]      = {0};

#define HCCAST_WIFI_CONNECTING_TIMEOUT  (60)
#define HCCAST_WIFI_SCAN_TIMEOUT        (15)

static char *bin_to_hex(const unsigned char *data, int len)
{
    char *hex = malloc(len * 2 + 1);
    if (!hex)
        return NULL;
    for (int i = 0; i < len; i++)
    {
        sprintf(hex + i * 2, "%02x", data[i]);
    }
    hex[len * 2] = '\0';
    return hex;
}

static int encode_domain(const char *domain, unsigned char **out, int *out_len)
{
    char *domain_copy = strdup(domain);
    if (!domain_copy)
        return -1;

    int total_len = 0;
    char *token = strtok(domain_copy, ".");
    while (token)
    {
        int label_len = strlen(token);
        if (label_len > 63)
        {
            free(domain_copy);
            return -1;
        }
        total_len += 1 + label_len;
        token = strtok(NULL, ".");
    }
    total_len += 1;
    free(domain_copy);

    *out = malloc(total_len);
    if (!*out)
        return -1;

    domain_copy = strdup(domain);
    if (!domain_copy)
    {
        free(*out);
        return -1;
    }

    unsigned char *p = *out;
    token = strtok(domain_copy, ".");
    while (token)
    {
        int label_len = strlen(token);
        *p++ = (unsigned char)label_len;
        memcpy(p, token, label_len);
        p += label_len;
        token = strtok(NULL, ".");
    }
    *p++ = 0;
    *out_len = total_len;
    free(domain_copy);
    return 0;
}

static int encode_txt(int argc, char *argv[], int start_index, unsigned char **out, int *out_len)
{
    int total_len = 0;
    for (int i = start_index; i < argc; i++)
    {
        size_t len = strlen(argv[i]);
        if (len > 255)
        {
            return -1;
        }
        total_len += 1 + len;
    }

    *out = malloc(total_len);
    if (!*out)
        return -1;

    unsigned char *p = *out;
    for (int i = start_index; i < argc; i++)
    {
        size_t len = strlen(argv[i]);
        *p++ = (unsigned char)len;
        memcpy(p, argv[i], len);
        p += len;
    }
    *out_len = total_len;
    return 0;
}

/**
 * Get the current status of scanning AP
 *
 * @param NULL
 *
 * @return >= 0: The current state of the wifi scan: 1:scanning other: other.
 * < 0: error.
 */
int hccast_wifi_mgr_get_scan_status(void)
{
    return wifi_ctrl_get_scan_status();
}

/**
 * Get the current status of connecting AP
 *
 * @param NULL
 *
 * @return >= 0: The return value is the current connection status of the device.
 * < 0: error.
 */
int hccast_wifi_mgr_get_connect_status(void)
{
    return wifi_ctrl_get_connect_status();
}

/**
 * Get the SSID of the connected AP
 *
 * @param ssid: the name of the current connected AP
 * @param len: the length of the ssid buffer
 *
 * @return >= 0: the status of the wifi connection; < 0: error.
 */
int hccast_wifi_mgr_get_connect_ssid(char *ssid, size_t len)
{
    int ret = HCCAST_WIFI_ERR_NO_ERROR;
    hccast_wifi_status_result_t res = {0};

    if (NULL == ssid)
    {
        hccast_log(LL_ERROR, "param error!\n");
        ret = HCCAST_WIFI_ERR_CMD_PARAMS_ERROR;
        return ret;
    }

#ifdef HC_RTOS

    if (hccast_wifi_mgr_get_hostap_status())
    {
        memset(ssid, 0, len);
        return ret;
    }

#endif

    char ifname[32] = {0};
    wifi_ctrl_get_sta_ifname(ifname, sizeof(ifname));

    ret = wifi_ctrl_get_status(ifname, HCCAST_WIFI_MODE_STA, &res);

    if (ret < 0)
    {
        hccast_log(LL_ERROR, "get connect ssid failed!\n");
        return ret;
    }

    if (strlen(res.ssid) > 0 && !strcmp(res.wpa_state, "COMPLETED"))
    {
        if (strlen(res.ssid) <= len)
        {
            memcpy(ssid, res.ssid, sizeof(res.ssid));
        }
        else
        {
            hccast_log(LL_WARNING, "ssid len overflow. (%ld/%ld)\n", strlen(res.ssid), len);
            memcpy(ssid, res.ssid, len);
        }

        ret = 1;
    }
    else
    {
        ret = 0;
    }

    return ret;
}

/**
 * It gets the list of networks (wpas save).
 *
 * @param res: The result of the operation.
 *
 * @return < 0: failed, 0: success
 */
int hccast_wifi_mgr_get_list_net(hccast_wifi_list_net_result_t *res)
{
    char ifname[32] = {0};
    wifi_ctrl_get_sta_ifname(ifname, sizeof(ifname));
    return wifi_ctrl_get_list_net(ifname, res);
}

/**
 * It removes a network from the list of networks.
 *
 * @param net_id the network ID of the network to be deleted.
 *
 * @return < 0: failed, 0: success
 */
int hccast_wifi_mgr_rm_list_net(char *net_id)
{
    char ifname[32] = {0};
    wifi_ctrl_get_sta_ifname(ifname, sizeof(ifname));
    return wifi_ctrl_do_remove_net_by_id(ifname, net_id);
}

int hccast_wifi_mgr_scan()
{
    int ret = HCCAST_WIFI_ERR_NO_ERROR;

    char ifname[32] = {0};
    wifi_ctrl_get_p2p_ifname(ifname, sizeof(ifname));

    hccast_net_set_if_updown(ifname, HCCAST_NET_IF_UP);

#ifdef __linux__
    wifi_ctrl_set_scan_deny("0");
#endif
    p2p_ctrl_device_abort_scan();
    usleep(1000 * 10); // abort_scan async

    wifi_ctrl_set_scan_timeout(HCCAST_WIFI_SCAN_TIMEOUT);
    wifi_ctrl_set_scan_duration(200);

    ret = wifi_ctrl_do_scan();
    if (ret < 0)
    {
        hccast_log(LL_ERROR, "scan failed!\n");
        goto EXIT;
    }

EXIT:
    wifi_ctrl_set_scan_duration(0);
    return ret;
}

int hccast_wifi_mgr_get_scan_result(hccast_wifi_scan_result_t *scan_res)
{
    return wifi_ctrl_get_aplist(scan_res);
}

/**
 * This function is called by the HCCast application to abort the current WiFi operation
 *
 * @return always HCCAST_WIFI_ERR_NO_ERROR.
 */
int hccast_wifi_mgr_op_abort()
{
    // wifi_ctrl_do_abort_scan("p2p0");
    p2p_ctrl_device_abort_scan();
#ifdef HC_RTOS
    if (hccast_wifi_mgr_get_station_status())
#endif
        wifi_ctrl_do_abort_ap_connect();
    return HCCAST_WIFI_ERR_NO_ERROR;
}

int hccast_wifi_mgr_op_abort_scan()
{
    p2p_ctrl_device_abort_scan();
    return HCCAST_WIFI_ERR_NO_ERROR;
}

/**
 * trigger connects ap.
 *
 * @param ap_info A pointer to a structure containing information about the access point (AP) to
 * connect to. This structure likely includes fields such as the SSID (network name) and authentication
 * credentials (e.g., password).
 *
 * @return an integer value.
 */
int hccast_wifi_mgr_connect(const hccast_wifi_ap_info_t *ap_info)
{
    int ret = HCCAST_WIFI_ERR_NO_ERROR;
    hccast_wifi_mgr_op_abort();

    char ifname[32] = {0};
    wifi_ctrl_get_p2p_ifname(ifname, sizeof(ifname));
    hccast_net_set_if_updown(ifname, HCCAST_NET_IF_DOWN);

    if (ap_info)
    {
        hccast_log(LL_NOTICE, "connect ssid: %s, pwd: %s, encryptMode: %d\n", ap_info->ssid, ap_info->pwd, ap_info->encryptMode);
    }

    ret = wifi_ctrl_do_ap_connect(ap_info);
    if (ret < 0)
    {
        hccast_log(LL_ERROR, "connect failed!\n");
        goto EXIT;
    }

EXIT:
    hccast_net_set_if_updown(ifname, HCCAST_NET_IF_UP);

    return ret;
}

/**
 * This function is used to disconnect AP, with cb message
 *
 * @return <0: failed; 0: success
 */
int hccast_wifi_mgr_disconnect()
{
    wifi_ctrl_do_ap_disconnect();

    char ifname[32] = {0};
    wifi_ctrl_get_sta_ifname(ifname, sizeof(ifname));

    hccast_net_ifconfig(ifname, "0.0.0.0", NULL, NULL);

    return HCCAST_WIFI_ERR_NO_ERROR;
}

/**
 * It get the frequency of the wifi model capacity.
 * @return hccast_wifi_freq_mode_e
 *
 * @note rtos dont support.
 */
hccast_wifi_freq_mode_e hccast_wifi_mgr_freq_support_mode()
{
    int ret = HCCAST_WIFI_ERR_NO_ERROR;

#ifdef __linux__
    char buf[256] = {0};
    ret = wifi_ctrl_get_capability("channels", buf, sizeof(buf));

    if (ret < 0)
    {
        hccast_log(LL_ERROR, "get freq support mode failed!\n");
    }

    if (strstr(buf, "Mode[AD] Channels:"))
    {
        return HCCAST_WIFI_FREQ_MODE_60G;
    }
    else if (strstr(buf, "Mode[A] Channels:"))
    {
        return HCCAST_WIFI_FREQ_MODE_5G;
    }
    else if (strstr(buf, "Mode[B] Channels:") || strstr(buf, "Mode[G] Channels:"))
    {
        return HCCAST_WIFI_FREQ_MODE_24G;
    }

#else

    if (hccast_wifi_mgr_get_wifi_model() > HCCAST_NET_WIFI_60G)
    {
        return HCCAST_WIFI_FREQ_MODE_60G;
    }
    else if (hccast_wifi_mgr_get_wifi_model() > HCCAST_NET_WIFI_5G)
    {
        return HCCAST_WIFI_FREQ_MODE_5G;
    }
    else if (hccast_wifi_mgr_get_wifi_model() > HCCAST_NET_WIFI_24G)
    {
        return HCCAST_WIFI_FREQ_MODE_24G;
    }

#endif
    return HCCAST_WIFI_FREQ_MODE_24G;
}

hccast_wifi_freq_mode_e hccast_wifi_mgr_get_current_freq_mode(void)
{
    int ret = HCCAST_WIFI_ERR_NO_ERROR;
    hccast_wifi_freq_mode_e mode = HCCAST_WIFI_FREQ_MODE_NONE;
    int host_en = hccast_wifi_mgr_get_hostap_status();

    if (host_en)
    {
        hccast_wifi_hostap_status_result_t hostap_result;
        memset(&hostap_result, 0, sizeof(hccast_wifi_hostap_status_result_t));

        if (wifi_ctrl_hostap_get_status(&hostap_result) == 0)
        {
            if (hostap_result.channel >= 1 && hostap_result.channel <= 14)
            {
                //params.listen_channel = hostap_result.channel;
                mode = HCCAST_WIFI_FREQ_MODE_24G;
            }
            else
            {
                //params.listen_channel = HCCAST_P2P_LISTEN_CH_DEFAULT;
                mode = HCCAST_WIFI_FREQ_MODE_5G;
            }
        }
        else
        {
            mode = HCCAST_WIFI_FREQ_MODE_24G;
        }
    }
    else
    {
        hccast_wifi_status_result_t status_res = {0};

        char ifname[32] = {0};
        wifi_ctrl_get_sta_ifname(ifname, sizeof(ifname));

        ret = wifi_ctrl_get_status(ifname, HCCAST_WIFI_MODE_STA, &status_res);

        if (ret < 0)
        {
            hccast_log(LL_ERROR, "get current freq mode failed!\n");
        }

        /* 2.4G: 2412~2484 MHZ, 5G: 4915~5825 MHZ, 6G: 5955~7115 MHZ */
        if (status_res.freq > 0 && status_res.freq <= 2484)  // 2.4G
        {
            mode = HCCAST_WIFI_FREQ_MODE_24G;
        }
        else if (status_res.freq >= 4915 && status_res.freq <= 5825) // 5G
        {
            mode = HCCAST_WIFI_FREQ_MODE_5G;
        }
        else // 6G
        {
            mode = HCCAST_WIFI_FREQ_MODE_60G;
        }
    }

    hccast_log(LL_NOTICE, "freq mode: %d\n", mode);
    return mode;
}

int hccast_wifi_mgr_get_current_freq(void)
{
    int ret = HCCAST_WIFI_ERR_NO_ERROR;
    int channel = 0;
    int host_en = hccast_wifi_mgr_get_hostap_status();

    if (host_en)
    {
        hccast_wifi_hostap_status_result_t hostap_result;
        memset(&hostap_result, 0, sizeof(hccast_wifi_hostap_status_result_t));

        if (wifi_ctrl_hostap_get_status(&hostap_result) == 0)
        {
            channel = hostap_result.channel;
        }
        else
        {
            channel = -1;
        }
    }
    else
    {
        hccast_wifi_status_result_t status_res = {0};

        char ifname[32] = {0};
        wifi_ctrl_get_sta_ifname(ifname, sizeof(ifname));

        ret = wifi_ctrl_get_status(ifname, HCCAST_WIFI_MODE_STA, &status_res);

        if (ret < 0)
        {
            hccast_log(LL_ERROR, "wifi_ctrl_get_status failed!\n");
        }

        /* 2.4G: 2412~2484 MHZ, 5G: 4915~5825 MHZ, 6G: 5955~7115 MHZ */
        if (status_res.freq > 0 && status_res.freq <= 2484)  // 2.4G
        {
            channel = (status_res.freq - 2412) / 5 + 1;
        }
        else if (status_res.freq >= 4915 && status_res.freq <= 5825) // 5G
        {
            channel = (status_res.freq - 5000) / 5;
        }
        else // 6G
        {
            channel = -1;
        }
    }

    hccast_log(LL_INFO, "channel: %d\n", channel);
    return channel;
}

int hccast_wifi_mgr_get_current_freq_p2p(void)
{
    int ret = HCCAST_WIFI_ERR_NO_ERROR;
    int channel = 0;

    hccast_wifi_status_result_t status_res = {0};

    char ifname[32] = {0};
    wifi_ctrl_get_p2p_ifname(ifname, sizeof(ifname));

    ret = wifi_ctrl_get_status(ifname, HCCAST_WIFI_MODE_STA, &status_res);
    if (ret < 0)
    {
        hccast_log(LL_ERROR, "wifi_ctrl_get_status failed!\n");
    }

    /* 2.4G: 2412~2484 MHZ, 5G: 4915~5825 MHZ, 6G: 5955~7115 MHZ */
    if (status_res.freq > 0 && status_res.freq <= 2484)  // 2.4G
    {
        channel = (status_res.freq - 2412) / 5 + 1;
    }
    else if (status_res.freq >= 4915 && status_res.freq <= 5825) // 5G
    {
        channel = (status_res.freq - 5000) / 5;
    }
    else // 6G
    {
        channel = -1;
    }

    hccast_log(LL_INFO, "channel: %d\n", channel);
    return channel;
}

/**
 * It gets the signal poll result include rssi/linkspeed/noise/frequency.
 *
 * @param result the result of the signal polling
 */
int hccast_wifi_mgr_get_signal_poll(hccast_wifi_signal_poll_result_t *result)
{
    return wifi_ctrl_get_signal_poll(result);
}

/**
 * It gets the number of stations connected to the AP.
 *
 * @param result the result of the hostap status
 *
 * @return The number of stations connected to the hostapd.
 */
int hccast_wifi_mgr_hostap_get_sta_num(hccast_wifi_hostap_status_result_t *result)
{
    (void)result;
    return wifi_ctrl_hostap_get_sta_num();
}

/**
 * Check if a specific STA (by MAC address) is authorized and connected to the AP.
 *
 * @param mac The MAC address of the STA to check (6 bytes).
 *
 * @return 1 if the STA is authorized, 0 otherwise.
 */
int hccast_wifi_mgr_hostap_is_sta_authorized(const unsigned char mac[6])
{
    return wifi_ctrl_hostap_is_sta_authorized(mac);
}

static void udhcpd_cb(unsigned int yiaddr)
{
    struct in_addr tmp_addr =
    {
        .s_addr = yiaddr
    };
    hccast_log(LL_INFO, "udhcpd lease cb: %s\n", inet_ntoa(tmp_addr));

    //wifi_hostap_status_result_st *result;

    //wifi_ctrl_hostap_get_status(result);
    if (wifi_event_callback)
        wifi_event_callback(HCCAST_WIFI_DHCP_OFFER, NULL, (void *)yiaddr);
}

static udhcp_conf_t g_hostap_udhcpd_conf =
{
    .func = udhcpd_cb,
    .ifname = UDHCP_IF_WLAN0,
    .pid    = 0,
    .run    = 0
};

static char udhcpd = 0;

/**
 * It starts the udhcpd server (ifname: wlan0)
 *
 * @return HCCAST_WIFI_ERR_NO_ERROR
 * @note Stop it before starting udhcpd to release resources.
 */
int hccast_wifi_mgr_udhcpd_start()
{
    if (!udhcpd)
    {
        udhcpd = 1;
        udhcpd_start(&g_hostap_udhcpd_conf);
    }

    return HCCAST_WIFI_ERR_NO_ERROR;
}

/**
 * It stops the udhcpd server (ifname: wlan0)
 *
 * @return HCCAST_WIFI_ERR_NO_ERROR
 */
int hccast_wifi_mgr_udhcpd_stop()
{
    hccast_log(LL_INFO, "%s\n", __func__);
    udhcpd = 0;
    udhcpd_stop(&g_hostap_udhcpd_conf);
    return HCCAST_WIFI_ERR_NO_ERROR;
}

/**
 * It gets the status of the hostap.
 *
 * @param conf a pointer to a structure of type hccast_wifi_hostap_status_result_t.
 */
int hccast_wifi_mgr_hostap_get_status(hccast_wifi_hostap_status_result_t *conf)
{
    return wifi_ctrl_hostap_get_status(conf);
}

/**
 * It sets the hostap configuration.
 *
 * @param conf a pointer to a structure of type hccast_wifi_hostap_conf_t.
 */
int hccast_wifi_mgr_hostap_set_conf(hccast_wifi_hostap_conf_t *conf)
{
    return wifi_ctrl_hostap_set_conf(conf);
}

/**
 * It switches the wifi mode to 24G or 5G mode.
 *
 * @param mode The frequency mode to switch to.
 */
int hccast_wifi_mgr_hostap_switch_mode(hccast_wifi_freq_mode_e mode)
{
    return wifi_ctrl_hostap_switch_mode(mode);
}

/**
 * It switches the wifi mode to 24G or 5G mode.
 *
 * @param mode The frequency mode to switch to.
 * @param channel The frequency for channel.
 * @param flag The mode option (res)
 */
int hccast_wifi_mgr_hostap_switch_mode_ex(hccast_wifi_freq_mode_e mode, int channel, int flag)
{
    return wifi_ctrl_hostap_switch_mode_ex(mode, channel, flag);
}

/**
 * It switches the wifi channel to 24G or 5G channel list.
 *
 * @param channel The hostap channel to switch to.
 */
int hccast_wifi_mgr_hostap_switch_channel(int channel)
{
    return wifi_ctrl_hostap_switch_channel(channel);
}

int hccast_wifi_mgr_hostap_trigger_acs(void)
{
    hccast_wifi_hostap_conf_t conf;

    memset(&conf, 0, sizeof(conf));
    wifi_ctrl_hostap_get_config(&conf);
    conf.channel = 0;

    return hccast_wifi_mgr_hostap_set_conf(&conf);
}

/**
 * It starts the hostapd daemon, configures the IP address of the interface, and starts the udhcpd
 * daemon
 *
 * @return HCCAST_WIFI_ERR_NO_ERROR: success, others: failed
 */
int hccast_wifi_mgr_hostap_start()
{
    int ret = HCCAST_WIFI_ERR_NO_ERROR;
    pthread_mutex_lock(&g_hostap_mutex);

    if (hostap_en == 0)
    {
        hccast_wifi_mgr_udhcpc_stop();
#ifdef HC_RTOS
        ret = wifi_ctrl_hostap_thread_start();
        if ((ret == 0) && wifi_event_callback)
        {
            hccast_wifi_hostap_conf_t hostap_conf;
            wifi_ctrl_hostap_get_config(&hostap_conf);
            if (hostap_conf.channel == 0) // enable acs
            {
                wifi_ctrl_init(wifi_event_callback);
            }
            else
            {
                wifi_event_callback(HCCAST_WIFI_HOSTAP_ENABLE, NULL, NULL);
            }
        }
#else
        hccast_wifi_mgr_hostap_enable();
#endif
    }

    if (ret == 0)
    {
        char ifname[32] = {0};
        wifi_ctrl_get_ap_ifname(ifname, sizeof(ifname));

        hccast_net_ifconfig(ifname, HCCAST_HOSTAP_IP, HCCAST_HOSTAP_MASK, HCCAST_HOSTAP_GW);
        hccast_wifi_mgr_udhcpd_stop();
        hccast_wifi_mgr_udhcpd_start();
        hostap_en = 1;
    }
    else
    {
        ret = HCCAST_WIFI_ERR_CMD_WPAS_OPEN_FAILED;
    }
    printf("===================%s: hostap start %s.====================\n", __func__, (ret == 0) ? "done" : "failed");

    pthread_mutex_unlock(&g_hostap_mutex);
    return ret;
}

/**
 * It starts the hostapd daemon, configures the interface, and starts the udhcpd daemon
 *
 * @return HCCAST_WIFI_ERR_NO_ERROR
 */
int hccast_wifi_mgr_hostap_restart()
{
    pthread_mutex_lock(&g_hostap_mutex);
    hccast_wifi_mgr_hostap_enable();

    char ifname[32] = {0};
    wifi_ctrl_get_ap_ifname(ifname, sizeof(ifname));

    hccast_net_ifconfig(ifname, HCCAST_HOSTAP_IP, HCCAST_HOSTAP_MASK, HCCAST_HOSTAP_GW);
    hccast_wifi_mgr_udhcpd_stop();
    hccast_wifi_mgr_udhcpd_start();
    hostap_en = 1;
    printf("===================%s: hostap restart done.====================\n", __func__);
    pthread_mutex_unlock(&g_hostap_mutex);
    return HCCAST_WIFI_ERR_NO_ERROR;
}

/**
 * It stops the hostapd service.
 *
 * @return HCCAST_WIFI_ERR_NO_ERROR
 */
int hccast_wifi_mgr_hostap_stop()
{
    pthread_mutex_lock(&g_hostap_mutex);

    if (hostap_en)
    {
        char ifname[32] = {0};
        wifi_ctrl_get_ap_ifname(ifname, sizeof(ifname));

        hccast_net_ifconfig(ifname, "0.0.0.0", NULL, NULL);
#ifdef HC_RTOS
        hccast_wifi_mgr_op_abort();
        wifi_ctrl_hostap_thread_stop();
#else
        hccast_wifi_mgr_hostap_disable();
#endif
        hccast_wifi_mgr_udhcpd_stop();
        hostap_en = 0;
        printf("===================%s: hostap stop done.====================\n", __func__);
    }

    pthread_mutex_unlock(&g_hostap_mutex);
    return HCCAST_WIFI_ERR_NO_ERROR;
}

/**
 * > This function returns the status of the hostapd service
 *
 * @return 0: hostapd no run, 1: hostapd run and enable, 2: hostapd run and disable (only hcrtos support).
 */
int hccast_wifi_mgr_get_hostap_status()
{
    int ret;
    pthread_mutex_lock(&g_hostap_mutex);
    ret = hostap_en;
    pthread_mutex_unlock(&g_hostap_mutex);
    return ret;
}

static void udhcpc_cb(unsigned int data)
{
    hccast_udhcp_result_t *in = (hccast_udhcp_result_t *)data;

    if (wifi_event_callback && in)
    {
        wifi_event_callback(HCCAST_WIFI_DHCP_DISC, NULL, in);
    }
}

static udhcp_conf_t g_sta_udhcpc_conf =
{
    .func   = udhcpc_cb,
    .ifname = UDHCP_IF_WLAN0,
    .pid    = 0,
    .run    = 0,
    .option = UDHCPC_ABORT_IF_NO_LEASE,
};

/**
 * It starts the udhcpc client (ifname: wlan0)
 *
 * @return HCCAST_WIFI_ERR_NO_ERROR
 */
int hccast_wifi_mgr_udhcpc_start()
{
    udhcpc_start(&g_sta_udhcpc_conf);
    return HCCAST_WIFI_ERR_NO_ERROR;
}

/**
 * It stops the udhcpc client (ifname: wlan0).
 *
 * @return HCCAST_WIFI_ERR_NO_ERROR
 */
int hccast_wifi_mgr_udhcpc_stop()
{
    udhcpc_stop(&g_sta_udhcpc_conf);
    return HCCAST_WIFI_ERR_NO_ERROR;
}

/**
 * It enables the hostap interface.
 */
int hccast_wifi_mgr_hostap_enable()
{
#ifdef HC_RTOS
    if (2 == hostap_en)
    {
        pthread_mutex_lock(&g_hostap_mutex);
        hostap_en = 1;
        wifi_ctrl_hostap_interface_enable(true);
        pthread_mutex_unlock(&g_hostap_mutex);
        usleep(200 * 1000);
    }
#else
    wifi_ctrl_hostap_interface_enable(false);
    usleep(500);
    wifi_ctrl_hostap_interface_enable(true);
    usleep(500);
#endif

    hccast_wifi_hostap_conf_t hostap_conf;
    wifi_ctrl_hostap_get_config(&hostap_conf);
    if (wifi_event_callback && hostap_conf.channel != 0) // disable acs
    {
        wifi_event_callback(HCCAST_WIFI_HOSTAP_ENABLE, NULL, NULL);
    }

    return HCCAST_WIFI_ERR_NO_ERROR;
}

/**
 * It disables the hostap interface.
 */
int hccast_wifi_mgr_hostap_disable()
{
    int ret = 0;
#ifdef HC_RTOS
    if (1 == hostap_en)
    {
        pthread_mutex_lock(&g_hostap_mutex);
        hostap_en = 2;
        ret = wifi_ctrl_hostap_interface_enable(false);
        pthread_mutex_unlock(&g_hostap_mutex);
    }
#else
    ret = wifi_ctrl_hostap_interface_enable(false);
    hostap_en = 2;
#endif
    return ret;
}

/**
 *  Set according to wifi model
 *
 * @param wifi_model 0 for AP mode, 1 for STA mode
 *
 * @return the global variable wifi_model
 */
int hccast_wifi_mgr_set_wifi_model(int wifi_model)
{
    if (wifi_model != HCCAST_NET_WIFI_NONE)
    {
        g_wifi_model = wifi_model;
        p2p_ctrl_set_p2p_op_mode(wifi_model);
        wifi_ctrl_set_active_wifi_api(wifi_model);
    }

    return g_cur_wifi_model = wifi_model;
}

/**
 * It returns the value of the global variable g_wifi_model that was last plugged in.
 *
 * @return the global variable wifi_model.
 */
int hccast_wifi_mgr_get_wifi_model(void)
{
    return g_wifi_model;
}

/**
 * It returns the value of the global variable g_wifi_model.
 * When the WiFi is unplugged, the value is HCCAST_NET_WIFI_NONE.
 *
 * @return the global variable cur_wifi_model.
 */
int hccast_wifi_mgr_get_cur_wifi_model(void)
{
    return g_cur_wifi_model;
}

/**
 * It initializes the P2P interface
 *
 * @param p2p_param the parameter structure of the p2p module, which is defined as follows:
 *
 * @return The return value is the return value of the function p2p_ctrl_init.
 */
int hccast_wifi_mgr_p2p_init(hccast_wifi_p2p_param_t *p2p_param)
{
    int ret = HCCAST_WIFI_ERR_NO_ERROR;
    p2p_param_st params = {0};

    if (!p2p_param)
    {
        hccast_log(LL_ERROR, "%s: p2p_param is NULL", __func__);
        return HCCAST_WIFI_ERR_CMD_PARAMS_ERROR;
    }

    memcpy(params.device_name, p2p_param->device_name, sizeof(params.device_name));
    params.state_cb = (p2p_ctrl_state_callback)p2p_param->state_cb;

    params.listen_channel = p2p_param->listen_channel;

    if (p2p_param->oper_channel > 0)
    {
        params.oper_channel = p2p_param->oper_channel;
    }
    else
    {
        params.oper_channel = HCCAST_P2P_OPER_CH_DEFAULT;
    }

    ret = p2p_ctrl_init(&params);

    if (ret < 0)
    {
        hccast_log(LL_ERROR, "p2p_ctrl_init!\n");
        return ret;
    }

    return HCCAST_WIFI_ERR_NO_ERROR;
}

/**
 * It un-initializes the p2p_ctrl module.
 *
 * @return The return value is the return value of the function p2p_ctrl_uninit().
 */
int hccast_wifi_mgr_p2p_uninit()
{
    return p2p_ctrl_uninit();
}

/**
 * > Initialize the P2P device
 *
 * @return The return value is the return value of p2p_ctrl_device_init().
 */
void hccast_wifi_mgr_p2p_device_init()
{
    return p2p_ctrl_device_init();
}

/**
 * when p2p connected, get p2p role (go).
 */
int hccast_wifi_mgr_p2p_is_go()
{
    return p2p_ctrl_device_is_go();
}

/**
 * It enables the p2p device.
 *
 * @param enable true to enable P2P, false to disable P2P.
 *
 * @return enables value.
 */
bool hccast_wifi_mgr_p2p_set_enable(bool enable)
{
    return p2p_ctrl_set_enable(enable);
}

bool hccast_wifi_mgr_p2p_get_enable(void)
{
    return p2p_ctrl_get_enable();
}

/**
 * It returns the RTSP port of the device.
 *
 * @return The RTSP port of the device.
 */
int hccast_wifi_mgr_p2p_get_rtsp_port()
{
    return p2p_ctrl_get_device_rtsp_port();
}

const char *hccast_wifi_mgr_p2p_get_peer_device_name(void)
{
    return p2p_ctrl_get_peer_device_name();
}

const char *hccast_wifi_mgr_p2p_get_peer_mac(void)
{
    return p2p_ctrl_get_peer_mac();
}

/**
 * Initialize the WiFi manager
 *
 * @param func The callback function that will be called when the WiFi connection status changes.
 *
 * @return 0
 */
int hccast_wifi_mgr_init(hccast_wifi_mgr_event_callback func)
{
    wifi_event_callback = func;
#ifdef __linux__
    wifi_ctrl_init(wifi_event_callback);
#endif
    return HCCAST_WIFI_ERR_NO_ERROR;
}

/**
 * > This function is used to unregister the callback function of the WiFi module
 *
 * @return 0
 */
int hccast_wifi_mgr_uninit()
{
    wifi_ctrl_uninit();
    wifi_event_callback = NULL;
    return HCCAST_WIFI_ERR_NO_ERROR;
}

/**
 * It sets the udhcpd configuration
 *
 * @param conf udhcpd configuration
 *
 * @return HCCAST_WIFI_ERR_NO_ERROR
 *
 * @note: conf.func == NULL will use hccast default callback func,
 * otherwise, will use conf.func when udhcpd offer ip success.
 */
int hccast_wifi_mgr_set_udhcpd_conf(udhcp_conf_t conf)
{
    memcpy(&g_hostap_udhcpd_conf, &conf, sizeof(g_hostap_udhcpd_conf));

    if (!conf.func)
    {
        g_hostap_udhcpd_conf.func = udhcpd_cb;
    }

    if (UDHCP_IF_WLAN0 == conf.ifname && strlen(conf.ip_host_def) > 0)
    {
        memcpy(HCCAST_HOSTAP_IP, conf.ip_host_def, sizeof(HCCAST_HOSTAP_IP));
        memcpy(HCCAST_HOSTAP_GW, conf.ip_host_def, sizeof(HCCAST_HOSTAP_IP));
    }

    return HCCAST_WIFI_ERR_NO_ERROR;
}

/**
 * It sets the udhcpd configuration
 *
 * @param conf udhcpd configuration
 *
 * @return 0: success.
 *
 * @note: conf.func == NULL will use hccast default callback func,
 * otherwise, will use conf.func when udhcpc get ip success or failed.
 */
int hccast_wifi_mgr_set_udhcpc_conf(udhcp_conf_t conf)
{
    memcpy(&g_sta_udhcpc_conf, &conf, sizeof(g_sta_udhcpc_conf));

    if (!conf.func)
    {
        g_sta_udhcpc_conf.func = udhcpc_cb;
    }

    return HCCAST_WIFI_ERR_NO_ERROR;
}

/**
 * It sets the IP address, netmask and gateway for the host network.
 *
 * @param inf the interface name, such as wlan0, p2p0, etc.
 * @param ip the IP address of the interface
 * @param netmask such as 255.255.255.0
 * @param gateway the gateway of the network
 *
 * @return 0: success, < 0: failed
 */
int hccast_wifi_mgr_set_host_network(char *inf, char *ip, char *netmask, char *gateway)
{
    if (!inf || !ip || !netmask)
    {
        hccast_log(LL_ERROR, "%s param error!", __func__);
        return HCCAST_WIFI_ERR_CMD_PARAMS_ERROR;
    }

    if (strcasecmp(inf, "wlan0") == 0)
    {
        if (strlen(ip) > 0)
        {
            memcpy(HCCAST_HOSTAP_IP, ip, sizeof(HCCAST_HOSTAP_IP));
        }

        if (strlen(netmask) > 0)
        {
            memcpy(HCCAST_HOSTAP_MASK, netmask, sizeof(HCCAST_HOSTAP_IP));
        }

        if (gateway && strlen(gateway) > 0)
        {
            memcpy(HCCAST_HOSTAP_GW, gateway, sizeof(HCCAST_HOSTAP_IP));
        }
    }
    else if (strcasecmp(inf, "p2p0") == 0)
    {
        if (strlen(ip) > 0)
        {
            memcpy(HCCAST_P2P_IP, ip, sizeof(HCCAST_P2P_IP));
        }

        if (strlen(netmask) > 0)
        {
            memcpy(HCCAST_P2P_MASK, netmask, sizeof(HCCAST_P2P_MASK));
        }

        if (gateway && strlen(gateway) > 0)
        {
            memcpy(HCCAST_P2P_GW, gateway, sizeof(HCCAST_P2P_GW));
        }
    }
    else
    {
        return HCCAST_WIFI_ERR_CMD_PARAMS_ERROR;
    }

    return HCCAST_WIFI_ERR_NO_ERROR;
}

/**
 * This function pings the wpa_supplicant or hostapd.
 * It checks the PING command to the respective interface.
 *
 * @param inf HCCAST_P2P_INF or HCCAST_WIFI_INF.
 * @return    Returns the result of the ping operation.
 */
int hccast_wifi_mgr_ping(char *inf)
{
    int ret = 0;
    char reply[1024] = {0};
    unsigned int len = sizeof(reply) - 1;

    if (hccast_wifi_mgr_get_hostap_status())
    {
        ret = wifi_ctrl_run_cmd(inf, HCCAST_WIFI_MODE_HOSTAP, "PING", reply, &len);
    }
    else
    {
        ret = wifi_ctrl_run_cmd(inf, HCCAST_WIFI_MODE_STA, "PING", reply, &len);
    }

    if (!ret && strncmp("PONG", reply, 4))
    {
        ret = 1;
    }

    return ret;
}

int hccast_wifi_mgr_set_sta_ifname(char *ifname)
{
    return wifi_ctrl_set_sta_ifname(ifname);
}

int hccast_wifi_mgr_get_sta_ifname(char *ifname, int len)
{
    return wifi_ctrl_get_sta_ifname(ifname, len);
}

int hccast_wifi_mgr_set_ap_ifname(char *ifname)
{
    return wifi_ctrl_set_ap_ifname(ifname);
}

int hccast_wifi_mgr_get_ap_ifname(char *ifname, int len)
{
    return wifi_ctrl_get_ap_ifname(ifname, len);
}

int hccast_wifi_mgr_set_p2p_ifname(char *ifname)
{
    return wifi_ctrl_set_p2p_ifname(ifname);
}

int hccast_wifi_mgr_get_p2p_ifname(char *ifname, int len)
{
    return wifi_ctrl_get_p2p_ifname(ifname, len);
}

int hccast_wifi_mgr_p2p_channel_fuse(unsigned int bitmap)
{
    return p2p_ctrl_set_channel_fuse(bitmap);
}

// ! The above functions are usual (include hclinux/hcrtos)
// ! The following functions are only for hcrtos

#ifdef HC_RTOS
int hccast_wifi_mgr_enter_sta_mode(void)
{
    int ret;

    if (1 == station_en)
    {
        return 0;
    }

    hccast_wifi_mgr_op_abort();
    ret = wifi_ctrl_sta_thread_start();
    if ((ret == 0) && wifi_event_callback)
    {
        wifi_ctrl_init(wifi_event_callback);
    }

    if (0 == ret)
    {
        station_en = 1;
    }
    else
    {
        station_en = 0;
    }

    return ret;
}

int hccast_wifi_mgr_exit_sta_mode(void)
{
    int ret;

    if (0 == station_en)
    {
        return 0;
    }

    hccast_wifi_mgr_op_abort();
    ret = wifi_ctrl_sta_thread_stop();

    if (0 == ret)
    {
        station_en = 0;
    }

    return ret;
}

/**
 * > This function returns the status of the hostapd service
 *
 * @return The hostap_en variable is being returned.
 */
int hccast_wifi_mgr_get_station_status(void)
{
    return station_en;
}

int hccast_wifi_mgr_p2p_wps_pbc()
{
    return wifi_ctrl_p2p_wps_pbc();
}

int hccast_wifi_mgr_trigger_scan(char *inf)
{
    return p2p_ctrl_iwlist_scan_cmd(inf);
}

#include <sys/ioctl.h>
#include <uapi/linux/wireless.h>
int hccast_wifi_mgr_get_best_channel(int argc, int **argv)
{
    uint32_t val = 0;;
    struct iwreq iwr;
    int ioctl_sock = -1;
    memset(&iwr, 0, sizeof(iwr));
    ioctl_sock = socket(PF_INET, SOCK_DGRAM, 0);

    if (ioctl_sock < 0)
    {
        hccast_log(LL_ERROR, "socket[PF_INET,SOCK_DGRAM]");
        return HCCAST_WIFI_ERR_SOCKET_FAILED;
    }

    strlcpy(iwr.ifr_name, "wlan0", IFNAMSIZ);
    iwr.u.data.pointer = &val;
    iwr.u.data.length = sizeof(val);

    if (ioctl(ioctl_sock, IW_PRIV_IOCTL_BEST_CHANNEL, &iwr) < 0)
    {
        hccast_log(LL_ERROR, "ioctl[IW_PRIV_IOCTL_BEST_CHANNEL]");
        close(ioctl_sock);
        return HCCAST_WIFI_ERR_IOCTL_FAILED;
    }

    hccast_log(LL_NOTICE, "%s:%d,2.4G: %lu, 5G: %lu\n", __func__, __LINE__, val & 0xFFFF, (val >> 16) & 0xFFFF);

    if (argc >= 1)
    {
        argv[0] = (int *)(val & 0xFFFF);
        argv[1] = (int *)((val >> 16) & 0xFFFF);
    }

    close(ioctl_sock);
    return HCCAST_WIFI_ERR_NO_ERROR;
}

int hccast_wifi_mgr_set_best_channel(int *ch24G, int *ch5G)
{
    if (!ch24G || !ch5G)
    {
        return HCCAST_WIFI_ERR_CMD_PARAMS_ERROR;
    }

    return wifi_ctrl_hostap_set_best_channel((int)ch24G, (int)ch5G);
}

int hccast_wifi_mgr_hostap_store_conf(hccast_wifi_hostap_conf_t *conf)
{
    return wifi_ctrl_hostap_store_config(conf);
}

int hccast_wifi_mgr_get_support_miracast()
{
    uint32_t val = 0;;
    struct iwreq iwr;
    int ioctl_sock = -1;
    memset(&iwr, 0, sizeof(iwr));
    ioctl_sock = socket(PF_INET, SOCK_DGRAM, 0);

    if (ioctl_sock < 0)
    {
        hccast_log(LL_ERROR, "socket[PF_INET,SOCK_DGRAM]");
        return HCCAST_WIFI_ERR_SOCKET_FAILED;
    }

    strlcpy(iwr.ifr_name, "wlan0", IFNAMSIZ);
    iwr.u.data.pointer = &val;
    iwr.u.data.length = sizeof(val);

    if (ioctl(ioctl_sock, IW_PRIV_IOCTL_IS_SUPPORT_MIRACAST, &iwr) < 0)
    {
        hccast_log(LL_ERROR, "ioctl[IW_PRIV_IOCTL_BEST_CHANNEL]");
        close(ioctl_sock);
        return HCCAST_WIFI_ERR_IOCTL_FAILED;
    }

    close(ioctl_sock);
    return val;
}

int hccast_wifi_wpa_start(void)
{
    int ret = 0;
#ifdef HC_RTOS
    ret = wifi_ctrl_p2p_thread_start();
#endif
    return ret;
}

int hccast_wifi_wpa_stop(void)
{
    int ret = 0;
#ifdef HC_RTOS
    ret = wifi_ctrl_p2p_thread_stop();
#endif
    return ret;
}
#endif // HC_RTOS

int hccast_wifi_mgr_power_on(hccast_wifi_pm_e mode)
{
    int ret = HCCAST_WIFI_ERR_NO_ERROR;
#ifdef HC_RTOS
    ret = wifi_ctrl_power_on(mode);
#endif
    return ret;
}

int hccast_wifi_mgr_power_off(hccast_wifi_pm_e mode)
{
    int ret = HCCAST_WIFI_ERR_NO_ERROR;
#ifdef HC_RTOS
    ret = wifi_ctrl_power_off(mode);
#endif
    return ret;
}

int hccast_wifi_mgr_p2p_send_cmd(char *cmd)
{
    return wifi_ctrl_p2p_send_cmd(cmd);
}

int hccast_wifi_mgr_hostap_deauthenticate_all(void)
{
    return wifi_ctrl_wpas_hostap_deauthenticate_all();
}

int hccast_wifi_mgr_p2p_add_bonjour_service(char *name, char *type, int port)
{
    char *service_name = name;
    char *service_type = type;

    char full_service_type[64];
    if (strstr(service_type, ".local") == service_type + strlen(service_type) - 6)
    {
        snprintf(full_service_type, sizeof(full_service_type), "%s", service_type);
    }
    else
    {
        snprintf(full_service_type, sizeof(full_service_type), "%s.local", service_type);
    }

    char instance[256];
    snprintf(instance, sizeof(instance), "%s.%s", service_name, full_service_type);

    char kv1[256], kv2[256], kv3[256];
    snprintf(kv1, sizeof(kv1), "service_type=%s", service_type);
    snprintf(kv2, sizeof(kv2), "service_name=%s", service_name);
    snprintf(kv3, sizeof(kv3), "service_port=%d", port);

    char *txt_args[] = {kv1, kv2, kv3};
    int txt_argc = 3;

    unsigned char *service_enc = NULL;
    int service_len;
    if (encode_domain(full_service_type, &service_enc, &service_len) != 0)
    {
        hccast_log(LL_ERROR, "encode service domain error\n");
        return -1;
    }

    unsigned char *instance_enc = NULL;
    int instance_len;
    if (encode_domain(instance, &instance_enc, &instance_len) != 0)
    {
        free(service_enc);
        hccast_log(LL_ERROR, "encode instance domain error\n");
        return 1;
    }

    unsigned char *txt_enc = NULL;
    int txt_len;
    if (encode_txt(txt_argc, txt_args, 0, &txt_enc, &txt_len) != 0)
    {
        free(service_enc);
        free(instance_enc);
        hccast_log(LL_ERROR, "encode txt error\n");
        return -1;
    }

    char *hex_service = bin_to_hex(service_enc, service_len);
    unsigned char ptr_prefix[] = {0x00, 0x0c, 0x01};
    int ptr_len = sizeof(ptr_prefix) + instance_len;
    unsigned char *ptr_buf = malloc(ptr_len);
    if (!ptr_buf)
    {
        free(service_enc);
        free(instance_enc);
        free(txt_enc);
        hccast_log(LL_ERROR, "malloc ptr buf error\n");
        return -1;
    }

    memcpy(ptr_buf, ptr_prefix, sizeof(ptr_prefix));
    memcpy(ptr_buf + sizeof(ptr_prefix), instance_enc, instance_len);
    char *hex_ptr = bin_to_hex(ptr_buf, ptr_len);
    if (hex_service && hex_ptr)
    {
        //printf("p2p_service_add bonjour %s %s\n", hex_service, hex_ptr);
        char *data = malloc(strlen(hex_service) + strlen(hex_ptr) + 10);
        if (data)
        {
            sprintf(data, "%s,%s", hex_service, hex_ptr);
            p2p_ctrl_add_bonjour_service(data);
            free(data);
        }
        else
        {
            hccast_log(LL_ERROR, "malloc data buf error\n");
        }
    }

    free(hex_service);
    free(hex_ptr);
    free(ptr_buf);

    char *hex_instance = bin_to_hex(instance_enc, instance_len);
    unsigned char txt_prefix[] = {0x00, 0x10, 0x01};
    size_t txt_record_len = sizeof(txt_prefix) + txt_len;
    unsigned char *txt_buf = malloc(txt_record_len);
    if (!txt_buf)
    {
        free(service_enc);
        free(instance_enc);
        free(txt_enc);
        hccast_log(LL_ERROR, "malloc txt buf error\n");
        return -1;
    }
    memcpy(txt_buf, txt_prefix, sizeof(txt_prefix));
    memcpy(txt_buf + sizeof(txt_prefix), txt_enc, txt_len);
    char *hex_txt = bin_to_hex(txt_buf, txt_record_len);
    if (hex_instance && hex_txt)
    {
        //printf("p2p_service_add bonjour %s %s\n", hex_instance, hex_txt);
        char *data = malloc(strlen(hex_instance) + strlen(hex_txt) + 10);
        if (data)
        {
            sprintf(data, "%s,%s", hex_instance, hex_txt);
            p2p_ctrl_add_bonjour_service(data);
            free(data);
        }
        else
        {
            hccast_log(LL_ERROR, "malloc data buf error\n");
        }
    }

    free(hex_instance);
    free(hex_txt);
    free(txt_buf);

    free(service_enc);
    free(instance_enc);
    free(txt_enc);

    return 0;
}

int hccast_wifi_mgr_p2p_del_bonjour_service(char *name, char *type, int port)
{
    char *service_name = name;
    char *service_type = type;

    char full_service_type[64];
    if (strstr(service_type, ".local") == service_type + strlen(service_type) - 6)
    {
        snprintf(full_service_type, sizeof(full_service_type), "%s", service_type);
    }
    else
    {
        snprintf(full_service_type, sizeof(full_service_type), "%s.local", service_type);
    }

    char instance[256];
    snprintf(instance, sizeof(instance), "%s.%s", service_name, full_service_type);

    char kv1[256], kv2[256], kv3[256];
    snprintf(kv1, sizeof(kv1), "service_type=%s", service_type);
    snprintf(kv2, sizeof(kv2), "service_name=%s", service_name);
    snprintf(kv3, sizeof(kv3), "service_port=%d", port);

    char *txt_args[] = {kv1, kv2, kv3};
    int txt_argc = 3;

    unsigned char *service_enc = NULL;
    int service_len;
    if (encode_domain(full_service_type, &service_enc, &service_len) != 0)
    {
        hccast_log(LL_ERROR, "encode service domain error\n");
        return -1;
    }

    unsigned char *instance_enc = NULL;
    int instance_len;
    if (encode_domain(instance, &instance_enc, &instance_len) != 0)
    {
        free(service_enc);
        hccast_log(LL_ERROR, "encode instance domain error\n");
        return 1;
    }

    unsigned char *txt_enc = NULL;
    int txt_len;
    if (encode_txt(txt_argc, txt_args, 0, &txt_enc, &txt_len) != 0)
    {
        free(service_enc);
        free(instance_enc);
        hccast_log(LL_ERROR, "encode txt error\n");
        return -1;
    }

    char *hex_service = bin_to_hex(service_enc, service_len);
    unsigned char ptr_prefix[] = {0x00, 0x0c, 0x01};
    int ptr_len = sizeof(ptr_prefix) + instance_len;
    unsigned char *ptr_buf = malloc(ptr_len);
    if (!ptr_buf)
    {
        free(service_enc);
        free(instance_enc);
        free(txt_enc);
        hccast_log(LL_ERROR, "malloc ptr buf error\n");
        return -1;
    }

    memcpy(ptr_buf, ptr_prefix, sizeof(ptr_prefix));
    memcpy(ptr_buf + sizeof(ptr_prefix), instance_enc, instance_len);
    char *hex_ptr = bin_to_hex(ptr_buf, ptr_len);
    if (hex_service && hex_ptr)
    {
        p2p_ctrl_del_bonjour_service(hex_service);
    }

    free(hex_service);
    free(hex_ptr);
    free(ptr_buf);

    char *hex_instance = bin_to_hex(instance_enc, instance_len);
    unsigned char txt_prefix[] = {0x00, 0x10, 0x01};
    size_t txt_record_len = sizeof(txt_prefix) + txt_len;
    unsigned char *txt_buf = malloc(txt_record_len);
    if (!txt_buf)
    {
        free(service_enc);
        free(instance_enc);
        free(txt_enc);
        hccast_log(LL_ERROR, "malloc txt buf error\n");
        return -1;
    }
    memcpy(txt_buf, txt_prefix, sizeof(txt_prefix));
    memcpy(txt_buf + sizeof(txt_prefix), txt_enc, txt_len);
    char *hex_txt = bin_to_hex(txt_buf, txt_record_len);
    if (hex_instance && hex_txt)
    {
        p2p_ctrl_del_bonjour_service(hex_instance);
    }

    free(hex_instance);
    free(hex_txt);
    free(txt_buf);

    free(service_enc);
    free(instance_enc);
    free(txt_enc);

    return 0;
}

static int wifi_mgr_hostap_set_best_effort(const char *cmd)
{
	char reply[256] = {0};
	char ap_ifname[32] = {0};
	unsigned int len = sizeof(reply) - 1;
	int ret;

	wifi_ctrl_get_ap_ifname(ap_ifname, sizeof(ap_ifname));
	ret = wifi_ctrl_run_cmd(ap_ifname, HCCAST_WIFI_MODE_HOSTAP, (char *)cmd, reply, &len);
	if (ret < 0 || len == 0 || strncmp(reply, "FAIL", 4) == 0) {
		hccast_log(LL_WARNING, "hostap WPS prep '%s' ret=%d reply=%s\n",
			   cmd, ret, reply);
		return -1;
	}
	return 0;
}

static int wifi_mgr_hostap_wps_prepare(void)
{
	/* Best-effort: some builds reject runtime SET; WPS_PBC may still work
	 * if hostapd was started with WPS enabled. */
	(void)wifi_mgr_hostap_set_best_effort("SET eap_server 1");
	(void)wifi_mgr_hostap_set_best_effort("SET wps_state 2");
	(void)wifi_mgr_hostap_set_best_effort("SET ap_setup_locked 0");
	(void)wifi_mgr_hostap_set_best_effort("SET device_name HND-AP");
	(void)wifi_mgr_hostap_set_best_effort("SET manufacturer Hichip");
	(void)wifi_mgr_hostap_set_best_effort("SET model_name HND");
	(void)wifi_mgr_hostap_set_best_effort("SET model_number 1");
	(void)wifi_mgr_hostap_set_best_effort("SET serial_number 1");
	(void)wifi_mgr_hostap_set_best_effort("SET device_type 6-0050F204-1");
	(void)wifi_mgr_hostap_set_best_effort(
		"SET config_methods virtual_push_button physical_push_button");
	return 0;
}

int hccast_wifi_mgr_hostap_wps_pbc(void)
{
	char reply[256] = {0};
	char ap_ifname[32] = {0};
	unsigned int len = sizeof(reply) - 1;
	int ret;

	wifi_mgr_hostap_wps_prepare();
	wifi_ctrl_get_ap_ifname(ap_ifname, sizeof(ap_ifname));
	ret = wifi_ctrl_run_cmd(ap_ifname, HCCAST_WIFI_MODE_HOSTAP, "WPS_PBC", reply, &len);
	if (ret < 0 || len == 0 || strncmp(reply, "FAIL", 4) == 0) {
		hccast_log(LL_ERROR, "hostap WPS_PBC failed ret=%d reply=%s\n", ret, reply);
		return (ret < 0) ? ret : HCCAST_WIFI_ERR_CMD_RUN_FAILED;
	}
	hccast_log(LL_NOTICE, "hostap WPS_PBC OK\n");
	return HCCAST_WIFI_ERR_NO_ERROR;
}

int hccast_wifi_mgr_hostap_wps_cancel(void)
{
	char reply[256] = {0};
	char ap_ifname[32] = {0};
	unsigned int len = sizeof(reply) - 1;
	int ret;

	wifi_ctrl_get_ap_ifname(ap_ifname, sizeof(ap_ifname));
	ret = wifi_ctrl_run_cmd(ap_ifname, HCCAST_WIFI_MODE_HOSTAP, "WPS_CANCEL", reply, &len);
	if (ret < 0 || len == 0 || strncmp(reply, "FAIL", 4) == 0)
		return (ret < 0) ? ret : HCCAST_WIFI_ERR_CMD_RUN_FAILED;
	return HCCAST_WIFI_ERR_NO_ERROR;
}

int hccast_wifi_mgr_hostap_wps_get_status(char *buf, unsigned int len)
{
	char ap_ifname[32] = {0};
	unsigned int rlen;
	int ret;

	if (!buf || len == 0)
		return HCCAST_WIFI_ERR_CMD_PARAMS_ERROR;

	memset(buf, 0, len);
	rlen = len - 1;
	wifi_ctrl_get_ap_ifname(ap_ifname, sizeof(ap_ifname));
	ret = wifi_ctrl_run_cmd(ap_ifname, HCCAST_WIFI_MODE_HOSTAP, "WPS_GET_STATUS", buf, &rlen);
	if (ret < 0 || rlen == 0)
		return (ret < 0) ? ret : HCCAST_WIFI_ERR_CMD_RUN_FAILED;
	return HCCAST_WIFI_ERR_NO_ERROR;
}

int hccast_wifi_mgr_sta_wps_pbc(const char *bssid)
{
	char reply[256] = {0};
	char sta_ifname[32] = {0};
	char cmd[128];
	unsigned int len = sizeof(reply) - 1;
	int ret;

	wifi_ctrl_get_sta_ifname(sta_ifname, sizeof(sta_ifname));
	/* Clear leftover WPS/association state that can hang at ASSOCIATED+WPS. */
	(void)wifi_ctrl_run_cmd(sta_ifname, HCCAST_WIFI_MODE_STA, "WPS_CANCEL", reply, &len);
	len = sizeof(reply) - 1;
	memset(reply, 0, sizeof(reply));
	(void)wifi_ctrl_run_cmd(sta_ifname, HCCAST_WIFI_MODE_STA, "DISCONNECT", reply, &len);

	if (bssid && bssid[0])
		snprintf(cmd, sizeof(cmd), "WPS_PBC %s", bssid);
	else
		snprintf(cmd, sizeof(cmd), "WPS_PBC");

	len = sizeof(reply) - 1;
	memset(reply, 0, sizeof(reply));
	ret = wifi_ctrl_run_cmd(sta_ifname, HCCAST_WIFI_MODE_STA, cmd, reply, &len);
	if (ret < 0 || len == 0 || strncmp(reply, "FAIL", 4) == 0) {
		hccast_log(LL_ERROR, "sta %s failed ret=%d reply=%s\n", cmd, ret, reply);
		return (ret < 0) ? ret : HCCAST_WIFI_ERR_CMD_RUN_FAILED;
	}
	hccast_log(LL_NOTICE, "sta %s OK\n", cmd);
	return HCCAST_WIFI_ERR_NO_ERROR;
}

int hccast_wifi_mgr_sta_wps_cancel(void)
{
	char reply[256] = {0};
	char sta_ifname[32] = {0};
	unsigned int len = sizeof(reply) - 1;
	int ret;

	wifi_ctrl_get_sta_ifname(sta_ifname, sizeof(sta_ifname));
	ret = wifi_ctrl_run_cmd(sta_ifname, HCCAST_WIFI_MODE_STA, "WPS_CANCEL", reply, &len);
	if (ret < 0 || len == 0 || strncmp(reply, "FAIL", 4) == 0)
		return (ret < 0) ? ret : HCCAST_WIFI_ERR_CMD_RUN_FAILED;
	return HCCAST_WIFI_ERR_NO_ERROR;
}

static void wifi_mgr_strip_quotes(char *s)
{
	size_t n;

	if (!s || s[0] != '"')
		return;
	n = strlen(s);
	if (n >= 2 && s[n - 1] == '"') {
		memmove(s, s + 1, n - 2);
		s[n - 2] = '\0';
	}
}

int hccast_wifi_mgr_sta_wps_get_cred(hccast_wifi_wps_cred_t *cred)
{
	char sta_ifname[32] = {0};
	char reply[512] = {0};
	char cmd[64];
	unsigned int len;
	hccast_wifi_status_result_t st = {0};
	hccast_wifi_list_net_result_t *nets = NULL;
	int ret;
	int net_id = -1;
	int i;

	if (!cred)
		return HCCAST_WIFI_ERR_CMD_PARAMS_ERROR;
	memset(cred, 0, sizeof(*cred));

	wifi_ctrl_get_sta_ifname(sta_ifname, sizeof(sta_ifname));
	ret = wifi_ctrl_get_status(sta_ifname, HCCAST_WIFI_MODE_STA, &st);
	if (ret < 0)
		return ret;

	if (strcmp(st.wpa_state, "COMPLETED") != 0)
		return HCCAST_WIFI_ERR_CMD_RUN_FAILED;

	snprintf(cred->ssid, sizeof(cred->ssid), "%s", st.ssid);
	net_id = st.id;

	if (net_id < 0) {
		nets = calloc(1, sizeof(*nets));
		if (!nets)
			return HCCAST_WIFI_ERR_CMD_PARAMS_ERROR;
		ret = wifi_ctrl_get_list_net(sta_ifname, nets);
		if (ret == 0) {
			for (i = 0; i < nets->net_num; i++) {
				if (strcmp(nets->netinfo[i].ssid, cred->ssid) == 0) {
					net_id = atoi(nets->netinfo[i].net_id);
					break;
				}
			}
		}
		free(nets);
	}

	if (net_id < 0)
		return HCCAST_WIFI_ERR_CMD_RUN_FAILED;

	cred->net_id = net_id;
	snprintf(cmd, sizeof(cmd), "GET_NETWORK %d psk", net_id);
	len = sizeof(reply) - 1;
	ret = wifi_ctrl_run_cmd(sta_ifname, HCCAST_WIFI_MODE_STA, cmd, reply, &len);
	if (ret < 0 || len == 0 || strncmp(reply, "FAIL", 4) == 0) {
		/* Some builds store ASCII secret as passphrase. */
		snprintf(cmd, sizeof(cmd), "GET_NETWORK %d passphrase", net_id);
		len = sizeof(reply) - 1;
		memset(reply, 0, sizeof(reply));
		ret = wifi_ctrl_run_cmd(sta_ifname, HCCAST_WIFI_MODE_STA, cmd, reply, &len);
		if (ret < 0 || len == 0 || strncmp(reply, "FAIL", 4) == 0) {
			hccast_log(LL_ERROR, "get psk/passphrase failed reply=%s\n", reply);
			return (ret < 0) ? ret : HCCAST_WIFI_ERR_CMD_RUN_FAILED;
		}
	}
	wifi_mgr_strip_quotes(reply);
	snprintf(cred->psk, sizeof(cred->psk), "%s", reply);
	hccast_log(LL_NOTICE, "WPS cred ssid=%s net_id=%d psk_len=%u\n",
		   cred->ssid, cred->net_id, (unsigned)strlen(cred->psk));
	return HCCAST_WIFI_ERR_NO_ERROR;
}

int hccast_wifi_mgr_sta_get_status(hccast_wifi_status_result_t *result)
{
	char sta_ifname[32] = {0};

	if (!result)
		return HCCAST_WIFI_ERR_CMD_PARAMS_ERROR;
	wifi_ctrl_get_sta_ifname(sta_ifname, sizeof(sta_ifname));
	return wifi_ctrl_get_status(sta_ifname, HCCAST_WIFI_MODE_STA, result);
}
