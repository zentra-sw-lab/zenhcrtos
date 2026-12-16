#include <string.h>
#include <stdio.h>
#include <pthread.h>
#include <thread>
#include <chrono>
#include <mutex>
#include <condition_variable>
#include <queue>
#include <array>
#include <winsock2.h>
#include <ws2tcpip.h>
#include "samgr_rpc_communication.h"

#define VENDOR_ID  0xABCD
#define PRODUCT_ID 0x1234
#define SamgrRpcSocketWrite SamgrRpcIoWrite
#define SAMGR_RPC_SOCKET_WORKERS 8

static SOCKET socket_fd = INVALID_SOCKET;
static pthread_t socket_recv_pid;
static int socket_initialized = 0;
static pthread_mutex_t socket_mutex = PTHREAD_MUTEX_INITIALIZER;

static int SamgrRpcSendAll(SOCKET fd, const unsigned char *buf, size_t nbytes)
{
	size_t total = 0;
	while (total < nbytes) {
		int sent = send(fd, (const char *)buf + total, (int)(nbytes - total), 0);
		if (sent <= 0) {
			return (total > 0) ? (int)total : sent;
		}
		total += (size_t)sent;
	}
	return (int)total;
}

static int SAMGR_RpcSocketInit(void);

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

static int SamgrRpcWriteSocketLocked(unsigned char *buf, size_t nbytes)
{
	if (socket_initialized <= 0)
		socket_initialized = SAMGR_RpcSocketInit();
	if (socket_initialized < 0)
		return 0;

	int ret = SamgrRpcSendAll(socket_fd, buf, nbytes);
	if (ret <= 0) {
		closesocket(socket_fd);
		socket_fd = INVALID_SOCKET;
		socket_initialized = 0;
		WSACleanup();
	}
	return ret;
}

extern "C" {
int SamgrRpcSocketWrite(unsigned char *buf, size_t nbytes)
{
	pthread_mutex_lock(&socket_mutex);
	int ret = SamgrRpcWriteSocketLocked(buf, nbytes);
	pthread_mutex_unlock(&socket_mutex);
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

static void *socket_process_msg_thread(void *arg)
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

static void *socket_receive_thread(void *arg)
{
	char buffer[1024];
	int bytes_received;

	while (1) {
		bytes_received = recv(socket_fd, buffer, sizeof(buffer), 0);
		if (bytes_received > 0) {
			CombineAndEmitMsg((const unsigned char *)buffer, (unsigned int)bytes_received);
		} else if (bytes_received == 0) {
			printf("Connection closed by rpc server.\n");
			break;
		} else {
			printf("recv failed: %d\n", WSAGetLastError());
			break;
		}
	}
	closesocket(socket_fd);
	socket_fd = INVALID_SOCKET;
	socket_initialized = 0;
	WSACleanup();
    return NULL;
}

static int SAMGR_RpcSocketInit(void)
{
	// 初始化 Winsock
	WSADATA wsaData;
	if (WSAStartup(MAKEWORD(2, 2), &wsaData) != 0) {
		printf("WSAStartup failed: %d\n", WSAGetLastError());
		return -1;
	}

	socket_fd = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
	if (socket_fd == INVALID_SOCKET) {
		printf("socket failed: %ld\n", WSAGetLastError());
		WSACleanup();
		return -1;
	}
	struct sockaddr_in sock_addr;
	sock_addr.sin_family = AF_INET;
	inet_pton(AF_INET, SAMGR_RPC_SOCKET_IP, &sock_addr.sin_addr);
	sock_addr.sin_port = htons(SAMGR_RPC_SOCKET_PORT);
	
	printf("\nconnect to %s:%d...\n", SAMGR_RPC_SOCKET_IP, SAMGR_RPC_SOCKET_PORT);
	if (connect(socket_fd, (struct sockaddr *)&sock_addr, sizeof(sock_addr)) < 0) {
		printf("rpc socket connect failed: %ld\n", WSAGetLastError());
		closesocket(socket_fd);
		WSACleanup();
		return -1;
	}
	printf("rpc socket connected\n");

	pthread_attr_t attr;
	pthread_attr_init(&attr);
	pthread_attr_setstacksize(&attr, 2 * COMMUNICATION_BUF_LEN);
	pthread_create(&socket_recv_pid, &attr, socket_receive_thread, NULL);
	for (int i = 0; i < SAMGR_RPC_SOCKET_WORKERS; i++) {
		pthread_create(NULL, NULL, socket_process_msg_thread, NULL);
	}
	pthread_attr_destroy(&attr);

	return 1;
}

