#include <pthread.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/time.h>

#ifdef __linux__
    #include <sys/prctl.h>
    #include <hccast/miracast_api.h>
#else
    #include <miracast/miracast_api.h>
#endif

#include <hccast_dsc.h>

#include "hccast_mira_avplayer.h"
#include "hccast_mira.h"
#include "hccast_p2p_bearer.h"
#include "hccast_wifi_mgr.h"
#include "hccast_wifi_ctrl.h"
#include <hccast_scene.h>
#include <hccast_air.h>
#include <hccast_net.h>
#include <hccast_log.h>

static char g_cur_ssid[WIFI_MAX_SSID_LEN] = {0};
static int g_mira_start = 0;
static pthread_mutex_t g_mira_svr_mutex = PTHREAD_MUTEX_INITIALIZER;
static hccast_wifi_ap_info_t g_mira_cur_ap;

static bool g_mira_starting = false;
static int g_mira_restart_state = 0;
static pthread_mutex_t g_mira_p2p_session_mutex = PTHREAD_MUTEX_INITIALIZER;
static int g_mira_p2p_rtsp_sock = -1;
static hccast_p2p_session_probe_state_e g_mira_p2p_probe_state = HCCAST_P2P_SESSION_PROBE_NO_MATCH;
static unsigned int g_mira_p2p_probe_generation = 0;
static bool g_mira_select_match = 0;

typedef struct
{
    unsigned int peer_ip;
    unsigned short rtsp_port;
    unsigned int generation;
} hccast_mira_p2p_probe_args_t;

#define MIRA_P2P_SESSION_PROBE_WINDOW_MS       3000
#define MIRA_P2P_SESSION_PROBE_INTERVAL_MS     150
#define MIRA_P2P_SESSION_CONNECT_TIMEOUT_MS    250
#define MIRA_P2P_SESSION_RTSP_PORT             7236

static int hccast_mira_p2p_session_start_probe(const hccast_p2p_session_info_t *session);
static hccast_p2p_session_probe_state_e hccast_mira_p2p_session_probe_status(void);
static int hccast_mira_p2p_session_take_rtsp_sock(void);
static void hccast_mira_p2p_session_reset(void);
static int hccast_mira_p2p_session_state_cb(hccast_p2p_state_e state, void *user_data);

#ifdef HC_RTOS
    #include <linux/interrupt.h>
#endif

hccast_mira_event_callback mira_callback = NULL;

enum
{
    MIRA_WIFI_STAT_NONE,
    MIRA_WIFI_STAT_PREVIOUS,
    MIRA_WIFI_STAT_ONGOING,
    MIRA_WIFI_STAT_DISABLED,
};

static unsigned char g_mira_wifi_stat = MIRA_WIFI_STAT_NONE;
static bool g_mira_p2p_session_active = false;

static void hccast_mira_notify_session_reset(void)
{
    bool valid = false;
    unsigned int wifi_connected = 0;

    if (MIRA_WIFI_STAT_PREVIOUS == g_mira_wifi_stat)
    {
        wifi_connected = 1;
    }
    else if (MIRA_WIFI_STAT_DISABLED == g_mira_wifi_stat)
    {
        wifi_connected = 0;
    }

    if (mira_callback)
    {
        mira_callback(HCCAST_MIRA_RESET, &wifi_connected, &valid);
    }

    if ((hccast_get_current_scene() == HCCAST_SCENE_IUMIRROR) ||
        (hccast_get_current_scene() == HCCAST_SCENE_AUMIRROR))
    {
        hccast_log(LL_WARNING, "Cur scene is doing USB MIRROR\n");
    }
    else
    {
        if (hccast_get_current_scene() == HCCAST_SCENE_MIRACAST)
            hccast_scene_switch(HCCAST_SCENE_NONE);
    }

    g_mira_wifi_stat = MIRA_WIFI_STAT_NONE;
    g_mira_p2p_session_active = false;
}

int hccast_mira_get_stat(void)
{
    int state;
    
    pthread_mutex_lock(&g_mira_svr_mutex);
    state = g_mira_start;
    pthread_mutex_unlock(&g_mira_svr_mutex);
    
    return state;
}

bool hccast_mira_is_starting(void)
{
    bool stat = g_mira_starting;
    hccast_log(LL_DEBUG, "g_mira_starting: %d\n", g_mira_starting);

    return stat;
}

