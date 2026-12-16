#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <getopt.h>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <string.h>
#include <unistd.h>

#include <kernel/lib/console.h>
#include <kernel/drivers/hcusb.h>

#include "winusb_loopback_demo.h"

/*
 * Command-layer note:
 *   g_winusb now uses the refactored WinUSB v2 API family
 *   (config struct + init_v2/deinit_v2) by default.
 *
 * Legacy WinUSB init/deinit APIs are still kept in the driver for
 * compatibility, but this command is intentionally wired to the v2 path.
 */

static int parse_u16_arg(const char *arg, uint16_t *value, const char *name)
{
	char *endp = NULL;
	unsigned long parsed;

	if (!arg || !value)
		return -1;

	parsed = strtoul(arg, &endp, 0);
	if (!arg[0] || !endp || *endp != '\0' || parsed > 0xFFFF) {
		printf("[error] invalid %s value: %s\n", name, arg ? arg : "(null)");
		return -1;
	}

	*value = (uint16_t)parsed;
	return 0;
}

static int parse_u32_arg(const char *arg, uint32_t *value, const char *name)
{
	char *endp = NULL;
	unsigned long parsed;

	if (!arg || !value)
		return -1;

	parsed = strtoul(arg, &endp, 0);
	if (!arg[0] || !endp || *endp != '\0' || parsed > 0xFFFFFFFFUL) {
		printf("[error] invalid %s value: %s\n", name, arg ? arg : "(null)");
		return -1;
	}

	*value = (uint32_t)parsed;
	return 0;
}

static void dump_winusb_cfg(const char *tag,
	const struct hcusb_gadget_winusb_config *cfg)
{
	if (!cfg)
		return;

	printf("[winusb-demo] %s config:\n", tag);
	printf("  vid=0x%04x pid=0x%04x device_bcd=0x%04x wcid_vendor_code=0x%02x\n",
		cfg->vid, cfg->pid, cfg->device_bcd, cfg->wcid_vendor_code);
	printf("  manufacturer=%s\n",
		(cfg->manufacturer && cfg->manufacturer[0]) ?
		cfg->manufacturer : "(null)");
	printf("  product=%s\n",
		(cfg->product && cfg->product[0]) ? cfg->product : "(null)");
	printf("  serial=%s\n",
		(cfg->serial && cfg->serial[0]) ? cfg->serial : "(null)");
	printf("  interface_name=%s\n",
		(cfg->interface_name && cfg->interface_name[0]) ?
		cfg->interface_name : "(null)");
	printf("  compat_id=%s\n",
		(cfg->compat_id && cfg->compat_id[0]) ? cfg->compat_id : "(null)");
	printf("  ext_prop_name=%s\n",
		(cfg->ext_prop_name && cfg->ext_prop_name[0]) ?
		cfg->ext_prop_name : "(null)");
	printf("  ext_prop_data=%s\n",
		(cfg->ext_prop_data && cfg->ext_prop_data[0]) ?
		cfg->ext_prop_data : "(null)");
	printf("  rx_idle_timeout_ms=%lu hostout_buf_sz=%lu\n",
		(unsigned long)cfg->rx_idle_timeout_ms,
		(unsigned long)cfg->hostout_buf_sz);
}

static void usbd_winusb_help_info(void)
{
	printf("usb device mode : winusb wcid (v2)\n");
	printf("\tusage:\n");
	printf("\tg_winusb -p 0       ## setup usb port 0 as winusb gadget\n");
	printf("\tg_winusb -p 1       ## setup usb port 1 as winusb gadget\n");
	printf("\tg_winusb -p 0 -v 0xABCD -d 0x1234 -n WINUSB-P0\n");
	printf("\t                  ## setup usb0 with custom VID/PID/Serial\n");
	printf("\tg_winusb -s         ## stop all winusb gadget instances\n");
	printf("\tg_winusb -s -p 0    ## stop usb port 0 winusb gadget\n");
	printf("\tg_winusb -s -p 1    ## stop usb port 1 winusb gadget\n");
	printf("\tg_winusb_demo -p 0  ## loopback on /dev/winusb0\n");
	printf("\tg_winusb_demo -p 1  ## loopback on /dev/winusb1\n");
	printf("\tg_winusb_demo -p 0 -r 60\n");
	printf("\t                  ## read 60 bytes per read() to test split read\n");
	printf("\tg_winusb_demo -s    ## stop all loopback workers\n");
}

