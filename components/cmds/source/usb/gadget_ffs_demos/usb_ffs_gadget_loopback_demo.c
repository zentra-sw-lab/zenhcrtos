#include <endian.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/usb/functionfs.h>
#include <poll.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/select.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include <pthread.h>

#include <kernel/drivers/hcusb.h>
#include <kernel/lib/console.h>

#define EP0_IDX 0
#define EP_IN_IDX 1
#define EP_OUT_IDX 2

#define DEMO_INTERFACE_STRING "ffs bulk loopback"
#define LOOPBACK_BUF_SIZE (32 * 1024)
#define EP0_POLL_FOREVER 0

enum gadget_mode {
	GADGET_MODE_LOOPBACK = 0,
	GADGET_MODE_EP0_POLL,
};

/* Global state so a separate "-s" invocation can stop the running gadget thread. */
static int g_ep[3] = { -1, -1, -1 };
static uint8_t *g_buf = NULL;
static volatile int g_running = 0;
static volatile int g_stop_requested = 0;
static volatile int g_functionfs_inited = 0;
static volatile int g_tid_valid = 0;
static pthread_t g_tid;
static char g_ffs_path[256] = "/dev/ffs";
static enum gadget_mode g_gadget_mode = GADGET_MODE_LOOPBACK;
static uint32_t g_ep0_poll_target = EP0_POLL_FOREVER;

enum gadget_terminate_target {
	TERMINATE_EP_IN,
	TERMINATE_EP_OUT,
	TERMINATE_EP_ALL,
};

struct ep0_poll_stats {
	uint32_t wakeups;
	uint32_t read_events;
	uint32_t err_hup_only_wakes;
};

static const struct {
	struct usb_functionfs_descs_head_v2 header;
	__le32 fs_count;
	__le32 hs_count;
	struct {
		struct usb_interface_descriptor intf;
		struct usb_endpoint_descriptor_no_audio bulk_in;
		struct usb_endpoint_descriptor_no_audio bulk_out;
	} __attribute__((packed)) fs_descs, hs_descs;
} __attribute__((packed)) ffs_descs = {
	.header = {
		.magic = htole32(FUNCTIONFS_DESCRIPTORS_MAGIC_V2),
		.flags = htole32(FUNCTIONFS_HAS_FS_DESC | FUNCTIONFS_HAS_HS_DESC),
		.length = htole32(sizeof(ffs_descs)),
	},
	.fs_count = htole32(3),
	.fs_descs = {
		.intf = {
			.bLength = sizeof(ffs_descs.fs_descs.intf),
			.bDescriptorType = USB_DT_INTERFACE,
			.bNumEndpoints = 2,
			.bInterfaceClass = USB_CLASS_VENDOR_SPEC,
			.iInterface = 1,
		},
		.bulk_in = {
			.bLength = sizeof(ffs_descs.fs_descs.bulk_in),
			.bDescriptorType = USB_DT_ENDPOINT,
			.bEndpointAddress = 1 | USB_DIR_IN,
			.bmAttributes = USB_ENDPOINT_XFER_BULK,
		},
		.bulk_out = {
			.bLength = sizeof(ffs_descs.fs_descs.bulk_out),
			.bDescriptorType = USB_DT_ENDPOINT,
			.bEndpointAddress = 2 | USB_DIR_OUT,
			.bmAttributes = USB_ENDPOINT_XFER_BULK,
		},
	},
	.hs_count = htole32(3),
	.hs_descs = {
		.intf = {
			.bLength = sizeof(ffs_descs.hs_descs.intf),
			.bDescriptorType = USB_DT_INTERFACE,
			.bNumEndpoints = 2,
			.bInterfaceClass = USB_CLASS_VENDOR_SPEC,
			.iInterface = 1,
		},
		.bulk_in = {
			.bLength = sizeof(ffs_descs.hs_descs.bulk_in),
			.bDescriptorType = USB_DT_ENDPOINT,
			.bEndpointAddress = 1 | USB_DIR_IN,
			.bmAttributes = USB_ENDPOINT_XFER_BULK,
			.wMaxPacketSize = htole16(512),
		},
		.bulk_out = {
			.bLength = sizeof(ffs_descs.hs_descs.bulk_out),
			.bDescriptorType = USB_DT_ENDPOINT,
			.bEndpointAddress = 2 | USB_DIR_OUT,
			.bmAttributes = USB_ENDPOINT_XFER_BULK,
			.wMaxPacketSize = htole16(512),
		},
	},
};

