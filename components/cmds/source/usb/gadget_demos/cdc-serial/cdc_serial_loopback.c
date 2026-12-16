/*
 * cdc-serial/cdc_serial_loopback.c - Composite Manager CDC ACM-only binary
 * loopback
 *
 * Command:
 *   g_cdc_serial [-p <USB port>] [-r] [-q] [-s] [-h]
 */

#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <stdbool.h>
#include <string.h>
#include <getopt.h>
#include <fcntl.h>
#include <unistd.h>
#include <errno.h>
#include <poll.h>
#include <pthread.h>

#include <linux/usb/cdc.h>
#include <hcuapi/sys-blocking-notify.h>
#include <kernel/lib/console.h>
#include <kernel/drivers/hcusb.h>
#include <kernel/drivers/hcusb_gadget_composite.h>
#include <kernel/module.h>
#include <kernel/notify.h>

#define CDC_SERIAL_USB_PORT_DEFAULT          USB_PORT_0
#define CDC_SERIAL_VID                       0xABCD
#define CDC_SERIAL_PID                       0x0007
#define CDC_SERIAL_MANUFACTURER              "HiChip"
#define CDC_SERIAL_PRODUCT                   "HC Composite CDC Serial Loopback"
#define CDC_SERIAL_SERIAL                    "CM-ACM-LOOPBACK-0001"
#define CDC_SERIAL_CONFIG_LABEL              "Composite CDC Serial Config"
#define CDC_SERIAL_CONFIG_ATTRIBUTES         USB_CONFIG_ATT_ONE
#define CDC_SERIAL_CONFIG_MAX_POWER_MA       250U

#define CDC_SERIAL_ACM_FUNCTION_NAME         "CDC ACM Loopback"
#define CDC_SERIAL_ACM_CONTROL_NAME          "CDC Abstract Control Model (ACM)"
#define CDC_SERIAL_ACM_DATA_NAME             "CDC ACM Data"
#define CDC_SERIAL_ACM_BAUD_RATE             115200U
#define CDC_SERIAL_ACM_STOP_BITS             USB_CDC_1_STOP_BITS
#define CDC_SERIAL_ACM_PARITY                USB_CDC_NO_PARITY
#define CDC_SERIAL_ACM_DATA_BITS             8U
#define CDC_SERIAL_ACM_RX_BUFFER_SIZE        4096U
#define CDC_SERIAL_ACM_TX_BUFFER_SIZE        4096U
#define CDC_SERIAL_ACM_RX_REQUEST_COUNT      16U
#define CDC_SERIAL_ACM_TX_REQUEST_COUNT      16U
#define CDC_SERIAL_ACM_NOTIFY_INTERVAL_MS    32U

#define CDC_SERIAL_DEVICE_PATH               "/dev/ttyGS0"
#define CDC_SERIAL_IO_BUFFER_SIZE            4096U
#define CDC_SERIAL_LOOPBACK_QUEUE_SIZE       (1024U * 1024U)
#define CDC_SERIAL_POLL_TIMEOUT_MS           100
#define CDC_SERIAL_RECONNECT_WAIT_US         (50U * 1000U)
#define CDC_SERIAL_THREAD_STACK_SIZE         (16U * 1024U)
#define CDC_SERIAL_LINK_MANAGER_WAIT_US      (20U * 1000U)
#define CDC_SERIAL_REGRESSION_PAYLOAD_SIZE   (64U * 1024U)

static const struct hcusb_acm_cfg g_acm_cfg = {
	.function_name = CDC_SERIAL_ACM_FUNCTION_NAME,
	.control_interface_name = CDC_SERIAL_ACM_CONTROL_NAME,
	.data_interface_name = CDC_SERIAL_ACM_DATA_NAME,
	.port_num = HCUSB_ACM_PORT_AUTO,
	.initial_line_coding = {
		.baud_rate = CDC_SERIAL_ACM_BAUD_RATE,
		.stop_bits = CDC_SERIAL_ACM_STOP_BITS,
		.parity = CDC_SERIAL_ACM_PARITY,
		.data_bits = CDC_SERIAL_ACM_DATA_BITS,
	},
	.rx_buffer_size = CDC_SERIAL_ACM_RX_BUFFER_SIZE,
	.tx_buffer_size = CDC_SERIAL_ACM_TX_BUFFER_SIZE,
	.rx_request_count = CDC_SERIAL_ACM_RX_REQUEST_COUNT,
	.tx_request_count = CDC_SERIAL_ACM_TX_REQUEST_COUNT,
	.notify_interval_ms = CDC_SERIAL_ACM_NOTIFY_INTERVAL_MS,
};

