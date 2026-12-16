/*
 * arpping.c
 *
 * Mostly stolen from: dhcpcd - DHCP client daemon
 * by Yoichi Hariguchi <yoichi@fore.com>
 *
 * Updated to AF_PACKET/SOCK_DGRAM (BusyBox udhcp style) so it works
 * on both Linux and HC_RTOS (no SOCK_PACKET).
 */

#include <sys/types.h>
#include <sys/time.h>
#include <sys/socket.h>
#include <netinet/if_ether.h>
#include <net/if_arp.h>
#include <net/if.h>
#include <netinet/in.h>
#ifndef HC_RTOS
#include <features.h>
#endif
#if __GLIBC__ >= 2 && __GLIBC_MINOR__ >= 1
#include <netpacket/packet.h>
#else
#ifdef HC_RTOS
#include <netpacket/packet.h>
#else
#include <linux/if_packet.h>
#endif
#endif
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>

#include "dhcpd.h"
#include "debug.h"
#include "arpping.h"
#include "socket.h"

#ifndef ARP_TIMEOUT_MS
#define ARP_TIMEOUT_MS  300
#endif

/* args:    yiaddr - what IP to ping
 *      ip - our ip
 *      mac - our arp address
 *      interface - interface to use
 *      reply_mac - optional, filled with sender MAC when occupied
 * retn:    1 addr free
 *      0 addr used
 *      -1 error
 */
int arpping(u_int32_t yiaddr, u_int32_t ip, unsigned char *mac, char *interface,
            unsigned char *reply_mac)
{
    int timeout_ms = ARP_TIMEOUT_MS;
    int s;
    int rv = 1;
    int ifindex = 0;
    struct sockaddr_ll dest;
    struct ether_arp arp;
    struct ether_arp reply;
    fd_set fdset;
    struct timeval tv, now, end;
    ssize_t n;

    if (read_interface(interface, &ifindex, NULL, mac) < 0)
    {
        LOG(LOG_ERR, "arpping: could not get ifindex for %s", interface);
        return -1;
    }

    if ((s = socket(PF_PACKET, SOCK_DGRAM, htons(ETH_P_ARP))) == -1)
    {
        LOG(LOG_ERR, "Could not open raw socket: %s", strerror(errno));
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
        LOG(LOG_ERR, "arpping bind failed: %s", strerror(errno));
        close(s);
        return -1;
    }

    memset(&arp, 0, sizeof(arp));
    arp.arp_hrd = htons(ARPHRD_ETHER);
    arp.arp_pro = htons(ETH_P_IP);
    arp.arp_hln = 6;
    arp.arp_pln = 4;
    arp.arp_op = htons(ARPOP_REQUEST);
    memcpy(arp.arp_sha, mac, 6);
    memcpy(arp.arp_spa, &ip, 4);
    memcpy(arp.arp_tpa, &yiaddr, 4);

    memset(dest.sll_addr, 0xff, 6);
    if (sendto(s, &arp, sizeof(arp), 0, (struct sockaddr *)&dest, sizeof(dest)) < 0)
    {
        LOG(LOG_ERR, "arpping sendto failed: %s", strerror(errno));
        close(s);
        return -1;
    }

    gettimeofday(&end, NULL);
    end.tv_usec += timeout_ms * 1000;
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
            DEBUG(LOG_ERR, "Error on ARPING request: %s", strerror(errno));
            close(s);
            return -1;
        }

        if (!FD_ISSET(s, &fdset))
            continue;

        n = recv(s, &reply, sizeof(reply), 0);
        if (n < (ssize_t)sizeof(struct arphdr))
            continue;

        if (reply.arp_op == htons(ARPOP_REPLY) &&
            memcmp(reply.arp_spa, &yiaddr, 4) == 0)
        {
            DEBUG(LOG_INFO, "Valid arp reply received for this address");
            if (reply_mac)
                memcpy(reply_mac, reply.arp_sha, 6);
            rv = 0;
            break;
        }
    }

    close(s);
    DEBUG(LOG_INFO, "%salid arp replies for this address", rv ? "No v" : "V");
    return rv;
}