static const struct {
	struct usb_functionfs_strings_head header;
	struct {
		__le16 code;
		const char str1[sizeof(DEMO_INTERFACE_STRING)];
	} __attribute__((packed)) lang0;
} __attribute__((packed)) ffs_strings = {
	.header = {
		.magic = htole32(FUNCTIONFS_STRINGS_MAGIC),
		.length = htole32(sizeof(ffs_strings)),
		.str_count = htole32(1),
		.lang_count = htole32(1),
	},
	.lang0 = {
		htole16(0x0409),
		DEMO_INTERFACE_STRING,
	},
};

static int handle_ep0_event(int ep0, int *connected)
{
	struct usb_functionfs_event event;
	int ret;

	printf("gadget: ep0_event: reading ep0 fd=%d...\n", ep0);
	ret = read(ep0, &event, sizeof(event));
	if (ret <= 0)
	{
		int e = errno;
		printf("gadget: ep0_event: read ret=%d errno=%d\n", ret, e);
		return -EIO;
	}

	switch (event.type) {
	case FUNCTIONFS_SETUP:
		if (event.u.setup.bRequestType & USB_DIR_IN)
			(void)write(ep0, NULL, 0);
		else
			(void)read(ep0, NULL, 0);
		break;
	case FUNCTIONFS_ENABLE:
		*connected = 1;
		printf("gadget: enabled\n");
		break;
	case FUNCTIONFS_DISABLE:
		*connected = 0;
		printf("gadget: disabled\n");
		break;
	default:
		break;
	}

	printf("gadget: ep0_event: event.type=%d connected=%d\n", (int)event.type, *connected);
	return 0;
}

static int parse_u32_arg(const char *s, uint32_t *out)
{
	char *end = NULL;
	unsigned long value;

	if (!s || !out)
		return -EINVAL;

	errno = 0;
	value = strtoul(s, &end, 10);
	if (errno || end == s || *end != '\0' || value > UINT32_MAX)
		return -EINVAL;

	*out = (uint32_t)value;
	return 0;
}

static int wait_fd_event(int fd, short events, short *revents, const char *tag)
{
	struct pollfd pfd = {
		.fd = fd,
		.events = events,
	};
	int ret;

	printf("gadget: %s: poll begin fd=%d events=0x%x\n", tag, fd, events);
	ret = poll(&pfd, 1, -1);
	if (ret < 0) {
		int e = errno;
		printf("gadget: %s: poll ret=%d errno=%d\n", tag, ret, e);
		return -e;
	}
	if (ret == 0) {
		printf("gadget: %s: poll timeout ret=0\n", tag);
		return -ETIMEDOUT;
	}

	if (revents)
		*revents = pfd.revents;

	printf("gadget: %s: poll wake ret=%d revents=0x%x\n", tag, ret, pfd.revents);
	if (!(pfd.revents & events) && (pfd.revents & (POLLERR | POLLHUP))) {
		printf("gadget: %s: poll woke only on ERR/HUP, check driver state handling\n",
		       tag);
	}
	return 0;
}

static int wait_fd_select(int fd, int want_read, int want_write, const char *tag)
{
	fd_set rfds;
	fd_set wfds;
	fd_set efds;
	int ret;

	FD_ZERO(&rfds);
	FD_ZERO(&wfds);
	FD_ZERO(&efds);

	if (want_read)
		FD_SET(fd, &rfds);
	if (want_write)
		FD_SET(fd, &wfds);
	FD_SET(fd, &efds);

	printf("gadget: %s: select begin fd=%d read=%d write=%d\n",
	       tag, fd, want_read, want_write);
	ret = select(fd + 1,
		     want_read ? &rfds : NULL,
		     want_write ? &wfds : NULL,
		     &efds,
		     NULL);
	if (ret < 0) {
		int e = errno;
		printf("gadget: %s: select ret=%d errno=%d\n", tag, ret, e);
		return -e;
	}
	if (ret == 0) {
		printf("gadget: %s: select timeout ret=0\n", tag);
		return -ETIMEDOUT;
	}

	printf("gadget: %s: select wake ret=%d readable=%ld writable=%ld except=%ld\n",
	       tag, ret,
	       want_read ? FD_ISSET(fd, &rfds) : 0,
	       want_write ? FD_ISSET(fd, &wfds) : 0,
	       FD_ISSET(fd, &efds));
	return 0;
}

