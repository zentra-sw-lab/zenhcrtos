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
#include "hccast_p2p_bearer.h"
#include "hccast_p2p_session_router.h"
#include "hccast_log.h"
#include "hccast_wifi_mgr.h"
#include "hccast_dhcpd.h"
#include "hccast_net.h"

hccast_wifi_mgr_event_callback wifi_event_callback = NULL;
static hccast_wifi_mgr_p2p_state_callback g_p2p_user_state_cb = NULL;
static volatile int hostap_en = 0;
static volatile int station_en = 0;
static hccast_net_wifi_model_e g_wifi_model = HCCAST_NET_WIFI_NONE;
static hccast_net_wifi_model_e g_cur_wifi_model = HCCAST_NET_WIFI_NONE;
static pthread_mutex_t g_hostap_mutex = PTHREAD_MUTEX_INITIALIZER;
static int g_last_p2p_connect = 0;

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

    if (wifi_event_callback)
    {
        wifi_event_callback(HCCAST_WIFI_CONNECT_SSID, NULL, ssid);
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

extern int hccast_mira_get_stat(void);

/**
 * WiFi scan and retrieves the scan results within a timeout period.
 *
 * @param scan_res A pointer to a structure that will hold the scan results.
 * @param timeout The "timeout" parameter is the maximum time (in seconds) to wait for the scan to
 * complete. If the scan takes longer than the specified timeout, the function will return with the
 * current scan results. If the timeout is set to 0, the function will wait indefinitely until the scan
 * is complete or scan abort.If the timeout is set to < 0, timeout will use default value, equal hccast_wifi_mgr_scan.
 *
 * @return an integer value.
 */
int hccast_wifi_mgr_scan_timeout(hccast_wifi_scan_result_t *scan_res, int timeout)
{
    int ret = HCCAST_WIFI_ERR_NO_ERROR;
    int cnt = 0;
    int len = 0;
    int status = 0;
    int rescan = 1;
    struct timespec tv;
    struct timespec tv_last;

    char ifname[32] = {0};
    wifi_ctrl_get_p2p_ifname(ifname, sizeof(ifname));

    hccast_net_set_if_updown(ifname, HCCAST_NET_IF_UP);
RESCAN:
    clock_gettime(CLOCK_MONOTONIC, &tv_last);

    wifi_ctrl_set_scanning_by_user(true);

    if (wifi_event_callback)
    {
        wifi_event_callback(HCCAST_WIFI_SCAN, NULL, NULL);
    }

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
    else
    {
        int time_out = HCCAST_WIFI_SCAN_TIMEOUT;

        if (timeout >= 0)
        {
            time_out = timeout;
        }

#ifdef __linux__
#ifdef SUPPORT_MIRACAST
        if (hccast_mira_get_stat())
        {
            ret = wifi_ctrl_wait_scan_timeout(time_out);
            hccast_log(LL_NOTICE, "wifi_ctrl_wait_scan_timeout ret = %d.\n", ret);
            status = hccast_wifi_mgr_get_scan_status();
        }
        else
        {
            do
            {
                usleep(100 * 1000);
                status = hccast_wifi_mgr_get_scan_status();

                if (!wifi_ctrl_is_scanning())
                {
                    ret = HCCAST_WIFI_ERR_USER_ABORT;
                    hccast_log(LL_INFO, "user abort wifi scanning.\n");
                    goto EXIT;
                }
            }
            while (++cnt <= (time_out / 1) * 10 && status && wifi_ctrl_is_scanning());
        }
#else
        do
        {
            usleep(100 * 1000);
            status = hccast_wifi_mgr_get_scan_status();

            if (!wifi_ctrl_is_scanning())
            {
                ret = HCCAST_WIFI_ERR_USER_ABORT;
                hccast_log(LL_INFO, "user abort wifi scanning.\n");
                goto EXIT;
            }
        }
        while (++cnt <= (time_out / 1) * 10 && status && wifi_ctrl_is_scanning());
#endif // SUPPORT_MIRACAST
#else  // HC_RTOS
        do
        {
            usleep(100 * 1000);
            status = hccast_wifi_mgr_get_scan_status();

            if (!wifi_ctrl_is_scanning())
            {
                ret = HCCAST_WIFI_ERR_USER_ABORT;
                hccast_log(LL_INFO, "user abort wifi scanning.\n");
                goto EXIT;
            }
        }
        while (++cnt <= (time_out / 1) * 10 && status);
#endif // __linux__
    }

    if (1)
    {
        clock_gettime(CLOCK_MONOTONIC, &tv);
        ret = wifi_ctrl_get_aplist(scan_res);

        if (ret < 0)
        {
            hccast_log(LL_ERROR, "scan get ap list failed!\n");
            goto EXIT;
        }

        long diff = tv.tv_sec - tv_last.tv_sec;
        if (((abs(diff) < 3) || (scan_res->ap_num == 0)) && rescan == 1 && wifi_ctrl_is_scanning())
        {
            hccast_log(LL_NOTICE, "^^^^^ %ld To be rescan once time. ^^^^^\n", diff);
            rescan = 0;
            goto RESCAN;
        }

        if (wifi_event_callback)
        {
            wifi_event_callback(HCCAST_WIFI_SCAN_RESULT, NULL, scan_res);
        }
    }

EXIT:
    wifi_ctrl_set_scanning_by_user(false);
    wifi_ctrl_set_scan_duration(0);
    return ret;
}

/**
 * It scans for available APs and returns the result in the `wifi_ctrl_scan_result_t` structure
 *
 * @param scan_res: the scan result
 * @return < 0: failed, 0:success
 */
int hccast_wifi_mgr_scan(hccast_wifi_scan_result_t *scan_res)
{
    return hccast_wifi_mgr_scan_timeout(scan_res, -1);
}

int hccast_wifi_mgr_is_connecting(void)
{
    return wifi_ctrl_is_connecting();
}

int hccast_wifi_mgr_is_scanning(void)
{
    return wifi_ctrl_is_scanning();
}

int hccast_wifi_mgr_is_busy(void)
{
    return wifi_ctrl_is_busy();
}

/**
 * This function is called by the HCCast application to abort the current WiFi operation
 *
 * @return always HCCAST_WIFI_ERR_NO_ERROR.
 * @note: need to be used with hccast_wifi_mgr_op_reset
 */
int hccast_wifi_mgr_op_abort()
{
    wifi_ctrl_do_op_abort();
    return HCCAST_WIFI_ERR_NO_ERROR;
}

/**
 * It resets the wifi op stat for HCCAST_WIFI_STAT_IDLE.
 *
 * @return HCCAST_WIFI_ERR_NO_ERROR
 * @note: need to be used with hccast_wifi_mgr_op_abort
 */
int hccast_wifi_mgr_op_reset()
{
    wifi_ctrl_do_op_reset();
    return HCCAST_WIFI_ERR_NO_ERROR;
}

/**
 * connects to a WiFi access point with a timeout.
 *
 * @param ap_info A pointer to a structure containing information about the access point (AP) to
 * connect to. This structure likely includes fields such as the SSID (network name) and authentication
 * credentials (e.g., password).
 * @param timeout The timeout parameter is the maximum time in seconds that the function will wait
 * for the Wi-Fi connection to be established. If the connection is not established within this time,
 * the function will return an error.If the timeout is set to 0, the function will wait indefinitely until the connect
 * is complete or connect abort.If the timeout is set to < 0, timeout will use default value, equal hccast_wifi_mgr_connect.
 *
 * @return an integer value.
 */
int hccast_wifi_mgr_connect_timeout(const hccast_wifi_ap_info_t *ap_info, int timeout)
{
    int cnt = 0;
    int status = 0;
    int ret = HCCAST_WIFI_ERR_NO_ERROR;

    char ifname[32] = {0};
    wifi_ctrl_get_p2p_ifname(ifname, sizeof(ifname));

    hccast_net_set_if_updown(ifname, HCCAST_NET_IF_DOWN);
    wifi_ctrl_p2p_lock();
    wifi_ctrl_set_connecting_by_user(true);
    ret = wifi_ctrl_do_ap_connect(ap_info);

    if (ret < 0)
    {
        hccast_log(LL_ERROR, "connect failed!\n");
        wifi_ctrl_p2p_unlock();
        goto EXIT;
    }
    else
    {
        if (wifi_event_callback)
        {
            wifi_event_callback(HCCAST_WIFI_CONNECT, (void *)ap_info->ssid, NULL);
        }

        int time_out = HCCAST_WIFI_CONNECTING_TIMEOUT;

        if (timeout >= 0)
        {
            time_out = timeout;
        }

#ifdef __linux__
        ret = wifi_ctrl_wait_connect_timeout(time_out);
        wifi_ctrl_p2p_unlock();
        hccast_log(LL_INFO, "wifi_ctrl_wait_connect_timeout ret = %d.\n", ret);
        status = hccast_wifi_mgr_get_connect_status();

        if (!wifi_ctrl_is_connecting())
        {
            ret = HCCAST_WIFI_ERR_USER_ABORT;
            hccast_log(LL_INFO, "user abort wifi connecting.\n");
            goto EXIT;
        }

#else
        wifi_ctrl_p2p_unlock();
        do
        {
            usleep(100 * 1000);
            status = hccast_wifi_mgr_get_connect_status();

            if (!wifi_ctrl_is_connecting())
            {
                ret = HCCAST_WIFI_ERR_USER_ABORT;
                hccast_log(LL_INFO, "user abort wifi connecting.\n");
                goto EXIT;
            }
        }
        while (++cnt <= (time_out / 1) * 10 && !status);

#endif
    }

    ret = status;
    hccast_log(LL_INFO, "connect_status = %s.\n", status ? "connected" : "disconnect");
EXIT:
    hccast_net_set_if_updown(ifname, HCCAST_NET_IF_UP);
    wifi_ctrl_set_connecting_by_user(false);
    return ret;
}

/**
 * Used to connect to an AP.
 * @param ap_info: conn AP info
 * @return < 0: err (-2: wpas no run)
 * @return 0:failed, 1: success
 */
int hccast_wifi_mgr_connect(const hccast_wifi_ap_info_t *ap_info)
{
    hccast_wifi_mgr_disconnect_no_message();
    return hccast_wifi_mgr_connect_timeout(ap_info, -1);
}

/**
 * This function is used to disconnect AP, with cb message
 *
 * @return <0: failed; 0: success
 */
int hccast_wifi_mgr_disconnect()
{
    wifi_ctrl_set_disconnecting_by_user(true);
    wifi_ctrl_do_ap_disconnect();

    char ifname[32] = {0};
    wifi_ctrl_get_sta_ifname(ifname, sizeof(ifname));

    hccast_net_ifconfig(ifname, "0.0.0.0", NULL, NULL);

    if (wifi_event_callback)
    {
        wifi_event_callback(HCCAST_WIFI_DISCONNECT, NULL, NULL);
    }

    return HCCAST_WIFI_ERR_NO_ERROR;
}

/**
 *  This function is used to disconnect AP, without cb message
 *
 * @return 0
 */
int hccast_wifi_mgr_disconnect_no_message()
{
    wifi_ctrl_set_disconnecting_by_user(true);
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
        wifi_event_callback(HCCAST_WIFI_HOSTAP_OFFER, NULL, (void *)yiaddr);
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
        wifi_ctrl_do_op_abort();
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
        wifi_ctrl_do_op_reset();
#else
        hccast_wifi_mgr_hostap_enable();
#endif
    }

    if (ret == 0)
    {
        char ifname[32] = {0};
        wifi_ctrl_get_ap_ifname(ifname, sizeof(ifname));
        wifi_ctrl_set_p2p_rocs_interval(ifname, 100, 0);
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
        hccast_wifi_mgr_op_reset();
#else
        hccast_wifi_mgr_hostap_disenable();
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
        wifi_event_callback(HCCAST_WIFI_CONNECT_RESULT, NULL, in);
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
    }
#else
    wifi_ctrl_hostap_interface_enable(false);
    usleep(500);
    wifi_ctrl_hostap_interface_enable(true);
    usleep(500);
#endif
    char ifname[32] = {0};
    wifi_ctrl_get_ap_ifname(ifname, sizeof(ifname));
    wifi_ctrl_set_p2p_rocs_interval(ifname, 100, 0);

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
int hccast_wifi_mgr_hostap_disenable()
{
    int ret = 0;
#ifdef HC_RTOS
    if (1 == hostap_en)
    {
        pthread_mutex_lock(&g_hostap_mutex);
        hostap_en = 2;
        ret = wifi_ctrl_hostap_interface_enable(false);
        pthread_mutex_unlock(&g_hostap_mutex);
        return ret;
    }
#else
    ret = wifi_ctrl_hostap_interface_enable(false);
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

static void hccast_wifi_mgr_p2p_prepare_connecting(void)
{
    char sta_ifname[32] = {0};
    char p2p_ifname[32] = {0};
    char ap_ifname[32]  = {0};

    hccast_wifi_mgr_get_sta_ifname(sta_ifname, sizeof(sta_ifname));
    hccast_wifi_mgr_get_p2p_ifname(p2p_ifname, sizeof(p2p_ifname));
    hccast_wifi_mgr_get_ap_ifname(ap_ifname, sizeof(ap_ifname));

#ifdef HC_RTOS
	if (hccast_wifi_mgr_get_station_status())
#else
    if (hccast_wifi_mgr_get_connect_status())
#endif
    {
        hccast_net_ifconfig(sta_ifname, "129.0.0.1", "255.0.0.0", NULL);
        hccast_net_ifconfig(p2p_ifname, HCCAST_P2P_IP, NULL, NULL);
        hccast_wifi_mgr_udhcpc_stop();
        hccast_wifi_mgr_disconnect();
        return;
    }

#ifdef __linux__
    hccast_wifi_mgr_hostap_stop();
#else
    hccast_wifi_mgr_udhcpd_stop();
    hccast_wifi_mgr_hostap_disenable();
#endif

    hccast_net_ifconfig(ap_ifname, "129.0.0.1", "255.0.0.0", NULL);
    hccast_net_ifconfig(p2p_ifname, HCCAST_P2P_IP, NULL, NULL);
    g_last_p2p_connect = 1;
}

static void hccast_wifi_mgr_p2p_prepare_listen(void)
{
    char p2p_ifname[32] = {0};
    char ap_ifname[32]  = {0};

    if (g_last_p2p_connect)
    {
        hccast_wifi_mgr_get_p2p_ifname(p2p_ifname, sizeof(p2p_ifname));
        hccast_wifi_mgr_get_ap_ifname(ap_ifname, sizeof(ap_ifname));

#ifdef HC_RTOS
        if (!hccast_wifi_mgr_get_station_status() && hccast_wifi_mgr_get_hostap_status())
#else
		if (!hccast_wifi_mgr_get_connect_status())
#endif
        {
            hccast_wifi_mgr_get_p2p_ifname(p2p_ifname, sizeof(p2p_ifname));
            hccast_wifi_mgr_get_ap_ifname(ap_ifname, sizeof(ap_ifname));
            hccast_net_ifconfig(p2p_ifname, "128.0.0.1", "255.0.0.0", NULL);
            hccast_net_ifconfig(ap_ifname, HCCAST_HOSTAP_IP, HCCAST_HOSTAP_MASK, HCCAST_HOSTAP_GW);
            if (udhcpd)
            {
				hccast_wifi_mgr_udhcpd_stop();
				hccast_wifi_mgr_udhcpd_start();
            }
        }

        g_last_p2p_connect = 0;
    }
}

static hccast_wifi_event_e hccast_wifi_mgr_p2p_state_to_event(hccast_p2p_state_e state)
{
    switch (state)
    {
        case HCCAST_P2P_STATE_CONNECTING:
            return HCCAST_WIFI_P2P_CONNECTING;
        case HCCAST_P2P_STATE_CONNECTED:
            return HCCAST_WIFI_P2P_CONNECTED;
        case HCCAST_P2P_STATE_GOT_IP:
            return HCCAST_WIFI_P2P_GOT_IP;
        case HCCAST_P2P_STATE_DISCONNECTED:
            return HCCAST_WIFI_P2P_DISCONNECTED;
        case HCCAST_P2P_STATE_CONNECT_FAILED:
            return HCCAST_WIFI_P2P_CONNECT_FAILED;
        case HCCAST_P2P_STATE_SHOW_PIN:
            return HCCAST_WIFI_P2P_SHOW_PIN;
        default:
            return HCCAST_WIFI_NONE;
    }
}

void hccast_wifi_mgr_p2p_set_user_state_cb(hccast_wifi_mgr_p2p_state_callback cb)
{
    g_p2p_user_state_cb = cb;
}

static int hccast_wifi_mgr_p2p_notify(hccast_p2p_state_e state, bool manage_ap_sta)
{
    hccast_wifi_event_e event = hccast_wifi_mgr_p2p_state_to_event(state);
    int ret = 0;

    if (state == HCCAST_P2P_STATE_CONNECTING)
    {
        hccast_wifi_mgr_p2p_set_connect_stat(true);
    }
    else if (state == HCCAST_P2P_STATE_DISCONNECTED \
        || state == HCCAST_P2P_STATE_CONNECT_FAILED \
        || state == HCCAST_P2P_STATE_LISTEN)
    {
        hccast_wifi_mgr_p2p_set_connect_stat(false);
    }   

    // callback to upper application layer
    if (wifi_event_callback && event != HCCAST_WIFI_NONE)
    {
        wifi_event_callback(event, NULL, &state);
    }

    if (manage_ap_sta)
    {
        if (state == HCCAST_P2P_STATE_CONNECTING)
        {
            hccast_wifi_mgr_p2p_prepare_connecting();
        }
        else if (state == HCCAST_P2P_STATE_LISTEN)
        {
            hccast_wifi_mgr_p2p_prepare_listen();
        }
    }

    // callback to bearer module
    if (g_p2p_user_state_cb)
    {
        ret = g_p2p_user_state_cb(state);
    }

    return ret;
}

int hccast_wifi_mgr_p2p_state_bridge(hccast_p2p_state_e state)
{
    return hccast_wifi_mgr_p2p_notify(state, true);
}

int hccast_wifi_mgr_p2p_only_state_bridge(hccast_p2p_state_e state)
{
    return hccast_wifi_mgr_p2p_notify(state, false);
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
    return hccast_p2p_bearer_acquire(HCCAST_P2P_BEARER_OWNER_WIFI_MGR_API_COMPAT, p2p_param);
}

/**
 * It un-initializes the p2p_ctrl module.
 *
 * @return The return value is the return value of the function p2p_ctrl_uninit().
 */
int hccast_wifi_mgr_p2p_uninit()
{
    return hccast_p2p_bearer_release(HCCAST_P2P_BEARER_OWNER_WIFI_MGR_API_COMPAT);
}

/**
 * > Initialize the P2P device
 *
 * @return The return value of bearer device preparation.
 */
void hccast_wifi_mgr_p2p_device_init()
{
    hccast_p2p_bearer_device_prepare(HCCAST_P2P_BEARER_OWNER_WIFI_MGR_API_COMPAT);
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
    return hccast_p2p_bearer_set_enable(HCCAST_P2P_BEARER_OWNER_WIFI_MGR_API_COMPAT, enable);
}

/**
 *  get p2p device enable status
 */
bool hccast_wifi_mgr_p2p_get_enable()
{
    return p2p_ctrl_get_enable();
}

/**
 * It returns the IP address of the device.
 *
 * @return The IP address of the device.
 */
unsigned int hccast_wifi_mgr_p2p_get_ip()
{
    return p2p_ctrl_get_device_ip();
}

const char *hccast_wifi_mgr_p2p_get_peer_device_name(void)
{
    return p2p_ctrl_get_peer_device_name();
}

const char *hccast_wifi_mgr_p2p_get_peer_mac(void)
{
    return p2p_ctrl_get_peer_mac();
}

const char *hccast_wifi_mgr_p2p_get_peer_device_addr(void)
{
    return p2p_ctrl_get_peer_dev_addr();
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

/**
 * It returns the connection status of the P2P connection.
 */
int hccast_wifi_mgr_p2p_get_connect_stat()
{
    return p2p_ctrl_get_connect_stat();
}

/**
 * It sets the connection status of the P2P connection.
 *
 * @param stat true if connected, false if not connected
 */
int hccast_wifi_mgr_p2p_set_connect_stat(bool stat)
{
    return p2p_ctrl_set_connect_stat(stat);
}

/**
 * get the wifi is currently connecting flag
 */
int hccast_wifi_mgr_get_wifi_is_connecting()
{
    return wifi_ctrl_is_connecting();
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

    hccast_wifi_mgr_op_reset();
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

    hccast_wifi_mgr_op_reset();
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

int hccast_wifi_mgr_p2p_set_connect_method(hccast_p2p_connect_method_e method)
{
    return p2p_ctrl_set_connect_method((int)method);
}

hccast_p2p_connect_method_e hccast_wifi_mgr_p2p_get_connect_method(void)
{
    return (hccast_p2p_connect_method_e)p2p_ctrl_get_connect_method();
}

int hccast_wifi_mgr_p2p_set_pin(const char *pin)
{
    return p2p_ctrl_set_pin(pin);
}

int hccast_wifi_mgr_p2p_get_group_list(hccast_wifi_p2p_group_list_t *out)
{
    p2p_network_list_st list;
    int i;

    if (!out)
        return HCCAST_WIFI_ERR_CMD_PARAMS_ERROR;

    memset(out, 0, sizeof(*out));
    if (p2p_ctrl_get_network_list(&list) != HCCAST_WIFI_ERR_NO_ERROR)
        return HCCAST_WIFI_ERR_CMD_RUN_FAILED;

    for (i = 0; i < P2P_MAX_NETWORK_LIST
                && out->num < HCCAST_WIFI_P2P_GROUP_MAX; i++)
    {
        if (!list.network[i].bssid[0])
            continue;
        snprintf(out->group[out->num].bssid, sizeof(out->group[out->num].bssid),
                 "%s", list.network[i].bssid);
        snprintf(out->group[out->num].mac, sizeof(out->group[out->num].mac),
                 "%s", list.network[i].mac);
        snprintf(out->group[out->num].ssid, sizeof(out->group[out->num].ssid),
                 "%s", list.network[i].ssid);
        snprintf(out->group[out->num].psk, sizeof(out->group[out->num].psk),
                 "%s", list.network[i].psk);
        snprintf(out->group[out->num].pairwise, sizeof(out->group[out->num].pairwise),
                 "%s", list.network[i].pairwise);
        out->group[out->num].lastTime = (unsigned int)list.network[i].last_time;
        out->num++;
    }
    return HCCAST_WIFI_ERR_NO_ERROR;
}

int hccast_wifi_mgr_p2p_restore_group_list(const hccast_wifi_p2p_group_list_t *in)
{
    p2p_network_list_st list;
    int i;

    if (!in)
        return HCCAST_WIFI_ERR_CMD_PARAMS_ERROR;

    memset(&list, 0, sizeof(list));
    for (i = 0; i < in->num && i < P2P_MAX_NETWORK_LIST; i++)
    {
        snprintf(list.network[i].bssid, sizeof(list.network[i].bssid),
                 "%s", in->group[i].bssid);
        snprintf(list.network[i].mac, sizeof(list.network[i].mac),
                 "%s", in->group[i].mac);
        snprintf(list.network[i].ssid, sizeof(list.network[i].ssid),
                 "%s", in->group[i].ssid);
        snprintf(list.network[i].psk, sizeof(list.network[i].psk),
                 "%s", in->group[i].psk);
        snprintf(list.network[i].pairwise, sizeof(list.network[i].pairwise),
                 "%s", in->group[i].pairwise);
        list.network[i].last_time = in->group[i].lastTime;
    }
    return p2p_ctrl_restore_network_list(&list);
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

int hccast_wifi_wpa_start_p2p_only(void)
{
#if defined(HC_RTOS) && defined(WIFI_RTL_SUPPORT)
    if (hccast_wifi_mgr_get_wifi_model() == HCCAST_NET_WIFI_8733BU)
    {
        return wifi_ctrl_wpas_p2p_only_thread_start();
    }
#endif
    return HCCAST_WIFI_ERR_CMD_PARAMS_ERROR;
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
