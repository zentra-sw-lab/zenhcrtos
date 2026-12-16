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
#include "thread_adapter.h"
#include "common.h"
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <freertos/semphr.h>

MutexId MUTEX_InitValue()
{
    return xSemaphoreCreateMutex();
}

void MUTEX_Lock(MutexId mutex)
{
    if (mutex == NULL) {
        return;
    }
    xSemaphoreTake(mutex, portMAX_DELAY);
}

void MUTEX_Unlock(MutexId mutex)
{
    if (mutex == NULL) {
        return;
    }
    xSemaphoreGive(mutex);
}

void MUTEX_GlobalLock(void)
{
    vTaskSuspendAll();
}

void MUTEX_GlobalUnlock(void)
{
    xTaskResumeAll();
}

ThreadId THREAD_Create(Runnable run, void *argv, const ThreadAttr *attr)
{
    TaskHandle_t rtos_task = NULL;
    BaseType_t ret;

    ret = xTaskCreate((TaskFunction_t)run, attr->name, (configSTACK_DEPTH_TYPE)attr->stackSize, argv, attr->priority, &rtos_task);
    if (ret == pdTRUE)
        return rtos_task;
    else
        return NULL;
}

int THREAD_Total(void)
{
    return uxTaskGetNumberOfTasks();
}

void *THREAD_GetThreadLocal(void)
{
    return pvTaskGetThreadLocalStoragePointer(NULL, configTHREAD_LOCAL_STORAGE_POINTER_IDX_SAMGR);
}

void THREAD_SetThreadLocal(const void *local)
{
    vTaskSetThreadLocalStoragePointer(NULL, configTHREAD_LOCAL_STORAGE_POINTER_IDX_SAMGR, (void *)local);
}

int osThreadGetId(void)
{
    return 0;
}
