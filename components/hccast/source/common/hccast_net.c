#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <ctype.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <sys/ioctl.h>
#include <netinet/in.h>
#include <net/if.h>
#include <net/if_arp.h>
#include <net/route.h>
#include <arpa/inet.h>
#ifdef __linux__
    #include <linux/if_vlan.h>
    #include <linux/sockios.h>
#else
    #include <net/net_device.h>
#endif
#include <fcntl.h>
#include <errno.h>
#include <sys/stat.h>
#include <hccast_log.h>
#include <hcuapi/wireless_priv.h>

#include "hccast_net.h"

static int hccast_net_mac_is_valid(const char *ifname)
{
    unsigned char mac[6];
    int i;

    if (!ifname)
        return 0;

    if (hccast_net_get_mac_by_ifname((char *)ifname, (char *)mac) != 0)
        return 0;

    for (i = 0; i < 6; i++) {
        if (mac[i] != 0)
            return 1;
    }
    return 0;
}

static int hccast_net_wait_mac_ready(const char *ifname, int timeout_ms)
{
    int elapsed = 0;
    const int poll_ms = 50;

    if (!ifname || timeout_ms <= 0)
        return -1;

    while (elapsed < timeout_ms) {
        if (hccast_net_mac_is_valid(ifname))
            return 0;
        usleep((useconds_t)poll_ms * 1000U);
        elapsed += poll_ms;
    }

    hccast_log(LL_ERROR, "%s: %s MAC not ready after %dms\n", __func__, ifname, timeout_ms);
    return -1;
}
int hccast_net_ifconfig(char *if_name, char *ip, char *mask, char *gw)
{
    struct sockaddr_in sin;
    struct ifreq ifr;
    struct rtentry rt;
    int sock;

    if (!if_name || !ip)
    {
        return -1;
    }

    snprintf(ifr.ifr_name, IFNAMSIZ, "%s", if_name);
    ifr.ifr_hwaddr.sa_family = ARPHRD_ETHER;

    sock = socket(AF_INET, SOCK_DGRAM, 0);
    if (sock < 0)
    {
        return -1;
    }

#ifdef HC_RTOS
    // set mask
    if (mask)
    {
        inet_pton(AF_INET, mask, &sin.sin_addr.s_addr);
        sin.sin_family = AF_INET;
        memcpy((char *)&ifr.ifr_netmask, (char *)&sin, sizeof(struct sockaddr));
        if (ioctl(sock, SIOCSIFNETMASK, &ifr) < 0)
        {
            perror("SIOCSIFNETMASK:");
        }
    }
#endif

    // set ip
    inet_pton(AF_INET, ip, &sin.sin_addr.s_addr);
    sin.sin_family = AF_INET;
    memcpy((char *)&ifr.ifr_addr, (char *)&sin, sizeof(struct sockaddr));
    if (ioctl(sock, SIOCSIFADDR, &ifr) < 0)
    {
        perror("SIOCSIFADDR:");
        close(sock);
        return -1;
    }

#ifndef HC_RTOS
    // set mask
    if (mask)
    {
        inet_pton(AF_INET, mask, &sin.sin_addr.s_addr);
        sin.sin_family = AF_INET;
        memcpy((char *)&ifr.ifr_netmask, (char *)&sin, sizeof(struct sockaddr));
        if (ioctl(sock, SIOCSIFNETMASK, &ifr) < 0)
        {
            perror("SIOCSIFNETMASK:");
        }
    }
#endif

    if (gw)
    {
        memset(&rt, 0, sizeof(struct rtentry));

        inet_pton(AF_INET, gw, &sin.sin_addr.s_addr);
        sin.sin_family = AF_INET;
        sin.sin_port = 0;

        memcpy(&rt.rt_gateway, &sin, sizeof(struct sockaddr_in));
        ((struct sockaddr_in *)&rt.rt_dst)->sin_family = AF_INET;
        ((struct sockaddr_in *)&rt.rt_genmask)->sin_family = AF_INET;
        rt.rt_flags = RTF_GATEWAY;
        rt.rt_dev = if_name;
        if (ioctl(sock, SIOCADDRT, &rt) < 0)
        {
            perror("SIOCADDRT:");
        }
    }

    close(sock);

    return 0;
}

