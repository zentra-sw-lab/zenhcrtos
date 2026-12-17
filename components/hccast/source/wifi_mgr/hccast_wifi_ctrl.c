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

typedef enum
{
#if defined(WIFI_RTL_SUPPORT) || defined(WIFI_ATBM_SUPPORT) || defined(WIFI_AIC8800D_SUPPORT) || defined(WIFI_SWT6621S_SUPPORT)
    HCCAST_WIFI_MODEL_RTL = 0,
#endif
#ifdef WIFI_ECR_SUPPORT
    HCCAST_WIFI_MODEL_ECR,
#endif
#ifdef WIFI_TXW_SUPPORT
    HCCAST_WIFI_MODEL_TXW,
#endif
    HCCAST_WIFI_MODEL_MAX,
} hccast_wifi_model_e;

typedef struct {
    const char *desc;
    int (*init)(hccast_wifi_mgr_event_callback func);
    int (*uninit)(void);
    int (*get_capability)(char *type, char *res, size_t res_len);
    int (*connect)(const hccast_wifi_ap_info_t *ap_info);
    int (*disconnect)(void);
    int (*get_status)(const char *ifname, hccast_wifi_mode_e mode, hccast_wifi_status_result_t *result);
    int (*get_connect_status)(void);
    int (*get_signal_poll)(hccast_wifi_signal_poll_result_t *result);
    int (*get_list_net)(char *ifname, hccast_wifi_list_net_result_t *res);
    int (*scan)(void);
    int (*abort_scan)(char *ifname);
    int (*get_scan_status)(void);
    int (*get_aplist)(hccast_wifi_scan_result_t *scan_res);
    int (*set_scan_timeout)(int timeout);
    int (*set_scan_duration)(int duration);
    int (*hostap_set_conf)(hccast_wifi_hostap_conf_t *conf);
    int (*hostap_switch_mode)(hccast_wifi_freq_mode_e mode);
    int (*hostap_switch_mode_ex)(hccast_wifi_freq_mode_e mode, int channel, int flag);
    int (*hostap_switch_channel)(int channel);
    int (*hostap_interface_enable)(bool enable);
    int (*hostap_get_sta_num)(void);
    int (*hostap_get_status)(hccast_wifi_hostap_status_result_t *result);
    int (*p2p_send_cmd)(char *cmd);
    int (*p2p_add_group)(int group_id);
    int (*p2p_remove_group)(void);
    int (*p2p_get_network_psk)(char id, char *psk, unsigned int len);
    int (*p2p_get_network_pairwise)(int id, char *pairwise, unsigned int len);
    int (*set_p2p_rocs_interval)(const char *ifname, int ap_time, int p2p_time);
#ifdef HC_RTOS
    int (*sta_start)(void);
    int (*sta_stop)(void);
    int (*hostap_start)(hccast_wifi_hostap_conf_t *conf);
    int (*hostap_stop)(void);
    int (*hostap_set_best_channel)(int ch24G, int ch5G, hccast_wifi_hostap_conf_t *conf);
    int (*p2p_start)(void);
    int (*p2p_stop)(void);
    int (*p2p_wps_pbc)(void);
    int (*p2p_wps_pbc_ex)(char *bssid, char *peer_mac);
    int (*p2p_wps_pin_ex)(char *bssid, char *pin);
    int (*power_on)(hccast_wifi_pm_e mode);
    int (*power_off)(hccast_wifi_pm_e mode);
#else
    int (*set_country_code)(char *reg);
    int (*set_scan_deny)(char *reg);
#endif
} wifi_ctrl_api_st;

