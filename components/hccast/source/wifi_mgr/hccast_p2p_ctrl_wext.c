#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <getopt.h>
#include <pthread.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <errno.h>
#include <ctype.h>
#include <limits.h>
#include <time.h>
#include <stdlib.h>
#include <stdbool.h>
#include <pthread.h>
#include <wpa_ctrl.h>

#ifdef HC_RTOS
#include <iwlib.h>
#include <hcuapi/wireless_priv.h>
#endif

#include "hccast_wifi_iw.h"
#include "sys/unistd.h"
#include "hccast_p2p_ctrl.h"
#include "hccast_dhcpd.h"
#include "hccast_p2p_ctrl.h"
#include "hccast_wifi_ctrl.h"
#include "hccast_wifi_mgr.h"
#include "hccast_net.h"
#include "hccast_log.h"

#define P2P_CONNECT_TIMEOUT (10 * 1000 * 1000)  // 10 second

#define P2P_CONNECT_TIMEOUT_PIN (90 * 1000 * 1000)  // 90 second
#define P2P_IDLE_ABORT_PIN      (90 * 1000 * 1000)
#define P2P_IDLE_ABORT          (5 * 1000 * 1000)

static pthread_t g_p2p_tid = 0;
static pthread_mutex_t g_p2p_mutex = PTHREAD_MUTEX_INITIALIZER;
static bool g_p2p_thread_running = false;
static bool g_p2p_enable = false;
struct in_addr g_ip_addr;
static p2p_param_st g_mira_param;
static bool g_p2p_connect = false;
static bool g_p2p_connected = false;
static bool g_p2p_wps_armed = false;    /* WPS started (pbc or pin), waiting PROVISIONING_DONE */
static bool g_show_pin_reported = false; /* one SHOW_PIN notify per pairing transaction */

static int64_t get_time_us(void)
{
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return (int64_t)now.tv_sec * 1000000LL + now.tv_nsec / 1000;
}

static p2p_network_list_st g_p2p_network_list = {0};

void p2p_ctrl_wext_get_network_list(p2p_network_list_st *out)
{
    if (out)
        memcpy(out, &g_p2p_network_list, sizeof(*out));
}

void p2p_ctrl_wext_restore_network_list(const p2p_network_list_st *in)
{
    if (!in)
        return;

    memset(&g_p2p_network_list, 0, sizeof(g_p2p_network_list));
    int count = 0;
    for (int i = 0; i < P2P_MAX_NETWORK_LIST; i++)
    {
        const p2p_network_st *restored = &in->network[i];
        if (!restored->bssid[0])
            continue;

        int slot = 0;
        for (; slot < count; slot++)
        {
            const p2p_network_st *saved = &g_p2p_network_list.network[slot];
            if (strcmp(saved->ssid, restored->ssid) == 0 &&
                strcasecmp(saved->bssid, restored->bssid) == 0)
                break;
        }

        if (slot == count)
        {
            g_p2p_network_list.network[count++] = *restored;
        }
        else if (restored->last_time > g_p2p_network_list.network[slot].last_time)
        {
            g_p2p_network_list.network[slot] = *restored;
        }
    }
}

#ifdef HC_RTOS

