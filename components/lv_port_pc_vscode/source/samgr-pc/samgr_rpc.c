#include <stdint.h>
#include <stdio.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>
#include <semaphore.h>
#include <samgr/broadcast_interface.h>
#include <samgr/samgr_lite.h>
#include <samgr/samgr_rpc_protocol.h>
#include "samgr_rpc_communication.h"

static unsigned char g_txBuf[COMMUNICATION_BUF_LEN];
static unsigned char g_rxBuf[COMMUNICATION_BUF_LEN];

static pthread_mutex_t g_rpcMtx = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t g_rpcCond = PTHREAD_COND_INITIALIZER;
static pthread_mutex_t g_tokenMtx = PTHREAD_MUTEX_INITIALIZER;
static uint32_t g_nextToken = 1;

typedef struct HsvcTopics {
    Topic topic;
    Consumer consumer;
} HsvcTopics;

typedef struct RpcRequestHandlerEntry {
    uint32_t token;
    Handler handler;
    sem_t *sem;
    struct RpcRequestHandlerEntry *next;
} RpcRequestHandlerEntry;

typedef struct RpcNotifyEntry {
    uint32_t token;
    void (*notify)(Consumer *consumer, const Topic *topic, const Request *request);
    struct RpcNotifyEntry *next;
} RpcNotifyEntry;

typedef struct RpcBinderEntry {
    uint32_t token;
    void (*onSessionClosed)(int32_t sessionId, void *cookie);
    void *cookie;
    struct RpcBinderEntry *next;
} RpcBinderEntry;

static int32_t *sessionIds;
static HsvcTopics *topics;
static int numOfTopics;
static int maxOfTopics;
static int numOfSessionIds;
static int maxOfSessionIds;
static RpcRequestHandlerEntry *g_requestHandlers;
static RpcNotifyEntry *g_notifyHandlers;
static RpcBinderEntry *g_binders;

extern int SamgrRpcIoWrite(unsigned char *buf, size_t nbytes);

static uint32_t AllocateRpcTokenLocked(void)
{
    while (g_nextToken == 0) {
        g_nextToken++;
    }
    return g_nextToken++;
}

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

static Response FromRpcResponse(const SamgrRpcResponse *response)
{
    Response local = {
        .data = (void *)(uintptr_t)response->dataValue,
        .len = response->len,
        .reply = (void *)(uintptr_t)response->reply,
    };
    return local;
}

static SamgrRpcConsumer ToRpcConsumer(const Consumer *consumer, uint32_t notifyToken)
{
    SamgrRpcConsumer rpc = {
        .identity = ToRpcIdentity(&consumer->identity),
        .notifyToken = notifyToken,
        .rpcPriv = notifyToken,
    };
    return rpc;
}

static Consumer FromRpcConsumer(const SamgrRpcConsumer *consumer)
{
    Consumer local = {
        .identity = FromRpcIdentity(&consumer->identity),
        .Notify = NULL,
        .rpcPriv = consumer->rpcPriv,
    };
    return local;
}

static uint32_t RegisterRequestHandlerLocked(Handler handler, sem_t *sem)
{
    RpcRequestHandlerEntry *entry = malloc(sizeof(*entry));
    if (entry == NULL) {
        return 0;
    }
    entry->token = AllocateRpcTokenLocked();
    entry->handler = handler;
    entry->sem = sem;
    entry->next = g_requestHandlers;
    g_requestHandlers = entry;
    return entry->token;
}

static void RemoveRequestHandlerLocked(uint32_t token)
{
    RpcRequestHandlerEntry **entry = &g_requestHandlers;
    while (*entry != NULL) {
        if ((*entry)->token == token) {
            RpcRequestHandlerEntry *current = *entry;
            *entry = current->next;
            free(current);
            return;
        }
        entry = &(*entry)->next;
    }
}

