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
#include <stdlib.h>
#include <stdint.h>
#include <sys/time.h>
#include <math.h>

#include <libusb.h>

#ifdef __HCRTOS__
#include <kernel/lib/console.h>
#include <kernel/drivers/hcusb.h>
#endif

#define MAX_LINE_LENGTH (1024 * 1024 * 6)  /* 6MB */
#define DEFAULT_TEST_COUNT 2000

#define report_error(...) do {			\
		fprintf(stderr, __VA_ARGS__);	\
		fputc('\n', stderr);		\
	} while (0)

/* Data structure for our message */
struct message {
	char *line_buf;  /* dynamically allocated */
	uint32_t length;
};

/* One global buffer for sending and receiving */
struct message *M;
struct message *ACK;

/* Statistics for speed measurement */
struct speed_stats {
	double *read_speeds;   /* MB/s for read operations */
	double *write_speeds;  /* MB/s for write operations */
	int count;
	int max_count;
};

static struct speed_stats stats;


/*************** A set functions implemented in other file ***************/


/* Finds a suitable device along all devices in system and opens it */
libusb_device_handle *find_suitable_device(libusb_device **devices);

/* Check if given interface match our needs */
int interface_match(libusb_device_handle *dh,
		    const struct libusb_interface_descriptor *desc);

/* Fill interface id and in and out endpoint addresses */
void fill_values(const struct libusb_interface_descriptor *desc,
		 unsigned char *interface,
		 unsigned char *ep_in,
		 unsigned char *ep_out);


/*************** This is where the real code starts ***************/

#include <stdlib.h>
#include <limits.h>
#include <ctype.h>

/* Parse size string like "5M", "500K", "1024" to bytes */
static uint32_t parse_size_string(const char *str)
{
	char *endptr;
	unsigned long long value;
	uint32_t result;
	
	if (!str || !*str) {
		return 0;
	}
	
	errno = 0;
	value = strtoull(str, &endptr, 0);
	if (errno != 0 || value == 0) {
		return 0;
	}
	
	/* Parse suffix */
	while (*endptr == ' ' || *endptr == '\t') {
		endptr++;
	}
	
	switch (tolower((unsigned char)*endptr)) {
		case 'g':
			value *= 1024;
			/* fall through */
		case 'm':
			value *= 1024;
			/* fall through */
		case 'k':
			value *= 1024;
			endptr++;
			break;
		case '\0':
			/* No suffix, assume bytes */
			break;
		default:
			/* Invalid suffix */
			return 0;
	}
	
	/* Check for trailing characters */
	if (*endptr != '\0') {
		return 0;
	}
	
	/* Check if value exceeds uint32_t max */
	if (value > UINT32_MAX) {
		return 0;
	}
	
	result = (uint32_t)value;
	return result;
}

static int rand_length(int min, int max) 
{
    if (min > max) {
        int temp = min;
        min = max;
        max = temp;
    }
    const unsigned int range = max - min + 1U;
    
    if (range == 0) return min;
    if (range == 1) return min;

    // 小范围使用改进的拒绝采样法
    if (range <= (unsigned int)RAND_MAX + 1U) {
        const unsigned int bias_limit = RAND_MAX - (RAND_MAX % range);
        unsigned int random_value;
        do {
            random_value = (unsigned int)rand();
        } while (random_value >= bias_limit);
        
        return min + (int)(random_value % range);
    }
    else {
        const double scale = (double)range / (RAND_MAX + 1.0);
        return min + (int)(rand() * scale + rand() / (RAND_MAX + 1.0));
    }
}

static void fill_message(char *buf, uint32_t buf_len) 
{
    if (buf == NULL || buf_len == 0)
        return;
    for (uint32_t i = 0; i < buf_len; ++i)
        buf[i] = (unsigned char)(rand() % 256); // Fill message with random data
}

static int check_message(char *source, char *sink, uint32_t len)
{
	uint32_t i;
	int ret = 0;
	int errcnt = 0;
	for(i = 0; i < len; i++) {
		if(source[i] != sink[i]) {
			// report_error("Error !! source[%d]=0x%2.2x, sink[%d]=0x%2.2x\n", i, source[i], i, sink[i]);
			ret = -1;
			errcnt++;
		}
	}
	if(errcnt)
		report_error("Error !! error cnt %d\n", errcnt);
	return ret;
}