int hccast_mira_get_restart_state(void)
{
    return g_mira_restart_state;
}

int hccast_mira_wfd_event_cb(const wfd_status_t event, const void *data)
{
    (void)data;

    hccast_log(LL_INFO, "%s: wfd event: %d\n", __FUNCTION__, event);

    switch (event)
    {
        case WFD_SET_SSID_DONE:
            hccast_log(LL_NOTICE, "MIRA SSID DONE.\n");
            //if (hccast_wifi_mgr_p2p_get_connect_stat()) //fix p2p disconnect not reset.
            {
                hccast_mira_p2p_session_state_cb(HCCAST_P2P_STATE_LISTEN, NULL);
            }

            if (mira_callback)
            {
                mira_callback(HCCAST_MIRA_SSID_DONE, NULL, NULL);
            }
            break;

        case WFD_CONNECTED:
            break;

        case WFD_DISCONNECTED:
        {
            if (mira_callback)
            {
                mira_callback(HCCAST_MIRA_DISCONNECT, NULL, NULL);
            }
            break;
        }

        case WFD_START_PLAYER:
        {
            if (mira_callback)
            {
                mira_callback(HCCAST_MIRA_START_DISP, NULL, NULL);
            }
            break;
        }

        case WFD_STOP_PLAYER:
        {
            if (mira_callback)
            {
                mira_callback(HCCAST_MIRA_STOP_DISP, NULL, NULL);
            }

            hccast_p2p_bearer_set_enable(HCCAST_P2P_BEARER_OWNER_MIRACAST, false);
            break;
        }

        case WFD_EVENT_UIBC_ENABLE:
        {
            if (mira_callback)
            {
                mira_callback(HCCAST_MIRA_UIBC_ENABLE, NULL, NULL);
            }
            break;
        }

        case WFD_EVENT_UIBC_DISABLE:
        {
            if (mira_callback)
            {
                mira_callback(HCCAST_MIRA_UIBC_DISABLE, NULL, NULL);
            }
            break;
        }

        case WFD_EVENT_VIDEO_FORMATS_NEGOTIATED:
        {
            wfd_video_formats_info_t *wfd_info = (wfd_video_formats_info_t*)data;
            if (wfd_info)
            {
                hccast_mira_video_formats_info_t mira_info = {0};

                // Convert formats_type
                mira_info.formats_type = (hccast_mira_video_formats_type_e)wfd_info->formats_type;

                if (wfd_info->formats_type == WFD_VIDEO_FORMATS_V1)
                {
                    // Convert v1 data
                    mira_info.data.v1.native = wfd_info->data.v1.native;
                    mira_info.data.v1.supported = wfd_info->data.v1.supported;
                    mira_info.data.v1.preferred_display_mode_supported = wfd_info->data.v1.preferred_display_mode_supported;
                    mira_info.data.v1.num_profiles = wfd_info->data.v1.num_profiles;
                    mira_info.data.v1.profile = wfd_info->data.v1.profile;
                    mira_info.data.v1.level = wfd_info->data.v1.level;
                    mira_info.data.v1.cea_support = wfd_info->data.v1.cea_support;
                    mira_info.data.v1.vesa_support = wfd_info->data.v1.vesa_support;
                    mira_info.data.v1.hh_support = wfd_info->data.v1.hh_support;
                    mira_info.data.v1.s3d_support = wfd_info->data.v1.s3d_support;
                    mira_info.data.v1.max_hres = wfd_info->data.v1.max_hres;
                    mira_info.data.v1.max_vres = wfd_info->data.v1.max_vres;
                }
                else // WFD_VIDEO_FORMATS_V2
                {
                    // Convert v2 data
                    mira_info.data.v2.native = wfd_info->data.v2.native;
                    mira_info.data.v2.supported = wfd_info->data.v2.supported;
                    mira_info.data.v2.num_profiles = wfd_info->data.v2.num_profiles;
                    mira_info.data.v2.codec = wfd_info->data.v2.codec;
                    mira_info.data.v2.profile = wfd_info->data.v2.profile;
                    mira_info.data.v2.level = wfd_info->data.v2.level;
                    mira_info.data.v2.cea_support = wfd_info->data.v2.cea_support;
                    mira_info.data.v2.vesa_support = wfd_info->data.v2.vesa_support;
                    mira_info.data.v2.hh_support = wfd_info->data.v2.hh_support;
                    mira_info.data.v2.non_transcoding_support = wfd_info->data.v2.non_transcoding_support;

                    const char *codec_str = (mira_info.data.v2.codec == 0) ? "H.264" :
                                            (mira_info.data.v2.codec == 1) ? "H.265" : "Unknown";
                }

                // Notify upper layer with converted data
                if (mira_callback)
                {
                    mira_callback(HCCAST_MIRA_VIDEO_FORMATS_NEGOTIATED, &mira_info, NULL);
                }
            }
            else
            {
                printf("WFD_EVENT_VIDEO_FORMATS_NEGOTIATED: NULL data\n");
            }
            break;
        }

        default:
            break;
    }

    return 0;
}

