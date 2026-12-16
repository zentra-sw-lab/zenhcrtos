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
#include <fcntl.h>

#ifdef __linux__
    #include <sys/prctl.h>
#endif

#include "hccast_net.h"
#include "hccast_wifi_mgr.h"
#include "hccast_wifi_ctrl.h"
#include "hccast_p2p_ctrl.h"
#include "hccast_mira.h"
#include "hccast_log.h"

#if defined(WIFI_RTL_SUPPORT) || defined(WIFI_WPAS_SUPPORT)

static pthread_t g_wifi_tid = 0;
static bool g_wifi_thread_running = false;
static pthread_mutex_t g_wifi_mutex = PTHREAD_MUTEX_INITIALIZER;

static int wifi_ctrl_msgCb_func(char *msg, size_t len)
{
    hccast_log(LL_INFO, "%s: len:%ld, %s\n", __func__, len, msg);
    return 0;
}

/**
 * The above function is used to split a string into several substrings.
 *
 * @param src The source string to be split.
 * @param separator the separator to use to split the string.
 * @param dest The address of the array that receives the substrings.
 * @param num the number of substrings
 *
 * @return the number of words in the string.
 */
static void split(char *src, const char *separator, char **dest, int *num)
{
    char *pNext;
    char *saveptr;
    int count = 0;
    if (src == NULL || strlen(src) == 0)
        return;
    if (separator == NULL || strlen(separator) == 0)
        return;
    pNext = (char *)strtok_r(src, separator, &saveptr);
    while (pNext != NULL)
    {
        *dest++ = pNext;
        ++count;
        pNext = (char *)strtok_r(NULL, separator, &saveptr);
    }
    *num = count;
}

#ifdef USE_IFNAME_DYN_GET

#include <dirent.h>

/**
 * It recursively traverses the /var/run/XXX directory and returns the names of all the network
 * interfaces it finds
 *
 * @param directory the directory to search for the interface name
 * @param ifname the interface name
 * @param n the number of interfaces
 *
 * @return the number of interfaces found.
 */
int get_ifname_forme_run_dir(const char *directory, char *ifname[], int *n)
{
    DIR *dir;
    static struct dirent *dirp;
    char sub_dir_path[512];
    *n = 0;

    // open directory
    if ((dir = opendir(directory)) == 0) return -1;

    while ((dirp = readdir(dir)) != NULL)
    {
        if (strncmp(dirp->d_name, ".", 1) == 0) continue;

        if (DT_SOCK == dirp->d_type /*&& 0 == strncasecmp (dirp->d_name, "wlan", 4)*/)
        {
            //printf("type:%d, name = %s/%s\n", dirp->d_type, directory, dirp->d_name);
            ifname[(*n)++] = dirp->d_name;
        }

        if (dirp->d_type == DT_DIR)
        {
            sprintf(sub_dir_path, "%s/%s", directory, dirp->d_name);
            get_ifname_forme_run_dir(sub_dir_path, ifname, n);
        }
    }

    closedir(dir);

    return 0;
}
#endif

int wifi_ctrl_run_cmd(const char *ifname, hccast_wifi_mode_e mode, char *cmd, char *result, unsigned int *len)
{
    char path[128] = {"\0"};
    char ap_ifname[32] = {0};
    char sta_ifname[32] = {0};
    char p2p_ifname[32] = {0};

#ifdef HC_RTOS
    int port = 0;

    if (eloop_is_run() != 1)
    {
        hccast_log(LL_ERROR, "%s: WPAS NO RUN!\n", __func__);
        return HCCAST_WIFI_ERR_CMD_WPAS_NO_RUN;
    }
#endif

    if (NULL == ifname || NULL == cmd || NULL == result || NULL == len || mode > HCCAST_WIFI_MODE_HOSTAP)
    {
        hccast_log(LL_ERROR, "param error!\n");
        return HCCAST_WIFI_ERR_CMD_PARAMS_ERROR;
    }

    wifi_ctrl_get_ap_ifname(ap_ifname, sizeof(ap_ifname));
    wifi_ctrl_get_sta_ifname(sta_ifname, sizeof(sta_ifname));
    wifi_ctrl_get_p2p_ifname(p2p_ifname, sizeof(p2p_ifname));

    if (HCCAST_WIFI_MODE_HOSTAP == mode)
    {
        snprintf(path, sizeof(path), "%s/%s", WIFI_CTRL_PATH_HOSTAP, ifname);

#ifdef HC_RTOS
        if (strcmp(ifname, ap_ifname) == 0)
        {
            port = WPA_CTRL_HOSTAPD_IFACE_PORT;
        }
        else if (strcmp(ifname, p2p_ifname) == 0)
        {
            port = WPA_CTRL_P2P_IFACE_PORT;
        }
        else
        {
            hccast_log(LL_ERROR, "%s mode error! (%d)\n", __func__, mode);
            return HCCAST_WIFI_ERR_CMD_PARAMS_ERROR;
        }
#endif
    }
    else if (HCCAST_WIFI_MODE_STA == mode)
    {
        snprintf(path, sizeof(path), "%s/%s", WIFI_CTRL_PATH_STA, ifname);

#ifdef HC_RTOS
        if (strcmp(ifname, sta_ifname) == 0)
        {
            port = WPA_CTRL_WPA_IFACE_PORT;
        }
        else if (strcmp(ifname, p2p_ifname) == 0)
        {
            port = WPA_CTRL_P2P_IFACE_PORT;
        }
        else
        {
            hccast_log(LL_ERROR, "%s mode error! (%d)\n", __func__, mode);
            return HCCAST_WIFI_ERR_CMD_PARAMS_ERROR;
        }
#endif
    }
    else
    {
        hccast_log(LL_ERROR, "mode error! (%d)\n", mode);
        return HCCAST_WIFI_ERR_CMD_PARAMS_ERROR;
    }

#ifdef __linux__
    if (access(path, F_OK)) // no exist
    {
        hccast_log(LL_ERROR, "ctrl_iface %s non-existent!\n", path);
        return HCCAST_WIFI_ERR_CMD_WPAS_NO_RUN;
    }
    else
    {
        //printf("ctrl_iface: %s ", path);
    }
#endif

    pthread_mutex_lock(&g_wifi_mutex);
#ifdef HC_RTOS
    struct wpa_ctrl *wpa_ctrl = wpa_ctrl_open(path, port);
#else
    struct wpa_ctrl *wpa_ctrl = wpa_ctrl_open(path);
#endif
    if (!wpa_ctrl)
    {
        hccast_log(LL_ERROR, "wpa_ctrl_open failed: %s!\n", strerror(errno));
        pthread_mutex_unlock(&g_wifi_mutex);
        return HCCAST_WIFI_ERR_CMD_WPAS_OPEN_FAILED;
    }

    size_t reply_capacity = *len;
    size_t reply_len = reply_capacity;
    int ret = wpa_ctrl_request(wpa_ctrl, cmd, strlen(cmd), result, &reply_len, (void *)wifi_ctrl_msgCb_func);
    if (reply_len > reply_capacity)
    {
        reply_len = reply_capacity;
    }
    *len = (unsigned int)reply_len;
    result[*len] = 0;

    if (memcmp(result, "FAIL", 4) == 0)
    {
        // hccast_log(LL_ERROR, "run cmd: %s!\n", cmd);
        ret = HCCAST_WIFI_ERR_CMD_RUN_FAILED;
    }

    if (ret)
    {
        hccast_log(LL_ERROR, "run cmd: %s!\n", cmd);
    }

    hccast_log(LL_SPEW, "result:%s\n", result);

    wpa_ctrl_close(wpa_ctrl);
    pthread_mutex_unlock(&g_wifi_mutex);

    return ret;
}

static void *wifi_ctrl_thread(void *arg)
{
#ifdef __linux__
    prctl(PR_SET_NAME, __func__);
#endif

    int aErr = -1;
    int flags = -1;
    int wlan_fd = -1;
    bool start_mira = false;
    char ctrl_iface[64];
    char sta_ifname[32] = {0};
    struct wpa_ctrl *wlan_recv = NULL;

    wifi_ctrl_get_sta_ifname(sta_ifname, sizeof(sta_ifname));
    hccast_wifi_mgr_event_callback func = (hccast_wifi_mgr_event_callback) arg;

    hccast_wifi_hostap_conf_t hostap_conf;
    wifi_ctrl_hostap_get_config(&hostap_conf);

#ifdef __linux__
    // wlan
    snprintf(ctrl_iface, sizeof(ctrl_iface), "%s/%s", WIFI_CTRL_PATH_STA, sta_ifname);
    if (access(ctrl_iface, F_OK)) // no exist
    {
        hccast_log(LL_ERROR, "ctrl_iface: %s non-existent!\n", ctrl_iface);
        goto EXIT;
    }
#else
    snprintf(ctrl_iface, sizeof(ctrl_iface), "%s/%s", WIFI_CTRL_PATH_STA, sta_ifname);
#endif

#ifdef HC_RTOS
    wlan_recv = wpa_ctrl_open(ctrl_iface, WPA_CTRL_WPA_IFACE_PORT);
#else
    wlan_recv = wpa_ctrl_open(ctrl_iface);
#endif
    if (!wlan_recv)
    {
        hccast_log(LL_ERROR, "wlan_recv wpa_ctrl_open failed.\n");
        goto EXIT;
    }

    aErr = wpa_ctrl_attach(wlan_recv);
    if (aErr)
    {
        hccast_log(LL_ERROR, "wlan_recv wpa_ctrl_attach failed!\n");
        goto EXIT;
    }

    wlan_fd = wpa_ctrl_get_fd(wlan_recv);

#ifdef HC_RTOS
    flags = fcntl(wlan_fd, F_GETFL, 0);
    if (flags == -1)
    {
        hccast_log(LL_ERROR, "fcntl(F_GETFL) failed");
        goto EXIT;
    }
    if (fcntl(wlan_fd, F_SETFL, flags | O_NONBLOCK) == -1)
    {
        hccast_log(LL_ERROR, "fcntl(F_SETFL) failed");
        goto EXIT;
    }
#endif

    fd_set fds;
    FD_ZERO(&fds);
    FD_SET(wlan_fd, &fds);

    char val[16] = {0};
    char aResp[1024] = {0};
    size_t aRespN;
    struct timeval tv = { 0, 0 };

    while (g_wifi_thread_running)
    {
        FD_ZERO(&fds);
        FD_SET(wlan_fd, &fds);
        //FD_SET(p2p_fd, &fds);
        tv.tv_usec = 500 * 1000;

        aErr = select(wlan_fd + 1, &fds, NULL, NULL, &tv);
        if (aErr < 0)
        {
            if (errno == EINTR)
            {
                continue;
            }

            hccast_log(LL_ERROR, "select error!\n");
            goto EXIT;
        }
        else if (aErr == 0)
        {
            continue;
        }

        if (FD_ISSET(wlan_fd, &fds))
        {
            //while (wpa_ctrl_pending(wlan_recv) > 0)
            {
                aRespN = sizeof aResp - 1;
                aErr = wpa_ctrl_recv(wlan_recv, aResp, &aRespN);
                if (aErr)
                {
                    if (errno == EAGAIN)
                    {
                        continue;
                    }

                    hccast_log(LL_ERROR, "wpa recv error.\n");
                    goto EXIT;
                }
                aResp[aRespN] = '\0';
                hccast_log(LL_DEBUG, " %s\n", aResp);

                if (!strncmp(aResp + 3, WPA_EVENT_CONNECTED, strlen(WPA_EVENT_CONNECTED)))
                {
                    hccast_log(LL_NOTICE, "Event: WLAN CONNECTED SUCCESS\n");
                }
                else if (!strncmp(aResp + 3, WPA_EVENT_DISCONNECTED, strlen(WPA_EVENT_DISCONNECTED)))
                {
                    if (hccast_wifi_mgr_get_cur_wifi_model())
                    {
                        func(HCCAST_WIFI_DISCONNECT, NULL, NULL);
                    }
                }
                else if (!strncmp(aResp + 3, WPA_EVENT_TEMP_DISABLED, strlen(WPA_EVENT_TEMP_DISABLED)))
                {
                    memset(val, 0, sizeof(val));
                    result_get(aResp, " ", "reason", val, sizeof(val));
                    if (strstr(val, "WRONG_KEY")) // reason=WRONG_KEY
                    {
                        func(HCCAST_WIFI_PWD_ERROR, NULL, NULL);
                    }
                }
                else if (!strncmp(aResp + 3, WPA_EVENT_NETWORK_NOT_FOUND, strlen(WPA_EVENT_NETWORK_NOT_FOUND)))
                {
                    func(HCCAST_WIFI_SSID_NOT_FOUND, NULL, NULL); // CTRL-EVENT-NETWORK-NOT-FOUND
                }
                else if (!strncmp(aResp + 3, AP_EVENT_ENABLED, strlen(AP_EVENT_ENABLED)))
                {
                    hccast_log(LL_NOTICE, "Event: AP ENABLED\n");
                    if (hostap_conf.channel == 0 && func) // enable acs
                    {
                        func(HCCAST_WIFI_HOSTAP_ENABLE, NULL, NULL);
                    }
                    start_mira = false;
                }
                else if (!strncmp(aResp + 3, ACS_EVENT_STARTED, strlen(ACS_EVENT_STARTED)))
                {
                    hccast_log(LL_NOTICE, "Event: ACS STARTED\n");
                }
                else if (!strncmp(aResp + 3, ACS_EVENT_COMPLETED, strlen(ACS_EVENT_COMPLETED)))
                {
                    hccast_log(LL_NOTICE, "Event: ACS COMPLETED\n");
                }
                else if (!strncmp(aResp + 3, ACS_EVENT_FAILED, strlen(ACS_EVENT_FAILED)))
                {
                    hccast_log(LL_NOTICE, "Event: ACS FAILED\n");
                }
            }
        }
    }

EXIT:
    if (wlan_recv)
    {
        aErr = wpa_ctrl_detach(wlan_recv);
        wpa_ctrl_close(wlan_recv);
    }
    g_wifi_thread_running = false;

    hccast_log(LL_NOTICE, "<%s end!>\n", __func__);

    return NULL;
}

