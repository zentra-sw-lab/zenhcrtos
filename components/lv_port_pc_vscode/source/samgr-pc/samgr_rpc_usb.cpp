#include <string.h>
#include <stdio.h>
#include <pthread.h>
#include <thread>
#include <chrono>
#include <mutex>
#include <condition_variable>
#include <queue>
#include <array>
#include <libusb-1.0/libusb.h>
#include "samgr_rpc_communication.h"

#define VENDOR_ID  0xABCD
#define PRODUCT_ID 0x1234
#define SAMGR_RPC_USB_WORKERS 8

static struct libusb_device_handle *usb_handle = NULL;
static struct libusb_context *usb_ctx;
static struct libusb_transfer *usb_rx_xfer;
static unsigned char *usb_rx_data;
static int usb_running;
static uint8_t usb_interface;
static pthread_t usb_rx_pid;
static unsigned char ep_in;
static unsigned char ep_out;
static int usb_initialized = 0;
static int usb_needs_reset = 0;
static pthread_mutex_t usb_mutex = PTHREAD_MUTEX_INITIALIZER;

static int SAMGR_RpcUsbInit(void);
static void SAMGR_RpcUsbDeInit(void);
static void SAMGR_RpcUsbResetState(void);

typedef enum MsgState {
	MSG_STATE_SYNC_0,
	MSG_STATE_SYNC_1,
	MSG_STATE_SYNC_2,
	MSG_STATE_SYNC_3,
	MSG_STATE_SIZE_0,
	MSG_STATE_SIZE_1,
	MSG_STATE_SIZE_2,
	MSG_STATE_SIZE_3,
	MSG_STATE_PAYLOAD
} MsgState;

struct msg_item {
	unsigned char *msg;
	int len;
};

typedef struct MsgBuffer {
	MsgState state;
	unsigned int size;
	unsigned int avail;
	unsigned char *msg;
} MsgBuffer;

typedef struct RawBuffer {
	unsigned int size;
	unsigned int avail;
	const unsigned char *buf;
	const unsigned char *ptr;
} RawBuffer;

static std::queue<msg_item> q;
static std::mutex m;
static std::condition_variable_any cv;
static MsgBuffer g_msg;

static void SAMGR_RpcUsbResetState(void)
{
	std::lock_guard<std::mutex> lock(m);
	while (!q.empty()) {
		msg_item item = q.front();
		q.pop();
		::free(item.msg);
	}
	if (g_msg.msg != NULL) {
		::free(g_msg.msg);
	}
	memset(&g_msg, 0, sizeof(g_msg));
}

static void SAMGR_RpcUsbMarkDisconnected(const char *reason)
{
	if (reason != NULL) {
		printf("%s\n", reason);
	}
	usb_running = 0;
	usb_initialized = 0;
	usb_needs_reset = 1;
}

static int SamgrRpcWriteIoLocked(unsigned char *buf, size_t nbytes)
{
	if (usb_needs_reset) {
		SAMGR_RpcUsbDeInit();
		SAMGR_RpcUsbResetState();
		usb_needs_reset = 0;
	}
	if (usb_initialized <= 0)
		usb_initialized = SAMGR_RpcUsbInit();
	if (usb_initialized < 0)
		return 0;

	int actual_length = 0;
	if (usb_ctx) {
		int rc = libusb_bulk_transfer(usb_handle, ep_out, buf, (int)nbytes, &actual_length, 0);
		if (rc != 0) {
			printf("libusb_bulk_transfer() failed: %s\n", libusb_error_name(rc));
			if (rc == LIBUSB_ERROR_NO_DEVICE || rc == LIBUSB_ERROR_IO || rc == LIBUSB_ERROR_PIPE) {
				SAMGR_RpcUsbMarkDisconnected("USB RPC device disconnected during write");
			}
			return 0;
		}
	}
	return actual_length;
}

extern "C" {
int SamgrRpcIoWrite(unsigned char *buf, size_t nbytes)
{
	pthread_mutex_lock(&usb_mutex);
	int ret = SamgrRpcWriteIoLocked(buf, nbytes);
	pthread_mutex_unlock(&usb_mutex);
	return ret;
}
}

static void RawBufferInit(RawBuffer *raw, const unsigned char *buf, unsigned int size)
{
	raw->buf = raw->ptr = buf;
	raw->size = raw->avail = size;
}

static const unsigned char *RawBufferPull(RawBuffer *raw, unsigned int size, unsigned int *actual)
{
	unsigned int got = *actual = (raw->avail >= size) ? size : raw->avail;
	if (got == 0)
		return NULL;
	const unsigned char *ptr = raw->ptr;
	raw->ptr += got;
	raw->avail -= got;
	return ptr;
}