static int p2p_ctrl_wext_p2p_add_network(bool isAll, p2p_network_list_st *list, p2p_network_st *network)
{
    int ret = HCCAST_WIFI_ERR_NO_ERROR;
    char reply[1024] = {0};
    unsigned int len = sizeof(reply) - 1;
    char cmd[256] = {0};
    int net_id = -1, i = 0;
    unsigned char pw[32] = {0};

    if (!list && isAll)
    {
        hccast_log(LL_ERROR, "param error!\n");
        return HCCAST_WIFI_ERR_CMD_PARAMS_ERROR;
    }
    else if (!list && !network && !isAll)
    {
        hccast_log(LL_ERROR, "param error!\n");
        return HCCAST_WIFI_ERR_CMD_PARAMS_ERROR;
    }

    char ifname[32] = {0};
    wifi_ctrl_get_p2p_ifname(ifname, sizeof(ifname));

    if (isAll)
    {
        for (int i = 0; i < P2P_MAX_NETWORK_LIST; i++)
        {
            if (strlen(list->network[i].bssid) <= 0)
            {
                continue;
            }

            sprintf(cmd, "%s", "ADD_NETWORK");
            ret = wifi_ctrl_run_cmd(ifname, HCCAST_WIFI_MODE_STA, cmd, reply, &len);
            if (ret < 0 || len == 0)
            {
                hccast_log(LL_ERROR, "%s, ret = %d\n", cmd, ret);
                goto EXIT;
            }

            net_id = atoi(reply);

            memset(reply, 0, sizeof(reply));
            len = sizeof(reply) - 1;

            sprintf(cmd, "SET_NETWORK %d ssid \"%s\"", net_id, list->network[i].ssid);
            ret = wifi_ctrl_run_cmd(ifname, HCCAST_WIFI_MODE_STA, cmd, reply, &len);
            if (ret < 0 || len == 0)
            {
                hccast_log(LL_ERROR, "%s %d: %s, ret = %d\n", __func__, __LINE__, cmd, ret);
                goto EXIT;
            }

            if (!strcmp(reply, "ok"))
            {
                ret = HCCAST_WIFI_ERR_CMD_RUN_FAILED;
                hccast_log(LL_ERROR, "%s %d: %s\n", __func__, __LINE__, reply);
                goto EXIT;
            }

            memset(reply, 0, sizeof(reply));
            len = sizeof(reply) - 1;

            sprintf(cmd, "SET_NETWORK %d bssid %s", net_id, list->network[i].bssid);
            ret = wifi_ctrl_run_cmd(ifname, HCCAST_WIFI_MODE_STA, cmd, reply, &len);
            if (ret < 0 || len == 0)
            {
                hccast_log(LL_ERROR, "%s %d: %s, ret = %d\n", __func__, __LINE__, cmd, ret);
                goto EXIT;
            }

            if (!strcmp(reply, "ok"))
            {
                ret = HCCAST_WIFI_ERR_CMD_RUN_FAILED;
                hccast_log(LL_ERROR, "%s %d: %s\n", __func__, __LINE__, reply);
                goto EXIT;
            }

            memset(reply, 0, sizeof(reply));
            len = sizeof(reply) - 1;

            char psk[96] = {0};
            memcpy(psk, list->network[i].psk, sizeof(list->network[i].psk));
            sprintf(cmd, "SET_NETWORK %d psk %s", net_id, psk);
            ret = wifi_ctrl_run_cmd(ifname, HCCAST_WIFI_MODE_STA, cmd, reply, &len);
            if (ret < 0 || len == 0)
            {
                hccast_log(LL_ERROR, "%s %d: %s, ret = %d\n", __func__, __LINE__, cmd, ret);
                goto EXIT;
            }

            if (!strcmp(reply, "ok"))
            {
                ret = HCCAST_WIFI_ERR_CMD_RUN_FAILED;
                hccast_log(LL_ERROR, "%s %d: %s\n", __func__, __LINE__, reply);
                goto EXIT;
            }

            memset(reply, 0, sizeof(reply));
            len = sizeof(reply) - 1;

            sprintf(cmd, "SET_NETWORK %d pairwise %s", net_id, list->network[i].pairwise);
            ret = wifi_ctrl_run_cmd(ifname, HCCAST_WIFI_MODE_STA, cmd, reply, &len);
            if (ret < 0 || len == 0)
            {
                hccast_log(LL_ERROR, "%s %d: %s, ret = %d\n", __func__, __LINE__, cmd, ret);
                goto EXIT;
            }

            if (!strcmp(reply, "ok"))
            {
                ret = HCCAST_WIFI_ERR_CMD_RUN_FAILED;
                hccast_log(LL_ERROR, "%s %d: %s\n", __func__, __LINE__, reply);
                goto EXIT;
            }

            memset(reply, 0, sizeof(reply));
            len = sizeof(reply) - 1;

            sprintf(cmd, "SET_NETWORK %d disabled %d", net_id, 2);
            ret = wifi_ctrl_run_cmd(ifname, HCCAST_WIFI_MODE_STA, cmd, reply, &len);
            if (ret < 0 || len == 0)
            {
                hccast_log(LL_ERROR, "%s %d: %s, ret = %d\n", __func__, __LINE__, cmd, ret);
                goto EXIT;
            }

            if (!strcmp(reply, "ok"))
            {
                ret = HCCAST_WIFI_ERR_CMD_RUN_FAILED;
                hccast_log(LL_ERROR, "%s %d: %s\n", __func__, __LINE__, reply);
                goto EXIT;
            }

            memset(reply, 0, sizeof(reply));
            len = sizeof(reply) - 1;

            sprintf(cmd, "SET_NETWORK %d pbss %d", net_id, 0);
            ret = wifi_ctrl_run_cmd(ifname, HCCAST_WIFI_MODE_STA, cmd, reply, &len);
            if (ret < 0 || len == 0)
            {
                hccast_log(LL_ERROR, "%s %d: %s, ret = %d\n", __func__, __LINE__, cmd, ret);
                goto EXIT;
            }

            if (!strcmp(reply, "ok"))
            {
                ret = HCCAST_WIFI_ERR_CMD_RUN_FAILED;
                hccast_log(LL_ERROR, "%s %d: %s\n", __func__, __LINE__, reply);
                goto EXIT;
            }

            memset(reply, 0, sizeof(reply));
            len = sizeof(reply) - 1;

            sprintf(cmd, "SET_NETWORK %d key_mgmt WPA-PSK", net_id);
            ret = wifi_ctrl_run_cmd(ifname, HCCAST_WIFI_MODE_STA, cmd, reply, &len);
            if (ret < 0 || len == 0)
            {
                hccast_log(LL_ERROR, "%s, ret = %d\n", cmd, ret);
                goto EXIT;
            }

            memset(reply, 0, sizeof(reply));
            len = sizeof(reply) - 1;

            sprintf(cmd, "SET_NETWORK %d auth_alg OPEN", net_id);
            ret = wifi_ctrl_run_cmd(ifname, HCCAST_WIFI_MODE_STA, cmd, reply, &len);
            if (ret < 0 || len == 0)
            {
                hccast_log(LL_ERROR, "%s, ret = %d\n", cmd, ret);
                goto EXIT;
            }

            char *argv[5];
            int argc;

            argc = 0;
            argv[argc++] = "iwpriv";
            argv[argc++] = "p2p0";

            argc = 2;
            argv[argc++] = "p2p_set";

            char profile_bssid[128] = {0};
            sprintf(profile_bssid, "profilefound=%d%s%s%ld%s", 1, list->network[i].bssid, list->network[i].mac, strlen(list->network[i].ssid), list->network[i].ssid);
            argv[argc++] = profile_bssid;
            iwpriv_cmd(argc, argv, NULL);
        }
    }
    else
    {
        if (strlen(network->bssid) <= 0)
        {
            ret = HCCAST_WIFI_ERR_CMD_PARAMS_ERROR;
            goto EXIT;
        }

        sprintf(cmd, "%s", "ADD_NETWORK");
        ret = wifi_ctrl_run_cmd(ifname, HCCAST_WIFI_MODE_STA, cmd, reply, &len);
        if (ret < 0 || len == 0)
        {
            hccast_log(LL_ERROR, "%s, ret = %d\n", cmd, ret);
            goto EXIT;
        }

        net_id = atoi(reply);

        memset(reply, 0, sizeof(reply));
        len = sizeof(reply) - 1;
        sprintf(cmd, "SET_NETWORK %d ssid \"%s\"", net_id, network->ssid);
        ret = wifi_ctrl_run_cmd(ifname, HCCAST_WIFI_MODE_STA, cmd, reply, &len);
        if (ret < 0 || len == 0)
        {
            hccast_log(LL_ERROR, "%s %d: %s, ret = %d\n", __func__, __LINE__, cmd, ret);
            goto EXIT;
        }

        if (!strcmp(reply, "ok"))
        {
            ret = HCCAST_WIFI_ERR_CMD_RUN_FAILED;
            hccast_log(LL_ERROR, "%s %d: %s\n", __func__, __LINE__, reply);
            goto EXIT;
        }

        memset(reply, 0, sizeof(reply));
        len = sizeof(reply) - 1;

        char psk[96] = {0};
        memcpy(psk, list->network[i].psk, sizeof(network->psk));

        sprintf(cmd, "SET_NETWORK %d psk %s", net_id, psk);
        ret = wifi_ctrl_run_cmd(ifname, HCCAST_WIFI_MODE_STA, cmd, reply, &len);
        if (ret < 0 || len == 0)
        {
            hccast_log(LL_ERROR, "%s %d: %s, ret = %d\n", __func__, __LINE__, cmd, ret);
            goto EXIT;
        }

        if (!strcmp(reply, "ok"))
        {
            ret = HCCAST_WIFI_ERR_CMD_RUN_FAILED;
            hccast_log(LL_ERROR, "%s %d: %s\n", __func__, __LINE__, reply);
            goto EXIT;
        }

        memset(reply, 0, sizeof(reply));
        len = sizeof(reply) - 1;
        sprintf(cmd, "SET_NETWORK %d pairwise %s", net_id, network->pairwise);
        ret = wifi_ctrl_run_cmd(ifname, HCCAST_WIFI_MODE_STA, cmd, reply, &len);
        if (ret < 0 || len == 0)
        {
            hccast_log(LL_ERROR, "%s %d: %s, ret = %d\n", __func__, __LINE__, cmd, ret);
            goto EXIT;
        }

        if (!strcmp(reply, "ok"))
        {
            ret = HCCAST_WIFI_ERR_CMD_RUN_FAILED;
            hccast_log(LL_ERROR, "%s %d: %s\n", __func__, __LINE__, reply);
            goto EXIT;
        }

        memset(reply, 0, sizeof(reply));
        len = sizeof(reply) - 1;
        sprintf(cmd, "SET_NETWORK %d disabled %d", net_id, 2);
        ret = wifi_ctrl_run_cmd(ifname, HCCAST_WIFI_MODE_STA, cmd, reply, &len);
        if (ret < 0 || len == 0)
        {
            hccast_log(LL_ERROR, "%s %d: %s, ret = %d\n", __func__, __LINE__, cmd, ret);
            goto EXIT;
        }

        if (!strcmp(reply, "ok"))
        {
            ret = HCCAST_WIFI_ERR_CMD_RUN_FAILED;
            hccast_log(LL_ERROR, "%s %d: %s\n", __func__, __LINE__, reply);
            goto EXIT;
        }

        memset(reply, 0, sizeof(reply));
        len = sizeof(reply) - 1;
        sprintf(cmd, "SET_NETWORK %d pbss %d", net_id, 0);
        ret = wifi_ctrl_run_cmd(ifname, HCCAST_WIFI_MODE_STA, cmd, reply, &len);
        if (ret < 0 || len == 0)
        {
            hccast_log(LL_ERROR, "%s %d: %s, ret = %d\n", __func__, __LINE__, cmd, ret);
            goto EXIT;
        }

        if (!strcmp(reply, "ok"))
        {
            ret = HCCAST_WIFI_ERR_CMD_RUN_FAILED;
            hccast_log(LL_ERROR, "%s %d: %s\n", __func__, __LINE__, reply);
            goto EXIT;
        }

        memset(reply, 0, sizeof(reply));
        len = sizeof(reply) - 1;
        sprintf(cmd, "SET_NETWORK %d key_mgmt WPA-PSK", net_id);
        ret = wifi_ctrl_run_cmd(ifname, HCCAST_WIFI_MODE_STA, cmd, reply, &len);
        if (ret < 0 || len == 0)
        {
            hccast_log(LL_ERROR, "%s, ret = %d\n", cmd, ret);
            goto EXIT;
        }

        memset(reply, 0, sizeof(reply));
        len = sizeof(reply) - 1;
        sprintf(cmd, "SET_NETWORK %d auth_alg OPEN", net_id);
        ret = wifi_ctrl_run_cmd(ifname, HCCAST_WIFI_MODE_STA, cmd, reply, &len);
        if (ret < 0 || len == 0)
        {
            hccast_log(LL_ERROR, "%s, ret = %d\n", cmd, ret);
            goto EXIT;
        }

        char cmd[128] = {0};
        char *argv[5];
        int argc;
        char *resp = calloc(BUFFER_LEN, sizeof(char));

        argc = 0;
        argv[argc++] = "iwpriv";
        argv[argc++] = "p2p0";

        argc = 2;
        argv[argc++] = "p2p_set";

        char profile_bssid[256] = {0};
        sprintf(profile_bssid, "profilefound=%d%s%s%ld%s", 1, network->bssid, network->mac, strlen(network->ssid), network->ssid);

        argv[argc++] = profile_bssid;
        iwpriv_cmd(argc, argv, resp);
        free(resp);
    }

EXIT:
    return ret;
}