static int open_ep0_only(const char *ffs_path, int *ep0)
{
	char path[128];

	snprintf(path, sizeof(path), "%s/ep0", ffs_path);
	*ep0 = open(path, O_RDWR);
	if (*ep0 < 0)
		return -errno;

	if (write(*ep0, &ffs_descs, sizeof(ffs_descs)) < 0)
		return -errno;
	if (write(*ep0, &ffs_strings, sizeof(ffs_strings)) < 0)
		return -errno;

	return 0;
}

static int open_endpoints(const char *ffs_path, int ep[3])
{
	char path[128];
	int i;

	if (open_ep0_only(ffs_path, &ep[EP0_IDX]) < 0)
		return -errno;

	for (i = 1; i <= 2; i++) {
		snprintf(path, sizeof(path), "%s/ep%d", ffs_path, i);
		ep[i] = open(path, O_RDWR);
		if (ep[i] < 0)
			return -errno;
	}

	return 0;
}

static void close_endpoints(int ep[3])
{
	int i;

	for (i = 0; i < 3; i++) {
		if (ep[i] >= 0)
			close(ep[i]);
	}
}

static int gadget_terminate_endpoints(enum gadget_terminate_target target)
{
	int ret = 0;
	int start;
	int end;
	int i;

	if (!g_running) {
		printf("gadget: not running, skip terminate\n");
		return -ENODEV;
	}

	switch (target) {
	case TERMINATE_EP_IN:
		start = EP_IN_IDX;
		end = EP_IN_IDX;
		break;
	case TERMINATE_EP_OUT:
		start = EP_OUT_IDX;
		end = EP_OUT_IDX;
		break;
	case TERMINATE_EP_ALL:
	default:
		start = EP_IN_IDX;
		end = EP_OUT_IDX;
		break;
	}

	for (i = start; i <= end; i++) {
		int rc;

		if (g_ep[i] < 0) {
			printf("gadget: terminate ep%d skipped, fd not ready\n", i);
			ret = ret ? ret : -ENODEV;
			continue;
		}

		rc = ioctl(g_ep[i], FUNCTIONFS_ENDPOINT_TERMINATE, NULL);
		if (rc < 0) {
			int e = errno;
			printf("gadget: terminate ep%d failed, fd=%d errno=%d\n", i, g_ep[i], e);
			ret = ret ? ret : -e;
			continue;
		}

		printf("gadget: terminate ep%d ok, fd=%d\n", i, g_ep[i]);
	}

	return ret;
}

static void dump_ep0_poll_stats(const struct ep0_poll_stats *stats)
{
	if (!stats)
		return;

	printf("gadget: ep0 poll stats: wakeups=%lu read_events=%lu err_hup_only=%lu\n",
	       (unsigned long)stats->wakeups,
	       (unsigned long)stats->read_events,
	       (unsigned long)stats->err_hup_only_wakes);
}

static int gadget_stop_and_deinit(void)
{
	int i;

	if (!g_running) {
		printf("gadget: not running, skip stop\n");
		return 0;
	}

	g_stop_requested = 1;

	/* Closing EP fds should unblock any pending read/write in the gadget loop. */
	for (i = 0; i < 3; i++) {
		if (g_ep[i] >= 0) {
			close(g_ep[i]);
			g_ep[i] = -1;
		}
	}
	printf("gadget: stop requested, endpoints closed\n");

	/*
	 * On this platform, close(fd) from another thread may not always wake
	 * blocking ep0/read/write paths immediately. Deinit FunctionFS first to
	 * force those blocking calls to return so pthread_join can complete.
	 */
	if (g_functionfs_inited) {
		hcusb_gadget_functionfs_deinit();
		g_functionfs_inited = 0;
	}

	if (g_tid_valid) {
		printf("gadget: waiting for gadget pthread to exit...\n");
		void *ret = NULL;
		(void)pthread_join(g_tid, &ret);
		printf("gadget: gadget pthread exited\n");
		g_tid_valid = 0;
	}

	/* Thread exit path owns functionfs_deinit. Switch mode after it finishes. */
	hcusb_set_mode(USB_PORT_0, MUSB_HOST);
	printf("gadget: switched to HOST mode\n");

	g_running = 0;
	g_stop_requested = 0;
	return 0;
}