static struct hcusb_composite_gadget g_gadget;
static int g_active_usb_port = -1;
static const char *g_active_udc_name;
static int g_acm_fd = -1;
static volatile bool g_loopback_stop;
static pthread_t g_rx_tid;
static pthread_t g_tx_tid;
static bool g_rx_tid_valid;
static bool g_tx_tid_valid;
static bool g_composite_active;
static bool g_running;
static bool g_driver_regression;
static bool g_link_attached;
static volatile bool g_link_manager_stop;
static pthread_t g_link_manager_tid;
static bool g_link_manager_tid_valid;
static pthread_t g_regression_tid;
static bool g_regression_tid_valid;
static uint64_t g_rx_bytes;
static uint64_t g_tx_bytes;
static uint32_t g_io_errors;
static uint32_t g_disconnects;
static uint8_t *g_loopback_queue;
static size_t g_queue_head;
static size_t g_queue_tail;
static size_t g_queue_count;
static size_t g_queue_high_watermark;
static uint64_t g_queue_full_waits;
static uint64_t g_queue_empty_waits;
static size_t g_last_queue_current;
static size_t g_last_queue_high_watermark;
static uint64_t g_last_queue_full_waits;
static uint64_t g_last_queue_empty_waits;
static bool g_last_queue_snapshot_valid;
static uint32_t g_link_connects;
static uint32_t g_link_disconnects;
static pthread_mutex_t g_queue_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t g_queue_not_empty = PTHREAD_COND_INITIALIZER;
static pthread_cond_t g_queue_not_full = PTHREAD_COND_INITIALIZER;

enum cdc_serial_link_event {
	CDC_SERIAL_LINK_EVENT_NONE,
	CDC_SERIAL_LINK_EVENT_CONNECT,
	CDC_SERIAL_LINK_EVENT_DISCONNECT,
};

/*
 * The USB gadget notifier runs in the MUSB connect workqueue.  It must only
 * record an event: opening /dev/ttyGS0, joining workers and freeing the FIFO
 * are all performed by the link manager thread below.
 */
static volatile enum cdc_serial_link_event g_link_event;
static volatile uint32_t g_link_event_seq;

static void cdc_serial_mark_disconnected(bool *disconnected, short revents)
{
	if (*disconnected)
		return;

	*disconnected = true;
	g_disconnects++;
	printf("g_cdc_serial: host disconnected, waiting for reconnect"
	       " (revents=0x%x)\n", revents);
}

static int cdc_serial_wait_writable(bool *disconnected)
{
	struct pollfd pfd = {
		.fd = g_acm_fd,
		.events = POLLOUT | POLLWRNORM | POLLERR | POLLHUP,
	};
	int ret;

	ret = poll(&pfd, 1, CDC_SERIAL_POLL_TIMEOUT_MS);
	if (ret < 0) {
		if (errno == EINTR)
			return 0;
		g_io_errors++;
		printf("g_cdc_serial: POLLOUT wait failed, errno=%d\n", errno);
		return -errno;
	}
	if (ret == 0)
		return 0;
	if (pfd.revents & (POLLERR | POLLHUP)) {
		cdc_serial_mark_disconnected(disconnected, pfd.revents);
		usleep(CDC_SERIAL_RECONNECT_WAIT_US);
		return 0;
	}
	if (pfd.revents & (POLLOUT | POLLWRNORM))
		*disconnected = false;

	return 0;
}

static int cdc_serial_write_all(const uint8_t *buf, size_t len,
			   bool *disconnected)
{
	size_t offset = 0;

	while (!g_loopback_stop && offset < len) {
		ssize_t written = write(g_acm_fd, buf + offset, len - offset);

		if (written > 0) {
			offset += (size_t)written;
			g_tx_bytes += (uint64_t)written;
			*disconnected = false;
			continue;
		}
		if (written < 0 && errno == EINTR)
			continue;
		if (written < 0 && errno != EAGAIN) {
			g_io_errors++;
			cdc_serial_mark_disconnected(disconnected, POLLERR);
			usleep(CDC_SERIAL_RECONNECT_WAIT_US);
			continue;
		}

		if (cdc_serial_wait_writable(disconnected) < 0)
			usleep(CDC_SERIAL_RECONNECT_WAIT_US);
	}

	return g_loopback_stop ? -ECANCELED : 0;
}