static RpcRequestHandlerEntry PopRequestHandler(uint32_t token)
{
    RpcRequestHandlerEntry empty = {0};
    pthread_mutex_lock(&g_tokenMtx);
    RpcRequestHandlerEntry **entry = &g_requestHandlers;
    while (*entry != NULL) {
        if ((*entry)->token == token) {
            RpcRequestHandlerEntry current = **entry;
            RpcRequestHandlerEntry *node = *entry;
            *entry = node->next;
            free(node);
            pthread_mutex_unlock(&g_tokenMtx);
            current.next = NULL;
            return current;
        }
        entry = &(*entry)->next;
    }
    pthread_mutex_unlock(&g_tokenMtx);
    return empty;
}

static uint32_t GetOrCreateNotifyToken(void (*notify)(Consumer *, const Topic *, const Request *))
{
    pthread_mutex_lock(&g_tokenMtx);
    RpcNotifyEntry *entry = g_notifyHandlers;
    while (entry != NULL) {
        if (entry->notify == notify) {
            pthread_mutex_unlock(&g_tokenMtx);
            return entry->token;
        }
        entry = entry->next;
    }

    entry = malloc(sizeof(*entry));
    if (entry == NULL) {
        pthread_mutex_unlock(&g_tokenMtx);
        return 0;
    }
    entry->token = AllocateRpcTokenLocked();
    entry->notify = notify;
    entry->next = g_notifyHandlers;
    g_notifyHandlers = entry;
    pthread_mutex_unlock(&g_tokenMtx);
    return entry->token;
}

static void (*FindNotifyHandler(uint32_t token))(Consumer *, const Topic *, const Request *)
{
    pthread_mutex_lock(&g_tokenMtx);
    RpcNotifyEntry *entry = g_notifyHandlers;
    while (entry != NULL) {
        if (entry->token == token) {
            void (*notify)(Consumer *, const Topic *, const Request *) = entry->notify;
            pthread_mutex_unlock(&g_tokenMtx);
            return notify;
        }
        entry = entry->next;
    }
    pthread_mutex_unlock(&g_tokenMtx);
    return NULL;
}

static uint32_t RegisterBinder(const Binder *binder)
{
    if (binder == NULL || binder->OnSessionClosed == NULL) {
        return 0;
    }

    pthread_mutex_lock(&g_tokenMtx);
    RpcBinderEntry *entry = malloc(sizeof(*entry));
    if (entry == NULL) {
        pthread_mutex_unlock(&g_tokenMtx);
        return 0;
    }
    entry->token = AllocateRpcTokenLocked();
    entry->onSessionClosed = binder->OnSessionClosed;
    entry->cookie = binder->cookie;
    entry->next = g_binders;
    g_binders = entry;
    pthread_mutex_unlock(&g_tokenMtx);
    return entry->token;
}

static void RemoveBinder(uint32_t token)
{
    pthread_mutex_lock(&g_tokenMtx);
    RpcBinderEntry **entry = &g_binders;
    while (*entry != NULL) {
        if ((*entry)->token == token) {
            RpcBinderEntry *current = *entry;
            *entry = current->next;
            free(current);
            pthread_mutex_unlock(&g_tokenMtx);
            return;
        }
        entry = &(*entry)->next;
    }
    pthread_mutex_unlock(&g_tokenMtx);
}

static RpcBinderEntry PopBinder(uint32_t token)
{
    RpcBinderEntry empty = {0};
    pthread_mutex_lock(&g_tokenMtx);
    RpcBinderEntry **entry = &g_binders;
    while (*entry != NULL) {
        if ((*entry)->token == token) {
            RpcBinderEntry current = **entry;
            RpcBinderEntry *node = *entry;
            *entry = node->next;
            free(node);
            pthread_mutex_unlock(&g_tokenMtx);
            current.next = NULL;
            return current;
        }
        entry = &(*entry)->next;
    }
    pthread_mutex_unlock(&g_tokenMtx);
    return empty;
}