static wifi_ctrl_api_st g_wifi_ctrl_apis[HCCAST_WIFI_MODEL_MAX] = {
#if defined(WIFI_RTL_SUPPORT) || defined(WIFI_ATBM_SUPPORT) || defined(WIFI_AIC8800D_SUPPORT) || defined(WIFI_SWT6621S_SUPPORT)
    [HCCAST_WIFI_MODEL_RTL] = {
        .desc = "RTL",
        .init = wifi_ctrl_wpas_init,
        .uninit = wifi_ctrl_wpas_uninit,
        .get_capability = wifi_ctrl_wpas_get_capability,
        .connect = wifi_ctrl_wpas_do_ap_connect,
        .disconnect = wifi_ctrl_wpas_do_ap_disconnect,
        .get_status = wifi_ctrl_wpas_get_status,
        .get_connect_status = wifi_ctrl_wpas_get_connect_status,
        .get_signal_poll = wifi_ctrl_wpas_get_signal_poll,
        .get_list_net = wifi_ctrl_wpas_get_list_net,
        .scan = wifi_ctrl_wpas_do_scan,
        .abort_scan = wifi_ctrl_wpas_do_abort_scan,
        .get_scan_status = wifi_ctrl_wpas_get_scan_status,
        .get_aplist = wifi_ctrl_wpas_get_aplist,
        .set_scan_timeout = wifi_ctrl_wpas_set_scan_timeout,
        .set_scan_duration = NULL,
        .hostap_set_conf = wifi_ctrl_wpas_hostap_set_conf,
        .hostap_switch_mode = wifi_ctrl_wpas_hostap_switch_mode,
        .hostap_switch_mode_ex = wifi_ctrl_wpas_hostap_switch_mode_ex,
        .hostap_switch_channel = wifi_ctrl_wpas_hostap_switch_channel,
        .hostap_interface_enable = wifi_ctrl_wpas_hostap_interface_enable,
        .hostap_get_status = wifi_ctrl_wpas_hostap_get_status,
        .hostap_get_sta_num = wifi_ctrl_wpas_hostap_get_sta_num,
        .p2p_send_cmd = wifi_ctrl_wpas_p2p_send_cmd,
        .p2p_add_group = wifi_ctrl_wpas_p2p_add_group,
        .p2p_remove_group = wifi_ctrl_wpas_p2p_remove_group,
        .p2p_get_network_psk = wifi_ctrl_wpas_p2p_get_network_psk,
        .p2p_get_network_pairwise = wifi_ctrl_wpas_p2p_get_network_pairwise,
#ifdef HC_RTOS
        .sta_start = wifi_ctrl_wpas_sta_thread_start,
        .sta_stop = wifi_ctrl_wpas_sta_thread_stop,
        .hostap_start = wifi_ctrl_wpas_hostap_thread_start,
        .hostap_stop = wifi_ctrl_wpas_hostap_thread_stop,
        .hostap_set_best_channel = wifi_ctrl_wpas_hostap_set_best_channel,
        .p2p_start = wifi_ctrl_wpas_p2p_thread_start,
        .p2p_stop = wifi_ctrl_wpas_p2p_thread_stop,
        .p2p_wps_pbc = wifi_ctrl_wpas_p2p_wps_pbc,
        .p2p_wps_pbc_ex = wifi_ctrl_wpas_p2p_wps_pbc_ex,
        .p2p_wps_pin_ex = wifi_ctrl_wpas_p2p_wps_pin_ex,
        .power_on = wifi_ctrl_wpas_power_on,
        .power_off = wifi_ctrl_wpas_power_off,
#else
        .set_country_code = wifi_ctrl_wpas_set_country_code,
        .set_scan_deny = wifi_ctrl_wpas_set_scan_deny,
#endif
    },
#endif

#ifdef WIFI_ECR_SUPPORT
    [HCCAST_WIFI_MODEL_ECR] = {
        .desc = "ECR",
        .init = wifi_ctrl_wpas_init,
        .uninit = wifi_ctrl_wpas_uninit,
        .get_capability = wifi_ctrl_wpas_get_capability,
        .connect = wifi_ctrl_wpas_do_ap_connect,
        .disconnect = wifi_ctrl_wpas_do_ap_disconnect,
        .get_status = wifi_ctrl_wpas_get_status,
        .get_connect_status = wifi_ctrl_wpas_get_connect_status,
        .get_signal_poll = wifi_ctrl_wpas_get_signal_poll,
        .get_list_net = wifi_ctrl_wpas_get_list_net,
        .scan = wifi_ctrl_wpas_do_scan,
        .abort_scan = wifi_ctrl_wpas_do_abort_scan,
        .get_scan_status = wifi_ctrl_wpas_get_scan_status,
        .get_aplist = wifi_ctrl_wpas_get_aplist,
        .set_scan_timeout = NULL,
        .set_scan_duration = wifi_ctrl_wpas_ecr_set_scan_duration,
        .hostap_set_conf = wifi_ctrl_wpas_ecr_hostap_set_conf,
        .hostap_switch_mode = wifi_ctrl_wpas_ecr_hostap_switch_mode,
        .hostap_switch_mode_ex = wifi_ctrl_wpas_ecr_hostap_switch_mode_ex,
        .hostap_switch_channel = wifi_ctrl_wpas_ecr_hostap_switch_channel,
        .hostap_interface_enable = wifi_ctrl_wpas_ecr_hostap_interface_enable,
        .hostap_get_status = wifi_ctrl_wpas_ecr_hostap_get_status,
        .hostap_get_sta_num = wifi_ctrl_wpas_ecr_hostap_get_sta_num,
        .p2p_send_cmd = wifi_ctrl_wpas_p2p_send_cmd,
        .p2p_add_group = wifi_ctrl_wpas_p2p_add_group,
        .p2p_remove_group = wifi_ctrl_wpas_p2p_remove_group,
        .p2p_get_network_psk = wifi_ctrl_wpas_p2p_get_network_psk,
        .p2p_get_network_pairwise = wifi_ctrl_wpas_p2p_get_network_pairwise,
#ifdef HC_RTOS
        .sta_start = wifi_ctrl_wpas_sta_thread_start,
        .sta_stop = wifi_ctrl_wpas_sta_thread_stop,
        .hostap_start = wifi_ctrl_wpas_ecr_hostap_thread_start,
        .hostap_stop = wifi_ctrl_wpas_ecr_hostap_thread_stop,
        .hostap_set_best_channel = wifi_ctrl_wpas_hostap_set_best_channel,
        .p2p_start = wifi_ctrl_wpas_ecr_p2p_thread_start,
        .p2p_stop = wifi_ctrl_wpas_ecr_p2p_thread_stop,
        .p2p_wps_pbc = wifi_ctrl_wpas_p2p_wps_pbc,
        .p2p_wps_pbc_ex = wifi_ctrl_wpas_p2p_wps_pbc_ex,
        .p2p_wps_pin_ex = wifi_ctrl_wpas_p2p_wps_pin_ex,
        .power_on = NULL,
        .power_off = NULL,
#else
        .set_country_code = NULL,
        .set_scan_deny = NULL,
#endif
    },
#endif

#ifdef WIFI_TXW_SUPPORT
    [HCCAST_WIFI_MODEL_TXW] = {
        .desc = "TXW",
        .init = NULL,
        .uninit = NULL,
        .get_capability = NULL,
        .connect = wifi_ctrl_drv_do_ap_connect,
        .disconnect = wifi_ctrl_drv_do_ap_disconnect,
        .get_status = wifi_ctrl_drv_get_status,
        .get_connect_status = wifi_ctrl_drv_get_connect_status,
        .get_signal_poll = wifi_ctrl_drv_get_signal_poll,
        .get_list_net = NULL,
        .scan = wifi_ctrl_drv_do_scan,
        .abort_scan = NULL,
        .get_scan_status = wifi_ctrl_drv_get_scan_status,
        .get_aplist = wifi_ctrl_drv_get_aplist,
        .set_scan_timeout = NULL,
        .set_scan_duration = NULL,
        .hostap_set_conf = NULL,
        .hostap_switch_mode = NULL,
        .hostap_switch_mode_ex = NULL,
        .hostap_switch_channel = NULL,
        .hostap_interface_enable = NULL,
        .hostap_get_sta_num = wifi_ctrl_drv_hostap_get_sta_num,
        .hostap_get_status = wifi_ctrl_drv_hostap_get_status,
        .p2p_send_cmd = NULL,
        .p2p_add_group = NULL,
        .p2p_remove_group = NULL,
        .p2p_get_network_psk = NULL,
        .p2p_get_network_pairwise = NULL,
#ifdef HC_RTOS
        .sta_start = wifi_ctrl_drv_sta_start,
        .sta_stop = NULL,
        .hostap_start = wifi_ctrl_drv_hostap_start,
        .hostap_stop = NULL,
        .hostap_set_best_channel = NULL,
        .p2p_start = NULL,
        .p2p_stop = NULL,
        .p2p_wps_pbc = NULL,
        .p2p_wps_pbc_ex = NULL,
        .p2p_wps_pin_ex = NULL,
        .power_on = NULL,
        .power_off = NULL,
#else
        .set_country_code = NULL,
        .set_scan_deny = NULL,
#endif
    },
#endif
};