#define IW_SCAN_HACK        0x8000

/*
 * Scan state and meta-information, used to decode events...
 */
typedef struct iwscan_state
{
    /* State */
    int   ap_num;     /* Access Point number 1->N */
    int   val_index;  /* Value in table 0->(N-1) */
} iwscan_state;

/*------------------------------------------------------------------*/

/*
 * Perform a scanning on one device
 */
static int iwlist_scan_cmd(int     skfd,
                           char   *ifname,
                           char   *args[],     /* Command line args */
                           int     count)      /* Args count */
{
    struct iwreq        wrq;
    struct iw_scan_req  scanopt;        /* Options for 'set' */
    int                 scanflags = 0;      /* Flags for scan */
    unsigned char      *buffer = NULL;      /* Results */
    int                 buflen = IW_SCAN_MAX_DATA; /* Min for compat WE<17 */
    struct iw_range     range;
    int                 has_range;
    struct timeval      tv;             /* Select timeout */
    int                 timeout = 15000000;     /* 15s */

    /* Avoid "Unused parameter" warning */
    args = args;
    count = count;

    /* Avoid "Unused parameter" warning */
    args = args;
    count = count;

    /* Get range stuff */
    has_range = (iw_get_range_info(skfd, ifname, &range) >= 0);

    /* Check if the interface could support scanning. */
    if ((!has_range) || (range.we_version_compiled < 14))
    {
        hccast_log(LL_ERROR, "%-8.16s  Interface doesn't support scanning.\n\n", ifname);
        return (-1);
    }

    /* Init timeout value -> 250ms between set and first get */
    tv.tv_sec = 0;
    tv.tv_usec = 250000;

    /* Clean up set args */
    memset(&scanopt, 0, sizeof(scanopt));

    /* Parse command line arguments and extract options.
     * Note : when we have enough options, we should use the parser
     * from iwconfig... */
    while (count > 0)
    {
        /* One arg is consumed (the option name) */
        count--;

        /*
         * Check for Active Scan (scan with specific essid)
         */
        if (!strncmp(args[0], "essid", 5))
        {
            if (count < 1)
            {
                hccast_log(LL_ERROR, "Too few arguments for scanning option [%s]\n", args[0]);
                return (-1);
            }
            args++;
            count--;

            /* Store the ESSID in the scan options */
            scanopt.essid_len = strlen(args[0]);
            memcpy(scanopt.essid, args[0], scanopt.essid_len);
            /* Initialise BSSID as needed */
            if (scanopt.bssid.sa_family == 0)
            {
                scanopt.bssid.sa_family = ARPHRD_ETHER;
                memset(scanopt.bssid.sa_data, 0xff, ETH_ALEN);
            }
            /* Scan only this ESSID */
            scanflags |= IW_SCAN_THIS_ESSID;
        }
        else
            /* Check for last scan result (do not trigger scan) */
            if (!strncmp(args[0], "last", 4))
            {
                /* Hack */
                scanflags |= IW_SCAN_HACK;
            }
            else
            {
                hccast_log(LL_ERROR, "Invalid scanning option [%s]\n", args[0]);
                return (-1);
            }

        /* Next arg */
        args++;
    }

    /* Check if we have scan options */
    if (scanflags)
    {
        wrq.u.data.pointer = (caddr_t) &scanopt;
        wrq.u.data.length = sizeof(scanopt);
        wrq.u.data.flags = scanflags;
    }
    else
    {
        wrq.u.data.pointer = NULL;
        wrq.u.data.flags = 0;
        wrq.u.data.length = 0;
    }

    /* If only 'last' was specified on command line, don't trigger a scan */
    if (scanflags == IW_SCAN_HACK)
    {
        /* Skip waiting */
        tv.tv_usec = 0;
    }
    else
    {
        /* Initiate Scanning */
        if (iw_set_ext(skfd, ifname, SIOCSIWSCAN, &wrq) < 0)
        {
            if ((errno != EPERM) || (scanflags != 0))
            {
                hccast_log(LL_ERROR, "%-8.16s  Interface doesn't support scanning : %s\n\n", ifname, strerror(errno));
                return (-1);
            }
            /* If we don't have the permission to initiate the scan, we may
             * still have permission to read left-over results.
             * But, don't wait !!! */

            tv.tv_usec = 0;
        }
    }

    timeout -= tv.tv_usec;

    while (1)
    {
        fd_set    rfds;       /* File descriptors for select */
        int       last_fd;    /* Last fd */
        int       ret;

        /* Guess what ? We must re-generate rfds each time */
        FD_ZERO(&rfds);
        last_fd = -1;

        /* In here, add the rtnetlink fd in the list */

        /* Wait until something happens */
        ret = select(last_fd + 1, &rfds, NULL, NULL, &tv);

        /* Check if there was an error */
        if (ret < 0)
        {
            if (errno == EAGAIN || errno == EINTR)
            {
                continue;
            }

            hccast_log(LL_ERROR, "Unhandled signal - exiting...\n");
            return (-1);
        }

        /* Check if there was a timeout */
        if (ret == 0)
        {
            unsigned char    *newbuf;
realloc:
            /* (Re)allocate the buffer - realloc(NULL, len) == malloc(len) */
            newbuf = realloc(buffer, buflen);
            if (newbuf == NULL)
            {
                if (buffer)
                {
                    free(buffer);
                }
                hccast_log(LL_ERROR, "%s: Allocation failed\n", __FUNCTION__);
                return (-1);
            }
            buffer = newbuf;

            /* Try to read the results */
            wrq.u.data.pointer = buffer;
            wrq.u.data.flags = 0;
            wrq.u.data.length = buflen;
            if (iw_get_ext(skfd, ifname, SIOCGIWSCAN, &wrq) < 0)
            {
                /* Check if buffer was too small (WE-17 only) */
                if ((errno == E2BIG) && (range.we_version_compiled > 16) && (buflen < 0xFFFF))
                {
                    /* Some driver may return very large scan results, either
                     * because there are many cells, or because they have many
                     * large elements in cells (like IWEVCUSTOM). Most will
                     * only need the regular sized buffer. We now use a dynamic
                     * allocation of the buffer to satisfy everybody. Of course,
                     * as we don't know in advance the size of the array, we try
                     * various increasing sizes. Jean II */

                    /* Check if the driver gave us any hints. */
                    if (wrq.u.data.length > buflen)
                    {
                        buflen = wrq.u.data.length;
                    }
                    else
                    {
                        buflen *= 2;
                    }

                    /* wrq.u.data.length is 16 bits so max size is 65535 */
                    if (buflen > 0xFFFF)
                    {
                        buflen = 0xFFFF;
                    }

                    /* Try again */
                    goto realloc;
                }

                /* Check if results not available yet */
                if (errno == EAGAIN)
                {
                    /* Restart timer for only 100ms*/
                    tv.tv_sec = 0;
                    tv.tv_usec = 100000;
                    timeout -= tv.tv_usec;
                    if (timeout > 0)
                    {
                        continue;   /* Try again later */
                    }
                }

                /* Bad error */
                free(buffer);
                hccast_log(LL_ERROR, "%-8.16s  Failed to read scan data : %s\n\n", ifname, strerror(errno));
                return (-2);
            }
            else
            {
                /* We have the results, go to process them */
                break;
            }
        }

        /* In here, check if event and event type
         * if scan event, read results. All errors bad & no reset timeout */
    }

    if (wrq.u.data.length)
    {
        hccast_log(LL_NOTICE, "%-8.16s  Scan completed :\n", ifname);
        struct iw_event       iwe;
        struct stream_descr   stream;
        struct iwscan_state   state = { .ap_num = 1, .val_index = 0 };
        int           ret;

        iw_init_event_stream(&stream, (char *) buffer, wrq.u.data.length);
        do
        {
            /* Extract an event and print it */
            ret = iw_extract_event_stream(&stream, &iwe,
                                          range.we_version_compiled);
            if (ret > 0)
            {
                /* Now, let's decode the event */
                switch (iwe.cmd)
                {
                    case SIOCGIWAP:
                        //printf("          Cell %02d \n", state.ap_num);
                        state.ap_num++;
                        break;
                }
                //print_scanning_token(&stream, &iwe, &state, &range, has_range);
            }
        }
        while (ret > 0);
        hccast_log(LL_NOTICE, "scan ap num: %d\n", state.ap_num);
    }
    else
    {
        hccast_log(LL_ERROR, "%-8.16s  No scan results\n\n", ifname);
    }

    free(buffer);
    return (0);
}

