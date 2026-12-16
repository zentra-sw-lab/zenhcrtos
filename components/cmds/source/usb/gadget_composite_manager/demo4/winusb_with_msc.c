/*
 * demo4/winusb_with_msc.c - Composite Manager demo:
 * WinUSB(v2) bulk loopback + MSC (internal RAM disk)
 *
 * Command:
 *   g_cm_demo4 [-p <usb_port>] [-s]
 *
 * Example:
 *   g_cm_demo4 -p 0
 *   g_cm_demo4 -s
 */

#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include <getopt.h>
#include <fcntl.h>
#include <unistd.h>
#include <errno.h>
#include <poll.h>
#include <pthread.h>
#include <malloc.h>

#include <nuttx/drivers/ramdisk.h>
#include <fsutils/mkfatfs.h>

#include <kernel/lib/console.h>
#include <kernel/drivers/hcusb.h>
#include <kernel/drivers/hcusb_gadget_composite.h>
#include <kernel/drivers/hcusb_gadget_winusb.h>

#define DEMO4_RAMDISK_MINOR      12
#define DEMO4_RAMDISK_SECTSIZE   512U
#define DEMO4_RAMDISK_SIZE_BYTES (10U * 1024U * 1024U)
#define DEMO4_RAMDISK_NSECTORS   (DEMO4_RAMDISK_SIZE_BYTES / DEMO4_RAMDISK_SECTSIZE)
#define DEMO4_RAMDISK_PATH       "/dev/ram12"

#define DEMO4_WINUSB_VID         0xABCD
#define DEMO4_WINUSB_PID         0x0005
#define DEMO4_WINUSB_BCD         0x0100
#define DEMO4_WINUSB_VENDOR_CODE 0xCD
#define DEMO4_WINUSB_HOSTOUT_SZ  (32U * 1024U)
#define DEMO4_WINUSB_RX_IDLE_MS  20U
#define DEMO4_LOOPBACK_BUF_SZ    (2U * 1024U * 1024U)
#define DEMO4_LOOPBACK_DRAIN_POLL_MS 20

#define DEMO4_MANUFACTURER       "HiChip"
#define DEMO4_PRODUCT            "HC Composite Demo4: winusb + msc"
#define DEMO4_WINUSB_COMPAT_ID   "WINUSB"
#define DEMO4_WINUSB_EXT_NAME    "DeviceInterfaceGUID"
#define DEMO4_WINUSB_EXT_DATA    "{6B29FC40-CA47-1067-B31D-00DD010662DA}"

static struct hcusb_composite_gadget g_gadget;
static struct hcusb_gadget_winusb_config g_winusb_cfg;
static int g_usb_port;
static int g_active_usb_port = -1;
static bool g_started;
static uint8_t *g_ramdisk_buf;
static volatile bool g_loopback_stop;
static pthread_t g_loopback_tid;
static bool g_loopback_tid_valid;
static char g_serial[32];
static char g_interface_name[32];

static void demo4_dump_winusb_cfg(const char *tag,
				  const struct hcusb_gadget_winusb_config *cfg)
{
	printf("g_cm_demo4: %s WinUSB config:\n", tag);
	printf("  vid/pid            = 0x%04x:0x%04x\n", cfg->vid, cfg->pid);
	printf("  device_bcd         = 0x%04x\n", cfg->device_bcd);
	printf("  wcid_vendor_code   = 0x%02x\n", cfg->wcid_vendor_code);
	printf("  manufacturer       = %s\n", cfg->manufacturer ? cfg->manufacturer : "(null)");
	printf("  product            = %s\n", cfg->product ? cfg->product : "(null)");
	printf("  serial             = %s\n", cfg->serial ? cfg->serial : "(null)");
	printf("  interface_name     = %s\n", cfg->interface_name ? cfg->interface_name : "(null)");
	printf("  compat_id          = %s\n", cfg->compat_id ? cfg->compat_id : "(null)");
	printf("  ext_prop_name      = %s\n", cfg->ext_prop_name ? cfg->ext_prop_name : "(null)");
	printf("  ext_prop_data      = %s\n", cfg->ext_prop_data ? cfg->ext_prop_data : "(null)");
	printf("  rx_idle_timeout_ms = %u\n", (unsigned)cfg->rx_idle_timeout_ms);
	printf("  hostout_buf_sz     = %u\n", (unsigned)cfg->hostout_buf_sz);
	printf("  hostout_buf_cnt    = %u (reserved)\n", (unsigned)cfg->hostout_buf_cnt);
	printf("  hostin_buf_sz      = %u (reserved)\n", (unsigned)cfg->hostin_buf_sz);
}

