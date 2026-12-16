/*
 * NETWORK_SUPPORT.c: use for network, include wifi, etc
**/
#include "app_config.h"
#include <math.h>
#include <stdio.h> //printf()
#include <stdlib.h>
#include <string.h> //memcpy()
#include <unistd.h> //usleep()
#include <pthread.h>
#include <arpa/inet.h>
#include <hccast/hccast_dhcpd.h>
#include <hccast/hccast_wifi_mgr.h>
#include <hccast/hccast_httpd.h>
#include <hccast/hccast_media.h>
#include <hccast/hccast_net.h>
#ifdef HOTSPOT_SUPPORT
#include <hotspot.h>
#include <net/if.h>
#endif
#include <hccast/hccast_net.h>
#include "network_api.h"
#include <hcuapi/dis.h>
#include "cast_api.h"
#include "app_log.h"
#include "network_upg.h"
#include "data_mgr.h"
#include "com_api.h"
#include "tv_sys.h"
#include <fcntl.h>
#include <hcuapi/efuse.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <net/if.h>

static wifi_config_t m_wifi_config = {0};
static char m_connecting_ssid[WIFI_MAX_SSID_LEN] = {0};
static int m_probed_wifi_module = 0;
static int m_hostap_connect_count = 0;
static volatile bool m_hostap_discover_ok = false;
static volatile bool m_network_cur_state = true;
static volatile bool m_factary_init = false;
static volatile bool m_network_hotspot_status = false;
static volatile bool m_service_enable = true; /*check if the network service can be start freedom.*/
static pthread_mutex_t m_service_en_mutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t m_network_cur_state_mutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t m_wifi_switch_mode_mutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t m_wifi_state_mutex = PTHREAD_MUTEX_INITIALIZER;

int network_get_current_state(void)
{
    int state = 0;
    pthread_mutex_lock(&m_network_cur_state_mutex);
    state = m_network_cur_state;
    pthread_mutex_unlock(&m_network_cur_state_mutex);

    return state;
}

void network_set_current_state(int state)
{
    pthread_mutex_lock(&m_network_cur_state_mutex);
    m_network_cur_state = state;
    pthread_mutex_unlock(&m_network_cur_state_mutex);
}

#ifdef WIFI_SUPPORT
static int network_hostap_wpa_status_ok(void)
{
    /* hostapd run and enabled (see hccast_wifi_mgr_get_hostap_status). */
    return (hccast_wifi_mgr_get_hostap_status() != 0);
}

static int network_p2p_wpa_status_ok(void)
{
    /* Probe p2p0 via wpa_supplicant control (STATUS), not /var/run/wpa_supplicant/. */
    if (hccast_wifi_mgr_p2p_send_cmd("STATUS") < 0)
        return 0;
    return 1;
}

static int network_wifi_iface_mac_ready(void)
{
    static const char *const k_ifaces[] = {"wlan0", "wlan2", "p2p0", NULL};
    struct ifreq ifr;
    int skfd;
    int i;

    skfd = socket(AF_INET, SOCK_DGRAM, 0);
    if (skfd < 0)
        return 0;

    for (i = 0; k_ifaces[i] != NULL; i++) {
        memset(&ifr, 0, sizeof(ifr));
        strncpy(ifr.ifr_name, k_ifaces[i], IFNAMSIZ - 1);
        if (ioctl(skfd, SIOCGIFHWADDR, &ifr) == 0) {
            close(skfd);
            return 1;
        }
    }
    close(skfd);
    return 0;
}

int network_wifi_ready_for_hbt(void)
{
    if (!network_wifi_iface_mac_ready())
        return 0;

    /* SoftAP mode: hostapd running and STATUS ok (AP need not have STA connected) */
    if (network_hostap_wpa_status_ok())
        return 1;

    /* AirP2P / P2P mode: AP not enabled; p2p0 wpa STATUS ok is sufficient */
    if (network_p2p_wpa_status_ok())
        return 1;

    return 0;
}

int network_wait_wifi_ready_for_hbt(int timeout_ms)
{
    const int poll_ms = 200;
    int elapsed = 0;
    int last_log_ms = 0;

    if (timeout_ms <= 0)
        timeout_ms = 120000;

    while (elapsed < timeout_ms) {
        if (network_wifi_ready_for_hbt())
            return 0;
        if (elapsed - last_log_ms >= 5000) {
            printf("[network] wait wifi ready for HBT: hostap_st=%d hostap_wpa=%d "
                   "p2p_wpa=%d mac=%d (AP not required when p2p_wpa=1)\n",
                hccast_wifi_mgr_get_hostap_status(),
                network_hostap_wpa_status_ok(),
                network_p2p_wpa_status_ok(),
                network_wifi_iface_mac_ready());
            last_log_ms = elapsed;
        }
        usleep((useconds_t)poll_ms * 1000U);
        elapsed += poll_ms;
    }
    return -1;
}

int network_hostap_is_ready(void)
{
    return network_wifi_ready_for_hbt();
}

int network_wait_hostap_ready(int timeout_ms)
{
    return network_wait_wifi_ready_for_hbt(timeout_ms);
}

static void network_try_start_ble_hid_after_wifi(void)
{
#ifdef BLUETOOTH_HID_SUPPORT
    cast_ble_hid_init();
#endif
}
#endif

bool network_service_enable_get()
{
    return m_service_enable;
}

void network_service_enable_set(bool start)
{
    pthread_mutex_lock(&m_service_en_mutex);
    m_service_enable = start;
    pthread_mutex_unlock(&m_service_en_mutex);
}

char *app_get_connecting_ssid(void)
{
    return m_connecting_ssid;
}

wifi_config_t *app_wifi_config_get(void)
{
    return &m_wifi_config;
}