#define unlikely(x) __builtin_expect(!!(x), 0)
#define CHECK_WIFI_API_CALL(func, ...) \
    do { \
        if (unlikely(!g_active_wifi_api)) { \
            return 0; \
        } \
        if (unlikely(!g_active_wifi_api->func)) { \
            return 0; \
        } \
        return g_active_wifi_api->func(__VA_ARGS__); \
    } while(0)

pthread_cond_t g_wifi_p2p_cond = PTHREAD_COND_INITIALIZER;
pthread_mutex_t g_wifi_p2p_mutex = PTHREAD_MUTEX_INITIALIZER;
pthread_mutex_t g_wifi_acs_mutex = PTHREAD_MUTEX_INITIALIZER;

static wifi_ctrl_api_st *g_active_wifi_api = NULL;
static hccast_wifi_hostap_conf_t g_hostap_conf = {0};
static hccast_wifi_stat_e g_wifi_op_stat = HCCAST_WIFI_STAT_IDLE;

static char g_p2p_ifname[32]    = "p2p0";
static char g_ap_ifname[32]     = "wlan0";
static char g_sta_ifname[32]    = "wlan0";

static bool g_wait_ap_acs_en = false;
static bool g_wait_ap_acs_en_to_start_mira = false;

int wifi_ctrl_set_active_wifi_api(int wifi_model)
{
    switch(wifi_model)
    {
#ifdef WIFI_RTL_SUPPORT
        case HCCAST_NET_WIFI_8733BU:
        case HCCAST_NET_WIFI_8733BS:
        case HCCAST_NET_WIFI_8188FTV:
        case HCCAST_NET_WIFI_8811FTV:
        case HCCAST_NET_WIFI_8822CS:
        case HCCAST_NET_WIFI_NXP8987:
		case HCCAST_NET_WIFI_8822CU:
            g_active_wifi_api = &g_wifi_ctrl_apis[HCCAST_WIFI_MODEL_RTL];
            break;
#endif
#if defined(WIFI_ATBM_SUPPORT) && defined(HC_RTOS)
        case HCCAST_NET_WIFI_ATBM6132C:
            g_active_wifi_api = &g_wifi_ctrl_apis[HCCAST_WIFI_MODEL_RTL];
            g_active_wifi_api->sta_start = wifi_ctrl_wpas_atbm_sta_thread_start;
            g_active_wifi_api->sta_stop = wifi_ctrl_wpas_atbm_sta_thread_stop;
            g_active_wifi_api->hostap_start = wifi_ctrl_wpas_atbm_hostap_thread_start;
            g_active_wifi_api->hostap_stop = wifi_ctrl_wpas_atbm_hostap_thread_stop;
            g_active_wifi_api->p2p_start = wifi_ctrl_wpas_atbm_p2p_thread_start;
            g_active_wifi_api->p2p_stop = wifi_ctrl_wpas_atbm_p2p_thread_stop;
            g_active_wifi_api->set_p2p_rocs_interval = wifi_ctrl_atbm_set_p2p_rocs_interval;
            break;
#endif
#if defined(WIFI_AIC8800D_SUPPORT)
        case HCCAST_NET_WIFI_8800D:
        case HCCAST_NET_WIFI_8800DC:
            g_active_wifi_api = &g_wifi_ctrl_apis[HCCAST_WIFI_MODEL_RTL];
#ifdef HC_RTOS
            g_active_wifi_api->sta_start = wifi_ctrl_wpas_aic_sta_thread_start;
            g_active_wifi_api->sta_stop = wifi_ctrl_wpas_aic_sta_thread_stop;
            g_active_wifi_api->hostap_start = wifi_ctrl_wpas_aic_hostap_thread_start;
            g_active_wifi_api->hostap_stop = wifi_ctrl_wpas_aic_hostap_thread_stop;
            g_active_wifi_api->p2p_start = wifi_ctrl_wpas_aic_p2p_thread_start;
            g_active_wifi_api->p2p_stop = wifi_ctrl_wpas_aic_p2p_thread_stop;
#else
            g_active_wifi_api->set_country_code = wifi_ctrl_wpas_aic_set_country_code;
            g_active_wifi_api->set_scan_deny = wifi_ctrl_wpas_aic_set_scan_deny;
#endif
            break;
#endif

#ifdef WIFI_ECR_SUPPORT
        case HCCAST_NET_WIFI_ECR6600U:
            g_active_wifi_api = &g_wifi_ctrl_apis[HCCAST_WIFI_MODEL_ECR];
            break;
#endif
#ifdef WIFI_TXW_SUPPORT
        case HCCAST_NET_WIFI_TXW901:
            g_active_wifi_api = &g_wifi_ctrl_apis[HCCAST_WIFI_MODEL_TXW];
            break;
#endif
#ifdef WIFI_SWT6621S_SUPPORT
	case HCCAST_NET_WIFI_SWT6621S:
	    g_active_wifi_api = &g_wifi_ctrl_apis[HCCAST_WIFI_MODEL_RTL];
	    break;
#endif
	default:
            g_active_wifi_api = NULL;
            break;
    }

    return HCCAST_WIFI_ERR_NO_ERROR;
}