static int demo4_prepare_ramdisk(void)
{
	struct fat_format_s fmt = FAT_FORMAT_INITIALIZER;
	int ret;

	if (g_ramdisk_buf)
		return 0;

	g_ramdisk_buf = malloc(DEMO4_RAMDISK_SIZE_BYTES);
	if (!g_ramdisk_buf) {
		printf("g_cm_demo4: alloc ramdisk buffer failed, size=%u\n",
		       (unsigned)DEMO4_RAMDISK_SIZE_BYTES);
		return -ENOMEM;
	}

	memset(g_ramdisk_buf, 0, DEMO4_RAMDISK_SIZE_BYTES);

	ret = ramdisk_register(DEMO4_RAMDISK_MINOR, g_ramdisk_buf,
			       DEMO4_RAMDISK_NSECTORS, DEMO4_RAMDISK_SECTSIZE,
			       RDFLAG_WRENABLED | RDFLAG_FUNLINK);
	if (ret < 0) {
		printf("g_cm_demo4: ramdisk_register(%s) failed: %d\n",
		       DEMO4_RAMDISK_PATH, ret);
		free(g_ramdisk_buf);
		g_ramdisk_buf = NULL;
		return ret;
	}

	ret = mkfatfs(DEMO4_RAMDISK_PATH, &fmt);
	if (ret < 0) {
		printf("g_cm_demo4: mkfatfs(%s) failed: %d\n",
		       DEMO4_RAMDISK_PATH, ret);
		unlink(DEMO4_RAMDISK_PATH);
		g_ramdisk_buf = NULL;
		return ret;
	}

	printf("g_cm_demo4: ramdisk ready: %s (%u bytes FAT)\n",
	       DEMO4_RAMDISK_PATH, (unsigned)DEMO4_RAMDISK_SIZE_BYTES);
	return 0;
}

static void demo4_cleanup_ramdisk(void)
{
	if (!g_ramdisk_buf)
		return;

	if (unlink(DEMO4_RAMDISK_PATH) < 0)
		printf("g_cm_demo4: unlink(%s) failed: %d\n",
		       DEMO4_RAMDISK_PATH, errno);
	else
		printf("g_cm_demo4: ramdisk released: %s\n", DEMO4_RAMDISK_PATH);

	g_ramdisk_buf = NULL;
}

static int demo4_write_all(int fd, const uint8_t *buf, int len)
{
	int written = 0;

	while (!g_loopback_stop && written < len) {
		int n = write(fd, buf + written, len - written);

		if (n < 0) {
			if (errno == EINTR)
				continue;
			return -errno;
		}
		if (n == 0)
			continue;

		written += (size_t)n;
	}

	return 0;
}

static int demo4_read_aggregated_frame(int fd, uint8_t *buf, int *total_out)
{
	struct pollfd pfd;
	int total_rd;
	int rd;

	rd = read(fd, buf, DEMO4_LOOPBACK_BUF_SZ);
	if (rd < 0) {
		if (errno == EINTR)
			return -EINTR;
		printf("[cm-demo4][winusb] read failed: %d\n", errno);
		return -errno;
	}
	if (rd == 0) {
		*total_out = 0;
		return 0;
	}

	total_rd = rd;

	/*
	 * Match the standalone WinUSB loopback demo: after the first read,
	 * drain chunks that arrive shortly after it, then echo the aggregated
	 * frame back in one write. This avoids writing back while the host is
	 * still sending the same large OUT transfer.
	 */
	while (!g_loopback_stop && total_rd < (int)DEMO4_LOOPBACK_BUF_SZ) {
		int remain;
		int poll_ret;
		int next_rd;

		pfd.fd = fd;
		pfd.events = POLLIN | POLLRDNORM;
		pfd.revents = 0;

		poll_ret = poll(&pfd, 1, DEMO4_LOOPBACK_DRAIN_POLL_MS);
		if (poll_ret <= 0)
			break;
		if (!(pfd.revents & (POLLIN | POLLRDNORM)))
			break;

		remain = (int)DEMO4_LOOPBACK_BUF_SZ - total_rd;
		next_rd = read(fd, buf + total_rd, remain);
		if (next_rd < 0) {
			if (errno == EINTR)
				continue;
			printf("[cm-demo4][winusb] drain read failed: %d\n", errno);
			return -errno;
		}
		if (next_rd == 0)
			break;

		total_rd += next_rd;
	}

	*total_out = total_rd;
	return 0;
}