/*------------------------------------------------------------------*/
/*
 * Map command line arguments to the proper procedure...
 */
typedef struct iwlist_entry
{
    const char       *cmd;        /* Command line shorthand */
    iw_enum_handler   fn;         /* Subroutine */
    int               max_count;
    const char       *argsname;   /* Args as human readable string */
} iwlist_cmd_st;

static const struct iwlist_entry iwlist_cmds[] =
{
    { "scanning",     iwlist_scan_cmd,    -1, "[essid NNN] [last]" },
    { NULL, NULL, 0, 0 },
};

/*------------------------------------------------------------------*/
/*
 * Find the most appropriate command matching the command line
 */
static inline const iwlist_cmd_st *find_command(const char *cmd)
{
    const iwlist_cmd_st *found = NULL;
    int  ambig = 0;
    unsigned int len = strlen(cmd);
    int i = 0;

    /* Go through all commands */
    for (i = 0; iwlist_cmds[i].cmd != NULL; ++i)
    {
        /* No match -> next one */
        if (strncasecmp(iwlist_cmds[i].cmd, cmd, len) != 0)
            continue;

        /* Exact match -> perfect */
        if (len == strlen(iwlist_cmds[i].cmd))
            return &iwlist_cmds[i];

        /* Partial match */
        if (found == NULL)
            /* First time */
            found = &iwlist_cmds[i];
        else
            /* Another time */
            if (iwlist_cmds[i].fn != found->fn)
                ambig = 1;
    }

    if (found == NULL)
    {
        fprintf(stderr, "iwlist: unknown command `%s' (check 'iwlist --help').\n", cmd);
        return NULL;
    }

    if (ambig)
    {
        fprintf(stderr, "iwlist: command `%s' is ambiguous (check 'iwlist --help').\n", cmd);
        return NULL;
    }

    return found;
}

static int iwlist_cmd(int argc, char **argv)
{
    int skfd    = -1;         /* generic raw socket desc. */
    char *dev   = NULL;            /* device name          */
    char *cmd   = NULL;            /* command          */
    char **args = NULL;          /* Command arguments */
    int count   = 0;            /* Number of arguments */
    int goterr  = 0;
    const iwlist_cmd_st *iwcmd = NULL;

    if (argc < 2)
    {
        return -1;
    }

    if (argc == 2)
    {
        cmd = argv[1];
        dev = NULL;
        args = NULL;
        count = 0;
    }
    else
    {
        cmd = argv[2];
        dev = argv[1];
        args = argv + 3;
        count = argc - 3;
    }

    /* find a command */
    iwcmd = find_command(cmd);
    if (iwcmd == NULL)
    {
        return 1;
    }

    /* Check arg numbers */
    if ((iwcmd->max_count >= 0) && (count > iwcmd->max_count))
    {
        return 1;
    }

    /* Create a channel to the NET kernel. */
    if ((skfd = iw_sockets_open()) < 0)
    {
        perror("socket");
        return -1;
    }

    /* do the actual work */
    if (dev)
    {
        goterr = (*iwcmd->fn)(skfd, dev, args, count);
    }
    else
    {
        iw_enum_devices(skfd, iwcmd->fn, args, count);
    }

    /* Close the socket. */
    iw_sockets_close(skfd);

    return goterr;
}

int p2p_ctrl_wext_iwlist_scan_cmd(char *inf)
{
    char *argv[10];
    int argc = 0;
    int ret = -1;

    argc = 0;
    argv[argc++] = "iwlist";

    if (inf && !strncasecmp(inf, "wlan0", 5))
    {
        argv[argc++] = "wlan0";
    }
    else if (inf && !strncasecmp(inf, "p2p0", 5))
    {
        argv[argc++] = "p2p0";
    }
    else
    {
        argv[argc++] = "p2p0";
    }

    argv[argc++] = "scanning";
    ret = iwlist_cmd(argc, argv);

    return ret;
}

int p2p_ctrl_wext_device_power_off(void)
{
    char *argv[10];
    int argc;
    int ret = HCCAST_WIFI_ERR_NO_ERROR;

    argc = 0;
    argv[argc++] = "iwpriv";
    argv[argc++] = "wlan0";
    argv[argc++] = "pm_set";
    argv[argc++] = "wifi_off";

    ret = iwpriv_cmd(argc, argv, NULL);

    if (-2 == ret)
    {
        hccast_log(LL_ERROR, "%s %d: ret %d\n", __func__, __LINE__, ret);
        ret = HCCAST_WIFI_ERR_CMD_IWPRIV_NO_DEVICE;
    }
    else if (ret)
    {
        hccast_log(LL_ERROR, "%s %d: ret %d\n", __func__, __LINE__, ret);
        ret = HCCAST_WIFI_ERR_CMD_RUN_FAILED;
    }

    return ret;
}

int p2p_ctrl_wext_device_power_on(void)
{
    char *argv[10];
    int argc;
    int ret = HCCAST_WIFI_ERR_NO_ERROR;

    argc = 0;
    argv[argc++] = "iwpriv";
    argv[argc++] = "wlan0";
    argv[argc++] = "pm_set";
    argv[argc++] = "wifi_on";

    ret = iwpriv_cmd(argc, argv, NULL);

    if (-2 == ret)
    {
        hccast_log(LL_ERROR, "%s %d: ret %d\n", __func__, __LINE__, ret);
        ret = HCCAST_WIFI_ERR_CMD_IWPRIV_NO_DEVICE;
    }
    else if (ret)
    {
        hccast_log(LL_ERROR, "%s %d: ret %d\n", __func__, __LINE__, ret);
        ret = HCCAST_WIFI_ERR_CMD_RUN_FAILED;
    }

    return ret;
}

