#include "samgr_rpc_internal.h"

#if SAMGR_RPC_SERVER_DEBUG
static void SamgrRpcDumpBytes(const char *tag, const unsigned char *buf, unsigned int size)
{
	unsigned int dump = size > 16 ? 16 : size;
	SAMGR_RPC_SRV_LOG_RAW("[%llu ms][samgr][%s] size=%u data=", SamgrRpcNowMs(), tag, size);
	for (unsigned int i = 0; i < dump; ++i) {
		SAMGR_RPC_SRV_LOG_RAW("%02X ", buf[i]);
	}
	if (size > dump) {
		SAMGR_RPC_SRV_LOG_RAW("...");
	}
	SAMGR_RPC_SRV_LOG_RAW("\n");
}
#else
static void SamgrRpcDumpBytes(const char *tag, const unsigned char *buf, unsigned int size)
{
	(void)tag;
	(void)buf;
	(void)size;
}
#endif

#if SAMGR_RPC_SERVER_DEBUG
static void SamgrRpcDumpHeader(const char *tag, const SamgrRpcArg *rpc)
{
	if (rpc == NULL) {
		return;
	}
	SAMGR_RPC_SRV_LOG(tag, "magic=0x%08X dir=%u id=0x%X size=%u",
		rpc->magic, rpc->dir, rpc->id, rpc->size);
}
#else
static void SamgrRpcDumpHeader(const char *tag, const SamgrRpcArg *rpc)
{
	(void)tag;
	(void)rpc;
}
#endif

typedef enum SamgrRpcTokenType {
	SAMGR_TOKEN_REQUEST = 1,
	SAMGR_TOKEN_NOTIFY = 2,
	SAMGR_TOKEN_BINDER = 3,
} SamgrRpcTokenType;

typedef struct SamgrRpcTokenNode {
	SamgrRpcTokenType type;
	uint32_t serverToken;
	uint32_t clientToken;
	SamgrRpcConnection *connection;
	struct SamgrRpcTokenNode *next;
} SamgrRpcTokenNode;

static int g_running;
static pthread_mutex_t g_tokenLock = PTHREAD_MUTEX_INITIALIZER;
static uint32_t g_nextServerToken = 1;
static SamgrRpcTokenNode *g_tokenHead;

static int SamgrRpcFindTokenByServer(SamgrRpcTokenType type, uint32_t serverToken,
	SamgrRpcConnection **connection, uint32_t *clientToken, int remove);
static int SamgrRpcFindTokenByClient(SamgrRpcTokenType type, SamgrRpcConnection *connection,
	uint32_t clientToken, uint32_t *serverToken, int remove);

static SamgrRpcIdentity ToRpcIdentity(const Identity *identity)
{
	SamgrRpcIdentity rpc = {
		.serviceId = identity->serviceId,
		.featureId = identity->featureId,
		.queueId = (uint64_t)(uintptr_t)identity->queueId,
	};
	return rpc;
}

static Identity FromRpcIdentity(const SamgrRpcIdentity *identity)
{
	Identity local = {
		.serviceId = identity->serviceId,
		.featureId = identity->featureId,
		.queueId = (MQueueId)(uintptr_t)identity->queueId,
	};
	return local;
}

static SamgrRpcRequest ToRpcRequest(const Request *request)
{
	SamgrRpcRequest rpc = {
		.msgId = request->msgId,
		.len = request->len,
		.dataValue = (uint64_t)(uintptr_t)request->data,
		.msgValue = request->msgValue,
		.opaque = request->opaque,
		.syncPriv1 = request->syncPriv1,
		.syncPriv2 = request->syncPriv2,
		.rpcPriv = request->rpcPriv,
	};
	return rpc;
}

static Request FromRpcRequest(const SamgrRpcRequest *request)
{
	Request local = {
		.msgId = request->msgId,
		.len = request->len,
		.data = (void *)(uintptr_t)request->dataValue,
		.msgValue = request->msgValue,
		.opaque = request->opaque,
		.syncPriv1 = request->syncPriv1,
		.syncPriv2 = request->syncPriv2,
		.rpcPriv = request->rpcPriv,
	};
	return local;
}

static SamgrRpcResponse ToRpcResponse(const Response *response)
{
	SamgrRpcResponse rpc = {
		.dataValue = (uint64_t)(uintptr_t)response->data,
		.len = response->len,
		.reply = (uint64_t)(uintptr_t)response->reply,
	};
	return rpc;
}

