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

#ifdef WIFI_ATBM_SUPPORT
#ifdef HC_RTOS

#include <getopt.h>
extern int wpa_supplicant_main(int argc, char *argv[]);
int eloop_is_run(void);

static pthread_t g_p2p_tid = 0;
static pthread_t g_sta_tid = 0;
static pthread_t g_hostap_tid = 0;
static int g_p2p_thread_ret = 0;
static int g_sta_thread_ret = 0;
static int g_hostap_thread_ret = 0;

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

    //start hostapd and p2p2 wpa.
    //wpa_supplicant -H -n -E 2 -i p2p0  -x 9890 -X 9883  -Dnl80211 -c /etc/wpa_supplicant.conf -C /var/run/wpa_supplicant
    char *argv[40];
    argv[i++] = "wpa_supplicant";
    argv[i++] = "-H";
    argv[i++] = "-E";
    argv[i++] = "2";
    argv[i++] = "-i";
    argv[i++] = "p2p0";
    argv[i++] = "-x";
    argv[i++] = port1;
    argv[i++] = "-X";
    argv[i++] = port2;
    argv[i++] = "-Dnl80211";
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

int wifi_ctrl_wpas_atbm_hostap_thread_start(hccast_wifi_hostap_conf_t *conf)
{
    pthread_attr_t attr;
    int stack_size = 64 * 1024;
    int ret = HCCAST_WIFI_ERR_NO_ERROR;
    hccast_wifi_hostap_status_result_t result;

    if (g_hostap_tid > 0)
    {
        hccast_log(LL_WARNING, "wifi_hostap_thread has been started\n");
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

    if (HCCAST_NET_WIFI_8733BU != hccast_wifi_mgr_get_wifi_model())
    {
        p2p_ctrl_device_abort_scan();
    }

    wifi_ctrl_wpas_hostap_set_conf(conf);

    return ret;
}

static int wifi_ctrl_hostap_terminate(void)
{
    char reply[1024] = {0};
    char ap_ifname[32] = {0};
    int ret = HCCAST_WIFI_ERR_NO_ERROR;
    unsigned int len = sizeof(reply) - 1;

    wifi_ctrl_get_ap_ifname(ap_ifname, sizeof(ap_ifname));
    ret = wifi_ctrl_run_cmd(ap_ifname, HCCAST_WIFI_MODE_HOSTAP, "TERMINATE", reply, &len);
    if (ret < 0 || len == 0)
    {
        hccast_log(LL_ERROR, "ret = %d, reply: %s\n", ret, reply);
        return ret;
    }
    return ret;
}

int wifi_ctrl_wpas_atbm_hostap_thread_stop(void)
{
    wifi_ctrl_hostap_terminate();
    if (g_hostap_tid > 0)
    {
        pthread_join(g_hostap_tid, NULL);
    }
    g_hostap_tid = 0;
    g_hostap_thread_ret = 0;

    return HCCAST_WIFI_ERR_NO_ERROR;
}

static void *wifi_sta_thread(void *args)
{
    optind = 0;
    opterr = 0;
    optopt = 0;
    int *ret = (int *) args;
    char port1[16] = {0};
    char port2[16] = {0};
    char port3[16] = {0};
    char port4[16] = {0};
    char sta_ifname[32] = {0};
    wifi_ctrl_get_sta_ifname(sta_ifname, sizeof(sta_ifname));
    hccast_net_set_if_updown(sta_ifname, HCCAST_NET_IF_UP);

    sprintf(port1, "%d", WPA_CTRL_IFACE_PORT);
    sprintf(port2, "%d", WPA_NETLINK_WPA_IFACE_PORT_OUT);
    sprintf(port3, "%d", WPA_CTRL_P2P_IFACE_PORT);
    sprintf(port4, "%d", WPA_NETLINK_P2P_IFACE_PORT_OUT);

    //start sta and p2p2 wpa.
    //wpa_supplicant -i wlan0 -Dnl80211 -x 9877 -X 9881 -R -E -2 -c /etc/wpa_supplicant.conf -C /var/run/wpa_supplicant -N -i p2p0  -x 9890 -X 9883  -Dnl80211 -c /etc/wpa_supplicant.conf -C /var/run/wpa_supplicant
    char *argv[50];
    int i = 0;
    argv[i++] = "wpa_supplicant";
    argv[i++] = "-i";
    argv[i++] = "wlan0";
    argv[i++] = "-Dnl80211";
    argv[i++] = "-x";
    argv[i++] = port1;
    argv[i++] = "-X";
    argv[i++] = port2;
    argv[i++] = "-R";
    argv[i++] = "-E";
    argv[i++] = "2";
    argv[i++] = "-c";
    argv[i++] = "/etc/wpa_supplicant.conf";
    argv[i++] = "-C";
    argv[i++] = "/var/run/wpa_supplicant";
    argv[i++] = "-N";
    argv[i++] = "-i";
    argv[i++] = "p2p0";
    argv[i++] = "-x";
    argv[i++] = port3;
    argv[i++] = "-X";
    argv[i++] = port4;
    argv[i++] = "-E";
    argv[i++] = "2";
    argv[i++] = "-Dnl80211";
    argv[i++] = "-c";
    argv[i++] = "/etc/wpa_supplicant.conf";
    argv[i++] = "-C";
    argv[i++] = "/var/run/wpa_supplicant";
    argv[i++] = NULL;
    wpa_supplicant_main(i-1, argv);

    if (ret != NULL)
    {
        *ret = -1;
    }

    hccast_log(LL_NOTICE, "^^^^^^^^^^^^^^%s %d exit^^^^^^^^^^^^\n", __func__, __LINE__);
    return NULL;
}

int wifi_ctrl_wpas_atbm_sta_thread_start(void)
{
    pthread_attr_t attr;
    int stack_size = 64 * 1024;
    int ret = HCCAST_WIFI_ERR_NO_ERROR;

    if (g_sta_tid > 0)
    {
        hccast_log(LL_WARNING, "wifi_sta_thread has been started\n");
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

    g_sta_thread_ret = 0;
    ret = pthread_create(&g_sta_tid, &attr, wifi_sta_thread, &g_sta_thread_ret);
    if (ret != 0)
    {
        hccast_log(LL_ERROR, "%s pthread_create error.\n", __func__);
        pthread_attr_destroy(&attr);
        return ret;
    }

    pthread_attr_destroy(&attr);

    while (1)
    {
        if (g_sta_thread_ret != 0)
        {
            break;
        }

        if (eloop_is_run() == 1)
        {
            hccast_log(LL_NOTICE, "%s() ok\n", __func__);
            break;
        }

        usleep(100 * 1000);
    }

    return HCCAST_WIFI_ERR_NO_ERROR;
}

static int wifi_ctrl_sta_terminate(void)
{
    char reply[1024] = {0};
    char sta_ifname[32] = {0};
    int ret = HCCAST_WIFI_ERR_NO_ERROR;
    unsigned int len = sizeof(reply) - 1;

    wifi_ctrl_get_sta_ifname(sta_ifname, sizeof(sta_ifname));
    ret = wifi_ctrl_run_cmd(sta_ifname, HCCAST_WIFI_MODE_STA, "TERMINATE", reply, &len);
    if (ret < 0 || len == 0)
    {
        hccast_log(LL_ERROR, "ret = %d, reply: %s\n", ret, reply);
        return ret;
    }

    return ret;
}

int wifi_ctrl_wpas_atbm_sta_thread_stop(void)
{
    wifi_ctrl_wpas_uninit();
    wifi_ctrl_sta_terminate();
    if (g_sta_tid > 0)
    {
        pthread_join(g_sta_tid, NULL);
    }
    g_sta_tid = 0;
    g_sta_thread_ret = 0;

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
    int *ret = (int *) args;

    sprintf(port1, "%d", WPA_CTRL_P2P_IFACE_PORT);
    sprintf(port2, "%d", WPA_NETLINK_P2P_IFACE_PORT_OUT);
    sprintf(port3, "%d", WPA_CTRL_IFACE_PORT);
    sprintf(port4, "%d", WPA_NETLINK_HOSTAPD_IFACE_PORT_OUT);

    //start hostapd and p2p2 wpa.
    //wpa_supplicant -H -n -E 2 -i p2p0  -x 9890 -X 9883  -Dnl80211 -c /etc/wpa_supplicant.conf -C /var/run/wpa_supplicant
    char *argv[40];
    argv[i++] = "wpa_supplicant";
    // argv[i++] = "-H";
    argv[i++] = "-E";
    argv[i++] = "2";
    argv[i++] = "-i";
    argv[i++] = "p2p0";
    argv[i++] = "-x";
    argv[i++] = port1;
    argv[i++] = "-X";
    argv[i++] = port2;
    argv[i++] = "-Dnl80211";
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

int wifi_ctrl_wpas_atbm_p2p_thread_start(void)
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

    if (HCCAST_NET_WIFI_8733BU != hccast_wifi_mgr_get_wifi_model())
    {
        p2p_ctrl_device_abort_scan();
    }

    return ret;
}

static int wifi_ctrl_p2p_terminate(void)
{
    char reply[1024] = {0};
    char p2p_ifname[32] = {0};
    int ret = HCCAST_WIFI_ERR_NO_ERROR;
    unsigned int len = sizeof(reply) - 1;

    wifi_ctrl_get_p2p_ifname(p2p_ifname, sizeof(p2p_ifname));
    ret = wifi_ctrl_run_cmd(p2p_ifname, HCCAST_WIFI_MODE_STA, "TERMINATE", reply, &len);
    if (ret < 0 || len == 0)
    {
        hccast_log(LL_ERROR, "ret = %d, reply: %s\n", ret, reply);
        return ret;
    }
    return ret;
}

int wifi_ctrl_wpas_atbm_p2p_thread_stop(void)
{
    if (g_p2p_tid > 0)
    {
        wifi_ctrl_p2p_terminate();
        pthread_join(g_p2p_tid, NULL);
    }
    g_p2p_tid = 0;
    g_p2p_thread_ret = 0;

    return HCCAST_WIFI_ERR_NO_ERROR;
}

#endif // __HCRTOS__
#endif // WIFI_ATBM_SUPPORT