int setup_usbd_winusb(int argc, char **argv)
{
	char ch;
	const char *udc_name = NULL;
	const char *serial = NULL;
	struct hcusb_gadget_winusb_config cfg;
	int usb_port = 0;
	int stop = 0;
	int port_selected = 0;
	uint16_t vid = 0;
	uint16_t pid = 0;

	opterr = 0;
	optind = 0;

	while ((ch = getopt(argc, argv, "hHsSp:P:v:d:n:")) != EOF) {
		switch (ch) {
		case 'h':
		case 'H':
			usbd_winusb_help_info();
			return 0;
		case 'p':
		case 'P':
			usb_port = atoi(optarg);
			port_selected = 1;
			udc_name = get_udc_name(usb_port);
			if (!udc_name) {
				printf("[error] parameter(-p {usb_port}) error, "
				       "please check for help information(cmd: g_winusb -h)\n");
				return -1;
			}
			break;
		case 's':
		case 'S':
			stop = 1;
			break;
		case 'v':
			if (parse_u16_arg(optarg, &vid, "VID") < 0)
				return -1;
			break;
		case 'd':
			if (parse_u16_arg(optarg, &pid, "PID") < 0)
				return -1;
			break;
		case 'n':
			if (!optarg || !optarg[0]) {
				printf("[error] empty serial is not allowed\n");
				return -1;
			}
			serial = optarg;
			break;
		default:
			break;
		}
	}

	if (stop) {
		if (port_selected && udc_name) {
			printf("==> stop usb#%u winusb(wcid) gadget\n", usb_port);
			winusb_loopback_demo_stop_port(usb_port);
			return hcusb_gadget_winusb_specified_deinit_v2(udc_name);
		}

		printf("==> stop all winusb(wcid) gadget instances\n");
		winusb_loopback_demo_stop_all();
		hcusb_gadget_winusb_deinit_v2();
		return 0;
	}

	/*
	 * As a demo command, print the default WinUSB gadget configuration first,
	 * then show the final config after applying any command-line overrides.
	 * This makes the v2 API behavior easier to understand during bring-up.
	 */
	hcusb_gadget_winusb_get_default_config(&cfg);
	dump_winusb_cfg("default", &cfg);
	if (vid)
		cfg.vid = vid;
	if (pid)
		cfg.pid = pid;
	if (serial)
		cfg.serial = serial;
	dump_winusb_cfg("effective", &cfg);

	if (port_selected) {
		printf("==> set usb#%u as winusb(wcid) gadget\n", usb_port);
		hcusb_set_mode(usb_port, MUSB_PERIPHERAL);
		return hcusb_gadget_winusb_specified_init_v2(udc_name, &cfg);
	}

	printf("==> set default usb port as winusb(wcid) gadget\n");
	hcusb_set_mode(usb_port, MUSB_PERIPHERAL);
	return hcusb_gadget_winusb_init_v2(&cfg);
}

int setup_usbd_winusb_demo(int argc, char **argv)
{
	char ch;
	int usb_port = 0;
	int stop = 0;
	int port_selected = 0;
	uint32_t read_chunk_len = 0;

	opterr = 0;
	optind = 0;

	while ((ch = getopt(argc, argv, "hHsSp:P:r:R:")) != EOF) {
		switch (ch) {
		case 'h':
		case 'H':
			usbd_winusb_help_info();
			return 0;
		case 'p':
		case 'P':
			usb_port = atoi(optarg);
			port_selected = 1;
			if (!get_udc_name(usb_port)) {
				printf("[error] parameter(-p {usb_port}) error, "
				       "please check for help information(cmd: g_winusb_demo -h)\n");
				return -1;
			}
			break;
		case 'r':
		case 'R':
			if (parse_u32_arg(optarg, &read_chunk_len,
					"read chunk length") < 0)
				return -1;
			if (read_chunk_len == 0) {
				printf("[error] read chunk length must be greater than 0\n");
				return -1;
			}
			break;
		case 's':
		case 'S':
			stop = 1;
			break;
		default:
			break;
		}
	}

	if (stop) {
		if (port_selected)
			return winusb_loopback_demo_stop_port(usb_port);

		winusb_loopback_demo_stop_all();
		return 0;
	}

	if (!port_selected) {
		printf("[error] g_winusb_demo now requires -p {usb_port}; "
		       "v2 no longer exposes /dev/winusb\n");
		usbd_winusb_help_info();
		return -1;
	}

	return winusb_loopback_demo_start_port_ex(usb_port, read_chunk_len);
}

CONSOLE_CMD(g_winusb, "usb", setup_usbd_winusb, CONSOLE_CMD_MODE_SELF,
	"setup USB as WINUSB device demo. eg. g_winusb -p 0")

CONSOLE_CMD(g_winusb_demo, "usb", setup_usbd_winusb_demo, CONSOLE_CMD_MODE_SELF,
	"test WINUSB device loopback demo on /dev/winusbN")
