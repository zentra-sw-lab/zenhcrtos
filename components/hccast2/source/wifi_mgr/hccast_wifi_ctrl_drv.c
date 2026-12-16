#include <errno.h>
#include <string.h>
#include <stdio.h>
#include <stddef.h>
#include <stdlib.h>
#include <stdbool.h>
#include <time.h>
#include <unistd.h>
#include <pthread.h>

#ifdef __linux__
    #include <fcntl.h>
    #include <sys/prctl.h>
#else
    #include <iwlib.h>
#endif

#include "hccast_wifi_iw.h"
#include "hccast_net.h"
#include "hccast_wifi_mgr.h"
#include "hccast_wifi_ctrl.h"
#include "hccast_p2p_ctrl.h"
#include "hccast_mira.h"
#include "hccast_log.h"

#ifdef WIFI_TXW_SUPPORT

typedef enum _TXW_SECURITY_TYPE
{
    TXW_KEY_NONE = 0,
    TXW_KEY_WEP,
    TXW_KEY_WEP_SHARE,
    TXW_KEY_WPA,
    TXW_KEY_WPA2,
    TXW_KEY_MIX, // wpa/wpa2
    TXW_KEY_SAE, // wpa3
    TXW_KEY_SAE_COMPIT, // wpa2/wpa3
    TXW_KEY_MAX,
}TXW_SECURITY_TYPE;

static int map_wifi_encrypt_to_txw(int encrypt)
{
    switch(encrypt)
    {
        case HCCAST_WIFI_ENCRYPT_MODE_NONE :
            return TXW_KEY_NONE;
        case HCCAST_WIFI_ENCRYPT_MODE_OPEN_WEP :
            return TXW_KEY_WEP;
        case HCCAST_WIFI_ENCRYPT_MODE_SHARED_WEP :
            return TXW_KEY_WEP_SHARE;
        case HCCAST_WIFI_ENCRYPT_MODE_WPAPSK_AES :
        case HCCAST_WIFI_ENCRYPT_MODE_WPAPSK_TKIP :
            return TXW_KEY_WPA;
        case HCCAST_WIFI_ENCRYPT_MODE_WPA2PSK_AES :
        case HCCAST_WIFI_ENCRYPT_MODE_WPA2PSK_TKIP :
            return TXW_KEY_WPA2;
        case HCCAST_WIFI_ENCRYPT_MODE_WPA2PSK_SAE :
            return TXW_KEY_SAE;
        default:
            return TXW_KEY_NONE;
    }
}

static int map_wifi_encrypt_to_hccast(int encrypt)
{
    // 0-open 1-wpa 2-wpa2
    switch(encrypt)
    {
        case 0 :
            return HCCAST_WIFI_ENCRYPT_MODE_NONE;
        case 1 :
            return HCCAST_WIFI_ENCRYPT_MODE_WPAPSK_AES;
        case 2 :
            return HCCAST_WIFI_ENCRYPT_MODE_WPA2PSK_AES;
        default:
            return HCCAST_WIFI_ENCRYPT_MODE_NONE;
    }
}

int wifi_ctrl_run_cmd(const char *ifname, hccast_wifi_mode_e mode, char *cmd, char *result, unsigned int *len)
{
    return HCCAST_WIFI_ERR_NO_ERROR;
}

int wifi_ctrl_drv_sta_start(void)
{
    struct iwreq iwr;
    char ifname[32] = {0};
    int ioctl_sock;
    int ret = HCCAST_WIFI_ERR_NO_ERROR;

    ioctl_sock = socket(PF_INET, SOCK_DGRAM, 0);
    if (ioctl_sock < 0)
    {
        hccast_log(LL_ERROR, "socket(PF_INET,SOCK_DGRAM): %s\n", strerror(errno));
        return HCCAST_WIFI_ERR_SOCKET_FAILED;
    }

    wifi_ctrl_get_sta_ifname(ifname, sizeof(ifname));
    memset(&iwr, 0, sizeof(iwr));
    strncpy(iwr.ifr_name, ifname, IFNAMSIZ);
    iwr.u.mode = 2; // 3:IW_MODE_MASTER(ap mode), 2:IW_MODE_INFRA(sta mode)

    if (ioctl(ioctl_sock, SIOCSIWMODE, &iwr) < 0)
    {
        ret = HCCAST_WIFI_ERR_IOCTL_FAILED;
        hccast_log(LL_ERROR, "Could not set interface to sta mode! ioctl[SIOCSIWMODE]: %s\n", strerror(errno));
    }
    close(ioctl_sock);
    return ret;
}