int wifi_ctrl_set_p2p_rocs_interval(const char *ifname, int ap_time, int p2p_time)
{
    CHECK_WIFI_API_CALL(set_p2p_rocs_interval, ifname, ap_time, p2p_time);
}

int wifi_ctrl_set_sta_ifname(char *ifname)
{
    snprintf(g_sta_ifname, sizeof(g_sta_ifname), "%s", ifname);
    return 0;
}

int wifi_ctrl_get_sta_ifname(char *ifname, int len)
{
    int ret = -1;
    if (ifname && len > 0)
    {
        snprintf(ifname, len, "%s", g_sta_ifname);
        ret = 0;
    }

    return ret;
}

int wifi_ctrl_set_ap_ifname(char *ifname)
{
    snprintf(g_ap_ifname, sizeof(g_ap_ifname), "%s", ifname);
    return 0;
}

int wifi_ctrl_get_ap_ifname(char *ifname, int len)
{
    int ret = -1;
    if (ifname && len > 0)
    {
        snprintf(ifname, len, "%s", g_ap_ifname);
        ret = 0;
    }

    return ret;
}

int wifi_ctrl_set_p2p_ifname(char *ifname)
{
    snprintf(g_p2p_ifname, sizeof(g_p2p_ifname), "%s", ifname);
    return 0;
}

