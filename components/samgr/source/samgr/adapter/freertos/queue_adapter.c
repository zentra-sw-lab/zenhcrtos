/*
 * Copyright (c) 2020 Huawei Device Co., Ltd.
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
#include "queue_adapter.h"
#include <ohos_types.h>
#include <ohos_errno.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>

MQueueId QUEUE_Create(const char *name, int size, int count)
{
    (void)name;
    return (MQueueId)xQueueCreate(count, size);
}

int QUEUE_Put(MQueueId queueId, const void *element, uint8 pri, int timeout)
{
    uint32_t waitTime = (timeout <= 0) ? 0 : (uint32_t)timeout;
    BaseType_t ret = (pri > 0) ? xQueueSendToFront(queueId, element, waitTime)
                               : xQueueSendToBack(queueId, element, waitTime);
    if (ret != pdTRUE) {
        return EC_BUSBUSY;
    }
    return EC_SUCCESS;
}

int QUEUE_Pop(MQueueId queueId, void *element, uint8 *pri, int timeout)
{
    (void)pri;

    BaseType_t ret;
    uint32_t waitTime = (timeout <= 0) ? portMAX_DELAY : (uint32_t)timeout;
    ret = xQueueReceive(queueId, element, waitTime);
    if (ret == errQUEUE_EMPTY) {
        return EC_BUSBUSY;
    }
    return EC_SUCCESS;
}

int QUEUE_TryPop(MQueueId queueId, void *element, uint8 *pri)
{
    (void)pri;
    if (queueId == NULL || element == NULL) {
        return EC_INVALID;
    }

    BaseType_t ret = xQueueReceive(queueId, element, 0);
    if (ret != pdTRUE) {
        return EC_BUSBUSY;
    }
    return EC_SUCCESS;
}

int QUEUE_Destroy(MQueueId queueId)
{
    vQueueDelete(queueId);
    return EC_SUCCESS;
}