int wifi_ctrl_drv_do_ap_connect(const hccast_wifi_ap_info_t *ap_info)
{
    char buf[40];
    char ifname[32] = {0};
    struct iwreq iwr;
    struct iw_scan_req req;
    int ioctl_sock;
    int pw_len = 0;
    int ssid_len = 0;
    int ret = HCCAST_WIFI_ERR_NO_ERROR;

    if (NULL == ap_info)
    {
        hccast_log(LL_ERROR, "ap = null!\n");
        return HCCAST_WIFI_ERR_CMD_PARAMS_ERROR;
    }
    if (strlen(ap_info->ssid) == 0)
    {
        hccast_log(LL_ERROR, "ssid = null!\n");
        return HCCAST_WIFI_ERR_CMD_PARAMS_ERROR;
    }

    ioctl_sock = socket(PF_INET, SOCK_DGRAM, 0);
    if (ioctl_sock < 0)
    {
        hccast_log(LL_ERROR, "socket(PF_INET,SOCK_DGRAM): %s\n", strerror(errno));
        return HCCAST_WIFI_ERR_SOCKET_FAILED;
    }

    wifi_ctrl_get_sta_ifname(ifname, sizeof(ifname));
    pw_len = strlen(ap_info->pwd);
    ssid_len = strlen(ap_info->ssid);
    memset(&iwr, 0, sizeof(iwr));
    strncpy(iwr.ifr_name, ifname, IFNAMSIZ);
    /* flags: 1 = ESSID is active, 0 = not (promiscuous) */
    iwr.u.data.flags = (ssid_len != 0);
    memset(buf, 0, sizeof(buf));
    buf[0] = ARPHRD_ETHER;
    memset(buf + 1, 0, ETH_ALEN);
    buf[ETH_ALEN + 1] = ssid_len;
    memcpy(buf + ETH_ALEN + 2, ap_info->ssid, ssid_len);
    buf[ETH_ALEN + 2 + ssid_len] = pw_len;
    if (pw_len)
        memcpy(buf + ETH_ALEN + 3 + ssid_len, ap_info->pwd, pw_len);
    iwr.u.data.pointer = (caddr_t)buf;

    if (pw_len)
    {
        buf[ssid_len + ETH_ALEN + 3 + pw_len] = map_wifi_encrypt_to_txw(ap_info->encryptMode);
        iwr.u.data.length = ssid_len + ETH_ALEN + 4 + pw_len;
    }
    else
    {
        iwr.u.data.length = ssid_len + ETH_ALEN + 3 + pw_len;
    }

    if (ioctl(ioctl_sock, SIOCGIWCONNECT, &iwr) < 0)
    {
        hccast_log(LL_ERROR, "ioctl[SIOCGIWCONNECT]: %s\n", strerror(errno));
        ret = HCCAST_WIFI_ERR_IOCTL_FAILED;
    }
    close(ioctl_sock);
    return ret;
}

int wifi_ctrl_drv_do_ap_disconnect(void)
{
    char buf[40];
    char ifname[32] = {0};
    struct iwreq iwr;
    struct iw_scan_req req;
    int ioctl_sock;
    int pw_len = 0;
    int ssid_len = 0;
    int ret = HCCAST_WIFI_ERR_NO_ERROR;

    ioctl_sock = socket(PF_INET, SOCK_DGRAM, 0);
    if (ioctl_sock < 0)
    {
        hccast_log(LL_ERROR, "socket(PF_INET,SOCK_DGRAM): %s\n", strerror(errno));
        return HCCAST_WIFI_ERR_SOCKET_FAILED;
    }

    wifi_ctrl_get_sta_ifname(ifname, sizeof(ifname));
    memset(&iwr, 0, sizeof(iwr));
    strncpy(iwr.ifr_name, ifname, IFNAMSIZ);
    /* flags: 1 = ESSID is active, 0 = not (promiscuous) */
    iwr.u.data.flags = 1;
    memset(buf, 0, sizeof(buf));
    buf[0] = ARPHRD_ETHER;
    memset(buf + 1, 0, ETH_ALEN);
    buf[ETH_ALEN+1] = 0;
    iwr.u.data.length = ETH_ALEN + 2;
    iwr.u.data.pointer = (caddr_t)buf;

    if (ioctl(ioctl_sock, SIOCGIWCONNECT, &iwr) < 0)
    {
        hccast_log(LL_ERROR, "ioctl[SIOCGIWCONNECT]: %s\n", strerror(errno));
        ret = HCCAST_WIFI_ERR_IOCTL_FAILED;
    }
    close(ioctl_sock);
    return ret;
}

