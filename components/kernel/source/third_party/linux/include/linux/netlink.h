#ifndef __LINUX_NETLINK_H
#define __LINUX_NETLINK_H


//#include <linux/capability.h>
#include <linux/skbuff.h>
#include <linux/export.h>
//#include <net/scm.h>
#include <uapi/linux/netlink.h>
#include <linux/notifier.h>
#include <sys/socket.h>
#include <asm-generic/page.h>
#include <kernel/wait.h>

struct netlink_sock;

struct netlink_proto_ops {
	int		family;
	int		(*release)   (struct netlink_sock *sock);
	int		(*bind)	     (struct netlink_sock *sock,
				      struct sockaddr *myaddr,
				      int sockaddr_len);
	int		(*connect)   (struct netlink_sock *sock,
				      struct sockaddr *vaddr,
				      int sockaddr_len, int flags);
	int		(*socketpair)(struct netlink_sock *sock1,
				      struct netlink_sock *sock2);
	int		(*accept)    (struct netlink_sock *sock,
				      struct netlink_sock *newsock, int flags);
	int		(*getname)   (struct netlink_sock *sock,
				      struct sockaddr *addr,
				      int *sockaddr_len, int peer);
	unsigned int	(*poll)	     (struct file *file, struct netlink_sock *sock,
				      struct poll_table_struct *wait);
	int		(*ioctl)     (struct netlink_sock *sock, unsigned int cmd,
				      unsigned long arg);
#ifdef CONFIG_COMPAT
	int	 	(*compat_ioctl) (struct netlink_sock *sock, unsigned int cmd,
				      unsigned long arg);
#endif
	int		(*listen)    (struct netlink_sock *sock, int len);
	int		(*shutdown)  (struct netlink_sock *sock, int flags);
	int		(*setsockopt)(struct netlink_sock *sock, int level,
				      int optname, char __user *optval, unsigned int optlen);
	int		(*getsockopt)(struct netlink_sock *sock, int level,
				      int optname, char __user *optval, int __user *optlen);
#ifdef CONFIG_COMPAT
	int		(*compat_setsockopt)(struct netlink_sock *sock, int level,
				      int optname, char __user *optval, unsigned int optlen);
	int		(*compat_getsockopt)(struct netlink_sock *sock, int level,
				      int optname, char __user *optval, int __user *optlen);
#endif
	int		(*sendmsg)   (struct netlink_sock *sock, struct msghdr *m,
				      size_t total_len);
	/* Notes for implementing recvmsg:
	 * ===============================
	 * msg->msg_namelen should get updated by the recvmsg handlers
	 * iff msg_name != NULL. It is by default 0 to prevent
	 * returning uninitialized memory to user space.  The recvfrom
	 * handlers can assume that msg.msg_name is either NULL or has
	 * a minimum size of sizeof(struct sockaddr_storage).
	 */
	int		(*recvmsg)   (struct netlink_sock *sock, struct msghdr *m,
				      size_t total_len, int flags);
	ssize_t		(*sendpage)  (struct netlink_sock *sock, struct page *page,
				      int offset, size_t size, int flags);
	int		(*set_peek_off)(struct netlink_sock *sk, int val);
};


static inline struct nlmsghdr *kernel_nlmsg_hdr(const struct sk_buff *skb)
{
	return (struct nlmsghdr *)skb->data;
}

enum netlink_skb_flags {
	NETLINK_SKB_MMAPED	= 0x1,	/* Packet data is mmaped */
	NETLINK_SKB_TX		= 0x2,	/* Packet was sent by userspace */
	NETLINK_SKB_DELIVERED	= 0x4,	/* Packet was delivered */
	NETLINK_SKB_DST		= 0x8,	/* Dst set in sendto or sendmsg */
};

struct netlink_skb_parms {
	__u32			portid;
	__u32			dst_group;
	__u32			flags;
	struct netlink_sock		*nlk;
	bool			nsid_is_set;
	int			nsid;
	struct netlink_sock *skb_owner;
};

#define NETLINK_CB(skb)		(*(struct netlink_skb_parms*)&((skb)->cb))
#define NETLINK_CREDS(skb)	(&NETLINK_CB((skb)).creds)


extern void netlink_table_grab(void);
extern void netlink_table_ungrab(void);

#define NL_CFG_F_NONROOT_RECV	(1 << 0)
#define NL_CFG_F_NONROOT_SEND	(1 << 1)

/* optional Netlink kernel configuration parameters */
struct netlink_kernel_cfg {
	unsigned int	groups;
	unsigned int	flags;
	void		(*input)(struct sk_buff *skb);
	struct mutex	*cb_mutex;
	int		(*bind)(int group);
	void		(*unbind)(int group);
	bool		(*compare)(struct netlink_sock *sk);
};

extern struct netlink_sock *__netlink_kernel_create(int unit,
					    struct netlink_kernel_cfg *cfg);
static inline struct netlink_sock *
netlink_kernel_create(int unit, struct netlink_kernel_cfg *cfg)
{
	return __netlink_kernel_create(unit, cfg);
}

extern void netlink_kernel_release(struct netlink_sock *nlk);
extern int __netlink_change_ngroups(struct netlink_sock *nlk, unsigned int groups);
extern int netlink_change_ngroups(struct netlink_sock *nlk, unsigned int groups);
extern void __netlink_clear_multicast_users(struct netlink_sock *kern_nlk, unsigned int group);
extern void netlink_ack(struct sk_buff *in_skb, struct nlmsghdr *nlh, int err);
extern int netlink_has_listeners(struct netlink_sock *sk, unsigned int group);

