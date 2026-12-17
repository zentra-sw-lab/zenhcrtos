#include <pthread.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include "hccast_p2p_bearer.h"
#include "hccast_p2p_ctrl.h"
#include "hccast_p2p_session_router.h"
#include "hccast_wifi_ctrl.h"
#include "hccast_log.h"
#include "hccast_net.h"

#define HCCAST_P2P_BEARER_OWNER_BIT(owner) (1U << (owner))

extern int hccast_wifi_mgr_p2p_state_bridge(hccast_p2p_state_e state);
extern int hccast_wifi_mgr_p2p_only_state_bridge(hccast_p2p_state_e state);
extern void hccast_wifi_mgr_p2p_set_user_state_cb(hccast_wifi_mgr_p2p_state_callback cb);

static pthread_mutex_t g_p2p_bearer_mutex = PTHREAD_MUTEX_INITIALIZER;
static unsigned int g_p2p_bearer_hold_bitmap = 0;
static unsigned int g_p2p_bearer_enable_bitmap = 0;
static bool g_p2p_bearer_inited = false;
static bool g_p2p_bearer_device_prepared = false;
static bool g_p2p_bearer_enabled = false;
static hccast_wifi_p2p_param_t g_p2p_bearer_active_param;

static const char *hccast_p2p_bearer_owner_name(hccast_p2p_bearer_owner_e owner)
{
    switch (owner)
    {
        case HCCAST_P2P_BEARER_OWNER_MIRACAST:
            return "MIRACAST";
        case HCCAST_P2P_BEARER_OWNER_HCLINK:
            return "HCLINK";
        case HCCAST_P2P_BEARER_OWNER_CTXSCREEN:
            return "CTXSCREEN";
        case HCCAST_P2P_BEARER_OWNER_WIFI_MGR_API_COMPAT:
            return "WIFI_MGR_API_COMPAT";
        default:
            return "UNKNOWN";
    }
}

static bool hccast_p2p_bearer_owner_valid(hccast_p2p_bearer_owner_e owner)
{
    return owner >= HCCAST_P2P_BEARER_OWNER_MIRACAST && owner < HCCAST_P2P_BEARER_OWNER_MAX;
}

static const char *hccast_p2p_bearer_default_device_name(hccast_p2p_bearer_owner_e owner)
{
    switch (owner)
    {
        case HCCAST_P2P_BEARER_OWNER_MIRACAST:
            return "hccast_mira";
        case HCCAST_P2P_BEARER_OWNER_HCLINK:
            return "hccast_hclink";
        default:
            return "hccast_p2p";
    }
}

static void hccast_p2p_bearer_fill_param(hccast_p2p_bearer_owner_e owner,
                                         const hccast_wifi_p2p_param_t *input,
                                         hccast_wifi_p2p_param_t *output)
{
    memset(output, 0, sizeof(*output));

    if (input)
    {
        memcpy(output, input, sizeof(*output));
    }

    if (output->wifi_ifname[0] == '\0')
    {
        wifi_ctrl_get_sta_ifname(output->wifi_ifname, sizeof(output->wifi_ifname));
    }

    if (output->p2p_ifname[0] == '\0')
    {
        wifi_ctrl_get_p2p_ifname(output->p2p_ifname, sizeof(output->p2p_ifname));
    }

    if (output->device_name[0] == '\0')
    {
        snprintf(output->device_name, sizeof(output->device_name), "%s",
                 hccast_p2p_bearer_default_device_name(owner));
    }
}

static bool hccast_p2p_bearer_param_conflict(const hccast_wifi_p2p_param_t *active,
                                             const hccast_wifi_p2p_param_t *next)
{
    if (!active || !next)
    {
        return false;
    }

    if (next->device_name[0] != '\0' && active->device_name[0] != '\0' &&
        strcmp(active->device_name, next->device_name) != 0)
    {
        return true;
    }

    if (next->listen_channel > 0 && active->listen_channel > 0 &&
        active->listen_channel != next->listen_channel)
    {
        return true;
    }

    if (next->oper_channel > 0 && active->oper_channel > 0 &&
        active->oper_channel != next->oper_channel)
    {
        return true;
    }

    return false;
}

