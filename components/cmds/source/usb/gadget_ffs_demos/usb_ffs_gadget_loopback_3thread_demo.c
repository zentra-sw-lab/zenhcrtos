#include <endian.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/usb/functionfs.h>
#include <poll.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include <kernel/drivers/hcusb.h>
#include <kernel/lib/console.h>

#define EP0_IDX 0
#define EP_IN_IDX 1
#define EP_OUT_IDX 2

#define DEMO_INTERFACE_STRING "ffs bulk loopback"
#define LOOPBACK_BUF_SIZE (32 * 1024)
#define DEFAULT_SPLIT_READ_CHUNK 64
#define DISCONNECT_IDLE_US 10000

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

struct loopback_ctx {
	int ep[3];
	char ffs_path[256];
	volatile int running;
	volatile int stop_requested;
	volatile int functionfs_inited;
	volatile int connected;
	pthread_t ep0_tid;
	pthread_t io_tid;
	int ep0_tid_valid;
	int io_tid_valid;
	uint8_t *buf;
	size_t split_read_len;
};

static struct loopback_ctx g_ctx = {
	.ep = { -1, -1, -1 },
};

static void note_disconnect(struct loopback_ctx *ctx, const char *tag, short revents)
{
	if (ctx->connected) {
		printf("gadget3: %s: treat revents=0x%x as disconnect\n", tag, revents);
		ctx->connected = 0;
	}
}

static int is_disconnect_errno(int err)
{
	switch (err) {
	case ECONNRESET:
	case ESHUTDOWN:
	case ETIMEDOUT:
	case ENODEV:
		return 1;
	default:
		return 0;
	}
}

static void terminate_bulk_eps(struct loopback_ctx *ctx, const char *reason)
{
	int i;

	for (i = EP_IN_IDX; i <= EP_OUT_IDX; i++) {
		int rc;

		if (ctx->ep[i] < 0)
			continue;

		rc = ioctl(ctx->ep[i], FUNCTIONFS_ENDPOINT_TERMINATE, NULL);
		if (rc < 0 && errno != ENODEV)
			printf("gadget3: %s: terminate ep%d failed errno=%d\n",
			       reason, i, errno);
	}
}

static int wait_fd_poll(int fd, short events, short *revents, const char *tag)
{
	struct pollfd pfd = {
		.fd = fd,
		.events = events,
	};
	int ret;

	ret = poll(&pfd, 1, -1);
	if (ret < 0) {
		int e = errno;
		printf("gadget3: %s: poll ret=%d errno=%d\n", tag, ret, e);
		return -e;
	}

	if (revents)
		*revents = pfd.revents;

	return 0;
}

static int handle_ep0_event(struct loopback_ctx *ctx)
{
	struct usb_functionfs_event event;
	int ret;

	ret = read(ctx->ep[EP0_IDX], &event, sizeof(event));
	if (ret <= 0) {
		int e = errno;
		printf("gadget3: ep0: read ret=%d errno=%d\n", ret, e);
		if (ret < 0 && (is_disconnect_errno(e) || e == EAGAIN)) {
			ctx->connected = 0;
			terminate_bulk_eps(ctx, "ep0-read");
			usleep(DISCONNECT_IDLE_US);
			return 0;
		}
		return (ret < 0) ? -e : -EIO;
	}

	switch (event.type) {
	case FUNCTIONFS_SETUP:
		if (event.u.setup.bRequestType & USB_DIR_IN)
			(void)write(ctx->ep[EP0_IDX], NULL, 0);
		else
			(void)read(ctx->ep[EP0_IDX], NULL, 0);
		break;
	case FUNCTIONFS_ENABLE:
		ctx->connected = 1;
		printf("gadget3: ep0: enabled\n");
		break;
	case FUNCTIONFS_DISABLE:
		ctx->connected = 0;
		terminate_bulk_eps(ctx, "ep0-disable");
		printf("gadget3: ep0: disabled\n");
		break;
	default:
		break;
	}

	return 0;
}