static void hccast_mira_p2p_session_close_rtsp_sock_locked(void)
{
    if (g_mira_p2p_rtsp_sock >= 0)
    {
        close(g_mira_p2p_rtsp_sock);
        g_mira_p2p_rtsp_sock = -1;
    }
}

static int64_t hccast_mira_p2p_session_now_ms(void)
{
    struct timeval tv;
    gettimeofday(&tv, NULL);
    return (int64_t)tv.tv_sec * 1000 + tv.tv_usec / 1000;
}

static int hccast_mira_p2p_session_probe_rtsp_tcp(unsigned int peer_ip, unsigned short rtsp_port, int timeout_ms)
{
    int sockfd;
    int flags;
    int ret;
    int err = 0;
    int disable_nagle = 1;
    socklen_t err_len = sizeof(err);
    struct sockaddr_in addr;
    fd_set wfds;
    struct timeval tv;

    if (!peer_ip || !rtsp_port)
    {
        return -1;
    }

    sockfd = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (sockfd < 0)
    {
        return -1;
    }

    flags = fcntl(sockfd, F_GETFL, 0);
    if (flags < 0 || fcntl(sockfd, F_SETFL, flags | O_NONBLOCK) < 0)
    {
        close(sockfd);
        return -1;
    }

    setsockopt(sockfd, IPPROTO_TCP, TCP_NODELAY, &disable_nagle, sizeof(disable_nagle));

    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = peer_ip;
    addr.sin_port = htons(rtsp_port);

    ret = connect(sockfd, (struct sockaddr *)&addr, sizeof(addr));
    if (ret == 0)
    {
        fcntl(sockfd, F_SETFL, flags);
        return sockfd;
    }

    if (errno != EINPROGRESS)
    {
        close(sockfd);
        return -1;
    }

    FD_ZERO(&wfds);
    FD_SET(sockfd, &wfds);
    tv.tv_sec = timeout_ms / 1000;
    tv.tv_usec = (timeout_ms % 1000) * 1000;

    ret = select(sockfd + 1, NULL, &wfds, NULL, &tv);
    if (ret <= 0)
    {
        close(sockfd);
        return -1;
    }

    if (getsockopt(sockfd, SOL_SOCKET, SO_ERROR, &err, &err_len) < 0 || err != 0)
    {
        close(sockfd);
        return -1;
    }

    fcntl(sockfd, F_SETFL, flags);
    return sockfd;
}

static void hccast_mira_p2p_session_set_probe_result(unsigned int generation,
                                                     hccast_p2p_session_probe_state_e state,
                                                     int sockfd)
{
    pthread_mutex_lock(&g_mira_p2p_session_mutex);
    if (generation == g_mira_p2p_probe_generation)
    {
        if (sockfd >= 0)
        {
            hccast_mira_p2p_session_close_rtsp_sock_locked();
            g_mira_p2p_rtsp_sock = sockfd;
        }
        g_mira_p2p_probe_state = state;
        sockfd = -1;
    }
    pthread_mutex_unlock(&g_mira_p2p_session_mutex);

    if (sockfd >= 0)
    {
        close(sockfd);
    }
}

