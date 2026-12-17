#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <sys/socket.h>
#include <kernel/hexport.h>
#include <hccast/hccast_net.h>
#include <hccast/hccast_wifi_mgr.h>

/* Additional firmware imports used by ctxscreen.mod. */
HEXPORT_SYMBOL(accept);
HEXPORT_SYMBOL(bind);
HEXPORT_SYMBOL(fcntl);
HEXPORT_SYMBOL(getsockopt);
HEXPORT_SYMBOL(listen);
HEXPORT_SYMBOL(poll);
HEXPORT_SYMBOL(recv);
HEXPORT_SYMBOL(recvfrom);
HEXPORT_SYMBOL(send);
HEXPORT_SYMBOL(sendto);
HEXPORT_SYMBOL(setsockopt);
HEXPORT_SYMBOL(socket);
HEXPORT_SYMBOL(pthread_mutex_destroy);
HEXPORT_SYMBOL(pthread_mutex_init);

HEXPORT_SYMBOL(hccast_net_set_if_updown);
HEXPORT_SYMBOL(hccast_wifi_mgr_get_current_freq_p2p);
HEXPORT_SYMBOL(hccast_wifi_mgr_get_p2p_ifname);
HEXPORT_SYMBOL(hccast_wifi_mgr_init);
HEXPORT_SYMBOL(hccast_wifi_mgr_p2p_get_group_list);
HEXPORT_SYMBOL(hccast_wifi_mgr_p2p_get_ip);
HEXPORT_SYMBOL(hccast_wifi_mgr_p2p_restore_group_list);
HEXPORT_SYMBOL(hccast_wifi_mgr_p2p_send_cmd);
HEXPORT_SYMBOL(hccast_wifi_mgr_p2p_set_connect_method);
HEXPORT_SYMBOL(hccast_wifi_mgr_receiver_listen);
HEXPORT_SYMBOL(hccast_wifi_mgr_receiver_start);
HEXPORT_SYMBOL(hccast_wifi_mgr_receiver_stop);
HEXPORT_SYMBOL(hccast_wifi_mgr_set_wifi_model);
HEXPORT_SYMBOL(hccast_wifi_wpa_start_p2p_only);
HEXPORT_SYMBOL(hccast_wifi_wpa_stop);