static void PutSessionId(int32_t sessionId)
{
    for (int i = 0; i < numOfSessionIds; i++) {
        if (sessionIds[i] == sessionId) {
            return;
        }
        if (sessionIds[i] == INVALID_SESSION_ID) {
            sessionIds[i] = sessionId;
            return;
        }
    }

    if (maxOfSessionIds == 0) {
        maxOfSessionIds += 1024;
        sessionIds = malloc(sizeof(int32_t) * maxOfSessionIds);
    }

    if ((numOfSessionIds + 1) >= maxOfSessionIds) {
        maxOfSessionIds += 1024;
        sessionIds = realloc(sessionIds, sizeof(int32_t) * maxOfSessionIds);
    }

    sessionIds[numOfSessionIds] = sessionId;
    numOfSessionIds++;
}

static void PopSessionId(int32_t sessionId)
{
    for (int i = 0; i < numOfSessionIds; i++) {
        if (sessionIds[i] == sessionId) {
            sessionIds[i] = sessionIds[numOfSessionIds - 1];
            numOfSessionIds--;
            while (numOfSessionIds > 0 && sessionIds[numOfSessionIds - 1] == INVALID_SESSION_ID) {
                numOfSessionIds--;
            }
            return;
        }
    }
}

static void PutTopic(const Topic *topic, const Consumer *consumer)
{
    HsvcTopics t = {*topic, *consumer};
    for (int i = 0; i < numOfTopics; i++) {
        if (!memcmp(&topics[i], &t, sizeof(t))) {
            return;
        }
        if (topics[i].topic == (Topic)-1) {
            topics[i] = t;
            return;
        }
    }

    if (maxOfTopics == 0) {
        maxOfTopics += 1024;
        topics = malloc(sizeof(HsvcTopics) * maxOfTopics);
    }

    if ((numOfTopics + 1) >= maxOfTopics) {
        maxOfTopics += 1024;
        topics = realloc(topics, sizeof(HsvcTopics) * maxOfTopics);
    }

    topics[numOfTopics] = t;
    numOfTopics++;
}

static void PopTopic(const Topic *topic, const Consumer *consumer)
{
    HsvcTopics t = {*topic, *consumer};

    for (int i = 0; i < numOfTopics; i++) {
        if (!memcmp(&topics[i], &t, sizeof(t))) {
            topics[i] = topics[numOfTopics - 1];
            numOfTopics--;
            while (numOfTopics > 0 && topics[numOfTopics - 1].topic == (Topic)-1) {
                numOfTopics--;
            }
            return;
        }
    }
}

static void CleanSessions(void)
{
    for (int i = 0; i < numOfSessionIds; i++) {
        if (sessionIds[i] != INVALID_SESSION_ID) {
            SAMGR_CloseSession(sessionIds[i]);
            sessionIds[i] = INVALID_SESSION_ID;
        }
    }
}

static void CleanTopics(void)
{
    for (int i = 0; i < numOfTopics; i++) {
        if (topics[i].topic != (Topic)-1) {
            SAMGR_UnsubscribeTopic(&topics[i].topic, &topics[i].consumer);
            topics[i].topic = (Topic)-1;
        }
    }
}

