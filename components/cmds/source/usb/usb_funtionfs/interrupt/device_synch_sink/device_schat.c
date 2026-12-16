/*
 * The MIT License (MIT)
 *
 * Copyright (c) 2015 - 2016 Samsung Electronics
 *	   Krzysztof Opasiak <k.opasiak@samsung.com>
 *
 * Permission is hereby granted, free of charge, to any person
 * obtaining a copy of this software and associated documentation
 * files (the "Software"), to deal in the Software without
 * restriction, including without limitation the rights to use, copy,
 * modify, merge, publish, distribute, sublicense, and/or sell copies
 * of the Software, and to permit persons to whom the Software
 * is furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be
 * included in all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,
 * EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES
 * OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND
 * NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS
 * BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER
 * IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT
 * OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS
 * IN THE SOFTWARE.
 */

#include <stdio.h>
#include <string.h>
#include <errno.h>
#include <malloc.h>
#include <stdlib.h>
#include <unistd.h>
#include <poll.h>
#include <stdint.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <fcntl.h>
// #include <sys/eventfd.h>

#ifdef __HCRTOS__
#include <endian.h>
#include <kernel/lib/console.h>
#include <kernel/drivers/hcusb.h>
#endif

#include <linux/usb/functionfs.h>

#define EP_IN_IDX 1
#define EP_OUT_IDX 2

#define MAX(a, b) ((a) > (b) ? (a) : (b))

/******************** Descriptors and Strings *******************************/

static const struct {
	struct usb_functionfs_descs_head_v2 header;
	__le32 fs_count;
	__le32 hs_count;
	struct {
		struct usb_interface_descriptor intf;
		struct usb_endpoint_descriptor_no_audio bulk_in;
		struct usb_endpoint_descriptor_no_audio bulk_out;
	} __attribute__ ((__packed__)) fs_descs, hs_descs;
} __attribute__ ((__packed__)) descriptors = {
	.header = {
		.magic = htole32(FUNCTIONFS_DESCRIPTORS_MAGIC_V2),
		.flags = htole32(FUNCTIONFS_HAS_FS_DESC |
				     FUNCTIONFS_HAS_HS_DESC),
		.length = htole32(sizeof(descriptors)),
	},
	.fs_count = htole32(3),
	.fs_descs = {
		.intf = {
			.bLength = sizeof(descriptors.fs_descs.intf),
			.bDescriptorType = USB_DT_INTERFACE,
			.bNumEndpoints = 2,
			.bInterfaceClass = USB_CLASS_VENDOR_SPEC,
			.iInterface = 1,
		},
		.bulk_in = {
			.bLength = sizeof(descriptors.fs_descs.bulk_in),
			.bDescriptorType = USB_DT_ENDPOINT,
			.bEndpointAddress = 1 | USB_DIR_IN,
			.bmAttributes = USB_ENDPOINT_XFER_INT,
			.bInterval = 1,
		},
		.bulk_out = {
			.bLength = sizeof(descriptors.fs_descs.bulk_out),
			.bDescriptorType = USB_DT_ENDPOINT,
			.bEndpointAddress = 2 | USB_DIR_OUT,
			.bmAttributes = USB_ENDPOINT_XFER_INT,
			.bInterval = 1,
		},
	},
	.hs_count = htole32(3),
	.hs_descs = {
		.intf = {
			.bLength = sizeof(descriptors.hs_descs.intf),
			.bDescriptorType = USB_DT_INTERFACE,
			.bNumEndpoints = 2,
			.bInterfaceClass = USB_CLASS_VENDOR_SPEC,
			.iInterface = 1,
		},
		.bulk_in = {
			.bLength = sizeof(descriptors.hs_descs.bulk_in),
			.bDescriptorType = USB_DT_ENDPOINT,
			.bEndpointAddress = 1 | USB_DIR_IN,
			.bmAttributes = USB_ENDPOINT_XFER_INT,
			.wMaxPacketSize = htole16(512),
			.bInterval = 1,
		},
		.bulk_out = {
			.bLength = sizeof(descriptors.hs_descs.bulk_out),
			.bDescriptorType = USB_DT_ENDPOINT,
			.bEndpointAddress = 2 | USB_DIR_OUT,
			.bmAttributes = USB_ENDPOINT_XFER_INT,
			.wMaxPacketSize = htole16(512),
			.bInterval = 1,
		},
	},
};