static void *gadget_ep0_poll_thread(void *arg)
{
	int ep[3] = { -1, -1, -1 };
	int connected = 0;
	int ret = 0;
	struct ep0_poll_stats stats = { 0 };

	(void)arg;

	hcusb_gadget_functionfs_init(get_udc_name(USB_PORT_0));
	g_functionfs_inited = 1;
	hcusb_set_mode(USB_PORT_0, MUSB_PERIPHERAL);

	ret = open_ep0_only(g_ffs_path, &ep[EP0_IDX]);
	if (ret < 0) {
		printf("gadget: open ep0 failed, ret=%d\n", ret);
		goto thread_out;
	}

	g_ep[EP0_IDX] = ep[EP0_IDX];
	printf("gadget: ep0 poll monitor started on %s, target_wakeups=%lu (0 means forever)\n",
	       g_ffs_path, (unsigned long)g_ep0_poll_target);

	while (!g_stop_requested) {
		short revents = 0;

		ret = wait_fd_event(ep[EP0_IDX], POLLIN | POLLERR | POLLHUP, &revents, "ep0-monitor");
		if (ret < 0) {
			if (g_stop_requested)
				break;
			goto thread_out;
		}

		stats.wakeups++;
		if (!(revents & POLLIN) && (revents & (POLLERR | POLLHUP)))
			stats.err_hup_only_wakes++;

		ret = handle_ep0_event(ep[EP0_IDX], &connected);
		if (ret < 0) {
			printf("gadget: ep0 monitor handle event failed, ret=%d revents=0x%x\n",
			       ret, revents);
			goto thread_out;
		}
		stats.read_events++;

		if (g_ep0_poll_target && stats.wakeups >= g_ep0_poll_target) {
			printf("gadget: ep0 monitor reached target wakeups=%lu\n",
			       (unsigned long)g_ep0_poll_target);
			break;
		}
	}

thread_out:
	if (!g_stop_requested)
		close_endpoints(ep);

	dump_ep0_poll_stats(&stats);

	if (g_functionfs_inited) {
		if (g_stop_requested) {
			printf("gadget: ep0 monitor skip deinit on stop, g_functionfs_inited=%d ret=%d\n",
			       g_functionfs_inited, ret);
		} else {
			printf("gadget: ep0 monitor deinit begin, g_functionfs_inited=%d ret=%d\n",
			       g_functionfs_inited, ret);
			hcusb_gadget_functionfs_deinit();
			g_functionfs_inited = 0;
			printf("gadget: ep0 monitor deinit end, g_functionfs_inited=%d\n",
			       g_functionfs_inited);
		}
	}

	g_running = 0;
	g_stop_requested = 0;
	printf("gadget: ep0 monitor thread exiting\n");
	return NULL;
}

