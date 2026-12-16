#include <getopt.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <vector>

#include <kernel/lib/console.h>

#if defined(__linux__)
#include <autoconf.h>
#elif defined(__HCRTOS__)
#include <kernel/lib/console.h>
#include <kernel/module.h>
#include <uapi/hcuapi/wireless_priv.h>
#if defined(BR2_PACKAGE_PREBUILTS_AIC8800D) || defined(BR2_PACKAGE_PREBUILTS_RTL8733BU)
#include <errno.h>
#include <uapi/linux/wireless.h>
#endif
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <net/if.h>
#endif

#include <samgr/broadcast_interface.h>
#include <samgr/samgr_lite.h>

#include <hsvc/hsvc_hdmi_net_display.h>
#include <hsvc/hsvc_hdmi_net_display_api.hpp>
#include <hsvc/hsvc_net_mgr_api.hpp>
#include <hsvc/hsvc_property_api.hpp>

#if defined(BR2_PACKAGE_HC_EXAMPLES_HDMI_NET_DISPLAY_TEST_ROLE_SINK)
#if defined(__HCRTOS__)
#include <errno.h>
#include <fcntl.h>
#include <hudi/hudi_hdmi.h>
#include <hudi/hudi_sysnotify.h>
#include <hcuapi/hdmi_tx.h>
#endif
#include <hsvc/hsvc_hdmitx.h>
#include <hsvc/hsvc_hdmitx_api.hpp>
#elif defined(__HCRTOS__)
#include <hudi/hudi_sysnotify.h>
#include <hcuapi/hdmi_rx.h>
#endif

#if defined(BR2_PACKAGE_HC_EXAMPLES_HDMI_NET_DISPLAY_TEST_ROLE_SINK)
#define HND_ENABLE_LVGL_UI 1
#endif

#if defined(HND_ENABLE_LVGL_UI)
#include "hdmi_net_display_ui.h"
#endif

#if defined(BR2_PACKAGE_HC_EXAMPLES_HDMI_NET_DISPLAY_TEST_AUTO_START)
#define HND_CONFIG_AUTO_START 1
#endif

#if defined(BR2_PACKAGE_HC_EXAMPLES_HDMI_NET_DISPLAY_TEST_AUTO_START_SOURCE)
#define HND_CONFIG_AUTO_START_SOURCE 1
#endif

#if defined(BR2_PACKAGE_HC_EXAMPLES_HDMI_NET_DISPLAY_TEST_AUTO_START_SINK)
#define HND_CONFIG_AUTO_START_SINK 1
#endif

#if defined(BR2_PACKAGE_HC_EXAMPLES_HDMI_NET_DISPLAY_TEST_MODE_ETHERNET)
#define HND_CONFIG_MODE_ETHERNET 1
#endif

#if defined(BR2_PACKAGE_HC_EXAMPLES_HDMI_NET_DISPLAY_TEST_UDP_BROADCAST)
#define HND_CONFIG_UDP_BROADCAST 1
#endif

#if defined(BR2_PACKAGE_HC_EXAMPLES_HDMI_NET_DISPLAY_TEST_SSID)
#define TARGET_AP_SSID BR2_PACKAGE_HC_EXAMPLES_HDMI_NET_DISPLAY_TEST_SSID
#else
#define TARGET_AP_SSID "SSID_TO_BE_SET-234_5G"
#endif

#if defined(BR2_PACKAGE_HC_EXAMPLES_HDMI_NET_DISPLAY_TEST_PASSWORD)
#define TARGET_AP_PWD BR2_PACKAGE_HC_EXAMPLES_HDMI_NET_DISPLAY_TEST_PASSWORD
#else
#define TARGET_AP_PWD "12345678"
#endif

/*
 * WiFi SSID source (Wireless only):
 * - Config SSID (default): menuconfig string / system.devname; no auto EDID pair.
 * - EDID pair: Source inject + Sink boot window.
 */
#if defined(BR2_PACKAGE_HC_EXAMPLES_HDMI_NET_DISPLAY_TEST_SSID_FROM_EDID)
#define HND_SSID_FROM_EDID 1
#endif

#define TARGET_AP_IP "192.168.61.1"
#define TARGET_AP_MASK "255.255.255.0"

#if defined(HND_CONFIG_UDP_BROADCAST) && \
	defined(BR2_PACKAGE_HC_EXAMPLES_HDMI_NET_DISPLAY_TEST_UDP_BROADCAST_IP)
#define TARGET_SERVER_IP BR2_PACKAGE_HC_EXAMPLES_HDMI_NET_DISPLAY_TEST_UDP_BROADCAST_IP
#else
#define TARGET_SERVER_IP "192.168.61.10"
#endif

#if defined(BR2_PACKAGE_HC_EXAMPLES_HDMI_NET_DISPLAY_TEST_TCP)
#define HND_DEFAULT_TRANSPORT HSVC_HDMI_NET_DISPLAY_TRANSPORT_TCP
#elif defined(BR2_PACKAGE_HC_EXAMPLES_HDMI_NET_DISPLAY_TEST_KCP)
#define HND_DEFAULT_TRANSPORT HSVC_HDMI_NET_DISPLAY_TRANSPORT_KCP
#else
#define HND_DEFAULT_TRANSPORT HSVC_HDMI_NET_DISPLAY_TRANSPORT_UDP
#endif

#if defined(BR2_PACKAGE_HC_EXAMPLES_HDMI_NET_DISPLAY_TEST_FORMAT_MJPEG)
#define HND_DEFAULT_ENC HSVC_HDMI_NET_DISPLAY_ENC_MJPEG
#else
#define HND_DEFAULT_ENC HSVC_HDMI_NET_DISPLAY_ENC_H264
#endif

#if defined(HND_CONFIG_UDP_BROADCAST)
#define HND_DEFAULT_BROADCAST_MODE true
#if defined(BR2_PACKAGE_HC_EXAMPLES_HDMI_NET_DISPLAY_TEST_UDP_BROADCAST_IDR_INTERVAL)
#define HND_DEFAULT_IDR_INTERVAL \
	BR2_PACKAGE_HC_EXAMPLES_HDMI_NET_DISPLAY_TEST_UDP_BROADCAST_IDR_INTERVAL
#else
#define HND_DEFAULT_IDR_INTERVAL 300
#endif
#if defined(BR2_PACKAGE_HC_EXAMPLES_HDMI_NET_DISPLAY_TEST_AP_B2U_FLAGS_SRC)
#define HND_AP_B2U_FLAGS_SRC BR2_PACKAGE_HC_EXAMPLES_HDMI_NET_DISPLAY_TEST_AP_B2U_FLAGS_SRC
#else
#define HND_AP_B2U_FLAGS_SRC 0x0c
#endif
#if defined(BR2_PACKAGE_HC_EXAMPLES_HDMI_NET_DISPLAY_TEST_AP_B2U_FLAGS_FWD)
#define HND_AP_B2U_FLAGS_FWD BR2_PACKAGE_HC_EXAMPLES_HDMI_NET_DISPLAY_TEST_AP_B2U_FLAGS_FWD
#else
#define HND_AP_B2U_FLAGS_FWD 0x0c
#endif
#else
#define HND_DEFAULT_BROADCAST_MODE false
#define HND_DEFAULT_IDR_INTERVAL -1
#define HND_AP_B2U_FLAGS_SRC 0x00
#define HND_AP_B2U_FLAGS_FWD 0x00
#endif

#if defined(BR2_PACKAGE_HC_EXAMPLES_HDMI_NET_DISPLAY_TEST_AUTO_HDMI_PORT)
#define HND_DEFAULT_HDMI_PORT BR2_PACKAGE_HC_EXAMPLES_HDMI_NET_DISPLAY_TEST_AUTO_HDMI_PORT
#else
#define HND_DEFAULT_HDMI_PORT 0
#endif

#if defined(BR2_PACKAGE_HC_EXAMPLES_HDMI_NET_DISPLAY_TEST_PAIR_WINDOW_MS)
#define HND_PAIR_WINDOW_MS BR2_PACKAGE_HC_EXAMPLES_HDMI_NET_DISPLAY_TEST_PAIR_WINDOW_MS
#else
/* Long enough for Source to boot and inject HNDP EDID after Sink. */
#define HND_PAIR_WINDOW_MS 30000
#endif

#define HND_DEFAULT_H264_BITRATE 10000000
#define HND_DEFAULT_H264_FIXED_INTRA_QP -1
#define HND_DEFAULT_H264_ADAPT_FIELD_MASK HSVC_HDMI_NET_DISPLAY_H264_ADAPT_FIELD_NONE
#define HND_DEFAULT_HANDLE_SINK_IDR_REQUEST true
#define PROP_SYSTEM_DEVNAME "system.devname"
#define WIFI_FREQ_MODE_5G 2
#define HND_CLI_MAX_ARGS 32
#define HND_CLI_LINE_SIZE 512

#if defined(BR2_PACKAGE_PREBUILTS_AIC8800D)
#define HND_AIC_ACS_COUNTRY "CN"
/* UNII-1 + UNII-3 40MHz-capable primaries (exclude 48 / DFS). */
#define HND_AIC_ACS_CHANLIST_5G "36-44,149,153,157,161"
#define HND_AIC_STA_SCAN_CH5G_RANGE_COUNT 2
#define HND_AIC_STA_SCAN_CH5G_UNII1_START 36
#define HND_AIC_STA_SCAN_CH5G_UNII1_END 44
#define HND_AIC_STA_SCAN_CH5G_UNII3_START 149
#define HND_AIC_STA_SCAN_CH5G_UNII3_END 161

#if defined(__HCRTOS__)
static void hnd_set_sta_scan_channels_5g(void)
{
	int socket_fd = socket(AF_INET, SOCK_DGRAM, 0);
	struct iw_scan_channels *channels;
	struct ifreq ifr;

	if (socket_fd < 0) {
		printf("[hdmi_net_display_test] socket failed: %s\n", strerror(errno));
		return;
	}

	channels = (struct iw_scan_channels *)calloc(1,
		sizeof(struct iw_scan_channels) +
		HND_AIC_STA_SCAN_CH5G_RANGE_COUNT * sizeof(struct iw_channel_range));
	if (channels == NULL) {
		printf("[hdmi_net_display_test] calloc failed\n");
		close(socket_fd);
		return;
	}

	channels->count = HND_AIC_STA_SCAN_CH5G_RANGE_COUNT;
	channels->channel[0].start = HND_AIC_STA_SCAN_CH5G_UNII1_START;
	channels->channel[0].end = HND_AIC_STA_SCAN_CH5G_UNII1_END;
	channels->channel[1].start = HND_AIC_STA_SCAN_CH5G_UNII3_START;
	channels->channel[1].end = HND_AIC_STA_SCAN_CH5G_UNII3_END;

	memset(&ifr, 0, sizeof(ifr));
	strncpy(ifr.ifr_name, "wlan1", IFNAMSIZ - 1);
	ifr.ifr_data = (char *)channels;
	if (ioctl(socket_fd, IW_PRIV_SCAN_CH, &ifr) < 0) {
		printf("[hdmi_net_display_test] IW_PRIV_SCAN_CH %s %u-%u,%u-%u failed: %s\n",
		       ifr.ifr_name, (unsigned int)HND_AIC_STA_SCAN_CH5G_UNII1_START,
		       (unsigned int)HND_AIC_STA_SCAN_CH5G_UNII1_END,
		       (unsigned int)HND_AIC_STA_SCAN_CH5G_UNII3_START,
		       (unsigned int)HND_AIC_STA_SCAN_CH5G_UNII3_END, strerror(errno));
	} else {
		printf("[hdmi_net_display_test] STA scan channels %u-%u,%u-%u on %s\n",
		       (unsigned int)HND_AIC_STA_SCAN_CH5G_UNII1_START,
		       (unsigned int)HND_AIC_STA_SCAN_CH5G_UNII1_END,
		       (unsigned int)HND_AIC_STA_SCAN_CH5G_UNII3_START,
		       (unsigned int)HND_AIC_STA_SCAN_CH5G_UNII3_END, ifr.ifr_name);
	}

	free(channels);
	close(socket_fd);
}
#endif
#endif

#if defined(BR2_PACKAGE_PREBUILTS_RTL8733BU) && defined(__HCRTOS__)
#define HND_DEFAULT_AP_CHANNEL_5G 44

static uint16_t g_ap_channel_5g = HND_DEFAULT_AP_CHANNEL_5G;

static int hnd_netif_up(int socket_fd, const char *ifname)
{
	struct ifreq ifr;

	memset(&ifr, 0, sizeof(ifr));
	strncpy(ifr.ifr_name, ifname, IFNAMSIZ - 1);

	if (ioctl(socket_fd, SIOCGIFFLAGS, &ifr) < 0) {
		printf("[hdmi_net_display_test] SIOCGIFFLAGS %s failed: %s\n",
		       ifname, strerror(errno));
		return -1;
	}

	ifr.ifr_flags |= IFF_UP;
	if (ioctl(socket_fd, SIOCSIFFLAGS, &ifr) < 0) {
		printf("[hdmi_net_display_test] SIOCSIFFLAGS %s up failed: %s\n",
		       ifname, strerror(errno));
		return -1;
	}

	printf("[hdmi_net_display_test] netif %s up\n", ifname);
	return 0;
}

