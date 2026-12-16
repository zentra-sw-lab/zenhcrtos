#include <errno.h>
#include <string.h>
#include <stdio.h>
#include <stddef.h>
#include <stdlib.h>
#include <stdbool.h>
#include <time.h>
#include <unistd.h>
#include <wpa_ctrl.h>
#include <pthread.h>

#ifdef __linux__
    #include <fcntl.h>
    #include <sys/prctl.h>
#endif

#include "hccast_net.h"
#include "hccast_wifi_mgr.h"
#include "hccast_wifi_ctrl.h"
#include "hccast_p2p_ctrl.h"
#include "hccast_mira.h"
#include "hccast_log.h"

#ifdef WIFI_ECR_SUPPORT

static pthread_t g_p2p_tid = 0;
static pthread_t g_hostap_tid = 0;
static int g_p2p_thread_ret = 0;
static int g_hostap_thread_ret = 0;
static bool g_hostap_acs_en = false;

int wifi_ctrl_wpas_ecr_set_scan_duration(int duration)
{
    char cmd[256] = {0};
    char ifname[32] = {0};
    char reply[1024] = {0};
    int ret = HCCAST_WIFI_ERR_NO_ERROR;
    unsigned int len = sizeof(reply) - 1;

    if (duration < 0)
    {
        hccast_log(LL_ERROR, "param error!\n");
        ret = HCCAST_WIFI_ERR_CMD_PARAMS_ERROR;
        return ret;
    }
    wifi_ctrl_get_p2p_ifname(ifname, sizeof(ifname));

    sprintf(cmd, "SET scan_duration %d", duration);
    ret = wifi_ctrl_run_cmd(ifname, HCCAST_WIFI_MODE_STA, cmd, reply, &len);

    if (ret < 0 || len == 0)
    {
        hccast_log(LL_ERROR, "%s run error!\n", cmd);
    }

    return ret;
}

int wifi_ctrl_wpas_ecr_hostap_interface_enable(bool enable)
{
    char ifname[32] = {0};
    char reply[1024] = {0};
    int ret = HCCAST_WIFI_ERR_NO_ERROR;
    unsigned int len = sizeof(reply) - 1;

    if (enable && g_hostap_acs_en)
    {
        wifi_ctrl_acs_lock();
        wifi_ctrl_set_wait_ap_acs_en(true);
        wifi_ctrl_acs_unlock();
    }

    wifi_ctrl_get_ap_ifname(ifname, sizeof(ifname));
    ret = wifi_ctrl_run_cmd(ifname, HCCAST_WIFI_MODE_STA, enable ? "ENABLE_NETWORK 0" : "DISABLE_NETWORK 0", reply, &len);
    if (ret < 0 || len == 0)
    {
        if (enable && g_hostap_acs_en)
        {
            wifi_ctrl_acs_lock();
            wifi_ctrl_set_wait_ap_acs_en(false);
            wifi_ctrl_acs_unlock();
        }
        hccast_log(LL_ERROR, "ret = %d, reply: %s\n", ret, reply);
        return ret;
    }

    return ret;
}

int wifi_ctrl_wpas_ecr_hostap_get_status(hccast_wifi_hostap_status_result_t *result)
{
    char val[64]     = {0};
    char ifname[32]  = {0};
    char reply[1024] = {0};
    int ret          = HCCAST_WIFI_ERR_NO_ERROR;
    int val_tmp      = 0;
    unsigned int len = sizeof(reply) - 1;

    if (NULL == result)
    {
        hccast_log(LL_ERROR, "param error!\n");
        ret = HCCAST_WIFI_ERR_CMD_PARAMS_ERROR;
        return ret;
    }
    wifi_ctrl_get_ap_ifname(ifname, sizeof(ifname));

    ret = wifi_ctrl_run_cmd(ifname, HCCAST_WIFI_MODE_STA, "STATUS", reply, &len);
    if (ret < 0 || len == 0)
    {
        hccast_log(LL_ERROR, "ret = %d, reply: %s\n", ret, reply);
        return ret;
    }

    result_get(reply, "\n", "state", result->status, sizeof(result->status));
    result_get(reply, "\n", "ssid", result->ssid, sizeof(result->ssid));

    if (result_get(reply, "\n", "freq", val, sizeof(val)) == 0)
    {
        val_tmp = strtol(val, NULL, 10);
        result->channel = (FREQ_TO_CHANNEL(val_tmp)+1);
    }

    if (result_get(reply, "\n", "sta_num", val, sizeof(val)) == 0)
    {
        result->num_sta = strtol(val, NULL, 10);
    }

    return ret;
}

