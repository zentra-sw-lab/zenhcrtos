#include "samgr_rpc_internal.h"
#ifdef __HCRTOS__
#include <kernel/drivers/hcusb.h>
#endif

#if defined(SAMGR_RPC_USB)
static int SamgrRpcUsbEnsureOpen(SamgrRpcConnection *connection)
{
	while (SamgrRpcIsRunning()) {
		SamgrRpcFd fd = open("/dev/winusb", O_RDWR);
		if (fd >= 0) {
			connection->fd = fd;
			return 0;
		}
		usleep(200 * 1000);
	}
	return -1;
}

static int SamgrRpcUsbRead(SamgrRpcConnection *connection, void *buf, size_t nbytes)
{
	return read(connection->fd, buf, nbytes);
}

static int SamgrRpcUsbWrite(SamgrRpcConnection *connection, const void *buf, size_t nbytes)
{
	return write(connection->fd, buf, nbytes);
}

static void SamgrRpcUsbClose(SamgrRpcConnection *connection)
{
	close(connection->fd);
}

static void SamgrRpcUsbHandleConnected(SamgrRpcConnection *connection)
{
	if (connection->reconnectPending) {
		printf("[samgr] usb rpc reconnected\n");
		connection->reconnectPending = 0;
	}
}

static int SamgrRpcUsbHandleDisconnect(SamgrRpcConnection *connection)
{
	SamgrRpcConnectionClose(connection);
	if (!connection->reconnectPending)
		printf("[samgr] usb rpc disconnected, wait reconnect\n");
	connection->reconnectPending = 1;
	return 1;
}

static const SamgrRpcBackendOps g_usbOps = {
	.ensure_open = SamgrRpcUsbEnsureOpen,
	.read = SamgrRpcUsbRead,
	.write = SamgrRpcUsbWrite,
	.close = SamgrRpcUsbClose,
	.handle_connected = SamgrRpcUsbHandleConnected,
	.handle_disconnect = SamgrRpcUsbHandleDisconnect,
};

static SamgrRpcConnection g_usbConnection = {
	.name = "usb",
	.fd = SAMGR_RPC_INVALID_FD,
	.lock = PTHREAD_MUTEX_INITIALIZER,
	.ops = &g_usbOps,
};

int SamgrRpcInitUsbBackend(void)
{
	if (SamgrRpcInitConnection(&g_usbConnection) < 0)
		return 0;

#ifdef __HCRTOS__
	hcusb_set_mode(SAMGR_RPC_USBPORT, MUSB_PERIPHERAL);
	hcusb_gadget_winusb_specified_init(get_udc_name(SAMGR_RPC_USBPORT));
#endif

	g_usbConnection.fd = open("/dev/winusb", O_RDWR);
	SamgrRpcLaunchThread(SamgrRpcCommunicationBackendTask, &g_usbConnection);
	return 1;
}
#endif