int wifi_ctrl_wpas_init(hccast_wifi_mgr_event_callback func)
{
    pthread_attr_t attr;
    int ret = HCCAST_WIFI_ERR_NO_ERROR;

    pthread_mutex_lock(&g_wifi_mutex);
    if (g_wifi_thread_running)
    {
        hccast_log(LL_NOTICE, "wifi already init!\n");
        pthread_mutex_unlock(&g_wifi_mutex);
        return HCCAST_WIFI_ERR_INITTED;
    }

    ret = pthread_attr_init(&attr);
    if (ret != 0)
    {
        hccast_log(LL_ERROR, "%s pthread_attr_init error.\n", __func__);
        pthread_mutex_unlock(&g_wifi_mutex);
        return ret;
    }

    ret = pthread_attr_setstacksize(&attr, 16 * 1024);
    if (ret != 0)
    {
        hccast_log(LL_ERROR, "%s pthread_attr_setstacksize error.\n", __func__);
        pthread_attr_destroy(&attr);
        pthread_mutex_unlock(&g_wifi_mutex);
        return ret;
    }

    //pthread_mutex_lock(&g_wifi_mutex);
    g_wifi_thread_running = true;
    if (pthread_create(&g_wifi_tid, &attr, wifi_ctrl_thread, func) != 0)
    {
        g_wifi_thread_running = false;
        hccast_log(LL_ERROR, "create wifi thread error.\n");
        pthread_attr_destroy(&attr);
        pthread_mutex_unlock(&g_wifi_mutex);
        return HCCAST_WIFI_ERR_CMD_RUN_FAILED;
    }

    pthread_attr_destroy(&attr);
    //pthread_detach(g_wifi_tid);
    pthread_mutex_unlock(&g_wifi_mutex);
    return HCCAST_WIFI_ERR_NO_ERROR;
}

int wifi_ctrl_wpas_uninit()
{
    pthread_mutex_lock(&g_wifi_mutex);
    if (g_wifi_tid)
    {
        g_wifi_thread_running = false;
        pthread_join(g_wifi_tid, NULL);
        g_wifi_tid = 0;
    }
    pthread_mutex_unlock(&g_wifi_mutex);

    return HCCAST_WIFI_ERR_NO_ERROR;
}

int wifi_ctrl_wpas_get_capability(char *type, char *res, size_t res_len)
{
    char cmd[512] = {0};
    char reply[1024] = {0};
    char sta_ifname[32] = {0};
    int ret = HCCAST_WIFI_ERR_NO_ERROR;
    unsigned int len = sizeof(reply) - 1;

    wifi_ctrl_get_sta_ifname(sta_ifname, sizeof(sta_ifname));
    sprintf(cmd, "GET_CAPABILITY %s", type);
    ret = wifi_ctrl_run_cmd(sta_ifname, HCCAST_WIFI_MODE_STA, cmd, reply, &len);
    if (ret < 0 || len == 0)
    {
        hccast_log(LL_ERROR, "%s run error!\n", cmd);
        return ret;
    }

    if (res_len >= len)
    {
        memcpy(res, reply, strlen(reply));
    }

    return ret;
}

