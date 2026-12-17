#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <stdbool.h>
#include <stdlib.h>
#include <unistd.h>
#include <sys/time.h>

#include <hccast_log.h>

#include "hccast_p2p_ctrl.h"
#include "hccast_p2p_session_router.h"

typedef enum
{
    P2P_SESSION_ROUTE_IDLE = 0,
    P2P_SESSION_ROUTE_PROBING,
    P2P_SESSION_ROUTE_SELECTED,
} p2p_session_route_state_t;

typedef struct
{
    unsigned int generation;
    hccast_p2p_session_info_t session;
    hccast_p2p_session_ops_t ops[HCCAST_P2P_PROTO_MAX];
    size_t ops_count;
} hccast_p2p_session_worker_args_t;

#define P2P_SESSION_PROBE_WINDOW_MS    10000
#define P2P_SESSION_PROBE_INTERVAL_MS  150

static pthread_mutex_t g_session_router_mutex = PTHREAD_MUTEX_INITIALIZER;
static hccast_wifi_mgr_p2p_state_callback g_legacy_state_cb = NULL;
static hccast_wifi_mgr_p2p_transport_abort_callback g_transport_abort = NULL;
static void *g_transport_user_data = NULL;
static hccast_p2p_session_ops_t g_session_ops[HCCAST_P2P_PROTO_MAX];
static bool g_session_registered[HCCAST_P2P_PROTO_MAX] = {0};
static hccast_p2p_proto_e g_session_order[HCCAST_P2P_PROTO_MAX];
static size_t g_session_ops_count = 0;
static hccast_p2p_proto_e g_selected_proto = HCCAST_P2P_PROTO_UNKNOWN;
static hccast_p2p_session_info_t g_session = {0};
static unsigned int g_generation = 0;
static p2p_session_route_state_t g_route_state = P2P_SESSION_ROUTE_IDLE;
static bool g_worker_running = false;
static bool g_worker_cancelled = false;
static pthread_t g_worker_tid;

static int64_t hccast_p2p_session_now_ms(void)
{
    struct timeval tv;

    gettimeofday(&tv, NULL);
    return (int64_t)tv.tv_sec * 1000 + tv.tv_usec / 1000;
}

static const char *hccast_p2p_session_ip_str(unsigned int ip, char *buf, size_t len)
{
    unsigned char *octet = (unsigned char *)&ip;

    if (!buf || len == 0)
    {
        return "";
    }

    snprintf(buf, len, "%u.%u.%u.%u", octet[0], octet[1], octet[2], octet[3]);
    return buf;
}

static bool hccast_p2p_session_get_ops(hccast_p2p_proto_e proto,
                                       hccast_p2p_session_ops_t *ops)
{
    bool registered = false;

    if (proto <= HCCAST_P2P_PROTO_UNKNOWN || proto >= HCCAST_P2P_PROTO_MAX || !ops)
    {
        return false;
    }

    pthread_mutex_lock(&g_session_router_mutex);
    if (g_session_registered[proto])
    {
        *ops = g_session_ops[proto];
        registered = true;
    }
    pthread_mutex_unlock(&g_session_router_mutex);

    return registered;
}

static size_t hccast_p2p_session_snapshot_ops(hccast_p2p_session_ops_t *ops,
                                              size_t capacity)
{
    size_t count = 0;
    size_t i;

    if (!ops || capacity == 0)
    {
        return 0;
    }

    pthread_mutex_lock(&g_session_router_mutex);
    for (i = 0; i < g_session_ops_count && count < capacity; i++)
    {
        hccast_p2p_proto_e proto = g_session_order[i];

        if (proto > HCCAST_P2P_PROTO_UNKNOWN && proto < HCCAST_P2P_PROTO_MAX &&
            g_session_registered[proto])
        {
            ops[count++] = g_session_ops[proto];
        }
    }
    pthread_mutex_unlock(&g_session_router_mutex);

    return count;
}

static size_t hccast_p2p_session_snapshot_probe_ops(hccast_p2p_session_ops_t *ops,
                                                    size_t capacity)
{
    hccast_p2p_session_ops_t registered_ops[HCCAST_P2P_PROTO_MAX];
    size_t registered_count;
    size_t count = 0;
    size_t i;

    registered_count = hccast_p2p_session_snapshot_ops(registered_ops,
                                                        sizeof(registered_ops) / sizeof(registered_ops[0]));
    for (i = 0; i < registered_count && count < capacity; i++)
    {
        if (registered_ops[i].probe_start && registered_ops[i].probe_status)
        {
            ops[count++] = registered_ops[i];
        }
    }

    return count;
}

