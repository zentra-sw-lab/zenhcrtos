#include "frame_cache.h"

#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

struct frame_cache_entry {
	frame_cache_slot_t slot;
};

struct frame_cache {
	int count;
	int r_index;
	int w_index;
	uint32_t overwrite_cnt;
	pthread_mutex_t mutex;
	pthread_cond_t r_cond;
	pthread_cond_t w_cond;
	struct frame_cache_entry entries[0];
};

static int frame_cache_cond_wait(pthread_cond_t *cond, pthread_mutex_t *mutex, uint32_t timeout_ms)
{
	struct timespec now, ts;

	if (timeout_ms == 0) {
		pthread_cond_wait(cond, mutex);
		return 0;
	}

	clock_gettime(CLOCK_REALTIME, &now);
	ts.tv_sec = now.tv_sec + timeout_ms / 1000L;
	ts.tv_nsec = now.tv_nsec + (timeout_ms % 1000L) * 1000000L;
	if (ts.tv_nsec >= 1000000000L) {
		ts.tv_sec++;
		ts.tv_nsec -= 1000000000L;
	}

	return pthread_cond_timedwait(cond, mutex, &ts);
}

frame_cache_t *frame_cache_create(int count, int data_size)
{
	frame_cache_t *cache;
	int i;

	if (count <= 0) {
		printf("%s: count must be positive\n", __func__);
		return NULL;
	}

	cache = calloc(1, sizeof(*cache) + sizeof(cache->entries[0]) * count);
	if (!cache) {
		printf("%s: not enough memory\n", __func__);
		return NULL;
	}

	cache->count = count;
	for (i = 0; i < cache->count; i++) {
		cache->entries[i].slot.capacity = data_size;
		cache->entries[i].slot.data = malloc(data_size);
		if (!cache->entries[i].slot.data) {
			printf("%s: not enough memory\n", __func__);
			while (--i >= 0)
				free(cache->entries[i].slot.data);
			free(cache);
			return NULL;
		}
	}

	pthread_mutex_init(&cache->mutex, NULL);
	pthread_cond_init(&cache->r_cond, NULL);
	pthread_cond_init(&cache->w_cond, NULL);

	return cache;
}

void frame_cache_destroy(frame_cache_t *cache)
{
	int i;

	if (!cache)
		return;

	for (i = 0; i < cache->count; i++)
		free(cache->entries[i].slot.data);

	pthread_mutex_destroy(&cache->mutex);
	pthread_cond_destroy(&cache->r_cond);
	pthread_cond_destroy(&cache->w_cond);
	free(cache);
}

frame_cache_slot_t *frame_cache_acquire_write(frame_cache_t *cache, int timeout_ms)
{
	int writable;
	int index;

	if (!cache)
		return NULL;

	/* Full queue policy: keep latest frame.
	 * When no writable slot exists, drop the oldest unread slot by moving
	 * r_index forward, then reuse the writer slot for new data. */
	(void)timeout_ms;
	pthread_mutex_lock(&cache->mutex);
	/* Use subtraction first to handle large index values correctly. */
	writable = cache->count - (cache->w_index - cache->r_index);
	if (writable <= 0) {
		cache->r_index++;
		cache->overwrite_cnt++;
		if (cache->overwrite_cnt <= 5 || (cache->overwrite_cnt % 50) == 0) {
			printf("[frame_cache] overwrite oldest frame #%lu\n",
			       (unsigned long)cache->overwrite_cnt);
		}
	}

	index = (unsigned int)cache->w_index % cache->count;
	pthread_mutex_unlock(&cache->mutex);
	return &cache->entries[index].slot;
}

void frame_cache_produce(frame_cache_t *cache)
{
	if (!cache)
		return;

	pthread_mutex_lock(&cache->mutex);
	cache->w_index++;
	pthread_cond_signal(&cache->r_cond);
	pthread_mutex_unlock(&cache->mutex);
}

frame_cache_slot_t *frame_cache_acquire_read(frame_cache_t *cache, int timeout_ms)
{
	int ret;
	int readable;
	int index;

	if (!cache)
		return NULL;

	pthread_mutex_lock(&cache->mutex);
	while (1) {
		readable = cache->w_index - cache->r_index;
		if (readable > 0)
			break;

		ret = frame_cache_cond_wait(&cache->r_cond, &cache->mutex, timeout_ms);
		if (ret == ETIMEDOUT) {
			pthread_mutex_unlock(&cache->mutex);
			return NULL;
		}
	}

	index = (unsigned int)cache->r_index % cache->count;
	pthread_mutex_unlock(&cache->mutex);
	return &cache->entries[index].slot;
}

void frame_cache_consume(frame_cache_t *cache)
{
	if (!cache)
		return;

	pthread_mutex_lock(&cache->mutex);
	cache->r_index++;
	pthread_cond_signal(&cache->w_cond);
	pthread_mutex_unlock(&cache->mutex);
}

int frame_cache_reserve(frame_cache_slot_t *slot, int data_size, int min_size)
{
	uint8_t *data;
	int alloc_size;

	if (!slot)
		return -1;

	if (slot->capacity >= data_size && slot->data)
		return 0;

	alloc_size = data_size > min_size ? data_size : min_size;
	if (!slot->data)
		data = malloc(alloc_size);
	else
		data = realloc(slot->data, alloc_size);

	if (!data)
		return -1;

	slot->data = data;
	slot->capacity = alloc_size;
	return 0;
}

void frame_cache_flush(frame_cache_t *cache)
{
	if (!cache)
		return;

	pthread_mutex_lock(&cache->mutex);
	cache->r_index = cache->w_index;
	pthread_cond_signal(&cache->w_cond);
	pthread_mutex_unlock(&cache->mutex);
}