static void hnd_save_best_channel_5g(int socket_fd, const char *ifname)
{
	struct iw_best_channel_result res;
	struct iwreq iwr;

	hnd_netif_up(socket_fd, ifname);

	memset(&res, 0, sizeof(res));
	memset(&iwr, 0, sizeof(iwr));
	strncpy(iwr.ifr_name, ifname, IFNAMSIZ - 1);
	iwr.u.data.pointer = (char *)&res;
	iwr.u.data.length = sizeof(res);

	if (ioctl(socket_fd, IW_PRIV_IOCTL_BEST_CHANNEL, &iwr) < 0) {
		printf("[hdmi_net_display_test] IW_PRIV_IOCTL_BEST_CHANNEL failed: %s, use ch%d\n",
		       strerror(errno), HND_DEFAULT_AP_CHANNEL_5G);
		return;
	}

	if (res.magic != IW_BEST_CHANNEL_MAGIC) {
		printf("[hdmi_net_display_test] invalid best channel magic 0x%08lx, use ch%d\n",
		       res.magic, HND_DEFAULT_AP_CHANNEL_5G);
		return;
	}

	if (res.best_ch_5g > 0)
		g_ap_channel_5g = res.best_ch_5g;

	printf("[hdmi_net_display_test] best 5G channel=%u (2.4G=%u entries=%u)\n",
	       (unsigned int)g_ap_channel_5g, (unsigned int)res.best_ch_24g,
	       (unsigned int)res.entry_count);
}

static void hnd_prepare_best_ap_channel_5g(void)
{
	int socket_fd = socket(AF_INET, SOCK_DGRAM, 0);
	struct iw_scan_channels *channels;
	struct ifreq ifr;

	if (socket_fd < 0) {
		printf("[hdmi_net_display_test] socket failed: %s\n", strerror(errno));
		return;
	}

	channels = (struct iw_scan_channels *)calloc(1,
		sizeof(struct iw_scan_channels) + sizeof(struct iw_channel_range));
	if (channels == NULL) {
		printf("[hdmi_net_display_test] calloc failed\n");
		close(socket_fd);
		return;
	}
	channels->count = 1;
	channels->channel[0].start = 36;
	channels->channel[0].end = 64;

	memset(&ifr, 0, sizeof(ifr));
	strncpy(ifr.ifr_name, "wlan0", IFNAMSIZ - 1);
	ifr.ifr_data = (char *)channels;
	if (ioctl(socket_fd, IW_PRIV_SCAN_CH, &ifr) < 0) {
		printf("[hdmi_net_display_test] IW_PRIV_SCAN_CH failed: %s\n",
		       strerror(errno));
	}

	hnd_save_best_channel_5g(socket_fd, ifr.ifr_name);

	free(channels);
	close(socket_fd);
}
#endif

#if !defined(BR2_PACKAGE_HC_EXAMPLES_HDMI_NET_DISPLAY_TEST_ROLE_SINK) && defined(__HCRTOS__)
static volatile int g_hdmi_rx_plugin = 0;
static bool g_source_hdmi_rx_events_inited;

static int source_hdmi_rx_event_cb(unsigned long ev, void *arg, void *user_data)
{
	(void)arg;
	(void)user_data;

	if (ev == HDMI_RX_NOTIFY_CONNECT) {
		printf("[hdmi_net_display_test] HDMI RX plugin (ev=%lu)\n",
		       (unsigned long)ev);
		g_hdmi_rx_plugin = 1;
		hsvc_hdmi_net_display_publish_hdmi_rx_hotplug(true);
	} else if (ev == HDMI_RX_NOTIFY_DISCONNECT || ev == AVEVENT_HDMI_RX_RES_CHANGED) {
		printf("[hdmi_net_display_test] HDMI RX plugout (ev=%lu)\n",
		       (unsigned long)ev);
		g_hdmi_rx_plugin = 0;
		hsvc_hdmi_net_display_publish_hdmi_rx_hotplug(false);
		/* Do not Stop source / HDMI_RX_STOP: driver stops plug events after STOP. */
	}
	return 0;
}

static void init_source_hdmi_rx(void)
{
	hudi_sysnotify_event_register(HDMI_RX_NOTIFY_CONNECT, source_hdmi_rx_event_cb, NULL);
	hudi_sysnotify_event_register(HDMI_RX_NOTIFY_DISCONNECT, source_hdmi_rx_event_cb, NULL);
	hudi_sysnotify_event_register(AVEVENT_HDMI_RX_RES_CHANGED, source_hdmi_rx_event_cb, NULL);
	printf("[hdmi_net_display_test] source HDMI RX events registered "
	       "(after source_start / HDMI_RX_START)\n");
}

static void ensure_source_hdmi_rx_events(void)
{
	if (g_source_hdmi_rx_events_inited)
		return;

	init_source_hdmi_rx();
	g_source_hdmi_rx_events_inited = true;
}
#endif

extern "C" {
extern char HCCAST_HOSTAP_IP[32];
extern char HCCAST_HOSTAP_MASK[32];
extern char HCCAST_HOSTAP_GW[32];
#if defined(__linux__)
extern int SAMGR_BootstrapInit(void);
#endif
}

static void print_usage(void)
{
	printf("use: hdmi_net_display_test <cmd> [args]\n");
	printf("cmds:\n");
	printf("  ap_setup [ssid] [pwd]\n");
	printf("  ap_b2u [src_hex] [fwd_hex]\n");
	printf("  set_ssid <ssid>\n");
	printf("  pair_edid_inject [ssid]\n");
	printf("  pair_edid_read\n");
	printf("  pair_boot_once\n");
	printf("  sta_connect [ssid] [pwd] [autoConnect:1|0]\n");
	printf("  sta_disconnect\n");
	printf("  ap_wps_pbc [timeout_sec]          # Source: enter hostapd WPS-PBC\n");
	printf("  sta_wps_pbc [timeout_sec] [bssid] # Sink: enter STA WPS-PBC\n");
	printf("  wps_pbc_cancel\n");
	printf("  net_info\n");
	printf("  ui_start\n");
	printf("  ui_stop\n");
	printf("  source_start [-s ip] [-t 0|1|2] [-x 0|1] [-a audioPath] [-v videoPath]\n");
	printf("               [-m audioCache] [-n videoCache] [-g idrInterval]\n");
	printf("               [-k idrSizeKB] [-b bitPerSecond] [-f fixedIntraQp]\n");
	printf("               [-A adaptFieldMask] [-I 0|1] [-B 0|1]\n");
	printf("  sink_start [-t 0|1|2] [-B 0|1]\n");
	printf("  stop\n");
	printf("  status\n");
	printf("  debug <mask>\n");
	printf("  h264_adapt_fields <mask>\n");
	printf("  update_h264_enc_param [-i intraPicRate] [-b bitPerSecond] [-n qpMin]\n");
	printf("                         [-x qpMax] [-q qpHdr] [-f fixedIntraQp]\n");
	printf("  request_h264_idr\n");
	printf("  viddec_show_mosaic_on_err [0|1]\n");
	printf("\n");
	printf("transport: 0=tcp 1=udp 2=kcp, enc: 0=mjpeg 1=h264\n");
	printf("debug bits: 0x1=msg 0x2=worker 0x4=source 0x8=h264 0x10=net 0x20=audio 0x40=frame_jitter 0x80=frame_rate\n");
	printf("h264 adapt fields: 0x1=bps 0x2=intraPicRate 0x4=fixedIntraQp\n");
	printf("-I: handle sink H264 IDR request via ctrl TCP (1=on, 0=ignore)\n");
}

static int dispatch_cmd(int argc, char **argv);
static int wait_ap_started(int timeout_ms);
static int wait_sta_connected_and_got_ip(int timeout_ms);
#if defined(__linux__) || defined(HND_CONFIG_AUTO_START)
static int hdmi_net_display_auto_start(void);
#endif
#if defined(HND_CONFIG_AUTO_START)
static int wait_wifi_device_detected(int timeout_ms);
#endif

#if defined(__linux__)
static void bootstrap_hsvc_services(void)
{
	static bool bootstrapped = false;

	if (bootstrapped)
		return;

	int ret = SAMGR_BootstrapInit();
	bootstrapped = true;
	printf("[hdmi_net_display_test] SAMGR_BootstrapInit ret=%d\n", ret);
}
#endif

static bool mac_bytes_valid(const unsigned char *mac)
{
	return mac && (mac[0] | mac[1] | mac[2] | mac[3] | mac[4] | mac[5]) != 0;
}

static int try_ssid_from_wifi_mac(char *ssid_buf, size_t ssid_buf_len)
{
	HSVC::NetMgrApi net_mgr_api;
	HsvcNetMgrNetInfo info;

	memset(&info, 0, sizeof(info));
	if (!net_mgr_api.IsServiceValid())
		return -1;
	if (net_mgr_api.GetNetInfo(info) != 0)
		return -1;
	if (!mac_bytes_valid(info.mac))
		return -1;
	hsvc_hdmi_net_display_ssid_from_mac(info.mac, ssid_buf, ssid_buf_len);
	if (ssid_buf[0] == '\0')
		return -1;
	return 0;
}

static int persist_system_devname(HSVC::PropertyApiCommon &prop_api, const char *ssid)
{
	char dev_name[32];
	int ret;

	memset(dev_name, 0, sizeof(dev_name));
	snprintf(dev_name, sizeof(dev_name), "%s", ssid);
	ret = prop_api.PutProperty(PROP_SYSTEM_DEVNAME, dev_name, sizeof(dev_name));
	if (ret) {
		printf("[hdmi_net_display_test] persist ssid failed, ret=%d ssid=%s\n",
		       ret, ssid);
		return ret;
	}
	prop_api.SaveAll();
	return 0;
}

static const char *get_saved_or_default_ssid(char *ssid_buf, size_t ssid_buf_len)
{
	if (ssid_buf == NULL || ssid_buf_len == 0)
		return TARGET_AP_SSID;

#if !defined(HND_SSID_FROM_EDID)
	/*
	 * Config SSID mode: always use menuconfig string. Do not prefer
	 * system.devname (often a factory Hccast_* name unrelated to this test).
	 */
	printf("config ssid: %s\n", TARGET_AP_SSID);
	snprintf(ssid_buf, ssid_buf_len, "%s", TARGET_AP_SSID);
	return ssid_buf;
#else
	HSVC::PropertyApiCommon prop_api;
	std::vector<char> prop_value;
	int retry_count = 0;

	ssid_buf[0] = '\0';
retry:
	int ret = prop_api.GetProperty(PROP_SYSTEM_DEVNAME, prop_value);
	printf("%s: ret: %d\n", __func__, ret);
	if (!ret && !prop_value.empty() && prop_value[0] != '\0') {
		snprintf(ssid_buf, ssid_buf_len, "%s", prop_value.data());
		printf("save ssid: %s\n", ssid_buf);
		return ssid_buf;
	}
	retry_count++;
	if (retry_count < 3) {
		usleep(1000*1000);
		goto retry;
	}

	if (try_ssid_from_wifi_mac(ssid_buf, ssid_buf_len) == 0) {
		persist_system_devname(prop_api, ssid_buf);
		printf("save ssid: %s\n", ssid_buf);
		return ssid_buf;
	}

	printf("default ssid: %s\n", TARGET_AP_SSID);
	snprintf(ssid_buf, ssid_buf_len, "%s", TARGET_AP_SSID);
	persist_system_devname(prop_api, ssid_buf);
	return ssid_buf;
#endif
}

static int set_ssid_cmd(int argc, char **argv)
{
	if (argc < 2 || argv[1] == NULL || argv[1][0] == '\0') {
		printf("use: hdmi_net_display_test set_ssid <ssid>\n");
		return -1;
	}

	HSVC::PropertyApiCommon prop_api;
	char dev_name[32];

	memset(dev_name, 0, sizeof(dev_name));
	snprintf(dev_name, sizeof(dev_name), "%s", argv[1]);

	int ret = prop_api.PutProperty(PROP_SYSTEM_DEVNAME, dev_name, sizeof(dev_name));
	if (ret) {
		printf("[hdmi_net_display_test] save ssid failed, ret=%d\n", ret);
		return ret;
	}

	prop_api.SaveAll();
	printf("[hdmi_net_display_test] saved ssid=%s\n", dev_name);
	return 0;
}

static int pair_edid_inject_cmd(int argc, char **argv)
{
	char configured_ssid[32];
	const char *ssid = (argc >= 2) ? argv[1]
		: get_saved_or_default_ssid(configured_ssid, sizeof(configured_ssid));
	HSVC::HdmiNetDisplayApi api;
	int ret = api.PairInjectEdid(ssid);
	printf("[hdmi_net_display_test] pair_edid_inject ret=%d ssid=%s\n", ret, ssid);
	return ret;
}

enum {
	HND_PAIR_RESULT_HIT = 0,
	HND_PAIR_RESULT_NOT_PAIR = 1,
	HND_PAIR_RESULT_NO_EDID = 2,
};

static volatile int g_pair_active = 0;
static volatile int g_paired_via_edid = 0;
/* FreeRTOS PTHREAD_MUTEX_INITIALIZER trips -Werror=missing-field-initializers. */
static pthread_mutex_t g_pair_mutex;
static bool g_pair_mutex_inited = false;
static volatile int g_pair_window_done = 0;
static volatile int g_pair_window_result = HND_PAIR_RESULT_NO_EDID;
/* Last EDID-parsed SSID on HIT; used for STA connect without property round-trip. */
static char g_pair_hit_ssid[32];

static void call_sta_connect_ssid(const char *ssid);

static void init_pair_mutex(void)
{
	if (g_pair_mutex_inited)
		return;
	pthread_mutex_init(&g_pair_mutex, NULL);
	g_pair_mutex_inited = true;
}

static int sink_try_pair_from_edid_once(char *ssid, size_t n)
{
	HSVC::HdmiNetDisplayApi api;
	int r = api.PairReadSsid(ssid, n);

	if (r == 0) {
		HSVC::PropertyApiCommon prop_api;

		/* Best-effort persist; in-memory ssid remains usable if this fails. */
		(void)persist_system_devname(prop_api, ssid);
		snprintf(g_pair_hit_ssid, sizeof(g_pair_hit_ssid), "%s", ssid);
		printf("[hdmi_net_display_test] pair HIT ssid=%s\n", ssid);
		return HND_PAIR_RESULT_HIT;
	}
	if (r == 1)
		return HND_PAIR_RESULT_NOT_PAIR;
	return HND_PAIR_RESULT_NO_EDID;
}