void SamgrRpcDoMsg(unsigned char *msg, int msgSize)
{
    SamgrRpcArg *rpc = (SamgrRpcArg *)msg;
    if (rpc->magic != RPC_MAGIC) {
        return;
    }

    if (rpc->dir == SAMGR_RPC_CALL) {
        switch (rpc->id) {
        case SAMGR_RPC_REQUEST_CALLBACK: {
            SamgrRpcRequestCallbackArg *arg = (SamgrRpcRequestCallbackArg *)msg;
            Request request = FromRpcRequest(&arg->request);
            Response response = FromRpcResponse(&arg->response);
            if (request.len > 0) {
                request.data = msg + arg->offsetRequestData;
            }
            if (response.len > 0) {
                response.data = msg + arg->offsetResponseData;
            }
            RpcRequestHandlerEntry handler = PopRequestHandler(request.rpcPriv);
            if (handler.handler != NULL) {
                handler.handler(&request, &response);
            }
            if (handler.sem != NULL) {
                sem_post(handler.sem);
            }
            break;
        }
        case SAMGR_RPC_NOTIFY_CALLBACK: {
            SamgrRpcNotifyCallbackArg *arg = (SamgrRpcNotifyCallbackArg *)msg;
            Request request = FromRpcRequest(&arg->request);
            Consumer consumer = FromRpcConsumer(&arg->consumer);
            consumer.Notify = FindNotifyHandler(arg->consumer.notifyToken);
            if (request.len > 0) {
                request.data = msg + arg->offsetRequestData;
            }
            if (consumer.Notify != NULL) {
                Topic topic = arg->topic;
                consumer.Notify(&consumer, &topic, &request);
            }
            break;
        }
        case SAMGR_RPC_ON_SESSION_CLOSED: {
            SamgrRpcOnSessionClosedArg *arg = (SamgrRpcOnSessionClosedArg *)msg;
            RpcBinderEntry binder = PopBinder(arg->binder.onSessionClosedToken);
            if (binder.onSessionClosed != NULL) {
                binder.onSessionClosed(arg->sessionId, binder.cookie);
            }
            break;
        }
        default:
            break;
        }
    } else if (rpc->dir == SAMGR_RPC_RET) {
        switch (rpc->id) {
        case SAMGR_RPC_GET_IDENTITY:
        case SAMGR_RPC_SEND_REQUEST:
        case SAMGR_RPC_SUBSCRIBE_TOPIC:
        case SAMGR_RPC_UNSUBSCRIBE_TOPIC:
        case SAMGR_RPC_CREATE_SESSION:
        case SAMGR_RPC_CLOSE_SESSION:
        case SAMGR_RPC_GET_SESSION:
        case SAMGR_RPC_ADD_SESSION_BINDER:
            memcpy(g_rxBuf, msg, msgSize);
            pthread_mutex_lock(&g_rpcMtx);
            pthread_cond_signal(&g_rpcCond);
            pthread_mutex_unlock(&g_rpcMtx);
            break;
        default:
            break;
        }
    }
}

int32_t SAMGR_CreateSession(const char *fmt, ...)
{
    pthread_mutex_lock(&g_rpcMtx);
    SamgrRpcCreateSessionArg *arg = (SamgrRpcCreateSessionArg *)g_txBuf;
    memset(g_txBuf, 0, sizeof(g_txBuf));

    arg->rpc.magic = RPC_MAGIC;
    arg->rpc.dir = SAMGR_RPC_CALL;
    arg->rpc.id = SAMGR_RPC_CREATE_SESSION;
    arg->rpc.size = sizeof(*arg) + 1;

    if (fmt != NULL) {
        va_list args;
        va_start(args, fmt);
        vsnprintf(arg->name, sizeof(g_txBuf) - sizeof(*arg), fmt, args);
        va_end(args);
        arg->rpc.size += strlen(arg->name);
    }

    if (SamgrRpcIoWrite(g_txBuf, arg->rpc.size) <= 0) {
        pthread_mutex_unlock(&g_rpcMtx);
        return INVALID_SESSION_ID;
    }
    pthread_cond_wait(&g_rpcCond, &g_rpcMtx);
    arg = (SamgrRpcCreateSessionArg *)g_rxBuf;
    int32_t ret = arg->ret;
    pthread_mutex_unlock(&g_rpcMtx);

    PutSessionId(ret);

    return ret;
}

