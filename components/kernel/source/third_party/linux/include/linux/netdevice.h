#ifndef _LINUX_NETDEVICE_H
#define _LINUX_NETDEVICE_H

#include <limits.h>
#include <linux/types.h>
#include <linux/bug.h>
#include <linux/list.h>
#include <linux/bitops.h>
#include <linux/skbuff.h>
#include <linux/slab.h>
#include <net/iw_handler.h>
#include <kernel/elog.h>
#include <kernel/io.h>
#include <net/net_namespace.h>
#include <linux/ethtool.h>
#include <linux/notifier.h>
#include <linux/if_ether.h>
#include <linux/byteorder/generic.h>

enum netdev_state_t {
	__LINK_STATE_START,
	__LINK_STATE_PRESENT,
	__LINK_STATE_NOCARRIER,
	__LINK_STATE_LINKWATCH_PENDING,
	__LINK_STATE_DORMANT,
};

/*
 * Network interface message level settings
 */

enum {
	NETIF_MSG_DRV		= 0x0001,
	NETIF_MSG_PROBE		= 0x0002,
	NETIF_MSG_LINK		= 0x0004,
	NETIF_MSG_TIMER		= 0x0008,
	NETIF_MSG_IFDOWN	= 0x0010,
	NETIF_MSG_IFUP		= 0x0020,
	NETIF_MSG_RX_ERR	= 0x0040,
	NETIF_MSG_TX_ERR	= 0x0080,
	NETIF_MSG_TX_QUEUED	= 0x0100,
	NETIF_MSG_INTR		= 0x0200,
	NETIF_MSG_TX_DONE	= 0x0400,
	NETIF_MSG_RX_STATUS	= 0x0800,
	NETIF_MSG_PKTDATA	= 0x1000,
	NETIF_MSG_HW		= 0x2000,
	NETIF_MSG_WOL		= 0x4000,
};

#define netif_msg_drv(p)	((p)->msg_enable & NETIF_MSG_DRV)
#define netif_msg_probe(p)	((p)->msg_enable & NETIF_MSG_PROBE)
#define netif_msg_link(p)	((p)->msg_enable & NETIF_MSG_LINK)
#define netif_msg_timer(p)	((p)->msg_enable & NETIF_MSG_TIMER)
#define netif_msg_ifdown(p)	((p)->msg_enable & NETIF_MSG_IFDOWN)
#define netif_msg_ifup(p)	((p)->msg_enable & NETIF_MSG_IFUP)
#define netif_msg_rx_err(p)	((p)->msg_enable & NETIF_MSG_RX_ERR)
#define netif_msg_tx_err(p)	((p)->msg_enable & NETIF_MSG_TX_ERR)
#define netif_msg_tx_queued(p)	((p)->msg_enable & NETIF_MSG_TX_QUEUED)
#define netif_msg_intr(p)	((p)->msg_enable & NETIF_MSG_INTR)
#define netif_msg_tx_done(p)	((p)->msg_enable & NETIF_MSG_TX_DONE)
#define netif_msg_rx_status(p)	((p)->msg_enable & NETIF_MSG_RX_STATUS)
#define netif_msg_pktdata(p)	((p)->msg_enable & NETIF_MSG_PKTDATA)
#define netif_msg_hw(p)		((p)->msg_enable & NETIF_MSG_HW)
#define netif_msg_wol(p)	((p)->msg_enable & NETIF_MSG_WOL)

/* Driver transmit return codes */
#define NETDEV_TX_MASK		0xf0

enum netdev_tx {
	__NETDEV_TX_MIN	 = INT_MIN,	/* make sure enum is signed */
	NETDEV_TX_OK	 = 0x00,	/* driver took care of packet */
	NETDEV_TX_BUSY	 = 0x10,	/* driver tx path was busy*/
	NETDEV_TX_LOCKED = 0x20,	/* driver tx lock was already taken */
};
typedef enum netdev_tx netdev_tx_t;

