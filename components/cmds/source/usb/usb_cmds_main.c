#include "usb_cmds_main.h"
#include <stdlib.h>
#include <unistd.h>
#include <stddef.h>
#include <stdio.h>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <nuttx/fs/fs.h>
#include <kernel/drivers/hcusb.h>

int usb_get_cap_cmds(int argc, char **argv)
{
	struct stat info;
	int ret = -1;
	if (argc != 2) {
		printf("=---> Error command\n");
		return -1;
	}
	ret = stat(argv[1], &info);
	if (ret < 0) {
		printf("[%s][%d] err\n", __FUNCTION__, __LINE__);
		return -1;
	}

	if (S_ISDIR(info.st_mode)) {
		printf("[error] Cannot get capacity for dirent file (%s)\n",
			   argv[1]);
		return -1;
	} else if (S_ISCHR(info.st_mode)) {
		printf("==> char file:%s, size:%llu MB (%llu bytes)\n", argv[1],
			   info.st_size >> 20, info.st_size);
		return 0;
	} else if (S_ISBLK(info.st_mode)) {
		struct geometry mem;
		int fd = open(argv[1], O_RDONLY, 0);
		if (ioctl(fd, BIOC_GEOMETRY, &mem) < 0) {
			printf("[error] ioctrl error -- path(%s), please check\n",
				   argv[1]);
			return -1;
		}
		if (fd < 0) {
			printf("[error] cannot open path(%s), please check\n",
				   argv[1]);
			return -1;
		}
		printf("==> block file:%s, size: %llu MB (%llu * %lu)\n",
			   argv[1], mem.geo_nsectors >> 11, mem.geo_nsectors,
			   mem.geo_sectorsize);
		close(fd);
		return 0;
	} else {
		printf("[error] Error path(%s), please check\n", argv[1]);
		return -1;
	}
	return 0;
}

int usb_debug_host_cmds(int argc, char **argv)
{
	printf("--> usb#0 debug otg test : host\n");
	// console_run_cmd("usb g_mass_storage -p 0 -s");
	hcusb_set_mode(0, MUSB_HOST);
	hcusb_set_mode(1, MUSB_HOST);
	return 0;
}

CONSOLE_CMD(host, "usb", usb_debug_host_cmds, CONSOLE_CMD_MODE_SELF,
		"usb debug test for switch to host")

int usb_debug_gadget_cmds(int argc, char **argv)
{
	printf("--> usb#0 debug otg test: gadget\n");
	// console_run_cmd("usb g_mass_storage -p 0 /dev/ram0");
	hcusb_set_mode(0, MUSB_PERIPHERAL);
	hcusb_set_mode(1, MUSB_PERIPHERAL);
	return 0;
}

CONSOLE_CMD(gadget, "usb", usb_debug_gadget_cmds, CONSOLE_CMD_MODE_SELF,
		"usb debug test for OTG switch")

#ifdef CONFIG_CMDS_USB_EYE_PATTERN