int app_get_wifi_connect_status()
{
    int status = 0;
    pthread_mutex_lock(&m_wifi_state_mutex);
    status = m_wifi_config.wifi_connected;
    pthread_mutex_unlock(&m_wifi_state_mutex);
    return status;
}

void app_set_wifi_connect_status(int status)
{
    pthread_mutex_lock(&m_wifi_state_mutex);
    m_wifi_config.wifi_connected = !!status;
    pthread_mutex_unlock(&m_wifi_state_mutex);
}

bool app_wifi_is_limited_internet(void)
{
    return m_wifi_config.bLimitedInternet;
}

void app_wifi_set_limited_internet(bool limited)
{
    m_wifi_config.bLimitedInternet = limited;
}

void hccast_start_services(void)
{
    if (hccast_get_current_scene() != HCCAST_SCENE_NONE)
    {
        hccast_scene_switch(HCCAST_SCENE_NONE);
    }

    printf("[%s]  begin start services.\n", __func__);

#ifdef HCLINK_SUPPORT
    cast_hclink_service_start();
#endif
}

void hccast_stop_services(void)
{
    printf("[%s]  begin stop services.\n", __func__);
#ifdef HCLINK_SUPPORT
    if (!api_get_upgrade_state())
        cast_hclink_service_stop();
#endif
}

static void hccast_ap_dlna_aircast_start(void)
{
}

static void hccast_ap_dlna_aircast_stop(void)
{
}

#ifdef __linux__
#else // HC_RTOS
#include <linux/interrupt.h>

static int app_softirqd_set_priority(int priority)
{
#ifdef SOC_HC15XX

#if CONFIG_SCHED_SOFTIRQD_PRIORITY
    softirqd_set_priority(priority, 0);
#endif

#if CONFIG_SCHED_SOFTIRQD_RESCHED_PRIORITY
    softirqd_set_resched_priority(priority, 0);
#endif

#endif
}

static int app_softirqd_reset_priority()
{
#ifdef SOC_HC15XX

#if CONFIG_SCHED_SOFTIRQD_PRIORITY
    softirqd_set_priority(CONFIG_SCHED_SOFTIRQD_PRIORITY, 0);
#endif

#if CONFIG_SCHED_SOFTIRQD_RESCHED_PRIORITY
    softirqd_set_resched_priority(CONFIG_SCHED_SOFTIRQD_RESCHED_PRIORITY, 0);
#endif

#endif
}
#endif