int wifi_ctrl_wpas_do_ap_connect(const hccast_wifi_ap_info_t *ap_info)
{
    char cmd[256] = {0};
    char reply[1024] = {0};
    char sta_ifname[32] = {0};
    int i = 0;
    int net_id = -1;
    int scan_ssid = 1;//for find out hidden wifi.
    int ret = HCCAST_WIFI_ERR_NO_ERROR;
    unsigned int len = sizeof(reply) - 1;

    if (NULL == ap_info)
    {
        hccast_log(LL_ERROR, "ap = null!\n");
        return HCCAST_WIFI_ERR_INITTED;
    }

    if (strlen(ap_info->ssid) == 0)
    {
        hccast_log(LL_ERROR, "ssid = null!\n");
        return HCCAST_WIFI_ERR_INITTED;
    }

    // step 1a: check ap ssid exist?
    hccast_wifi_list_net_result_t *net_res = NULL;
    net_res = (hccast_wifi_list_net_result_t *)calloc(1, sizeof(hccast_wifi_list_net_result_t));
    if (net_res == NULL)
    {
        hccast_log(LL_ERROR, "%s %d calloc fail\n", __func__, __LINE__);
        return HCCAST_WIFI_ERR_MEM;
    }

    wifi_ctrl_get_sta_ifname(sta_ifname, sizeof(sta_ifname));
    ret = wifi_ctrl_wpas_get_list_net(sta_ifname, net_res);
    if (ret < 0)
    {
        hccast_log(LL_ERROR, "%s, ret = %d\n", cmd, ret);
        if (net_res)
        {
            free(net_res);
        }
        return ret;
    }

    for (i = 0; i < net_res->net_num; i++)
    {
        hccast_log(LL_INFO, "%d net id: %s, ssid: %s\n", i, net_res->netinfo[i].net_id, net_res->netinfo[i].ssid);
        if (!strncmp(net_res->netinfo[i].ssid, ap_info->ssid, sizeof(net_res->netinfo[i].ssid)))
        {
            net_id = atoi(net_res->netinfo[i].net_id);

            // step 1b: del exist NETWORK
            sprintf(cmd, "%s %d", "REMOVE_NETWORK", net_id);
            ret = wifi_ctrl_run_cmd(sta_ifname, HCCAST_WIFI_MODE_STA, cmd, reply, &len);
            if (ret < 0 || len == 0)
            {
                hccast_log(LL_ERROR, "%s, ret = %d\n", cmd, ret);
                if (net_res)
                {
                    free(net_res);
                }

                return ret;
            }

            net_id = -1;
            break;
        }
    }

    if (i >= APLIST_NUM)
    {
        hccast_log(LL_WARNING, "aplist num is full, will set net_id: 0!\n");
        net_id = 0;
    }
    else if (-1 == net_id)
    {
        // step 1: ADD_NETWORK
        sprintf(cmd, "%s", "ADD_NETWORK");
        hccast_log(LL_DEBUG, "cmd: %s\n", cmd);
        ret = wifi_ctrl_run_cmd(sta_ifname, HCCAST_WIFI_MODE_STA, cmd, reply, &len);
        if (ret < 0 || len == 0)
        {
            hccast_log(LL_ERROR, "%s, ret = %d\n", cmd, ret);
            if (net_res)
            {
                free(net_res);
            }
            return ret;
        }
        net_id = atoi(reply);
    }
    else
    {
        hccast_log(LL_NOTICE, "-> foud id: %d, ssid: \"%s\"\n", net_id, net_res->netinfo[i].ssid);
    }

    // step 2a: set_network 0 ssid "ap"
    memset(reply, 0, sizeof(reply));
    len = sizeof(reply) - 1;
    sprintf(cmd, "SET_NETWORK %d ssid \"%s\"", net_id, ap_info->ssid);
    hccast_log(LL_DEBUG, "cmd: %s\n", cmd);
    ret = wifi_ctrl_run_cmd(sta_ifname, HCCAST_WIFI_MODE_STA, cmd, reply, &len);
    if (ret < 0 || len == 0)
    {
        hccast_log(LL_ERROR, "%s, ret = %d", cmd, ret);
        if (net_res)
        {
            free(net_res);
        }
        return ret;
    }

    if (!strcmp(reply, "ok"))
    {
        hccast_log(LL_ERROR, "%s %d: %s\n", __func__, __LINE__, reply);

        if (net_res)
        {
            free(net_res);
        }
        return HCCAST_WIFI_ERR_CMD_RUN_FAILED;
    }

    // step 2b: bssid 0 "bssid"
#if 0
    memset(reply, 0, sizeof(reply));
    len = sizeof(reply) - 1;
    sprintf(cmd, "BSSID %d \"%s\"", net_id, ap_info->bssid);
    hccast_log(LL_DEBUG, "cmd: %s\n", cmd);
    ret = wifi_ctrl_run_cmd(sta_ifname, HCCAST_WIFI_MODE_STA, cmd, reply, &len);
    if (ret < 0 || len == 0)
    {
        printf("%s, ret = %d", cmd, ret);
        if (net_res)
        {
            free(net_res);
        }
        return ret;
    }

    if (!strcmp(reply, "ok"))
    {
        hccast_log(LL_ERROR, "%s %d: %s\n", __func__, __LINE__, reply);

        if (net_res)
        {
            free(net_res);
        }
        return -1;
    }
#endif

    // step 3a: WPA3
    if (strlen(ap_info->pwd) >= 8 \
        && HCCAST_WIFI_ENCRYPT_MODE_WPA2PSK_SAE == ap_info->encryptMode)
    {
        memset(reply, 0, sizeof(reply));
        len = sizeof(reply) - 1;
        sprintf(cmd, "SET_NETWORK %d sae_password \"%s\"", net_id, ap_info->pwd); //
        hccast_log(LL_DEBUG, "cmd: %s\n", cmd);
        ret = wifi_ctrl_run_cmd(sta_ifname, HCCAST_WIFI_MODE_STA, cmd, reply, &len);
        if (ret < 0 || len == 0)
        {
            hccast_log(LL_ERROR, "%s, ret = %d\n", cmd, ret);

            if (net_res)
            {
                free(net_res);
            }
            return ret;
        }

        if (!strcmp(reply, "ok"))
        {
            hccast_log(LL_ERROR, "%s %d: %s\n", __func__, __LINE__, reply);

            if (net_res)
            {
                free(net_res);
            }
            return HCCAST_WIFI_ERR_CMD_RUN_FAILED;
        }

        memset(reply, 0, sizeof(reply));
        len = sizeof(reply) - 1;
        sprintf(cmd, "SET_NETWORK %d key_mgmt SAE", net_id); //
        hccast_log(LL_DEBUG, "cmd: %s\n", cmd);
        ret = wifi_ctrl_run_cmd(sta_ifname, HCCAST_WIFI_MODE_STA, cmd, reply, &len);
        if (ret < 0 || len == 0)
        {
            hccast_log(LL_ERROR, "%s, ret = %d\n", cmd, ret);

            if (net_res)
            {
                free(net_res);
            }
            return ret;
        }

        if (!strcmp(reply, "ok"))
        {
            hccast_log(LL_ERROR, "%s %d: %s\n", __func__, __LINE__, reply);

            if (net_res)
            {
                free(net_res);
            }
            return HCCAST_WIFI_ERR_CMD_RUN_FAILED;
        }

        memset(reply, 0, sizeof(reply));
        len = sizeof(reply) - 1;
        sprintf(cmd, "SET_NETWORK %d ieee80211w 2", net_id); //
        hccast_log(LL_DEBUG, "cmd: %s\n", cmd);
        ret = wifi_ctrl_run_cmd(sta_ifname, HCCAST_WIFI_MODE_STA, cmd, reply, &len);
        if (ret < 0 || len == 0)
        {
            hccast_log(LL_ERROR, "%s, ret = %d\n", cmd, ret);

            if (net_res)
            {
                free(net_res);
            }
            return ret;
        }

        if (!strcmp(reply, "ok"))
        {
            hccast_log(LL_ERROR, "%s\n", reply);

            if (net_res)
            {
                free(net_res);
            }
            return HCCAST_WIFI_ERR_CMD_RUN_FAILED;
        }
    }
    // step 3b: WPA/WPA2
    else if (strlen(ap_info->pwd) >= 8 && \
             (HCCAST_WIFI_ENCRYPT_MODE_WPA2PSK_TKIP == ap_info->encryptMode \
              || HCCAST_WIFI_ENCRYPT_MODE_WPA2PSK_AES == ap_info->encryptMode \
              || HCCAST_WIFI_ENCRYPT_MODE_WPAPSK_AES == ap_info->encryptMode \
              || HCCAST_WIFI_ENCRYPT_MODE_NOT_HANDLE == ap_info->encryptMode) \
            )
    {
        memset(reply, 0, sizeof(reply));
        len = sizeof(reply) - 1;
        sprintf(cmd, "SET_NETWORK %d psk \"%s\"", net_id, ap_info->pwd);
        hccast_log(LL_DEBUG, "cmd: %s\n", cmd);
        ret = wifi_ctrl_run_cmd(sta_ifname, HCCAST_WIFI_MODE_STA, cmd, reply, &len);
        if (ret < 0 || len == 0)
        {
            hccast_log(LL_ERROR, "%s, ret = %d\n", cmd, ret);

            if (net_res)
            {
                free(net_res);
            }
            return ret;
        }

        if (!strcmp(reply, "ok"))
        {
            hccast_log(LL_ERROR, "%s\n", reply);

            if (net_res)
            {
                free(net_res);
            }
            return HCCAST_WIFI_ERR_CMD_RUN_FAILED;
        }

        if (HCCAST_WIFI_ENCRYPT_MODE_NOT_HANDLE == ap_info->encryptMode)
            goto DO_CONN;

        memset(reply, 0, sizeof(reply));
        len = sizeof(reply) - 1;
        sprintf(cmd, "SET_NETWORK %d key_mgmt WPA-PSK", net_id); //
        hccast_log(LL_DEBUG, "cmd: %s\n", cmd);
        ret = wifi_ctrl_run_cmd(sta_ifname, HCCAST_WIFI_MODE_STA, cmd, reply, &len);
        if (ret < 0 || len == 0)
        {
            hccast_log(LL_ERROR, "%s, ret = %d\n", cmd, ret);

            if (net_res)
            {
                free(net_res);
            }
            return ret;
        }

        if (!strcmp(reply, "ok"))
        {
            hccast_log(LL_ERROR, "%s %d: %s\n", __func__, __LINE__, reply);

            if (net_res)
            {
                free(net_res);
            }
            return HCCAST_WIFI_ERR_CMD_RUN_FAILED;
        }
    }
    // step 3c: WEP
    else if (strlen(ap_info->pwd) >= 8 && \
             (HCCAST_WIFI_ENCRYPT_MODE_OPEN_WEP == ap_info->encryptMode \
              || HCCAST_WIFI_ENCRYPT_MODE_SHARED_WEP == ap_info->encryptMode)
            )
    {
        // SET_NETWORK 0 key_mgmt NONE
        // SET_NETWORK 0 wep_key0 passwd
        // SET_NETWORK 0 wep_tx_keyidx 0
        // SET_NETWORK %d auth_alg SHARED (only share mode)
        memset(reply, 0, sizeof(reply));
        len = sizeof(reply) - 1;
        sprintf(cmd, "SET_NETWORK %d key_mgmt NONE", net_id);
        hccast_log(LL_DEBUG, "cmd: %s\n", cmd);
        ret = wifi_ctrl_run_cmd(sta_ifname, HCCAST_WIFI_MODE_STA, cmd, reply, &len);
        if (ret < 0 || len == 0)
        {
            hccast_log(LL_ERROR, "%s, ret = %d\n", cmd, ret);

            if (net_res)
            {
                free(net_res);
            }
            return ret;
        }

        if (!strcmp(reply, "ok"))
        {
            hccast_log(LL_ERROR, "%s\n", reply);

            if (net_res)
            {
                free(net_res);
            }
            return HCCAST_WIFI_ERR_CMD_RUN_FAILED;
        }

        memset(reply, 0, sizeof(reply));
        len = sizeof(reply) - 1;

        if (strlen(ap_info->pwd) == WEP_PASSWD_ASCII_LEN_5 || strlen(ap_info->pwd) == WEP_PASSWD_ASCII_LEN_13)
            sprintf(cmd, "SET_NETWORK %d wep_key%d \"%s\"", net_id, ap_info->keyIdx, ap_info->pwd);
        else if (strlen(ap_info->pwd) == WEP_PASSWD_HEX_LEN_10 || strlen(ap_info->pwd) == WEP_PASSWD_HEX_LEN_26)
            sprintf(cmd, "SET_NETWORK %d wep_key%d %s", net_id, ap_info->keyIdx, ap_info->pwd);
        else
            sprintf(cmd, "SET_NETWORK %d wep_key%d %s", net_id, ap_info->keyIdx, ap_info->pwd);

        hccast_log(LL_DEBUG, "cmd: %s\n", cmd);
        ret = wifi_ctrl_run_cmd(sta_ifname, HCCAST_WIFI_MODE_STA, cmd, reply, &len);
        if (ret < 0 || len == 0)
        {
            hccast_log(LL_ERROR, "%s, ret = %d\n", cmd, ret);

            if (net_res)
            {
                free(net_res);
            }
            return ret;
        }

        if (!strcmp(reply, "ok"))
        {
            hccast_log(LL_ERROR, "%s %d: %s\n", __func__, __LINE__, reply);

            if (net_res)
            {
                free(net_res);
            }
            return HCCAST_WIFI_ERR_CMD_RUN_FAILED;
        }

        memset(reply, 0, sizeof(reply));
        len = sizeof(reply) - 1;
        sprintf(cmd, "SET_NETWORK %d wep_tx_keyidx %d", net_id, ap_info->keyIdx);
        hccast_log(LL_DEBUG, "cmd: %s\n", cmd);
        ret = wifi_ctrl_run_cmd(sta_ifname, HCCAST_WIFI_MODE_STA, cmd, reply, &len);
        if (ret < 0 || len == 0)
        {
            hccast_log(LL_ERROR, "%s, ret = %d\n", cmd, ret);

            if (net_res)
            {
                free(net_res);
            }
            return ret;
        }

        if (!strcmp(reply, "ok"))
        {
            hccast_log(LL_ERROR, "%s %d: %s\n", __func__, __LINE__, reply);

            if (net_res)
            {
                free(net_res);
            }
            return HCCAST_WIFI_ERR_CMD_RUN_FAILED;
        }

        if (HCCAST_WIFI_ENCRYPT_MODE_SHARED_WEP == ap_info->encryptMode)
        {
            memset(reply, 0, sizeof(reply));
            len = sizeof(reply) - 1;
            sprintf(cmd, "SET_NETWORK %d auth_alg SHARED", net_id);
            hccast_log(LL_DEBUG, "cmd: %s\n", cmd);
            ret = wifi_ctrl_run_cmd(sta_ifname, HCCAST_WIFI_MODE_STA, cmd, reply, &len);
            if (ret < 0 || len == 0)
            {
                hccast_log(LL_ERROR, "%s, ret = %d\n", cmd, ret);

                if (net_res)
                {
                    free(net_res);
                }
                return ret;
            }

            if (!strcmp(reply, "ok"))
            {
                hccast_log(LL_ERROR, "%s %d: %s\n", __func__, __LINE__, reply);

                if (net_res)
                {
                    free(net_res);
                }
                return HCCAST_WIFI_ERR_CMD_RUN_FAILED;
            }
        }
    }
    // step 3d: OPEN
    else
    {
        memset(reply, 0, sizeof(reply));
        len = sizeof(reply) - 1;
        sprintf(cmd, "SET_NETWORK %d key_mgmt NONE", net_id);
        hccast_log(LL_DEBUG, "cmd: %s\n", cmd);
        ret = wifi_ctrl_run_cmd(sta_ifname, HCCAST_WIFI_MODE_STA, cmd, reply, &len);
        if (ret < 0 || len == 0)
        {
            hccast_log(LL_ERROR, "%s, ret = %d\n", cmd, ret);

            if (net_res)
            {
                free(net_res);
            }
            return ret;
        }

        if (!strcmp(reply, "ok"))
        {
            hccast_log(LL_ERROR, "%s %d: %s\n", __func__, __LINE__, reply);

            if (net_res)
            {
                free(net_res);
            }
            return HCCAST_WIFI_ERR_CMD_RUN_FAILED;
        }
    }

#if 0
    // step 4: enable_network 0
    memset(reply, 0, sizeof(reply));
    len = sizeof(reply) - 1;
    sprintf(cmd, "ENABLE_NETWORK %d", net_id);
    printf("cmd: %s\n", cmd);
    ret = wifi_ctrl_run_cmd(sta_ifname, HCCAST_WIFI_MODE_STA, cmd, reply, &len);
    if (ret < 0 || len == 0)
    {
        printf("%s, ret = %d\n", cmd, ret);
        return ret;
    }

    printf("reply = \n%s\n", reply);
    if (!strcmp(reply, "ok"))
    {
        printf("%s\n", reply);
        return -1;
    }
#endif

DO_CONN:
    if (ap_info->special_ap)
    {
        memset(reply, 0, sizeof(reply));
        len = sizeof(reply) - 1;
        sprintf(cmd, "SET_NETWORK %d scan_ssid %d", net_id, scan_ssid);
        hccast_log(LL_DEBUG, "cmd: %s\n", cmd);
        ret = wifi_ctrl_run_cmd(sta_ifname, HCCAST_WIFI_MODE_STA, cmd, reply, &len);
        if (ret < 0 || len == 0)
        {
            hccast_log(LL_ERROR, "%s, ret = %d\n", cmd, ret);

            if (net_res)
            {
                free(net_res);
            }
            return ret;
        }
    }

    // step 5: select_network 0
    memset(reply, 0, sizeof(reply));
    len = sizeof(reply) - 1;
    sprintf(cmd, "SELECT_NETWORK %d", net_id);
    hccast_log(LL_DEBUG, "cmd: %s\n", cmd);
    ret = wifi_ctrl_run_cmd(sta_ifname, HCCAST_WIFI_MODE_STA, cmd, reply, &len);
    if (ret < 0 || len == 0)
    {
        hccast_log(LL_ERROR, "%s, ret = %d\n", cmd, ret);

        if (net_res)
        {
            free(net_res);
        }
        return ret;
    }
    //printf("reply = %s\n", reply);
    if (!strcmp(reply, "ok"))
    {
        hccast_log(LL_ERROR, "%s %d: %s\n", __func__, __LINE__, reply);

        if (net_res)
        {
            free(net_res);
        }
        return HCCAST_WIFI_ERR_CMD_RUN_FAILED;
    }

    if (net_res)
    {
        free(net_res);
    }

    return ret;
}

int wifi_ctrl_wpas_do_ap_disconnect(void)
{
    char cmd[256] = {0};
    char reply[1024] = {0};
    char sta_ifname[32] = {0};
    int net_id = -1;
    int ret = HCCAST_WIFI_ERR_NO_ERROR;
    unsigned int len = sizeof(reply) - 1;

    wifi_ctrl_get_sta_ifname(sta_ifname, sizeof(sta_ifname));
    // disconnect
    sprintf(cmd, "%s", "DISCONNECT");
    ret = wifi_ctrl_run_cmd(sta_ifname, HCCAST_WIFI_MODE_STA, cmd, reply, &len);
    if (ret < 0 || len == 0)
    {
        hccast_log(LL_ERROR, "%s run error!\n", cmd);
        return ret;
    }

    // get list net works
    memset(reply, 0, sizeof(reply));
    len = sizeof(reply) - 1;

    hccast_wifi_list_net_result_t *net_res = NULL;
    net_res = (hccast_wifi_list_net_result_t *)calloc(1, sizeof(hccast_wifi_list_net_result_t));
    if (net_res == NULL)
    {
        hccast_log(LL_ERROR, "%s %d calloc fail\n", __func__, __LINE__);
        return HCCAST_WIFI_ERR_MEM;
    }

    ret = wifi_ctrl_wpas_get_list_net(sta_ifname, net_res);
    if (ret < 0)
    {
        hccast_log(LL_ERROR, "%s, ret = %d\n", cmd, ret);

        if (net_res)
        {
            free(net_res);
        }
        return ret;
    }

    // disable_network
    for (int i = 0; i < net_res->net_num; i++)
    {
        if (!strstr(net_res->netinfo[i].flags, "DISABLED"))
        {
            memset(reply, 0, sizeof(reply));
            len = sizeof(reply) - 1;
            sprintf(cmd, "DISABLE_NETWORK %s", net_res->netinfo[i].net_id);
            hccast_log(LL_DEBUG, "cmd: %s\n", cmd);
            ret = wifi_ctrl_run_cmd(sta_ifname, HCCAST_WIFI_MODE_STA, cmd, reply, &len);
            if (ret < 0 || len == 0)
            {
                hccast_log(LL_ERROR, "%s run error!\n", cmd);

                if (net_res)
                {
                    free(net_res);
                }
                return ret;
            }
        }
    }

    if (net_res)
    {
        free(net_res);
    }

    return ret;
}