/*
 * Boot pair window:
 * - Only HIT ends early (Source may inject HNDP after Sink starts).
 * - Non-pair / no-EDID keep polling until timeout (Source not ready yet).
 * force=0: once-guard — if already HIT, return it; if already timed out without
 *   HIT, do not reopen a second window from DeviceDetected.
 * force=1: pair_boot_once resets and re-runs.
 * Late HIT after timeout is still accepted via EDIDREADY (!g_paired_via_edid).
 */
static int sink_run_boot_pair_window(int window_ms, int force)
{
	char ssid[32];
	int waited = 0;
	const int step = 200;
	int pr;
	int saw_edid = 0;
	int last_log_ms = -1000;

	init_pair_mutex();
	pthread_mutex_lock(&g_pair_mutex);
	if (!force && g_pair_window_done) {
		pr = g_pair_window_result;
		g_pair_active = 0;
		pthread_mutex_unlock(&g_pair_mutex);
		return pr;
	}
	g_pair_active = 1;
	g_pair_window_done = 0;
	g_pair_window_result = HND_PAIR_RESULT_NO_EDID;
	if (force)
		g_pair_hit_ssid[0] = '\0';
	pthread_mutex_unlock(&g_pair_mutex);

	printf("[hdmi_net_display_test] pair window start (%d ms), wait for HNDP\n",
	       window_ms);

	while (waited <= window_ms) {
		pthread_mutex_lock(&g_pair_mutex);
		if (g_pair_window_done) {
			pr = g_pair_window_result;
			g_pair_active = 0;
			pthread_mutex_unlock(&g_pair_mutex);
			return pr;
		}
		pr = sink_try_pair_from_edid_once(ssid, sizeof(ssid));
		if (pr == HND_PAIR_RESULT_HIT) {
			g_pair_window_done = 1;
			g_pair_window_result = pr;
			g_pair_active = 0;
			g_paired_via_edid = 1;
			pthread_mutex_unlock(&g_pair_mutex);
			return pr;
		}
		if (pr == HND_PAIR_RESULT_NOT_PAIR)
			saw_edid = 1;
		pthread_mutex_unlock(&g_pair_mutex);

		if (waited - last_log_ms >= 2000) {
			printf("[hdmi_net_display_test] pair waiting... %d/%d ms "
			       "(last=%s)\n",
			       waited, window_ms,
			       pr == HND_PAIR_RESULT_NOT_PAIR ? "non-pair-edid" :
			       "no-edid");
			last_log_ms = waited;
		}

		usleep(step * 1000);
		waited += step;
	}

	pthread_mutex_lock(&g_pair_mutex);
	if (!g_pair_window_done) {
		g_pair_window_done = 1;
		g_pair_window_result = saw_edid ? HND_PAIR_RESULT_NOT_PAIR
						: HND_PAIR_RESULT_NO_EDID;
	}
	pr = g_pair_window_result;
	g_pair_active = 0;
	if (pr == HND_PAIR_RESULT_HIT)
		g_paired_via_edid = 1;
	pthread_mutex_unlock(&g_pair_mutex);

	if (pr != HND_PAIR_RESULT_HIT)
		printf("[hdmi_net_display_test] pair window timeout (%d ms) "
		       "result=%d (no HNDP yet; late EDIDREADY can still HIT)\n",
		       window_ms, pr);
	return pr;
}

static int pair_edid_read_cmd(int argc, char **argv)
{
	char ssid[32];
	HSVC::HdmiNetDisplayApi api;
	int r;

	(void)argc;
	(void)argv;
	ssid[0] = '\0';
	r = api.PairReadSsid(ssid, sizeof(ssid));
	printf("[hdmi_net_display_test] pair_edid_read ret=%d ssid=%s\n", r, ssid);
	return r;
}

static int pair_boot_once_cmd(int argc, char **argv)
{
	int pr;

	(void)argc;
	(void)argv;
	/* Force reset so console re-pair is not blocked by boot once-guard. */
	pr = sink_run_boot_pair_window(HND_PAIR_WINDOW_MS, 1);
	if (pr == HND_PAIR_RESULT_HIT)
		call_sta_connect_ssid(g_pair_hit_ssid);
	return pr;
}

#if defined(BR2_PACKAGE_PREBUILTS_AIC8800D)
static int configure_aic8800d_acs(HSVC::NetMgrApi &net_mgr_api)
{
	HsvcNetMgrAcsConfigReq req;

	memset(&req, 0, sizeof(req));
	req.config.band = WIFI_FREQ_MODE_5G;
	req.config.channel = 0; /* channel 0 asks hostapd to run ACS. */
	snprintf(req.config.countryCode, sizeof(req.config.countryCode), "%s",
		 HND_AIC_ACS_COUNTRY);
	snprintf(req.config.chanlist, sizeof(req.config.chanlist), "%s",
		 HND_AIC_ACS_CHANLIST_5G);
	req.config.acsExcludeDfs = true;
	req.config.ieee80211n = true;
	req.config.ieee80211ac = true;
	req.config.ieee80211ax = true;
	req.config.acsNumScans = 5;
	req.persist = false;
	req.applyNow = false;

	int ret = net_mgr_api.SetApAcsConfig(req);
	printf("[hdmi_net_display_test] AIC8800D ACS cfg ret=%d band=%d chan=%d "
	       "country=%s chanlist=%s excludeDfs=%d\n",
	       ret, req.config.band, req.config.channel, req.config.countryCode,
	       req.config.chanlist, req.config.acsExcludeDfs ? 1 : 0);
	return ret;
}
#endif

static int ap_setup_cmd(int argc, char **argv)
{
	HSVC::PropertyApiCommon prop_api;
	HSVC::NetPropertyApi net_prop_api;
	HSVC::NetMgrApi net_mgr_api;
	HsvcPropertyWifiParam wifi_param;
	char configured_ssid[32];
	char dev_name[32];
	const char *ssid;
	const char *pwd = TARGET_AP_PWD;

	if (argc > 1 && argv[1] && argv[1][0])
		ssid = argv[1];
	else
		ssid = get_saved_or_default_ssid(configured_ssid, sizeof(configured_ssid));
	if (argc > 2 && argv[2] && argv[2][0])
		pwd = argv[2];

	memset(dev_name, 0, sizeof(dev_name));
	memset(&wifi_param, 0, sizeof(wifi_param));
	snprintf(dev_name, sizeof(dev_name), "%s", ssid);
	printf("[hnd_dbg][test] ap_setup ssid=%s pwd=%s devName=%s targetIp=%s mask=%s\n",
	       ssid, pwd, dev_name, TARGET_AP_IP, TARGET_AP_MASK);

	int ret = prop_api.PutProperty(PROP_SYSTEM_DEVNAME, dev_name, sizeof(dev_name));
	if (ret) {
		printf("[hdmi_net_display_test] set dev name failed, ret=%d, continue\n", ret);
	}

	ret = net_mgr_api.Active(false);
	if (ret)
		printf("[hdmi_net_display_test] active request ret=%d, continue and check state\n", ret);

	snprintf(wifi_param.hostapInfo.pwd, sizeof(wifi_param.hostapInfo.pwd), "%s", pwd);
	wifi_param.hostapInfo.wifiMode = WIFI_FREQ_MODE_5G;
#if defined(BR2_PACKAGE_PREBUILTS_AIC8800D)
	wifi_param.hostapInfo.channel5G = 0;
#elif defined(BR2_PACKAGE_PREBUILTS_RTL8733BU) && defined(__HCRTOS__)
	wifi_param.hostapInfo.channel5G = g_ap_channel_5g;
#else
	wifi_param.hostapInfo.channel5G = 44;
#endif
	wifi_param.hostapInfo.channel24G = 1;
	printf("[hnd_dbg][test] SetWifiParam mode=%d ch24=%d ch5=%d pwd=%s\n",
	       wifi_param.hostapInfo.wifiMode, wifi_param.hostapInfo.channel24G,
	       wifi_param.hostapInfo.channel5G, wifi_param.hostapInfo.pwd);

	ret = net_prop_api.SetWifiParam(wifi_param);
	if (ret)
		printf("[hdmi_net_display_test] set wifi param request ret=%d, continue\n", ret);

	prop_api.SaveAll();

#if defined(BR2_PACKAGE_PREBUILTS_AIC8800D)
	ret = configure_aic8800d_acs(net_mgr_api);
	if (ret)
		printf("[hdmi_net_display_test] configure AIC8800D ACS failed ret=%d, continue\n",
		       ret);
#endif

	snprintf(HCCAST_HOSTAP_IP, sizeof(HCCAST_HOSTAP_IP), "%s", TARGET_AP_IP);
	snprintf(HCCAST_HOSTAP_GW, sizeof(HCCAST_HOSTAP_GW), "%s", TARGET_AP_IP);
	snprintf(HCCAST_HOSTAP_MASK, sizeof(HCCAST_HOSTAP_MASK), "%s", TARGET_AP_MASK);
	printf("[hnd_dbg][test] HCCAST_HOSTAP ip=%s gw=%s mask=%s\n",
	       HCCAST_HOSTAP_IP, HCCAST_HOSTAP_GW, HCCAST_HOSTAP_MASK);

	ret = net_mgr_api.HostapEnable();
	if (ret)
		printf("[hdmi_net_display_test] hostap enable request ret=%d, continue and check state\n", ret);

#if defined(HND_CONFIG_UDP_BROADCAST)
	{
		HSVC::HdmiNetDisplayApi api;
		ret = api.SetApB2uFlags((uint8_t)HND_AP_B2U_FLAGS_SRC,
					(uint8_t)HND_AP_B2U_FLAGS_FWD);
		printf("[hdmi_net_display_test] ap_b2u apply: src=0x%x fwd=0x%x ret=%d\n",
		       (unsigned int)HND_AP_B2U_FLAGS_SRC,
		       (unsigned int)HND_AP_B2U_FLAGS_FWD, ret);
	}
#endif

	printf("[hdmi_net_display_test] AP started:\n");
	printf("  ssid: %s\n", dev_name);
	printf("  pwd : %s\n", pwd);
	printf("  ip  : %s\n", TARGET_AP_IP);
	printf("  mask: %s\n", TARGET_AP_MASK);
	return wait_ap_started(10000);
}

static int ap_b2u_cmd(int argc, char **argv)
{
	unsigned int src = HND_AP_B2U_FLAGS_SRC;
	unsigned int fwd = HND_AP_B2U_FLAGS_FWD;
	HSVC::HdmiNetDisplayApi api;

	if (argc > 1 && argv[1] && argv[1][0])
		src = (unsigned int)strtoul(argv[1], NULL, 0);
	if (argc > 2 && argv[2] && argv[2][0])
		fwd = (unsigned int)strtoul(argv[2], NULL, 0);

	int ret = api.SetApB2uFlags((uint8_t)src, (uint8_t)fwd);
	printf("[hdmi_net_display_test] ap_b2u set: src=0x%x fwd=0x%x ret=%d\n",
	       src, fwd, ret);
	return ret;
}

static int sta_connect_cmd(int argc, char **argv)
{
	HSVC::NetMgrApi net_mgr_api;
	HsvcNetMgrWifiConnectReq req;
	char configured_ssid[32];
	const char *ssid = get_saved_or_default_ssid(configured_ssid, sizeof(configured_ssid));
	const char *pwd = TARGET_AP_PWD;
	bool auto_connect = true;

	if (argc > 1 && argv[1] && argv[1][0])
		ssid = argv[1];
	if (argc > 2 && argv[2] && argv[2][0])
		pwd = argv[2];
	if (argc > 3 && argv[3] && argv[3][0])
		auto_connect = atoi(argv[3]) ? true : false;

	memset(&req, 0, sizeof(req));
	snprintf(req.ssid, sizeof(req.ssid), "%s", ssid);
	snprintf(req.pwd, sizeof(req.pwd), "%s", pwd);
	req.autoConnect = auto_connect;
	req.forceUpdatePwd = true;
	req.encryptMode = HSVC_PROPERTY_WIFI_ENCRYPT_MODE_WPA_WPA2;

	int ret = net_mgr_api.Active();
	if (ret)
		printf("[hdmi_net_display_test] active request ret=%d, continue and connect\n", ret);

#if defined(BR2_PACKAGE_PREBUILTS_AIC8800D) && defined(__HCRTOS__)
	hnd_set_sta_scan_channels_5g();
#endif

	ret = net_mgr_api.Connect(req);
	printf("[hdmi_net_display_test] sta connect ret=%d ssid=%s autoConnect=%d\n",
	       ret, req.ssid, req.autoConnect);
	//return wait_sta_connected_and_got_ip(15000);
	return 0;
}

static int ap_wps_pbc_cmd(int argc, char **argv)
{
	HSVC::NetMgrApi net_mgr_api;
	HsvcNetMgrWpsPbcReq req;

	memset(&req, 0, sizeof(req));
	req.timeoutMs = 120000;
	if (argc > 1 && argv[1] && argv[1][0])
		req.timeoutMs = atoi(argv[1]) * 1000;

	int ret = net_mgr_api.HostapWpsPbc(req);
	printf("[hdmi_net_display_test] ap_wps_pbc ret=%d timeout_ms=%d\n"
	       "  (ensure ap_setup done first; wait WPS notify / peer sta_wps_pbc)\n",
	       ret, req.timeoutMs);
	return ret;
}

static int sta_wps_pbc_cmd(int argc, char **argv)
{
	HSVC::NetMgrApi net_mgr_api;
	HsvcNetMgrWpsPbcReq req;

	memset(&req, 0, sizeof(req));
	req.timeoutMs = 120000;
	if (argc > 1 && argv[1] && argv[1][0])
		req.timeoutMs = atoi(argv[1]) * 1000;
	if (argc > 2 && argv[2] && argv[2][0])
		snprintf(req.bssid, sizeof(req.bssid), "%s", argv[2]);

	/* Ensure STA/wpa is up before WPS. */
	int ret = net_mgr_api.Active();
	if (ret)
		printf("[hdmi_net_display_test] active ret=%d, continue WPS\n", ret);

	ret = net_mgr_api.StaWpsPbc(req);
	printf("[hdmi_net_display_test] sta_wps_pbc ret=%d timeout_ms=%d bssid=%s\n"
	       "  (start Source ap_wps_pbc in the same window; cred will be saved on success)\n",
	       ret, req.timeoutMs, req.bssid[0] ? req.bssid : "(any)");
	return ret;
}

