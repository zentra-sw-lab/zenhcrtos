#ifndef _HCCAST_P2P_SESSION_ROUTER_H_
#define _HCCAST_P2P_SESSION_ROUTER_H_

#include "hccast_wifi_mgr.h"

#ifdef __cplusplus
extern "C" {
#endif

int hccast_p2p_session_router_init(hccast_wifi_mgr_p2p_state_callback legacy_cb,
                                   hccast_wifi_mgr_p2p_transport_abort_callback transport_abort,
                                   void *transport_user_data);
int hccast_p2p_session_router_deinit(void);
int hccast_p2p_session_router_on_p2p_state(hccast_p2p_state_e state);

#ifdef __cplusplus
}
#endif

#endif