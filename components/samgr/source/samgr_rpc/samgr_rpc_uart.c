#include "samgr_rpc_internal.h"

#if defined(SAMGR_RPC_UART)
#ifndef SAMGR_RPC_UART_DEVICE
#define SAMGR_RPC_UART_DEVICE "/dev/ttyUSB0"
#endif

static int SamgrRpcUartEnsureOpen(SamgrRpcConnection *connection)
{
	while (SamgrRpcIsRunning()) {
		SAMGR_RPC_SRV_LOG("uart", "try open device: %s", SAMGR_RPC_UART_DEVICE);
		SamgrRpcFd fd = open(SAMGR_RPC_UART_DEVICE, O_RDWR);
		if (fd >= 0) {
			connection->fd = fd;
			SAMGR_RPC_SRV_LOG("uart", "open success fd=%d", fd);
			return 0;
		}
		SAMGR_RPC_SRV_LOG("uart", "open failed errno=%d, retry", errno);
		usleep(200 * 1000);
	}
	return -1;
}

static int SamgrRpcUartRead(SamgrRpcConnection *connection, void *buf, size_t nbytes)
{
	int ret = read(connection->fd, buf, nbytes);
#if SAMGR_RPC_SERVER_DEBUG
	if (ret > 0) {
		int dump = ret > 16 ? 16 : ret;
		SAMGR_RPC_SRV_LOG_RAW("[%llu ms][samgr][uart] read bytes=%d data=", SamgrRpcNowMs(), ret);
		for (int i = 0; i < dump; ++i) {
			SAMGR_RPC_SRV_LOG_RAW("%02X ", ((unsigned char *)buf)[i]);
		}
		if (ret > dump) {
			SAMGR_RPC_SRV_LOG_RAW("...");
		}
		SAMGR_RPC_SRV_LOG_RAW("\n");
	} else {
		SAMGR_RPC_SRV_LOG("uart", "read ret=%d errno=%d", ret, errno);
	}
#endif
	return ret;
}

static int SamgrRpcUartWrite(SamgrRpcConnection *connection, const void *buf, size_t nbytes)
{
	int ret = write(connection->fd, buf, nbytes);
#if SAMGR_RPC_SERVER_DEBUG
	int dump = (int)(nbytes > 16 ? 16 : nbytes);
	SAMGR_RPC_SRV_LOG_RAW("[%llu ms][samgr][uart] write req=%zu ret=%d data=", SamgrRpcNowMs(), nbytes, ret);
	for (int i = 0; i < dump; ++i) {
		SAMGR_RPC_SRV_LOG_RAW("%02X ", ((const unsigned char *)buf)[i]);
	}
	if (nbytes > (size_t)dump) {
		SAMGR_RPC_SRV_LOG_RAW("...");
	}
	SAMGR_RPC_SRV_LOG_RAW(" errno=%d\n", errno);
#endif
	return ret;
}

static void SamgrRpcUartClose(SamgrRpcConnection *connection)
{
	SAMGR_RPC_SRV_LOG("uart", "close fd=%d", connection->fd);
	close(connection->fd);
}

static void SamgrRpcUartHandleConnected(SamgrRpcConnection *connection)
{
	if (connection->reconnectPending) {
		SAMGR_RPC_SRV_LOG("uart", "rpc connected: %s", SAMGR_RPC_UART_DEVICE);
		connection->reconnectPending = 0;
	}
}

static int SamgrRpcUartHandleDisconnect(SamgrRpcConnection *connection)
{
	SamgrRpcConnectionClose(connection);
	if (!connection->reconnectPending)
		SAMGR_RPC_SRV_LOG("uart", "rpc disconnected, wait reconnect: %s", SAMGR_RPC_UART_DEVICE);
	connection->reconnectPending = 1;
	return 1;
}

static const SamgrRpcBackendOps g_uartOps = {
	.ensure_open = SamgrRpcUartEnsureOpen,
	.read = SamgrRpcUartRead,
	.write = SamgrRpcUartWrite,
	.close = SamgrRpcUartClose,
	.handle_connected = SamgrRpcUartHandleConnected,
	.handle_disconnect = SamgrRpcUartHandleDisconnect,
};

static SamgrRpcConnection g_uartConnection = {
	.name = "uart",
	.fd = SAMGR_RPC_INVALID_FD,
	.reconnectPending = 1,
	.lock = PTHREAD_MUTEX_INITIALIZER,
	.ops = &g_uartOps,
};

int SamgrRpcInitUartBackend(void)
{
	if (SamgrRpcInitConnection(&g_uartConnection) < 0)
		return 0;

	SAMGR_RPC_SRV_LOG("uart", "init backend device=%s", SAMGR_RPC_UART_DEVICE);
	g_uartConnection.fd = open(SAMGR_RPC_UART_DEVICE, O_RDWR);
	if (g_uartConnection.fd >= 0) {
		g_uartConnection.reconnectPending = 0;
		SAMGR_RPC_SRV_LOG("uart", "rpc connected: %s", SAMGR_RPC_UART_DEVICE);
	} else {
		SAMGR_RPC_SRV_LOG("uart", "initial open failed errno=%d", errno);
	}

	SamgrRpcLaunchThread(SamgrRpcCommunicationBackendTask, &g_uartConnection);
	return 1;
}
#endif
