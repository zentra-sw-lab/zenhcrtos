#ifndef SAMGR_RPC_PROTOCOL_H
#define SAMGR_RPC_PROTOCOL_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define RPC_MAGIC (0xfeeddeefU)
#define RPC_MAGIC_0 (0xef)
#define RPC_MAGIC_1 (0xde)
#define RPC_MAGIC_2 (0xed)
#define RPC_MAGIC_3 (0xfe)

enum SamgrRpcDir {
    SAMGR_RPC_CALL = 1,
    SAMGR_RPC_RET = 2,
};

typedef enum SamgrRpcId {
    SAMGR_RPC_GET_IDENTITY = 0x1000,
    SAMGR_RPC_SEND_REQUEST,
    SAMGR_RPC_SUBSCRIBE_TOPIC,
    SAMGR_RPC_UNSUBSCRIBE_TOPIC,
    SAMGR_RPC_CREATE_SESSION,
    SAMGR_RPC_CLOSE_SESSION,
    SAMGR_RPC_GET_SESSION,
    SAMGR_RPC_REQUEST_CALLBACK,
    SAMGR_RPC_NOTIFY_CALLBACK,
    SAMGR_RPC_ON_SESSION_CLOSED,
    SAMGR_RPC_ADD_SESSION_BINDER,
} SamgrRpcId;

#pragma pack(push, 1)

typedef struct {
    uint32_t magic;
    uint32_t size;
    uint32_t dir;
    uint32_t id;
} SamgrRpcArg;

typedef struct {
    int16_t serviceId;
    int16_t featureId;
    uint64_t queueId;
} SamgrRpcIdentity;

typedef struct {
    int32_t msgId;
    uint32_t len;
    uint64_t dataValue;
    uint32_t msgValue;
    uint64_t opaque;
    uint32_t syncPriv1;
    uint32_t syncPriv2;
    uint32_t rpcPriv;
} SamgrRpcRequest;

typedef struct {
    uint64_t dataValue;
    uint32_t len;
    uint64_t reply;
} SamgrRpcResponse;

typedef struct {
    SamgrRpcIdentity identity;
    uint32_t notifyToken;
    uint32_t rpcPriv;
} SamgrRpcConsumer;

typedef struct {
    uint32_t onSessionClosedToken;
    uint32_t reserved;
} SamgrRpcBinder;

typedef struct {
    SamgrRpcArg rpc;
    int32_t ret;
    char name[0];
} SamgrRpcCreateSessionArg;

typedef struct {
    SamgrRpcArg rpc;
    int32_t ret;
    int32_t sessionId;
} SamgrRpcCloseSessionArg;

typedef struct {
    SamgrRpcArg rpc;
    int32_t ret;
    char name[0];
} SamgrRpcGetSessionArg;

typedef struct {
    SamgrRpcArg rpc;
    SamgrRpcIdentity ret;
    uint32_t offsetServiceName;
    uint32_t offsetFeature;
} SamgrRpcGetIdentityArg;

typedef struct {
    SamgrRpcArg rpc;
    int32_t ret;
    SamgrRpcIdentity identity;
    SamgrRpcRequest request;
    uint32_t handlerToken;
    uint32_t offsetRequestData;
} SamgrRpcSendRequestArg;

typedef struct {
    SamgrRpcArg rpc;
    int32_t ret;
    uint32_t topic;
    SamgrRpcConsumer consumer;
} SamgrRpcSubscribeTopicArg;

typedef struct {
    SamgrRpcArg rpc;
    SamgrRpcConsumer ret;
    uint32_t topic;
    SamgrRpcConsumer consumer;
} SamgrRpcUnSubscribeTopicArg;

typedef struct {
    SamgrRpcArg rpc;
    SamgrRpcRequest request;
    SamgrRpcResponse response;
    uint32_t offsetRequestData;
    uint32_t offsetResponseData;
} SamgrRpcRequestCallbackArg;

typedef struct {
    SamgrRpcArg rpc;
    SamgrRpcConsumer consumer;
    uint32_t topic;
    SamgrRpcRequest request;
    uint32_t offsetRequestData;
} SamgrRpcNotifyCallbackArg;

typedef struct {
    SamgrRpcArg rpc;
    int32_t sessionId;
    SamgrRpcBinder binder;
} SamgrRpcOnSessionClosedArg;

typedef struct {
    SamgrRpcArg rpc;
    int32_t ret;
    int32_t sessionId;
    SamgrRpcBinder binder;
    char name[0];
} SamgrRpcAddSessionBinderArg;

#pragma pack(pop)

#ifdef __cplusplus
}
#endif

#endif /* SAMGR_RPC_PROTOCOL_H */
