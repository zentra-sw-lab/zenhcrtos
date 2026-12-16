#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <stdbool.h>
#include "../pair_edid.h"
#include "../pair_edid_template.h"

static int g_fail;

static void expect_true(const char *name, int cond)
{
	if (!cond) {
		printf("FAIL %s\n", name);
		g_fail++;
	} else {
		printf("PASS %s\n", name);
	}
}

static uint8_t block_checksum(const uint8_t *edid, int start, int end)
{
	unsigned s = 0;
	int i;

	for (i = start; i < end; i++)
		s += edid[i];
	return (uint8_t)(s & 0xff);
}

int main(void)
{
	uint8_t edid[HND_PAIR_EDID_LEN];
	char ssid[64];
	uint8_t mac[6] = {0xAA, 0xBB, 0xCC, 0xDD, 0xEE, 0xFF};

	hnd_pair_ssid_from_mac(mac, ssid, sizeof(ssid));
	expect_true("ssid_from_mac", strcmp(ssid, "HND-AABBCCDDEEFF") == 0);

	expect_true("build", hnd_pair_edid_build(edid, "HND-AABBCCDDEEFF") == 0);
	expect_true("checksum0", block_checksum(edid, 0, 128) == 0);
	expect_true("checksum1", block_checksum(edid, 128, 256) == 0);
	expect_true("is_pair", hnd_pair_edid_is_pair(edid, 256));

	memset(ssid, 0, sizeof(ssid));
	expect_true("parse", hnd_pair_edid_parse_ssid(edid, 256, ssid, sizeof(ssid)) == 0);
	expect_true("parse_val", strcmp(ssid, "HND-AABBCCDDEEFF") == 0);

	/* template alone (no inject) should not be pair */
	expect_true("template_not_pair",
		    !hnd_pair_edid_is_pair(hnd_pair_edid_template, 256));
	expect_true("reject_empty_ssid", hnd_pair_edid_build(edid, "") != 0);
	/* longer than HND_PAIR_SSID_MAX (22) */
	expect_true("reject_long", hnd_pair_edid_build(edid,
		"012345678901234567890123456789") != 0);

	return g_fail ? 1 : 0;
}