/**
 * enum net_device_priv_flags - &struct net_device priv_flags
 *
 * These are the &struct net_device, they are only set internally
 * by drivers and used in the kernel. These flags are invisible to
 * userspace, this means that the order of these flags can change
 * during any kernel release.
 *
 * You should have a pretty good reason to be extending these flags.
 *
 * @IFF_802_1Q_VLAN: 802.1Q VLAN device
 * @IFF_EBRIDGE: Ethernet bridging device
 * @IFF_BONDING: bonding master or slave
 * @IFF_ISATAP: ISATAP interface (RFC4214)
 * @IFF_WAN_HDLC: WAN HDLC device
 * @IFF_XMIT_DST_RELEASE: dev_hard_start_xmit() is allowed to
 *	release skb->dst
 * @IFF_DONT_BRIDGE: disallow bridging this ether dev
 * @IFF_DISABLE_NETPOLL: disable netpoll at run-time
 * @IFF_MACVLAN_PORT: device used as macvlan port
 * @IFF_BRIDGE_PORT: device used as bridge port
 * @IFF_OVS_DATAPATH: device used as Open vSwitch datapath port
 * @IFF_TX_SKB_SHARING: The interface supports sharing skbs on transmit
 * @IFF_UNICAST_FLT: Supports unicast filtering
 * @IFF_TEAM_PORT: device used as team port
 * @IFF_SUPP_NOFCS: device supports sending custom FCS
 * @IFF_LIVE_ADDR_CHANGE: device supports hardware address
 *	change when it's running
 * @IFF_MACVLAN: Macvlan device
 * @IFF_L3MDEV_MASTER: device is an L3 master device
 * @IFF_NO_QUEUE: device can run without qdisc attached
 * @IFF_OPENVSWITCH: device is a Open vSwitch master
 * @IFF_L3MDEV_SLAVE: device is enslaved to an L3 master device
 */
enum netdev_priv_flags {
	IFF_802_1Q_VLAN			= 1<<0,
	IFF_EBRIDGE			= 1<<1,
	IFF_BONDING			= 1<<2,
	IFF_ISATAP			= 1<<3,
	IFF_WAN_HDLC			= 1<<4,
	IFF_XMIT_DST_RELEASE		= 1<<5,
	IFF_DONT_BRIDGE			= 1<<6,
	IFF_DISABLE_NETPOLL		= 1<<7,
	IFF_MACVLAN_PORT		= 1<<8,
	IFF_BRIDGE_PORT			= 1<<9,
	IFF_OVS_DATAPATH		= 1<<10,
	IFF_TX_SKB_SHARING		= 1<<11,
	IFF_UNICAST_FLT			= 1<<12,
	IFF_TEAM_PORT			= 1<<13,
	IFF_SUPP_NOFCS			= 1<<14,
	IFF_LIVE_ADDR_CHANGE		= 1<<15,
	IFF_MACVLAN			= 1<<16,
	IFF_XMIT_DST_RELEASE_PERM	= 1<<17,
	IFF_IPVLAN_MASTER		= 1<<18,
	IFF_IPVLAN_SLAVE		= 1<<19,
	IFF_L3MDEV_MASTER		= 1<<20,
	IFF_NO_QUEUE			= 1<<21,
	IFF_OPENVSWITCH			= 1<<22,
	IFF_L3MDEV_SLAVE		= 1<<23,
};

#define IFF_802_1Q_VLAN			IFF_802_1Q_VLAN
#define IFF_EBRIDGE			IFF_EBRIDGE
#define IFF_BONDING			IFF_BONDING
#define IFF_ISATAP			IFF_ISATAP
#define IFF_WAN_HDLC			IFF_WAN_HDLC
#define IFF_XMIT_DST_RELEASE		IFF_XMIT_DST_RELEASE
#define IFF_DONT_BRIDGE			IFF_DONT_BRIDGE
#define IFF_DISABLE_NETPOLL		IFF_DISABLE_NETPOLL
#define IFF_MACVLAN_PORT		IFF_MACVLAN_PORT
#define IFF_BRIDGE_PORT			IFF_BRIDGE_PORT
#define IFF_OVS_DATAPATH		IFF_OVS_DATAPATH
#define IFF_TX_SKB_SHARING		IFF_TX_SKB_SHARING
#define IFF_UNICAST_FLT			IFF_UNICAST_FLT
#define IFF_TEAM_PORT			IFF_TEAM_PORT
#define IFF_SUPP_NOFCS			IFF_SUPP_NOFCS
#define IFF_LIVE_ADDR_CHANGE		IFF_LIVE_ADDR_CHANGE
#define IFF_MACVLAN			IFF_MACVLAN
#define IFF_XMIT_DST_RELEASE_PERM	IFF_XMIT_DST_RELEASE_PERM
#define IFF_IPVLAN_MASTER		IFF_IPVLAN_MASTER
#define IFF_IPVLAN_SLAVE		IFF_IPVLAN_SLAVE
#define IFF_L3MDEV_MASTER		IFF_L3MDEV_MASTER
#define IFF_NO_QUEUE			IFF_NO_QUEUE
#define IFF_OPENVSWITCH			IFF_OPENVSWITCH
#define IFF_L3MDEV_SLAVE		IFF_L3MDEV_SLAVE


