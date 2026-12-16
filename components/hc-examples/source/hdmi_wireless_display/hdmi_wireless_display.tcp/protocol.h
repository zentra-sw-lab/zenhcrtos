#ifndef _PROTOCOL_H_
#define _PROTOCOL_H_

#include "common.h"
#include <stddef.h>

/* Fill header magic and CRC (call after setting all other fields). */
void protocol_fill_crc(data_header_t *h);

/* Validate header magic and CRC only. Returns 0 on success, -1 on error. */
int protocol_validate_crc(const data_header_t *h);

/* Validate full packet header. For UDP, h->size includes header + payload. */
int protocol_validate_header(const data_header_t *h, size_t buf_size);

/* Validate payload-only header. For TCP, h->size is payload length. */
int protocol_validate_payload_header(const data_header_t *h, size_t payload_buf_size);

/* Get decode resolution from header. Uses default_w/default_h if width/height are 0. */
void protocol_get_resolution(const data_header_t *h, int default_w, int default_h,
			     int *width, int *height);

#endif /* _PROTOCOL_H_ */