#define STR_INTERFACE "loop input to output"

static const struct {
	struct usb_functionfs_strings_head header;
	struct {
		__le16 code;
		const char str1[sizeof(STR_INTERFACE)];
	} __attribute__ ((__packed__)) lang0;
} __attribute__ ((__packed__)) strings = {
	.header = {
		.magic = htole32(FUNCTIONFS_STRINGS_MAGIC),
		.length = htole32(sizeof(strings)),
		.str_count = htole32(1),
		.lang_count = htole32(1),
	},
	.lang0 = {
		htole16(0x0409), /* en-us */
		STR_INTERFACE,
	},
};

#define MAX_LINE_LENGTH (1024 * 512)

#define report_error(...) do {			\
		fprintf(stderr, __VA_ARGS__);	\
		putchar('\n');			\
	} while (0)

/* Data structure for our message */
struct message {
	char line_buf[MAX_LINE_LENGTH];
	uint32_t length;
}__attribute__ ((packed));

/* One global buffer for sending and receiving */
static struct message *M;

/* Prepare fresh ffs instance to communicate using our chat protocol */
static int prepare_ffs(char *ffs_path, int *ep)
{
	char *ep_path;
	int i;
	int ret = 0;

	ep_path = malloc(strlen(ffs_path) + 4 /* "/ep#" */ + 1 /* '\0' */);
	if (!ep_path) {
		report_error("malloc");
		return -EINVAL;
	}

#ifdef __HCRTOS__
    /* set usb#0 as usb device mode */
	hcusb_gadget_functionfs_init(get_udc_name(USB_PORT_0));
	hcusb_set_mode(USB_PORT_0, MUSB_PERIPHERAL);
#endif

	/* open endpoint 0 */
	sprintf(ep_path, "%s/ep0", ffs_path);
	ep[0] = open(ep_path, O_RDWR);
	if (ep[0] < 0) {
		report_error("unable to open ep0");
		ret = -errno;
		goto out;
	}

	/* Provide descriptors and strings */
	if (write(ep[0], &descriptors, sizeof(descriptors)) < 0) {
		report_error("unable do write descriptors");
		ret = -errno;
		goto out;
	}
	if (write(ep[0], &strings, sizeof(strings)) < 0) {
		report_error("unable to write strings");
		ret = -errno;
		goto out;
	}

	/* Open other ep files */
	for (i = 1; i < 3; ++i) {
		sprintf(ep_path, "%s/ep%d", ffs_path, i);
		ep[i] = open(ep_path, O_RDWR);
		if (ep[i] < 0) {
			report_error("unable to open ep%d: %s\n", i,
			       strerror(errno));
			ret = -errno;
			goto out;
		}
	}

out:
	free(ep_path);
	return ret;
}

/* Close all ep files */
static void cleanup_ffs(int *ep)
{
	int i;

	for (i = 0; i < 3; ++i)
		close(ep[i]);
}

/* Send chat message from device to host*/
static int send_message(int ep, struct message *message)
{
	int len;
	int ret;

	// printf("\tsend (1) %d\n", message->length);

	ret = write(ep, &(message->length), sizeof(message->length));
	if (ret < 0) {
		report_error("Unable to send length");
		goto out;
	}
	// printf("\tsend (2) %d\n", ret);

	ret = write(ep, message->line_buf, message->length);
	if (ret < 0)
		report_error("Unable to send content");

	// printf("send %d / %d\n", message->length, ret);
out:
	return ret;
}