int wifi_ctrl_drv_get_status(const char *ifname, hccast_wifi_mode_e mode, hccast_wifi_status_result_t *result)
{
    int ret = 0;
    int argc = 0;
    int status = 0;
    char *argv[10];
    char *resp = NULL;
    char val[32] = {0};
    char cmd[128] = {0};

    if (!result || !ifname)
    {
        return HCCAST_WIFI_ERR_CMD_PARAMS_ERROR;
    }
    resp = calloc(BUFFER_LEN, sizeof(char));
    if (!resp)
    {
        hccast_log(LL_ERROR, "%s %d calloc fail\n", __func__, __LINE__);
        return HCCAST_WIFI_ERR_MEM;
    }
    argv[argc++] = "iwpriv";
    argv[argc++] = ifname;
    argv[argc++] = "get_status";
    if (mode == HCCAST_WIFI_MODE_STA)
    {
        sprintf(cmd, "sta");
        argv[argc++] = cmd;
    }
    else if (mode == HCCAST_WIFI_MODE_HOSTAP)
    {
        sprintf(cmd, "ap");
        argv[argc++] = cmd;
    }
    else
    {
        free(resp);
        hccast_log(LL_ERROR, "%s %d mode error\n", __func__, __LINE__);
        return HCCAST_WIFI_ERR_CMD_PARAMS_ERROR;
    }
    ret = iwpriv_cmd(argc, argv, resp);
    usleep(1000);
    if (!ret)
    {
        hccast_log(LL_NOTICE, "result = %s\n", resp);
        if (mode == HCCAST_WIFI_MODE_STA)
        {
            result_get(resp, "\n", "Wpa_state", result->wpa_state, 32);
            if (!strcmp(result->wpa_state,"COMPLETED"))
            {
                if (result_get(resp, "\n", "Channel", val, sizeof(val)) == 0)
                {
                    result->freq = CHANNEL_TO_FREQ(strtol(val, NULL, 10));
                }
                result_get(resp, "\n", "Mode", result->mode, 16);
                result_get(resp, "\n", "BSSID", result->bssid, 18);
                result_get(resp, "\n", "Key_mgmt", result->key_mgmt, 16);
                result_get(resp, "\n", "SSID", result->ssid, WIFI_MAX_SSID_LEN);
            }
        }
        else if (mode == HCCAST_WIFI_MODE_HOSTAP)
        {
            if (result_get(resp, "\n", "Status", val, sizeof(val)) == 0)
            {
                status = strtol(val, NULL, 10);
            }
            if (status == 1)
            {
                if (result_get(resp, "\n", "Channel", val, sizeof(val)) == 0)
                {
                    result->freq = CHANNEL_TO_FREQ(strtol(val, NULL, 10));
                }
                result_get(resp, "\n", "Mode", result->mode, 16);
                result_get(resp, "\n", "Key_mgmt", result->key_mgmt, 16);
                result_get(resp, "\n", "SSID", result->ssid, WIFI_MAX_SSID_LEN);
            }
        }
        hccast_log(LL_INFO, "status: %d\n", status);
        hccast_log(LL_INFO, "freq: %d\n", result->freq);
        hccast_log(LL_INFO, "ssid: %s\n", result->ssid);
        hccast_log(LL_INFO, "bssid: %s\n", result->bssid);
        hccast_log(LL_INFO, "key_mgmt: %s\n", result->key_mgmt);
        hccast_log(LL_INFO, "Mode: %s\n", result->mode);
        hccast_log(LL_INFO, "wpa_state: %s\n", result->wpa_state);
    }
    else
    {
        ret = HCCAST_WIFI_ERR_CMD_RUN_FAILED;
        hccast_log(LL_ERROR, "%s() failed!\n", __func__);
    }
    free(resp);
    return ret;
}