static SamgrRpcConsumer ToRpcConsumer(const Consumer *consumer)
{
	SamgrRpcConsumer rpc = {
		.identity = ToRpcIdentity(&consumer->identity),
		.notifyToken = consumer->rpcPriv,
		.rpcPriv = consumer->rpcPriv,
	};
	return rpc;
}

static Consumer FromRpcConsumer(const SamgrRpcConsumer *consumer)
{
	Consumer local = {
		.identity = (Identity)INVALID_IDENTITY,
		.Notify = NULL,
		.rpcPriv = consumer->notifyToken,
	};
	return local;
}

void SamgrRpcSetRunning(int running)
{
	g_running = running;
}

int SamgrRpcIsRunning(void)
{
	return g_running;
}

int SamgrRpcInitConnection(SamgrRpcConnection *connection)
{
	if (connection->rxBuf != NULL)
		return 0;

	connection->rxBuf = (unsigned char *)malloc(COMMUNICATION_BUF_LEN);
	if (connection->rxBuf == NULL)
		return -1;

	memset(&connection->msg, 0, sizeof(connection->msg));
	return 0;
}

void SamgrRpcConnectionResetMsg(SamgrRpcConnection *connection)
{
	if (connection->msg.msg != NULL) {
		free(connection->msg.msg);
		connection->msg.msg = NULL;
	}
	memset(&connection->msg, 0, sizeof(connection->msg));
}

static int SamgrRpcWriteLocked(SamgrRpcConnection *connection, const void *buf, size_t nbytes)
{
	if (connection == NULL || connection->fd == SAMGR_RPC_INVALID_FD)
		return -1;

	return connection->ops->write(connection, buf, nbytes);
}

static int SamgrRpcWrite(SamgrRpcConnection *connection, const void *buf, size_t nbytes)
{
	pthread_mutex_lock(&connection->lock);
	int ret = SamgrRpcWriteLocked(connection, buf, nbytes);
	pthread_mutex_unlock(&connection->lock);
	return ret;
}

void SamgrRpcConnectionClose(SamgrRpcConnection *connection)
{
	if (connection->fd == SAMGR_RPC_INVALID_FD)
		return;

	connection->ops->close(connection);
	connection->fd = SAMGR_RPC_INVALID_FD;
}

static uint32_t SamgrRpcRegisterToken(SamgrRpcTokenType type, SamgrRpcConnection *connection, uint32_t clientToken)
{
	SamgrRpcTokenNode *node = malloc(sizeof(SamgrRpcTokenNode));
	if (node == NULL)
		return 0;

	pthread_mutex_lock(&g_tokenLock);
	node->type = type;
	node->connection = connection;
	node->clientToken = clientToken;
	node->serverToken = g_nextServerToken++;
	if (g_nextServerToken == 0)
		g_nextServerToken = 1;
	node->next = g_tokenHead;
	g_tokenHead = node;
	pthread_mutex_unlock(&g_tokenLock);

	return node->serverToken;
}

static uint32_t SamgrRpcGetOrRegisterToken(SamgrRpcTokenType type, SamgrRpcConnection *connection,
	uint32_t clientToken, int *created)
{
	uint32_t serverToken;

	if (created != NULL)
		*created = 0;
	if (SamgrRpcFindTokenByClient(type, connection, clientToken, &serverToken, 0))
		return serverToken;

	serverToken = SamgrRpcRegisterToken(type, connection, clientToken);
	if (serverToken != 0 && created != NULL)
		*created = 1;
	return serverToken;
}

static int SamgrRpcFindTokenByServer(SamgrRpcTokenType type, uint32_t serverToken,
	SamgrRpcConnection **connection, uint32_t *clientToken, int remove)
{
	int found = 0;

	pthread_mutex_lock(&g_tokenLock);
	SamgrRpcTokenNode *prev = NULL;
	SamgrRpcTokenNode *node = g_tokenHead;
	while (node != NULL) {
		if (node->type == type && node->serverToken == serverToken) {
			if (connection != NULL)
				*connection = node->connection;
			if (clientToken != NULL)
				*clientToken = node->clientToken;
			if (remove) {
				if (prev == NULL)
					g_tokenHead = node->next;
				else
					prev->next = node->next;
				free(node);
			}
			found = 1;
			break;
		}
		prev = node;
		node = node->next;
	}
	pthread_mutex_unlock(&g_tokenLock);

	return found;
}