static void hccast_p2p_bearer_to_ctrl_param(const hccast_wifi_p2p_param_t *input,
                                            p2p_param_st *output)
{
    memset(output, 0, sizeof(*output));
    memcpy(output->wifi_ifname, input->wifi_ifname, sizeof(output->wifi_ifname));
    memcpy(output->p2p_ifname, input->p2p_ifname, sizeof(output->p2p_ifname));
    memcpy(output->device_name, input->device_name, sizeof(output->device_name));
    output->listen_channel = input->listen_channel;
    output->oper_channel = input->oper_channel > 0 ? input->oper_channel : HCCAST_P2P_OPER_CH_DEFAULT;
    output->state_update_func = (p2p_ctrl_state_callback)hccast_p2p_session_router_on_p2p_state;
}

static int hccast_p2p_bearer_do_init(hccast_p2p_bearer_owner_e owner,
                                     const hccast_wifi_p2p_param_t *p2p_param)
{
    hccast_wifi_p2p_param_t param;
    p2p_param_st ctrl_param;
    int ret;

    hccast_p2p_bearer_fill_param(owner, p2p_param, &param);

    if (param.p2p_ifname[0] != '\0')
    {
        hccast_net_ifconfig(param.p2p_ifname, "128.0.0.1", "255.0.0.0", NULL);
        hccast_net_set_if_updown(param.p2p_ifname, HCCAST_NET_IF_UP);
    }

    hccast_wifi_mgr_p2p_set_user_state_cb(param.func_update_state);
    hccast_wifi_mgr_p2p_state_callback state_bridge = owner == HCCAST_P2P_BEARER_OWNER_CTXSCREEN
        ? hccast_wifi_mgr_p2p_only_state_bridge : hccast_wifi_mgr_p2p_state_bridge;
    hccast_p2p_session_router_init(state_bridge,
                                   (hccast_wifi_mgr_p2p_transport_abort_callback)hccast_p2p_bearer_abort,
                                   NULL);
    hccast_p2p_bearer_to_ctrl_param(&param, &ctrl_param);
    ctrl_param.disable_wfd = owner == HCCAST_P2P_BEARER_OWNER_CTXSCREEN;

    ret = p2p_ctrl_init(&ctrl_param);
    if (ret < 0)
    {
        hccast_p2p_session_router_deinit();
        hccast_wifi_mgr_p2p_set_user_state_cb(NULL);
        hccast_log(LL_ERROR, "%s p2p_ctrl_init failed, owner=%s ret=%d.\n",
                   __func__, hccast_p2p_bearer_owner_name(owner), ret);
        return ret;
    }

    memcpy(&g_p2p_bearer_active_param, &param, sizeof(g_p2p_bearer_active_param));
    g_p2p_bearer_inited = true;
    return HCCAST_WIFI_ERR_NO_ERROR;
}

static int hccast_p2p_bearer_do_uninit(void)
{
    char ifname[64] = {0};
    int ret;

    if (g_p2p_bearer_enabled)
    {
        p2p_ctrl_set_enable(false);
        g_p2p_bearer_enabled = false;
    }

    if (g_p2p_bearer_active_param.p2p_ifname[0] != '\0')
    {
        snprintf(ifname, sizeof(ifname), "%s", g_p2p_bearer_active_param.p2p_ifname);
    }
    else
    {
        wifi_ctrl_get_p2p_ifname(ifname, sizeof(ifname));
    }

    if (ifname[0] != '\0')
    {
        hccast_net_set_if_updown(ifname, HCCAST_NET_IF_DOWN);
    }

    hccast_p2p_session_router_deinit();
    hccast_wifi_mgr_p2p_set_user_state_cb(NULL);
    ret = p2p_ctrl_uninit();

    memset(&g_p2p_bearer_active_param, 0, sizeof(g_p2p_bearer_active_param));
    g_p2p_bearer_inited = false;
    g_p2p_bearer_device_prepared = false;
    return ret;
}

static bool hccast_p2p_bearer_enable_locked(void)
{
    if (!g_p2p_bearer_inited)
    {
        return false;
    }

    if (!g_p2p_bearer_device_prepared)
    {
        p2p_ctrl_device_init();
        g_p2p_bearer_device_prepared = true;
    }

    if (p2p_ctrl_get_enable())
    {
        g_p2p_bearer_enabled = true;
        return true;
    }

    if (g_p2p_bearer_enabled)
    {
        hccast_log(LL_NOTICE, "%s restore p2p enable from stale bearer state.\n", __func__);
    }

    g_p2p_bearer_enabled = p2p_ctrl_set_enable(true);
    return g_p2p_bearer_enabled;
}