#else

static int p2p_ctrl_wext_p2p_add_network(bool isAll, p2p_network_list_st *list, p2p_network_st *network)
{
    return -1;
}

#endif

static void udhcpd_cb(unsigned int yiaddr)
{
    g_ip_addr.s_addr = yiaddr;
    hccast_log(LL_INFO, "offer peer ip: %s\n", inet_ntoa(g_ip_addr));

    g_mira_param.state_update_func(HCCAST_P2P_STATE_CONNECTING);

    char ifname[32] = {0};
    wifi_ctrl_get_p2p_ifname(ifname, sizeof(ifname));

    usleep(150 * 1000);
    hccast_net_ifconfig(ifname, HCCAST_P2P_IP, HCCAST_P2P_MASK, NULL);
    g_mira_param.state_update_func(HCCAST_P2P_STATE_GOT_IP);
}

static void udhcpc_cb(unsigned int data)
{
    hccast_udhcp_result_t *in = (hccast_udhcp_result_t *)data;
    if (in && in->stat)
    {
        inet_aton(in->gw, &g_ip_addr);
        hccast_log(LL_NOTICE, "P2P DHCP lease mono_ms=%lld\n", (long long)(get_time_us() / 1000));
        hccast_log(LL_INFO, "got local ip: %s\n", in->ip);
        hccast_log(LL_INFO, "got local gw: %s\n", in->gw);
        hccast_log(LL_INFO, "got peer  ip: %s\n", inet_ntoa(g_ip_addr));
        hccast_net_ifconfig(in->ifname, in->ip, in->mask, NULL);

        usleep(150 * 1000);
        g_p2p_connected = true;
        g_mira_param.state_update_func(HCCAST_P2P_STATE_GOT_IP);
    }
    else if (in && !in->stat)
    {
        g_p2p_connected = false;
        g_mira_param.state_update_func(HCCAST_P2P_STATE_CONNECT_FAILED);
    }
}

static udhcp_conf_t g_p2p_udhcpd_conf =
{
    .func   = udhcpd_cb,
    .ifname = UDHCP_IF_P2P0,
    .pid    = 0,
    .run    = 0
};

static udhcp_conf_t g_p2p_udhcpc_conf =
{
    .func   = udhcpc_cb,
    .ifname = UDHCP_IF_P2P0,
    .pid    = 0,
    .run    = 0,
    .option = UDHCPC_QUIT_AFTER_LEASE | UDHCPC_ABORT_IF_NO_LEASE,
};

static int p2p_ctrl_wext_udhcpc_start()
{
    hccast_log(LL_NOTICE, "P2P DHCP start mono_ms=%lld\n", (long long)(get_time_us() / 1000));
    udhcpc_start(&g_p2p_udhcpc_conf);
    return HCCAST_WIFI_ERR_NO_ERROR;
}

static int p2p_ctrl_wext_udhcpc_stop()
{
    udhcpc_stop(&g_p2p_udhcpc_conf);
    return HCCAST_WIFI_ERR_NO_ERROR;
}

int p2p_ctrl_get_peer_ifa(char *ssid, size_t ssid_len, char *bssid, size_t bssid_len, char *mac, size_t mac_len)
{
    char *argv[5];
    int argc;
    char *resp = calloc(BUFFER_LEN, sizeof(char));
    char val[128] = {0};

    if (!resp)
        return HCCAST_WIFI_ERR_MEM;

    argc = 0;
    argv[argc++] = "iwpriv";
    argv[argc++] = "p2p0";
    argv[argc++] = "p2p_get";
    argv[argc++] = "peer_ifa";
    iwpriv_cmd(argc, argv, resp);
    usleep(1000);

    if (result_get(resp, "\n", "SSID", val, sizeof(val)) == 0)
    {
        if (ssid && ssid_len > 0)
        {
            snprintf(ssid, ssid_len, "%s", val);
        }
    }

    memset(val, 0, sizeof(val));
    if (result_get(resp, "\n", "MAC", val, sizeof(val)) == 0)
    {
        if (bssid && bssid_len > 0)
        {
            snprintf(bssid, bssid_len, "%s", val);
        }
    }

    memset(val, 0, sizeof(val));
    if (result_get(resp, "\n", "PEER_ADDR", val, sizeof(val)) == 0)
    {
        if (mac && mac_len > 0)
        {
            snprintf(mac, mac_len, "%s", val);
        }
        p2p_ctrl_set_peer_mac(val);
        if (!p2p_ctrl_get_peer_dev_addr()[0])
            p2p_ctrl_set_peer_dev_addr(val);
    }

    memset(val, 0, sizeof(val));
    if (result_get(resp, "\n", "DEVICE_NAME", val, sizeof(val)) == 0)
    {
        p2p_ctrl_set_peer_device_name(val);
    }

    free(resp);

    return HCCAST_WIFI_ERR_NO_ERROR;
}

static int p2p_ctrl_p2p_remove_network()
{
    char *argv[5];
    int argc;

    argc = 0;
    argv[argc++] = "iwpriv";
    argv[argc++] = "p2p0";

    argc = 2;
    argv[argc++] = "p2p_set";
    argv[argc++] = "profilefound=0";
    iwpriv_cmd(argc, argv, NULL);

    wifi_ctrl_p2p_remove_group();

    return HCCAST_WIFI_ERR_NO_ERROR;
}

/*
iwpriv p2p0 p2p_set enable=0
iwpriv p2p0 p2p_set status
iwpriv p2p0 p2p_get role
iwpriv p2p0 p2p_set enable=1
iwpriv p2p0 p2p_set status
iwpriv p2p0 p2p_set intent=0
iwpriv p2p0 p2p_set op_ch=1
iwpriv p2p0 p2p_set listen_ch=1
iwpriv p2p0 p2p_set ssid=DIRECT-8188-1
iwpriv p2p0 p2p_set setDN=XXX-FFFFFF-1
iwpriv p2p0 p2p_set got_wpsinfo=3
iwpriv p2p0 p2p_set wfd_type=1
iwpriv p2p0 p2p_set wfd_enable=1
iwpriv p2p0 p2p_get role
iwpriv p2p0 p2p_set persistent=1
iwpriv p2p0 p2p_set got_wpsinfo=3
*/

/**
 * It initializes the P2P wpas attr interface
 */