static int SamgrRpcFindTokenByClient(SamgrRpcTokenType type, SamgrRpcConnection *connection,
	uint32_t clientToken, uint32_t *serverToken, int remove)
{
	int found = 0;

	pthread_mutex_lock(&g_tokenLock);
	SamgrRpcTokenNode *prev = NULL;
	SamgrRpcTokenNode *node = g_tokenHead;
	while (node != NULL) {
		if (node->type == type && node->connection == connection && node->clientToken == clientToken) {
			if (serverToken != NULL)
				*serverToken = node->serverToken;
			if (remove) {
				if (prev == NULL)
					g_tokenHead = node->next;
				else
					prev->next = node->next;
				free(node);
			}
			found = 1;
			break;
		}
		prev = node;
		node = node->next;
	}
	pthread_mutex_unlock(&g_tokenLock);

	return found;
}

static void SamgrRpcRemoveConnectionTokens(SamgrRpcConnection *connection)
{
	pthread_mutex_lock(&g_tokenLock);
	SamgrRpcTokenNode *prev = NULL;
	SamgrRpcTokenNode *node = g_tokenHead;
	while (node != NULL) {
		if (node->connection == connection) {
			SamgrRpcTokenNode *dead = node;
			node = node->next;
			if (prev == NULL)
				g_tokenHead = node;
			else
				prev->next = node;
			free(dead);
			continue;
		}
		prev = node;
		node = node->next;
	}
	pthread_mutex_unlock(&g_tokenLock);
}

void SamgrRpcConnectionDropState(SamgrRpcConnection *connection)
{
	SamgrRpcRemoveConnectionTokens(connection);
	SamgrRpcConnectionResetMsg(connection);
}

static void SamgrRpcRequestCallback(const Request *request, const Response *response)
{
	SamgrRpcRequestCallbackArg arg;
	SamgrRpcConnection *connection = NULL;
	uint32_t clientToken;

	if (!SamgrRpcFindTokenByServer(SAMGR_TOKEN_REQUEST, request->rpcPriv, &connection, &clientToken, 1))
		return;

	pthread_mutex_lock(&connection->lock);
	arg.rpc.magic = RPC_MAGIC;
	arg.rpc.id = SAMGR_RPC_REQUEST_CALLBACK;
	arg.rpc.size = sizeof(arg) + request->len + response->len;
	arg.rpc.dir = SAMGR_RPC_CALL;
	arg.request = ToRpcRequest(request);
	arg.request.rpcPriv = clientToken;
	arg.response = ToRpcResponse(response);
	arg.offsetRequestData = 0;
	arg.offsetResponseData = 0;
	if (request->len > 0)
		arg.offsetRequestData = sizeof(arg);
	if (response->len > 0)
		arg.offsetResponseData = sizeof(arg) + request->len;
	SamgrRpcWriteLocked(connection, &arg, sizeof(arg));
	if (request->len > 0)
		SamgrRpcWriteLocked(connection, request->data, request->len);
	if (response->len > 0)
		SamgrRpcWriteLocked(connection, response->data, response->len);
	pthread_mutex_unlock(&connection->lock);
}

static void SamgrRpcNotifyCallback(Consumer *consumer, const Topic *topic, const Request *request)
{
	SamgrRpcNotifyCallbackArg arg;
	SamgrRpcConnection *connection = NULL;
	uint32_t clientToken;

	if (!SamgrRpcFindTokenByServer(SAMGR_TOKEN_NOTIFY, consumer->rpcPriv, &connection, &clientToken, 0))
		return;

	pthread_mutex_lock(&connection->lock);
	arg.rpc.magic = RPC_MAGIC;
	arg.rpc.id = SAMGR_RPC_NOTIFY_CALLBACK;
	arg.rpc.size = sizeof(arg) + request->len;
	arg.rpc.dir = SAMGR_RPC_CALL;
	arg.consumer = ToRpcConsumer(consumer);
	arg.consumer.notifyToken = clientToken;
	arg.consumer.rpcPriv = clientToken;
	arg.request = ToRpcRequest(request);
	arg.topic = *topic;
	arg.offsetRequestData = 0;
	if (request->len > 0)
		arg.offsetRequestData = sizeof(arg);
	SamgrRpcWriteLocked(connection, &arg, sizeof(arg));
	if (request->len > 0)
		SamgrRpcWriteLocked(connection, request->data, request->len);
	pthread_mutex_unlock(&connection->lock);
}

