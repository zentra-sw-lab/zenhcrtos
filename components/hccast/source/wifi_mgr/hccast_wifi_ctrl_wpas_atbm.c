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
#include <net/if.h>
#include <sys/ioctl.h>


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

#include "hccast_wifi_iw.h"
#include <getopt.h>
extern int wpa_supplicant_main(int argc, char *argv[]);
int eloop_is_run(void);

static pthread_t g_p2p_tid = 0;
static pthread_t g_sta_tid = 0;
static pthread_t g_hostap_tid = 0;
static int g_p2p_thread_ret = 0;
static int g_sta_thread_ret = 0;
static int g_hostap_thread_ret = 0;

#define IEEE80211_NETDEV_SET_REMAIN_ON_CHANNEL   (SIOCDEVPRIVATE+2)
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
    struct ifreq ifr;
    memset(&ifr, 0, sizeof(ifr));

    sprintf(port1, "%d", WPA_CTRL_P2P_IFACE_PORT);
    sprintf(port2, "%d", WPA_NETLINK_P2P_IFACE_PORT_OUT);
    sprintf(port3, "%d", WPA_CTRL_IFACE_PORT);
    sprintf(port4, "%d", WPA_NETLINK_HOSTAPD_IFACE_PORT_OUT);

    int skfd;
    skfd = socket(AF_INET, SOCK_DGRAM, 0);
    if (skfd > 0) {
        printf("%s socket error.\n", __func__);
        strncpy(ifr.ifr_name, "wlan0", IFNAMSIZ);
        ifr.ifr_metric = 5000;
        if (ioctl(skfd, IEEE80211_NETDEV_SET_REMAIN_ON_CHANNEL, &ifr) < 0) {
            printf("%s:interface doesn't accept ieee80211_netdev_set_remain_on_channel private ioctl\n", __func__);
        }
        close(skfd);
    }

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

int wifi_ctrl_atbm_set_p2p_rocs_interval(const char *ifname, int ap_time, int p2p_time)
{
    char *argv[5];
    int argc = 0;
    char cmd[64] = {0};

    if (!ifname || !ifname[0])
    {
        return HCCAST_WIFI_ERR_CMD_PARAMS_ERROR;
    }
    printf("[%s] ATBM6132C call fwcmd p2p_rocs_int, ap_time=%d, p2p_time=%d, ifname=%s\n",
        __func__, 100, 0, ifname);
    snprintf(cmd, sizeof(cmd), "p2p_rocs_int,%d,%d", ap_time, p2p_time);

    argv[argc++] = "iwpriv";
    argv[argc++] = (char *)ifname;
    argv[argc++] = "fwcmd";
    argv[argc++] = cmd;
    iwpriv_cmd(argc, argv, NULL);
    usleep(1000);

    return HCCAST_WIFI_ERR_NO_ERROR;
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

    wifi_ctrl_do_op_reset();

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
    struct ifreq ifr;
    memset(&ifr, 0, sizeof(ifr));
    wifi_ctrl_get_sta_ifname(sta_ifname, sizeof(sta_ifname));
    hccast_net_set_if_updown(sta_ifname, HCCAST_NET_IF_UP);

    sprintf(port1, "%d", WPA_CTRL_IFACE_PORT);
    sprintf(port2, "%d", WPA_NETLINK_WPA_IFACE_PORT_OUT);
    sprintf(port3, "%d", WPA_CTRL_P2P_IFACE_PORT);
    sprintf(port4, "%d", WPA_NETLINK_P2P_IFACE_PORT_OUT);

    int skfd;
    skfd = socket(AF_INET, SOCK_DGRAM, 0);
    if (skfd > 0) {
        printf("%s socket error.\n", __func__);
        strncpy(ifr.ifr_name, "wlan0", IFNAMSIZ);
        ifr.ifr_metric = 5000;
        if (ioctl(skfd, IEEE80211_NETDEV_SET_REMAIN_ON_CHANNEL, &ifr) < 0) {
            printf("%s:interface doesn't accept ieee80211_netdev_set_remain_on_channel private ioctl\n", __func__);
        }
        close(skfd);
    }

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
    struct ifreq ifr;
    memset(&ifr, 0, sizeof(ifr));

    sprintf(port1, "%d", WPA_CTRL_P2P_IFACE_PORT);
    sprintf(port2, "%d", WPA_NETLINK_P2P_IFACE_PORT_OUT);
    sprintf(port3, "%d", WPA_CTRL_IFACE_PORT);
    sprintf(port4, "%d", WPA_NETLINK_HOSTAPD_IFACE_PORT_OUT);

    int skfd;
    skfd = socket(AF_INET, SOCK_DGRAM, 0);
    if (skfd > 0) {
        printf("%s socket error.\n", __func__);
        strncpy(ifr.ifr_name, "wlan0", IFNAMSIZ);
        ifr.ifr_metric = 1000;
        if (ioctl(skfd, IEEE80211_NETDEV_SET_REMAIN_ON_CHANNEL, &ifr) < 0) {
            printf("%s:Interface doesn't accept IEEE80211_NETDEV_SET_REMAIN_ON_CHANNEL private ioctl\n", __func__);
        }
        close(skfd);
    }

    //start hostapd and p2p2 wpa.
    //wpa_supplicant -H -n -E 2 -i p2p0  -x 9890 -X 9883  -Dnl80211 -c /etc/wpa_supplicant.conf -C /var/run/wpa_supplicant
    char *argv[40];
    argv[i++] = "wpa_supplicant";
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

int wifi_ctrl_wpas_atbm_p2p_thread_stop(void)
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

#endif // __HCRTOS__
#endif // WIFI_ATBM_SUPPORT