static int wps_pbc_cancel_cmd(int argc, char **argv)
{
	(void)argc;
	(void)argv;
	HSVC::NetMgrApi net_mgr_api;
	int ret = net_mgr_api.WpsPbcCancel();
	printf("[hdmi_net_display_test] wps_pbc_cancel ret=%d\n", ret);
	return ret;
}

static void call_sta_connect_ssid(const char *ssid)
{
	char cmd[] = "sta_connect";
	char ssid_arg[32];
	char *argv[3];

	if (ssid == NULL || ssid[0] == '\0') {
		argv[0] = cmd;
		argv[1] = NULL;
		sta_connect_cmd(1, argv);
		return;
	}
	snprintf(ssid_arg, sizeof(ssid_arg), "%s", ssid);
	argv[0] = cmd;
	argv[1] = ssid_arg;
	argv[2] = NULL;
	sta_connect_cmd(2, argv);
}

static int sta_disconnect_cmd(int argc, char **argv)
{
	(void)argc;
	(void)argv;

	HSVC::NetMgrApi net_mgr_api;
	int ret = net_mgr_api.Disconnect();
	printf("[hdmi_net_display_test] sta disconnect ret=%d\n", ret);
	return ret;
}

static int net_info_cmd(int argc, char **argv)
{
	(void)argc;
	(void)argv;

	HSVC::NetMgrApi net_mgr_api;
	HsvcNetMgrNetInfo info;

	memset(&info, 0, sizeof(info));
	int ret = net_mgr_api.GetNetInfo(info);
	if (ret) {
		printf("[hdmi_net_display_test] get net info failed, ret=%d\n", ret);
		return ret;
	}

	printf("[hdmi_net_display_test] state=%d wifiOnOff=%d dev=%s\n",
	       info.state, info.wifiOnOff, info.devName);
	printf("  sta : ssid=%s ip=%s mask=%s gw=%s if=%s quality=%d freq=%d\n",
	       info.sta.ssid, info.sta.ip, info.sta.netmask, info.sta.gateway,
	       info.sta.ifname, info.sta.quality, info.sta.freq);
	printf("  ap  : ssid=%s ip=%s mask=%s if=%s staNum=%d freq=%d\n",
	       info.ap.ssid, info.ap.ip, info.ap.netmask, info.ap.ifname,
	       info.ap.staNum, info.ap.freq);
	printf("  p2p : if=%s freq=%d\n", info.p2p.ifname, info.p2p.freq);
#if defined(BR2_PACKAGE_PREBUILTS_AIC8800D)
	{
		HsvcNetMgrAcsStatus acs;
		memset(&acs, 0, sizeof(acs));
		if (!net_mgr_api.GetAcsStatus(acs)) {
			printf("  acs : state=%d band=%d cfgCh=%d selCh=%d freq=%d err=%d msg=%s\n",
			       acs.state, acs.band, acs.configuredChannel,
			       acs.selectedChannel, acs.selectedFreq,
			       acs.lastError, acs.lastErrorMsg);
		}
	}
#endif
	return 0;
}

static int wait_ap_started(int timeout_ms)
{
	HSVC::NetMgrApi net_mgr_api;
	HsvcNetMgrNetInfo info;
	const int poll_interval_us = 200 * 1000;
	int waited_ms = 0;

	while (waited_ms < timeout_ms) {
		memset(&info, 0, sizeof(info));
		if (!net_mgr_api.GetNetInfo(info)) {
			if (info.ap.ifname[0] != '\0' || info.ap.ip[0] != '\0' ||
			    info.state == HSVC_NETMGR_STATE_AP_MODE ||
			    info.state == HSVC_NETMGR_STATE_P2PAP_MODE) {
				printf("[hdmi_net_display_test] AP ready: state=%d if=%s ip=%s ssid=%s staNum=%d\n",
				       info.state, info.ap.ifname, info.ap.ip, info.ap.ssid,
				       info.ap.staNum);
				return 0;
			}
		}

		usleep(poll_interval_us);
		waited_ms += poll_interval_us / 1000;
	}

	printf("[hdmi_net_display_test] wait AP ready timeout (%d ms)\n", timeout_ms);
	return -1;
}

static int wait_sta_connected_and_got_ip(int timeout_ms)
{
	HSVC::NetMgrApi net_mgr_api;
	HsvcNetMgrNetInfo info;
	const int poll_interval_us = 200 * 1000;
	int waited_ms = 0;

	while (waited_ms < timeout_ms) {
		memset(&info, 0, sizeof(info));
		if (!net_mgr_api.GetNetInfo(info)) {
			if (info.sta.ip[0] != '\0' && strcmp(info.sta.ip, "0.0.0.0") != 0) {
				printf("[hdmi_net_display_test] STA connected: state=%d if=%s ip=%s ssid=%s\n",
				       info.state, info.sta.ifname, info.sta.ip, info.sta.ssid);
				return 0;
			}
		}

		usleep(poll_interval_us);
		waited_ms += poll_interval_us / 1000;
	}

	printf("[hdmi_net_display_test] wait STA connect/get ip timeout (%d ms)\n", timeout_ms);
	return -1;
}

#if defined(HND_CONFIG_AUTO_START)
static bool mac_is_valid(const unsigned char *mac)
{
	if (mac == NULL)
		return false;

	return mac[0] != 0 || mac[1] != 0 || mac[2] != 0 ||
	       mac[3] != 0 || mac[4] != 0 || mac[5] != 0;
}

static bool net_info_has_wifi_device(const HsvcNetMgrNetInfo &info)
{
	return mac_is_valid(info.mac) || info.devName[0] != '\0' ||
	       info.state != HSVC_NETMGR_STATE_NODEVICE;
}

static bool poll_wifi_device_detected(HsvcNetMgrNetInfo *info)
{
	HSVC::NetMgrApi net_mgr_api;

	if (!net_mgr_api.IsServiceValid())
		return false;

	memset(info, 0, sizeof(*info));
	if (net_mgr_api.GetNetInfo(*info))
		return false;

	return net_info_has_wifi_device(*info);
}

static int wait_wifi_device_detected(int timeout_ms)
{
	HsvcNetMgrNetInfo info;
	const int poll_interval_us = 200 * 1000;
	int waited_ms = 0;

	while (waited_ms < timeout_ms) {
		if (poll_wifi_device_detected(&info)) {
			printf("[hdmi_net_display_test] WiFi detected: state=%d dev=%s "
			       "mac=%02x:%02x:%02x:%02x:%02x:%02x\n",
			       info.state, info.devName, info.mac[0], info.mac[1],
			       info.mac[2], info.mac[3], info.mac[4], info.mac[5]);
			return 0;
		}

		usleep(poll_interval_us);
		waited_ms += poll_interval_us / 1000;
	}

	printf("[hdmi_net_display_test] wait WiFi detect timeout (%d ms)\n", timeout_ms);
	return -1;
}
#endif

#if !defined(BR2_PACKAGE_HC_EXAMPLES_HDMI_NET_DISPLAY_TEST_ROLE_SINK)
// #include <nuttx/mtd/mtd.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <fcntl.h>

extern "C" int get_mtd_device_index_nm(const char *name);
static int api_get_mtdblock_devpath(char *devpath, int len, const char *partname)
{
    int part_idx = get_mtd_device_index_nm(partname);
    if (part_idx >= 0)
        snprintf(devpath, len, "/dev/mtdblock%d", part_idx);

    printf("%s(), line:%d, partname:%s, part_idx:%d\n", __func__, __LINE__, partname, part_idx);
    return part_idx;
}

static int hdcpkey_load(uint8_t *key)
{
    int fd = -1;
    int ret = -1;

    char devpath[64] = {0};
    ret = api_get_mtdblock_devpath(devpath, sizeof(devpath), "individual");
	if (ret < 0) {
        printf("Error: get_mtdblock_devpath failed\n");
        return -1;
    }

    printf("%s devpath:%s\n", __func__, devpath);
    fd = open(devpath, O_RDONLY);
    if (fd < 0) {
        printf("Error:  Open %s failed\n", devpath);
        return -1;
    }

    memset(key, 0, HDCP_KEY_LEN);
    read(fd, key,HDCP_KEY_LEN);
    close(fd);
    int i = 0;
    for(i = 0; i< HDCP_KEY_LEN; i++)
        printf("%02x ", key[i]);
    printf("\n");

	return 0;
}

static void source_fill_default_hdcp_key(HsvcHdmiNetDisplaySourceStartReq *req)
{
	int i;

	if (!req)
		return;

	if (hdcpkey_load(req->hdcpKey) < 0) {
		return;
	}

	/* Erased flash is typically 0xff; treat all-0xff as an invalid key. */
	for (i = 0; i < HDCP_KEY_LEN; i++) {
		if (req->hdcpKey[i] != 0xff)
			break;
	}

	if (i == HDCP_KEY_LEN) {
		return;
	}

	req->hdcpKeyValid = true;
	req->hdcpKeyEncrypted = 1;
	req->hdcpKeySeed = 0;
}
#endif

static int source_start_cmd(int argc, char **argv)
{
	HSVC::HdmiNetDisplayApi api;
	HsvcHdmiNetDisplaySourceStartReq req;
	int opt;

	memset(&req, 0, sizeof(req));
	req.transportMode = HND_DEFAULT_TRANSPORT;
	req.encType = HND_DEFAULT_ENC;
	req.audioPath = hsvc_hdmi_net_display_audio_data_path_new(
		HSVC_HDMI_NET_DISPLAY_AUDIO_INPUT_I2SI,
		HSVC_HDMI_NET_DISPLAY_AUDIO_OUTPUT_KSHM);
	req.videoPath = HSVC_HDMI_NET_DISPLAY_VIDEO_PATH_TO_KSHM;
	req.audioCache = 8;
	req.videoCache = 8;
	req.idrInterval = HND_DEFAULT_IDR_INTERVAL;
	printf("bitrate:%d\n", HND_DEFAULT_H264_BITRATE);
	req.idrSize = 350;
	req.bitPerSecond = HND_DEFAULT_H264_BITRATE;
	req.fixedIntraQp = HND_DEFAULT_H264_FIXED_INTRA_QP;
	req.h264AdaptFieldMask = HND_DEFAULT_H264_ADAPT_FIELD_MASK;
	req.handleSinkIdrRequest = HND_DEFAULT_HANDLE_SINK_IDR_REQUEST;
	req.broadcastMode = HND_DEFAULT_BROADCAST_MODE;
	req.hdmiPort = HND_DEFAULT_HDMI_PORT;
	snprintf(req.serverIp, sizeof(req.serverIp), "%s", TARGET_SERVER_IP);
#if !defined(BR2_PACKAGE_HC_EXAMPLES_HDMI_NET_DISPLAY_TEST_ROLE_SINK)
	source_fill_default_hdcp_key(&req);
#endif

	opterr = 0;
	optind = 1;
	while ((opt = getopt(argc, argv, "s:t:x:a:v:m:n:g:k:b:f:A:I:B:h")) != -1) {
		switch (opt) {
		case 's':
			snprintf(req.serverIp, sizeof(req.serverIp), "%s", optarg);
			break;
		case 't':
			req.transportMode = (HsvcHdmiNetDisplayTransportMode)atoi(optarg);
			break;
		case 'x':
			req.encType = (HsvcHdmiNetDisplayEncType)atoi(optarg);
			break;
		case 'a':
			req.audioPath = (HsvcHdmiNetDisplayAudioPath)strtoul(optarg, NULL, 0);
			break;
		case 'v':
			req.videoPath = (HsvcHdmiNetDisplayVideoPath)atoi(optarg);
			break;
		case 'm':
			req.audioCache = atoi(optarg);
			break;
		case 'n':
			req.videoCache = atoi(optarg);
			break;
		case 'g':
			req.idrInterval = atoi(optarg);
			break;
		case 'k':
			req.idrSize = atoi(optarg);
			break;
		case 'b':
			req.bitPerSecond = atoi(optarg);
			break;
		case 'f':
			req.fixedIntraQp = atoi(optarg);
			break;
		case 'A':
			req.h264AdaptFieldMask = (uint32_t)strtoul(optarg, NULL, 0);
			break;
		case 'I':
			req.handleSinkIdrRequest = atoi(optarg) ? true : false;
			break;
		case 'B':
			req.broadcastMode = atoi(optarg) ? true : false;
			break;
		case 'h':
			print_usage();
			return 0;
		default:
			print_usage();
			return -1;
		}
	}

	printf("[hdmi_net_display_test] source cfg: ip=%s transport=%d broadcast=%d enc=%d "
	       "audioPath=%u videoPath=%d aCache=%d vCache=%d idrInterval=%d "
	       "idrSizeKB=%d bitPerSecond=%d fixedIntraQp=%d adaptMask=0x%08x "
	       "handleSinkIdr=%d hdcpKey=%d\n",
	       req.serverIp, req.transportMode, req.broadcastMode ? 1 : 0, req.encType,
	       (unsigned int)req.audioPath, req.videoPath, req.audioCache, req.videoCache,
	       req.idrInterval, req.idrSize, req.bitPerSecond, req.fixedIntraQp,
	       (unsigned int)req.h264AdaptFieldMask, req.handleSinkIdrRequest ? 1 : 0,
	       req.hdcpKeyValid ? 1 : 0);

	int ret = api.StartSource(req);
	printf("[hdmi_net_display_test] start source ret=%d\n", ret);
#if !defined(BR2_PACKAGE_HC_EXAMPLES_HDMI_NET_DISPLAY_TEST_ROLE_SINK) && defined(__HCRTOS__)
	if (ret == 0)
		ensure_source_hdmi_rx_events();
#endif
	return ret;
}

