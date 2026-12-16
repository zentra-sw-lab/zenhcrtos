#include <lwip/sys.h>
#include <lwip/opt.h>
#include <lwip/stats.h>
#include <lwip/err.h>
#include <lwip/debug.h>
#include <lwip/netif.h>
#include <lwip/netifapi.h>
#include <lwip/tcpip.h>
#include <lwip/sio.h>
#include <lwip/init.h>
#include <lwip/dhcp.h>
#include <lwip/inet.h>
#include <netif/etharp.h>
#include <kernel/completion.h>
#include <kernel/module.h>
#include <freertos/semphr.h>

#ifdef CONFIG_NET_HOTSPOT
#include <hotspot.h>
#endif

static SemaphoreHandle_t rtnl_mutex;

/**
 * LwIP system initialization
 */
int lwip_system_init(void)
{
	tcpip_init(NULL, NULL);

#if CONFIG_NET_HOTSPOT
	hotspot_init();
#endif /* CONFIG_NET_HOTSPOT */
    rtnl_mutex = xSemaphoreCreateMutex();

	return 0;
}

void rtnl_lock(void)
{
    xSemaphoreTake(rtnl_mutex, portMAX_DELAY);
}

void rtnl_unlock(void)
{
    xSemaphoreGive(rtnl_mutex);
}

int hcrtos_get_wifi_bw_mode(void)
{
#ifdef	CONFIG_SOC_HC15XX
	//default 5G 20MHz, 2.4G 20MHz
	return 0x00;
#else
	//default 5G 80MHz, 2.4G 20MHz
	return 0x21;
#endif
}

int hcrtos_get_wifi_usb_agg_opt(void)
{
#if defined(CONFIG_WIFI_USB_AGG_OPT) || defined(CONFIG_SOC_HC15XX)
	return 1;
#else
	return 0;
#endif
}

module_system(lwip, lwip_system_init, NULL, 0)