int wifi_ctrl_wpas_ecr_hostap_get_sta_num(void)
{
    static int num = 0;
    hccast_wifi_hostap_status_result_t hostap_result;
    memset(&hostap_result, 0, sizeof(hccast_wifi_hostap_status_result_t));

    if (wifi_ctrl_wpas_ecr_hostap_get_status(&hostap_result) == 0)
    {
        num = hostap_result.num_sta;
    }

    return num;
}

static int wifi_ctrl_hostap_set_pwd(const char *pwd)
{
    char cmd[128] = {0};
    char ifname[32] = {0};
    char reply[1024] = {0};
    int ret = HCCAST_WIFI_ERR_NO_ERROR;
    unsigned int len = sizeof(reply) - 1;

    if (NULL == pwd)
    {
        hccast_log(LL_ERROR, "param error!\n");
        ret = HCCAST_WIFI_ERR_CMD_PARAMS_ERROR;
        return ret;
    }
    wifi_ctrl_get_ap_ifname(ifname, sizeof(ifname));

    if (strlen(pwd) >= 8)
    {
        snprintf(cmd, sizeof(cmd), "SET_NETWORK 0 pairwise CCMP");
        ret = wifi_ctrl_run_cmd(ifname, HCCAST_WIFI_MODE_STA, cmd, reply, &len);
        if (ret < 0 || len == 0)
        {
            hccast_log(LL_ERROR, "ret = %d, reply: %s\n", ret, reply);
            return ret;
        }

        snprintf(cmd, sizeof(cmd), "SET_NETWORK 0 group CCMP");
        ret = wifi_ctrl_run_cmd(ifname, HCCAST_WIFI_MODE_STA, cmd, reply, &len);
        if (ret < 0 || len == 0)
        {
            hccast_log(LL_ERROR, "ret = %d, reply: %s\n", ret, reply);
            return ret;
        }

        snprintf(cmd, sizeof(cmd), "SET_NETWORK 0 key_mgmt WPA-PSK");
        ret = wifi_ctrl_run_cmd(ifname, HCCAST_WIFI_MODE_STA, cmd, reply, &len);
        if (ret < 0 || len == 0)
        {
            hccast_log(LL_ERROR, "ret = %d, reply: %s\n", ret, reply);
            return ret;
        }

        snprintf(cmd, sizeof(cmd), "SET_NETWORK 0 psk \"%s\"",pwd);
        ret = wifi_ctrl_run_cmd(ifname, HCCAST_WIFI_MODE_STA, cmd, reply, &len);
        if (ret < 0 || len == 0)
        {
            hccast_log(LL_ERROR, "ret = %d, reply: %s\n", ret, reply);
            return ret;
        }
    }
    else if (strlen(pwd) > 0 && strlen(pwd) < 8)
    {
        // nothing
    }
    else
    {
        snprintf(cmd, sizeof(cmd), "SET_NETWORK 0 pairwise NONE");
        ret = wifi_ctrl_run_cmd(ifname, HCCAST_WIFI_MODE_STA, cmd, reply, &len);
        if (ret < 0 || len == 0)
        {
            hccast_log(LL_ERROR, "ret = %d, reply: %s\n", ret, reply);
            return ret;
        }

        snprintf(cmd, sizeof(cmd), "SET_NETWORK 0 group GTK_NOT_USED");
        ret = wifi_ctrl_run_cmd(ifname, HCCAST_WIFI_MODE_STA, cmd, reply, &len);
        if (ret < 0 || len == 0)
        {
            hccast_log(LL_ERROR, "ret = %d, reply: %s\n", ret, reply);
            return ret;
        }

        snprintf(cmd, sizeof(cmd), "SET_NETWORK 0 key_mgmt NONE");
        ret = wifi_ctrl_run_cmd(ifname, HCCAST_WIFI_MODE_STA, cmd, reply, &len);
        if (ret < 0 || len == 0)
        {
            hccast_log(LL_ERROR, "ret = %d, reply: %s\n", ret, reply);
            return ret;
        }

        snprintf(cmd, sizeof(cmd), "SET_NETWORK 0 pairwise NONE");
        ret = wifi_ctrl_run_cmd(ifname, HCCAST_WIFI_MODE_STA, cmd, reply, &len);
        if (ret < 0 || len == 0)
        {
            hccast_log(LL_ERROR, "ret = %d, reply: %s\n", ret, reply);
            return ret;
        }
    }

    return ret;
}