/* Find suitable interface, claim it and fill interface id, and endpoints */
static int prepare_chat(libusb_device_handle *dh,
		 unsigned char *interface,
		 unsigned char *ep_in,
		 unsigned char *ep_out)
{
	struct libusb_config_descriptor *desc;
	const struct libusb_interface_descriptor *idesc;
	libusb_device *dev = libusb_get_device(dh);
	int i;
	int ret;

	ret = libusb_get_config_descriptor(dev, 0, &desc);
	if (ret < 0) {
		report_error("Unable to get config desc");
		goto out;
	}

	ret = -EINVAL;
	/*
	 * Let's iterate over all interfaces in first configuration
	 * and check if any of them fits our needs
	 */
	for (i = 0; i < desc->bNumInterfaces && ret; ++i) {
		idesc = desc->interface[i].altsetting;
		if (!interface_match(dh, idesc))
			continue;

		/* At this point we know that we have a match */

		fill_values(idesc, interface, ep_in, ep_out);

		/*
		 * TODO: claim interface before usage
		 *
		 * Hints:
		 * ep_in - bEndpointAddress of IN endpoint
		 * ep_out - bEndpointAddress of OUT endpoint
		 * interface - bInterfaceNumber of found interface
		 *
		 * int libusb_claim_interface()
		 */
		ret = libusb_claim_interface(dh, *interface);
		if (ret < 0) {
			report_error("Unable to claim interface");
			goto out;
		}

		break;
	}

out:
	return ret;
}

/* Get current time in microseconds */
static uint64_t get_time_us(void)
{
	struct timeval tv;
	gettimeofday(&tv, NULL);
	return (uint64_t)tv.tv_sec * 1000000 + tv.tv_usec;
}

/* sends both transfers of particular OUT message in blocking mode */
/* Returns time taken in microseconds (excluding 4-byte length transfer) */
static int send_message(libusb_device_handle *dh, struct message *message, unsigned char ep, uint64_t *time_us)
{
	int transferred;
	int ret = 0;
	uint64_t start, end;

	/* Send 4-byte length (not counted in speed) */
	ret = libusb_bulk_transfer(dh, ep, (unsigned char *)&message->length,
				   sizeof(message->length), &transferred, 0);
	if (ret < 0) {
		report_error("Unable to send message (stage 1)");
		goto out;
	}

	/* Send actual data (counted in speed) */
	start = get_time_us();
	ret = libusb_bulk_transfer(dh, ep, (unsigned char *)message->line_buf,
				   message->length, &transferred, 0);
	end = get_time_us();
	
	if (time_us)
		*time_us = end - start;

	if (ret < 0) {
		report_error("Unable to send message (stage 2)");
		goto out;
	}

out:
	return ret;
}