static int cdc_serial_queue_put(const uint8_t *buf, size_t len)
{
	size_t offset = 0;

	while (!g_loopback_stop && offset < len) {
		size_t space;
		size_t chunk;

		pthread_mutex_lock(&g_queue_lock);
		if (!g_loopback_stop &&
		    g_queue_count == CDC_SERIAL_LOOPBACK_QUEUE_SIZE) {
			g_queue_full_waits++;
			while (!g_loopback_stop &&
			       g_queue_count == CDC_SERIAL_LOOPBACK_QUEUE_SIZE)
			pthread_cond_wait(&g_queue_not_full, &g_queue_lock);
		}
		if (g_loopback_stop) {
			pthread_mutex_unlock(&g_queue_lock);
			return -ECANCELED;
		}
		space = CDC_SERIAL_LOOPBACK_QUEUE_SIZE - g_queue_count;
		chunk = len - offset;
		if (chunk > space)
			chunk = space;
		if (chunk > CDC_SERIAL_LOOPBACK_QUEUE_SIZE - g_queue_tail)
			chunk = CDC_SERIAL_LOOPBACK_QUEUE_SIZE - g_queue_tail;
		memcpy(g_loopback_queue + g_queue_tail, buf + offset, chunk);
		g_queue_tail = (g_queue_tail + chunk) % CDC_SERIAL_LOOPBACK_QUEUE_SIZE;
		g_queue_count += chunk;
		if (g_queue_count > g_queue_high_watermark)
			g_queue_high_watermark = g_queue_count;
		pthread_cond_signal(&g_queue_not_empty);
		pthread_mutex_unlock(&g_queue_lock);
		offset += chunk;
	}
	return g_loopback_stop ? -ECANCELED : 0;
}

static size_t cdc_serial_queue_get(uint8_t *buf, size_t max_len)
{
	size_t chunk;

	pthread_mutex_lock(&g_queue_lock);
	if (!g_loopback_stop && g_queue_count == 0) {
		g_queue_empty_waits++;
		while (!g_loopback_stop && g_queue_count == 0)
		pthread_cond_wait(&g_queue_not_empty, &g_queue_lock);
	}
	if (g_queue_count == 0) {
		pthread_mutex_unlock(&g_queue_lock);
		return 0;
	}
	chunk = g_queue_count;
	if (chunk > max_len)
		chunk = max_len;
	if (chunk > CDC_SERIAL_LOOPBACK_QUEUE_SIZE - g_queue_head)
		chunk = CDC_SERIAL_LOOPBACK_QUEUE_SIZE - g_queue_head;
	memcpy(buf, g_loopback_queue + g_queue_head, chunk);
	g_queue_head = (g_queue_head + chunk) % CDC_SERIAL_LOOPBACK_QUEUE_SIZE;
	g_queue_count -= chunk;
	pthread_cond_signal(&g_queue_not_full);
	pthread_mutex_unlock(&g_queue_lock);
	return chunk;
}

static int cdc_serial_queue_alloc(void)
{
	g_loopback_queue = malloc(CDC_SERIAL_LOOPBACK_QUEUE_SIZE);
	if (!g_loopback_queue)
		return -ENOMEM;

	return 0;
}

static void cdc_serial_queue_free(void)
{
	free(g_loopback_queue);
	g_loopback_queue = NULL;
	g_queue_head = 0;
	g_queue_tail = 0;
	g_queue_count = 0;
	g_queue_high_watermark = 0;
	g_queue_full_waits = 0;
	g_queue_empty_waits = 0;
}