struct net_device_stats {
	unsigned long	rx_packets;
	unsigned long	tx_packets;
	unsigned long	rx_bytes;
	unsigned long	tx_bytes;
	unsigned long	rx_errors;
	unsigned long	tx_errors;
	unsigned long	rx_dropped;
	unsigned long	tx_dropped;
	unsigned long	multicast;
	unsigned long	collisions;
	unsigned long	rx_length_errors;
	unsigned long	rx_over_errors;
	unsigned long	rx_crc_errors;
	unsigned long	rx_frame_errors;
	unsigned long	rx_fifo_errors;
	unsigned long	rx_missed_errors;
	unsigned long	tx_aborted_errors;
	unsigned long	tx_carrier_errors;
	unsigned long	tx_fifo_errors;
	unsigned long	tx_heartbeat_errors;
	unsigned long	tx_window_errors;
	unsigned long	rx_compressed;
	unsigned long	tx_compressed;
};

enum {
	NAPI_STATE_SCHED,	/* Poll is scheduled */
	NAPI_STATE_DISABLE,	/* Disable pending */
	NAPI_STATE_NPSVC,	/* Netpoll - don't dequeue from poll_list */
	NAPI_STATE_HASHED,	/* In NAPI hash */
};

/* Backlog congestion levels */
#define NET_RX_SUCCESS		0	/* keep 'em coming, baby */
#define NET_RX_DROP		1	/* packet dropped */

struct net_device;
struct netif;

struct net_device_ops {
	int			(*ndo_init)(struct net_device *dev);
	void			(*ndo_uninit)(struct net_device *dev);
	int			(*ndo_open)(struct net_device *dev);
	int			(*ndo_stop)(struct net_device *dev);
	void			(*ndo_set_rx_mode)(struct net_device *dev);
	netdev_tx_t		(*ndo_start_xmit) (struct sk_buff *skb,
						   struct net_device *dev);
	int			(*ndo_do_ioctl)(struct net_device *dev,
					        struct ifreq *ifr, int cmd);
	int			(*ndo_set_mac_address)(struct net_device *dev,
						       void *addr);
};

struct netdev_hw_addr_list {
	struct list_head list;
	int count;
};

struct net_device {
	char                    name[IFNAMSIZ];
	struct netif		*netif;
	unsigned char		dev_addr[32];
	unsigned char		addr_len;
	const struct iw_handler_def *   wireless_handlers;
	const struct net_device_ops *netdev_ops;
	struct net_device_stats stats;
	unsigned long		state;
	unsigned int		flags;
	unsigned int		mtu;
	struct list_head	napi_list;
	void			*rx_handler_data;
	netdev_features_t	features;
	netdev_features_t	hw_features;
	int			watchdog_timeo;
	unsigned short		type;
	struct phy_device *phydev;

	unsigned short		hard_header_len;

	int                     ifindex;
	struct wireless_dev     *ieee80211_ptr;

	unsigned int            priv_flags;
	void (*destructor)(struct net_device *dev);
	const struct ethtool_ops *ethtool_ops;
    enum { NETREG_UNINITIALIZED=0,
        NETREG_REGISTERED,   /* completed register_netdevice */
        NETREG_UNREGISTERING,    /* called unregister_netdevice */
        NETREG_UNREGISTERED, /* completed unregister todo */
        NETREG_RELEASED,     /* called free_netdev */
        NETREG_DUMMY,        /* dummy device for NAPI poll */
    } reg_state:8;

#ifndef MAX_ADDR_LEN
#define MAX_ADDR_LEN    32
#endif
    unsigned char       perm_addr[MAX_ADDR_LEN];
	unsigned short		needed_headroom;
	unsigned short		needed_tailroom;
};