static int wifi_mgr_callback_func(hccast_wifi_event_e event, void *in, void *out)
{
    app_log(LL_INFO, "[%s] event: %d", __func__, event);
    control_msg_t ctl_msg = {0};

    switch (event)
    {
    case HCCAST_WIFI_SCAN:
    {
        //WiFi start scan...
        ctl_msg.msg_type = MSG_TYPE_NETWORK_WIFI_SCANNING;
        api_control_send_msg(&ctl_msg);
        break;
    }
    case HCCAST_WIFI_SCAN_RESULT:
    {
        hccast_wifi_scan_result_t *res = (hccast_wifi_scan_result_t *)out;

        app_log(LL_INFO, "AP NUM: %d\n***********", res->ap_num);

        for (int i = 0; i < res->ap_num; i++)
        {
            app_log(LL_INFO, "ssid: %s, quality: %d", res->apinfo[i].ssid, res->apinfo[i].quality);
        }

        app_log(LL_INFO, "\n***********");
        ctl_msg.msg_type = MSG_TYPE_NETWORK_WIFI_SCAN_DONE;
        api_control_send_msg(&ctl_msg);

        break;
    }
    case HCCAST_WIFI_CONNECT:
    {
        memset(m_wifi_config.local_ip, 0, sizeof(m_wifi_config.local_ip));
        if (in != NULL)
        {
            memcpy(m_connecting_ssid, (char *)in, strlen((char *)in));
        }
        ctl_msg.msg_type = MSG_TYPE_NETWORK_WIFI_CONNECTING;
        api_control_send_msg(&ctl_msg);
        break;
    }
    case HCCAST_WIFI_CONNECT_SSID:
    {
        app_log(LL_INFO, "SSID: %s", (char *)out);
        break;
    }
    case HCCAST_WIFI_CONNECT_RESULT: //station
    {
        hccast_udhcp_result_t *result = (hccast_udhcp_result_t *) out;
        if (result)
        {
            app_log(LL_INFO, "state: %d", result->stat);
            if (result->stat)
            {
                app_log(LL_INFO, "ifname: %s", result->ifname);
                app_log(LL_INFO, "last_ip addr: %s", result->last_ip);
                app_log(LL_INFO, "ip addr: %s", result->ip);
                app_log(LL_INFO, "mask addr: %s", result->mask);
                app_log(LL_INFO, "gw addr: %s", result->gw);
                app_log(LL_INFO, "dns: %s", result->dns);

                hccast_net_ifconfig(result->ifname, result->ip, result->mask, result->gw);
                hccast_net_set_dns(result->ifname, result->dns);

                if ((hccast_get_current_scene() == HCCAST_SCENE_IUMIRROR) || (hccast_get_current_scene() == HCCAST_SCENE_AUMIRROR))
                {
                    printf("Cur scene is doing USB MIRROR\n");
                }
                else
                {
                    pthread_mutex_lock(&m_service_en_mutex);
                    if (network_service_enable_get())
                    {
                        if (!m_wifi_config.bReconnect || strcmp(result->last_ip, result->ip))
                        {
                            printf("hccast_start_services\n");
                            hccast_start_services();
                        }
                    }
                    pthread_mutex_unlock(&m_service_en_mutex);
                }

                m_wifi_config.bReconnect = false;

                snprintf(m_wifi_config.local_ip, MAX_IP_STR_LEN, "%s", result->ip);
                snprintf(m_wifi_config.local_gw, MAX_IP_STR_LEN, "%s", result->gw);
                app_set_wifi_connect_status(1);
                ctl_msg.msg_type = MSG_TYPE_NETWORK_WIFI_CONNECTED;
                api_control_send_msg(&ctl_msg);

                app_wifi_set_limited_internet(false);
            }
            else
            {
                hccast_wifi_mgr_udhcpc_stop();
                hccast_wifi_mgr_disconnect_no_message();
                
                app_set_wifi_connect_status(0);
                m_wifi_config.bReconnect = false;

                memset(m_connecting_ssid, 0, sizeof(m_connecting_ssid));
                memset(m_wifi_config.local_ip, 0, sizeof(m_wifi_config.local_ip));

                usleep(50 * 1000);
                ctl_msg.msg_type = MSG_TYPE_NETWORK_WIFI_DISCONNECTED;
                api_control_send_msg(&ctl_msg);

                if ((hccast_get_current_scene() == HCCAST_SCENE_IUMIRROR) || (hccast_get_current_scene() == HCCAST_SCENE_AUMIRROR))
                {
                    printf("Cur scene is doing USB MIRROR\n");
                }
                else
                {
                    pthread_mutex_lock(&m_service_en_mutex);
                    if (network_service_enable_get())
                    {    
                        app_wifi_switch_work_mode(WIFI_MODE_AP);
                    #ifdef HCLINK_SUPPORT
                        cast_hclink_service_stop();
                        cast_hclink_service_start();
                    #endif
                    }
                    pthread_mutex_unlock(&m_service_en_mutex);
                }
            }

#ifdef SOC_HC15XX
            hccast_wifi_freq_mode_e mode = hccast_wifi_mgr_get_current_freq_mode();
            if (HCCAST_WIFI_FREQ_MODE_5G == mode)
            {
                app_softirqd_set_priority(CONFIG_SCHED_SOFTIRQD_PRIORITY - 1);
            }
            else
            {
                app_softirqd_set_priority(CONFIG_SCHED_SOFTIRQD_PRIORITY);
            }
#endif
        }

        break;
    }
    case HCCAST_WIFI_DISCONNECT:
    {
        m_wifi_config.bLimitedInternet = false;
        m_wifi_config.bReconnect = false;
        memset(m_connecting_ssid, 0, sizeof(m_connecting_ssid));
        memset(m_wifi_config.local_ip, 0, sizeof(m_wifi_config.local_ip));
        memset(m_wifi_config.local_gw, 0, sizeof(m_wifi_config.local_gw));
        hccast_wifi_mgr_udhcpc_stop();
        app_set_wifi_connect_status(0);
        if (hccast_wifi_mgr_p2p_get_connect_stat() == 0)
        {
            printf("%s Wifi has been disconnected, beging change to host ap mode\n", __func__);
            hccast_media_stop();
            hccast_ap_dlna_aircast_stop();

            pthread_mutex_lock(&m_service_en_mutex);
            if (network_service_enable_get())
            {
                app_wifi_switch_work_mode(WIFI_MODE_AP);
            #ifdef HCLINK_SUPPORT
                cast_hclink_service_stop();
                cast_hclink_service_start();
            #endif
            }
            pthread_mutex_unlock(&m_service_en_mutex);
        }
        ctl_msg.msg_type = MSG_TYPE_NETWORK_WIFI_DISCONNECTED;
        api_control_send_msg(&ctl_msg);
        break;
    }
    case HCCAST_WIFI_HOSTAP_OFFER:
    {
        if (out)
        {
            struct in_addr tmp_addr =
            {
                .s_addr = (unsigned int)out
            };

            m_hostap_discover_ok = true;

            log(WIFI, INFO, "addr: %s", inet_ntoa(tmp_addr));

            strncpy(m_wifi_config.connected_phone_ip, inet_ntoa(tmp_addr), MAX_IP_STR_LEN);
        }
        //hccast_ap_dlna_aircast_start();
        break;
    }

    case HCCAST_WIFI_RECONNECT:
    {
        m_wifi_config.bReconnect = true;
        app_wifi_reconnect(NULL);
        break;
    }

    default:
        break;
    }

    return 0;

}

char *wifi_local_ip_get(void)
{
    return m_wifi_config.local_ip;
}

char *wifi_connected_phone_ip_get(void)
{
    return m_wifi_config.connected_phone_ip;
}

static void *wifi_disconnect_thread(void *args)
{
    printf("----------------------------wifi_disconnect_thread is running.-----------------------------\n");
    app_set_wifi_connect_status(0);
    hccast_wifi_mgr_udhcpc_stop();
    hccast_wifi_mgr_disconnect();

#ifdef SOC_HC15XX
    hccast_wifi_freq_mode_e mode = hccast_wifi_mgr_get_current_freq_mode();
    if (HCCAST_WIFI_FREQ_MODE_5G == mode)
    {
        app_softirqd_set_priority(CONFIG_SCHED_SOFTIRQD_PRIORITY - 1);
    }
    else
    {
        app_softirqd_set_priority(CONFIG_SCHED_SOFTIRQD_PRIORITY);
    }
#endif

    return NULL;
}