int wifi_ctrl_get_p2p_ifname(char *ifname, int len)
{
    int ret = -1;
    if (ifname && len > 0)
    {
        snprintf(ifname, len, "%s", g_p2p_ifname);
        ret = 0;
    }

    return ret;
}

int get_line_from_buf(int index, char *line, char *buf)
{
    int i = 0;
    int j;
    int endcnt = -1;
    char *linestart = buf;
    int len;

    if (NULL == line || NULL == buf)
    {
        hccast_log(LL_ERROR, "param error!\n");
        return -1;
    }

    while (1)
    {
        if (buf[i] == '\n' || buf[i] == '\r' || buf[i] == '\0')
        {
            endcnt++;
            if (index == endcnt)
            {
                len = &buf[i] - linestart;
                strncpy(line, linestart, len);
                line[len] = '\0';
                return 0;
            }
            else
            {
                /* update linestart */
                for (j = i + 1; buf[j];)
                {
                    if (buf[j] == '\n' || buf[j] == '\r')
                        j++;
                    else
                        break;
                }
                if (!buf[j])
                    return -1;
                linestart = &buf[j];
                i = j;
            }
        }

        if (!buf[i])
            return -1;
        i++;
    }
}

/**
 * It converts a string like "\xE4\xB8\xAD\xE6\x96\x87" to "Chinese" and
 * removes the escape symbols for characters '\\' '"'
 *
 * @param srcStr The string to be converted.
 *
 * @return the address of the first character in the string.
 */
char *wifi_ctrl_chinese_conversion(char *srcStr)
{
    int src_i, dest_i;
    int srcLen = 0;

    if (NULL == srcStr)
    {
        hccast_log(LL_ERROR, "param error!\n");
        return NULL;
    }

    srcLen = strlen(srcStr);

    for (src_i = 0, dest_i = 0; src_i < srcLen; src_i++, dest_i++)
    {
        if (srcStr[src_i] == '\\' && (srcStr[src_i + 1] == 'x' || srcStr[src_i + 1] == 'X'))
        {
            char tmp[3] = "";
            tmp[0] = srcStr[src_i + 2];
            tmp[1] = srcStr[src_i + 3];
            srcStr[dest_i] = strtoul(tmp, NULL, 16);
            src_i += 3;
        }
        else if (srcStr[src_i] == '\\' && (srcStr[src_i + 1] == '\\' || srcStr[src_i + 1] == '"'))
        {
            srcStr[dest_i] = srcStr[src_i + 1];
            src_i += 1;
        }
        else
        {
            srcStr[dest_i] = srcStr[src_i];
        }
    }
    srcStr[dest_i] = '\0';

    return srcStr;
}

int result_get(char *str, const char *delim, char *key, char *val, int val_len)
{
    if (NULL == str || NULL == key || NULL == val)
    {
        hccast_log(LL_ERROR, "param error!\n");
        return HCCAST_WIFI_ERR_CMD_PARAMS_ERROR;
    }

    hccast_log(LL_DEBUG, "query key = %s\n", key);
    char keys[64] = {0};
    char vals[256] = {0};
    char *token;
    char *saveptr;

    char *strs = strdup(str);
    token = strtok_r(strs, delim, &saveptr);

    while (token != NULL)
    {
        sscanf(token, "%[^=]=%[^\n]", keys, vals);

        if (!strcmp(key, keys))
        {
            //printf("keys: %s, vals: %s.\n", keys, vals);
            strncpy(val, vals, val_len);
            break;
        }

        token = strtok_r(NULL, delim, &saveptr);
    }

    free(strs);

    return HCCAST_WIFI_ERR_NO_ERROR;
}

void wifi_ctrl_set_wait_ap_acs_en(bool en)
{
    g_wait_ap_acs_en = en;
}

bool wifi_ctrl_get_wait_ap_acs_en(void)
{
    return g_wait_ap_acs_en;
}

void wifi_ctrl_set_wait_ap_acs_en_to_start_mira(bool en)
{
    g_wait_ap_acs_en_to_start_mira = en;
}