static int open_endpoints(struct loopback_ctx *ctx)
{
	char path[320];
	int i;

	snprintf(path, sizeof(path), "%s/ep0", ctx->ffs_path);
	ctx->ep[EP0_IDX] = open(path, O_RDWR);
	if (ctx->ep[EP0_IDX] < 0)
		return -errno;

	if (write(ctx->ep[EP0_IDX], &ffs_descs, sizeof(ffs_descs)) < 0)
		return -errno;
	if (write(ctx->ep[EP0_IDX], &ffs_strings, sizeof(ffs_strings)) < 0)
		return -errno;

	for (i = 1; i <= 2; i++) {
		snprintf(path, sizeof(path), "%s/ep%d", ctx->ffs_path, i);
		ctx->ep[i] = open(path, O_RDWR);
		if (ctx->ep[i] < 0)
			return -errno;
	}

	return 0;
}

static void close_endpoints(struct loopback_ctx *ctx)
{
	int i;

	for (i = 0; i < 3; i++) {
		if (ctx->ep[i] >= 0) {
			close(ctx->ep[i]);
			ctx->ep[i] = -1;
		}
	}
}

static void join_threads(struct loopback_ctx *ctx)
{
	if (ctx->ep0_tid_valid) {
		(void)pthread_join(ctx->ep0_tid, NULL);
		ctx->ep0_tid_valid = 0;
	}

	if (ctx->io_tid_valid) {
		(void)pthread_join(ctx->io_tid, NULL);
		ctx->io_tid_valid = 0;
	}
}

static void stop_worker_threads(struct loopback_ctx *ctx, const char *reason)
{
	ctx->stop_requested = 1;
	ctx->connected = 0;

	terminate_bulk_eps(ctx, reason);

	if (ctx->functionfs_inited) {
		hcusb_gadget_functionfs_deinit();
		ctx->functionfs_inited = 0;
	}

	join_threads(ctx);
}

static void *ep0_thread(void *arg)
{
	struct loopback_ctx *ctx = arg;
	int ret = 0;

	while (!ctx->stop_requested) {
		short revents = 0;

		ret = wait_fd_poll(ctx->ep[EP0_IDX], POLLIN | POLLERR | POLLHUP, &revents,
				 "ep0");
		if (ret < 0) {
			if (ctx->stop_requested)
				break;
			goto out;
		}

		if (!(revents & POLLIN)) {
			if (revents & (POLLERR | POLLHUP)) {
				ctx->connected = 0;
				terminate_bulk_eps(ctx, "ep0-poll");
				usleep(DISCONNECT_IDLE_US);
				continue;
			}
			continue;
		}

		ret = handle_ep0_event(ctx);
		if (ret < 0) {
			if (ctx->stop_requested)
				break;
			goto out;
		}
	}

out:
	printf("gadget3: ep0 thread exit ret=%d stop=%d\n", ret, ctx->stop_requested);
	return NULL;
}