int wifi_ctrl_wpas_ecr_hostap_set_conf(hccast_wifi_hostap_conf_t *conf)
{
    char cmd[128] = {0};
    char ifname[32] = {0};
    char reply[1024] = {0};
    int channel = 0;
    int mode_5G = 0;
    int ret = HCCAST_WIFI_ERR_NO_ERROR;
    unsigned int len = sizeof(reply) - 1;

    if (NULL == conf)
    {
        hccast_log(LL_ERROR, "param error!\n");
        ret = HCCAST_WIFI_ERR_CMD_PARAMS_ERROR;
        return ret;
    }
    wifi_ctrl_get_ap_ifname(ifname, sizeof(ifname));

    snprintf(cmd, sizeof(cmd), "REMOVE_NETWORK all");
    ret = wifi_ctrl_run_cmd(ifname, HCCAST_WIFI_MODE_STA, cmd, reply, &len);
    if (ret < 0 || len == 0)
    {
        hccast_log(LL_ERROR, "ret = %d, reply: %s\n", ret, reply);
        return ret;
    }
    snprintf(cmd, sizeof(cmd), "ADD_NETWORK");
    ret = wifi_ctrl_run_cmd(ifname, HCCAST_WIFI_MODE_STA, cmd, reply, &len);
    if (ret < 0 || len == 0)
    {
        hccast_log(LL_ERROR, "ret = %d, reply: %s\n", ret, reply);
        return ret;
    }
    
    snprintf(cmd, sizeof(cmd), "SET_NETWORK 0 mode 2");
    ret = wifi_ctrl_run_cmd(ifname, HCCAST_WIFI_MODE_STA, cmd, reply, &len);
    if (ret < 0 || len == 0)
    {
        hccast_log(LL_ERROR, "ret = %d, reply: %s\n", ret, reply);
        return ret;
    }

    if (strlen(conf->ssid) > 0)
    {
        snprintf(cmd, sizeof(cmd), "SET_NETWORK 0 ssid \"%s\"", conf->ssid);
        ret = wifi_ctrl_run_cmd(ifname, HCCAST_WIFI_MODE_STA, cmd, reply, &len);
        if (ret < 0 || len == 0)
        {
            hccast_log(LL_ERROR, "ret = %d, reply: %s\n", ret, reply);
            return ret;
        }
    }

    switch (conf->mode)
    {
        case HCCAST_WIFI_FREQ_MODE_NONE:
            break;
        case HCCAST_WIFI_FREQ_MODE_5G:
        {
            mode_5G = 1;
            snprintf(cmd, sizeof(cmd), "SET hw_mode a");
            ret = wifi_ctrl_run_cmd(ifname, HCCAST_WIFI_MODE_HOSTAP, cmd, reply, &len);
            if (ret < 0 || len == 0)
            {
                hccast_log(LL_ERROR, "ret = %d, reply: %s\n", ret, reply);
                return ret;
            }

            if (conf->channel == 165 || conf->channel == 48)
            {
                snprintf(cmd, sizeof(cmd), "SET ht_capab [SHORT-GI-20][HT20-ONLY]"); // [HT20-ONLY]: define custom field.
            }
            else
            {
                snprintf(cmd, sizeof(cmd), "SET ht_capab [SHORT-GI-20][SHORT-GI-40][HT40+]");
            }
            ret = wifi_ctrl_run_cmd(ifname, HCCAST_WIFI_MODE_HOSTAP, cmd, reply, &len);
            if (ret < 0 || len == 0)
            {
                hccast_log(LL_ERROR, "ret = %d, reply: %s\n", ret, reply);
                return ret;
            }

            channel = 36;
            break;
        }
        /*
        case HCCAST_WIFI_FREQ_MODE_60G:
        {
            snprintf(cmd, sizeof(cmd), "SET hw_mode ad");
            ret = wifi_ctrl_run_cmd(ifname, HCCAST_WIFI_MODE_HOSTAP, cmd, reply, &len);
            if (ret < 0 || len == 0)
            {
                ret = -1;
                hccast_log(LL_ERROR, "ret = %d, reply: %s\n", ret, reply);
                return ret
            }

            channel = 3;
            ht_capab = 1;
            break;
        }
        */
        case HCCAST_WIFI_FREQ_MODE_24G:
        default:
        {
            channel = 6;
        }
    }

    if (conf->channel >= 1)
    {
        snprintf(cmd, sizeof(cmd), "SET_NETWORK 0 frequency %d", CHANNEL_TO_FREQ(conf->channel));
        ret = wifi_ctrl_run_cmd(ifname, HCCAST_WIFI_MODE_STA, cmd, reply, &len);
        if (ret < 0 || len == 0)
        {
            hccast_log(LL_ERROR, "ret = %d, reply: %s\n", ret, reply);
            return ret;
        }
    }
    else // channel == 0
    {
        ret = wifi_ctrl_run_cmd(ifname, HCCAST_WIFI_MODE_STA, "SET_NETWORK 0 acs 1", reply, &len);
        if (ret < 0 || len == 0)
        {
            hccast_log(LL_ERROR, "ret = %d, reply: %s\n", ret, reply);
            return ret;
        }
        g_hostap_acs_en = true;
    }

    wifi_ctrl_hostap_set_pwd(conf->pwd);
    ret = wifi_ctrl_run_cmd(ifname, HCCAST_WIFI_MODE_STA, "SELECT_NETWORK 0", reply, &len);
    if (ret < 0 || len == 0)
    {
        hccast_log(LL_ERROR, "ret = %d, reply: %s\n", ret, reply);
        return ret;
    }

    if (g_hostap_acs_en)
    {
        wifi_ctrl_acs_lock();
        wifi_ctrl_set_wait_ap_acs_en(true);
        wifi_ctrl_acs_unlock();
    }

    ret = wifi_ctrl_run_cmd(ifname, HCCAST_WIFI_MODE_STA, "ENABLE_NETWORK 0", reply, &len);
    if (ret < 0 || len == 0)
    {
        if (g_hostap_acs_en)
        {
            wifi_ctrl_acs_lock();
            wifi_ctrl_set_wait_ap_acs_en(false);
            wifi_ctrl_acs_unlock();
        }
        hccast_log(LL_ERROR, "ret = %d, reply: %s\n", ret, reply);
        return ret;
    }

    return ret;
}

