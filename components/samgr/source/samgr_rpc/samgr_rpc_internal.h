#ifndef SAMGR_RPC_INTERNAL_H
#define SAMGR_RPC_INTERNAL_H

#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <errno.h>
#include <sys/types.h>
#include <time.h>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
typedef SOCKET SamgrRpcFd;
#define SAMGR_RPC_INVALID_FD INVALID_SOCKET
#else
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <poll.h>
typedef int SamgrRpcFd;
#define SAMGR_RPC_INVALID_FD (-1)
#endif

#include <fcntl.h>
#include <unistd.h>
#include <pthread.h>
#include "broadcast_interface.h"
#include "samgr_lite.h"
#include "samgr_rpc_protocol.h"

#define SOCKET_MAX_LISTEN (10)
#define COMMUNICATION_BUF_LEN (1024 * 4)
#ifndef SAMGR_RPC_SERVER_DEBUG
#define SAMGR_RPC_SERVER_DEBUG 0
#endif

static inline unsigned long long SamgrRpcNowMs(void)
{
#ifdef _WIN32
	return 0;
#else
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (unsigned long long)ts.tv_sec * 1000ULL + (unsigned long long)(ts.tv_nsec / 1000000ULL);
#endif
}

#if SAMGR_RPC_SERVER_DEBUG
#define SAMGR_RPC_SRV_LOG(tag, fmt, ...) \
	printf("[%llu ms][samgr][%s] " fmt "\n", SamgrRpcNowMs(), tag, ##__VA_ARGS__)
#define SAMGR_RPC_SRV_LOG_RAW(...) printf(__VA_ARGS__)
#define SAMGR_RPC_SRV_IF_DEBUG(code) do { code; } while (0)
#else
#define SAMGR_RPC_SRV_LOG(tag, fmt, ...) ((void)0)
#define SAMGR_RPC_SRV_LOG_RAW(...) ((void)0)
#define SAMGR_RPC_SRV_IF_DEBUG(code) ((void)0)
#endif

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

typedef struct {
	uint32_t token;
} SamgrRpcBinderRemote;

struct SamgrRpcConnection;

typedef struct SamgrRpcBackendOps {
	int (*ensure_open)(struct SamgrRpcConnection *connection);
	int (*read)(struct SamgrRpcConnection *connection, void *buf, size_t nbytes);
	int (*write)(struct SamgrRpcConnection *connection, const void *buf, size_t nbytes);
	void (*close)(struct SamgrRpcConnection *connection);
	void (*handle_connected)(struct SamgrRpcConnection *connection);
	int (*handle_disconnect)(struct SamgrRpcConnection *connection);
} SamgrRpcBackendOps;

typedef struct SamgrRpcConnection {
	const char *name;
	SamgrRpcFd fd;
	int reconnectPending;
	unsigned char *rxBuf;
	MsgBuffer msg;
	pthread_mutex_t lock;
	const SamgrRpcBackendOps *ops;
	void *backendData;
} SamgrRpcConnection;

void SamgrRpcSetRunning(int running);
int SamgrRpcIsRunning(void);
int SamgrRpcInitConnection(SamgrRpcConnection *connection);
void SamgrRpcConnectionResetMsg(SamgrRpcConnection *connection);
void SamgrRpcConnectionDropState(SamgrRpcConnection *connection);
void SamgrRpcConnectionClose(SamgrRpcConnection *connection);
void SamgrRpcLaunchThread(void *(*entry)(void *), void *arg);
void *SamgrRpcCommunicationBackendTask(void *arg);

#if defined(SAMGR_RPC_USB)
int SamgrRpcInitUsbBackend(void);
#endif

#if defined(SAMGR_RPC_SOCKET)
int SamgrRpcInitSocketBackend(void);
#endif

#if defined(SAMGR_RPC_UART)
int SamgrRpcInitUartBackend(void);
#endif

#endif /* SAMGR_RPC_INTERNAL_H */
