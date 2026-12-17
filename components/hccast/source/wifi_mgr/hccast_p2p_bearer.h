#ifndef _HCCAST_P2P_BEARER_H_
#define _HCCAST_P2P_BEARER_H_

#include <stdbool.h>
#include "hccast_wifi_mgr.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum _hccast_p2p_bearer_owner_e_
{
    HCCAST_P2P_BEARER_OWNER_MIRACAST = 0,
    HCCAST_P2P_BEARER_OWNER_HCLINK,
    /* Compatibility holder for old hccast_wifi_mgr_p2p_* APIs; not a protocol owner. */
    HCCAST_P2P_BEARER_OWNER_WIFI_MGR_API_COMPAT,
    HCCAST_P2P_BEARER_OWNER_CTXSCREEN,
    HCCAST_P2P_BEARER_OWNER_MAX,
} hccast_p2p_bearer_owner_e;

int hccast_p2p_bearer_acquire(hccast_p2p_bearer_owner_e owner,
                               const hccast_wifi_p2p_param_t *p2p_param);
int hccast_p2p_bearer_release(hccast_p2p_bearer_owner_e owner);
int hccast_p2p_bearer_device_prepare(hccast_p2p_bearer_owner_e owner);
bool hccast_p2p_bearer_set_enable(hccast_p2p_bearer_owner_e owner, bool enable);
bool hccast_p2p_bearer_is_active(void);
int hccast_p2p_bearer_abort(void);

#ifdef __cplusplus
}
#endif

#endif