static void SamgrOnSessionCloseProxy(int32_t sessionId, void *cookie)
{
	SamgrRpcOnSessionClosedArg arg;
	SamgrRpcBinderRemote *binderRemote = (SamgrRpcBinderRemote *)cookie;
	SamgrRpcConnection *connection = NULL;
	uint32_t clientToken;

	if (!SamgrRpcFindTokenByServer(SAMGR_TOKEN_BINDER, binderRemote->token, &connection, &clientToken, 1)) {
		free(binderRemote);
		return;
	}

	pthread_mutex_lock(&connection->lock);
	arg.rpc.magic = RPC_MAGIC;
	arg.rpc.id = SAMGR_RPC_ON_SESSION_CLOSED;
	arg.rpc.size = sizeof(arg);
	arg.rpc.dir = SAMGR_RPC_CALL;
	arg.sessionId = sessionId;
	arg.binder.onSessionClosedToken = clientToken;
	SamgrRpcWriteLocked(connection, &arg, sizeof(arg));
	free(binderRemote);
	pthread_mutex_unlock(&connection->lock);
}

static int32_t SAMGR_AddSessionBinderProxy(SamgrRpcConnection *connection, int32_t sessionId,
	uint32_t binderToken, const char *name)
{
	int32_t ret;
	uint32_t serverToken = SamgrRpcRegisterToken(SAMGR_TOKEN_BINDER, connection, binderToken);
	if (serverToken == 0)
		return EC_NOMEMORY;

	SamgrRpcBinderRemote *binderRemote = malloc(sizeof(SamgrRpcBinderRemote));
	if (binderRemote == NULL) {
		SamgrRpcFindTokenByServer(SAMGR_TOKEN_BINDER, serverToken, NULL, NULL, 1);
		return EC_NOMEMORY;
	}

	binderRemote->token = serverToken;
	Binder binderLocal = { SamgrOnSessionCloseProxy, (void *)binderRemote };
	ret = SAMGR_AddSessionBinder(sessionId, &binderLocal, name);
	if (ret != EC_SUCCESS) {
		free(binderRemote);
		SamgrRpcFindTokenByServer(SAMGR_TOKEN_BINDER, serverToken, NULL, NULL, 1);
	}
	return ret;
}