int hccast_net_route_delete(char *if_name, char *gw)
{
    struct sockaddr_in sin;
    struct rtentry rt;
    int sock;

    if (!if_name || !gw)
    {
        return -1;
    }

    sock = socket(AF_INET, SOCK_DGRAM, 0);
    if (sock < 0)
    {
        return -1;
    }

    memset(&rt, 0, sizeof(struct rtentry));

    inet_pton(AF_INET, gw, &sin.sin_addr.s_addr);
    sin.sin_family = AF_INET;
    sin.sin_port = 0;

    memcpy(&rt.rt_gateway, &sin, sizeof(struct sockaddr_in));
    ((struct sockaddr_in *)&rt.rt_dst)->sin_family = AF_INET;
    ((struct sockaddr_in *)&rt.rt_genmask)->sin_family = AF_INET;
    rt.rt_flags = RTF_GATEWAY;
    rt.rt_dev = if_name;
    if (ioctl(sock, SIOCDELRT, &rt) < 0)
    {
        perror("SIOCADDRT:");
    }

    close(sock);
    return 0;
}

int hccast_net_get_mac(unsigned int wifi_model, char *mac)
{
    int fd;
    char mac_s[32] = {0};
    char path[128] = {0};
    char subs[4] = {0};
    int i;

    if (!mac)
    {
        return -1;
    }

    switch (wifi_model)
    {
    case HCCAST_NET_WIFI_8188FTV:
        strcat(path, "/var/lib/misc/RTL8188FTV.probe");
        break;
    case HCCAST_NET_WIFI_8811FTV:
        strcat(path, "/var/lib/misc/RTL8811FTV.probe");
        break;
    case HCCAST_NET_WIFI_8822CU:
        strcat(path, "/var/lib/misc/RTL8822CU.probe");
        break;
    default:
        return -1;
    }

    fd = open(path, O_RDONLY);
    if (fd < 0)
    {
        perror("Get MAC");
        return -1;
    }
    if (read(fd, mac_s, 20) <= 0)
    {
        perror("Read MAC");
        close(fd);
        return -1;
    }
    close(fd);

    subs[0] = mac_s[0];
    subs[1] = mac_s[1];
    mac[0] = (char)strtol(subs, NULL, 16);
    subs[0] = mac_s[3];
    subs[1] = mac_s[4];
    mac[1] = (char)strtol(subs, NULL, 16);
    subs[0] = mac_s[6];
    subs[1] = mac_s[7];
    mac[2] = (char)strtol(subs, NULL, 16);
    subs[0] = mac_s[9];
    subs[1] = mac_s[10];
    mac[3] = (char)strtol(subs, NULL, 16);
    subs[0] = mac_s[12];
    subs[1] = mac_s[13];
    mac[4] = (char)strtol(subs, NULL, 16);
    subs[0] = mac_s[15];
    subs[1] = mac_s[16];
    mac[5] = (char)strtol(subs, NULL, 16);

    return 0;
}

int hccast_net_get_if_flags(char *ifname)
{
    int ret;
    short if_flags;
    struct ifreq ifr;
    int sfd;
    short flags;

    if (!ifname)
    {
        return -1;
    }

    sfd = socket(AF_INET, SOCK_DGRAM, 0);

    memset(&ifr, 0, sizeof(ifr));
    strncpy(ifr.ifr_name, ifname, IFNAMSIZ);

    ret = ioctl(sfd, SIOCGIFFLAGS, &ifr);
    if (ret == -1 && errno == 19)
    {
        hccast_log(LL_ERROR, "Interface %s : No such device.\n", ifname);
        close(sfd);
        return ret;
    }

    if_flags = ifr.ifr_flags;
    close(sfd);

    return (if_flags & 0xFF);
}

int hccast_net_get_mac_by_ifname(char *ifname, char *mac)
{
    int fd, rtn;
    struct ifreq ifr;

    if(!ifname || !mac)
    {
        return -1;
    }

    fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (fd < 0)
    {
        hccast_log(LL_ERROR, "socket");
        return -1;
    }

    ifr.ifr_addr.sa_family = ARPHRD_ETHER;
    strncpy(ifr.ifr_name, (const char *)ifname, IFNAMSIZ - 1);

    if ((rtn = ioctl(fd, SIOCGIFHWADDR, &ifr)) != 0)
    {
        hccast_log(LL_ERROR, "SIOCSIFHWADDR");
    }

    if(!rtn)
    {
        memcpy(mac, (unsigned char *)ifr.ifr_hwaddr.sa_data, 6);
    }

    close(fd);

    return 0;
}