static void *loopback_io_thread(void *arg)
{
	struct loopback_ctx *ctx = arg;
	int ret = 0;
	int chunk_len = ctx->split_read_len ? (int)ctx->split_read_len : LOOPBACK_BUF_SIZE;

	while (!ctx->stop_requested) {
		int frame_done = 0;
		int n;
		int total = 0;
		int written = 0;
		short revents = 0;

		if (!ctx->connected) {
			usleep(DISCONNECT_IDLE_US);
			continue;
		}

		ret = wait_fd_poll(ctx->ep[EP_OUT_IDX], POLLIN | POLLERR | POLLHUP, &revents,
				 "ep2-out");
		if (ret < 0) {
			if (ctx->stop_requested)
				break;
			goto out;
		}
		if (!(revents & POLLIN)) {
			if (revents & (POLLERR | POLLHUP)) {
				note_disconnect(ctx, "ep2-out", revents);
				usleep(DISCONNECT_IDLE_US);
				continue;
			}
			continue;
		}

		do {
			int read_len = ctx->split_read_len ? chunk_len : LOOPBACK_BUF_SIZE;

			if (read_len > (LOOPBACK_BUF_SIZE - total))
				read_len = LOOPBACK_BUF_SIZE - total;

			n = read(ctx->ep[EP_OUT_IDX], ctx->buf + total, read_len);
			if (n < 0) {
				ret = -errno;
				printf("gadget3: ep2-out: read ret=%d errno=%d\n", n, errno);
				if (is_disconnect_errno(errno)) {
					ctx->connected = 0;
					printf("gadget3: ep2-out: treat errno=%d as disconnect\n", errno);
					break;
				}
				goto out;
			}

			if (n == 0) {
				frame_done = 1;
				break;
			}

			total += n;

			if (!ctx->split_read_len)
				break;

			if (n < read_len) {
				frame_done = 1;
				break;
			}

			if (total >= LOOPBACK_BUF_SIZE) {
				frame_done = 1;
				break;
			}
		} while (!ctx->stop_requested);

		if (ret < 0 && is_disconnect_errno(-ret)) {
			usleep(DISCONNECT_IDLE_US);
			continue;
		}

		if (total <= 0)
			continue;

		while (!ctx->stop_requested && written < total) {
			int rc;

			ret = wait_fd_poll(ctx->ep[EP_IN_IDX], POLLOUT | POLLERR | POLLHUP, &revents,
					 "ep1-in");
			if (ret < 0) {
				if (ctx->stop_requested)
					break;
				goto out;
			}
			if (!(revents & POLLOUT)) {
				if (revents & (POLLERR | POLLHUP)) {
					note_disconnect(ctx, "ep1-in", revents);
					break;
				}
				continue;
			}

			rc = write(ctx->ep[EP_IN_IDX], ctx->buf + written, total - written);
			if (rc < 0) {
				ret = -errno;
				printf("gadget3: ep1-in: write ret=%d errno=%d\n", ret, errno);
				if (is_disconnect_errno(errno)) {
					ctx->connected = 0;
					printf("gadget3: ep1-in: treat errno=%d as disconnect\n", errno);
					usleep(DISCONNECT_IDLE_US);
					break;
				}
				goto out;
			}
			if (rc == 0) {
				continue;
			}

			written += rc;
		}

		if (ctx->stop_requested)
			break;

	}

out:
	printf("gadget3: io thread exit ret=%d stop=%d connected=%d\n",
	       ret, ctx->stop_requested, ctx->connected);
	return NULL;
}