static void *hccast_mira_p2p_session_probe_thread(void *arg)
{
    hccast_mira_p2p_probe_args_t *probe_args = (hccast_mira_p2p_probe_args_t *)arg;
    int64_t deadline;

    if (!probe_args)
    {
        return NULL;
    }

#ifdef __linux__
    prctl(PR_SET_NAME, __func__);
#endif

    deadline = hccast_mira_p2p_session_now_ms() + MIRA_P2P_SESSION_PROBE_WINDOW_MS;

    while (hccast_mira_p2p_session_now_ms() < deadline)
    {
        int sockfd;
        bool valid_generation;

        pthread_mutex_lock(&g_mira_p2p_session_mutex);
        valid_generation = (probe_args->generation == g_mira_p2p_probe_generation);
        pthread_mutex_unlock(&g_mira_p2p_session_mutex);
        if (!valid_generation)
        {
            free(probe_args);
            return NULL;
        }

        sockfd = hccast_mira_p2p_session_probe_rtsp_tcp(probe_args->peer_ip,
                                                        probe_args->rtsp_port,
                                                        MIRA_P2P_SESSION_CONNECT_TIMEOUT_MS);
        if (sockfd >= 0)
        {
            hccast_mira_p2p_session_set_probe_result(probe_args->generation,
                                                     HCCAST_P2P_SESSION_PROBE_MATCH,
                                                     sockfd);
            free(probe_args);
            return NULL;
        }

        usleep(MIRA_P2P_SESSION_PROBE_INTERVAL_MS * 1000);
    }

    hccast_mira_p2p_session_set_probe_result(probe_args->generation,
                                             HCCAST_P2P_SESSION_PROBE_NO_MATCH,
                                             -1);
    free(probe_args);
    return NULL;
}

static int hccast_mira_p2p_session_start_probe(const hccast_p2p_session_info_t *session)
{
    hccast_mira_p2p_probe_args_t *probe_args;
    pthread_t tid;
    unsigned int generation;
    unsigned int peer_ip;
    unsigned short rtsp_port = MIRA_P2P_SESSION_RTSP_PORT;
    int ret;

    if (!session || !session->peer_ip)
    {
        return -1;
    }

    peer_ip = session->peer_ip;

    probe_args = (hccast_mira_p2p_probe_args_t *)malloc(sizeof(*probe_args));
    if (!probe_args)
    {
        return -1;
    }

    pthread_mutex_lock(&g_mira_p2p_session_mutex);
    g_mira_p2p_probe_generation++;
    generation = g_mira_p2p_probe_generation;
    hccast_mira_p2p_session_close_rtsp_sock_locked();
    g_mira_p2p_probe_state = HCCAST_P2P_SESSION_PROBE_PENDING;
    pthread_mutex_unlock(&g_mira_p2p_session_mutex);

    probe_args->peer_ip = peer_ip;
    probe_args->rtsp_port = rtsp_port;
    probe_args->generation = generation;

    ret = pthread_create(&tid, NULL, hccast_mira_p2p_session_probe_thread, probe_args);
    if (ret != 0)
    {
        free(probe_args);
        pthread_mutex_lock(&g_mira_p2p_session_mutex);
        if (g_mira_p2p_probe_generation == generation)
        {
            g_mira_p2p_probe_state = HCCAST_P2P_SESSION_PROBE_NO_MATCH;
        }
        pthread_mutex_unlock(&g_mira_p2p_session_mutex);
        hccast_log(LL_ERROR, "Create Miracast P2P session probe thread failed\n");
        return -1;
    }

    pthread_detach(tid);
    return 0;
}

static hccast_p2p_session_probe_state_e hccast_mira_p2p_session_probe_status(void)
{
    hccast_p2p_session_probe_state_e state;

    pthread_mutex_lock(&g_mira_p2p_session_mutex);
    state = g_mira_p2p_probe_state;
    pthread_mutex_unlock(&g_mira_p2p_session_mutex);

    return state;
}

static int hccast_mira_p2p_session_take_rtsp_sock(void)
{
    int sockfd;

    pthread_mutex_lock(&g_mira_p2p_session_mutex);
    sockfd = g_mira_p2p_rtsp_sock;
    g_mira_p2p_rtsp_sock = -1;
    if (sockfd >= 0)
    {
        g_mira_p2p_probe_state = HCCAST_P2P_SESSION_PROBE_NO_MATCH;
    }
    pthread_mutex_unlock(&g_mira_p2p_session_mutex);

    return sockfd;
}

static void hccast_mira_p2p_session_reset(void)
{
    pthread_mutex_lock(&g_mira_p2p_session_mutex);
    g_mira_p2p_probe_generation++;
    g_mira_p2p_probe_state = HCCAST_P2P_SESSION_PROBE_NO_MATCH;
    hccast_mira_p2p_session_close_rtsp_sock_locked();
    pthread_mutex_unlock(&g_mira_p2p_session_mutex);
}

