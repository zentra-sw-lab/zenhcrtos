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
 * @file FreeRTOS_POSIX_signal.c
 * @brief Signal handling functions for RTOS compatibility.
 *
 * This file implements signal handling functions that are not part of the
 * base FreeRTOS+POSIX implementation but are needed for compatibility with
 * Linux/Android code ported to RTOS.
 */

/* C standard library includes. */
#include <signal.h>
#include <errno.h>
#include <stdint.h>

/* FreeRTOS+POSIX includes. */
#include "FreeRTOS_POSIX.h"
#include "FreeRTOS_POSIX/errno.h"
#include "FreeRTOS_POSIX/pthread.h"
#include "FreeRTOS_POSIX/signal.h"
#include "FreeRTOS_POSIX_internal.h"

/*-----------------------------------------------------------*/

/**
 * @brief Examine and change a signal action.
 *
 * @see http://pubs.opengroup.org/onlinepubs/9699919799/functions/sigaction.html
 *
 * @param signum Signal number
 * @param act Pointer to new signal action (can be NULL)
 * @param oldact Pointer to store old signal action (can be NULL)
 * @return 0 on success, -1 on error
 */
int sigaction( int signum,
               const struct sigaction * act,
               struct sigaction * oldact )
{
    pthread_t xCurrentThread = pthread_self();
    pthread_internal_t * pxThread = ( pthread_internal_t * ) xCurrentThread;

    /* Validate signal number */
    if( signum < 0 || signum >= PTHREAD_MAX_SIGNALS )
    {
        errno = EINVAL;
        return -1;
    }

    /* If we have a valid thread context, store per-thread signal handler */
    if( pxThread != NULL && pxThread->xTaskHandle != NULL )
    {
        if( oldact != NULL )
        {
            /* Get old handler from thread's signal handler table */
            oldact->sa_handler = pxThread->pxSignalHandlers[signum];
            oldact->sa_flags = 0;
            sigemptyset( &oldact->sa_mask );
        }

        if( act != NULL )
        {
            /* Store new handler in thread's signal handler table */
            pxThread->pxSignalHandlers[signum] = act->sa_handler;
        }

        return 0;
    }

    /* Fallback to global signal() if not in a pthread context */
    if( oldact != NULL )
    {
        /* Try to get old handler using signal() */
        void ( *old_handler )( int ) = signal( signum, SIG_IGN );

        if( old_handler != SIG_ERR )
        {
            /* Restore it */
            signal( signum, old_handler );

            /* Fill oldact with what we can */
            oldact->sa_handler = old_handler;
            oldact->sa_flags = 0;
            sigemptyset( &oldact->sa_mask );
        }
    }

    if( act != NULL )
    {
        /* Set new handler using signal() */
        void ( *new_handler )( int ) = act->sa_handler;

        if( signal( signum, new_handler ) == SIG_ERR )
        {
            errno = EINVAL;
            return -1;
        }
    }

    return 0;
}

/*-----------------------------------------------------------*/