bool wifi_ctrl_get_wait_ap_acs_en_to_start_mira(void)
{
    return g_wait_ap_acs_en_to_start_mira;
}

int wifi_ctrl_acs_lock(void)
{
    return pthread_mutex_lock(&g_wifi_acs_mutex);
}

int wifi_ctrl_acs_unlock(void)
{
    return pthread_mutex_unlock(&g_wifi_acs_mutex);
}

int wifi_ctrl_p2p_lock()
{
    return pthread_mutex_lock(&g_wifi_p2p_mutex);
}

int wifi_ctrl_p2p_unlock()
{
    return pthread_mutex_unlock(&g_wifi_p2p_mutex);
}

int wifi_ctrl_signal()
{
    return pthread_cond_signal(&g_wifi_p2p_cond);
}

/**
 * Used to abort the current wifi block operation.
 */
void wifi_ctrl_do_op_abort()
{
    while (wifi_ctrl_is_busy())
    {
        wifi_ctrl_p2p_lock();
        wifi_ctrl_signal();

        g_wifi_op_stat |= HCCAST_WIFI_STAT_IDLE;
        g_wifi_op_stat |= HCCAST_WIFI_STAT_DISCONNECTING;
        g_wifi_op_stat &= ~(HCCAST_WIFI_STAT_SCANNING | HCCAST_WIFI_STAT_CONNECTING);
        wifi_ctrl_p2p_unlock();

        usleep(150 * 1000);
    }

    g_wifi_op_stat |= HCCAST_WIFI_STAT_IDLE;
}

/**
 * Used to abort the current wifi scanning block operation.
 */
void wifi_ctrl_do_op_scanning_abort()
{
    if (HCCAST_WIFI_STAT_SCANNING == (g_wifi_op_stat & HCCAST_WIFI_STAT_SCANNING))
    {
        wifi_ctrl_p2p_lock();
        wifi_ctrl_signal();
        wifi_ctrl_p2p_unlock();
    }

    g_wifi_op_stat |= HCCAST_WIFI_STAT_IDLE;
    g_wifi_op_stat &= ~HCCAST_WIFI_STAT_SCANNING;
}

/**
 * Used to abort the current wifi connecting block operation.
 */
void wifi_ctrl_do_op_connecting_abort()
{
    if (HCCAST_WIFI_STAT_CONNECTING == (g_wifi_op_stat & HCCAST_WIFI_STAT_CONNECTING))
    {
        wifi_ctrl_p2p_lock();
        wifi_ctrl_signal();
        wifi_ctrl_p2p_unlock();
    }

    g_wifi_op_stat |= HCCAST_WIFI_STAT_IDLE;
    g_wifi_op_stat &= ~HCCAST_WIFI_STAT_CONNECTING;
}

/**
 * Used to reset the current wifi operation stat for HCCAST_WIFI_STAT_IDLE.
 */
void wifi_ctrl_do_op_reset()
{
    g_wifi_op_stat |= HCCAST_WIFI_STAT_IDLE;
}

/**
 * Set the wifi op stat for connecting .
 *
 * @param flag true or false
 *
 * @return The value of connecting stat.
 */
int wifi_ctrl_set_connecting_by_user(bool flag)
{
    if (flag)
    {
        g_wifi_op_stat |= HCCAST_WIFI_STAT_CONNECTING;
        g_wifi_op_stat &= ~HCCAST_WIFI_STAT_IDLE;
        g_wifi_op_stat &= ~HCCAST_WIFI_STAT_DISCONNECTING;
    }
    else
    {
        g_wifi_op_stat |= HCCAST_WIFI_STAT_IDLE;
        g_wifi_op_stat &= ~HCCAST_WIFI_STAT_CONNECTING;
    }

    return g_wifi_op_stat & HCCAST_WIFI_STAT_CONNECTING;
}

/**
 * Set the wifi op stat for scanning .
 *
 * @param flag true or false
 *
 * @return The value of scanning stat.
 */
int wifi_ctrl_set_scanning_by_user(bool flag)
{
    if (flag)
    {
        g_wifi_op_stat |= HCCAST_WIFI_STAT_SCANNING;
        g_wifi_op_stat &= ~HCCAST_WIFI_STAT_IDLE;
    }
    else
    {
        g_wifi_op_stat |= HCCAST_WIFI_STAT_IDLE;
        g_wifi_op_stat &= ~HCCAST_WIFI_STAT_SCANNING;
    }

    return g_wifi_op_stat & HCCAST_WIFI_STAT_SCANNING;
}

/**
 * Set the wifi op stat for disconnecting .
 *
 * @param flag true or false
 *
 * @return The value of disconnecting stat.
 */
