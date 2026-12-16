/*
 * uMTP Responder
 * Copyright (c) 2018 - 2024 Viveris Technologies
 *
 * uMTP Responder is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public
 * License as published by the Free Software Foundation; either
 * version 3.0 of the License, or (at your option) any later version.
 *
 * uMTP Responder is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU
 * General Public License version 3 for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with uMTP Responder; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301  USA
 */

/**
 * @file   msgqueue.c
 * @brief  Message queue handler.
 * @author Jean-François DEL NERO <Jean-Francois.DELNERO@viveris.fr>
 */

#ifndef __linux__

#include "buildconf.h"

#include <inttypes.h>
#include <pthread.h>

#include <string.h>
#include <unistd.h>
#include <signal.h>

#include <sys/types.h>
#include <unistd.h>
#include <limits.h>
#include <stdio.h>
#include <errno.h>

#include "mtp.h"
#include "mtp_cfg.h"
#include "mtp_helpers.h"
#include "mtp_constant.h"
#include "mtp_datasets.h"
#include "mtp_ops_helpers.h"

#include "usb_gadget_fct.h"
#include "fs_handles_db.h"
#include "inotify.h"
#include "logs_out.h"

#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/semphr.h>
#include <freertos/task.h>
#include <kernel/lib/console.h>

#define MAX_MSG_SIZE 100

typedef struct mesg_buffer_ {
	long mesg_type;
	char mesg_text[MAX_MSG_SIZE];
} queue_msg_buf;

static QueueHandle_t umtprd_def_msgid = NULL;

void *msgqueue_gotsig(int sig, siginfo_t *info, void *ucontext)
{
	return NULL;
}

void* msgqueue_thread( void* arg )
{
	mtp_ctx * ctx;
	queue_msg_buf msg_buf;
	uint32_t handle[3];
	int store_index;
	// struct sigaction sa;

	ctx = (mtp_ctx *)arg;

	// sa.sa_handler = NULL;
	// sa.sa_sigaction =  (void *)msgqueue_gotsig;
	// sa.sa_flags = SA_SIGINFO;
	// sigemptyset(&sa.sa_mask);

	// if (sigaction(SIGUSR1, &sa, NULL) < 0)
	// {
	// 	return (void *)-1;
	// }

	PRINT_DEBUG("msgqueue_thread : Thread started");

	do
	{
		if(ctx->msgqueue_id == -1)
			break;
		
		if( xQueueReceive((QueueHandle_t)ctx->msgqueue_id, &msg_buf, portMAX_DELAY) != pdPASS)
			continue;

		PRINT_DEBUG("msgqueue_thread : New message received : %s",msg_buf.mesg_text);

		if (!strncmp(msg_buf.mesg_text,"addstorage:", 11)) {
			mtp_add_storage_from_line(ctx, &msg_buf.mesg_text[11], 0);
		}

		if (!strncmp(msg_buf.mesg_text,"rmstorage:", 10)) {
			mtp_remove_storage_from_line(ctx, &msg_buf.mesg_text[10], 0);
		}

		if(!strncmp((char*)&msg_buf.mesg_text,"mount:",6))
		{
			store_index = mtp_get_storage_index_by_name(ctx, (char*)&msg_buf.mesg_text + 6);

			if(store_index >= 0)
			{
				if( !pthread_mutex_lock( &ctx->inotify_mutex ) )
				{
					mount_store( ctx, store_index, 1 );

					handle[0] = ctx->storages[store_index].storage_id;

					mtp_push_event( ctx, MTP_EVENT_STORE_ADDED, 1, (uint32_t *)&handle );

					if( pthread_mutex_unlock( &ctx->inotify_mutex ) )
					{
						goto error;
					}
				}
			}
			else
			{
				PRINT_ERROR("msgqueue_thread : Store not found : %s",(char*)&msg_buf.mesg_text + 6);
			}
		}

		if(!strncmp((char*)&msg_buf.mesg_text,"unmount:",8))
		{
			store_index = mtp_get_storage_index_by_name(ctx, (char*)&msg_buf.mesg_text + 8);
			if(store_index >= 0)
			{
				if( !pthread_mutex_lock( &ctx->inotify_mutex ) )
				{
					umount_store( ctx, store_index, 1 );

					handle[0] = ctx->storages[store_index].storage_id;

					mtp_push_event( ctx, MTP_EVENT_STORE_REMOVED, 1, (uint32_t *)&handle );

					if( pthread_mutex_unlock( &ctx->inotify_mutex ) )
					{
						goto error;
					}
				}
			}
			else
			{
				PRINT_ERROR("msgqueue_thread : Store not found : %s",(char*)&msg_buf.mesg_text + 8);
			}
		}

		if(!strncmp((char*)&msg_buf.mesg_text,"lock",4))
		{
			store_index = 0;
			while(store_index < MAX_STORAGE_NB)
			{
				if( ctx->storages[store_index].root_path &&
					(ctx->storages[store_index].flags & UMTP_STORAGE_LOCKABLE) &&
					!(ctx->storages[store_index].flags & UMTP_STORAGE_LOCKED)
				)
				{
					if( !pthread_mutex_lock( &ctx->inotify_mutex ) )
					{
						umount_store( ctx, store_index, 0 );

						ctx->storages[store_index].flags |= UMTP_STORAGE_LOCKED;

						handle[0] = ctx->storages[store_index].storage_id;

						mtp_push_event( ctx, MTP_EVENT_STORE_REMOVED, 1, (uint32_t *)&handle );

						if( pthread_mutex_unlock( &ctx->inotify_mutex ) )
						{
							goto error;
						}
					}
				}

				store_index++;
			}
		}

		if(!strncmp((char*)&msg_buf.mesg_text,"unlock",6))
		{
			store_index = 0;
			while(store_index < MAX_STORAGE_NB)
			{
				if( ctx->storages[store_index].root_path &&
					(ctx->storages[store_index].flags & UMTP_STORAGE_LOCKABLE) &&
					(ctx->storages[store_index].flags & UMTP_STORAGE_LOCKED)
				)
				{
					if( !pthread_mutex_lock( &ctx->inotify_mutex ) )
					{
						mount_store( ctx, store_index, 0 );

						ctx->storages[store_index].flags &= ~UMTP_STORAGE_LOCKED;

						handle[0] = ctx->storages[store_index].storage_id;

						mtp_push_event( ctx, MTP_EVENT_STORE_ADDED, 1, (uint32_t *)&handle );

						if( pthread_mutex_unlock( &ctx->inotify_mutex ) )
						{
							goto error;
						}
					}
				}

				store_index++;
			}
		}

	}while(1);

	PRINT_DEBUG("msgqueue_thread : Leaving msgqueue_thread...");

	return NULL;

error:
	PRINT_DEBUG("msgqueue_thread : General Error ! Leaving msgqueue_thread...");

	return NULL;
}


