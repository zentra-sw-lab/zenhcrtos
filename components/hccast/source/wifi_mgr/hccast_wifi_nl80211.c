#if (defined(WIFI_AIC8800D_SUPPORT) || defined(WIFI_SWT6621S_SUPPORT)) && defined(HC_RTOS)
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <unistd.h>

#include <netlink/netlink.h>
#include <netlink/genl/genl.h>
#include <netlink/genl/ctrl.h>
#include <netlink/msg.h>
#include <netlink/attr.h>
#include <uapi/linux/nl80211.h>
#include <net/if.h>
#include <hccast_net.h>

#include "hccast_wifi_mgr.h"
#include "hccast_wifi_nl80211.h"

extern int iw_main(int argc, char **argv);
/*
 * Initialize nl80211 socket
 * Must be called before using set_monitor_mode or set_channel
 */
int hccast_nl80211_socket_init(void)
{
    return 0;
}

/*
 * Cleanup nl80211 socket
 */
void hccast_nl80211_socket_cleanup(void)
{

}

int hccast_nl80211_set_monitor_mode(const char *ifname)
{

	char *argv[20];
    int i = 0;
    argv[i++] = "iw";
    argv[i++] = "dev";
    argv[i++] = ifname;
    argv[i++] = "set";
    if (HCCAST_NET_WIFI_SWT6621S == hccast_wifi_mgr_get_wifi_model()) {
        argv[i++] = "monitor";
        argv[i++] = "active";
    } else {
        argv[i++] = "type";
        argv[i++] = "monitor";
    }
	return iw_main(i, argv);
}

int hccast_nl80211_set_channel(const char *ifname, int channel)
{
    char *argv[20];
	char channel_str[10];
	sprintf(channel_str, "%d", channel);
	//printf("set channel to %s\n", channel_str);
	int i = 0;
	argv[i++] = "iw";
	argv[i++] = "dev";
	argv[i++] = ifname;
	argv[i++] = "set";
	argv[i++] = "channel";
	argv[i++] = channel_str;
	return iw_main(i, argv);
}

int hccast_nl80211_set_managed_mode(const char *ifname)
{
    char *argv[20];
    int i = 0;
    argv[i++] = "iw";
    argv[i++] = "dev";
    argv[i++] = ifname;
    argv[i++] = "set";
    argv[i++] = "type";
    argv[i++] = "managed";
    return iw_main(i, argv);
}
#endif