static void *wifi_connect_thread(void *args)
{
    hccast_wifi_ap_info_t *ap_wifi = (hccast_wifi_ap_info_t *)args;
    hccast_wifi_ap_info_t conn_wifi_ap;
    int index;
    printf("----------------------------wifi_connect_thread is running.-----------------------------\n");
    app_set_wifi_connect_status(0);
    hccast_stop_services();
    app_wifi_switch_work_mode(WIFI_MODE_STATION);

    memcpy(m_connecting_ssid, ap_wifi->ssid, sizeof(m_connecting_ssid));

    hccast_wifi_mgr_udhcpc_stop();

    memcpy(&conn_wifi_ap, ap_wifi, sizeof(hccast_wifi_ap_info_t));
    if (HCCAST_NET_WIFI_ECR6600U == hccast_wifi_mgr_get_wifi_model() \
        && conn_wifi_ap.encryptMode != HCCAST_WIFI_ENCRYPT_MODE_OPEN_WEP \
        && conn_wifi_ap.encryptMode != HCCAST_WIFI_ENCRYPT_MODE_SHARED_WEP \
        )
        conn_wifi_ap.encryptMode = HCCAST_WIFI_ENCRYPT_MODE_NOT_HANDLE;
    int ret = hccast_wifi_mgr_connect(&conn_wifi_ap);
    if (HCCAST_WIFI_ERR_USER_ABORT == ret)
    {
        hccast_wifi_mgr_udhcpc_stop();
        hccast_wifi_mgr_disconnect_no_message();
        memset(m_wifi_config.local_ip, 0, MAX_IP_STR_LEN);
        memset(m_connecting_ssid, 0, sizeof(m_connecting_ssid));

        goto EXIT;
    }
    
    if (hccast_wifi_mgr_get_connect_status())
    {
        hccast_wifi_mgr_udhcpc_start();

        index = data_mgr_check_ap_saved(ap_wifi);
        printf("ssid index: %d\n", index);
        if (index >= 0) //set the index ap to first.
        {
            data_mgr_wifi_ap_delete(index);
            data_mgr_wifi_ap_save(ap_wifi);
        }
        else
        {
            data_mgr_wifi_ap_save(ap_wifi);
        }

        data_mgr_save();
    }
    else
    {
        hccast_wifi_mgr_disconnect_no_message();

        memset(m_wifi_config.local_ip, 0, MAX_IP_STR_LEN);
        memset(m_connecting_ssid, 0, sizeof(m_connecting_ssid));

        usleep(50 * 1000);
        control_msg_t ctl_msg = {0};
        ctl_msg.msg_type = MSG_TYPE_NETWORK_WIFI_CONNECT_FAIL;//MSG_TYPE_NETWORK_WIFI_DISCONNECTED;
        api_control_send_msg(&ctl_msg);

        pthread_mutex_lock(&m_service_en_mutex);
        if(network_service_enable_get())
        {
            app_wifi_switch_work_mode(WIFI_MODE_AP);
#ifdef HCLINK_SUPPORT
            cast_hclink_service_start();
#endif
        }
        pthread_mutex_unlock(&m_service_en_mutex);
    }
    
EXIT:
    free(ap_wifi);
    pthread_mutex_lock(&m_wifi_state_mutex);
    m_wifi_config.wifi_connecting = false;
    pthread_mutex_unlock(&m_wifi_state_mutex);
    return NULL;
}

static void *wifi_reconnect_thread (void *arg)
{
    hccast_wifi_ap_info_t *wifi_info = (hccast_wifi_ap_info_t*)arg;
    hccast_wifi_ap_info_t conn_wifi_ap;
    control_msg_t ctl_msg = {0};
    app_set_wifi_connect_status(0);

    if (!wifi_info)
    {
        app_log(LL_ERROR, "param error\n");
        goto EXIT;
    }

    app_wifi_switch_work_mode(WIFI_MODE_STATION);
    ctl_msg.msg_type = MSG_TYPE_NETWORK_WIFI_CONNECTING;
    api_control_send_msg(&ctl_msg);

    hccast_wifi_mgr_udhcpc_stop();
#ifdef HCLINK_SUPPORT
    cast_hclink_service_stop();
#endif

    //Get wifi AP from flash, connect wifi
    app_log(LL_NOTICE, "reconnect ssid:%s, pwd:%s\n", wifi_info->ssid, wifi_info->pwd);

    memcpy(&conn_wifi_ap, wifi_info, sizeof(hccast_wifi_ap_info_t));
    if (HCCAST_NET_WIFI_ECR6600U == hccast_wifi_mgr_get_wifi_model() \
        && conn_wifi_ap.encryptMode != HCCAST_WIFI_ENCRYPT_MODE_OPEN_WEP \
        && conn_wifi_ap.encryptMode != HCCAST_WIFI_ENCRYPT_MODE_SHARED_WEP \
        )
        conn_wifi_ap.encryptMode = HCCAST_WIFI_ENCRYPT_MODE_NOT_HANDLE;
    int ret = hccast_wifi_mgr_connect(&conn_wifi_ap);
    if (HCCAST_WIFI_ERR_USER_ABORT == ret)
    {
        printf("%s(), line:%d. user abort.\n", __FUNCTION__, __LINE__);
        goto EXIT;
    }
    
    if (hccast_wifi_mgr_get_connect_status())
    {
        hccast_wifi_mgr_udhcpc_start();
    }
    else
    {
        app_log(LL_NOTICE, "connect timeout!\n");
EXIT:
        m_wifi_config.bReconnect = false;
        memset(m_wifi_config.local_ip, 0, MAX_IP_STR_LEN);
        memset(m_connecting_ssid, 0, sizeof(m_connecting_ssid));

        hccast_media_stop();
        hccast_ap_dlna_aircast_stop();

        ctl_msg.msg_type = MSG_TYPE_NETWORK_WIFI_DISCONNECTED;
        api_control_send_msg(&ctl_msg);
        hccast_wifi_mgr_disconnect_no_message();

        pthread_mutex_lock(&m_service_en_mutex);
        if(network_service_enable_get())
        {
            app_wifi_switch_work_mode(WIFI_MODE_AP);
#ifdef HCLINK_SUPPORT
            cast_hclink_service_stop();
            cast_hclink_service_start();
#endif
        }
        pthread_mutex_unlock(&m_service_en_mutex);
    }

    pthread_mutex_lock(&m_wifi_state_mutex);
    m_wifi_config.wifi_connecting = false;
    pthread_mutex_unlock(&m_wifi_state_mutex);

    return NULL;
}