#define SET_NETDEV_DEV(net, pdev)

struct napi_struct {
	struct list_head	poll_list;

	unsigned long		state;
	int			weight;
	int			(*poll)(struct napi_struct *, int);
	struct net_device	*dev;
	struct list_head	dev_list;
};

struct softnet_data {
	struct list_head	poll_list;
};

void __napi_schedule(struct napi_struct *n);
static inline bool napi_disable_pending(struct napi_struct *n)
{
	return test_bit(NAPI_STATE_DISABLE, &n->state);
}

/**
 *	napi_schedule_prep - check if napi can be scheduled
 *	@n: napi context
 *
 * Test if NAPI routine is already running, and if not mark
 * it as running.  This is used as a condition variable
 * insure only one NAPI poll instance runs.  We also make
 * sure there is no pending NAPI disable.
 */
static inline bool napi_schedule_prep(struct napi_struct *n)
{
	return !napi_disable_pending(n) &&
		!test_and_set_bit(NAPI_STATE_SCHED, &n->state);
}

static inline void napi_schedule(struct napi_struct *n)
{
	if (napi_schedule_prep(n))
		__napi_schedule(n);
}

void napi_complete_done(struct napi_struct *n, int work_done);
/**
 *	napi_complete - NAPI processing complete
 *	@n: napi context
 *
 * Mark NAPI processing as complete.
 * Consider using napi_complete_done() instead.
 */
static inline void napi_complete(struct napi_struct *n)
{
	return napi_complete_done(n, 0);
}

/**
 *	napi_disable - prevent NAPI from scheduling
 *	@n: napi context
 *
 * Stop NAPI from being scheduled on this context.
 * Waits till any outstanding processing completes.
 */
void napi_disable(struct napi_struct *n);

/**
 *	napi_enable - enable NAPI scheduling
 *	@n: napi context
 *
 * Resume NAPI from being scheduled on this context.
 * Must be paired with napi_disable.
 */
static inline void napi_enable(struct napi_struct *n)
{
	BUG_ON(!test_bit(NAPI_STATE_SCHED, &n->state));
	smp_llsc_mb();
	clear_bit(NAPI_STATE_SCHED, &n->state);
	clear_bit(NAPI_STATE_NPSVC, &n->state);
}

static inline bool netif_running(const struct net_device *dev)
{
	return test_bit(__LINK_STATE_START, &dev->state);
}

static inline bool netif_device_present(struct net_device *dev)
{
	return test_bit(__LINK_STATE_PRESENT, &dev->state);
}

void netif_napi_del(struct napi_struct *napi);

#define netdev_dbg(__dev, format, ...) log_d(format, ##__VA_ARGS__)
#define netdev_err(__dev, format, ...) log_e(format, ##__VA_ARGS__)
#define netdev_info(__dev, format, ...) log_i(format, ##__VA_ARGS__)

#define	NETDEV_ALIGN		32
static inline void *netdev_priv(const struct net_device *dev)
{
	return (char *)dev + ALIGN(sizeof(struct net_device), NETDEV_ALIGN);
}

/**
 * ether_addr_copy - Copy an Ethernet address
 * @dst: Pointer to a six-byte array Ethernet address destination
 * @src: Pointer to a six-byte array Ethernet address source
 *
 * Please note: dst & src must both be aligned to u16.
 */
static inline void ether_addr_copy(u8 *dst, const u8 *src)
{
	u16 *a = (u16 *)dst;
	const u16 *b = (const u16 *)src;

	a[0] = b[0];
	a[1] = b[1];
	a[2] = b[2];
}

struct net_device *alloc_etherdev(int sizeof_priv);
struct net_device *alloc_netdev_mqs(int sizeof_priv, const char *name, void (*setup)(struct net_device *),
				    unsigned int txqs, unsigned int rxqs);

//#define free_netdev(dev) kfree(dev)
void free_netdev(struct net_device *dev);
#define alloc_etherdev_mq(sizeof_priv, count) alloc_etherdev(sizeof_priv)