static unsigned int MsgBufferPush(MsgBuffer *msg, const unsigned char *buf, unsigned int size)
{
	if (size == 0) {
		if (msg->state == MSG_STATE_PAYLOAD) {
			return msg->size - msg->avail;
		} else {
			return 1;
		}
	}
	if (msg->state == MSG_STATE_SYNC_0) {
		if (*buf == RPC_MAGIC_0)
			msg->state = MSG_STATE_SYNC_1;
		return 1;
	} else if (msg->state == MSG_STATE_SYNC_1) {
		if (*buf == RPC_MAGIC_1)
			msg->state = MSG_STATE_SYNC_2;
		else
			msg->state = MSG_STATE_SYNC_0;
		return 1;
	} else if (msg->state == MSG_STATE_SYNC_2) {
		if (*buf == RPC_MAGIC_2)
			msg->state = MSG_STATE_SYNC_3;
		else
			msg->state = MSG_STATE_SYNC_0;
		return 1;
	} else if (msg->state == MSG_STATE_SYNC_3) {
		if (*buf == RPC_MAGIC_3)
			msg->state = MSG_STATE_SIZE_0;
		else
			msg->state = MSG_STATE_SYNC_0;
		return 1;
	} else if (msg->state == MSG_STATE_SIZE_0) {
		msg->size = *buf;
		msg->state = MSG_STATE_SIZE_1;
		return 1;
	} else if (msg->state == MSG_STATE_SIZE_1) {
		msg->size |= (*buf) << 8;
		msg->state = MSG_STATE_SIZE_2;
		return 1;
	} else if (msg->state == MSG_STATE_SIZE_2) {
		msg->size |= (*buf) << 16;
		msg->state = MSG_STATE_SIZE_3;
		return 1;
	} else if (msg->state == MSG_STATE_SIZE_3) {
		msg->size |= (*buf) << 24;
		if (msg->size < 8 || msg->size > COMMUNICATION_BUF_LEN) {
			msg->state = MSG_STATE_SYNC_0;
			msg->size = 0;
			msg->avail = 0;
			msg->msg = NULL;
			return 1;
		}
		msg->msg = (unsigned char *)::malloc(msg->size);
		if (msg->msg == NULL) {
			msg->state = MSG_STATE_PAYLOAD;
			msg->avail = 8;
			return msg->size - msg->avail;
		}
		msg->avail = 8;
		msg->state = MSG_STATE_PAYLOAD;
		unsigned int magic = RPC_MAGIC;
		memcpy(msg->msg, &magic, 4);
		memcpy(msg->msg + 4, &msg->size, 4);
		return msg->size - msg->avail;
	} else if (msg->state == MSG_STATE_PAYLOAD) {
		if (msg->msg != NULL) {
			memcpy(msg->msg + msg->avail, buf, size);
		}
		msg->avail += size;
		if (msg->avail == msg->size) {
			msg->state = MSG_STATE_SYNC_0;
		}
		return msg->size - msg->avail;
	}
}

static void CombineAndEmitMsg(const unsigned char *buf, unsigned int size)
{
	RawBuffer raw;
	RawBufferInit(&raw, buf, size);
	unsigned int need = MsgBufferPush(&g_msg, NULL, 0);
	unsigned int got;
	const unsigned char *ptr;
	do {
		ptr = RawBufferPull(&raw, need, &got);
		if (ptr == NULL)
			break;
		need = MsgBufferPush(&g_msg, ptr, got);
		if (need == 0) {
			msg_item item;
			item.msg = g_msg.msg;
			item.len = g_msg.size;
			m.lock();
			q.push(item);
			m.unlock();
			cv.notify_one();
			need = MsgBufferPush(&g_msg, NULL, 0);
		}
	} while (1);
}

static void winusb_rx_callback(struct libusb_transfer *xfer)
{
	if (LIBUSB_TRANSFER_COMPLETED == xfer->status) {
		CombineAndEmitMsg(usb_rx_data, xfer->actual_length);
	} else if (LIBUSB_TRANSFER_CANCELLED == xfer->status) {
		printf("usb xfer cancled %d\r\n", xfer->actual_length);
		return;
	} else if (LIBUSB_TRANSFER_NO_DEVICE == xfer->status) {
		SAMGR_RpcUsbMarkDisconnected("USB RPC device disconnected during read");
		return;
	} else {
		printf("rx status %d\n", xfer->status);
		if (xfer->status == LIBUSB_TRANSFER_ERROR || xfer->status == LIBUSB_TRANSFER_STALL) {
			SAMGR_RpcUsbMarkDisconnected("USB RPC transfer failed");
			return;
		}
	}
	if (usb_running) {
		int rc = libusb_submit_transfer(xfer);
		if (rc != 0) {
			printf("libusb_submit_transfer() failed: %s\n", libusb_error_name(rc));
			if (rc == LIBUSB_ERROR_NO_DEVICE || rc == LIBUSB_ERROR_IO) {
				SAMGR_RpcUsbMarkDisconnected("USB RPC device disconnected while resubmitting read transfer");
			}
		}
	}
}