void p2p_ctrl_wext_wpas_attr_init(void)
{
    char cmd[128] = {0};
    char *argv[10];
    int argc;
    wifi_ctrl_p2p_remove_group();

    p2p_ctrl_send_cmd("REMOVE_NETWORK all"); // wifi wpa_cli -x 9890 -i p2p0 remove_network all
    p2p_ctrl_send_cmd("DISCONNECT"); // wifi wpa_cli -x 9890 -i p2p0 disconnect

    argc = 0;
    argv[argc++] = "iwpriv";
    argv[argc++] = "p2p0";

    // argc = 2
    argv[argc++] = "p2p_set";
    argv[argc++] = "enable=0";
    iwpriv_cmd(argc, argv, NULL);
    usleep(1000);

    argc = 3;
    argv[argc++] = "status";
    iwpriv_cmd(argc, argv, NULL);
    usleep(1000);

    argc = 2;
    argv[argc++] = "p2p_set";
    argv[argc++] = "enable=1";
    iwpriv_cmd(argc, argv, NULL);
    usleep(1000);

    argc = 3;
    argv[argc++] = "status";
    iwpriv_cmd(argc, argv, NULL);
    usleep(1000);

    argc = 3;
    argv[argc++] = "intent=0";
    iwpriv_cmd(argc, argv, NULL);
    usleep(1000);

    argc = 3;
    sprintf(cmd, "op_ch=%d", g_mira_param.oper_channel);
    argv[argc++] = cmd;
    iwpriv_cmd(argc, argv, NULL);
    usleep(1000);

    argc = 3;
    sprintf(cmd, "listen_ch=%d", g_mira_param.listen_channel);
    argv[argc++] = cmd;
    iwpriv_cmd(argc, argv, NULL);
    usleep(1000);

    argc = 3;
    sprintf(cmd, "ssid=%s", g_mira_param.device_name);
    argv[argc++] = cmd;
    iwpriv_cmd(argc, argv, NULL);
    usleep(1000);

    argc = 3;
    sprintf(cmd, "setDN=%s", g_mira_param.device_name);
    argv[argc++] = cmd;
    iwpriv_cmd(argc, argv, NULL);
    usleep(1000);

    argc = 3;

    if (HCCAST_P2P_CONNECT_PIN_DISPLAY == p2p_ctrl_get_connect_method())
    {
        argv[argc++] = "got_wpsinfo=2";
    }
    else
    {
        argv[argc++] = "got_wpsinfo=3";
    }
    iwpriv_cmd(argc, argv, NULL);
    usleep(1000);

    argc = 3;
    if (HCCAST_P2P_CONNECT_PIN_DISPLAY == p2p_ctrl_get_connect_method())
    {
        argv[argc++] = "wps_cm=display";
    }
    else
    {
        argv[argc++] = "wps_cm=pbc";
    }
    iwpriv_cmd(argc, argv, NULL);
    usleep(1000);

    /* The RTL8733BU firmware still emits WFD IEs when the control port is
     * cleared. In plain P2P mode, set the Source role (0) so these IEs do
     * not advertise a Primary Sink (1). */
    argc = 3;
    argv[argc++] = g_mira_param.disable_wfd ? "wfd_type=0" : "wfd_type=1";
    int wfd_type_ret = iwpriv_cmd(argc, argv, NULL);
    usleep(1000);

    argc = 3;
    argv[argc++] = g_mira_param.disable_wfd ? "wfd_enable=0" : "wfd_enable=1";
    int wfd_ret = iwpriv_cmd(argc, argv, NULL);
    if (g_mira_param.disable_wfd)
    {
        if (wfd_type_ret == 0 && wfd_ret == 0)
            hccast_log(LL_NOTICE, "P2P: WFD type=0 (Source), control port disabled\n");
        else
            hccast_log(LL_ERROR, "P2P: plain WFD configuration failed (type=%d, port=%d)\n",
                       wfd_type_ret, wfd_ret);
    }
    usleep(1000);

    argc = 3;
    argv[argc++] = "persistent=1";
    iwpriv_cmd(argc, argv, NULL);
    usleep(1000);

    g_p2p_connected = false;
    g_p2p_wps_armed = false;
    g_show_pin_reported = false;
    g_mira_param.state_update_func(HCCAST_P2P_STATE_LISTEN);
}

void p2p_ctrl_wext_device_init(void)
{
    hccast_log(LL_NOTICE, "%s p2p device init\n", __func__);
    //p2p_ctrl_wext_wpas_attr_init(); ref p2p_ctrl_wext_set_enable
}

int p2p_ctrl_wext_device_is_go(void)
{
    char *argv[10];
    int argc;
    char *resp = calloc(BUFFER_LEN, sizeof(char));
    char val[32] = {0};
    int role = 0;

    argc = 0;
    argv[argc++] = "iwpriv";
    argv[argc++] = "p2p0";
    argv[argc++] = "p2p_get";
    argv[argc++] = "role";
    iwpriv_cmd(argc, argv, resp);
    usleep(1000);

    if (result_get(resp, "\n", "Role", val, sizeof(val)) == 0)
    {
        role = strtol(val, NULL, 10);
    }

    hccast_log(LL_INFO, "role: %d\n", role);

    free(resp);
    return role;
}

void p2p_ctrl_wext_device_enable(void)
{
#if 0
    char *argv[10];
    int argc;

    argc = 0;
    argv[argc++] = "iwpriv";
    argv[argc++] = "p2p0";
    argv[argc++] = "p2p_set";
    argv[argc++] = "enable=1";

    iwpriv_cmd(argc, argv, NULL);
    usleep(1000);
#else
    p2p_ctrl_wext_wpas_attr_init();
#endif
}

// iwpriv p2p0 p2p_set enable=0
void p2p_ctrl_wext_device_disable(void)
{
    char *argv[10];
    int argc;

    p2p_ctrl_send_cmd("DISCONNECT"); // wifi wpa_cli -x 9890 -i p2p0 disconnect
    usleep(1000);

    argc = 0;
    argv[argc++] = "iwpriv";
    argv[argc++] = "p2p0";
    argv[argc++] = "p2p_set";
    argv[argc++] = "enable=0";
    iwpriv_cmd(argc, argv, NULL);
    usleep(1000);
}

/**
 * It sends a command to the driver to abort the p2p scan
 * note: unofficial cmd
 */
void p2p_ctrl_wext_device_abort_scan(void)
{
    char *argv[10];
    int argc;

    argc = 0;
    argv[argc++] = "iwpriv";
    argv[argc++] = "p2p0";
    argv[argc++] = "scan_abort";
    iwpriv_cmd(argc, argv, NULL);
    usleep(1000);

    argc = 1;
    argv[argc++] = "wlan0";
    argv[argc++] = "scan_abort";
    iwpriv_cmd(argc, argv, NULL);
    usleep(200 * 1000);
}

static int p2p_ctrl_get_status(void)
{
    char *argv[10];
    int argc;
    char *resp = calloc(BUFFER_LEN, sizeof(char));
    char val[32] = {0};
    int stat = 0;

    argc = 0;
    argv[argc++] = "iwpriv";
    argv[argc++] = "p2p0";
    argv[argc++] = "p2p_get";
    argv[argc++] = "status";
    iwpriv_cmd(argc, argv, resp);
    usleep(1000);

    if (result_get(resp, "\n", "Status", val, sizeof(val)) == 0)
    {
        stat = strtol(val, NULL, 10);
    }

    free(resp);
    return stat;
}

bool p2p_ctrl_wext_get_enable(void)
{
    hccast_log(LL_SPEW, "%s: g_p2p_enable: %d\n", __func__, g_p2p_enable);
    return g_p2p_enable;
}

bool p2p_ctrl_wext_set_enable(bool enable)
{
    g_p2p_enable = enable;
    hccast_log(LL_NOTICE, "%s: p2p %s!\n", __FUNCTION__, g_p2p_enable ? "enable" : "disable");
    if (enable)
    {
        p2p_ctrl_wext_device_enable();
        p2p_ctrl_wext_p2p_add_network(true, &g_p2p_network_list, NULL);
    }
    else
    {
        p2p_ctrl_p2p_remove_network();
        p2p_ctrl_wext_device_disable();
    }

    return g_p2p_enable;
}

unsigned int p2p_ctrl_wext_get_device_ip(void)
{
    if (g_ip_addr.s_addr)
    {
        return g_ip_addr.s_addr;
    }

    return HCCAST_WIFI_ERR_NO_ERROR;
}

int p2p_ctrl_wext_get_connect_stat(void)
{
    return g_p2p_connect;
}

int p2p_ctrl_wext_set_connect_stat(bool stat)
{
    g_p2p_connect = !!stat;
    return HCCAST_WIFI_ERR_NO_ERROR;
}