int hccast_net_set_mac_by_ifname(char *ifname, char *mac)
{
    int fd, rtn;
    struct ifreq ifr;

    if(!ifname || !mac)
    {
        return -1;
    }

    fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (fd < 0)
    {
        hccast_log(LL_ERROR, "socket");
        return -1;
    }

    ifr.ifr_addr.sa_family = ARPHRD_ETHER;
    strncpy(ifr.ifr_name, (const char *)ifname, IFNAMSIZ - 1);
    memcpy((unsigned char *)ifr.ifr_hwaddr.sa_data, mac, 6);

    if ((rtn = ioctl(fd, SIOCSIFHWADDR, &ifr)) != 0)
    {
        hccast_log(LL_ERROR, "SIOCSIFHWADDR");
    }

    close(fd);
    return rtn;
}

#ifdef __linux__
/*
* Set DNS server address for ifname.
* @param ifname: The name of the interface (hcrtos not support).
* @param dns: The DNS server address.
* @return: 0 on success, -1 on failure.
* @note: the impl only use for hclinux.
*/
int hccast_net_set_dns(char *ifname, char *dns)
{
    int fd;
    int ret;

    if (!dns)
    {
        return -1;
    }

    if ((fd = open("/etc/resolv.conf", O_RDWR | O_TRUNC | O_CREAT, 0775)) < 0)
    {
        perror("open error!");
        return -1;
    }
    else
    {
        char dns1[16] = {0};
        char dns2[16] = {0};
        char buf[64]  = {0};

        ret = sscanf(dns, "%s %s", dns1, dns2);
        if (0 == ret)
        {
            hccast_log(LL_ERROR, "dns format error!\n");
            close(fd);
            return -1;
        }
        else if (1 == ret)
        {
            sprintf(buf, "nameserver %s # %s \n", dns1, ifname);
            if (write(fd, buf, strlen(buf)) < 0)
            {
                hccast_log(LL_ERROR, "write error\n");
            }
        }
        else if (2 == ret)
        {
            sprintf(buf, "nameserver %s # %s\n", dns1, ifname);
            if (write(fd, buf, strlen(buf)) < 0)
            {
                hccast_log(LL_ERROR, "write error\n");
            }

            sprintf(buf, "nameserver %s # %s\n", dns2, ifname);
            if (write(fd, buf, strlen(buf)) < 0 )
            {
                hccast_log(LL_ERROR, "write error\n");
            }
        }
    }

    fsync(fd);
    close(fd);
    return 0;
}
#else
/*
* Set DNS server address for ifname.
* @param ifname: The name of the interface (hcrtos not support).
* @param dns: The DNS server address.
* @return: 0 on success, -1 on failure.
* @note: the impl only for hcrtos.
*/
int hccast_net_set_dns(char *ifname, char *dns)
{
    (void)ifname;
    int ret = -1;

    if (!dns)
    {
        return ret;
    }

    char dns1[16] = {0};
    char dns2[16] = {0};
    char buf[64]  = {0};

    ret = sscanf(dns, "%s %s", dns1, dns2);
    if (0 == ret)
    {
        hccast_log(LL_ERROR, "dns format error!\n");
        return -1;
    }
    else if (1 == ret)
    {
        struct in_addr addr;
        inet_aton(dns1, &addr);
        ret = NetIfDnsSetServer(1, &addr);
    }
    else if (2 == ret)
    {
        struct in_addr addr[2] = {0};
        inet_aton(dns1, &addr[0]);
        inet_aton(dns2, &addr[1]);
        ret = NetIfDnsSetServer(2, &addr[0]);
    }

    return ret;
}
#endif