int app_wifi_reconnect(hccast_wifi_ap_info_t *wifi_ap)
{
    hccast_wifi_ap_info_t *cur_ap = NULL;
    app_data_t  *app_data = data_mgr_app_get();
    pthread_t thread_id = 0;
    pthread_attr_t attr;

    pthread_mutex_lock(&m_wifi_state_mutex);
    if (m_wifi_config.wifi_connecting)
    {
        pthread_mutex_unlock(&m_wifi_state_mutex);
        return 1;
    }

    m_wifi_config.wifi_connecting = true;

    if (!wifi_ap)
    {
        if (strlen(app_data->wifi_ap[0].ssid) > 0)
        {
            cur_ap = &app_data->wifi_ap[0];
        }
        else
        {
            m_wifi_config.wifi_connecting = false;
            m_wifi_config.bReconnect = false;
            pthread_attr_destroy(&attr);
            pthread_mutex_unlock(&m_wifi_state_mutex);
            return -1;
        }
    }
    else
    {
        cur_ap = wifi_ap;
    }

    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, 0x2000);
    pthread_attr_setdetachstate(&attr,PTHREAD_CREATE_DETACHED);
    if (pthread_create(&thread_id, &attr, wifi_reconnect_thread, (void*)cur_ap) != 0)
    {
        m_wifi_config.wifi_connecting = false;
        m_wifi_config.bReconnect = false;
        pthread_mutex_unlock(&m_wifi_state_mutex);
        pthread_attr_destroy(&attr);
        return -1;
    }

    pthread_attr_destroy(&attr);
    pthread_mutex_unlock(&m_wifi_state_mutex);
    
    return 0;
}

static void network_cur_wifi_quality_update(void){
    if(!app_get_wifi_connect_status())
        return;

    char* cur_ssid = app_get_connecting_ssid();
    hccast_wifi_ap_info_t * ap_wifi = data_mgr_get_wifi_info(cur_ssid);
    if(!ap_wifi)
        return;

    hccast_wifi_signal_poll_result_t ap_wifi_signal;
    hccast_wifi_mgr_get_signal_poll(&ap_wifi_signal);
#ifdef __linux__
    // 2 * (dBm + 100)
    ap_wifi->quality = ap_wifi_signal.rssi > -50 ? 100 : 2 * (ap_wifi_signal.rssi + 100);
#else
    if (ap_wifi_signal.rssi >= 0)
    {
        ap_wifi->quality = ap_wifi_signal.rssi > 50 ? 100 : 2 * ap_wifi_signal.rssi;
    }
    else
    {
        ap_wifi->quality = ap_wifi_signal.rssi > -50 ? 100 : 2 * (ap_wifi_signal.rssi + 100);
    }
#endif
    app_log(LL_INFO,"ssid : %s  quality : %d\n", ap_wifi->ssid, ap_wifi->quality);

    data_mgr_save();
}

static int hccast_itoa(char *str, unsigned int val)
{
    char *p;
    char *first_dig;
    char temp;
    unsigned t_val;
    int len = 0;
    p = str;
    first_dig = p;

    do
    {
        t_val = (unsigned)(val % 0x0a);
        val   /= 0x0a;
        *p++ = (char)(t_val + '0');
        len++;
    }
    while (val > 0);
    *p-- = '\0';

    do
    {
        temp = *p;
        *p   = *first_dig;
        *first_dig = temp;
        --p;
        ++first_dig;
    }
    while (first_dig < p);
    return len;
}

#ifdef __linux__
static void network_probed_wifi(void)
{
    if (0 == access("/var/lib/misc/RTL8188FTV.probe", F_OK))
    {
        printf("Wi-Fi: RTL8188FTV\n");
        m_probed_wifi_module = HCCAST_NET_WIFI_8188FTV;
    }
    else if (0 == access("/var/lib/misc/RTL8811FTV.probe", F_OK))
    {
        printf("Wi-Fi: RTL8811FTV\n");
        m_probed_wifi_module = HCCAST_NET_WIFI_8811FTV;
    }

    //it must have node wlan0 to make wifi work.
    if (access("/var/run/wpa_supplicant/wlan0", F_OK))
    {
        m_probed_wifi_module = 0;
    }

    hccast_wifi_mgr_set_wifi_model(m_probed_wifi_module);
}

static int is_file_exist(char *file_name)
{
    if(access(file_name,F_OK) == 0){
        return 1;
    }else{
        //printf("%s is not exist\n", file_name);
        return 0;
    }
}

static int network_wifi_is_ready(void)
{
    int ready = 0;

    if (
        is_file_exist("/var/run/hostapd/wlan0") && 
        is_file_exist("/var/run/wpa_supplicant/p2p0") && 
        (is_file_exist("/var/run/wpa_supplicant/wlan0")
        || is_file_exist("/var/run/wpa_supplicant/wlan1"))
       ){
        ready = 1;
    }else{
        ready = 0;
    }

    return ready;
}


#endif

void network_wifi_module_set(int wifi_module)
{
    m_probed_wifi_module = wifi_module;
    hccast_wifi_mgr_set_wifi_model(wifi_module);
}

int network_wifi_module_get(void)
{   
    if (0 == m_probed_wifi_module)
        return 0;

    int wifi_module = m_probed_wifi_module;  
    
#ifdef __linux__
    if (0 == network_wifi_is_ready())
        wifi_module = 0;
#else
    unsigned char mac[6] = {0};
    if (0 != api_get_mac_addr((char*)mac))
        wifi_module = 0;
#endif

    return wifi_module;
}

