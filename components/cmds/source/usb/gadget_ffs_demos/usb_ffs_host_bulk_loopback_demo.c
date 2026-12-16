#include <errno.h>
#include <libusb.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include <kernel/lib/console.h>

#define DEMO_VID 0xABCD
#define DEMO_PID 0x1234
#define DEMO_INTERFACE_STRING "ffs bulk loopback"
#define CM_INTERFACE_STRING "HcRTOS Bulk Loopback"

#define BULK_TIMEOUT_MS 3000
#define PAYLOAD_MIN_LEN 1
#define PAYLOAD_MAX_LEN (32 * 1024)
#define BULK_HS_MAXPACKET_LEN 512
#define DEFAULT_LOOPS 200

static int parse_u32(const char *s, uint32_t *out)
{
	char *end = NULL;
	unsigned long v;

	if (!s || !out)
		return -EINVAL;

	errno = 0;
	v = strtoul(s, &end, 10);
	if (errno || end == s || *end != '\0' || v > UINT32_MAX)
		return -EINVAL;

	*out = (uint32_t)v;
	return 0;
}

static uint32_t random_len(uint32_t min_len, uint32_t max_len)
{
	uint32_t span = max_len - min_len + 1;

	return min_len + (uint32_t)(rand() % span);
}

static void fill_random(uint8_t *buf, uint32_t len)
{
	uint32_t i;

	for (i = 0; i < len; i++)
		buf[i] = (uint8_t)(rand() & 0xff);
}

static int interface_name_matches(const char *if_name)
{
	if (!if_name || !if_name[0])
		return 1;

	if (!strcmp(if_name, DEMO_INTERFACE_STRING))
		return 1;

	if (!strcmp(if_name, CM_INTERFACE_STRING))
		return 1;

	return 0;
}

static int find_loopback_interface(libusb_device_handle *dh, uint8_t *intf, uint8_t *ep_in, uint8_t *ep_out)
{
	struct libusb_config_descriptor *cfg = NULL;
	libusb_device *dev = libusb_get_device(dh);
	int ret = -ENODEV;
	int i;

	ret = libusb_get_active_config_descriptor(dev, &cfg);
	if (ret < 0)
		return ret;

	ret = -ENODEV;
	for (i = 0; i < cfg->bNumInterfaces; i++) {
		const struct libusb_interface_descriptor *alt;
		int e;
		int in_found = 0;
		int out_found = 0;
		char if_name[64] = {0};

		alt = cfg->interface[i].altsetting;
		if (!alt || alt->bNumEndpoints != 2)
			continue;

		if (alt->iInterface) {
			ret = libusb_get_string_descriptor_ascii(dh, alt->iInterface, (unsigned char *)if_name, sizeof(if_name));
			if (ret < 0)
				if_name[0] = '\0';
		}

		printf("host: inspect intf=%u class=0x%02x eps=%u name='%s'\n",
		       (unsigned int)alt->bInterfaceNumber,
		       (unsigned int)alt->bInterfaceClass,
		       (unsigned int)alt->bNumEndpoints,
		       if_name[0] ? if_name : "(none)");

		if (alt->bInterfaceClass != LIBUSB_CLASS_VENDOR_SPEC)
			continue;

		if (alt->iInterface) {
			if (!interface_name_matches(if_name))
				continue;
		}

		for (e = 0; e < alt->bNumEndpoints; e++) {
			const struct libusb_endpoint_descriptor *ep = &alt->endpoint[e];
			if ((ep->bmAttributes & LIBUSB_TRANSFER_TYPE_MASK) != LIBUSB_TRANSFER_TYPE_BULK)
				continue;
			if (ep->bEndpointAddress & LIBUSB_ENDPOINT_IN) {
				*ep_in = ep->bEndpointAddress;
				in_found = 1;
			} else {
				*ep_out = ep->bEndpointAddress;
				out_found = 1;
			}
		}

		if (!in_found || !out_found)
			continue;

		*intf = alt->bInterfaceNumber;
		printf("host: matched interface %u name='%s' ep_out=0x%02x ep_in=0x%02x\n",
		       (unsigned int)*intf,
		       if_name[0] ? if_name : "(none)",
		       *ep_out, *ep_in);
		ret = 0;
		break;
	}

	libusb_free_config_descriptor(cfg);
	return ret;
}

static libusb_device_handle *open_target_device(libusb_context *ctx)
{
	libusb_device **list = NULL;
	libusb_device_handle *dh = NULL;
	ssize_t count;
	ssize_t i;

	count = libusb_get_device_list(ctx, &list);
	if (count < 0)
		return NULL;

	for (i = 0; i < count; i++) {
		struct libusb_device_descriptor desc;

		if (libusb_get_device_descriptor(list[i], &desc))
			continue;
		if (desc.idVendor != DEMO_VID || desc.idProduct != DEMO_PID)
			continue;
		if (!libusb_open(list[i], &dh))
			break;
	}

	libusb_free_device_list(list, 1);
	return dh;
}

