#ifndef _FRAME_CACHE_H_
#define _FRAME_CACHE_H_

#include <stdint.h>
#include "common.h"

typedef struct frame_cache frame_cache_t;

typedef struct frame_cache_slot {
	data_header_t header;
	uint8_t *data;
	int capacity;
} frame_cache_slot_t;

frame_cache_t *frame_cache_create(int count, int data_size);
void frame_cache_destroy(frame_cache_t *cache);

frame_cache_slot_t *frame_cache_acquire_write(frame_cache_t *cache, int timeout_ms);
void frame_cache_produce(frame_cache_t *cache);

frame_cache_slot_t *frame_cache_acquire_read(frame_cache_t *cache, int timeout_ms);
void frame_cache_consume(frame_cache_t *cache);

int frame_cache_reserve(frame_cache_slot_t *slot, int data_size, int min_size);
void frame_cache_flush(frame_cache_t *cache);

#endif /* _FRAME_CACHE_H_ */
