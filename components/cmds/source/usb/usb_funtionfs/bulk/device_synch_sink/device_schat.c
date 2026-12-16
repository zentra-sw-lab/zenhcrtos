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
#include <sys/eventfd.h>
#include <sys/time.h>
#include <math.h>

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
			.bmAttributes = USB_ENDPOINT_XFER_BULK,
		},
		.bulk_out = {
			.bLength = sizeof(descriptors.fs_descs.bulk_out),
			.bDescriptorType = USB_DT_ENDPOINT,
			.bEndpointAddress = 2 | USB_DIR_OUT,
			.bmAttributes = USB_ENDPOINT_XFER_BULK,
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
			.bmAttributes = USB_ENDPOINT_XFER_BULK,
			.wMaxPacketSize = htole16(512),
		},
		.bulk_out = {
			.bLength = sizeof(descriptors.hs_descs.bulk_out),
			.bDescriptorType = USB_DT_ENDPOINT,
			.bEndpointAddress = 2 | USB_DIR_OUT,
			.bmAttributes = USB_ENDPOINT_XFER_BULK,
			.wMaxPacketSize = htole16(512),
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

#define MAX_LINE_LENGTH (1024 * 1024 * 6)  /* 6MB */

#define report_error(...) do {			\
		fprintf(stderr, __VA_ARGS__);	\
		putchar('\n');			\
	} while (0)

/* Data structure for our message */
struct message {
	char *line_buf;  /* dynamically allocated */
	uint32_t length;
};

/* One global buffer for sending and receiving */
static struct message *M;

/* Statistics for speed measurement */
struct speed_stats {
	double *read_speeds;   /* MB/s for read operations */
	double *write_speeds;  /* MB/s for write operations */
	int count;
	int max_count;
};

static struct speed_stats stats;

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

/* Get current time in microseconds */
static uint64_t get_time_us(void)
{
	struct timeval tv;
	gettimeofday(&tv, NULL);
	return (uint64_t)tv.tv_sec * 1000000 + tv.tv_usec;
}

/* Send chat message from device to host*/
/* Returns time taken in microseconds (excluding 4-byte length transfer) */
static int send_message(int ep, struct message *message, uint64_t *time_us)
{
	int len;
	int ret;
	uint64_t start, end;
	struct pollfd pfd;

	/* Send 4-byte length (not counted in speed) */
	ret = write(ep, &(message->length), sizeof(message->length));
	if (ret < 0) {
		report_error("Unable to send length");
		goto out;
	}

	/* Poll to wait for endpoint to be ready for writing */
	pfd.fd = ep;
	pfd.events = POLLOUT;
	pfd.revents = 0;
	
	/* Wait for endpoint to be ready (with timeout) */
	ret = poll(&pfd, 1, 5000); /* 5 second timeout */
	if (ret <= 0) {
		if (ret == 0) {
			report_error("Poll timeout waiting for write ready");
		} else {
			report_error("Poll error: %s", strerror(errno));
		}
		goto out;
	}
	
	if (!(pfd.revents & POLLOUT)) {
		report_error("Poll returned but endpoint not ready for write");
		goto out;
	}
	
	/* Now start timing - endpoint is ready to accept data */
	start = get_time_us();
	ret = write(ep, message->line_buf, message->length);
	end = get_time_us();
	
	if (time_us)
		*time_us = end - start;

	if (ret < 0)
		report_error("Unable to send content");

out:
	return ret;
}