int wifi_ctrl_set_disconnecting_by_user(bool flag)
{
    if (flag)
    {
        g_wifi_op_stat |= HCCAST_WIFI_STAT_DISCONNECTING;
        g_wifi_op_stat &= ~HCCAST_WIFI_STAT_IDLE;
    }
    else
    {
        g_wifi_op_stat |= HCCAST_WIFI_STAT_IDLE;
        g_wifi_op_stat &= ~HCCAST_WIFI_STAT_DISCONNECTING;
    }

    return g_wifi_op_stat & HCCAST_WIFI_STAT_DISCONNECTING;
}

int wifi_ctrl_is_connecting()
{
    return g_wifi_op_stat & HCCAST_WIFI_STAT_CONNECTING;
}

int wifi_ctrl_is_disconnecting()
{
    return g_wifi_op_stat & HCCAST_WIFI_STAT_DISCONNECTING;
}

int wifi_ctrl_is_scanning()
{
    return g_wifi_op_stat & HCCAST_WIFI_STAT_SCANNING;
}

int wifi_ctrl_is_busy()
{
    return g_wifi_op_stat & (HCCAST_WIFI_STAT_SCANNING | HCCAST_WIFI_STAT_CONNECTING);
}

int wifi_ctrl_wait_scan_timeout(unsigned int sec)
{
    struct timespec tv;
    int ret = HCCAST_WIFI_ERR_NO_ERROR;
    wifi_ctrl_p2p_lock();
    clock_gettime(CLOCK_MONOTONIC, &tv);
    tv.tv_sec += sec;
    ret = pthread_cond_timedwait(&g_wifi_p2p_cond, &g_wifi_p2p_mutex, &tv);
    wifi_ctrl_p2p_unlock();

    return ret;
}

int wifi_ctrl_wait_connect_timeout(unsigned int sec)
{
    struct timespec tv;
    int ret = HCCAST_WIFI_ERR_NO_ERROR;
    clock_gettime(CLOCK_MONOTONIC, &tv);
    tv.tv_sec += sec;
    ret = pthread_cond_timedwait(&g_wifi_p2p_cond, &g_wifi_p2p_mutex, &tv); 

    return ret;
}

int wifi_ctrl_init(hccast_wifi_mgr_event_callback func)
{
    CHECK_WIFI_API_CALL(init, func);
}

int wifi_ctrl_uninit(void)
{   
    CHECK_WIFI_API_CALL(uninit);
}

int wifi_ctrl_get_capability(char *type, char *res, size_t res_len)
{
    CHECK_WIFI_API_CALL(get_capability, type, res, res_len);
}

int wifi_ctrl_do_ap_connect(const hccast_wifi_ap_info_t *ap_info)
{
    CHECK_WIFI_API_CALL(connect, ap_info);
}

int wifi_ctrl_do_ap_disconnect(void)
{
    CHECK_WIFI_API_CALL(disconnect);
}

int wifi_ctrl_get_status(const char *ifname, hccast_wifi_mode_e mode, hccast_wifi_status_result_t *result)
{
    CHECK_WIFI_API_CALL(get_status, ifname, mode, result);
}

int wifi_ctrl_get_connect_status(void)
{
    CHECK_WIFI_API_CALL(get_connect_status);
}

int wifi_ctrl_get_signal_poll(hccast_wifi_signal_poll_result_t *result)
{
    CHECK_WIFI_API_CALL(get_signal_poll, result);
}

int wifi_ctrl_get_list_net(char *ifname, hccast_wifi_list_net_result_t *res)
{
    CHECK_WIFI_API_CALL(get_list_net, ifname, res);
}

int wifi_ctrl_do_scan(void)
{
    CHECK_WIFI_API_CALL(scan);
}

int wifi_ctrl_do_abort_scan(char *ifname)
{
    CHECK_WIFI_API_CALL(abort_scan, ifname);
}

int wifi_ctrl_get_scan_status(void)
{
    CHECK_WIFI_API_CALL(get_scan_status);
}

int wifi_ctrl_get_aplist(hccast_wifi_scan_result_t *scan_res)
{
    CHECK_WIFI_API_CALL(get_aplist, scan_res);
}

int wifi_ctrl_set_scan_timeout(int timeout)
{
    CHECK_WIFI_API_CALL(set_scan_timeout, timeout);
}

int wifi_ctrl_set_scan_duration(int duration)
{
    CHECK_WIFI_API_CALL(set_scan_duration, duration);
}

int wifi_ctrl_hostap_set_conf(hccast_wifi_hostap_conf_t *conf)
{
    CHECK_WIFI_API_CALL(hostap_set_conf, conf);
}