int wifi_ctrl_wpas_ecr_hostap_switch_mode(hccast_wifi_freq_mode_e mode)
{
    char cmd[128] = {0};
    char ifname[32] = {0};
    char reply[1024] = {0};
    int channel = 0;
    int set_freq = 0;
    int ret = HCCAST_WIFI_ERR_NO_ERROR;
    unsigned int len = sizeof(reply) - 1;

    channel = 1;
    if (channel > 0 && channel <= 14)
    {
        mode = HCCAST_WIFI_FREQ_MODE_24G;
    }
    wifi_ctrl_get_ap_ifname(ifname, sizeof(ifname));

    set_freq = CHANNEL_TO_FREQ(channel);
    hccast_log(LL_INFO, "channel = %d, mode: %d set_freq = %d\n", channel, mode, set_freq);

    ret = wifi_ctrl_run_cmd(ifname, HCCAST_WIFI_MODE_STA, "DISABLE_NETWORK 0", reply, &len);
    if (ret < 0 || len == 0)
    {
        hccast_log(LL_ERROR, "ret = %d, reply: %s\n", ret, reply);
        return ret;
    }

    snprintf(cmd, sizeof(cmd), "SET_NETWORK 0 frequency %d", set_freq);
    ret = wifi_ctrl_run_cmd(ifname, HCCAST_WIFI_MODE_STA, cmd, reply, &len);
    if (ret < 0 || len == 0)
    {
        hccast_log(LL_ERROR, "ret = %d, reply: %s\n", ret, reply);
        return ret;
    }
    #if 0
    snprintf(cmd, sizeof(cmd), "SET_NETWORK 0 mode 2");
    ret = wifi_ctrl_run_cmd(ifname, HCCAST_WIFI_MODE_STA, cmd, reply, &len);
    if (ret < 0 || len == 0)
    {
        hccast_log(LL_ERROR, "ret = %d, reply: %s\n", ret, reply);
        return ret;
    }
    #endif

    if (g_hostap_acs_en)
    {
        wifi_ctrl_acs_lock();
        wifi_ctrl_set_wait_ap_acs_en(true);
        wifi_ctrl_acs_unlock();
    }

    ret = wifi_ctrl_run_cmd(ifname, HCCAST_WIFI_MODE_STA, "ENABLE_NETWORK 0", reply, &len);
    if (ret < 0 || len == 0)
    {
        if (g_hostap_acs_en)
        {
            wifi_ctrl_acs_lock();
            wifi_ctrl_set_wait_ap_acs_en(false);
            wifi_ctrl_acs_unlock();
        }
        hccast_log(LL_ERROR, "ret = %d, reply: %s\n", ret, reply);
        return ret;
    }

    return ret;
}