int  hccast_mira_player_init()
{
    return mira_av_player_init();
}

static wfd_manage_func_t func =
{
    ._p2p_device_get_ip = (void *)hccast_wifi_mgr_p2p_get_ip,
    ._p2p_device_get_rtsp_port = (void *)hccast_wifi_mgr_p2p_get_rtsp_port,
    ._p2p_device_take_rtsp_sock = hccast_mira_p2p_session_take_rtsp_sock,
    ._p2p_device_event = (void *)hccast_mira_wfd_event_cb,
};

int hccast_miracast_wfd_manage_init()
{
    miracast_ioctl(WFD_CMD_SET_MANAGE_FUNC, (unsigned long)&func, (unsigned long)0);

    return 0;
}

int hccast_miracast_service_init(hccast_mira_event_callback func)
{
    hccast_mira_event_callback callback = func;
    return 0;
}

static void *hccast_mira_stop_services_thread(void *arg)
{
    (void)arg;
    hccast_log(LL_NOTICE, "hccast_mira_stop_services_thread run...\n");
    hccast_scene_mira_stop_services();
    return NULL;
}

static int hccast_mira_p2p_session_state_cb(hccast_p2p_state_e state, void *user_data)
{
    (void)user_data;

    hccast_log(LL_NOTICE, "hccast_mira_p2p_session_state_cb: %d\n", state);
    switch (state)
    {
        case HCCAST_P2P_STATE_NONE:
            miracast_update_p2p_status(P2P_STATE_NONE);
            break;

        case HCCAST_P2P_STATE_LISTEN:
            if (g_mira_p2p_session_active)
            {
                hccast_log(LL_INFO, "mira session reset on LISTEN, last ssid: \"%s\"\n",
                           g_mira_cur_ap.ssid);
                hccast_mira_notify_session_reset();
            }

            hccast_scene_set_mira_is_restarting(0);
            miracast_update_p2p_status(P2P_STATE_LISTEN);
            break;

        case HCCAST_P2P_STATE_CONNECTING:
            g_mira_p2p_session_active = true;

            if ((HCCAST_SCENE_MIRACAST != hccast_get_current_scene()) && (g_mira_wifi_stat == MIRA_WIFI_STAT_NONE))
            {
                if (mira_callback)
                {
                    mira_callback(HCCAST_MIRA_CONNECT, NULL, NULL);
                }

                memset(&g_mira_cur_ap, 0, sizeof(g_mira_cur_ap));
                if (mira_callback)
                {
                    mira_callback(HCCAST_MIRA_GET_CUR_WIFI_INFO, (void *)&g_mira_cur_ap, NULL);
                }

                hccast_log(LL_INFO, "%d: cur wifi connect ssid %s.\n", __LINE__, g_mira_cur_ap.ssid);
                g_mira_wifi_stat = (strlen(g_mira_cur_ap.ssid) > 0) ? MIRA_WIFI_STAT_PREVIOUS : MIRA_WIFI_STAT_DISABLED;

                pthread_t tid = 0;
                pthread_attr_t thread_attr;

                pthread_attr_init(&thread_attr);
                pthread_attr_setdetachstate(&thread_attr, PTHREAD_CREATE_DETACHED);
                if (pthread_create(&tid, &thread_attr, (void *)hccast_mira_stop_services_thread, NULL) != 0)
                {
                    hccast_log(LL_ERROR, "create hccast_mira_stop_services_thread failed!\n");
                }

                pthread_attr_destroy(&thread_attr);
            }

            //miracast_update_p2p_status(P2P_STATE_GONEGO_OK);
            break;

        case HCCAST_P2P_STATE_CONNECTED:
            if (mira_callback)
            {
                mira_callback(HCCAST_MIRA_CONNECTED, NULL, NULL);
            }
            break;

        case HCCAST_P2P_STATE_GOT_IP:
            break;

        case HCCAST_P2P_STATE_CONNECT_FAILED:
            miracast_update_p2p_status(P2P_STATE_IDLE);
            if (!g_mira_select_match)
            {
                hccast_mira_p2p_session_state_cb(HCCAST_P2P_STATE_LISTEN, NULL);
            }
            break;

        case HCCAST_P2P_STATE_DISCONNECTED:
            miracast_update_p2p_status(P2P_STATE_IDLE);
            break;

        default:
            break;
    }

    return 0;
}