int hccast_net_set_if_updown(const char *ifname, hccast_net_if_flag_e flag)
{
    struct ifreq ifr;
    int skfd;

    if (!ifname)
    {
        hccast_log(LL_ERROR, "%s: param error!\n", __func__);
        return -1;
    }

#if defined(BR2_PACKAGE_PREBUILTS_ATBM6132CU) && defined(BR2_PACKAGE_HCCAST_AIRP2P_SUPPORT)
    if (!strcmp(ifname, "p2p0") && flag == HCCAST_NET_IF_DOWN) {
        printf("p2p0 skip\n");
        return 0;
    }
#endif

    if ((skfd = socket(AF_INET, SOCK_DGRAM, 0)) < 0)
    {
        hccast_log(LL_ERROR, "%s: socket error!\n", __func__);
        return -1;
    }

    strncpy(ifr.ifr_name, ifname, IFNAMSIZ);

    if (ioctl(skfd, SIOCGIFFLAGS, &ifr) < 0)
    {
        hccast_log(LL_ERROR, "%s: ioctl SIOCSIFFLAGS\n", __func__);
        close(skfd);
        return -1;
    }

    if (flag == HCCAST_NET_IF_UP || flag == HCCAST_NET_IF_UP_ETH)
    {
        if (hccast_net_wait_mac_ready(ifname, 5000) != 0)
        {
            hccast_log(LL_ERROR, "%s: refuse IFF_UP on %s, MAC invalid\n", __func__, ifname);
            close(skfd);
            return -1;
        }
    }

    if (flag == HCCAST_NET_IF_UP)
    {
        ifr.ifr_flags |= IFF_UP | IFF_RUNNING;
    }
    else if (flag == HCCAST_NET_IF_DOWN)
    {
        ifr.ifr_flags &= ~(IFF_UP | IFF_RUNNING);
    }
    else if (flag == HCCAST_NET_IF_UP_ETH)
    {
        ifr.ifr_flags |= IFF_UP;
    }

    if (ioctl(skfd, SIOCSIFFLAGS, &ifr) < 0)
    {
        hccast_log(LL_ERROR, "%s: ioctl SIOCSIFFLAGS\n", __func__);
        close(skfd);
        return -1;
    }

    close(skfd);
    return 0;
}

int hccast_net_mac_filter(const char *ifname, int cmd)
{
#ifdef __HCRTOS__
    struct iw_driver_cfg cfg = { 0 };
    struct ifreq ifr = { 0 };
    int skfd;
    int ret;

    if (ifname == NULL || ifname[0] == '\0')
        return -1;

    skfd = socket(AF_INET, SOCK_DGRAM, 0);
    if (skfd < 0)
        return -1;

    cfg.cmd = IW_DRIVER_CFG_MAC_FILTER;
    cfg.u.mac_filter.cmd = cmd;

    strncpy(ifr.ifr_name, ifname, IFNAMSIZ - 1);
    ifr.ifr_data = (char *)&cfg;
    ret = ioctl(skfd, IW_PRIV_DRIVER_CFG, &ifr);
    close(skfd);
    if (ret < 0)
        hccast_log(LL_WARNING, "%s: ioctl driver_cfg mac_filter cmd=%d on %s failed\n",
                   __func__, cmd, ifname);
    return ret;
#else
    (void)ifname;
    (void)cmd;
    return -1;
#endif
}

int hccast_net_mac_filter_set_wide(const char *ifname)
{
    return hccast_net_mac_filter(ifname, IW_MAC_FILTER_SET_WIDE);
}

int hccast_net_mac_filter_cast_enter(const char *ifname)
{
    return hccast_net_mac_filter(ifname, IW_MAC_FILTER_CAST_ENTER);
}

int hccast_net_mac_filter_cast_leave(const char *ifname)
{
    return hccast_net_mac_filter(ifname, IW_MAC_FILTER_CAST_LEAVE);
}

int hccast_net_get_chip_temp(const char *ifname, int *degree)
{
#ifdef __HCRTOS__
    struct iw_driver_cfg cfg = { 0 };
    struct ifreq ifr = { 0 };
    int skfd;
    int ret;

    if (ifname == NULL || ifname[0] == '\0')
        return -1;

    skfd = socket(AF_INET, SOCK_DGRAM, 0);
    if (skfd < 0)
        return -1;

    cfg.cmd = IW_DRIVER_CFG_GET_TEMP;
    strncpy(ifr.ifr_name, ifname, IFNAMSIZ - 1);
    ifr.ifr_data = (char *)&cfg;
    ret = ioctl(skfd, IW_PRIV_DRIVER_CFG, &ifr);
    close(skfd);
    if (ret < 0) {
        hccast_log(LL_WARNING, "%s: ioctl driver_cfg get_temp on %s failed\n",
                   __func__, ifname);
        return ret;
    }
    if (degree)
        *degree = cfg.u.chip_temp.degree;
    return cfg.u.chip_temp.result;
#else
    (void)ifname;
    (void)degree;
    return -1;
#endif
}