int wifi_ctrl_wpas_ecr_hostap_switch_mode_ex(hccast_wifi_freq_mode_e mode, int channel, int flag)
{
    char cmd[128] = {0};
    char ifname[32] = {0};
    char reply[1024] = {0};
    int set_freq = 0;
    int ret = HCCAST_WIFI_ERR_NO_ERROR;
    unsigned int len = sizeof(reply) - 1;

    if (channel > 0 && channel <= 14)
    {
        mode = HCCAST_WIFI_FREQ_MODE_24G;
    }

    wifi_ctrl_get_ap_ifname(ifname, sizeof(ifname));
    set_freq = CHANNEL_TO_FREQ(channel);
    hccast_log(LL_INFO, "channel = %d, mode: %d set_freq = %d\n", channel, mode, set_freq);
    
    ret = wifi_ctrl_run_cmd(ifname, HCCAST_WIFI_MODE_STA, "DISABLE_NETWORK 0", reply, &len);
    if (ret < 0 || len == 0)
    {
        hccast_log(LL_ERROR, "ret = %d, reply: %s\n", ret, reply);
        return ret;
    }

    snprintf(cmd, sizeof(cmd), "SET_NETWORK 0 mode 2");
    ret = wifi_ctrl_run_cmd(ifname, HCCAST_WIFI_MODE_STA, cmd, reply, &len);
    if (ret < 0 || len == 0)
    {
        hccast_log(LL_ERROR, "ret = %d, reply: %s\n", ret, reply);
        return ret;
    }

    snprintf(cmd, sizeof(cmd), "SET_NETWORK 0 frequency %d", set_freq);
    ret = wifi_ctrl_run_cmd(ifname, HCCAST_WIFI_MODE_STA, cmd, reply, &len);
    if (ret < 0 || len == 0)
    {
        hccast_log(LL_ERROR, "ret = %d, reply: %s\n", ret, reply);
        return ret;
    }

    if (g_hostap_acs_en)
    {
        wifi_ctrl_acs_lock();
        wifi_ctrl_set_wait_ap_acs_en(true);
        wifi_ctrl_acs_unlock();
    }

    ret = wifi_ctrl_run_cmd(ifname, HCCAST_WIFI_MODE_STA, "ENABLE_NETWORK 0", reply, &len);
    if (ret < 0 || len == 0)
    {
        if (g_hostap_acs_en)
        {
            wifi_ctrl_acs_lock();
            wifi_ctrl_set_wait_ap_acs_en(false);
            wifi_ctrl_acs_unlock();
        }
        hccast_log(LL_ERROR, "ret = %d, reply: %s\n", ret, reply);
        return ret;
    }

    return ret;
}

