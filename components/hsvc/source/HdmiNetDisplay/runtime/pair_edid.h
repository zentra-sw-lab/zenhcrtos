#ifndef HND_PAIR_EDID_H
#define HND_PAIR_EDID_H

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

#define HND_PAIR_EDID_LEN 256
/* CEA vendor payload max 31 − OUI/magic/ver/ssid_len (9) = 22 */
#define HND_PAIR_SSID_MAX 22

void hnd_pair_ssid_from_mac(const uint8_t mac[6], char *ssid, size_t ssid_size);

/* Build 256-byte pair EDID from template + SSID. Returns 0 on success. */
int hnd_pair_edid_build(uint8_t out[HND_PAIR_EDID_LEN], const char *ssid);

/* 0=hit, 1=not pair, <0 error */
int hnd_pair_edid_parse_ssid(const uint8_t *edid, uint16_t len,
			     char *ssid, size_t ssid_size);

bool hnd_pair_edid_is_pair(const uint8_t *edid, uint16_t len);

extern const uint8_t hnd_pair_edid_template[HND_PAIR_EDID_LEN];

#ifdef __cplusplus
}
#endif

#endif /* HND_PAIR_EDID_H */