int send_message_queue( char * message )
{
	key_t key;
	int msgqueue_id;
	char exec_path[PATH_MAX + 1];
	queue_msg_buf msg_buf;

	QueueHandle_t msgid = NULL;

	if(!umtprd_def_msgid)
		umtprd_def_msgid = xQueueCreate((UBaseType_t)3, sizeof(queue_msg_buf));

	msgid = umtprd_def_msgid;
	if(!msgid) {
		PRINT_ERROR("send_message_queue : Couldn't send %s !", message);
		return -1;
	}

	msg_buf.mesg_type = 1;
	strncpy(msg_buf.mesg_text,message,MAX_MSG_SIZE - 1);
	msg_buf.mesg_text[MAX_MSG_SIZE - 1] = '\0';   // to be sure to terminate the string - see the strncpy's behavior.

    if (xQueueSend(msgid, &msg_buf, 0) == pdTRUE)
		return 0;

	PRINT_ERROR("send_message_queue : Couldn't send %s !", message);
	return -1;
}


int msgqueue_handler_init( mtp_ctx * ctx )
{
	QueueHandle_t msgid = NULL;
	int ret;

	if( ctx )
	{
		if(!umtprd_def_msgid)
			umtprd_def_msgid = xQueueCreate((UBaseType_t)3, sizeof(queue_msg_buf));

		msgid = umtprd_def_msgid;

		if(msgid) {
			ctx->msgqueue_id = (int)msgid;

			PRINT_DEBUG("msgqueue_handler_init : msgqueue_id = 0x%x", ctx->msgqueue_id);

			ret = pthread_create(&ctx->msgqueue_thread, NULL, msgqueue_thread, ctx);
			if(ret != 0)
			{
				PRINT_ERROR("msgqueue_handler_init : msgqueue_thread thread creation failed ! (error %d)", ret);
				return -1;
			}
			else
			{
				return 1;
			}
		}
		else 
		{
			ctx->msgqueue_id = -1;
			PRINT_ERROR("msgqueue_handler_init : msgget error %d", errno);
		}
	}

	return 0;
}

int msgqueue_handler_deinit( mtp_ctx * ctx )
{
	void * ret;

	if( ctx )
	{
		if( ctx->msgqueue_id != -1 )
		{
			// pthread_kill( ctx->msgqueue_thread, SIGUSR1);
			pthread_join( ctx->msgqueue_thread, &ret);
			vQueueDelete( (QueueHandle_t) ctx->msgqueue_id);
			ctx->msgqueue_id = -1;
			umtprd_def_msgid = NULL;
		}

		return 1;
	}

	return 0;
}

#endif /* __linux__ */