/* Receive message from host to device */
static int recv_message(int ep, struct message *message)
{
	int ret;

	ret = read(ep, &(message->length), sizeof(message->length));
	if (ret < sizeof(message->length)) {
		report_error("Unable to receive length");
		goto out;
	}

	message->length = le32toh(message->length);
	ret = read(ep, message->line_buf, message->length);
	if (ret < message->length)
		report_error("Unable to receive length");
	// printf("receive %d / %d\n", len, ret);
out:
	return ret;
}

/* Handle events generated by kernel and provided via ep0 */
static int handle_ep0(int ep0, int *connected)
{
	struct usb_functionfs_event event;
	int ret;

	ret = read(ep0, &event, sizeof(event));
	if (!ret) {
		report_error("unable to read event from ep0");
		return -EIO;
	}

	switch (event.type) {
	case FUNCTIONFS_SETUP:
		/* stall for all setuo requests */
		if (event.u.setup.bRequestType & USB_DIR_IN)
			(void) write(ep0, NULL, 0);
		else
			(void) read(ep0, NULL, 0);
		break;

	case FUNCTIONFS_ENABLE:
		*connected = 1;
		break;

	case FUNCTIONFS_DISABLE:
		*connected = 0;
		break;

	default:
		break;
	}

	return 0;
}

/* main chat function */
static void do_chat(int *ep)
{
	int connected = 0;
	int len;
	int ret;

	while (1) {
		printf("Waiting for connection...\n");

		while (!connected) {
			ret = handle_ep0(ep[0], &connected);
			if (ret < 0)
				return;
		}
		printf("Chat started.\n");
		while (connected) {
			ret = recv_message(ep[EP_OUT_IDX], M);
			if (ret < 0) {
				if (ret == -ECONNRESET) {
					printf("Connection lost.\n");
					break;
				}
				return;
			}

			ret = send_message(ep[EP_IN_IDX], M);
			if (ret < 0) {
				if (ret == -ECONNRESET) {
					printf("Connection lost.\n");
					break;
				}
				return;
			}

			// printf("loop echo %d bytes\n", M->length);
		}
	}
}

#ifdef __HCRTOS__
int device_int_chat(int argc, char **argv)
#else
int main(int argc, char **argv)
#endif
{
	int ep[3] = {-1, -1, -1};
	int ret;

	/* Check if we received ffs mount point */
	if (argc != 2) {
		printf("ffs directory not specified!\n");
		printf("example:\n\t%s /dev/ffs\n", argv[0]);
		return 1;
	}

	M = malloc(sizeof(struct message));
	if(M == NULL)
		return -1;

	ret = prepare_ffs(argv[1], ep);
	if (ret < 0) {
		report_error("Unable to prepare ffs: %d", ret);
		goto out;
	}

	/*
	 * Now we have all required endpoints
	 * so we can start our communication
	 */
	do_chat(ep);

	cleanup_ffs(ep);
out:
	free(M);
	return ret;
}

int device_int_ncm(int argc, char **argv)
{
	int ep[3] = {-1, -1, -1};
	int ret;

	/* Check if we received ffs mount point */
	if (argc != 2) {
		printf("ffs directory not specified!\n");
		printf("example:\n\t%s /dev/ffs\n", argv[0]);
		return 1;
	}

	// M = malloc(sizeof(struct message));
	// if(M == NULL)
	// 	return -1;

	ret = prepare_ffs(argv[1], ep);
	if (ret < 0) {
		report_error("Unable to prepare ffs: %d", ret);
		goto out;
	}

	// /*
	//  * Now we have all required endpoints
	//  * so we can start our communication
	//  */
	// do_chat(ep);

	// cleanup_ffs(ep);
out:
	// free(M);
	return ret;
}

#ifdef __HCRTOS__
CONSOLE_CMD(usb_int_chat, NULL, NULL, CONSOLE_CMD_MODE_SELF, "simple_usb_chat")
CONSOLE_CMD(device, "usb_int_chat", device_int_chat, CONSOLE_CMD_MODE_SELF, "device mode. eg. device /dev/ffs")
CONSOLE_CMD(ncm, "usb_int_chat", device_int_ncm, CONSOLE_CMD_MODE_SELF, "NCM class in device mode. eg. device /dev/ffs")
#endif