int hostap_get_connect_count(void)
{
    return m_hostap_connect_count;
}

static void hostap_set_connect_count(int count)
{
    m_hostap_connect_count = count;
}

static int hostap_connect_update(void)
{
    int cur_connect = 0;
    int pre_connect = 0;
    static int needfresh = 0;
    control_msg_t ctl_msg = {0};
    static int disconnect_count = 0;

    //hostap not ready.
    if ((hccast_wifi_mgr_get_hostap_status() == 0) || hccast_wifi_mgr_p2p_get_connect_stat() \
        || m_factary_init)
    {
        needfresh = 0;
        hostap_set_connect_count(0);
        return 0;
    }

    if (hccast_wifi_mgr_p2p_get_connect_stat())
    {
        //printf("########%s mira connect do not anything.#########\n", __FUNCTION__);
        return 0;
    }

    cur_connect = hccast_wifi_mgr_hostap_get_sta_num(NULL);
    pre_connect = hostap_get_connect_count();

#if 0
    if (m_hostap_discover_ok == false)
    {
        //wait real connect success at first time.
        cur_connect = 0;
        pre_connect = 0;
    }
#endif

    if (cur_connect != pre_connect)
    {
        printf("########%s cur_connect=%d pre_connect=%d#########\n", __FUNCTION__, cur_connect, pre_connect);
        hostap_set_connect_count(cur_connect);
        if (cur_connect == 0)
        {
            if (hccast_get_current_scene() == HCCAST_SCENE_AIRCAST_MIRROR)
            {
                disconnect_count++;
                if (disconnect_count == 3)
                {
                    disconnect_count = 0;
                }
                else
                {
                    hostap_set_connect_count(pre_connect);
                    return 0;
                }
            }

            //send msg notify ui no phone had connect to dongle.
            //if (needfresh == 1)
            {
                printf("====================== no phone connect===============\n");
                ctl_msg.msg_type = MSG_TYPE_NETWORK_DEVICE_BE_DISCONNECTED;
                api_control_send_msg(&ctl_msg);

                needfresh = 0;
                m_hostap_discover_ok = false;
                {
                    hccast_ap_dlna_aircast_stop();
                }
                disconnect_count = 0;
            }
        }
        else
        {
            //send msg notify ui have phone connect to dongle.
            printf("====================== new phone connect===============\n");
            if(needfresh == 0)
            {
                needfresh = 1;

                {
                    hccast_ap_dlna_aircast_start();
                }
            }

            ctl_msg.msg_type = MSG_TYPE_NETWORK_DEVICE_BE_CONNECTED;
            api_control_send_msg(&ctl_msg);
            disconnect_count = 0;
        }
    }

    return 0;
}

static void *hostap_connect_thread(void *args)
{
    control_msg_t ctl_msg = {0};
    
    printf("----------------------------hccast_hostap_connect_thread is running.-----------------------------\n");
    
    while (1)
    {
        hostap_connect_update();
        api_sleep_ms(500);
    }
    return NULL;
}

static void hostap_connect_detect_init()
{
    pthread_t tid;

    if (pthread_create(&tid, NULL, hostap_connect_thread, NULL) < 0)
    {
        printf("Create hccast_hostap_connect_thread error.\n");
    }
}

int network_init(void)
{
    static bool m_network_inited = false;

    if (m_network_inited)
    {
        return 0;
    }     

    m_network_inited = 1;

    udhcp_conf_t udhcpd_conf =
    {
        .func               = NULL, // use hccast default cb, otherwise, use user defined cb
        .ifname             = UDHCP_IF_WLAN0,
        .ip_start_def       = APP_HOSTAP_IP_START_ADDR,
        .ip_end_def         = APP_HOSTAP_IP_END_ADDR,
        .ip_host_def        = APP_HOSTAP_LOCAL_IP_ADDR,
        .subnet_mask_def    = APP_HOSTAP_MASK_ADDR,
    };

    hccast_wifi_mgr_set_udhcpd_conf(udhcpd_conf);

    udhcp_conf_t udhcpc_conf =
    {
        .func   = NULL, // use hccast default cb, otherwise, use user defined cb
        .ifname = UDHCP_IF_WLAN0,
        .option = UDHCPC_ABORT_IF_NO_LEASE,
    };

    if (HCCAST_NET_WIFI_8800D == network_wifi_module_get())
    {
        udhcpc_conf.ifname = UDHCP_IF_WLAN1;
    }

    hccast_wifi_mgr_set_udhcpc_conf(udhcpc_conf);
    hccast_wifi_mgr_init(wifi_mgr_callback_func);

    cast_init();
    hostap_connect_detect_init();

    return API_SUCCESS;
}

int network_deinit(void)
{
#ifdef WIFI_SUPPORT
    hccast_wifi_mgr_uninit();
#endif
    hccast_httpd_service_uninit();

    return API_SUCCESS;
}

int app_wifi_init(void)
{
    hccast_wifi_mgr_init(wifi_mgr_callback_func);

    return 0;
}

int app_wifi_deinit(void)
{
    app_set_wifi_connect_status(0);
    memset(m_connecting_ssid, 0, sizeof(m_connecting_ssid));
    hccast_wifi_mgr_op_abort();
    app_wifi_switch_work_mode(WIFI_MODE_NONE);
    hccast_wifi_mgr_uninit();

    return 0;
}