static void *cdc_serial_rx_thread(void *arg)
{
	uint8_t buf[CDC_SERIAL_IO_BUFFER_SIZE];
	bool disconnected = false;

	(void)arg;
	printf("g_cdc_serial: RX loopback ready on %s\n", CDC_SERIAL_DEVICE_PATH);

	while (!g_loopback_stop) {
		struct pollfd pfd = {
			.fd = g_acm_fd,
			.events = POLLIN | POLLRDNORM | POLLERR | POLLHUP,
		};
		int ret = poll(&pfd, 1, CDC_SERIAL_POLL_TIMEOUT_MS);

		if (ret < 0) {
			if (errno == EINTR)
				continue;
			g_io_errors++;
			printf("g_cdc_serial: POLLIN wait failed, errno=%d\n", errno);
			usleep(CDC_SERIAL_RECONNECT_WAIT_US);
			continue;
		}
		if (ret == 0)
			continue;

		if (pfd.revents & (POLLIN | POLLRDNORM)) {
			ssize_t received = read(g_acm_fd, buf, sizeof(buf));

			if (received > 0) {
				g_rx_bytes += (uint64_t)received;
				disconnected = false;
				(void)cdc_serial_queue_put(buf, (size_t)received);
			} else if (received < 0 && errno != EINTR && errno != EAGAIN) {
				g_io_errors++;
				cdc_serial_mark_disconnected(&disconnected, POLLERR);
				usleep(CDC_SERIAL_RECONNECT_WAIT_US);
			}
		}

		if (pfd.revents & (POLLERR | POLLHUP)) {
			cdc_serial_mark_disconnected(&disconnected, pfd.revents);
			usleep(CDC_SERIAL_RECONNECT_WAIT_US);
		}
	}

	printf("g_cdc_serial: RX loopback thread exited\n");
	return NULL;
}

static void *cdc_serial_tx_thread(void *arg)
{
	uint8_t buf[CDC_SERIAL_IO_BUFFER_SIZE];
	bool disconnected = false;

	(void)arg;
	printf("g_cdc_serial: TX loopback ready on %s\n", CDC_SERIAL_DEVICE_PATH);
	while (!g_loopback_stop) {
		size_t len = cdc_serial_queue_get(buf, sizeof(buf));
		if (len)
			(void)cdc_serial_write_all(buf, len, &disconnected);
	}
	printf("g_cdc_serial: TX loopback thread exited\n");
	return NULL;
}

static int cdc_serial_start_loopback_threads(void)
{
	pthread_attr_t attr;
	int ret;

	ret = pthread_attr_init(&attr);
	if (ret)
		return ret;

	ret = pthread_attr_setstacksize(&attr, CDC_SERIAL_THREAD_STACK_SIZE);
	if (!ret)
		ret = pthread_create(&g_tx_tid, &attr, cdc_serial_tx_thread, NULL);
	if (!ret) {
		g_tx_tid_valid = true;
		ret = pthread_create(&g_rx_tid, &attr, cdc_serial_rx_thread, NULL);
		if (!ret)
			g_rx_tid_valid = true;
	}
	pthread_attr_destroy(&attr);
	return ret;
}

static uint8_t cdc_serial_regression_payload_byte(size_t offset)
{
	if (offset == 0)
		return 0;
	return (uint8_t)((offset * 73U + CDC_SERIAL_REGRESSION_PAYLOAD_SIZE) & 0xffU);
}

static void *cdc_serial_driver_regression_thread(void *arg)
{
	uint8_t buf[CDC_SERIAL_IO_BUFFER_SIZE];
	size_t received_total = 0;
	bool empty_read_ok = false;

	(void)arg;
	if (read(g_acm_fd, buf, sizeof(buf)) < 0 && errno == EAGAIN)
		empty_read_ok = true;
	printf("g_cdc_serial: regression empty nonblocking read: %s\n",
	       empty_read_ok ? "PASS (-EAGAIN)" : "FAIL");
	if (!empty_read_ok)
		return NULL;

	printf("g_cdc_serial: regression waiting for %u deterministic bytes\n",
	       (unsigned)CDC_SERIAL_REGRESSION_PAYLOAD_SIZE);
	while (!g_loopback_stop && received_total < CDC_SERIAL_REGRESSION_PAYLOAD_SIZE) {
		struct pollfd pfd = {
			.fd = g_acm_fd,
			.events = POLLIN | POLLRDNORM | POLLERR | POLLHUP,
		};
		int ret = poll(&pfd, 1, CDC_SERIAL_POLL_TIMEOUT_MS);

		if (ret <= 0)
			continue;
		if (pfd.revents & (POLLERR | POLLHUP))
			break;
		if (pfd.revents & (POLLIN | POLLRDNORM)) {
			ssize_t received = read(g_acm_fd, buf, sizeof(buf));
			size_t i;

			if (received < 0 && (errno == EAGAIN || errno == EINTR))
				continue;
			if (received <= 0)
				break;
			for (i = 0; i < (size_t)received; i++) {
				if (buf[i] != cdc_serial_regression_payload_byte(received_total + i)) {
					printf("g_cdc_serial: regression FAIL at byte %u: "
					       "expected=0x%02x got=0x%02x\n",
					       (unsigned)(received_total + i),
					       cdc_serial_regression_payload_byte(received_total + i),
					       buf[i]);
					return NULL;
				}
			}
			received_total += (size_t)received;
		}
	}

	if (!g_loopback_stop && received_total == CDC_SERIAL_REGRESSION_PAYLOAD_SIZE)
		printf("g_cdc_serial: regression PASS: received %u bytes, "
		       "continued beyond 1024 bytes\n",
		       (unsigned)CDC_SERIAL_REGRESSION_PAYLOAD_SIZE);
	else if (!g_loopback_stop)
		printf("g_cdc_serial: regression FAIL: received %u/%u bytes\n",
		       (unsigned)received_total,
		       (unsigned)CDC_SERIAL_REGRESSION_PAYLOAD_SIZE);
	return NULL;
}

