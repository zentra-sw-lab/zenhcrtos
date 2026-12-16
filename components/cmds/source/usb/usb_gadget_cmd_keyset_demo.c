/* hid_gadget_test */
#define LOG_TAG "hid-demo"
#define ELOG_OUTPUT_LVL ELOG_LVL_DEBUG
#include <kernel/elog.h>

#include <pthread.h>
#include <string.h>
#include <stdio.h>
#include <ctype.h>
#include <fcntl.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <hcuapi/input.h>
#include <poll.h>
#include <kernel/io.h>
#include <kernel/drivers/hcusb.h>
#include <pthread.h>
#include <hcuapi/sys-blocking-notify.h>
#include <kernel/notify.h>
#include <kernel/delay.h>


static bool g_force_exit = false;



#define REPORT_BUF_LEN  3
#define REPORT_ID       0x1

static void *keyset_thread(void *args)
{
    int fdg, ret;
    uint8_t report_buf[REPORT_BUF_LEN];

    fdg = open("/dev/hidg-keyset", O_RDWR);
    if(fdg < 0) {
        printf("Cannot open /dev/hidg-keyset\n");
        return NULL;
    }

    while(!g_force_exit) {
        printf(" ==> chesse\n");

        /*
		* hid report map :
		* total 24 bits(3 bytes)
		*
		* byte 1 : 
		* bit0 ~ 7: report ID (0x1) 
		* 
		* byte 2 ~ 3:
		* bit 0: Quit
		* bit 1: Help
		* bit 2: Volume Down
		* bit 3: Volume Up
		* bit 4: Tracking Decrement
		* bit 5: tracking Increment
		* bit 6: Scan Previous Track
		* bit 7: Scan Next Track
		* bit 8: Pause
		* bit 9: Play
		* bit 10 ~ 15: Reserve
		*/
        report_buf[0] = REPORT_ID;
        report_buf[1] = 0x8;   // Volume Up (Press)
        report_buf[2] = 0x0;
        ret = write(fdg, report_buf, REPORT_BUF_LEN);
        if(ret != REPORT_BUF_LEN) {
            printf("Write error %d/%d\n", ret, REPORT_BUF_LEN);
        }
        msleep(100);

        report_buf[0] = REPORT_ID;
        report_buf[1] = 0x0;   // Volume Up (Release)
        report_buf[2] = 0x0;
        write(fdg, report_buf, 3);
        if(ret != REPORT_BUF_LEN) {
            printf("Write error %d/%d\n", ret, REPORT_BUF_LEN);
        }
        msleep(1000);
    }

    close(fdg);
    return NULL;
}


static int usb_gadget_notify(struct notifier_block *self,
			       unsigned long action, void *param)
{
    pthread_attr_t attr;
    pthread_t threadid;

    printf(" ===> notify\n");
    
	switch (action) {
	case USB_GADGET_NOTIFY_CONNECT:
		printf(" ==> usb gadget connect ....\n");

        pthread_attr_init(&attr);
        pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_JOINABLE);
        pthread_attr_setstacksize(&attr, 128 * 1024);
        pthread_create(&threadid, &attr, keyset_thread, NULL);
        g_force_exit = false;

		break;
	case USB_GADGET_NOTIFY_DISCONNECT:
		printf(" ==> usb gadget disconnect ....\n");
        g_force_exit = true;

		break;
	}
	return 0;
}

static struct notifier_block usbg_nb = {
	.notifier_call = usb_gadget_notify,
};


int hid_gadget_keyset_demo(int argc, char *argv[])
{
    hcusb_set_mode(USB_PORT_1, MUSB_PERIPHERAL);
    hcusb_gadget_hidg_specified_init(get_udc_name(USB_PORT_1));
	sys_register_notify(&usbg_nb);
    return 0;
}


#include <kernel/lib/console.h>
CONSOLE_CMD(usbg_keyset, NULL, hid_gadget_keyset_demo, CONSOLE_CMD_MODE_SELF,
        "usb gadget keyset")