static int run_bulk_loopback(libusb_device_handle *dh, uint8_t ep_in, uint8_t ep_out, uint32_t loops)
{
	uint8_t *tx = NULL;
	uint8_t *rx = NULL;
	uint32_t i;
	int ret = 0;

	tx = malloc(PAYLOAD_MAX_LEN);
	rx = malloc(PAYLOAD_MAX_LEN);
	if (!tx || !rx) {
		ret = -ENOMEM;
		goto out;
	}

	for (i = 0; i < loops; i++) {
		int transferred = 0;
		int n;
		uint32_t len = random_len(PAYLOAD_MIN_LEN, PAYLOAD_MAX_LEN);
		/*
		 * Workaround:
		 * Avoid "<32KB && 512 integer multiple" payload lengths.
		 * This case is known to potentially lead to gadget-side ffs read()
		 * blocking on some UDC/MUSB behaviors when no terminating ZLP exists.
		 */
		if (len < PAYLOAD_MAX_LEN && (len % BULK_HS_MAXPACKET_LEN) == 0) {
			printf("host: adjust len %u -> %u to avoid 512-multiple (<32KB)\n",
			       (unsigned int)len, (unsigned int)(len + 1));
			len += 1;
		}

		fill_random(tx, len);
		memset(rx, 0, len);

		ret = libusb_bulk_transfer(dh, ep_out, tx, (int)len, &transferred, BULK_TIMEOUT_MS);
		if (ret < 0 || transferred != (int)len) {
			printf("host: bulk out failed, loop=%u len=%u ret=%d xfer=%d\n",
			       (unsigned int)i, (unsigned int)len, ret, transferred);
			ret = ret < 0 ? ret : -EIO;
			break;
		}

		n = 0;
		while (n < (int)len) {
			int once = 0;

			ret = libusb_bulk_transfer(dh, ep_in, rx + n, (int)(len - n), &once, BULK_TIMEOUT_MS);
			if (ret < 0 || once <= 0) {
				printf("host: bulk in failed, loop=%u need=%u ret=%d once=%d\n",
				       (unsigned int)i, (unsigned int)(len - n), ret, once);
				ret = ret < 0 ? ret : -EIO;
				break;
			}
			n += once;
		}
		if (ret < 0)
			break;

		if (memcmp(tx, rx, len)) {
			printf("host: data mismatch, loop=%u len=%u\n", (unsigned int)i, (unsigned int)len);
			ret = -EIO;
			break;
		}

		printf("host: loop %u pass, len=%u\n", (unsigned int)i, (unsigned int)len);
	}

out:
	if (tx)
		free(tx);
	if (rx)
		free(rx);
	return ret;
}

int usb_ffs_host_loopback_demo(int argc, char **argv)
{
	libusb_context *ctx = NULL;
	libusb_device_handle *dh = NULL;
	uint8_t intf = 0;
	uint8_t ep_in = 0;
	uint8_t ep_out = 0;
	uint32_t loops = DEFAULT_LOOPS;
	int ret;

	if (argc > 2) {
		printf("usage: host [loops]\n");
		return -EINVAL;
	}

	if (argc == 2) {
		ret = parse_u32(argv[1], &loops);
		if (ret || loops == 0) {
			printf("invalid loops: %s\n", argv[1]);
			return -EINVAL;
		}
	}

	srand((unsigned int)time(NULL));

	ret = libusb_init(&ctx);
	if (ret < 0)
		return ret;

	dh = open_target_device(ctx);
	if (!dh) {
		printf("host: target device %04x:%04x not found\n", DEMO_VID, DEMO_PID);
		ret = -ENODEV;
		goto out;
	}

	ret = find_loopback_interface(dh, &intf, &ep_in, &ep_out);
	if (ret < 0) {
		printf("host: loopback interface not found\n");
		goto out;
	}

	if (libusb_claim_interface(dh, intf)) {
		printf("host: claim interface %u failed\n", intf);
		ret = -EBUSY;
		goto out;
	}

	printf("host: start bulk loopback test, loops=%u ep_out=0x%02x ep_in=0x%02x\n",
	       (unsigned int)loops, ep_out, ep_in);
	ret = run_bulk_loopback(dh, ep_in, ep_out, loops);
	printf("host: test %s\n", ret ? "FAIL" : "PASS");

	libusb_release_interface(dh, intf);

out:
	if (dh)
		libusb_close(dh);
	libusb_exit(ctx);
	return ret;
}

CONSOLE_CMD(usb_ffs_demo, NULL, NULL, CONSOLE_CMD_MODE_SELF, "ffs bulk loopback demo")
CONSOLE_CMD(host, "usb_ffs_demo", usb_ffs_host_loopback_demo, CONSOLE_CMD_MODE_SELF, "host [loops]")
