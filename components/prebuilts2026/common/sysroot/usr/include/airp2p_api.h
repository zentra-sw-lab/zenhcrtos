#ifndef _HC_AIRP2P_API_H_
#define _HC_AIRP2P_API_H_

typedef struct
{
    int (*airp2p_netutils_init)(void);
    void (*airp2p_netutils_cleanup)(void);
    int (*airp2p_set_monitor_mode)(const char *ifname);
    int (*airp2p_set_managed_mode)(const char *ifname);
    int (*airp2p_set_channel)(const char *ifname, int channel);
} airp2p_wifi_func;

int airp2p_set_wifi_func(airp2p_wifi_func *wifi_func);

int airp2p_start(char *intf_name, int chan_num);
int airp2p_stop(void);
int airp2p_channel_set(int channel);
int airp2p_country_code_get(char *dev, char *cn, int en_bc_req);

#endif