int wifi_ctrl_hostap_switch_mode(hccast_wifi_freq_mode_e mode)
{
    CHECK_WIFI_API_CALL(hostap_switch_mode, mode);
}

int wifi_ctrl_hostap_switch_mode_ex(hccast_wifi_freq_mode_e mode, int channel, int flag)
{
    CHECK_WIFI_API_CALL(hostap_switch_mode_ex, mode, channel, flag);
}

int wifi_ctrl_hostap_switch_channel(int channel)
{
    CHECK_WIFI_API_CALL(hostap_switch_channel, channel);
}

int wifi_ctrl_hostap_interface_enable(bool enable)
{
    CHECK_WIFI_API_CALL(hostap_interface_enable, enable);
}

int wifi_ctrl_hostap_get_sta_num(void)
{
    CHECK_WIFI_API_CALL(hostap_get_sta_num);
}

int wifi_ctrl_hostap_get_status(hccast_wifi_hostap_status_result_t *result)
{
    CHECK_WIFI_API_CALL(hostap_get_status, result);
}

int wifi_ctrl_p2p_send_cmd(char *cmd)
{
    CHECK_WIFI_API_CALL(p2p_send_cmd, cmd);
}

int wifi_ctrl_hostap_store_config(hccast_wifi_hostap_conf_t *conf)
{
    memcpy(&g_hostap_conf, conf, sizeof(hccast_wifi_hostap_conf_t));
    return HCCAST_WIFI_ERR_NO_ERROR;
}

int wifi_ctrl_hostap_get_config(hccast_wifi_hostap_conf_t *conf)
{
    memcpy(conf, &g_hostap_conf, sizeof(hccast_wifi_hostap_conf_t));
    return HCCAST_WIFI_ERR_NO_ERROR;
}

int wifi_ctrl_p2p_add_group(int group_id)
{
    CHECK_WIFI_API_CALL(p2p_add_group, group_id);
}

int wifi_ctrl_p2p_remove_group(void)
{
    CHECK_WIFI_API_CALL(p2p_remove_group);
}

int wifi_ctrl_p2p_get_network_psk(char id, char *psk, unsigned int len)
{
    CHECK_WIFI_API_CALL(p2p_get_network_psk, id, psk, len);
}

int wifi_ctrl_p2p_get_network_pairwise(char id, char *pairwise, unsigned int len)
{
    CHECK_WIFI_API_CALL(p2p_get_network_pairwise, id, pairwise, len);
}

#ifdef HC_RTOS

int wifi_ctrl_sta_thread_start(void)
{
    CHECK_WIFI_API_CALL(sta_start);
}

int wifi_ctrl_sta_thread_stop(void)
{
    CHECK_WIFI_API_CALL(sta_stop);
}

int wifi_ctrl_hostap_thread_start(void)
{
    CHECK_WIFI_API_CALL(hostap_start, &g_hostap_conf);
}

int wifi_ctrl_hostap_thread_stop(void)
{
    CHECK_WIFI_API_CALL(hostap_stop);
}

int wifi_ctrl_hostap_set_best_channel(int ch24G, int ch5G)
{
    CHECK_WIFI_API_CALL(hostap_set_best_channel, ch24G, ch5G, &g_hostap_conf);
}

int wifi_ctrl_p2p_thread_start(void)
{
    CHECK_WIFI_API_CALL(p2p_start);
}

int wifi_ctrl_p2p_thread_stop(void)
{
    CHECK_WIFI_API_CALL(p2p_stop);
}

int wifi_ctrl_p2p_wps_pbc(void)
{
    CHECK_WIFI_API_CALL(p2p_wps_pbc);
}

int wifi_ctrl_p2p_wps_pbc_ex(char *bssid, char *peer_mac)
{
    CHECK_WIFI_API_CALL(p2p_wps_pbc_ex, bssid, peer_mac);
}

int wifi_ctrl_p2p_wps_pin_ex(char *bssid, char *pin)
{
    CHECK_WIFI_API_CALL(p2p_wps_pin_ex, bssid, pin);
}

int wifi_ctrl_power_on(hccast_wifi_pm_e mode)
{
    CHECK_WIFI_API_CALL(power_on, mode);
}

int wifi_ctrl_power_off(hccast_wifi_pm_e mode)
{
    CHECK_WIFI_API_CALL(power_off, mode);
}

#else // HC_LINUX

int wifi_ctrl_set_country_code(char *reg)
{
    CHECK_WIFI_API_CALL(set_country_code, reg);
}

int wifi_ctrl_set_scan_deny(char *reg)
{
    CHECK_WIFI_API_CALL(set_scan_deny, reg);
}

#endif // HC_RTOS
