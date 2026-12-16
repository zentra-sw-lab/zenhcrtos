#include <stdio.h>
#include <stdlib.h>
#include <getopt.h>

#include <kernel/lib/console.h>
#include <kernel/drivers/hcusb.h>

#include "winusb_loopback_demo.h"

static void usbd_winusb_legacy_help_info(void)
{
	printf("usb device mode : winusb wcid (legacy compatibility demo)\n");
	printf("\tusage:\n");
	printf("\tg_winusb_legacy -p 0   ## setup legacy winusb gadget on usb0\n");
	printf("\tg_winusb_legacy -p 1   ## setup legacy winusb gadget on usb1\n");
	printf("\tg_winusb_legacy -s     ## stop legacy winusb gadget\n");
	printf("\tg_winusb_legacy_demo   ## loopback on /dev/winusb\n");
	printf("\tg_winusb_legacy_demo -s## stop legacy loopback worker\n");
}

static int setup_usbd_winusb_legacy(int argc, char **argv)
{
	char ch;
	int stop = 0;
	int usb_port = 0;
	int port_selected = 0;
	const char *udc_name = NULL;

	opterr = 0;
	optind = 0;

	while ((ch = getopt(argc, argv, "hHsSp:P:")) != EOF) {
		switch (ch) {
		case 'h':
		case 'H':
			usbd_winusb_legacy_help_info();
			return 0;
		case 's':
		case 'S':
			stop = 1;
			break;
		case 'p':
		case 'P':
			usb_port = atoi(optarg);
			port_selected = 1;
			udc_name = get_udc_name(usb_port);
			if (!udc_name) {
				printf("[error] parameter(-p {usb_port}) error, "
				       "please check for help information(cmd: g_winusb_legacy -h)\n");
				return -1;
			}
			break;
		default:
			usbd_winusb_legacy_help_info();
			return -1;
			break;
		}
	}

	if (stop) {
		printf("==> stop legacy winusb(wcid) gadget\n");
		winusb_loopback_demo_stop_legacy();
		if (port_selected && udc_name)
			return hcusb_gadget_winusb_specified_deinit(udc_name);
		hcusb_gadget_winusb_deinit();
		return 0;
	}

	if (!port_selected) {
		printf("[error] g_winusb_legacy requires -p {usb_port}\n");
		usbd_winusb_legacy_help_info();
		return -1;
	}

	printf("==> set usb#%u as legacy winusb(wcid) gadget\n", usb_port);
	hcusb_set_mode(usb_port, MUSB_PERIPHERAL);
	return hcusb_gadget_winusb_specified_init(udc_name);
}

static int setup_usbd_winusb_legacy_demo(int argc, char **argv)
{
	char ch;
	int stop = 0;

	opterr = 0;
	optind = 0;

	while ((ch = getopt(argc, argv, "hHsS")) != EOF) {
		switch (ch) {
		case 'h':
		case 'H':
			usbd_winusb_legacy_help_info();
			return 0;
		case 's':
		case 'S':
			stop = 1;
			break;
		default:
			usbd_winusb_legacy_help_info();
			return -1;
			break;
		}
	}

	if (stop) {
		winusb_loopback_demo_stop_legacy();
		return 0;
	}

	return winusb_loopback_demo_start_legacy();
}

CONSOLE_CMD(g_winusb_legacy, "usb", setup_usbd_winusb_legacy,
	CONSOLE_CMD_MODE_SELF,
	"setup USB as legacy WINUSB device demo. eg. g_winusb_legacy")

CONSOLE_CMD(g_winusb_legacy_demo, "usb", setup_usbd_winusb_legacy_demo,
	CONSOLE_CMD_MODE_SELF,
	"test legacy WINUSB device loopback demo on /dev/winusb")
