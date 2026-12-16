#include <errno.h>
#include <libusb.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include <kernel/lib/console.h>

#define DEMO_DEFAULT_VID 0xABCD
#define DEMO_DEFAULT_PID 0x1230
#define BULK_TIMEOUT_MS 3000
#define PAYLOAD_MIN_LEN 100
#define PAYLOAD_MAX_LEN (512 * 1024)
#define DEFAULT_LOOPS 100

static int parse_u32_anybase(const char *s, uint32_t *out)
{
	char *end = NULL;
	unsigned long v;

	if (!s || !out)
		return -EINVAL;

	errno = 0;
	v = strtoul(s, &end, 0);
	if (errno || end == s || *end != '\0' || v > UINT32_MAX)
		return -EINVAL;

	*out = (uint32_t)v;
	return 0;
}

static int parse_u16_anybase(const char *s, uint16_t *out)
{
	uint32_t v;
	int ret;

	if (!out)
		return -EINVAL;

	ret = parse_u32_anybase(s, &v);
	if (ret || v > UINT16_MAX)
		return -EINVAL;

	*out = (uint16_t)v;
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

static int find_loopback_interface(libusb_device_handle *dh, uint8_t *intf,
	uint8_t *ep_in, uint8_t *ep_out)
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
			ret = libusb_get_string_descriptor_ascii(dh, alt->iInterface,
				(unsigned char *)if_name, sizeof(if_name));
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

		for (e = 0; e < alt->bNumEndpoints; e++) {
			const struct libusb_endpoint_descriptor *ep = &alt->endpoint[e];

			if ((ep->bmAttributes & LIBUSB_TRANSFER_TYPE_MASK) !=
			    LIBUSB_TRANSFER_TYPE_BULK)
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

static libusb_device_handle *open_target_device(libusb_context *ctx,
	uint16_t vid, uint16_t pid)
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
		if (desc.idVendor != vid || desc.idProduct != pid)
			continue;
		if (!libusb_open(list[i], &dh))
			break;
	}

	libusb_free_device_list(list, 1);
	return dh;
}

static int run_bulk_loopback(libusb_device_handle *dh, uint8_t ep_in,
	uint8_t ep_out, uint32_t loops)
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

		fill_random(tx, len);
		memset(rx, 0, len);

		ret = libusb_bulk_transfer(dh, ep_out, tx, (int)len, &transferred,
			BULK_TIMEOUT_MS);
		if (ret < 0 || transferred != (int)len) {
			printf("host: bulk out failed, loop=%u len=%u ret=%d xfer=%d\n",
			       (unsigned int)i, (unsigned int)len, ret, transferred);
			ret = ret < 0 ? ret : -EIO;
			break;
		}

		n = 0;
		while (n < (int)len) {
			int once = 0;

			ret = libusb_bulk_transfer(dh, ep_in, rx + n, (int)(len - n),
				&once, BULK_TIMEOUT_MS);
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
			printf("host: data mismatch, loop=%u len=%u\n",
			       (unsigned int)i, (unsigned int)len);
			ret = -EIO;
			break;
		}

		printf("host: loop %u pass, len=%u\n",
		       (unsigned int)(i + 1), (unsigned int)len);
	}

out:
	if (tx)
		free(tx);
	if (rx)
		free(rx);
	return ret;
}

int usb_winusb_host_loopback_demo(int argc, char **argv)
{
	libusb_context *ctx = NULL;
	libusb_device_handle *dh = NULL;
	uint8_t intf = 0;
	uint8_t ep_in = 0;
	uint8_t ep_out = 0;
	uint16_t vid = DEMO_DEFAULT_VID;
	uint16_t pid = DEMO_DEFAULT_PID;
	uint32_t loops = DEFAULT_LOOPS;
	int ret;

	if (argc > 4) {
		printf("usage: host [vid] [pid] [loops]\n");
		return -EINVAL;
	}

	if (argc >= 2) {
		ret = parse_u16_anybase(argv[1], &vid);
		if (ret) {
			printf("invalid vid: %s\n", argv[1]);
			return -EINVAL;
		}
	}
	if (argc >= 3) {
		ret = parse_u16_anybase(argv[2], &pid);
		if (ret) {
			printf("invalid pid: %s\n", argv[2]);
			return -EINVAL;
		}
	}
	if (argc == 4) {
		ret = parse_u32_anybase(argv[3], &loops);
		if (ret || loops == 0) {
			printf("invalid loops: %s\n", argv[3]);
			return -EINVAL;
		}
	}

	srand((unsigned int)time(NULL));

	ret = libusb_init(&ctx);
	if (ret < 0)
		return ret;

	printf("host: target vid=0x%04x pid=0x%04x loops=%u len=[%u,%u]\n",
	       vid, pid, (unsigned int)loops,
	       (unsigned int)PAYLOAD_MIN_LEN,
	       (unsigned int)PAYLOAD_MAX_LEN);

	dh = open_target_device(ctx, vid, pid);
	if (!dh) {
		printf("host: target device %04x:%04x not found\n", vid, pid);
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

CONSOLE_CMD(usb_winusb_host_demo, NULL, NULL, CONSOLE_CMD_MODE_SELF,
	"winusb bulk loopback host demo")
CONSOLE_CMD(host, "usb_winusb_host_demo", usb_winusb_host_loopback_demo,
	CONSOLE_CMD_MODE_SELF, "host [vid] [pid] [loops]")