static int hccast_mira_p2p_session_probe_start_cb(const hccast_p2p_session_info_t *session,
                                                  void *user_data)
{
    (void)user_data;
    return hccast_mira_p2p_session_start_probe(session);
}

static hccast_p2p_session_probe_state_e hccast_mira_p2p_session_probe_status_cb(void *user_data)
{
    (void)user_data;

    return hccast_mira_p2p_session_probe_status();
}

static void hccast_mira_p2p_session_reset_cb(void *user_data)
{
    (void)user_data;
    hccast_log(LL_NOTICE, "hccast_mira_p2p_session_reset_cb: %p\n", user_data);
    hccast_mira_p2p_session_reset();
    if (!g_mira_select_match)
    {
        g_mira_p2p_session_active = false;
        g_mira_wifi_stat = MIRA_WIFI_STAT_NONE;
    }
}

static int hccast_mira_p2p_session_cb(hccast_p2p_session_event_e event,
                                      const hccast_p2p_session_info_t *session,
                                      void *user_data)
{
    (void)user_data;

    switch (event)
    {
        case HCCAST_P2P_SESSION_EVENT_SELECTED:
            hccast_log(LL_NOTICE, "Mira P2P session selected\n");
            hccast_scene_switch(HCCAST_SCENE_MIRACAST);
            miracast_update_p2p_status(P2P_STATE_GONEGO_OK);
            miracast_update_p2p_status(P2P_STATE_PROVISIONING_DONE);
            g_mira_select_match = true;
            if (mira_callback)
            {
                mira_callback(HCCAST_MIRA_GOT_IP, NULL, NULL);
            }
            break;

        case HCCAST_P2P_SESSION_EVENT_PROBE_TIMEOUT:
            hccast_log(LL_NOTICE, "Mira P2P session probe timeout\n");
            hccast_mira_wfd_event_cb(WFD_SET_SSID_DONE, NULL);
            break;

        default:
            break;
    }

    return 0;
}

/**
 * It disconnects the Miracast connection.
 *
 * @return 0
 */
int hccast_mira_disconnect()
{
    if (g_mira_start)
    {
        miracast_disconnect();
    }
    hccast_mira_p2p_session_reset();

    return 0;
}

/**
 * It stops the Miracast service.
 */
int hccast_mira_service_stop()
{
    hccast_scene_set_mira_restart_flag(0);

    pthread_mutex_lock(&g_mira_svr_mutex);
    if (hccast_mira_is_starting())
    {
        hccast_log(LL_NOTICE, "need waite mira started, then stop it!\n");
    }

    if (g_mira_start == 0)
    {
        hccast_mira_p2p_session_reset();
        pthread_mutex_unlock(&g_mira_svr_mutex);
        return 0;
    }

    g_mira_start = 0;
    hccast_log(LL_NOTICE, "%s mira stop begin.\n", __func__);
    miracast_stop();
    pthread_mutex_unlock(&g_mira_svr_mutex);
    g_mira_select_match = false;
    hccast_mira_p2p_session_reset();
    hccast_wifi_mgr_p2p_session_unregister(HCCAST_P2P_PROTO_MIRACAST);
    hccast_p2p_bearer_release(HCCAST_P2P_BEARER_OWNER_MIRACAST);
    hccast_log(LL_NOTICE, "%s mira stop done.\n", __func__);
    return 0;
}

/**
 * It starts the Miracast service.
 *
 * @return 0: success; <0: failed.
 */