static int cdc_serial_run_driver_regression(void)
{
	pthread_attr_t attr;
	int ret;

	ret = pthread_attr_init(&attr);
	if (ret)
		return ret;
	ret = pthread_attr_setstacksize(&attr, CDC_SERIAL_THREAD_STACK_SIZE);
	if (!ret)
		ret = pthread_create(&g_regression_tid, &attr,
				     cdc_serial_driver_regression_thread, NULL);
	pthread_attr_destroy(&attr);
	if (!ret)
		g_regression_tid_valid = true;
	return ret;
}

static void cdc_serial_stop_loopback_threads(void)
{
	g_loopback_stop = true;
	pthread_mutex_lock(&g_queue_lock);
	pthread_cond_broadcast(&g_queue_not_empty);
	pthread_cond_broadcast(&g_queue_not_full);
	pthread_mutex_unlock(&g_queue_lock);
	if (g_rx_tid_valid) {
		pthread_join(g_rx_tid, NULL);
		g_rx_tid_valid = false;
	}
	if (g_tx_tid_valid) {
		pthread_join(g_tx_tid, NULL);
		g_tx_tid_valid = false;
	}
	if (g_regression_tid_valid) {
		pthread_join(g_regression_tid, NULL);
		g_regression_tid_valid = false;
	}
}

static void cdc_serial_snapshot_queue(void)
{
	pthread_mutex_lock(&g_queue_lock);
	g_last_queue_current = g_queue_count;
	g_last_queue_high_watermark = g_queue_high_watermark;
	g_last_queue_full_waits = g_queue_full_waits;
	g_last_queue_empty_waits = g_queue_empty_waits;
	g_last_queue_snapshot_valid = true;
	pthread_mutex_unlock(&g_queue_lock);
}

static int cdc_serial_link_attach(void)
{
	int ret;

	if (!g_running || !g_composite_active || g_link_attached)
		return 0;

	g_loopback_stop = false;
	ret = cdc_serial_queue_alloc();
	if (ret) {
		printf("g_cdc_serial: malloc(%u) for loopback queue failed\n",
		       (unsigned)CDC_SERIAL_LOOPBACK_QUEUE_SIZE);
		return ret;
	}

	g_acm_fd = open(CDC_SERIAL_DEVICE_PATH, O_RDWR | O_NONBLOCK);
	if (g_acm_fd < 0) {
		ret = -errno;
		printf("g_cdc_serial: open(%s) failed, errno=%d\n",
		       CDC_SERIAL_DEVICE_PATH, errno);
		cdc_serial_queue_free();
		return ret;
	}

	if (g_driver_regression)
		ret = cdc_serial_run_driver_regression();
	else
		ret = cdc_serial_start_loopback_threads();
	if (ret) {
		printf("g_cdc_serial: worker pthread_create failed: %d\n", ret);
		cdc_serial_stop_loopback_threads();
		close(g_acm_fd);
		g_acm_fd = -1;
		cdc_serial_queue_free();
		return -ret;
	}

	g_link_attached = true;
	g_link_connects++;
	printf("g_cdc_serial: USB connected; %s attached\n",
	       g_driver_regression ? "regression worker" : "loopback");
	return 0;
}