static void hccast_p2p_session_reset_proto(hccast_p2p_proto_e proto)
{
    hccast_p2p_session_ops_t ops;

    if (hccast_p2p_session_get_ops(proto, &ops) && ops.reset)
    {
        ops.reset(ops.user_data);
    }
}

static void hccast_p2p_session_reset_all(void)
{
    hccast_p2p_session_ops_t ops[HCCAST_P2P_PROTO_MAX];
    size_t count;
    size_t i;

    count = hccast_p2p_session_snapshot_ops(ops, sizeof(ops) / sizeof(ops[0]));
    for (i = 0; i < count; i++)
    {
        if (ops[i].reset)
        {
            ops[i].reset(ops[i].user_data);
        }
    }
}

static void hccast_p2p_session_reset_except(hccast_p2p_proto_e selected_proto)
{
    hccast_p2p_session_ops_t ops[HCCAST_P2P_PROTO_MAX];
    size_t count;
    size_t i;

    count = hccast_p2p_session_snapshot_ops(ops, sizeof(ops) / sizeof(ops[0]));
    for (i = 0; i < count; i++)
    {
        if (ops[i].proto != selected_proto && ops[i].reset)
        {
            ops[i].reset(ops[i].user_data);
        }
    }
}

static void hccast_p2p_session_broadcast_state(hccast_p2p_state_e state)
{
    hccast_p2p_session_ops_t ops[HCCAST_P2P_PROTO_MAX];
    size_t count;
    size_t i;

    count = hccast_p2p_session_snapshot_ops(ops, sizeof(ops) / sizeof(ops[0]));
    for (i = 0; i < count; i++)
    {
        if (ops[i].on_p2p_state)
        {
            ops[i].on_p2p_state(state, ops[i].user_data);
        }
    }
}

static void hccast_p2p_session_notify(hccast_p2p_session_event_e event,
                                      const hccast_p2p_session_info_t *session)
{
    hccast_p2p_session_ops_t ops;

    if (!session || session->proto <= HCCAST_P2P_PROTO_UNKNOWN ||
        session->proto >= HCCAST_P2P_PROTO_MAX)
    {
        return;
    }

    if (hccast_p2p_session_get_ops(session->proto, &ops) && ops.cb)
    {
        ops.cb(event, session, ops.user_data);
    }
}

static void hccast_p2p_session_notify_all(hccast_p2p_session_event_e event,
                                          const hccast_p2p_session_info_t *session)
{
    hccast_p2p_session_ops_t ops[HCCAST_P2P_PROTO_MAX];
    size_t count;
    size_t i;

    count = hccast_p2p_session_snapshot_ops(ops, sizeof(ops) / sizeof(ops[0]));
    for (i = 0; i < count; i++)
    {
        if (ops[i].cb)
        {
            ops[i].cb(event, session, ops[i].user_data);
        }
    }
}

static bool hccast_p2p_session_is_cancelled(unsigned int generation)
{
    bool cancelled;

    pthread_mutex_lock(&g_session_router_mutex);
    cancelled = g_worker_cancelled || g_generation != generation ||
                g_route_state != P2P_SESSION_ROUTE_PROBING;
    pthread_mutex_unlock(&g_session_router_mutex);

    return cancelled;
}

static bool hccast_p2p_session_commit_state(unsigned int generation,
                                            p2p_session_route_state_t state,
                                            hccast_p2p_proto_e proto)
{
    bool valid_session = false;

    pthread_mutex_lock(&g_session_router_mutex);
    if (g_generation == generation && g_route_state == P2P_SESSION_ROUTE_PROBING)
    {
        g_selected_proto = proto;
        g_route_state = state;
        valid_session = true;
    }
    pthread_mutex_unlock(&g_session_router_mutex);

    return valid_session;
}

static void hccast_p2p_session_finish_worker(void)
{
    pthread_mutex_lock(&g_session_router_mutex);
    g_worker_running = false;
    pthread_mutex_unlock(&g_session_router_mutex);
}