int hccast_net_temp_control(const char *ifname, int cmd, int *enable)
{
#ifdef __HCRTOS__
    struct iw_driver_cfg cfg = { 0 };
    struct ifreq ifr = { 0 };
    int skfd;
    int ret;

    if (ifname == NULL || ifname[0] == '\0')
        return -1;

    skfd = socket(AF_INET, SOCK_DGRAM, 0);
    if (skfd < 0)
        return -1;

    cfg.cmd = IW_DRIVER_CFG_TEMP_CONTROL;
    cfg.u.temp_control.cmd = cmd;
    if (cmd == IW_TEMP_CONTROL_SET && enable)
        cfg.u.temp_control.enable = *enable;

    strncpy(ifr.ifr_name, ifname, IFNAMSIZ - 1);
    ifr.ifr_data = (char *)&cfg;
    ret = ioctl(skfd, IW_PRIV_DRIVER_CFG, &ifr);
    close(skfd);
    if (ret < 0) {
        hccast_log(LL_WARNING, "%s: ioctl driver_cfg temp_control cmd=%d on %s failed\n",
                   __func__, cmd, ifname);
        return ret;
    }
    if (enable)
        *enable = cfg.u.temp_control.enable;
    return cfg.u.temp_control.result;
#else
    (void)ifname;
    (void)cmd;
    (void)enable;
    return -1;
#endif
}

int hccast_net_temp_control_get(const char *ifname, int *enable)
{
    return hccast_net_temp_control(ifname, IW_TEMP_CONTROL_GET, enable);
}

int hccast_net_temp_control_set(const char *ifname, int enable)
{
    return hccast_net_temp_control(ifname, IW_TEMP_CONTROL_SET, &enable);
}

#if 0//def __HCRTOS__
#include <kernel/lib/console.h>

static int hccast_temp_cmd(int argc, char **argv)
{
    const char *ifname = "wlan0";
    int degree = 0;
    int ret;

    if (argc >= 2 && argv[1] && argv[1][0])
        ifname = argv[1];

    ret = hccast_net_get_chip_temp(ifname, &degree);
    printf("[hccast] ioctl GET_TEMP if=%s ret=%d temp=%d C\n", ifname, ret, degree);
    return ret;
}

CONSOLE_CMD(hccast_temp, NULL, hccast_temp_cmd, CONSOLE_CMD_MODE_SELF,
            "hccast_temp [ifname] - verify IW_DRIVER_CFG_GET_TEMP via hccast ioctl")

static int hccast_tempctrl_cmd(int argc, char **argv)
{
    const char *ifname = "wlan0";
    int enable = 0;
    int ret;

    if (argc >= 2 && argv[1] && argv[1][0] &&
        argv[1][0] != '0' && argv[1][0] != '1')
        ifname = argv[1];

    if (argc >= 2 && argv[1] && (argv[1][0] == '0' || argv[1][0] == '1') &&
        argv[1][1] == '\0') {
        enable = argv[1][0] - '0';
        if (argc >= 3 && argv[2] && argv[2][0])
            ifname = argv[2];
        ret = hccast_net_temp_control_set(ifname, enable);
        printf("[hccast] ioctl TEMP_CONTROL SET if=%s enable=%d ret=%d\n",
               ifname, enable, ret);
        return ret;
    }

    ret = hccast_net_temp_control_get(ifname, &enable);
    printf("[hccast] ioctl TEMP_CONTROL GET if=%s ret=%d enable=%d\n",
           ifname, ret, enable);
    return ret;
}

CONSOLE_CMD(hccast_tempctrl, NULL, hccast_tempctrl_cmd, CONSOLE_CMD_MODE_SELF,
            "hccast_tempctrl [0|1] [ifname] - get/set AIC temp_control via ioctl")
#endif
