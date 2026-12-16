#include "protocol.h"
#include <string.h>
#include "hnd_crc32.h"

void hsvc_hnd_protocol_fill_crc(hsvc_hnd_data_header_t *h)
{
	memset(h->magic, 0, sizeof(h->magic));
	memcpy(h->magic, HSVC_HND_DATA_HEADER_MAGIC, sizeof(HSVC_HND_DATA_HEADER_MAGIC) - 1);
	h->crc_val = crc32(0, (uint8_t *)h, sizeof(hsvc_hnd_data_header_t) - sizeof(uint32_t));
}

int hsvc_hnd_protocol_validate_crc(const hsvc_hnd_data_header_t *h)
{
	uint32_t crc_val;

	if (memcmp(h->magic, HSVC_HND_DATA_HEADER_MAGIC, sizeof(HSVC_HND_DATA_HEADER_MAGIC) - 1) != 0)
		return -1;

	crc_val = crc32(0, (const uint8_t *)h, sizeof(hsvc_hnd_data_header_t) - sizeof(uint32_t));
	return (crc_val == h->crc_val) ? 0 : -1;
}

int hsvc_hnd_protocol_validate_header(const hsvc_hnd_data_header_t *h, size_t buf_size)
{
	if (hsvc_hnd_protocol_validate_crc(h) != 0)
		return -1;

	if (h->size <= (int)sizeof(hsvc_hnd_data_header_t) || h->size > (int)buf_size)
		return -1;

	return 0;
}

int hsvc_hnd_protocol_validate_payload_header(const hsvc_hnd_data_header_t *h, size_t payload_buf_size)
{
	if (hsvc_hnd_protocol_validate_crc(h) != 0)
		return -1;

	if (h->size <= 0 || h->size > (int)payload_buf_size)
		return -1;

	return 0;
}

void hsvc_hnd_protocol_get_resolution(const hsvc_hnd_data_header_t *h, int default_w, int default_h,
			     int *width, int *height)
{
	if (h != NULL && h->width > 0 && h->height > 0) {
		*width = h->width;
		*height = h->height;
	} else {
		*width = default_w;
		*height = default_h;
	}
}
