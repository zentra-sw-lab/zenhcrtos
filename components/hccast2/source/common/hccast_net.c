#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <ctype.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <sys/ioctl.h>
#include <sys/time.h>
#include <netinet/in.h>
#include <netinet/if_ether.h>
#include <net/if.h>
#include <net/if_arp.h>
#include <net/route.h>
#include <arpa/inet.h>
#ifdef __linux__
    #include <linux/if_vlan.h>
    #include <linux/sockios.h>
    #include <features.h>
#if __GLIBC__ >= 2 && __GLIBC_MINOR__ >= 1
    #include <netpacket/packet.h>
#else
    #include <linux/if_packet.h>
#endif
#else
    #include <net/net_device.h>
    #include <netpacket/packet.h>
#endif
#include <fcntl.h>
#include <errno.h>
#include <sys/stat.h>
#include <hccast_log.h>
#include <hccast_dhcpd.h>
#include <hcuapi/wireless_priv.h>

#include "hccast_net.h"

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

#ifndef HCCAST_NET_ARP_TIMEOUT_MS
#define HCCAST_NET_ARP_TIMEOUT_MS  300
#endif

#ifndef HCCAST_NET_ARP_RETRY
#define HCCAST_NET_ARP_RETRY  3
#endif

static int hccast_net_arp_probe(const char *ifname, unsigned int ip, unsigned char mac[6])
{
    int s = -1;
    int ifindex = 0;
    int ret = -1;
    int retry;
    unsigned char our_mac[6] = {0};
    unsigned int our_ip = 0;
    struct ifreq ifr;
    struct sockaddr_in *our_addr;
    struct sockaddr_ll dest;
    struct ether_arp arp;
    struct ether_arp reply;
    fd_set fdset;
    struct timeval tv, now, end;
    ssize_t n;

    s = socket(AF_INET, SOCK_DGRAM, 0);
    if (s < 0)
    {
        hccast_log(LL_ERROR, "ip_to_mac: socket failed: %s\n", strerror(errno));
        return -1;
    }

    memset(&ifr, 0, sizeof(ifr));
    strncpy(ifr.ifr_name, ifname, IFNAMSIZ - 1);
    ifr.ifr_addr.sa_family = AF_INET;
    if (ioctl(s, SIOCGIFADDR, &ifr) < 0)
    {
        hccast_log(LL_WARNING, "ip_to_mac: SIOCGIFADDR(%s) failed: %s\n", ifname, strerror(errno));
        close(s);
        return -1;
    }
    our_addr = (struct sockaddr_in *)&ifr.ifr_addr;
    our_ip = our_addr->sin_addr.s_addr;

    if (ioctl(s, SIOCGIFINDEX, &ifr) < 0)
    {
        hccast_log(LL_WARNING, "ip_to_mac: SIOCGIFINDEX(%s) failed: %s\n", ifname, strerror(errno));
        close(s);
        return -1;
    }
    ifindex = ifr.ifr_ifindex;

    if (ioctl(s, SIOCGIFHWADDR, &ifr) < 0)
    {
        hccast_log(LL_WARNING, "ip_to_mac: SIOCGIFHWADDR(%s) failed: %s\n", ifname, strerror(errno));
        close(s);
        return -1;
    }
    memcpy(our_mac, ifr.ifr_hwaddr.sa_data, 6);
    close(s);

    s = socket(PF_PACKET, SOCK_DGRAM, htons(ETH_P_ARP));
    if (s < 0)
    {
        hccast_log(LL_ERROR, "ip_to_mac: PF_PACKET socket failed: %s\n", strerror(errno));
        return -1;
    }

    memset(&dest, 0, sizeof(dest));
    dest.sll_family = AF_PACKET;
    dest.sll_protocol = htons(ETH_P_ARP);
    dest.sll_ifindex = ifindex;
    dest.sll_hatype = ARPHRD_ETHER;
    dest.sll_halen = 6;
    if (bind(s, (struct sockaddr *)&dest, sizeof(dest)) < 0)
    {
        hccast_log(LL_ERROR, "ip_to_mac: bind failed: %s\n", strerror(errno));
        close(s);
        return -1;
    }

    memset(&arp, 0, sizeof(arp));
    arp.arp_hrd = htons(ARPHRD_ETHER);
    arp.arp_pro = htons(ETH_P_IP);
    arp.arp_hln = 6;
    arp.arp_pln = 4;
    arp.arp_op = htons(ARPOP_REQUEST);
    memcpy(arp.arp_sha, our_mac, 6);
    memcpy(arp.arp_spa, &our_ip, 4);
    memcpy(arp.arp_tpa, &ip, 4);

    for (retry = 0; retry < HCCAST_NET_ARP_RETRY && ret != 0; retry++)
    {
        memset(dest.sll_addr, 0xff, 6);
        if (sendto(s, &arp, sizeof(arp), 0, (struct sockaddr *)&dest, sizeof(dest)) < 0)
        {
            hccast_log(LL_ERROR, "ip_to_mac: sendto failed: %s\n", strerror(errno));
            close(s);
            return -1;
        }

        gettimeofday(&end, NULL);
        end.tv_usec += HCCAST_NET_ARP_TIMEOUT_MS * 1000;
        if (end.tv_usec >= 1000000)
        {
            end.tv_sec += end.tv_usec / 1000000;
            end.tv_usec %= 1000000;
        }

        while (1)
        {
            gettimeofday(&now, NULL);
            if (now.tv_sec > end.tv_sec ||
                (now.tv_sec == end.tv_sec && now.tv_usec >= end.tv_usec))
                break;

            tv.tv_sec = end.tv_sec - now.tv_sec;
            tv.tv_usec = end.tv_usec - now.tv_usec;
            if (tv.tv_usec < 0)
            {
                tv.tv_sec--;
                tv.tv_usec += 1000000;
            }

            FD_ZERO(&fdset);
            FD_SET(s, &fdset);
            if (select(s + 1, &fdset, NULL, NULL, &tv) < 0)
            {
                if (errno == EINTR)
                    continue;
                hccast_log(LL_ERROR, "ip_to_mac: select failed: %s\n", strerror(errno));
                close(s);
                return -1;
            }

            if (!FD_ISSET(s, &fdset))
                continue;

            n = recv(s, &reply, sizeof(reply), 0);
            if (n < (ssize_t)sizeof(struct ether_arp))
                continue;

            if (reply.arp_op == htons(ARPOP_REPLY) &&
                memcmp(reply.arp_spa, &ip, 4) == 0)
            {
                memcpy(mac, reply.arp_sha, 6);
                ret = 0;
                break;
            }
        }
    }

    close(s);
    return ret;
}

int hccast_net_ip_to_mac(const char *ifname, const char *ip_str, unsigned char mac[6])
{
    struct in_addr addr;

    if (!ifname || !ifname[0] || !mac || !ip_str || !ip_str[0])
        return -1;

    if (inet_aton(ip_str, &addr) == 0 || addr.s_addr == 0)
    {
        hccast_log(LL_ERROR, "ip_to_mac: invalid ip %s\n", ip_str);
        return -1;
    }

    if (udhcpd_get_mac_by_ip(ip_str, mac) == 0)
    {
        hccast_log(LL_NOTICE, "ip_to_mac: lease hit %s -> %02X:%02X:%02X:%02X:%02X:%02X\n",
                   ip_str, mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
        return 0;
    }

    if (hccast_net_arp_probe(ifname, addr.s_addr, mac) == 0)
        return 0;

    hccast_log(LL_WARNING, "ip_to_mac: no ARP reply for %s on %s\n", ip_str, ifname);
    return -1;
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