#ifdef NETWORK_SUPPORT
#ifdef WIFI_SUPPORT
static void hostap_config_init(void)
{
    hccast_wifi_hostap_conf_t conf = {0};

    int wifi_mode = hccast_wifi_mgr_freq_support_mode();

    //! The wpas conf will be overwritten here
    conf.mode    = date_mgr_get_device_wifi_mode();
    if (conf.mode <= wifi_mode)
    {
        //conf.mode = date_mgr_get_device_wifi_mode();
        conf.channel = date_mgr_get_device_wifi_channel();
    }
    else
    {
        conf.mode = wifi_mode;
        if (HOSTAP_CHANNEL_AUTO != date_mgr_get_device_wifi_channel)
        {
            if (HCCAST_WIFI_FREQ_MODE_24G == conf.mode)
            {
                conf.channel = date_mgr_get_device_wifi_channel_by_mode(conf.mode);
            }
            else if (HCCAST_WIFI_FREQ_MODE_5G == conf.mode)
            {
                conf.channel = date_mgr_get_device_wifi_channel_by_mode(conf.mode);
            }
            else
            {
                conf.channel = date_mgr_get_device_wifi_channel_by_mode(conf.mode);
            }
        }
    }

    app_log(LL_INFO, "#### supp_mode:%d, conf.mode:%d, conf.ch:%d\n", wifi_mode, conf.mode, conf.channel);

    //strcpy(conf.country_code, "CN");
    strncpy(conf.pwd, data_mgr_get_device_psk(), sizeof(conf.pwd));
    strncpy(conf.ssid, data_mgr_get_device_name(), sizeof(conf.ssid));

#ifdef __linux__
    hccast_wifi_mgr_hostap_set_conf(&conf);
#else
    hccast_wifi_mgr_hostap_store_conf(&conf);
#endif
}

static volatile bool network_first_flag = true;
#define WIFI_CHECK_TIME 50000
/* WIFI_SUPPORT */
static void *network_connect_task(void *arg)
{
    hccast_wifi_ap_info_t wifi_ap;
    hccast_wifi_ap_info_t conn_wifi_ap;
    int loop_cnt = WIFI_CHECK_TIME / 100;
    control_msg_t ctl_msg = {0};
    app_data_t  *app_data = data_mgr_app_get();

    while (!network_wifi_module_get())
    {
        api_sleep_ms(100);
        if (0 == loop_cnt--)
        {
            goto connect_exit;
        }    
    }

    network_init();

    //step 1: http server startup
    data_mgr_init_device_name();
    hostap_config_init();
    udhcpc_set_hostname(app_data->cast_dev_name);

#if 1
    //step 2:
    if (data_mgr_wifi_ap_get(&wifi_ap))
    {
        hccast_wifi_mgr_udhcpc_stop();

        app_wifi_switch_work_mode(WIFI_MODE_STATION);
        memcpy(m_connecting_ssid, wifi_ap.ssid, sizeof(m_connecting_ssid));
        
        //Get wifi AP from flash, connect wifi
        printf("%s(), line:%d, connect to %s, pwd:%s\n", __FUNCTION__, __LINE__, \
               wifi_ap.ssid, wifi_ap.pwd);

        ctl_msg.msg_type = MSG_TYPE_NETWORK_WIFI_CONNECTING;
        api_control_send_msg(&ctl_msg);

        memcpy(&conn_wifi_ap, &wifi_ap, sizeof(hccast_wifi_ap_info_t));
        if (HCCAST_NET_WIFI_ECR6600U == hccast_wifi_mgr_get_wifi_model() \
            && conn_wifi_ap.encryptMode != HCCAST_WIFI_ENCRYPT_MODE_OPEN_WEP \
            && conn_wifi_ap.encryptMode != HCCAST_WIFI_ENCRYPT_MODE_SHARED_WEP \
            )
            conn_wifi_ap.encryptMode = HCCAST_WIFI_ENCRYPT_MODE_NOT_HANDLE;
        hccast_wifi_mgr_connect(&conn_wifi_ap);
        if (hccast_wifi_mgr_get_connect_status())
        {
            hccast_wifi_mgr_udhcpc_start();
        }
        else
        {
            printf("%s(), line:%d. connect timeout!\n", __func__, __LINE__);
            memset(m_wifi_config.local_ip, 0, MAX_IP_STR_LEN);
            memset(m_connecting_ssid, 0, sizeof(m_connecting_ssid));

            if (network_first_flag)
            {
                data_mgr_wifi_ap_delete(0);//delete current wifi info.
                data_mgr_save();
            }

            usleep(50 * 1000);
            ctl_msg.msg_type = MSG_TYPE_NETWORK_WIFI_CONNECT_FAIL;
            api_control_send_msg(&ctl_msg);

            hccast_wifi_mgr_disconnect_no_message();

            pthread_mutex_lock(&m_service_en_mutex);
            if(network_service_enable_get())
            {
                app_wifi_switch_work_mode(WIFI_MODE_AP);
#ifdef HCLINK_SUPPORT
                cast_hclink_service_start();
#endif
            }
            pthread_mutex_unlock(&m_service_en_mutex);
        }
    }
    else
    {
        //No wif AP in flash, entering AP mode
        ctl_msg.msg_type = MSG_TYPE_NETWORK_WIFI_CONNECTED;
        api_control_send_msg(&ctl_msg);
        
        pthread_mutex_lock(&m_service_en_mutex);
        if(network_service_enable_get())
        {
            //No wif AP in flash, entering AP mode
            app_wifi_switch_work_mode(WIFI_MODE_AP);
#ifdef HCLINK_SUPPORT
            cast_hclink_service_start();
#endif
        }
        pthread_mutex_unlock(&m_service_en_mutex);

#ifdef SOC_HC15XX
        hccast_wifi_freq_mode_e mode = hccast_wifi_mgr_get_current_freq_mode();
        if (HCCAST_WIFI_FREQ_MODE_5G == mode)
        {
            app_softirqd_set_priority(CONFIG_SCHED_SOFTIRQD_PRIORITY - 1);
        }
        else
        {
            app_softirqd_set_priority(CONFIG_SCHED_SOFTIRQD_PRIORITY);
        }
#endif

#endif
        printf("%s(), line:%d. AP mode start\n", __FUNCTION__, __LINE__);
    }

connect_exit:
    pthread_mutex_lock(&m_wifi_state_mutex);
    m_wifi_config.wifi_connecting = false;
    pthread_mutex_unlock(&m_wifi_state_mutex);
    network_first_flag = false;

    return NULL;
}
#endif