int wifi_ctrl_wpas_get_status(const char *ifname, hccast_wifi_mode_e mode, hccast_wifi_status_result_t *result)
{
    int ret = HCCAST_WIFI_ERR_NO_ERROR;
    char val[512] = {0};
    char reply[1024] = {0};
    unsigned int len = sizeof(reply) - 1;
    char *cmd = "STATUS-NO_EVENTS";

    if (NULL == result || NULL == ifname)
    {
        hccast_log(LL_ERROR, "param error!\n");
        ret = HCCAST_WIFI_ERR_CMD_PARAMS_ERROR;
        goto ERROR;
    }

    memset(result, 0x00, sizeof(hccast_wifi_status_result_t));
    ret = wifi_ctrl_run_cmd(ifname, mode, cmd, reply, &len);
    if (ret < 0 || len == 0)
    {
        hccast_log(LL_ERROR, "%s run error!\n", cmd);
        goto ERROR;
    }

    if (strncmp(reply, "FAIL", 4) == 0)
    {
        hccast_log(LL_ERROR, "%s (FAIL)\n", cmd);
        ret = HCCAST_WIFI_ERR_CMD_RUN_FAILED;
        goto ERROR;
    }

    result_get(reply, "\n", "bssid", result->bssid, sizeof(result->bssid));

    if (result_get(reply, "\n", "freq", val, sizeof(val)) == 0)
    {
        result->freq = strtol(val, NULL, 10);
    }

    result_get(reply, "\n", "ssid", val, sizeof(val));
    wifi_ctrl_chinese_conversion(val);

    memcpy(result->ssid, val, sizeof(result->ssid));

    if (result_get(reply, "\n", "id", val, sizeof(val)) == 0)
    {
        result->id = strtol(val, NULL, 10);
    }

    result_get(reply, "\n", "mode", result->mode, sizeof(result->mode));
    result_get(reply, "\n", "pairwise_cipher", result->pairwise_cipher, sizeof(result->pairwise_cipher));
    result_get(reply, "\n", "group_cipher", result->group_cipher, sizeof(result->group_cipher));
    result_get(reply, "\n", "key_mgmt", result->key_mgmt, sizeof(result->key_mgmt));
    result_get(reply, "\n", "wpa_state", result->wpa_state, sizeof(result->wpa_state));
    result_get(reply, "\n", "ip_address", result->ip_address, sizeof(result->ip_address));
    result_get(reply, "\n", "address", result->address, sizeof(result->address));
    result_get(reply, "\n", "uuid", result->uuid, sizeof(result->uuid));
    result_get(reply, "\n", "p2p_device_address", result->p2p_device_address, sizeof(result->p2p_device_address));

ERROR:
    return ret;
}

int wifi_ctrl_wpas_get_connect_status(void)
{
    char ifname[32] = {0};
    int ret = HCCAST_WIFI_ERR_NO_ERROR;
    hccast_wifi_status_result_t res = {0};

#ifdef HC_RTOS
    if (hccast_wifi_mgr_get_hostap_status())
    {
        hccast_log(LL_INFO, "%d get_connect_status: %d.\n", __LINE__, ret);
        return ret;
    }
#endif

    wifi_ctrl_get_sta_ifname(ifname, sizeof(ifname));
    ret = wifi_ctrl_wpas_get_status(ifname, HCCAST_WIFI_MODE_STA, &res);

    if (ret < 0)
    {
        hccast_log(LL_ERROR, "get connect status failed!\n");
        return 0;
    }

    if (strlen(res.ssid) > 0 && !strcmp(res.wpa_state, "COMPLETED"))
    {
        ret = 1;
    }
    else
    {
        ret = 0;
        hccast_log(LL_INFO, "get_connect_status: %s.\n", res.wpa_state);
    }

    return ret;
}

int wifi_ctrl_wpas_get_signal_poll(hccast_wifi_signal_poll_result_t *result)
{
    char val[512] = {0};
    char reply[1024] = {0};
    char sta_ifname[32] = {0};
    char *cmd = "SIGNAL_POLL";
    int ret = HCCAST_WIFI_ERR_NO_ERROR;
    unsigned int len = sizeof(reply) - 1;

    if (NULL == result)
    {
        ret = HCCAST_WIFI_ERR_CMD_PARAMS_ERROR;
        hccast_log(LL_ERROR, "[%s-%d]: param error!\n", __func__, __LINE__);
        goto ERROR;
    }

    wifi_ctrl_get_sta_ifname(sta_ifname, sizeof(sta_ifname));
    memset(result, 0x00, sizeof(hccast_wifi_signal_poll_result_t));

    ret = wifi_ctrl_run_cmd(sta_ifname, HCCAST_WIFI_MODE_STA, cmd, reply, &len);
    if (ret < 0 || len == 0)
    {
        hccast_log(LL_ERROR, "%s run error!\n", cmd);
        goto ERROR;
    }

    if (strncmp(reply, "FAIL", 4) == 0)
    {
        ret = HCCAST_WIFI_ERR_CMD_RUN_FAILED;
        hccast_log(LL_ERROR, "%s (FAIL)\n", cmd);
        goto ERROR;
    }

    if (result_get(reply, "\n", "RSSI", val, sizeof(val)) == 0)
    {
        result->rssi = strtol(val, NULL, 10);
    }

#ifdef __linux__
    // 2 * (dBm + 100)
    result->quality = result->rssi > -50 ? 100 : 2 * (result->rssi + 100);
#else
    if (result->rssi >= 0)
    {
        result->quality = result->rssi > 50 ? 100 : 2 * result->rssi;
    }
    else
    {
        result->quality = result->rssi > -50 ? 100 : 2 * (result->rssi + 100);
    }
#endif

    if (result_get(reply, "\n", "LINKSPEED", val, sizeof(val)) == 0)
    {
        result->linkspeed = strtol(val, NULL, 10);
    }

    if (result_get(reply, "\n", "FREQUENCY", val, sizeof(val)) == 0)
    {
        result->frequency = strtol(val, NULL, 10);
    }

    if (result_get(reply, "\n", "NOISE", val, sizeof(val)) == 0)
    {
        result->noise = strtol(val, NULL, 10);
    }

ERROR:
    return ret;
}

int wifi_ctrl_wpas_get_list_net(char *ifname, hccast_wifi_list_net_result_t *res)
{
    char ssid[256] = {0};
    char reply[2048] = {0};
    char *cmd = "LIST_NETWORKS";
    int ret = HCCAST_WIFI_ERR_NO_ERROR;
    unsigned int len = sizeof(reply) - 1;

    if (NULL == ifname || NULL == res)
    {
        ret = HCCAST_WIFI_ERR_CMD_PARAMS_ERROR;
        hccast_log(LL_ERROR, "param error!\n");
        return ret;
    }

    ret = wifi_ctrl_run_cmd(ifname, HCCAST_WIFI_MODE_STA, cmd, reply, &len);
    if (ret < 0 || len == 0)
    {
        hccast_log(LL_ERROR, "%s run error!\n", cmd);
        return ret;
    }

    char line[1024] = {0};
    int i = 0, j = 0;

    for (i = 1; !get_line_from_buf(i, line, reply); i++)
    {
        memset(ssid, 0, sizeof(ssid));

        if (j >= APLIST_NUM)
        {
            hccast_log(LL_WARNING, "LIST_NETWORKS result overflow, max:%d\n", APLIST_NUM);
            break;
        }

        // network id / ssid / bssid / flags  <----- i = 0;
        sscanf(line, "%63s\t%255[^\t]\t%63s\t%63s", res->netinfo[j].net_id, ssid, res->netinfo[j].bssid, res->netinfo[j].flags);
        if (strlen(ssid) == 0)
        {
            hccast_log(LL_ERROR, "list ssid is null!\n");
            continue;
        }

        wifi_ctrl_chinese_conversion(ssid);

        snprintf(res->netinfo[j].ssid, sizeof(res->netinfo[j].ssid), "%s", ssid);

        hccast_log(LL_INFO, "net_id: %s ssid: %s\n", res->netinfo[j].net_id, res->netinfo[j].ssid);
        j++;
    }

    res->net_num = j;

    return ret;
}

int wifi_ctrl_do_remove_net_by_id(char *ifname, char *net_id)
{
    int ret = HCCAST_WIFI_ERR_NO_ERROR;
    char reply[1048] = {0};
    unsigned int len = sizeof(reply) - 1;
    char cmd[128] = {0};

    sprintf(cmd, "REMOVE_NETWORK %s", net_id);
    hccast_log(LL_DEBUG, "cmd: %s\n", cmd);
    ret = wifi_ctrl_run_cmd(ifname, HCCAST_WIFI_MODE_STA, cmd, reply, &len);
    if (ret < 0 || len == 0)
    {
        hccast_log(LL_ERROR, "%s run error!\n", cmd);
        return ret;
    }

    return ret;
}

int wifi_ctrl_do_remove_net_all(char *ifname)
{
    int ret = HCCAST_WIFI_ERR_NO_ERROR;
    char reply[1048] = {0};
    unsigned int len = sizeof(reply) - 1;
    char cmd[128] = {0};

    sprintf(cmd, "REMOVE_NETWORK all");
    hccast_log(LL_DEBUG, "cmd: %s\n", cmd);
    ret = wifi_ctrl_run_cmd(ifname, HCCAST_WIFI_MODE_STA, cmd, reply, &len);
    if (ret < 0 || len == 0)
    {
        hccast_log(LL_ERROR, "%s run error!\n", cmd);
        return ret;
    }

    return ret;
}

int wifi_ctrl_wpas_do_scan(void)
{
    char *cmd = "SCAN";
    char reply[1024] = {0};
    char p2p_ifname[32] = {0};
    int ret = HCCAST_WIFI_ERR_NO_ERROR;
    unsigned int len = sizeof(reply) - 1;

    wifi_ctrl_get_p2p_ifname(p2p_ifname, sizeof(p2p_ifname));
    ret = wifi_ctrl_run_cmd(p2p_ifname, HCCAST_WIFI_MODE_STA, cmd, reply, &len);

    if (ret < 0 || len == 0)
    {
        hccast_log(LL_ERROR, "%s run error!\n", cmd);
    }

    //printf("reply:\n%s\n", reply);

    return ret;
}

int wifi_ctrl_wpas_do_abort_scan(char *ifname)
{
    int ret = HCCAST_WIFI_ERR_NO_ERROR;
    char reply[1048] = {0};
    unsigned int len = sizeof(reply) - 1;
    char cmd[128] = {0};
    sprintf(cmd, "ABORT_SCAN");
    hccast_log(LL_DEBUG, "cmd: %s\n", cmd);
    ret = wifi_ctrl_run_cmd(ifname, HCCAST_WIFI_MODE_STA, cmd, reply, &len);
    if (ret < 0 || len == 0)
    {
        // hccast_log(LL_ERROR, "%s run error!\n", cmd);
        return ret;
    }

    return ret;
}

int wifi_ctrl_wpas_get_scan_status(void)
{
    char ifname[32] = {0};
    int ret = HCCAST_WIFI_ERR_NO_ERROR;
    hccast_wifi_status_result_t res;

    wifi_ctrl_get_p2p_ifname(ifname, sizeof(ifname));
    ret = wifi_ctrl_wpas_get_status(ifname, HCCAST_WIFI_MODE_STA, &res);
    if (ret < 0)
    {
        hccast_log(LL_ERROR, "get scan status error!\n");
        return ret;
    }

    if (!strcmp(res.wpa_state, "SCANNING"))
    {
        ret = 1;
    }
    else
    {
        ret = 0;
    }

    return ret;
}

int wifi_ctrl_wpas_get_aplist(hccast_wifi_scan_result_t *scan_res)
{
    char *reply = NULL;
    char cmd[256] = {0};
    char p2p_ifname[32] = {0};
    int ret = HCCAST_WIFI_ERR_NO_ERROR;
    unsigned int len = (WIFI_MAX_REPLY_LEN - 1);

    if (NULL == scan_res)
    {
        hccast_log(LL_ERROR, "param error!\n");
        ret = HCCAST_WIFI_ERR_CMD_PARAMS_ERROR;
        goto ERROR;
    }

    reply = (char *)calloc(WIFI_MAX_REPLY_LEN, sizeof(char));
    if (NULL == reply)
    {
        hccast_log(LL_ERROR, "[%s]: memory not enough.\n",  __FUNCTION__);
        ret = HCCAST_WIFI_ERR_MEM;
        goto ERROR;
    }

    wifi_ctrl_get_p2p_ifname(p2p_ifname, sizeof(p2p_ifname));
    sprintf(cmd, "%s", "SCAN_RESULTS");
    ret = wifi_ctrl_run_cmd(p2p_ifname, HCCAST_WIFI_MODE_STA, cmd, reply, &len);

    if (ret < 0 || len == 0)
    {
        hccast_log(LL_ERROR, "%s run error!\n", cmd);
        goto ERROR;
    }

    int i = 0, j = 0;
    char line[1024] = {0};
    char bssid[18]  = {0};
    char freq[64]   = {0};
    char signal[64] = {0};
    char flags[256] = {0};
    char ssid[256]  = {0};

    for (i = 1; !get_line_from_buf(i, line, reply); i++, j++)
    {
        memset(ssid, 0, sizeof(ssid));

        if (j > APLIST_NUM - 1)
        {
            hccast_log(LL_WARNING, "ap list num over max, break return...\n");
            break;
        }

        // bssid / frequency / signal level / flags / ssid
        sscanf(line, "%s %s %s %s %[^\n]", bssid, freq, signal, flags, ssid);
        if (strlen(ssid) == 0)
        {
            --j;
            continue;
        }

        wifi_ctrl_chinese_conversion(ssid);
        memcpy(scan_res->apinfo[j].ssid, ssid, sizeof(scan_res->apinfo[j].ssid));

        int sig = atoi(signal);
#ifdef __linux__
        // 2 * (dBm + 100)
        scan_res->apinfo[j].quality = sig > -50 ? 100 : 2 * (sig + 100);
#else
        if (sig >= 0)
        {
            scan_res->apinfo[j].quality = sig > 50 ? 100 : 2 * sig;
        }
        else
        {
            scan_res->apinfo[j].quality = sig > -50 ? 100 : 2 * (sig + 100);
        }
#endif
        scan_res->apinfo[j].freq = strtol(freq, NULL, 10);

        if (strstr(flags, "WPA2-PSK") || strstr(flags, "WPA-PSK"))
        {
            scan_res->apinfo[j].encryptMode = HCCAST_WIFI_ENCRYPT_MODE_WPA2PSK_AES;
        }
        else if (strstr(flags, "WPA2-SAE") || strstr(flags, "+SAE") || strstr(flags, "WPA2--CCMP"))
        {
            scan_res->apinfo[j].encryptMode = HCCAST_WIFI_ENCRYPT_MODE_WPA2PSK_SAE;
        }
        else if (strstr(flags, "WEP"))
        {
            scan_res->apinfo[j].encryptMode = HCCAST_WIFI_ENCRYPT_MODE_OPEN_WEP;
        }
        else if (strstr(flags, "ESS"))
        {
            scan_res->apinfo[j].encryptMode = HCCAST_WIFI_ENCRYPT_MODE_NONE;
        }

        //printf("%02d %-32s %d\n", i, scan_res->apinfo[j].ssid, scan_res->apinfo[j].quality);
    }

    scan_res->ap_num = j;
    hccast_log(LL_INFO, "scan ap_num = %d.\n", scan_res->ap_num);

ERROR:
    if (reply) free(reply);
    return ret;
}