static int sink_start_cmd(int argc, char **argv)
{
	HSVC::HdmiNetDisplayApi api;
	HsvcHdmiNetDisplaySinkStartReq req;
	int opt;

	memset(&req, 0, sizeof(req));
	req.transportMode = HND_DEFAULT_TRANSPORT;
	req.broadcastMode = HND_DEFAULT_BROADCAST_MODE;

	opterr = 0;
	optind = 1;
	while ((opt = getopt(argc, argv, "t:B:h")) != -1) {
		switch (opt) {
		case 't':
			req.transportMode = (HsvcHdmiNetDisplayTransportMode)atoi(optarg);
			break;
		case 'B':
			req.broadcastMode = atoi(optarg) ? true : false;
			break;
		case 'h':
			print_usage();
			return 0;
		default:
			print_usage();
			return -1;
		}
	}

	printf("[hdmi_net_display_test] sink cfg: transport=%d broadcast=%d\n",
	       req.transportMode, req.broadcastMode ? 1 : 0);

	api.SetDebugMask(0x80);

	int ret = api.StartSink(req);
	printf("[hdmi_net_display_test] start sink ret=%d\n", ret);
#if defined(HND_ENABLE_LVGL_UI)
	if (ret != 0)
		printf("[hdmi_net_display_test] keep UI after sink start failed\n");
#endif
	return ret;
}

static int stop_cmd(int argc, char **argv)
{
	(void)argc;
	(void)argv;

	HSVC::HdmiNetDisplayApi api;
	int ret = api.Stop();
#if defined(HND_ENABLE_LVGL_UI)
	printf("[hdmi_net_display_test] keep UI after service stop\n");
#endif
	printf("[hdmi_net_display_test] stop ret=%d\n", ret);
	return ret;
}

static int ui_start_cmd(int argc, char **argv)
{
	(void)argc;
	(void)argv;

#if defined(HND_ENABLE_LVGL_UI)
	int ret = hdmi_net_display_ui_start();
	printf("[hdmi_net_display_test] ui_start ret=%d\n", ret);
	return ret;
#else
	printf("[hdmi_net_display_test] UI is disabled; select sink role to build LVGL UI\n");
	return -1;
#endif
}

static int ui_stop_cmd(int argc, char **argv)
{
	(void)argc;
	(void)argv;

#if defined(HND_ENABLE_LVGL_UI)
	hdmi_net_display_ui_stop();
	printf("[hdmi_net_display_test] ui_stop ok\n");
	return 0;
#else
	printf("[hdmi_net_display_test] UI is disabled; select sink role to build LVGL UI\n");
	return -1;
#endif
}

static int status_cmd(int argc, char **argv)
{
	(void)argc;
	(void)argv;

	HSVC::HdmiNetDisplayApi api;
	HsvcHdmiNetDisplayStatus status;

	memset(&status, 0, sizeof(status));
	int ret = api.GetStatus(status);
	if (ret) {
		printf("[hdmi_net_display_test] get status failed, ret=%d\n", ret);
		return ret;
	}

	printf("[hdmi_net_display_test] state=%d running=%d connected=%d role=%d "
	       "transport=%d enc=%d server=%s lastError=%d audioOnlyNoVideo=%d\n",
	       status.state, status.running, status.connected, status.role,
	       status.transportMode, status.encType, status.serverIp, status.lastError,
	       status.audioOnlyNoVideo);
	return 0;
}

static int update_h264_enc_param_cmd(int argc, char **argv)
{
	HSVC::HdmiNetDisplayApi api;
	HsvcHdmiNetDisplayH264EncParamReq req;
	int opt;

	memset(&req, 0, sizeof(req));
	req.intraPicRate = -1;
	req.bitPerSecond = -1;
	req.qpMin = -1;
	req.qpMax = -1;
	req.qpHdr = -1;
	req.fixedIntraQp = -1;

	opterr = 0;
	optind = 1;
	while ((opt = getopt(argc, argv, "i:b:n:x:q:f:h")) != -1) {
		switch (opt) {
		case 'i':
			req.intraPicRate = atoi(optarg);
			break;
		case 'b':
			req.bitPerSecond = atoi(optarg);
			break;
		case 'n':
			req.qpMin = atoi(optarg);
			break;
		case 'x':
			req.qpMax = atoi(optarg);
			break;
		case 'q':
			req.qpHdr = atoi(optarg);
			break;
		case 'f':
			req.fixedIntraQp = atoi(optarg);
			break;
		case 'h':
			print_usage();
			return 0;
		default:
			print_usage();
			return -1;
		}
	}

	printf("[hdmi_net_display_test] update h264 enc param: intra=%d bps=%d "
	       "qpMin=%d qpMax=%d qpHdr=%d fixedIntraQp=%d\n",
	       req.intraPicRate, req.bitPerSecond, req.qpMin, req.qpMax,
	       req.qpHdr, req.fixedIntraQp);
	return api.UpdateH264EncParam(req);
}

static int debug_cmd(int argc, char **argv)
{
	HSVC::HdmiNetDisplayApi api;
	uint32_t mask;

	if (argc < 2 || argv[1] == NULL || argv[1][0] == '\0') {
		print_usage();
		return -1;
	}

	mask = (uint32_t)strtoul(argv[1], NULL, 0);
	int ret = api.SetDebugMask(mask);
	printf("[hdmi_net_display_test] debug mask=0x%08x ret=%d\n", (unsigned int)mask, ret);
	return ret;
}

static int h264_adapt_fields_cmd(int argc, char **argv)
{
	HSVC::HdmiNetDisplayApi api;
	uint32_t mask;

	if (argc < 2 || argv[1] == NULL || argv[1][0] == '\0') {
		print_usage();
		return -1;
	}

	mask = (uint32_t)strtoul(argv[1], NULL, 0);
	int ret = api.SetH264AdaptFieldMask(mask);
	printf("[hdmi_net_display_test] h264 adapt field mask=0x%08x ret=%d\n",
	       (unsigned int)mask, ret);
	return ret;
}

static int request_h264_idr_cmd(int argc, char **argv)
{
	(void)argc;
	(void)argv;

	HSVC::HdmiNetDisplayApi api;
	int ret = api.RequestH264Idr();
	if (ret != 0) {
		printf("[hdmi_net_display_test] RequestH264Idr failed, ret=%d "
		       "(need source H264 running)\n",
		       ret);
		return -1;
	}

	printf("[hdmi_net_display_test] RequestH264Idr ok\n");
	return 0;
}

static int viddec_show_mosaic_on_err_cmd(int argc, char **argv)
{
	int enable = 1;

	if (argc > 1 && argv[1] != NULL && argv[1][0] != '\0')
		enable = atoi(argv[1]) ? 1 : 0;

	HSVC::HdmiNetDisplayApi api;
	int ret = api.SetViddecShowMosaicOnErr(enable);
	if (ret != 0) {
		printf("[hdmi_net_display_test] SetViddecShowMosaicOnErr(%d) failed, ret=%d "
		       "(need sink_start running; source role unsupported)\n",
		       enable, ret);
		return -1;
	}

	printf("[hdmi_net_display_test] SetViddecShowMosaicOnErr(%d) ok\n", enable);
	return 0;
}

#if defined(HND_CONFIG_AUTO_START)
typedef void (*HndWorkFn)(void *arg);

struct HndWork {
	HndWorkFn fn;
	void *arg;
};

#if defined(HND_CONFIG_AUTO_START_SINK)
static pthread_mutex_t g_sink_auto_mutex;
static bool g_sink_auto_mutex_inited = false;
static bool g_sink_auto_target_running = false;
static bool g_sink_auto_running = false;
static bool g_sink_auto_busy = false;

static void init_sink_auto_state(void)
{
	if (g_sink_auto_mutex_inited)
		return;

	pthread_mutex_init(&g_sink_auto_mutex, NULL);
	g_sink_auto_mutex_inited = true;
}

static void set_sink_auto_target(bool running)
{
	init_sink_auto_state();
	pthread_mutex_lock(&g_sink_auto_mutex);
	g_sink_auto_target_running = running;
	pthread_mutex_unlock(&g_sink_auto_mutex);
}
#endif

static void *hnd_work_thread(void *arg)
{
	HndWork *work = (HndWork *)arg;

	if (work != NULL) {
		work->fn(work->arg);
		free(work);
	}
	return NULL;
}

static void queue_hnd_work(HndWorkFn fn, void *arg)
{
	HndWork *work;
	pthread_t tid;
	int ret;

	if (fn == NULL)
		return;

	work = (HndWork *)malloc(sizeof(*work));
	if (work == NULL) {
		printf("[hdmi_net_display_test] malloc work failed, run inline\n");
		fn(arg);
		return;
	}
	work->fn = fn;
	work->arg = arg;

	ret = pthread_create(&tid, NULL, hnd_work_thread, work);
	if (ret != 0) {
		printf("[hdmi_net_display_test] pthread_create work failed: %d, run inline\n", ret);
		free(work);
		fn(arg);
		return;
	}

	pthread_detach(tid);
}

#if defined(HND_CONFIG_AUTO_START)
static void HdmiNetMgrStartWork(void *arg);
static void HdmiNetMgrStopWork(void *arg);
#if defined(HND_CONFIG_AUTO_START_SINK)
static void HdmiNetMgrPairHitConnectWork(void *arg);
#endif
#endif

#if !defined(BR2_PACKAGE_HC_EXAMPLES_HDMI_NET_DISPLAY_TEST_ROLE_SINK)
#if defined(HND_CONFIG_AUTO_START_SOURCE)
static volatile int g_source_ap_ready = 0;

static void source_try_auto_start(void);
static void source_try_auto_stop(void);

static void source_try_auto_start(void)
{
	if (g_source_ap_ready)
		queue_hnd_work(HdmiNetMgrStartWork, NULL);
}

static void source_try_auto_stop(void)
{
	queue_hnd_work(HdmiNetMgrStopWork, NULL);
}
#endif
#endif

#if defined(BR2_PACKAGE_HC_EXAMPLES_HDMI_NET_DISPLAY_TEST_ROLE_SINK) && defined(__HCRTOS__)
static volatile int g_hdmi_tx_plugin = 0;

static void sink_apply_tv_mode_auto(void)
{
	if (g_pair_active || g_paired_via_edid) {
		printf("[hdmi_net_display_test] SetTvMode skipped "
		       "(pair_active=%d paired_via_edid=%d)\n",
		       g_pair_active, g_paired_via_edid);
		return;
	}

	HSVC::HdmiTxApi hdmitx;
	int ret = hdmitx.SetTvMode(HSVC_HDMITX_TVMODE_AUTO);

	printf("[hdmi_net_display_test] SetTvMode(AUTO) ret=%d\n", ret);
}

#if defined(HND_CONFIG_AUTO_START_SINK) && defined(HND_SSID_FROM_EDID)
static void sink_on_hdmi_tx_connect(void)
{
	g_hdmi_tx_plugin = 1;
	sink_apply_tv_mode_auto();
	set_sink_auto_target(true);
	queue_hnd_work(HdmiNetMgrStartWork, NULL);
}

static void sink_on_hdmi_tx_edid_ready(void)
{
	char ssid[32];
	int pr;

	/*
	 * Accept HIT anytime until paired: Source may inject HNDP after Sink
	 * already timed out or saw a pre-inject default EDID.
	 */
	init_pair_mutex();
	pthread_mutex_lock(&g_pair_mutex);
	if (!g_paired_via_edid) {
		int window_done = g_pair_window_done;

		pr = sink_try_pair_from_edid_once(ssid, sizeof(ssid));
		if (pr == HND_PAIR_RESULT_HIT) {
			g_pair_window_done = 1;
			g_pair_window_result = pr;
			g_pair_active = 0;
			g_paired_via_edid = 1;
			pthread_mutex_unlock(&g_pair_mutex);
			printf("[hdmi_net_display_test] EDIDREADY pair HIT ssid=%s\n",
			       g_pair_hit_ssid);
			queue_hnd_work(HdmiNetMgrPairHitConnectWork, NULL);
			return;
		}
		pthread_mutex_unlock(&g_pair_mutex);
		if (!window_done)
			return; /* boot poller still waiting for HNDP */
		/* Window already ended without HIT: refresh TV mode for plain EDID. */
		sink_apply_tv_mode_auto();
		return;
	}
	pthread_mutex_unlock(&g_pair_mutex);

	/* Paired session: sink_apply_tv_mode_auto skips until TX disconnect. */
	sink_apply_tv_mode_auto();
}
#elif defined(HND_CONFIG_AUTO_START_SINK)
static void sink_on_hdmi_tx_connect(void)
{
	g_hdmi_tx_plugin = 1;
	sink_apply_tv_mode_auto();
	set_sink_auto_target(true);
	queue_hnd_work(HdmiNetMgrStartWork, NULL);
}

static void sink_on_hdmi_tx_edid_ready(void)
{
	sink_apply_tv_mode_auto();
}
#else
static void sink_on_hdmi_tx_connect(void)
{
	g_hdmi_tx_plugin = 1;
	sink_apply_tv_mode_auto();
}

static void sink_on_hdmi_tx_edid_ready(void)
{
	sink_apply_tv_mode_auto();
}
#endif