int wifi_ctrl_wpas_ecr_hostap_switch_channel(int channel)
{
    char cmd[128] = {0};
    char ifname[32] = {0};
    char reply[1024] = {0};
    int set_freq = 0;
    int ret = HCCAST_WIFI_ERR_NO_ERROR;
    int mode = HCCAST_WIFI_FREQ_MODE_NONE;
    unsigned int len = sizeof(reply) - 1;

    if (channel > 0 && channel <= 14)
    {
        mode = HCCAST_WIFI_FREQ_MODE_24G;
    }

    wifi_ctrl_get_ap_ifname(ifname, sizeof(ifname));
    set_freq = CHANNEL_TO_FREQ(channel);
    hccast_log(LL_INFO, "channel = %d, mode: %d set_freq = %d\n", channel, mode, set_freq);
    
    ret = wifi_ctrl_run_cmd(ifname, HCCAST_WIFI_MODE_STA, "DISABLE_NETWORK 0", reply, &len);
    if (ret < 0 || len == 0)
    {
        hccast_log(LL_ERROR, "ret = %d, reply: %s\n", ret, reply);
        return ret;
    }

    snprintf(cmd, sizeof(cmd), "SET_NETWORK 0 frequency %d", set_freq);
    ret = wifi_ctrl_run_cmd(ifname, HCCAST_WIFI_MODE_STA, cmd, reply, &len);
    if (ret < 0 || len == 0)
    {
        hccast_log(LL_ERROR, "ret = %d, reply: %s\n", ret, reply);
        return ret;
    }

    if (g_hostap_acs_en)
    {
        wifi_ctrl_acs_lock();
        wifi_ctrl_set_wait_ap_acs_en(true);
        wifi_ctrl_acs_unlock();
    }

    ret = wifi_ctrl_run_cmd(ifname, HCCAST_WIFI_MODE_STA, "ENABLE_NETWORK 0", reply, &len);
    if (ret < 0 || len == 0)
    {
        if (g_hostap_acs_en)
        {
            wifi_ctrl_acs_lock();
            wifi_ctrl_set_wait_ap_acs_en(false);
            wifi_ctrl_acs_unlock();
        }
        hccast_log(LL_ERROR, "ret = %d, reply: %s\n", ret, reply);
        return ret;
    }

    return ret;
}

#ifdef HC_RTOS
extern int wpa_supplicant_main(int argc, char *argv[]);
int eloop_is_run(void);

static void *wifi_hostap_thread(void *args)
{
    optind = 0;
    opterr = 0;
    optopt = 0;
    char port1[16] = {0};
    char port2[16] = {0};
    char port3[16] = {0};
    char port4[16] = {0};
    int i =0;
    int *ret = (int *) args;

    sprintf(port1, "%d", WPA_CTRL_P2P_IFACE_PORT);
    sprintf(port2, "%d", WPA_NETLINK_P2P_IFACE_PORT_OUT);
    sprintf(port3, "%d", WPA_CTRL_IFACE_PORT);
    sprintf(port4, "%d", WPA_NETLINK_HOSTAPD_IFACE_PORT_OUT);

    // start hostapd wpa.
    // wpa_supplicant -H -i p2p0 -x 9890 -X 9883 Dwext -c /etc/wpa_supplicant.conf -C /var/run/wpa_supplican -N -i wlan0 -x 9877 -X 9885 -c /etc/wpa_supplicant.conf -C /var/run/wpa_supplican
    char *argv[40];
    argv[i++] = "wpa_supplicant";
    argv[i++] = "-H";
    argv[i++] = "-i";
    argv[i++] = "p2p0";
    argv[i++] = "-x";
    argv[i++] = port1;
    argv[i++] = "-X";
    argv[i++] = port2;
    argv[i++] = "-Dwext";
    argv[i++] = "-c";
    argv[i++] = "/etc/wpa_supplicant.conf";
    argv[i++] = "-C";
    argv[i++] = "/var/run/wpa_supplicant";
    argv[i++] = "-N";
    argv[i++] = "-i";
    argv[i++] = "wlan0";
    argv[i++] = "-x";
    argv[i++] = port3;
    argv[i++] = "-X";
    argv[i++] = port4;
    argv[i++] = "-c";
    argv[i++] = "/etc/wpa_supplicant.conf";
    argv[i++] = "-C";
    argv[i++] = "/var/run/wpa_supplicant";
    argv[i++] = NULL;
    printf("[%s][%d]\n",__FUNCTION__,__LINE__);
    wpa_supplicant_main(i-1, argv);

    if (ret != NULL)
    {
        *ret = -1;
    }

    hccast_log(LL_NOTICE, "^^^^^^^^^^^^^^%s %d exit^^^^^^^^^^^^\n", __func__, __LINE__);
    return NULL;
}

