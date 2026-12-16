#include <stdio.h>
#include <string.h>
#include <stdlib.h>

#ifdef __linux__
#include <sys/msg.h>
#include <termios.h>
#else
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <freertos/semphr.h>
#include <freertos/queue.h>
#include <kernel/lib/console.h>
#endif
#include <pthread.h>

#include <hccast_log.h>
#include "hccast_hcar_msg.h"

static pthread_mutex_t g_msg_mutex = PTHREAD_MUTEX_INITIALIZER;

#ifdef __linux__
#define MAX_MSG_SIZE    256
typedef struct
{
    long type;
    char buff[MAX_MSG_SIZE];
} msg_queue_t;

unsigned int hccast_hcar_msg_create(int msg_count, int msg_length)
{
    (void)msg_count;
    (void)msg_length;
    int msgid = -1;
    int count = 0;

    pthread_mutex_lock(&g_msg_mutex);
    count = 0;
    do
    {
        msgid = msgget(IPC_PRIVATE, 0666 | IPC_CREAT);
        if (msgid > 0)
            break;
        else if (msgid == 0)
            msgctl(msgid, IPC_RMID, NULL);
    }
    while (count++ < 10);
    pthread_mutex_unlock(&g_msg_mutex);

    if (msgid > 0)
    {
        return (unsigned int)msgid;
    }
    else
    {
        hccast_log(LL_ERROR, "%s(), line:%d. msgget failed\n", __func__, __LINE__);
        return HCAR_INVALID_MSG_ID;
    }
}

int hccast_hcar_msg_delete(unsigned int msg_id)
{
    int msgid = (int)msg_id;
    if (msgctl(msgid, IPC_RMID, NULL) == -1)
    {
        hccast_log(LL_ERROR, "Hcar msg delete failed\n");
        return -1;
    }
    return 0;
}

int hccast_hcar_msg_send(unsigned int msg_id, void *msg, int length)
{
    int msgid = (int)msg_id;

    if (length >= (MAX_MSG_SIZE - 1))
    {
        hccast_log(LL_ERROR, "Hcar message size too large!\n");
        return -1;
    }

    msg_queue_t msg_queue;
    msg_queue.type = 1;
    memcpy(msg_queue.buff, msg, length);

    if (msgsnd(msgid, (void *)&msg_queue, length, 0) == -1)
    {
        hccast_log(LL_ERROR, "Hcar msgsnd failed");
        return -1;
    }
    return 0;
}

int hccast_hcar_msg_recv(unsigned int msg_id, void *msg, int length)
{
    int msgid = (int)msg_id;
    msg_queue_t msg_queue;

    if (msgrcv(msgid, (void *)&msg_queue, length, 0, IPC_NOWAIT) == -1)
    {
        //hccast_log(LL_ERROR, "Hcar msgrecv failed");
        return -1;
    }
    memcpy(msg, msg_queue.buff, length);

    return 0;
}
#else
unsigned int hccast_hcar_msg_create(int msg_count, int msg_length)
{
    QueueHandle_t msgid = NULL;
    msgid = xQueueCreate(( UBaseType_t )msg_count, msg_length);
    if (!msgid)
    {
        hccast_log(LL_ERROR, "Hcar msg create failed\n");
        return HCAR_INVALID_MSG_ID;
    }
    return (unsigned int)msgid;
}

int hccast_hcar_msg_delete(unsigned int msg_id)
{
    QueueHandle_t msgid = ((QueueHandle_t)msg_id);
    vQueueDelete(msgid);
    return 0;
}

int hccast_hcar_msg_send(unsigned int msg_id, void *msg, int length)
{
    (void)length;
    QueueHandle_t msgid = ((QueueHandle_t)msg_id);
    if (xQueueSend(msgid, msg, 0) != pdTRUE)
    {
        hccast_log(LL_ERROR, "Hcar msgsnd failed");
        return -1;
    }
    return 0;
}

int hccast_hcar_msg_recv(unsigned int msg_id, void *msg, int length)
{
    (void)length;
    QueueHandle_t msgid = ((QueueHandle_t)msg_id);
    if (xQueueReceive((QueueHandle_t)msgid, (void *)msg, 0) != pdPASS)
    {
        //hccast_log(LL_ERROR, "Hcar msgrecv failed");
        return -1;
    }
    return 0;
}
#endif