/* Receive message from host to device */
/* Returns time taken in microseconds (excluding 4-byte length transfer) */
static int recv_message(int ep, struct message *message, uint64_t *time_us)
{
	int ret;
	uint64_t start, end;
	struct pollfd pfd;

	/* Receive 4-byte length (not counted in speed) */
	ret = read(ep, &(message->length), sizeof(message->length));
	if (ret < sizeof(message->length)) {
		report_error("Unable to receive length");
		goto out;
	}

	message->length = le32toh(message->length);
	
	/* Poll to wait for data to be ready before starting timing */
	pfd.fd = ep;
	pfd.events = POLLIN;
	pfd.revents = 0;
	
	/* Wait for data to be available (with timeout to avoid infinite wait) */
	ret = poll(&pfd, 1, 5000); /* 5 second timeout */
	if (ret <= 0) {
		if (ret == 0) {
			report_error("Poll timeout waiting for data");
		} else {
			report_error("Poll error: %s", strerror(errno));
		}
		goto out;
	}
	
	if (!(pfd.revents & POLLIN)) {
		report_error("Poll returned but no data available");
		goto out;
	}
	
	/* Now start timing - data is ready to be read */
	start = get_time_us();
	ret = read(ep, message->line_buf, message->length);
	end = get_time_us();
	
	if (time_us)
		*time_us = end - start;

	if (ret < message->length)
		report_error("Unable to receive length");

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

/* Calculate statistics: average (excluding max/min), variance, max, min */
static void calculate_stats(double *speeds, int count, double *avg, double *variance, double *max_val, double *min_val)
{
	int i;
	double sum = 0.0;
	double max_spd = speeds[0];
	double min_spd = speeds[0];
	int valid_count = count;
	int max_idx = 0, min_idx = 0;  /* Declare at function scope */

	if (count <= 0) {
		*avg = 0;
		*variance = 0;
		*max_val = 0;
		*min_val = 0;
		return;
	}

	if (count <= 2) {
		/* If <= 2 samples, don't exclude max/min */
		valid_count = count;
		for (i = 0; i < count; i++) {
			sum += speeds[i];
			if (speeds[i] > max_spd) max_spd = speeds[i];
			if (speeds[i] < min_spd) min_spd = speeds[i];
		}
	} else {
		/* Exclude max and min */
		for (i = 1; i < count; i++) {
			if (speeds[i] > max_spd) {
				max_spd = speeds[i];
				max_idx = i;
			}
			if (speeds[i] < min_spd) {
				min_spd = speeds[i];
				min_idx = i;
			}
		}
		
		for (i = 0; i < count; i++) {
			if (i != max_idx && i != min_idx) {
				sum += speeds[i];
			}
		}
		valid_count = count - 2;
	}

	*avg = valid_count > 0 ? sum / valid_count : 0;
	*max_val = max_spd;
	*min_val = min_spd;

	/* Calculate variance */
	sum = 0.0;
	if (count <= 2) {
		for (i = 0; i < count; i++) {
			double diff = speeds[i] - *avg;
			sum += diff * diff;
		}
		valid_count = count;
	} else {
		for (i = 0; i < count; i++) {
			if (i != max_idx && i != min_idx) {
				double diff = speeds[i] - *avg;
				sum += diff * diff;
			}
		}
		valid_count = count - 2;
	}
	*variance = valid_count > 0 ? sum / valid_count : 0;
}

/* Print statistics */
static void print_stats(const char *name, double *speeds, int count)
{
	double avg, variance, max_val, min_val;
	
	if (count <= 0) {
		printf("%s: No data collected\n", name);
		return;
	}

	calculate_stats(speeds, count, &avg, &variance, &max_val, &min_val);
	
	printf("\n=== %s Statistics ===\n", name);
	printf("  Count: %d\n", count);
	printf("  Max: %.2f MB/s\n", max_val);
	printf("  Min: %.2f MB/s\n", min_val);
	printf("  Average (excluding max/min): %.2f MB/s\n", avg);
	printf("  Variance: %.2f\n", variance);
	printf("  Std Dev: %.2f MB/s\n", sqrt(variance));
}

/* Reset statistics */
static void reset_stats(int max_count)
{
	if (stats.read_speeds) {
		free(stats.read_speeds);
		stats.read_speeds = NULL;
	}
	if (stats.write_speeds) {
		free(stats.write_speeds);
		stats.write_speeds = NULL;
	}
	
	stats.read_speeds = malloc(sizeof(double) * max_count);
	stats.write_speeds = malloc(sizeof(double) * max_count);
	if (!stats.read_speeds || !stats.write_speeds) {
		if (stats.read_speeds) free(stats.read_speeds);
		if (stats.write_speeds) free(stats.write_speeds);
		stats.read_speeds = NULL;
		stats.write_speeds = NULL;
		return;
	}
	
	stats.count = 0;
	stats.max_count = max_count;
}

/* main chat function */
static void do_chat(int *ep)
{
		int connected = 0;
		int len;
		int ret;
		uint64_t read_time = 0, write_time = 0;
		double read_speed_mbps, write_speed_mbps;
		int idx = 0;
	const int MAX_STATS = 10000;  /* Limit stats to prevent memory issues */
	int stats_initialized = 0;

	while (1) {
		printf("Waiting for connection...\n");

		while (!connected) {
			ret = handle_ep0(ep[0], &connected);
			if (ret < 0)
				return;
			if (connected) {
				/* Initialize stats on first connection */
				if (!stats_initialized) {
					reset_stats(MAX_STATS);
					stats_initialized = 1;
				}
				idx = 0;
			}
		}
		printf("Chat started.\n");
		while (connected) {
			ret = recv_message(ep[EP_OUT_IDX], M, &read_time);
			if (ret < 0) {
				if (ret == -ECONNRESET) {
					printf("Connection lost.\n");
					/* Print stats before breaking */
					if (stats_initialized && stats.count > 0) {
						printf("\n\n========== Connection Statistics ==========\n");
						print_stats("Read Speed (Device)", stats.read_speeds, stats.count);
						print_stats("Write Speed (Device)", stats.write_speeds, stats.count);
						printf("==========================================\n\n");
					}
					break;
				}
				return;
			}

			/* Calculate read speed */
			if (read_time > 0 && ret > 0 && stats_initialized && idx < MAX_STATS && stats.read_speeds) {
				read_speed_mbps = (double)ret / (1024.0 * 1024.0) / (read_time / 1000000.0);
				stats.read_speeds[idx] = read_speed_mbps;
				printf("  Read (recv) speed: %.2f MB/s (length: %lu)\n", read_speed_mbps, (unsigned long)M->length);
			}

			ret = send_message(ep[EP_IN_IDX], M, &write_time);
			if (ret < 0) {
				if (ret == -ECONNRESET) {
					printf("Connection lost.\n");
					/* Print stats before breaking */
					if (stats_initialized && stats.count > 0) {
						printf("\n\n========== Connection Statistics ==========\n");
						print_stats("Read Speed (Device)", stats.read_speeds, stats.count);
						print_stats("Write Speed (Device)", stats.write_speeds, stats.count);
						printf("==========================================\n\n");
					}
					break;
				}
				return;
			}

			/* Calculate write speed */
			if (write_time > 0 && ret > 0 && stats_initialized && idx < MAX_STATS && stats.write_speeds) {
				write_speed_mbps = (double)ret / (1024.0 * 1024.0) / (write_time / 1000000.0);
				stats.write_speeds[idx] = write_speed_mbps;
				printf("  Write (send) speed: %.2f MB/s\n", write_speed_mbps);
				stats.count = ++idx;
			}

			// printf("loop echo %d bytes\n", M->length);
		}
	}
}

#ifdef __HCRTOS__
int device_schat(int argc, char **argv)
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

	/* Allocate message structure with dynamic buffer */
	M = malloc(sizeof(struct message));
	if(M == NULL)
		return -1;
	
	M->line_buf = malloc(MAX_LINE_LENGTH);
	if(M->line_buf == NULL) {
		free(M);
		return -1;
	}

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
	if (M) {
		if (M->line_buf) free(M->line_buf);
		free(M);
	}
	if (stats.read_speeds) free(stats.read_speeds);
	if (stats.write_speeds) free(stats.write_speeds);
	return ret;
}

#ifdef __HCRTOS__
CONSOLE_CMD(usb_chat, NULL, NULL, CONSOLE_CMD_MODE_SELF, "simple_usb_chat")
CONSOLE_CMD(device, "usb_chat", device_schat, CONSOLE_CMD_MODE_SELF, "device mode. eg. device /dev/ffs")
#endif