int wifi_ctrl_wpas_set_scan_duration(int duration)
{
    return HCCAST_WIFI_ERR_NO_ERROR;
}

int wifi_ctrl_wpas_set_scan_timeout(int timeout)
{
    char cmd[256] = {0};
    char reply[1024] = {0};
    char p2p_ifname[32] = {0};
    int ret = HCCAST_WIFI_ERR_NO_ERROR;
    unsigned int len = sizeof(reply) - 1;

    if (timeout < 0)
    {
        hccast_log(LL_ERROR, "param error!\n");
        ret = HCCAST_WIFI_ERR_CMD_PARAMS_ERROR;
        return ret;
    }

    wifi_ctrl_get_p2p_ifname(p2p_ifname, sizeof(p2p_ifname));
    sprintf(cmd, "SET scan_timeout %d", timeout);
    ret = wifi_ctrl_run_cmd(p2p_ifname, HCCAST_WIFI_MODE_STA, cmd, reply, &len);

    if (ret < 0 || len == 0)
    {
        hccast_log(LL_ERROR, "%s run error!\n", cmd);
    }

    return ret;
}

int wifi_ctrl_wpas_hostap_interface_enable(bool enable)
{
    char reply[1024] = {0};
    char ap_ifname[32] = {0};
    int ret = HCCAST_WIFI_ERR_NO_ERROR;
    unsigned int len = sizeof(reply) - 1;

    wifi_ctrl_get_ap_ifname(ap_ifname, sizeof(ap_ifname));
    ret = wifi_ctrl_run_cmd(ap_ifname, HCCAST_WIFI_MODE_HOSTAP, enable ? "ENABLE" : "DISABLE", reply, &len);
    if (ret < 0 || len == 0)
    {
        hccast_log(LL_ERROR, "%s %d: %d\n", __func__, __LINE__, enable);
        return ret;
    }

#ifdef HC_RTOS // hcrtos
    if (enable)
    {
        if (HCCAST_NET_WIFI_8733BU != hccast_wifi_mgr_get_wifi_model() &&
            HCCAST_NET_WIFI_8822CU != hccast_wifi_mgr_get_wifi_model())
        {
            p2p_ctrl_device_abort_scan();
        }

        ret = wifi_ctrl_run_cmd(ap_ifname, HCCAST_WIFI_MODE_HOSTAP, "RELOAD", reply, &len);
        if (ret < 0 || len == 0)
        {
            hccast_log(LL_ERROR, "%s %d: %d\n", __func__, __LINE__, enable);
            return ret;
        }
    }
#endif

    return ret;
}

int wifi_ctrl_wpas_hostap_get_status(hccast_wifi_hostap_status_result_t *result)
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
    ret = wifi_ctrl_run_cmd(ifname, HCCAST_WIFI_MODE_HOSTAP, "STATUS", reply, &len);
    if (ret < 0 || len == 0)
    {
        hccast_log(LL_ERROR, "ret = %d, reply: %s\n", ret, reply);
        return ret;
    }

    result_get(reply, "\n", "state", result->status, sizeof(result->status));
    result_get(reply, "\n", "ssid[0]", result->ssid, sizeof(result->ssid));

    if (result_get(reply, "\n", "channel", val, sizeof(val)) == 0)
    {
        result->channel = strtol(val, NULL, 10);
    }

    if (result_get(reply, "\n", "num_sta[0]", val, sizeof(val)) == 0)
    {
        result->num_sta = strtol(val, NULL, 10);
    }

    return ret;
}

int wifi_ctrl_wpas_hostap_get_sta_num(void)
{
    char *pos        = NULL;
    char cmd[64]     = {0};
    char line[256]   = {0};
    char ifname[32]  = {0};
    char reply[1024] = {0};
    int i = 0, j = 0, num = 0;
    int ret          = HCCAST_WIFI_ERR_NO_ERROR;
    unsigned int len = sizeof(reply) - 1;

    wifi_ctrl_get_ap_ifname(ifname, sizeof(ifname));
    ret = wifi_ctrl_run_cmd(ifname, HCCAST_WIFI_MODE_HOSTAP, "STA-FIRST", reply, &len);
    if (ret < 0 || len == 0)
    {
        goto EXIT;
    }

    for (i = 0; !get_line_from_buf(i, line, reply); i++, j++)
    {
        if (strstr(line, "AUTHORIZED"))
        {
            num ++;
        }
    }

    do
    {
        len = sizeof(reply) - 1;
        pos = reply;
        while (*pos != '\0' && *pos != '\n')
            pos++;
        *pos = '\0';

        snprintf(cmd, sizeof(cmd), "STA-NEXT %s", reply);
        ret = wifi_ctrl_run_cmd(ifname, HCCAST_WIFI_MODE_HOSTAP, cmd, reply, &len);
        if (ret < 0 || len == 0)
        {
            goto EXIT;
        }

        for (i = 0; !get_line_from_buf(i, line, reply); i++, j++)
        {
            if (strstr(line, "AUTHORIZED"))
            {
                num ++;
            }
        }
    }
    while (!ret && len);

EXIT:
    return num;
}

int wifi_ctrl_wpas_hostap_is_sta_authorized(const unsigned char mac[6])
{
    char *pos        = NULL;
    char cmd[64]     = {0};
    char line[256]   = {0};
    char ifname[32]  = {0};
    char reply[1024] = {0};
    int i = 0;
    int ret          = HCCAST_WIFI_ERR_NO_ERROR;
    unsigned int len = sizeof(reply) - 1;
    char macStr[18]  = {0};

    if (!mac)
        return 0;

    snprintf(macStr, sizeof(macStr), "%02x:%02x:%02x:%02x:%02x:%02x",
        mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);

    wifi_ctrl_get_ap_ifname(ifname, sizeof(ifname));
    ret = wifi_ctrl_run_cmd(ifname, HCCAST_WIFI_MODE_HOSTAP, "STA-FIRST", reply, &len);
    if (ret < 0 || len == 0)
    {
        return 0;
    }

    /* Check first STA */
    line[0] = '\0';
    get_line_from_buf(0, line, reply);
    if (strstr(line, macStr) && strstr(reply, "AUTHORIZED"))
    {
        return 1;
    }

    /* Iterate through remaining STAs */
    do
    {
        len = sizeof(reply) - 1;
        pos = reply;
        while (*pos != '\0' && *pos != '\n')
            pos++;
        *pos = '\0';

        snprintf(cmd, sizeof(cmd), "STA-NEXT %s", reply);
        ret = wifi_ctrl_run_cmd(ifname, HCCAST_WIFI_MODE_HOSTAP, cmd, reply, &len);
        if (ret < 0 || len == 0)
        {
            break;
        }

        /* Extract MAC from reply (first line is MAC address) */
        line[0] = '\0';
        get_line_from_buf(0, line, reply);
        if (strstr(line, macStr) && strstr(reply, "AUTHORIZED"))
        {
            return 1;
        }
    }
    while (!ret && len);

    return 0;
}

int wifi_ctrl_wpas_hostap_deauthenticate_all(void)
{
    char *pos        = NULL;
    char cmd[64]     = {0};
    char ifname[32]  = {0};
    char reply[1024] = {0};
    char deauth_reply[64] = {0};
    char macs[32][18];
    int count        = 0;
    int i;
    int ret          = HCCAST_WIFI_ERR_NO_ERROR;
    unsigned int len = sizeof(reply) - 1;
    int safety       = 32;

    memset(macs, 0, sizeof(macs));
    wifi_ctrl_get_ap_ifname(ifname, sizeof(ifname));

    /* Snapshot STA MACs first (same walk as hostap_get_sta_num), then
     * deauth each one. Two previous approaches both fail on this hostapd:
     *  - Restart STA-FIRST after DEAUTHENTICATE: the STA often stays in
     *    the list, so the same MAC is kicked until safety expires and
     *    later STAs are never reached.
     *  - STA-NEXT immediately after DEAUTHENTICATE: if hostapd does drop
     *    the STA, STA-NEXT <mac> looks up a gone entry and returns FAIL,
     *    skipping the rest of the list.
     * Never reuse the DEAUTHENTICATE reply/len for STA-NEXT: that
     * overwrites the MAC with "OK" and shrinks len so "FAIL" becomes "FAI". */
    ret = wifi_ctrl_run_cmd(ifname, HCCAST_WIFI_MODE_HOSTAP, "STA-FIRST", reply, &len);
    if (ret < 0 || len == 0)
        return 0;

    while (safety-- > 0 && count < (int)(sizeof(macs) / sizeof(macs[0])))
    {
        if (strncmp(reply, "FAIL", 4) == 0 || strncmp(reply, "OK", 2) == 0)
            break;

        pos = reply;
        while (*pos != '\0' && *pos != '\n' && *pos != '\r')
            pos++;
        *pos = '\0';
        if (reply[0] == '\0')
            break;

        strncpy(macs[count], reply, sizeof(macs[0]) - 1);
        macs[count][sizeof(macs[0]) - 1] = '\0';
        count++;

        snprintf(cmd, sizeof(cmd), "STA-NEXT %s", reply);
        len = sizeof(reply) - 1;
        memset(reply, 0, sizeof(reply));
        ret = wifi_ctrl_run_cmd(ifname, HCCAST_WIFI_MODE_HOSTAP, cmd, reply, &len);
        if (ret < 0 || len == 0)
            break;
    }

    for (i = 0; i < count; i++)
    {
        unsigned int deauth_len = sizeof(deauth_reply) - 1;

        printf("-- sta %s\n", macs[i]);
        snprintf(cmd, sizeof(cmd), "DEAUTHENTICATE %s", macs[i]);
        memset(deauth_reply, 0, sizeof(deauth_reply));
        ret = wifi_ctrl_run_cmd(ifname, HCCAST_WIFI_MODE_HOSTAP, cmd, deauth_reply, &deauth_len);
        if (ret < 0 || strncmp(deauth_reply, "FAIL", 4) == 0)
            hccast_log(LL_WARNING, "DEAUTHENTICATE %s failed\n", macs[i]);
    }

    return 0;
}