int usb_1_debug_eye_test(int argc, char **argv)
{
	printf("\tusb#1 eye test\n");

	*((uint8_t *)0xB8850001) = 0x23;  // enable suspend and soft disconnect 
	*((uint8_t *)0xB8850380) = 0x01;  // reset UTMI
	usleep(10);
	*((uint8_t *)0xB8850001) = 0x20;  // disable suspend
	usleep(1000);
	*((uint8_t *)0xB8850380) = 0x00;  // release UTMI
	usleep(1);
	*((uint8_t *)0xB8800087) = 0x20;  // enable usb#1 reset 
	usleep(1);
	*((uint8_t *)0xB8800087) = 0x00;  // disable usb#1 reset 
	usleep(1);

	*((uint8_t *)0xB8850380) = 0x9c;  // usb host mode
	usleep(1);
	*((uint8_t *)0xB8850001) = 0x60;  // high speed mode
	usleep(100000); //delay 100ms for usb init

	*((uint8_t *)0xB885000F) = 0x01;  // MUSB test-mode register: test SE0 NAK
	usleep(1);

	/* EP0 TX FIFO: install data into FIFO    */
	*((uint16_t *)0xB8850020) = 0x0000; 
	usleep(1);
	*((uint16_t *)0xB8850020) = 0x0000;
	usleep(1);
	*((uint16_t *)0xB8850020) = 0x0000;
	usleep(1);
	*((uint16_t *)0xB8850020) = 0x0000;
	usleep(1);
	*((uint16_t *)0xB8850020) = 0xAA00;
	usleep(1);
	*((uint16_t *)0xB8850020) = 0xAAAA;
	usleep(1);
	*((uint16_t *)0xB8850020) = 0xAAAA;
	usleep(1);
	*((uint16_t *)0xB8850020) = 0xAAAA;
	usleep(1);
	*((uint16_t *)0xB8850020) = 0xEEAA;
	usleep(1);
	*((uint16_t *)0xB8850020) = 0xEEEE;
	usleep(1);
	*((uint16_t *)0xB8850020) = 0xEEEE;
	usleep(1);
	*((uint16_t *)0xB8850020) = 0xEEEE;
	usleep(1);
	*((uint16_t *)0xB8850020) = 0xFEEE;
	usleep(1);
	*((uint16_t *)0xB8850020) = 0xFFFF;
	usleep(1);
	*((uint16_t *)0xB8850020) = 0xFFFF;
	usleep(1);
	*((uint16_t *)0xB8850020) = 0xFFFF;
	usleep(1);
	*((uint16_t *)0xB8850020) = 0xFFFF;
	usleep(1);
	*((uint16_t *)0xB8850020) = 0xFFFF;
	usleep(1);
	*((uint16_t *)0xB8850020) = 0x7FFF;
	usleep(1);
	*((uint16_t *)0xB8850020) = 0xDFBF;
	usleep(1);
	*((uint16_t *)0xB8850020) = 0xF7EF;
	usleep(1);
	*((uint16_t *)0xB8850020) = 0xFDFB;
	usleep(1);
	*((uint16_t *)0xB8850020) = 0x7EFC;
	usleep(1);
	*((uint16_t *)0xB8850020) = 0xDFBF;
	usleep(1);
	*((uint16_t *)0xB8850020) = 0xF7EF;
	usleep(1);
	*((uint16_t *)0xB8850020) = 0xFDFB;
	usleep(1);
	*((uint8_t *)0xB8850020) = 0x7e;
	usleep(1);

	*((uint8_t *)0xB885000F) = 0x08; // MUSB test-mode register: Force Host
	usleep(1);
	*((uint8_t *)0xB8850012) = 0x02; // EP0 CSR: setup TxPktRdy, means ready to send data
	usleep(1);
	printf("\tusb#1 eye test exit .....\n");
	printf("============\n");
	return 0;
}

CONSOLE_CMD(eye1, "usb", usb_1_debug_eye_test, CONSOLE_CMD_MODE_SELF,
		"usb#1 eye patern for oscilloscope")

int usb_0_debug_eye_test(int argc, char **argv)
{
	printf("\tusb#0 eye test\n");

	*((uint8_t *)0xB8844001) = 0x23;  // enable suspend and soft disconnect 
	*((uint8_t *)0xB8844380) = 0x01;  // reset UTMI
	usleep(10);
	*((uint8_t *)0xB8844001) = 0x20; // disable suspend
	usleep(1000);
	*((uint8_t *)0xB8844380) = 0x00; // release UTMI
	usleep(1);
	*((uint8_t *)0xB8800083) = 0x10; // enable usb#0 reset 
	usleep(1);
	*((uint8_t *)0xB8800083) = 0x00; // disable usb#0 reset 
	usleep(1);

	*((uint8_t *)0xB8844380) = 0x9C; // usb host mode
	usleep(1);
	*((uint8_t *)0xB8844001) = 0x60; // high speed mode
	usleep(100000);  //delay 100ms for usb init

	*((uint8_t *)0xB884400F) = 0x01;   // MUSB test-mode register: test SE0 NAK
	usleep(1);

	/* EP0 TX FIFO: install data into FIFO    */
	*((uint16_t *)0xB8844020) = 0x0000;
	usleep(1);
	*((uint16_t *)0xB8844020) = 0x0000;
	usleep(1);
	*((uint16_t *)0xB8844020) = 0x0000;
	usleep(1);
	*((uint16_t *)0xB8844020) = 0x0000;
	usleep(1);
	*((uint16_t *)0xB8844020) = 0xAA00;
	usleep(1);
	*((uint16_t *)0xB8844020) = 0xAAAA;
	usleep(1);
	*((uint16_t *)0xB8844020) = 0xAAAA;
	usleep(1);
	*((uint16_t *)0xB8844020) = 0xAAAA;
	usleep(1);
	*((uint16_t *)0xB8844020) = 0xEEAA;
	usleep(1);
	*((uint16_t *)0xB8844020) = 0xEEEE;
	usleep(1);
	*((uint16_t *)0xB8844020) = 0xEEEE;
	usleep(1);
	*((uint16_t *)0xB8844020) = 0xEEEE;
	usleep(1);
	*((uint16_t *)0xB8844020) = 0xFEEE;
	usleep(1);
	*((uint16_t *)0xB8844020) = 0xFFFF;
	usleep(1);
	*((uint16_t *)0xB8844020) = 0xFFFF;
	usleep(1);
	*((uint16_t *)0xB8844020) = 0xFFFF;
	usleep(1);
	*((uint16_t *)0xB8844020) = 0xFFFF;
	usleep(1);
	*((uint16_t *)0xB8844020) = 0xFFFF;
	usleep(1);
	*((uint16_t *)0xB8844020) = 0x7FFF;
	usleep(1);
	*((uint16_t *)0xB8844020) = 0xDFBF;
	usleep(1);
	*((uint16_t *)0xB8844020) = 0xF7EF;
	usleep(1);
	*((uint16_t *)0xB8844020) = 0xFDFB;
	usleep(1);
	*((uint16_t *)0xB8844020) = 0x7EFC;
	usleep(1);
	*((uint16_t *)0xB8844020) = 0xDFBF;
	usleep(1);
	*((uint16_t *)0xB8844020) = 0xF7EF;
	usleep(1);
	*((uint16_t *)0xB8844020) = 0xFDFB;
	usleep(1);
	*((uint8_t *)0xB8844020) = 0x7e;
	usleep(1);

	*((uint8_t *)0xB884400F) = 0x08; // MUSB test-mode register: Force Host
	usleep(1);
	*((uint8_t *)0xB8844012) = 0x02; // EP0 CSR: setup TxPktRdy, means ready to send data
	usleep(100);
	printf("\tusb#0 eye test exit ...\n");
	printf("========\n");
	return 0;
}

