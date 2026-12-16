/*
 * Operations on the network namespace
 */
#ifndef __NET_NET_NAMESPACE_H
#define __NET_NET_NAMESPACE_H

struct net {
};

typedef struct possible_net_t {
}possible_net_t;


#define sock_net(skb) NULL
#define net_eq(a, b) 1

#endif /* __NET_NET_NAMESPACE_H */