int wifi_ctrl_drv_get_connect_status(void)
{
    char *argv[10];
    char *resp = NULL;
    char val[32] = {0};
    char cmd[128] = {0};
    char ifname[32] = {0};
    int argc = 0;
    int status = 0;
    int ret = HCCAST_WIFI_ERR_NO_ERROR;
    hccast_wifi_status_result_t result;

    resp = calloc(BUFFER_LEN, sizeof(char));
    if (!resp)
    {
        hccast_log(LL_ERROR, "%s %d calloc fail\n", __func__, __LINE__);
        return HCCAST_WIFI_ERR_MEM;
    }
    wifi_ctrl_get_sta_ifname(ifname, sizeof(ifname));
    argv[argc++] = "iwpriv";
    argv[argc++] = ifname;
    argv[argc++] = "get_status";
    sprintf(cmd, "sta");
    argv[argc++] = cmd;
    ret = iwpriv_cmd(argc, argv, resp);
    usleep(1000);
    if (!ret)
    {
        result_get(resp, "\n", "Wpa_state", result.wpa_state, 32);
        if (!strcmp(result.wpa_state,"COMPLETED"))
        {
            ret = 1;
        }
        else if (!strcmp(result.wpa_state,"DISCONNECTED"))
        {
            ret = 0;
        }
    }
    else
    {
        ret = 0;
        hccast_log(LL_ERROR, "%s() failed!\n", __func__);
    }
    hccast_log(LL_INFO, "wpa_state: %s\n", result.wpa_state);
    free(resp);
    return ret;
}

int wifi_ctrl_drv_get_signal_poll(hccast_wifi_signal_poll_result_t *result)
{
    int ret = 0;
    int argc = 0;
    char *argv[10];
    char *resp = NULL;
    char val[32] = {0};
    char ifname[32] = {0};

    if (!result)
    {
        return HCCAST_WIFI_ERR_CMD_PARAMS_ERROR;
    }
    resp = calloc(BUFFER_LEN, sizeof(char));
    if (!resp)
    {
        hccast_log(LL_ERROR, "%s %d calloc fail\n", __func__, __LINE__);
        return HCCAST_WIFI_ERR_MEM;
    }
    wifi_ctrl_get_sta_ifname(ifname, sizeof(ifname));
    argv[argc++] = "iwpriv";
    argv[argc++] = ifname;
    argv[argc++] = "get_signal";
    ret = iwpriv_cmd(argc, argv, resp);
    usleep(1000);
    if (!ret)
    {
        hccast_log(LL_INFO, "result = %s\n",resp);
        if (result_get(resp, "\n", "Channel", val, sizeof(val)) == 0)
        {
            result->frequency = CHANNEL_TO_FREQ(strtol(val, NULL, 10));
        }
        if (result_get(resp, "\n", "Rssi", val, sizeof(val)) == 0)
        {
            result->rssi = atoi(val);
        }
        if (result_get(resp, "\n", "LinkSpeed", val, sizeof(val)) == 0)
        {
            result->linkspeed = strtol(val, NULL, 10);
        }
        hccast_log(LL_INFO, "rssi: %d\n", result->rssi);
        hccast_log(LL_INFO, "linkspeed: %d\n", result->linkspeed);
        hccast_log(LL_INFO, "frequency: %d\n", result->frequency);
    }
    else
    {
        ret = HCCAST_WIFI_ERR_CMD_RUN_FAILED;
        hccast_log(LL_ERROR, "%s() failed!\n", __func__);
    }
    free(resp);
    return ret;
}

int wifi_ctrl_drv_do_scan(void)
{
    char ifname[32] = {0};
    struct iwreq iwr;
    struct iw_scan_req req;
    int ioctl_sock;
    int ret = HCCAST_WIFI_ERR_NO_ERROR;

    ioctl_sock = socket(PF_INET, SOCK_DGRAM, 0);
    if (ioctl_sock < 0)
    {
        hccast_log(LL_ERROR, "socket(PF_INET,SOCK_DGRAM): %s\n", strerror(errno));
        return HCCAST_WIFI_ERR_SOCKET_FAILED;
    }

    wifi_ctrl_get_sta_ifname(ifname, sizeof(ifname));
    memset(&iwr, 0, sizeof(iwr));
    strncpy(iwr.ifr_name, ifname, IFNAMSIZ);

    if (ioctl(ioctl_sock, SIOCSIWSCAN, &iwr) < 0)
    {
        printf("ioctl[SIOCSIWSCAN]: %s\n", strerror(errno));
        ret = HCCAST_WIFI_ERR_IOCTL_FAILED;
    }
    close(ioctl_sock);
    return ret;
}

