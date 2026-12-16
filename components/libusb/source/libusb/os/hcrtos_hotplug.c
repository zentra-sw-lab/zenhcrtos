#include "../hc_porting.h"

#include "libusbi.h"
#include "hcrtos_usbfs.h"

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>
#include <linux/errno.h>
#include <linux/usb.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/semphr.h>
#include <pthread.h>

static pthread_t libusb_linux_event_thread;
static void linux_netlink_event_thread_main(void *arg);
static TaskHandle_t hotplug_poll_task = NULL;
static SemaphoreHandle_t hotplug_stop_done = NULL;
static volatile bool hotplug_stop_requested = false;

static void linux_netlink_process_message(const struct hotplug_msg *msg)
{
	uint8_t busnum, devaddr;
	bool detached;
	char sys_name[64] = { 0 };

	detached = msg->detached;
	devaddr = msg->devaddr;
	busnum = msg->busnum;

	sprintf(&sys_name[0], "/dev/bus/usb/%3.3u/%3.3u",
			busnum,
			devaddr);

	usbi_dbg("%s %s\n", sys_name,
				(detached) ? "plug out" : "plug in");

	usbi_dbg(" (linux_netlink_read_message) Receive libusb_notify: %s, busnum:%u, devnum:%u\n",
				sys_name, msg->busnum, msg->devaddr);

	/* signal device is available (or not) to all contexts */
	if (detached)
		linux_device_disconnected(busnum, devaddr);
	else
		linux_hotplug_enumerate(busnum, devaddr, sys_name);
}


int linux_netlink_start_event_monitor(void)
{
	BaseType_t ret;

	if (!hotplug_stop_done) {
		hotplug_stop_done = xSemaphoreCreateBinary();
		if (!hotplug_stop_done)
			return LIBUSB_ERROR_NO_MEM;
	}

	(void)xSemaphoreTake(hotplug_stop_done, 0);
	hotplug_stop_requested = false;

	if (!hotplug_poll_task) {
		ret = xTaskCreate(linux_netlink_event_thread_main, (const char *)"libusb_hotplug",
					configTASK_STACK_DEPTH,
					NULL, portPRI_TASK_NORMAL,
					&hotplug_poll_task);
		if (ret != pdPASS) {
			hotplug_poll_task = NULL;
			return LIBUSB_ERROR_OTHER;
		}
	}
	return LIBUSB_SUCCESS;
}


int linux_netlink_stop_event_monitor(void)
{
	if (hotplug_poll_task != NULL) {
		hotplug_stop_requested = true;
		xTaskNotifyGive(hotplug_poll_task);
		if (hotplug_stop_done)
			(void)xSemaphoreTake(hotplug_stop_done, portMAX_DELAY);
		hotplug_stop_requested = false;
	}
	return LIBUSB_SUCCESS;
}


static int linux_netlink_read_message(void)
{
	struct hotplug_msg msg;
	BaseType_t ret;

	if(!linux_hotplug_msg_queue)
		return -1;

	ret = xQueueReceive(linux_hotplug_msg_queue,
					&msg,
					0);
	if(ret != pdTRUE)
		return -1;

	linux_netlink_process_message(&msg);

	return 0;
}

static void linux_netlink_event_thread_main(void *arg)
{
	UNUSED(arg);

	usbi_dbg("netlink event thread entering");

	while (!hotplug_stop_requested) {
		usbi_mutex_static_lock(&linux_hotplug_lock);
		/* Drain all queued hotplug messages before honoring a stop request. */
		while (linux_netlink_read_message() == 0) {
		}
		usbi_mutex_static_unlock(&linux_hotplug_lock);

		if (hotplug_stop_requested)
			break;

		(void)ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
	}

	hotplug_poll_task = NULL;
	if (hotplug_stop_done)
		(void)xSemaphoreGive(hotplug_stop_done);

	usbi_dbg("netlink event thread exiting");
	vTaskDelete(NULL);
}


void linux_netlink_hotplug_poll(void)
{
	int r;

	usbi_mutex_static_lock(&linux_hotplug_lock);
	do {
		r = linux_netlink_read_message();
	} while (r == 0);
	usbi_mutex_static_unlock(&linux_hotplug_lock);
}

void linux_netlink_signal_event(void)
{
	if (hotplug_poll_task != NULL)
		xTaskNotifyGive(hotplug_poll_task);
}