#define NET_NAME_UNKNOWN 0
static struct net_device *alloc_netdev_mqs_ext(int sizeof_priv, const char *name,
        unsigned char name_assign_type,
        void (*setup)(struct net_device *),
        unsigned int txqs, unsigned int rxqs)
{
    struct net_device *net = alloc_etherdev_mq(sizeof_priv, txqs);
    if (net && name) {
        strcpy(net->name, name);
    }
    if (setup)
        setup(net);
    return net;
}

#define alloc_netdev_mq(sizeof_priv, name, name_assign_type, setup, count) \
    alloc_netdev_mqs(sizeof_priv, name, name_assign_type, setup, count, \
            count)
#define alloc_netdev_mq_ext(sizeof_priv, name, name_assign_type, setup, count) \
    alloc_netdev_mqs_ext(sizeof_priv, name, name_assign_type, setup, count, \
            count)

void netif_carrier_on(struct net_device *dev);
void netif_carrier_off(struct net_device *dev);

static inline void netif_start_queue(struct net_device *dev)
{
}

static inline void netif_stop_queue(struct net_device *dev)
{
}

static inline void netif_tx_stop_all_queues(struct net_device *dev)
{
}

static inline void netif_tx_start_all_queues(struct net_device *dev)
{
}

static inline void netif_wake_subqueue(struct net_device *dev, u16 queue_index)
{
}

static inline void netif_stop_subqueue(struct net_device *dev, u16 queue_index)
{
}

static inline void netif_tx_wake_all_queues(struct net_device *dev)
{
}

#define netif_tx_queue_stopped(dev_queue) 0

int netif_receive_skb(struct sk_buff *skb);
int netdev_get_ipv4_addr(struct net_device *dev, __be32 *ipv4);
int netdev_get_ipv6_addrs(struct net_device *dev, u8 (*ipv6)[16], int max_addrs);

static inline int netif_rx(struct sk_buff *skb)
{
	return netif_receive_skb(skb);
}

#define NAPI_POLL_WEIGHT 64
void netif_napi_add(struct net_device *dev, struct napi_struct *napi,
		    int (*poll)(struct napi_struct *, int), int weight);
int register_netdev(struct net_device *dev);
#define register_netdevice(dev) register_netdev(dev)
void unregister_netdev(struct net_device *dev);
#define unregister_netdevice(dev) unregister_netdev(dev)
int dev_alloc_name(struct net_device *dev, const char *name);

static __be16 eth_type_trans(struct sk_buff *skb, struct net_device *dev)
{
	struct ethhdr *eth;
	__be16 proto;

	if (!skb)
		return 0;

	skb->dev = dev;
	eth = (struct ethhdr *)skb_mac_header(skb);
	proto = eth->h_proto;

	if (ntohs(proto) >= ETH_P_802_3_MIN)
		return proto;

	return htons(ETH_P_802_2);
}

static inline const char *netdev_name(const struct net_device *dev)
{
	if (!dev->name[0] || strchr(dev->name, '%'))
		return "(unnamed net_device)";
	return dev->name;
}


/**
 *	dev_set_mac_address - Change Media Access Control Address
 *	@dev: device
 *	@sa: new address
 *
 *	Change the hardware (MAC) address of the device
 */
int dev_set_mac_address(struct net_device *dev, struct sockaddr *sa);


/**
 *	netif_carrier_ok - test if carrier present
 *	@dev: network device
 *
 * Check if carrier is present on device
 */
static inline bool netif_carrier_ok(const struct net_device *dev)
{
	return !test_bit(__LINK_STATE_NOCARRIER, &dev->state);
}
 
#define netif_wake_queue(dev) do{}while(0)

static inline u32 netif_msg_init(int debug_value, int default_msg_enable_bits)
{
	/* use default */
	if (debug_value < 0 || debug_value >= (int)(sizeof(u32) * 8))
		return default_msg_enable_bits;
	if (debug_value == 0)	/* no output */
		return 0;
	/* set low N bits */
	return (1 << debug_value) - 1;
}
/* netdevice notifier chain. Please remember to update the rtnetlink
 * notification exclusion list in rtnetlink_event() when adding new
 * types.
 */
#define NETDEV_UP       0x0001  /* For now you can't veto a device up/down */
#define NETDEV_DOWN     0x0002
#define NETDEV_REBOOT   0x0003  /* Tell a protocol stack a network interface
                                   detected a hardware crash and restarted
                                   - we can use this eg to kick tcp sessions
                                   once done */