int wifi_ctrl_drv_get_scan_status(void)
{
    int ret = 0;
    char ifname[32] = {0};
    hccast_wifi_status_result_t result = {0};
    wifi_ctrl_get_sta_ifname(ifname, sizeof(ifname));

    ret = wifi_ctrl_drv_get_status(ifname, HCCAST_WIFI_MODE_STA, &result);
    if (ret)
    {
        return 0;
    }

    printf("%s() wpa_state: %s\n", __func__, result.wpa_state);
    if (!strcmp(result.wpa_state, "SCANNING"))
    {
        ret = 1;
    }
    else
    {
        ret = 0;
    }
    return ret;
}

static int wifi_ctrl_drv_get_aplist_from_buf(hccast_wifi_scan_result_t *scan_res, u8 *buf)
{
    int i = 0, j = 0;
    char freq[64]   = {0};
    char ssid[256]  = {0};
    char flags[8]   = {0};
    char bssid[18]  = {0};
    char line[1024] = {0};
    char signal[64] = {0};

    for (i = 1; !get_line_from_buf(i, line, buf); i++, j++)
    {
        memset(ssid, 0, sizeof(ssid));
        memset(bssid, 0, sizeof(bssid));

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
        memcpy(scan_res->apinfo[j].bssid, bssid, sizeof(scan_res->apinfo[j].bssid));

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

        int encrypt = atoi(flags);
        scan_res->apinfo[j].encryptMode = map_wifi_encrypt_to_hccast(encrypt);

        hccast_log(LL_NOTICE, "%s %d %d %d %s\n", scan_res->apinfo[j].bssid, scan_res->apinfo[j].freq,\
                    scan_res->apinfo[j].quality, scan_res->apinfo[j].encryptMode, scan_res->apinfo[j].ssid);
    }
    scan_res->ap_num = j;
    hccast_log(LL_NOTICE, "scan ap_num = %d.\n", scan_res->ap_num);

    return HCCAST_WIFI_ERR_NO_ERROR;
}

int wifi_ctrl_drv_get_aplist(hccast_wifi_scan_result_t *scan_res)
{
    u8 *res_buf;
    struct iwreq iwr;
    struct iw_scan_req req;
    char ifname[32] = {0};
    size_t res_buf_len;
    int ioctl_sock;
    int ret = HCCAST_WIFI_ERR_NO_ERROR;

    res_buf_len = IW_SCAN_MAX_DATA;
    wifi_ctrl_get_sta_ifname(ifname, sizeof(ifname));
    ioctl_sock = socket(PF_INET, SOCK_DGRAM, 0);
    if (ioctl_sock < 0)
    {
        hccast_log(LL_ERROR, "socket(PF_INET,SOCK_DGRAM): %s\n", strerror(errno));
        return HCCAST_WIFI_ERR_SOCKET_FAILED;
    }

    for (;;)
    {
        res_buf = malloc(res_buf_len);
        if (res_buf == NULL)
        {
            ret = HCCAST_WIFI_ERR_MEM;
            hccast_log(LL_ERROR, "[%s][%d] malloc fail\n", __FUNCTION__, __LINE__);
            goto exit;
        }

        memset(&iwr, 0, sizeof(iwr));
        strncpy(iwr.ifr_name, ifname, IFNAMSIZ);
        iwr.u.data.pointer = res_buf;
        iwr.u.data.length = res_buf_len;

        if (ioctl(ioctl_sock, SIOCGIWSCAN, &iwr) == 0)
        {
            wifi_ctrl_drv_get_aplist_from_buf(scan_res, res_buf);
            break;
        }
        if (errno == E2BIG && res_buf_len < 65535)
        {
            free(res_buf);
            res_buf = NULL;
            res_buf_len *= 2;
            if (res_buf_len > 65535)
                res_buf_len = 65535; /* 16-bit length field */
            hccast_log(LL_ERROR, "Scan results did not fit - "
                   "trying larger buffer (%lu bytes)\n",
                   (unsigned long)res_buf_len);
        }
        else
        {
            ret = HCCAST_WIFI_ERR_IOCTL_FAILED;
            hccast_log(LL_ERROR, "ioctl[SIOCGIWSCAN]: %d %s, res_buf_len: %ld\n", errno, strerror(errno), res_buf_len);
            goto exit;
        }
    }
    if (iwr.u.data.length > res_buf_len)
    {
        goto exit;
    }
    hccast_log(LL_NOTICE, "[%s][%d] res_buf =\n",__FUNCTION__,__LINE__);
    hccast_log(LL_NOTICE, "%s\n",res_buf);
exit:
    close(ioctl_sock);
    if (res_buf)
    {
        free(res_buf);
        res_buf = NULL; 
    }
    return ret;
}

