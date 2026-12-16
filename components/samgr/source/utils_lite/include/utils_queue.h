#ifndef LITE_UTILS_QUEUE_H
#define LITE_UTILS_QUEUE_H

#include "ohos_types.h"
#include "ohos_errno.h"
#include "common.h"

#ifdef __cplusplus
#if __cplusplus
extern "C" {
#endif
#endif

MQueueId QUEUE_Create(const char *name, int size, int count);

int QUEUE_Put(MQueueId queueId, const void *element, uint8 pri, int timeout);

int QUEUE_Pop(MQueueId queueId, void *element, uint8 *pri, int timeout);

int QUEUE_TryPop(MQueueId queueId, void *element, uint8 *pri);

int QUEUE_Destroy(MQueueId queueId);

#ifdef __cplusplus
#if __cplusplus
}
#endif
#endif

#endif /* LITE_UTILS_QUEUE_H */