CONSOLE_CMD(eye0, "usb", usb_0_debug_eye_test, CONSOLE_CMD_MODE_SELF,
		"usb#0 eye patern for oscilloscope")

#endif /* CONFIG_CMDS_USB_EYE_PATTERN */

CONSOLE_CMD(usb, NULL, NULL, CONSOLE_CMD_MODE_SELF, "usb configuration")

/* test command for usb gadget driver */
CONSOLE_CMD(g_mass_storage, "usb", setup_usbd_mass_storage,
		CONSOLE_CMD_MODE_SELF, "setup USB as mass-storage device")
CONSOLE_CMD(g_serial, "usb", setup_usbd_serial, CONSOLE_CMD_MODE_SELF,
		"setup USB as serial console")
CONSOLE_CMD(g_serial_test, "usb", setup_usbd_serial_testing,
		CONSOLE_CMD_MODE_SELF, "setup USB as serial console test demo")
CONSOLE_CMD(g_ncm, "usb", setup_usbd_ncm, CONSOLE_CMD_MODE_SELF,
		"setup USB as NCM device demo")
CONSOLE_CMD(g_zero, "usb", setup_usbd_zero, CONSOLE_CMD_MODE_SELF,
		"setup USB as zero device demo")


CONSOLE_CMD(hid_gadget_test, "usb", hid_gadget_test, CONSOLE_CMD_MODE_SELF,
		"hid gadget test")

/* test command for usb host driver */
CONSOLE_CMD(hid, "usb", hid_test_main, CONSOLE_CMD_MODE_SELF,
		"usb hid: get input event from USB keyboard")
CONSOLE_CMD(
	hid_kbd_demo, "usb", hid_gadget_kbd_demo, CONSOLE_CMD_MODE_SELF,
	"usb hid: get input event from USB keyboard, and send these data to usb hid gadget")
CONSOLE_CMD(
	hid_mouse_demo, "usb", hid_gadget_mouse_demo, CONSOLE_CMD_MODE_SELF,
	"usb hid: get input event from USB Mouse, and send these data to usb hid gadget")

CONSOLE_CMD(at_cmd, "usb", usb_serial_tty_console, CONSOLE_CMD_MODE_SELF,
		"send AT command to 4G net device")

/* test command for libusb demo */
#ifdef CONFIG_CMDS_LIBUSB_EXAMPLES
CONSOLE_CMD(hello, "usb", libusb_helloworld_demo, CONSOLE_CMD_MODE_SELF,
		"libusb examples: hello world demo")
CONSOLE_CMD(testlibusb, "usb", testlibusb, CONSOLE_CMD_MODE_SELF,
		"libusb examples: test libusb")
CONSOLE_CMD(xusb, "usb", xusb, CONSOLE_CMD_MODE_SELF, "libusb examples: xusb")
CONSOLE_CMD(hotplug, "usb", hotplug, CONSOLE_CMD_MODE_SELF,
		"libusb examples: hotplug")
#endif

/* commands for getting storage infomation */
CONSOLE_CMD(g_get_cap, "usb", usb_get_cap_cmds, CONSOLE_CMD_MODE_SELF,
	    "usb/sd get cap")