static void cdc_serial_link_detach(void)
{
	if (!g_link_attached && g_acm_fd < 0 && !g_loopback_queue)
		return;

	cdc_serial_stop_loopback_threads();
	if (g_loopback_queue)
		cdc_serial_snapshot_queue();
	if (g_acm_fd >= 0) {
		close(g_acm_fd);
		g_acm_fd = -1;
	}
	cdc_serial_queue_free();
	if (g_link_attached)
		g_link_disconnects++;
	g_link_attached = false;
	printf("g_cdc_serial: USB disconnected; loopback detached\n");
}

static void *cdc_serial_link_manager_thread(void *arg)
{
	uint32_t seen_seq = 0;

	(void)arg;
	while (!g_link_manager_stop) {
		uint32_t event_seq = g_link_event_seq;

		if (event_seq != seen_seq) {
			enum cdc_serial_link_event event = g_link_event;

			seen_seq = event_seq;
			if (event == CDC_SERIAL_LINK_EVENT_CONNECT)
				(void)cdc_serial_link_attach();
			else if (event == CDC_SERIAL_LINK_EVENT_DISCONNECT)
				cdc_serial_link_detach();
		}
		usleep(CDC_SERIAL_LINK_MANAGER_WAIT_US);
	}

	cdc_serial_link_detach();
	return NULL;
}

static int cdc_serial_start_link_manager(void)
{
	pthread_attr_t attr;
	int ret;

	ret = pthread_attr_init(&attr);
	if (ret)
		return ret;
	ret = pthread_attr_setstacksize(&attr, CDC_SERIAL_THREAD_STACK_SIZE);
	if (!ret)
		ret = pthread_create(&g_link_manager_tid, &attr,
				     cdc_serial_link_manager_thread, NULL);
	pthread_attr_destroy(&attr);
	if (!ret)
		g_link_manager_tid_valid = true;
	return ret;
}

static int cdc_serial_gadget_notify(struct notifier_block *nb,
				unsigned long action, void *param)
{
	const char *udc_name = param;

	(void)nb;
	if (!g_composite_active)
		return NOTIFY_DONE;
	if (udc_name && g_active_udc_name && strcmp(udc_name, g_active_udc_name))
		return NOTIFY_DONE;

	if (action == USB_GADGET_NOTIFY_CONNECT)
		g_link_event = CDC_SERIAL_LINK_EVENT_CONNECT;
	else if (action == USB_GADGET_NOTIFY_DISCONNECT)
		g_link_event = CDC_SERIAL_LINK_EVENT_DISCONNECT;
	else
		return NOTIFY_DONE;

	g_link_event_seq++;
	return NOTIFY_OK;
}

static struct notifier_block g_cdc_serial_gadget_notifier = {
	.notifier_call = cdc_serial_gadget_notify,
};

static int cdc_serial_notify_init(void)
{
	sys_register_notify(&g_cdc_serial_gadget_notifier);
	return 0;
}
module_others(cdc_serial_notify, cdc_serial_notify_init, NULL, 0);

static void cdc_serial_fill_gadget(void)
{
	memset(&g_gadget, 0, sizeof(g_gadget));
	g_gadget.idVendor = CDC_SERIAL_VID;
	g_gadget.idProduct = CDC_SERIAL_PID;
	g_gadget.manufacturer = CDC_SERIAL_MANUFACTURER;
	g_gadget.product = CDC_SERIAL_PRODUCT;
	g_gadget.serial = CDC_SERIAL_SERIAL;
	g_gadget.config_label = CDC_SERIAL_CONFIG_LABEL;
	g_gadget.config_bmAttributes = CDC_SERIAL_CONFIG_ATTRIBUTES;
	g_gadget.config_max_power_ma = CDC_SERIAL_CONFIG_MAX_POWER_MA;
	g_gadget.functions[0].type = &hcusb_func_acm;
	g_gadget.functions[0].cfg = &g_acm_cfg;
	g_gadget.num_functions = 1;
}

static int cdc_serial_cleanup(void)
{
	int port = g_active_usb_port;
	int mode_ret = 0;

	g_link_manager_stop = true;
	if (g_link_manager_tid_valid) {
		pthread_join(g_link_manager_tid, NULL);
		g_link_manager_tid_valid = false;
	}
	cdc_serial_link_detach();

	if (g_composite_active) {
		hcusb_composite_deinit(&g_gadget);
		g_composite_active = false;
	}

	if (port >= 0)
		mode_ret = hcusb_set_mode((uint8_t)port, MUSB_HOST);

	g_active_usb_port = -1;
	g_active_udc_name = NULL;
	g_link_event = CDC_SERIAL_LINK_EVENT_NONE;
	g_driver_regression = false;
	g_running = false;
	return mode_ret;
}

