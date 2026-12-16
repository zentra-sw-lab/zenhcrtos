/*
 * Amazon FreeRTOS POSIX V1.1.0
 * Copyright (C) 2018 Amazon.com, Inc. or its affiliates.  All Rights Reserved.
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy of
 * this software and associated documentation files (the "Software"), to deal in
 * the Software without restriction, including without limitation the rights to
 * use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies of
 * the Software, and to permit persons to whom the Software is furnished to do so,
 * subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in all
 * copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS
 * FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR
 * COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER
 * IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN
 * CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
 *
 * http://aws.amazon.com/freertos
 * http://www.FreeRTOS.org
 */

/**
 * @file FreeRTOS_POSIX_pthread_extended.c
 * @brief Extended pthread functions for RTOS compatibility.
 *
 * This file implements additional pthread functions that are not part of the
 * base FreeRTOS+POSIX implementation but are needed for compatibility with
 * Linux/Android code ported to RTOS.
 */

/* C standard library includes. */
#include <stddef.h>
#include <stdint.h>
#include <errno.h>
#include <signal.h>

/* FreeRTOS includes. */
#include "FreeRTOS.h"
#include "task.h"

/* FreeRTOS+POSIX includes. */
#include "FreeRTOS_POSIX.h"
#include "FreeRTOS_POSIX/errno.h"
#include "FreeRTOS_POSIX/pthread.h"
#include "FreeRTOS_POSIX/sched.h"
#include "FreeRTOS_POSIX_internal.h"

/*-----------------------------------------------------------*/

/**
 * @brief Get the scheduling policy attribute from thread attributes object.
 *
 * @see http://pubs.opengroup.org/onlinepubs/9699919799/functions/pthread_attr_getschedpolicy.html
 *
 * @param attr Thread attributes object
 * @param policy Pointer to store the scheduling policy
 * @return 0 on success, error code on failure
 */
int pthread_attr_getschedpolicy( const pthread_attr_t * attr,
                                  int * policy )
{
    if( ( attr == NULL ) || ( policy == NULL ) )
    {
        errno = EINVAL;
        return -1;
    }

    /* FreeRTOS+POSIX doesn't fully support scheduling policies.
     * Return SCHED_OTHER as default. */
    *policy = SCHED_OTHER;
    return 0;
}

/*-----------------------------------------------------------*/

/**
 * @brief Set the inherit scheduling attribute in thread attributes object.
 *
 * @see http://pubs.opengroup.org/onlinepubs/9699919799/functions/pthread_attr_setinheritsched.html
 *
 * @param attr Thread attributes object
 * @param inherit Scheduling inheritance flag (PTHREAD_INHERIT_SCHED or PTHREAD_EXPLICIT_SCHED)
 * @return 0 on success, error code on failure
 */
int pthread_attr_setinheritsched( pthread_attr_t * attr,
                                   int inherit )
{
    if( attr == NULL )
    {
        errno = EINVAL;
        return -1;
    }

    /* FreeRTOS+POSIX doesn't fully support scheduling inheritance.
     * Just return success as a stub. */
    ( void ) inherit; /* Unused parameter */
    return 0;
}

/*-----------------------------------------------------------*/

/**
 * @brief Task notification index for signal delivery.
 * This index is used to deliver signals to specific threads via FreeRTOS task notifications.
 */
#ifndef configTASK_NOTIFICATION_PTHREAD_SIGNAL
#error "configTASK_NOTIFICATION_PTHREAD_SIGNAL is not defined, but required for signal delivery"
#endif

/**
 * @brief Send a signal to a thread.
 *
 * @see http://pubs.opengroup.org/onlinepubs/9699919799/functions/pthread_kill.html
 *
 * @param thread Thread ID
 * @param sig Signal number (0 to check if thread exists, non-zero to send signal)
 * @return 0 on success, error code on failure
 * @retval ESRCH - The value specified by thread does not refer to an existing thread.
 * @retval EINVAL - The value of the sig argument is an invalid or unsupported signal number.
 * 
 * @note This implementation uses FreeRTOS task notifications to deliver signals
 *       to the target thread. The signal handler will be called in the target
 *       thread's context, not the caller's context.
 */
int pthread_kill( pthread_t thread,
                  int sig )
{
    pthread_internal_t * pxThread = ( pthread_internal_t * ) thread;
    TaskHandle_t xTaskHandle = NULL;
    eTaskState xTaskState;
    BaseType_t xNotifyResult;
    
    /* Validate thread parameter */
    if( (void *)thread == NULL )
    {
        errno = ESRCH;
        return -1;
    }
    
    /* Validate signal number */
    if( sig < 0 || sig >= PTHREAD_MAX_SIGNALS )
    {
        errno = EINVAL;
        return -1;
    }
    
    /* Get task handle from thread structure */
    xTaskHandle = pxThread->xTaskHandle;
    
    /* Check if task handle is valid */
    if( xTaskHandle == NULL )
    {
        errno = ESRCH;
        return -1;
    }
    
    /* Check task state to verify thread exists */
    xTaskState = eTaskGetState( xTaskHandle );
    
    /* If task state is invalid (eDeleted or eInvalid), thread doesn't exist */
    if( xTaskState == eDeleted || xTaskState == eInvalid )
    {
        errno = ESRCH;
        return -1;
    }
    
    /* If sig == 0, we only check if thread exists (already verified above) */
    if( sig == 0 )
    {
        /* Thread exists, return success */
        return 0;
    }
    
    /* Mark signal as pending in the thread structure */
    pxThread->ulPendingSignals |= ( 1UL << sig );
    
    /* Send task notification to the target thread with signal number as value.
     * Use eSetBits to set the signal bit without overwriting other pending signals. */
    xNotifyResult = xTaskNotifyIndexed( xTaskHandle,
                                        configTASK_NOTIFICATION_PTHREAD_SIGNAL,
                                        ( 1UL << sig ),
                                        eSetBits );
    
    if( xNotifyResult != pdPASS )
    {
        /* Failed to notify the task */
        pxThread->ulPendingSignals &= ~( 1UL << sig );
        errno = ESRCH;
        return -1;
    }
    
    return 0;
}

/*-----------------------------------------------------------*/