/**
 * It starts the hostap thread
 *
 * @return The return value is the thread ID of success, failed < 0.
 * @note: only use for hcrtos
 */
int wifi_ctrl_wpas_ecr_hostap_thread_start(hccast_wifi_hostap_conf_t *conf)
{
    pthread_attr_t attr;
    int stack_size = 64 * 1024;
    int ret = HCCAST_WIFI_ERR_NO_ERROR;
    hccast_wifi_hostap_status_result_t result;

    if (g_hostap_tid > 0)
    {
        hccast_log(LL_WARNING, "%s() has been started\n", __func__);
        return HCCAST_WIFI_ERR_INITTED;
    }

    ret = pthread_attr_init(&attr);
    if (ret < 0)
    {
        hccast_log(LL_ERROR, "%s pthread_attr_init error.\n", __func__);
        return ret;
    }

    ret = pthread_attr_setstacksize(&attr, stack_size);
    if (ret != 0)
    {
        hccast_log(LL_ERROR, "%s pthread_attr_setstacksize error.\n", __func__);
        return ret;
    }

    g_hostap_thread_ret = 0;
    ret = pthread_create(&g_hostap_tid, &attr, wifi_hostap_thread, &g_hostap_thread_ret);
    if (ret != 0)
    {
        hccast_log(LL_ERROR, "%s pthread_create error.\n", __func__);
        return ret;
    }

    while (1)
    {
        if (g_hostap_thread_ret != 0)
        {
            hccast_log(LL_ERROR, "wifi_ctrl_hostapd_thread_start failed\n");
            g_hostap_tid = 0;
            return HCCAST_WIFI_ERR_CMD_WPAS_OPEN_FAILED;
        }

        if (eloop_is_run() == 1)
        {
            hccast_log(LL_NOTICE, "wifi_ctrl_hostapd_thread_start ok\n");
            break;
        }

        usleep(100 * 1000);
    }

    wifi_ctrl_do_op_reset();
    p2p_ctrl_device_abort_scan();

    wifi_ctrl_wpas_ecr_hostap_set_conf(conf);

    return ret;
}

static int wifi_ctrl_hostap_terminate(void)
{
    char ifname[32] = {0};
    char reply[1024] = {0};
    int ret = HCCAST_WIFI_ERR_NO_ERROR;
    unsigned int len = sizeof(reply) - 1;

    wifi_ctrl_get_ap_ifname(ifname, sizeof(ifname));
    ret = wifi_ctrl_run_cmd(ifname, HCCAST_WIFI_MODE_STA, "TERMINATE", reply, &len);
    if (ret < 0 || len == 0)
    {
        hccast_log(LL_ERROR, "ret = %d, reply: %s\n", ret, reply);
        return ret;
    }
    return ret;
}

int wifi_ctrl_wpas_ecr_hostap_thread_stop(void)
{
    if (g_hostap_acs_en)
    {
        wifi_ctrl_wpas_uninit();
    }
    wifi_ctrl_hostap_terminate();
    if (g_hostap_tid > 0)
    {
        pthread_join(g_hostap_tid, NULL);
    }
    g_hostap_tid = 0;
    g_hostap_thread_ret = 0;

    return HCCAST_WIFI_ERR_NO_ERROR;
}