static bool hccast_p2p_bearer_disable_locked(void)
{
    bool ret = false;

    if (!g_p2p_bearer_inited)
    {
        g_p2p_bearer_enabled = false;
        return false;
    }

    if (g_p2p_bearer_enabled || p2p_ctrl_get_enable())
    {
        ret = p2p_ctrl_set_enable(false);
    }

    g_p2p_bearer_enabled = false;
    return ret;
}

int hccast_p2p_bearer_acquire(hccast_p2p_bearer_owner_e owner,
                               const hccast_wifi_p2p_param_t *p2p_param)
{
    unsigned int owner_bit;
    int ret = HCCAST_WIFI_ERR_NO_ERROR;

    if (!hccast_p2p_bearer_owner_valid(owner))
    {
        return HCCAST_WIFI_ERR_CMD_PARAMS_ERROR;
    }

    owner_bit = HCCAST_P2P_BEARER_OWNER_BIT(owner);
    pthread_mutex_lock(&g_p2p_bearer_mutex);

    if (g_p2p_bearer_hold_bitmap &&
        (owner == HCCAST_P2P_BEARER_OWNER_CTXSCREEN ||
         (g_p2p_bearer_hold_bitmap & HCCAST_P2P_BEARER_OWNER_BIT(HCCAST_P2P_BEARER_OWNER_CTXSCREEN))))
    {
        pthread_mutex_unlock(&g_p2p_bearer_mutex);
        return -1;
    }
    if (!g_p2p_bearer_inited)
    {
        ret = hccast_p2p_bearer_do_init(owner, p2p_param);
        if (ret != HCCAST_WIFI_ERR_NO_ERROR)
        {
            pthread_mutex_unlock(&g_p2p_bearer_mutex);
            return ret;
        }
    }
    else if (p2p_param && hccast_p2p_bearer_param_conflict(&g_p2p_bearer_active_param, p2p_param))
    {
        hccast_log(LL_WARNING, "%s owner=%s ignored conflicting active P2P param.\n",
                   __func__, hccast_p2p_bearer_owner_name(owner));
    }

    g_p2p_bearer_hold_bitmap |= owner_bit;

    hccast_log(LL_NOTICE, "%s owner=%s hold=0x%x enable=0x%x inited=%d enabled=%d.\n",
               __func__, hccast_p2p_bearer_owner_name(owner), g_p2p_bearer_hold_bitmap,
               g_p2p_bearer_enable_bitmap, g_p2p_bearer_inited, g_p2p_bearer_enabled);
    pthread_mutex_unlock(&g_p2p_bearer_mutex);
    return ret;
}

int hccast_p2p_bearer_release(hccast_p2p_bearer_owner_e owner)
{
    unsigned int owner_bit;
    int ret = HCCAST_WIFI_ERR_NO_ERROR;

    if (!hccast_p2p_bearer_owner_valid(owner))
    {
        return HCCAST_WIFI_ERR_CMD_PARAMS_ERROR;
    }

    owner_bit = HCCAST_P2P_BEARER_OWNER_BIT(owner);
    pthread_mutex_lock(&g_p2p_bearer_mutex);

    g_p2p_bearer_hold_bitmap &= ~owner_bit;
    g_p2p_bearer_enable_bitmap &= ~owner_bit;

    if (g_p2p_bearer_inited && g_p2p_bearer_enable_bitmap == 0)
    {
        hccast_p2p_bearer_disable_locked();
    }
    else if (g_p2p_bearer_inited)
    {
        hccast_p2p_bearer_enable_locked();
    }

    if (g_p2p_bearer_inited && g_p2p_bearer_hold_bitmap == 0)
    {
        ret = hccast_p2p_bearer_do_uninit();
    }

    hccast_log(LL_NOTICE, "%s owner=%s hold=0x%x enable=0x%x inited=%d enabled=%d.\n",
               __func__, hccast_p2p_bearer_owner_name(owner), g_p2p_bearer_hold_bitmap,
               g_p2p_bearer_enable_bitmap, g_p2p_bearer_inited, g_p2p_bearer_enabled);
    pthread_mutex_unlock(&g_p2p_bearer_mutex);
    return ret;
}