static void *hccast_p2p_session_probe_thread(void *arg)
{
    hccast_p2p_session_worker_args_t *worker_args =
        (hccast_p2p_session_worker_args_t *)arg;
    int64_t deadline;
    size_t i;

    if (!worker_args)
    {
        return NULL;
    }

    deadline = hccast_p2p_session_now_ms() + P2P_SESSION_PROBE_WINDOW_MS;
    while (!hccast_p2p_session_is_cancelled(worker_args->generation) &&
           hccast_p2p_session_now_ms() < deadline)
    {
        hccast_p2p_proto_e matched_proto = HCCAST_P2P_PROTO_UNKNOWN;
        bool has_error = false;

        for (i = 0; i < worker_args->ops_count; i++)
        {
            hccast_p2p_session_probe_state_e state =
                worker_args->ops[i].probe_status(worker_args->ops[i].user_data);

            if (state == HCCAST_P2P_SESSION_PROBE_MATCH)
            {
                matched_proto = worker_args->ops[i].proto;
                break;
            }
            if (state == HCCAST_P2P_SESSION_PROBE_ERROR)
            {
                has_error = true;
            }
        }

        if (matched_proto != HCCAST_P2P_PROTO_UNKNOWN)
        {
            hccast_p2p_session_info_t session = worker_args->session;
            char ip_buf[16] = {0};

            if (hccast_p2p_session_commit_state(worker_args->generation,
                                                P2P_SESSION_ROUTE_SELECTED,
                                                matched_proto))
            {
                session.proto = matched_proto;
                hccast_log(LL_NOTICE, "P2P proto selected: %d, peer ip: %s\n",
                           matched_proto,
                           hccast_p2p_session_ip_str(session.peer_ip, ip_buf, sizeof(ip_buf)));
                hccast_p2p_session_reset_except(matched_proto);
                hccast_p2p_session_notify(HCCAST_P2P_SESSION_EVENT_SELECTED, &session);
            }
            else
            {
                hccast_p2p_session_reset_proto(matched_proto);
            }
            free(worker_args);
            hccast_p2p_session_finish_worker();
            return NULL;
        }

        if (has_error)
        {
            break;
        }

        usleep(P2P_SESSION_PROBE_INTERVAL_MS * 1000);
    }

    {
        hccast_p2p_session_info_t session = worker_args->session;
        hccast_wifi_mgr_p2p_transport_abort_callback transport_abort;
        void *transport_user_data;
        bool valid_session;

        pthread_mutex_lock(&g_session_router_mutex);
        valid_session = g_generation == worker_args->generation &&
                        g_route_state == P2P_SESSION_ROUTE_PROBING;
        if (valid_session)
        {
            g_selected_proto = HCCAST_P2P_PROTO_UNKNOWN;
            g_route_state = P2P_SESSION_ROUTE_IDLE;
        }
        transport_abort = g_transport_abort;
        transport_user_data = g_transport_user_data;
        pthread_mutex_unlock(&g_session_router_mutex);

        if (valid_session)
        {
            session.proto = HCCAST_P2P_PROTO_UNKNOWN;
            hccast_log(LL_WARNING, "P2P proto probe ended without a match\n");
            hccast_p2p_session_notify_all(HCCAST_P2P_SESSION_EVENT_PROBE_TIMEOUT, &session);
            hccast_p2p_session_reset_all();
            if (transport_abort)
            {
                transport_abort(transport_user_data);
            }
        }
    }

    free(worker_args);
    hccast_p2p_session_finish_worker();
    return NULL;
}