int wifi_ctrl_drv_hostap_start(hccast_wifi_hostap_conf_t *conf)
{
    int ret = 0;
    int argc = 0;
    int mode = 1; // 1:ap mode
    int ioctl_sock;
    char *argv[10];
    char cmd[256] = {0};
    char ifname[32] = {0};
    struct iwreq iwr;

    wifi_ctrl_get_sta_ifname(ifname, sizeof(ifname));
    argv[argc++] = "iwpriv";
    argv[argc++] = ifname;
    argv[argc++] = "drv_init";
    sprintf(cmd, "%d,%d,%s,%s", mode, conf->channel, conf->ssid, conf->pwd);
    argv[argc++] = cmd;
    iwpriv_cmd(argc, argv, NULL);
    usleep(1000);

    ioctl_sock = socket(PF_INET, SOCK_DGRAM, 0);
    if (ioctl_sock < 0)
    {
        hccast_log(LL_ERROR, "socket(PF_INET,SOCK_DGRAM): %s\n", strerror(errno));
        return HCCAST_WIFI_ERR_SOCKET_FAILED;
    }

    wifi_ctrl_get_sta_ifname(ifname, sizeof(ifname));
    memset(&iwr, 0, sizeof(iwr));
    strncpy(iwr.ifr_name, ifname, IFNAMSIZ);
    iwr.u.mode = 3; // 3:IW_MODE_MASTER(ap mode), 2:IW_MODE_INFRA(sta mode)

    if (ioctl(ioctl_sock, SIOCSIWMODE, &iwr) < 0)
    {
        ret = HCCAST_WIFI_ERR_IOCTL_FAILED;
        hccast_log(LL_ERROR, "Could not set interface to ap mode! ioctl[SIOCSIWMODE]: %s\n", strerror(errno));
    }
    close(ioctl_sock);
    return ret;
}

int wifi_ctrl_drv_hostap_get_status(hccast_wifi_hostap_status_result_t *result)
{
    int ret = 0;
    int argc = 0;
    int status = 0;
    char *argv[10];
    char *resp = NULL;
    char val[32] = {0};
    char cmd[128] = {0};
    char ifname[32] = {0};

    if (!result)
    {
        return HCCAST_WIFI_ERR_CMD_PARAMS_ERROR;
    }
    resp = calloc(BUFFER_LEN, sizeof(char));
    if (!resp)
    {
        hccast_log(LL_ERROR, "%s %d calloc fail\n", __func__, __LINE__);
        return HCCAST_WIFI_ERR_MEM;
    }
    wifi_ctrl_get_sta_ifname(ifname, sizeof(ifname));
    argv[argc++] = "iwpriv";
    argv[argc++] = "ap_get";
    argv[argc++] = ifname;

    ret = iwpriv_cmd(argc, argv, resp);
    usleep(1000);
    if (!ret)
    {
        hccast_log(LL_NOTICE, "result = %s\n", resp);
        if (result_get(resp, "\n", "Status", val, sizeof(val)) == 0)
        {
            status = strtol(val, NULL, 10);
        }
        if (status == 1)
        {
            if (result_get(resp, "\n", "Channel", val, sizeof(val)) == 0)
            {
                result->channel = strtol(val, NULL, 10);
            }
            if (result_get(resp, "\n", "Sta_num", val, sizeof(val)) == 0)
            {
                result->num_sta = strtol(val, NULL, 10);
            }
            result_get(resp, "\n", "SSID", result->ssid, WIFI_MAX_SSID_LEN);
        }
        hccast_log(LL_INFO, "status: %d\n", status);
        hccast_log(LL_INFO, "ssid: %s\n", result->ssid);
        hccast_log(LL_INFO, "channel: %d\n", result->channel);
        hccast_log(LL_INFO, "num_sta: %d\n", result->num_sta);
    }
    else
    {
        ret = HCCAST_WIFI_ERR_CMD_RUN_FAILED;
        hccast_log(LL_ERROR, "%s() failed!\n", __func__);
    }
    free(resp);
    return ret;
}

int wifi_ctrl_drv_hostap_get_sta_num(void)
{
    hccast_wifi_hostap_status_result_t result = {0};
    wifi_ctrl_drv_hostap_get_status(&result);
    return result.num_sta;
}

#endif // WIFI_TXW_SUPPORT