/* receives both transfers of particular IN message in blocking mode */
/* Returns time taken in microseconds (excluding 4-byte length transfer) */
static int recv_message(libusb_device_handle *dh, struct message *message, unsigned char ep, uint64_t *time_us)
{
	int len;
	int transferred;
	int ret = 0;
	uint64_t start, end;

	/* Receive 4-byte length (not counted in speed) */
	ret = libusb_bulk_transfer(dh, ep, (unsigned char *)(&message->length),
				   sizeof(message->length), &transferred, 0);
	if (ret < 0) {
		report_error("Unable to receive message len");
		goto out;
	}

	len = message->length;
	// printf("\t recv_message length %d/ / %d\n", len, message->ack_length);

	if (len) {
		/* Receive actual data (counted in speed) */
		start = get_time_us();
		ret = libusb_bulk_transfer(dh, ep, (unsigned char *)message->line_buf,
					   len, &transferred, 0);
		end = get_time_us();
		
		if (time_us)
			*time_us = end - start;

		if (ret < 0) {
			report_error("Unable to receive message");
			goto out;
		}
		else if(transferred != len) {
			report_error("Warning: Recevice %d bytes, but should receivce %d bytes\n", len, transferred);
		}

		ret = transferred;
	} else {
		if (message->line_buf)
			message->line_buf[0] = '\0';
		ret = 0;
		if (time_us)
			*time_us = 0;
	}

out:
	return ret;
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

/*
 * main chat function
 * ep_in - bEndpointAddreess of IN ep
 * ep_out - bEndpointAddreess of OUT ep
 * This function is called with suitable interface claimed.
 * fixed_length: if > 0, use fixed length; if 0, use random length
 */
static void do_chat(libusb_device_handle *dh, unsigned char ep_in, unsigned char ep_out, int test_count, uint32_t fixed_length)
{
	int ret;
	int len;
	char *buf;
	int message_len;
	int loops = 0;
	uint64_t write_time, read_time;
	double write_speed_mbps, read_speed_mbps;
	int idx = 0;

	/* Allocate speed arrays */
	stats.read_speeds = malloc(sizeof(double) * test_count);
	stats.write_speeds = malloc(sizeof(double) * test_count);
	if (!stats.read_speeds || !stats.write_speeds) {
		report_error("Failed to allocate speed arrays");
		return;
	}
	stats.count = 0;
	stats.max_count = test_count;

	do {
		printf("\n\tloops: %d\n", loops);

		/* Use fixed length if specified, otherwise use random length */
		if (fixed_length > 0) {
			message_len = fixed_length;
		} else {
			message_len = rand_length(32, MAX_LINE_LENGTH);
		}
		
		/* Validate message length */
		if (message_len > MAX_LINE_LENGTH) {
			report_error("Message length %d exceeds maximum %d", message_len, MAX_LINE_LENGTH);
			break;
		}
		if (message_len < 32) {
			report_error("Message length %d is too small (minimum 32)", message_len);
			break;
		}
		
		M->length = message_len;
		fill_message(M->line_buf, message_len);
		printf("host> send message, length %lu\n", (unsigned long)M->length);

		ret = send_message(dh, M, ep_out, &write_time);
		if (ret < 0) {
			report_error("Unable to send message");
			break;
		}

		/* Calculate write speed (MB/s) */
		if (write_time > 0) {
			write_speed_mbps = (double)message_len / (1024.0 * 1024.0) / (write_time / 1000000.0);
			stats.write_speeds[idx] = write_speed_mbps;
			printf("  Write speed: %.2f MB/s\n", write_speed_mbps);
		}

		memset(ACK->line_buf, 0, message_len);
		ret = recv_message(dh, ACK, ep_in, &read_time);
		if (ret < 0) {
			report_error("Unable to receive message");
			break;
		}

		printf("host> receive message, length %d\n", ret);

		/* Calculate read speed (MB/s) */
		if (read_time > 0 && ret > 0) {
			read_speed_mbps = (double)ret / (1024.0 * 1024.0) / (read_time / 1000000.0);
			stats.read_speeds[idx] = read_speed_mbps;
			printf("  Read speed: %.2f MB/s\n", read_speed_mbps);
		}

		if((uint32_t)ret != message_len) {
			report_error("The length of message send is %d, but receive %d !!\n", message_len, ret);
			break;
		}

		if(check_message(M->line_buf, ACK->line_buf, message_len)) {
			report_error("Date compare fail (length: %d)\n", message_len);
			break;
		} else
			printf("Data compare successfully (length: %d)\n", message_len);

		stats.count = ++idx;
		loops++;

	} while (loops < test_count);

	/* Print statistics */
	printf("\n\n========== Final Statistics ==========\n");
	print_stats("Write Speed", stats.write_speeds, stats.count);
	print_stats("Read Speed", stats.read_speeds, stats.count);
	printf("======================================\n\n");

	free(stats.read_speeds);
	free(stats.write_speeds);
}

static void cleanup_chat(libusb_device_handle *dh, unsigned char interface)
{
	libusb_release_interface(dh, interface);
}


#ifdef __HCRTOS__
int host_synch_chat(int argc, char **argv)
#else
int main(int argc, char **argv)
#endif
{
	libusb_device **devices;
	libusb_device_handle *suitable_device;
	libusb_context *ctx;
	ssize_t ndevices;
	unsigned char interface;
	unsigned char ep_in;
	unsigned char ep_out;
	int ret;
	int test_count = DEFAULT_TEST_COUNT;
	uint32_t fixed_length = 0;  /* 0 means use random length distribution */
	int i;

	/* Parse command line arguments */
	for (i = 1; i < argc; i++) {
		if (strcmp(argv[i], "-t") == 0 && i + 1 < argc) {
			test_count = atoi(argv[i + 1]);
			if (test_count <= 0) {
				report_error("Invalid test count: %s", argv[i + 1]);
				return -1;
			}
			i++;
		} else if (strcmp(argv[i], "-l") == 0 || strcmp(argv[i], "--length") == 0) {
			if (i + 1 >= argc) {
				report_error("Missing length value for -l option");
				return -1;
			}
			fixed_length = parse_size_string(argv[i + 1]);
			if (fixed_length == 0) {
				report_error("Invalid length format: %s (examples: 5M, 500K, 1024)", argv[i + 1]);
				return -1;
			}
			if (fixed_length > MAX_LINE_LENGTH) {
				report_error("Length %lu exceeds maximum %d", (unsigned long)fixed_length, MAX_LINE_LENGTH);
				return -1;
			}
			if (fixed_length < 32) {
				report_error("Length %lu is too small (minimum 32)", (unsigned long)fixed_length);
				return -1;
			}
			i++;
		} else if (strcmp(argv[i], "-h") == 0 || strcmp(argv[i], "--help") == 0) {
			printf("Usage: %s [-t N] [-l SIZE]\n", argv[0]);
			printf("  -t N         Number of test iterations (default: %d)\n", DEFAULT_TEST_COUNT);
			printf("  -l SIZE      Fixed test length (default: random 32-%d bytes)\n", MAX_LINE_LENGTH);
			printf("               SIZE can be specified as: 5M, 500K, 1024, etc.\n");
			printf("               Examples: -l 5M, -l 500K, -l 1024\n");
			printf("\n");
			printf("  Without -l:  Tests stability with random length distribution\n");
			printf("  With -l:     Tests speed with fixed length\n");
			return 0;
		} else {
			report_error("Unknown option: %s (use -h for help)", argv[i]);
			return -1;
		}
	}

	/* Allocate message structures with dynamic buffers */
	M = malloc(sizeof(struct message));
	if(M == NULL)
		return -1;
	M->line_buf = malloc(MAX_LINE_LENGTH);
	if(M->line_buf == NULL) {
		free(M);
		return -1;
	}

	ACK = malloc(sizeof(struct message));
	if(ACK == NULL) {
		free(M->line_buf);
		free(M);
		return -1;
	}
	ACK->line_buf = malloc(MAX_LINE_LENGTH);
	if(ACK->line_buf == NULL) {
		free(M->line_buf);
		free(M);
		free(ACK);
		return -1;
	}

	ret = libusb_init(&ctx);
	if (ret < 0) {
		report_error("Unable to initialize libusb");
		ret = -EINVAL;
		goto out;
	}

	ndevices = libusb_get_device_list(ctx, &devices);
	if (ndevices < 0) {
		report_error("Unable to initialize libusb");
		ret = -EINVAL;
		goto cleanup;
	}

	/* Check if any of them fits our needs */
	suitable_device = find_suitable_device(devices);
	libusb_free_device_list(devices, 1);
	if (!suitable_device) {
		report_error("Suitable device not found!");
		goto cleanup;
	}

	/*
	 * At this line we have our device so let's
	 * prepare it for our chat.
	 * In interface we have bInterfaceNumber
	 * and in ep_in, ep_out we have suitable
	 * bEndpointAddress of IN and OUT endpoint respectively
	 */
	ret = prepare_chat(suitable_device, &interface, &ep_in, &ep_out);
	if (ret < 0) {
		report_error("Unable to prepare a chat");
		goto close_device;
	}

	if (fixed_length > 0) {
		printf("Starting USB bulk transfer speed test (count=%d, fixed_length=%lu bytes)\n", 
		       test_count, (unsigned long)fixed_length);
	} else {
		printf("Starting USB bulk transfer stability test (count=%d, random_length=32-%d bytes)\n", 
		       test_count, MAX_LINE_LENGTH);
	}

	do_chat(suitable_device, ep_in, ep_out, test_count, fixed_length);

	cleanup_chat(suitable_device, interface);

close_device:
	libusb_close(suitable_device);
cleanup:
	libusb_exit(ctx);
out:
	if (M) {
		if (M->line_buf) free(M->line_buf);
		free(M);
	}
	if (ACK) {
		if (ACK->line_buf) free(ACK->line_buf);
		free(ACK);
	}
	return ret;
}

#ifdef __HCRTOS__
CONSOLE_CMD(usb_chat, NULL, NULL, CONSOLE_CMD_MODE_SELF, "simple_usb_chat")
CONSOLE_CMD(host, "usb_chat", host_synch_chat, CONSOLE_CMD_MODE_SELF, "host mode. eg. host")
#endif