int32_t SAMGR_CloseSession(int32_t sessionId)
{
    pthread_mutex_lock(&g_rpcMtx);
    SamgrRpcCloseSessionArg *arg = (SamgrRpcCloseSessionArg *)g_txBuf;
    memset(g_txBuf, 0, sizeof(g_txBuf));

    arg->rpc.magic = RPC_MAGIC;
    arg->rpc.dir = SAMGR_RPC_CALL;
    arg->rpc.id = SAMGR_RPC_CLOSE_SESSION;
    arg->rpc.size = sizeof(*arg);
    arg->sessionId = sessionId;

    if (SamgrRpcIoWrite(g_txBuf, arg->rpc.size) <= 0) {
        pthread_mutex_unlock(&g_rpcMtx);
        return EC_INVALID;
    }
    pthread_cond_wait(&g_rpcCond, &g_rpcMtx);
    arg = (SamgrRpcCloseSessionArg *)g_rxBuf;
    int32_t ret = arg->ret;
    pthread_mutex_unlock(&g_rpcMtx);

    PopSessionId(sessionId);

    return ret;
}

int32_t SAMGR_GetSession(const char *name)
{
    if (name == NULL) {
        return INVALID_SESSION_ID;
    }

    pthread_mutex_lock(&g_rpcMtx);
    SamgrRpcGetSessionArg *arg = (SamgrRpcGetSessionArg *)g_txBuf;
    memset(g_txBuf, 0, sizeof(g_txBuf));

    arg->rpc.magic = RPC_MAGIC;
    arg->rpc.dir = SAMGR_RPC_CALL;
    arg->rpc.id = SAMGR_RPC_GET_SESSION;
    arg->rpc.size = sizeof(*arg) + strlen(name) + 1;
    strcpy(arg->name, name);

    if (SamgrRpcIoWrite(g_txBuf, arg->rpc.size) <= 0) {
        pthread_mutex_unlock(&g_rpcMtx);
        return INVALID_SESSION_ID;
    }
    pthread_cond_wait(&g_rpcCond, &g_rpcMtx);
    arg = (SamgrRpcGetSessionArg *)g_rxBuf;
    int32_t ret = arg->ret;
    pthread_mutex_unlock(&g_rpcMtx);

    return ret;
}

int SAMGR_SubscribeTopic(const Topic *topic, Consumer *consumer)
{
    if (topic == NULL || consumer == NULL) {
        return EC_INVALID;
    }

    uint32_t notifyToken = GetOrCreateNotifyToken(consumer->Notify);
    if (notifyToken == 0) {
        return EC_NOMEMORY;
    }

    pthread_mutex_lock(&g_rpcMtx);
    SamgrRpcSubscribeTopicArg *arg = (SamgrRpcSubscribeTopicArg *)g_txBuf;
    memset(g_txBuf, 0, sizeof(g_txBuf));

    arg->rpc.magic = RPC_MAGIC;
    arg->rpc.dir = SAMGR_RPC_CALL;
    arg->rpc.id = SAMGR_RPC_SUBSCRIBE_TOPIC;
    arg->rpc.size = sizeof(*arg);
    arg->topic = *topic;
    arg->consumer = ToRpcConsumer(consumer, notifyToken);

    if (SamgrRpcIoWrite(g_txBuf, arg->rpc.size) <= 0) {
        pthread_mutex_unlock(&g_rpcMtx);
        return EC_INVALID;
    }
    pthread_cond_wait(&g_rpcCond, &g_rpcMtx);
    arg = (SamgrRpcSubscribeTopicArg *)g_rxBuf;
    int ret = arg->ret;
    pthread_mutex_unlock(&g_rpcMtx);

    PutTopic(topic, consumer);

    return ret;
}