static void sink_query_hdmi_tx_plugin(void)
{
	int fd;
	uint32_t hotplug = 0;

	fd = open("/dev/hdmi", O_RDWR);
	if (fd < 0) {
		printf("[hdmi_net_display_test] HDMI TX hotplug query: open /dev/hdmi failed errno=%d\n",
		       errno);
		return;
	}
	if (ioctl(fd, HDMI_TX_GET_HOTPLUG_STATUS, &hotplug) != 0) {
		printf("[hdmi_net_display_test] HDMI TX hotplug query: ioctl failed errno=%d\n",
		       errno);
		close(fd);
		return;
	}
	close(fd);

	printf("[hdmi_net_display_test] HDMI TX hotplug query=%u\n", (unsigned int)hotplug);
	if (!hotplug)
		return;

	g_hdmi_tx_plugin = 1;

	{
		hudi_handle handle = NULL;
		hdmi_edidinfo_t edid;

		if (hudi_hdmi_open(&handle) == 0) {
			if (hudi_hdmi_edid_info_get(handle, &edid) == 0)
				sink_apply_tv_mode_auto();
			hudi_hdmi_close(handle);
		}
	}

#if defined(HND_CONFIG_AUTO_START_SINK)
	set_sink_auto_target(true);
#endif
}

static int sink_hdmi_tx_event_cb(unsigned long ev, void *arg, void *user_data)
{
	(void)arg;
	(void)user_data;

	if (ev == HDMI_TX_NOTIFY_CONNECT) {
		printf("[hdmi_net_display_test] HDMI TX plugin (ev=%lu)\n",
		       (unsigned long)ev);
		sink_on_hdmi_tx_connect();
	} else if (ev == HDMI_TX_NOTIFY_EDIDREADY) {
		printf("[hdmi_net_display_test] HDMI TX EDID ready (ev=%lu)\n",
		       (unsigned long)ev);
		sink_on_hdmi_tx_edid_ready();
	} else if (ev == HDMI_TX_NOTIFY_DISCONNECT) {
		printf("[hdmi_net_display_test] HDMI TX plugout\n");
		g_hdmi_tx_plugin = 0;
		g_paired_via_edid = 0;
		/* Allow re-pair on next plug (spec: re-plug can overwrite SSID). */
		init_pair_mutex();
		pthread_mutex_lock(&g_pair_mutex);
		g_pair_window_done = 0;
		g_pair_window_result = HND_PAIR_RESULT_NO_EDID;
		g_pair_active = 0;
		g_pair_hit_ssid[0] = '\0';
		pthread_mutex_unlock(&g_pair_mutex);
#if defined(HND_CONFIG_AUTO_START_SINK)
		set_sink_auto_target(false);
		queue_hnd_work(HdmiNetMgrStopWork, NULL);
#endif
	}
	return 0;
}

static void init_sink_hdmi_tx(void)
{
	hudi_sysnotify_event_register(HDMI_TX_NOTIFY_CONNECT, sink_hdmi_tx_event_cb, NULL);
	hudi_sysnotify_event_register(HDMI_TX_NOTIFY_DISCONNECT, sink_hdmi_tx_event_cb, NULL);
	hudi_sysnotify_event_register(HDMI_TX_NOTIFY_EDIDREADY, sink_hdmi_tx_event_cb, NULL);
	sink_query_hdmi_tx_plugin();
	printf("[hdmi_net_display_test] sink HDMI TX events registered "
	       "(hotplug query + SetTvMode AUTO on CONNECT)\n");
}
#endif

static void call_ap_setup_default(void)
{
	char cmd[] = "ap_setup";
	char *argv[] = { cmd, NULL };

	ap_setup_cmd(1, argv);
}

#if defined(HND_CONFIG_AUTO_START_SINK)
#define HND_WIFI_RECONNECT_SETTLE_MS 500

static pthread_mutex_t g_wifi_reconnect_mutex;
static bool g_wifi_reconnect_mutex_inited = false;
static bool g_wifi_reconnect_busy = false;
static bool g_wifi_link_connecting = false;

static void init_wifi_reconnect_state(void)
{
	if (g_wifi_reconnect_mutex_inited)
		return;

	pthread_mutex_init(&g_wifi_reconnect_mutex, NULL);
	g_wifi_reconnect_mutex_inited = true;
}

static void clear_wifi_reconnect_busy(void)
{
	init_wifi_reconnect_state();
	pthread_mutex_lock(&g_wifi_reconnect_mutex);
	g_wifi_reconnect_busy = false;
	pthread_mutex_unlock(&g_wifi_reconnect_mutex);
}

static void call_sta_connect_default(void)
{
	call_sta_connect_ssid(NULL);
}

/*
 * Full profile rebuild on connect timeout (same effect as hcscreen
 * app_wifi_reconnect -> hccast_wifi_mgr_connect):
 *   ConnectAbort -> Disconnect -> Connect(forceUpdatePwd)
 * NetMgr Connect eventually calls hccast_wifi_mgr_connect(), which runs
 * REMOVE_NETWORK + ADD_NETWORK + SET_NETWORK + SELECT_NETWORK.
 * (Disconnect alone only does DISCONNECT + DISABLE_NETWORK.)
 *
 * Not triggered on WIFI_DISCONNECTED: NetMgr already auto-reconnects on
 * AP drop via HCCAST_WIFI_DISCONNECT; app-layer reconnect there races it.
 */
static void call_sta_reconnect_default(void)
{
	HSVC::NetMgrApi net_mgr_api;
	HsvcNetMgrWifiConnectReq req;
	HsvcNetMgrWifiDisConnectReq disc_req;
	char configured_ssid[32];
	const char *ssid = get_saved_or_default_ssid(configured_ssid, sizeof(configured_ssid));
	const char *pwd = TARGET_AP_PWD;
	int ret;

	ret = net_mgr_api.ConnectAbort();
	printf("[hdmi_net_display_test] reconnect: connect_abort ret=%d\n", ret);

	usleep(HND_WIFI_RECONNECT_SETTLE_MS * 1000);

	memset(&disc_req, 0, sizeof(disc_req));
	disc_req.autoConnect = true;
	ret = net_mgr_api.Disconnect(disc_req);
	printf("[hdmi_net_display_test] reconnect: disconnect ret=%d\n", ret);

	usleep(HND_WIFI_RECONNECT_SETTLE_MS * 1000);

	memset(&req, 0, sizeof(req));
	snprintf(req.ssid, sizeof(req.ssid), "%s", ssid);
	snprintf(req.pwd, sizeof(req.pwd), "%s", pwd);
	req.autoConnect = true;
	req.forceUpdatePwd = true;
	req.encryptMode = HSVC_PROPERTY_WIFI_ENCRYPT_MODE_WPA_WPA2;

#if defined(BR2_PACKAGE_PREBUILTS_AIC8800D) && defined(__HCRTOS__)
	hnd_set_sta_scan_channels_5g();
#endif

	ret = net_mgr_api.Connect(req);
	printf("[hdmi_net_display_test] reconnect: connect ret=%d ssid=%s "
	       "(expect wpa REMOVE_NETWORK/ADD_NETWORK/SELECT_NETWORK)\n",
	       ret, req.ssid);
}

static void HdmiNetMgrReconnectWork(void *arg);

static void queue_sta_reconnect_work(void)
{
	init_wifi_reconnect_state();
	pthread_mutex_lock(&g_wifi_reconnect_mutex);
	if (g_wifi_reconnect_busy || g_wifi_link_connecting) {
		pthread_mutex_unlock(&g_wifi_reconnect_mutex);
		printf("[hdmi_net_display_test] reconnect skipped: busy=%d connecting=%d\n",
		       g_wifi_reconnect_busy, g_wifi_link_connecting);
		return;
	}
	g_wifi_reconnect_busy = true;
	pthread_mutex_unlock(&g_wifi_reconnect_mutex);
	queue_hnd_work(HdmiNetMgrReconnectWork, NULL);
}
#endif

#if defined(HND_CONFIG_AUTO_START_SOURCE)
static void call_source_start_default(void)
{
	char cmd[] = "source_start";
	char *argv[] = { cmd, NULL };

	source_start_cmd(1, argv);
}
#endif

#if defined(HND_CONFIG_AUTO_START_SINK)
static int call_sink_start_default(void)
{
	char cmd[] = "sink_start";
	char *argv[] = { cmd, NULL };

	return sink_start_cmd(1, argv);
}
#endif

#if defined(HND_CONFIG_AUTO_START)
static int call_service_stop_keep_ui(void)
{
	HSVC::HdmiNetDisplayApi api;
	int ret = api.Stop();
	int stop_ret = ret;

	printf("[hdmi_net_display_test] service stop ret=%d (keep ui)\n", ret);
#if defined(HND_ENABLE_LVGL_UI)
	ret = hdmi_net_display_ui_start();
	printf("[hdmi_net_display_test] restore ui ret=%d\n", ret);
#endif
	return stop_ret;
}
#endif

#if defined(HND_CONFIG_AUTO_START_SINK)
static void HdmiNetMgrPairHitConnectWork(void *arg)
{
	(void)arg;
	printf("[hdmi_net_display_test] pair HIT connect work ssid=%s\n",
	       g_pair_hit_ssid);
	call_sta_connect_ssid(g_pair_hit_ssid);
}
#endif

static void HdmiNetMgrDeviceDetectedWork(void *arg)
{
	(void)arg;

#if defined(HND_CONFIG_AUTO_START_SINK)

#if defined(__HCRTOS__)
#if defined(BR2_PACKAGE_PREBUILTS_AIC8800D)
	hnd_set_sta_scan_channels_5g();
#elif defined(BR2_PACKAGE_PREBUILTS_RTL8733BU)
	{
		int socket_fd = socket(AF_INET, SOCK_DGRAM, 0);
		struct iw_scan_channels *channels;
		struct ifreq ifr;

		if (socket_fd < 0) {
			printf("[hdmi_net_display_test] socket failed: %s\n",
			       strerror(errno));
			return;
		}

		channels = (struct iw_scan_channels *)calloc(1,
			sizeof(struct iw_scan_channels) + sizeof(struct iw_channel_range));
		if (channels == NULL) {
			printf("[hdmi_net_display_test] calloc failed\n");
			close(socket_fd);
			return;
		}
		channels->count = 1;
		channels->channel[0].start = 36;
		channels->channel[0].end = 165;

		memset(&ifr, 0, sizeof(ifr));
		strncpy(ifr.ifr_name, "wlan0", IFNAMSIZ - 1);
		ifr.ifr_data = (char *)channels;
		if (ioctl(socket_fd, IW_PRIV_SCAN_CH, &ifr) < 0) {
			printf("[hdmi_net_display_test] IW_PRIV_SCAN_CH failed: %s\n",
			       strerror(errno));
		}

		hnd_save_best_channel_5g(socket_fd, ifr.ifr_name);

		free(channels);
		close(socket_fd);
	}
#endif
#endif

#if defined(HND_SSID_FROM_EDID)
	{
		int pair_ret;

		printf("[hdmi_net_display_test] device detected: boot pair window (%d ms)\n",
		       HND_PAIR_WINDOW_MS);
		/* force=0: once-guard against concurrent DeviceDetected reopen. */
		pair_ret = sink_run_boot_pair_window(HND_PAIR_WINDOW_MS, 0);
		printf("[hdmi_net_display_test] boot pair result=%d "
		       "(0=hit 1=not-pair 2=no-edid)\n",
		       pair_ret);
#if defined(BR2_PACKAGE_HC_EXAMPLES_HDMI_NET_DISPLAY_TEST_ROLE_SINK) && \
	defined(__HCRTOS__)
		/* TV path: apply deferred SetTvMode after non-pair / timeout. */
		if (pair_ret != HND_PAIR_RESULT_HIT && g_hdmi_tx_plugin)
			sink_apply_tv_mode_auto();
#endif

		if (pair_ret == HND_PAIR_RESULT_HIT) {
			/* Connect with EDID-parsed SSID (not property round-trip). */
			printf("[hdmi_net_display_test] device detected: "
			       "force sta_connect after pair HIT ssid=%s\n",
			       g_pair_hit_ssid);
			call_sta_connect_ssid(g_pair_hit_ssid);
		} else {
			printf("[hdmi_net_display_test] device detected: check saved AP list\n");
			HSVC::NetMgrApi net_mgr_api;
			std::vector<HsvcNetMgrWifiApInfo> ap_list;

			if (net_mgr_api.GetAPLIST(ap_list) == 0) {
				for (unsigned int i = 0; i < ap_list.size(); i++)
					printf("[hdmi_net_display_test] saved ap[%u]=%s\n",
					       i, ap_list[i].ssid);
			}
			if (ap_list.empty())
				call_sta_connect_default();
		}
	}
#else
	printf("[hdmi_net_display_test] device detected: config SSID mode, "
	       "skip EDID pair\n");
	{
		HSVC::NetMgrApi net_mgr_api;
		std::vector<HsvcNetMgrWifiApInfo> ap_list;

		if (net_mgr_api.GetAPLIST(ap_list) == 0) {
			for (unsigned int i = 0; i < ap_list.size(); i++)
				printf("[hdmi_net_display_test] saved ap[%u]=%s\n",
				       i, ap_list[i].ssid);
		}
		if (ap_list.empty())
			call_sta_connect_default();
	}
#endif
#elif defined(HND_CONFIG_AUTO_START_SOURCE)
#if defined(BR2_PACKAGE_PREBUILTS_RTL8733BU) && defined(__HCRTOS__)
	hnd_prepare_best_ap_channel_5g();
#endif
#if defined(HND_SSID_FROM_EDID)
	{
		char configured_ssid[32];
		const char *ssid = get_saved_or_default_ssid(configured_ssid,
							     sizeof(configured_ssid));
		HSVC::HdmiNetDisplayApi api;
		int inject_ret = api.PairInjectEdid(ssid);
		printf("[hdmi_net_display_test] pair_edid_inject ret=%d ssid=%s\n",
		       inject_ret, ssid);
	}
#endif
	printf("[hdmi_net_display_test] device detected: ap_setup\n");
	call_ap_setup_default();
#else
	printf("[hdmi_net_display_test] device detected\n");
#endif
}

static void HdmiNetMgrReconnectWork(void *arg)
{
	(void)arg;

#if defined(HND_CONFIG_AUTO_START_SINK)
	printf("[hdmi_net_display_test] reconnect: full sta reconnect\n");
	call_sta_reconnect_default();
	clear_wifi_reconnect_busy();
#else
	printf("[hdmi_net_display_test] reconnect ignored for current auto role\n");
#endif
}