static int start_demo(struct loopback_ctx *ctx, const char *ffs_path)
{
	int ret;
	pthread_attr_t attr;

	memset(ctx->ep, -1, sizeof(ctx->ep));
	ctx->stop_requested = 0;
	ctx->running = 1;
	ctx->functionfs_inited = 0;
	ctx->connected = 0;
	ctx->ep0_tid_valid = 0;
	ctx->io_tid_valid = 0;
	if (ctx->split_read_len > LOOPBACK_BUF_SIZE)
		ctx->split_read_len = LOOPBACK_BUF_SIZE;

	strncpy(ctx->ffs_path, ffs_path, sizeof(ctx->ffs_path) - 1);
	ctx->ffs_path[sizeof(ctx->ffs_path) - 1] = '\0';

	ctx->buf = malloc(LOOPBACK_BUF_SIZE);
	if (!ctx->buf) {
		ctx->running = 0;
		return -ENOMEM;
	}

	hcusb_gadget_functionfs_init(get_udc_name(USB_PORT_0));
	ctx->functionfs_inited = 1;
	hcusb_set_mode(USB_PORT_0, MUSB_PERIPHERAL);

	ret = open_endpoints(ctx);
	if (ret < 0)
		goto err;

	pthread_attr_init(&attr);
	pthread_attr_setstacksize(&attr, 8192);

	ret = pthread_create(&ctx->ep0_tid, &attr, ep0_thread, ctx);
	if (ret)
		goto err_attr;
	ctx->ep0_tid_valid = 1;

	ret = pthread_create(&ctx->io_tid, &attr, loopback_io_thread, ctx);
	if (ret)
		goto err_attr;
	ctx->io_tid_valid = 1;

	pthread_attr_destroy(&attr);
	printf("gadget3: started on %s, 2-thread mode (ep0 + loopback io), split-read=%s chunk=%lu, use 'usb_ffs_demo gadget3 -s' to stop\n",
	       ctx->ffs_path,
	       ctx->split_read_len ? "on" : "off",
	       (unsigned long)(ctx->split_read_len ? ctx->split_read_len : LOOPBACK_BUF_SIZE));
	return 0;

err_attr:
	pthread_attr_destroy(&attr);
err:
	stop_worker_threads(ctx, "start-err");
	close_endpoints(ctx);
	hcusb_set_mode(USB_PORT_0, MUSB_HOST);
	if (ctx->buf) {
		free(ctx->buf);
		ctx->buf = NULL;
	}
	ctx->connected = 0;
	ctx->running = 0;
	ctx->stop_requested = 0;
	return ret < 0 ? ret : -ret;
}

static int stop_demo(struct loopback_ctx *ctx)
{
	if (!ctx->running) {
		printf("gadget3: not running, skip stop\n");
		return 0;
	}

	stop_worker_threads(ctx, "stop");
	close_endpoints(ctx);
	printf("gadget3: stop requested, endpoints closed\n");

	hcusb_set_mode(USB_PORT_0, MUSB_HOST);

	if (ctx->buf) {
		free(ctx->buf);
		ctx->buf = NULL;
	}
	ctx->connected = 0;
	ctx->running = 0;
	ctx->stop_requested = 0;

	printf("gadget3: stopped\n");
	return 0;
}

int usb_ffs_gadget_loopback_3thread_demo(int argc, char **argv)
{
	const char *ffs_path = "/dev/ffs";
	int stop_only = 0;
	int argi;
	size_t split_read_len = 0;

	if (argc > 5) {
		printf("usage: gadget3 [ffs_path] [-s] [-r [chunk]]\n");
		return -EINVAL;
	}

	for (argi = 1; argi < argc; argi++) {
		if (!argv[argi])
			continue;

		if (!strcmp(argv[argi], "-s")) {
			stop_only = 1;
			continue;
		}

		if (!strcmp(argv[argi], "-r")) {
			split_read_len = DEFAULT_SPLIT_READ_CHUNK;
			if (argi + 1 < argc && argv[argi + 1] && argv[argi + 1][0] != '-') {
				char *end = NULL;
				unsigned long parsed = strtoul(argv[argi + 1], &end, 0);

				if (!end || *end != '\0' || parsed == 0 || parsed > LOOPBACK_BUF_SIZE) {
					printf("gadget3: invalid split-read chunk '%s'\n", argv[argi + 1]);
					return -EINVAL;
				}
				split_read_len = (size_t)parsed;
				argi++;
			}
			continue;
		}

		if (argv[argi][0] == '-') {
			printf("usage: gadget3 [ffs_path] [-s] [-r [chunk]]\n");
			return -EINVAL;
		}

		ffs_path = argv[argi];
	}

	if (stop_only)
		return stop_demo(&g_ctx);

	if (g_ctx.running) {
		printf("gadget3: already running\n");
		return -EBUSY;
	}

	g_ctx.split_read_len = split_read_len;
	return start_demo(&g_ctx, ffs_path);
}

CONSOLE_CMD(gadget3, "usb_ffs_demo", usb_ffs_gadget_loopback_3thread_demo, CONSOLE_CMD_MODE_SELF, "gadget3 [ffs_path] [-s] [-r [chunk]]")