static void cdc_serial_print_counters(void)
{
	printf("g_cdc_serial: counters rx=%llu tx=%llu errors=%u disconnects=%u\n",
	       (unsigned long long)g_rx_bytes,
	       (unsigned long long)g_tx_bytes,
	       (unsigned)g_io_errors, (unsigned)g_disconnects);
}

static void cdc_serial_print_queue_stats_and_reset(void)
{
	size_t current;
	size_t high_watermark;
	uint64_t full_waits;
	uint64_t empty_waits;
	bool link_attached = g_link_attached;

	pthread_mutex_lock(&g_queue_lock);
	if (link_attached) {
		current = g_queue_count;
		high_watermark = g_queue_high_watermark;
		full_waits = g_queue_full_waits;
		empty_waits = g_queue_empty_waits;
		g_queue_high_watermark = g_queue_count;
		g_queue_full_waits = 0;
		g_queue_empty_waits = 0;
	} else if (g_last_queue_snapshot_valid) {
		current = g_last_queue_current;
		high_watermark = g_last_queue_high_watermark;
		full_waits = g_last_queue_full_waits;
		empty_waits = g_last_queue_empty_waits;
		g_last_queue_high_watermark = g_last_queue_current;
		g_last_queue_full_waits = 0;
		g_last_queue_empty_waits = 0;
	} else {
		current = 0;
		high_watermark = 0;
		full_waits = 0;
		empty_waits = 0;
	}
	pthread_mutex_unlock(&g_queue_lock);

	printf("g_cdc_serial: configured=%u link=%s connects=%u disconnects=%u; "
	       "queue current=%u/%u (%u%%) high=%u (%u%%) "
	       "full_waits=%llu empty_waits=%llu; statistics reset\n",
	       (unsigned)g_composite_active,
	       link_attached ? "connected" : "disconnected",
	       (unsigned)g_link_connects, (unsigned)g_link_disconnects,
	       (unsigned)current, (unsigned)CDC_SERIAL_LOOPBACK_QUEUE_SIZE,
	       (unsigned)(current * 100U / CDC_SERIAL_LOOPBACK_QUEUE_SIZE),
	       (unsigned)high_watermark,
	       (unsigned)(high_watermark * 100U / CDC_SERIAL_LOOPBACK_QUEUE_SIZE),
	       (unsigned long long)full_waits,
	       (unsigned long long)empty_waits);
}

static void cdc_serial_help(void)
{
	printf("g_cdc_serial: Composite Manager CDC ACM binary loopback\n");
	printf("  Usage: g_cdc_serial [-p <USB port>] [-r] [-q] [-s] [-h]\n");
	printf("  -p <USB port>  controller port (default %d)\n",
	       CDC_SERIAL_USB_PORT_DEFAULT);
	printf("  -s             stop, close %s, deinit and return to host\n",
	       CDC_SERIAL_DEVICE_PATH);
	printf("  -r             run the 64 KiB nonblocking-read driver regression\n");
	printf("  -q             show queue watermarks and reset their statistics\n");
	printf("  -h             show this help\n");
}

static int cdc_serial_parse_port(const char *text, int *port)
{
	char *end;
	long value;

	errno = 0;
	value = strtol(text, &end, 10);
	if (errno || end == text || *end != '\0' || value < 0 || value > UINT8_MAX)
		return -EINVAL;

	*port = (int)value;
	return 0;
}