static int hccast_p2p_session_start_probe(const hccast_p2p_session_info_t *session)
{
    hccast_p2p_session_worker_args_t *worker_args;
    pthread_t tid;
    hccast_p2p_session_ops_t probe_ops[HCCAST_P2P_PROTO_MAX];
    size_t probe_count;
    size_t i;
    unsigned int generation;
    int ret;

    if (!session)
    {
        return -1;
    }

    probe_count = hccast_p2p_session_snapshot_probe_ops(probe_ops,
                                                         sizeof(probe_ops) / sizeof(probe_ops[0]));
    if (probe_count == 0)
    {
        return 0;
    }

    worker_args = (hccast_p2p_session_worker_args_t *)calloc(1, sizeof(*worker_args));
    if (!worker_args)
    {
        return -1;
    }

    pthread_mutex_lock(&g_session_router_mutex);
    if (g_route_state != P2P_SESSION_ROUTE_IDLE)
    {
        pthread_mutex_unlock(&g_session_router_mutex);
        free(worker_args);
        return 0;
    }

    g_generation++;
    generation = g_generation;
    g_session = *session;
    g_session.generation = generation;
    g_selected_proto = HCCAST_P2P_PROTO_UNKNOWN;
    g_route_state = P2P_SESSION_ROUTE_PROBING;
    g_worker_cancelled = false;
    pthread_mutex_unlock(&g_session_router_mutex);

    worker_args->generation = generation;
    worker_args->session = g_session;
    worker_args->ops_count = probe_count;
    memcpy(worker_args->ops, probe_ops, probe_count * sizeof(probe_ops[0]));

    for (i = 0; i < probe_count; i++)
    {
        ret = worker_args->ops[i].probe_start(&worker_args->session,
                                              worker_args->ops[i].user_data);
        if (ret != 0)
        {
            hccast_log(LL_ERROR, "P2P proto %d probe start failed\n",
                       worker_args->ops[i].proto);
            pthread_mutex_lock(&g_session_router_mutex);
            if (g_generation == generation)
            {
                g_worker_cancelled = true;
                g_route_state = P2P_SESSION_ROUTE_IDLE;
            }
            pthread_mutex_unlock(&g_session_router_mutex);
            hccast_p2p_session_reset_all();
            free(worker_args);
            return -1;
        }
    }

    ret = pthread_create(&tid, NULL, hccast_p2p_session_probe_thread, worker_args);
    if (ret != 0)
    {
        pthread_mutex_lock(&g_session_router_mutex);
        if (g_generation == generation)
        {
            g_worker_cancelled = true;
            g_worker_running = false;
            g_route_state = P2P_SESSION_ROUTE_IDLE;
        }
        pthread_mutex_unlock(&g_session_router_mutex);
        hccast_p2p_session_reset_all();
        free(worker_args);
        hccast_log(LL_ERROR, "Create P2P proto router thread failed\n");
        return -1;
    }

    {
        bool join_worker = false;

        pthread_mutex_lock(&g_session_router_mutex);
        if (g_generation == generation && g_route_state == P2P_SESSION_ROUTE_PROBING &&
            !g_worker_cancelled)
        {
            g_worker_running = true;
            g_worker_tid = tid;
        }
        else
        {
            join_worker = true;
        }
        pthread_mutex_unlock(&g_session_router_mutex);

        if (join_worker)
        {
            pthread_join(tid, NULL);
        }
    }
    return 0;
}

static void hccast_p2p_session_cancel_worker(void)
{
    pthread_t tid;
    bool join_worker = false;

    pthread_mutex_lock(&g_session_router_mutex);
    if (g_route_state != P2P_SESSION_ROUTE_IDLE || g_worker_running)
    {
        g_generation++;
        g_selected_proto = HCCAST_P2P_PROTO_UNKNOWN;
        g_route_state = P2P_SESSION_ROUTE_IDLE;
        g_worker_cancelled = true;
    }
    if (g_worker_running)
    {
        tid = g_worker_tid;
        join_worker = !pthread_equal(tid, pthread_self());
    }
    pthread_mutex_unlock(&g_session_router_mutex);

    if (join_worker)
    {
        pthread_join(tid, NULL);
    }
}

int hccast_wifi_mgr_p2p_session_register(const hccast_p2p_session_ops_t *ops)
{
    if (!ops || ops->proto <= HCCAST_P2P_PROTO_UNKNOWN || ops->proto >= HCCAST_P2P_PROTO_MAX)
    {
        return -1;
    }

    pthread_mutex_lock(&g_session_router_mutex);
    if (!g_session_registered[ops->proto] &&
        g_session_ops_count < sizeof(g_session_order) / sizeof(g_session_order[0]))
    {
        g_session_order[g_session_ops_count++] = ops->proto;
    }
    g_session_ops[ops->proto] = *ops;
    g_session_registered[ops->proto] = true;
    pthread_mutex_unlock(&g_session_router_mutex);

    return 0;
}

int hccast_wifi_mgr_p2p_session_unregister(hccast_p2p_proto_e proto)
{
    hccast_p2p_session_ops_t ops = {0};
    bool registered = false;
    size_t i;

    if (proto <= HCCAST_P2P_PROTO_UNKNOWN || proto >= HCCAST_P2P_PROTO_MAX)
    {
        return -1;
    }

    hccast_p2p_session_cancel_worker();

    pthread_mutex_lock(&g_session_router_mutex);
    if (g_session_registered[proto])
    {
        ops = g_session_ops[proto];
        registered = true;
    }
    memset(&g_session_ops[proto], 0, sizeof(g_session_ops[proto]));
    g_session_registered[proto] = false;

    for (i = 0; i < g_session_ops_count; i++)
    {
        if (g_session_order[i] == proto)
        {
            if (i + 1 < g_session_ops_count)
            {
                memmove(&g_session_order[i], &g_session_order[i + 1],
                        (g_session_ops_count - i - 1) * sizeof(g_session_order[0]));
            }
            g_session_order[--g_session_ops_count] = HCCAST_P2P_PROTO_UNKNOWN;
            break;
        }
    }
    pthread_mutex_unlock(&g_session_router_mutex);

    if (registered && ops.reset)
    {
        ops.reset(ops.user_data);
    }

    return 0;
}

