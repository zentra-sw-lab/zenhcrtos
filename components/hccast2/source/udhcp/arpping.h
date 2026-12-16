/*
 * arpping .h
 */

#ifndef ARPPING_H
#define ARPPING_H

#include <netinet/if_ether.h>
#include <net/if_arp.h>
#include <net/if.h>
#include <netinet/in.h>

/* function prototypes
 * reply_mac: optional, 6 bytes, filled when return 0 (addr used)
 */
int arpping(u_int32_t yiaddr, u_int32_t ip, unsigned char *arp, char *interface,
            unsigned char *reply_mac);

#endif
