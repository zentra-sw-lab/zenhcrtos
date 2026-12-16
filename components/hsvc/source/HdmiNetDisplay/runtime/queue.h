#ifndef HSVC_HND_QUEUE_H
#define HSVC_HND_QUEUE_H

#include <stdio.h>
#include <stdlib.h>
#include <pthread.h>

#include "hsvc_hnd_list.h"

#ifndef HSVC_HND_QUEUE_ELEMENT
#define HSVC_HND_QUEUE_ELEMENT void*
#endif

typedef HSVC_HND_QUEUE_ELEMENT hsvc_hnd_queue_element_t;

typedef struct hsvc_hnd_queue {
	int capacity;
	int size;
	hsvc_hnd_queue_element_t e;
	struct hsvc_hnd_list_head list;
	pthread_mutex_t mutex;
	pthread_cond_t cond;
} hsvc_hnd_queue_t;

typedef void (*hsvc_hnd_queue_element_callback)(hsvc_hnd_queue_element_t e);

hsvc_hnd_queue_t *hsvc_hnd_queue_init(int max);
hsvc_hnd_queue_element_t hsvc_hnd_queue_front(hsvc_hnd_queue_t *Q);
hsvc_hnd_queue_element_t hsvc_hnd_queue_tail(hsvc_hnd_queue_t *Q);
void hsvc_hnd_queue_dequeue(hsvc_hnd_queue_t *Q);
int hsvc_hnd_queue_enqueue(hsvc_hnd_queue_t *Q, hsvc_hnd_queue_element_t element);
void hsvc_hnd_queue_clear(hsvc_hnd_queue_t *Q, hsvc_hnd_queue_element_callback cb);

#endif /* HSVC_HND_QUEUE_H */
