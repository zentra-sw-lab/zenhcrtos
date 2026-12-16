#ifndef __NET_RTNETLINK_H
#define __NET_RTNETLINK_H

//#include <linux/rtnetlink.h>
//#include <net/netlink.h>

#define ASSERT_WDEV_LOCK(wdev) do { (void)(wdev); } while (0)
#ifndef ASSERT_RTNL
#define ASSERT_RTNL() do{}while(0)
#endif

#endif