static int cdc_serial_setup(int argc, char **argv)
{
	const char *udc_name;
	int requested_port = CDC_SERIAL_USB_PORT_DEFAULT;
	bool stop = false;
	bool query = false;
	bool regression = false;
	bool help = false;
	bool port_seen = false;
	int ch;
	int ret;

	opterr = 0;
	optind = 0;
	while ((ch = getopt(argc, argv, "p:srqh")) != -1) {
		switch (ch) {
		case 'p':
			if (port_seen || cdc_serial_parse_port(optarg, &requested_port)) {
				printf("g_cdc_serial: invalid or repeated USB port '%s'\n",
				       optarg);
				return -EINVAL;
			}
			port_seen = true;
			break;
		case 's':
			stop = true;
			break;
		case 'r':
			regression = true;
			break;
		case 'q':
			query = true;
			break;
		case 'h':
			help = true;
			break;
		default:
			cdc_serial_help();
			return -EINVAL;
		}
	}

	if (optind != argc) {
		cdc_serial_help();
		return -EINVAL;
	}
	if (help) {
		cdc_serial_help();
		return 0;
	}
	if (query) {
		if (stop || regression || port_seen) {
			cdc_serial_help();
			return -EINVAL;
		}
		if (!g_running) {
			printf("g_cdc_serial: not running\n");
			return -ENODEV;
		}
		cdc_serial_print_queue_stats_and_reset();
		return 0;
	}
	if (stop) {
		if (regression) {
			cdc_serial_help();
			return -EINVAL;
		}
		if (!g_running && !g_composite_active && g_acm_fd < 0 &&
		    !g_rx_tid_valid && !g_tx_tid_valid) {
			printf("g_cdc_serial: not running\n");
			cdc_serial_print_counters();
			return 0;
		}
		printf("g_cdc_serial: stopping...\n");
		ret = cdc_serial_cleanup();
		cdc_serial_print_counters();
		if (ret) {
			printf("g_cdc_serial: failed to return USB port to host: %d\n",
			       ret);
			return ret;
		}
		printf("g_cdc_serial: stopped\n");
		return 0;
	}

	udc_name = get_udc_name((uint8_t)requested_port);
	if (!udc_name) {
		printf("g_cdc_serial: invalid USB port %d\n", requested_port);
		return -EINVAL;
	}
	if (g_running || g_composite_active || g_acm_fd >= 0 ||
	    g_rx_tid_valid || g_tx_tid_valid || g_link_manager_tid_valid) {
		printf("g_cdc_serial: already running; use 'g_cdc_serial -s' first\n");
		return -EBUSY;
	}

	g_rx_bytes = 0;
	g_tx_bytes = 0;
	g_io_errors = 0;
	g_disconnects = 0;
	g_loopback_stop = false;
	g_queue_head = 0;
	g_queue_tail = 0;
	g_queue_count = 0;
	g_queue_high_watermark = 0;
	g_queue_full_waits = 0;
	g_queue_empty_waits = 0;
	g_last_queue_current = 0;
	g_last_queue_high_watermark = 0;
	g_last_queue_full_waits = 0;
	g_last_queue_empty_waits = 0;
	g_last_queue_snapshot_valid = false;
	g_link_connects = 0;
	g_link_disconnects = 0;
	g_link_attached = false;
	g_link_event = CDC_SERIAL_LINK_EVENT_NONE;
	g_link_event_seq = 0;
	g_link_manager_stop = false;
	g_driver_regression = regression;
	g_active_usb_port = requested_port;
	g_active_udc_name = udc_name;
	cdc_serial_fill_gadget();

	printf("g_cdc_serial: starting ACM-only gadget on %s...\n", udc_name);
	ret = hcusb_composite_init(udc_name, &g_gadget);
	if (ret) {
		printf("g_cdc_serial: hcusb_composite_init failed: %d\n", ret);
		(void)cdc_serial_cleanup();
		return ret;
	}
	g_composite_active = true;

	ret = hcusb_set_mode((uint8_t)requested_port, MUSB_PERIPHERAL);
	if (ret) {
		printf("g_cdc_serial: failed to set peripheral mode: %d\n", ret);
		(void)cdc_serial_cleanup();
		return ret;
	}

	/* The notifier may already have queued CONNECT when this starts. */
	g_running = true;
	ret = cdc_serial_start_link_manager();
	if (ret) {
		printf("g_cdc_serial: link manager pthread_create failed: %d\n", ret);
		(void)cdc_serial_cleanup();
		return -ret;
	}

	printf("g_cdc_serial: running%s: %04x:%04x, 115200/8N1, %s\n",
	       regression ? " regression" : "",
	       CDC_SERIAL_VID, CDC_SERIAL_PID, CDC_SERIAL_DEVICE_PATH);
	printf("g_cdc_serial: waiting for USB connect; use 'g_cdc_serial -s' to stop\n");
	return 0;
}

CONSOLE_CMD(g_cdc_serial, "usb", cdc_serial_setup, CONSOLE_CMD_MODE_SELF,
	    "Composite Manager CDC Serial gadget binary loopback")
