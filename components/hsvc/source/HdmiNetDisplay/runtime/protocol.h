#ifndef _HSVC_HND_PROTOCOL_H_
#define _HSVC_HND_PROTOCOL_H_

#include "common.h"
#include <stddef.h>

void hsvc_hnd_protocol_fill_crc(hsvc_hnd_data_header_t *h);

int hsvc_hnd_protocol_validate_crc(const hsvc_hnd_data_header_t *h);

int hsvc_hnd_protocol_validate_header(const hsvc_hnd_data_header_t *h, size_t buf_size);

int hsvc_hnd_protocol_validate_payload_header(const hsvc_hnd_data_header_t *h, size_t payload_buf_size);

void hsvc_hnd_protocol_get_resolution(const hsvc_hnd_data_header_t *h, int default_w, int default_h,
			     int *width, int *height);

#endif /* _HSVC_HND_PROTOCOL_H_ */