int p2p_ctrl_wext_set_channel_fuse(unsigned int bitmap)
{
    char cmd[128] = {0};
    char *argv[10];
    int argc;

    argc = 0;
    argv[argc++] = "iwpriv";
    argv[argc++] = "p2p0";

    // argc = 2
    argv[argc++] = "p2p_set";
    sprintf(cmd, "invaild_op_ch_list=%d", bitmap);
    argv[argc++] = cmd;
    iwpriv_cmd(argc, argv, NULL);
    usleep(1000);

    return 0;
}

int p2p_ctrl_wext_add_bonjour_service(char *data)
{
#ifdef HC_RTOS
    int ret = 0;
	struct ifreq ifr;
	int skfd;
	char p2p_ifname[32] = {0};

	wifi_ctrl_get_p2p_ifname(p2p_ifname, sizeof(p2p_ifname));

	skfd = socket(AF_INET, SOCK_DGRAM, 0);
	if (skfd < 0)
	{
		hccast_log(LL_ERROR, "socket error.\n");
		return -1;
	}

	strncpy(ifr.ifr_name, p2p_ifname, IFNAMSIZ);
	ifr.ifr_ifru.ifru_data = data;
	if (ioctl(skfd, IW_PRIV_ADD_BONJOUR_SERVICE, &ifr) < 0)
	{
		hccast_log(LL_ERROR, "Add bonjour service fail.\n");
		close(skfd);
		return -1;
	}

	close(skfd);
#endif
	return 0;
}

int p2p_ctrl_wext_del_bonjour_service(char *data)
{
#ifdef HC_RTOS
    int ret = 0;
	struct ifreq ifr;
	int skfd;
	char p2p_ifname[32] = {0};

	wifi_ctrl_get_p2p_ifname(p2p_ifname, sizeof(p2p_ifname));

	skfd = socket(AF_INET, SOCK_DGRAM, 0);
	if (skfd < 0)
	{
		hccast_log(LL_ERROR, "socket error.\n");
		return -1;
	}

	strncpy(ifr.ifr_name, p2p_ifname, IFNAMSIZ);
	ifr.ifr_ifru.ifru_data = data;
	if (ioctl(skfd, IW_PRIV_DEL_BONJOUR_SERVICE, &ifr) < 0)
	{
		hccast_log(LL_ERROR, "Del bonjour service fail.\n");
		close(skfd);
		return -1;
	}

	close(skfd);
#endif
	return 0;
}

static bool p2p_ctrl_wext_valid_bssid(const char *bssid)
{
    if (strlen(bssid) != 17 || !strcmp(bssid, "00:00:00:00:00:00"))
        return false;
    for (int i = 0; i < 17; i++)
    {
        if (i % 3 == 2 ? bssid[i] != ':' : !isxdigit((unsigned char)bssid[i]))
            return false;
    }
    return true;
}

static int p2p_ctrl_wext_persistent_id(const char *ssid, const char *bssid)
{
    if (!ssid[0] || !p2p_ctrl_wext_valid_bssid(bssid))
        return -1;

    hccast_wifi_list_net_result_t *networks = calloc(1, sizeof(*networks));
    if (!networks)
        return -1;
    char ifname[32] = {0};
    wifi_ctrl_get_p2p_ifname(ifname, sizeof(ifname));
    int id = -1;
    int matches = 0;
    if (wifi_ctrl_get_list_net(ifname, networks) == HCCAST_WIFI_ERR_NO_ERROR)
    {
        for (int i = 0; i < networks->net_num && i < APLIST_NUM; i++)
        {
            const hccast_wifi_list_net_info_t *net = &networks->netinfo[i];
            if (strcmp(ssid, net->ssid) || strcasecmp(bssid, net->bssid) ||
                !strstr(net->flags, "[P2P-PERSISTENT]"))
                continue;
            char *end;
            long candidate = strtol(net->net_id, &end, 10);
            if (end == net->net_id || *end || candidate < 0 || candidate > INT_MAX)
                continue;
            id = (int)candidate;
            matches++;
        }
    }
    free(networks);
    return matches == 1 ? id : -1;
}