static void *wifi_p2p_thread(void *args)
{
    optind = 0;
    opterr = 0;
    optopt = 0;
    char port1[16] = {0};
    char port2[16] = {0};
    char port3[16] = {0};
    char port4[16] = {0};
    int i =0;
    int *ret = (int *)args;

    sprintf(port1, "%d", WPA_CTRL_P2P_IFACE_PORT);
    sprintf(port2, "%d", WPA_NETLINK_P2P_IFACE_PORT_OUT);
    sprintf(port3, "%d", WPA_CTRL_IFACE_PORT);
    sprintf(port4, "%d", WPA_NETLINK_HOSTAPD_IFACE_PORT_OUT);

    //start sta and p2p2 wpa.
    //wpa_supplicant -N -i wlan0 -x 9890 -X 9883 -c /etc/wpa_supplicant.conf -C /var/run/wpa_supplicant
    char *argv[40];
    argv[i++] = "wpa_supplicant";
    argv[i++] = "-H";
    argv[i++] = "-i";
    argv[i++] = "p2p0";
    argv[i++] = "-x";
    argv[i++] = port1;
    argv[i++] = "-X";
    argv[i++] = port2;
    argv[i++] = "-Dwext";
    argv[i++] = "-c";
    argv[i++] = "/etc/wpa_supplicant.conf";
    argv[i++] = "-C";
    argv[i++] = "/var/run/wpa_supplicant";
    argv[i++] = "-N";
    argv[i++] = "-i";
    argv[i++] = "wlan0";
    argv[i++] = "-x";
    argv[i++] = port3;
    argv[i++] = "-X";
    argv[i++] = port4;
    argv[i++] = "-c";
    argv[i++] = "/etc/wpa_supplicant.conf";
    argv[i++] = "-C";
    argv[i++] = "/var/run/wpa_supplicant";
    argv[i++] = NULL;
    printf("[%s][%d]\n",__FUNCTION__,__LINE__);
    wpa_supplicant_main(i-1, argv);

    if (ret != NULL)
    {
        *ret = -1;
    }

    hccast_log(LL_NOTICE, "^^^^^^^^^^^^^^%s %d exit^^^^^^^^^^^^\n", __func__, __LINE__);
    return NULL;
}

int wifi_ctrl_wpas_ecr_p2p_thread_start(void)
{
    pthread_attr_t attr;
    int stack_size = 64 * 1024;
    int ret = HCCAST_WIFI_ERR_NO_ERROR;

    if (g_p2p_tid > 0)
    {
        hccast_log(LL_WARNING, "wifi_p2p_thread has been started\n");
        return HCCAST_WIFI_ERR_INITTED;
    }

    ret = pthread_attr_init(&attr);
    if (ret < 0)
    {
        hccast_log(LL_ERROR, "%s pthread_attr_init error.\n", __func__);
        return ret;
    }

    ret = pthread_attr_setstacksize(&attr, stack_size);
    if (ret != 0)
    {
        hccast_log(LL_ERROR, "%s pthread_attr_setstacksize error.\n", __func__);
        return ret;
    }

    g_p2p_thread_ret = 0;
    ret = pthread_create(&g_p2p_tid, &attr, wifi_p2p_thread, &g_p2p_thread_ret);
    if (ret != 0)
    {
        hccast_log(LL_ERROR, "%s pthread_create error.\n", __func__);
        return ret;
    }

    while (1)
    {
        if (g_p2p_thread_ret != 0)
        {
            hccast_log(LL_ERROR, "wifi_p2p_thread_start failed\n");
            return HCCAST_WIFI_ERR_CMD_WPAS_OPEN_FAILED;
        }

        if (eloop_is_run() == 1)
        {
            hccast_log(LL_NOTICE, "wifi_p2p_thread_start ok\n");
            break;
        }

        usleep(100 * 1000);
    }

    p2p_ctrl_device_abort_scan();

    return ret;
}

static int wifi_ctrl_p2p_terminate(void)
{
    char ifname[32] = {0};
    char reply[1024] = {0};
    int ret = HCCAST_WIFI_ERR_NO_ERROR;
    unsigned int len = sizeof(reply) - 1;

    wifi_ctrl_get_ap_ifname(ifname, sizeof(ifname));
    ret = wifi_ctrl_run_cmd(ifname, HCCAST_WIFI_MODE_STA, "TERMINATE", reply, &len);
    if (ret < 0 || len == 0)
    {
        hccast_log(LL_ERROR, "ret = %d, reply: %s\n", ret, reply);
        return ret;
    }
    return ret;
}

int wifi_ctrl_wpas_ecr_p2p_thread_stop(void)
{
    wifi_ctrl_p2p_terminate();
    if (g_p2p_tid > 0)
    {
        pthread_join(g_p2p_tid, NULL);
    }
    g_p2p_tid = 0;
    g_p2p_thread_ret = 0;

    return HCCAST_WIFI_ERR_NO_ERROR;
}

#endif // HC_RTOS
#endif // WIFI_ECR_SUPPORT