static void *winusb_libusb_process_msg_thread(void *arg)
{
	std::unique_lock<std::mutex> lock{ m };
	while (1) {
		cv.wait(lock, [&q] { return q.size() > 0; });
		msg_item item = q.front();
		q.pop();
		lock.unlock();
		SamgrRpcDoMsg(item.msg, item.len);
		::free(item.msg);
		lock.lock();
	}
}
static void *winusb_libusb_thread(void *arg)
{
	struct timeval tv;
	int rc;

	tv.tv_sec = 1;
	tv.tv_usec = 0;

	while (usb_running) {
		rc = libusb_handle_events_timeout_completed(usb_ctx, &tv, NULL);
		if (rc < 0) {
			printf("libusb_handle_events() failed: %s\n", libusb_error_name(rc));
			if (rc == LIBUSB_ERROR_NO_DEVICE || rc == LIBUSB_ERROR_IO) {
				SAMGR_RpcUsbMarkDisconnected("USB RPC event loop lost device");
				break;
			}
		}
	}

	return NULL;
}

static int SAMGR_RpcUsbInit(void)
{
	struct libusb_config_descriptor *config;
	const struct libusb_interface_descriptor *intf_desc;
	const struct libusb_endpoint_descriptor *ep_desc = NULL;

	libusb_init(&usb_ctx);
	usb_needs_reset = 0;

	usb_handle = libusb_open_device_with_vid_pid(usb_ctx, VENDOR_ID, PRODUCT_ID);
	if (usb_handle == NULL) {
		printf("connect to target failed!\r\n");
		libusb_exit(usb_ctx);
		usb_ctx = NULL;
		return -1;
	}

	int rc = libusb_get_active_config_descriptor(libusb_get_device(usb_handle), &config);
	if (rc != 0) {
		printf("libusb_get_active_config_descriptor() failed: %s\n", libusb_error_name(rc));
		libusb_close(usb_handle);
		libusb_exit(usb_ctx);
		usb_handle = NULL;
		usb_ctx = NULL;
		return -1;
	}
	intf_desc = &config->interface[0].altsetting[0];
	for (int i = 0; i < intf_desc->bNumEndpoints; i++) {
		ep_desc = &intf_desc->endpoint[i];
		if ((ep_desc->bEndpointAddress & 0x80) == LIBUSB_ENDPOINT_OUT) {
			ep_out = ep_desc->bEndpointAddress;
		} else if ((ep_desc->bEndpointAddress & 0x80) == LIBUSB_ENDPOINT_IN) {
			ep_in = ep_desc->bEndpointAddress;
		}
	}
	usb_interface = intf_desc->bInterfaceNumber;

	rc = libusb_claim_interface(usb_handle, usb_interface);
	if (rc != 0) {
		printf("libusb_claim_interface() failed: %s\n", libusb_error_name(rc));
		libusb_free_config_descriptor(config);
		libusb_close(usb_handle);
		libusb_exit(usb_ctx);
		usb_handle = NULL;
		usb_ctx = NULL;
		return -1;
	}
	libusb_free_config_descriptor(config);
	printf("connect to target success!\r\n");

	usb_running = 1;
	pthread_create(&usb_rx_pid, NULL, winusb_libusb_thread, NULL);
	for (int i = 0; i < SAMGR_RPC_USB_WORKERS; i++) {
		pthread_create(NULL, NULL, winusb_libusb_process_msg_thread, NULL);
	}

	usb_rx_xfer = libusb_alloc_transfer(0);
	if (usb_rx_xfer == NULL) {
		printf("libusb_alloc_transfer() failed\n");
		SAMGR_RpcUsbDeInit();
		return -1;
	}
	usb_rx_data = (unsigned char *)malloc(COMMUNICATION_BUF_LEN);
	if (usb_rx_data == NULL) {
		printf("malloc usb_rx_data failed\n");
		libusb_free_transfer(usb_rx_xfer);
		usb_rx_xfer = NULL;
		SAMGR_RpcUsbDeInit();
		return -1;
	}
	libusb_fill_bulk_transfer(usb_rx_xfer, usb_handle, ep_in, usb_rx_data, COMMUNICATION_BUF_LEN, (libusb_transfer_cb_fn)winusb_rx_callback, NULL, 0);
	rc = libusb_submit_transfer(usb_rx_xfer);
	if (rc != 0) {
		printf("libusb_submit_transfer() failed: %s\n", libusb_error_name(rc));
		SAMGR_RpcUsbDeInit();
		return -1;
	}

	return 1;
}

static void SAMGR_RpcUsbDeInit(void)
{
	if (usb_ctx) {
		pthread_t self = pthread_self();
		usb_running = 0;
		if (usb_rx_xfer != NULL) {
			libusb_cancel_transfer(usb_rx_xfer);
		}
		if (usb_rx_pid != 0 && !pthread_equal(usb_rx_pid, self)) {
			pthread_join(usb_rx_pid, NULL);
		}
		if (usb_rx_xfer != NULL) {
			libusb_free_transfer(usb_rx_xfer);
		}
		if (usb_handle != NULL) {
			libusb_release_interface(usb_handle, usb_interface);
			libusb_close(usb_handle);
		}
		libusb_exit(usb_ctx);
		free(usb_rx_data);
		usb_rx_data = NULL;
		usb_rx_xfer = NULL;
		usb_handle = NULL;
		usb_ctx = NULL;
		usb_rx_pid = 0;
		usb_initialized = 0;
	}
}