extern struct sk_buff *__netlink_alloc_skb(struct netlink_sock *src_nlk, unsigned int size,
                                    unsigned int ldiff, u32 dst_portid,
                                    gfp_t gfp_mask);
static inline struct sk_buff *
netlink_alloc_skb(struct netlink_sock *ssk, unsigned int size, u32 dst_portid,
		  gfp_t gfp_mask)
{
	return __netlink_alloc_skb(ssk, size, 0, dst_portid, gfp_mask);
}

extern int netlink_unicast(struct netlink_sock *src_nlk, struct sk_buff *skb, u32 portid, int nonblock);
extern int netlink_broadcast(struct netlink_sock *nlk, struct sk_buff *skb, __u32 portid,
			     __u32 group, gfp_t allocation);
extern int netlink_broadcast_filtered(struct netlink_sock *src_nlk, struct sk_buff *skb, u32 portid,
                               u32 group, gfp_t allocation,
                               int (*filter)(struct netlink_sock *dsk, struct sk_buff *skb, void *data),
                               void *filter_data);
extern int netlink_register_notifier(struct notifier_block *nb);
extern int netlink_unregister_notifier(struct notifier_block *nb);

/* finegrained unicast helpers: */
int netlink_attachskb(struct netlink_sock *sk, struct sk_buff *skb,
		      long *timeo, struct netlink_sock *ssk);
void netlink_detachskb(struct netlink_sock *sk, struct sk_buff *skb);
int netlink_sendskb(struct netlink_sock *sk, struct sk_buff *skb);

static inline struct sk_buff *
netlink_skb_clone(struct sk_buff *skb, gfp_t gfp_mask)
{
	struct sk_buff *nskb;

	nskb = skb_clone(skb, gfp_mask);
	if (!nskb)
		return NULL;

	return nskb;
}

/*
 *	skb should fit one page. This choice is good for headerless malloc.
 *	But we should limit to 8K so that userspace does not have to
 *	use enormous buffer sizes on recvmsg() calls just to avoid
 *	MSG_TRUNC when PAGE_SIZE is very large.
 */
#if PAGE_SIZE < 8192UL
#define NLMSG_GOODSIZE	SKB_WITH_OVERHEAD(PAGE_SIZE)
#else
#define NLMSG_GOODSIZE	SKB_WITH_OVERHEAD(8192UL)
#endif

#define NLMSG_DEFAULT_SIZE (NLMSG_GOODSIZE - NLMSG_HDRLEN)


struct netlink_callback {
	struct sk_buff		*skb;
	const struct nlmsghdr	*nlh;
	int			(*start)(struct netlink_callback *);
	int			(*dump)(struct sk_buff * skb,
					struct netlink_callback *cb);
	int			(*done)(struct netlink_callback *cb);
	void			*data;
	/* the module that dump function belong to */
	struct module		*module;
	u16			family;
	u16			min_dump_alloc;
	unsigned int		prev_seq, seq;
	long			args[6];
};

struct netlink_notify {
	u32 portid;
	int protocol;
};

struct nlmsghdr *
__nlmsg_put(struct sk_buff *skb, u32 portid, u32 seq, int type, int len, int flags);

struct netlink_dump_control {
	int (*start)(struct netlink_callback *);
	int (*dump)(struct sk_buff *skb, struct netlink_callback *);
	int (*done)(struct netlink_callback *);
	void *data;
	struct module *module;
	u16 min_dump_alloc;
};

extern int __netlink_dump_start(struct netlink_sock *src_nlk, struct sk_buff *skb,
				const struct nlmsghdr *nlh,
				struct netlink_dump_control *control);
static inline int netlink_dump_start(struct netlink_sock *src_nlk, struct sk_buff *skb,
				     const struct nlmsghdr *nlh,
				     struct netlink_dump_control *control)
{
	if (!control->module)
		control->module = THIS_MODULE;

	return __netlink_dump_start(src_nlk, skb, nlh, control);
}

struct netlink_tap {
	struct net_device *dev;
	struct module *module;
	struct list_head list;
};

struct netlink_sock *netlink_create(int domain, int type, int protocol, int kern);
int netlink_release(struct netlink_sock *nlk);
int netlink_bind(struct netlink_sock *nlk, struct sockaddr *addr, int addr_len);
int netlink_connect(struct netlink_sock *nlk, struct sockaddr *addr, int alen, int flags);
int netlink_getname(struct netlink_sock *nlk, struct sockaddr *addr,
                           int *addr_len, int peer);
unsigned int netlink_poll(struct file *file, struct netlink_sock *nlk,
		                           poll_table *wait);
int netlink_setsockopt(struct netlink_sock *nlk, int level, int optname,
                              char *optval, unsigned int optlen);
int netlink_getsockopt(struct netlink_sock *nlk, int level, int optname,
                              char *optval, int *optlen);
int netlink_sendmsg(struct netlink_sock *nlk, struct msghdr *msg, size_t len);
int netlink_recvmsg(struct netlink_sock *nlk, struct msghdr *msg, size_t len, int flags);
extern int genl_init(void);
int netlink_ioctl(struct netlink_sock *nlk, long cmd, void *argp);

#endif	/* __LINUX_NETLINK_H */