Consumer SAMGR_UnsubscribeTopic(const Topic *topic, const Consumer *consumer)
{
    if (topic == NULL || consumer == NULL) {
        return (Consumer) {INVALID_IDENTITY, NULL, 0};
    }

    uint32_t notifyToken = GetOrCreateNotifyToken(consumer->Notify);
    if (notifyToken == 0) {
        return (Consumer) {INVALID_IDENTITY, NULL, 0};
    }

    pthread_mutex_lock(&g_rpcMtx);
    SamgrRpcUnSubscribeTopicArg *arg = (SamgrRpcUnSubscribeTopicArg *)g_txBuf;
    memset(g_txBuf, 0, sizeof(g_txBuf));

    arg->rpc.magic = RPC_MAGIC;
    arg->rpc.dir = SAMGR_RPC_CALL;
    arg->rpc.id = SAMGR_RPC_UNSUBSCRIBE_TOPIC;
    arg->rpc.size = sizeof(*arg);
    arg->topic = *topic;
    arg->consumer = ToRpcConsumer(consumer, notifyToken);

    if (SamgrRpcIoWrite(g_txBuf, arg->rpc.size) <= 0) {
        pthread_mutex_unlock(&g_rpcMtx);
        return (Consumer) {INVALID_IDENTITY, NULL, 0};
    }
    pthread_cond_wait(&g_rpcCond, &g_rpcMtx);
    arg = (SamgrRpcUnSubscribeTopicArg *)g_rxBuf;
    Consumer ret = FromRpcConsumer(&arg->ret);
    ret.Notify = FindNotifyHandler(arg->ret.notifyToken);
    pthread_mutex_unlock(&g_rpcMtx);

    PopTopic(topic, consumer);

    return ret;
}

static int32 SamgrSendRequestInner(const Identity *identity, const Request *request, uint32_t handlerToken)
{
    SamgrRpcSendRequestArg *arg = (SamgrRpcSendRequestArg *)g_txBuf;
    memset(g_txBuf, 0, sizeof(g_txBuf));

    arg->rpc.magic = RPC_MAGIC;
    arg->rpc.dir = SAMGR_RPC_CALL;
    arg->rpc.id = SAMGR_RPC_SEND_REQUEST;
    arg->rpc.size = sizeof(*arg) + request->len;
    arg->identity = ToRpcIdentity(identity);
    arg->request = ToRpcRequest(request);
    arg->handlerToken = handlerToken;
    if (request->len > 0) {
        arg->offsetRequestData = sizeof(*arg);
        memcpy(g_txBuf + sizeof(*arg), request->data, request->len);
        free(request->data);
    }

    if (SamgrRpcIoWrite(g_txBuf, arg->rpc.size) <= 0) {
        return EC_INVALID;
    }
    pthread_cond_wait(&g_rpcCond, &g_rpcMtx);
    arg = (SamgrRpcSendRequestArg *)g_rxBuf;
    return arg->ret;
}

int32 SAMGR_SendRequest(const Identity *identity, const Request *request, Handler handler)
{
    uint32_t handlerToken = 0;
    if (handler != NULL) {
        pthread_mutex_lock(&g_tokenMtx);
        handlerToken = RegisterRequestHandlerLocked(handler, NULL);
        pthread_mutex_unlock(&g_tokenMtx);
        if (handlerToken == 0) {
            return EC_NOMEMORY;
        }
    }

    pthread_mutex_lock(&g_rpcMtx);
    int32 ret = SamgrSendRequestInner(identity, request, handlerToken);
    pthread_mutex_unlock(&g_rpcMtx);

    if (ret == EC_INVALID && handlerToken != 0) {
        pthread_mutex_lock(&g_tokenMtx);
        RemoveRequestHandlerLocked(handlerToken);
        pthread_mutex_unlock(&g_tokenMtx);
    }

    return ret;
}

int32 SAMGR_SendRequestSync(const Identity *identity, const Request *request, Handler handler)
{
    sem_t sem;
    sem_init(&sem, 0, 0);

    pthread_mutex_lock(&g_tokenMtx);
    uint32_t handlerToken = RegisterRequestHandlerLocked(handler, &sem);
    pthread_mutex_unlock(&g_tokenMtx);
    if (handlerToken == 0) {
        sem_destroy(&sem);
        return EC_NOMEMORY;
    }

    pthread_mutex_lock(&g_rpcMtx);
    int32 rc = SamgrSendRequestInner(identity, request, handlerToken);
    pthread_mutex_unlock(&g_rpcMtx);

    if (rc == EC_INVALID) {
        pthread_mutex_lock(&g_tokenMtx);
        RemoveRequestHandlerLocked(handlerToken);
        pthread_mutex_unlock(&g_tokenMtx);
        sem_destroy(&sem);
        return rc;
    }

    sem_wait(&sem);
    sem_destroy(&sem);
    return rc;
}

