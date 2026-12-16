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

#include <libusb.h>

#ifdef __HCRTOS__
#include <kernel/lib/console.h>
#include <kernel/drivers/hcusb.h>
#endif

#define MAX_LINE_LENGTH (1024 * 512)

#define report_error(...) do {			\
		fprintf(stderr, __VA_ARGS__);	\
		fputc('\n', stderr);		\
	} while (0)

/* Data structure for our message */
struct message {
	char line_buf[MAX_LINE_LENGTH];
	uint32_t length;
}__attribute__ ((packed));

/* One global buffer for sending and receiving */
struct message *M;
struct message *ACK;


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

/* sends both transfers of particular OUT message in blocking mode */
static int send_message(libusb_device_handle *dh, struct message *message, unsigned char ep)
{
	int transferred;
	int ret = 0;

	ret = libusb_interrupt_transfer(dh, ep, (unsigned char *)&message->length,
				   sizeof(message->length), &transferred, 0);
	if (ret < 0) {
		report_error("Unable to send message (stage 1)");
		goto out;
	}

	ret = libusb_interrupt_transfer(dh, ep, (unsigned char *)message->line_buf,
				   message->length, &transferred, 0);
	if (ret < 0) {
		report_error("Unable to send message (stage 2)");
		goto out;
	}

out:
	return ret;
}

/* receives both transfers of particular IN message in blocking mode */
static int recv_message(libusb_device_handle *dh, struct message *message, unsigned char ep)
{
	int len;
	int transferred;
	int ret = 0;

	ret = libusb_interrupt_transfer(dh, ep, (unsigned char *)(&message->length),
				   sizeof(message->length), &transferred, 0);
	if (ret < 0) {
		report_error("Unable to receive message len");
		goto out;
	}

	len = message->length;
	// printf("\t recv_message length %d/ / %d\n", len, message->ack_length);

	if (len) {
		ret = libusb_interrupt_transfer(dh, ep, (unsigned char *)message->line_buf,
					   len, &transferred, 0);
		if (ret < 0) {
			report_error("Unable to receive message");
			goto out;
		}
		else if(transferred != len) {
			report_error("Warning: Recevice %d bytes, but should receivce %d bytes\n", len, transferred);
		}

		ret = transferred;
	} else {
		message->line_buf[0] = '\0';
		ret = 0;
	}

out:
	return ret;
}

/*
 * main chat function
 * ep_in - bEndpointAddreess of IN ep
 * ep_out - bEndpointAddreess of OUT ep
 * This function is called with suitable interface claimed.
 */
static void do_chat(libusb_device_handle *dh, unsigned char ep_in, unsigned char ep_out)
{
	int ret;
	int len;
	char *buf;
	int message_len;
	int loops = 0;

	do {
		printf("\n\tloops: %d\n", loops);

		message_len = rand_length(32, MAX_LINE_LENGTH);
		M->length = message_len;
		fill_message(M->line_buf, MAX_LINE_LENGTH);
		printf("host> send message, length %ld\n", M->length);

		ret = send_message(dh, M, ep_out);
		if (ret < 0) {
			report_error("Unable to send message");
			return;
		}

		memset(ACK->line_buf, 0, MAX_LINE_LENGTH);
		ret = recv_message(dh, ACK, ep_in);
		if (ret < 0) {
			report_error("Unable to receive message");
			return;
		}

		printf("host> receive message, length %d\n", ret);

		if((uint32_t)ret != message_len) {
			report_error("The length of message send is %d, but receive %d !!\n", message_len, ret);
			break;
		}

		if(check_message(M->line_buf, ACK->line_buf, message_len)) {
			report_error("Date compare fail (length: %d)\n", message_len);
			break;
		} else
			printf("Data compare successfully (length: %d)\n", message_len);

	} while (loops++ < 2000);
}

static void cleanup_chat(libusb_device_handle *dh, unsigned char interface)
{
	libusb_release_interface(dh, interface);
}


#ifdef __HCRTOS__
int host_int_synch_chat(int argc, char **argv)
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

	M = malloc(sizeof(struct message));
	if(M == NULL)
		return -1;
	ACK = malloc(sizeof(struct message));
	if(ACK == NULL)
		return -1;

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

	do_chat(suitable_device, ep_in, ep_out);

	cleanup_chat(suitable_device, interface);

close_device:
	libusb_close(suitable_device);
cleanup:
	libusb_exit(ctx);
out:
	free(M);
	free(ACK);
	return ret;
}

#ifdef __HCRTOS__
// CONSOLE_CMD(usb_chat, NULL, NULL, CONSOLE_CMD_MODE_SELF, "simple_usb_chat")
CONSOLE_CMD(host, "usb_int_chat", host_int_synch_chat, CONSOLE_CMD_MODE_SELF, "host mode. eg. host")
#endif