int hccast_mira_service_start()
{
    char dev_name[MIRA_NAME_LEN] = "hccast_mira";

    wifi_ctrl_acs_lock();
    if (wifi_ctrl_get_wait_ap_acs_en())
    {
        wifi_ctrl_set_wait_ap_acs_en_to_start_mira(true);
        hccast_log(LL_NOTICE, "%s() wait ap acs enable\n", __func__);
        wifi_ctrl_acs_unlock();
        return 0;
    }
    wifi_ctrl_acs_unlock();

    pthread_mutex_lock(&g_mira_svr_mutex);
    if (g_mira_start)
    {
        pthread_mutex_unlock(&g_mira_svr_mutex);
        return -1;
    }

#ifdef HC_RTOS
    int is_support_miracast = hccast_wifi_mgr_get_support_miracast();
    if (!is_support_miracast)
    {
        hccast_log(LL_NOTICE, "The wifi not support miracast!\n");
    }
#endif

    g_mira_starting = true;
    hccast_wifi_p2p_param_t p2p_param   = {0};

    if (mira_callback)
    {
        mira_callback(HCCAST_MIRA_GET_DEVICE_NAME, dev_name, NULL);
        mira_callback(HCCAST_MIRA_GET_DEVICE_PARAM, &p2p_param, NULL);
    }

    if (0 == strlen(p2p_param.device_name))
    {
        snprintf(p2p_param.device_name, sizeof(p2p_param.device_name), "%s", dev_name);
    }

    int ret = hccast_p2p_bearer_acquire(HCCAST_P2P_BEARER_OWNER_MIRACAST, &p2p_param);
    if (ret)
    {
        hccast_log(LL_ERROR, "hccast_p2p_bearer_acquire MIRACAST failed!\n");
        goto EXIT;
    }

    {
        hccast_p2p_session_ops_t session_ops = {0};
        session_ops.proto = HCCAST_P2P_PROTO_MIRACAST;
        session_ops.on_p2p_state = hccast_mira_p2p_session_state_cb;
        session_ops.probe_start = hccast_mira_p2p_session_probe_start_cb;
        session_ops.probe_status = hccast_mira_p2p_session_probe_status_cb;
        session_ops.reset = hccast_mira_p2p_session_reset_cb;
        session_ops.cb = hccast_mira_p2p_session_cb;
        ret = hccast_wifi_mgr_p2p_session_register(&session_ops);
    }
    if (ret)
    {
        hccast_log(LL_ERROR, "%s register p2p session failed.\n", __func__);
        hccast_p2p_bearer_release(HCCAST_P2P_BEARER_OWNER_MIRACAST);
        goto EXIT;
    }

    ret = hccast_p2p_bearer_device_prepare(HCCAST_P2P_BEARER_OWNER_MIRACAST);
    if (ret)
    {
        hccast_wifi_mgr_p2p_session_unregister(HCCAST_P2P_PROTO_MIRACAST);
        hccast_p2p_bearer_release(HCCAST_P2P_BEARER_OWNER_MIRACAST);
        goto EXIT;
    }

    if (!hccast_p2p_bearer_set_enable(HCCAST_P2P_BEARER_OWNER_MIRACAST, true))
    {
        hccast_wifi_mgr_p2p_session_unregister(HCCAST_P2P_PROTO_MIRACAST);
        hccast_p2p_bearer_release(HCCAST_P2P_BEARER_OWNER_MIRACAST);
        ret = HCCAST_WIFI_ERR_CMD_RUN_FAILED;
        goto EXIT;
    }

    miracast_start();
    g_mira_start = 1;
    hccast_log(LL_NOTICE, "%s mira start done.\n", __func__);

EXIT:
    g_mira_starting = false;
    pthread_mutex_unlock(&g_mira_svr_mutex);

    return ret;
}

int hccast_mira_service_init(hccast_mira_event_callback func)
{
    hccast_log(LL_NOTICE, "%s\n", miracast_get_version());

    hccast_miracast_wfd_manage_init();
    hccast_mira_player_init();
    //miracast_set_log_level(LL_INFO);

    mira_callback = func;
    return 0;
}

int hccast_mira_service_uninit()
{
    hccast_mira_p2p_session_reset();
    mira_callback = NULL;
    return 0;
}

int hccast_mira_service_set_resolution(hccast_mira_res_e res)
{
    if (HCCAST_MIRA_RES_1080P30 == res)
    {
        hccast_mira_set_default_resolution(WFD_1080P30);
    }
    else if (HCCAST_MIRA_RES_720P30 == res)
    {
        hccast_mira_set_default_resolution(WFD_720P30);
    }
    else if (HCCAST_MIRA_RES_480P60 == res)
    {
        hccast_mira_set_default_resolution(WFD_480P60);
    }
    else if (HCCAST_MIRA_RES_VESA1400 == res)
    {
        hccast_mira_set_default_resolution(WFD_VESA_1400);
    }
    else if (HCCAST_MIRA_RES_1080P60 == res)
    {
        hccast_mira_set_default_resolution(WFD_1080P60);
    }
    else if (HCCAST_MIRA_RES_1080F30 == res)
    {
        hccast_mira_set_default_resolution(WFD_1080F30);
    }
    else if (HCCAST_MIRA_RES_2160p30 == res)
    {
        hccast_mira_set_default_resolution(WFD_2160P30);
    }
    
    return 0;
}