Identity SAMGR_GetIdentity(const char *serviceName, const char *feature)
{
    pthread_mutex_lock(&g_rpcMtx);
    SamgrRpcGetIdentityArg *arg = (SamgrRpcGetIdentityArg *)g_txBuf;
    memset(g_txBuf, 0, sizeof(g_txBuf));

    arg->rpc.magic = RPC_MAGIC;
    arg->rpc.dir = SAMGR_RPC_CALL;
    arg->rpc.id = SAMGR_RPC_GET_IDENTITY;
    arg->rpc.size = sizeof(*arg);
    if (serviceName != NULL) {
        arg->rpc.size += strlen(serviceName) + 1;
        arg->offsetServiceName = sizeof(*arg);
        arg->offsetFeature = sizeof(*arg) + strlen(serviceName) + 1;
        memcpy(g_txBuf + sizeof(*arg), serviceName, strlen(serviceName));
    } else {
        arg->rpc.size += 1;
        arg->offsetServiceName = sizeof(*arg);
        arg->offsetFeature = sizeof(*arg) + 1;
    }

    if (feature != NULL) {
        arg->rpc.size += strlen(feature) + 1;
        memcpy(g_txBuf + arg->offsetFeature, feature, strlen(feature));
    } else {
        arg->rpc.size += 1;
    }

    if (SamgrRpcIoWrite(g_txBuf, arg->rpc.size) <= 0) {
        pthread_mutex_unlock(&g_rpcMtx);
        return (Identity) {INVALID_INDEX, INVALID_INDEX, NULL};
    }
    pthread_cond_wait(&g_rpcCond, &g_rpcMtx);
    arg = (SamgrRpcGetIdentityArg *)g_rxBuf;
    Identity ret = FromRpcIdentity(&arg->ret);
    pthread_mutex_unlock(&g_rpcMtx);

    return ret;
}

int32_t SAMGR_AddSessionBinder(int32_t sessionId, Binder *binder, const char *fmt, ...)
{
    uint32_t binderToken = RegisterBinder(binder);
    if (binder != NULL && binder->OnSessionClosed != NULL && binderToken == 0) {
        return EC_NOMEMORY;
    }

    pthread_mutex_lock(&g_rpcMtx);
    SamgrRpcAddSessionBinderArg *arg = (SamgrRpcAddSessionBinderArg *)g_txBuf;
    memset(g_txBuf, 0, sizeof(g_txBuf));

    arg->rpc.magic = RPC_MAGIC;
    arg->rpc.dir = SAMGR_RPC_CALL;
    arg->rpc.id = SAMGR_RPC_ADD_SESSION_BINDER;
    arg->rpc.size = sizeof(*arg) + 1;
    arg->binder.onSessionClosedToken = binderToken;
    arg->sessionId = sessionId;
    if (fmt != NULL) {
        va_list args;
        va_start(args, fmt);
        vsnprintf(arg->name, sizeof(g_txBuf) - sizeof(*arg), fmt, args);
        va_end(args);
        arg->rpc.size += strlen(arg->name);
    }

    if (SamgrRpcIoWrite(g_txBuf, arg->rpc.size) <= 0) {
        pthread_mutex_unlock(&g_rpcMtx);
        if (binderToken != 0) {
            RemoveBinder(binderToken);
        }
        return INVALID_SESSION_ID;
    }
    pthread_cond_wait(&g_rpcCond, &g_rpcMtx);
    arg = (SamgrRpcAddSessionBinderArg *)g_rxBuf;
    int32_t ret = arg->ret;
    pthread_mutex_unlock(&g_rpcMtx);

    if (ret != EC_SUCCESS && binderToken != 0) {
        RemoveBinder(binderToken);
    }
    return ret;
}

void SAMGR_RpcCleanUp(void)
{
    CleanSessions();
    CleanTopics();
}