static void *demo4_winusb_loopback_thread(void *arg)
{
	uint8_t *buf;
	char devpath[32];
	int fd = -1;

	(void)arg;

	snprintf(devpath, sizeof(devpath), "/dev/winusb%d", g_active_usb_port);

	buf = memalign(32, DEMO4_LOOPBACK_BUF_SZ);
	if (!buf) {
		printf("[cm-demo4][winusb] alloc loopback buf failed\n");
		return NULL;
	}

	while (!g_loopback_stop) {
		fd = open(devpath, O_RDWR);
		if (fd >= 0)
			break;
		usleep(50 * 1000);
	}

	if (g_loopback_stop)
		goto out;

	printf("[cm-demo4][winusb] loopback ready on %s\n", devpath);

	while (!g_loopback_stop) {
		struct pollfd pfd = {
			.fd = fd,
			.events = POLLIN | POLLERR | POLLHUP,
		};
		int ret = poll(&pfd, 1, 200);
		int total_rd = 0;

		if (ret < 0) {
			if (errno == EINTR)
				continue;
			printf("[cm-demo4][winusb] poll failed: %d\n", errno);
			break;
		}
		if (ret == 0)
			continue;
		if (pfd.revents & (POLLERR | POLLHUP)) {
			printf("[cm-demo4][winusb] disconnected, revents=0x%x\n",
			       pfd.revents);
			break;
		}
		if (!(pfd.revents & POLLIN))
			continue;

		ret = demo4_read_aggregated_frame(fd, buf, &total_rd);
		if (ret == -EINTR)
			continue;
		if (ret < 0)
			break;
		if (total_rd == 0)
			continue;

		ret = demo4_write_all(fd, buf, total_rd);
		if (ret < 0) {
			printf("[cm-demo4][winusb] write failed: %d\n", -ret);
			break;
		}
	}

out:
	if (fd >= 0)
		close(fd);
	free(buf);
	printf("[cm-demo4][winusb] loopback thread exited\n");
	return NULL;
}

static int demo4_start_loopback_thread(void)
{
	pthread_attr_t attr;
	int ret;

	g_loopback_stop = false;
	g_loopback_tid_valid = false;

	pthread_attr_init(&attr);
	pthread_attr_setstacksize(&attr, 8192);
	ret = pthread_create(&g_loopback_tid, &attr,
			     demo4_winusb_loopback_thread, NULL);
	pthread_attr_destroy(&attr);
	if (ret) {
		printf("g_cm_demo4: pthread_create failed: %d\n", ret);
		return ret;
	}

	g_loopback_tid_valid = true;
	return 0;
}

static void demo4_stop_loopback_thread(void)
{
	g_loopback_stop = true;

	if (g_loopback_tid_valid) {
		pthread_join(g_loopback_tid, NULL);
		g_loopback_tid_valid = false;
	}
}

static void demo4_fill_winusb_config(int port)
{
	struct hcusb_gadget_winusb_config defaults;

	hcusb_gadget_winusb_get_default_config(&defaults);
	demo4_dump_winusb_cfg("default", &defaults);

	memset(g_serial, 0, sizeof(g_serial));
	memset(g_interface_name, 0, sizeof(g_interface_name));
	snprintf(g_serial, sizeof(g_serial), "CM-WINUSB-MSC-P%d", port);
	snprintf(g_interface_name, sizeof(g_interface_name), "cm-winusb-p%d", port);

	g_winusb_cfg = defaults;
	g_winusb_cfg.vid = DEMO4_WINUSB_VID;
	g_winusb_cfg.pid = DEMO4_WINUSB_PID;
	g_winusb_cfg.device_bcd = DEMO4_WINUSB_BCD;
	g_winusb_cfg.wcid_vendor_code = DEMO4_WINUSB_VENDOR_CODE;
	g_winusb_cfg.manufacturer = DEMO4_MANUFACTURER;
	g_winusb_cfg.product = DEMO4_PRODUCT;
	g_winusb_cfg.serial = g_serial;
	g_winusb_cfg.interface_name = g_interface_name;
	g_winusb_cfg.compat_id = DEMO4_WINUSB_COMPAT_ID;
	g_winusb_cfg.ext_prop_name = DEMO4_WINUSB_EXT_NAME;
	g_winusb_cfg.ext_prop_data = DEMO4_WINUSB_EXT_DATA;
	g_winusb_cfg.rx_idle_timeout_ms = DEMO4_WINUSB_RX_IDLE_MS;
	g_winusb_cfg.hostout_buf_sz = DEMO4_WINUSB_HOSTOUT_SZ;

	demo4_dump_winusb_cfg("effective", &g_winusb_cfg);
}

static void demo4_stop_running(void)
{
	int port = (g_active_usb_port >= 0) ? g_active_usb_port : g_usb_port;

	demo4_stop_loopback_thread();

	if (g_started) {
		hcusb_composite_deinit(&g_gadget);
		g_started = false;
	}

	hcusb_set_mode((uint8_t)port, MUSB_HOST);
	g_active_usb_port = -1;
}

