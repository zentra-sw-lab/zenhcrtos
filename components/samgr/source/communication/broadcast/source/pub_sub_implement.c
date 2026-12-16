/*
 * Copyright (c) 2020-2022 Huawei Device Co., Ltd.
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *     http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

#include "pub_sub_implement.h"

#if defined(_WIN32) || defined(__linux__)
    #include <string.h>
#elif defined(__HCRTOS__)
#include "securec.h"
#endif
#include "ohos_errno.h"
#include "memory_adapter.h"
#include "thread_adapter.h"
#include "samgr_lite.h"

static int AddTopic(IUnknown *iUnknown, const Topic *topic);
static int Subscribe(IUnknown *iUnknown, const Topic *topic, Consumer *consumer);
static Consumer ModifyConsumer(IUnknown *iUnknown, const Topic *topic, Consumer *oldConsumer, Consumer *newConsumer);
static Consumer Unsubscribe(IUnknown *iUnknown, const Topic *topic, const Consumer *consumer);
static BOOL Publish(IUnknown *iUnknown, const Topic *topic, uint8 *data, uint32 len);
static BOOL PublishDirect(IUnknown *iUnknown, const Topic *topic, uint8 *data, uint32 len);
static void DefaultHandle(const Request *request, const Response *response);
static BOOL ImmediatelyPublish(PubSubFeature *feature, const Topic *topic, const Request *request);

static PubSubImplement g_pubSubImplement = {
    DEFAULT_IUNKNOWN_ENTRY_BEGIN,
    .subscriber.AddTopic = AddTopic,
    .subscriber.Subscribe = Subscribe,
    .subscriber.ModifyConsumer = ModifyConsumer,
    .subscriber.Unsubscribe = Unsubscribe,
    .provider.Publish = Publish,
    .provider.PublishDirect = PublishDirect,
    DEFAULT_IUNKNOWN_ENTRY_END,
    .feature = NULL
};
PubSubImplement *BCE_CreateInstance(Feature *feature)
{
    g_pubSubImplement.feature = (PubSubFeature *)feature;
    return &g_pubSubImplement;
}

static BOOL IsConsumerEqual(const Consumer *current, const Consumer *other)
{
    if (current->rpcPriv != 0 || other->rpcPriv != 0)
        return  (current->rpcPriv == other->rpcPriv);
    else
        return  (current->Notify == other->Notify);
}

static int AddTopicLocked(IUnknown *iUnknown, const Topic *topic, PubSubImplement *broadcast)
{
    if (broadcast->feature->GetRelation(broadcast->feature, topic) != NULL) {
        return EC_FAILURE;
    }

    Relation *head = &broadcast->feature->relations;
    Relation *newRelation = (Relation *)SAMGR_Malloc(sizeof(Relation));
    if (newRelation == NULL) {
        return EC_NOMEMORY;
    }
    newRelation->topic = *topic;
    newRelation->callbacks.consumer = (Consumer){INVALID_IDENTITY, NULL, 0};
    UtilsListInit(&newRelation->callbacks.node);

    pthread_rwlock_wrlock(&broadcast->feature->rwlock);
    UtilsListAdd(&head->node, &(newRelation->node));
    pthread_rwlock_unlock(&broadcast->feature->rwlock);
    return EC_SUCCESS;
}

static int AddTopic(IUnknown *iUnknown, const Topic *topic)
{
    if (iUnknown == NULL || topic == NULL) {
        return EC_INVALID;
    }
    PubSubImplement *broadcast = GET_OBJECT(iUnknown, PubSubImplement, iUnknown);
    if (broadcast->feature == NULL || broadcast->feature->GetRelation == NULL) {
        return EC_FAILURE;
    }
    int ret = AddTopicLocked(iUnknown, topic, broadcast);
    return ret;
}

static int SubscribeLocked(IUnknown *iUnknown, const Topic *topic, Consumer *consumer, PubSubImplement *broadcast)
{
    pthread_mutex_lock(&broadcast->feature->lock);
    Relation *relation = broadcast->feature->GetRelation(broadcast->feature, topic);
    if (relation == NULL) {
        AddTopicLocked(iUnknown, topic, broadcast);
        relation = broadcast->feature->GetRelation(broadcast->feature, topic);
    }
    pthread_mutex_unlock(&broadcast->feature->lock);

    pthread_rwlock_rdlock(&broadcast->feature->rwlock);
    ConsumerNode *item = NULL;
    UTILS_DL_LIST_FOR_EACH_ENTRY(item, &relation->callbacks.node, ConsumerNode, node) {
        if (IsConsumerEqual(&item->consumer, consumer)) {
            pthread_rwlock_unlock(&broadcast->feature->rwlock);
            return EC_ALREADY_SUBSCRIBED;
        }
    }
    pthread_rwlock_unlock(&broadcast->feature->rwlock);
    ConsumerNode *consumerNode = (ConsumerNode *)SAMGR_Malloc(sizeof(ConsumerNode));
    if (consumerNode == NULL) {
        return EC_NOMEMORY;
    }

    UtilsListInit(&consumerNode->node);
    consumerNode->consumer = *consumer;
    pthread_rwlock_wrlock(&broadcast->feature->rwlock);
    ConsumerNode *head = &relation->callbacks;
    UtilsListAdd(&head->node, &consumerNode->node);
    pthread_rwlock_unlock(&broadcast->feature->rwlock);
    return EC_SUCCESS;
}

static int Subscribe(IUnknown *iUnknown, const Topic *topic, Consumer *consumer)
{
    if (iUnknown == NULL || topic == NULL || consumer == NULL) {
        return EC_INVALID;
    }

    PubSubImplement *broadcast = GET_OBJECT(iUnknown, PubSubImplement, iUnknown);
    if (broadcast->feature == NULL || broadcast->feature->GetRelation == NULL) {
        return EC_FAILURE;
    }
    int ret = SubscribeLocked(iUnknown, topic, consumer, broadcast);
    return ret;
}

static Consumer ModifyConsumerLocked(IUnknown *iUnknown, const Topic *topic, Consumer *oldConsumer, Consumer *newConsumer, PubSubImplement *broadcast)
{
    Relation *relation = broadcast->feature->GetRelation(broadcast->feature, topic);
    if (relation == NULL) {
        return (Consumer) {INVALID_IDENTITY, NULL, 0};
    }

    pthread_rwlock_wrlock(&broadcast->feature->rwlock);
    ConsumerNode *item = NULL;
    UTILS_DL_LIST_FOR_EACH_ENTRY(item, &relation->callbacks.node, ConsumerNode, node) {
        if (IsConsumerEqual(&item->consumer, oldConsumer)) {
            Consumer older = item->consumer;
            item->consumer = *newConsumer;
            pthread_rwlock_unlock(&broadcast->feature->rwlock);
            return older;
        }
    }
    pthread_rwlock_unlock(&broadcast->feature->rwlock);
    return (Consumer) {INVALID_IDENTITY, NULL, 0};
}

static Consumer ModifyConsumer(IUnknown *iUnknown, const Topic *topic, Consumer *oldConsumer, Consumer *newConsumer)
{
    if (iUnknown == NULL || topic == NULL || oldConsumer == NULL || newConsumer == NULL) {
        return (Consumer) {INVALID_IDENTITY, NULL, 0};
    }

    PubSubImplement *broadcast = GET_OBJECT(iUnknown, PubSubImplement, iUnknown);
    if (broadcast->feature == NULL || broadcast->feature->GetRelation == NULL) {
        return (Consumer) {INVALID_IDENTITY, NULL, 0};
    }
    Consumer ret = ModifyConsumerLocked(iUnknown, topic, oldConsumer, newConsumer, broadcast);
    return ret;
}

static Consumer UnsubscribeLocked(IUnknown *iUnknown, const Topic *topic, const Consumer *consumer, PubSubImplement *broadcast)
{
    Relation *relation = broadcast->feature->GetRelation(broadcast->feature, topic);
    if (relation == NULL) {
        return (Consumer) {INVALID_IDENTITY, NULL, 0};
    }
    pthread_rwlock_wrlock(&broadcast->feature->rwlock);
    ConsumerNode *item = NULL;
    UTILS_DL_LIST_FOR_EACH_ENTRY(item, &relation->callbacks.node, ConsumerNode, node) {
        if (IsConsumerEqual(&item->consumer, consumer)) {
            UtilsListDelete(&item->node);
            break;
        }
    }
    pthread_rwlock_unlock(&broadcast->feature->rwlock);
    if (item == &relation->callbacks || item == NULL) {
        return (Consumer) {INVALID_IDENTITY, NULL, 0};
    }
    Consumer oldConsumer = item->consumer;
    SAMGR_Free(item);
    return oldConsumer;
}

static Consumer Unsubscribe(IUnknown *iUnknown, const Topic *topic, const Consumer *consumer)
{
    if (iUnknown == NULL || topic == NULL || consumer == NULL) {
        return (Consumer) {INVALID_IDENTITY, NULL, 0};
    }

    PubSubImplement *broadcast = GET_OBJECT(iUnknown, PubSubImplement, iUnknown);
    if (broadcast->feature == NULL || broadcast->feature->GetRelation == NULL) {
        return (Consumer) {INVALID_IDENTITY, NULL, 0};
    }
    Consumer ret = UnsubscribeLocked(iUnknown, topic, consumer, broadcast);
    return ret;
}

static BOOL Publish(IUnknown *iUnknown, const Topic *topic, uint8 *data, uint32 len)
{
    PubSubImplement *broadcast = GET_OBJECT(iUnknown, PubSubImplement, iUnknown);
    PubSubFeature *feature = broadcast->feature;
    if (feature == NULL) {
        return FALSE;
    }

    Request request = {MSG_PUBLISH, 0, NULL, *(uint32 *)topic, 0};
    if (data != NULL && len > 0) {
        request.data = (uint8 *)SAMGR_Malloc(len);
        if (request.data == NULL) {
            return FALSE;
        }
        request.len = len;
        // There is no problem, the request.data length is equal the input data length.
        memcpy(request.data, data, len);
    }

    if (!ImmediatelyPublish(feature, topic, &request)) {
        (void)SAMGR_Free(request.data);
        request.data = NULL;
        request.len = 0;
        return FALSE;
    }
    return TRUE;
}

static BOOL PublishDirect(IUnknown *iUnknown, const Topic *topic, uint8 *data, uint32 len)
{
    PubSubImplement *broadcast = GET_OBJECT(iUnknown, PubSubImplement, iUnknown);
    PubSubFeature *feature = broadcast->feature;
    if (feature == NULL) {
        if (data != NULL && len > 0)
            (void)SAMGR_Free(data);
        return FALSE;
    }

    Request request = {MSG_PUBLISH, 0, NULL, *(uint32 *)topic, 0};
    request.len = len;
    request.data = data;

    if (!ImmediatelyPublish(feature, topic, &request)) {
        (void)SAMGR_Free(request.data);
        request.data = NULL;
        request.len = 0;
        return FALSE;
    }
    return TRUE;
}

static BOOL ImmediatelyPublish(PubSubFeature *feature, const Topic *topic, const Request *request)
{
    if (feature->GetRelation == NULL) {
        return FALSE;
    }

    Relation *relation = feature->GetRelation(feature, topic);
    if (relation == NULL) {
        return FALSE;
    }

    if (UtilsListEmpty(&relation->callbacks.node)) {
        return FALSE;
    }

    BOOL needAync = FALSE;
    ConsumerNode *item = NULL;
    uint32 *token = NULL;
    pthread_rwlock_rdlock(&feature->rwlock);
    UTILS_DL_LIST_FOR_EACH_ENTRY(item, &relation->callbacks.node, ConsumerNode, node) {
        if (item->consumer.identity.serviceId == INVALID_INDEX) {
            needAync = TRUE;
            continue;
        }

        Response response = {&item->consumer, 0, NULL};
        int ret = SAMGR_SendSharedDirectRequest(&item->consumer.identity, request, &response, &token, DefaultHandle);
        if (ret != EC_SUCCESS) {
            needAync = FALSE;
            break;
        }
    }
    if (needAync) {
        token = SAMGR_SendSharedRequest(&feature->identity, request, token, NULL);
    }
    pthread_rwlock_unlock(&feature->rwlock);
    return (token != NULL);
}

static void DefaultHandle(const Request *request, const Response *response)
{
    Consumer *consumer = (Consumer *)response->data;
    if (consumer == NULL || consumer->Notify == NULL || g_pubSubImplement.feature == NULL) {
        return;
    }

    // wait ImmediatelyPublish finished.
    pthread_rwlock_rdlock(&g_pubSubImplement.feature->rwlock);
    pthread_rwlock_unlock(&g_pubSubImplement.feature->rwlock);
    Topic topic = request->msgValue;
    consumer->Notify(consumer, &topic, request);
}

static PubSubInterface *g_fapi;
static void __GetFapi(void)
{
    IUnknown *iUnknown = SAMGR_GetInstance()->GetFeatureApi(BROADCAST_SERVICE, PUB_SUB_FEATURE);
    if (iUnknown == NULL)
        return;
    int result = iUnknown->QueryInterface(iUnknown, DEFAULT_VERSION, (void **)&g_fapi);
}

BOOL SAMGR_Publish(const Topic *topic, uint8 *data, uint32 len)
{
    if (!g_fapi)
        __GetFapi();
    if (!g_fapi)
        return FALSE;
    return g_fapi->provider.Publish((IUnknown *)g_fapi, topic, data, len);
}

BOOL SAMGR_PublishDirect(const Topic *topic, uint8 *data, uint32 len)
{
    if (!g_fapi)
        __GetFapi();
    if (!g_fapi) {
        if (data != NULL && len > 0)
            (void)SAMGR_Free(data);
        return FALSE;
    }
    return g_fapi->provider.PublishDirect((IUnknown *)g_fapi, topic, data, len);
}

int SAMGR_AddTopic(const Topic *topic)
{
    if (!g_fapi)
        __GetFapi();
    if (!g_fapi)
        return EC_INVALID;
    return g_fapi->subscriber.AddTopic((IUnknown *)g_fapi, topic);
}

int SAMGR_SubscribeTopic(const Topic *topic, Consumer *consumer)
{
    if (!g_fapi)
        __GetFapi();
    if (!g_fapi)
        return EC_INVALID;
    return g_fapi->subscriber.Subscribe((IUnknown *)g_fapi, topic, consumer);
}

Consumer SAMGR_UnsubscribeTopic(const Topic *topic, const Consumer *consumer)
{
    if (!g_fapi)
        __GetFapi();
    if (!g_fapi)
        return (Consumer) {INVALID_IDENTITY, NULL, 0};
    return g_fapi->subscriber.Unsubscribe((IUnknown *)g_fapi, topic, consumer);
}
