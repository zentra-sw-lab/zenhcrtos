/****************************************************************************
 * include/nuttx/mutex.h
 *
 * Licensed to the Apache Software Foundation (ASF) under one or more
 * contributor license agreements.  See the NOTICE file distributed with
 * this work for additional information regarding copyright ownership.  The
 * ASF licenses this file to you under the Apache License, Version 2.0 (the
 * "License"); you may not use this file except in compliance with the
 * License.  You may obtain a copy of the License at
 *
 *   http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS, WITHOUT
 * WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.  See the
 * License for the specific language governing permissions and limitations
 * under the License.
 *
 ****************************************************************************/

#ifndef __INCLUDE_NUTTX_MUTEX_H
#define __INCLUDE_NUTTX_MUTEX_H

/****************************************************************************
 * Included Files
 ****************************************************************************/

#include <assert.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <kernel/module.h>

typedef StaticSemaphore_t mutex_t;

#define nxmutex_init(mutex) xSemaphoreCreateMutexStatic((StaticQueue_t *)(mutex))

#define nxmutex_destroy(mutex)                                                   \
	do {                                                                   \
	} while (0)

#define nxmutex_lock(lock)                                                       \
	({                                                                     \
		int ___ret = 0;                                                 \
		xSemaphoreTake((QueueHandle_t)(lock), portMAX_DELAY);          \
		___ret;                                                        \
	})

#define nxmutex_unlock(lock)                                                     \
	({                                                                     \
		int ___ret = 0;                                                \
		xSemaphoreGive((QueueHandle_t)(lock));                         \
		___ret;                                                        \
	})

#endif /* __INCLUDE_NUTTX_SEMAPHORE_H */
