/*
 * demo5/winusb_two_ffs.c - Composite Manager validation command:
 * WinUSB(v2) bulk loopback + three independent FunctionFS bulk loopbacks.
 *
 * Command:
 *   g_cm_ffs3_winusb [-p <usb_port>] [-s]
 *   g_cm_ffs2_winusb [-p <usb_port>] [-s]  (compat alias)
 *
 * Runtime nodes:
 *   WinUSB: /dev/winusb<port>
 *   FFS #0: /dev/ffs-loop0/ep0, ep1, ep2
 *   FFS #1: /dev/ffs-loop1/ep0, ep1, ep2
 *   FFS #2: /dev/ffs-loop2/ep0, ep1, ep2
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
#include <endian.h>
#include <malloc.h>

#include <linux/usb/functionfs.h>

#include <kernel/lib/console.h>
#include <kernel/drivers/hcusb.h>
#include <kernel/drivers/hcusb_gadget_composite.h>
#include <kernel/drivers/hcusb_gadget_winusb.h>

#define DEMO5_VID                 0xABCD
#define DEMO5_PID                 0x0009
#define DEMO5_BCD                 0x0101
#define DEMO5_WINUSB_VENDOR_CODE  0xCE
#define DEMO5_WINUSB_HOSTOUT_SZ   (32U * 1024U)
#define DEMO5_WINUSB_RX_IDLE_MS   20U
#define DEMO5_WINUSB_BUF_SZ       (2U * 1024U * 1024U)
#define DEMO5_FFS_BUF_SZ          (32U * 1024U)
#define DEMO5_FFS_MAXPACKET       512
#define DEMO5_FFS_IO_CHUNK        DEMO5_FFS_MAXPACKET
#define DEMO5_FFS_COUNT           3
#define DEMO5_BUILD_TAG           "cm-ffs3-20260622"

#define DEMO5_MANUFACTURER        "HiChip"
#define DEMO5_PRODUCT             "HC Composite Demo5: winusb + ffs3"
#define DEMO5_WINUSB_COMPAT_ID    "WINUSB"
#define DEMO5_WINUSB_EXT_NAME     "DeviceInterfaceGUID"
#define DEMO5_WINUSB_EXT_DATA     "{6B29FC40-CA47-1067-B31D-00DD010662D5}"
#define DEMO5_USB_EXT_PROP_UNICODE 1

struct demo5_ffs_ctx {
	const char *name;
	const char *ep0_path;
	const char *ep1_path;
	const char *ep2_path;
	pthread_t tid;
	bool tid_valid;
	volatile bool connected;
	int ep0_fd;
};

static struct hcusb_composite_gadget g_gadget;
static struct hcusb_gadget_winusb_config g_winusb_cfg;
static struct hcusb_ffs_cfg g_ffs_cfg[DEMO5_FFS_COUNT];
static struct demo5_ffs_ctx g_ffs[DEMO5_FFS_COUNT] = {
	{
		.name = "loop0",
		.ep0_path = "/dev/ffs-loop0/ep0",
		.ep1_path = "/dev/ffs-loop0/ep1",
		.ep2_path = "/dev/ffs-loop0/ep2",
		.ep0_fd = -1,
	},
	{
		.name = "loop1",
		.ep0_path = "/dev/ffs-loop1/ep0",
		.ep1_path = "/dev/ffs-loop1/ep1",
		.ep2_path = "/dev/ffs-loop1/ep2",
		.ep0_fd = -1,
	},
	{
		.name = "loop2",
		.ep0_path = "/dev/ffs-loop2/ep0",
		.ep1_path = "/dev/ffs-loop2/ep1",
		.ep2_path = "/dev/ffs-loop2/ep2",
		.ep0_fd = -1,
	},
};

static int g_usb_port;
static int g_active_usb_port = -1;
static bool g_started;
static volatile bool g_stop;
static pthread_t g_winusb_tid;
static bool g_winusb_tid_valid;
static char g_serial[32];
static char g_interface_name[32];

static const struct {
	struct usb_functionfs_descs_head_v2 header;
	__le32 fs_count;
	__le32 hs_count;
	__le32 os_count;
	struct {
		struct usb_interface_descriptor intf;
		struct usb_endpoint_descriptor_no_audio bulk_in;
		struct usb_endpoint_descriptor_no_audio bulk_out;
	} __attribute__((packed)) fs_descs, hs_descs;
	struct {
		struct usb_os_desc_header header;
		struct usb_ext_compat_desc compat;
	} __attribute__((packed)) os_compat_desc;
	struct {
		struct usb_os_desc_header header;
		struct usb_ext_prop_desc prop;
		const char prop_name[sizeof(DEMO5_WINUSB_EXT_NAME)];
		__le32 prop_data_len;
		const char prop_data[sizeof(DEMO5_WINUSB_EXT_DATA)];
	} __attribute__((packed)) os_ext_prop_desc;
} __attribute__((packed)) g_ffs_descs = {
	.header = {
		.magic = htole32(FUNCTIONFS_DESCRIPTORS_MAGIC_V2),
		.flags = htole32(FUNCTIONFS_HAS_FS_DESC |
				  FUNCTIONFS_HAS_HS_DESC |
				  FUNCTIONFS_HAS_MS_OS_DESC),
		.length = htole32(sizeof(g_ffs_descs)),
	},
	.fs_count = htole32(3),
	.fs_descs = {
		.intf = {
			.bLength = sizeof(g_ffs_descs.fs_descs.intf),
			.bDescriptorType = USB_DT_INTERFACE,
			.bNumEndpoints = 2,
			.bInterfaceClass = USB_CLASS_VENDOR_SPEC,
			.iInterface = 1,
		},
		.bulk_in = {
			.bLength = sizeof(g_ffs_descs.fs_descs.bulk_in),
			.bDescriptorType = USB_DT_ENDPOINT,
			.bEndpointAddress = 1 | USB_DIR_IN,
			.bmAttributes = USB_ENDPOINT_XFER_BULK,
		},
		.bulk_out = {
			.bLength = sizeof(g_ffs_descs.fs_descs.bulk_out),
			.bDescriptorType = USB_DT_ENDPOINT,
			.bEndpointAddress = 2 | USB_DIR_OUT,
			.bmAttributes = USB_ENDPOINT_XFER_BULK,
		},
	},
	.hs_count = htole32(3),
	.hs_descs = {
		.intf = {
			.bLength = sizeof(g_ffs_descs.hs_descs.intf),
			.bDescriptorType = USB_DT_INTERFACE,
			.bNumEndpoints = 2,
			.bInterfaceClass = USB_CLASS_VENDOR_SPEC,
			.iInterface = 1,
		},
		.bulk_in = {
			.bLength = sizeof(g_ffs_descs.hs_descs.bulk_in),
			.bDescriptorType = USB_DT_ENDPOINT,
			.bEndpointAddress = 1 | USB_DIR_IN,
			.bmAttributes = USB_ENDPOINT_XFER_BULK,
			.wMaxPacketSize = htole16(DEMO5_FFS_MAXPACKET),
		},
		.bulk_out = {
			.bLength = sizeof(g_ffs_descs.hs_descs.bulk_out),
			.bDescriptorType = USB_DT_ENDPOINT,
			.bEndpointAddress = 2 | USB_DIR_OUT,
			.bmAttributes = USB_ENDPOINT_XFER_BULK,
			.wMaxPacketSize = htole16(DEMO5_FFS_MAXPACKET),
		},
	},
	.os_count = htole32(2),
	.os_compat_desc = {
		.header = {
			.interface = 0,
			.dwLength = htole32(sizeof(g_ffs_descs.os_compat_desc)),
			.bcdVersion = htole16(1),
			.wIndex = htole16(0x0004),
			.bCount = 1,
			.Reserved = 0,
		},
		.compat = {
			.bFirstInterfaceNumber = 0,
			.Reserved1 = 0,
			.CompatibleID = "WINUSB",
			.SubCompatibleID = "",
			.Reserved2 = { 0 },
		},
	},
	.os_ext_prop_desc = {
		.header = {
			.interface = 0,
			.dwLength = htole32(sizeof(g_ffs_descs.os_ext_prop_desc)),
			.bcdVersion = htole16(1),
			.wIndex = htole16(0x0005),
			.wCount = htole16(1),
		},
		.prop = {
			.dwSize = htole32(sizeof(g_ffs_descs.os_ext_prop_desc) -
					  sizeof(g_ffs_descs.os_ext_prop_desc.header)),
			.dwPropertyDataType = htole32(DEMO5_USB_EXT_PROP_UNICODE),
			.wPropertyNameLength = htole16(sizeof(DEMO5_WINUSB_EXT_NAME)),
		},
		.prop_name = DEMO5_WINUSB_EXT_NAME,
		.prop_data_len = htole32(sizeof(DEMO5_WINUSB_EXT_DATA)),
		.prop_data = DEMO5_WINUSB_EXT_DATA,
	},
};

static const struct {
	struct usb_functionfs_strings_head header;
	struct {
		__le16 code;
		const char str1[sizeof("HcRTOS FFS Bulk Loopback")];
	} __attribute__((packed)) lang0;
} __attribute__((packed)) g_ffs_strings = {
	.header = {
		.magic = htole32(FUNCTIONFS_STRINGS_MAGIC),
		.length = htole32(sizeof(g_ffs_strings)),
		.str_count = htole32(1),
		.lang_count = htole32(1),
	},
	.lang0 = {
		htole16(0x0409),
		"HcRTOS FFS Bulk Loopback",
	},
};

static int demo5_write_all(int fd, const uint8_t *buf, size_t len)
{
	size_t done = 0;

	while (!g_stop && done < len) {
		ssize_t n = write(fd, buf + done, len - done);

		if (n < 0) {
			if (errno == EINTR)
				continue;
			return -errno;
		}
		if (n == 0)
			continue;
		done += (size_t)n;
	}

	return 0;
}

static int demo5_handle_ffs_event(struct demo5_ffs_ctx *ctx, int ep0)
{
	struct usb_functionfs_event ev;
	int ret;

	ret = read(ep0, &ev, sizeof(ev));
	if (ret < (int)sizeof(ev))
		return -EIO;

	switch (ev.type) {
	case FUNCTIONFS_SETUP:
		if (ev.u.setup.bRequestType & USB_DIR_IN)
			write(ep0, NULL, 0);
		else
			read(ep0, NULL, 0);
		break;
	case FUNCTIONFS_ENABLE:
		ctx->connected = true;
		printf("[cm-demo5][%s] ENABLE\n", ctx->name);
		break;
	case FUNCTIONFS_DISABLE:
		ctx->connected = false;
		printf("[cm-demo5][%s] DISABLE\n", ctx->name);
		break;
	default:
		break;
	}

	return 0;
}

static void *demo5_ffs_thread(void *arg)
{
	struct demo5_ffs_ctx *ctx = (struct demo5_ffs_ctx *)arg;
	uint8_t *buf = NULL;
	int ep0 = -1;
	int ep1 = -1;
	int ep2 = -1;
	int retry;
	int open_tries = 0;
	int last_errno = 0;
	ssize_t written;

	buf = malloc(DEMO5_FFS_BUF_SZ);
	if (!buf) {
		printf("[cm-demo5][%s] alloc buffer failed\n", ctx->name);
		return NULL;
	}

	printf("[cm-demo5][%s] waiting for %s\n", ctx->name, ctx->ep0_path);
	while (!g_stop) {
		ep0 = open(ctx->ep0_path, O_RDWR);
		if (ep0 >= 0)
			break;
		last_errno = errno;
		if (open_tries == 0 || (open_tries % 100) == 0)
			printf("[cm-demo5][%s] open %s failed: errno=%d try=%d\n",
			       ctx->name, ctx->ep0_path, last_errno, open_tries);
		open_tries++;
		usleep(20 * 1000);
	}
	if (g_stop)
		goto out;

	ctx->ep0_fd = ep0;
	printf("[cm-demo5][%s] opened %s fd=%d after %d tries\n",
	       ctx->name, ctx->ep0_path, ep0, open_tries);

	printf("[cm-demo5][%s] writing descriptors: %u bytes\n",
	       ctx->name, (unsigned int)sizeof(g_ffs_descs));
	written = write(ep0, &g_ffs_descs, sizeof(g_ffs_descs));
	if (written != (ssize_t)sizeof(g_ffs_descs)) {
		printf("[cm-demo5][%s] write descriptors failed: ret=%d expect=%u errno=%d\n",
		       ctx->name, (int)written, (unsigned int)sizeof(g_ffs_descs), errno);
		goto out;
	}
	printf("[cm-demo5][%s] descriptors written: %u bytes\n",
	       ctx->name, (unsigned int)sizeof(g_ffs_descs));

	written = write(ep0, &g_ffs_strings, sizeof(g_ffs_strings));
	if (written != (ssize_t)sizeof(g_ffs_strings)) {
		printf("[cm-demo5][%s] write strings failed: ret=%d expect=%u errno=%d\n",
		       ctx->name, (int)written, (unsigned int)sizeof(g_ffs_strings), errno);
		goto out;
	}
	printf("[cm-demo5][%s] strings written: %u bytes\n",
	       ctx->name, (unsigned int)sizeof(g_ffs_strings));
	printf("[cm-demo5][%s] descriptors accepted on %s\n",
	       ctx->name, ctx->ep0_path);

	for (retry = 100; !g_stop && retry > 0; retry--) {
		ep1 = open(ctx->ep1_path, O_RDWR);
		ep2 = open(ctx->ep2_path, O_RDWR);
		if (ep1 >= 0 && ep2 >= 0)
			break;
		if (ep1 >= 0) {
			close(ep1);
			ep1 = -1;
		}
		if (ep2 >= 0) {
			close(ep2);
			ep2 = -1;
		}
		usleep(20 * 1000);
	}
	if (ep1 < 0 || ep2 < 0) {
		printf("[cm-demo5][%s] open endpoints failed: %s %s\n",
		       ctx->name, ctx->ep1_path, ctx->ep2_path);
		goto out;
	}

	printf("[cm-demo5][%s] loopback ready: %s <-> %s\n",
	       ctx->name, ctx->ep2_path, ctx->ep1_path);

	while (!g_stop) {
		struct pollfd pfds[2];
		int nfds = 1;
		int ret;

		pfds[0].fd = ep0;
		pfds[0].events = POLLIN | POLLERR | POLLHUP;
		pfds[0].revents = 0;
		pfds[1].fd = ep2;
		pfds[1].events = POLLIN | POLLERR | POLLHUP;
		pfds[1].revents = 0;
		if (ctx->connected)
			nfds = 2;

		ret = poll(pfds, nfds, 200);
		if (ret < 0) {
			if (errno == EINTR)
				continue;
			printf("[cm-demo5][%s] poll failed: %d\n",
			       ctx->name, errno);
			break;
		}
		if (ret == 0)
			continue;

		if (pfds[0].revents & POLLIN)
			demo5_handle_ffs_event(ctx, ep0);
		if (pfds[0].revents & (POLLERR | POLLHUP))
			break;

		if (nfds > 1 && (pfds[1].revents & POLLIN)) {
			ssize_t n = read(ep2, buf, DEMO5_FFS_IO_CHUNK);

			if (n < 0) {
				if (errno == EINTR)
					continue;
				printf("[cm-demo5][%s] read failed: %d\n",
				       ctx->name, errno);
				break;
			}
			if (n > 0) {
				ret = demo5_write_all(ep1, buf, (size_t)n);
				if (ret < 0) {
					printf("[cm-demo5][%s] write failed: %d\n",
					       ctx->name, -ret);
					break;
				}
			}
		}
		if (nfds > 1 && (pfds[1].revents & (POLLERR | POLLHUP)))
			break;
	}

out:
	if (ep2 >= 0)
		close(ep2);
	if (ep1 >= 0)
		close(ep1);
	if (ep0 >= 0) {
		close(ep0);
		ctx->ep0_fd = -1;
	}
	free(buf);
	ctx->connected = false;
	printf("[cm-demo5][%s] thread exited\n", ctx->name);
	return NULL;
}

static int demo5_read_winusb_frame(int fd, uint8_t *buf, int *total_out)
{
	int rd = read(fd, buf, DEMO5_WINUSB_BUF_SZ);

	if (rd < 0) {
		if (errno == EINTR)
			return -EINTR;
		return -errno;
	}
	*total_out = rd;
	return 0;
}

static void *demo5_winusb_thread(void *arg)
{
	uint8_t *buf;
	char devpath[32];
	int fd = -1;

	(void)arg;
	snprintf(devpath, sizeof(devpath), "/dev/winusb%d", g_active_usb_port);

	buf = memalign(32, DEMO5_WINUSB_BUF_SZ);
	if (!buf) {
		printf("[cm-demo5][winusb] alloc buffer failed\n");
		return NULL;
	}

	while (!g_stop) {
		fd = open(devpath, O_RDWR);
		if (fd >= 0)
			break;
		usleep(50 * 1000);
	}
	if (g_stop)
		goto out;

	printf("[cm-demo5][winusb] loopback ready on %s\n", devpath);

	while (!g_stop) {
		struct pollfd pfd = {
			.fd = fd,
			.events = POLLIN | POLLERR | POLLHUP,
		};
		int ret = poll(&pfd, 1, 200);
		int total = 0;

		if (ret < 0) {
			if (errno == EINTR)
				continue;
			printf("[cm-demo5][winusb] poll failed: %d\n", errno);
			break;
		}
		if (ret == 0)
			continue;
		if (pfd.revents & (POLLERR | POLLHUP))
			break;
		if (!(pfd.revents & POLLIN))
			continue;

		ret = demo5_read_winusb_frame(fd, buf, &total);
		if (ret == -EINTR)
			continue;
		if (ret < 0) {
			printf("[cm-demo5][winusb] read failed: %d\n", -ret);
			break;
		}
		if (total > 0) {
			ret = demo5_write_all(fd, buf, (size_t)total);
			if (ret < 0) {
				printf("[cm-demo5][winusb] write failed: %d\n", -ret);
				break;
			}
		}
	}

out:
	if (fd >= 0)
		close(fd);
	free(buf);
	printf("[cm-demo5][winusb] thread exited\n");
	return NULL;
}

static void demo5_fill_winusb_config(int port)
{
	struct hcusb_gadget_winusb_config defaults;

	hcusb_gadget_winusb_get_default_config(&defaults);
	memset(g_serial, 0, sizeof(g_serial));
	memset(g_interface_name, 0, sizeof(g_interface_name));
	snprintf(g_serial, sizeof(g_serial), "CM-WINUSB-FFS3-P%d", port);
	snprintf(g_interface_name, sizeof(g_interface_name), "cm-winusb-ffs3-p%d", port);

	g_winusb_cfg = defaults;
	g_winusb_cfg.vid = DEMO5_VID;
	g_winusb_cfg.pid = DEMO5_PID;
	g_winusb_cfg.device_bcd = DEMO5_BCD;
	g_winusb_cfg.wcid_vendor_code = DEMO5_WINUSB_VENDOR_CODE;
	g_winusb_cfg.manufacturer = DEMO5_MANUFACTURER;
	g_winusb_cfg.product = DEMO5_PRODUCT;
	g_winusb_cfg.serial = g_serial;
	g_winusb_cfg.interface_name = g_interface_name;
	g_winusb_cfg.compat_id = DEMO5_WINUSB_COMPAT_ID;
	g_winusb_cfg.ext_prop_name = DEMO5_WINUSB_EXT_NAME;
	g_winusb_cfg.ext_prop_data = DEMO5_WINUSB_EXT_DATA;
	g_winusb_cfg.rx_idle_timeout_ms = DEMO5_WINUSB_RX_IDLE_MS;
	g_winusb_cfg.hostout_buf_sz = DEMO5_WINUSB_HOSTOUT_SZ;
}

static int demo5_start_threads(void)
{
	int i;
	int ret;

	g_stop = false;
	g_winusb_tid_valid = false;
	for (i = 0; i < DEMO5_FFS_COUNT; i++)
		g_ffs[i].tid_valid = false;

	for (i = 0; i < DEMO5_FFS_COUNT; i++) {
		ret = pthread_create(&g_ffs[i].tid, NULL, demo5_ffs_thread, &g_ffs[i]);
		if (ret) {
			printf("g_cm_ffs3_winusb: create ffs thread %d failed: %d\n", i, ret);
			return ret;
		}
		g_ffs[i].tid_valid = true;
	}

	ret = pthread_create(&g_winusb_tid, NULL, demo5_winusb_thread, NULL);
	if (ret) {
		printf("g_cm_ffs3_winusb: create winusb thread failed: %d\n", ret);
		return ret;
	}
	g_winusb_tid_valid = true;
	return 0;
}

static void demo5_stop_threads(void)
{
	int i;

	g_stop = true;

	if (g_winusb_tid_valid) {
		pthread_join(g_winusb_tid, NULL);
		g_winusb_tid_valid = false;
	}

	for (i = 0; i < DEMO5_FFS_COUNT; i++) {
		if (g_ffs[i].tid_valid) {
			pthread_join(g_ffs[i].tid, NULL);
			g_ffs[i].tid_valid = false;
		}
	}
}

static void demo5_stop_running(void)
{
	int port = (g_active_usb_port >= 0) ? g_active_usb_port : g_usb_port;

	g_stop = true;

	if (g_started) {
		printf("g_cm_ffs3_winusb: composite_deinit...\n");
		hcusb_composite_deinit(&g_gadget);
		g_started = false;
		printf("g_cm_ffs3_winusb: composite_deinit done\n");
	}

	demo5_stop_threads();

	hcusb_set_mode((uint8_t)port, MUSB_HOST);
	g_active_usb_port = -1;
}

static void demo5_help(void)
{
	printf("g_cm_ffs3_winusb: WinUSB(v2 loopback) + three FunctionFS loopbacks\n");
	printf("  Usage: g_cm_ffs3_winusb [-p <port>] [-s]\n");
	printf("  -p <port>    USB port number (default 0)\n");
	printf("  -s           Stop and deinit\n");
}

static bool demo5_any_ffs_thread_valid(void)
{
	int i;

	for (i = 0; i < DEMO5_FFS_COUNT; i++) {
		if (g_ffs[i].tid_valid)
			return true;
	}

	return false;
}

static int demo5_setup(int argc, char **argv)
{
	const char *udc_name = NULL;
	int ch;
	int i;
	int ret;

	g_usb_port = 0;
	opterr = 0;
	optind = 0;

	while ((ch = getopt(argc, argv, "hHsSp:P:")) != -1) {
		switch (ch) {
		case 'h':
		case 'H':
			demo5_help();
			return 0;
		case 'p':
		case 'P':
			g_usb_port = atoi(optarg);
			udc_name = get_udc_name((uint8_t)g_usb_port);
			if (!udc_name) {
				printf("g_cm_ffs3_winusb: invalid port %s\n", optarg);
				return -EINVAL;
			}
			break;
		case 's':
		case 'S':
			printf("g_cm_ffs3_winusb: stopping...\n");
			demo5_stop_running();
			printf("g_cm_ffs3_winusb: stopped\n");
			return 0;
		default:
			break;
		}
	}

	if (!udc_name)
		udc_name = get_udc_name((uint8_t)g_usb_port);
	if (!udc_name) {
		printf("g_cm_ffs3_winusb: invalid port %d\n", g_usb_port);
		return -EINVAL;
	}

	if (g_started || g_winusb_tid_valid || demo5_any_ffs_thread_valid()) {
		printf("g_cm_ffs3_winusb: already running, use '-s' to stop first\n");
		return -EBUSY;
	}

	demo5_fill_winusb_config(g_usb_port);

	memset(g_ffs_cfg, 0, sizeof(g_ffs_cfg));
	for (i = 0; i < DEMO5_FFS_COUNT; i++)
		g_ffs_cfg[i].dev_name = g_ffs[i].name;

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
	g_gadget.config_label = "CM Demo5 Config";
	g_gadget.config_bmAttributes = USB_CONFIG_ATT_ONE;
	g_gadget.config_max_power_ma = 250;
	g_gadget.functions[0].type = &hcusb_func_winusb;
	g_gadget.functions[0].cfg = &g_winusb_cfg;
	g_gadget.functions[1].type = &hcusb_func_ffs;
	g_gadget.functions[1].cfg = &g_ffs_cfg[0];
	g_gadget.functions[2].type = &hcusb_func_ffs;
	g_gadget.functions[2].cfg = &g_ffs_cfg[1];
	g_gadget.functions[3].type = &hcusb_func_ffs;
	g_gadget.functions[3].cfg = &g_ffs_cfg[2];
	g_gadget.num_functions = 1 + DEMO5_FFS_COUNT;

	g_active_usb_port = g_usb_port;

	printf("g_cm_ffs3_winusb: build %s\n", DEMO5_BUILD_TAG);
	printf("g_cm_ffs3_winusb: starting composite gadget on %s...\n", udc_name);

	ret = demo5_start_threads();
	if (ret) {
		demo5_stop_threads();
		g_active_usb_port = -1;
		return ret;
	}

	ret = hcusb_composite_init(udc_name, &g_gadget);
	if (ret) {
		printf("g_cm_ffs3_winusb: composite_init failed: %d\n", ret);
		demo5_stop_threads();
		g_active_usb_port = -1;
		hcusb_set_mode((uint8_t)g_usb_port, MUSB_HOST);
		return ret;
	}

	hcusb_set_mode((uint8_t)g_usb_port, MUSB_PERIPHERAL);
	g_started = true;

	printf("g_cm_ffs3_winusb: running.\n"
	       "  WinUSB node -> /dev/winusb%d\n"
	       "  FFS loop0 -> /dev/ffs-loop0/ep0 ep1 ep2\n"
	       "  FFS loop1 -> /dev/ffs-loop1/ep0 ep1 ep2\n"
	       "  FFS loop2 -> /dev/ffs-loop2/ep0 ep1 ep2\n"
	       "  Use 'g_cm_ffs3_winusb -s' to stop.\n",
	       g_usb_port);
	return 0;
}

CONSOLE_CMD(g_cm_ffs3_winusb, "usb", demo5_setup, CONSOLE_CMD_MODE_SELF,
	    "Composite demo5: WinUSB(v2 loopback) + three FunctionFS loopbacks")
CONSOLE_CMD(g_cm_ffs2_winusb, "usb", demo5_setup, CONSOLE_CMD_MODE_SELF,
	    "Composite demo5 compat alias: WinUSB(v2 loopback) + three FunctionFS loopbacks")