int hccast_p2p_bearer_device_prepare(hccast_p2p_bearer_owner_e owner)
{
    if (!hccast_p2p_bearer_owner_valid(owner))
    {
        return HCCAST_WIFI_ERR_CMD_PARAMS_ERROR;
    }

    pthread_mutex_lock(&g_p2p_bearer_mutex);
    if (!g_p2p_bearer_inited)
    {
        pthread_mutex_unlock(&g_p2p_bearer_mutex);
        return HCCAST_WIFI_ERR_CMD_RUN_FAILED;
    }

    p2p_ctrl_device_init();
    g_p2p_bearer_device_prepared = true;
    pthread_mutex_unlock(&g_p2p_bearer_mutex);
    return HCCAST_WIFI_ERR_NO_ERROR;
}

bool hccast_p2p_bearer_set_enable(hccast_p2p_bearer_owner_e owner, bool enable)
{
    unsigned int owner_bit;
    bool ret = false;

    if (!hccast_p2p_bearer_owner_valid(owner))
    {
        return false;
    }

    owner_bit = HCCAST_P2P_BEARER_OWNER_BIT(owner);
    pthread_mutex_lock(&g_p2p_bearer_mutex);

    if (!g_p2p_bearer_inited)
    {
        pthread_mutex_unlock(&g_p2p_bearer_mutex);
        return false;
    }

    if (enable)
    {
        g_p2p_bearer_enable_bitmap |= owner_bit;
        ret = hccast_p2p_bearer_enable_locked();
    }
    else
    {
        g_p2p_bearer_enable_bitmap &= ~owner_bit;
        if (g_p2p_bearer_enable_bitmap == 0)
        {
            ret = hccast_p2p_bearer_disable_locked();
        }
        else
        {
            ret = hccast_p2p_bearer_enable_locked();
        }
    }

    hccast_log(LL_NOTICE, "%s owner=%s enable_req=%d hold=0x%x enable=0x%x enabled=%d.\n",
               __func__, hccast_p2p_bearer_owner_name(owner), enable,
               g_p2p_bearer_hold_bitmap, g_p2p_bearer_enable_bitmap, g_p2p_bearer_enabled);
    pthread_mutex_unlock(&g_p2p_bearer_mutex);
    return ret;
}

bool hccast_p2p_bearer_is_active(void)
{
    bool active;

    pthread_mutex_lock(&g_p2p_bearer_mutex);
    active = g_p2p_bearer_inited && g_p2p_bearer_hold_bitmap != 0;
    pthread_mutex_unlock(&g_p2p_bearer_mutex);
    return active;
}

int hccast_p2p_bearer_abort(void)
{
    bool was_enabled;
    int ret = HCCAST_WIFI_ERR_NO_ERROR;

    pthread_mutex_lock(&g_p2p_bearer_mutex);
    was_enabled = g_p2p_bearer_enabled ||
                  (g_p2p_bearer_inited && p2p_ctrl_get_enable());
    g_p2p_bearer_enable_bitmap = 0;
    if (was_enabled && !hccast_p2p_bearer_disable_locked())
    {
        ret = HCCAST_WIFI_ERR_CMD_RUN_FAILED;
    }
    pthread_mutex_unlock(&g_p2p_bearer_mutex);

    return ret;
}
/* Exclusive receiver mode uses the link state callback directly. No protocol
 * probes are registered on this bearer. */
int hccast_wifi_mgr_receiver_start(const hccast_wifi_p2p_param_t *params)
{
    const hccast_p2p_bearer_owner_e owner = HCCAST_P2P_BEARER_OWNER_CTXSCREEN;
    if (hccast_p2p_bearer_acquire(owner, params) != 0)
        return -1;
    if (hccast_p2p_bearer_device_prepare(owner) != 0 ||
        !hccast_p2p_bearer_set_enable(owner, true)) {
        hccast_p2p_bearer_release(owner);
        return -1;
    }
    return 0;
}

int hccast_wifi_mgr_receiver_listen(void)
{
    return hccast_p2p_bearer_set_enable(HCCAST_P2P_BEARER_OWNER_CTXSCREEN, true) ? 0 : -1;
}

void hccast_wifi_mgr_receiver_stop(void)
{
    hccast_p2p_bearer_release(HCCAST_P2P_BEARER_OWNER_CTXSCREEN);
}