static void SamgrRpcDoMsg(SamgrRpcConnection *connection, unsigned char *msg)
{
	SamgrRpcArg *rpc = (SamgrRpcArg *)msg;

	SamgrRpcDumpHeader("do_msg", rpc);
	if (rpc->magic != RPC_MAGIC || rpc->dir != SAMGR_RPC_CALL)
	{
		SAMGR_RPC_SRV_LOG("do_msg", "invalid rpc header, ignore");
		return;
	}

	switch (rpc->id) {
	case SAMGR_RPC_GET_IDENTITY: {
		SamgrRpcGetIdentityArg *arg = (SamgrRpcGetIdentityArg *)msg;
		char *serviceName = (char *)msg + arg->offsetServiceName;
		char *feature = (char *)msg + arg->offsetFeature;
		SAMGR_RPC_SRV_LOG("get_identity", "service=%s feature=%s",
			serviceName != NULL ? serviceName : "(null)",
			feature != NULL ? feature : "(null)");
		Identity identity = SAMGR_GetIdentity(serviceName, feature);
		arg->ret = ToRpcIdentity(&identity);
		arg->rpc.dir = SAMGR_RPC_RET;
		arg->rpc.size = sizeof(arg->rpc) + sizeof(arg->ret);
		SAMGR_RPC_SRV_LOG("get_identity", "result serviceId=%d featureId=%d queueId=%p",
			identity.serviceId, identity.featureId, identity.queueId);
		SamgrRpcDumpHeader("get_identity_resp", &arg->rpc);
		SamgrRpcWrite(connection, arg, arg->rpc.size);
		break;
	}
	case SAMGR_RPC_SEND_REQUEST: {
		SamgrRpcSendRequestArg *arg = (SamgrRpcSendRequestArg *)msg;
		Identity identity = FromRpcIdentity(&arg->identity);
		Request request = FromRpcRequest(&arg->request);
		SAMGR_RPC_SRV_LOG("send_request", "identity={serviceId=%d featureId=%d queueId=%p} msgId=%d len=%u handlerToken=%u",
			identity.serviceId, identity.featureId, identity.queueId,
			request.msgId, request.len, arg->handlerToken);
		if (arg->request.len > 0 && arg->offsetRequestData > 0) {
			SamgrRpcDumpBytes("send_request_payload", msg + arg->offsetRequestData, arg->request.len);
		}
		uint32_t serverToken = SamgrRpcRegisterToken(SAMGR_TOKEN_REQUEST, connection, arg->handlerToken);
		if (serverToken == 0) {
			arg->ret = EC_NOMEMORY;
			arg->rpc.dir = SAMGR_RPC_RET;
			arg->rpc.size = sizeof(arg->rpc) + sizeof(arg->ret);
			SamgrRpcDumpHeader("send_request_ret_nomem", &arg->rpc);
			SamgrRpcWrite(connection, arg, arg->rpc.size);
			break;
		}
		request.rpcPriv = serverToken;
		if (arg->request.len > 0) {
			request.data = malloc(arg->request.len);
			if (request.data == NULL) {
				SamgrRpcFindTokenByServer(SAMGR_TOKEN_REQUEST, serverToken, NULL, NULL, 1);
				arg->ret = EC_NOMEMORY;
				arg->rpc.dir = SAMGR_RPC_RET;
				arg->rpc.size = sizeof(arg->rpc) + sizeof(arg->ret);
				SamgrRpcDumpHeader("send_request_ret_req_nomem", &arg->rpc);
				SamgrRpcWrite(connection, arg, arg->rpc.size);
				break;
			}
			memcpy(request.data, msg + arg->offsetRequestData, arg->request.len);
		}
		arg->ret = SAMGR_SendRequest(&identity, &request, SamgrRpcRequestCallback);
		SAMGR_RPC_SRV_LOG("send_request", "SAMGR_SendRequest ret=%d serverToken=%u", arg->ret, serverToken);
		if (arg->ret != EC_SUCCESS)
			SamgrRpcFindTokenByServer(SAMGR_TOKEN_REQUEST, serverToken, NULL, NULL, 1);
		arg->rpc.dir = SAMGR_RPC_RET;
		arg->rpc.size = sizeof(arg->rpc) + sizeof(arg->ret);
		SamgrRpcDumpHeader("send_request_ret", &arg->rpc);
		SamgrRpcWrite(connection, arg, arg->rpc.size);
		break;
	}
	case SAMGR_RPC_SUBSCRIBE_TOPIC: {
		SamgrRpcSubscribeTopicArg *arg = (SamgrRpcSubscribeTopicArg *)msg;
		int created = 0;
		uint32_t serverToken = SamgrRpcGetOrRegisterToken(SAMGR_TOKEN_NOTIFY, connection,
			arg->consumer.notifyToken, &created);
		Consumer c1 = FromRpcConsumer(&arg->consumer);
		c1.Notify = SamgrRpcNotifyCallback;
		c1.rpcPriv = serverToken;
		Topic topic = arg->topic;
		if (serverToken == 0) {
			arg->ret = EC_NOMEMORY;
		} else {
			arg->ret = SAMGR_SubscribeTopic(&topic, &c1);
			if (arg->ret != EC_SUCCESS && created)
				SamgrRpcFindTokenByServer(SAMGR_TOKEN_NOTIFY, serverToken, NULL, NULL, 1);
		}
		arg->rpc.dir = SAMGR_RPC_RET;
		arg->rpc.size = sizeof(arg->rpc) + sizeof(arg->ret);
		SamgrRpcWrite(connection, arg, arg->rpc.size);
		break;
	}
	case SAMGR_RPC_UNSUBSCRIBE_TOPIC: {
		SamgrRpcUnSubscribeTopicArg *arg = (SamgrRpcUnSubscribeTopicArg *)msg;
		uint32_t serverToken;
		Consumer c1 = FromRpcConsumer(&arg->consumer);
		c1.Notify = SamgrRpcNotifyCallback;
		Topic topic = arg->topic;
		if (!SamgrRpcFindTokenByClient(SAMGR_TOKEN_NOTIFY, connection, arg->consumer.notifyToken, &serverToken, 0)) {
			arg->ret = ToRpcConsumer(&(Consumer){ .identity = (Identity)INVALID_IDENTITY, .Notify = NULL, .rpcPriv = 0 });
		} else {
			Consumer ret;
			c1.rpcPriv = serverToken;
			ret = SAMGR_UnsubscribeTopic(&topic, &c1);
			arg->ret = ToRpcConsumer(&ret);
			arg->ret.notifyToken = arg->consumer.notifyToken;
			arg->ret.rpcPriv = arg->consumer.notifyToken;
		}
		arg->rpc.dir = SAMGR_RPC_RET;
		arg->rpc.size = sizeof(arg->rpc) + sizeof(arg->ret);
		SamgrRpcWrite(connection, arg, arg->rpc.size);
		break;
	}
	case SAMGR_RPC_CREATE_SESSION: {
		SamgrRpcCreateSessionArg *arg = (SamgrRpcCreateSessionArg *)msg;
		arg->ret = SAMGR_CreateSession(arg->name);
		arg->rpc.dir = SAMGR_RPC_RET;
		arg->rpc.size = sizeof(arg->rpc) + sizeof(arg->ret);
		SamgrRpcWrite(connection, arg, arg->rpc.size);
		break;
	}
	case SAMGR_RPC_CLOSE_SESSION: {
		SamgrRpcCloseSessionArg *arg = (SamgrRpcCloseSessionArg *)msg;
		arg->ret = SAMGR_CloseSession(arg->sessionId);
		arg->rpc.dir = SAMGR_RPC_RET;
		arg->rpc.size = sizeof(arg->rpc) + sizeof(arg->ret);
		SamgrRpcWrite(connection, arg, arg->rpc.size);
		break;
	}
	case SAMGR_RPC_GET_SESSION: {
		SamgrRpcGetSessionArg *arg = (SamgrRpcGetSessionArg *)msg;
		arg->ret = SAMGR_GetSession(arg->name);
		arg->rpc.dir = SAMGR_RPC_RET;
		arg->rpc.size = sizeof(arg->rpc) + sizeof(arg->ret);
		SamgrRpcWrite(connection, arg, arg->rpc.size);
		break;
	}
	case SAMGR_RPC_ADD_SESSION_BINDER: {
		SamgrRpcAddSessionBinderArg *arg = (SamgrRpcAddSessionBinderArg *)msg;
		arg->ret = SAMGR_AddSessionBinderProxy(connection, arg->sessionId, arg->binder.onSessionClosedToken, arg->name);
		arg->rpc.dir = SAMGR_RPC_RET;
		arg->rpc.size = sizeof(arg->rpc) + sizeof(arg->ret);
		SamgrRpcWrite(connection, arg, arg->rpc.size);
		break;
	}
	default:
		break;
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
	const unsigned char *ptr;

	if (got == 0)
		return NULL;

	ptr = raw->ptr;
	raw->ptr += got;
	raw->avail -= got;
	return ptr;
}

static unsigned int MsgBufferPush(MsgBuffer *msg, const unsigned char *buf, unsigned int size)
{
	if (size == 0) {
		if (msg->state == MSG_STATE_PAYLOAD)
			return msg->size - msg->avail;
		return 1;
	}
	if (msg->state == MSG_STATE_SYNC_0) {
		if (*buf == RPC_MAGIC_0)
			msg->state = MSG_STATE_SYNC_1;
		return 1;
	}
	if (msg->state == MSG_STATE_SYNC_1) {
		if (*buf == RPC_MAGIC_1)
			msg->state = MSG_STATE_SYNC_2;
		else
			msg->state = MSG_STATE_SYNC_0;
		return 1;
	}
	if (msg->state == MSG_STATE_SYNC_2) {
		if (*buf == RPC_MAGIC_2)
			msg->state = MSG_STATE_SYNC_3;
		else
			msg->state = MSG_STATE_SYNC_0;
		return 1;
	}
	if (msg->state == MSG_STATE_SYNC_3) {
		if (*buf == RPC_MAGIC_3)
			msg->state = MSG_STATE_SIZE_0;
		else
			msg->state = MSG_STATE_SYNC_0;
		return 1;
	}
	if (msg->state == MSG_STATE_SIZE_0) {
		msg->size = *buf;
		msg->state = MSG_STATE_SIZE_1;
		return 1;
	}
	if (msg->state == MSG_STATE_SIZE_1) {
		msg->size |= (*buf) << 8;
		msg->state = MSG_STATE_SIZE_2;
		return 1;
	}
	if (msg->state == MSG_STATE_SIZE_2) {
		msg->size |= (*buf) << 16;
		msg->state = MSG_STATE_SIZE_3;
		return 1;
	}
	if (msg->state == MSG_STATE_SIZE_3) {
		unsigned int magic = RPC_MAGIC;

		msg->size |= (*buf) << 24;
		msg->msg = (unsigned char *)malloc(msg->size);
		msg->avail = 8;
		msg->state = MSG_STATE_PAYLOAD;
		if (msg->msg != NULL) {
			memcpy(msg->msg, &magic, 4);
			memcpy(msg->msg + 4, &msg->size, 4);
		}
		return msg->size - msg->avail;
	}
	if (msg->msg != NULL)
		memcpy(msg->msg + msg->avail, buf, size);
	msg->avail += size;
	if (msg->avail == msg->size)
		msg->state = MSG_STATE_SYNC_0;
	return msg->size - msg->avail;
}

static void CombineAndEmitMsg(SamgrRpcConnection *connection, const unsigned char *buf, unsigned int size)
{
	RawBuffer raw;
	unsigned int need;
	unsigned int got;
	const unsigned char *ptr;

	RawBufferInit(&raw, buf, size);
	SamgrRpcDumpBytes("combine_feed", buf, size);
	need = MsgBufferPush(&connection->msg, NULL, 0);
	do {
		ptr = RawBufferPull(&raw, need, &got);
		if (ptr == NULL)
			break;
		need = MsgBufferPush(&connection->msg, ptr, got);
		if (need == 0) {
			if (connection->msg.msg == NULL) {
				printf("No memory, drop RPC call!\r\n");
			} else {
				SamgrRpcDumpBytes("combine_emit", connection->msg.msg, connection->msg.size);
				SamgrRpcDoMsg(connection, connection->msg.msg);
			}
			SamgrRpcConnectionResetMsg(connection);
			need = MsgBufferPush(&connection->msg, NULL, 0);
		}
	} while (1);
}

void SamgrRpcLaunchThread(void *(*entry)(void *), void *arg)
{
	pthread_attr_t attr;
	pthread_t threadId = 0;

	pthread_attr_init(&attr);
	pthread_attr_setstacksize(&attr, 0x800);
	pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
	pthread_create(&threadId, &attr, entry, arg);
	pthread_attr_destroy(&attr);
}

void *SamgrRpcCommunicationBackendTask(void *arg)
{
	SamgrRpcConnection *connection = (SamgrRpcConnection *)arg;
	int rd;

#ifdef _WIN32
	WSAPOLLFD pfd;
#else
	struct pollfd pfd;
#endif

	while (SamgrRpcIsRunning()) {
		if (connection->ops->ensure_open != NULL && connection->fd == SAMGR_RPC_INVALID_FD) {
			if (connection->ops->ensure_open(connection) < 0)
				break;
		}

		pfd.fd = connection->fd;
		pfd.events = POLLIN | POLLRDNORM;
		memset(connection->rxBuf, 0, COMMUNICATION_BUF_LEN);

#ifdef _WIN32
		if (WSAPoll(&pfd, 1, -1) <= 0)
			break;
#else
		if (poll(&pfd, 1, -1) <= 0)
			break;
#endif

		rd = connection->ops->read(connection, connection->rxBuf, COMMUNICATION_BUF_LEN);
		if (rd <= 0) {
			if (connection->ops->handle_disconnect != NULL && connection->ops->handle_disconnect(connection)) {
				SamgrRpcConnectionDropState(connection);
				continue;
			}
			break;
		}

		if (connection->ops->handle_connected != NULL)
			connection->ops->handle_connected(connection);

		CombineAndEmitMsg(connection, connection->rxBuf, rd);
	}

	SamgrRpcConnectionClose(connection);
	SamgrRpcConnectionDropState(connection);
	printf("exit %s communication backend!\n", connection->name);
	return NULL;
}