static void HdmiNetMgrStopWork(void *arg);

static void HdmiNetMgrStartWork(void *arg)
{
	(void)arg;

#if defined(HND_CONFIG_AUTO_START_SOURCE)
	printf("[hdmi_net_display_test] start work: source_start\n");
	call_source_start_default();
#elif defined(HND_CONFIG_AUTO_START_SINK)
	{
		bool need_stop_after_start = false;
		int ret;

		init_sink_auto_state();
		pthread_mutex_lock(&g_sink_auto_mutex);
		if (!g_sink_auto_target_running) {
			printf("[hdmi_net_display_test] start sink skipped: stale target stopped\n");
			pthread_mutex_unlock(&g_sink_auto_mutex);
			return;
		}
#if defined(__HCRTOS__)
		if (!g_hdmi_tx_plugin) {
			printf("[hdmi_net_display_test] start sink skipped: no HDMI TX monitor\n");
			pthread_mutex_unlock(&g_sink_auto_mutex);
			return;
		}
#endif
		if (g_sink_auto_running || g_sink_auto_busy) {
			printf("[hdmi_net_display_test] start sink skipped: already running/busy\n");
			pthread_mutex_unlock(&g_sink_auto_mutex);
			return;
		}
		g_sink_auto_busy = true;
		pthread_mutex_unlock(&g_sink_auto_mutex);

		printf("[hdmi_net_display_test] start work: sink_start\n");
		ret = call_sink_start_default();
		pthread_mutex_lock(&g_sink_auto_mutex);
		if (ret == 0)
			g_sink_auto_running = true;
		g_sink_auto_busy = false;
		need_stop_after_start = g_sink_auto_running && !g_sink_auto_target_running;
		pthread_mutex_unlock(&g_sink_auto_mutex);
		if (need_stop_after_start)
			queue_hnd_work(HdmiNetMgrStopWork, NULL);
	}
#else
	printf("[hdmi_net_display_test] start work ignored for current auto role\n");
#endif
}

static void HdmiNetMgrStopWork(void *arg)
{
	(void)arg;
#if defined(HND_CONFIG_AUTO_START_SINK)
	{
		bool need_start_after_stop = false;

		init_sink_auto_state();
		pthread_mutex_lock(&g_sink_auto_mutex);
		if (g_sink_auto_target_running) {
			printf("[hdmi_net_display_test] stop sink skipped: stale target running\n");
			pthread_mutex_unlock(&g_sink_auto_mutex);
			return;
		}
		if (g_sink_auto_busy) {
			printf("[hdmi_net_display_test] stop sink delayed: sink start/stop busy\n");
			pthread_mutex_unlock(&g_sink_auto_mutex);
			usleep(50 * 1000);
			queue_hnd_work(HdmiNetMgrStopWork, NULL);
			return;
		}
		if (!g_sink_auto_running) {
			printf("[hdmi_net_display_test] stop sink skipped: already stopped\n");
			pthread_mutex_unlock(&g_sink_auto_mutex);
			return;
		}
		g_sink_auto_busy = true;
		pthread_mutex_unlock(&g_sink_auto_mutex);

		printf("[hdmi_net_display_test] stop work\n");
		call_service_stop_keep_ui();
		pthread_mutex_lock(&g_sink_auto_mutex);
		g_sink_auto_running = false;
		g_sink_auto_busy = false;
		need_start_after_stop = g_sink_auto_target_running;
		pthread_mutex_unlock(&g_sink_auto_mutex);
		if (need_start_after_stop)
			queue_hnd_work(HdmiNetMgrStartWork, NULL);
	}
#else
	printf("[hdmi_net_display_test] stop work\n");
	call_service_stop_keep_ui();
#endif
}

#if defined(HND_CONFIG_AUTO_START)
#define HND_NETMGR_BOOT_WAIT_MS 15000
#define HND_NETMGR_POLL_INTERVAL_US 50000
#endif

static void NetmgrNotifyCallback(Consumer *consumer, const Topic *topic, const Request *request)
{
	(void)consumer;
	(void)topic;

	if (request == NULL || request->data == NULL)
		return;

	const HsvcNetMgrNotifyTopic *notify = (const HsvcNetMgrNotifyTopic *)request->data;
	HsvcNetMgrNotifyType msg_type = notify->notifyType;

	printf("[hdmi_net_display_test] netmgr notify type=%d\n", msg_type);
	switch (msg_type) {
	case HSVC_NETMGR_NOTIFY_DEVICE_DETECTED:
		printf("[hdmi_net_display_test] notify: DEVICE_DETECTED\n");
		queue_hnd_work(HdmiNetMgrDeviceDetectedWork, NULL);
		break;
	case HSVC_NETMGR_NOTIFY_DEVICE_REMOVED:
		printf("[hdmi_net_display_test] notify: DEVICE_REMOVED\n");
		break;
	case HSVC_NETMGR_NOTIFY_DEVICE_ACTIVATED:
		printf("[hdmi_net_display_test] notify: DEVICE_ACTIVATED\n");
#if defined(HND_CONFIG_AUTO_START_SINK)
		queue_sta_reconnect_work();
#endif
		break;
	case HSVC_NETMGR_NOTIFY_DEVICE_INACTIVATED:
		printf("[hdmi_net_display_test] notify: DEVICE_INACTIVATED\n");
		break;
	case HSVC_NETMGR_NOTIFY_WIFI_DISCONNECTED:
		printf("[hdmi_net_display_test] notify: WIFI_DISCONNECTED\n");
#if defined(HND_CONFIG_AUTO_START_SINK)
		g_wifi_link_connecting = false;
		set_sink_auto_target(false);
#endif
		queue_hnd_work(HdmiNetMgrStopWork, NULL);
		break;
	case HSVC_NETMGR_NOTIFY_WIFI_CONNECTING:
		printf("[hdmi_net_display_test] notify: WIFI_CONNECTING\n");
#if defined(HND_CONFIG_AUTO_START_SINK)
		g_wifi_link_connecting = true;
		clear_wifi_reconnect_busy();
#endif
		break;
	case HSVC_NETMGR_NOTIFY_WIFI_CONNECT_SUCCESS:
		printf("[hdmi_net_display_test] notify: WIFI_CONNECT_SUCCESS ip=%s\n",
		       notify->ip);
#if defined(HND_CONFIG_AUTO_START_SINK)
		g_wifi_link_connecting = false;
		clear_wifi_reconnect_busy();
		set_sink_auto_target(true);
#endif
		queue_hnd_work(HdmiNetMgrStartWork, NULL);
		break;
	case HSVC_NETMGR_NOTIFY_WIFI_CONNECT_GET_IP_FAIL:
		printf("[hdmi_net_display_test] notify: WIFI_CONNECT_GET_IP_FAIL\n");
		break;
	case HSVC_NETMGR_NOTIFY_WIFI_CONNECT_PWD_ERROR:
		printf("[hdmi_net_display_test] notify: WIFI_CONNECT_PWD_ERROR\n");
		break;
	case HSVC_NETMGR_NOTIFY_WIFI_CONNECT_SSID_NOT_FOUND:
		printf("[hdmi_net_display_test] notify: WIFI_CONNECT_SSID_NOT_FOUND\n");
		break;
	case HSVC_NETMGR_NOTIFY_WIFI_CONNECT_TIMEOUT:
		printf("[hdmi_net_display_test] notify: WIFI_CONNECT_TIMEOUT\n");
#if defined(HND_CONFIG_AUTO_START_SINK)
		queue_hnd_work(HdmiNetMgrReconnectWork, NULL);
#endif
		break;
	case HSVC_NETMGR_NOTIFY_WIFI_SCANNING:
		printf("[hdmi_net_display_test] notify: WIFI_SCANNING\n");
		break;
	case HSVC_NETMGR_NOTIFY_WIFI_SCAN_FINISH:
		printf("[hdmi_net_display_test] notify: WIFI_SCAN_FINISH\n");
		break;
	case HSVC_NETMGR_NOTIFY_WIFI_DEL_SAVE_AP:
		printf("[hdmi_net_display_test] notify: WIFI_DEL_SAVE_AP\n");
		break;
	case HSVC_NETMGR_NOTIFY_HOSTAP_ENABLE:
		printf("[hdmi_net_display_test] notify: HOSTAP_ENABLE\n");
#if defined(HND_CONFIG_AUTO_START_SOURCE)
		g_source_ap_ready = 1;
		source_try_auto_start();
#elif defined(HND_CONFIG_AUTO_START_SINK)
		set_sink_auto_target(true);
		queue_hnd_work(HdmiNetMgrStartWork, NULL);
#else
		queue_hnd_work(HdmiNetMgrStartWork, NULL);
#endif
		break;
	case HSVC_NETMGR_NOTIFY_HOSTAP_DISABLE:
		printf("[hdmi_net_display_test] notify: HOSTAP_DISABLE\n");
#if defined(HND_CONFIG_AUTO_START_SOURCE)
		g_source_ap_ready = 0;
		source_try_auto_stop();
#elif defined(HND_CONFIG_AUTO_START_SINK)
		set_sink_auto_target(false);
		queue_hnd_work(HdmiNetMgrStopWork, NULL);
#else
		queue_hnd_work(HdmiNetMgrStopWork, NULL);
#endif
		break;
	case HSVC_NETMGR_NOTIFY_HOSTAP_UPDATE_STA_NUM:
		printf("[hdmi_net_display_test] notify: HOSTAP_UPDATE_STA_NUM staNum=%d\n",
		       notify->value);
		break;
	case HSVC_NETMGR_NOTIFY_ACS_STARTED:
		printf("[hdmi_net_display_test] notify: ACS_STARTED band=%d\n",
		       notify->acs.band);
		break;
	case HSVC_NETMGR_NOTIFY_ACS_COMPLETED:
		printf("[hdmi_net_display_test] notify: ACS_COMPLETED band=%d ch=%d freq=%d\n",
		       notify->acs.band, notify->acs.channel, notify->acs.freq);
		break;
	case HSVC_NETMGR_NOTIFY_ACS_FAILED:
		printf("[hdmi_net_display_test] notify: ACS_FAILED band=%d err=%d msg=%s\n",
		       notify->acs.band, notify->acs.errCode, notify->acs.errMsg);
		break;
	case HSVC_NETMGR_NOTIFY_AP_CHANNEL_CHANGED:
		printf("[hdmi_net_display_test] notify: AP_CHANNEL_CHANGED band=%d ch=%d freq=%d\n",
		       notify->acs.band, notify->acs.channel, notify->acs.freq);
		break;
	case HSVC_NETMGR_NOTIFY_WPS_PBC_ACTIVE:
		printf("[hdmi_net_display_test] notify: WPS_PBC_ACTIVE\n");
		break;
	case HSVC_NETMGR_NOTIFY_WPS_SUCCESS:
		printf("[hdmi_net_display_test] notify: WPS_SUCCESS ssid=%s\n",
		       notify->ssid);
		break;
	case HSVC_NETMGR_NOTIFY_WPS_TIMEOUT:
		printf("[hdmi_net_display_test] notify: WPS_TIMEOUT\n");
		break;
	case HSVC_NETMGR_NOTIFY_WPS_FAIL:
		printf("[hdmi_net_display_test] notify: WPS_FAIL\n");
		break;
	case HSVC_NETMGR_NOTIFY_P2P_CONNECTING:
		printf("[hdmi_net_display_test] notify: P2P_CONNECTING\n");
		break;
	case HSVC_NETMGR_NOTIFY_P2P_CONNECT_FAILED:
		printf("[hdmi_net_display_test] notify: P2P_CONNECT_FAILED\n");
		break;
	case HSVC_NETMGR_NOTIFY_P2P_GOT_IP:
		printf("[hdmi_net_display_test] notify: P2P_GOT_IP\n");
		break;
	case HSVC_NETMGR_NOTIFY_P2P_DISCONNECTED:
		printf("[hdmi_net_display_test] notify: P2P_DISCONNECTED\n");
		break;
	case HSVC_NETMGR_NOTIFY_AIRP2P_ENTERED:
		printf("[hdmi_net_display_test] notify: AIRP2P_ENTERED\n");
		break;
	case HSVC_NETMGR_NOTIFY_AIRP2P_EXITED:
		printf("[hdmi_net_display_test] notify: AIRP2P_EXITED\n");
		break;
	case HSVC_NETMGR_NOTIFY_AIRP2P_EXCEPTION:
		printf("[hdmi_net_display_test] notify: AIRP2P_EXCEPTION\n");
		break;
	case HSVC_NETMGR_NOTIFY_WPAS_STARTED:
		printf("[hdmi_net_display_test] notify: WPAS_STARTED\n");
		break;
	default:
		printf("[hdmi_net_display_test] notify: unknown type=%d\n", msg_type);
		break;
	}
}

