#include "samgr_rpc_internal.h"

#if defined(SAMGR_RPC_SOCKET)
static SamgrRpcFd g_socketServerFd = SAMGR_RPC_INVALID_FD;

static int SamgrRpcSocketRead(SamgrRpcConnection *connection, void *buf, size_t nbytes)
{
	return recv(connection->fd, buf, nbytes, 0);
}

static int SamgrRpcSocketWrite(SamgrRpcConnection *connection, const void *buf, size_t nbytes)
{
	return send(connection->fd, buf, nbytes, 0);
}

static void SamgrRpcSocketClose(SamgrRpcConnection *connection)
{
#ifdef _WIN32
	closesocket(connection->fd);
#else
	close(connection->fd);
#endif
}

static const SamgrRpcBackendOps g_socketOps = {
	.ensure_open = NULL,
	.read = SamgrRpcSocketRead,
	.write = SamgrRpcSocketWrite,
	.close = SamgrRpcSocketClose,
	.handle_connected = NULL,
	.handle_disconnect = NULL,
};

static SamgrRpcConnection g_socketConnection = {
	.name = "socket",
	.fd = SAMGR_RPC_INVALID_FD,
	.lock = PTHREAD_MUTEX_INITIALIZER,
	.ops = &g_socketOps,
};

static void *SamgrRpcSocketAcceptTask(void *arg)
{
	SamgrRpcConnection *connection = (SamgrRpcConnection *)arg;
	struct sockaddr_in clientAddr;
	socklen_t clientAddrLen = sizeof(clientAddr);

	memset(&clientAddr, 0, sizeof(clientAddr));
	while (SamgrRpcIsRunning()) {
		SamgrRpcFd clientFd = accept(g_socketServerFd, (struct sockaddr *)&clientAddr, &clientAddrLen);
		if (clientFd < 0) {
			printf("[samgr] accept failed!\n");
			break;
		}
		if (connection->fd != SAMGR_RPC_INVALID_FD) {
			printf("[samgr] socket server already has a client, reject new client\n");
#ifdef _WIN32
			closesocket(clientFd);
#else
			close(clientFd);
#endif
			continue;
		}

		connection->fd = clientFd;
		SamgrRpcConnectionResetMsg(connection);
		printf("[samgr] rpc client connected: %s:%d\n", inet_ntoa(clientAddr.sin_addr), ntohs(clientAddr.sin_port));
		SamgrRpcLaunchThread(SamgrRpcCommunicationBackendTask, connection);
	}

#ifdef _WIN32
	if (g_socketServerFd != SAMGR_RPC_INVALID_FD)
		closesocket(g_socketServerFd);
#else
	if (g_socketServerFd != SAMGR_RPC_INVALID_FD)
		close(g_socketServerFd);
#endif
	g_socketServerFd = SAMGR_RPC_INVALID_FD;
	return NULL;
}

int SamgrRpcInitSocketBackend(void)
{
	struct sockaddr_in sockAddr;

	if (SamgrRpcInitConnection(&g_socketConnection) < 0)
		return 0;

#ifdef _WIN32
	{
		WSADATA wsaData;

		if (WSAStartup(MAKEWORD(2, 2), &wsaData) != 0) {
			printf("[samgr] WSAStartup failed: %d\n", WSAGetLastError());
			return 0;
		}
		g_socketServerFd = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
		if (g_socketServerFd == INVALID_SOCKET) {
			printf("[samgr] socket failed: %ld\n", WSAGetLastError());
			return 0;
		}
	}
#else
	g_socketServerFd = socket(AF_INET, SOCK_STREAM, 0);
	if (g_socketServerFd < 0) {
		printf("[samgr] socket failed\n");
		return 0;
	}
#endif

	memset(&sockAddr, 0, sizeof(sockAddr));
	sockAddr.sin_family = AF_INET;
	sockAddr.sin_port = htons(SAMGR_RPC_SOCKET_PORT);
	sockAddr.sin_addr.s_addr = INADDR_ANY;

	if (bind(g_socketServerFd, (struct sockaddr *)&sockAddr, sizeof(sockAddr)) < 0) {
		printf("samgr bind socket failed\n");
#ifdef _WIN32
		closesocket(g_socketServerFd);
#else
		close(g_socketServerFd);
#endif
		g_socketServerFd = SAMGR_RPC_INVALID_FD;
		return 0;
	}
	if (listen(g_socketServerFd, SOCKET_MAX_LISTEN) < 0) {
		printf("samgr listen socket failed\n");
#ifdef _WIN32
		closesocket(g_socketServerFd);
#else
		close(g_socketServerFd);
#endif
		g_socketServerFd = SAMGR_RPC_INVALID_FD;
		return 0;
	}

	printf("[samgr] listening on port %d\n", SAMGR_RPC_SOCKET_PORT);
	SamgrRpcLaunchThread(SamgrRpcSocketAcceptTask, &g_socketConnection);
	return 1;
}
#endif
