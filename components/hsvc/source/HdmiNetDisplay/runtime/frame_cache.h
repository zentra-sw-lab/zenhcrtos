#ifndef _HSVC_HND_FRAME_CACHE_H_
#define _HSVC_HND_FRAME_CACHE_H_

#include <stdint.h>
#include "common.h"

#define HSVC_HND_FRAME_CACHE_DEFAULT_DATA_SIZE (512 * 1024)

typedef struct hsvc_hnd_frame_cache hsvc_hnd_frame_cache_t;

typedef struct hsvc_hnd_frame_cache_slot {
	hsvc_hnd_data_header_t header;
	uint8_t *data;
	int capacity;
} hsvc_hnd_frame_cache_slot_t;

hsvc_hnd_frame_cache_t *hsvc_hnd_frame_cache_create(const char *name, int count, int data_size);
void hsvc_hnd_frame_cache_destroy(hsvc_hnd_frame_cache_t *cache);

hsvc_hnd_frame_cache_slot_t *hsvc_hnd_frame_cache_acquire_write(hsvc_hnd_frame_cache_t *cache, int timeout_ms);
void hsvc_hnd_frame_cache_produce(hsvc_hnd_frame_cache_t *cache);

hsvc_hnd_frame_cache_slot_t *hsvc_hnd_frame_cache_acquire_read(hsvc_hnd_frame_cache_t *cache, int timeout_ms);
void hsvc_hnd_frame_cache_consume(hsvc_hnd_frame_cache_t *cache);

int hsvc_hnd_frame_cache_reserve(hsvc_hnd_frame_cache_slot_t *slot, int data_size, int min_size);
void hsvc_hnd_frame_cache_flush(hsvc_hnd_frame_cache_t *cache);
/* Frames still queued (includes the slot currently held by acquire_read). */
int hsvc_hnd_frame_cache_pending(hsvc_hnd_frame_cache_t *cache);

#endif /* _HSVC_HND_FRAME_CACHE_H_ */