int hccast_p2p_session_router_init(hccast_wifi_mgr_p2p_state_callback legacy_cb,
                                   hccast_wifi_mgr_p2p_transport_abort_callback transport_abort,
                                   void *transport_user_data)
{
    hccast_p2p_session_cancel_worker();

    pthread_mutex_lock(&g_session_router_mutex);
    g_legacy_state_cb = legacy_cb;
    g_transport_abort = transport_abort;
    g_transport_user_data = transport_user_data;
    g_selected_proto = HCCAST_P2P_PROTO_UNKNOWN;
    g_session = (hccast_p2p_session_info_t){0};
    g_route_state = P2P_SESSION_ROUTE_IDLE;
    g_generation++;
    g_worker_cancelled = false;
    pthread_mutex_unlock(&g_session_router_mutex);

    hccast_p2p_session_reset_all();
    return 0;
}

int hccast_p2p_session_router_deinit(void)
{
    hccast_p2p_session_ops_t ops[HCCAST_P2P_PROTO_MAX];
    size_t count;
    size_t i;

    hccast_p2p_session_cancel_worker();
    count = hccast_p2p_session_snapshot_ops(ops, sizeof(ops) / sizeof(ops[0]));

    pthread_mutex_lock(&g_session_router_mutex);
    g_generation++;
    g_legacy_state_cb = NULL;
    g_transport_abort = NULL;
    g_transport_user_data = NULL;
    g_selected_proto = HCCAST_P2P_PROTO_UNKNOWN;
    g_session = (hccast_p2p_session_info_t){0};
    g_route_state = P2P_SESSION_ROUTE_IDLE;
    g_worker_cancelled = true;
    memset(g_session_ops, 0, sizeof(g_session_ops));
    memset(g_session_registered, 0, sizeof(g_session_registered));
    memset(g_session_order, 0, sizeof(g_session_order));
    g_session_ops_count = 0;
    pthread_mutex_unlock(&g_session_router_mutex);

    for (i = 0; i < count; i++)
    {
        if (ops[i].reset)
        {
            ops[i].reset(ops[i].user_data);
        }
    }
    return 0;
}

int hccast_p2p_session_router_on_p2p_state(hccast_p2p_state_e state)
{
    hccast_wifi_mgr_p2p_state_callback legacy_cb;
    hccast_p2p_session_info_t session;
    int legacy_ret = 0;

    if (state == HCCAST_P2P_STATE_CONNECT_FAILED || state == HCCAST_P2P_STATE_DISCONNECTED)
    {
        hccast_p2p_session_cancel_worker();
        hccast_p2p_session_broadcast_state(state);
        hccast_p2p_session_reset_all();

        pthread_mutex_lock(&g_session_router_mutex);
        g_generation++;
        g_selected_proto = HCCAST_P2P_PROTO_UNKNOWN;
        g_session = (hccast_p2p_session_info_t){0};
        g_route_state = P2P_SESSION_ROUTE_IDLE;
        legacy_cb = g_legacy_state_cb;
        pthread_mutex_unlock(&g_session_router_mutex);

        if (legacy_cb)
        {
            return legacy_cb(state);
        }
        return 0;
    }

    hccast_p2p_session_broadcast_state(state);

    pthread_mutex_lock(&g_session_router_mutex);
    legacy_cb = g_legacy_state_cb;
    pthread_mutex_unlock(&g_session_router_mutex);

    if (legacy_cb)
    {
        legacy_ret = legacy_cb(state);
    }

    if (state == HCCAST_P2P_STATE_GOT_IP)
    {
        memset(&session, 0, sizeof(session));
        session.peer_ip = p2p_ctrl_get_device_ip();
        if (hccast_p2p_session_start_probe(&session) != 0 && legacy_cb)
        {
            hccast_log(LL_ERROR, "P2P proto router start failed\n");
        }
    }

    return legacy_ret;
}