int hccast_mira_service_set_resolution_bitmap(hccast_mira_res_t *res)
{
    wfd_video_resolution_t resolution = {0};
    if (res)
    {
        resolution.native                  = res->native;
        resolution.cea_resolution          = res->cea_resolution;
        resolution.vesa_resolution         = res->vesa_resolution;
        resolution.hh_resolution           = res->hh_resolution;
        resolution.s3d_resolution          = res->s3d_resolution;
        miracast_ioctl(WFD_CMD_SET_RESOLUTION, (unsigned long)&resolution, (unsigned long)0);
    }

    return -1;
}

int hccast_mira_service_get_resolution_bitmap(hccast_mira_res_t *res)
{
    wfd_video_resolution_t resolution = {0};
    miracast_ioctl(WFD_CMD_GET_RESOLUTION, (unsigned long)0, (unsigned long)&resolution);
    if (res)
    {
        res->native                        = resolution.native;
        res->cea_resolution                = resolution.cea_resolution;
        res->vesa_resolution               = resolution.vesa_resolution;
        res->hh_resolution                 = resolution.hh_resolution;
        res->s3d_resolution                = resolution.s3d_resolution;
        return 0;
    }

    return -1;
}

int hccast_mira_format_extension_set(char *str)
{
    if (str)
    {
        miracast_ioctl(WFD_CMD_SET_RESOLUTION2, (unsigned long)str, (unsigned long)0);
    }

    return 0;
}

int hccast_mira_format_extension_get(char *str)
{
    if (str)
    {
        miracast_ioctl(WFD_CMD_GET_RESOLUTION2, (unsigned long)0, (unsigned long)str);
    }

    return 0;
}

int hccast_mira_uibc_get_port()
{
    return miracast_uibc_get_port();
}

int hccast_mira_uibc_get_supported(hccast_mira_cat_t *cat)
{
    int ret = miracast_uibc_get_supported();
	#ifdef BR2_PACKAGE_PREBUILTS_HBT
	if (cat)
    {
        *cat = 0;//ret;
        ret = 0;
    }
	#else
    if (cat)
    {
        *cat = ret;
    }
	#endif
    return ret;
}

int hccast_mira_uibc_add_device(hccast_mira_dev_t *dev)
{
    if (!dev)
        return -1;

    uibc_device_t uibc_device;

    uibc_device.cat = dev->cat;
    uibc_device.path = dev->path;
    uibc_device.type = dev->type;
    uibc_device.valid = dev->valid;

    return miracast_uibc_add_device(&uibc_device);
}

int hccast_mira_uibc_get_device(hccast_mira_dev_t *dev, int id)
{
    if (!dev || (id > UIBC_DEVICE_NUM_MAX && id < 0))
        return -1;

    uibc_capability_t caps;
    int ret = miracast_uibc_get_device(&caps);
    if (ret)
    {
        return -1;
    }

    dev->cat  = caps.uibc_devices[id].cat;
    dev->path = caps.uibc_devices[id].path;
    dev->type = caps.uibc_devices[id].type;
    dev->valid = caps.uibc_devices[id].valid;

    return 0;
}

int hccast_mira_uibc_get_device_cat(int dev)
{
    uibc_capability_t caps;
	#ifdef BR2_PACKAGE_PREBUILTS_HBT
	return 0;
	#endif
    int ret = miracast_uibc_get_device(&caps);
    if (ret)
    {
        return 0;
    }

    for (int i = 0; i < UIBC_DEVICE_NUM_MAX; i++)
    {
        uibc_device_t  *devs = &caps.uibc_devices[i];
        if (devs->valid && devs->type == dev)
        {
            return devs->cat;
        }
    }

    return 0;
}


int hccast_mira_uibc_disable_set(int *en)
{
    miracast_ioctl(WFD_CMD_SET_DISABLE_UIBC, (unsigned long)en, NULL);
    return 0;
}

int hccast_mira_uibc_disable_get(int *en)
{
    miracast_ioctl(WFD_CMD_GET_DISABLE_UIBC, NULL, (unsigned long)en);
    return 0;
}

int hccast_mira_uibc_is_supported_device(int cat, int dev)
{
    return miracast_uibc_is_supported_device(cat, dev);
}

int hccast_mira_get_useragent(char *buf, int len)
{
    return miracast_get_useragent(buf, len);
}