#include <kernel/hexport.h>
#include <generated/br2_autoconf.h>
#include <hccast2/hccast_list.h>

HEXPORT_SYMBOL(list_new);
HEXPORT_SYMBOL(list_destroy);
HEXPORT_SYMBOL(list_rpush);
HEXPORT_SYMBOL(list_lpush);
HEXPORT_SYMBOL(list_remove);
HEXPORT_SYMBOL(list_at);
HEXPORT_SYMBOL(list_node_new);
HEXPORT_SYMBOL(list_iterator_new);
HEXPORT_SYMBOL(list_iterator_next);
HEXPORT_SYMBOL(list_iterator_destroy);

#ifdef BR2_PACKAGE_HCCAST2_IPTV
#include <hccast2/hccast_iptv.h>
HEXPORT_SYMBOL(hccast_iptv_app_register);
#endif