static int wifi_ctrl_wpas_hostap_set_pwd(const char *pwd)
{
    char cmd[128] = {0};
    char reply[1024] = {0};
    char ap_ifname[32] = {0};
    int ret = HCCAST_WIFI_ERR_NO_ERROR;
    unsigned int len = sizeof(reply) - 1;

    if (NULL == pwd)
    {
        hccast_log(LL_ERROR, "param error!\n");
        ret = HCCAST_WIFI_ERR_CMD_PARAMS_ERROR;
        return ret;
    }

    wifi_ctrl_get_ap_ifname(ap_ifname, sizeof(ap_ifname));
    if (strlen(pwd) >= 8)
    {
        // SET wps_state 2
        // SET wpa 2
        // SET wpa_key_mgmt WPA-PSK
        // SET wpa_pairwise CCMP
        // SET wpa_passphrase 12345678
        // SET rsn_pairwise CCMP
#if 0 // todo wpas 2.10 run error, Reason to be checked
        snprintf(cmd, sizeof(cmd), "SET wps_state 2");
        ret = wifi_ctrl_run_cmd(ap_ifname, HCCAST_WIFI_MODE_HOSTAP, cmd, reply, &len);
        if (ret < 0 || len == 0)
        {
            hccast_log(LL_ERROR, "ret = %d, reply: %s\n", ret, reply);
            return ret;
        }
#endif

        snprintf(cmd, sizeof(cmd), "SET wpa 2");
        ret = wifi_ctrl_run_cmd(ap_ifname, HCCAST_WIFI_MODE_HOSTAP, cmd, reply, &len);
        if (ret < 0 || len == 0)
        {
            hccast_log(LL_ERROR, "ret = %d, reply: %s\n", ret, reply);
            return ret;
        }

        snprintf(cmd, sizeof(cmd), "SET wpa_key_mgmt WPA-PSK");
        ret = wifi_ctrl_run_cmd(ap_ifname, HCCAST_WIFI_MODE_HOSTAP, cmd, reply, &len);
        if (ret < 0 || len == 0)
        {
            hccast_log(LL_ERROR, "ret = %d, reply: %s\n", ret, reply);
            return ret;
        }

        snprintf(cmd, sizeof(cmd), "SET wpa_pairwise CCMP");
        ret = wifi_ctrl_run_cmd(ap_ifname, HCCAST_WIFI_MODE_HOSTAP, cmd, reply, &len);
        if (ret < 0 || len == 0)
        {
            hccast_log(LL_ERROR, "ret = %d, reply: %s\n", ret, reply);
            return ret;
        }

        snprintf(cmd, sizeof(cmd), "SET rsn_pairwise CCMP");
        ret = wifi_ctrl_run_cmd(ap_ifname, HCCAST_WIFI_MODE_HOSTAP, cmd, reply, &len);
        if (ret < 0 || len == 0)
        {
            hccast_log(LL_ERROR, "ret = %d, reply: %s\n", ret, reply);
            return ret;
        }

        snprintf(cmd, sizeof(cmd), "SET auth_algs 1");
        ret = wifi_ctrl_run_cmd(ap_ifname, HCCAST_WIFI_MODE_HOSTAP, cmd, reply, &len);
        if (ret < 0 || len == 0)
        {
            hccast_log(LL_ERROR, "ret = %d, reply: %s\n", ret, reply);
            return ret;
        }

        snprintf(cmd, sizeof(cmd), "SET wpa_passphrase %s", pwd);
        ret = wifi_ctrl_run_cmd(ap_ifname, HCCAST_WIFI_MODE_HOSTAP, cmd, reply, &len);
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
        snprintf(cmd, sizeof(cmd), "SET wps_state 0");
        ret = wifi_ctrl_run_cmd(ap_ifname, HCCAST_WIFI_MODE_HOSTAP, cmd, reply, &len);
        if (ret < 0 || len == 0)
        {
            hccast_log(LL_ERROR, "ret = %d, reply: %s\n", ret, reply);
            return ret;
        }

        snprintf(cmd, sizeof(cmd), "SET wpa 0");
        ret = wifi_ctrl_run_cmd(ap_ifname, HCCAST_WIFI_MODE_HOSTAP, cmd, reply, &len);
        if (ret < 0 || len == 0)
        {
            hccast_log(LL_ERROR, "ret = %d, reply: %s\n", ret, reply);
            return ret;
        }
    }

    return ret;
}

#ifdef HC_RTOS
static int g_hostap_pending_enable = 1;

void wifi_ctrl_wpas_hostap_mark_pending_enable(void)
{
	g_hostap_pending_enable = 1;
}

static int wifi_ctrl_wpas_hostap_wait_ctrl(const char *ap_ifname)
{
	char reply[64] = {0};
	unsigned int len;
	int ret;
	int i;

	for (i = 0; i < 50; i++) {
		memset(reply, 0, sizeof(reply));
		len = sizeof(reply) - 1;
		ret = wifi_ctrl_run_cmd(ap_ifname, HCCAST_WIFI_MODE_HOSTAP,
					"PING", reply, &len);
		if (ret >= 0 && len > 0)
			return 0;
		usleep(20 * 1000);
	}

	return -1;
}
#endif

int wifi_ctrl_wpas_hostap_set_conf(hccast_wifi_hostap_conf_t *conf)
{
    char cmd[128] = {0};
    char reply[1024] = {0};
    char ap_ifname[32] = {0};
    int channel = 0;
    int mode_5G = 0;
#ifdef HC_RTOS
    int do_deferred_enable = 0;
#endif
    int ret = HCCAST_WIFI_ERR_NO_ERROR;
    unsigned int len = sizeof(reply) - 1;

    if (NULL == conf)
    {
        hccast_log(LL_ERROR, "param error!\n");
        ret = HCCAST_WIFI_ERR_CMD_PARAMS_ERROR;
        return ret;
    }

    wifi_ctrl_get_ap_ifname(ap_ifname, sizeof(ap_ifname));

#ifdef HC_RTOS
    if (g_hostap_pending_enable &&
        wifi_ctrl_wpas_hostap_wait_ctrl(ap_ifname) < 0) {
        hccast_log(LL_WARNING, "%s: hostapd ctrl not ready\n", __func__);
    }
#endif

    if (strlen(conf->ssid) > 0)
    {
        snprintf(cmd, sizeof(cmd), "SET ssid %s", conf->ssid);
        ret = wifi_ctrl_run_cmd(ap_ifname, HCCAST_WIFI_MODE_HOSTAP, cmd, reply, &len);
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
            ret = wifi_ctrl_run_cmd(ap_ifname, HCCAST_WIFI_MODE_HOSTAP, cmd, reply, &len);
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
            ret = wifi_ctrl_run_cmd(ap_ifname, HCCAST_WIFI_MODE_HOSTAP, cmd, reply, &len);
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
            ret = wifi_ctrl_run_cmd(ap_ifname, HCCAST_WIFI_MODE_HOSTAP, cmd, reply, &len);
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
            snprintf(cmd, sizeof(cmd), "SET hw_mode g");
            ret = wifi_ctrl_run_cmd(ap_ifname, HCCAST_WIFI_MODE_HOSTAP, cmd, reply, &len);
            if (ret < 0 || len == 0)
            {
                hccast_log(LL_ERROR, "ret = %d, reply: %s\n", ret, reply);
                return ret;
            }

            snprintf(cmd, sizeof(cmd), "SET ht_capab [SHORT-GI-20]");
            ret = wifi_ctrl_run_cmd(ap_ifname, HCCAST_WIFI_MODE_HOSTAP, cmd, reply, &len);
            if (ret < 0 || len == 0)
            {
                hccast_log(LL_ERROR, "ret = %d, reply: %s\n", ret, reply);
                return ret;
            }
            channel = 6;
        }
    }

    if (strlen(conf->country_code) > 0)
    {
        memset(reply, 0, sizeof(reply));
        len = sizeof(reply) - 1;
        snprintf(cmd, sizeof(cmd), "SET country_code %s", conf->country_code);
        ret = wifi_ctrl_run_cmd(ap_ifname, HCCAST_WIFI_MODE_HOSTAP, cmd, reply, &len);
        if (ret < 0 || len == 0)
        {
            hccast_log(LL_ERROR, "ret = %d, reply: %s\n", ret, reply);
            return ret;
        }
    }

    if ((conf->acs_flags & HCCAST_WIFI_HOSTAP_ACS_FLAG_CHANLIST) &&
        strlen(conf->chanlist) > 0)
    {
        memset(reply, 0, sizeof(reply));
        len = sizeof(reply) - 1;
        snprintf(cmd, sizeof(cmd), "SET chanlist %s", conf->chanlist);
        ret = wifi_ctrl_run_cmd(ap_ifname, HCCAST_WIFI_MODE_HOSTAP, cmd, reply, &len);
        if (ret < 0 || len == 0)
        {
            hccast_log(LL_ERROR, "ret = %d, reply: %s\n", ret, reply);
            return ret;
        }
    }

    if (conf->acs_flags & HCCAST_WIFI_HOSTAP_ACS_FLAG_EXCLUDE_DFS)
    {
        memset(reply, 0, sizeof(reply));
        len = sizeof(reply) - 1;
        snprintf(cmd, sizeof(cmd), "SET acs_exclude_dfs %d", conf->acs_exclude_dfs ? 1 : 0);
        ret = wifi_ctrl_run_cmd(ap_ifname, HCCAST_WIFI_MODE_HOSTAP, cmd, reply, &len);
        if (ret < 0 || len == 0)
        {
            hccast_log(LL_ERROR, "ret = %d, reply: %s\n", ret, reply);
            return ret;
        }
    }

    if (conf->acs_flags & HCCAST_WIFI_HOSTAP_ACS_FLAG_IEEE80211N)
    {
        memset(reply, 0, sizeof(reply));
        len = sizeof(reply) - 1;
        snprintf(cmd, sizeof(cmd), "SET ieee80211n %d", conf->ieee80211n ? 1 : 0);
        ret = wifi_ctrl_run_cmd(ap_ifname, HCCAST_WIFI_MODE_HOSTAP, cmd, reply, &len);
        if (ret < 0 || len == 0)
        {
            hccast_log(LL_ERROR, "ret = %d, reply: %s\n", ret, reply);
            return ret;
        }
    }

    if (conf->acs_flags & HCCAST_WIFI_HOSTAP_ACS_FLAG_IEEE80211AC)
    {
        memset(reply, 0, sizeof(reply));
        len = sizeof(reply) - 1;
        snprintf(cmd, sizeof(cmd), "SET ieee80211ac %d", conf->ieee80211ac ? 1 : 0);
        ret = wifi_ctrl_run_cmd(ap_ifname, HCCAST_WIFI_MODE_HOSTAP, cmd, reply, &len);
        if (ret < 0 || len == 0)
        {
            hccast_log(LL_ERROR, "ret = %d, reply: %s\n", ret, reply);
            return ret;
        }
    }

    if (conf->acs_flags & HCCAST_WIFI_HOSTAP_ACS_FLAG_IEEE80211AX)
    {
        memset(reply, 0, sizeof(reply));
        len = sizeof(reply) - 1;
        snprintf(cmd, sizeof(cmd), "SET ieee80211ax %d", conf->ieee80211ax ? 1 : 0);
        ret = wifi_ctrl_run_cmd(ap_ifname, HCCAST_WIFI_MODE_HOSTAP, cmd, reply, &len);
        if (ret < 0 || len == 0)
        {
            hccast_log(LL_ERROR, "ret = %d, reply: %s\n", ret, reply);
            return ret;
        }
    }

    if ((conf->acs_flags & HCCAST_WIFI_HOSTAP_ACS_FLAG_NUM_SCANS) &&
        conf->acs_num_scans > 0)
    {
        memset(reply, 0, sizeof(reply));
        len = sizeof(reply) - 1;
        snprintf(cmd, sizeof(cmd), "SET acs_num_scans %d", conf->acs_num_scans);
        ret = wifi_ctrl_run_cmd(ap_ifname, HCCAST_WIFI_MODE_HOSTAP, cmd, reply, &len);
        if (ret < 0 || len == 0)
        {
            hccast_log(LL_ERROR, "ret = %d, reply: %s\n", ret, reply);
            return ret;
        }
    }

    if (conf->channel >= 0)
    {
        memset(reply, 0, sizeof(reply));
        len = sizeof(reply) - 1;
        snprintf(cmd, sizeof(cmd), "SET channel %d", conf->channel);
        ret = wifi_ctrl_run_cmd(ap_ifname, HCCAST_WIFI_MODE_HOSTAP, cmd, reply, &len);
        if (ret < 0 || len == 0)
        {
            hccast_log(LL_ERROR, "ret = %d, reply: %s\n", ret, reply);
            return ret;
        }
    }
    else
    {
        memset(reply, 0, sizeof(reply));
        len = sizeof(reply) - 1;
        snprintf(cmd, sizeof(cmd), "SET channel %d", channel);
        ret = wifi_ctrl_run_cmd(ap_ifname, HCCAST_WIFI_MODE_HOSTAP, cmd, reply, &len);
        if (ret < 0 || len == 0)
        {
            hccast_log(LL_ERROR, "ret = %d, reply: %s\n", ret, reply);
            return ret;
        }
    }

    wifi_ctrl_wpas_hostap_set_pwd(conf->pwd);

    if (conf->hcar_en)
    {
        hccast_log(LL_NOTICE, "Set Wi-Fi config for Carplay\n");
        wifi_ctrl_run_cmd(ap_ifname, HCCAST_WIFI_MODE_HOSTAP, "SET max_listen_interval 65535", reply, &len);
        wifi_ctrl_run_cmd(ap_ifname, HCCAST_WIFI_MODE_HOSTAP, "SET ap_table_expiration_time 30", reply, &len);
        wifi_ctrl_run_cmd(ap_ifname, HCCAST_WIFI_MODE_HOSTAP, "SET ignore_broadcast_ssid 0", reply, &len);
        wifi_ctrl_run_cmd(ap_ifname, HCCAST_WIFI_MODE_HOSTAP, "SET vendor_elements DD0800A0400000020021", reply, &len);
        wifi_ctrl_run_cmd(ap_ifname, HCCAST_WIFI_MODE_HOSTAP, "SET assocresp_elements DD0800A0400000020021", reply, &len);
    }