//Connet wifi ap if there is valid wifi AP information in flash. Otherwise
//set device to AP mdoe
int network_connect(void)
{
    pthread_mutex_lock(&m_wifi_state_mutex);
    if (m_wifi_config.wifi_connecting)
    {
        pthread_mutex_unlock(&m_wifi_state_mutex);
        return API_SUCCESS;
    }

    m_wifi_config.wifi_connecting = true;

    pthread_t thread_id = 0;
    pthread_attr_t attr;
    //create the message task
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, 0x4000);
    pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED); //release task resource itself
    if (pthread_create(&thread_id, &attr, network_connect_task, NULL))
    {
        m_wifi_config.wifi_connecting = false;
        pthread_mutex_unlock(&m_wifi_state_mutex);
        pthread_attr_destroy(&attr);
        return API_FAILURE;
    }

    pthread_attr_destroy(&attr);
    pthread_mutex_unlock(&m_wifi_state_mutex);
    return API_SUCCESS;
}

#endif // NETWORK_SUPPORT

static void *network_plugout_reboot_task(void *arg)
{
    printf("%s\n", __func__);

    usleep(5 * 1000 * 1000);
    api_system_reboot();

    return NULL;
}

int network_plugout_reboot(void)
{
    pthread_t tid;
    pthread_attr_t attr;

    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, 0x2000);
    pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED); //release task resource itself
    pthread_create(&tid, &attr, network_plugout_reboot_task, NULL);
    pthread_attr_destroy(&attr);
}

WIFI_MODE_e app_wifi_get_work_mode()
{
    WIFI_MODE_e mode = WIFI_MODE_NONE;
    pthread_mutex_lock(&m_wifi_switch_mode_mutex);
    mode = m_wifi_config.mode;
    pthread_mutex_unlock(&m_wifi_switch_mode_mutex);

    return mode;
}

int app_wifi_switch_work_mode(WIFI_MODE_e wifi_mode)
{
    pthread_mutex_lock(&m_wifi_switch_mode_mutex);

    if (WIFI_MODE_STATION == wifi_mode)
    {
        if (hccast_wifi_mgr_get_hostap_status())
        {
            hccast_wifi_mgr_hostap_stop();
        }
        
    #ifdef __HCRTOS__
        if (!hccast_wifi_mgr_get_station_status())
        {
            hccast_wifi_mgr_enter_sta_mode();
        }
    #endif

        if (HCCAST_NET_WIFI_8800D == network_wifi_module_get())
        {
            char ap_ifname[32] = {0};
            char sta_ifname[32] = {0};
            hccast_wifi_mgr_get_ap_ifname(ap_ifname, sizeof(ap_ifname));
            hccast_wifi_mgr_get_sta_ifname(sta_ifname, sizeof(sta_ifname));

            hccast_net_set_if_updown(ap_ifname, HCCAST_NET_IF_DOWN);
            hccast_net_set_if_updown(sta_ifname, HCCAST_NET_IF_UP);
        }
    }
    else if (WIFI_MODE_AP == wifi_mode)
    {
    #ifdef __HCRTOS__
        if (hccast_wifi_mgr_get_station_status())
        {
            hccast_wifi_mgr_exit_sta_mode();
        }
    #endif

        if (HCCAST_NET_WIFI_8800D == network_wifi_module_get())
        {
            char ap_ifname[32] = {0};
            char sta_ifname[32] = {0};
            hccast_wifi_mgr_get_ap_ifname(ap_ifname, sizeof(ap_ifname));
            hccast_wifi_mgr_get_sta_ifname(sta_ifname, sizeof(sta_ifname));

            hccast_net_set_if_updown(sta_ifname, HCCAST_NET_IF_DOWN);
            hccast_net_set_if_updown(ap_ifname, HCCAST_NET_IF_UP);
        }

        if (!hccast_wifi_mgr_get_hostap_status()) 
        {
        #ifdef __HCRTOS__
            hostap_config_init();
        #endif
            hccast_wifi_mgr_hostap_start();
        #ifdef BR2_PACKAGE_PREBUILTS_HBT
            network_try_start_ble_hid_after_wifi();
        #endif
        }
        else if (2 == hccast_wifi_mgr_get_hostap_status()) // current status is disable
        {
        #ifdef __HCRTOS__
            hccast_wifi_mgr_hostap_enable();
            hccast_wifi_mgr_udhcpd_stop();
            hccast_wifi_mgr_udhcpd_start();
        #ifdef BR2_PACKAGE_PREBUILTS_HBT
            network_try_start_ble_hid_after_wifi();
        #endif
        #endif
        }
    }
    else if (WIFI_MODE_NONE == wifi_mode)
    {
        if (hccast_wifi_mgr_get_hostap_status())
        {      
            hccast_wifi_mgr_hostap_stop();
        }
    #ifdef __HCRTOS__
        if (hccast_wifi_mgr_get_station_status())
        {
            hccast_wifi_mgr_exit_sta_mode();
        }
    #endif
    }
    
    m_wifi_config.mode = wifi_mode;
    pthread_mutex_unlock(&m_wifi_switch_mode_mutex);
    return 0;
}
