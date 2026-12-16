#include "pair_edid.h"
#include "pair_edid_template.h"
#include "hsvc_hdmi_net_display.h"
#include <ctype.h>
#include <stdio.h>
#include <string.h>

#define HND_PAIR_OUI0 0x00
#define HND_PAIR_OUI1 0x1A
#define HND_PAIR_OUI2 0x11
#define HND_PAIR_VER  0x01

#define CEA_EXT_TAG           0x02
#define CEA_VENDOR_TAG        3
#define CEA_BLOCK_MAX_PAYLOAD 31
#define CEA_DTD_SIZE          18
#define HNDP_MAGIC            "HNDP"
#define HNDP_MAGIC_LEN        4
/* OUI(3) + magic(4) + ver(1) + ssid_len(1) */
#define HNDP_FIXED_PAYLOAD    9

void hnd_pair_ssid_from_mac(const uint8_t mac[6], char *ssid, size_t ssid_size)
{
	if (!mac || !ssid || ssid_size < 17)
		return;
	snprintf(ssid, ssid_size, "HND-%02X%02X%02X%02X%02X%02X",
		 mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
}

void hsvc_hdmi_net_display_ssid_from_mac(const uint8_t mac[6], char *ssid,
					 size_t ssid_size)
{
	hnd_pair_ssid_from_mac(mac, ssid, ssid_size);
}

static void fix_checksum(uint8_t *block128)
{
	unsigned sum = 0;
	int i;

	for (i = 0; i < 127; i++)
		sum += block128[i];
	block128[127] = (uint8_t)(0x100 - (sum & 0xff));
}

static int ssid_ok(const char *ssid, size_t *out_len)
{
	size_t n;
	size_t i;

	if (!ssid)
		return -1;
	n = strlen(ssid);
	if (n == 0 || n > HND_PAIR_SSID_MAX)
		return -1;
	for (i = 0; i < n; i++) {
		if (!isprint((unsigned char)ssid[i]) || ssid[i] == ' ')
			return -1;
	}
	*out_len = n;
	return 0;
}

static int is_hndp_vendor_block(const uint8_t *blk, unsigned plen)
{
	if (plen < HNDP_FIXED_PAYLOAD)
		return 0;
	if (blk[1] != HND_PAIR_OUI0 || blk[2] != HND_PAIR_OUI1 || blk[3] != HND_PAIR_OUI2)
		return 0;
	if (memcmp(blk + 4, HNDP_MAGIC, HNDP_MAGIC_LEN) != 0)
		return 0;
	return 1;
}

/* Remove existing HNDP vendor block if present; append new one before DTDs.
 * Keep CEA tag/rev; update dtd_offset; preserve Audio/Video/HDMI VSDB when possible.
 * Minimal viable approach:
 *  1) memcpy template
 *  2) walk CEA data blocks [4 .. dtd_off)
 *  3) rebuild collection without old HNDP block
 *  4) append new vendor block if space remains before byte 127
 *  5) move/keep DTDs after new dtd_off; zero pad; fix both checksums
 */
int hnd_pair_edid_build(uint8_t out[HND_PAIR_EDID_LEN], const char *ssid)
{
	uint8_t *cea;
	uint8_t kept[128];
	uint8_t new_blk[1 + CEA_BLOCK_MAX_PAYLOAD];
	unsigned dtd_off;
	unsigned pos;
	unsigned kept_len = 0;
	unsigned new_len;
	unsigned new_dtd_off;
	unsigned dtd_space;
	unsigned keep_dtd_bytes;
	unsigned old_dtd_bytes;
	size_t ssid_len = 0;
	unsigned payload;

	if (!out)
		return -1;
	if (ssid_ok(ssid, &ssid_len) != 0)
		return -1;

	payload = HNDP_FIXED_PAYLOAD + (unsigned)ssid_len;
	if (payload > CEA_BLOCK_MAX_PAYLOAD)
		return -1;

	new_len = 1 + payload;
	new_blk[0] = (uint8_t)((CEA_VENDOR_TAG << 5) | (payload & 0x1f));
	new_blk[1] = HND_PAIR_OUI0;
	new_blk[2] = HND_PAIR_OUI1;
	new_blk[3] = HND_PAIR_OUI2;
	memcpy(new_blk + 4, HNDP_MAGIC, HNDP_MAGIC_LEN);
	new_blk[8] = HND_PAIR_VER;
	new_blk[9] = (uint8_t)ssid_len;
	memcpy(new_blk + 10, ssid, ssid_len);

	memcpy(out, hnd_pair_edid_template, HND_PAIR_EDID_LEN);
	cea = out + 128;

	if (cea[0] != CEA_EXT_TAG)
		return -1;
	dtd_off = cea[2];
	if (dtd_off < 4 || dtd_off > 127)
		return -1;

	pos = 4;
	while (pos < dtd_off) {
		unsigned tag;
		unsigned plen;
		unsigned blen;

		if (pos >= 127)
			return -1;
		tag = (cea[pos] >> 5) & 0x7;
		plen = cea[pos] & 0x1f;
		blen = 1 + plen;
		if (pos + blen > dtd_off)
			return -1;

		if (!(tag == CEA_VENDOR_TAG && is_hndp_vendor_block(cea + pos, plen))) {
			if (kept_len + blen > sizeof(kept))
				return -1;
			memcpy(kept + kept_len, cea + pos, blen);
			kept_len += blen;
		}
		pos += blen;
	}

	new_dtd_off = 4 + kept_len + new_len;
	if (new_dtd_off > 127)
		return -1;

	/* Need room for checksum byte at 127; keep whole DTDs only. */
	dtd_space = 127 - new_dtd_off;
	old_dtd_bytes = (dtd_off < 127) ? (127 - dtd_off) : 0;
	keep_dtd_bytes = old_dtd_bytes;
	if (keep_dtd_bytes > dtd_space)
		keep_dtd_bytes = dtd_space;
	keep_dtd_bytes -= keep_dtd_bytes % CEA_DTD_SIZE;

	cea[2] = (uint8_t)new_dtd_off;
	memset(cea + 4, 0, 123);
	memcpy(cea + 4, kept, kept_len);
	memcpy(cea + 4 + kept_len, new_blk, new_len);
	if (keep_dtd_bytes > 0)
		memcpy(cea + new_dtd_off, hnd_pair_edid_template + 128 + dtd_off,
		       keep_dtd_bytes);

	fix_checksum(out);
	fix_checksum(cea);
	return 0;
}

int hnd_pair_edid_parse_ssid(const uint8_t *edid, uint16_t len,
			     char *ssid, size_t ssid_size)
{
	const uint8_t *cea;
	unsigned dtd_off;
	unsigned pos;
	unsigned ext_count;

	if (!edid || !ssid || ssid_size == 0)
		return -1;
	ssid[0] = '\0';

	if (len < 128)
		return -1;
	if (edid[0] != 0x00 || edid[1] != 0xff)
		return -1;

	ext_count = edid[126];
	if (ext_count == 0 || len < 256)
		return 1;

	cea = edid + 128;
	if (cea[0] != CEA_EXT_TAG)
		return 1;

	dtd_off = cea[2];
	if (dtd_off < 4 || dtd_off > 127)
		return -1;

	pos = 4;
	while (pos < dtd_off) {
		unsigned tag;
		unsigned plen;
		unsigned blen;
		unsigned ssid_len;
		unsigned i;

		if (pos >= 127)
			return -1;
		tag = (cea[pos] >> 5) & 0x7;
		plen = cea[pos] & 0x1f;
		blen = 1 + plen;
		if (pos + blen > dtd_off)
			return -1;

		if (tag == CEA_VENDOR_TAG && is_hndp_vendor_block(cea + pos, plen)) {
			if (cea[pos + 8] != HND_PAIR_VER)
				return -1;
			ssid_len = cea[pos + 9];
			if (ssid_len == 0 || ssid_len > HND_PAIR_SSID_MAX)
				return -1;
			if (HNDP_FIXED_PAYLOAD + ssid_len > plen)
				return -1;
			if (ssid_len + 1 > ssid_size)
				return -1;
			for (i = 0; i < ssid_len; i++) {
				unsigned char c = cea[pos + 10 + i];

				if (!isprint(c) || c == ' ')
					return -1;
			}
			memcpy(ssid, cea + pos + 10, ssid_len);
			ssid[ssid_len] = '\0';
			return 0;
		}
		pos += blen;
	}

	return 1;
}

bool hnd_pair_edid_is_pair(const uint8_t *edid, uint16_t len)
{
	char tmp[HND_PAIR_SSID_MAX + 1];

	return hnd_pair_edid_parse_ssid(edid, len, tmp, sizeof(tmp)) == 0;
}