#ifdef HC_RTOS
    memset(reply, 0, sizeof(reply));
    len = sizeof(reply) - 1;
    if (g_hostap_pending_enable) {
        /* Deferred ACS first-enable is only required by AIC8800D. */
        if (HCCAST_NET_WIFI_8800D == hccast_wifi_mgr_get_wifi_model()) {
            do_deferred_enable = 1;
        }
        g_hostap_pending_enable = 0;
    }

    if (do_deferred_enable) {
        ret = wifi_ctrl_run_cmd(ap_ifname, HCCAST_WIFI_MODE_HOSTAP, "ENABLE", reply, &len);
        if (ret < 0 || len == 0)
        {
            hccast_log(LL_ERROR, "ret = %d, reply: %s\n", ret, reply);
            return ret;
        }
        hccast_log(LL_NOTICE, "%s %d initial enable hostapd.\n", __func__, __LINE__);
    } else {
        ret = wifi_ctrl_run_cmd(ap_ifname, HCCAST_WIFI_MODE_HOSTAP, "DISABLE", reply, &len);
        if (ret < 0 || len == 0)
        {
            hccast_log(LL_ERROR, "ret = %d, reply: %s\n", ret, reply);
            return ret;
        }

        memset(reply, 0, sizeof(reply));
        len = sizeof(reply) - 1;
        ret = wifi_ctrl_run_cmd(ap_ifname, HCCAST_WIFI_MODE_HOSTAP, "RELOAD", reply, &len);
        if (ret < 0 || len == 0)
        {
            hccast_log(LL_ERROR, "ret = %d, reply: %s\n", ret, reply);
            return ret;
        }

        memset(reply, 0, sizeof(reply));
        len = sizeof(reply) - 1;
        ret = wifi_ctrl_run_cmd(ap_ifname, HCCAST_WIFI_MODE_HOSTAP, "ENABLE", reply, &len);
        if (ret < 0 || len == 0)
        {
            hccast_log(LL_ERROR, "ret = %d, reply: %s\n", ret, reply);
            return ret;
        }

        hccast_log(LL_NOTICE, "%s %d reenable hostapd.\n", __func__, __LINE__);
    }
#else
    memset(reply, 0, sizeof(reply));
    len = sizeof(reply) - 1;
    ret = wifi_ctrl_run_cmd(ap_ifname, HCCAST_WIFI_MODE_HOSTAP, "RELOAD", reply, &len);
    if (ret < 0 || len == 0)
    {
        hccast_log(LL_ERROR, "ret = %d, reply: %s\n", ret, reply);
        return ret;
    }
#endif

    return ret;
}

int wifi_ctrl_wpas_hostap_switch_mode(hccast_wifi_freq_mode_e mode)
{
    char cmd[128] = {0};
    char reply[1024] = {0};
    char ap_ifname[32] = {0};
    int channel = 0;
    int set_freq = 0;
    int ret = HCCAST_WIFI_ERR_NO_ERROR;
    unsigned int len = sizeof(reply) - 1;

    wifi_ctrl_get_ap_ifname(ap_ifname, sizeof(ap_ifname));
    switch (mode)
    {
        case HCCAST_WIFI_FREQ_MODE_NONE:
            break;
        case HCCAST_WIFI_FREQ_MODE_5G:
        {
            snprintf(cmd, sizeof(cmd), "SET hw_mode a");
            ret = wifi_ctrl_run_cmd(ap_ifname, HCCAST_WIFI_MODE_HOSTAP, cmd, reply, &len);
            if (ret < 0 || len == 0)
            {
                hccast_log(LL_ERROR, "ret = %d, reply: %s\n", ret, reply);
                return ret;
            }

            snprintf(cmd, sizeof(cmd), "SET ht_capab [SHORT-GI-20][SHORT-GI-40][HT40+]");
            ret = wifi_ctrl_run_cmd(ap_ifname, HCCAST_WIFI_MODE_HOSTAP, cmd, reply, &len);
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
            ret = wifi_ctrl_run_cmd(ap_ifname, HCCAST_WIFI_MODE_HOSTAP, cmd, reply, &len);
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
            snprintf(cmd, sizeof(cmd), "SET hw_mode g");
            ret = wifi_ctrl_run_cmd(ap_ifname, HCCAST_WIFI_MODE_HOSTAP, cmd, reply, &len);
            if (ret < 0 || len == 0)
            {
                hccast_log(LL_ERROR, "ret = %d, reply: %s\n", ret, reply);
                return ret;
            }

            snprintf(cmd, sizeof(cmd), "SET ht_capab [SHORT-GI-20]");
            ret = wifi_ctrl_run_cmd(ap_ifname, HCCAST_WIFI_MODE_HOSTAP, cmd, reply, &len);
            if (ret < 0 || len == 0)
            {
                hccast_log(LL_ERROR, "ret = %d, reply: %s\n", ret, reply);
                return ret;
            }

            channel = 6;
        }
    }

    snprintf(cmd, sizeof(cmd), "SET channel %d", channel);
    ret = wifi_ctrl_run_cmd(ap_ifname, HCCAST_WIFI_MODE_HOSTAP, cmd, reply, &len);
    if (ret < 0 || len == 0)
    {
        hccast_log(LL_ERROR, "ret = %d, reply: %s\n", ret, reply);
        return ret;
    }

    ret = wifi_ctrl_run_cmd(ap_ifname, HCCAST_WIFI_MODE_HOSTAP, "RELOAD", reply, &len);
    if (ret < 0 || len == 0)
    {
        hccast_log(LL_ERROR, "ret = %d, reply: %s\n", ret, reply);
        return ret;
    }

    return ret;
}