// rtos
static void *p2p_ctrl_wext_thread(void *arg)
{
    // wext no support p2p go mode.
    //udhcpd_start(&g_p2p_udhcpd_conf);
    (void) arg;
    memset(&g_ip_addr, 0, sizeof(g_ip_addr));

    int p2p_state_curr      = 0;
    int p2p_state_last      = 0;
    bool is_p2p_connecting  = false;
    int64_t p2p_connect_time = 0;
    int64_t listen_idle_since = 0;

    while (g_p2p_thread_running)
    {
        if (g_p2p_enable)
        {
            p2p_state_curr = p2p_ctrl_get_status();
            if (p2p_state_last != p2p_state_curr)
            {
                hccast_log(LL_SPEW, "p2p_state: %d\n", p2p_state_curr);
                if (p2p_state_curr >= P2P_STATE_RX_PROVISION_DIS_REQ ||
                    p2p_state_last >= P2P_STATE_RX_PROVISION_DIS_REQ)
                    hccast_log(LL_NOTICE, "P2P driver state %d->%d mono_ms=%lld\n",
                               p2p_state_last, p2p_state_curr, (long long)(get_time_us() / 1000));

                if (P2P_STATE_GONEGO_ING == p2p_state_curr || P2P_STATE_RECV_INVITE_REQ_DISMATCH == p2p_state_curr)   /* P2P_STATE_GONEGO_ING = 9*/
                {
                    g_mira_param.state_update_func(HCCAST_P2P_STATE_CONNECTING);
                    hccast_log(LL_INFO, "P2P_STATE_GONEGO_ING\n");
                    is_p2p_connecting = true;
                    p2p_connect_time = get_time_us();
                }
                else if (P2P_STATE_RX_PROVISION_DIS_REQ == p2p_state_curr)     /* P2P_STATE_RX_PROVISION_DIS_REQ = 8 */
                {
                    if (HCCAST_P2P_CONNECT_PIN_DISPLAY == p2p_ctrl_get_connect_method()
                        && !g_show_pin_reported)
                    {
                        char *resp = calloc(BUFFER_LEN, sizeof(char));
                        char cm[16] = {0};
                        char *argv[10];
                        int argc = 0;

                        if (resp)
                        {
                            argc = 0;
                            argv[argc++] = "iwpriv";
                            argv[argc++] = "p2p0";
                            argv[argc++] = "p2p_get";
                            argv[argc++] = "req_cm";
                            iwpriv_cmd(argc, argv, resp);
                            usleep(1000);
                            result_get(resp, "\n", "CM", cm, sizeof(cm));
                            free(resp);
                        }

                        hccast_log(LL_NOTICE, "P2P_STATE_RX_PROVISION_DIS_REQ, peer cm: %s\n",
                                   cm[0] ? cm : "?");

                        g_show_pin_reported = true;
                        g_mira_param.state_update_func(HCCAST_P2P_STATE_SHOW_PIN);
                    }
                }
                else if (!g_p2p_wps_armed && (P2P_STATE_GONEGO_OK == p2p_state_curr \
                                            || P2P_STATE_RECV_INVITE_REQ_MATCH == p2p_state_curr))     /* P2P_STATE_GONEGO_OK = 10 */
                {
                    //wait 100 ms for driver xmit frame success
                    usleep(200 * 1000);
                    g_mira_param.state_update_func(HCCAST_P2P_STATE_CONNECTING);
                    is_p2p_connecting = true;
                    p2p_connect_time = get_time_us();

                    int provision_result = HCCAST_WIFI_ERR_CMD_RUN_FAILED;
                    if (P2P_STATE_RECV_INVITE_REQ_MATCH == p2p_state_curr)
                    {
                        char ssid[WIFI_MAX_SSID_LEN] = {0};
                        char bssid[WIFI_MAX_SSID_LEN] = {0};

                        p2p_ctrl_get_peer_ifa(ssid, sizeof(ssid), bssid, sizeof(bssid), NULL, 0);
                        int found_id = p2p_ctrl_wext_persistent_id(ssid, bssid);
                        if (found_id >= 0)
                        {
                            provision_result = wifi_ctrl_p2p_add_group(found_id);
                        }
                        hccast_log(LL_NOTICE, "P2P_STATE_RECV_INVITE_REQ_MATCH id=%d rc=%d mono_ms=%lld\n",
                                   found_id, provision_result, (long long)(get_time_us() / 1000));
                    }
                    else
                    {
                        char ssid[256] = {0}, bssid[128] = {0}, mac[128] = {0};

                        p2p_ctrl_get_peer_ifa(ssid, 256, bssid, 128, mac, 128);
#ifdef HC_RTOS
                        if (HCCAST_P2P_CONNECT_PIN_DISPLAY == p2p_ctrl_get_connect_method())
                        {
                            char pinbuf[HCCAST_P2P_PIN_MAX_LEN];

                            p2p_ctrl_get_pin_buf(pinbuf, sizeof(pinbuf));
                            if (pinbuf[0])
                                provision_result = wifi_ctrl_p2p_wps_pin_ex(bssid, pinbuf);
                        }
                        else
                        {
                            provision_result = wifi_ctrl_p2p_wps_pbc_ex(bssid, mac);
                        }
#endif
                        hccast_log(LL_NOTICE, "P2P_STATE_GONEGO_OK WPS rc=%d mono_ms=%lld\n",
                                   provision_result, (long long)(get_time_us() / 1000));
                    }

                    g_p2p_wps_armed = provision_result == HCCAST_WIFI_ERR_NO_ERROR;
                    if (!g_p2p_wps_armed)
                    {
                        is_p2p_connecting = false;
                        p2p_connect_time = 0;
                        p2p_ctrl_wext_set_enable(false);
                        g_mira_param.state_update_func(HCCAST_P2P_STATE_CONNECT_FAILED);
                    }
                }
                else if (P2P_STATE_PROVISIONING_ING == p2p_state_curr)     /* P2P_STATE_PROVISIONING_ING = 13 */
                {
                    //g_mira_param.state_update_func(HCCAST_P2P_STATE_CONNECTING);
                    hccast_log(LL_INFO, "P2P_STATE_PROVISIONING_ING\n");
                }
                else if (g_p2p_wps_armed && !g_p2p_connected && (P2P_STATE_PROVISIONING_DONE == p2p_state_curr))     /* P2P_STATE_PROVISIONING_DONE = 14 */
                {
                    g_mira_param.state_update_func(HCCAST_P2P_STATE_CONNECTED);
                    g_p2p_connected = true;
                    is_p2p_connecting = false;
                    p2p_connect_time = 0;
                    bool dhcp_client = 2 == p2p_ctrl_wext_device_is_go();
                    if (dhcp_client)
                        p2p_ctrl_wext_udhcpc_stop();

                    /* The DHCP callback may read the group list as soon as it gets a lease. */
                    p2p_ctrl_p2p_store_network(&g_p2p_network_list);
                    if (dhcp_client)
                        p2p_ctrl_wext_udhcpc_start();
                    hccast_log(LL_NOTICE, "p2p connected!\n");
                }
                else if ((g_p2p_connected && P2P_STATE_PROVISIONING_DONE != p2p_state_curr) \
                    || (g_p2p_wps_armed && P2P_STATE_RECV_INVITE_CONNECT_FAIL == p2p_state_curr))
                {
                    g_p2p_wps_armed = false;
                    g_p2p_connected = false;
                    is_p2p_connecting = false;
                    p2p_connect_time = 0;
                    p2p_ctrl_wext_set_enable(false);
                    g_mira_param.state_update_func(HCCAST_P2P_STATE_CONNECT_FAILED);
                    hccast_log(LL_NOTICE, "p2p disconnect!\n");
                }

                p2p_state_last = p2p_state_curr;
            }
            else
            {
                int64_t timeout_us = (HCCAST_P2P_CONNECT_PIN_DISPLAY == p2p_ctrl_get_connect_method())
                                     ? P2P_CONNECT_TIMEOUT_PIN : P2P_CONNECT_TIMEOUT;

                if (is_p2p_connecting && (get_time_us() - p2p_connect_time > timeout_us))
                {
                    hccast_log(LL_NOTICE, "p2p connect timeout (state %d)!\n", p2p_state_curr);
                    is_p2p_connecting = false;
                    p2p_connect_time = 0;
                    g_p2p_wps_armed = false;
                    g_p2p_connected = false;
                    p2p_ctrl_wext_set_enable(false);
                    g_mira_param.state_update_func(HCCAST_P2P_STATE_CONNECT_FAILED);
                }

                if (p2p_state_curr < P2P_STATE_RX_PROVISION_DIS_REQ
                    && !g_p2p_wps_armed && !g_p2p_connected
                    && (g_show_pin_reported || is_p2p_connecting))
                {
                    if (!listen_idle_since)
                        listen_idle_since = get_time_us();
                    else if (get_time_us() - listen_idle_since >
                             (HCCAST_P2P_CONNECT_PIN_DISPLAY == p2p_ctrl_get_connect_method()
                              ? P2P_IDLE_ABORT_PIN : P2P_IDLE_ABORT))
                    {
                        hccast_log(LL_NOTICE, "pairing aborted, back to idle (state %d)\n",
                                   p2p_state_curr);
                        g_show_pin_reported = false;
                        is_p2p_connecting = false;
                        p2p_connect_time = 0;
                        listen_idle_since = 0;
                        g_mira_param.state_update_func(HCCAST_P2P_STATE_CONNECT_FAILED);
                    }
                }
                else
                {
                    listen_idle_since = 0;
                }
            }
        }

        usleep(200 * 1000);
    }

    g_p2p_thread_running = false;
    //udhcpd_stop(&g_p2p_udhcpd_conf);
    hccast_log(LL_NOTICE, "%s end!\n", __func__);

    return NULL;
}

int p2p_ctrl_wext_init(p2p_param_st *params)
{
    if (NULL == params)
    {
        hccast_log(LL_ERROR, "miracast param error!\n");
        return HCCAST_WIFI_ERR_CMD_PARAMS_ERROR;
    }

    memcpy(&g_mira_param, params, sizeof(p2p_param_st));
    p2p_ctrl_wext_wpas_attr_init();

    pthread_mutex_lock(&g_p2p_mutex);
    if (g_p2p_thread_running)
    {
        hccast_log(LL_NOTICE, "P2P already init!\n");
        pthread_mutex_unlock(&g_p2p_mutex);
        return HCCAST_WIFI_ERR_NO_ERROR;
    }

    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, 0x4000);

    g_p2p_thread_running = true;
    if (pthread_create(&g_p2p_tid, &attr, p2p_ctrl_wext_thread, NULL) != 0)
    {
        hccast_log(LL_ERROR, "create p2p thread error!\n");
        g_p2p_thread_running = false;
        pthread_attr_destroy(&attr);
        pthread_mutex_unlock(&g_p2p_mutex);
        return HCCAST_WIFI_ERR_CMD_RUN_FAILED;
    }

    pthread_attr_destroy(&attr);
    pthread_mutex_unlock(&g_p2p_mutex);
    return HCCAST_WIFI_ERR_NO_ERROR;
}

int p2p_ctrl_wext_uninit(void)
{
    pthread_mutex_lock(&g_p2p_mutex);
    if (g_p2p_tid)
    {
        g_p2p_thread_running = false;
        pthread_join(g_p2p_tid, NULL);
        g_p2p_tid = 0;
    }
    pthread_mutex_unlock(&g_p2p_mutex);

    return HCCAST_WIFI_ERR_NO_ERROR;
}