static void *gadget_loopback_thread(void *arg)
{
	(void)arg;

	int ep[3] = { -1, -1, -1 };
	uint8_t *buf = NULL;
	int connected = 0;
	int ret = 0;

	buf = malloc(LOOPBACK_BUF_SIZE);
	if (!buf)
		goto thread_out;
	g_buf = buf;

	hcusb_gadget_functionfs_init(get_udc_name(USB_PORT_0));
	g_functionfs_inited = 1;
	hcusb_set_mode(USB_PORT_0, MUSB_PERIPHERAL);

	ret = open_endpoints(g_ffs_path, ep);
	if (ret < 0) {
		printf("gadget: open ffs endpoints failed, ret=%d\n", ret);
		goto thread_out;
	}

	memcpy(g_ep, ep, sizeof(g_ep));
	printf("gadget: ffs loopback (pthread) started on %s\n", g_ffs_path);

	while (1) {
		int n;
		int written;
		short revents = 0;

		if (g_stop_requested)
			break;

		while (!connected) {
			printf("gadget: waiting for host enable event...\n");
			ret = wait_fd_event(ep[0], POLLIN | POLLERR | POLLHUP, &revents, "ep0");
			if (ret < 0) {
				if (g_stop_requested)
					goto thread_out;
				goto thread_out;
			}
			if (g_stop_requested)
				goto thread_out;
			printf("gadget: calling handle_ep0_event(ep0=%d)...\n", ep[0]);
			ret = handle_ep0_event(ep[0], &connected);
			printf("gadget: handle_ep0_event returned ret=%d connected=%d\n", ret, connected);
			if (ret < 0)
				goto thread_out;
			if (g_stop_requested)
				goto thread_out;
		}

		printf("gadget: connected, waiting bulk out data...\n");
		ret = wait_fd_select(ep[EP_OUT_IDX], 1, 0, "bulk_out");
		if (ret < 0) {
			if (g_stop_requested)
				break;
			goto thread_out;
		}
		if (g_stop_requested)
			break;
		printf("gadget: bulk_out: read begin ep=%d len=%d\n", ep[EP_OUT_IDX], LOOPBACK_BUF_SIZE);
		n = read(ep[EP_OUT_IDX], buf, LOOPBACK_BUF_SIZE);
		if (n < 0) {
			ret = -errno;
			printf("gadget: bulk_out: read ret=%d errno=%d\n", (int)n, errno);
			if (ret == -ECONNRESET || ret == -ESHUTDOWN) {
				if (g_stop_requested)
					break;
				printf("gadget: read disconnected, ret=%d, re-wait connect\n", ret);
				connected = 0;
				continue;
			}
			printf("gadget: read failed, ret=%d\n", ret);
			goto thread_out;
		}
		if (n == 0) {
			printf("gadget: read 0 byte packet, continue\n");
			continue;
		}
		printf("gadget: read %d bytes from host\n", n);

		ret = wait_fd_select(ep[EP_IN_IDX], 0, 1, "bulk_in");
		if (ret < 0) {
			if (g_stop_requested)
				break;
			goto thread_out;
		}
		if (g_stop_requested)
			break;

		written = write(ep[EP_IN_IDX], buf, n);
		if (written < 0) {
			ret = -errno;
			if (ret == -ECONNRESET || ret == -ESHUTDOWN) {
				if (g_stop_requested)
					break;
				printf("gadget: write disconnected, ret=%d, re-wait connect\n", ret);
				connected = 0;
				continue;
			}
			printf("gadget: write failed, ret=%d\n", ret);
			goto thread_out;
		}
		if (written != n) {
			printf("gadget: short write, read=%d write=%d\n", n, written);
		} else {
			printf("gadget: loopback ok, echoed %d bytes\n", written);
		}
	}

thread_out:
	/* If "-s" closed endpoints already, avoid double-close on recycled fds. */
	if (!g_stop_requested)
		close_endpoints(ep);

	if (g_buf) {
		free(g_buf);
		g_buf = NULL;
	}

	if (g_functionfs_inited) {
		if (g_stop_requested) {
			/* Stop path owns FunctionFS deinit in the caller thread. */
			printf("gadget: worker thread skip deinit on stop, g_functionfs_inited=%d ret=%d\n",
			       g_functionfs_inited, ret);
		} else {
			printf("gadget: worker thread deinit begin, g_functionfs_inited=%d g_stop_requested=%d g_running=%d ret=%d\n",
			       g_functionfs_inited, g_stop_requested, g_running, ret);
			hcusb_gadget_functionfs_deinit();
			g_functionfs_inited = 0;
			printf("gadget: worker thread deinit end, g_functionfs_inited=%d\n", g_functionfs_inited);
		}
	}

	{
		int stop = g_stop_requested;
		g_running = 0;
		g_stop_requested = 0;
		printf("gadget: pthread exiting (stop=%d)\n", stop);
	}
	return NULL;
}