static int init_netmgr_notify(void)
{
	Identity net_mgr_notify_id = SAMGR_GetIdentity(HSVC_NETMGR_SERVICE, NULL);
	Topic net_mgr_notify_topic = TOPIC_HSVC_NETMGR_NOTIFY;
	Consumer net_mgr_notify_consumer;
	int ret = EC_INVALID;

	memset(&net_mgr_notify_consumer, 0, sizeof(net_mgr_notify_consumer));
	net_mgr_notify_consumer.Notify = NetmgrNotifyCallback;
	net_mgr_notify_consumer.rpcPriv = 0;

#if defined(HND_CONFIG_AUTO_START)
	int waited_ms = 0;

	/* NetMgr/SAMGR broadcast may not be ready yet when __initcall auto_start runs. */
	while (waited_ms < HND_NETMGR_BOOT_WAIT_MS) {
		net_mgr_notify_id = SAMGR_GetIdentity(HSVC_NETMGR_SERVICE, NULL);
		if (net_mgr_notify_id.serviceId != INVALID_INDEX) {
			net_mgr_notify_consumer.identity = net_mgr_notify_id;
			ret = SAMGR_SubscribeTopic(&net_mgr_notify_topic, &net_mgr_notify_consumer);
			if (ret == EC_SUCCESS)
				break;
		}

		usleep(HND_NETMGR_POLL_INTERVAL_US);
		waited_ms += HND_NETMGR_POLL_INTERVAL_US / 1000;
	}

	printf("[hdmi_net_display_test] init_netmgr_notify ret=%d serviceId=%d featureId=%d waited=%dms\n",
	       ret, (int)net_mgr_notify_id.serviceId, (int)net_mgr_notify_id.featureId, waited_ms);
#else
	net_mgr_notify_consumer.identity = net_mgr_notify_id;
	ret = SAMGR_SubscribeTopic(&net_mgr_notify_topic, &net_mgr_notify_consumer);
	printf("[hdmi_net_display_test] init_netmgr_notify ret=%d serviceId=%d featureId=%d\n",
	       ret, (int)net_mgr_notify_id.serviceId, (int)net_mgr_notify_id.featureId);
#endif
	return ret;
}

static void *hdmi_net_display_auto_start_thread(void *arg)
{
	(void)arg;

	printf("[hdmi_net_display_test] auto_start\n");
#if defined(HND_ENABLE_LVGL_UI)
	{
		int ui_ret = hdmi_net_display_ui_start();
		printf("[hdmi_net_display_test] auto ui_start ret=%d\n", ui_ret);
	}
#endif
	init_netmgr_notify();
#if defined(HND_CONFIG_AUTO_START_SOURCE) && defined(HND_SSID_FROM_EDID)
	/*
	 * Inject pair EDID as early as possible so a faster-booting Sink can
	 * see HNDP during its pair window (before WiFi/AP is ready).
	 * DeviceDetectedWork will inject again after MAC/SSID is finalized.
	 */
	{
		char configured_ssid[32];
		const char *ssid = get_saved_or_default_ssid(configured_ssid,
							     sizeof(configured_ssid));
		HSVC::HdmiNetDisplayApi api;
		int inject_ret = api.PairInjectEdid(ssid);
		printf("[hdmi_net_display_test] early pair_edid_inject ret=%d ssid=%s\n",
		       inject_ret, ssid);
	}
#endif
#if defined(BR2_PACKAGE_HC_EXAMPLES_HDMI_NET_DISPLAY_TEST_ROLE_SINK) && defined(__HCRTOS__)
#if defined(HND_CONFIG_AUTO_START_SINK) && defined(HND_SSID_FROM_EDID) && \
	!defined(HND_CONFIG_MODE_ETHERNET)
	/* Defer SetTvMode until boot pair window resolves (HIT skips until TX disconnect). */
	g_pair_active = 1;
#endif
	init_sink_hdmi_tx();
#endif

#if defined(HND_CONFIG_MODE_ETHERNET)
#if defined(HND_CONFIG_AUTO_START_SINK)
	set_sink_auto_target(true);
#endif
	queue_hnd_work(HdmiNetMgrStartWork, NULL);
#elif defined(HND_CONFIG_AUTO_START)
	usleep(1000*1000*2); // wait for wifi to be ready
	if (wait_wifi_device_detected(10000) == 0) {
		queue_hnd_work(HdmiNetMgrDeviceDetectedWork, NULL);
	} else {
#if defined(HND_CONFIG_AUTO_START_SINK) && defined(HND_SSID_FROM_EDID)
		g_pair_active = 0;
#if defined(BR2_PACKAGE_HC_EXAMPLES_HDMI_NET_DISPLAY_TEST_ROLE_SINK) && \
	defined(__HCRTOS__)
		if (g_hdmi_tx_plugin)
			sink_apply_tv_mode_auto();
#endif
#endif
	}
#endif

	return NULL;
}

static int hdmi_net_display_auto_start(void)
{
	pthread_t tid;
	int ret = pthread_create(&tid, NULL, hdmi_net_display_auto_start_thread, NULL);

	if (ret != 0) {
		printf("[hdmi_net_display_test] auto_start pthread_create failed: %d\n", ret);
		return ret;
	}
	pthread_detach(tid);
	return 0;
}

#elif defined(__linux__)
static int hdmi_net_display_auto_start(void)
{
	return 0;
}

//int hdmi_net_display_go(int argc, char **argv)
//{
//	hdmi_net_display_auto_start();
//	return 0;
//}
#endif

#if defined(__linux__)
int main(int argc, char **argv)
{
	bootstrap_hsvc_services();

	if (argc > 1)
		return dispatch_cmd(argc, argv);

	console_register_cmd(NULL, "wmnt", hdmi_net_display_auto_start, CONSOLE_CMD_MODE_SELF, "wmnt");
	//hdmi_net_display_auto_start();
#if defined(HND_CONFIG_AUTO_START)
	while (1)
		sleep(1);
#else
	printf("[hdmi_net_display_test] interactive mode, input help for commands\n");
	while (1) {
		char line[HND_CLI_LINE_SIZE];
		char *args[HND_CLI_MAX_ARGS];
		int arg_count = 1;

		printf("hnd> ");
		fflush(stdout);

		if (fgets(line, sizeof(line), stdin) == NULL)
			break;

		line[strcspn(line, "\r\n")] = '\0';
		for (char *tok = strtok(line, " \t"); tok != NULL && arg_count < HND_CLI_MAX_ARGS;
		     tok = strtok(NULL, " \t")) {
			args[arg_count++] = tok;
		}

		if (arg_count == 1)
			continue;
		args[0] = argv[0];
		args[arg_count] = NULL;

		if (strcmp(args[1], "exit") == 0 || strcmp(args[1], "quit") == 0)
			break;
		if (strcmp(args[1], "help") == 0) {
			print_usage();
			continue;
		}

		dispatch_cmd(arg_count, args);
	}
#endif

	return 0;
}
#endif

static int dispatch_cmd(int argc, char **argv)
{
	const char *cmd;

	if (argc < 2 || argv[1] == NULL) {
		print_usage();
		return -1;
	}

	cmd = argv[1];
	argc--;
	argv++;

	if (strcmp(cmd, "ap_setup") == 0)
		return ap_setup_cmd(argc, argv);
	if (strcmp(cmd, "ap_b2u") == 0)
		return ap_b2u_cmd(argc, argv);
	if (strcmp(cmd, "set_ssid") == 0)
		return set_ssid_cmd(argc, argv);
	if (strcmp(cmd, "pair_edid_inject") == 0)
		return pair_edid_inject_cmd(argc, argv);
	if (strcmp(cmd, "pair_edid_read") == 0)
		return pair_edid_read_cmd(argc, argv);
	if (strcmp(cmd, "pair_boot_once") == 0)
		return pair_boot_once_cmd(argc, argv);
	if (strcmp(cmd, "sta_connect") == 0)
		return sta_connect_cmd(argc, argv);
	if (strcmp(cmd, "sta_disconnect") == 0)
		return sta_disconnect_cmd(argc, argv);
	if (strcmp(cmd, "ap_wps_pbc") == 0)
		return ap_wps_pbc_cmd(argc, argv);
	if (strcmp(cmd, "sta_wps_pbc") == 0)
		return sta_wps_pbc_cmd(argc, argv);
	if (strcmp(cmd, "wps_pbc_cancel") == 0)
		return wps_pbc_cancel_cmd(argc, argv);
	if (strcmp(cmd, "net_info") == 0)
		return net_info_cmd(argc, argv);
	if (strcmp(cmd, "ui_start") == 0)
		return ui_start_cmd(argc, argv);
	if (strcmp(cmd, "ui_stop") == 0)
		return ui_stop_cmd(argc, argv);
	if (strcmp(cmd, "source_start") == 0)
		return source_start_cmd(argc, argv);
	if (strcmp(cmd, "sink_start") == 0)
		return sink_start_cmd(argc, argv);
	if (strcmp(cmd, "stop") == 0)
		return stop_cmd(argc, argv);
	if (strcmp(cmd, "status") == 0)
		return status_cmd(argc, argv);
	if (strcmp(cmd, "debug") == 0)
		return debug_cmd(argc, argv);
	if (strcmp(cmd, "h264_adapt_fields") == 0)
		return h264_adapt_fields_cmd(argc, argv);
	if (strcmp(cmd, "update_h264_enc_param") == 0)
		return update_h264_enc_param_cmd(argc, argv);
	if (strcmp(cmd, "request_h264_idr") == 0)
		return request_h264_idr_cmd(argc, argv);
	if (strcmp(cmd, "viddec_show_mosaic_on_err") == 0)
		return viddec_show_mosaic_on_err_cmd(argc, argv);
	if (strcmp(cmd, "-h") == 0 || strcmp(cmd, "--help") == 0) {
		print_usage();
		return 0;
	}

	printf("[hdmi_net_display_test] unknown cmd: %s\n", cmd);
	print_usage();
	return -1;
}

#if defined(__HCRTOS__)
static int hdmi_net_display_main(int argc, char **argv)
{
	return dispatch_cmd(argc, argv);
}

#if defined(HND_CONFIG_AUTO_START)
__initcall(hdmi_net_display_auto_start)
#endif

CONSOLE_CMD(hdmi_net_display, NULL, hdmi_net_display_main, CONSOLE_CMD_MODE_SELF,
	    "hdmi net display test")
CONSOLE_CMD(ap_setup, "hdmi_net_display", ap_setup_cmd, CONSOLE_CMD_MODE_SELF,
	    "start NetMgr AP (use: ap_setup [ssid] [pwd])")
CONSOLE_CMD(ap_b2u, "hdmi_net_display", ap_b2u_cmd, CONSOLE_CMD_MODE_SELF,
	    "set AP b2u flags (use: ap_b2u [src_hex] [fwd_hex])")
CONSOLE_CMD(set_ssid, "hdmi_net_display", set_ssid_cmd, CONSOLE_CMD_MODE_SELF,
	    "save default wifi ssid (use: set_ssid <ssid>)")
CONSOLE_CMD(pair_edid_inject, "hdmi_net_display", pair_edid_inject_cmd,
	    CONSOLE_CMD_MODE_SELF, "inject pair SSID into HDMI RX EDID")
CONSOLE_CMD(pair_edid_read, "hdmi_net_display", pair_edid_read_cmd,
	    CONSOLE_CMD_MODE_SELF, "read pair SSID from HDMI TX EDID")
CONSOLE_CMD(pair_boot_once, "hdmi_net_display", pair_boot_once_cmd,
	    CONSOLE_CMD_MODE_SELF, "run Sink boot EDID pair window once")
CONSOLE_CMD(sta_connect, "hdmi_net_display", sta_connect_cmd, CONSOLE_CMD_MODE_SELF,
	    "connect STA (use: sta_connect [ssid] [pwd] [autoConnect:1|0])")
CONSOLE_CMD(sta_disconnect, "hdmi_net_display", sta_disconnect_cmd, CONSOLE_CMD_MODE_SELF,
	    "disconnect STA")
CONSOLE_CMD(ap_wps_pbc, "hdmi_net_display", ap_wps_pbc_cmd, CONSOLE_CMD_MODE_SELF,
	    "Source hostapd WPS-PBC (use: ap_wps_pbc [timeout_sec])")
CONSOLE_CMD(sta_wps_pbc, "hdmi_net_display", sta_wps_pbc_cmd, CONSOLE_CMD_MODE_SELF,
	    "Sink STA WPS-PBC (use: sta_wps_pbc [timeout_sec] [bssid])")
CONSOLE_CMD(wps_pbc_cancel, "hdmi_net_display", wps_pbc_cancel_cmd, CONSOLE_CMD_MODE_SELF,
	    "cancel WPS-PBC pairing")
CONSOLE_CMD(net_info, "hdmi_net_display", net_info_cmd, CONSOLE_CMD_MODE_SELF,
	    "query network info")
CONSOLE_CMD(ui_start, "hdmi_net_display", ui_start_cmd, CONSOLE_CMD_MODE_SELF,
	    "start hdmi net display ui")
CONSOLE_CMD(ui_stop, "hdmi_net_display", ui_stop_cmd, CONSOLE_CMD_MODE_SELF,
	    "stop hdmi net display ui")
CONSOLE_CMD(source_start, "hdmi_net_display", source_start_cmd, CONSOLE_CMD_MODE_SELF,
	    "request HdmiNetDisplay source start")
CONSOLE_CMD(sink_start, "hdmi_net_display", sink_start_cmd, CONSOLE_CMD_MODE_SELF,
	    "request HdmiNetDisplay sink start")
CONSOLE_CMD(stop, "hdmi_net_display", stop_cmd, CONSOLE_CMD_MODE_SELF,
	    "request HdmiNetDisplay stop")
CONSOLE_CMD(status, "hdmi_net_display", status_cmd, CONSOLE_CMD_MODE_SELF,
	    "query HdmiNetDisplay status")
CONSOLE_CMD(debug, "hdmi_net_display", debug_cmd, CONSOLE_CMD_MODE_SELF,
	    "set HdmiNetDisplay debug mask")
CONSOLE_CMD(h264_adapt_fields, "hdmi_net_display", h264_adapt_fields_cmd,
	    CONSOLE_CMD_MODE_SELF, "set H264 adaptive field mask")
CONSOLE_CMD(update_h264_enc_param, "hdmi_net_display", update_h264_enc_param_cmd,
	    CONSOLE_CMD_MODE_SELF, "update H264 encoder parameters")
CONSOLE_CMD(request_h264_idr, "hdmi_net_display", request_h264_idr_cmd,
	    CONSOLE_CMD_MODE_SELF, "request next H264 IDR")
CONSOLE_CMD(viddec_show_mosaic_on_err, "hdmi_net_display", viddec_show_mosaic_on_err_cmd,
	    CONSOLE_CMD_MODE_SELF, "set VIDDEC mosaic-on-error")
#endif