#define NETDEV_CHANGE   0x0004  /* Notify device state change */
#define NETDEV_REGISTER 0x0005
#define NETDEV_UNREGISTER       0x0006
#define NETDEV_CHANGEMTU        0x0007 /* notify after mtu change happened */
#define NETDEV_CHANGEADDR       0x0008
#define NETDEV_GOING_DOWN       0x0009
#define NETDEV_CHANGENAME       0x000A
#define NETDEV_FEAT_CHANGE      0x000B
#define NETDEV_BONDING_FAILOVER 0x000C
#define NETDEV_PRE_UP           0x000D
#define NETDEV_PRE_TYPE_CHANGE  0x000E
#define NETDEV_POST_TYPE_CHANGE 0x000F
#define NETDEV_POST_INIT        0x0010
#define NETDEV_UNREGISTER_FINAL 0x0011
#define NETDEV_RELEASE          0x0012
#define NETDEV_NOTIFY_PEERS     0x0013
#define NETDEV_JOIN             0x0014
#define NETDEV_CHANGEUPPER      0x0015
#define NETDEV_RESEND_IGMP      0x0016
#define NETDEV_PRECHANGEMTU     0x0017 /* notify before mtu change happened */
#define NETDEV_CHANGEINFODATA   0x0018
#define NETDEV_BONDING_INFO     0x0019
#define NETDEV_PRECHANGEUPPER   0x001A

enum gro_result {
        GRO_MERGED,
        GRO_MERGED_FREE,
        GRO_HELD,
        GRO_NORMAL,
        GRO_DROP,
};
typedef enum gro_result gro_result_t;

struct net_device *__dev_get_by_index(struct net *net, int ifindex);
#define dev_get_by_index __dev_get_by_index
#define dev_put(netdev) do{}while(0)
#define dev_hold(netdev) do{}while(0)
#define dev_close(netdev); do{}while(0)

static inline void eth_zero_addr(u8 *addr)
{        
		memset(addr, 0x00, ETH_ALEN);
}        

#ifndef kzfree
#define kzfree free
#endif
void *kmemdup(const void *src, size_t len, gfp_t gfp);

struct netdev_notifier_info {
	struct net_device *dev;
};

static inline struct net_device *
netdev_notifier_info_to_dev(const struct netdev_notifier_info *info)
{
	return info->dev;
}

void netdev_set_default_ethtool_ops(struct net_device *dev,
				const struct ethtool_ops *ops);

int register_netdevice_notifier(struct notifier_block *nb);
int unregister_netdevice_notifier(struct notifier_block *nb);

int call_netdevice_notifiers(unsigned long val, struct net_device *dev);

typedef u16 (*select_queue_fallback_t)(struct net_device *dev,
                               struct sk_buff *skb);
static int netdev_refcnt_read(const struct net_device *dev)
{
    return 1;
}

static inline void dev_net_set(struct net_device *dev, struct net *net)
{
}

static void netif_device_detach(struct net_device *dev)
{
}

static void netif_device_attach(struct net_device *dev)
{
}

static inline bool netif_queue_stopped(const struct net_device *dev)
{
    return 0;
}

static inline void napi_synchronize(const struct napi_struct *n)
{
    __asm__ __volatile__("": : :"memory");
}

inline static int netif_rx_ni(struct sk_buff *skb)
{
    netif_receive_skb(skb);
}

int init_dummy_netdev(struct net_device *dev);

#define netdev_mc_count(dev) 0
#define SET_NETDEV_DEVTYPE(net, devtype) do{}while(0)

#define netif_addr_lock_bh(dev)
#define netif_addr_unlock_bh(dev)

#define net_ratelimit(...) (1)
#define netdev_warn(dev, args...) printk(args)
void ether_setup(struct net_device *dev);

#define NET_XMIT_SUCCESS    0x00
#define NET_XMIT_DROP       0x01    /* skb dropped          */
#define NET_XMIT_CN     0x02    /* congestion notification  */
#define NET_XMIT_POLICED    0x03    /* skb is shot by police    */
#define NET_XMIT_MASK       0x0f    /* qdisc flags in net/sch_generic.h */

#endif