int wifi_ctrl_wpas_hostap_switch_mode_ex(hccast_wifi_freq_mode_e mode, int channel, int flag)
{
    char cmd[128] = {0};
    char reply[1024] = {0};
    char ap_ifname[32] = {0};
    int set_freq = 0;
    int ret = HCCAST_WIFI_ERR_NO_ERROR;
    unsigned int len = sizeof(reply) - 1;

    wifi_ctrl_get_ap_ifname(ap_ifname, sizeof(ap_ifname));
    switch (mode)
    {
        case HCCAST_WIFI_FREQ_MODE_NONE:
            break;
        case HCCAST_WIFI_FREQ_MODE_5G:
        {
            if (channel < 34 || channel > 196)
            {
                hccast_log(LL_ERROR, "%s: param error! mode: %d, channel:%d\n", __func__, mode, channel);
            }

            snprintf(cmd, sizeof(cmd), "SET hw_mode a");
            ret = wifi_ctrl_run_cmd(ap_ifname, HCCAST_WIFI_MODE_HOSTAP, cmd, reply, &len);
            if (ret < 0 || len == 0)
            {
                hccast_log(LL_ERROR, "ret = %d, reply: %s\n", ret, reply);
                return ret;
            }

            if (channel == 165)
            {
                snprintf(cmd, sizeof(cmd), "SET ht_capab [SHORT-GI-20][HT20-ONLY]"); // [HT20-ONLY]: define custom field.
            }
            else
            {
                snprintf(cmd, sizeof(cmd), "SET ht_capab [SHORT-GI-20][SHORT-GI-40][HT40+]");
            }
            //snprintf(cmd, sizeof(cmd), "SET ht_capab [SHORT-GI-20][SHORT-GI-40][HT40+]");
            ret = wifi_ctrl_run_cmd(ap_ifname, HCCAST_WIFI_MODE_HOSTAP, cmd, reply, &len);
            if (ret < 0 || len == 0)
            {
                hccast_log(LL_ERROR, "ret = %d, reply: %s\n", ret, reply);
                return ret;
            }

            break;
        }
        /*
        case HCCAST_WIFI_FREQ_MODE_60G:
        {
            snprintf(cmd, sizeof(cmd), "SET hw_mode ad");
            ret = wifi_ctrl_run_cmd(ap_ifname, HCCAST_WIFI_MODE_HOSTAP, cmd, reply, &len);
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
            if (channel < 0 || channel > 14)
            {
                hccast_log(LL_ERROR, "%s: param error! mode: %d, channel:%d\n", __func__, mode, channel);
            }

            snprintf(cmd, sizeof(cmd), "SET hw_mode g");
            ret = wifi_ctrl_run_cmd(ap_ifname, HCCAST_WIFI_MODE_HOSTAP, cmd, reply, &len);
            if (ret < 0 || len == 0)
            {
                hccast_log(LL_ERROR, "ret = %d, reply: %s\n", ret, reply);
                return ret;
            }

            snprintf(cmd, sizeof(cmd), "SET ht_capab [SHORT-GI-20] [SHORT-GI-20]");
            ret = wifi_ctrl_run_cmd(ap_ifname, HCCAST_WIFI_MODE_HOSTAP, cmd, reply, &len);
            if (ret < 0 || len == 0)
            {
                hccast_log(LL_ERROR, "ret = %d, reply: %s\n", ret, reply);
                return ret;
            }
        }
    }

    snprintf(cmd, sizeof(cmd), "SET channel %d", channel);
    ret = wifi_ctrl_run_cmd(ap_ifname, HCCAST_WIFI_MODE_HOSTAP, cmd, reply, &len);
    if (ret < 0 || len == 0)
    {
        hccast_log(LL_ERROR, "ret = %d, reply: %s\n", ret, reply);
        return ret;
    }

    ret = wifi_ctrl_run_cmd(ap_ifname, HCCAST_WIFI_MODE_HOSTAP, "RELOAD", reply, &len);
    if (ret < 0 || len == 0)
    {
        hccast_log(LL_ERROR, "ret = %d, reply: %s\n", ret, reply);
        return ret;
    }

    return ret;
}

int wifi_ctrl_wpas_hostap_switch_channel(int channel)
{
    char cmd[128] = {0};
    char reply[1024] = {0};
    char ap_ifname[32] = {0};
    int set_freq = 0;
    int ret = HCCAST_WIFI_ERR_NO_ERROR;
    int mode = HCCAST_WIFI_FREQ_MODE_NONE;
    unsigned int len = sizeof(reply) - 1;

    if (channel > 0 && channel <= 14)
    {
        mode = HCCAST_WIFI_FREQ_MODE_24G;
    }
    else if (channel >= 34 && channel <= 196)
    {
        mode = HCCAST_WIFI_FREQ_MODE_5G;
    }

    wifi_ctrl_get_ap_ifname(ap_ifname, sizeof(ap_ifname));
    hccast_log(LL_INFO, "channel = %d, mode: %d\n", channel, mode);

    switch (mode)
    {
        case HCCAST_WIFI_FREQ_MODE_NONE:
            break;
        case HCCAST_WIFI_FREQ_MODE_5G:
        {
            snprintf(cmd, sizeof(cmd), "SET hw_mode a");
            ret = wifi_ctrl_run_cmd(ap_ifname, HCCAST_WIFI_MODE_HOSTAP, cmd, reply, &len);
            if (ret < 0 || len == 0)
            {
                hccast_log(LL_ERROR, "ret = %d, reply: %s\n", ret, reply);
                return ret;
            }

            snprintf(cmd, sizeof(cmd), "SET ht_capab [SHORT-GI-20][SHORT-GI-40][HT40+]");
            ret = wifi_ctrl_run_cmd(ap_ifname, HCCAST_WIFI_MODE_HOSTAP, cmd, reply, &len);
            if (ret < 0 || len == 0)
            {
                hccast_log(LL_ERROR, "ret = %d, reply: %s\n", ret, reply);
                return ret;
            }
            break;
        }
        /*
        case HCCAST_WIFI_FREQ_MODE_60G:
        {
            snprintf(cmd, sizeof(cmd), "SET hw_mode ad");
            ret = wifi_ctrl_run_cmd(ap_ifname, HCCAST_WIFI_MODE_HOSTAP, cmd, reply, &len);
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
            snprintf(cmd, sizeof(cmd), "SET hw_mode g");
            ret = wifi_ctrl_run_cmd(ap_ifname, HCCAST_WIFI_MODE_HOSTAP, cmd, reply, &len);
            if (ret < 0 || len == 0)
            {
                hccast_log(LL_ERROR, "ret = %d, reply: %s\n", ret, reply);
                return ret;
            }

            snprintf(cmd, sizeof(cmd), "SET ht_capab [SHORT-GI-20]");
            ret = wifi_ctrl_run_cmd(ap_ifname, HCCAST_WIFI_MODE_HOSTAP, cmd, reply, &len);
            if (ret < 0 || len == 0)
            {
                hccast_log(LL_ERROR, "ret = %d, reply: %s\n", ret, reply);
                return ret;
            }
        }
        break;
    }

    snprintf(cmd, sizeof(cmd), "SET channel %d", channel);
    ret = wifi_ctrl_run_cmd(ap_ifname, HCCAST_WIFI_MODE_HOSTAP, cmd, reply, &len);
    if (ret < 0 || len == 0)
    {
        hccast_log(LL_ERROR, "ret = %d, reply: %s\n", ret, reply);
        return ret;
    }

    ret = wifi_ctrl_run_cmd(ap_ifname, HCCAST_WIFI_MODE_HOSTAP, "RELOAD", reply, &len);
    if (ret < 0 || len == 0)
    {
        hccast_log(LL_ERROR, "ret = %d, reply: %s\n", ret, reply);
        return ret;
    }

    return ret;
}

int wifi_ctrl_wpas_p2p_send_cmd(char *cmd)
{
    int ret = 0;
    char reply[1024] = {0};
    unsigned int len = sizeof(reply) - 1;

    char ifname[32] = {0};
    wifi_ctrl_get_p2p_ifname(ifname, sizeof(ifname));

    ret = wifi_ctrl_run_cmd(ifname, HCCAST_WIFI_MODE_STA, cmd, reply, &len);
    if (ret < 0 || len == 0)
    {
        ret = -2;
        hccast_log(LL_ERROR, "%s run error (%s)!\n", cmd, reply);
    }

    return ret;
}

int wifi_ctrl_wpas_p2p_add_group(int group_id)
{
    char cmd[128] = {0};
    char reply[1024] = {0};
    char p2p_ifname[32] = {0};
    int ret = HCCAST_WIFI_ERR_NO_ERROR;
    unsigned int len = sizeof(reply) - 1;

    wifi_ctrl_get_p2p_ifname(p2p_ifname, sizeof(p2p_ifname));
    snprintf(cmd, sizeof(cmd), "P2P_GROUP_ADD persistent=%d", group_id);

    ret = wifi_ctrl_run_cmd(p2p_ifname, HCCAST_WIFI_MODE_STA, cmd, reply, &len);
    if (ret < 0 || len == 0)
    {
        hccast_log(LL_ERROR, "%s run error!\n", cmd);
    }

    return ret;
}

int wifi_ctrl_wpas_p2p_remove_group(void)
{
    char reply[1024] = {0};
    char p2p_ifname[32] = {0};
    char *cmd = "P2P_GROUP_REMOVE p2p0";
    int ret = HCCAST_WIFI_ERR_NO_ERROR;
    unsigned int len = sizeof(reply) - 1;

    wifi_ctrl_get_p2p_ifname(p2p_ifname, sizeof(p2p_ifname));
    ret = wifi_ctrl_run_cmd(p2p_ifname, HCCAST_WIFI_MODE_STA, cmd, reply, &len);
    if (ret < 0 || len == 0)
    {
        hccast_log(LL_ERROR, "%s run error!\n", cmd);
    }

    return ret;
}

int wifi_ctrl_wpas_p2p_get_network_psk(char id, char *psk, unsigned int len)
{
    char val[512] = {0};
    char cmd[256] = {0};
    char reply[1024] = {0};
    char p2p_ifname[32] = {0};
    int ret = HCCAST_WIFI_ERR_NO_ERROR;

    snprintf(cmd, sizeof(cmd), "GET_NETWORK %d psk", id);
    wifi_ctrl_get_p2p_ifname(p2p_ifname, sizeof(p2p_ifname));

    if (NULL == psk || len <= 0)
    {
        ret = HCCAST_WIFI_ERR_CMD_PARAMS_ERROR;
        hccast_log(LL_ERROR, "param error!\n");
        goto ERROR;
    }

    ret = wifi_ctrl_run_cmd(p2p_ifname, HCCAST_WIFI_MODE_STA, cmd, reply, &len);
    if (ret < 0 || len == 0)
    {
        hccast_log(LL_ERROR, "%s run error!\n", cmd);
        goto ERROR;
    }

    if (strncmp(reply, "FAIL", 4) == 0)
    {
        ret = HCCAST_WIFI_ERR_CMD_RUN_FAILED;
        hccast_log(LL_ERROR, "%s (FAIL)\n", cmd);
        goto ERROR;
    }

    memcpy(psk, reply, len);
    hccast_log(LL_DEBUG, "psk == %s\n", psk);
ERROR:
    return ret;
}

int wifi_ctrl_wpas_p2p_get_network_pairwise(int id, char *pairwise, unsigned int len)
{
    char val[512] = {0};
    char cmd[256] = {0};
    char ifname[32] = {0};
    char reply[1024] = {0};
    int ret = HCCAST_WIFI_ERR_NO_ERROR;

    snprintf(cmd, sizeof(cmd), "GET_NETWORK %d pairwise", id);

    if (NULL == pairwise || len <= 0)
    {
        ret = HCCAST_WIFI_ERR_CMD_PARAMS_ERROR;
        hccast_log(LL_ERROR, "param error!\n");
        goto ERROR;
    }

    wifi_ctrl_get_p2p_ifname(ifname, sizeof(ifname));
    ret = wifi_ctrl_run_cmd(ifname, HCCAST_WIFI_MODE_STA, cmd, reply, &len);
    if (ret < 0 || len == 0)
    {
        hccast_log(LL_ERROR, "%s run error!\n", cmd);
        goto ERROR;
    }

    if (strncmp(reply, "FAIL", 4) == 0)
    {
        ret = HCCAST_WIFI_ERR_CMD_RUN_FAILED;
        hccast_log(LL_ERROR, "%s (FAIL)\n", cmd);
        goto ERROR;
    }

    hccast_log(LL_NOTICE, "pairwise == %s\n", reply);
    memcpy(pairwise, reply, len);

ERROR:
    return ret;
}

#ifdef HC_RTOS

#include <getopt.h>
extern int wpa_supplicant_main(int argc, char *argv[]);
int eloop_is_run(void);

__attribute__((weak)) int platform_wifi_power_off(void) {return 0;}
__attribute__((weak)) int platform_wifi_power_on(void)  {return 0;}

static pthread_t g_p2p_tid = 0;
static pthread_t g_sta_tid = 0;
static pthread_t g_hostap_tid = 0;
static int g_p2p_thread_ret = 0;
static int g_sta_thread_ret = 0;
static int g_hostap_thread_ret = 0;

int wifi_ctrl_wpas_hostap_set_best_channel(int ch24G, int ch5G, hccast_wifi_hostap_conf_t *conf)
{
    if (1 == conf->mode)
    {
        conf->channel = ch24G;
        hccast_log(LL_NOTICE, "24G best channel is %d\n", ch24G);
    }
    else if (2 == conf->mode)
    {
        conf->channel = ch5G;
        hccast_log(LL_NOTICE, "5G best channel is %d\n", ch5G);
    }

    return HCCAST_WIFI_ERR_NO_ERROR;
}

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
    //wpa_supplicant -H -i p2p0 -x 9890 -X 9883 -Dwext -c /etc/wpa_supplicant.conf -C /var/run/wpa_supplicant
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

int wifi_ctrl_wpas_hostap_thread_start(hccast_wifi_hostap_conf_t *conf)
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
    wifi_ctrl_wpas_hostap_mark_pending_enable();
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

    if (HCCAST_NET_WIFI_8733BU != hccast_wifi_mgr_get_wifi_model() &&
        HCCAST_NET_WIFI_8822CU != hccast_wifi_mgr_get_wifi_model())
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

int wifi_ctrl_wpas_hostap_thread_stop(void)
{
    wifi_ctrl_hostap_terminate();
    if (g_hostap_tid > 0)
    {
        pthread_join(g_hostap_tid, NULL);
    }
    g_hostap_tid = 0;
    g_hostap_thread_ret = 0;
    wifi_ctrl_wpas_hostap_mark_pending_enable();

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
    //wpa_supplicant -i wlan0 -Dwext -x 9877 -X 9881 -c /etc/wpa_supplicant.conf -C /var/run/wpa_supplicant -N -i p2p0  -x 9890 -X 9883  -Dwext -c /etc/wpa_supplicant.conf -C /var/run/wpa_supplicant
    char *argv[25];
    int i = 0;
    argv[i++] = "wpa_supplicant";
    argv[i++] = "-i";
    argv[i++] = "wlan0";
    argv[i++] = "-Dwext";
    argv[i++] = "-x";
    argv[i++] = port1;
    argv[i++] = "-X";
    argv[i++] = port2;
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
    argv[i++] = "-Dwext";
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

int wifi_ctrl_wpas_sta_thread_start(void)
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

int wifi_ctrl_wpas_sta_thread_stop(void)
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
    //wpa_supplicant -H -i p2p0  -x 9890 -X 9883  -Dwext -c /etc/wpa_supplicant.conf -C /var/run/wpa_supplicant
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

int wifi_ctrl_wpas_p2p_thread_start(void)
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

    if (HCCAST_NET_WIFI_8733BU != hccast_wifi_mgr_get_wifi_model() &&
        HCCAST_NET_WIFI_8822CU != hccast_wifi_mgr_get_wifi_model())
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

int wifi_ctrl_wpas_p2p_thread_stop(void)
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

int wifi_ctrl_wpas_p2p_wps_pbc(void)
{
    char *cmd = "WPS_PBC";
    char reply[1024] = {0};
    char p2p_ifname[32] = {0};
    int ret = HCCAST_WIFI_ERR_NO_ERROR;
    unsigned int len = sizeof(reply) - 1;

    wifi_ctrl_get_p2p_ifname(p2p_ifname, sizeof(p2p_ifname));
    ret = wifi_ctrl_run_cmd(p2p_ifname, HCCAST_WIFI_MODE_STA, cmd, reply, &len);
    if (ret < 0 || len == 0)
    {
        hccast_log(LL_ERROR, "%s run error!\n", cmd);
    }

    return ret;
}

int wifi_ctrl_wpas_p2p_wps_pbc_ex(char *bssid, char *peer_mac)
{
    char reply[1024] = {0};
    char p2p_ifname[32] = {0};
    char cmd[128] = "WPS_PBC";
    int ret = HCCAST_WIFI_ERR_NO_ERROR;
    unsigned int len = sizeof(reply) - 1;

    snprintf(cmd, 128, "WPS_PBC %s", bssid);
    wifi_ctrl_get_p2p_ifname(p2p_ifname, sizeof(p2p_ifname));

    ret = wifi_ctrl_run_cmd(p2p_ifname, HCCAST_WIFI_MODE_STA, cmd, reply, &len);
    if (ret < 0 || len == 0)
    {
        hccast_log(LL_ERROR, "%s run error!\n", cmd);
    }

    return ret;
}

int wifi_ctrl_wpas_power_on(hccast_wifi_pm_e mode)
{
    if (HCCAST_WIFI_PM_MODE_PS == mode)
    {
        return p2p_ctrl_device_power_on();
    }
    else if (HCCAST_WIFI_PM_MODE_HW == mode)
    {
        return platform_wifi_power_on();
    }
    return HCCAST_WIFI_ERR_NO_ERROR;
}

int wifi_ctrl_wpas_power_off(hccast_wifi_pm_e mode)
{
    if (HCCAST_WIFI_PM_MODE_PS == mode)
    {
        return p2p_ctrl_device_power_off();
    }
    else if (HCCAST_WIFI_PM_MODE_HW == mode)
    {
        return platform_wifi_power_off();
    }
    return HCCAST_WIFI_ERR_NO_ERROR;
}

#else // HC_LINUX

static int wifi_ctrl_get_wifi_devname(char *devname, size_t len)
{
    int g_wifi_model = 0;

    g_wifi_model = hccast_wifi_mgr_get_wifi_model();
    if (g_wifi_model == HCCAST_NET_WIFI_8733BU)
    {
        snprintf(devname, len, "rtl8733bu");
    }
    else if (g_wifi_model == HCCAST_NET_WIFI_8811FTV)
    {
        snprintf(devname, len, "rtl8821cu");
    }
    else if (g_wifi_model == HCCAST_NET_WIFI_8188FTV)
    {
        snprintf(devname, len, "rtl8188fu");
    }
    else if (g_wifi_model == HCCAST_NET_WIFI_8822CU)
    {
        snprintf(devname, len, "rtl8822cu");
    }
    else
    {
        hccast_log(LL_ERROR, "unknown wifi model: %d\n", g_wifi_model);
        return HCCAST_WIFI_ERR_CMD_RUN_FAILED;
    }

    return HCCAST_WIFI_ERR_NO_ERROR;
}

int wifi_ctrl_wpas_set_scan_deny(char *reg)
{
    char path[256] = {0};
    char devname[64] = {0};

    if (wifi_ctrl_get_wifi_devname(devname, sizeof(devname)) < 0)
    {
        return HCCAST_WIFI_ERR_CMD_RUN_FAILED;
    }

    // echo 0 > /proc/net/rtl8733bu/p2p0/set_scan_deny
    snprintf(path, sizeof(path), "/proc/net/%s/p2p0/set_scan_deny", devname);
    int fd = open(path, O_WRONLY);
    if (fd < 0)
    {
        hccast_log(LL_ERROR, "%s open failed\n", path);
        return HCCAST_WIFI_ERR_CMD_RUN_FAILED;
    }

    write(fd, reg, strlen(reg));
    close(fd);

    return HCCAST_WIFI_ERR_NO_ERROR;
}

int wifi_ctrl_wpas_set_country_code(char *reg)
{
    char path[256] = {0};
    char devname[64] = {0};

    if (wifi_ctrl_get_wifi_devname(devname, sizeof(devname)) < 0)
    {
        return HCCAST_WIFI_ERR_CMD_RUN_FAILED;
    }

    // echo CN > /proc/net/rtl8733bu/wlan0/country_code
    snprintf(path, sizeof(path), "/proc/net/%s/wlan0/country_code", devname);
    int fd = open(path, O_WRONLY);
    if (fd < 0)
    {
        hccast_log(LL_ERROR, "%s open failed\n", path);
        return HCCAST_WIFI_ERR_CMD_RUN_FAILED;
    }

    write(fd, reg, strlen(reg));
    close(fd);

    return HCCAST_WIFI_ERR_NO_ERROR;
}

#endif // HC_RTOS
#endif // defined(WIFI_RTL_SUPPORT) || defined(WIFI_WPAS_SUPPORT)
