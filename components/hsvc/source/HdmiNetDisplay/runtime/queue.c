#include "queue.h"

#define LOCK(q) do{pthread_mutex_lock(&q->mutex);}while(0)
#define UNLOCK(q) do{pthread_mutex_unlock(&q->mutex);}while(0)

hsvc_hnd_queue_t *hsvc_hnd_queue_init(int max)
{
	hsvc_hnd_queue_t *Q;
	Q = (hsvc_hnd_queue_t *)calloc(1, sizeof(hsvc_hnd_queue_t));
	Q->size = 0;
	Q->capacity = max;
	HSVC_HND_INIT_LIST_HEAD(&Q->list);
	pthread_mutex_init(&Q->mutex, NULL);
	pthread_cond_init(&Q->cond, NULL);
	return Q;
}

void hsvc_hnd_queue_dequeue(hsvc_hnd_queue_t *Q)
{
	hsvc_hnd_queue_t *tmp;
	LOCK(Q);
	if(Q->size==0) {
		UNLOCK(Q);
		return;
	} else {
		Q->size--;
		tmp = hsvc_hnd_list_entry(Q->list.next, hsvc_hnd_queue_t, list);
		hsvc_hnd_list_del(Q->list.next);
		UNLOCK(Q);
		free(tmp);
	}
}

hsvc_hnd_queue_element_t hsvc_hnd_queue_front(hsvc_hnd_queue_t *Q)
{
	hsvc_hnd_queue_t *first_element;
	struct hsvc_hnd_list_head * first;
	hsvc_hnd_queue_element_t e;

	LOCK(Q);
	if(Q->size==0) {
		pthread_cond_wait(&Q->cond, &Q->mutex);
	}
	first = Q->list.next;
	first_element = hsvc_hnd_list_entry(first, hsvc_hnd_queue_t, list);
	hsvc_hnd_list_del(Q->list.next);
	Q->size--;
	UNLOCK(Q);
	e = first_element->e;
	free(first_element);
	return e;
}

hsvc_hnd_queue_element_t hsvc_hnd_queue_tail(hsvc_hnd_queue_t *Q)
{
	hsvc_hnd_queue_t *last_element;
	struct hsvc_hnd_list_head * last;
	hsvc_hnd_queue_element_t e;
	LOCK(Q);
	if(Q->size==0) {
		pthread_cond_wait(&Q->cond, &Q->mutex);
	}
	last = Q->list.prev;
	last_element = hsvc_hnd_list_entry(last, hsvc_hnd_queue_t, list);
	UNLOCK(Q);
	e = last_element->e;
	free(last_element);
	return e;
}

int hsvc_hnd_queue_enqueue(hsvc_hnd_queue_t *Q, hsvc_hnd_queue_element_t element)
{
	hsvc_hnd_queue_t* newQ;
	LOCK(Q);
	if(Q->size == Q->capacity) {
		UNLOCK(Q);
		return -1;
	} else {
		Q->size++;
		newQ = (hsvc_hnd_queue_t*) malloc(sizeof(hsvc_hnd_queue_t));
		newQ->e = element;
		hsvc_hnd_list_add_tail(&(newQ->list), &(Q->list));
		pthread_cond_signal(&Q->cond);
	}
	UNLOCK(Q);
	return 0;
}

void hsvc_hnd_queue_clear(hsvc_hnd_queue_t *Q, hsvc_hnd_queue_element_callback cb)
{
	hsvc_hnd_queue_t* tmp;
	LOCK(Q);
	while ( Q-> size > 0){
		Q->size--;
		tmp = hsvc_hnd_list_entry(Q->list.next, hsvc_hnd_queue_t, list);
		hsvc_hnd_list_del(Q->list.next);
		if(cb)
			cb(tmp->e);
		free(tmp);
	}
	UNLOCK(Q);
}