static void demo4_help(void)
{
	printf("g_cm_demo4: Composite USB gadget demo - WinUSB(v2 loopback) + MSC\n");
	printf("  Usage: g_cm_demo4 [-p <port>] [-s]\n");
	printf("  -p <port>    USB port number (default 0)\n");
	printf("  -s           Stop and deinit\n");
}

static int demo4_setup(int argc, char **argv)
{
	static struct hcusb_msc_cfg msc_cfg;
	int ch;
	const char *udc_name = NULL;
	int ret;

	g_usb_port = 0;
	opterr = 0;
	optind = 0;

	while ((ch = getopt(argc, argv, "hHsSp:P:")) != -1) {
		switch (ch) {
		case 'h':
		case 'H':
			demo4_help();
			return 0;
		case 'p':
		case 'P':
			g_usb_port = atoi(optarg);
			udc_name = get_udc_name((uint8_t)g_usb_port);
			if (!udc_name) {
				printf("g_cm_demo4: invalid port %s\n", optarg);
				return -EINVAL;
			}
			break;
		case 's':
		case 'S':
			printf("g_cm_demo4: stopping...\n");
			demo4_stop_running();
			demo4_cleanup_ramdisk();
			printf("g_cm_demo4: stopped\n");
			return 0;
		default:
			break;
		}
	}

	if (!udc_name)
		udc_name = get_udc_name((uint8_t)g_usb_port);
	if (!udc_name) {
		printf("g_cm_demo4: invalid port %d\n", g_usb_port);
		return -EINVAL;
	}

	if (g_started || g_loopback_tid_valid || g_ramdisk_buf) {
		printf("g_cm_demo4: already running, use 'g_cm_demo4 -s' to stop first\n");
		return -EBUSY;
	}

	ret = demo4_prepare_ramdisk();
	if (ret)
		return ret;

	demo4_fill_winusb_config(g_usb_port);

	memset(&msc_cfg, 0, sizeof(msc_cfg));
	msc_cfg.lun_paths[0] = DEMO4_RAMDISK_PATH;
	msc_cfg.num_luns = 1;

	memset(&g_gadget, 0, sizeof(g_gadget));
	g_gadget.idVendor = g_winusb_cfg.vid;
	g_gadget.idProduct = g_winusb_cfg.pid;
	g_gadget.manufacturer = g_winusb_cfg.manufacturer;
	g_gadget.product = g_winusb_cfg.product;
	g_gadget.serial = g_winusb_cfg.serial;
	/*
	 * Configuration descriptor example:
	 * - config_label is used as the configuration string and internal label.
	 * - config_bmAttributes selects bus-powered/self-powered/remote wakeup.
	 * - config_max_power_ma is in mA; the composite core converts it to bMaxPower.
	 */
	g_gadget.config_label = "CM Demo4 Config";
	g_gadget.config_bmAttributes = USB_CONFIG_ATT_ONE;
	g_gadget.config_max_power_ma = 250;
	g_gadget.functions[0].type = &hcusb_func_winusb;
	g_gadget.functions[0].cfg = &g_winusb_cfg;
	g_gadget.functions[1].type = &hcusb_func_msc;
	g_gadget.functions[1].cfg = &msc_cfg;
	g_gadget.num_functions = 2;

	printf("g_cm_demo4: starting composite gadget on %s...\n", udc_name);
	ret = hcusb_composite_init(udc_name, &g_gadget);
	if (ret) {
		printf("g_cm_demo4: composite_init failed: %d\n", ret);
		demo4_cleanup_ramdisk();
		hcusb_set_mode((uint8_t)g_usb_port, MUSB_HOST);
		return ret;
	}

	hcusb_set_mode((uint8_t)g_usb_port, MUSB_PERIPHERAL);
	g_started = true;
	g_active_usb_port = g_usb_port;

	ret = demo4_start_loopback_thread();
	if (ret) {
		demo4_stop_running();
		demo4_cleanup_ramdisk();
		return ret;
	}

	printf("g_cm_demo4: running.\n"
	       "  WinUSB node -> /dev/winusb%d\n"
	       "  WinUSB serial -> %s\n"
	       "  MSC LUN0 -> %s (10MB FAT ramdisk)\n"
	       "  Use 'g_cm_demo4 -s' to stop.\n",
	       g_usb_port, g_serial, DEMO4_RAMDISK_PATH);
	return 0;
}

CONSOLE_CMD(g_cm_demo4, "usb", demo4_setup, CONSOLE_CMD_MODE_SELF,
	    "Composite demo4: WinUSB(v2 loopback) + MSC")