int usb_ffs_gadget_loopback_demo(int argc, char **argv)
{
	const char *ffs_path = "/dev/ffs";
	int stop_only = 0;
	int terminate_only = 0;
	enum gadget_mode mode = GADGET_MODE_LOOPBACK;
	uint32_t ep0_poll_target = EP0_POLL_FOREVER;
	enum gadget_terminate_target terminate_target = TERMINATE_EP_ALL;
	int argi;

	/* Supported:
	 *  usb_ffs_demo gadget [ffs_path]
	 *  usb_ffs_demo gadget -s
	 *  usb_ffs_demo gadget [ffs_path] -s
	 *  usb_ffs_demo gadget -t [in|out|all]
	 *  usb_ffs_demo gadget [ffs_path] -p [wakeups]
	 */
	if (argc > 5) {
		printf("usage: gadget [ffs_path] [-s] | [-t [in|out|all]] | [-p [wakeups]]\n");
		return -EINVAL;
	}

	for (argi = 1; argi < argc; argi++) {
		if (!argv[argi])
			continue;

		if (!strcmp(argv[argi], "-s")) {
			stop_only = 1;
			continue;
		}

		if (!strcmp(argv[argi], "-t")) {
			terminate_only = 1;
			if (argi + 1 < argc && argv[argi + 1]) {
				if (!strcmp(argv[argi + 1], "in")) {
					terminate_target = TERMINATE_EP_IN;
					argi++;
				} else if (!strcmp(argv[argi + 1], "out")) {
					terminate_target = TERMINATE_EP_OUT;
					argi++;
				} else if (!strcmp(argv[argi + 1], "all")) {
					terminate_target = TERMINATE_EP_ALL;
					argi++;
				}
			}
			continue;
		}

		if (!strcmp(argv[argi], "-p")) {
			mode = GADGET_MODE_EP0_POLL;
			if (argi + 1 < argc && argv[argi + 1] && argv[argi + 1][0] != '-') {
				int rc = parse_u32_arg(argv[argi + 1], &ep0_poll_target);
				if (rc < 0) {
					printf("gadget: invalid ep0 poll wakeup target '%s'\n", argv[argi + 1]);
					return rc;
				}
				argi++;
			}
			continue;
		}

		if (argv[argi][0] == '-') {
			printf("usage: gadget [ffs_path] [-s] | [-t [in|out|all]] | [-p [wakeups]]\n");
			return -EINVAL;
		}

		ffs_path = argv[argi];
	}

	if (stop_only && terminate_only) {
		printf("gadget: '-s' and '-t' cannot be used together\n");
		return -EINVAL;
	}
	if (stop_only && mode == GADGET_MODE_EP0_POLL) {
		printf("gadget: '-s' stops the current gadget worker directly; no need to combine with '-p'\n");
		return -EINVAL;
	}

	if (stop_only)
		return gadget_stop_and_deinit();
	if (terminate_only)
		return gadget_terminate_endpoints(terminate_target);

	if (g_running) {
		printf("gadget: already running, refuse to start again\n");
		return -EBUSY;
	}

	g_stop_requested = 0;
	g_running = 1;
	g_gadget_mode = mode;
	g_ep0_poll_target = ep0_poll_target;

	strncpy(g_ffs_path, ffs_path, sizeof(g_ffs_path) - 1);
	g_ffs_path[sizeof(g_ffs_path) - 1] = '\0';

	memset(g_ep, -1, sizeof(g_ep));
	g_buf = NULL;
	g_functionfs_inited = 0;
	g_tid_valid = 0;

	pthread_attr_t attr;
	pthread_attr_init(&attr);
	pthread_attr_setstacksize(&attr, 8192);
	{
		void *(*thread_entry)(void *) =
			(g_gadget_mode == GADGET_MODE_EP0_POLL) ? gadget_ep0_poll_thread
							 : gadget_loopback_thread;
		int pr = pthread_create(&g_tid, &attr, thread_entry, NULL);
		pthread_attr_destroy(&attr);
		if (pr != 0) {
			printf("gadget: pthread_create failed: %d\n", pr);
			g_running = 0;
			return -pr;
		}
	}
	g_tid_valid = 1;
	if (g_gadget_mode == GADGET_MODE_EP0_POLL) {
		printf("gadget: ep0 poll monitor started, use 'usb_ffs_demo gadget -s' to stop\n");
	} else {
		printf("gadget: pthread started, use 'usb_ffs_demo gadget -s' to stop\n");
	}
	return 0;
}

CONSOLE_CMD(gadget, "usb_ffs_demo", usb_ffs_gadget_loopback_demo, CONSOLE_CMD_MODE_SELF, "gadget [ffs_path] [-s] | [-t [in|out|all]] | [-p [wakeups]]")
